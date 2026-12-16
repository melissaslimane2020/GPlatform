#pragma once
#include "Engine/Core/Error.hpp"
#include <filesystem>
#include <span>
#include <vector>
namespace Engine {
class IFileSystem{public:virtual ~IFileSystem()=default;virtual Result<std::vector<std::byte>> read_all(const std::filesystem::path&)=0;virtual Result<void> write_all(const std::filesystem::path&,std::span<const std::byte>)=0;virtual bool exists(const std::filesystem::path&)const=0;};
class NativeFileSystem final:public IFileSystem{public:Result<std::vector<std::byte>> read_all(const std::filesystem::path&)override;Result<void> write_all(const std::filesystem::path&,std::span<const std::byte>)override;bool exists(const std::filesystem::path&)const override;};
}
