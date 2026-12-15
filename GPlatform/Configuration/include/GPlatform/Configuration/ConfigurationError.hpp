#pragma once
#include <string>
namespace GPlatform::Configuration {
enum class ConfigurationErrorCode { None, InvalidPath, NotFound, TypeMismatch, ValidationFailed, Conflict, Io, Parse, Unsupported, Security, Corrupt, InvalidArgument };
struct ConfigurationError { ConfigurationErrorCode code{ConfigurationErrorCode::None}; std::string message; std::string path; explicit operator bool() const noexcept { return code != ConfigurationErrorCode::None; } };
}

