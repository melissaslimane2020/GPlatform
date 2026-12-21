#pragma once
#include "EventMiddleware.hpp"
#include <mutex>
#include <vector>

namespace GPlatform::Events {
class EventMiddlewarePipeline final {
public:
    void Add(EventMiddlewareDescriptor descriptor, EventMiddlewareHandler middleware);
    void Add(EventMiddlewareDescriptor descriptor, EventMiddleware middleware);
    // Compatibility adapter: legacy callbacks are untrusted, Internal-only,
    // BeforeDelivery middleware and cannot short-circuit or rewrite results.
    void Add(EventMiddleware middleware);
    // Atomically replace an installed implementation with a strictly newer version.
    void Replace(EventMiddlewareDescriptor descriptor, EventMiddlewareHandler middleware);
    void Replace(EventMiddlewareDescriptor descriptor, EventMiddleware middleware);
    void Clear();
    EventResult Execute(EventMiddlewarePhase phase, const EventContext& context, const EventNext& terminal) const;
    EventResult Execute(const EventContext& context, const EventNext& terminal) const {
        return Execute(EventMiddlewarePhase::BeforeDelivery, context, terminal);
    }
    std::vector<EventMiddlewareDescriptor> Descriptors() const;
private:
    struct Stage { EventMiddlewareDescriptor descriptor; EventMiddlewareHandler middleware; };
    mutable std::mutex mutex_;
    std::vector<Stage> stages_;
};
}
