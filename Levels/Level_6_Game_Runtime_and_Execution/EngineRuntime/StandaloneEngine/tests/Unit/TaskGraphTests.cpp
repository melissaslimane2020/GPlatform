#include "Engine/Tasks/TaskGraph.hpp"
#include <atomic>
#include <cassert>
#include <chrono>
#include <string_view>
#include <thread>

int main(int argc, char** argv) {
    using namespace std::chrono_literals;
    const bool integration = argc > 1 && std::string_view(argv[1]) == "integration";
    Engine::ThreadPool pool(2);

    if (!integration) {
        Engine::TaskGraph invalid;
        assert(!invalid.add("", {}, [] { return Engine::Result<void>::success(); }));
        assert(!invalid.add("self", {"self"}, [] { return Engine::Result<void>::success(); }));
        assert(invalid.add("unique", {}, [] { return Engine::Result<void>::success(); }));
        assert(!invalid.add("unique", {}, [] { return Engine::Result<void>::success(); }));

        Engine::TaskGraph missing;
        assert(missing.add("child", {"absent"}, [] { return Engine::Result<void>::success(); }));
        assert(!missing.execute(pool));

        Engine::TaskGraph cyclic;
        assert(cyclic.add("a", {"b"}, [] { return Engine::Result<void>::success(); }));
        assert(cyclic.add("b", {"a"}, [] { return Engine::Result<void>::success(); }));
        assert(!cyclic.execute(pool));
    } else {
        Engine::TaskGraph graph;
        std::atomic<int> attempts{0};
        std::atomic<int> sequence{0};
        assert(graph.add("root", {}, [&] {
            sequence.store(1, std::memory_order_release);
            return Engine::Result<void>::success();
        }));
        Engine::TaskGraphOptions retry;
        retry.max_retries = 1;
        assert(graph.add("child", {"root"}, [&] {
            assert(sequence.load(std::memory_order_acquire) == 1);
            if (attempts.fetch_add(1, std::memory_order_relaxed) == 0)
                return Engine::Result<void>::failure(Engine::ErrorCode::Internal, "retry once");
            sequence.store(2, std::memory_order_release);
            return Engine::Result<void>::success();
        }, retry));
        auto completed = graph.execute(pool);
        assert(completed);
        assert(completed.value().at("root").status == Engine::TaskStatus::Succeeded);
        assert(completed.value().at("child").status == Engine::TaskStatus::Succeeded);
        assert(completed.value().at("child").attempts == 2);
        assert(sequence.load(std::memory_order_acquire) == 2);

        Engine::TaskGraph timed;
        Engine::TaskGraphOptions deadline;
        deadline.timeout = 1ms;
        assert(timed.add("slow", {}, [] {
            std::this_thread::sleep_for(5ms);
            return Engine::Result<void>::success();
        }, deadline));
        auto timedResult = timed.execute(pool);
        assert(timedResult);
        assert(timedResult.value().at("slow").status == Engine::TaskStatus::DeadlineExceeded);
    }

    pool.shutdown();
    return 0;
}
