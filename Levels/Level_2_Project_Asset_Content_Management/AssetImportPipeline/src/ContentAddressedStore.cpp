#include "GPlatform/Project/AssetImport/ContentAddressedStore.hpp"

#include <Windows.h>
#include <bcrypt.h>

#include <algorithm>
#include <array>
#include <atomic>
#include <limits>
#include <vector>
#include <fstream>
#include <iomanip>
#include <sstream>
#include <system_error>
#include <unordered_set>

namespace GPlatform::Project::AssetImport
{
namespace
{
    std::atomic<std::uint64_t> g_tempSequence{0};
    ImportDiagnostic Failure(ImportStage stage,ImportError code,const std::filesystem::path& path,std::string message)
    {
        return {DiagnosticSeverity::Error,stage,code,path,std::move(message),0,0};
    }
    bool Sha256(std::span<const std::byte> data,std::array<std::uint8_t,32>& output)
    {
        BCRYPT_ALG_HANDLE algorithm=nullptr; BCRYPT_HASH_HANDLE hash=nullptr;
        DWORD objectSize=0,received=0,hashSize=0;
        std::vector<UCHAR> object;
        bool ok=BCryptOpenAlgorithmProvider(&algorithm,BCRYPT_SHA256_ALGORITHM,nullptr,0)>=0;
        if(ok) ok=BCryptGetProperty(algorithm,BCRYPT_OBJECT_LENGTH,reinterpret_cast<PUCHAR>(&objectSize),sizeof(objectSize),&received,0)>=0;
        if(ok) ok=BCryptGetProperty(algorithm,BCRYPT_HASH_LENGTH,reinterpret_cast<PUCHAR>(&hashSize),sizeof(hashSize),&received,0)>=0 && hashSize==output.size();
        if(ok) { object.resize(objectSize); ok=BCryptCreateHash(algorithm,&hash,object.data(),objectSize,nullptr,0,0)>=0; }
        if(ok && !data.empty()) ok=BCryptHashData(hash,reinterpret_cast<PUCHAR>(const_cast<std::byte*>(data.data())),
            static_cast<ULONG>(data.size()),0)>=0;
        if(ok) ok=BCryptFinishHash(hash,output.data(),static_cast<ULONG>(output.size()),0)>=0;
        if(hash) BCryptDestroyHash(hash);
        if(algorithm) BCryptCloseAlgorithmProvider(algorithm,0);
        return ok;
    }
}

std::string ContentHash::Hex() const
{
    std::ostringstream out; out<<std::hex<<std::setfill('0');
    for(const auto byte:bytes) out<<std::setw(2)<<static_cast<unsigned>(byte);
    return out.str();
}

ImportResult<ContentHash> ContentHash::Compute(std::span<const std::byte> data)
{
    ImportResult<ContentHash> result; ContentHash hash;
    if(data.size()>static_cast<std::size_t>((std::numeric_limits<ULONG>::max)()) ||
       !Sha256(data,hash.bytes)) {
        result.AddDiagnostic(Failure(ImportStage::Normalize,ImportError::ImportFailed,{},
            "Windows CNG could not compute SHA-256 for this content buffer."));
        return result;
    }
    result.value=hash; return result;
}

ContentAddressedStore::ContentAddressedStore(std::filesystem::path root):m_root(std::move(root))
{
    std::error_code error;
    std::filesystem::create_directories(m_root,error);
    m_ready=!error && std::filesystem::is_directory(m_root,error) && !error;
}
bool ContentAddressedStore::IsReady() const noexcept { return m_ready; }
std::filesystem::path ContentAddressedStore::BlobPath(const ContentHash& hash) const
{
    const auto key=hash.Hex();
    return m_root/key.substr(0,2)/(key.substr(2)+".blob");
}
bool ContentAddressedStore::Contains(const ContentHash& hash) const
{
    std::scoped_lock lock(m_mutex);
    std::error_code error; const auto path=BlobPath(hash);
    return m_ready && std::filesystem::is_regular_file(path,error) && !error;
}
ImportResult<ContentHash> ContentAddressedStore::Put(std::span<const std::byte> data)
{
    std::scoped_lock lock(m_mutex);
    auto hashed=ContentHash::Compute(data);
    if(!hashed) return hashed;
    ImportResult<ContentHash> result;
    if(!m_ready) { result.AddDiagnostic(Failure(ImportStage::Publish,ImportError::ImportFailed,m_root,"Content store root is unavailable.")); return result; }
    const auto destination=BlobPath(*hashed.value);
    std::error_code error; std::filesystem::create_directories(destination.parent_path(),error);
    if(error) { result.AddDiagnostic(Failure(ImportStage::Publish,ImportError::ImportFailed,destination,"Could not create content-addressed shard directory.")); return result; }
    if(std::filesystem::exists(destination,error) && !error) { result.value=*hashed.value; return result; }
    const auto temp=destination.wstring()+L".tmp."+std::to_wstring(GetCurrentProcessId())+L"."+std::to_wstring(g_tempSequence.fetch_add(1,std::memory_order_relaxed));
    HANDLE file=CreateFileW(temp.c_str(),GENERIC_WRITE,0,nullptr,CREATE_NEW,FILE_ATTRIBUTE_TEMPORARY,nullptr);
    if(file==INVALID_HANDLE_VALUE) { result.AddDiagnostic(Failure(ImportStage::Publish,ImportError::ImportFailed,destination,"Could not create unique temporary cache blob.")); return result; }
    bool ok=true; std::size_t offset=0;
    while(offset<data.size()) {
        const DWORD chunk=static_cast<DWORD>((std::min)(data.size()-offset,static_cast<std::size_t>(1U<<30)));
        DWORD written=0;
        if(!WriteFile(file,data.data()+offset,chunk,&written,nullptr) || written!=chunk) { ok=false; break; }
        offset+=written;
    }
    if(ok) ok=FlushFileBuffers(file)!=FALSE;
    CloseHandle(file);
    DWORD publishError=ERROR_SUCCESS;
    if(ok && !MoveFileExW(temp.c_str(),destination.c_str(),MOVEFILE_WRITE_THROUGH|MOVEFILE_REPLACE_EXISTING)) { ok=false; publishError=GetLastError(); }
    if(!ok) {
        if(publishError==ERROR_SUCCESS) publishError=GetLastError();
        DeleteFileW(temp.c_str());
        if(publishError==ERROR_ALREADY_EXISTS || publishError==ERROR_FILE_EXISTS) { result.value=*hashed.value; return result; }
        result.AddDiagnostic(Failure(ImportStage::Publish,ImportError::ImportFailed,destination,"Atomic cache blob publication failed."));
        return result;
    }
    result.value=*hashed.value; return result;
}
ImportResult<std::vector<std::byte>> ContentAddressedStore::Get(const ContentHash& hash,std::uint64_t maxBytes) const
{
    std::scoped_lock lock(m_mutex);
    ImportResult<std::vector<std::byte>> result;
    if(!m_ready) { result.AddDiagnostic(Failure(ImportStage::Preflight,ImportError::ImportFailed,m_root,"Content store root is unavailable.")); return result; }
    const auto path=BlobPath(hash); std::error_code error;
    const auto size=std::filesystem::file_size(path,error);
    if(error || size>maxBytes || size>static_cast<std::uint64_t>((std::numeric_limits<std::size_t>::max)())) {
        result.AddDiagnostic(Failure(ImportStage::Preflight,error?ImportError::SourceNotFound:ImportError::ResourceLimitExceeded,path,"Cache blob is missing or exceeds the read budget.")); return result;
    }
    std::ifstream input(path,std::ios::binary);
    if(!input) { result.AddDiagnostic(Failure(ImportStage::Decode,ImportError::SourceNotFound,path,"Cache blob could not be opened.")); return result; }
    std::vector<std::byte> bytes(static_cast<std::size_t>(size));
    if(size && !input.read(reinterpret_cast<char*>(bytes.data()),static_cast<std::streamsize>(size))) {
        result.AddDiagnostic(Failure(ImportStage::Decode,ImportError::InvalidSourceData,path,"Cache blob read was incomplete.")); return result;
    }
    auto actual=ContentHash::Compute(bytes);
    if(!actual || *actual.value!=hash) {
        result.AddDiagnostic(Failure(ImportStage::Validate,ImportError::InvalidSourceData,path,"Cache blob SHA-256 verification failed."));
        return result;
    }
    result.value=std::move(bytes); return result;
}
bool ContentAddressedStore::Erase(const ContentHash& hash)
{
    std::scoped_lock lock(m_mutex);
    std::error_code error; return m_ready && std::filesystem::remove(BlobPath(hash),error) && !error;
}

ImportResult<BlobCollectionReport> ContentAddressedStore::CollectGarbage(
    const std::vector<ContentHash>& retained)
{
    std::scoped_lock lock(m_mutex);
    ImportResult<BlobCollectionReport> result;
    if(!m_ready) {
        result.AddDiagnostic(Failure(ImportStage::Publish,ImportError::ImportFailed,m_root,
            "Blob collection requires an initialized content-addressed store."));
        return result;
    }
    std::unordered_set<std::string> live;
    live.reserve(retained.size());
    for(const auto& hash:retained) live.insert(hash.Hex());

    BlobCollectionReport report;
    std::error_code error;
    for(std::filesystem::directory_iterator shard(m_root,error),end;!error&&shard!=end;shard.increment(error)) {
        const auto shardStatus=shard->symlink_status(error);
        if(error) break;
        if(!std::filesystem::is_directory(shardStatus) || std::filesystem::is_symlink(shardStatus)) continue;
        for(std::filesystem::directory_iterator blob(shard->path(),error),blobEnd;!error&&blob!=blobEnd;blob.increment(error)) {
            const auto status=blob->symlink_status(error);
            if(error) break;
            if(!std::filesystem::is_regular_file(status) || std::filesystem::is_symlink(status) ||
               blob->path().extension()!=L".blob") continue;
            ++report.examined;
            const auto key=shard->path().filename().string()+blob->path().stem().string();
            if(live.contains(key)) { ++report.retained; continue; }
            const auto size=blob->file_size(error);
            if(error) break;
            if(std::filesystem::remove(blob->path(),error) && !error) {
                ++report.removed;
                report.bytesFreed+=size;
            }
            if(error) break;
        }
        if(error) break;
        std::error_code emptyError;
        std::filesystem::remove(shard->path(),emptyError); // succeeds only for an empty shard
    }
    if(error) {
        result.AddDiagnostic(Failure(ImportStage::Publish,ImportError::ImportFailed,m_root,
            "Blob collection stopped because the cache tree could not be enumerated or modified."));
        return result;
    }
    result.value=report;
    return result;
}
}
