#pragma once
#include "Engine/Threading/ThreadPool.hpp"
#include <cstddef>
#include <functional>
#include <utility>

namespace Engine {

// TaskScheduler is a focused facade over ThreadPool. It deliberately reuses
// ThreadPool's CancellationToken so cancellation state and semantics have one
// authoritative implementation across the Engine API.
class TaskScheduler {
    ThreadPool pool_;

public:
    explicit TaskScheduler(std::size_t workers = 0) : pool_(workers) {}

    template<class F>
    auto schedule(F&& function) {
        auto submission = pool_.submit_cancellable(
            [fn = std::forward<F>(function)](CancellationToken token) mutable {
                fn(token);
            });
        auto cancellation = submission.cancellation;
        return std::pair{
            std::move(submission.future),
            [cancellation]() noexcept { cancellation.cancel(); }
        };
    }

    void shutdown() { pool_.shutdown(); }
    std::size_t worker_count() const noexcept { return pool_.worker_count(); }
};

} // namespace Engine
