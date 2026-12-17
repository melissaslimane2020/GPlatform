#include "GPlatform/Project/AssetImport/CIRImportService.hpp"
#include "GPlatform/Project/AssetImport/CIRBinarySerializer.hpp"
#include <algorithm>
#include <utility>
namespace GPlatform::Project::AssetImport {
CIRImportService::CIRImportService(ImporterRegistry&i,DependencyAwareArtifactStore&a,Core::JobSystem&j)
 :m_importers(i),m_artifacts(a),m_jobs(j){}
CIRImportService::~CIRImportService(){
 std::vector<std::shared_ptr<ImportSession>> sessions;
 {std::scoped_lock lock(m_mutex);sessions=m_sessions;}
 for(auto&s:sessions)if(s)(void)s->Cancel();
 for(auto&s:sessions)if(s){try{s->Wait();}catch(...){}}
}
std::shared_ptr<ImportSession> CIRImportService::ImportAsset(
 std::string assetId,std::filesystem::path sourceRelativePath,AssetType sourceType,Core::JobPriority priority){
 if(assetId.empty()||sourceRelativePath.empty()||!m_artifacts.IsReady())return{};
 auto session=std::make_shared<ImportSession>(m_jobs);
 const auto source=sourceRelativePath.lexically_normal();
 if(!session->StartCIR([this,assetId=std::move(assetId),source,sourceType](
    std::stop_token token,const ImportSession::ProgressReporter& progress){
     return ImportAndPublish(assetId,source,sourceType,token,progress);
 },priority))return{};
 {std::scoped_lock lock(m_mutex);m_sessions.push_back(session);}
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
 const auto dependencies=m_artifacts.DiscoverDependencies(sourceRelativePath,sourceType);
 if(!dependencies){out.diagnostics=dependencies.diagnostics;return out;}
 if(cancelled()){cancelResult(ImportStage::Preflight,"CIR import cancelled after dependency discovery.");return out;}
 ImportRequest request;request.source=sourceRelativePath;request.projectRoot=m_artifacts.Load("__root_probe__").value?std::filesystem::path{}:std::filesystem::path{};
 // The importer resolves paths relative to its project root. Dependency store is
 // authoritative for this root; recover it from the source path through a manifest-free
 // root query is deliberately avoided. The service is initialized with the project root below.
 request.projectRoot=m_projectRoot;
 const auto matches=m_importers.Probe(request);
 if(matches.empty()){out.AddDiagnostic({DiagnosticSeverity::Error,ImportStage::Probe,ImportError::UnsupportedFormat,sourceRelativePath,"No CIR importer accepts this source.",0,0});return out;}
 progress(2,5,"Import source into CIR");
 auto imported=m_importers.ImportBest(request);
 if(!imported){out.diagnostics=std::move(imported.diagnostics);return out;}
 if(cancelled()){cancelResult(ImportStage::Normalize,"CIR conversion cancelled before serialization.");return out;}
 imported.value->sourcePath=sourceRelativePath.lexically_normal();
 progress(3,5,"Validate and serialize CIR");
 auto bytes=CIRBinarySerializer::Serialize(*imported.value);
 if(!bytes){out.diagnostics=std::move(bytes.diagnostics);return out;}
 if(cancelled()){cancelResult(ImportStage::Publish,"CIR import cancelled before artifact publication.");return out;}
 AssetImportManifest manifest;manifest.assetId=assetId;manifest.importerId=matches.front().importerId;
 manifest.importerVersion=1;manifest.source=*source.value;manifest.dependencies=*dependencies.value;
 ArtifactPayload payload;payload.logicalName="scene.cir";payload.bytes=std::move(*bytes.value);
 progress(4,5,"Atomically publish CIR artifact manifest");
 const auto committed=m_artifacts.Commit(std::move(manifest),{payload});
 if(!committed){out.diagnostics=committed.diagnostics;return out;}
 out.value=std::move(*imported.value);
 progress(5,5,"CIR artifacts committed");
 return out;
}
std::vector<std::string> CIRImportService::ScheduleReimportsForChangedDependency(
 const std::filesystem::path&changedRelativePath,Core::JobPriority priority){
 std::vector<std::string> scheduled;
 const auto affected=m_artifacts.FindInvalidatedDependents(changedRelativePath);
 for(const auto&id:affected){
  const auto manifest=m_artifacts.Load(id);if(!manifest)continue;
  const auto type=DetectAssetType(manifest.value->source.relativePath);
  if(type==AssetType::Unknown)continue;
  auto session=ImportAsset(id,manifest.value->source.relativePath,type,priority);
  if(session)scheduled.push_back(id);
 }
 return scheduled;
}
std::size_t CIRImportService::ActiveSessionCount()const{
 std::scoped_lock lock(m_mutex);
 return static_cast<std::size_t>(std::count_if(m_sessions.begin(),m_sessions.end(),[](const auto&s){
  if(!s)return false;const auto state=s->Progress().state;
  return state==ImportSessionState::Created||state==ImportSessionState::Running;
 }));
}
}
