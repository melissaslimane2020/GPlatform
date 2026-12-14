#include "GPlatform/Runtime/RuntimePlugin.hpp"
#include "RuntimePluginTestContract.hpp"

#include <string>

namespace
{
    class TestRuntimePlugin final : public GPlatform::Runtime::IRuntimePlugin
    {
    public:
        bool OnLoad(GPlatform::Runtime::PluginContext& context, std::string& error) override
        {
            const auto token = context.RegisterSystem("CreateEntity", 5,
                [](GPlatform::Scene::World& world, float)
                {
                    (void)world.CreateEntity("Runtime plugin tick");
                });
            if (token == 0)
            {
                error = "Runtime system registration was denied.";
                return false;
            }

            if (!context.Subscribe<RuntimePluginTestEvent>(
                [](const RuntimePluginTestEvent& event)
                {
                    if (event.observed) *event.observed += event.increment;
                }))
            {
                error = "Event subscription was denied.";
                return false;
            }
            return true;
        }

        void OnUnload() noexcept override {}
    };

    GPlatform::Runtime::IRuntimePlugin* CreatePlugin()
    {
        return new TestRuntimePlugin();
    }

    void DestroyPlugin(GPlatform::Runtime::IRuntimePlugin* plugin) noexcept
    {
        delete plugin;
    }

    const GPlatform::Runtime::RuntimePluginDescriptorV1 descriptor{
        GPlatform::Runtime::RuntimePluginAbiVersion,
        GPlatform::Runtime::RuntimePluginEngineApiVersion,
        "test.runtime",
        "Runtime Plugin Integration Test",
        1, 2, 0,
        nullptr,
        0,
        static_cast<std::uint64_t>(GPlatform::Runtime::RuntimePluginCapability::RuntimeSystems) |
            static_cast<std::uint64_t>(GPlatform::Runtime::RuntimePluginCapability::Events),
        &CreatePlugin,
        &DestroyPlugin
    };
}

GPLATFORM_RUNTIME_PLUGIN_EXPORT
const GPlatform::Runtime::RuntimePluginDescriptorV1* GPlatformGetRuntimePluginV1() noexcept
{
    return &descriptor;
}
