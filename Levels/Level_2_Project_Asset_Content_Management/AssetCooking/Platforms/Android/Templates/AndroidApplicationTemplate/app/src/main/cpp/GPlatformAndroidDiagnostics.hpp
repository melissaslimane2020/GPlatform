#pragma once

#include <cstdint>
#include <string_view>

namespace GPlatform::Android::Diagnostics {

enum class Severity : std::uint8_t { Verbose, Debug, Info, Warning, Error, Fatal };
enum class Subsystem : std::uint8_t { AndroidHost, Runtime, Renderer, Assets, Audio, Exporter };

// Control-plane diagnostics only. Do not call from render hot paths, audio
// callbacks, signal handlers, or other latency-sensitive real-time code.
void SetCorrelationId(std::string_view id) noexcept;
void Write(Severity severity, Subsystem subsystem, std::string_view event,
           std::string_view detail = {}) noexcept;

} // namespace GPlatform::Android::Diagnostics
