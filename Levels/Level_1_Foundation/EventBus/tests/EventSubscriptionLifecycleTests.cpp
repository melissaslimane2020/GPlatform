#include <GPlatform/Events/EventBus.hpp>

#include <atomic>
#include <cassert>
#include <chrono>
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
struct SharedQuotaA{};struct SharedQuotaB{};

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
        auto subscription=bus.Subscribe<OrderedEvent>([&](const OrderedEvent&){
            entered.store(true,std::memory_order_release);
            while(!release.load(std::memory_order_acquire))std::this_thread::yield();
        });
        std::thread publisher([&]{(void)bus.Publish(OrderedEvent{});});
        while(!entered.load(std::memory_order_acquire))std::this_thread::yield();
        std::atomic<bool>waitFinished{false};
        std::thread waiter([&]{assert(subscription.ResetAndWait(2s));waitFinished.store(true,std::memory_order_release);});
        std::this_thread::sleep_for(20ms);
        assert(!waitFinished.load(std::memory_order_acquire));
        release.store(true,std::memory_order_release);
        waiter.join();publisher.join();
        assert(waitFinished.load(std::memory_order_acquire));
    }

    {
        EventBus bus;bus.Router().SetAllowUnregisteredLocal(true);
        EventSubscription subscription;
        bool selfWaitResult=true;
        subscription=bus.Subscribe<OrderedEvent>([&](const OrderedEvent&){selfWaitResult=subscription.ResetAndWait(100ms);});
        (void)bus.Publish(OrderedEvent{});
        assert(!selfWaitResult);
        assert(!subscription.IsActive());
    }

    {
        EventBus bus;bus.Router().SetAllowUnregisteredLocal(true);
        std::atomic<int>calls{0};
        std::atomic<bool>firstEntered{false},releaseFirst{false};
        std::mutex orderMutex;std::vector<int>order;
        EventSubscriptionOptions options;
        options.consumerId="slow-consumer";options.maxInFlight=1;
        options.maxPendingDeliveries=2;
        options.admissionTimeout=2s;
        options.slowCallbackThreshold=1ms;
        auto subscription=bus.Subscribe<ConcurrentEvent>([&](const ConcurrentEvent&event){
            const int n=calls.fetch_add(1);
            if(n==0){firstEntered.store(true,std::memory_order_release);while(!releaseFirst.load(std::memory_order_acquire))std::this_thread::yield();}
            else{std::scoped_lock lock(orderMutex);order.push_back(event.value);}
        },options);
        std::thread first([&]{(void)bus.Publish(ConcurrentEvent{1});});
        while(!firstEntered.load(std::memory_order_acquire))std::this_thread::yield();
        std::atomic<bool>secondDone{false},thirdDone{false};
        std::thread second([&]{auto result=bus.Publish(ConcurrentEvent{2});assert(result.delivered==1);secondDone.store(true,std::memory_order_release);});
        std::this_thread::sleep_for(20ms);
        std::thread third([&]{auto result=bus.Publish(ConcurrentEvent{3});assert(result.delivered==1);thirdDone.store(true,std::memory_order_release);});
        std::this_thread::sleep_for(20ms);
        assert(!secondDone.load(std::memory_order_acquire)&&!thirdDone.load(std::memory_order_acquire));
        releaseFirst.store(true,std::memory_order_release);
        first.join();second.join();third.join();
        assert(calls.load()==3);
        assert((order==std::vector<int>{2,3}));
        assert(bus.Metrics().slowCallbacks>=1);assert(bus.ConsumerMetrics("slow-consumer").slowCallbacks>=1);
    }

    {
        EventBus bus;bus.Router().SetAllowUnregisteredLocal(true);
        int attempts=0;
        EventSubscriptionOptions options;
        options.retryPolicy=EventRetryPolicy{2,0ms,0ms,1.0,0.0};
        auto subscription=bus.Subscribe<ConcurrentEvent>([&](const ConcurrentEvent&){
            if(++attempts==1)throw std::runtime_error("transient consumer failure");
        },options);
        auto result=bus.Publish(ConcurrentEvent{});
        assert(result.status==EventStatus::Delivered&&result.delivered==1);
        assert(attempts==2&&bus.Metrics().failed==1);
    }

    {
        EventBus bus;bus.Router().SetAllowUnregisteredLocal(true);
        std::atomic<bool>entered{false},release{false};
        EventSubscriptionOptions options;options.maxInFlight=1;
        auto subscription=bus.Subscribe<ConcurrentEvent>([&](const ConcurrentEvent&){
            entered.store(true,std::memory_order_release);while(!release.load(std::memory_order_acquire))std::this_thread::yield();
        },options);
        std::thread first([&]{(void)bus.Publish(ConcurrentEvent{});});
        while(!entered.load(std::memory_order_acquire))std::this_thread::yield();
        auto rejected=bus.Publish(ConcurrentEvent{});
        assert(rejected.delivered==0);
        assert(bus.Metrics().consumerAdmissionRejected>=1);
        release.store(true,std::memory_order_release);first.join();
    }

    {
        EventBus bus;bus.Router().SetAllowUnregisteredLocal(true);
        EventSubscription outer;
        bool nestedWaitResult=true;
        auto inner=bus.Subscribe<ConcurrentEvent>([&](const ConcurrentEvent&){nestedWaitResult=outer.ResetAndWait(100ms);});
        outer=bus.Subscribe<OrderedEvent>([&](const OrderedEvent&){(void)bus.Publish(ConcurrentEvent{});});
        (void)bus.Publish(OrderedEvent{});
        assert(!nestedWaitResult&&!outer.IsActive());
    }

    {
        EventBus bus;bus.Router().SetAllowUnregisteredLocal(true);
        std::atomic<int> onceCalls{0};
        auto once = bus.Subscribe<ConcurrentEvent>(
            [&](const ConcurrentEvent&) { onceCalls.fetch_add(1); },
            {EventPriority::Normal, true});

        std::vector<std::thread> publishers;
        for (int i = 0; i < 8; ++i) {
            publishers.emplace_back([&] {
                for (int n = 0; n < 250; ++n) {
                    (void)bus.Publish(ConcurrentEvent{});
                }
            });
        }
        for (auto& publisher : publishers) {
            publisher.join();
        }
        assert(onceCalls.load() == 1);
        assert(!once.IsActive());
    }

    {
        EventBus bus;bus.Router().SetAllowUnregisteredLocal(true);
        std::vector<int> calls;
        EventSubscription late;
        auto first = bus.Subscribe<ReentrantEvent>(
            [&](const ReentrantEvent& event) {
                calls.push_back(event.depth == 0 ? 10 : 11);
                if (event.depth == 0) {
                    late = bus.Subscribe<ReentrantEvent>(
                        [&](const ReentrantEvent&) { calls.push_back(20); });
                    (void)bus.Publish(ReentrantEvent{1});
                }
            });

        const auto result = bus.Publish(ReentrantEvent{});
        assert(result.delivered == 1);
        // The outer dispatch uses its original snapshot. The nested dispatch
        // observes the subscription created by the first callback.
        assert((calls == std::vector<int>{10, 11, 20}));
    }

    {
        EventBus bus;bus.Router().SetAllowUnregisteredLocal(true);
        int laterCalls = 0;
        EventSubscription later;
        auto first = bus.Subscribe<OrderedEvent>(
            [&](const OrderedEvent&) { later.Reset(); });
        later = bus.Subscribe<OrderedEvent>(
            [&](const OrderedEvent&) { ++laterCalls; });

        const auto result = bus.Publish(OrderedEvent{});
        assert(result.delivered == 1);
        assert(laterCalls == 0);
        assert(!later.IsActive());
    }

    {
        EventBus bus;bus.Router().SetAllowUnregisteredLocal(true);
        int selfCalls = 0;
        EventSubscription self;
        self = bus.Subscribe<ReentrantEvent>(
            [&](const ReentrantEvent&) {
                ++selfCalls;
                self.Reset();
            });

        (void)bus.Publish(ReentrantEvent{});
        (void)bus.Publish(ReentrantEvent{});
        assert(selfCalls == 1);
        assert(!self.IsActive());
    }

    {
        EventBus bus;bus.Router().SetAllowUnregisteredLocal(true);
        int healthyCalls = 0;
        auto failing = bus.Subscribe<OrderedEvent>(
            [](const OrderedEvent&) {
                throw std::runtime_error("expected listener failure");
            });
        auto healthy = bus.Subscribe<OrderedEvent>(
            [&](const OrderedEvent&) { ++healthyCalls; });

        const auto result = bus.Publish(OrderedEvent{});
        assert(result.status == EventStatus::ListenerFailed);
        assert(result.delivered == 1);
        assert(result.message == "expected listener failure");
        assert(healthyCalls == 1);
        assert(bus.Metrics().failed == 1);
    }

    {
        EventBus bus(EventBusConfig{
            EventQueuePolicy{4096, QueueOverflow::RejectNewest}, 2, true});bus.Router().SetAllowUnregisteredLocal(true);
        std::atomic<std::uint64_t> delivered{0};
        std::vector<std::thread> publishers;

        for (int i = 0; i < 6; ++i) {
            publishers.emplace_back([&] {
                for (int n = 0; n < 500; ++n) {
                    (void)bus.Publish(ConcurrentEvent{});
                }
            });
        }

        for (int i = 0; i < 3; ++i) {
            publishers.emplace_back([&] {
                for (int n = 0; n < 200; ++n) {
                    auto subscription = bus.Subscribe<ConcurrentEvent>(
                        [&](const ConcurrentEvent&) {
                            delivered.fetch_add(1, std::memory_order_relaxed);
                        });
                    (void)bus.Publish(ConcurrentEvent{});
                    subscription.Reset();
                }
            });
        }

        for (auto& publisher : publishers) {
            publisher.join();
        }
        assert(delivered.load() > 0);
        bus.Shutdown();
        assert(bus.Snapshot().state == EventBusState::Stopped);
        assert(bus.Snapshot().subscriptions == 0);
    }

    {
        EventBus bus;bus.Router().SetAllowUnregisteredLocal(true);
        std::atomic<bool> callbackEntered{false};
        std::atomic<bool> callbackRejectedSubscribe{false};
        std::atomic<bool> allowCallbackReturn{false};
        std::atomic<bool> shutdownFinished{false};

        auto blocker = bus.Subscribe<ShutdownEvent>(
            [&](const ShutdownEvent&) {
                callbackEntered.store(true, std::memory_order_release);
                while (bus.Snapshot().state == EventBusState::Running) {
                    std::this_thread::yield();
                }

                try {
                    auto rejected = bus.Subscribe<ShutdownEvent>(
                        [](const ShutdownEvent&) {});
                    (void)rejected;
                } catch (const std::runtime_error&) {
                    callbackRejectedSubscribe.store(
                        true, std::memory_order_release);
                }

                while (!allowCallbackReturn.load(std::memory_order_acquire)) {
                    std::this_thread::yield();
                }
            });

        std::thread publisher([&] {
            (void)bus.Publish(ShutdownEvent{});
        });
        while (!callbackEntered.load(std::memory_order_acquire)) {
            std::this_thread::yield();
        }

        // Shutdown must not hold the registry lock while waiting for an
        // in-flight callback that is attempting a rejected Subscribe.
        std::thread shutdown([&] {
            bus.Shutdown();
            shutdownFinished.store(true, std::memory_order_release);
        });
        while (!callbackRejectedSubscribe.load(std::memory_order_acquire)) {
            std::this_thread::yield();
        }
        assert(!shutdownFinished.load(std::memory_order_acquire));
        allowCallbackReturn.store(true, std::memory_order_release);
        shutdown.join();
        publisher.join();

        assert(callbackRejectedSubscribe.load(std::memory_order_acquire));
        assert(bus.Snapshot().state == EventBusState::Stopped);
    }

    {
        EventBus bus;bus.Router().SetAllowUnregisteredLocal(true);
        std::atomic<bool> shutdownReturned{false};
        auto subscription = bus.Subscribe<ShutdownEvent>(
            [&](const ShutdownEvent&) {
                bus.Shutdown();
                shutdownReturned.store(true, std::memory_order_release);
            });

        const auto result = bus.Publish(ShutdownEvent{});
        assert(result.status == EventStatus::Delivered);
        assert(result.delivered == 1);
        assert(shutdownReturned.load(std::memory_order_acquire));
        assert(bus.Snapshot().state == EventBusState::Stopped);
    }


    {
        EventBus bus;bus.Router().SetAllowUnregisteredLocal(true);
        std::atomic<bool>entered{false},release{false};
        EventSubscriptionOptions shared;shared.consumerId="shared-consumer";shared.tenantId="tenant-a";shared.maxInFlight=1;shared.maxPendingDeliveries=0;
        auto a=bus.Subscribe<SharedQuotaA>([&](const SharedQuotaA&){entered.store(true,std::memory_order_release);while(!release.load(std::memory_order_acquire))std::this_thread::yield();},shared);
        auto b=bus.Subscribe<SharedQuotaB>([](const SharedQuotaB&){},shared);
        std::thread first([&]{(void)bus.Publish(SharedQuotaA{});});
        while(!entered.load(std::memory_order_acquire))std::this_thread::yield();
        auto denied=bus.Publish(SharedQuotaB{});
        auto metrics=bus.ConsumerMetrics("shared-consumer","tenant-a");
        assert(metrics.inFlight==1&&metrics.admissionRejected>=1);
        assert(denied.delivered==0&&bus.Metrics().consumerAdmissionRejected>=1);
        release.store(true,std::memory_order_release);first.join();
        assert(bus.Publish(SharedQuotaB{}).delivered==1);
        metrics=bus.ConsumerMetrics("shared-consumer","tenant-a");
        assert(metrics.delivered>=2&&metrics.inFlight==0);
        auto conflicting=shared;conflicting.maxInFlight=2;bool rejected=false;
        try{auto invalid=bus.Subscribe<SharedQuotaB>([](const SharedQuotaB&){},conflicting);(void)invalid;}catch(const std::invalid_argument&){rejected=true;}
        assert(rejected);
    }

    return 0;
}
