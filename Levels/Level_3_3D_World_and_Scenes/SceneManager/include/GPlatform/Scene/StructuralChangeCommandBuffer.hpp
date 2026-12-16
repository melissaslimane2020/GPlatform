#pragma once

#include "GPlatform/Scene/World.hpp"

#include <cstddef>
#include <cstdint>
#include <functional>
#include <string>
#include <type_traits>
#include <utility>
#include <vector>

namespace GPlatform::Scene
{
    // Deferred structural mutations for one World. Commands are applied in
    // submission order at an explicit safe point, normally the scheduler's
    // post-update phase. Entity tickets allow later commands in the same batch
    // to target entities that have not been created yet.
    class StructuralChangeCommandBuffer final
    {
    public:
        struct EntityTicket
        {
            std::size_t index = InvalidIndex;
            const StructuralChangeCommandBuffer* owner = nullptr;
            std::uint64_t epoch = 0;
            [[nodiscard]] explicit operator bool() const noexcept
            {
                return owner != nullptr && index != InvalidIndex && epoch != 0;
            }
            static constexpr std::size_t InvalidIndex = static_cast<std::size_t>(-1);
        };

        struct FlushReport
        {
            std::size_t submitted = 0;
            std::size_t applied = 0;
            std::size_t failed = 0;
            std::vector<std::string> errors;
            [[nodiscard]] bool Succeeded() const noexcept { return failed == 0; }
        };

        explicit StructuralChangeCommandBuffer(World& world) noexcept : m_world(&world) {}
        StructuralChangeCommandBuffer(const StructuralChangeCommandBuffer&) = delete;
        StructuralChangeCommandBuffer& operator=(const StructuralChangeCommandBuffer&) = delete;

        [[nodiscard]] EntityTicket CreateEntity(std::string name = "Entity", EntityId requestedId = 0)
        {
            if (!CanEnqueue()) return {};
            const auto ticketIndex = m_ticketCount++;
            m_commands.emplace_back([name = std::move(name), requestedId, ticketIndex]
                (World& world, std::vector<EntityHandle>& tickets) mutable
            {
                const EntityId id = world.CreateEntity(std::move(name), requestedId);
                const EntityHandle handle = world.GetHandle(id);
                if (!handle) return false;
                tickets[ticketIndex] = handle;
                return true;
            });
            return EntityTicket{ticketIndex, this, m_ticketEpoch};
        }

        [[nodiscard]] bool DestroyEntity(EntityHandle handle)
        {
            return Enqueue([handle](World& world, auto&) { return world.DestroyEntity(handle); });
        }
        [[nodiscard]] bool DestroyEntity(EntityTicket ticket)
        {
            return Enqueue([this, ticket](World& world, auto& tickets)
            {
                const auto handle = Resolve(ticket, tickets);
                return handle && world.DestroyEntity(handle);
            });
        }

        [[nodiscard]] bool SetParent(EntityHandle child, EntityHandle parent = {})
        {
            return Enqueue([child, parent](World& world, auto&)
            { return world.SetParent(child, parent); });
        }
        [[nodiscard]] bool SetParent(EntityTicket child, EntityTicket parent)
        {
            return Enqueue([this, child, parent](World& world, auto& tickets)
            {
                const auto childHandle = Resolve(child, tickets);
                const auto parentHandle = Resolve(parent, tickets);
                return childHandle && parentHandle && world.SetParent(childHandle, parentHandle);
            });
        }
        [[nodiscard]] bool Detach(EntityTicket child)
        {
            return Enqueue([this, child](World& world, auto& tickets)
            {
                const auto handle = Resolve(child, tickets);
                return handle && world.SetParent(handle, {});
            });
        }
        [[nodiscard]] bool Detach(EntityHandle child)
        {
            return Enqueue([child](World& world, auto&)
            { return world.SetParent(child, {}); });
        }

        template<class T, class... Args>
        [[nodiscard]] bool AddComponent(EntityHandle entity, Args&&... args)
        {
            static_assert(std::is_move_constructible_v<T> && std::is_move_assignable_v<T>,
                "Sparse-set components must be move-constructible and move-assignable");
            T value(std::forward<Args>(args)...);
            return Enqueue([entity, value = std::move(value)](World& world, auto&) mutable
            {
                if (!world.IsAlive(entity)) return false;
                world.AddComponent<T>(entity, std::move(value));
                return true;
            });
        }

        template<class T, class... Args>
        [[nodiscard]] bool AddComponent(EntityTicket entity, Args&&... args)
        {
            static_assert(std::is_move_constructible_v<T>,
                "Deferred components must be move-constructible");
            T value(std::forward<Args>(args)...);
            return Enqueue([this, entity, value = std::move(value)](World& world, auto& tickets) mutable
            {
                const auto handle = Resolve(entity, tickets);
                if (!handle) return false;
                world.AddComponent<T>(handle, std::move(value));
                return true;
            });
        }

        template<class T>
        [[nodiscard]] bool RemoveComponent(EntityHandle entity)
        {
            return Enqueue([entity](World& world, auto&)
            { return world.RemoveComponent<T>(entity); });
        }
        template<class T>
        [[nodiscard]] bool RemoveComponent(EntityTicket entity)
        {
            return Enqueue([this, entity](World& world, auto& tickets)
            {
                const auto handle = Resolve(entity, tickets);
                return handle && world.RemoveComponent<T>(handle);
            });
        }

        // Flush is intentionally explicit. Call once after all systems have
        // completed their iteration; each command is isolated so later commands
        // still run after an invalid/stale operation or a thrown component ctor.
        [[nodiscard]] FlushReport Flush()
        {
            if (m_flushing)
            {
                FlushReport rejected;
                rejected.failed = 1;
                rejected.errors.emplace_back("Structural command buffer flush is not reentrant.");
                return rejected;
            }

            m_flushing = true;
            auto batch = std::move(m_commands);
            m_commands.clear();
            std::vector<EntityHandle> tickets(m_ticketCount);
            m_ticketCount = 0;

            FlushReport report;
            report.submitted = batch.size();
            for (std::size_t i = 0; i < batch.size(); ++i)
            {
                try
                {
                    if (batch[i](*m_world, tickets))
                        ++report.applied;
                    else
                    {
                        ++report.failed;
                        report.errors.emplace_back("Structural command rejected at batch index " + std::to_string(i) + ".");
                    }
                }
                catch (const std::exception& exception)
                {
                    ++report.failed;
                    report.errors.emplace_back("Structural command threw at batch index " +
                        std::to_string(i) + ": " + exception.what());
                }
                catch (...)
                {
                    ++report.failed;
                    report.errors.emplace_back("Structural command threw an unknown exception at batch index " +
                        std::to_string(i) + ".");
                }
            }
            m_flushing = false;
            m_lastReport = report;
            ++m_ticketEpoch;
            if (m_ticketEpoch == 0) ++m_ticketEpoch;
            return report;
        }

        [[nodiscard]] std::size_t PendingCount() const noexcept { return m_commands.size(); }
        [[nodiscard]] bool IsFlushing() const noexcept { return m_flushing; }
        [[nodiscard]] const FlushReport& LastReport() const noexcept { return m_lastReport; }
        void Clear() noexcept
        {
            if (m_flushing) return;
            m_commands.clear();
            m_ticketCount = 0;
            ++m_ticketEpoch;
            if (m_ticketEpoch == 0) ++m_ticketEpoch;
        }

    private:
        using Command = std::function<bool(World&, std::vector<EntityHandle>&)>;
        World* m_world = nullptr;
        std::vector<Command> m_commands;
        std::size_t m_ticketCount = 0;
        std::uint64_t m_ticketEpoch = 1;
        bool m_flushing = false;
        FlushReport m_lastReport;

        [[nodiscard]] bool CanEnqueue() const noexcept { return m_world && !m_flushing; }
        template<class Function>
        [[nodiscard]] bool Enqueue(Function&& function)
        {
            if (!CanEnqueue()) return false;
            m_commands.emplace_back(std::forward<Function>(function));
            return true;
        }
        [[nodiscard]] EntityHandle Resolve(EntityTicket ticket,
            const std::vector<EntityHandle>& tickets) const noexcept
        {
            if (ticket.owner != this || ticket.epoch != m_ticketEpoch || ticket.index >= tickets.size()) return {};
            return tickets[ticket.index];
        }
    };
}
