#include "GPlatform/Runtime/RuntimePlugin.hpp"
#include "RuntimePluginTestContract.hpp"

#include <algorithm>
#include <cstring>
#include <new>

namespace
{
    struct TestPluginState
    {
        GPlatform::Runtime::RuntimePluginHostApiV1 host{};
        bool failNextTick = false;
    };

    bool Tick(void* userData, void* world, float) noexcept
    {
        auto* state = static_cast<TestPluginState*>(userData);
        if (!state || !state->host.entityCount || !state->host.createEntity) return false;
        if (state->failNextTick) return false;
        if (state->host.entityCount(state->host.hostContext, world) == 0 &&
            state->host.createEntity(state->host.hostContext, world, "Runtime plugin tick") == 0)
            return false;
        return true;
    }

    bool OnTestEvent(void* userData, const char*, const void* payload, std::size_t payloadSize) noexcept
    {
        if (!userData || !payload || payloadSize != sizeof(RuntimePluginTestEvent)) return false;
        RuntimePluginTestEvent event{};
        std::memcpy(&event, payload, sizeof(event));
        if (event.observed) *event.observed += event.increment;
        static_cast<TestPluginState*>(userData)->failNextTick = event.requestFailure;
        return true;
    }

    void* CreatePlugin() noexcept
    {
        return new (std::nothrow) TestPluginState();
    }

    void DestroyPlugin(void* instance) noexcept
    {
        delete static_cast<TestPluginState*>(instance);
    }

    bool OnLoad(void* instance, const GPlatform::Runtime::RuntimePluginHostApiV1* host,
        char* errorBuffer, std::size_t errorBufferCapacity) noexcept
    {
        auto* state = static_cast<TestPluginState*>(instance);
        if (!state || !host || host->abiVersion != GPlatform::Runtime::RuntimePluginAbiVersion)
            return false;
        state->host = *host;

        if (!host->registerSystem || !host->registerSystem(host->hostContext,
            "CreateEntity", 5, &Tick, state))
        {
            if (errorBuffer && errorBufferCapacity > 0)
            {
                constexpr char message[] = "Runtime system registration was denied.";
                const auto count = (std::min)(sizeof(message), errorBufferCapacity);
                std::memcpy(errorBuffer, message, count);
                errorBuffer[errorBufferCapacity - 1] = '\0';
            }
            return false;
        }

        if (!host->subscribeEvent || !host->subscribeEvent(host->hostContext,
            "test.event", &OnTestEvent, state))
        {
            if (errorBuffer && errorBufferCapacity > 0)
            {
                constexpr char message[] = "Event subscription was denied.";
                const auto count = (std::min)(sizeof(message), errorBufferCapacity);
                std::memcpy(errorBuffer, message, count);
                errorBuffer[errorBufferCapacity - 1] = '\0';
            }
            return false;
        }
        return true;
    }

    void OnUnload(void*) noexcept {}

    const GPlatform::Runtime::RuntimePluginDescriptorV1 descriptor{
        GPlatform::Runtime::RuntimePluginAbiVersion,
        GPlatform::Runtime::RuntimePluginEngineApiVersion,
        "test.runtime",
        "Runtime Plugin Integration Test",
        1, 2, 0,
        nullptr,
        0,
        GPlatform::Runtime::PluginCapabilityBits(GPlatform::Runtime::RuntimePluginCapability::RuntimeSystems) |
            GPlatform::Runtime::PluginCapabilityBits(GPlatform::Runtime::RuntimePluginCapability::Events) |
            GPlatform::Runtime::PluginCapabilityBits(GPlatform::Runtime::RuntimePluginCapability::SceneRead) |
            GPlatform::Runtime::PluginCapabilityBits(GPlatform::Runtime::RuntimePluginCapability::SceneWrite),
        &CreatePlugin,
        &DestroyPlugin,
        &OnLoad,
        &OnUnload
    };
}

GPLATFORM_RUNTIME_PLUGIN_EXPORT
const GPlatform::Runtime::RuntimePluginDescriptorV1* GPlatformGetRuntimePluginV1() noexcept
{
    return &descriptor;
}
