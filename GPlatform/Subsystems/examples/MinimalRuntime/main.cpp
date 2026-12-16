#include <GPlatform/Subsystems/Subsystems.hpp>
using namespace GPlatform::Subsystems;
int main(){SubsystemRegistry r;SubsystemDescriptor d;d.id=SubsystemId{"assets"};d.lifecycle.initialize=[]{return Result<void>::Success();};d.lifecycle.shutdown=[]{ };if(!r.Register(std::move(d)))return 1;LifecycleOrchestrator o(r);if(!o.Initialize())return 2;if(!o.Start())return 3;o.Shutdown();}
