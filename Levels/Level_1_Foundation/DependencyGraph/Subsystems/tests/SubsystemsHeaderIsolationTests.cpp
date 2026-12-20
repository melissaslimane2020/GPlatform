#include "GPlatform/Subsystems/DependencyResolver.hpp"
#include "GPlatform/Subsystems/LifecycleState.hpp"
#include "GPlatform/Subsystems/SubsystemFactory.hpp"
#include "GPlatform/Subsystems/SubsystemObserver.hpp"
#include <cassert>
#include <utility>
using namespace GPlatform::Subsystems;
int main(){
 static_assert(IsValidLifecycleTransition(LifecycleState::Initialized,LifecycleState::Stopping));
 SubsystemRegistry registry;
 auto plan=DependencyResolver::Resolve(registry);
 assert(plan&&plan.Value().startup_order.empty());
 SubsystemFactory factory;
 auto registration=factory.Register("isolated",[]{SubsystemDescriptor descriptor;descriptor.id=SubsystemId{"isolated"};descriptor.lifecycle.initialize=[](){return Result<void>::Success();};descriptor.lifecycle.shutdown=[](){};return Result<SubsystemDescriptor>::Success(std::move(descriptor));});
 assert(registration);
 auto created=factory.Create("isolated");
 assert(created&&created.Value().id.value=="isolated");
 return 0;
}
