#pragma once
#include <chrono>
#include <cstdint>
#include <mutex>
#include <string>
#include <string_view>
#include <thread>
#include <vector>
namespace Engine {
struct TraceSpan{std::string name;std::uint64_t begin_ns{},end_ns{};std::thread::id thread;};
class TraceRecorder{std::chrono::steady_clock::time_point origin_{std::chrono::steady_clock::now()};mutable std::mutex mutex_;std::vector<TraceSpan> spans_;public:void add(std::string,std::uint64_t,std::uint64_t,std::thread::id);std::vector<TraceSpan> snapshot()const;void clear();std::string to_chrome_trace_json()const;};
class TraceScope{TraceRecorder* recorder_;std::string name_;std::uint64_t begin_;public:TraceScope(TraceRecorder&,std::string);~TraceScope();};
}
