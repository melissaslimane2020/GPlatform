#include <GPlatform/Events/EventCheckpointStore.hpp>
#include <cassert>
#include <GPlatform/Events/EventBus.hpp>
#include <filesystem>
using namespace GPlatform::Events;
int main(){auto p=std::filesystem::temp_directory_path()/"gplatform-checkpoint.bin";std::error_code ec;std::filesystem::remove(p,ec);{EventCheckpointStore s(p);assert(s.Commit("runtime.events",10));assert(s.Commit("runtime.events",10));assert(!s.Commit("runtime.events",9));assert(s.Commit("runtime.events",12));assert(s.Get("runtime.events")==12);}{EventCheckpointStore s(p);assert(s.Get("runtime.events")==12&&!s.Get("unknown"));}std::filesystem::remove(p,ec);
 auto deliveryPath=std::filesystem::temp_directory_path()/"gplatform-checkpointed-consumer.bin";std::filesystem::remove(deliveryPath,ec);
 {EventCheckpointStore store(deliveryPath);EventBus bus;bus.Router().SetAllowUnregisteredLocal(true);int seen=0;auto subscription=bus.SubscribeCheckpointed<int>("runtime.events",store,[&](const int&value,const EventContext&context){assert(context.sequence>0);seen+=value;});EventContext first;first.sequence=1;assert(bus.Publish(4,first).status==EventStatus::Delivered);EventContext duplicate;duplicate.sequence=1;assert(bus.Publish(4,duplicate).status==EventStatus::Delivered);EventContext second;second.sequence=2;assert(bus.Publish(7,second).status==EventStatus::Delivered);assert(seen==11&&store.Get("runtime.events")==2);bus.Shutdown();}
 {EventCheckpointStore store(deliveryPath);assert(store.Get("runtime.events")==2);}
 std::filesystem::remove(deliveryPath,ec);}