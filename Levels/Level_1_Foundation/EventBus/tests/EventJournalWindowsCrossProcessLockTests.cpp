#include <GPlatform/Events/EventJournal.hpp>

#include <cassert>
#include <chrono>
#include <filesystem>
#include <stdexcept>
#include <string>
#include <string_view>
#include <vector>

#define NOMINMAX
#include <windows.h>

using namespace GPlatform::Events;

namespace {
struct TemporaryDirectory {
    std::filesystem::path path;

    TemporaryDirectory() {
        const auto stamp = std::chrono::steady_clock::now().time_since_epoch().count();
        path = std::filesystem::temp_directory_path() /
            (L"gplatform-event-journal-windows-cross-process-lock-" + std::to_wstring(stamp));
        std::filesystem::create_directories(path);
    }

    ~TemporaryDirectory() {
        std::error_code ignored;
        std::filesystem::remove_all(path, ignored);
    }
};

std::vector<std::byte> Bytes(std::string_view value) {
    std::vector<std::byte> result;
    result.reserve(value.size());
    for (const unsigned char ch : value) {
        result.push_back(static_cast<std::byte>(ch));
    }
    return result;
}

int RunContender(const std::filesystem::path& journalPath) {
    try {
        EventJournal competing(journalPath);
        (void)competing;
        return 10; // A second process must not acquire the active journal lease.
    } catch (const std::runtime_error&) {
        return 0; // Expected: CreateFileW cannot obtain an exclusive share handle.
    } catch (...) {
        return 11; // Do not count unrelated failures as lock enforcement.
    }
}

bool RunChildProcess(const std::filesystem::path& journalPath, DWORD& exitCode) {
    std::wstring executable(32768, L'\\0');
    const DWORD length = ::GetModuleFileNameW(nullptr, executable.data(),
        static_cast<DWORD>(executable.size()));
    if (length == 0 || length >= executable.size()) {
        return false;
    }
    executable.resize(length);

    std::wstring command = L"\"" + executable + L"\" --lock-contender \"" +
        journalPath.wstring() + L"\"";
    std::vector<wchar_t> mutableCommand(command.begin(), command.end());
    mutableCommand.push_back(L'\\0');

    STARTUPINFOW startup{};
    startup.cb = sizeof(startup);
    PROCESS_INFORMATION process{};
    if (!::CreateProcessW(executable.c_str(), mutableCommand.data(), nullptr,
            nullptr, FALSE, 0, nullptr, nullptr, &startup, &process)) {
        return false;
    }

    const DWORD waitResult = ::WaitForSingleObject(process.hProcess, 30000);
    const bool queried = waitResult == WAIT_OBJECT_0 &&
        ::GetExitCodeProcess(process.hProcess, &exitCode) != FALSE;
    ::CloseHandle(process.hThread);
    ::CloseHandle(process.hProcess);
    return queried;
}
}

int wmain(int argc, wchar_t** argv) {
    if (argc == 3 && std::wstring_view(argv[1]) == L"--lock-contender") {
        return RunContender(std::filesystem::path(argv[2]));
    }

    TemporaryDirectory temporary;
    const auto journalPath = temporary.path / L"exclusive-owner.journal";

    {
        EventJournal owner(journalPath);
        std::uint64_t firstSequence = 0;
        assert(owner.Append("OwnerBeforeContender", Bytes("parent"), &firstSequence));
        assert(firstSequence == 1);

        DWORD childExitCode = STILL_ACTIVE;
        assert(RunChildProcess(journalPath, childExitCode));
        assert(childExitCode == 0);

        // A rejected competing process must not disturb the current owner or
        // consume a sequence number.
        std::uint64_t nextSequence = 0;
        assert(owner.Append("OwnerAfterContender", Bytes("still-owned"), &nextSequence));
        assert(nextSequence == 2);
        assert(owner.LastSequence() == 2);
    }

    // The operating system must release the exclusive sidecar handle when
    // the owner is destroyed, allowing a new process instance to recover.
    {
        EventJournal reopened(journalPath);
        assert(reopened.LastSequence() == 2);
        std::size_t replayed = 0;
        std::string error;
        assert(reopened.Replay([&](const JournalRecord& record) {
            ++replayed;
            assert(record.sequence == replayed);
            if (replayed == 1) {
                assert(record.type == "OwnerBeforeContender");
                assert(record.payload == Bytes("parent"));
            } else {
                assert(record.type == "OwnerAfterContender");
                assert(record.payload == Bytes("still-owned"));
            }
            return true;
        }, error));
        assert(error.empty());
        assert(replayed == 2);
    }

    return 0;
}
