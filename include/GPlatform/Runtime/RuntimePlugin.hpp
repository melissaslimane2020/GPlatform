#pragma once

#include <cstddef>
#include <cstdint>

namespace GPlatform::Runtime
{
    inline constexpr std::uint32_t RuntimePluginAbiVersion = 1;
    inline constexpr std::uint32_t RuntimePluginEngineApiVersion = 1;

    enum class RuntimePluginCapability : std::uint64_t
    {
        None = 0,
        RuntimeSystems = 1ULL << 0U,
        Events = 1ULL << 1U,
        SceneRead = 1ULL << 2U,
        SceneWrite = 1ULL << 3U
    };

    [[nodiscard]] constexpr RuntimePluginCapability operator|(
        RuntimePluginCapability left, RuntimePluginCapability right) noexcept
    {
        return static_cast<RuntimePluginCapability>(
            static_cast<std::uint64_t>(left) | static_cast<std::uint64_t>(right));
    }

    [[nodiscard]] constexpr std::uint64_t PluginCapabilityBits(
        RuntimePluginCapability value) noexcept
    {
        return static_cast<std::uint64_t>(value);
    }

    using RuntimePluginUpdateFunction = void (*)(void* userData, void* world, float deltaSeconds) noexcept;
    using RuntimePluginEventFunction = void (*)(void* userData, const char* eventName,
        const void* payload, std::size_t payloadSize) noexcept;

    // This table is a C-compatible ABI boundary: no STL objects, exceptions,
    // ownership-bearing C++ types, or allocator-dependent values cross the DLL.
    struct RuntimePluginHostApiV1
    {
        std::uint32_t abiVersion = RuntimePluginAbiVersion;
        std::uint64_t grantedCapabilities = 0;
        void* hostContext = nullptr;

        bool (*registerSystem)(void* hostContext, const char* name, int priority,
            RuntimePluginUpdateFunction update, void* userData) noexcept = nullptr;
        bool (*subscribeEvent)(void* hostContext, const char* eventName,
            RuntimePluginEventFunction callback, void* userData) noexcept = nullptr;
        bool (*publishEvent)(void* hostContext, const char* eventName,
            const void* payload, std::size_t payloadSize) noexcept = nullptr;
        std::uint64_t (*createEntity)(void* hostContext, void* world,
            const char* name) noexcept = nullptr;
        std::size_t (*entityCount)(void* hostContext, void* world) noexcept = nullptr;
    };

    struct RuntimePluginDescriptorV1
    {
        std::uint32_t abiVersion = RuntimePluginAbiVersion;
        std::uint32_t engineApiVersion = RuntimePluginEngineApiVersion;
        const char* id = nullptr;
        const char* name = nullptr;
        std::uint32_t versionMajor = 1;
        std::uint32_t versionMinor = 0;
        std::uint32_t versionPatch = 0;
        const char* const* dependencies = nullptr;
        std::size_t dependencyCount = 0;
        std::uint64_t requiredCapabilities = 0;

        void* (*create)() noexcept = nullptr;
        void (*destroy)(void* instance) noexcept = nullptr;
        bool (*onLoad)(void* instance, const RuntimePluginHostApiV1* host,
            char* errorBuffer, std::size_t errorBufferCapacity) noexcept = nullptr;
        void (*onUnload)(void* instance) noexcept = nullptr;
    };

    using RuntimePluginDescriptorFunction = const RuntimePluginDescriptorV1* (*)() noexcept;
}

#if defined(_WIN32)
#define GPLATFORM_RUNTIME_PLUGIN_EXPORT extern "C" __declspec(dllexport)
#else
#define GPLATFORM_RUNTIME_PLUGIN_EXPORT extern "C"
#endif
