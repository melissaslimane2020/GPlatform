#pragma once

#include <cstdint>
#include <functional>
#include <mutex>
#include <string>
#include <unordered_map>
#include <utility>

namespace GPlatform::Editor
{
    enum class EditTransactionStatus : std::uint8_t
    {
        Active,
        Applied,
        Cancelled,
        Conflict,
        Invalid
    };

    struct EditTargetContext
    {
        std::string sourceKind;
        std::string sourceId;
        std::string objectId;
        std::string componentId;
        std::string propertyId;
        std::string editorContextId;
        std::uint64_t objectGeneration = 0;
        std::uint64_t worldId = 0;
        std::uint64_t baseRevision = 0;
        std::uint64_t transactionId = 0;
    };

    struct EditTransactionResult
    {
        EditTransactionStatus status = EditTransactionStatus::Invalid;
        std::uint64_t revision = 0;
        [[nodiscard]] explicit operator bool() const noexcept
        {
            return status == EditTransactionStatus::Applied;
        }
    };

    // Thread-safe optimistic edit coordinator. A source/property pair has one
    // monotonically increasing revision. Callers must perform the actual write
    // inside Apply() so validation and revision advancement are serialized.
    class EditTransactionManager final
    {
        struct PropertyKey
        {
            std::string sourceKind;
            std::string sourceId;
            std::string objectId;
            std::string componentId;
            std::string propertyId;
            std::uint64_t objectGeneration = 0;
            std::uint64_t worldId = 0;

            friend bool operator==(const PropertyKey&, const PropertyKey&) = default;
        };

        struct PropertyKeyHash
        {
            std::size_t operator()(const PropertyKey& key) const noexcept
            {
                std::size_t value = std::hash<std::string>{}(key.sourceKind);
                const auto combine = [&value](const std::string& part)
                {
                    value ^= std::hash<std::string>{}(part) + 0x9e3779b9u + (value << 6u) + (value >> 2u);
                };
                combine(key.sourceId);
                combine(key.objectId);
                combine(key.componentId);
                combine(key.propertyId);
                value ^= std::hash<std::uint64_t>{}(key.objectGeneration) + 0x9e3779b9u + (value << 6u) + (value >> 2u);
                value ^= std::hash<std::uint64_t>{}(key.worldId) + 0x9e3779b9u + (value << 6u) + (value >> 2u);
                return value;
            }
        };

        struct Transaction
        {
            EditTargetContext target;
            EditTransactionStatus status = EditTransactionStatus::Active;
        };

    public:
        [[nodiscard]] EditTargetContext Begin(EditTargetContext target)
        {
            if (target.sourceKind.empty() || target.sourceId.empty() ||
                target.propertyId.empty() || target.editorContextId.empty())
                return {};
            std::lock_guard lock(m_mutex);
            const PropertyKey key = MakeKey(target);
            target.baseRevision = m_revisions[key];
            target.transactionId = ++m_nextTransactionId;
            m_transactions.emplace(target.transactionId, Transaction{target, EditTransactionStatus::Active});
            return target;
        }

        template<class ApplyFunction>
        [[nodiscard]] EditTransactionResult Apply(const EditTargetContext& target, ApplyFunction&& apply)
        {
            std::lock_guard lock(m_mutex);
            const auto transaction = m_transactions.find(target.transactionId);
            if (target.transactionId == 0 || transaction == m_transactions.end() ||
                transaction->second.status != EditTransactionStatus::Active ||
                !SameTarget(transaction->second.target, target))
                return {EditTransactionStatus::Invalid, 0};

            auto& revision = m_revisions[MakeKey(target)];
            if (revision != target.baseRevision)
            {
                transaction->second.status = EditTransactionStatus::Conflict;
                return {EditTransactionStatus::Conflict, revision};
            }

            if (!std::invoke(std::forward<ApplyFunction>(apply)))
                return {EditTransactionStatus::Invalid, revision};

            ++revision;
            transaction->second.status = EditTransactionStatus::Applied;
            return {EditTransactionStatus::Applied, revision};
        }

        [[nodiscard]] EditTransactionStatus Cancel(const EditTargetContext& target)
        {
            std::lock_guard lock(m_mutex);
            const auto transaction = m_transactions.find(target.transactionId);
            if (transaction == m_transactions.end() || !SameTarget(transaction->second.target, target) ||
                transaction->second.status != EditTransactionStatus::Active)
                return EditTransactionStatus::Invalid;
            transaction->second.status = EditTransactionStatus::Cancelled;
            return EditTransactionStatus::Cancelled;
        }

        [[nodiscard]] std::uint64_t GetRevision(const EditTargetContext& target) const
        {
            std::lock_guard lock(m_mutex);
            const auto revision = m_revisions.find(MakeKey(target));
            return revision == m_revisions.end() ? 0 : revision->second;
        }

        void ForgetTransactions() noexcept
        {
            std::lock_guard lock(m_mutex);
            m_transactions.clear();
        }

    private:
        static PropertyKey MakeKey(const EditTargetContext& target)
        {
            return {target.sourceKind, target.sourceId, target.objectId, target.componentId,
                target.propertyId, target.objectGeneration, target.worldId};
        }

        static bool SameTarget(const EditTargetContext& left, const EditTargetContext& right) noexcept
        {
            return left.transactionId == right.transactionId &&
                left.sourceKind == right.sourceKind && left.sourceId == right.sourceId &&
                left.objectId == right.objectId && left.componentId == right.componentId &&
                left.propertyId == right.propertyId && left.editorContextId == right.editorContextId &&
                left.objectGeneration == right.objectGeneration && left.worldId == right.worldId &&
                left.baseRevision == right.baseRevision;
        }

        mutable std::mutex m_mutex;
        std::unordered_map<PropertyKey, std::uint64_t, PropertyKeyHash> m_revisions;
        std::unordered_map<std::uint64_t, Transaction> m_transactions;
        std::uint64_t m_nextTransactionId = 0;
    };
}
