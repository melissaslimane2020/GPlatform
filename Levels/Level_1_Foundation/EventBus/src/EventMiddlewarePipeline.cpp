#include "GPlatform/Events/EventMiddlewarePipeline.hpp"
#include <algorithm>
#include <atomic>
#include <chrono>
#include <iterator>
#include <stdexcept>
#include <tuple>
#include <utility>

namespace GPlatform::Events {
namespace {
bool SameResult(const EventResult& a, const EventResult& b) noexcept {
    return a.status == b.status && a.delivered == b.delivered &&
           a.message == b.message && a.sequence == b.sequence;
}
}

void EventMiddlewarePipeline::Add(EventMiddlewareDescriptor descriptor, EventMiddlewareHandler middleware) {
    if (!middleware) throw std::invalid_argument("Empty middleware");
    std::string error;
    if (!descriptor.Valid(error)) throw std::invalid_argument(error);
    std::scoped_lock lock(mutex_);
    if (!stages_.empty() && static_cast<unsigned>(descriptor.phase) <
        static_cast<unsigned>(stages_.back().descriptor.phase)) {
        throw std::invalid_argument("Middleware phases must be registered in BeforeStorage, AfterStorage, BeforeDelivery order");
    }
    const auto duplicate = std::find_if(stages_.begin(), stages_.end(), [&](const Stage& stage) {
        return stage.descriptor.identity == descriptor.identity;
    });
    if (duplicate != stages_.end()) {
        throw std::invalid_argument("Middleware identity is already registered; use Replace with a strictly newer version");
    }
    stages_.push_back({std::move(descriptor), std::move(middleware)});
}

void EventMiddlewarePipeline::Add(EventMiddlewareDescriptor descriptor, EventMiddleware middleware) {
    if (!middleware) throw std::invalid_argument("Empty middleware");
    Add(std::move(descriptor),
        [middleware = std::move(middleware)](const EventContext& context, const EventNext& next,
            const EventMiddlewareExecutionContext&) {
            return middleware(context, next);
        });
}

void EventMiddlewarePipeline::Replace(EventMiddlewareDescriptor descriptor, EventMiddlewareHandler middleware) {
    if (!middleware) throw std::invalid_argument("Empty middleware");
    std::string error;
    if (!descriptor.Valid(error)) throw std::invalid_argument(error);
    std::scoped_lock lock(mutex_);
    const auto current = std::find_if(stages_.begin(), stages_.end(), [&](const Stage& stage) {
        return stage.descriptor.identity == descriptor.identity;
    });
    if (current == stages_.end()) throw std::invalid_argument("Middleware identity is not registered");
    const auto oldVersion = std::tuple{current->descriptor.versionMajor, current->descriptor.versionMinor, current->descriptor.versionPatch};
    const auto newVersion = std::tuple{descriptor.versionMajor, descriptor.versionMinor, descriptor.versionPatch};
    if (newVersion <= oldVersion) throw std::invalid_argument("Middleware replacement version must increase monotonically");
    if (current != stages_.begin() &&
        static_cast<unsigned>(std::prev(current)->descriptor.phase) > static_cast<unsigned>(descriptor.phase))
        throw std::invalid_argument("Replacement would violate middleware phase ordering");
    const auto following = std::next(current);
    if (following != stages_.end() &&
        static_cast<unsigned>(descriptor.phase) > static_cast<unsigned>(following->descriptor.phase))
        throw std::invalid_argument("Replacement would violate middleware phase ordering");
    current->descriptor = std::move(descriptor);
    current->middleware = std::move(middleware);
}

void EventMiddlewarePipeline::Replace(EventMiddlewareDescriptor descriptor, EventMiddleware middleware) {
    if (!middleware) throw std::invalid_argument("Empty middleware");
    Replace(std::move(descriptor),
        [middleware = std::move(middleware)](const EventContext& context, const EventNext& next,
            const EventMiddlewareExecutionContext&) {
            return middleware(context, next);
        });
}

void EventMiddlewarePipeline::Add(EventMiddleware middleware) {
    static std::atomic<std::uint64_t> nextLegacyId{1};
    EventMiddlewareDescriptor descriptor;
    descriptor.identity = "legacy.callback." + std::to_string(nextLegacyId.fetch_add(1, std::memory_order_relaxed));
    descriptor.phase = EventMiddlewarePhase::BeforeDelivery;
    descriptor.capabilities = EventMiddlewareCapability::ReadContext;
    descriptor.maximumClassification = DataClassification::Internal;
    Add(std::move(descriptor), std::move(middleware));
}

void EventMiddlewarePipeline::Clear() {
    std::scoped_lock lock(mutex_);
    stages_.clear();
}

std::vector<EventMiddlewareDescriptor> EventMiddlewarePipeline::Descriptors() const {
    std::scoped_lock lock(mutex_);
    std::vector<EventMiddlewareDescriptor> result;
    result.reserve(stages_.size());
    for (const auto& stage : stages_) result.push_back(stage.descriptor);
    return result;
}

EventResult EventMiddlewarePipeline::Execute(
    EventMiddlewarePhase phase, const EventContext& context, const EventNext& terminal) const {
    std::vector<Stage> selected;
    {
        std::scoped_lock lock(mutex_);
        for (const auto& stage : stages_)
            if (stage.descriptor.phase == phase) selected.push_back(stage);
    }

    if (!terminal) return EventResult::Failure(EventStatus::MiddlewareRejected, "Middleware pipeline requires a terminal handler");
    EventNext next = terminal;
    for (auto it = selected.rbegin(); it != selected.rend(); ++it) {
        const auto stage = *it;
        const auto downstream = next;
        next = [stage, downstream, &context]() -> EventResult {
            const auto& descriptor = stage.descriptor;
            if (static_cast<unsigned>(context.classification) >
                static_cast<unsigned>(descriptor.maximumClassification)) {
                return EventResult::Failure(EventStatus::Unauthorized,
                    "Middleware '" + descriptor.identity + "' is not cleared for this event classification");
            }
            if (context.classification >= DataClassification::Confidential &&
                !HasCapability(descriptor.capabilities, EventMiddlewareCapability::ReadConfidentialMetadata)) {
                return EventResult::Failure(EventStatus::Unauthorized,
                    "Middleware '" + descriptor.identity + "' lacks ReadConfidentialMetadata capability");
            }

            const auto started = std::chrono::steady_clock::now();
            const EventMiddlewareExecutionContext execution{started, descriptor.timeout};
            bool calledNext = false;
            bool calledNextMoreThanOnce = false;
            EventResult downstreamResult{};
            std::chrono::steady_clock::duration downstreamElapsed{};
            const EventNext guardedNext = [&]() -> EventResult {
                if (calledNext) {
                    calledNextMoreThanOnce = true;
                    return EventResult::Failure(EventStatus::MiddlewareRejected, "Middleware invoked next more than once");
                }
                calledNext = true;
                const auto downstreamStarted = std::chrono::steady_clock::now();
                downstreamResult = downstream();
                downstreamElapsed = std::chrono::steady_clock::now() - downstreamStarted;
                execution.ExcludeDownstream(downstreamElapsed);
                return downstreamResult;
            };

            EventResult result;
            try {
                result = stage.middleware(context, guardedNext, execution);
            } catch (const std::exception& error) {
                return EventResult::Failure(EventStatus::MiddlewareRejected,
                    "Middleware '" + descriptor.identity + "' threw: " + error.what());
            } catch (...) {
                return EventResult::Failure(EventStatus::MiddlewareRejected,
                    "Middleware '" + descriptor.identity + "' threw an unknown exception");
            }
            if (execution.DeadlineExceeded()) {
                return EventResult::Failure(EventStatus::MiddlewareRejected,
                    "Middleware '" + descriptor.identity + "' exceeded its execution budget");
            }
            if (calledNextMoreThanOnce) {
                return EventResult::Failure(EventStatus::MiddlewareRejected,
                    "Middleware '" + descriptor.identity + "' invoked next more than once");
            }
            if (!calledNext && !HasCapability(descriptor.capabilities, EventMiddlewareCapability::ShortCircuit)) {
                return EventResult::Failure(EventStatus::MiddlewareRejected,
                    "Middleware '" + descriptor.identity + "' short-circuited without capability");
            }
            if (!calledNext && result.Accepted()) {
                return EventResult::Failure(EventStatus::MiddlewareRejected,
                    "Middleware '" + descriptor.identity + "' cannot claim acceptance while short-circuiting");
            }
            if (calledNext && !SameResult(result, downstreamResult) &&
                !HasCapability(descriptor.capabilities, EventMiddlewareCapability::OverrideResult)) {
                return EventResult::Failure(EventStatus::MiddlewareRejected,
                    "Middleware '" + descriptor.identity + "' changed the downstream result without capability");
            }
            return result;
        };
    }
    return next ? next() : EventResult::Failure(EventStatus::MiddlewareRejected, "Middleware pipeline has no terminal handler");
}
}
