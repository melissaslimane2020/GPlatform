#include "GPlatformAndroidDiagnostics.hpp"

#include <android/log.h>

#include <algorithm>
#include <array>
#include <cstdio>
#include <cstring>
#include <functional>
#include <mutex>
#include <thread>

namespace GPlatform::Android::Diagnostics {
namespace {
constexpr char kTag[] = "GPlatform/AndroidHost";
constexpr std::size_t kCorrelationCapacity = 65;
std::array<char, kCorrelationCapacity> gCorrelationId{
    'u', 'n', 's', 'e', 't'
};
std::mutex gCorrelationMutex;

int AndroidPriority(Severity severity) noexcept {
    switch (severity) {
    case Severity::Verbose: return ANDROID_LOG_VERBOSE;
    case Severity::Debug: return ANDROID_LOG_DEBUG;
    case Severity::Info: return ANDROID_LOG_INFO;
    case Severity::Warning: return ANDROID_LOG_WARN;
    case Severity::Error: return ANDROID_LOG_ERROR;
    case Severity::Fatal: return ANDROID_LOG_FATAL;
    }
    return ANDROID_LOG_ERROR;
}
const char* SeverityName(Severity severity) noexcept {
    switch (severity) {
    case Severity::Verbose: return "VERBOSE";
    case Severity::Debug: return "DEBUG";
    case Severity::Info: return "INFO";
    case Severity::Warning: return "WARN";
    case Severity::Error: return "ERROR";
    case Severity::Fatal: return "FATAL";
    }
    return "ERROR";
}
const char* SubsystemName(Subsystem subsystem) noexcept {
    switch (subsystem) {
    case Subsystem::AndroidHost: return "AndroidHost";
    case Subsystem::Runtime: return "Runtime";
    case Subsystem::Renderer: return "Renderer";
    case Subsystem::Assets: return "Assets";
    case Subsystem::Audio: return "Audio";
    case Subsystem::Exporter: return "Exporter";
    }
    return "Unknown";
}
} // namespace

void SetCorrelationId(std::string_view id) noexcept {
    std::lock_guard lock(gCorrelationMutex);
    gCorrelationId.fill('\0');
    const auto count = std::min(id.size(), kCorrelationCapacity - 1);
    if (count != 0) {
        std::memcpy(gCorrelationId.data(), id.data(), count);
    } else {
        constexpr char unset[] = "unset";
        std::memcpy(gCorrelationId.data(), unset, sizeof(unset));
    }
}

void Write(Severity severity, Subsystem subsystem, std::string_view event,
           std::string_view detail) noexcept {
    // This formatter is intentionally bounded. Call only from lifecycle and
    // other control-plane paths, never from audio/render real-time callbacks.
    std::array<char, 1024> line{};
    std::array<char, kCorrelationCapacity> correlation{};
    {
        std::lock_guard lock(gCorrelationMutex);
        correlation = gCorrelationId;
    }
    const auto thread = std::hash<std::thread::id>{}(std::this_thread::get_id());
    const auto eventLength = std::min<std::size_t>(event.size(), 160);
    const auto detailLength = std::min<std::size_t>(detail.size(), 560);
    std::snprintf(line.data(), line.size(),
                  "severity=%s subsystem=%s correlation_id=%s thread=%zx event=%.*s detail=%.*s",
                  SeverityName(severity), SubsystemName(subsystem), correlation.data(), thread,
                  static_cast<int>(eventLength), event.data(),
                  static_cast<int>(detailLength), detail.data());
    __android_log_write(AndroidPriority(severity), kTag, line.data());
}
} // namespace GPlatform::Android::Diagnostics
