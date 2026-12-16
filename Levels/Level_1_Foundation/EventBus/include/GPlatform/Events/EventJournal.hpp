#pragma once
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <functional>
#include <mutex>
#include <span>
#include <string>
#include <vector>
namespace GPlatform::Events {
struct JournalRecord { std::uint64_t sequence=0; std::string type; std::vector<std::byte> payload; };
class EventJournal final {
public:
 explicit EventJournal(std::filesystem::path file);
 bool Append(std::string type,std::span<const std::byte> payload,std::uint64_t* sequence=nullptr);
 bool Replay(const std::function<bool(const JournalRecord&)>& visitor,std::string& error) const;
 std::uint64_t LastSequence() const noexcept;
 const std::filesystem::path& Path() const noexcept { return file_; }
private:
 std::filesystem::path file_;
 mutable std::mutex mutex_;
 std::uint64_t lastSequence_=0;
};
} // namespace GPlatform::Events
