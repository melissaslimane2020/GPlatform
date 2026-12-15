#pragma once
#include <array>
#include <cstdint>
#include <string_view>
namespace Engine {
enum class CpuArchitecture : std::uint8_t { Unknown, X86, X86_64, Arm32, Arm64, Wasm32, Wasm64 };
struct PlatformCapabilities {
 std::string_view operating_system{"Unknown"};
 CpuArchitecture architecture{CpuArchitecture::Unknown};
 std::array<char,13> cpu_vendor{};
 std::uint32_t pointer_bits{};
 bool little_endian{};
 std::uint32_t logical_processors{1};
 std::uint64_t physical_memory_bytes{};
 bool compiled_sse2{},compiled_avx{},compiled_avx2{},compiled_neon{};
 bool runtime_sse2{},runtime_avx{},runtime_avx2{},runtime_neon{},runtime_fma{};
};
class PlatformCapabilitiesDetector final {
public:
 static PlatformCapabilities detect() noexcept;
};
} // namespace Engine
