#pragma once
#include <cstddef>
#include <cstdint>
#include <limits>
namespace Engine {
using MemorySize=std::size_t; using MemoryAlignment=std::size_t; using ResourceGeneration=std::uint32_t;
inline constexpr ResourceGeneration InvalidResourceGeneration=0;
struct MemoryRegion final { void* data{}; MemorySize size{}; explicit operator bool()const noexcept{return data&&size;} };
struct MemoryUsage final { MemorySize current{},peak{},limit{std::numeric_limits<MemorySize>::max()}; };
}
