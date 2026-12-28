#include "Engine/Configuration/ConfigWatcher.hpp"
#include <system_error>
#include <utility>
namespace Engine {
struct ConfigWatcher::State {
 std::filesystem::path path;std::function<void()> callback;std::chrono::milliseconds interval;
 std::mutex mutex;std::condition_variable changed;bool stopRequested{false},running{false},exited{true};std::thread::id workerId{};
};
ConfigWatcher::ConfigWatcher(std::filesystem::path p,std::function<void()>cb,std::chrono::milliseconds i):state_(std::make_shared<State>()){
 state_->path=std::move(p);state_->callback=std::move(cb);state_->interval=i.count()>0?i:std::chrono::milliseconds(1);
}
ConfigWatcher::~ConfigWatcher(){stop();}
bool ConfigWatcher::start(){
 std::unique_lock lock(lifecycleMutex_);{std::scoped_lock s(state_->mutex);if(state_->running)return false;}
 if(starting_)return false;if(thread_.joinable()&&thread_.get_id()==std::this_thread::get_id())return false;
 starting_=true;std::thread previous;if(thread_.joinable())previous=std::move(thread_);
 lock.unlock();if(previous.joinable())previous.join();lock.lock();
 auto finish=[this]{starting_=false;lifecycleCondition_.notify_all();};auto s=state_;
 {std::unique_lock stateLock(s->mutex);s->changed.wait(stateLock,[&]{return s->exited;});if(!s->callback){finish();return false;}s->stopRequested=false;s->running=true;s->exited=false;}
 try{thread_=std::thread([s]{run(s);});}
 catch(...){std::scoped_lock stateLock(s->mutex);s->running=false;s->exited=true;finish();return false;}
 finish();return true;
}
void ConfigWatcher::stop()noexcept{
 std::thread worker;{
  std::unique_lock lock(lifecycleMutex_);auto s=state_;bool self=false;
  {std::scoped_lock stateLock(s->mutex);self=s->workerId==std::this_thread::get_id()&&s->workerId!=std::thread::id{};}
  if(!self)lifecycleCondition_.wait(lock,[this]{return !starting_;});
  {std::scoped_lock stateLock(s->mutex);s->stopRequested=true;}s->changed.notify_all();
  if(thread_.joinable()){if(thread_.get_id()==std::this_thread::get_id()){thread_.detach();return;}worker=std::move(thread_);}
  if(self)return;
 }
 if(worker.joinable())worker.join();else{auto s=state_;std::unique_lock stateLock(s->mutex);s->changed.wait(stateLock,[&]{return s->exited;});}
}
void ConfigWatcher::run(std::shared_ptr<State>s)noexcept{
 {std::scoped_lock lock(s->mutex);s->workerId=std::this_thread::get_id();}
 std::error_code ec;auto last=std::filesystem::last_write_time(s->path,ec);
 for(;;){
  {std::unique_lock lock(s->mutex);if(s->changed.wait_for(lock,s->interval,[&]{return s->stopRequested;}))break;}
  ec.clear();const auto current=std::filesystem::last_write_time(s->path,ec);
  if(!ec&&current!=last){last=current;try{s->callback();}catch(...){}}
  else if(ec)last=std::filesystem::file_time_type::min();
 }
 {std::scoped_lock lock(s->mutex);s->running=false;s->exited=true;s->workerId={};}s->changed.notify_all();
}
}
