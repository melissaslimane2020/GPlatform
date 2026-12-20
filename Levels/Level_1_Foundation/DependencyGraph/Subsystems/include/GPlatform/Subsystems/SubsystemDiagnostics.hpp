#pragma once
#include "SubsystemFailure.hpp"
#include <cstdint>
#include <mutex>
#include <vector>
namespace GPlatform::Subsystems { class SubsystemDiagnostics { mutable std::mutex mutex_;std::vector<SubsystemFailure> failures_;std::uint64_t sequence_{};public:void Record(const SubsystemId&,const SubsystemError&);std::vector<SubsystemFailure> Failures()const;void Clear(); }; }