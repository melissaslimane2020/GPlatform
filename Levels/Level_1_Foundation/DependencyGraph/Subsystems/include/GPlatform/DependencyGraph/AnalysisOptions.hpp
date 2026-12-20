#pragma once
#include "CancellationToken.hpp"
#include <chrono>
#include <cstddef>
#include <limits>
namespace GPlatform::DependencyGraph {
struct AnalysisOptions {
 std::size_t max_results{100000};
 std::size_t max_depth{std::numeric_limits<std::size_t>::max()};
 std::size_t max_visited_nodes{1000000};
 std::chrono::milliseconds timeout{5000};
 CancellationToken cancellation;
};
}