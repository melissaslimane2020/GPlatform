#include "Engine/Time/Clock.hpp"
#include <cmath>
#include <stdexcept>
#include <algorithm>
namespace Engine {
double Clock::tick()noexcept{auto now=C::now();delta_=std::chrono::duration<double>(now-last_).count();last_=now;elapsed_=std::chrono::duration<double>(now-start_).count();return delta_;}
void Clock::reset()noexcept{start_=last_=C::now();elapsed_=delta_=0;}
FixedStepper::FixedStepper(double hz):step_(1.0/hz){if(!(hz>0)||!std::isfinite(hz))throw std::invalid_argument("frequency must be finite and positive");}
unsigned FixedStepper::advance(double d,unsigned max){accumulator_+=std::max(0.0,d);unsigned n=0;while(accumulator_>=step_&&n<max){accumulator_-=step_;++n;}if(n==max&&accumulator_>=step_)accumulator_=std::fmod(accumulator_,step_);return n;}
}
