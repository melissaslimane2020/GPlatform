#include <atomic>
#include <chrono>
#include <filesystem>
#include <fstream>
#include <functional>
#include <string>
#include <thread>

#if defined(_WIN32)
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#else
#include <cerrno>
#include <fcntl.h>
#include <sys/file.h>
#include <unistd.h>
#endif

namespace GPlatform::Configuration::Storage {
namespace {
std::atomic<unsigned long long> sequence{0};

class FileLock {
#if defined(_WIN32)
    HANDLE handle_{INVALID_HANDLE_VALUE};
    OVERLAPPED overlapped_{};
#else
    int fd_{-1};
#endif
public:
    explicit FileLock(const std::filesystem::path& path) {
#if defined(_WIN32)
        handle_ = ::CreateFileW(path.c_str(), GENERIC_READ | GENERIC_WRITE,
                                FILE_SHARE_READ | FILE_SHARE_WRITE, nullptr, OPEN_ALWAYS,
                                FILE_ATTRIBUTE_NORMAL, nullptr);
        if (handle_ != INVALID_HANDLE_VALUE &&
            !::LockFileEx(handle_, LOCKFILE_EXCLUSIVE_LOCK, 0, MAXDWORD, MAXDWORD, &overlapped_)) {
            ::CloseHandle(handle_);
            handle_ = INVALID_HANDLE_VALUE;
        }
#else
        fd_ = ::open(path.c_str(), O_CREAT | O_RDWR, 0600);
        if (fd_ >= 0 && ::flock(fd_, LOCK_EX) != 0) {
            ::close(fd_);
            fd_ = -1;
        }
#endif
    }
    ~FileLock() {
#if defined(_WIN32)
        if (handle_ != INVALID_HANDLE_VALUE) {
            ::UnlockFileEx(handle_, 0, MAXDWORD, MAXDWORD, &overlapped_);
            ::CloseHandle(handle_);
        }
#else
        if (fd_ >= 0) {
            ::flock(fd_, LOCK_UN);
            ::close(fd_);
        }
#endif
    }
    bool Acquired() const noexcept {
#if defined(_WIN32)
        return handle_ != INVALID_HANDLE_VALUE;
#else
        return fd_ >= 0;
#endif
    }
};

bool FlushFile(const std::filesystem::path& path) {
#if defined(_WIN32)
    HANDLE handle = ::CreateFileW(path.c_str(), GENERIC_READ | GENERIC_WRITE, FILE_SHARE_READ,
                                  nullptr, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (handle == INVALID_HANDLE_VALUE) return false;
    const bool ok = ::FlushFileBuffers(handle) != 0;
    ::CloseHandle(handle);
    return ok;
#else
    const int fd = ::open(path.c_str(), O_RDONLY);
    if (fd < 0) return false;
    const int result = ::fsync(fd);
    ::close(fd);
    return result == 0;
#endif
}

bool FlushParent(const std::filesystem::path& path) {
#if defined(_WIN32)
    (void)path;
    return true; // MoveFileExW with MOVEFILE_WRITE_THROUGH flushes the rename operation.
#else
    auto parent = path.parent_path();
    if (parent.empty()) parent = ".";
    const int fd = ::open(parent.c_str(), O_RDONLY | O_DIRECTORY);
    if (fd < 0) return false;
    const int result = ::fsync(fd);
    ::close(fd);
    return result == 0;
#endif
}
}

bool WriteAtomically(const std::filesystem::path& target, const std::string& bytes, std::string* error) {
    const auto lockPath = target.string() + ".lock";
    FileLock lock(lockPath);
    if (!lock.Acquired()) {
        if (error) *error = "cannot acquire cross-process file lock";
        return false;
    }

#if defined(_WIN32)
    const auto process = static_cast<unsigned long long>(::GetCurrentProcessId());
#else
    const auto process = static_cast<unsigned long long>(::getpid());
#endif
    const auto tick = std::chrono::steady_clock::now().time_since_epoch().count();
    const auto thread = std::hash<std::thread::id>{}(std::this_thread::get_id());
    const auto id = sequence.fetch_add(1, std::memory_order_relaxed);
    auto temporary = target;
    temporary += ".tmp." + std::to_string(process) + "." + std::to_string(tick) + "." +
                 std::to_string(thread) + "." + std::to_string(id);

    {
        std::ofstream out(temporary, std::ios::binary | std::ios::out);
        if (!out) {
            if (error) *error = "cannot open unique temporary file";
            return false;
        }
        out.write(bytes.data(), static_cast<std::streamsize>(bytes.size()));
        out.flush();
        if (!out) {
            out.close();
            std::error_code ignored;
            std::filesystem::remove(temporary, ignored);
            if (error) *error = "write failed";
            return false;
        }
    }
    if (!FlushFile(temporary)) {
        std::error_code ignored;
        std::filesystem::remove(temporary, ignored);
        if (error) *error = "durable file flush failed";
        return false;
    }

#if defined(_WIN32)
    if (!::MoveFileExW(temporary.c_str(), target.c_str(),
                       MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH)) {
        const auto code = ::GetLastError();
        std::error_code ignored;
        std::filesystem::remove(temporary, ignored);
        if (error) *error = "atomic replacement failed; Win32 error " + std::to_string(code);
        return false;
    }
#else
    std::error_code ec;
    std::filesystem::rename(temporary, target, ec);
    if (ec) {
        std::error_code ignored;
        std::filesystem::remove(temporary, ignored);
        if (error) *error = ec.message();
        return false;
    }
#endif
    if (!FlushParent(target)) {
        if (error) *error = "parent directory durability flush failed";
        return false;
    }
    return true;
}
}
