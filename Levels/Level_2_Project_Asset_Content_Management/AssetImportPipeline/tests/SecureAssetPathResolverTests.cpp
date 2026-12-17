#include "GPlatform/Project/AssetImport/SecureAssetPathResolver.hpp"
#include <cassert>
#include <chrono>
#include <filesystem>
#include <fstream>
#include <string>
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
 TemporaryDirectory temp; const auto root=temp.Path();
 WriteFile(root/"Assets"/"Models"/"mesh.obj","v 0 0 0\n");
 WriteFile(root/"Assets"/"Textures"/"albedo map.png","image");
 WriteFile(root.parent_path()/"outside.obj","outside");
 SecureAssetPathResolver resolver(root); assert(resolver.IsReady());
 ImportLimits limits; ResolvedAssetFile resolved; ImportDiagnostic diagnostic;
 assert(resolver.ResolveProjectFile("Assets/Models/mesh.obj",limits,resolved,diagnostic));
 assert(resolved.sizeBytes==8); assert(resolved.absolutePath.filename()=="mesh.obj");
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
 assert(!resolver.ResolveProjectFile("https://example.invalid/model.obj",limits,resolved,diagnostic));
 assert(diagnostic.code==ImportError::AbsolutePathRejected);
 std::error_code symlinkError;
 std::filesystem::create_symlink(root.parent_path()/"outside.obj",root/"Assets"/"Models"/"escape.obj",symlinkError);
 if(!symlinkError) {
  assert(!resolver.ResolveProjectFile("Assets/Models/escape.obj",limits,resolved,diagnostic));
  assert(diagnostic.code==ImportError::PathOutsideProject);
 }
 limits.maxSourceFileBytes=4;
 assert(!resolver.ResolveProjectFile("Assets/Models/mesh.obj",limits,resolved,diagnostic));
 assert(diagnostic.code==ImportError::SourceTooLarge);
 SecureAssetPathResolver invalidRoot(root/"missing"); assert(!invalidRoot.IsReady());
 assert(!invalidRoot.ResolveProjectFile("Assets/Models/mesh.obj",limits,resolved,diagnostic));
 return 0;
}