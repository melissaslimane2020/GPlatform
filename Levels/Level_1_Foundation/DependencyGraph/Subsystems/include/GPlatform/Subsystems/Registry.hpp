#pragma once
#include "SubsystemDescriptor.hpp"
#include "SubsystemErrors.hpp"
#include <cstddef>
#include <cstdint>
#include <map>
#include <mutex>
#include <optional>
#include <utility>
#include <vector>
namespace GPlatform::Subsystems {
class LifecycleOrchestrator;
class SubsystemRegistry { mutable std::mutex mutex_;std::map<SubsystemId,SubsystemDescriptor> entries_;std::uint64_t revision_{};std::size_t lifecycle_leases_{};friend class LifecycleOrchestrator;bool BeginLifecycle();void EndLifecycle()noexcept;
public:Result<void> Register(SubsystemDescriptor);Result<void> Unregister(const SubsystemId&);std::optional<SubsystemDescriptor> Find(const SubsystemId&)const;std::vector<SubsystemDescriptor> Snapshot()const;std::pair<std::uint64_t,std::vector<SubsystemDescriptor>> SnapshotWithRevision()const;std::uint64_t Revision()const;std::size_t Size()const;Result<void> Clear();};
}