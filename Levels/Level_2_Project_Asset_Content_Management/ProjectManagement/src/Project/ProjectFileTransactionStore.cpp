#include "GPlatform/Project/ProjectFileTransactionStore.hpp"
#include "GPlatform/Core/Guid.hpp"

#include <Windows.h>
#include <bcrypt.h>

#include <array>
#include <fstream>
#include <iomanip>
#include <mutex>
#include <unordered_set>
#include <string>
#include <system_error>
#include <utility>

namespace GPlatform::Project
{
    namespace
    {
        enum class JournalState { Prepared, Committed, Undone, Undoing };

        struct JournalEntry
        {
            std::filesystem::path relativePath;
            bool beforeExists = false;
            std::string beforeHash;
            bool afterExists = false;
            std::string afterHash;
        };

        struct Journal
        {
            std::string transactionId;
            std::string registryProjectId;
            std::uint64_t registryGeneration = 0;
            JournalState state = JournalState::Prepared;
            std::vector<JournalEntry> entries;
        };

        std::filesystem::path TransactionRoot(const std::filesystem::path& root)
        {
            return root / L".gplatform" / L"transactions";
        }

        std::filesystem::path CurrentPath(const std::filesystem::path& root)
        {
            return TransactionRoot(root) / L"current";
        }

        std::filesystem::path LastPath(const std::filesystem::path& root)
        {
            return TransactionRoot(root) / L"last";
        }

        std::filesystem::path PreparingPath(const std::filesystem::path& root)
        {
            return TransactionRoot(root) / L"preparing";
        }

        std::recursive_mutex& TransactionMutex()
        {
            static std::recursive_mutex mutex;
            return mutex;
        }

        std::string ToUtf8(const std::filesystem::path& value)
        {
            const auto encoded = value.generic_u8string();
            return std::string(reinterpret_cast<const char*>(encoded.data()), encoded.size());
        }

        std::filesystem::path FromUtf8(const std::string& value)
        {
            const std::u8string encoded(reinterpret_cast<const char8_t*>(value.data()), value.size());
            return std::filesystem::path(encoded);
        }

        bool SafeRelative(const std::filesystem::path& value)
        {
            if (value.empty() || value.is_absolute() || value.has_root_name() ||
                value.has_root_directory()) return false;
            const auto normalized = value.lexically_normal();
            if (normalized.empty() || normalized == L".") return false;
            for (const auto& part : normalized)
                if (part == L".." || part == L".") return false;
            return true;
        }

        bool FlushFile(const std::filesystem::path& path)
        {
            HANDLE file = CreateFileW(path.c_str(), GENERIC_WRITE,
                FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
                nullptr, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
            if (file == INVALID_HANDLE_VALUE) return false;
            const bool ok = FlushFileBuffers(file) != FALSE;
            CloseHandle(file);
            return ok;
        }

        std::string Sha256(const std::filesystem::path& path)
        {
            BCRYPT_ALG_HANDLE algorithm = nullptr;
            BCRYPT_HASH_HANDLE hash = nullptr;
            DWORD objectLength = 0, returned = 0;
            std::vector<UCHAR> object;
            std::array<UCHAR, 32> digest{};
            if (BCryptOpenAlgorithmProvider(&algorithm, BCRYPT_SHA256_ALGORITHM, nullptr, 0) < 0)
                return {};
            const auto close = [&]()
            {
                if (hash) BCryptDestroyHash(hash);
                if (algorithm) BCryptCloseAlgorithmProvider(algorithm, 0);
            };
            if (BCryptGetProperty(algorithm, BCRYPT_OBJECT_LENGTH,
                reinterpret_cast<PUCHAR>(&objectLength), sizeof(objectLength), &returned, 0) < 0 ||
                objectLength == 0)
            {
                close();
                return {};
            }
            object.resize(objectLength);
            if (BCryptCreateHash(algorithm, &hash, object.data(), objectLength, nullptr, 0, 0) < 0)
            {
                close();
                return {};
            }
            std::ifstream input(path, std::ios::binary);
            if (!input)
            {
                close();
                return {};
            }
            std::array<char, 1024 * 1024> buffer{};
            while (input)
            {
                input.read(buffer.data(), static_cast<std::streamsize>(buffer.size()));
                const auto count = input.gcount();
                if (count > 0 && BCryptHashData(hash,
                    reinterpret_cast<PUCHAR>(buffer.data()), static_cast<ULONG>(count), 0) < 0)
                {
                    close();
                    return {};
                }
            }
            if (!input.eof() || BCryptFinishHash(hash, digest.data(),
                static_cast<ULONG>(digest.size()), 0) < 0)
            {
                close();
                return {};
            }
            close();
            static constexpr char digits[] = "0123456789abcdef";
            std::string result(64, '0');
            for (std::size_t i = 0; i < digest.size(); ++i)
            {
                result[i * 2] = digits[digest[i] >> 4];
                result[i * 2 + 1] = digits[digest[i] & 0x0f];
            }
            return result;
        }

        bool AtomicWriteJournal(const std::filesystem::path& directory, const Journal& journal)
        {
            const auto path = directory / L"journal.txt";
            const auto temporary = directory / L"journal.tmp";
            {
                std::ofstream output(temporary, std::ios::binary | std::ios::trunc);
                if (!output) return false;
                output << "GPLATFORM_PROJECT_TXN 1\n";
                output << "id " << std::quoted(journal.transactionId) << '\n';
                output << "registry " << std::quoted(journal.registryProjectId) << '\n';
                output << "generation " << journal.registryGeneration << '\n';
                output << "state " << static_cast<unsigned>(journal.state) << '\n';
                output << "count " << journal.entries.size() << '\n';
                for (const auto& entry : journal.entries)
                {
                    output << "file " << std::quoted(ToUtf8(entry.relativePath)) << ' '
                        << (entry.beforeExists ? 1 : 0) << ' '
                        << std::quoted(entry.beforeHash) << ' '
                        << (entry.afterExists ? 1 : 0) << ' '
                        << std::quoted(entry.afterHash) << '\n';
                }
                output.flush();
                if (!output) return false;
            }
            if (!FlushFile(temporary)) return false;
            return MoveFileExW(temporary.c_str(), path.c_str(),
                MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH) != FALSE;
        }

        bool ReadJournal(const std::filesystem::path& directory, Journal& journal)
        {
            std::ifstream input(directory / L"journal.txt", std::ios::binary);
            std::string signature, key;
            unsigned version = 0, state = 0;
            std::size_t count = 0;
            Journal candidate;
            if (!(input >> signature >> version) || signature != "GPLATFORM_PROJECT_TXN" || version != 1 ||
                !(input >> key >> std::quoted(candidate.transactionId)) || key != "id" ||
                candidate.transactionId.size() != 36 ||
                !(input >> key >> std::quoted(candidate.registryProjectId)) || key != "registry" ||
                !(input >> key >> candidate.registryGeneration) || key != "generation" ||
                !(input >> key >> state) || key != "state" || state > 3 ||
                !(input >> key >> count) || key != "count" || count == 0 || count > 4096)
                return false;
            candidate.state = static_cast<JournalState>(state);
            candidate.entries.reserve(count);
            for (std::size_t i = 0; i < count; ++i)
            {
                std::string encodedPath, beforeHash, afterHash;
                unsigned beforeExists = 0, afterExists = 0;
                if (!(input >> key >> std::quoted(encodedPath) >> beforeExists >>
                    std::quoted(beforeHash) >> afterExists >> std::quoted(afterHash)) ||
                    key != "file" || beforeExists > 1 || afterExists > 1)
                    return false;
                auto relative = FromUtf8(encodedPath);
                if (!SafeRelative(relative)) return false;
                if ((beforeExists && beforeHash.size() != 64) ||
                    (afterExists && afterHash.size() != 64)) return false;
                candidate.entries.push_back({relative.lexically_normal(),
                    beforeExists != 0, std::move(beforeHash),
                    afterExists != 0, std::move(afterHash)});
            }
            std::string trailing;
            if (input >> trailing) return false;
            journal = std::move(candidate);
            return true;
        }

        bool ResolveTarget(const std::filesystem::path& root,
            const std::filesystem::path& relative, std::filesystem::path& target)
        {
            if (!SafeRelative(relative)) return false;
            std::error_code error;
            const auto canonicalRoot = std::filesystem::canonical(root, error);
            if (error) return false;
            const auto parent = (canonicalRoot / relative).parent_path();
            std::filesystem::create_directories(parent, error);
            if (error) return false;
            const auto canonicalParent = std::filesystem::canonical(parent, error);
            if (error) return false;
            const auto relativeParent = canonicalParent.lexically_relative(canonicalRoot);
            if (relativeParent.empty() || relativeParent.is_absolute() ||
                *relativeParent.begin() == L"..") return false;
            target = canonicalParent / relative.filename();
            const auto targetStatus = std::filesystem::symlink_status(target, error);
            if (error && error != std::errc::no_such_file_or_directory) return false;
            if (!error && std::filesystem::is_symlink(targetStatus)) return false;
            error.clear();
            return true;
        }

        bool CopyAndFlush(const std::filesystem::path& source,
            const std::filesystem::path& destination)
        {
            std::error_code error;
            std::filesystem::create_directories(destination.parent_path(), error);
            if (error || !CopyFileW(source.c_str(), destination.c_str(), FALSE)) return false;
            return FlushFile(destination);
        }

        bool CaptureBefore(const std::filesystem::path& root,
            const std::filesystem::path& directory, Journal& journal)
        {
            for (std::size_t i = 0; i < journal.entries.size(); ++i)
            {
                auto& entry = journal.entries[i];
                std::filesystem::path target;
                if (!ResolveTarget(root, entry.relativePath, target)) return false;
                std::error_code error;
                entry.beforeExists = std::filesystem::is_regular_file(target, error);
                if (error) return false;
                if (!entry.beforeExists) continue;
                entry.beforeHash = Sha256(target);
                const auto backup = directory / L"before" / (std::to_wstring(i) + L".bin");
                if (entry.beforeHash.size() != 64 || !CopyAndFlush(target, backup) ||
                    Sha256(backup) != entry.beforeHash) return false;
            }
            return true;
        }

        bool CaptureAfter(const std::filesystem::path& root,
            const std::filesystem::path& directory, Journal& journal)
        {
            for (std::size_t i = 0; i < journal.entries.size(); ++i)
            {
                auto& entry = journal.entries[i];
                std::filesystem::path target;
                if (!ResolveTarget(root, entry.relativePath, target)) return false;
                std::error_code error;
                entry.afterExists = std::filesystem::is_regular_file(target, error);
                if (error) return false;
                if (!entry.afterExists) continue;
                entry.afterHash = Sha256(target);
                const auto backup = directory / L"after" / (std::to_wstring(i) + L".bin");
                if (entry.afterHash.size() != 64 || !CopyAndFlush(target, backup) ||
                    Sha256(backup) != entry.afterHash) return false;
            }
            return true;
        }

        bool RestoreBefore(const std::filesystem::path& root,
            const std::filesystem::path& directory, const Journal& journal)
        {
            for (std::size_t i = 0; i < journal.entries.size(); ++i)
            {
                const auto& entry = journal.entries[i];
                std::filesystem::path target;
                if (!ResolveTarget(root, entry.relativePath, target)) return false;
                if (!entry.beforeExists)
                {
                    std::error_code error;
                    std::filesystem::remove(target, error);
                    if (error) return false;
                    const bool stillExists = std::filesystem::exists(target, error);
                    if (error || stillExists) return false;
                    continue;
                }
                const auto backup = directory / L"before" / (std::to_wstring(i) + L".bin");
                if (Sha256(backup) != entry.beforeHash) return false;
                auto staged = target;
                staged += L".gptxn.restore";
                std::error_code staleStageError;
                std::filesystem::remove(staged, staleStageError);
                if (staleStageError || !CopyAndFlush(backup, staged) ||
                    !MoveFileExW(staged.c_str(), target.c_str(),
                        MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH))
                {
                    DeleteFileW(staged.c_str());
                    return false;
                }
                if (Sha256(target) != entry.beforeHash) return false;
            }
            return true;
        }

        bool MatchesAfter(const std::filesystem::path& root, const Journal& journal)
        {
            for (const auto& entry : journal.entries)
            {
                std::filesystem::path target;
                if (!ResolveTarget(root, entry.relativePath, target)) return false;
                std::error_code error;
                const bool exists = std::filesystem::is_regular_file(target, error);
                if (error || exists != entry.afterExists) return false;
                if (exists && Sha256(target) != entry.afterHash) return false;
            }
            return true;
        }

        std::filesystem::path RetiredPath(const std::filesystem::path& root)
        {
            return TransactionRoot(root) / L"retired";
        }

        bool PromoteCommitted(const std::filesystem::path& root)
        {
            const auto current = CurrentPath(root);
            const auto last = LastPath(root);
            const auto retired = RetiredPath(root);
            std::error_code error;

            // Never recursively delete the only published undo journal. Retire it
            // with one same-volume rename first, then publish the new committed
            // journal. A crash during retired cleanup cannot damage either current
            // or last, and startup can safely finish promotion.
            std::filesystem::remove_all(retired, error);
            if (error) return false;

            error.clear();
            if (std::filesystem::exists(last, error))
            {
                if (error || !MoveFileExW(last.c_str(), retired.c_str(),
                    MOVEFILE_WRITE_THROUGH)) return false;
            }
            else if (error) return false;

            if (!MoveFileExW(current.c_str(), last.c_str(), MOVEFILE_WRITE_THROUGH))
                return false;

            // Cleanup is deliberately best-effort after the new undo record is
            // published. A leftover retired directory is never authoritative.
            error.clear();
            std::filesystem::remove_all(retired, error);
            return true;
        }
    }

    bool ProjectFileTransactionStore::Begin(const std::filesystem::path& projectRoot,
        const std::vector<std::filesystem::path>& relativeFiles,
        const std::string& registryProjectId, std::uint64_t registryGeneration) noexcept
    {
        try
        {
            const std::lock_guard<std::recursive_mutex> lock(TransactionMutex());
            if (projectRoot.empty() || relativeFiles.empty() || relativeFiles.size() > 4096 ||
                !Recover(projectRoot)) return false;
            Journal journal;
            journal.transactionId = Core::NewGuid();
            journal.registryProjectId = registryProjectId;
            journal.registryGeneration = registryGeneration;
            if (journal.transactionId.size() != 36 ||
                (!registryProjectId.empty() && registryProjectId.size() != 36)) return false;
            for (const auto& path : relativeFiles)
            {
                if (!SafeRelative(path)) return false;
                const auto normalized = path.lexically_normal();
                for (const auto& existing : journal.entries)
                    if (existing.relativePath == normalized) return false;
                journal.entries.push_back({normalized});
            }

            const auto directory = CurrentPath(projectRoot);
            const auto staging = PreparingPath(projectRoot);
            std::error_code error;
            if (std::filesystem::exists(directory, error) || error) return false;
            error.clear();
            std::filesystem::remove_all(staging, error);
            if (error) return false;
            std::filesystem::create_directories(staging, error);
            if (error) return false;
            if (!CaptureBefore(projectRoot, staging, journal) ||
                !AtomicWriteJournal(staging, journal) ||
                !MoveFileExW(staging.c_str(), directory.c_str(), MOVEFILE_WRITE_THROUGH))
            {
                std::filesystem::remove_all(staging, error);
                return false;
            }
            return true;
        }
        catch (...) { return false; }
    }

    bool ProjectFileTransactionStore::Commit(const std::filesystem::path& projectRoot) noexcept
    {
        try
        {
            const std::lock_guard<std::recursive_mutex> lock(TransactionMutex());
            const auto directory = CurrentPath(projectRoot);
            Journal journal;
            if (!ReadJournal(directory, journal) || journal.state != JournalState::Prepared ||
                !CaptureAfter(projectRoot, directory, journal)) return false;
            journal.state = JournalState::Committed;
            if (!AtomicWriteJournal(directory, journal)) return false;
            // Once COMMITTED is durably written, the transaction is successful.
            // Promotion only moves the durable undo record and can be retried at startup.
            (void)PromoteCommitted(projectRoot);
            return true;
        }
        catch (...) { return false; }
    }

    bool ProjectFileTransactionStore::Recover(const std::filesystem::path& projectRoot) noexcept
    {
        try
        {
            const std::lock_guard<std::recursive_mutex> lock(TransactionMutex());
            if (projectRoot.empty()) return false;
            const auto last = LastPath(projectRoot);
            std::error_code error;
            if (std::filesystem::exists(last, error))
            {
                if (error) return false;
                Journal lastJournal;
                if (!ReadJournal(last, lastJournal))
                {
                    // A previous version could be interrupted while recursively
                    // deleting last during promotion. It is recoverable only when
                    // a complete COMMITTED current journal is available to replace it.
                    Journal currentJournal;
                    const auto current = CurrentPath(projectRoot);
                    if (!std::filesystem::exists(current, error) || error ||
                        !ReadJournal(current, currentJournal) ||
                        currentJournal.state != JournalState::Committed)
                        return false;
                }
                else if (lastJournal.state == JournalState::Undoing)
                {
                    if (!RestoreBefore(projectRoot, last, lastJournal)) return false;
                    lastJournal.state = JournalState::Undone;
                    if (!AtomicWriteJournal(last, lastJournal)) return false;
                }
            }

            // An interrupted PREPARED staging phase never touched project files.
            // It is safe to discard its incomplete, unpublished directory.
            error.clear();
            std::filesystem::remove_all(PreparingPath(projectRoot), error);
            if (error) return false;

            const auto directory = CurrentPath(projectRoot);
            error.clear();
            if (!std::filesystem::exists(directory, error)) return !error;
            if (error) return false;
            Journal journal;
            if (!ReadJournal(directory, journal)) return false;
            if (journal.state == JournalState::Prepared)
            {
                if (!RestoreBefore(projectRoot, directory, journal)) return false;
                std::filesystem::remove_all(directory, error);
                return !error;
            }
            if (journal.state == JournalState::Committed)
                return PromoteCommitted(projectRoot);
            if (journal.state == JournalState::Undoing)
            {
                if (!RestoreBefore(projectRoot, directory, journal)) return false;
                journal.state = JournalState::Undone;
                return AtomicWriteJournal(directory, journal);
            }
            std::filesystem::remove_all(directory, error);
            return !error;
        }
        catch (...) { return false; }
    }

    bool ProjectFileTransactionStore::UndoLast(
        const std::filesystem::path& projectRoot) noexcept
    {
        return UndoLast(projectRoot, {});
    }

    bool ProjectFileTransactionStore::UndoLast(
        const std::filesystem::path& projectRoot,
        const std::vector<std::filesystem::path>& expectedRelativeFiles) noexcept
    {
        try
        {
            const std::lock_guard<std::recursive_mutex> lock(TransactionMutex());
            const auto directory = LastPath(projectRoot);
            Journal journal;
            if (!ReadJournal(directory, journal) || journal.state != JournalState::Committed)
                return false;
            if (!expectedRelativeFiles.empty())
            {
                if (expectedRelativeFiles.size() != journal.entries.size()) return false;
                std::unordered_set<std::wstring> expected;
                for (const auto& path : expectedRelativeFiles)
                {
                    if (!IsSafeRelative(path) ||
                        !expected.insert(path.lexically_normal().generic_wstring()).second)
                        return false;
                }
                for (const auto& entry : journal.entries)
                    if (expected.erase(entry.relativePath.lexically_normal().generic_wstring()) != 1)
                        return false;
                if (!expected.empty()) return false;
            }
            if (!MatchesAfter(projectRoot, journal)) return false;
            journal.state = JournalState::Undoing;
            if (!AtomicWriteJournal(directory, journal)) return false;
            if (!RestoreBefore(projectRoot, directory, journal)) return false;
            journal.state = JournalState::Undone;
            return AtomicWriteJournal(directory, journal);
        }
        catch (...) { return false; }
    }

    bool ProjectFileTransactionStore::HasPending(const std::filesystem::path& projectRoot) noexcept
    {
        try
        {
            const std::lock_guard<std::recursive_mutex> lock(TransactionMutex());
            std::error_code error;
            return !projectRoot.empty() &&
                std::filesystem::is_regular_file(CurrentPath(projectRoot) / L"journal.txt", error) &&
                !error;
        }
        catch (...) { return false; }
    }
}
