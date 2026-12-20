#pragma once
#include "EventContext.hpp"
#include <string>
namespace GPlatform::Events {
// Implementations must commit the business effect and the consumer cursor in
// the SAME transaction owned by the application (for example, one SQL
// transaction). Returning true means both are durable. EventBus cannot make
// an arbitrary external side effect atomic with EventCheckpointStore.
template<class T>
class TransactionalEventConsumer {
public:
    virtual ~TransactionalEventConsumer() = default;
    virtual bool ProcessAndCommit(const T& event, const EventContext& context,
                                  std::string& error) = 0;
};
} // namespace GPlatform::Events
