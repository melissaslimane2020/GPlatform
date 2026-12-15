#pragma once
#include "EventBus.hpp"
#include <functional>
#include <vector>
#include <utility>
namespace GPlatform::Events {class RuntimeEventOrchestrator final{public:using Hook=std::function<bool()>;void AddStartup(Hook h){startup_.push_back(std::move(h));}void AddShutdown(Hook h){shutdown_.insert(shutdown_.begin(),std::move(h));}bool Start(){for(auto&h:startup_)if(!h())return false;return true;}bool Stop(){bool ok=true;for(auto&h:shutdown_)try{ok=h()&&ok;}catch(...){ok=false;}return ok;}private:std::vector<Hook>startup_,shutdown_;};}
