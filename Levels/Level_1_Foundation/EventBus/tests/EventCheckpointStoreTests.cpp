#include <GPlatform/Events/EventCheckpointStore.hpp>
#include <cassert>
#include <GPlatform/Events/EventBus.hpp>
#include <filesystem>
#include <string>
#include <future>
#include <thread>
#include <memory>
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
 {
  EventCheckpointStore store(p);for(std::uint64_t i=13;i<40;++i)assert(store.Commit("legacy.consumer",i));
  const auto before=std::filesystem::file_size(p);const auto backup=p.string()+".backup";std::filesystem::remove(backup,ec);std::string maintenanceError;
  assert(store.GetHandle().Compact(backup,maintenanceError));assert(std::filesystem::exists(backup));assert(std::filesystem::file_size(p)<before);
  assert(store.Get("legacy.consumer")==39);{EventCheckpointStore compacted(p);assert(compacted.Get("legacy.consumer")==39);assert(compacted.Get(intStream)==100);}assert(store.GetHandle().RestoreBackup(backup,maintenanceError));assert(store.Get("legacy.consumer")==39);assert(store.GetHandle().StorageMetrics().fileBytes==std::filesystem::file_size(p));std::filesystem::remove(backup,ec);
 }

 // Regression: consumer identity is part of the checkpoint namespace. Concurrent
 // writers for different consumers sharing every other stream dimension must not
 // overwrite, satisfy, or suppress one another's cursor.
 {
  EventCheckpointStore store(p);
  const CheckpointKey consumerA{"consumer.namespace.A","runtime.shared.v1","tenant-a","workspace-a","project-a","runtime","partition-a"};
  const CheckpointKey consumerB{"consumer.namespace.B","runtime.shared.v1","tenant-a","workspace-a","project-a","runtime","partition-a"};
  std::thread writerA([&]{for(std::uint64_t sequence=1;sequence<=128;++sequence)assert(store.Commit(consumerA,sequence));});
  std::thread writerB([&]{for(std::uint64_t sequence=1;sequence<=128;++sequence)assert(store.Commit(consumerB,sequence));});
  writerA.join();writerB.join();
  assert(store.Get(consumerA)==128);
  assert(store.Get(consumerB)==128);
  const CheckpointKey unrelated{"consumer.namespace.C","runtime.shared.v1","tenant-a","workspace-a","project-a","runtime","partition-a"};
  assert(!store.Get(unrelated));
 }
 {
  EventCheckpointStore recovered(p);
  assert(recovered.Get(CheckpointKey{"consumer.namespace.A","runtime.shared.v1","tenant-a","workspace-a","project-a","runtime","partition-a"})==128);
  assert(recovered.Get(CheckpointKey{"consumer.namespace.B","runtime.shared.v1","tenant-a","workspace-a","project-a","runtime","partition-a"})==128);
 }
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
 // The subscription owns a strong storage handle: destroying the facade while a
 // callback is in flight must not invalidate the journal or its synchronization.
 auto lifetimePath=std::filesystem::temp_directory_path()/"gplatform-checkpoint-lifetime.bin";std::filesystem::remove(lifetimePath,ec);
 {
  EventBus bus;bus.Router().SetAllowUnregisteredLocal(true);
  std::promise<void>enteredPromise,releasePromise,completedPromise;
  auto entered=enteredPromise.get_future();auto release=releasePromise.get_future().share();auto completed=completedPromise.get_future();
  auto store=std::make_unique<EventCheckpointStore>(lifetimePath);
  auto lifetimeSub=bus.SubscribeCheckpointed<int>("lifetime.consumer",*store,[&](const int&,const EventContext&){enteredPromise.set_value();release.wait();});
  EventContext lifetimeContext;lifetimeContext.sequence=77;lifetimeContext.eventType="runtime.lifetime.v1";
  auto accepted=bus.PublishAsync(1,lifetimeContext,[&](const EventResult&r){assert(r.status==EventStatus::Delivered);completedPromise.set_value();});
  assert(accepted.status==EventStatus::AcceptedQueued);
  assert(entered.wait_for(std::chrono::seconds(5))==std::future_status::ready);
  store.reset();
  releasePromise.set_value();
  assert(completed.wait_for(std::chrono::seconds(5))==std::future_status::ready);
  assert(lifetimeSub.ResetAndWait(std::chrono::seconds(5)));
  bus.Shutdown();
 }
 {
  EventCheckpointStore recovered(lifetimePath);
  assert(recovered.Get(CheckpointKey{"lifetime.consumer","runtime.lifetime.v1","","","","",""})==77);
 }
 std::filesystem::remove(lifetimePath,ec);

}
