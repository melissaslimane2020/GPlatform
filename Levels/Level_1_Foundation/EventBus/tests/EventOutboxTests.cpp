#include <GPlatform/Events/EventOutbox.hpp>
#include <cassert>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <chrono>
#include <limits>
#include <stdexcept>
using namespace GPlatform::Events;
namespace {
void Put(std::vector<std::byte>&out,std::uint64_t value,unsigned bytes){for(unsigned i=0;i<bytes;++i)out.push_back(static_cast<std::byte>((value>>(i*8))&255));}
void PutString(std::vector<std::byte>&out,const std::string&value){Put(out,value.size(),4);for(unsigned char c:value)out.push_back(static_cast<std::byte>(c));}
std::vector<std::byte> LegacyV2Record(EventId id){std::vector<std::byte>out;Put(out,0x32425047,4);Put(out,id.value,8);Put(out,2,4);Put(out,10,8);Put(out,0,8);Put(out,5,8);Put(out,100,8);Put(out,110,8);Put(out,0,1);Put(out,1,1);Put(out,1,1);PutString(out,"legacy.event");PutString(out,"legacy-source");PutString(out,"producer");PutString(out,"tenant");PutString(out,"workspace");PutString(out,"legacy");PutString(out,"partition");PutString(out,"idem");PutString(out,"trace");PutString(out,"span");PutString(out,"parent");Put(out,2,4);out.push_back(std::byte{1});out.push_back(std::byte{2});return out;}
std::vector<std::byte> RetryRecord(EventId id,std::uint64_t attempts,std::uint64_t last,std::uint64_t ack,std::uint64_t next){std::vector<std::byte>out;Put(out,0x3152544f,4);Put(out,id.value,8);Put(out,attempts,4);Put(out,last,8);Put(out,ack,8);Put(out,next,8);PutString(out,"corrupt retry metadata");return out;}
}
int main(){
 std::string error;
 auto path=std::filesystem::temp_directory_path()/"gplatform-outbox.bin";std::error_code ec;std::filesystem::remove(path,ec);const auto now=std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::system_clock::now().time_since_epoch()).count();auto id=NextEventId();OutboxEvent event;event.id=id;event.type="asset.imported";event.schemaVersion=2;event.source="pipeline";event.projectId="project-42";event.expiresAtUnixMs=now+60000;event.payload={std::byte{1},std::byte{2}};
 {
  EventOutbox outbox(path);bool inserted=false;assert(outbox.Append(event,&inserted)&&inserted);assert(outbox.Append(event)&&outbox.Size()==1);assert(outbox.RecordAttempt(id,1000,1100,1200));bool duplicateInserted=true;assert(outbox.Append(event,&duplicateInserted)&&!duplicateInserted);auto conflicting=event;conflicting.payload.push_back(std::byte{3});assert(!outbox.Append(conflicting));
 }
 {
  EventOutbox outbox(path);auto pending=outbox.Pending();assert(pending.size()==1&&pending[0].id==id&&pending[0].payload.size()==2&&pending[0].projectId=="project-42"&&pending[0].expiresAtUnixMs==now+60000);assert(pending[0].retryAttempts==1&&pending[0].lastAttemptAtUnixMs==1000&&pending[0].ackDeadlineUnixMs==1100&&pending[0].nextAttemptAtUnixMs==1200);assert(outbox.Acknowledge(id)&&outbox.RetentionCompactionHealthy()&&outbox.Acknowledge(id)&&!outbox.Append(event));
 }
 {EventOutbox outbox(path);assert(outbox.Size()==0);}
 std::filesystem::remove(path,ec);
 auto legacyPath=std::filesystem::temp_directory_path()/"gplatform-outbox-legacy-v2.journal";std::filesystem::remove(legacyPath,ec);const EventId legacyId{9001};
 {EventJournal journal(legacyPath);const auto bytes=LegacyV2Record(legacyId);assert(journal.Append("OutboxPut",bytes));}
 {EventOutbox recovered(legacyPath);const auto pending=recovered.Pending();assert(pending.size()==1&&pending[0].id==legacyId&&pending[0].type=="legacy.event");assert(pending[0].destinationPeer.empty()&&pending[0].retryAttempts==0&&pending[0].nextAttemptAtUnixMs==0);}
 std::filesystem::remove(legacyPath,ec);
 auto expiryPath=std::filesystem::temp_directory_path()/"gplatform-outbox-expiry.journal";std::filesystem::remove(expiryPath,ec);
 {EventOutbox expiring(expiryPath);OutboxEvent retained;retained.id={9002};retained.type="retention.test";retained.expiresAtUnixMs=now+1000;retained.projectId="project-expiry";const std::string secret="SENSITIVE-RETENTION-PAYLOAD";retained.payload.assign(reinterpret_cast<const std::byte*>(secret.data()),reinterpret_cast<const std::byte*>(secret.data()+secret.size()));assert(expiring.Append(retained));assert(expiring.Expire(now+999)==0&&expiring.Size()==1);assert(expiring.Expire(now+1000)==1&&expiring.Size()==0);assert(expiring.RetentionCompactionHealthy());assert(expiring.CompactRetention(error));}
 {EventOutbox recovered(expiryPath);assert(recovered.Size()==0);assert(!recovered.Append(OutboxEvent{.id={9002},.type="retention.test"}));}std::ifstream compacted(expiryPath,std::ios::binary);std::string bytes((std::istreambuf_iterator<char>(compacted)),{});assert(bytes.find("SENSITIVE-RETENTION-PAYLOAD")==std::string::npos);compacted.close();
 std::filesystem::remove(expiryPath,ec);
 auto compactPath=std::filesystem::temp_directory_path()/"gplatform-outbox-compaction.journal";std::filesystem::remove(compactPath,ec);const std::string deletedPayload="DELETE-THIS-PAYLOAD",livePayload="KEEP-THIS-PAYLOAD";{EventOutbox compacting(compactPath);OutboxEvent deleted;deleted.id={9010};deleted.type="retention.deleted";deleted.payload.assign(reinterpret_cast<const std::byte*>(deletedPayload.data()),reinterpret_cast<const std::byte*>(deletedPayload.data()+deletedPayload.size()));OutboxEvent live;live.id={9011};live.type="retention.live";live.payload.assign(reinterpret_cast<const std::byte*>(livePayload.data()),reinterpret_cast<const std::byte*>(livePayload.data()+livePayload.size()));assert(compacting.Append(deleted)&&compacting.Append(live));const auto beforeAck=std::filesystem::file_size(compactPath);assert(compacting.Acknowledge(deleted.id));assert(std::filesystem::file_size(compactPath)>beforeAck);assert(compacting.MaintenanceMetrics().compactions==0);assert(compacting.CompactRetention(error));auto remaining=compacting.Pending();assert(remaining.size()==1&&remaining[0].id==live.id&&remaining[0].payload.size()==livePayload.size());}
 {EventOutbox recovered(compactPath);auto remaining=recovered.Pending();assert(remaining.size()==1&&remaining[0].id.value==9011);assert(!recovered.Append(OutboxEvent{.id={9010},.type="retention.deleted"}));}std::ifstream compactFile(compactPath,std::ios::binary);std::string compactBytes((std::istreambuf_iterator<char>(compactFile)),{});assert(compactBytes.find(deletedPayload)==std::string::npos&&compactBytes.find(livePayload)!=std::string::npos);compactFile.close();std::filesystem::remove(compactPath,ec);

 // Idempotency keys are scoped to this Outbox journal and retained for seven days.
 // ACK timestamps survive compaction/restart; an expired identity is pruned only
 // by a successful durable rewrite before the same EventId can be accepted again.
 auto idempotencyPath=std::filesystem::temp_directory_path()/"gplatform-outbox-idempotency-retention.journal";std::filesystem::remove(idempotencyPath,ec);const EventId retainedId{9200};
 {
  EventOutbox scoped(idempotencyPath);OutboxEvent item;item.id=retainedId;item.type="idempotency.retention";assert(scoped.Append(item));assert(scoped.Acknowledge(retainedId));assert(!scoped.Append(item));assert(scoped.CompactRetention(error));
 }
 {
  EventOutbox recovered(idempotencyPath);OutboxEvent duplicate;duplicate.id=retainedId;duplicate.type="idempotency.retention";assert(!recovered.Append(duplicate));
 }
 auto expiredIdempotencyPath=std::filesystem::temp_directory_path()/"gplatform-outbox-expired-idempotency.journal";std::filesystem::remove(expiredIdempotencyPath,ec);
 {
  EventJournal journal(expiredIdempotencyPath);std::vector<std::byte>expiredTombstone;Put(expiredTombstone,retainedId.value,8);Put(expiredTombstone,static_cast<std::uint64_t>(now-EventOutbox::IdempotencyRetentionMs-1),8);assert(journal.Append("OutboxTombstone",expiredTombstone));
 }
 {
  EventOutbox recovered(expiredIdempotencyPath);OutboxEvent reusable;reusable.id=retainedId;reusable.type="idempotency.retention";assert(recovered.Append(reusable));assert(recovered.Size()==1);
 }
 {
  EventOutbox recovered(expiredIdempotencyPath);OutboxEvent reused;reused.id=retainedId;reused.type="idempotency.retention";assert(recovered.Size()==1);assert(recovered.Append(reused));
 }
 std::filesystem::remove(expiredIdempotencyPath,ec);
 auto legacyTombstonePath=std::filesystem::temp_directory_path()/"gplatform-outbox-legacy-tombstone.journal";std::filesystem::remove(legacyTombstonePath,ec);
 {
  EventJournal journal(legacyTombstonePath);std::vector<std::byte>legacyTombstone;Put(legacyTombstone,retainedId.value,8);assert(journal.Append("OutboxTombstone",legacyTombstone));
 }
 {
  EventOutbox migrated(legacyTombstonePath);OutboxEvent duplicate;duplicate.id=retainedId;duplicate.type="idempotency.retention";assert(!migrated.Append(duplicate));
 }
 {
  EventOutbox migratedAgain(legacyTombstonePath);OutboxEvent duplicate;duplicate.id=retainedId;duplicate.type="idempotency.retention";assert(!migratedAgain.Append(duplicate));
 }
 std::filesystem::remove(legacyTombstonePath,ec);

 std::filesystem::remove(idempotencyPath,ec);

 // Recovery replays ACK records without triggering a synchronous snapshot rewrite.
 auto startupPath=std::filesystem::temp_directory_path()/"gplatform-outbox-startup-no-compaction.journal";std::filesystem::remove(startupPath,ec);
 {
  EventOutbox writer(startupPath);OutboxEvent item;item.id={9100};item.type="retention.startup";item.payload.resize(1024,std::byte{0x31});assert(writer.Append(item));assert(writer.Acknowledge(item.id));
 }
 const auto startupBytes=std::filesystem::file_size(startupPath);
 {
  EventOutbox recovered(startupPath);assert(recovered.Size()==0);assert(recovered.MaintenanceMetrics().compactions==0);assert(std::filesystem::file_size(startupPath)==startupBytes);
 }
 std::filesystem::remove(startupPath,ec);

 // The automatic maintenance threshold amortizes compaction across ACK batches.
 auto batchPath=std::filesystem::temp_directory_path()/"gplatform-outbox-batch-compaction.journal";std::filesystem::remove(batchPath,ec);
 {
  EventOutbox batched(batchPath);
  for(std::uint64_t i=1;i<=EventOutbox::CompactionAckThreshold;++i){OutboxEvent item;item.id={100000+i};item.type="retention.batch";item.payload.resize(32u*1024u,std::byte{0x2a});assert(batched.Append(std::move(item)));assert(batched.Acknowledge(EventId{100000+i}));}
  const auto metrics=batched.MaintenanceMetrics();assert(metrics.compactions==1);assert(metrics.acknowledgementsSinceCompaction==0);assert(metrics.journalBytes< EventOutbox::CompactionMinJournalBytes);
 }
 {
  EventOutbox batched(batchPath);assert(batched.Size()==0);assert(!batched.Append(OutboxEvent{.id={100001},.type="retention.batch"}));
 }
 std::filesystem::remove(batchPath,ec);

 auto autoExpiryPath=std::filesystem::temp_directory_path()/"gplatform-outbox-auto-expiry.journal";std::filesystem::remove(autoExpiryPath,ec);{EventOutbox automatic(autoExpiryPath);OutboxEvent expired;expired.id={9003};expired.type="retention.auto";expired.expiresAtUnixMs=now-1;expired.payload={std::byte{0x53},std::byte{0x45},std::byte{0x43}};assert(automatic.Append(expired));assert(automatic.Pending().empty());assert(automatic.Size()==0);assert(automatic.RetentionCompactionHealthy());assert(automatic.CompactRetention(error));}std::filesystem::remove(autoExpiryPath,ec);
 // Corrupt persisted timestamps must fail closed rather than wrap signed millisecond values.
 auto invalidInputPath=std::filesystem::temp_directory_path()/"gplatform-outbox-invalid-input-time.journal";std::filesystem::remove(invalidInputPath,ec);
 {EventOutbox invalidInput(invalidInputPath);OutboxEvent invalid;invalid.id={9301};invalid.type="timestamp.invalid";invalid.createdAtUnixMs=-1;assert(!invalidInput.Append(invalid));assert(invalidInput.Size()==0);}
 std::filesystem::remove(invalidInputPath,ec);
 auto invalidEventPath=std::filesystem::temp_directory_path()/"gplatform-outbox-corrupt-event-time.journal";std::filesystem::remove(invalidEventPath,ec);
 {EventOutbox writer(invalidEventPath);OutboxEvent valid;valid.id={9302};valid.type="timestamp.corrupt";assert(writer.Append(valid));}
 {EventJournal journal(invalidEventPath);std::vector<JournalRecord>records;std::string journalError;assert(journal.Replay([&](const JournalRecord&record){records.push_back(record);return true;},journalError));assert(records.size()==1&&records[0].payload.size()>=48);for(std::size_t i=40;i<48;++i)records[0].payload[i]=std::byte{0xff};assert(journal.Rewrite(records,journalError));}
 {bool rejected=false;try{EventOutbox recovered(invalidEventPath);}catch(const std::exception&){rejected=true;}assert(rejected);}
 std::filesystem::remove(invalidEventPath,ec);
 auto assertCorruptRetryRejected=[&](EventId retryId,std::uint64_t attempts,std::uint64_t last,std::uint64_t ack,std::uint64_t next){auto retryPath=std::filesystem::temp_directory_path()/("gplatform-outbox-corrupt-retry-"+std::to_string(retryId.value)+".journal");std::filesystem::remove(retryPath,ec);{EventOutbox writer(retryPath);OutboxEvent valid;valid.id=retryId;valid.type="retry.corrupt";assert(writer.Append(valid));}{EventJournal journal(retryPath);const auto record=RetryRecord(retryId,attempts,last,ack,next);assert(journal.Append("OutboxRetry",record));}{bool rejected=false;try{EventOutbox recovered(retryPath);}catch(const std::exception&){rejected=true;}assert(rejected);}std::filesystem::remove(retryPath,ec);};
 assertCorruptRetryRejected(EventId{9303},1,100,110,std::numeric_limits<std::uint64_t>::max());
 assertCorruptRetryRejected(EventId{9304},1,100,110,109);
 assertCorruptRetryRejected(EventId{9305},0,0,110,120);
 assertCorruptRetryRejected(EventId{9306},0,100,0,120);

}
