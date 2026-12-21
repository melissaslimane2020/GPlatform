#pragma once
#include "../EventRouter.hpp"
#include <utility>
namespace GPlatform::Events::Detail {
struct DistributedGateway {
 EventRouter router;
 template<class... Args>
 decltype(auto) Explain(Args&&... args) const {
  return router.Explain(std::forward<Args>(args)...);
 }
};
}
