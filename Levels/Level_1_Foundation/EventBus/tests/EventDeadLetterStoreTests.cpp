#include <GPlatform/Events/EventDeadLetterStore.hpp>
#include <cassert>
#include <chrono>
#include <filesystem>
#include <stdexcept>
using namespace GPlatform::Events;
int main(){
 const auto p=std::filesystem::temp_directory_path()/"gplatform-deadletters.bin";std::error_code ec;std::filesystem::remove(p,ec);std::filesystem::remove(p.string()+".redrive",ec);const auto id=NextEventId();const auto now=std::chrono::system_clock::now();
 {EventDeadLetterStore s(p);assert(s.Put(DeadLetter{id,"CombatEvent","listener crashed",4,now-std::chrono::hours(24*40)}));assert(s.Size()==1);}
 {EventDeadLetterStore s(p);auto v=s.Snapshot();assert(v.size()==1&&v[0].id==id&&v[0].attempts==4&&v[0].reason=="listener crashed");assert(s.Erase(id));assert(s.Size()==0);}
 {EventDeadLetterStore s(p);assert(s.Size()==0);const auto old=NextEventId(),fresh=NextEventId();assert(s.Put(DeadLetter{old,"OldEvent","expired",1,now-std::chrono::hours(24*45)}));assert(s.Put(DeadLetter{fresh,"FreshEvent","keep",1,now}));const auto backup=p.string()+".retention-backup";std::filesystem::remove(backup,ec);std::string error;assert(s.ApplyRetention(backup,std::chrono::hours(24*30),100,now,error));assert(s.Size()==1&&s.Snapshot().front().id==fresh);assert(s.Metrics().activeRecords==1&&s.Metrics().oldestRecordAgeMs>=0&&s.Metrics().journal.fileBytes>0);assert(std::filesystem::exists(backup));assert(s.RestoreBackup(backup,error));assert(s.Size()==2);const auto newest=NextEventId();assert(s.Put(DeadLetter{newest,"NewestEvent","keep newest",1,now+std::chrono::hours(1)}));const auto countBackup=p.string()+".count-backup";std::filesystem::remove(countBackup,ec);assert(s.ApplyRetention(countBackup,std::chrono::hours(24*365),1,now,error));assert(s.Size()==1&&s.Snapshot().front().id==newest);assert(s.RestoreBackup(countBackup,error));assert(s.Size()==3);assert(s.Compact(p.string()+".compact-backup",error));assert(s.StorageMetrics().fileBytes==std::filesystem::file_size(p));std::filesystem::remove(backup,ec);std::filesystem::remove(countBackup,ec);std::filesystem::remove(p.string()+".compact-backup",ec);}
 // Reopen only after the original store releases its exclusive journal lease.
 {EventDeadLetterStore compacted(p);assert(compacted.Size()==3);}
 
 // Operational administration: indexed type filters and bounded paging.
 const auto adminRedriveId=NextEventId();auto adminPath=std::filesystem::temp_directory_path()/"gplatform-deadletters-admin.bin";std::filesystem::remove(adminPath,ec);std::filesystem::remove(adminPath.string()+".redrive",ec);
 {
  EventDeadLetterStore admin(adminPath);
  const auto a=adminRedriveId,b=NextEventId(),d=NextEventId(),e=NextEventId();
  assert(admin.Put(DeadLetter{a,"RenderFailure","gpu timeout",3,now-std::chrono::hours(3)}));
  assert(admin.Put(DeadLetter{b,"ImportFailure","invalid mesh",1,now-std::chrono::hours(2)}));
  assert(admin.Put(DeadLetter{d,"RenderFailure","device lost",5,now-std::chrono::hours(1)}));
  assert(admin.Put(DeadLetter{e,"RenderFailure","shader compile",2,now}));
  DeadLetterFilter filter;filter.type="RenderFailure";filter.minAttempts=2;
  auto first=admin.List(filter,0,2);assert(first.totalMatches==3&&first.items.size()==2&&first.hasMore);
  auto second=admin.List(filter,2,2);assert(second.items.size()==1&&!second.hasMore);
  assert(admin.List(DeadLetterFilter{"ImportFailure"},0,10).totalMatches==1);
  assert(admin.Metrics().retainedPayloadBytes==0);
  assert(!admin.Retry(a,[](const DeadLetter&){return false;}));
  assert(admin.Size()==4&&admin.RedriveHistory(a).size()==2);assert(!admin.Retry(d,[](const DeadLetter&)->bool{throw std::runtime_error("redrive exception");}));assert(admin.Size()==4&&admin.RedriveHistory(d).size()==2);
  assert(admin.Retry(a,[](const DeadLetter&){return true;}));
  assert(admin.Size()==3&&admin.RedriveHistory(a).size()==4);
  assert(admin.Erase(b));assert(admin.Size()==2);
  assert(admin.AuditSnapshot(0,100).size()>=8);auto auditPage=admin.AuditSnapshot(2,3);assert(auditPage.size()==3);
 }
 {
  EventDeadLetterStore recovered(adminPath);
  assert(recovered.Size()==2);
  assert(recovered.RedriveHistory(adminRedriveId).size()==4);
  assert(recovered.Metrics().auditRecords>=8);
 }
 std::filesystem::remove(adminPath,ec);std::filesystem::remove(adminPath.string()+".redrive",ec);

 // Admission quotas cap both record count and aggregate retained payload bytes.
 auto quotaPath=std::filesystem::temp_directory_path()/"gplatform-deadletters-quota.bin";std::filesystem::remove(quotaPath,ec);std::filesystem::remove(quotaPath.string()+".redrive",ec);
 {
  DeadLetterStoreOptions limits;limits.maxEntries=2;limits.maxPayloadPerLetter=1024*1024;limits.maxPayloadBytes=1536*1024;limits.maxAuditRecords=32;
  EventDeadLetterStore bounded(quotaPath,limits);
  DeadLetter one{NextEventId(),"QuotaEvent","one",1,now};one.payload.resize(1024*1024,std::byte{0x11});assert(bounded.Put(one));
  DeadLetter two{NextEventId(),"QuotaEvent","two",1,now};two.payload.resize(600*1024,std::byte{0x22});assert(!bounded.Put(two));
  DeadLetter tooLarge{NextEventId(),"QuotaEvent","too large",1,now};tooLarge.payload.resize(1024*1024+1);assert(!bounded.Put(tooLarge));
  DeadLetter countLimit{NextEventId(),"QuotaEvent","count",1,now};assert(bounded.Put(countLimit));
  assert(!bounded.Put(DeadLetter{NextEventId(),"QuotaEvent","over capacity",1,now}));
  assert(bounded.Metrics().activeRecords==2&&bounded.Metrics().retainedPayloadBytes==1024*1024);
 }
 std::filesystem::remove(quotaPath,ec);std::filesystem::remove(quotaPath.string()+".redrive",ec);


 // Diagnostic context survives restart while Confidential/Restricted payloads are redacted.
 auto metadataPath=std::filesystem::temp_directory_path()/"gplatform-deadletters-metadata.bin";std::filesystem::remove(metadataPath,ec);std::filesystem::remove(metadataPath.string()+".redrive",ec);
 const auto metadataId=NextEventId();
 {
  EventDeadLetterStore metadataStore(metadataPath);
  EventContext context;context.id=metadataId;context.eventType="PaymentSettlement";context.source="Billing.Worker";context.schemaVersion=7;context.tenantId="tenant-42";context.workspaceId="workspace-9";context.projectId="project-3";context.partitionKey="partition-east";context.traceId=0x12345678;context.correlationId=0xabcdef;context.traceIdHex="0123456789abcdef0123456789abcdef";context.spanId="0123456789abcdef";context.parentSpanId="fedcba9876543210";context.classification=DataClassification::Confidential;
  EventRetryPolicy retry;retry.maxAttempts=9;retry.initialDelay=std::chrono::milliseconds(25);retry.maxDelay=std::chrono::milliseconds(2500);retry.multiplier=3.0;retry.jitterRatio=0.15;
  auto diagnostic=MakeDeadLetter(context,"database constraint violation",4,std::vector<std::byte>(128,std::byte{0x5a}),"PermanentDatabaseConstraint",retry);
  assert(metadataStore.Put(std::move(diagnostic)));
 }
 {
  EventDeadLetterStore metadataStore(metadataPath);auto page=metadataStore.List(DeadLetterFilter{"PaymentSettlement"},0,4);assert(page.items.size()==1);
  const auto&d=page.items.front();assert(d.source=="Billing.Worker"&&d.schemaVersion==7&&d.tenantId=="tenant-42"&&d.workspaceId=="workspace-9"&&d.projectId=="project-3"&&d.partitionKey=="partition-east");assert(d.traceId==0x12345678&&d.correlationId==0xabcdef&&d.traceIdHex=="0123456789abcdef0123456789abcdef"&&d.spanId=="0123456789abcdef"&&d.parentSpanId=="fedcba9876543210");assert(d.failureCategory=="PermanentDatabaseConstraint"&&d.attempts==4);assert(d.retryPolicy.maxAttempts==9&&d.retryPolicy.initialDelay==std::chrono::milliseconds(25)&&d.retryPolicy.maxDelay==std::chrono::milliseconds(2500)&&d.retryPolicy.multiplier==3.0&&d.retryPolicy.jitterRatio==0.15);assert(d.classification==DataClassification::Confidential&&d.payloadRedacted&&d.payload.empty()&&d.originalPayloadBytes==128);
 }
 std::filesystem::remove(metadataPath,ec);std::filesystem::remove(metadataPath.string()+".redrive",ec);

 // Public payloads remain available under the default Internal persistence ceiling.
 auto publicPath=std::filesystem::temp_directory_path()/"gplatform-deadletters-public.bin";std::filesystem::remove(publicPath,ec);std::filesystem::remove(publicPath.string()+".redrive",ec);
 {
  EventDeadLetterStore publicStore(publicPath);EventContext context;context.id=NextEventId();context.eventType="PublicTelemetry";context.source="Telemetry";context.classification=DataClassification::Public;
  auto letter=MakeDeadLetter(context,"delivery timeout",2,std::vector<std::byte>(16,std::byte{0x2a}),"TransientTransport");
  assert(publicStore.Put(std::move(letter)));auto restored=publicStore.Snapshot();assert(restored.size()==1&&!restored[0].payloadRedacted&&restored[0].payload.size()==16&&restored[0].originalPayloadBytes==16);
 }
 std::filesystem::remove(publicPath,ec);std::filesystem::remove(publicPath.string()+".redrive",ec);

 // The configured retention policy is directly executable and creates a recovery backup.
 auto configuredPath=std::filesystem::temp_directory_path()/"gplatform-deadletters-configured-retention.bin";std::filesystem::remove(configuredPath,ec);std::filesystem::remove(configuredPath.string()+".redrive",ec);
 {
  DeadLetterStoreOptions policy;policy.retention=std::chrono::hours(24);policy.maxEntries=8;
  EventDeadLetterStore configured(configuredPath,policy);
  const auto expiredId=NextEventId(),liveId=NextEventId();
  assert(configured.Put(DeadLetter{expiredId,"PolicyEvent","older than policy",1,now-std::chrono::hours(48)}));
  assert(configured.Put(DeadLetter{liveId,"PolicyEvent","within policy",1,now-std::chrono::hours(2)}));
  const auto backup=configuredPath.string()+".policy-backup";std::filesystem::remove(backup,ec);
  std::string error;assert(configured.ApplyConfiguredRetention(backup,now,error));
  assert(configured.Size()==1&&configured.Snapshot().front().id==liveId);
  assert(std::filesystem::exists(backup));
  std::filesystem::remove(backup,ec);
 }
 std::filesystem::remove(configuredPath,ec);std::filesystem::remove(configuredPath.string()+".redrive",ec);

 std::filesystem::remove(p,ec);std::filesystem::remove(p.string()+".redrive",ec);
}
