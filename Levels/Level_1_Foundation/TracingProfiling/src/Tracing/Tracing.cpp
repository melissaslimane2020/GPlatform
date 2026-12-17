#include "GPlatform/Diagnostics/Core/DiagnosticsApi.hpp"

#include <iomanip>
#include <sstream>
#include <random>
#include <thread>

namespace GPlatform::Diagnostics {
TraceId TraceId::Generate() {
    static std::atomic<std::uint64_t> sequence{1};
    static const std::uint64_t processSalt = [] {
        try {
            std::random_device random;
            return (static_cast<std::uint64_t>(random()) << 32) ^
                static_cast<std::uint64_t>(random());
        } catch (...) {
            return static_cast<std::uint64_t>(
                std::chrono::high_resolution_clock::now().time_since_epoch().count());
        }
    }();
    const auto ticks = static_cast<std::uint64_t>(
        std::chrono::steady_clock::now().time_since_epoch().count()) ^ processSalt;
    const auto serial = sequence.fetch_add(1, std::memory_order_relaxed);
    const auto thread = static_cast<std::uint64_t>(std::hash<std::thread::id>{}(std::this_thread::get_id()));
    std::ostringstream out;
    out << std::hex << std::setfill('0') << std::setw(16) << (ticks ^ thread) << std::setw(16) << serial;
    return TraceId{out.str()};
}
Tracer::Tracer(std::size_t capacity) : capacity_((std::min)((std::max)(std::size_t{1}, capacity), std::size_t{65536})) { spans_.reserve(capacity_); }
std::shared_ptr<Span> Tracer::StartSpan(std::string name, const TraceContext* parent) {
    auto span = std::make_shared<Span>();
    span->context.traceId = parent && !parent->traceId.Empty() ? parent->traceId : TraceId::Generate();
    span->context.parentSpanId = parent && parent->Valid() ? parent->spanId : SpanId{};
    span->context.spanId = TraceId::Generate().value.substr(16);
    span->context.flags = parent && parent->Valid() ? parent->flags : 0;
    span->name = std::move(name);
    span->start = std::chrono::steady_clock::now();
    span->threadId = std::this_thread::get_id();
    return span;
}
bool Tracer::EndSpan(const std::shared_ptr<Span>& span) {
    if (!span) return false;
    std::lock_guard lock(mutex_);
    bool expected = false;
    if (!span->ended_->compare_exchange_strong(expected, true, std::memory_order_acq_rel)) return false;
    const auto end = std::chrono::steady_clock::now();
    if (end < span->start) { span->ended_->store(false, std::memory_order_release); return false; }
    span->end = end;
    if (spans_.size() < capacity_) spans_.push_back(*span);
    else { spans_[nextWrite_] = *span; nextWrite_ = (nextWrite_ + 1) % capacity_; ++dropped_; }
    return true;
}
std::vector<Span> Tracer::Snapshot() const {
    std::lock_guard lock(mutex_);
    if (spans_.size() < capacity_ || nextWrite_ == 0) return spans_;
    std::vector<Span> ordered;
    ordered.reserve(spans_.size());
    ordered.insert(ordered.end(), spans_.begin() + static_cast<std::ptrdiff_t>(nextWrite_), spans_.end());
    ordered.insert(ordered.end(), spans_.begin(), spans_.begin() + static_cast<std::ptrdiff_t>(nextWrite_));
    return ordered;
}
void Tracer::Clear() { std::lock_guard lock(mutex_); spans_.clear(); nextWrite_ = 0; dropped_ = 0; }
std::uint64_t Tracer::DroppedSpans() const noexcept { std::lock_guard lock(mutex_); return dropped_; }
SpanScope::SpanScope(Tracer& tracer, std::string name) : tracer_(&tracer), previous_(CurrentTraceContext()) {
    const auto parent = previous_.Valid() ? &previous_ : nullptr;
    span_ = tracer_->StartSpan(std::move(name), parent);
    SetCurrentTraceContext(span_->context);
}
SpanScope::SpanScope(Tracer& tracer, std::string name, const TraceContext& parent)
    : tracer_(&tracer), previous_(CurrentTraceContext()) {
    span_ = tracer_->StartSpan(std::move(name), &parent);
    SetCurrentTraceContext(span_->context);
}
SpanScope::~SpanScope() {
    if (tracer_ && span_) (void)tracer_->EndSpan(span_);
    SetCurrentTraceContext(std::move(previous_));
}
} // namespace GPlatform::Diagnostics
