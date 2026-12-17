#include "GPlatform/Project/AssetImport/AssetImportFileWatcher.hpp"

#include <Windows.h>

#include <algorithm>
#include <array>
#include <chrono>
#include <cstddef>
#include <utility>
#include <cwctype>
#include <string>
#include <system_error>
#include <unordered_set>

namespace GPlatform::Project::AssetImport
{
namespace
{
    std::wstring FoldPath(std::filesystem::path path)
    {
        auto value=path.lexically_normal().generic_wstring();
        std::transform(value.begin(),value.end(),value.begin(),
            [](wchar_t c){return static_cast<wchar_t>(std::towlower(c));});
        return value;
    }
    bool IsSameOrChild(const std::filesystem::path& root,const std::filesystem::path& candidate)
    {
        const auto a=FoldPath(root),b=FoldPath(candidate);
        return b==a || (b.size()>a.size() && b.compare(0,a.size(),a)==0 && b[a.size()]==L'/');
    }
}

AssetImportFileWatcher::AssetImportFileWatcher(std::filesystem::path projectRoot,
    ChangeCallback callback,std::vector<std::filesystem::path> excludedDirectories)
    :m_callback(std::move(callback))
{
    std::error_code error;
    m_root=std::filesystem::canonical(projectRoot,error);
    if(error || !std::filesystem::is_directory(m_root,error) || error) { m_root.clear(); return; }
    for(auto& excluded:excludedDirectories) {
        if(excluded.empty()) continue;
        auto absolute=excluded.is_absolute()?excluded:(m_root/excluded);
        absolute=absolute.lexically_normal();
        m_excluded.push_back(std::move(absolute));
    }
}

AssetImportFileWatcher::~AssetImportFileWatcher() { Stop(); }

bool AssetImportFileWatcher::Start()
{
    std::unique_lock lock(m_mutex);
    if(m_running.load(std::memory_order_acquire)) return true;
    if(m_thread.joinable()) {
        auto previous=std::move(m_thread);
        lock.unlock();
        previous.join();
        lock.lock();
    }
    if(m_directoryHandle) {
        CloseHandle(static_cast<HANDLE>(m_directoryHandle));
        m_directoryHandle=nullptr;
    }
    if(m_root.empty() || !m_callback) return false;
    HANDLE directory=CreateFileW(m_root.c_str(),FILE_LIST_DIRECTORY,
        FILE_SHARE_READ|FILE_SHARE_WRITE|FILE_SHARE_DELETE,nullptr,OPEN_EXISTING,
        FILE_FLAG_BACKUP_SEMANTICS|FILE_FLAG_OVERLAPPED,nullptr);
    if(directory==INVALID_HANDLE_VALUE) return false;
    m_directoryHandle=directory;
    m_running.store(true,std::memory_order_release);
    try { m_thread=std::thread(&AssetImportFileWatcher::Run,this); }
    catch(...) {
        m_running.store(false,std::memory_order_release);
        CloseHandle(directory); m_directoryHandle=nullptr; return false;
    }
    return true;
}

void AssetImportFileWatcher::Stop() noexcept
{
    std::thread worker;
    {
        std::scoped_lock lock(m_mutex);
        if(!m_running.exchange(false,std::memory_order_acq_rel)) {
            if(m_thread.joinable()) worker=std::move(m_thread);
        } else {
            if(m_directoryHandle) (void)CancelIoEx(static_cast<HANDLE>(m_directoryHandle),nullptr);
            if(m_thread.joinable()) worker=std::move(m_thread);
        }
    }
    if(worker.joinable()) {
        if(worker.get_id()!=std::this_thread::get_id()) worker.join();
        else worker.detach();
    }
    std::scoped_lock lock(m_mutex);
    if(m_directoryHandle) {
        CloseHandle(static_cast<HANDLE>(m_directoryHandle));
        m_directoryHandle=nullptr;
    }
}

bool AssetImportFileWatcher::IsExcluded(const std::filesystem::path& relative) const
{
    const auto absolute=(m_root/relative).lexically_normal();
    return std::any_of(m_excluded.begin(),m_excluded.end(),
        [&](const auto& excluded){return IsSameOrChild(excluded,absolute);});
}

void AssetImportFileWatcher::Run() noexcept
{
    alignas(FILE_NOTIFY_INFORMATION) std::array<std::byte,64U*1024U> buffer{};
    const HANDLE directory=static_cast<HANDLE>(m_directoryHandle);
    HANDLE event=CreateEventW(nullptr,TRUE,FALSE,nullptr);
    if(!event) { m_running.store(false,std::memory_order_release); return; }
    OVERLAPPED overlapped{};
    overlapped.hEvent=event;
    while(m_running.load(std::memory_order_acquire)) {
        ResetEvent(event);
        overlapped.Internal=0;
        overlapped.InternalHigh=0;
        overlapped.Offset=0;
        overlapped.OffsetHigh=0;
        DWORD bytes=0;
        const BOOL immediate=ReadDirectoryChangesW(directory,buffer.data(),static_cast<DWORD>(buffer.size()),TRUE,
            FILE_NOTIFY_CHANGE_FILE_NAME|FILE_NOTIFY_CHANGE_DIR_NAME|FILE_NOTIFY_CHANGE_LAST_WRITE|
            FILE_NOTIFY_CHANGE_SIZE|FILE_NOTIFY_CHANGE_CREATION,nullptr,&overlapped,nullptr);
        DWORD completionError=ERROR_SUCCESS;
        if(!immediate) {
            completionError=GetLastError();
            if(completionError==ERROR_IO_PENDING) {
                const DWORD wait=WaitForSingleObject(event,INFINITE);
                if(wait!=WAIT_OBJECT_0) break;
                if(!GetOverlappedResult(directory,&overlapped,&bytes,FALSE))
                    completionError=GetLastError();
                else completionError=ERROR_SUCCESS;
            }
        } else if(!GetOverlappedResult(directory,&overlapped,&bytes,FALSE)) {
            completionError=GetLastError();
        }
        if(completionError!=ERROR_SUCCESS) {
            if(!m_running.load(std::memory_order_acquire) || completionError==ERROR_OPERATION_ABORTED) break;
            if(completionError==ERROR_NOTIFY_ENUM_DIR) {
                try { m_callback({}); } catch(...) {}
                continue;
            }
            break;
        }
        if(bytes==0) {
            try { m_callback({}); } catch(...) {}
            continue;
        }

        std::unordered_set<std::wstring> batch;
        std::size_t offset=0;
        while(offset<bytes) {
            const auto* info=reinterpret_cast<const FILE_NOTIFY_INFORMATION*>(buffer.data()+offset);
            if(info->FileNameLength%sizeof(wchar_t)!=0) break;
            const std::wstring name(info->FileName,info->FileNameLength/sizeof(wchar_t));
            const auto relative=std::filesystem::path(name).lexically_normal();
            if(!relative.empty() && !relative.is_absolute() && !relative.has_root_name() &&
               !relative.has_root_directory() && !IsExcluded(relative))
                batch.insert(relative.generic_wstring());
            if(info->NextEntryOffset==0) break;
            if(info->NextEntryOffset>bytes-offset) break;
            offset+=info->NextEntryOffset;
        }

        // File editors commonly emit several close/write notifications for one
        // save. A short settling delay lets the writer finish before reimport.
        if(!batch.empty()) std::this_thread::sleep_for(std::chrono::milliseconds(180));
        for(const auto& path:batch) {
            if(!m_running.load(std::memory_order_acquire)) break;
            try { m_callback(std::filesystem::path(path)); } catch(...) {}
        }
    }
    CloseHandle(event);
    m_running.store(false,std::memory_order_release);
}
}
