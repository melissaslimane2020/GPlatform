#include "GPlatform/Project/AssetImport/DependencyAwareArtifactStore.hpp"
#include "GPlatform/Project/DependencyExtractorRegistry.hpp"

#include <Windows.h>

#include <algorithm>
#include <array>
#include <atomic>
#include <cstring>
#include <cwctype>
#include <type_traits>
#include <unordered_set>
#include <limits>
#include <string_view>
#include <span>

namespace GPlatform::Project::AssetImport
{
namespace
{
    std::atomic<std::uint64_t> g_manifestSequence{0};

    std::filesystem::path AbsoluteCacheRoot(std::filesystem::path path)
    {
        std::error_code error;
        auto absolute=std::filesystem::absolute(path,error);
        return error?path:absolute.lexically_normal();
    }

    class CacheMutationLock final
    {
    public:
        explicit CacheMutationLock(const std::filesystem::path& root)
        {
            std::error_code error;
            const auto normalized=std::filesystem::absolute(root,error).lexically_normal().wstring();
            if(error) return;
            const auto bytes=std::as_bytes(std::span(normalized.data(),normalized.size()));
            const auto digest=ContentHash::Compute(bytes);
            if(!digest) return;
            std::wstring name=L"Local\\GPlatformAssetImportCache_";
            const auto hex=digest.value->Hex();
            name.append(hex.begin(),hex.end());
            m_handle=CreateMutexW(nullptr,FALSE,name.c_str());
            if(!m_handle) return;
            const DWORD wait=WaitForSingleObject(m_handle,INFINITE);
            m_acquired=wait==WAIT_OBJECT_0||wait==WAIT_ABANDONED;
            if(!m_acquired) { CloseHandle(m_handle);m_handle=nullptr; }
        }
        CacheMutationLock(const CacheMutationLock&)=delete;
        CacheMutationLock& operator=(const CacheMutationLock&)=delete;
        ~CacheMutationLock()
        {
            if(m_acquired) ReleaseMutex(m_handle);
            if(m_handle) CloseHandle(m_handle);
        }
        [[nodiscard]] bool Acquired() const noexcept { return m_acquired; }
    private:
        HANDLE m_handle=nullptr;
        bool m_acquired=false;
    };

    ImportDiagnostic Error(ImportStage stage,ImportError code,const std::filesystem::path& path,const char* message)
    { return {DiagnosticSeverity::Error,stage,code,path,message,0,0}; }

    std::wstring FinalPath(HANDLE handle)
    {
        const DWORD required=GetFinalPathNameByHandleW(handle,nullptr,0,FILE_NAME_NORMALIZED|VOLUME_NAME_DOS);
        if(!required) return {};
        std::wstring result(required,L'\0');
        const DWORD written=GetFinalPathNameByHandleW(handle,result.data(),required,FILE_NAME_NORMALIZED|VOLUME_NAME_DOS);
        if(!written || written>=required) return {};
        result.resize(written);
        return result;
    }
    std::wstring Fold(std::wstring value)
    {
        std::transform(value.begin(),value.end(),value.begin(),[](wchar_t c){return static_cast<wchar_t>(std::towlower(c));});
        while(value.size()>4 && (value.back()==L'\\'||value.back()==L'/')) value.pop_back();
        return value;
    }
    bool IsWithin(const std::wstring& root,const std::wstring& file)
    {
        const auto r=Fold(root), f=Fold(file);
        return f.size()>r.size() && f.compare(0,r.size(),r)==0 &&
            (f[r.size()]==L'\\'||f[r.size()]==L'/');
    }
    bool WriteAll(HANDLE file,const std::byte* bytes,std::size_t size)
    {
        std::size_t offset=0;
        while(offset<size) {
            const DWORD chunk=static_cast<DWORD>((std::min)(size-offset,static_cast<std::size_t>(1U<<30)));
            DWORD written=0;
            if(!WriteFile(file,bytes+offset,chunk,&written,nullptr)||written!=chunk) return false;
            offset+=written;
        }
        return true;
    }

    template<class T> void Append(std::vector<std::byte>& out,T value)
    {
        static_assert(std::is_integral_v<T>);
        for(std::size_t i=0;i<sizeof(T);++i) out.push_back(static_cast<std::byte>((static_cast<std::make_unsigned_t<T>>(value)>>(i*8))&0xff));
    }
    void AppendString(std::vector<std::byte>& out,const std::string& value)
    {
        Append<std::uint32_t>(out,static_cast<std::uint32_t>(value.size()));
        const auto* p=reinterpret_cast<const std::byte*>(value.data()); out.insert(out.end(),p,p+value.size());
    }
    void AppendHash(std::vector<std::byte>& out,const ContentHash& hash)
    {
        for(auto b:hash.bytes) out.push_back(static_cast<std::byte>(b));
    }
    void AppendStamp(std::vector<std::byte>& out,const DependencyFileStamp& stamp)
    {
        const auto path=stamp.relativePath.generic_u8string();
        AppendString(out,std::string(reinterpret_cast<const char*>(path.data()),path.size()));
        AppendHash(out,stamp.hash); Append<std::uint64_t>(out,stamp.sizeBytes);
    }

    class Reader
    {
    public:
        explicit Reader(const std::vector<std::byte>& bytes):m_bytes(bytes){}
        template<class T> bool Number(T& value)
        {
            static_assert(std::is_integral_v<T>);
            if(m_offset>m_bytes.size()||sizeof(T)>m_bytes.size()-m_offset) return false;
            std::make_unsigned_t<T> v=0;
            for(std::size_t i=0;i<sizeof(T);++i) v|=static_cast<std::make_unsigned_t<T>>(std::to_integer<unsigned char>(m_bytes[m_offset++]))<<(i*8);
            value=static_cast<T>(v); return true;
        }
        bool String(std::string& value)
        {
            std::uint32_t size=0; if(!Number(size)||size>16U*1024U*1024U||size>m_bytes.size()-m_offset) return false;
            value.assign(reinterpret_cast<const char*>(m_bytes.data()+m_offset),size); m_offset+=size; return true;
        }
        bool Hash(ContentHash& hash)
        {
            if(m_offset>m_bytes.size()||hash.bytes.size()>m_bytes.size()-m_offset) return false;
            for(auto& b:hash.bytes) b=std::to_integer<std::uint8_t>(m_bytes[m_offset++]);
            return true;
        }
        bool Stamp(DependencyFileStamp& stamp)
        {
            std::string path;
            if(!String(path)||!Hash(stamp.hash)||!Number(stamp.sizeBytes)) return false;
            stamp.relativePath=std::filesystem::u8path(path);
            if(stamp.relativePath.empty()||stamp.relativePath.is_absolute()||
           stamp.relativePath.has_root_name()||stamp.relativePath.has_root_directory()) return false;
        for(const auto& component:stamp.relativePath) if(component==L"..") return false;
        return true;
        }
        bool Done() const { return m_offset==m_bytes.size(); }
    private:
        const std::vector<std::byte>& m_bytes; std::size_t m_offset=0;
    };

    std::vector<std::byte> Serialize(const AssetImportManifest& manifest)
    {
        std::vector<std::byte> out;
        for(char c:std::string_view("GPAIM001")) out.push_back(static_cast<std::byte>(c));
        Append<std::uint32_t>(out,manifest.schemaVersion);
        AppendString(out,manifest.assetId); AppendString(out,manifest.importerId);
        Append<std::uint32_t>(out,manifest.importerVersion); AppendStamp(out,manifest.source);
        Append<std::uint32_t>(out,static_cast<std::uint32_t>(manifest.dependencies.size()));
        for(const auto& dependency:manifest.dependencies) AppendStamp(out,dependency);
        Append<std::uint32_t>(out,static_cast<std::uint32_t>(manifest.artifacts.size()));
        for(const auto& artifact:manifest.artifacts) {
            AppendString(out,artifact.logicalName); AppendHash(out,artifact.hash); Append<std::uint64_t>(out,artifact.sizeBytes);
        }
        return out;
    }
    bool Deserialize(const std::vector<std::byte>& bytes,AssetImportManifest& manifest)
    {
        if(bytes.size()<8||std::memcmp(bytes.data(),"GPAIM001",8)!=0) return false;
        std::vector<std::byte> payload(bytes.begin()+8,bytes.end()); Reader reader(payload);
        std::uint32_t dependencies=0,artifacts=0;
        if(!reader.Number(manifest.schemaVersion)||manifest.schemaVersion!=1||
           !reader.String(manifest.assetId)||!reader.String(manifest.importerId)||
           !reader.Number(manifest.importerVersion)||!reader.Stamp(manifest.source)||
           !reader.Number(dependencies)||dependencies>16384) return false;
        manifest.dependencies.resize(dependencies);
        for(auto& item:manifest.dependencies) if(!reader.Stamp(item)) return false;
        if(!reader.Number(artifacts)||artifacts>4096) return false;
        manifest.artifacts.resize(artifacts);
        for(auto& item:manifest.artifacts)
            if(!reader.String(item.logicalName)||!reader.Hash(item.hash)||!reader.Number(item.sizeBytes)) return false;
        return reader.Done()&&!manifest.assetId.empty()&&!manifest.importerId.empty();
    }
}

SecureAssetFileReader::SecureAssetFileReader(std::filesystem::path projectRoot)
{
    std::error_code error; m_root=std::filesystem::canonical(projectRoot,error);
    if(error||!std::filesystem::is_directory(m_root,error)||error) {m_root.clear();return;}
    HANDLE root=CreateFileW(m_root.c_str(),FILE_READ_ATTRIBUTES,
        FILE_SHARE_READ|FILE_SHARE_WRITE|FILE_SHARE_DELETE,nullptr,OPEN_EXISTING,FILE_FLAG_BACKUP_SEMANTICS,nullptr);
    if(root==INVALID_HANDLE_VALUE) {m_root.clear();return;}
    m_finalRoot=FinalPath(root); CloseHandle(root);
    if(m_finalRoot.empty()) m_root.clear();
}
bool SecureAssetFileReader::IsReady() const noexcept { return !m_root.empty()&&!m_finalRoot.empty(); }

ImportResult<std::vector<std::byte>> SecureAssetFileReader::Read(
    const std::filesystem::path& relativePath,const ImportLimits& limits) const
{
    ImportResult<std::vector<std::byte>> result;
    if(!IsReady()||relativePath.empty()||relativePath.is_absolute()||relativePath.has_root_name()||
       relativePath.has_root_directory()||relativePath.lexically_normal().empty()||
       *relativePath.lexically_normal().begin()==L"..") {
        result.AddDiagnostic(Error(ImportStage::PathResolution,ImportError::PathTraversalRejected,relativePath,"Secure file read requires a project-relative path without traversal.")); return result;
    }
    const auto candidate=(m_root/relativePath).lexically_normal();
    HANDLE file=CreateFileW(candidate.c_str(),GENERIC_READ,FILE_SHARE_READ,nullptr,OPEN_EXISTING,
        FILE_ATTRIBUTE_NORMAL|FILE_FLAG_SEQUENTIAL_SCAN,nullptr);
    if(file==INVALID_HANDLE_VALUE) {
        result.AddDiagnostic(Error(ImportStage::PathResolution,ImportError::SourceNotFound,relativePath,"Could not open source using a pinned read handle.")); return result;
    }
    const auto final=FinalPath(file);
    BY_HANDLE_FILE_INFORMATION info{};
    LARGE_INTEGER size{};
    const bool valid= !final.empty()&&IsWithin(m_finalRoot,final)&&
        GetFileInformationByHandle(file,&info)&&
        (info.dwFileAttributes&FILE_ATTRIBUTE_DIRECTORY)==0&&
        GetFileSizeEx(file,&size)&&size.QuadPart>=0;
    if(!valid) {
        CloseHandle(file);
        result.AddDiagnostic(Error(ImportStage::PathResolution,ImportError::PathOutsideProject,relativePath,"Opened file handle resolves outside the project root or is not a regular file.")); return result;
    }
    if(static_cast<std::uint64_t>(size.QuadPart)>limits.maxSourceFileBytes||
       static_cast<std::uint64_t>(size.QuadPart)>(std::numeric_limits<std::size_t>::max)()) {
        CloseHandle(file);
        result.AddDiagnostic(Error(ImportStage::Preflight,ImportError::SourceTooLarge,relativePath,"Pinned source handle exceeds the configured byte limit.")); return result;
    }
    std::vector<std::byte> bytes(static_cast<std::size_t>(size.QuadPart));
    std::size_t offset=0; bool ok=true;
    while(offset<bytes.size()) {
        const DWORD chunk=static_cast<DWORD>((std::min)(bytes.size()-offset,static_cast<std::size_t>(1U<<30)));
        DWORD read=0;
        if(!ReadFile(file,bytes.data()+offset,chunk,&read,nullptr)||read==0) {ok=false;break;}
        offset+=read;
    }
    CloseHandle(file);
    if(!ok||offset!=bytes.size()) {
        result.AddDiagnostic(Error(ImportStage::Decode,ImportError::InvalidSourceData,relativePath,"Pinned source handle returned an incomplete read.")); return result;
    }
    result.value=std::move(bytes); return result;
}

ImportResult<DependencyFileStamp> SecureAssetFileReader::Capture(
    const std::filesystem::path& relativePath,const ImportLimits& limits) const
{
    ImportResult<DependencyFileStamp> result;
    auto bytes=Read(relativePath,limits);
    if(!bytes) {result.diagnostics=std::move(bytes.diagnostics);return result;}
    auto hash=ContentHash::Compute(*bytes.value);
    if(!hash) {result.diagnostics=std::move(hash.diagnostics);return result;}
    result.value=DependencyFileStamp{relativePath.lexically_normal(),*hash.value,bytes.value->size()};
    return result;
}

DependencyAwareArtifactStore::DependencyAwareArtifactStore(std::filesystem::path projectRoot,std::filesystem::path cacheRoot)
    :m_cacheRoot(AbsoluteCacheRoot(std::move(cacheRoot))),m_reader(std::move(projectRoot)),m_blobs(m_cacheRoot/"blobs")
{
    std::error_code error; std::filesystem::create_directories(m_cacheRoot/"manifests",error);
    m_ready=m_reader.IsReady()&&m_blobs.IsReady()&&!error;
}
bool DependencyAwareArtifactStore::IsReady() const noexcept {return m_ready;}
ImportResult<std::vector<std::byte>> DependencyAwareArtifactStore::ReadSource(const std::filesystem::path& path,const ImportLimits& limits) const
{return m_reader.Read(path,limits);}
ImportResult<DependencyFileStamp> DependencyAwareArtifactStore::Capture(const std::filesystem::path& path,const ImportLimits& limits) const
{return m_reader.Capture(path,limits);}
ImportResult<std::vector<DependencyFileStamp>> DependencyAwareArtifactStore::DiscoverDependencies(
    const std::filesystem::path& sourceRelativePath,AssetType sourceType,const ImportLimits& limits,std::stop_token cancellation) const
{
    ImportResult<std::vector<DependencyFileStamp>> result;
    if(!m_ready||sourceRelativePath.empty()) {
        result.AddDiagnostic(Error(ImportStage::Preflight,ImportError::InvalidRequest,sourceRelativePath,"Dependency discovery requires a ready store and a source path."));
        return result;
    }
    if(cancellation.stop_requested()) {
        result.AddDiagnostic(Error(ImportStage::Preflight,ImportError::ImportFailed,sourceRelativePath,"Dependency discovery cancelled before traversal."));
        return result;
    }
    struct Pending { std::filesystem::path path; AssetType type; };
    std::vector<Pending> queue{{sourceRelativePath.lexically_normal(),sourceType}};
    std::unordered_set<std::wstring> visited;
    std::vector<DependencyFileStamp> dependencies;
    DependencyExtractorRegistry extractors;
    const DependencyExtractorRegistry::FileReadCallback readPinned=
        [this,&limits,cancellation](const std::filesystem::path& relative,std::vector<std::byte>& bytes,std::string& readError,std::stop_token readCancellation) {
            const auto cancelled = [&] { return cancellation.stop_requested() || readCancellation.stop_requested(); };
            if(cancelled()){readError="Dependency read cancelled";return false;}
            auto read=m_reader.Read(relative,limits);
            if(cancelled()){readError="Dependency read cancelled";return false;}
            if(!read) {
                readError=read.diagnostics.empty()?"Secure dependency read failed":read.diagnostics.front().message;
                return false;
            }
            bytes=std::move(*read.value);
            return true;
        };
    for(std::size_t cursor=0;cursor<queue.size();++cursor) {
        if(cancellation.stop_requested()) { result.AddDiagnostic(Error(ImportStage::Preflight,ImportError::ImportFailed,sourceRelativePath,"Dependency discovery cancelled.")); return result; }
        const auto current=queue[cursor];
        const auto key=current.path.generic_wstring();
        if(!visited.insert(key).second) continue;
        const auto stamp=m_reader.Capture(current.path,limits);
        if(!stamp) { result.diagnostics=stamp.diagnostics; return result; }
        if(cursor!=0) dependencies.push_back(*stamp.value);
        if(dependencies.size()>limits.maxDependencies) {
            result.AddDiagnostic(Error(ImportStage::Validate,ImportError::ResourceLimitExceeded,current.path,"Transitive dependency count exceeds configured limit."));
            return result;
        }
        if(current.type==AssetType::Unknown) continue;
        std::vector<AssetDependencyReference> references;
        std::string extractionError;
        if(!extractors.Extract(current.type,m_reader.ProjectRoot(),m_reader.ProjectRoot()/current.path,references,extractionError)) {
            result.AddDiagnostic(Error(ImportStage::Parse,ImportError::DependencyRejected,current.path,
                extractionError.empty()?"Dependency extractor rejected the source asset.":extractionError.c_str()));
            return result;
        }
        for(const auto& reference:references) {
            const auto normalized=reference.relativePath.lexically_normal();
            if(normalized.empty()||normalized.is_absolute()||normalized.has_root_name()||
               normalized.has_root_directory()||*normalized.begin()==L"..") {
                result.AddDiagnostic(Error(ImportStage::PathResolution,ImportError::PathOutsideProject,reference.relativePath,
                    "Dependency extractor produced a path outside the project."));
                return result;
            }
            queue.push_back({normalized,DetectAssetType(normalized)});
            if(queue.size()>static_cast<std::size_t>(limits.maxDependencies)+1) {
                result.AddDiagnostic(Error(ImportStage::Validate,ImportError::ResourceLimitExceeded,normalized,
                    "Transitive dependency discovery exceeded configured limit."));
                return result;
            }
        }
    }
    std::sort(dependencies.begin(),dependencies.end(),[](const auto& a,const auto& b){
        return a.relativePath.generic_wstring()<b.relativePath.generic_wstring();
    });
    dependencies.erase(std::unique(dependencies.begin(),dependencies.end(),[](const auto& a,const auto& b){
        return a.relativePath.lexically_normal()==b.relativePath.lexically_normal();
    }),dependencies.end());
    result.value=std::move(dependencies); return result;
}

std::filesystem::path DependencyAwareArtifactStore::ManifestPath(const std::string& assetId) const
{
    const auto* data=reinterpret_cast<const std::byte*>(assetId.data());
    auto hash=ContentHash::Compute({data,assetId.size()});
    return hash?m_cacheRoot/"manifests"/(hash.value->Hex()+".manifest"):std::filesystem::path{};
}

bool DependencyAwareArtifactStore::WriteManifestAtomically(const std::filesystem::path& path,const AssetImportManifest& manifest) const
{
    const auto bytes=Serialize(manifest);
    const auto temporary=path.wstring()+L".tmp."+std::to_wstring(GetCurrentProcessId())+L"."+std::to_wstring(g_manifestSequence.fetch_add(1,std::memory_order_relaxed));
    HANDLE file=CreateFileW(temporary.c_str(),GENERIC_WRITE,0,nullptr,CREATE_NEW,FILE_ATTRIBUTE_TEMPORARY,nullptr);
    if(file==INVALID_HANDLE_VALUE) return false;
    bool ok=WriteAll(file,bytes.data(),bytes.size())&&FlushFileBuffers(file);
    CloseHandle(file);
    if(ok) ok=MoveFileExW(temporary.c_str(),path.c_str(),MOVEFILE_REPLACE_EXISTING|MOVEFILE_WRITE_THROUGH)!=FALSE;
    if(!ok) DeleteFileW(temporary.c_str());
    return ok;
}

ImportResult<AssetImportManifest> DependencyAwareArtifactStore::ReadManifest(const std::filesystem::path& path) const
{
    ImportResult<AssetImportManifest> result;
    HANDLE file=CreateFileW(path.c_str(),GENERIC_READ,FILE_SHARE_READ|FILE_SHARE_WRITE|FILE_SHARE_DELETE,nullptr,OPEN_EXISTING,FILE_FLAG_SEQUENTIAL_SCAN,nullptr);
    if(file==INVALID_HANDLE_VALUE) {result.AddDiagnostic(Error(ImportStage::Preflight,ImportError::SourceNotFound,path,"Import manifest does not exist."));return result;}
    LARGE_INTEGER size{};
    if(!GetFileSizeEx(file,&size)||size.QuadPart<0||size.QuadPart>64LL*1024LL*1024LL) {
        CloseHandle(file); result.AddDiagnostic(Error(ImportStage::Preflight,ImportError::ResourceLimitExceeded,path,"Import manifest size is invalid or exceeds 64 MiB."));return result;
    }
    std::vector<std::byte> bytes(static_cast<std::size_t>(size.QuadPart));
    std::size_t offset=0; bool ok=true;
    while(offset<bytes.size()) {DWORD got=0;const DWORD chunk=static_cast<DWORD>((std::min)(bytes.size()-offset,static_cast<std::size_t>(1U<<30)));
        if(!ReadFile(file,bytes.data()+offset,chunk,&got,nullptr)||got==0){ok=false;break;} offset+=got;}
    CloseHandle(file);
    AssetImportManifest manifest;
    if(!ok||offset!=bytes.size()||!Deserialize(bytes,manifest)) {
        result.AddDiagnostic(Error(ImportStage::Validate,ImportError::InvalidSourceData,path,"Import manifest is truncated or has an unsupported schema."));return result;
    }
    result.value=std::move(manifest);return result;
}

ImportResult<AssetImportManifest> DependencyAwareArtifactStore::Commit(
    AssetImportManifest manifest,const std::vector<ArtifactPayload>& artifacts,const ImportLimits& limits)
{
    ImportResult<AssetImportManifest> result;
    if(!m_ready||manifest.assetId.empty()||manifest.importerId.empty()||
       manifest.dependencies.size()>limits.maxDependencies||artifacts.size()>4096) {
        result.AddDiagnostic(Error(ImportStage::Preflight,ImportError::InvalidRequest,{},"Manifest identity, store readiness, or dependency/artifact count is invalid."));return result;
    }
    if(manifest.assetId.size()>1024U*1024U||manifest.importerId.size()>1024U*1024U||
       manifest.source.relativePath.empty()||manifest.dependencies.size()>16384) {
        result.AddDiagnostic(Error(ImportStage::Validate,ImportError::ResourceLimitExceeded,{},"Manifest identity or dependency data exceeds serialization limits."));return result;
    }
    for(const auto& dependency:manifest.dependencies) {
        if(dependency.relativePath.empty()||dependency.relativePath.is_absolute()||
           dependency.relativePath.has_root_name()||dependency.relativePath.has_root_directory()) {
            result.AddDiagnostic(Error(ImportStage::Validate,ImportError::PathTraversalRejected,dependency.relativePath,"Manifest dependency path must be project-relative."));return result;
        }
        for(const auto& component:dependency.relativePath) if(component==L"..") {
            result.AddDiagnostic(Error(ImportStage::Validate,ImportError::PathTraversalRejected,dependency.relativePath,"Manifest dependency path cannot contain parent traversal."));return result;
        }
    }
    std::scoped_lock lock(m_mutex);
    auto source=m_reader.Capture(manifest.source.relativePath,limits);
    if(!source||source.value->hash!=manifest.source.hash) {
        result.AddDiagnostic(Error(ImportStage::Validate,ImportError::InvalidSourceData,manifest.source.relativePath,"Source changed after import; artifact transaction was rejected."));return result;
    }
    for(const auto& dependency:manifest.dependencies) {
        auto current=m_reader.Capture(dependency.relativePath,limits);
        if(!current||current.value->hash!=dependency.hash) {
            result.AddDiagnostic(Error(ImportStage::Validate,ImportError::DependencyRejected,dependency.relativePath,"A dependency changed after import; artifact transaction was rejected."));return result;
        }
    }
    manifest.artifacts.clear();
    std::vector<std::string> names;
    std::uint64_t totalArtifactBytes=0;
    for(const auto& artifact:artifacts) {
        if(artifact.bytes.size()>limits.maxTotalWorkingBytes-totalArtifactBytes) {
            result.AddDiagnostic(Error(ImportStage::Validate,ImportError::ResourceLimitExceeded,{},"Staged artifacts exceed aggregate import working-memory budget."));return result;
        }
        totalArtifactBytes+=artifact.bytes.size();
        if(artifact.logicalName.empty()||artifact.logicalName.size()>1024U*1024U||std::find(names.begin(),names.end(),artifact.logicalName)!=names.end()) {
            result.AddDiagnostic(Error(ImportStage::Validate,ImportError::InvalidRequest,{},"Artifact logical names must be nonempty and unique."));return result;
        }
        names.push_back(artifact.logicalName);
        auto blob=m_blobs.Put(artifact.bytes);
        if(!blob) {result.diagnostics=std::move(blob.diagnostics);return result;}
        manifest.artifacts.push_back({artifact.logicalName,*blob.value,artifact.bytes.size()});
    }
    // Re-read all inputs after staging immutable blobs and immediately before the
    // atomic manifest swap. A changed input must never publish a stale artifact set.
    source=m_reader.Capture(manifest.source.relativePath,limits);
    if(!source||source.value->hash!=manifest.source.hash) {
        result.AddDiagnostic(Error(ImportStage::Validate,ImportError::InvalidSourceData,manifest.source.relativePath,"Source changed while artifacts were being staged."));return result;
    }
    for(const auto& dependency:manifest.dependencies) {
        const auto current=m_reader.Capture(dependency.relativePath,limits);
        if(!current||current.value->hash!=dependency.hash) {
            result.AddDiagnostic(Error(ImportStage::Validate,ImportError::DependencyRejected,dependency.relativePath,"Dependency changed while artifacts were being staged."));return result;
        }
    }
    const auto path=ManifestPath(manifest.assetId);
    if(path.empty()||!WriteManifestAtomically(path,manifest)) {
        result.AddDiagnostic(Error(ImportStage::Publish,ImportError::ImportFailed,path,"Atomic import manifest commit failed; staged blobs remain unreferenced and invisible."));return result;
    }
    result.value=std::move(manifest);return result;
}

ImportResult<AssetImportManifest> DependencyAwareArtifactStore::Load(const std::string& assetId) const
{
    if(assetId.empty()) {ImportResult<AssetImportManifest> r;r.AddDiagnostic(Error(ImportStage::Preflight,ImportError::InvalidRequest,{},"Asset ID is empty."));return r;}
    auto result=ReadManifest(ManifestPath(assetId));
    if(result&&result.value->assetId!=assetId) {result.value.reset();result.AddDiagnostic(Error(ImportStage::Validate,ImportError::InvalidSourceData,{},"Manifest asset identity does not match its lookup key."));}
    return result;
}

bool DependencyAwareArtifactStore::IsFresh(const std::string& assetId,const ImportLimits& limits) const
{
    const auto manifest=Load(assetId);
    if(!manifest || manifest.value->schemaVersion!=1) return false;

    // The dependency graph is part of the input identity, not just the hashes
    // of files recorded by the previous import. Re-discover it to detect new,
    // removed and transitively changed references.
    const auto source=m_reader.Capture(manifest.value->source.relativePath,limits);
    if(!source || source.value->hash!=manifest.value->source.hash ||
       source.value->sizeBytes!=manifest.value->source.sizeBytes) return false;

    const auto discovered=DiscoverDependencies(
        manifest.value->source.relativePath,
        DetectAssetType(manifest.value->source.relativePath),limits);
    if(!discovered || discovered.value->size()!=manifest.value->dependencies.size()) return false;

    const auto pathIdentity=[](const DependencyFileStamp& stamp) {
        return Fold(stamp.relativePath.lexically_normal().generic_wstring());
    };
    auto expected=manifest.value->dependencies;
    auto current=*discovered.value;
    const auto byIdentity=[&](const DependencyFileStamp& a,const DependencyFileStamp& b) {
        return pathIdentity(a)<pathIdentity(b);
    };
    std::sort(expected.begin(),expected.end(),byIdentity);
    std::sort(current.begin(),current.end(),byIdentity);
    for(std::size_t i=0;i<expected.size();++i) {
        if(pathIdentity(expected[i])!=pathIdentity(current[i]) ||
           expected[i].hash!=current[i].hash ||
           expected[i].sizeBytes!=current[i].sizeBytes) return false;
    }

    // Close the source-read window: dependency extraction reads the source
    // independently, so verify it still matches the manifest after traversal.
    const auto sourceAfterDiscovery=m_reader.Capture(manifest.value->source.relativePath,limits);
    if(!sourceAfterDiscovery || sourceAfterDiscovery.value->hash!=manifest.value->source.hash ||
       sourceAfterDiscovery.value->sizeBytes!=manifest.value->source.sizeBytes) return false;

    // Reuse only complete generations whose immutable output blobs still exist.
    for(const auto& artifact:manifest.value->artifacts) {
        const auto bytes=m_blobs.Get(artifact.hash,artifact.sizeBytes);
        if(!bytes || bytes.value->size()!=artifact.sizeBytes) return false;
    }
    return true;
}

bool DependencyAwareArtifactStore::IsFresh(const std::string& assetId,const std::string& importerId,
    const std::uint32_t importerVersion,const ImportLimits& limits) const
{
    const auto manifest=Load(assetId);
    return manifest&&manifest.value->importerId==importerId&&
        manifest.value->importerVersion==importerVersion&&IsFresh(assetId,limits);
}

std::vector<std::string> DependencyAwareArtifactStore::FindInvalidatedDependents(
    const std::filesystem::path& changedRelativePath,
    const std::optional<std::unordered_map<std::string,std::uint32_t>>& currentImporterVersions,const ImportLimits& limits) const
{
    std::vector<std::string> invalidated;
    std::error_code error;
    const auto manifestRoot=m_cacheRoot/"manifests";

    // The event path is only a hint, never a correctness filter. A changed
    // file can add a dependency edge that was absent from every old manifest;
    // a reverse-dependency-only scan would therefore miss the new dependent.
    // Validate each manifest's complete current input identity and return only
    // assets whose source, dependency graph/content, or output blobs are stale.
    (void)changedRelativePath;
    for(std::filesystem::directory_iterator it(manifestRoot,error),end;!error&&it!=end;it.increment(error)) {
        if(!it->is_regular_file(error)||error||it->path().extension()!=L".manifest") continue;
        const auto manifest=ReadManifest(it->path());
        if(!manifest) continue;
        bool toolChanged=false;
        if(currentImporterVersions) {
            const auto tool=currentImporterVersions->find(manifest.value->importerId);
            toolChanged=tool==currentImporterVersions->end() ||
                tool->second!=manifest.value->importerVersion;
        }
        if(toolChanged || !IsFresh(manifest.value->assetId,limits))
            invalidated.push_back(manifest.value->assetId);
    }
    std::sort(invalidated.begin(),invalidated.end());
    invalidated.erase(std::unique(invalidated.begin(),invalidated.end()),invalidated.end());
    return invalidated;
}

ImportResult<std::vector<std::byte>> DependencyAwareArtifactStore::ReadArtifact(
    const std::string& assetId,const std::string& logicalName,std::uint64_t maxBytes) const
{
    ImportResult<std::vector<std::byte>> result;
    const auto manifest=Load(assetId);
    if(!manifest) {result.diagnostics=manifest.diagnostics;return result;}
    const auto found=std::find_if(manifest.value->artifacts.begin(),manifest.value->artifacts.end(),
        [&](const auto& item){return item.logicalName==logicalName;});
    if(found==manifest.value->artifacts.end()) {result.AddDiagnostic(Error(ImportStage::Preflight,ImportError::SourceNotFound,{},"Artifact name is not present in committed manifest."));return result;}
    if(found->sizeBytes>maxBytes) {result.AddDiagnostic(Error(ImportStage::Preflight,ImportError::ResourceLimitExceeded,{},"Artifact exceeds requested read budget."));return result;}
    result=m_blobs.Get(found->hash,maxBytes);
    if(result&&result.value->size()!=found->sizeBytes) {result.value.reset();result.AddDiagnostic(Error(ImportStage::Validate,ImportError::InvalidSourceData,{},"Artifact blob size does not match committed manifest."));}
    return result;
}

ImportResult<BlobCollectionReport> DependencyAwareArtifactStore::CollectGarbage()
{
    std::scoped_lock lock(m_mutex);
    CacheMutationLock cacheLock(m_cacheRoot);
    ImportResult<BlobCollectionReport> result;
    if(!cacheLock.Acquired()) {
        result.AddDiagnostic(Error(ImportStage::Publish,ImportError::ImportFailed,m_cacheRoot,
            "Could not acquire the cross-process artifact-cache collection lock."));
        return result;
    }
    if(!m_ready) {
        result.AddDiagnostic(Error(ImportStage::Publish,ImportError::ImportFailed,m_cacheRoot,
            "Blob collection requires a ready artifact store."));
        return result;
    }
    std::vector<ContentHash> retained;
    std::error_code error;
    const auto manifestRoot=m_cacheRoot/"manifests";
    for(std::filesystem::directory_iterator it(manifestRoot,error),end;!error&&it!=end;it.increment(error)) {
        const auto status=it->symlink_status(error);
        if(error) break;
        if(it->path().extension()!=L".manifest") continue;
        if(std::filesystem::is_symlink(status)||!std::filesystem::is_regular_file(status)) {
            result.AddDiagnostic(Error(ImportStage::Validate,ImportError::InvalidSourceData,it->path(),
                "Garbage collection aborted: a manifest entry is not a regular file."));
            return result;
        }
        const auto manifest=ReadManifest(it->path());
        // A corrupt manifest may still contain the only reference to a live blob.
        // Abort the entire sweep rather than risk deleting data we cannot account for.
        if(!manifest) {
            result.AddDiagnostic(Error(ImportStage::Validate,ImportError::InvalidSourceData,it->path(),
                "Garbage collection aborted: a committed manifest could not be validated."));
            return result;
        }
        if(ManifestPath(manifest.value->assetId).lexically_normal()!=it->path().lexically_normal()) {
            result.AddDiagnostic(Error(ImportStage::Validate,ImportError::InvalidSourceData,it->path(),
                "Garbage collection aborted: manifest identity does not match its content-addressed filename."));
            return result;
        }
        for(const auto& artifact:manifest.value->artifacts) retained.push_back(artifact.hash);
    }
    if(error) {
        result.AddDiagnostic(Error(ImportStage::Validate,ImportError::ImportFailed,manifestRoot,
            "Garbage collection aborted because the manifest directory could not be enumerated."));
        return result;
    }
    return m_blobs.CollectGarbage(retained);
}

bool DependencyAwareArtifactStore::Invalidate(const std::string& assetId)
{
    if(assetId.empty()) return false;
    std::scoped_lock lock(m_mutex);
    CacheMutationLock cacheLock(m_cacheRoot);
    if(!cacheLock.Acquired()) return false;
    std::error_code error;
    return std::filesystem::remove(ManifestPath(assetId),error)&&!error;
}
}
