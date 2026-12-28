#include "GPlatform/Project/AssetImport/AssetImportFileWatcher.hpp"
#include <Windows.h>
#include <atomic>
#include <cassert>
#include <chrono>
#include <filesystem>
#include <fstream>
#include <string>
#include <thread>
int main(){using namespace std::chrono_literals;namespace fs=std::filesystem;
 const auto root=fs::temp_directory_path()/("GPlatformAssetWatcher-"+std::to_string(GetCurrentProcessId())+"-"+std::to_string(GetTickCount64()));
 fs::create_directories(root/"Assets");fs::create_directories(root/"Generated");const auto file=root/"Assets"/"watch.txt";std::atomic<int>callbacks{0};std::atomic<bool>relative{false};
 GPlatform::Project::AssetImport::AssetImportFileWatcher*address=nullptr;
 GPlatform::Project::AssetImport::AssetImportFileWatcher watcher(root,[&](const fs::path&changed){if(changed==fs::path("Assets/watch.txt"))relative.store(true,std::memory_order_release);callbacks.fetch_add(1,std::memory_order_acq_rel);if(address)address->Stop();},{"Generated"});
 address=&watcher;assert(watcher.Start());assert(watcher.Start());{std::ofstream generated(root/"Generated"/"ignored.txt");generated<<"ignored";}std::this_thread::sleep_for(250ms);assert(callbacks.load(std::memory_order_acquire)==0);{std::ofstream out(file,std::ios::binary);out<<"first";}
 const auto deadline=std::chrono::steady_clock::now()+5s;while(callbacks.load(std::memory_order_acquire)==0&&std::chrono::steady_clock::now()<deadline)std::this_thread::sleep_for(10ms);
 assert(callbacks.load(std::memory_order_acquire)>0);assert(relative.load(std::memory_order_acquire));watcher.Stop();assert(!watcher.IsRunning());address=nullptr;
 assert(watcher.Start());watcher.Stop();watcher.Stop();assert(!watcher.IsRunning());fs::remove_all(root);
}
