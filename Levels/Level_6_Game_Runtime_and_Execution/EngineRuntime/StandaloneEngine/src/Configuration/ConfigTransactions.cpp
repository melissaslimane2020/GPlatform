#include "Engine/Configuration/ConfigTransactions.hpp"
#include <stdexcept>
#include <utility>

namespace Engine {
ConfigTransaction::ConfigTransaction(ConfigTransactionManager* manager, ConfigSnapshot snapshot,
                                     std::uint64_t revision)
    : manager_(manager), working_(std::move(snapshot)), base_revision_(revision), active_(true) {}

ConfigTransaction::ConfigTransaction(ConfigTransaction&& other) noexcept
    : manager_(std::exchange(other.manager_, nullptr)), working_(std::move(other.working_)),
      base_revision_(other.base_revision_), active_(std::exchange(other.active_, false)) {}

ConfigTransaction& ConfigTransaction::operator=(ConfigTransaction&& other) noexcept {
    if (this != &other) {
        rollback();
        manager_ = std::exchange(other.manager_, nullptr);
        working_ = std::move(other.working_);
        base_revision_ = other.base_revision_;
        active_ = std::exchange(other.active_, false);
    }
    return *this;
}

Result<void> ConfigTransaction::set(std::string_view key, ConfigValue value) {
    if (!active()) return Result<void>::failure(ErrorCode::InvalidState, "Transaction is not active");
    auto it = working_.values.find(key);
    if (it == working_.values.end())
        return Result<void>::failure(ErrorCode::NotFound, "Configuration key is not in the transaction snapshot", std::string(key));
    it->second = std::move(value);
    auto origin = working_.origins.find(key);
    if (origin != working_.origins.end()) {
        origin->second.layer = "transaction";
        origin->second.scope = ConfigScope::Runtime;
        origin->second.specificity = 0;
    }
    return Result<void>::success();
}

Result<ConfigValue> ConfigTransaction::get(std::string_view key) const {
    if (!active()) return Result<ConfigValue>::failure(ErrorCode::InvalidState, "Transaction is not active");
    auto it = working_.values.find(key);
    if (it == working_.values.end())
        return Result<ConfigValue>::failure(ErrorCode::NotFound, "Configuration key is not in the transaction snapshot", std::string(key));
    return Result<ConfigValue>::success(it->second);
}

Result<std::uint64_t> ConfigTransaction::commit() {
    if (!active()) return Result<std::uint64_t>::failure(ErrorCode::InvalidState, "Transaction is not active");
    return manager_->commit(*this);
}

void ConfigTransaction::rollback() noexcept {
    if (active_) {
        active_ = false;
        manager_ = nullptr;
        working_.values.clear();
        working_.origins.clear();
    }
}

ConfigTransactionManager::ConfigTransactionManager(ConfigIntelligence& intelligence, ConfigSnapshot initial)
    : intelligence_(intelligence) {
    auto valid = intelligence_.validate_candidate(initial);
    if (!valid) throw std::invalid_argument("Initial configuration snapshot is invalid: " + valid.error().message);
    auto state = std::make_shared<PublishedState>();
    state->snapshot = std::move(initial);
    state->revision = 0;
    published_.store(std::move(state), std::memory_order_release);
}

Result<ConfigTransaction> ConfigTransactionManager::begin() {
    auto state = published_.load(std::memory_order_acquire);
    if (!state) return Result<ConfigTransaction>::failure(ErrorCode::InvalidState, "No configuration snapshot has been published");
    return Result<ConfigTransaction>::success(ConfigTransaction(this, state->snapshot, state->revision));
}

std::shared_ptr<const ConfigSnapshot> ConfigTransactionManager::snapshot() const noexcept {
    auto state = published_.load(std::memory_order_acquire);
    if (!state) return {};
    const auto* snapshot_ptr = &state->snapshot;
    return std::shared_ptr<const ConfigSnapshot>(std::move(state), snapshot_ptr);
}

std::uint64_t ConfigTransactionManager::revision() const noexcept {
    auto state = published_.load(std::memory_order_acquire);
    return state ? state->revision : 0;
}

Result<std::uint64_t> ConfigTransactionManager::commit(ConfigTransaction& transaction) {
    std::lock_guard lock(commit_mutex_);
    if (!transaction.active() || transaction.manager_ != this)
        return Result<std::uint64_t>::failure(ErrorCode::InvalidState, "Transaction does not belong to this manager or is inactive");

    auto current = published_.load(std::memory_order_acquire);
    if (!current) return Result<std::uint64_t>::failure(ErrorCode::InvalidState, "No configuration snapshot has been published");
    if (transaction.base_revision_ != current->revision)
        return Result<std::uint64_t>::failure(ErrorCode::InvalidState, "Configuration transaction conflict: published revision changed");

    auto valid = intelligence_.validate_candidate(transaction.working_);
    if (!valid) return Result<std::uint64_t>::failure(valid.error());

    auto next = std::make_shared<PublishedState>();
    next->revision = current->revision + 1;
    transaction.working_.generation = next->revision;
    next->snapshot = transaction.working_;
    const auto next_revision = next->revision;
    published_.store(std::move(next), std::memory_order_release);
    transaction.active_ = false;
    transaction.manager_ = nullptr;
    return Result<std::uint64_t>::success(next_revision);
}
} // namespace Engine
