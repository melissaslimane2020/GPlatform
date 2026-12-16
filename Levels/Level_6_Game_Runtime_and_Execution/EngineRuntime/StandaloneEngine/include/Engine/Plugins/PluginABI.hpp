#pragma once
#include <cstddef>
#include <cstdint>
#include <type_traits>

#ifdef _WIN32
#define ENGINE_PLUGIN_EXPORT extern "C" __declspec(dllexport)
#else
#define ENGINE_PLUGIN_EXPORT extern "C" __attribute__((visibility("default")))
#endif

namespace Engine {
inline constexpr std::uint32_t kPluginAbiMajor = 1;
inline constexpr std::uint32_t kPluginAbiMinor = 0;

// This descriptor is deliberately C-compatible: fixed-width integers only,
// no STL types, ownership, exceptions, or compiler-managed objects cross it.
struct PluginAbiDescriptor {
    std::uint32_t struct_size;
    std::uint32_t abi_major;
    std::uint32_t abi_minor;
    std::uint32_t minimum_host_minor;
    std::uint64_t abi_fingerprint;
};
static_assert(std::is_standard_layout_v<PluginAbiDescriptor>);
static_assert(std::is_trivially_copyable_v<PluginAbiDescriptor>);

constexpr std::uint64_t plugin_abi_fingerprint() noexcept {
#if defined(_MSC_VER)
    constexpr std::uint64_t compiler = 0x4d534356ULL;
#elif defined(__clang__)
    constexpr std::uint64_t compiler = 0x434c414eULL;
#elif defined(__GNUC__)
    constexpr std::uint64_t compiler = 0x474e5543ULL;
#else
    constexpr std::uint64_t compiler = 0x554e4b4eULL;
#endif
#if defined(_LIBCPP_VERSION)
    constexpr std::uint64_t standard_library = 0x4c494243ULL;
#elif defined(__GLIBCXX__)
    constexpr std::uint64_t standard_library =
        0x474c4942ULL ^ static_cast<std::uint64_t>(_GLIBCXX_USE_CXX11_ABI);
#elif defined(_MSVC_STL_VERSION)
    constexpr std::uint64_t standard_library = 0x4d535354ULL;
#else
    constexpr std::uint64_t standard_library = 0x554e4b4cULL;
#endif
#if defined(_WIN32)
    constexpr std::uint64_t platform = 0x57494eULL;
#elif defined(__APPLE__)
    constexpr std::uint64_t platform = 0x4150504cULL;
#elif defined(__linux__)
    constexpr std::uint64_t platform = 0x4c494e58ULL;
#else
    constexpr std::uint64_t platform = 0x554e4b50ULL;
#endif
#if defined(__x86_64__) || defined(_M_X64)
    constexpr std::uint64_t architecture = 0x583634ULL;
#elif defined(__aarch64__) || defined(_M_ARM64)
    constexpr std::uint64_t architecture = 0x413634ULL;
#elif defined(__i386__) || defined(_M_IX86)
    constexpr std::uint64_t architecture = 0x583836ULL;
#else
    constexpr std::uint64_t architecture = 0x554e4b41ULL;
#endif
    return (compiler << 32U) ^ (standard_library << 16U) ^
           (platform << 8U) ^ architecture ^ sizeof(void*);
}

inline constexpr PluginAbiDescriptor kCurrentPluginAbi{
    sizeof(PluginAbiDescriptor), kPluginAbiMajor, kPluginAbiMinor, 0,
    plugin_abi_fingerprint()
};

inline bool is_plugin_abi_compatible(const PluginAbiDescriptor& plugin) noexcept {
    return plugin.struct_size >= sizeof(PluginAbiDescriptor) &&
           plugin.abi_major == kPluginAbiMajor &&
           plugin.abi_minor <= kPluginAbiMinor &&
           plugin.minimum_host_minor <= kPluginAbiMinor &&
           plugin.abi_fingerprint == kCurrentPluginAbi.abi_fingerprint;
}
} // namespace Engine

using EngineGetPluginAbiDescriptorFn = const Engine::PluginAbiDescriptor* (*)();
#define ENGINE_PLUGIN_ABI_EXPORT \
    ENGINE_PLUGIN_EXPORT const Engine::PluginAbiDescriptor* EngineGetPluginAbiDescriptor() noexcept
