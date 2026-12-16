#pragma once
#include <atomic>
#include <chrono>
#include <filesystem>
#include <functional>
#include <thread>
namespace Engine {
class ConfigWatcher{std::filesystem::path path_;std::function<void()> callback_;std::chrono::milliseconds interval_;std::atomic_bool stop_{false};std::thread thread_;void run();public:ConfigWatcher(std::filesystem::path,std::function<void()>,std::chrono::milliseconds interval=std::chrono::milliseconds(250));~ConfigWatcher();bool start();void stop();};
}
