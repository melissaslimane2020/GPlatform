#pragma once
#include <atomic>
#include <cstdint>
#include <map>
#include <memory>
#include <mutex>
#include <string>
#include <string_view>
namespace Engine {
class Metrics{mutable std::mutex mutex_;std::map<std::string,std::shared_ptr<std::atomic<std::int64_t>>,std::less<>> values_;std::shared_ptr<std::atomic<std::int64_t>> get(std::string_view);public:void increment(std::string_view,std::int64_t amount=1);void set(std::string_view,std::int64_t);std::int64_t value(std::string_view)const;std::map<std::string,std::int64_t,std::less<>> snapshot()const;};
}
