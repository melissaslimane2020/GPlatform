#pragma once

#include "GPlatform/Core/EventBus.hpp"
#include <algorithm>
#include <condition_variable>
#include <cstddef>
#include <filesystem>
#include <memory>
#include <mutex>
#include <string>
#include <typeindex>
#include <unordered_map>
#include <utility>
#include <vector>

namespace GPlatform::Core
{
    struct ResourceLoadedEvent { std::string path; std::string type; };
    struct ResourceUnloadedEvent { std::string path; };
    struct ResourceReloadedEvent { std::string path; std::string type; };

    // Owns the cache's strong references. External shared_ptr handles may keep an
    // old resource alive after reload/unload, so GPU/resource destructors run only
    // when the final consumer releases its handle.
    class ResourceManager final
    {
        struct Entry
        {
            std::shared_ptr<void> resource;
            std::type_index type{typeid(void)};
            std::string path;
        };

        class LoadLease final
        {
        public:
            explicit LoadLease(ResourceManager& owner) noexcept : m_owner(&owner) {}
            LoadLease(const LoadLease&) = delete;
            LoadLease& operator=(const LoadLease&) = delete;
            ~LoadLease()
            {
                if (!m_owner) return;
                std::scoped_lock lock(m_owner->m_mutex);
                if (m_owner->m_activeLoads > 0) --m_owner->m_activeLoads;
                m_owner->m_idle.notify_all();
            }
        private:
            ResourceManager* m_owner;
        };

    public:
        explicit ResourceManager(EventBus* events = nullptr) noexcept : m_events(events) {}
        ResourceManager(const ResourceManager&) = delete;
        ResourceManager& operator=(const ResourceManager&) = delete;

        void SetEventBus(EventBus* events) noexcept { m_events = events; }

        // Called by EngineRuntime's lifecycle graph. Shutdown first rejects new
        // loads, then waits for in-flight loaders before releasing cached owners.
        void BeginStartup() noexcept
        {
            std::scoped_lock lock(m_mutex);
            m_acceptingLoads = true;
        }

        void BeginShutdown() noexcept
        {
            std::unique_lock lock(m_mutex);
            m_acceptingLoads = false;
            m_idle.wait(lock, [this] { return m_activeLoads == 0; });
        }

        [[nodiscard]] bool IsAcceptingLoads() const noexcept
        {
            std::scoped_lock lock(m_mutex);
            return m_acceptingLoads;
        }

        template<class Resource, class Loader>
        std::shared_ptr<Resource> Load(const std::filesystem::path& path, Loader&& loader)
        {
            const std::string pathKey = MakePathKey(path);
            const std::string key = MakeKey(pathKey, std::type_index(typeid(Resource)));
            {
                std::scoped_lock lock(m_mutex);
                if (!m_acceptingLoads) return {};
                const auto found = m_resources.find(key);
                if (found != m_resources.end())
                {
                    if (found->second.type != typeid(Resource)) return {};
                    return std::static_pointer_cast<Resource>(found->second.resource);
                }
                ++m_activeLoads;
            }

            LoadLease lease(*this);
            std::shared_ptr<Resource> loaded = std::forward<Loader>(loader)(path);
            if (!loaded) return {};

            bool inserted = false;
            std::shared_ptr<Resource> result;
            {
                std::scoped_lock lock(m_mutex);
                // BeginShutdown waits for this lease, so this insertion completes
                // before the lifecycle owner clears the cache.
                const auto [it, wasInserted] = m_resources.emplace(
                    key, Entry{loaded, std::type_index(typeid(Resource)), pathKey});
                inserted = wasInserted;
                if (it->second.type != typeid(Resource)) return {};
                result = std::static_pointer_cast<Resource>(it->second.resource);
            }
            if (inserted && m_events)
                m_events->Publish(ResourceLoadedEvent{pathKey, typeid(Resource).name()});
            return result;
        }

        // Reload is transactional: a failed loader leaves the previous cached
        // object untouched; successful replacement does not invalidate old handles.
        template<class Resource, class Loader>
        std::shared_ptr<Resource> Reload(const std::filesystem::path& path, Loader&& loader)
        {
            const std::string pathKey = MakePathKey(path);
            const std::string key = MakeKey(pathKey, std::type_index(typeid(Resource)));
            {
                std::scoped_lock lock(m_mutex);
                if (!m_acceptingLoads) return {};
                ++m_activeLoads;
            }
            LoadLease lease(*this);

            std::shared_ptr<Resource> replacement = std::forward<Loader>(loader)(path);
            if (!replacement) return {};

            bool wasReload = false;
            std::shared_ptr<Resource> result;
            {
                std::scoped_lock lock(m_mutex);
                const auto found = m_resources.find(key);
                if (found != m_resources.end())
                {
                    if (found->second.type != typeid(Resource)) return {};
                    found->second.resource = replacement;
                    wasReload = true;
                }
                else
                {
                    m_resources.emplace(key, Entry{
                        replacement, std::type_index(typeid(Resource)), pathKey});
                }
                result = replacement;
            }

            if (m_events)
            {
                if (wasReload) m_events->Publish(ResourceReloadedEvent{pathKey, typeid(Resource).name()});
                else m_events->Publish(ResourceLoadedEvent{pathKey, typeid(Resource).name()});
            }
            return result;
        }

        template<class Resource>
        std::shared_ptr<Resource> Find(const std::filesystem::path& path) const
        {
            std::scoped_lock lock(m_mutex);
            const auto found = m_resources.find(MakeKey(
                MakePathKey(path), std::type_index(typeid(Resource))));
            if (found == m_resources.end() || found->second.type != typeid(Resource)) return {};
            return std::static_pointer_cast<Resource>(found->second.resource);
        }

        bool Unload(const std::filesystem::path& path)
        {
            const auto pathKey = MakePathKey(path);
            bool removed = false;
            {
                std::scoped_lock lock(m_mutex);
                if (!m_acceptingLoads) return false;
                for (auto it = m_resources.begin(); it != m_resources.end();)
                {
                    if (it->second.path == pathKey)
                    {
                        it = m_resources.erase(it);
                        removed = true;
                    }
                    else ++it;
                }
            }
            if (removed && m_events) m_events->Publish(ResourceUnloadedEvent{pathKey});
            return removed;
        }

        // Clears every cached type and emits one unload notification per asset path.
        // External handles remain valid until their owners release them.
        void Clear() noexcept
        {
            try
            {
                std::vector<std::string> paths;
                {
                    std::unique_lock lock(m_mutex);
                    m_idle.wait(lock, [this] { return m_activeLoads == 0; });
                    paths.reserve(m_resources.size());
                    for (const auto& [key, entry] : m_resources)
                    {
                        (void)key;
                        paths.push_back(entry.path);
                    }
                    m_resources.clear();
                }
                if (m_events)
                {
                    std::sort(paths.begin(), paths.end());
                    paths.erase(std::unique(paths.begin(), paths.end()), paths.end());
                    for (const auto& path : paths)
                        m_events->Publish(ResourceUnloadedEvent{path});
                }
            }
            catch (...)
            {
                // Shutdown must remain noexcept even if notification bookkeeping
                // cannot allocate; the cache is still released when possible.
                std::scoped_lock lock(m_mutex);
                m_resources.clear();
            }
        }

        [[nodiscard]] std::size_t Count() const noexcept
        {
            std::scoped_lock lock(m_mutex);
            return m_resources.size();
        }

    private:
        static std::string MakePathKey(const std::filesystem::path& path)
        {
            const auto encoded = path.lexically_normal().generic_u8string();
            return std::string(reinterpret_cast<const char*>(encoded.data()), encoded.size());
        }

        static std::string MakeKey(const std::string& path, const std::type_index& type)
        {
            return path + std::string(1, '\x1f') + type.name();
        }

        mutable std::mutex m_mutex;
        std::condition_variable m_idle;
        std::unordered_map<std::string, Entry> m_resources;
        std::size_t m_activeLoads = 0;
        bool m_acceptingLoads = true;
        EventBus* m_events = nullptr;
    };
}
