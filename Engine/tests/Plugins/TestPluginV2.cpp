#include "Engine/Plugins/PluginRegistry.hpp"
#include "Engine/Plugins/PluginABI.hpp"
ENGINE_PLUGIN_ABI_EXPORT { return &Engine::kCurrentPluginAbi; }
class DynamicTestPluginV2 final:public Engine::IPlugin{public:std::string_view name()const noexcept override{return "dynamic-test";}std::vector<std::string> required_capabilities()const override{return {"logging-v2"};}Engine::Result<void> on_load()override{return Engine::Result<void>::success();}void on_unload()noexcept override{}};
ENGINE_PLUGIN_EXPORT Engine::IPlugin* EngineCreatePlugin(){return new DynamicTestPluginV2();}
ENGINE_PLUGIN_EXPORT void EngineDestroyPlugin(Engine::IPlugin*p){delete p;}
