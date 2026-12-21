#pragma once
#include <stdexcept>
#include <string>
#include <utility>
namespace Engine {
class MemoryError:public std::runtime_error { public: using std::runtime_error::runtime_error; };
class AllocationError final:public MemoryError { public: using MemoryError::MemoryError; };
class MemoryBudgetExceeded final:public MemoryError { public: using MemoryError::MemoryError; };
class InvalidResourceHandle final:public MemoryError { public: InvalidResourceHandle():MemoryError("stale, invalid, or wrong-type resource handle"){} };

enum class MemoryErrorCode {
    None,
    InvalidArgument,
    AlreadyExists,
    BudgetExceeded,
    OutOfMemory,
    Internal,
    ShuttingDown
};

// A Level-1-owned result contract. MemoryResources does not depend on the
// higher-level EngineRuntime Result/Error implementation.
class MemoryResult final {
    bool succeeded_{};
    MemoryErrorCode code_{MemoryErrorCode::None};
    std::string message_;
    std::string context_;

    MemoryResult(bool succeeded, MemoryErrorCode code,
                 std::string message, std::string context)
        : succeeded_(succeeded), code_(code),
          message_(std::move(message)), context_(std::move(context)) {}

public:
    static MemoryResult success() {
        return MemoryResult(true, MemoryErrorCode::None, {}, {});
    }

    static MemoryResult failure(MemoryErrorCode code, std::string message,
                                std::string context = {}) {
        return MemoryResult(false, code, std::move(message), std::move(context));
    }

    explicit operator bool() const noexcept { return succeeded_; }
    bool succeeded() const noexcept { return succeeded_; }
    MemoryErrorCode code() const noexcept { return code_; }
    const std::string& message() const noexcept { return message_; }
    const std::string& context() const noexcept { return context_; }
};
}
