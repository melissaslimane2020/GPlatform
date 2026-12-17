#pragma once

#include <atomic>
#include <filesystem>
#include <functional>
#include <mutex>
#include <thread>
#include <vector>

namespace GPlatform::Project::AssetImport
{
    // Recursive native filesystem watcher. Callbacks receive normalized paths
    // relative to the watched project root and are invoked on the watcher thread.
    class AssetImportFileWatcher final
    {
    public:
        using ChangeCallback = std::function<void(const std::filesystem::path&)>;

        AssetImportFileWatcher(std::filesystem::path projectRoot, ChangeCallback callback,
            std::vector<std::filesystem::path> excludedDirectories = {});
        AssetImportFileWatcher(const AssetImportFileWatcher&) = delete;
        AssetImportFileWatcher& operator=(const AssetImportFileWatcher&) = delete;
        ~AssetImportFileWatcher();

        [[nodiscard]] bool Start();
        void Stop() noexcept;
        [[nodiscard]] bool IsRunning() const noexcept { return m_running.load(std::memory_order_acquire); }

    private:
        void Run() noexcept;
        [[nodiscard]] bool IsExcluded(const std::filesystem::path& relative) const;

        std::filesystem::path m_root;
        std::vector<std::filesystem::path> m_excluded;
        ChangeCallback m_callback;
        void* m_directoryHandle=nullptr;
        std::thread m_thread;
        std::atomic<bool> m_running{false};
        mutable std::mutex m_mutex;
    };
}
