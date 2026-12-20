#pragma once
#include "SubsystemErrors.hpp"
#include <functional>
namespace GPlatform::Subsystems { struct LifecycleCallbacks { std::function<Result<void>()> initialize,start;std::function<void()> stop,shutdown; }; }