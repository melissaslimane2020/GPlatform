#include "Engine/Diagnostics/Trace.hpp"

#include <algorithm>
#include <functional>
#include <iomanip>
#include <sstream>

namespace Engine {
namespace {
std::string EscapeJson(std::string_view value) {
    std::ostringstream out;
    out << std::hex << std::setfill('0');
    for (const unsigned char ch : value) {
        switch (ch) {
        case '"': out << "\\\""; break;
        case '\\': out << "\\\\"; break;
        case '\b': out << "\\b"; break;
        case '\f': out << "\\f"; break;
        case '\n': out << "\\n"; break;
        case '\r': out << "\\r"; break;
        case '\t': out << "\\t"; break;
        default:
            if (ch < 0x20) out << "\\u" << std::setw(4) << static_cast<unsigned int>(ch);
            else out << static_cast<char>(ch);
            break;
        }
    }
    return out.str();
}
}

TraceRecorder::TraceRecorder(std::size_t capacity)
    : capacity_((std::max)(std::size_t{1}, capacity)) { spans_.reserve(capacity_); }

void TraceRecorder::add(std::string name, std::uint64_t begin, std::uint64_t end, std::thread::id thread) {
    std::lock_guard lock(mutex_);
    TraceSpan span{std::move(name), begin, end, thread};
    if (spans_.size() < capacity_) spans_.push_back(std::move(span));
    else { spans_[nextWrite_] = std::move(span); nextWrite_ = (nextWrite_ + 1) % capacity_; ++dropped_; }
}

std::vector<TraceSpan> TraceRecorder::snapshot() const {
    std::lock_guard lock(mutex_);
    if (spans_.size() < capacity_ || nextWrite_ == 0) return spans_;
    std::vector<TraceSpan> ordered;
    ordered.reserve(spans_.size());
    ordered.insert(ordered.end(), spans_.begin() + static_cast<std::ptrdiff_t>(nextWrite_), spans_.end());
    ordered.insert(ordered.end(), spans_.begin(), spans_.begin() + static_cast<std::ptrdiff_t>(nextWrite_));
    return ordered;
}

void TraceRecorder::clear() {
    std::lock_guard lock(mutex_);
    spans_.clear();
    nextWrite_ = 0;
    dropped_ = 0;
}

std::uint64_t TraceRecorder::dropped() const {
    std::lock_guard lock(mutex_);
    return dropped_;
}

std::string TraceRecorder::to_chrome_trace_json() const {
    const auto spans = snapshot();
    std::ostringstream out;
    out << "{\"traceEvents\":[";
    bool first = true;
    for (const auto& span : spans) {
        if (!first) out << ',';
        first = false;
        const auto duration = span.end_ns >= span.begin_ns ? span.end_ns - span.begin_ns : 0;
        const auto threadId = static_cast<std::uint64_t>(std::hash<std::thread::id>{}(span.thread));
        out << "{\"name\":\"" << EscapeJson(span.name)
            << "\",\"ph\":\"X\",\"ts\":"
            << std::setprecision(17) << (static_cast<double>(span.begin_ns) / 1000.0)
            << ",\"dur\":" << (static_cast<double>(duration) / 1000.0)
            << ",\"pid\":1,\"tid\":" << threadId << '}';
    }
    out << "]}";
    return out.str();
}

TraceScope::TraceScope(TraceRecorder& recorder, std::string name)
    : recorder_(&recorder), name_(std::move(name)) {
    begin_ = static_cast<std::uint64_t>(std::chrono::duration_cast<std::chrono::nanoseconds>(
        std::chrono::steady_clock::now().time_since_epoch()).count());
}

TraceScope::~TraceScope() {
    const auto end = static_cast<std::uint64_t>(std::chrono::duration_cast<std::chrono::nanoseconds>(
        std::chrono::steady_clock::now().time_since_epoch()).count());
    if (recorder_) recorder_->add(std::move(name_), begin_, end, std::this_thread::get_id());
}
}
