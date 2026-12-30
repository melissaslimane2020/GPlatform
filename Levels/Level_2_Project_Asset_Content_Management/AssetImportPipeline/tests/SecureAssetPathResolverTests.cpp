#include "GPlatform/Project/AssetImport/SecureAssetPathResolver.hpp"
#include "GPlatform/Project/AssetPipeline.hpp"
#include "GPlatform/Project/AssetImport/ImportSession.hpp"
#include "GPlatform/Project/AssetImport/ImporterRegistry.hpp"
#include "GPlatform/Project/AssetImport/ContentAddressedStore.hpp"
#include "GPlatform/Project/AssetImport/DependencyAwareArtifactStore.hpp"
#include "GPlatform/Project/AssetImport/CIRBinarySerializer.hpp"
#include "GPlatform/Project/AssetImport/CIRImportService.hpp"
#include "GPlatform/Project/AssetImport/AssetImportFileWatcher.hpp"
#include "GPlatform/Project/AssetImport/ImageDecoder.hpp"
#include "GPlatform/Core/JobSystem.hpp"
#include <algorithm>
#include <cassert>
#include <chrono>
#include <cstring>
#include <cmath>
#include <filesystem>
#include <fstream>
#include <string>
#include <span>
#include <thread>
#include <unordered_map>
namespace {
class TemporaryDirectory final {
public:
 TemporaryDirectory() {
  const auto stamp=std::chrono::steady_clock::now().time_since_epoch().count();
  m_path=std::filesystem::temp_directory_path()/("GPlatformAssetImportSecurity_"+std::to_string(stamp));
  std::filesystem::create_directories(m_path/"Assets"/"Models");
  std::filesystem::create_directories(m_path/"Assets"/"Textures");
 }
 ~TemporaryDirectory(){std::error_code ec;std::filesystem::remove_all(m_path,ec);}
 const std::filesystem::path& Path() const noexcept{return m_path;}
private: std::filesystem::path m_path;
};
void WriteFile(const std::filesystem::path& path,const std::string& data){
 std::ofstream out(path,std::ios::binary);out.write(data.data(),static_cast<std::streamsize>(data.size()));assert(out.good());
}
}
int main(){
 using namespace GPlatform::Project::AssetImport;
 using namespace GPlatform::Project;
 TemporaryDirectory temp; const auto root=temp.Path();
 WriteFile(root/"Assets"/"Models"/"mesh.obj","v 0 0 0\n");
 WriteFile(root/"Assets"/"Models"/"triangle.obj",
  "v 0 0 0\nv 1 0 0\nv 0 1 0\nf 1 2 3\n");
 WriteFile(root/"Assets"/"Models"/"concave.obj",
  "v 0 0 0\nv 2 0 0\nv 2 1 0\nv 1 1 0\nv 1 2 0\nv 0 2 0\nf 1 2 3 4 5 6\n");
 WriteFile(root/"Assets"/"Models"/"materials.mtl",
  "newmtl red\nKd 1 0 0\nnewmtl blue\nKd 0 0 1\n");
 WriteFile(root/"Assets"/"Textures"/"albedo.png","texture-v1");
 WriteFile(root/"Assets"/"Models"/"dependency.obj",
  "mtllib materials.mtl\nv 0 0 0\nv 1 0 0\nv 0 1 0\nf 1 2 3\n");
 WriteFile(root/"Assets"/"Models"/"materials.mtl",
  "newmtl surface\nmap_Kd ../Textures/albedo.png\n");
 WriteFile(root/"Assets"/"Textures"/"albedo map.png","image");
 WriteFile(root.parent_path()/"outside.obj","outside");
 WriteFile(root.parent_path()/"outside.bin",std::string(42,'\0'));
 WriteFile(root/"Assets"/"Models"/"escape.gltf",R"json({
  "asset":{"version":"2.0"},
  "buffers":[{"uri":"../../../outside.bin","byteLength":42}],
  "bufferViews":[
   {"buffer":0,"byteOffset":0,"byteLength":36,"target":34962},
   {"buffer":0,"byteOffset":36,"byteLength":6,"target":34963}
  ],
  "accessors":[
   {"bufferView":0,"componentType":5126,"count":3,"type":"VEC3","min":[0,0,0],"max":[1,1,0]},
   {"bufferView":1,"componentType":5123,"count":3,"type":"SCALAR"}
  ],
  "meshes":[{"primitives":[{"attributes":{"POSITION":0},"indices":1}]}],
  "nodes":[{"mesh":0}],
  "scenes":[{"nodes":[0]}],
  "scene":0
 })json");
 SecureAssetPathResolver resolver(root); assert(resolver.IsReady());
 ImportLimits limits; ResolvedAssetFile resolved; ImportDiagnostic diagnostic;
 assert(resolver.ResolveProjectFile("Assets/Models/mesh.obj",limits,resolved,diagnostic));
 assert(resolved.sizeBytes==8); assert(resolved.absolutePath.filename()=="mesh.obj");
 auto triangle=AssetPipeline::ImportObj(root/"Assets"/"Models"/"triangle.obj");
 assert(triangle && triangle->vertices.size()==3 && triangle->indices.size()==3);
 auto concave=AssetPipeline::ImportObj(root/"Assets"/"Models"/"concave.obj");
 assert(concave && concave->indices.size()==12);
 double triangulatedArea=0.0;
 for(std::size_t i=0;i<concave->indices.size();i+=3) {
  const auto& a=concave->vertices[concave->indices[i]].position;
  const auto& b=concave->vertices[concave->indices[i+1]].position;
  const auto& d=concave->vertices[concave->indices[i+2]].position;
  triangulatedArea+=std::abs((b[0]-a[0])*(d[1]-a[1])-(b[1]-a[1])*(d[0]-a[0]))*0.5;
 }
 assert(std::abs(triangulatedArea-3.0)<1.0e-6);
 ImportLimits geometryLimits;
 geometryLimits.maxVertices=2;
 assert(!AssetPipeline::ImportObj(root/"Assets"/"Models"/"triangle.obj",geometryLimits));
 geometryLimits=ImportLimits{};
 geometryLimits.maxIndices=2;
 assert(!AssetPipeline::ImportObj(root/"Assets"/"Models"/"triangle.obj",geometryLimits));
 ImportLimits materialLimits;
 materialLimits.maxMaterials=1;
 assert(!AssetPipeline::ImportMtlLibrary(root/"Assets"/"Models"/"materials.mtl",materialLimits));
 assert(!resolver.ResolveProjectFile("../outside.obj",limits,resolved,diagnostic));
 assert(diagnostic.code==ImportError::PathTraversalRejected);
 assert(!resolver.ResolveProjectFile(root.parent_path()/"outside.obj",limits,resolved,diagnostic));
 assert(diagnostic.code==ImportError::AbsolutePathRejected);
 assert(!resolver.ResolveProjectFile("Assets/Missing.obj",limits,resolved,diagnostic));
 assert(diagnostic.code==ImportError::SourceNotFound);
 assert(resolver.ResolveDependencyFile(root/"Assets"/"Models"/"mesh.obj","../Textures/albedo map.png",limits,resolved,diagnostic));
 assert(resolved.absolutePath.filename()=="albedo map.png");
 assert(!resolver.ResolveDependencyFile(root/"Assets"/"Models"/"mesh.obj","../../../outside.obj",limits,resolved,diagnostic));
 assert(diagnostic.code==ImportError::PathOutsideProject);
 assert(!AssetPipeline::ImportInterchange(root/"Assets"/"Models"/"escape.gltf",ImportLimits{},root));
 std::stop_source preCancelled; preCancelled.request_stop();
 assert(!AssetPipeline::ImportInterchange(root/"Assets"/"Models"/"triangle.obj",ImportLimits{},root,preCancelled.get_token()));
 const auto cancelledCIR=CIRInterchangeImporter::ImportAssimp("Assets/Models/triangle.obj",root,ImportLimits{},preCancelled.get_token());
 assert(!cancelledCIR);
 ImageDecoderRegistry imageDecoders;
 assert(imageDecoders.DiscoverCapabilities().size()==1);
 std::string ppm="P6\n1 1\n255\n";
 ppm.push_back(static_cast<char>(255)); ppm.push_back('\0'); ppm.push_back('\0');
 const auto ppmBytes=std::as_bytes(std::span(ppm.data(),ppm.size()));
 const auto decodedPpm=imageDecoders.Decode(ppmBytes);
 assert(decodedPpm && decodedPpm.value->width==1 && decodedPpm.value->height==1);
 assert(decodedPpm.value->rgba8.size()==4 && decodedPpm.value->rgba8[0]==255 && decodedPpm.value->rgba8[3]==255);
 WriteFile(root/"Assets"/"Textures"/"portable.ppm",ppm);
 const auto importedTexture=AssetPipeline::ImportTexture(root/"Assets"/"Textures"/"portable.ppm");
 assert(importedTexture && importedTexture->width==1 && importedTexture->height==1 &&
        importedTexture->rgba8.size()==4 && importedTexture->rgba8[0]==255);
 ImageDecodeLimits tinyImageBudget; tinyImageBudget.maxDimension=0;
 assert(!imageDecoders.Decode(ppmBytes,tinyImageBudget));
 SecureAssetFileReader secureReader(root);
 assert(secureReader.IsReady());
 const auto pinnedRead=secureReader.Read("Assets/Models/triangle.obj");
 assert(pinnedRead && !pinnedRead.value->empty());
 const auto pinnedStamp=secureReader.Capture("Assets/Models/triangle.obj");
 assert(pinnedStamp && pinnedStamp.value->sizeBytes==pinnedRead.value->size());
 const auto escapedRead=secureReader.Read("../outside.obj");
 assert(!escapedRead);
 DependencyAwareArtifactStore dependencyStore(root,root/"ImportCache");
 assert(dependencyStore.IsReady());
 const auto cancelledDiscovery=dependencyStore.DiscoverDependencies("Assets/Models/dependency.obj",GPlatform::Project::AssetType::Model,{},preCancelled.get_token());
 assert(!cancelledDiscovery);
 const auto transitive=dependencyStore.DiscoverDependencies("Assets/Models/dependency.obj",GPlatform::Project::AssetType::Model);
 assert(transitive && transitive.value->size()==2);
 const auto dependencySource=dependencyStore.Capture("Assets/Models/dependency.obj");
 assert(dependencySource);
 AssetImportManifest manifest;
 manifest.assetId="asset-model-001"; manifest.importerId="gplatform.assimp.cir";
 manifest.source=*dependencySource.value; manifest.dependencies=*transitive.value;
 std::string artifactA="normalized-scene";
 std::string artifactB="thumbnail-payload";
 std::vector<ArtifactPayload> artifactPayloads{
  {"scene.cir",std::vector<std::byte>(std::as_bytes(std::span(artifactA.data(),artifactA.size())).begin(),
                                      std::as_bytes(std::span(artifactA.data(),artifactA.size())).end())},
  {"preview.bin",std::vector<std::byte>(std::as_bytes(std::span(artifactB.data(),artifactB.size())).begin(),
                                        std::as_bytes(std::span(artifactB.data(),artifactB.size())).end())}};
 const auto committed=dependencyStore.Commit(manifest,artifactPayloads);
 assert(committed && committed.value->artifacts.size()==2);
 assert(dependencyStore.IsFresh("asset-model-001"));
 assert(dependencyStore.IsFresh("asset-model-001","gplatform.assimp.cir",1));
 assert(!dependencyStore.IsFresh("asset-model-001","gplatform.assimp.cir",2));
 const std::unordered_map<std::string,std::uint32_t> upgradedImporter{{"gplatform.assimp.cir",2}};
 const auto toolInvalidated=dependencyStore.FindInvalidatedDependents({},upgradedImporter);
 assert(toolInvalidated.size()==1 && toolInvalidated.front()=="asset-model-001");
 const auto cachedScene=dependencyStore.ReadArtifact("asset-model-001","scene.cir");
 assert(cachedScene && cachedScene.value->size()==artifactA.size());
 // A newly introduced transitive edge must invalidate even when the event
 // names the new file, which is absent from the previous manifest's reverse graph.
 WriteFile(root/"Assets"/"Textures"/"albedo-new.png","texture-new");
 WriteFile(root/"Assets"/"Models"/"materials.mtl",
  "newmtl surface\nmap_Kd ../Textures/albedo.png\nmap_Kd ../Textures/albedo-new.png\n");
 const auto graphInvalidated=dependencyStore.FindInvalidatedDependents("Assets/Textures/albedo-new.png");
 assert(graphInvalidated.size()==1 && graphInvalidated.front()=="asset-model-001");
 assert(!dependencyStore.IsFresh("asset-model-001"));
 WriteFile(root/"Assets"/"Textures"/"albedo.png","texture-v2");
 const auto invalidated=dependencyStore.FindInvalidatedDependents("Assets/Textures/albedo.png");
 assert(invalidated.size()==1 && invalidated.front()=="asset-model-001");
 assert(!dependencyStore.IsFresh("asset-model-001"));
 assert(!dependencyStore.Commit(manifest,artifactPayloads));
 assert(dependencyStore.Invalidate("asset-model-001"));
 assert(!dependencyStore.Load("asset-model-001"));
 std::string shaPayload="abc";
 const auto shaBytes=std::as_bytes(std::span(shaPayload.data(),shaPayload.size()));
 const auto sha=ContentHash::Compute(shaBytes);
 assert(sha && sha.value->Hex()=="ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad");
 ContentAddressedStore contentStore(root/"Cache");
 assert(contentStore.IsReady());
 const auto storedHash=contentStore.Put(shaBytes);
 assert(storedHash && *storedHash.value==*sha.value);
 const auto loadedBlob=contentStore.Get(*storedHash.value,16);
 assert(loadedBlob && loadedBlob.value->size()==3);
 assert(std::memcmp(loadedBlob.value->data(),shaPayload.data(),3)==0);
 assert(contentStore.Contains(*storedHash.value));
 assert(contentStore.Erase(*storedHash.value));

 // Manifest-rooted GC retains committed artifacts and removes unreachable blobs.
 DependencyAwareArtifactStore gcStore(root,root/"GarbageCollectionCache");
 assert(gcStore.IsReady());
 const auto gcSource=gcStore.Capture("Assets/Models/triangle.obj");
 assert(gcSource);
 AssetImportManifest gcManifest;
 gcManifest.assetId="gc-live-asset";gcManifest.importerId="gc-test";gcManifest.source=*gcSource.value;
 std::string liveBytes="manifest-referenced-payload",orphanBytes="orphan-payload";
 const auto liveSpan=std::as_bytes(std::span(liveBytes.data(),liveBytes.size()));
 const auto orphanSpan=std::as_bytes(std::span(orphanBytes.data(),orphanBytes.size()));
 std::vector<ArtifactPayload> gcPayloads{{"scene.cir",std::vector<std::byte>(liveSpan.begin(),liveSpan.end())}};
 assert(gcStore.Commit(gcManifest,gcPayloads));
 ContentAddressedStore gcBlobWriter(root/"GarbageCollectionCache"/"blobs");
 const auto orphanHash=gcBlobWriter.Put(orphanSpan);
 assert(orphanHash);
 const auto gcReport=gcStore.CollectGarbage();
 assert(gcReport && gcReport.value->removed==1 && gcReport.value->bytesFreed==orphanBytes.size());
 assert(gcStore.ReadArtifact("gc-live-asset","scene.cir"));
 assert(!gcBlobWriter.Get(*orphanHash.value));
 std::string protectedOrphanBytes="must-survive-invalid-manifest";
 const auto protectedOrphanSpan=std::as_bytes(std::span(protectedOrphanBytes.data(),protectedOrphanBytes.size()));
 const auto protectedOrphan=gcBlobWriter.Put(protectedOrphanSpan);
 assert(protectedOrphan);
 const std::string gcAssetId="gc-live-asset";
 const auto gcIdBytes=std::as_bytes(std::span(gcAssetId.data(),gcAssetId.size()));
 const auto gcIdHash=ContentHash::Compute(gcIdBytes);
 assert(gcIdHash);
 WriteFile(root/"GarbageCollectionCache"/"manifests"/(gcIdHash.value->Hex()+".manifest"),"corrupt-manifest");
 assert(!gcStore.CollectGarbage());
 assert(gcBlobWriter.Get(*protectedOrphan.value));

 ImporterRegistry importerRegistry;
 auto assimpImporter=CreateAssimpCIRImporter();
 assert(importerRegistry.Register(assimpImporter));
 const auto registeredVersions=importerRegistry.DiscoverVersions();
 assert(registeredVersions.at("gplatform.assimp.cir")==1);
 assert(!importerRegistry.Register(assimpImporter));
 ImportRequest probeRequest; probeRequest.source="Assets/Models/escape.gltf"; probeRequest.projectRoot=root;
 const auto probeMatches=importerRegistry.Probe(probeRequest);
 assert(!probeMatches.empty() && probeMatches.front().importerId=="gplatform.assimp.cir" && probeMatches.front().importerVersion==1);
 assert(importerRegistry.DiscoverCapabilities().size()==1);
 const auto rejectedCIR=importerRegistry.ImportBest(probeRequest);
 assert(!rejectedCIR.Succeeded());
 assert(importerRegistry.Unregister("gplatform.assimp.cir"));
 assert(importerRegistry.Size()==0);

 // End-to-end CIR cache publication and dependency-triggered reimport.
 WriteFile(root/"Assets"/"Models"/"auto.obj",
  "mtllib auto.mtl\nv 0 0 0\nv 1 0 0\nv 0 1 0\nusemtl surface\nf 1 2 3\n");
 WriteFile(root/"Assets"/"Models"/"auto.mtl",
  "newmtl surface\nKd 0.8 0.4 0.2\nmap_Kd ../Textures/auto.png\n");
 WriteFile(root/"Assets"/"Textures"/"auto.png","texture-initial");
 DependencyAwareArtifactStore cirStore(root,root/"CIRImportCache");
 ImporterRegistry cirRegistry;
 assert(cirRegistry.Register(CreateAssimpCIRImporter()));
 {
  GPlatform::Core::JobSystem cirJobs;
  assert(cirJobs.Start(2));
  {
   CIRImportService cirService(cirRegistry,cirStore,cirJobs);
   assert(cirService.IsWatching());
   cirService.StopWatching(); // Keep the explicit dependency-scheduler assertions isolated.
   auto firstSession=cirService.ImportAsset("auto-asset","Assets/Models/auto.obj",GPlatform::Project::AssetType::Model);
   assert(firstSession);
   firstSession->Wait();
   assert(firstSession->Progress().state==ImportSessionState::Succeeded);
   const auto firstCIR=firstSession->CIRResult();
   assert(firstCIR && !firstCIR.value->meshes.empty());
   const auto firstManifest=cirStore.Load("auto-asset");
   assert(firstManifest && firstManifest.value->artifacts.size()==3);
   const auto firstArtifact=cirStore.ReadArtifact("auto-asset","scene.cir");
   assert(firstArtifact);
   const auto decodedFirst=CIRBinarySerializer::Deserialize(*firstArtifact.value);
   assert(decodedFirst && decodedFirst.value->meshes.size()==firstCIR.value->meshes.size());
   const auto deterministicAgain=CIRBinarySerializer::Serialize(*firstCIR.value);
   assert(deterministicAgain && *deterministicAgain.value==*firstArtifact.value);
   auto corruptedCIR=*firstArtifact.value;
   corruptedCIR.front()=std::byte{0};
   assert(!CIRBinarySerializer::Deserialize(corruptedCIR));
   auto unsupportedSchema=*firstArtifact.value;
   unsupportedSchema[8]=std::byte{2};
   assert(!CIRBinarySerializer::Deserialize(unsupportedSchema));
   ImportLimits undersizedCIRBudget;
   undersizedCIRBudget.maxTotalWorkingBytes=firstArtifact.value->size()-1;
   assert(!CIRBinarySerializer::Deserialize(*firstArtifact.value,undersizedCIRBudget));
   const auto firstTexture=std::find_if(firstManifest.value->artifacts.begin(),firstManifest.value->artifacts.end(),[](const auto&a){return a.logicalName=="dependency/Assets/Textures/auto.png";});
   assert(firstTexture!=firstManifest.value->artifacts.end());
   const auto firstTextureHash=firstTexture->hash;
   WriteFile(root/"Assets"/"Textures"/"auto.png","texture-changed-content");
   const auto scheduled=cirService.ScheduleReimportsForChangedDependency("Assets/Textures/auto.png");
   assert(scheduled.size()==1 && scheduled.front()=="auto-asset");
   while(cirService.ActiveSessionCount()!=0) std::this_thread::yield();
   const auto secondManifest=cirStore.Load("auto-asset");
   assert(secondManifest && cirStore.IsFresh("auto-asset"));
   assert(secondManifest.value->artifacts.size()==3);
   const auto secondTexture=std::find_if(secondManifest.value->artifacts.begin(),secondManifest.value->artifacts.end(),[](const auto&a){return a.logicalName=="dependency/Assets/Textures/auto.png";});
   assert(secondTexture!=secondManifest.value->artifacts.end() && !(secondTexture->hash==firstTextureHash));
   const auto secondArtifact=cirStore.ReadArtifact("auto-asset","scene.cir");
   assert(secondArtifact && CIRBinarySerializer::Deserialize(*secondArtifact.value));
   const auto secondMaterial=std::find_if(secondManifest.value->artifacts.begin(),secondManifest.value->artifacts.end(),[](const auto&a){return a.logicalName=="dependency/Assets/Models/auto.mtl";});
   assert(secondMaterial!=secondManifest.value->artifacts.end());
   const auto secondMaterialHash=secondMaterial->hash;
   WriteFile(root/"Assets"/"Models"/"auto.mtl",
    "newmtl surface\nKd 0.2 0.7 0.9\nmap_Kd ../Textures/auto.png\n");
   const auto mtlScheduled=cirService.ScheduleReimportsForChangedDependency("Assets/Models/auto.mtl");
   assert(mtlScheduled.size()==1 && mtlScheduled.front()=="auto-asset");
   while(cirService.ActiveSessionCount()!=0) std::this_thread::yield();
   const auto thirdManifest=cirStore.Load("auto-asset");
   assert(thirdManifest && cirStore.IsFresh("auto-asset"));
   const auto thirdMaterial=std::find_if(thirdManifest.value->artifacts.begin(),thirdManifest.value->artifacts.end(),[](const auto&a){return a.logicalName=="dependency/Assets/Models/auto.mtl";});
   assert(thirdMaterial!=thirdManifest.value->artifacts.end() && !(thirdMaterial->hash==secondMaterialHash));
   const auto thirdArtifact=cirStore.ReadArtifact("auto-asset","scene.cir");
   assert(thirdArtifact && CIRBinarySerializer::Deserialize(*thirdArtifact.value));

   // The independent recursive watcher must trigger the same real reimport path.
   const auto thirdTexture=std::find_if(thirdManifest.value->artifacts.begin(),thirdManifest.value->artifacts.end(),[](const auto&a){return a.logicalName=="dependency/Assets/Textures/auto.png";});
   assert(thirdTexture!=thirdManifest.value->artifacts.end());
   const auto thirdTextureHash=thirdTexture->hash;
   assert(cirService.StartWatching());
   WriteFile(root/"Assets"/"Textures"/"auto.png","texture-changed-by-native-watcher");
   const auto watchDeadline=std::chrono::steady_clock::now()+std::chrono::seconds(8);
   bool watcherPublished=false;
   while(std::chrono::steady_clock::now()<watchDeadline) {
    const auto watchedManifest=cirStore.Load("auto-asset");
    if(watchedManifest) {
     const auto watchedTexture=std::find_if(watchedManifest.value->artifacts.begin(),watchedManifest.value->artifacts.end(),[](const auto&a){return a.logicalName=="dependency/Assets/Textures/auto.png";});
     if(watchedTexture!=watchedManifest.value->artifacts.end() && !(watchedTexture->hash==thirdTextureHash) && cirStore.IsFresh("auto-asset")) {
      watcherPublished=true;break;
     }
    }
    std::this_thread::sleep_for(std::chrono::milliseconds(10));
   }
   cirService.StopWatching();
   assert(!cirService.IsWatching());
   assert(watcherPublished);
  }
  assert(cirJobs.Shutdown().completed);
 }

 GPlatform::Core::JobSystem jobs;
 assert(jobs.Start(2));
 {
  ImportSession session(jobs);
  assert(session.Start([modelPath=root/"Assets"/"Models"/"triangle.obj"](
   std::stop_token token,const ImportSession::ProgressReporter& progress) {
    ImportResult<std::shared_ptr<GPlatform::Project::MeshAsset>> result;
    if(token.stop_requested()) return result;
    progress(1,1,"OBJ parse");
    result.value=GPlatform::Project::AssetPipeline::ImportObj(modelPath);
    return result;
   }));
  session.Wait();
  assert(session.Progress().state==ImportSessionState::Succeeded);
  assert(session.Result().Succeeded());
 }
 {
  ImportSession session(jobs);
  assert(session.Start([](std::stop_token token,const ImportSession::ProgressReporter& progress) {
   ImportResult<std::shared_ptr<GPlatform::Project::MeshAsset>> result;
   progress(0,1,"Cooperative wait");
   while(!token.stop_requested()) std::this_thread::yield();
   return result;
  }));
  assert(session.Cancel());
  session.Wait();
  assert(session.Progress().state==ImportSessionState::Cancelled);
 }
 assert(jobs.Shutdown().completed);
 assert(!resolver.ResolveProjectFile("https://example.invalid/model.obj",limits,resolved,diagnostic));
 assert(diagnostic.code==ImportError::AbsolutePathRejected);
 std::error_code symlinkError;
 std::filesystem::create_symlink(root.parent_path()/"outside.obj",root/"Assets"/"Models"/"escape.obj",symlinkError);
 if(!symlinkError) {
  assert(!resolver.ResolveProjectFile("Assets/Models/escape.obj",limits,resolved,diagnostic));
  assert(diagnostic.code==ImportError::PathOutsideProject);
  assert(!secureReader.Read("Assets/Models/escape.obj"));
  assert(!GPlatform::Project::AssetPipeline::ImportObj(root/"Assets"/"Models"/"escape.obj"));
 }
 limits.maxSourceFileBytes=4;
 assert(!resolver.ResolveProjectFile("Assets/Models/mesh.obj",limits,resolved,diagnostic));
 assert(diagnostic.code==ImportError::SourceTooLarge);
 SecureAssetPathResolver invalidRoot(root/"missing"); assert(!invalidRoot.IsReady());
 assert(!invalidRoot.ResolveProjectFile("Assets/Models/mesh.obj",limits,resolved,diagnostic));
 return 0;
}