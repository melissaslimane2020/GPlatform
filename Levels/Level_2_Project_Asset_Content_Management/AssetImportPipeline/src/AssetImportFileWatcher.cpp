#include "GPlatform/Project/AssetImport/AssetImportFileWatcher.hpp"
#include <Windows.h>
#include <algorithm>
#include <array>
#include <cstddef>
#include <cwctype>
#include <string>
#include <system_error>
#include <unordered_set>
#include <utility>
namespace GPlatform::Project::AssetImport {
struct AssetImportFileWatcher::State {
 std::filesystem::path root; std::vector<std::filesystem::path> excluded; ChangeCallback callback;
 void* directoryHandle{nullptr}; std::mutex handleMutex; std::condition_variable exitCondition;
 bool workerExited{true}; std::thread::id workerId{}; std::atomic<bool> running{false};
};
namespace {
 std::wstring FoldPath(std::filesystem::path p){auto v=p.lexically_normal().generic_wstring();std::transform(v.begin(),v.end(),v.begin(),[](wchar_t c){return static_cast<wchar_t>(std::towlower(c));});return v;}
 bool IsSameOrChild(const std::filesystem::path&a,const std::filesystem::path&b){const auto x=FoldPath(a),y=FoldPath(b);return y==x||(y.size()>x.size()&&y.compare(0,x.size(),x)==0&&y[x.size()]==L'/');}
 bool IsSafeRelativePath(const std::filesystem::path&p){if(p.empty()||p.is_absolute()||p.has_root_name()||p.has_root_directory())return false;for(const auto&part:p)if(part==L"..")return false;return true;}
 template<class S>bool IsExcluded(const S&s,const std::filesystem::path&p){const auto a=(s.root/p).lexically_normal();return std::any_of(s.excluded.begin(),s.excluded.end(),[&](const auto&e){return IsSameOrChild(e,a);});}
 template<class S>void FinishWorker(S&s)noexcept{{std::scoped_lock lock(s.handleMutex);if(s.directoryHandle){CloseHandle(static_cast<HANDLE>(s.directoryHandle));s.directoryHandle=nullptr;}s.running.store(false,std::memory_order_release);s.workerId={};s.workerExited=true;}s.exitCondition.notify_all();}
}
AssetImportFileWatcher::AssetImportFileWatcher(std::filesystem::path root,ChangeCallback callback,std::vector<std::filesystem::path> excluded):m_state(std::make_shared<State>()){
 auto&s=*m_state;s.callback=std::move(callback);std::error_code ec;s.root=std::filesystem::canonical(root,ec);
 if(ec||!std::filesystem::is_directory(s.root,ec)||ec){s.root.clear();return;}
 for(auto&e:excluded){if(e.empty())continue;auto a=(e.is_absolute()?e:s.root/e).lexically_normal();if(IsSameOrChild(s.root,a))s.excluded.push_back(std::move(a));}
}
AssetImportFileWatcher::~AssetImportFileWatcher(){Stop();}
bool AssetImportFileWatcher::IsRunning()const noexcept{return m_state->running.load(std::memory_order_acquire);}
bool AssetImportFileWatcher::Start(){
 std::unique_lock lock(m_lifecycleMutex);if(m_state->running.load(std::memory_order_acquire))return true;if(m_starting)return false;
 if(m_thread.joinable()&&m_thread.get_id()==std::this_thread::get_id())return false;
 m_starting=true;std::thread previous;if(m_thread.joinable())previous=std::move(m_thread);
 lock.unlock();if(previous.joinable())previous.join();lock.lock();
 auto finish=[this]{m_starting=false;m_lifecycleCondition.notify_all();};auto&s=*m_state;
 {std::unique_lock stateLock(s.handleMutex);s.exitCondition.wait(stateLock,[&s]{return s.workerExited;});}
 if(s.root.empty()||!s.callback){finish();return false;}
 HANDLE dir=CreateFileW(s.root.c_str(),FILE_LIST_DIRECTORY,FILE_SHARE_READ|FILE_SHARE_WRITE|FILE_SHARE_DELETE,nullptr,OPEN_EXISTING,FILE_FLAG_BACKUP_SEMANTICS|FILE_FLAG_OVERLAPPED,nullptr);
 if(dir==INVALID_HANDLE_VALUE){finish();return false;}
 {std::scoped_lock stateLock(s.handleMutex);s.directoryHandle=dir;s.workerExited=false;}s.running.store(true,std::memory_order_release);
 try{auto state=m_state;m_thread=std::thread([state]{Run(state);});}
 catch(...){s.running.store(false,std::memory_order_release);FinishWorker(s);finish();return false;}
 finish();return true;
}
void AssetImportFileWatcher::Stop()noexcept{
 std::thread worker;
 {
  std::unique_lock lock(m_lifecycleMutex);bool self=false;
  {std::scoped_lock stateLock(m_state->handleMutex);self=m_state->workerId==std::this_thread::get_id()&&m_state->workerId!=std::thread::id{};}
  if(!self)m_lifecycleCondition.wait(lock,[this]{return !m_starting;});
  m_state->running.store(false,std::memory_order_release);
  {std::scoped_lock stateLock(m_state->handleMutex);if(m_state->directoryHandle)(void)CancelIoEx(static_cast<HANDLE>(m_state->directoryHandle),nullptr);}
  if(m_thread.joinable()){if(m_thread.get_id()==std::this_thread::get_id()){m_thread.detach();return;}worker=std::move(m_thread);}
  if(self)return;
 }
 if(worker.joinable())worker.join();else{std::unique_lock stateLock(m_state->handleMutex);m_state->exitCondition.wait(stateLock,[this]{return m_state->workerExited;});}
}
void AssetImportFileWatcher::Run(std::shared_ptr<State> state)noexcept{
 auto&s=*state;HANDLE dir=nullptr;{std::scoped_lock lock(s.handleMutex);s.workerId=std::this_thread::get_id();dir=static_cast<HANDLE>(s.directoryHandle);}
 if(!dir){FinishWorker(s);return;}
 alignas(FILE_NOTIFY_INFORMATION)std::array<std::byte,64U*1024U>buffer{};HANDLE event=CreateEventW(nullptr,TRUE,FALSE,nullptr);
 if(!event){FinishWorker(s);return;}OVERLAPPED ov{};ov.hEvent=event;
 while(s.running.load(std::memory_order_acquire)){
  ResetEvent(event);ov.Internal=0;ov.InternalHigh=0;ov.Offset=0;ov.OffsetHigh=0;DWORD bytes=0;
  const BOOL immediate=ReadDirectoryChangesW(dir,buffer.data(),static_cast<DWORD>(buffer.size()),TRUE,FILE_NOTIFY_CHANGE_FILE_NAME|FILE_NOTIFY_CHANGE_DIR_NAME|FILE_NOTIFY_CHANGE_LAST_WRITE|FILE_NOTIFY_CHANGE_SIZE|FILE_NOTIFY_CHANGE_CREATION,nullptr,&ov,nullptr);
  DWORD err=ERROR_SUCCESS;
  if(!immediate){err=GetLastError();if(err==ERROR_IO_PENDING){if(WaitForSingleObject(event,INFINITE)!=WAIT_OBJECT_0)break;if(!GetOverlappedResult(dir,&ov,&bytes,FALSE))err=GetLastError();else err=ERROR_SUCCESS;}}
  else if(!GetOverlappedResult(dir,&ov,&bytes,FALSE))err=GetLastError();
  if(err!=ERROR_SUCCESS){if(!s.running.load(std::memory_order_acquire)||err==ERROR_OPERATION_ABORTED)break;if(err==ERROR_NOTIFY_ENUM_DIR){if(s.running.load(std::memory_order_acquire))try{s.callback({});}catch(...){}continue;}break;}
  if(bytes==0){if(s.running.load(std::memory_order_acquire))try{s.callback({});}catch(...){}continue;}
  std::unordered_set<std::wstring>batch;std::size_t offset=0;
  while(offset<bytes){const auto remaining=static_cast<std::size_t>(bytes)-offset;constexpr auto nameOffset=offsetof(FILE_NOTIFY_INFORMATION,FileName);if(remaining<nameOffset)break;
   const auto*info=reinterpret_cast<const FILE_NOTIFY_INFORMATION*>(buffer.data()+offset);const auto nameBytes=static_cast<std::size_t>(info->FileNameLength);
   if(nameBytes%sizeof(wchar_t)!=0||nameBytes>remaining-nameOffset)break;
   const std::wstring name(info->FileName,nameBytes/sizeof(wchar_t));const auto relative=std::filesystem::path(name).lexically_normal();
   if(IsSafeRelativePath(relative)&&!IsExcluded(s,relative))batch.insert(relative.generic_wstring());
   const auto next=static_cast<std::size_t>(info->NextEntryOffset);if(next==0)break;if(next<nameOffset+nameBytes||next>remaining)break;offset+=next;
  }
  for(const auto&p:batch){if(!s.running.load(std::memory_order_acquire))break;try{s.callback(std::filesystem::path(p));}catch(...){}}
 }
 CloseHandle(event);FinishWorker(s);
}
}
