#include "Engine/Configuration/ConfigWatcher.hpp"
#include <system_error>
namespace Engine {
ConfigWatcher::ConfigWatcher(std::filesystem::path p,std::function<void()> cb,std::chrono::milliseconds i):path_(std::move(p)),callback_(std::move(cb)),interval_(i.count()>0?i:std::chrono::milliseconds(1)){}
ConfigWatcher::~ConfigWatcher(){stop();}
bool ConfigWatcher::start(){if(thread_.joinable()||!callback_)return false;stop_=false;thread_=std::thread([this]{run();});return true;}
void ConfigWatcher::stop(){stop_=true;if(thread_.joinable())thread_.join();}
void ConfigWatcher::run(){std::error_code ec;auto last=std::filesystem::last_write_time(path_,ec);while(!stop_.load()){std::this_thread::sleep_for(interval_);if(stop_)break;ec.clear();auto now=std::filesystem::last_write_time(path_,ec);if(!ec&&now!=last){last=now;try{callback_();}catch(...){}}}}
}
