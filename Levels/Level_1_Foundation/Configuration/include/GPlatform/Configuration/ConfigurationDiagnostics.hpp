#pragma once
#include <cstddef>
#include <cstdint>
#include <string>

namespace GPlatform::Configuration {
struct ConfigurationDiagnostics {
    std::size_t key_count{};
    std::size_t serialized_bytes{};
    std::size_t rejected_updates{};
    std::size_t load_attempts{};
    std::size_t load_failures{};
    std::size_t load_successes{};
    std::size_t save_attempts{};
    std::size_t save_failures{};
    std::size_t apply_failures{};
    std::size_t watcher_failures{};
    std::uint64_t last_loaded_revision{};
    std::uint64_t last_saved_revision{};
    std::uint64_t last_apply_duration_microseconds{};
    std::string last_error;
};
}
