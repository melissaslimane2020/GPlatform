#pragma once
#include <chrono>
#include <condition_variable>
#include <filesystem>
#include <functional>
#include <memory>
#include <mutex>
#include <thread>
namespace Engine {
class ConfigWatcher {
 struct State; std::shared_ptr<State> state_; std::mutex lifecycleMutex_;
 std::condition_variable lifecycleCondition_; std::thread thread_; bool starting_{false};
 static void run(std::shared_ptr<State>) noexcept;
public:
 ConfigWatcher(std::filesystem::path,std::function<void()>,std::chrono::milliseconds interval=std::chrono::milliseconds(250));
 ~ConfigWatcher(); ConfigWatcher(const ConfigWatcher&)=delete; ConfigWatcher& operator=(const ConfigWatcher&)=delete;
 ConfigWatcher(ConfigWatcher&&)=delete; ConfigWatcher& operator=(ConfigWatcher&&)=delete;
 bool start(); void stop() noexcept;
};
}
