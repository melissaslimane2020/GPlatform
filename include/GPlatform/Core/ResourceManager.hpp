#pragma once

#include "GPlatform/Core/EventBus.hpp"
#include <cstddef>
#include <filesystem>
#include <memory>
#include <mutex>
#include <string>
#include <typeindex>
#include <unordered_map>
#include <utility>

namespace GPlatform::Core
{
    struct ResourceLoadedEvent { std::string path; std::string type; };
    struct ResourceUnloadedEvent { std::string path; };

    class ResourceManager final
    {
        struct Entry
        {
            std::shared_ptr<void> resource;
            std::type_index type{typeid(void)};
            std::string path;
        };

    public:
        explicit ResourceManager(EventBus* events = nullptr) noexcept : m_events(events) {}
        void SetEventBus(EventBus* events) noexcept { m_events = events; }

        template<class Resource, class Loader>
        std::shared_ptr<Resource> Load(const std::filesystem::path& path, Loader&& loader)
        {
            const std::string pathKey = MakePathKey(path);
            const std::string key = MakeKey(pathKey, std::type_index(typeid(Resource)));
            {
                std::scoped_lock lock(m_mutex);
                const auto found = m_resources.find(key);
                if (found != m_resources.end())
                {
                    if (found->second.type != typeid(Resource)) return {};
                    return std::static_pointer_cast<Resource>(found->second.resource);
                }
            }

            std::shared_ptr<Resource> loaded = std::forward<Loader>(loader)(path);
            if (!loaded) return {};
            bool inserted = false;
            std::shared_ptr<Resource> result;
            {
                std::scoped_lock lock(m_mutex);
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

        template<class Resource>
        std::shared_ptr<Resource> Find(const std::filesystem::path& path) const
        {
            std::scoped_lock lock(m_mutex);
            const auto found = m_resources.find(MakeKey(MakePathKey(path), std::type_index(typeid(Resource))));
            if (found == m_resources.end() || found->second.type != typeid(Resource)) return {};
            return std::static_pointer_cast<Resource>(found->second.resource);
        }

        bool Unload(const std::filesystem::path& path)
        {
            const auto pathKey = MakePathKey(path);
            bool removed = false;
            {
                std::scoped_lock lock(m_mutex);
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

        void Clear() noexcept
        {
            std::scoped_lock lock(m_mutex);
            m_resources.clear();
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
        std::unordered_map<std::string, Entry> m_resources;
        EventBus* m_events = nullptr;
    };
}
