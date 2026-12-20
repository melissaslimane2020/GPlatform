#include <GPlatform/Events/EventCheckpointStore.hpp>
#include <cassert>
#include <GPlatform/Events/EventBus.hpp>
#include <filesystem>
#include <string>
using namespace GPlatform::Events;
int main(){
 auto p=std::filesystem::temp_directory_path()/"gplatform-checkpoint.bin";std::error_code ec;std::filesystem::remove(p,ec);
 const CheckpointKey intStream{"runtime.events","runtime.int.v1","tenant-a","workspace-a","project-a","runtime","partition-a"};
 const CheckpointKey textStream{"runtime.events","runtime.text.v1","tenant-a","workspace-a","project-a","runtime","partition-a"};
 const CheckpointKey otherTenant{"runtime.events","runtime.int.v1","tenant-b","workspace-a","project-a","runtime","partition-a"};
 const CheckpointKey otherPartition{"runtime.events","runtime.int.v1","tenant-a","workspace-a","project-a","runtime","partition-b"};
 const CheckpointKey otherProject{"runtime.events","runtime.int.v1","tenant-a","workspace-a","project-b","runtime","partition-a"};
 const CheckpointKey otherWorkspace{"runtime.events","runtime.int.v1","tenant-a","workspace-b","project-a","runtime","partition-a"};
 const CheckpointKey otherChannel{"runtime.events","runtime.int.v1","tenant-a","workspace-a","project-a","editor","partition-a"};
 {
  EventCheckpointStore s(p);
  assert(s.Commit("legacy.consumer",10));assert(s.Commit("legacy.consumer",10));assert(!s.Commit("legacy.consumer",9));assert(s.Commit("legacy.consumer",12));assert(s.Get("legacy.consumer")==12);
  assert(s.Commit(intStream,100));assert(s.Commit(textStream,2));assert(s.Commit(otherTenant,3));assert(s.Commit(otherPartition,4));assert(s.Commit(otherProject,5));assert(s.Commit(otherWorkspace,6));assert(s.Commit(otherChannel,7));
  assert(!s.Commit(intStream,99));assert(s.Get(intStream)==100&&s.Get(textStream)==2);
  assert(s.Get(otherTenant)==3&&s.Get(otherPartition)==4&&s.Get(otherProject)==5&&s.Get(otherWorkspace)==6&&s.Get(otherChannel)==7);
  CheckpointKey invalid{};assert(!s.Commit(invalid,1)&&!s.Get(invalid));
 }
 {EventCheckpointStore s(p);assert(s.Get("legacy.consumer")==12);assert(s.Get(intStream)==100&&s.Get(textStream)==2);assert(s.Get(otherTenant)==3&&s.Get(otherPartition)==4&&s.Get(otherProject)==5&&s.Get(otherWorkspace)==6&&s.Get(otherChannel)==7);}
 std::filesystem::remove(p,ec);

 auto deliveryPath=std::filesystem::temp_directory_path()/"gplatform-checkpointed-consumer.bin";std::filesystem::remove(deliveryPath,ec);
 {
  EventCheckpointStore store(deliveryPath);EventBus bus;bus.Router().SetAllowUnregisteredLocal(true);int seen=0;std::string textSeen;
  auto integers=bus.SubscribeCheckpointed<int>("shared.consumer",store,[&](const int&value,const EventContext&context){assert(context.sequence>0);seen+=value;});
  auto strings=bus.SubscribeCheckpointed<std::string>("shared.consumer",store,[&](const std::string&value,const EventContext&){textSeen+=value;});
  EventContext first;first.sequence=100;first.eventType="runtime.int.v1";first.tenantId="tenant-a";first.workspaceId="workspace-a";first.projectId="project-a";first.partitionKey="partition-a";
  assert(bus.Publish(4,first).status==EventStatus::Delivered);
  EventContext text; text.sequence=1;text.eventType="runtime.text.v1";text.tenantId="tenant-a";text.workspaceId="workspace-a";text.projectId="project-a";text.partitionKey="partition-a";
  assert(bus.Publish(std::string("independent"),text).status==EventStatus::Delivered);
  EventContext duplicate=first;assert(bus.Publish(4,duplicate).status==EventStatus::Delivered);
  EventContext next=first;next.sequence=101;assert(bus.Publish(7,next).status==EventStatus::Delivered);
  EventContext isolated=first;isolated.sequence=1;isolated.tenantId="tenant-b";assert(bus.Publish(9,isolated).status==EventStatus::Delivered);
  EventContext partition=first;partition.sequence=1;partition.partitionKey="partition-b";assert(bus.Publish(11,partition).status==EventStatus::Delivered);
  EventContext project=first;project.sequence=1;project.projectId="project-b";assert(bus.Publish(13,project).status==EventStatus::Delivered);
  EventContext workspace=first;workspace.sequence=1;workspace.workspaceId="workspace-b";assert(bus.Publish(15,workspace).status==EventStatus::Delivered);
  EventContext channel=first;channel.sequence=1;channel.channel="editor";assert(bus.Publish(17,channel).status==EventStatus::Delivered);
  assert(seen==76&&textSeen=="independent");
  assert(store.Get(CheckpointKey{"shared.consumer","runtime.int.v1","tenant-a","workspace-a","project-a","","partition-a"})==101);
  assert(store.Get(CheckpointKey{"shared.consumer","runtime.text.v1","tenant-a","workspace-a","project-a","","partition-a"})==1);
  assert(store.Get(CheckpointKey{"shared.consumer","runtime.int.v1","tenant-b","workspace-a","project-a","","partition-a"})==1);
  assert(store.Get(CheckpointKey{"shared.consumer","runtime.int.v1","tenant-a","workspace-a","project-a","","partition-b"})==1);
  assert(store.Get(CheckpointKey{"shared.consumer","runtime.int.v1","tenant-a","workspace-a","project-b","","partition-a"})==1);
  assert(store.Get(CheckpointKey{"shared.consumer","runtime.int.v1","tenant-a","workspace-b","project-a","","partition-a"})==1);
  assert(store.Get(CheckpointKey{"shared.consumer","runtime.int.v1","tenant-a","workspace-a","project-a","editor","partition-a"})==1);
  bus.Shutdown();
 }
 {EventCheckpointStore store(deliveryPath);assert(store.Get(CheckpointKey{"shared.consumer","runtime.int.v1","tenant-a","workspace-a","project-a","","partition-a"})==101);assert(store.Get(CheckpointKey{"shared.consumer","runtime.text.v1","tenant-a","workspace-a","project-a","","partition-a"})==1);}
 std::filesystem::remove(deliveryPath,ec);
}
