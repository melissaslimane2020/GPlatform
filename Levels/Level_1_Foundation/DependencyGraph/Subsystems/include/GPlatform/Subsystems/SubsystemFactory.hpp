#pragma once
#include "SubsystemDescriptor.hpp"
#include "SubsystemErrors.hpp"
#include <functional>
#include <map>
#include <string>
#include <string_view>
namespace GPlatform::Subsystems { class SubsystemFactory { public:using Creator=std::function<Result<SubsystemDescriptor>()>;Result<void> Register(std::string,Creator);Result<SubsystemDescriptor> Create(std::string_view)const;private:std::map<std::string,Creator> creators_; }; }