#pragma once

#include <cstddef>
#include <filesystem>
#include <functional>
#include <memory>
#include <mutex>
#include <typeindex>
#include <unordered_map>
#include <utility>
#include <system_error>

namespace GPlatform::Core
{
    // A path-and-type keyed, weak resource cache for project assets. The cache
    // does not own resources after the last client releases them and does not
    // replace Engine::Memory::Resources::ResourceManager, which owns governed
    // resource handles and allocation lifetimes.
    class ResourceManager final
    {
        struct Key
        {
            std::filesystem::path path;
            std::type_index type{typeid(void)};

            friend bool operator==(const Key&, const Key&) = default;
        };

        struct KeyHash
        {
            std::size_t operator()(const Key& key) const noexcept
            {
                const auto pathHash = std::hash<std::filesystem::path>{}(key.path);
                const auto typeHash = key.type.hash_code();
                return pathHash ^ (typeHash + 0x9e3779b9u + (pathHash << 6u) + (pathHash >> 2u));
            }
        };

    public:
        ResourceManager() = default;
        ResourceManager(const ResourceManager&) = delete;
        ResourceManager& operator=(const ResourceManager&) = delete;

        template<class T, class Loader>
        [[nodiscard]] std::shared_ptr<T> Load(const std::filesystem::path& path, Loader&& loader)
        {
            if (path.empty())
                return {};

            const auto normalized = Normalize(path);
            const Key key{normalized, std::type_index(typeid(T))};
            {
                std::lock_guard lock(mutex_);
                const auto found = resources_.find(key);
                if (found != resources_.end())
                {
                    if (auto cached = found->second.lock())
                        return std::static_pointer_cast<T>(std::move(cached));
                    resources_.erase(found);
                }
            }

            // Load outside the cache lock: loaders may recursively request
            // dependent assets through this same manager.
            auto loaded = std::invoke(std::forward<Loader>(loader), normalized);
            if (!loaded)
                return {};

            {
                std::lock_guard lock(mutex_);
                auto& entry = resources_[key];
                if (auto winner = entry.lock())
                    return std::static_pointer_cast<T>(std::move(winner));
                entry = loaded;
                if (resources_.size() > 4096)
                    PruneLocked();
            }
            return loaded;
        }

        void Clear() noexcept
        {
            std::lock_guard lock(mutex_);
            resources_.clear();
        }

        void Prune() noexcept
        {
            std::lock_guard lock(mutex_);
            PruneLocked();
        }

        [[nodiscard]] std::size_t EntryCount() const noexcept
        {
            std::lock_guard lock(mutex_);
            return resources_.size();
        }

    private:
        static std::filesystem::path Normalize(const std::filesystem::path& path)
        {
            std::error_code error;
            auto absolute = std::filesystem::absolute(path, error);
            if (error)
                absolute = path;
            return absolute.lexically_normal();
        }

        void PruneLocked() noexcept
        {
            for (auto it = resources_.begin(); it != resources_.end();)
            {
                if (it->second.expired())
                    it = resources_.erase(it);
                else
                    ++it;
            }
        }

        mutable std::mutex mutex_;
        std::unordered_map<Key, std::weak_ptr<void>, KeyHash> resources_;
    };
}
