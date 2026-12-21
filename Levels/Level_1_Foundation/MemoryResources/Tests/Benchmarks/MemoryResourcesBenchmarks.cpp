#include "Engine/Memory/Memory.hpp"

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cstdint>
#include <cstddef>
#include <cstdlib>
#include <iostream>
#include <limits>
#include <string>
#include <string_view>
#include <thread>
#include <vector>

namespace {
using Clock = std::chrono::steady_clock;

template<class Function>
void Measure(std::string_view name, std::size_t iterations, Function&& function) {
    const auto start = Clock::now();
    for (std::size_t i = 0; i < iterations; ++i) function(i);
    const auto elapsed = std::chrono::duration_cast<std::chrono::nanoseconds>(
        Clock::now() - start).count();
    const auto ns = elapsed < 0 ? std::uint64_t{0} : static_cast<std::uint64_t>(elapsed);
    const auto perOperation = iterations ? ns / iterations : 0;
    std::cout << name << ',' << iterations << ',' << ns << ',' << perOperation << '\n';
}
}

int main(int argc, char** argv) {
    std::size_t iterations = 250000;
    if (argc > 1) {
        try { iterations = static_cast<std::size_t>(std::stoull(argv[1])); }
        catch (...) { std::cerr << "iterations must be a positive integer\n"; return EXIT_FAILURE; }
    }
    if (iterations == 0) return EXIT_FAILURE;

    std::cout << "workload,iterations,total_ns,ns_per_operation\n";
    Engine::HeapAllocator heap;
    Measure("heap_allocate_deallocate_64", iterations, [&](std::size_t) {
        void* block = heap.allocate(64, alignof(std::max_align_t));
        if (!block) std::abort();
        heap.deallocate(block, 64, alignof(std::max_align_t));
    });

    Engine::PoolAllocator pool(64, 4096);
    Measure("pool_allocate_deallocate_64", iterations, [&](std::size_t) {
        void* block = pool.allocate(64, alignof(std::max_align_t));
        if (!block) std::abort();
        pool.deallocate(block, 64, alignof(std::max_align_t));
    });

    Engine::LinearArena linear(1024 * 1024);
    Measure("linear_arena_allocate_32_reset", iterations, [&](std::size_t) {
        if (!linear.allocate(32, alignof(std::max_align_t))) {
            linear.reset();
            if (!linear.allocate(32, alignof(std::max_align_t))) std::abort();
        }
    });

    Engine::MemoryManager manager(64u * 1024u * 1024u);
    manager.set_diagnostics_enabled(true);
    Measure("memory_manager_allocate_deallocate_64", iterations, [&](std::size_t) {
        void* block = manager.allocate(64, alignof(std::max_align_t));
        if (!block) std::abort();
        manager.deallocate(block);
    });
    const auto workerCount = std::min<std::size_t>(8,
        std::max<std::size_t>(2, std::thread::hardware_concurrency()));
    const auto perWorker = iterations / workerCount + 1;
    std::atomic<bool> concurrentFailure{false};
    const auto concurrentStart = Clock::now();
    std::vector<std::thread> workers;
    workers.reserve(workerCount);
    for (std::size_t worker = 0; worker < workerCount; ++worker) {
        workers.emplace_back([&] {
            for (std::size_t i = 0; i < perWorker; ++i) {
                void* block = manager.allocate(64, alignof(std::max_align_t));
                if (!block) { concurrentFailure.store(true, std::memory_order_relaxed); continue; }
                manager.deallocate(block);
            }
        });
    }
    for (auto& worker : workers) worker.join();
    const auto concurrentElapsed = std::chrono::duration_cast<std::chrono::nanoseconds>(
        Clock::now() - concurrentStart).count();
    if (concurrentFailure.load(std::memory_order_relaxed)) return EXIT_FAILURE;
    const auto concurrentTotal = static_cast<std::uint64_t>(concurrentElapsed < 0 ? 0 : concurrentElapsed);
    std::cout << "memory_manager_concurrent_allocate_deallocate_64,"
        << perWorker * workerCount << ',' << concurrentTotal << ','
        << concurrentTotal / (perWorker * workerCount) << '\\n';

    const auto diagnostics = manager.diagnostics_snapshot();
    std::cout << "manager_allocation_latency_p50_ns," << diagnostics.allocation_latency.p50_nanoseconds << '\n';
    std::cout << "manager_allocation_latency_p95_ns," << diagnostics.allocation_latency.p95_nanoseconds << '\n';
    std::cout << "manager_allocation_latency_p99_ns," << diagnostics.allocation_latency.p99_nanoseconds << '\n';
    std::cout << "manager_deallocation_latency_p50_ns," << diagnostics.deallocation_latency.p50_nanoseconds << '\n';
    std::cout << "manager_deallocation_latency_p95_ns," << diagnostics.deallocation_latency.p95_nanoseconds << '\n';
    std::cout << "manager_deallocation_latency_p99_ns," << diagnostics.deallocation_latency.p99_nanoseconds << '\n';
    return EXIT_SUCCESS;
}
