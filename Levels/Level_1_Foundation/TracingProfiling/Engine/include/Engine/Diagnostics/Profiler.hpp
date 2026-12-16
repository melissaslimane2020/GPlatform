#pragma once
#include <chrono>
#include <cstdint>
#include <map>
#include <mutex>
#include <string>
#include <string_view>
namespace Engine {
struct ProfileSample{std::uint64_t calls{},total_ns{},min_ns{},max_ns{};};
class Profiler{mutable std::mutex mutex_;std::map<std::string,ProfileSample,std::less<>> samples_;public:void record(std::string_view,std::uint64_t ns);std::map<std::string,ProfileSample,std::less<>> snapshot()const;void reset();};
class ProfileScope{Profiler* profiler_;std::string name_;std::chrono::steady_clock::time_point start_;public:ProfileScope(Profiler&,std::string);~ProfileScope();ProfileScope(const ProfileScope&)=delete;ProfileScope& operator=(const ProfileScope&)=delete;};
}
