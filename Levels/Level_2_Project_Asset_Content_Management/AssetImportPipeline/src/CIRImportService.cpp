#include "GPlatform/Project/AssetImport/CIRImportService.hpp"
#include "GPlatform/Project/AssetImport/CIRBinarySerializer.hpp"
#include <algorithm>
#include <utility>
namespace GPlatform::Project::AssetImport {
CIRImportService::CIRImportService(ImporterRegistry&i,DependencyAwareArtifactStore&a,Core::JobSystem&j)
 :m_importers(i),m_artifacts(a),m_jobs(j){(void)StartWatching();}
CIRImportService::~CIRImportService(){
 StopWatching();
 std::vector<std::shared_ptr<ImportSession>> sessions;
 {std::scoped_lock lock(m_mutex);for(const auto&[id,session]:m_sessions){(void)id;sessions.push_back(session);}}
 for(auto&s:sessions)if(s)(void)s->Cancel();
 for(auto&s:sessions)if(s){try{s->Wait();}catch(...){}}
}
std::shared_ptr<ImportSession> CIRImportService::ImportAsset(
 std::string assetId,std::filesystem::path sourceRelativePath,AssetType sourceType,Core::JobPriority priority){
 if(assetId.empty()||sourceRelativePath.empty()||!m_artifacts.IsReady())return{};
 const auto source=sourceRelativePath.lexically_normal();
 std::scoped_lock sessionLock(m_mutex);
 const auto existing=m_sessions.find(assetId);
 if(existing!=m_sessions.end()){
  const auto state=existing->second->Progress().state;
  if(state==ImportSessionState::Created||state==ImportSessionState::Running)return existing->second;
  m_sessions.erase(existing);
 }
 auto session=std::make_shared<ImportSession>(m_jobs);
 if(!session->StartCIR([this,assetIdCopy=assetId,source,sourceType](
    std::stop_token token,const ImportSession::ProgressReporter& progress){
     return ImportAndPublish(assetIdCopy,source,sourceType,token,progress);
 },priority))return{};
 m_sessions.emplace(std::move(assetId),session);
 return session;
}
ImportResult<CIRDocument> CIRImportService::ImportAndPublish(
 const std::string&assetId,const std::filesystem::path&sourceRelativePath,AssetType sourceType,
 std::stop_token token,const ImportSession::ProgressReporter&progress){
 ImportResult<CIRDocument> out;
 const auto cancelled=[&](){return token.stop_requested();};
 const auto cancelResult=[&](ImportStage stage,const char*message){
  out.AddDiagnostic({DiagnosticSeverity::Warning,stage,ImportError::ImportFailed,sourceRelativePath,message,0,0});
 };
 if(cancelled()){cancelResult(ImportStage::Preflight,"CIR import cancelled before source capture.");return out;}
 progress(0,5,"Capture source stamp");
 const auto source=m_artifacts.Capture(sourceRelativePath);
 if(!source){out.diagnostics=source.diagnostics;return out;}
 if(cancelled()){cancelResult(ImportStage::Preflight,"CIR import cancelled after source capture.");return out;}
 progress(1,5,"Discover transitive dependencies");
 const auto dependencies=m_artifacts.DiscoverDependencies(sourceRelativePath,sourceType,{},token);
 if(!dependencies){out.diagnostics=dependencies.diagnostics;return out;}
 if(cancelled()){cancelResult(ImportStage::Preflight,"CIR import cancelled after dependency discovery.");return out;}
 ImportRequest request;request.source=sourceRelativePath;request.projectRoot=m_artifacts.ProjectRoot();
 const auto matches=m_importers.Probe(request);
 if(matches.empty()){out.AddDiagnostic({DiagnosticSeverity::Error,ImportStage::Probe,ImportError::UnsupportedFormat,sourceRelativePath,"No CIR importer accepts this source.",0,0});return out;}
 progress(2,5,"Import source into CIR");
 auto imported=m_importers.ImportBest(request,token);
 if(!imported){out.diagnostics=std::move(imported.diagnostics);return out;}
 if(cancelled()){cancelResult(ImportStage::Normalize,"CIR conversion cancelled before serialization.");return out;}
 imported.value->sourcePath=sourceRelativePath.lexically_normal();
 progress(3,5,"Validate and serialize CIR");
 auto bytes=CIRBinarySerializer::Serialize(*imported.value);
 if(!bytes){out.diagnostics=std::move(bytes.diagnostics);return out;}
 if(cancelled()){cancelResult(ImportStage::Publish,"CIR import cancelled before artifact publication.");return out;}
 AssetImportManifest manifest;manifest.assetId=assetId;manifest.importerId=matches.front().importerId;
 manifest.importerVersion=matches.front().importerVersion;manifest.source=*source.value;manifest.dependencies=*dependencies.value;
 std::vector<ArtifactPayload> payloads;
 ArtifactPayload scenePayload;scenePayload.logicalName="scene.cir";scenePayload.bytes=std::move(*bytes.value);
 payloads.push_back(std::move(scenePayload));
 for(const auto& dependency:*dependencies.value){
  if(cancelled()){cancelResult(ImportStage::Publish,"CIR import cancelled while staging dependency artifacts.");return out;}
  auto dependencyBytes=m_artifacts.ReadSource(dependency.relativePath);
  if(!dependencyBytes){out.diagnostics=std::move(dependencyBytes.diagnostics);return out;}
  ArtifactPayload dependencyPayload;
  dependencyPayload.logicalName="dependency/"+dependency.relativePath.generic_string();
  dependencyPayload.bytes=std::move(*dependencyBytes.value);
  payloads.push_back(std::move(dependencyPayload));
 }
 progress(4,5,"Atomically publish CIR and dependency artifacts");
 const auto committed=m_artifacts.Commit(std::move(manifest),payloads);
 if(!committed){out.diagnostics=committed.diagnostics;return out;}
 out.value=std::move(*imported.value);
 progress(5,5,"CIR artifacts committed");
 return out;
}
std::vector<std::string> CIRImportService::ScheduleReimportsForChangedDependency(
 const std::filesystem::path&changedRelativePath,Core::JobPriority priority){
 std::vector<std::string> scheduled;
 auto scanPath=changedRelativePath;
 if(!changedRelativePath.empty()) {
  std::error_code fileError;
  if(!std::filesystem::is_regular_file(m_artifacts.ProjectRoot()/changedRelativePath,fileError)||fileError)
   scanPath.clear(); // directory changes, deletions and renames require a full manifest freshness scan
 }
 const auto affected=m_artifacts.FindInvalidatedDependents(scanPath,m_importers.DiscoverVersions());
 for(const auto&id:affected){
  const auto manifest=m_artifacts.Load(id);if(!manifest)continue;
  const auto type=DetectAssetType(manifest.value->source.relativePath);
  if(type==AssetType::Unknown)continue;
  // If another file event arrives while this asset is importing, stop the
  // stale generation and wait before queuing a fresh import against current bytes.
  std::shared_ptr<ImportSession> active;
  {
   std::scoped_lock lock(m_mutex);
   const auto found=m_sessions.find(id);
   if(found!=m_sessions.end()&&found->second) {
    const auto state=found->second->Progress().state;
    if(state==ImportSessionState::Created||state==ImportSessionState::Running)active=found->second;
   }
  }
  if(active) {
   (void)active->Cancel();
   try { active->Wait(); } catch(...) {}
  }
  auto session=ImportAsset(id,manifest.value->source.relativePath,type,priority);
  if(session)scheduled.push_back(id);
 }
 return scheduled;
}
std::size_t CIRImportService::ActiveSessionCount()const{
 std::scoped_lock lock(m_mutex);
 return static_cast<std::size_t>(std::count_if(m_sessions.begin(),m_sessions.end(),[](const auto&entry){
  if(!entry.second)return false;const auto state=entry.second->Progress().state;
  return state==ImportSessionState::Created||state==ImportSessionState::Running;
 }));
}
bool CIRImportService::StartWatching(){
 std::scoped_lock lock(m_mutex);
 if(m_watcher&&m_watcher->IsRunning())return true;
 std::vector<std::filesystem::path> excluded;
 const auto projectRoot=m_artifacts.ProjectRoot().lexically_normal();
 const auto cacheRoot=m_artifacts.CacheRoot().lexically_normal();
 const auto cacheRelative=cacheRoot.lexically_relative(projectRoot);
 if(cacheRelative==std::filesystem::path(".")) {
  excluded.push_back(cacheRoot/"manifests");
  excluded.push_back(cacheRoot/"blobs");
 } else if(!cacheRelative.empty()&&!cacheRelative.is_absolute()&&
    cacheRelative.begin()->native()!=L"..") excluded.push_back(cacheRoot);
 auto watcher=std::make_unique<AssetImportFileWatcher>(
  projectRoot,
  [this](const std::filesystem::path& changed){(void)ScheduleReimportsForChangedDependency(changed);},
  std::move(excluded));
 if(!watcher->Start())return false;
 m_watcher=std::move(watcher);
 return true;
}
bool CIRImportService::IsWatching()const{
 std::scoped_lock lock(m_mutex);
 return m_watcher&&m_watcher->IsRunning();
}
void CIRImportService::StopWatching()noexcept{
 std::unique_ptr<AssetImportFileWatcher> watcher;
 {std::scoped_lock lock(m_mutex);watcher=std::move(m_watcher);}
 if(watcher)watcher->Stop();
}
}
