#pragma once
#include <compare>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
namespace GPlatform::Subsystems { struct SubsystemVersion { std::uint32_t major{},minor{},patch{}; friend auto operator<=>(const SubsystemVersion&,const SubsystemVersion&)=default; static std::optional<SubsystemVersion> Parse(std::string_view); std::string ToString()const; }; }