#pragma once
#include "Engine/Core/Error.hpp"
#include "Engine/Events/EventBus.hpp"
#include "Engine/Events/AdvancedEventBus.hpp"
#include "Engine/Threading/ThreadPool.hpp"
#include "Engine/Time/Clock.hpp"
#include "Engine/Serialization/UniversalSerializer.hpp"
#include "Engine/Runtime/RuntimeObservability.hpp"
#include "Engine/Memory/MemoryManager.hpp"
#include <memory>
#include <cstdint>
#include <string_view>
#include <string>
#include <vector>
#include <mutex>
#include <filesystem>
#include <span>
#include <type_traits>
namespace Engine {
enum class EngineState{Created,Initializing,Initialized,Running,Paused,Stopping,Stopped,Failed};
enum class FaultIsolationPolicy{FailFast,QuarantineSubsystem};
enum class SubsystemHealth{Registered,Initialized,Quarantined,Stopped};
struct SubsystemFault{std::string subsystem;Error error;std::uint64_t tick{};};
struct SubsystemSnapshot{std::string name;SubsystemHealth health{SubsystemHealth::Registered};Serialization::Value state;};
struct EngineRuntimeSnapshot{
 static constexpr std::uint32_t CurrentVersion=1;
 std::uint32_t version{CurrentVersion};std::uint64_t tick_count{};bool deterministic{};
 std::uint32_t tick_rate_numerator{60},tick_rate_denominator{1};std::uint64_t rng_state{};
 FaultIsolationPolicy fault_policy{FaultIsolationPolicy::FailFast};
 std::vector<SubsystemSnapshot> subsystems;std::vector<SubsystemFault> faults;
};
class EngineSnapshotCodec{public:static Result<std::vector<std::byte>> encode(const EngineRuntimeSnapshot&);static Result<EngineRuntimeSnapshot> decode(std::span<const std::byte>);};
class EngineSnapshotStore{public:static Result<void> save(const std::filesystem::path&,const EngineRuntimeSnapshot&);static Result<EngineRuntimeSnapshot> load(const std::filesystem::path&);};
class ISubsystem{
public:
 virtual ~ISubsystem()=default;virtual void bind_memory_manager(MemoryManager&)noexcept{}virtual std::string_view name()const noexcept=0;
 virtual Result<void> initialize()=0;virtual Result<void> start(){return Result<void>::success();}virtual void update(double)=0;virtual void stop()noexcept{}virtual void shutdown()noexcept=0;
 virtual Result<Serialization::Value> capture_state()const{return Result<Serialization::Value>::failure(ErrorCode::InvalidState,"Subsystem does not support state snapshots",std::string(name()));}
 virtual Result<void> validate_restore_state(const Serialization::Value&)const{return Result<void>::failure(ErrorCode::InvalidState,"Subsystem does not support state restoration",std::string(name()));}
 virtual Result<void> restore_state(const Serialization::Value&){return Result<void>::failure(ErrorCode::InvalidState,"Subsystem does not support state restoration",std::string(name()));}
};
class EngineRuntime{
 EngineState state_{EngineState::Created};std::vector<std::unique_ptr<ISubsystem>> systems_;
 std::vector<std::vector<std::string>> dependencies_;std::vector<std::size_t> execution_order_,initialized_order_,started_order_;
 std::vector<SubsystemHealth> health_;std::vector<SubsystemFault> faults_;
 FaultIsolationPolicy fault_policy_{FaultIsolationPolicy::FailFast};std::uint64_t tick_count_{};
 bool deterministic_mode_{};std::uint32_t tick_rate_numerator_{60},tick_rate_denominator_{1};
 std::uint64_t rng_state_{};double fixed_delta_{1.0/60.0};std::unique_ptr<ThreadPool> workers_;
 MemoryManager memory_;EventBus events_;AdvancedEventBus advanced_events_;Clock clock_;RuntimeObservability observability_;mutable std::mutex snapshot_mutex_;
 Result<std::vector<std::size_t>> build_execution_order()const;
public:
 ~EngineRuntime();Result<void> add_subsystem(std::unique_ptr<ISubsystem>);
 Result<void> add_subsystem(std::unique_ptr<ISubsystem>,std::vector<std::string> dependencies);
 Result<void> set_fault_isolation_policy(FaultIsolationPolicy);
 Result<void> set_deterministic_execution(std::uint32_t,std::uint32_t,std::uint64_t);
 std::uint64_t random_u64()noexcept;double random_unit()noexcept;
 bool deterministic_mode()const noexcept{return deterministic_mode_;}double simulation_delta()const noexcept{return fixed_delta_;}
 Result<void> initialize(std::size_t workers=0);Result<void> start();Result<void> tick();Result<void> stop();void shutdown()noexcept;
 [[nodiscard]] Result<EngineRuntimeSnapshot> capture_snapshot()const;
 Result<void> restore_snapshot(const EngineRuntimeSnapshot&);
 EngineState state()const noexcept{std::lock_guard lock(snapshot_mutex_);return state_;}EventBus& events()noexcept{return events_;}
 AdvancedEventBus& advanced_events()noexcept{return advanced_events_;}ThreadPool* workers()noexcept{return workers_.get();}
 MemoryManager& memory()noexcept{return memory_;}const MemoryManager& memory()const noexcept{return memory_;}
 const std::vector<SubsystemHealth>& subsystem_health()const noexcept{return health_;}
 const std::vector<SubsystemFault>& subsystem_faults()const noexcept{return faults_;}
 std::uint64_t tick_count()const noexcept{return tick_count_;}
 RuntimeObservabilitySnapshot observability_snapshot()const{return observability_.snapshot();}
};
}
