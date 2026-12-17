#pragma once

#include "GPlatform/Diagnostics/Core/DiagnosticsApi.hpp"

namespace GPlatform::Diagnostics {
class ChromeTraceExporter final : public TraceExporter {
public:
    [[nodiscard]] bool Export(const std::vector<Span>& spans,
        std::string& output, std::string& error) const override;
};
} // namespace GPlatform::Diagnostics
