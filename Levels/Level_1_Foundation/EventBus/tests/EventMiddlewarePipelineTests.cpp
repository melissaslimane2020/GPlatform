#include <GPlatform/Events/EventMiddlewarePipeline.hpp>
#include <cassert>
#include <atomic>
#include <chrono>
#include <stdexcept>
#include <string>
#include <thread>
#include <vector>

using namespace GPlatform::Events;

static EventMiddlewareDescriptor Descriptor(
    std::string id, EventMiddlewarePhase phase,
    EventMiddlewareCapability capabilities = EventMiddlewareCapability::ReadContext,
    DataClassification maximum = DataClassification::Internal,
    std::chrono::milliseconds timeout = std::chrono::milliseconds(100)) {
    EventMiddlewareDescriptor d;
    d.identity = std::move(id);
    d.versionMajor = 1;
    d.versionMinor = 2;
    d.versionPatch = 3;
    d.phase = phase;
    d.capabilities = capabilities;
    d.maximumClassification = maximum;
    d.timeout = timeout;
    return d;
}

int main() {
    EventContext context;
    context.eventType = "tests.middleware";
    EventMiddlewarePipeline pipeline;
    std::vector<int> order;
    const EventNext terminal = [&] {
        order.push_back(4);
        return EventResult{EventStatus::Delivered, 1, "delivered", 42};
    };

    pipeline.Add(Descriptor("test.before-store", EventMiddlewarePhase::BeforeStorage),
        [&](const EventContext&, const EventNext& next) { order.push_back(1); return next(); });
    pipeline.Add(Descriptor("test.after-store", EventMiddlewarePhase::AfterStorage),
        [&](const EventContext&, const EventNext& next) { order.push_back(2); return next(); });
    pipeline.Add(Descriptor("test.before-delivery", EventMiddlewarePhase::BeforeDelivery),
        [&](const EventContext&, const EventNext& next) { order.push_back(3); return next(); });

    assert(pipeline.Descriptors().size() == 3);
    assert(pipeline.Descriptors()[0].identity == "test.before-store");
    assert(pipeline.Descriptors()[0].versionMajor == 1);
    assert(pipeline.Descriptors()[0].versionMinor == 2);
    assert(pipeline.Descriptors()[0].versionPatch == 3);
    assert(pipeline.Execute(EventMiddlewarePhase::BeforeStorage, context, terminal).status == EventStatus::Delivered);
    assert((order == std::vector<int>{1, 4}));
    order.clear();
    assert(pipeline.Execute(EventMiddlewarePhase::AfterStorage, context, terminal).status == EventStatus::Delivered);
    assert((order == std::vector<int>{2, 4}));

    bool rejected = false;
    try {
        pipeline.Add(Descriptor("test.out-of-order", EventMiddlewarePhase::BeforeStorage),
            [](const EventContext&, const EventNext& next) { return next(); });
    } catch (const std::invalid_argument&) { rejected = true; }
    assert(rejected);

    rejected = false;
    try {
        pipeline.Add(Descriptor("test.before-delivery", EventMiddlewarePhase::BeforeDelivery),
            [](const EventContext&, const EventNext& next) { return next(); });
    } catch (const std::invalid_argument&) { rejected = true; }
    assert(rejected);

    EventMiddlewarePipeline untrusted;
    untrusted.Add(Descriptor("test.no-short-circuit", EventMiddlewarePhase::BeforeDelivery),
        [](const EventContext&, const EventNext&) {
            return EventResult{EventStatus::Delivered, 99, "forged", 9};
        });
    auto result = untrusted.Execute(EventMiddlewarePhase::BeforeDelivery, context, terminal);
    assert(result.status == EventStatus::MiddlewareRejected);

    EventMiddlewarePipeline authorizedShortCircuit;
    authorizedShortCircuit.Add(Descriptor("test.authorized-short-circuit", EventMiddlewarePhase::BeforeDelivery,
        EventMiddlewareCapability::ReadContext | EventMiddlewareCapability::ShortCircuit),
        [](const EventContext&, const EventNext&) {
            return EventResult::Failure(EventStatus::Rejected, "policy denied");
        });
    result = authorizedShortCircuit.Execute(EventMiddlewarePhase::BeforeDelivery, context, terminal);
    assert(result.status == EventStatus::Rejected);

    EventMiddlewarePipeline forgedShortCircuit;
    forgedShortCircuit.Add(Descriptor("test.forged-short-circuit", EventMiddlewarePhase::BeforeDelivery,
        EventMiddlewareCapability::ReadContext | EventMiddlewareCapability::ShortCircuit),
        [](const EventContext&, const EventNext&) { return EventResult{}; });
    result = forgedShortCircuit.Execute(EventMiddlewarePhase::BeforeDelivery, context, terminal);
    assert(result.status == EventStatus::MiddlewareRejected);

    EventMiddlewarePipeline resultTampering;
    resultTampering.Add(Descriptor("test.no-result-override", EventMiddlewarePhase::BeforeDelivery),
        [](const EventContext&, const EventNext& next) {
            (void)next();
            return EventResult{EventStatus::Delivered, 999, "forged", 999};
        });
    result = resultTampering.Execute(EventMiddlewarePhase::BeforeDelivery, context, terminal);
    assert(result.status == EventStatus::MiddlewareRejected);

    EventMiddlewarePipeline confidential;
    confidential.Add(Descriptor("test.internal-only", EventMiddlewarePhase::BeforeDelivery,
        EventMiddlewareCapability::ReadContext, DataClassification::Restricted),
        [](const EventContext&, const EventNext& next) { return next(); });
    context.classification = DataClassification::Confidential;
    result = confidential.Execute(EventMiddlewarePhase::BeforeDelivery, context, terminal);
    assert(result.status == EventStatus::Unauthorized);

    EventMiddlewarePipeline capabilityBoundary;
    capabilityBoundary.Add(Descriptor("test.no-confidential-capability", EventMiddlewarePhase::BeforeDelivery,
        EventMiddlewareCapability::ReadContext, DataClassification::Restricted),
        [](const EventContext&, const EventNext& next) { return next(); });
    context.classification = DataClassification::Restricted;
    result = capabilityBoundary.Execute(EventMiddlewarePhase::BeforeDelivery, context, terminal);
    assert(result.status == EventStatus::Unauthorized);

    EventMiddlewarePipeline authorizedConfidential;
    authorizedConfidential.Add(Descriptor("test.confidential-reader", EventMiddlewarePhase::BeforeDelivery,
        EventMiddlewareCapability::ReadContext | EventMiddlewareCapability::ReadConfidentialMetadata,
        DataClassification::Restricted),
        [](const EventContext&, const EventNext& next) { return next(); });
    assert(authorizedConfidential.Execute(EventMiddlewarePhase::BeforeDelivery, context, terminal).status == EventStatus::Delivered);

    EventMiddlewarePipeline classificationCeiling;
    classificationCeiling.Add(Descriptor("test.classification-ceiling", EventMiddlewarePhase::BeforeDelivery,
        EventMiddlewareCapability::ReadContext | EventMiddlewareCapability::ReadConfidentialMetadata,
        DataClassification::Internal),
        [](const EventContext&, const EventNext& next) { return next(); });
    context.classification = DataClassification::Confidential;
    result = classificationCeiling.Execute(EventMiddlewarePhase::BeforeDelivery, context, terminal);
    assert(result.status == EventStatus::Unauthorized);

    EventMiddlewarePipeline downstreamBudget;
    downstreamBudget.Add(Descriptor("test.downstream-not-counted", EventMiddlewarePhase::BeforeDelivery,
        EventMiddlewareCapability::ReadContext, DataClassification::Internal, std::chrono::milliseconds(1)),
        [](const EventContext&, const EventNext& next) { return next(); });
    context.classification = DataClassification::Internal;
    result = downstreamBudget.Execute(EventMiddlewarePhase::BeforeDelivery, context, [] {
        std::this_thread::sleep_for(std::chrono::milliseconds(5));
        return EventResult{EventStatus::Delivered, 1, "slow terminal", 1};
    });
    assert(result.status == EventStatus::Delivered);

    EventMiddlewarePipeline timeout;
    timeout.Add(Descriptor("test.timeout", EventMiddlewarePhase::BeforeDelivery,
        EventMiddlewareCapability::ReadContext, DataClassification::Internal, std::chrono::milliseconds(1)),
        [](const EventContext&, const EventNext&) {
            std::this_thread::sleep_for(std::chrono::milliseconds(5));
            return EventResult::Failure(EventStatus::MiddlewareRejected, "slow");
        });
    context.classification = DataClassification::Internal;
    result = timeout.Execute(EventMiddlewarePhase::BeforeDelivery, context, terminal);
    assert(result.status == EventStatus::MiddlewareRejected);
    assert(result.message.find("exceeded its execution budget") != std::string::npos);

    context.classification = DataClassification::Internal;
    EventMiddlewarePipeline duplicateContinuation;
    duplicateContinuation.Add(Descriptor("test.duplicate-next", EventMiddlewarePhase::BeforeDelivery),
        [](const EventContext&, const EventNext& next) {
            const auto first = next();
            (void)next();
            return first;
        });
    result = duplicateContinuation.Execute(EventMiddlewarePhase::BeforeDelivery, context, terminal);
    assert(result.status == EventStatus::MiddlewareRejected);

    EventMiddlewarePipeline authorizedOverride;
    authorizedOverride.Add(Descriptor("test.authorized-override", EventMiddlewarePhase::BeforeDelivery,
        EventMiddlewareCapability::ReadContext | EventMiddlewareCapability::OverrideResult),
        [](const EventContext&, const EventNext& next) {
            auto downstream = next();
            downstream.message = "authorized";
            return downstream;
        });
    result = authorizedOverride.Execute(EventMiddlewarePhase::BeforeDelivery, context, terminal);
    assert(result.status == EventStatus::Delivered && result.message == "authorized");

    EventMiddlewarePipeline upgrades;
    upgrades.Add(Descriptor("test.upgrade", EventMiddlewarePhase::BeforeDelivery),
        [](const EventContext&, const EventNext& next) { return next(); });
    auto upgraded = Descriptor("test.upgrade", EventMiddlewarePhase::BeforeDelivery);
    upgraded.versionMinor = 3;
    upgrades.Replace(upgraded, [](const EventContext&, const EventNext& next) { return next(); });
    assert(upgrades.Descriptors().front().versionMinor == 3);
    rejected = false;
    try {
        auto stale = Descriptor("test.upgrade", EventMiddlewarePhase::BeforeDelivery);
        upgrades.Replace(stale, [](const EventContext&, const EventNext& next) { return next(); });
    } catch (const std::invalid_argument&) { rejected = true; }
    assert(rejected);

    EventMiddlewarePipeline cooperativeDeadline;
    std::atomic<bool> deadlineObserved{false};
    cooperativeDeadline.Add(Descriptor("test.cooperative-deadline", EventMiddlewarePhase::BeforeDelivery,
        EventMiddlewareCapability::ReadContext, DataClassification::Internal, std::chrono::milliseconds(1)),
        [&](const EventContext&, const EventNext&, const EventMiddlewareExecutionContext& execution) {
            std::this_thread::sleep_for(std::chrono::milliseconds(5));
            deadlineObserved.store(execution.DeadlineExceeded(), std::memory_order_release);
            return EventResult::Failure(EventStatus::MiddlewareRejected, "cooperative timeout");
        });
    result = cooperativeDeadline.Execute(EventMiddlewarePhase::BeforeDelivery, context, terminal);
    assert(deadlineObserved.load(std::memory_order_acquire));
    assert(result.status == EventStatus::MiddlewareRejected);

    EventMiddlewarePipeline invalidDescriptor;
    rejected = false;
    try {
        auto invalid = Descriptor("", EventMiddlewarePhase::BeforeDelivery);
        invalidDescriptor.Add(std::move(invalid), [](const EventContext&, const EventNext& next) { return next(); });
    } catch (const std::invalid_argument&) { rejected = true; }
    assert(rejected);

    EventMiddlewarePipeline compatibility;
    compatibility.Add([](const EventContext&, const EventNext& next) { return next(); });
    assert(compatibility.Execute(context, terminal).status == EventStatus::Delivered);
    return 0;
}
