#pragma once
#include "EventContext.hpp"
#include "EventResult.hpp"
#include <chrono>
#include <cstdint>
#include <functional>
#include <string>
#include <utility>

namespace GPlatform::Events {
using EventNext = std::function<EventResult()>;
using EventMiddleware = std::function<EventResult(const EventContext&, const EventNext&)>;

class EventMiddlewarePipeline;
struct EventMiddlewareExecutionContext {
    std::chrono::steady_clock::time_point startedAt{};
    std::chrono::milliseconds budget{};
    EventMiddlewareExecutionContext(std::chrono::steady_clock::time_point started,
        std::chrono::milliseconds timeout) noexcept : startedAt(started), budget(timeout) {}
    bool DeadlineExceeded() const noexcept {
        const auto elapsed = std::chrono::steady_clock::now() - startedAt;
        const auto active = elapsed > excludedDownstream_ ? elapsed - excludedDownstream_ :
            std::chrono::steady_clock::duration::zero();
        return active >= budget;
    }
    std::chrono::milliseconds Remaining() const noexcept {
        const auto elapsed = std::chrono::steady_clock::now() - startedAt;
        const auto active = elapsed > excludedDownstream_ ? elapsed - excludedDownstream_ :
            std::chrono::steady_clock::duration::zero();
        if (active >= budget) return std::chrono::milliseconds::zero();
        const auto remaining = budget - active;
        const auto rounded = std::chrono::duration_cast<std::chrono::milliseconds>(remaining);
        return rounded.count() == 0 ? std::chrono::milliseconds(1) : rounded;
    }
private:
    mutable std::chrono::steady_clock::duration excludedDownstream_{};
    void ExcludeDownstream(std::chrono::steady_clock::duration duration) const noexcept {
        excludedDownstream_ += duration;
    }
    friend class EventMiddlewarePipeline;
};
using EventMiddlewareHandler = std::function<EventResult(
    const EventContext&, const EventNext&, const EventMiddlewareExecutionContext&)>;

enum class EventMiddlewarePhase : std::uint8_t {
    BeforeStorage = 0,
    AfterStorage = 1,
    BeforeDelivery = 2
};

enum class EventMiddlewareCapability : std::uint32_t {
    None = 0,
    ReadContext = 1u << 0,
    ReadConfidentialMetadata = 1u << 1,
    ShortCircuit = 1u << 2,
    OverrideResult = 1u << 3
};

constexpr EventMiddlewareCapability operator|(EventMiddlewareCapability a, EventMiddlewareCapability b) noexcept {
    return static_cast<EventMiddlewareCapability>(static_cast<std::uint32_t>(a) | static_cast<std::uint32_t>(b));
}
constexpr EventMiddlewareCapability operator&(EventMiddlewareCapability a, EventMiddlewareCapability b) noexcept {
    return static_cast<EventMiddlewareCapability>(static_cast<std::uint32_t>(a) & static_cast<std::uint32_t>(b));
}
constexpr bool HasCapability(EventMiddlewareCapability value, EventMiddlewareCapability required) noexcept {
    return (value & required) == required;
}

struct EventMiddlewareDescriptor {
    std::string identity;
    std::uint32_t versionMajor = 1;
    std::uint32_t versionMinor = 0;
    std::uint32_t versionPatch = 0;
    EventMiddlewarePhase phase = EventMiddlewarePhase::BeforeDelivery;
    EventMiddlewareCapability capabilities = EventMiddlewareCapability::ReadContext;
    DataClassification maximumClassification = DataClassification::Internal;
    std::chrono::milliseconds timeout{100};

    bool Valid(std::string& error) const {
        if (identity.empty() || identity.size() > 256 || identity.find('\0') != std::string::npos) {
            error = "Middleware identity must be a non-empty stable identifier of at most 256 bytes";
            return false;
        }
        if ((versionMajor == 0 && versionMinor == 0 && versionPatch == 0) || static_cast<unsigned>(phase) > static_cast<unsigned>(EventMiddlewarePhase::BeforeDelivery)) {
            error = "Middleware version and phase are invalid";
            return false;
        }
        if (!HasCapability(capabilities, EventMiddlewareCapability::ReadContext)) {
            error = "Middleware must explicitly declare ReadContext capability";
            return false;
        }
        if (static_cast<unsigned>(maximumClassification) > static_cast<unsigned>(DataClassification::Restricted)) {
            error = "Middleware maximum classification is invalid";
            return false;
        }
        if (timeout.count() <= 0) {
            error = "Middleware timeout must be positive";
            return false;
        }
        return true;
    }
};
}
