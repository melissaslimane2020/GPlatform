#include "GPlatform/Events/EventJournal.hpp"
#include <array>
#include <fstream>
#include <limits>
#include <stdexcept>
#include <string_view>
namespace GPlatform::Events {
namespace {
constexpr std::uint32_t Magic=0x4A455047;
constexpr std::uint16_t Version=1;
void Put(std::ostream& out,std::uint64_t value,unsigned bytes){for(unsigned i=0;i<bytes;++i)out.put(static_cast<char>((value>>(i*8))&0xff));}
bool Get(std::istream& in,std::uint64_t& value,unsigned bytes){value=0;for(unsigned i=0;i<bytes;++i){int c=in.get();if(c==EOF)return false;value|=static_cast<std::uint64_t>(static_cast<unsigned char>(c))<<(i*8);}return true;}
std::uint32_t Crc32(std::span<const std::byte> data){std::uint32_t crc=0xffffffffu;for(auto b:data){crc^=std::to_integer<std::uint8_t>(b);for(int i=0;i<8;++i)crc=(crc>>1)^(0xedb88320u&static_cast<std::uint32_t>(-(static_cast<int>(crc&1))));}return ~crc;}
std::vector<std::byte> ChecksumInput(std::uint64_t seq,std::string_view type,std::span<const std::byte> payload){std::vector<std::byte> v;v.reserve(8+type.size()+payload.size());for(unsigned i=0;i<8;++i)v.push_back(static_cast<std::byte>((seq>>(i*8))&0xff));for(unsigned char c:type)v.push_back(static_cast<std::byte>(c));v.insert(v.end(),payload.begin(),payload.end());return v;}
}
EventJournal::EventJournal(std::filesystem::path file):file_(std::move(file)){
 if(file_.empty())throw std::invalid_argument("Journal path cannot be empty");
 std::string error;if(!Replay([](const JournalRecord&){return true;},error))throw std::runtime_error("Cannot open/replay event journal: "+error);
 std::ifstream in(file_,std::ios::binary);if(!in)return;std::uint64_t magic,version,typeLen,payloadLen,seq,crc;
 while(Get(in,magic,4)){if(!Get(in,version,2)||!Get(in,typeLen,2)||!Get(in,payloadLen,4)||!Get(in,seq,8)||!Get(in,crc,4))break;lastSequence_=seq;in.seekg(static_cast<std::streamoff>(typeLen+payloadLen),std::ios::cur);if(!in)break;}
}
bool EventJournal::Append(std::string type,std::span<const std::byte> payload,std::uint64_t* sequence){
 if(type.empty()||type.size()>std::numeric_limits<std::uint16_t>::max()||payload.size()>std::numeric_limits<std::uint32_t>::max())return false;
 std::scoped_lock lock(mutex_);if(lastSequence_==std::numeric_limits<std::uint64_t>::max())return false;
 const auto seq=lastSequence_+1;const auto check=ChecksumInput(seq,type,payload);const auto crc=Crc32(check);
 std::ofstream out(file_,std::ios::binary|std::ios::app);if(!out)return false;
 Put(out,Magic,4);Put(out,Version,2);Put(out,type.size(),2);Put(out,payload.size(),4);Put(out,seq,8);Put(out,crc,4);
 out.write(type.data(),static_cast<std::streamsize>(type.size()));if(!payload.empty())out.write(reinterpret_cast<const char*>(payload.data()),static_cast<std::streamsize>(payload.size()));
 out.flush();if(!out)return false;lastSequence_=seq;if(sequence)*sequence=seq;return true;
}
bool EventJournal::Replay(const std::function<bool(const JournalRecord&)>& visitor,std::string& error)const{
 if(!visitor){error="Replay visitor is empty";return false;}std::scoped_lock lock(mutex_);std::ifstream in(file_,std::ios::binary);
 if(!in){if(!std::filesystem::exists(file_))return true;error="Unable to open journal";return false;}
 std::uint64_t expected=1;
 for(;;){
  if(in.peek()==std::char_traits<char>::eof())return true;
  std::uint64_t magic=0,version=0,typeLen=0,payloadLen=0,seq=0,crc=0;
  if(!Get(in,magic,4)){error="Truncated record magic";return false;}
  if(!Get(in,version,2)||!Get(in,typeLen,2)||!Get(in,payloadLen,4)||!Get(in,seq,8)||!Get(in,crc,4)){error="Truncated journal header";return false;}
  if(magic!=Magic||version!=Version||typeLen==0||payloadLen>256ull*1024*1024){error="Invalid journal record header";return false;}
  if(seq!=expected++){error="Non-contiguous journal sequence";return false;}
  JournalRecord record;record.sequence=seq;record.type.resize(static_cast<std::size_t>(typeLen));record.payload.resize(static_cast<std::size_t>(payloadLen));
  in.read(record.type.data(),static_cast<std::streamsize>(typeLen));if(!record.payload.empty())in.read(reinterpret_cast<char*>(record.payload.data()),static_cast<std::streamsize>(payloadLen));
  if(!in){error="Truncated journal record";return false;}
  if(Crc32(ChecksumInput(seq,record.type,record.payload))!=crc){error="Journal checksum mismatch";return false;}
  if(!visitor(record))return true;
 }
}
std::uint64_t EventJournal::LastSequence()const noexcept{std::scoped_lock lock(mutex_);return lastSequence_;}
} // namespace GPlatform::Events
