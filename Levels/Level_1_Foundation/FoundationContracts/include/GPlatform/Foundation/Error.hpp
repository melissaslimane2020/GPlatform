#pragma once

#include <cstdint>
#include <string>
#include <string_view>

namespace GPlatform::Foundation {

enum class ErrorCode : std::uint16_t {
    None = 0,
    InvalidArgument,
    InvalidState,
    NotFound,
    AlreadyExists,
    PermissionDenied,
    Unsupported,
    Timeout,
    Cancelled,
    ResourceExhausted,
    Io,
    Serialization,
    VersionMismatch,
    Conflict,
    Unavailable,
    Internal
};

// Domain is a stable, human-readable owner identifier (for example "EventBus").
// Codes are intentionally broad; subsystem-specific codes remain subsystem-owned.
struct Error final {
    ErrorCode code{ErrorCode::None};
    std::string domain;
    std::string message;
    bool retryable{false};

    [[nodiscard]] bool ok() const noexcept { return code == ErrorCode::None; }
    [[nodiscard]] explicit operator bool() const noexcept { return !ok(); }

    [[nodiscard]] static Error make(ErrorCode code,
                                    std::string_view domain,
                                    std::string_view message,
                                    bool retryable = false) {
        return Error{code, std::string(domain), std::string(message), retryable};
    }
};

} // namespace GPlatform::Foundation
