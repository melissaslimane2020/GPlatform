#include <GPlatform/Events/EventBus.hpp>
#include <cassert>
#include <memory>
#include <string>
using namespace GPlatform::Events;
class AtomicConsumer final : public TransactionalEventConsumer<int> {
public:
 bool ProcessAndCommit(const int& event,const EventContext& context,std::string& error) override {
  (void)error;
  // This test adapter models a single owner transaction: effect and cursor
  // are advanced together before returning success.
  effect+=event;cursor=context.sequence;return true;
 }
 int effect=0;std::uint64_t cursor=0;
};
int main(){
 EventBus bus;bus.Router().SetAllowUnregisteredLocal(true);
 auto consumer=std::make_shared<AtomicConsumer>();
 auto subscription=bus.SubscribeTransactional<int>(consumer);assert(subscription.IsActive());
 EventContext context;context.sequence=41;
 auto result=bus.Publish<int>(7,context);
 assert(result.status==EventStatus::Delivered);
 assert(consumer->effect==7&&consumer->cursor==41);
 bus.Shutdown(true);
}
