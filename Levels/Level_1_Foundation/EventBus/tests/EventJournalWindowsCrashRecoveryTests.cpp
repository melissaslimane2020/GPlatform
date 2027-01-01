#include <GPlatform/Events/EventJournal.hpp>

#include <cassert>
#include <chrono>
#include <filesystem>
#include <fstream>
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
            (L"gplatform-event-journal-windows-crash-" + std::to_wstring(stamp));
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

int RunCrashChild(const std::filesystem::path& journalPath) {
    try {
        EventJournal owner(journalPath);
        if (!owner.Append("BeforeAbruptExit", Bytes("committed"))) {
            return 20;
        }
        std::ofstream tail(journalPath, std::ios::binary | std::ios::app);
        if (!tail.good()) {
            return 21;
        }
        tail.write("TOR", 3);
        tail.flush();
        if (!tail.good()) {
            return 22;
        }
        tail.close();

        // ExitProcess bypasses C++ destructors while the OS releases the
        // journal's process lock, matching abrupt process termination.
        ::ExitProcess(0);
    } catch (...) {
        return 23;
    }
    return 24;
}

bool RunChildProcess(const std::filesystem::path& journalPath) {
    std::wstring executable(32768, L'\\0');
    const DWORD length = ::GetModuleFileNameW(nullptr, executable.data(),
        static_cast<DWORD>(executable.size()));
    if (length == 0 || length >= executable.size()) {
        return false;
    }
    executable.resize(length);

    std::wstring command = L"\"" + executable + L"\" --crash-child \"" +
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
    DWORD exitCode = STILL_ACTIVE;
    const bool queried = waitResult == WAIT_OBJECT_0 &&
        ::GetExitCodeProcess(process.hProcess, &exitCode) != FALSE;
    ::CloseHandle(process.hThread);
    ::CloseHandle(process.hProcess);
    return queried && exitCode == 0;
}
}

int wmain(int argc, wchar_t** argv) {
    if (argc == 3 && std::wstring_view(argv[1]) == L"--crash-child") {
        return RunCrashChild(std::filesystem::path(argv[2]));
    }

    TemporaryDirectory temporary;
    const auto journalPath = temporary.path / L"abrupt-exit.journal";
    assert(RunChildProcess(journalPath));

    // The parent can acquire the exclusive sidecar lock after the child exits,
    // recover the incomplete suffix, and preserve the committed prefix.
    {
        EventJournal recovered(journalPath);
        const auto report = recovered.LastRecoveryReport();
        assert(report.repaired);
        assert(report.originalBytes > report.recoveredBytes);
        assert(report.originalBytes - report.recoveredBytes == 3);
        assert(report.lastValidSequence == 1);
        assert(!report.backupPath.empty());
        assert(std::filesystem::exists(report.backupPath));
        assert(std::filesystem::file_size(report.backupPath) == report.originalBytes);
        assert(std::filesystem::file_size(journalPath) == report.recoveredBytes);
        assert(recovered.LastSequence() == 1);

        std::string error;
        std::size_t visited = 0;
        assert(recovered.Replay([&](const JournalRecord& record) {
            ++visited;
            assert(record.sequence == 1);
            assert(record.type == "BeforeAbruptExit");
            assert(record.payload == Bytes("committed"));
            return true;
        }, error));
        assert(error.empty());
        assert(visited == 1);

        std::uint64_t nextSequence = 0;
        assert(recovered.Append("AfterWindowsRecovery", Bytes("next"), &nextSequence));
        assert(nextSequence == 2);
    }

    {
        EventJournal reopened(journalPath);
        assert(!reopened.LastRecoveryReport().repaired);
        assert(reopened.LastSequence() == 2);
    }
    return 0;
}
