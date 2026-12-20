#pragma once
#include <cstddef>
#include <cstdint>
#include <span>
#include <vector>
namespace GPlatform::Events::Distributed {struct FrameHeader{std::uint32_t magic=0x47504556;std::uint16_t version=2,flags=0;std::uint32_t payloadSize=0;std::uint64_t sequence=0;std::uint32_t checksum=0;};inline constexpr std::size_t FrameHeaderSize=24;bool EncodeFrame(const FrameHeader&,std::span<const std::byte>,std::vector<std::byte>&,std::size_t);bool DecodeFrame(std::span<const std::byte>,FrameHeader&,std::span<const std::byte>&,std::size_t);}