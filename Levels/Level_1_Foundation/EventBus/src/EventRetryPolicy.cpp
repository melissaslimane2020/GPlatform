#include "GPlatform/Events/EventRetryPolicy.hpp"
#include <algorithm>
#include <cmath>
namespace GPlatform::Events {bool EventRetryPolicy::Valid()const noexcept{return maxAttempts>0&&initialDelay.count()>=0&&maxDelay>=initialDelay&&multiplier>=1.0&&std::isfinite(multiplier);}std::chrono::milliseconds EventRetryPolicy::DelayFor(std::uint32_t n)const noexcept{if(!Valid())return{};double d=static_cast<double>(initialDelay.count());for(std::uint32_t i=1;i<n&&d<maxDelay.count();++i)d*=multiplier;return std::chrono::milliseconds(static_cast<long long>(std::min(d,static_cast<double>(maxDelay.count()))));}}
