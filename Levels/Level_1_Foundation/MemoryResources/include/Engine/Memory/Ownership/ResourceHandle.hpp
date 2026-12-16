#pragma once
#include "Engine/Memory/MemoryTypes.hpp"
#include <compare>
#include <cstdint>
namespace Engine { template<class T> struct ResourceHandle final { std::uint32_t index{UINT32_MAX}; ResourceGeneration generation{InvalidResourceGeneration}; explicit operator bool()const noexcept{return index!=UINT32_MAX&&generation!=InvalidResourceGeneration;} auto operator<=>(const ResourceHandle&)const=default; }; }
