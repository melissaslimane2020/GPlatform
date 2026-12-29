#pragma once

#include <algorithm>
#include <chrono>
#include <cctype>
#include <exception>
#include <cstdint>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <limits>
#include <mutex>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace GPlatform::Scene
{
    enum class CommandHistoryOutcome : std::uint8_t { Succeeded = 1, Rejected = 2, RolledBack = 3 };

    struct CommandHistoryRecord
    {
        std::uint64_t id = 0;
        std::int64_t timestampUnixMs = 0;
        std::string command;
        std::string targetId;
        std::string summary;
        CommandHistoryOutcome outcome = CommandHistoryOutcome::Rejected;
        std::uint64_t parsedCommands = 0;
        std::uint64_t appliedCommands = 0;
        std::uint64_t rejectedCommands = 0;
        std::vector<std::string> diagnostics;
    };

    // Durable append-only command audit log. Records are length-prefixed binary
    // frames so arbitrary UTF-8 text (including newlines and Arabic) is preserved.
    // A truncated final frame is ignored; earlier committed records remain readable.
    class CommandHistoryStore final
    {
    public:
        explicit CommandHistoryStore(std::filesystem::path filePath)
            : m_filePath(std::move(filePath)) {}

        [[nodiscard]] const std::filesystem::path& FilePath() const noexcept { return m_filePath; }

        [[nodiscard]] bool Append(CommandHistoryRecord record, std::string* error = nullptr)
        {
            std::lock_guard lock(s_mutex);
            try
            {
                if (m_filePath.empty()) return Fail(error, "History path is empty.");
                const auto parent = m_filePath.parent_path();
                if (!parent.empty()) std::filesystem::create_directories(parent);

                std::uint64_t nextId = 1;
                std::string readError;
                std::uintmax_t validBytes = 0;
                const auto existing = ReadUnlocked(&readError, &validBytes);
                if (!readError.empty()) return Fail(error, readError);
                if (std::filesystem::exists(m_filePath) &&
                    std::filesystem::file_size(m_filePath) > validBytes)
                    std::filesystem::resize_file(m_filePath, validBytes);
                if (!existing.empty()) nextId = existing.back().id + 1;
                record.id = nextId;
                if (record.timestampUnixMs == 0)
                    record.timestampUnixMs = std::chrono::duration_cast<std::chrono::milliseconds>(
                        std::chrono::system_clock::now().time_since_epoch()).count();

                std::string payload;
                PutU64(payload, record.id);
                PutI64(payload, record.timestampUnixMs);
                PutU8(payload, static_cast<std::uint8_t>(record.outcome));
                PutU64(payload, record.parsedCommands);
                PutU64(payload, record.appliedCommands);
                PutU64(payload, record.rejectedCommands);
                if (!PutString(payload, record.command) || !PutString(payload, record.targetId) ||
                    !PutString(payload, record.summary) || record.diagnostics.size() > MaxItems)
                    return Fail(error, "History record exceeds the supported size.");

                PutU32(payload, static_cast<std::uint32_t>(record.diagnostics.size()));
                for (const auto& diagnostic : record.diagnostics)
                    if (!PutString(payload, diagnostic))
                        return Fail(error, "History diagnostic exceeds the supported size.");
                if (payload.size() > MaxRecordBytes) return Fail(error, "History record is too large.");

                const bool newFile = !std::filesystem::exists(m_filePath) ||
                    std::filesystem::file_size(m_filePath) == 0;
                std::ofstream out(m_filePath, std::ios::binary | std::ios::app);
                if (!out) return Fail(error, "Could not open command history for append.");
                if (newFile) out.write(Magic, sizeof(Magic) - 1);
                WriteU32(out, static_cast<std::uint32_t>(payload.size()));
                out.write(payload.data(), static_cast<std::streamsize>(payload.size()));
                out.flush();
                if (!out) return Fail(error, "Could not durably flush command history record.");
                return true;
            }
            catch (const std::exception& ex) { return Fail(error, ex.what()); }
            catch (...) { return Fail(error, "Unknown command history storage failure."); }
        }

        [[nodiscard]] std::vector<CommandHistoryRecord> ReadAll(std::string* error = nullptr) const
        {
            std::lock_guard lock(s_mutex);
            return ReadUnlocked(error);
        }

        [[nodiscard]] std::vector<CommandHistoryRecord> Search(std::string_view text,
            std::string* error = nullptr) const
        {
            auto records = ReadAll(error);
            if (text.empty()) return records;
            std::string needle(text);
            std::transform(needle.begin(), needle.end(), needle.begin(),
                [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
            records.erase(std::remove_if(records.begin(), records.end(), [&](const auto& r) {
                auto haystack = r.command + "\n" + r.targetId + "\n" + r.summary;
                std::transform(haystack.begin(), haystack.end(), haystack.begin(),
                    [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
                return haystack.find(needle) == std::string::npos;
            }), records.end());
            return records;
        }

        [[nodiscard]] bool Clear(std::string* error = nullptr)
        {
            std::lock_guard lock(s_mutex);
            try
            {
                const auto parent = m_filePath.parent_path();
                if (!parent.empty()) std::filesystem::create_directories(parent);
                std::ofstream out(m_filePath, std::ios::binary | std::ios::trunc);
                if (!out) return Fail(error, "Could not clear command history.");
                out.write(Magic, sizeof(Magic) - 1);
                out.flush();
                return static_cast<bool>(out) || Fail(error, "Could not flush cleared command history.");
            }
            catch (const std::exception& ex) { return Fail(error, ex.what()); }
        }

        [[nodiscard]] static std::filesystem::path DefaultPath()
        {
            if (const char* localAppData = std::getenv("LOCALAPPDATA");
                localAppData && *localAppData)
                return std::filesystem::path(localAppData) / "GPlatform" / "CommandHistory.gph";
            return std::filesystem::current_path() / "Saved" / "CommandHistory.gph";
        }

    private:
        static constexpr const char* Magic = "GPH1";
        static constexpr std::uint32_t MaxRecordBytes = 16u * 1024u * 1024u;
        static constexpr std::uint32_t MaxStringBytes = 4u * 1024u * 1024u;
        static constexpr std::uint32_t MaxItems = 100000u;
        inline static std::mutex s_mutex;

        static bool Fail(std::string* error, const std::string& message)
        {
            if (error) *error = message;
            return false;
        }
        static void PutU8(std::string& out, std::uint8_t v) { out.push_back(static_cast<char>(v)); }
        static void PutU32(std::string& out, std::uint32_t v)
        {
            for (unsigned i = 0; i < 4; ++i) out.push_back(static_cast<char>((v >> (i * 8)) & 0xff));
        }
        static void PutU64(std::string& out, std::uint64_t v)
        {
            for (unsigned i = 0; i < 8; ++i) out.push_back(static_cast<char>((v >> (i * 8)) & 0xff));
        }
        static void PutI64(std::string& out, std::int64_t v) { PutU64(out, static_cast<std::uint64_t>(v)); }
        static bool PutString(std::string& out, const std::string& value)
        {
            if (value.size() > MaxStringBytes || value.size() > (std::numeric_limits<std::uint32_t>::max)()) return false;
            PutU32(out, static_cast<std::uint32_t>(value.size()));
            out.append(value);
            return true;
        }
        static void WriteU32(std::ofstream& out, std::uint32_t v)
        {
            char bytes[4];
            for (unsigned i = 0; i < 4; ++i) bytes[i] = static_cast<char>((v >> (i * 8)) & 0xff);
            out.write(bytes, 4);
        }
        static bool GetU8(const std::string& data, std::size_t& p, std::uint8_t& v)
        {
            if (p >= data.size()) return false;
            v = static_cast<std::uint8_t>(data[p++]); return true;
        }
        static bool GetU32(const std::string& data, std::size_t& p, std::uint32_t& v)
        {
            if (data.size() - p < 4) return false;
            v = 0; for (unsigned i = 0; i < 4; ++i) v |= static_cast<std::uint32_t>(
                static_cast<unsigned char>(data[p++])) << (i * 8);
            return true;
        }
        static bool GetU64(const std::string& data, std::size_t& p, std::uint64_t& v)
        {
            if (data.size() - p < 8) return false;
            v = 0; for (unsigned i = 0; i < 8; ++i) v |= static_cast<std::uint64_t>(
                static_cast<unsigned char>(data[p++])) << (i * 8);
            return true;
        }
        static bool GetString(const std::string& data, std::size_t& p, std::string& value)
        {
            std::uint32_t size = 0;
            if (!GetU32(data, p, size) || size > MaxStringBytes || data.size() - p < size) return false;
            value.assign(data.data() + p, size); p += size; return true;
        }
        std::vector<CommandHistoryRecord> ReadUnlocked(std::string* error,
            std::uintmax_t* validBytes = nullptr) const
        {
            std::vector<CommandHistoryRecord> records;
            if (validBytes) *validBytes = 0;
            if (!std::filesystem::exists(m_filePath)) return records;
            std::ifstream in(m_filePath, std::ios::binary);
            if (!in) { Fail(error, "Could not open command history."); return records; }
            char magic[4]{};
            in.read(magic, 4);
            if (in.gcount() == 0) return records;
            if (in.gcount() != 4 || !std::equal(magic, magic + 4, Magic))
            { Fail(error, "Command history header is invalid."); return {}; }
            if (validBytes) *validBytes = 4;

            for (;;)
            {
                unsigned char lengthBytes[4]{};
                in.read(reinterpret_cast<char*>(lengthBytes), 4);
                if (in.gcount() == 0) break;
                if (in.gcount() != 4) break; // interrupted final append
                std::uint32_t length = 0;
                for (unsigned i = 0; i < 4; ++i) length |= static_cast<std::uint32_t>(lengthBytes[i]) << (i * 8);
                if (length > MaxRecordBytes) { Fail(error, "History frame exceeds the safety limit."); return {}; }
                std::string payload(length, '\0');
                in.read(payload.data(), static_cast<std::streamsize>(length));
                if (in.gcount() != static_cast<std::streamsize>(length)) break;
                std::size_t p = 0;
                CommandHistoryRecord r;
                std::uint8_t outcome = 0;
                std::uint64_t timestamp = 0;
                std::uint32_t count = 0;
                if (!GetU64(payload, p, r.id) || !GetU64(payload, p, timestamp) ||
                    !GetU8(payload, p, outcome) || outcome < 1 || outcome > 3 ||
                    !GetU64(payload, p, r.parsedCommands) || !GetU64(payload, p, r.appliedCommands) ||
                    !GetU64(payload, p, r.rejectedCommands) || !GetString(payload, p, r.command) ||
                    !GetString(payload, p, r.targetId) || !GetString(payload, p, r.summary) ||
                    !GetU32(payload, p, count) || count > MaxItems)
                { Fail(error, "A command history record is malformed."); return {}; }
                r.timestampUnixMs = static_cast<std::int64_t>(timestamp);
                r.outcome = static_cast<CommandHistoryOutcome>(outcome);
                for (std::uint32_t i = 0; i < count; ++i)
                {
                    std::string diagnostic;
                    if (!GetString(payload, p, diagnostic))
                    { Fail(error, "A command history diagnostic is malformed."); return {}; }
                    r.diagnostics.push_back(std::move(diagnostic));
                }
                if (p != payload.size()) { Fail(error, "A command history record has trailing data."); return {}; }
                records.push_back(std::move(r));
                if (validBytes) *validBytes = static_cast<std::uintmax_t>(in.tellg());
            }
            return records;
        }

        std::filesystem::path m_filePath;
    };
}
