#pragma once
#include "Engine/Core/Error.hpp"
#include "Engine/Events/EventBus.hpp"
#include "Engine/Events/AdvancedEventBus.hpp"
#include "Engine/Threading/ThreadPool.hpp"
#include "Engine/Time/Clock.hpp"
#include <memory>
#include <cstdint>
#include <string_view>
#include <string>
#include <vector>
namespace Engine {
enum class EngineState{Created,Initializing,Initialized,Running,Stopping,Stopped,Failed};
enum class FaultIsolationPolicy{FailFast,QuarantineSubsystem};
enum class SubsystemHealth{Registered,Initialized,Quarantined,Stopped};
struct SubsystemFault{std::string subsystem;Error error;std::uint64_t tick{};};
class ISubsystem{public:virtual ~ISubsystem()=default;virtual std::string_view name()const noexcept=0;virtual Result<void> initialize()=0;virtual void update(double)=0;virtual void shutdown()noexcept=0;};
class EngineRuntime{EngineState state_{EngineState::Created};std::vector<std::unique_ptr<ISubsystem>> systems_;std::size_t initialized_count_{};std::vector<SubsystemHealth> health_;std::vector<SubsystemFault> faults_;FaultIsolationPolicy fault_policy_{FaultIsolationPolicy::FailFast};std::uint64_t tick_count_{};bool deterministic_mode_{};std::uint32_t tick_rate_numerator_{60},tick_rate_denominator_{1};std::uint64_t rng_state_{};double fixed_delta_{1.0/60.0};std::unique_ptr<ThreadPool> workers_;EventBus events_;AdvancedEventBus advanced_events_;Clock clock_;
public:~EngineRuntime();Result<void> add_subsystem(std::unique_ptr<ISubsystem>);Result<void> set_fault_isolation_policy(FaultIsolationPolicy);Result<void> set_deterministic_execution(std::uint32_t rate_numerator,std::uint32_t rate_denominator,std::uint64_t seed);std::uint64_t random_u64()noexcept;double random_unit()noexcept;bool deterministic_mode()const noexcept{return deterministic_mode_;}double simulation_delta()const noexcept{return fixed_delta_;}Result<void> initialize(std::size_t workers=0);Result<void> start();Result<void> tick();void shutdown()noexcept;EngineState state()const noexcept{return state_;}EventBus& events()noexcept{return events_;}AdvancedEventBus& advanced_events()noexcept{return advanced_events_;}ThreadPool* workers()noexcept{return workers_.get();}const std::vector<SubsystemHealth>& subsystem_health()const noexcept{return health_;}const std::vector<SubsystemFault>& subsystem_faults()const noexcept{return faults_;}std::uint64_t tick_count()const noexcept{return tick_count_;}};
}
