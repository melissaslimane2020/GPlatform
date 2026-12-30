#include "Engine/Engine.hpp"
#include <atomic>
#include <cassert>
#include <chrono>
#include <cstdint>
#include <iostream>
#include <string>
#include <thread>
#include <vector>

using namespace Engine;
namespace {
constexpr EngineApiVersionRange range{{0, 2, 0}, {0, 10, 0}};
void unit() {
    static_assert(kEngineApiVersion.major == 0 && kEngineApiVersion.minor == 2);
    assert(evaluate_engine_api_compatibility({0,2,0}, range) == EngineApiCompatibility::Compatible);
    assert(evaluate_engine_api_compatibility({0,9,7}, range) == EngineApiCompatibility::Compatible);
    assert(evaluate_engine_api_compatibility({0,1,9}, range) == EngineApiCompatibility::ProviderTooOld);
    assert(evaluate_engine_api_compatibility({0,10,0}, range) == EngineApiCompatibility::ProviderOutsideRange);
    assert(evaluate_engine_api_compatibility({1,0,0}, range) == EngineApiCompatibility::MajorMismatch);
}
void integration() {
    // Compile through the public umbrella header and verify the published API version.
    const EngineApiVersion provider = kEngineApiVersion;
    const EngineApiVersionRange consumer{{provider.major, provider.minor, 0},
                                         {provider.major, provider.minor + 1, 0}};
    assert(evaluate_engine_api_compatibility(provider, consumer) == EngineApiCompatibility::Compatible);
}
void runConcurrencyTest() {
    std::atomic<std::uint64_t> accepted{0};
    std::vector<std::thread> threads;
    for (int t=0; t<8; ++t) threads.emplace_back([&] {
        for (int i=0; i<10000; ++i)
            if (evaluate_engine_api_compatibility({0,2,1}, range) == EngineApiCompatibility::Compatible)
                accepted.fetch_add(1, std::memory_order_relaxed);
    });
    for (auto& thread : threads) thread.join();
    assert(accepted.load() == 80000);
}
void stress() {
    constexpr std::uint64_t count=250000;
    std::uint64_t accepted=0;
    const auto begin=std::chrono::steady_clock::now();
    for (std::uint64_t i=0; i<count; ++i)
        accepted += evaluate_engine_api_compatibility({0,2,static_cast<std::uint32_t>(i%100)}, range)
                    == EngineApiCompatibility::Compatible;
    const auto ns=std::chrono::duration_cast<std::chrono::nanoseconds>(
        std::chrono::steady_clock::now()-begin).count();
    assert(accepted==count);
    std::cout << "checks,accepted,elapsed_ns,checks_per_second\n" << count << "," << accepted
              << "," << ns << "," << (ns ? 1e9*static_cast<double>(count)/ns : 0.0) << "\n";
}
void recovery() {
    const EngineApiVersionRange invalid{{0,3,0},{0,2,0}};
    assert(evaluate_engine_api_compatibility({0,2,0}, invalid) == EngineApiCompatibility::InvalidRange);
    assert(evaluate_engine_api_compatibility({0,2,0}, range) == EngineApiCompatibility::Compatible);
}
void security() {
    const EngineApiVersionRange cross_major{{0,1,0},{1,0,0}};
    const EngineApiVersionRange empty{{0,2,0},{0,2,0}};
    assert(!engine_api_version_range_valid(cross_major));
    assert(evaluate_engine_api_compatibility({0,2,0}, cross_major) == EngineApiCompatibility::InvalidRange);
    assert(evaluate_engine_api_compatibility({0,2,0}, empty) == EngineApiCompatibility::InvalidRange);
    assert(evaluate_engine_api_compatibility({0,2,0}, range) == EngineApiCompatibility::Compatible);
}
}
int main(int argc, char** argv) {
    assert(argc==2);
    const std::string mode=argv[1];
    if(mode=="unit") unit();
    else if(mode=="integration") integration();
    else if(mode=="concurrency") runConcurrencyTest();
    else if(mode=="stress") stress();
    else if(mode=="recovery") recovery();
    else if(mode=="security") security();
    else assert(false);
}
