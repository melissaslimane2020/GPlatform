#include "GPlatform/DependencyGraph/SnapshotRepository.hpp"

namespace GPlatform::DependencyGraph {
Result<void> SnapshotRepository::Save(const SnapshotPtr& snapshot) {
  if(!snapshot)return Result<void>::Failure(detail::MakeError(ErrorCode::InvalidArgument,"Cannot persist an empty snapshot"));if(schema_version_.empty()||policy_version_.empty())return Result<void>::Failure(detail::MakeError(ErrorCode::InvalidArgument,"Snapshot schema and policy versions must be non-empty"));if(!snapshot_repository_detail::ValidSnapshotId(snapshot->Id()))return Result<void>::Failure(detail::MakeError(ErrorCode::InvalidArgument,"Snapshot ID is not a safe repository filename",snapshot->Id()));
  std::error_code ec;std::filesystem::create_directories(root_,ec);if(ec)return Result<void>::Failure(detail::MakeError(ErrorCode::InvalidState,"Cannot create snapshot repository: "+ec.message()));
  const auto destination=FileFor(snapshot->Id());if(std::filesystem::exists(destination,ec))return Result<void>::Failure(detail::MakeError(ErrorCode::AlreadyExists,"Snapshot already exists",snapshot->Id()));
  const auto temporary=destination.string()+".tmp-"+detail::NewStoreIdentity();{std::ofstream out(temporary,std::ios::binary|std::ios::trunc);if(!out||!snapshot_repository_detail::WriteSnapshot(out,*snapshot,schema_version_,policy_version_)){out.close();std::filesystem::remove(temporary,ec);return Result<void>::Failure(detail::MakeError(ErrorCode::InvalidState,"Snapshot serialization failed",snapshot->Id()));}out.flush();if(!out){out.close();std::filesystem::remove(temporary,ec);return Result<void>::Failure(detail::MakeError(ErrorCode::InvalidState,"Snapshot flush failed",snapshot->Id()));}}
  std::filesystem::rename(temporary,destination,ec);if(ec){const auto message=ec.message();std::error_code cleanupError;std::filesystem::remove(temporary,cleanupError);return Result<void>::Failure(detail::MakeError(ErrorCode::InvalidState,"Atomic snapshot publish failed: "+message,snapshot->Id()));}
  const auto history=root_/"history.log";{std::ofstream log(history,std::ios::app);if(!log){std::filesystem::remove(destination,ec);return Result<void>::Failure(detail::MakeError(ErrorCode::InvalidState,"Cannot append snapshot audit history",snapshot->Id()));}log<<snapshot->Revision()<<' '<<snapshot->Id()<<' '<<schema_version_<<' '<<policy_version_<<' '<<GraphFingerprint::Compute(*snapshot)<<'\n';log.flush();if(!log){log.close();std::filesystem::remove(destination,ec);return Result<void>::Failure(detail::MakeError(ErrorCode::InvalidState,"Snapshot audit history write failed",snapshot->Id()));}}
  auto pruned=Prune();if(!pruned)return pruned;return Result<void>::Success();
 
}

Result<SnapshotPtr> SnapshotRepository::Load(const std::string& id) const {
  if(!snapshot_repository_detail::ValidSnapshotId(id))return Result<SnapshotPtr>::Failure(detail::MakeError(ErrorCode::InvalidArgument,"Snapshot ID is not a safe repository filename",id));
  std::ifstream in(FileFor(id),std::ios::binary);if(!in)return Result<SnapshotPtr>::Failure(detail::MakeError(ErrorCode::NotFound,"Historical snapshot not found",id));
  auto decoded=snapshot_repository_detail::ReadSnapshot(in);if(!decoded||decoded->id!=id||decoded->schema_version!=schema_version_||decoded->policy_version!=policy_version_)return Result<SnapshotPtr>::Failure(detail::MakeError(ErrorCode::InvalidArgument,"Snapshot file is corrupt or incompatible",id));const auto expectedFingerprint=decoded->fingerprint;auto snapshot=SnapshotPtr(new Snapshot(std::move(decoded->id),decoded->revision,std::move(decoded->context),std::move(decoded->nodes),std::move(decoded->edges)));if(!expectedFingerprint.empty()&&GraphFingerprint::Compute(*snapshot)!=expectedFingerprint)return Result<SnapshotPtr>::Failure(detail::MakeError(ErrorCode::InvalidArgument,"Snapshot fingerprint verification failed",id));return Result<SnapshotPtr>::Success(std::move(snapshot));
 
}

Result<std::vector<SnapshotMetadata>> SnapshotRepository::List() const {
  std::vector<SnapshotMetadata> items;std::error_code ec;if(!std::filesystem::exists(root_,ec))return Result<std::vector<SnapshotMetadata>>::Success({});
  for(const auto& entry:std::filesystem::directory_iterator(root_,ec)){if(ec)return Result<std::vector<SnapshotMetadata>>::Failure(detail::MakeError(ErrorCode::InvalidState,"Cannot enumerate snapshot repository: "+ec.message()));if(entry.path().extension()!=".gpg")continue;std::ifstream in(entry.path(),std::ios::binary);auto decoded=snapshot_repository_detail::ReadSnapshot(in);if(!decoded)return Result<std::vector<SnapshotMetadata>>::Failure(detail::MakeError(ErrorCode::InvalidArgument,"Corrupt snapshot encountered",entry.path().filename().string()));const auto expectedFingerprint=decoded->fingerprint;auto snapshot=SnapshotPtr(new Snapshot(decoded->id,decoded->revision,std::move(decoded->context),std::move(decoded->nodes),std::move(decoded->edges)));const auto actualFingerprint=GraphFingerprint::Compute(*snapshot);if(!expectedFingerprint.empty()&&actualFingerprint!=expectedFingerprint)return Result<std::vector<SnapshotMetadata>>::Failure(detail::MakeError(ErrorCode::InvalidArgument,"Snapshot fingerprint verification failed",entry.path().filename().string()));items.push_back({snapshot->Id(),actualFingerprint,decoded->schema_version,decoded->policy_version,snapshot->Revision()});}
  std::sort(items.begin(),items.end(),[](const auto&a,const auto&b){return a.revision==b.revision?a.id<b.id:a.revision<b.revision;});return Result<std::vector<SnapshotMetadata>>::Success(std::move(items));
 
}

Result<void> SnapshotRepository::Prune() {
  if(retention_.maximum_snapshots==0)return Result<void>::Success();auto listed=List();if(!listed)return Result<void>::Failure(listed.Failure());auto& items=listed.Value();if(items.size()<=retention_.maximum_snapshots)return Result<void>::Success();
  const auto removeCount=items.size()-retention_.maximum_snapshots;for(std::size_t i=0;i<removeCount;++i){std::error_code ec;std::filesystem::remove(FileFor(items[i].id),ec);if(ec)return Result<void>::Failure(detail::MakeError(ErrorCode::InvalidState,"Snapshot retention cleanup failed: "+ec.message(),items[i].id));}return Result<void>::Success();
 
}
}
