#pragma once
#include <chrono>
#include <cstdint>
namespace GPlatform::Events {struct EventRetryPolicy{std::uint32_t maxAttempts=3;std::chrono::milliseconds initialDelay{10},maxDelay{1000};double multiplier=2.0;bool Valid()const noexcept;std::chrono::milliseconds DelayFor(std::uint32_t attempt)const noexcept;};}
