#include <GPlatform/Events/EventJournal.hpp>

#include <cassert>
#include <chrono>
#include <filesystem>
#include <fstream>
#include <string>
#include <string_view>
#include <thread>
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
            (L"gplatform-event-journal-clean-termination-" + std::to_wstring(stamp));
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

int RunBlockedChild(const std::filesystem::path& journalPath,
                    const std::filesystem::path& readyPath) {
    try {
        EventJournal owner(journalPath);
        if (!owner.Append("CommittedBeforeCleanTermination", Bytes("intact-record"))) {
            return 40;
        }

        std::ofstream ready(readyPath, std::ios::binary | std::ios::trunc);
        ready << "ready";
        ready.flush();
        if (!ready.good()) {
            return 41;
        }
        ready.close();

        // Keep the process-scoped journal lease alive until the parent kills us.
        for (;;) {
            ::Sleep(1000);
        }
    } catch (...) {
        return 42;
    }
}

bool LaunchBlockedChild(const std::filesystem::path& journalPath,
                        const std::filesystem::path& readyPath,
                        PROCESS_INFORMATION& process) {
    std::wstring executable(32768, L'\0');
    const DWORD length = ::GetModuleFileNameW(nullptr, executable.data(),
        static_cast<DWORD>(executable.size()));
    if (length == 0 || length >= executable.size()) {
        return false;
    }
    executable.resize(length);

    std::wstring command = L"\"" + executable + L"\" --clean-termination-child \"" +
        journalPath.wstring() + L"\" \"" + readyPath.wstring() + L"\"";
    std::vector<wchar_t> mutableCommand(command.begin(), command.end());
    mutableCommand.push_back(L'\0');

    STARTUPINFOW startup{};
    startup.cb = sizeof(startup);
    return ::CreateProcessW(executable.c_str(), mutableCommand.data(), nullptr,
        nullptr, FALSE, 0, nullptr, nullptr, &startup, &process) != FALSE;
}
}

int wmain(int argc, wchar_t** argv) {
    if (argc == 4 && std::wstring_view(argv[1]) == L"--clean-termination-child") {
        return RunBlockedChild(std::filesystem::path(argv[2]),
            std::filesystem::path(argv[3]));
    }

    TemporaryDirectory temporary;
    const auto journalPath = temporary.path / L"clean-termination.journal";
    const auto readyPath = temporary.path / L"child-ready.marker";

    PROCESS_INFORMATION process{};
    assert(LaunchBlockedChild(journalPath, readyPath, process));

    bool childReady = false;
    const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(30);
    while (std::chrono::steady_clock::now() < deadline) {
        std::error_code ec;
        if (std::filesystem::exists(readyPath, ec) && !ec) {
            childReady = true;
            break;
        }
        DWORD exitCode = STILL_ACTIVE;
        if (::GetExitCodeProcess(process.hProcess, &exitCode) == FALSE ||
            exitCode != STILL_ACTIVE) {
            break;
        }
        std::this_thread::sleep_for(std::chrono::milliseconds(20));
    }

    if (!childReady) {
        ::TerminateProcess(process.hProcess, 0xC000013A);
        ::WaitForSingleObject(process.hProcess, 30000);
        ::CloseHandle(process.hThread);
        ::CloseHandle(process.hProcess);
        assert(childReady);
        return 1;
    }

    assert(::TerminateProcess(process.hProcess, 0xC000013A) != FALSE);
    const DWORD waitResult = ::WaitForSingleObject(process.hProcess, 30000);
    DWORD exitCode = STILL_ACTIVE;
    const bool queried = waitResult == WAIT_OBJECT_0 &&
        ::GetExitCodeProcess(process.hProcess, &exitCode) != FALSE;
    ::CloseHandle(process.hThread);
    ::CloseHandle(process.hProcess);
    assert(queried);
    assert(exitCode == 0xC000013A);

    const auto intactSize = std::filesystem::file_size(journalPath);
    {
        EventJournal recovered(journalPath);
        const auto report = recovered.LastRecoveryReport();
        assert(!report.repaired);
        assert(report.originalBytes == intactSize);
        assert(report.recoveredBytes == intactSize);
        assert(report.backupPath.empty());
        assert(recovered.LastSequence() == 1);
        assert(std::filesystem::file_size(journalPath) == intactSize);

        std::string error;
        std::size_t visited = 0;
        assert(recovered.Replay([&](const JournalRecord& record) {
            ++visited;
            assert(record.sequence == 1);
            assert(record.type == "CommittedBeforeCleanTermination");
            assert(record.payload == Bytes("intact-record"));
            return true;
        }, error));
        assert(error.empty());
        assert(visited == 1);

        std::uint64_t nextSequence = 0;
        assert(recovered.Append("AfterCleanTermination", Bytes("continues"), &nextSequence));
        assert(nextSequence == 2);
    }

    {
        EventJournal reopened(journalPath);
        assert(!reopened.LastRecoveryReport().repaired);
        assert(reopened.LastSequence() == 2);
    }
    return 0;
}
