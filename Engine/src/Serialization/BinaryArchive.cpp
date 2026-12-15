#include "Engine/Serialization/BinaryArchive.hpp"
namespace Engine {
void BinaryWriter::write_string(const std::string& s){write<std::uint64_t>(s.size());auto p=reinterpret_cast<const std::byte*>(s.data());bytes_.insert(bytes_.end(),p,p+s.size());}
Result<std::string> BinaryReader::read_string(std::size_t max){auto n=read<std::uint64_t>();if(!n)return Result<std::string>::failure(n.error());if(n.value()>max||n.value()>remaining())return Result<std::string>::failure(ErrorCode::CorruptData,"Invalid archive string length");std::string s(reinterpret_cast<const char*>(bytes_.data()+offset_),static_cast<std::size_t>(n.value()));offset_+=static_cast<std::size_t>(n.value());return Result<std::string>::success(std::move(s));}
}
