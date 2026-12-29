#include <GPlatform/Events/EventBus.hpp>

#include <atomic>
#include <cassert>
#include <chrono>
#include <future>
#include <stdexcept>
#include <mutex>
#include <thread>
#include <vector>

using namespace GPlatform::Events;
using namespace std::chrono_literals;

struct OrderedEvent { int value = 0; };
struct ReentrantEvent { int depth = 0; };
struct ConcurrentEvent { int value = 1; };
struct ShutdownEvent {};
struct SharedQuotaA{};struct SharedQuotaB{};struct SharedQuotaC{};

int main() {
    {
        EventBus bus;bus.Router().SetAllowUnregisteredLocal(true);
        std::vector<int> order;
        auto normal = bus.Subscribe<OrderedEvent>(
            [&](const OrderedEvent&) { order.push_back(4); });
        auto highFirst = bus.Subscribe<OrderedEvent>(
            [&](const OrderedEvent&) { order.push_back(2); },
            {EventPriority::High, false});
        auto critical = bus.Subscribe<OrderedEvent>(
            [&](const OrderedEvent&) { order.push_back(1); },
            {EventPriority::Critical, false});
        auto highSecond = bus.Subscribe<OrderedEvent>(
            [&](const OrderedEvent&) { order.push_back(3); },
            {EventPriority::High, false});

        const auto result = bus.Publish(OrderedEvent{});
        assert(result.status == EventStatus::Delivered);
        assert(result.delivered == 4);
        assert((order == std::vector<int>{1, 2, 3, 4}));
    }

    {
        EventBus bus;bus.Router().SetAllowUnregisteredLocal(true);
        int calls = 0;
        auto original = bus.Subscribe<OrderedEvent>(
            [&](const OrderedEvent&) { ++calls; });
        assert(original.IsActive());

        EventSubscription moved(std::move(original));
        assert(!original.IsActive());
        assert(moved.IsActive());
        moved.Reset();
        moved.Reset();
        assert(!moved.IsActive());
        assert(bus.Publish(OrderedEvent{}).status == EventStatus::NoSubscribers);
        assert(calls == 0);

        auto first = bus.Subscribe<OrderedEvent>(
            [&](const OrderedEvent&) { ++calls; });
        auto replacement = bus.Subscribe<OrderedEvent>(
            [&](const OrderedEvent&) { calls += 10; });
        first = std::move(replacement);
        assert(!replacement.IsActive());
        assert(first.IsActive());
        bus.Publish(OrderedEvent{});
        assert(calls == 10);
        first.Reset();

        {
            auto scoped = bus.Subscribe<OrderedEvent>(
                [&](const OrderedEvent&) { ++calls; });
            assert(scoped.IsActive());
        }
        assert(bus.Publish(OrderedEvent{}).status == EventStatus::NoSubscribers);
        assert(calls == 10);
    }

    {
        EventBus bus;bus.Router().SetAllowUnregisteredLocal(true);
        std::atomic<bool> callbackEntered{false};
        std::atomic<bool> allowCallbackReturn{false};
        std::atomic<bool> callbackReturned{false};
        auto subscription = bus.Subscribe<OrderedEvent>(
            [&](const OrderedEvent&) {
                callbackEntered.store(true, std::memory_order_release);
                while (!allowCallbackReturn.load(std::memory_order_acquire)) {
                    std::this_thread::yield();
                }
                callbackReturned.store(true, std::memory_order_release);
            });

        std::thread publisher([&] { (void)bus.Publish(OrderedEvent{}); });
        while (!callbackEntered.load(std::memory_order_acquire)) {
            std::this_thread::yield();
        }

        // Reset closes admission immediately without waiting for user code
        // that was already admitted by an earlier publication.
        assert(!subscription.WaitForIdle(1ms));
        subscription.Reset();
        assert(!subscription.IsActive());
        assert(!callbackReturned.load(std::memory_order_acquire));
        allowCallbackReturn.store(true, std::memory_order_release);
        publisher.join();
        assert(callbackReturned.load(std::memory_order_acquire));
        assert(bus.Publish(OrderedEvent{}).status == EventStatus::NoSubscribers);
    }

    {
        EventBus bus;bus.Router().SetAllowUnregisteredLocal(true);
        EventSubscription* self=nullptr;bool selfWaitResult=true;
        auto subscription=bus.Subscribe<OrderedEvent>([&](const OrderedEvent&){selfWaitResult=self->ResetAndWait(10ms);});
        self=&subscription;assert(bus.Publish(OrderedEvent{}).status==EventStatus::Delivered);
        assert(!selfWaitResult&&!subscription.IsActive());
    }

    {
        EventBus bus;bus.Router().SetAllowUnregisteredLocal(true);
        int calls=0;
        auto subscription=bus.Subscribe<OrderedEvent>([&](const OrderedEvent&){++calls;});
        assert(subscription.Pause());
        assert(bus.Publish(OrderedEvent{}).status==EventStatus::NoSubscribers);
        assert(calls==0);
        assert(subscription.Resume());
        assert(bus.Publish(OrderedEvent{}).delivered==1);
        assert(calls==1);
        assert(subscription.WaitForIdle(100ms));
        assert(subscription.ResetAndWait(100ms));
        assert(!subscription.IsActive());
        assert(bus.Publish(OrderedEvent{}).status==EventStatus::NoSubscribers);
    }

    {
        EventBus bus;bus.Router().SetAllowUnregisteredLocal(true);
        std::atomic<bool>entered{false},release{false};
        EventSubscriptionOptions shared;shared.consumerId="shared-consumer";shared.tenantId="tenant-a";shared.maxInFlight=1;shared.maxPendingDeliveries=1;shared.admissionTimeout=std::chrono::seconds(2);
        auto a=bus.Subscribe<SharedQuotaA>([&](const SharedQuotaA&){entered.store(true,std::memory_order_release);while(!release.load(std::memory_order_acquire))std::this_thread::yield();},shared);
        auto b=bus.Subscribe<SharedQuotaB>([](const SharedQuotaB&){},shared);
        auto c=bus.Subscribe<SharedQuotaC>([](const SharedQuotaC&){},shared);
        std::thread first([&]{(void)bus.Publish(SharedQuotaA{});});
        while(!entered.load(std::memory_order_acquire))std::this_thread::yield();
        std::thread second([&]{(void)bus.Publish(SharedQuotaB{});});
        EventConsumerMetricsSnapshot metrics;
        for(int i=0;i<1000;++i){metrics=bus.ConsumerMetrics("shared-consumer","tenant-a");if(metrics.pending==1)break;std::this_thread::sleep_for(std::chrono::milliseconds(1));}
        assert(metrics.inFlight==1&&metrics.pending==1);
        auto rejected=bus.Publish(SharedQuotaC{});
        metrics=bus.ConsumerMetrics("shared-consumer","tenant-a");
        assert(rejected.status==EventStatus::ConsumerOverloaded&&metrics.admissionRejected>=1&&metrics.pending==1);
        release.store(true,std::memory_order_release);first.join();second.join();
        assert(bus.Publish(SharedQuotaC{}).delivered==1);
        metrics=bus.ConsumerMetrics("shared-consumer","tenant-a");
        assert(metrics.delivered>=3&&metrics.inFlight==0&&metrics.pending==0);
        auto conflicting=shared;conflicting.maxInFlight=2;bool rejectedQuota=false;
        try{auto invalid=bus.Subscribe<SharedQuotaC>([](const SharedQuotaC&){},conflicting);(void)invalid;}catch(const std::invalid_argument&){rejectedQuota=true;}
        assert(rejectedQuota);
    }


    // Regression: ShutdownFor must report TimedOut while an admitted callback is
    // held, and a later call must finish only after that callback is released.
    for (int repetition = 0; repetition < 16; ++repetition) {
        EventBus bus;
        bus.Router().SetAllowUnregisteredLocal(true);
        std::promise<void> enteredPromise;
        std::promise<void> releasePromise;
        auto entered = enteredPromise.get_future();
        auto release = releasePromise.get_future().share();
        auto subscription = bus.Subscribe<ShutdownEvent>([&](const ShutdownEvent&) {
            enteredPromise.set_value();
            release.wait();
        });
        assert(bus.PublishAsync(ShutdownEvent{}).status == EventStatus::AcceptedQueued);
        assert(entered.wait_for(2s) == std::future_status::ready);
        const auto started = std::chrono::steady_clock::now();
        assert(bus.ShutdownForStatus(10ms, true) == EventShutdownStatus::TimedOut);
        assert(std::chrono::steady_clock::now() - started < 1s);
        assert(bus.Snapshot().state == EventBusState::Stopping);
        releasePromise.set_value();
        assert(bus.ShutdownForStatus(2s, true) == EventShutdownStatus::Stopped);
        assert(bus.Snapshot().state == EventBusState::Stopped);
        (void)subscription;
    }

    return 0;
}
