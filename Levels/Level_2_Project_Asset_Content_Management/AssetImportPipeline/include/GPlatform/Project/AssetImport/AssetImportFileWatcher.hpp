#pragma once
#include <atomic>
#include <condition_variable>
#include <filesystem>
#include <functional>
#include <memory>
#include <mutex>
#include <thread>
#include <vector>
namespace GPlatform::Project::AssetImport {
class AssetImportFileWatcher final {
public:
 using ChangeCallback=std::function<void(const std::filesystem::path&)>;
 AssetImportFileWatcher(std::filesystem::path projectRoot,ChangeCallback callback,std::vector<std::filesystem::path> excludedDirectories={});
 AssetImportFileWatcher(const AssetImportFileWatcher&)=delete;
 AssetImportFileWatcher& operator=(const AssetImportFileWatcher&)=delete;
 AssetImportFileWatcher(AssetImportFileWatcher&&)=delete;
 AssetImportFileWatcher& operator=(AssetImportFileWatcher&&)=delete;
 ~AssetImportFileWatcher();
 [[nodiscard]] bool Start(); void Stop() noexcept; [[nodiscard]] bool IsRunning() const noexcept;
private:
 struct State; static void Run(std::shared_ptr<State> state) noexcept;
 std::shared_ptr<State> m_state; std::mutex m_lifecycleMutex; std::condition_variable m_lifecycleCondition;
 std::thread m_thread; bool m_starting{false};
};
}
