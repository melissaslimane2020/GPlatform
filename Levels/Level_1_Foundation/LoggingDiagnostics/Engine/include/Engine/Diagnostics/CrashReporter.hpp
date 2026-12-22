#pragma once
#include <filesystem>
namespace Engine {class CrashReporter{static std::filesystem::path path_;static void handler();public:static void install(std::filesystem::path report_file);static void uninstall();};}
