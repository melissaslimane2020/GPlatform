#pragma once
#include <chrono>
namespace Engine {
class Clock {using C=std::chrono::steady_clock;C::time_point start_{C::now()},last_{start_};double elapsed_{},delta_{};
public:double tick()noexcept;void reset()noexcept;double elapsed_seconds()const noexcept{return elapsed_;}double delta_seconds()const noexcept{return delta_;}};
class FixedStepper {double step_,accumulator_{};public:explicit FixedStepper(double frequency=60.0);unsigned advance(double delta,unsigned max_steps=8);double interpolation()const noexcept{return accumulator_/step_;}double step_seconds()const noexcept{return step_;}};
}
