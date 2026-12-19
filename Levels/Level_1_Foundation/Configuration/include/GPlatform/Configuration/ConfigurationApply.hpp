#pragma once
#include "ConfigurationResult.hpp"
#include "ConfigurationSnapshot.hpp"
#include <algorithm>
#include <chrono>
#include <functional>
#include <map>
#include <memory>
#include <mutex>
#include <set>
#include <string>
#include <utility>
#include <vector>

namespace GPlatform::Configuration {

enum class ConfigurationApplyState {
    Pending,
    Applied,
    Rejected,
    RequiresReload,
    RequiresRestart,
    TimedOut
};

struct ConfigurationApplyConsumerResult {
    std::string consumer_id;
    ConfigurationApplyState state{ConfigurationApplyState::Pending};
    std::string reason;
};

struct ConfigurationApplyResult {
    std::uint64_t target_revision{};
    std::vector<ConfigurationApplyConsumerResult> consumers;
    bool Complete() const noexcept {
        return std::all_of(consumers.begin(), consumers.end(), [](const auto& item) {
            return item.state == ConfigurationApplyState::Applied;
        });
    }
};

struct ConfigurationApplyChangeSet {
    ConfigurationSnapshot before;
    ConfigurationSnapshot proposed;
    std::vector<std::string> changed_keys;
    std::uint64_t before_revision{};
    std::uint64_t target_revision{};
};

// A deadline-aware cooperative cancellation view. It does not terminate a callback;
// consumers must poll StopRequested() inside bounded work and release staged resources
// before returning. Legacy callbacks remain source-compatible but are not preemptible.
class ConfigurationApplyCancellationToken {
public:
    using Clock = std::chrono::steady_clock;
    explicit ConfigurationApplyCancellationToken(Clock::time_point deadline) noexcept
        : deadline_(deadline) {}
    bool StopRequested() const noexcept { return Clock::now() >= deadline_; }
    Clock::time_point Deadline() const noexcept { return deadline_; }
    Clock::duration Remaining() const noexcept {
        const auto now = Clock::now();
        return now >= deadline_ ? Clock::duration::zero() : deadline_ - now;
    }
private:
    Clock::time_point deadline_;
};

class ConfigurationApplyConsumer {
public:
    using Clock = std::chrono::steady_clock;
    virtual ~ConfigurationApplyConsumer() = default;
    virtual std::string Id() const = 0;
    virtual std::vector<std::string> Dependencies() const { return {}; }
    virtual std::chrono::milliseconds Timeout() const { return std::chrono::seconds(5); }
    // Prepare must validate and reserve resources without exposing new state.
    virtual ConfigurationApplyConsumerResult Prepare(
        const ConfigurationApplyChangeSet&, Clock::time_point deadline) = 0;
    // Apply stages the new state privately. It must honor the supplied deadline.
    virtual ConfigurationApplyConsumerResult Apply(
        const ConfigurationApplyChangeSet&, Clock::time_point deadline) = 0;
    // New consumers should override these cooperative entry points and poll the token
    // during long-running work. The defaults preserve compatibility with existing
    // consumers, which are checked for deadline overrun only after they return.
    virtual ConfigurationApplyConsumerResult PrepareWithCancellation(
        const ConfigurationApplyChangeSet& changeSet, Clock::time_point deadline,
        const ConfigurationApplyCancellationToken& cancellation) {
        if (cancellation.StopRequested())
            return {Id(), ConfigurationApplyState::TimedOut, "deadline_reached_before_prepare"};
        return Prepare(changeSet, deadline);
    }
    virtual ConfigurationApplyConsumerResult ApplyWithCancellation(
        const ConfigurationApplyChangeSet& changeSet, Clock::time_point deadline,
        const ConfigurationApplyCancellationToken& cancellation) {
        if (cancellation.StopRequested())
            return {Id(), ConfigurationApplyState::TimedOut, "deadline_reached_before_apply"};
        return Apply(changeSet, deadline);
    }
    // Commit is the non-failing publication point for a successfully staged consumer.
    virtual void Commit(const ConfigurationApplyChangeSet&) noexcept = 0;
    // Rollback must discard staged state and must not throw.
    virtual void Rollback(const ConfigurationApplyChangeSet&) noexcept = 0;
};

class ConfigurationApplyTicket {
    ConfigurationApplyChangeSet change_set_;
    std::vector<std::shared_ptr<ConfigurationApplyConsumer>> staged_;
    bool committed_{false};
public:
    ConfigurationApplyTicket(ConfigurationApplyChangeSet changeSet,
        std::vector<std::shared_ptr<ConfigurationApplyConsumer>> staged)
        : change_set_(std::move(changeSet)), staged_(std::move(staged)) {}
    ConfigurationApplyTicket(const ConfigurationApplyTicket&) = delete;
    ConfigurationApplyTicket& operator=(const ConfigurationApplyTicket&) = delete;
    ConfigurationApplyTicket(ConfigurationApplyTicket&& other) noexcept
        : change_set_(std::move(other.change_set_)), staged_(std::move(other.staged_)),
          committed_(std::exchange(other.committed_, true)) {}
    ConfigurationApplyTicket& operator=(ConfigurationApplyTicket&&) = delete;
    ~ConfigurationApplyTicket() { Rollback(); }

    void Commit() noexcept {
        if (committed_) return;
        for (const auto& consumer : staged_) consumer->Commit(change_set_);
        committed_ = true;
    }
    void Rollback() noexcept {
        if (committed_) return;
        for (auto it = staged_.rbegin(); it != staged_.rend(); ++it)
            (*it)->Rollback(change_set_);
        committed_ = true;
    }
};

class ConfigurationApplyCoordinator {
    mutable std::mutex mutex_;
    std::map<std::string, std::shared_ptr<ConfigurationApplyConsumer>, std::less<>> consumers_;
    ConfigurationApplyResult last_result_;

    ConfigurationResult<std::vector<std::shared_ptr<ConfigurationApplyConsumer>>> OrderedConsumers() const {
        std::map<std::string, std::shared_ptr<ConfigurationApplyConsumer>, std::less<>> snapshot;
        {
            std::lock_guard lock(mutex_);
            snapshot = consumers_;
        }
        std::vector<std::shared_ptr<ConfigurationApplyConsumer>> ordered;
        std::map<std::string, unsigned char, std::less<>> marks;
        std::function<bool(const std::string&)> visit = [&](const std::string& id) {
            const auto found = snapshot.find(id);
            if (found == snapshot.end()) return false;
            auto& mark = marks[id];
            if (mark == 1) return false;
            if (mark == 2) return true;
            mark = 1;
            for (const auto& dependency : found->second->Dependencies()) {
                if (snapshot.find(dependency) == snapshot.end() || !visit(dependency)) return false;
            }
            mark = 2;
            ordered.push_back(found->second);
            return true;
        };
        for (const auto& [id, consumer] : snapshot) {
            (void)consumer;
            if (!visit(id))
                return ConfigurationResult<std::vector<std::shared_ptr<ConfigurationApplyConsumer>>>::Failure(
                    ConfigurationErrorCode::ValidationFailed,
                    "Apply consumer dependency is missing or cyclic", id);
        }
        return ordered;
    }

    void StoreResult(ConfigurationApplyResult result) {
        std::lock_guard lock(mutex_);
        last_result_ = std::move(result);
    }

public:
    ConfigurationResult<void> Register(std::shared_ptr<ConfigurationApplyConsumer> consumer) {
        if (!consumer || consumer->Id().empty())
            return ConfigurationResult<void>::Failure(
                ConfigurationErrorCode::InvalidArgument, "Apply consumer requires a stable non-empty ID");
        const auto id = consumer->Id();
        std::lock_guard lock(mutex_);
        if (!consumers_.emplace(id, std::move(consumer)).second)
            return ConfigurationResult<void>::Failure(
                ConfigurationErrorCode::Conflict, "Apply consumer ID is already registered");
        return {};
    }

    bool Unregister(const std::string& id) {
        std::lock_guard lock(mutex_);
        return consumers_.erase(id) != 0;
    }

    ConfigurationResult<ConfigurationApplyTicket> Stage(const ConfigurationApplyChangeSet& changeSet) {
        auto orderedResult = OrderedConsumers();
        if (!orderedResult) {
            ConfigurationApplyResult failed;
            failed.target_revision = changeSet.target_revision;
            failed.consumers.push_back({"", ConfigurationApplyState::Rejected,
                "missing_or_cyclic_dependency"});
            StoreResult(std::move(failed));
            return orderedResult.Error();
        }
        std::vector<std::shared_ptr<ConfigurationApplyConsumer>> staged;
        ConfigurationApplyResult result;
        result.target_revision = changeSet.target_revision;

        for (const auto& consumer : orderedResult.Value()) {
            const auto timeout = std::max(consumer->Timeout(), std::chrono::milliseconds::zero());
            const auto deadline = ConfigurationApplyConsumer::Clock::now() + timeout;
            const ConfigurationApplyCancellationToken cancellation(deadline);\n            auto prepared = consumer->PrepareWithCancellation(changeSet, deadline, cancellation);
            if (prepared.consumer_id.empty()) prepared.consumer_id = consumer->Id();
            if (prepared.state != ConfigurationApplyState::Applied ||
                ConfigurationApplyConsumer::Clock::now() > deadline) {
                if (ConfigurationApplyConsumer::Clock::now() > deadline)
                    prepared.state = ConfigurationApplyState::TimedOut;
                if (prepared.state == ConfigurationApplyState::TimedOut)\n                    prepared.reason = "prepare_cooperative_deadline_exceeded";\n                else prepared.reason = "prepare_not_applied";
                result.consumers.push_back(prepared);
                consumer->Rollback(changeSet);
                for (auto it = staged.rbegin(); it != staged.rend(); ++it) (*it)->Rollback(changeSet);
                StoreResult(std::move(result));
                return ConfigurationResult<ConfigurationApplyTicket>::Failure(
                    prepared.state == ConfigurationApplyState::RequiresReload ||
                    prepared.state == ConfigurationApplyState::RequiresRestart
                        ? ConfigurationErrorCode::Unsupported : ConfigurationErrorCode::ValidationFailed,
                    "Configuration apply preparation did not complete for consumer " + consumer->Id());
            }

            auto applied = consumer->ApplyWithCancellation(changeSet, deadline, cancellation);
            if (applied.consumer_id.empty()) applied.consumer_id = consumer->Id();
            if (applied.state != ConfigurationApplyState::Applied ||
                ConfigurationApplyConsumer::Clock::now() > deadline) {
                if (ConfigurationApplyConsumer::Clock::now() > deadline)
                    applied.state = ConfigurationApplyState::TimedOut;
                if (applied.state == ConfigurationApplyState::TimedOut)\n                    applied.reason = "apply_cooperative_deadline_exceeded";\n                else applied.reason = "apply_not_applied";
                result.consumers.push_back(applied);
                consumer->Rollback(changeSet);
                for (auto it = staged.rbegin(); it != staged.rend(); ++it) (*it)->Rollback(changeSet);
                StoreResult(std::move(result));
                return ConfigurationResult<ConfigurationApplyTicket>::Failure(
                    applied.state == ConfigurationApplyState::RequiresReload ||
                    applied.state == ConfigurationApplyState::RequiresRestart
                        ? ConfigurationErrorCode::Unsupported : ConfigurationErrorCode::ValidationFailed,
                    "Configuration apply did not complete for consumer " + consumer->Id());
            }
            result.consumers.push_back({consumer->Id(), ConfigurationApplyState::Applied, {}});
            staged.push_back(consumer);
        }

        StoreResult(std::move(result));
        return ConfigurationApplyTicket(changeSet, std::move(staged));
    }

    ConfigurationApplyResult LastResult() const {
        std::lock_guard lock(mutex_);
        return last_result_;
    }
};

}
