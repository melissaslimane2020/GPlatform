#pragma once
#include "Engine/Core/Error.hpp"
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <span>
#include <string>
#include <type_traits>
#include <vector>
namespace Engine {
class BinaryWriter{std::vector<std::byte> bytes_;public:template<class T>requires std::is_trivially_copyable_v<T>void write(T value){auto p=reinterpret_cast<const std::byte*>(&value);bytes_.insert(bytes_.end(),p,p+sizeof(T));}void write_string(const std::string&);const std::vector<std::byte>& bytes()const noexcept{return bytes_;}};
class BinaryReader{std::span<const std::byte> bytes_;std::size_t offset_{};public:explicit BinaryReader(std::span<const std::byte> b):bytes_(b){}template<class T>requires std::is_trivially_copyable_v<T>Result<T> read(){if(sizeof(T)>remaining())return Result<T>::failure(ErrorCode::CorruptData,"Archive truncated");T v;std::memcpy(&v,bytes_.data()+offset_,sizeof(T));offset_+=sizeof(T);return Result<T>::success(v);}Result<std::string> read_string(std::size_t maximum=16*1024*1024);std::size_t remaining()const noexcept{return bytes_.size()-offset_;}};
}
