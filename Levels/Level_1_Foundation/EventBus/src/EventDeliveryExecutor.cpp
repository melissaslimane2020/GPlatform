#include "GPlatform/Events/EventDeliveryExecutor.hpp"
#include <exception>
#include <memory>
#include <utility>
namespace GPlatform::Events {
EventDeliveryReceipt EventDeliveryExecutor::Submit(EventId id, std::string type,
        Delivery delivery, EventRetryPolicy policy, Completion completion) {
    if (!id || type.empty() || !delivery || !policy.Valid()) return {};
    struct AttemptState {
        EventDeliveryExecutor* owner;
        EventId id;
        std::string type;
        Delivery delivery;
        EventRetryPolicy policy;
        Completion completion;
        std::uint32_t attempts=0;
        std::function<void()> run;
    };
    auto state=std::make_shared<AttemptState>(AttemptState{
        this,id,std::move(type),std::move(delivery),policy,std::move(completion),0,{}});
    state->run=[state]() {
        ++state->attempts;
        EventResult result;
        try { result=state->delivery(); }
        catch(const std::exception& e) { result=EventResult::Failure(EventStatus::ListenerFailed,e.what()); }
        catch(...) { result=EventResult::Failure(EventStatus::ListenerFailed,"Delivery callback threw an unknown exception"); }
        if(result.Accepted()) {
            if(state->completion) { try { state->completion(result,state->attempts); } catch(...) {} }
            return;
        }
        if(state->attempts < state->policy.maxAttempts) {
            const auto delay=state->policy.DelayForJittered(state->attempts, state->id.value);
            if(state->owner->scheduler_.Schedule(delay,state->run)!=0) return;
            result.message += (result.message.empty()?"":"; ");
            result.message += "retry scheduler rejected the next attempt";
        }
        (void)state->owner->failures_.Handle(state->id,state->type,result,state->attempts);
        if(state->completion) { try { state->completion(result,state->attempts); } catch(...) {} }
    };
    const auto task=scheduler_.Schedule(std::chrono::milliseconds{0},state->run);
    return {task,id,task?1u:0u};
}
} // namespace GPlatform::Events
