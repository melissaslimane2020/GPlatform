#pragma once
#include <string>
#include <string_view>
namespace Engine {class PlatformInfo{public:static std::string_view name()noexcept;static unsigned hardware_threads()noexcept;static std::string environment(std::string_view key);static std::string executable_path();};}
