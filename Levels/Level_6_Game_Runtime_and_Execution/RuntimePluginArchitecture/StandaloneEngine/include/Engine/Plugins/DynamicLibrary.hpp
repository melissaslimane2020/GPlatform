#pragma once
#include "Engine/Core/Error.hpp"
#include <filesystem>
#include <string>
namespace Engine {
class DynamicLibrary{void* handle_{};public:DynamicLibrary()=default;~DynamicLibrary();DynamicLibrary(const DynamicLibrary&)=delete;DynamicLibrary& operator=(const DynamicLibrary&)=delete;DynamicLibrary(DynamicLibrary&&)noexcept;DynamicLibrary& operator=(DynamicLibrary&&)noexcept;Result<void> open(const std::filesystem::path&);void close()noexcept;void* symbol(const char*)const noexcept;bool is_open()const noexcept{return handle_!=nullptr;}};
}
