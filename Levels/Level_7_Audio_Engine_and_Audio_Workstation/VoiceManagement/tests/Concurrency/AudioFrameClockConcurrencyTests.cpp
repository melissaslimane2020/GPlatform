#include "GPlatform/Audio/AudioClock.hpp"

#include <array>
#include <cassert>
#include <cstdint>
#include <thread>

int main()
{
    using GPlatform::Audio::AudioFrameClock;
    AudioFrameClock clock;
    constexpr std::size_t threadCount = 8;
    constexpr std::uint64_t advancesPerThread = 4000;
    std::array<std::thread, threadCount> workers;

    for (auto& worker : workers) {
        worker = std::thread([&clock] {
            for (std::uint64_t i = 0; i < advancesPerThread; ++i) {
                std::uint64_t firstFrame = 0;
                const bool advanced = clock.TryAdvance(1, firstFrame);
                assert(advanced);
            }
        });
    }
    for (auto& worker : workers) worker.join();

    std::uint64_t position = 0;
    assert(clock.TryGetPosition(position));
    assert(position == threadCount * advancesPerThread);
    return 0;
}
