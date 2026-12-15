#include "GPlatform/Events/Distributed/DistributedEventProtocol.hpp"
#include <algorithm>
#include <limits>
namespace GPlatform::Events::Distributed {
namespace {void Put(std::vector<std::byte>&o,std::size_t p,std::uint64_t v,unsigned n){for(unsigned i=0;i<n;++i)o[p+i]=static_cast<std::byte>((v>>(i*8))&0xff);}std::uint64_t Get(std::span<const std::byte>b,std::size_t p,unsigned n){std::uint64_t v=0;for(unsigned i=0;i<n;++i)v|=static_cast<std::uint64_t>(std::to_integer<unsigned char>(b[p+i]))<<(i*8);return v;}}
bool EncodeFrame(const FrameHeader&h,std::span<const std::byte>p,std::vector<std::byte>&out,std::size_t max){if(max<FrameHeaderSize||p.size()>std::numeric_limits<std::uint32_t>::max()||p.size()+FrameHeaderSize>max)return false;out.assign(FrameHeaderSize+p.size(),std::byte{0});Put(out,0,h.magic,4);Put(out,4,h.version,2);Put(out,6,h.flags,2);Put(out,8,p.size(),4);Put(out,12,h.sequence,8);if(!p.empty())std::copy(p.begin(),p.end(),out.begin()+FrameHeaderSize);return true;}
bool DecodeFrame(std::span<const std::byte>f,FrameHeader&h,std::span<const std::byte>&p,std::size_t max){if(f.size()<FrameHeaderSize||f.size()>max)return false;h.magic=static_cast<std::uint32_t>(Get(f,0,4));h.version=static_cast<std::uint16_t>(Get(f,4,2));h.flags=static_cast<std::uint16_t>(Get(f,6,2));h.payloadSize=static_cast<std::uint32_t>(Get(f,8,4));h.sequence=Get(f,12,8);if(h.magic!=0x47504556||h.version!=1||h.payloadSize!=f.size()-FrameHeaderSize)return false;p=f.subspan(FrameHeaderSize);return true;}
}
