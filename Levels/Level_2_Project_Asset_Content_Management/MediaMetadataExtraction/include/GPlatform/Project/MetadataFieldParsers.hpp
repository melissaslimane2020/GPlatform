#pragma once
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <vector>
namespace GPlatform::Project::MetadataFields {
struct IccHeader { std::uint32_t declaredBytes=0; std::string deviceClass,colorSpace,connectionSpace,version,renderingIntent; };
std::optional<std::string> NormalizeExifTag(std::string_view key,std::string_view raw);
std::optional<std::string> NormalizeIptcTag(std::string_view key,std::string_view raw);
std::optional<std::string> NormalizeXmpTag(std::string_view key,std::string_view raw);
std::optional<std::string> NormalizeTag(std::string_view nameSpace,std::string_view key,std::string_view raw);
std::optional<double> ParseRational(std::string_view raw);
std::optional<std::uint64_t> ParseBitrate(std::string_view raw);
std::optional<IccHeader> ParseIccHeader(const std::vector<std::uint8_t>& bytes);
std::string DescribeHdrTransfer(std::uint32_t value,bool pq,bool hlg);
std::string DescribeChannelLayout(std::uint32_t mask,std::uint32_t channels);
std::string FormatBitrate(std::uint64_t bitsPerSecond);
}
