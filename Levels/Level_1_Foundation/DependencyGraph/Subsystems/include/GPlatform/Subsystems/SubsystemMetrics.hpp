#pragma once
#include "SubsystemId.hpp"
#include <chrono>
#include <cstdint>
#include <map>
#include <mutex>
#include <vector>
namespace GPlatform::Subsystems { struct SubsystemMetric { SubsystemId id;std::chrono::nanoseconds initialize_time{},start_time{},stop_time{},shutdown_time{};std::uint64_t failures{}; };class SubsystemMetrics { mutable std::mutex mutex_;std::map<SubsystemId,SubsystemMetric> metrics_;public:void Add(const SubsystemId&,std::chrono::nanoseconds,std::chrono::nanoseconds,std::chrono::nanoseconds,std::chrono::nanoseconds,bool);std::vector<SubsystemMetric> Snapshot()const;}; }