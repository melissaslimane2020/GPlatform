#include "Engine/Configuration/ConfigWatcher.hpp"
#include <atomic>
#include <cassert>
#include <chrono>
#include <filesystem>
#include <fstream>
#include <string>
#include <system_error>
#include <thread>
int main(){using namespace std::chrono_literals;namespace fs=std::filesystem;
 const auto path=fs::temp_directory_path()/("GPlatformConfigWatcher-"+std::to_string(std::chrono::steady_clock::now().time_since_epoch().count())+".cfg");
 {std::ofstream out(path);out<<"first";}
 std::atomic<int>calls{0};Engine::ConfigWatcher*address=nullptr;
 Engine::ConfigWatcher watcher(path,[&]{calls.fetch_add(1,std::memory_order_acq_rel);if(address)address->stop();},5ms);
 address=&watcher;assert(watcher.start());assert(!watcher.start());std::error_code ec;
 const auto old=fs::last_write_time(path,ec);assert(!ec);fs::last_write_time(path,old+2s,ec);assert(!ec);
 const auto deadline=std::chrono::steady_clock::now()+3s;
 while(calls.load(std::memory_order_acquire)==0&&std::chrono::steady_clock::now()<deadline)std::this_thread::sleep_for(5ms);
 assert(calls.load(std::memory_order_acquire)==1);watcher.stop();assert(watcher.start());watcher.stop();watcher.stop();address=nullptr;fs::remove(path,ec);
}
