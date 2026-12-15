#pragma once
#include "Engine/Core/Error.hpp"
#include "Engine/Events/EventBus.hpp"
#include "Engine/Events/AdvancedEventBus.hpp"
#include "Engine/Threading/ThreadPool.hpp"
#include "Engine/Time/Clock.hpp"
#include <memory>
#include <string_view>
#include <vector>
namespace Engine {
enum class EngineState{Created,Initializing,Initialized,Running,Stopping,Stopped,Failed};
class ISubsystem{public:virtual ~ISubsystem()=default;virtual std::string_view name()const noexcept=0;virtual Result<void> initialize()=0;virtual void update(double)=0;virtual void shutdown()noexcept=0;};
class EngineRuntime{EngineState state_{EngineState::Created};std::vector<std::unique_ptr<ISubsystem>> systems_;std::size_t initialized_count_{};std::unique_ptr<ThreadPool> workers_;EventBus events_;AdvancedEventBus advanced_events_;Clock clock_;
public:~EngineRuntime();Result<void> add_subsystem(std::unique_ptr<ISubsystem>);Result<void> initialize(std::size_t workers=0);Result<void> start();Result<void> tick();void shutdown()noexcept;EngineState state()const noexcept{return state_;}EventBus& events()noexcept{return events_;}AdvancedEventBus& advanced_events()noexcept{return advanced_events_;}ThreadPool* workers()noexcept{return workers_.get();}};
}
