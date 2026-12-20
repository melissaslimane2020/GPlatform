#pragma once
#include <atomic>
#include <cstdint>
namespace GPlatform::Events {
struct EventMetricsSnapshot{std::uint64_t published=0,delivered=0,failed=0,rejected=0,queued=0,cancelled=0;};
class EventMetrics final{public:void Published()noexcept{published_++;}void Delivered(std::uint64_t n=1)noexcept{delivered_+=n;}void Failed()noexcept{failed_++;}void Rejected()noexcept{rejected_++;}void Queued()noexcept{queued_++;}void Cancelled(std::uint64_t n=1)noexcept{cancelled_+=n;}EventMetricsSnapshot Snapshot()const noexcept{return{published_.load(),delivered_.load(),failed_.load(),rejected_.load(),queued_.load(),cancelled_.load()};}
private:std::atomic<std::uint64_t>published_{0},delivered_{0},failed_{0},rejected_{0},queued_{0},cancelled_{0};};
}