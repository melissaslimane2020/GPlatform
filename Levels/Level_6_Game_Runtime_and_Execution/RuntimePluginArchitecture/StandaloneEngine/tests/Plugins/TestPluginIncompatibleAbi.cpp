#include "Engine/Plugins/PluginABI.hpp"
static constexpr Engine::PluginAbiDescriptor incompatible{
    sizeof(Engine::PluginAbiDescriptor), 99, 0, 0,
    Engine::kCurrentPluginAbi.abi_fingerprint
};
ENGINE_PLUGIN_ABI_EXPORT { return &incompatible; }
