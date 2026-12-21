#include "Engine/Memory/Memory.hpp"

#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <limits>

namespace {
struct FuzzResource {
    explicit FuzzResource(std::uint64_t input) : value(input) {}
    std::uint64_t value{};
};
}

extern "C" int LLVMFuzzerTestOneInput(const std::uint8_t* data, std::size_t size) {
    Engine::StackArena arena(4096);
    Engine::ResourceManager resources(32);
    for (std::size_t i = 0; i < size; ++i) {
        const auto operation = data[i] % 5;
        const auto amount = static_cast<std::size_t>(data[i]) + 1;
        switch (operation) {
        case 0: {
            const auto alignment = std::size_t{1} << (data[i] % 7);
            (void)arena.allocate(amount, alignment);
            if (arena.used() > arena.capacity()) std::abort();
            break;
        }
        case 1: {
            const auto marker = arena.mark();
            (void)arena.allocate(amount, alignof(std::max_align_t));
            if (!arena.rewind(marker)) std::abort();
            break;
        }
        case 2:
            arena.reset();
            if (arena.used() != 0) std::abort();
            break;
        case 3: {
            const auto handle = resources.create<FuzzResource>(
                static_cast<std::uint64_t>(data[i]) * 0x9e3779b97f4a7c15ull + i);
            const auto pin = resources.get(handle);
            if (!pin || !resources.destroy(handle) || resources.get(handle)) std::abort();
            break;
        }
        case 4: {
            Engine::EngineResourceGovernor governor(4096);
            if (!governor.set_category_limit("fuzz", 4096)) std::abort();
            const auto bytes = amount * (static_cast<std::size_t>(data[i]) + 1);
            auto reservation = governor.try_reserve("fuzz", bytes);
            if (reservation && reservation.bytes() != bytes) std::abort();
            break;
        }
        }
    }
    return 0;
}
