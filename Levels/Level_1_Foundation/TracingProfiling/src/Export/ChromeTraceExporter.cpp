#include "GPlatform/Diagnostics/Export/ChromeTraceExporter.hpp"

#include <chrono>
#include <functional>
#include <iomanip>
#include <sstream>
#include <string_view>

namespace GPlatform::Diagnostics {
namespace {
std::string EscapeJson(std::string_view value) {
    std::ostringstream escaped;
    escaped << std::hex << std::setfill('0');
    for (const unsigned char ch : value) {
        switch (ch) {
        case '"': escaped << "\\\""; break;
        case '\\': escaped << "\\\\"; break;
        case '\b': escaped << "\\b"; break;
        case '\f': escaped << "\\f"; break;
        case '\n': escaped << "\\n"; break;
        case '\r': escaped << "\\r"; break;
        case '\t': escaped << "\\t"; break;
        default:
            if (ch < 0x20) escaped << "\\u" << std::setw(4) << static_cast<unsigned int>(ch);
            else escaped << static_cast<char>(ch);
            break;
        }
    }
    return escaped.str();
}
}

bool ChromeTraceExporter::Export(const std::vector<Span>& spans,
    std::string& output, std::string& error) const {
    output.clear();
    error.clear();
    std::ostringstream json;
    json << "{\"displayTimeUnit\":\"ms\",\"traceEvents\":[";
    bool first = true;

    for (const auto& span : spans) {
        if (!span.IsEnded()) {
            error = "Chrome Trace export requires completed spans";
            return false;
        }
        if (!span.context.Valid()) {
            error = "Chrome Trace export encountered an invalid trace/span identity";
            return false;
        }
        if (span.end < span.start) {
            error = "Chrome Trace export encountered a negative span duration";
            return false;
        }

        const auto startNs = std::chrono::duration_cast<std::chrono::nanoseconds>(
            span.start.time_since_epoch()).count();
        const auto durationNs = std::chrono::duration_cast<std::chrono::nanoseconds>(
            span.end - span.start).count();
        const auto threadId = static_cast<std::uint64_t>(
            std::hash<std::thread::id>{}(span.threadId));

        if (!first) json << ',';
        first = false;
        json << "{\"name\":\"" << EscapeJson(span.name)
             << "\",\"cat\":\"gplatform\",\"ph\":\"X\",\"ts\":"
             << std::setprecision(17) << (static_cast<double>(startNs) / 1000.0)
             << ",\"dur\":" << (static_cast<double>(durationNs) / 1000.0)
             << ",\"pid\":1,\"tid\":" << threadId
             << ",\"args\":{\"trace_id\":\"" << EscapeJson(span.context.traceId.value)
             << "\",\"span_id\":\"" << EscapeJson(span.context.spanId)
             << "\",\"parent_span_id\":\"" << EscapeJson(span.context.parentSpanId)
             << "\"}}";
    }

    json << "]}";
    output = json.str();
    return true;
}

} // namespace GPlatform::Diagnostics
