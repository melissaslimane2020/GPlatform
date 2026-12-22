#pragma once
#include "GPlatform/Diagnostics/Export.hpp"
#include <cstdint>
#include <string_view>

namespace GPlatform::Diagnostics {
class ISampler {
public:
    virtual ~ISampler() = default;
    virtual bool ShouldSample(std::string_view traceId, bool parentSampled = false,
                              bool hasParent = false) const noexcept = 0;
};
class GPLATFORM_DIAGNOSTICS_API AlwaysOnSampler final : public ISampler {
public: bool ShouldSample(std::string_view, bool = false, bool = false) const noexcept override;
};
class GPLATFORM_DIAGNOSTICS_API AlwaysOffSampler final : public ISampler {
public: bool ShouldSample(std::string_view, bool = false, bool = false) const noexcept override;
};
class GPLATFORM_DIAGNOSTICS_API ProbabilitySampler final : public ISampler {
public:
    explicit ProbabilitySampler(double probability);
    bool ShouldSample(std::string_view traceId, bool = false, bool = false) const noexcept override;
    double Probability() const noexcept;
private: double probability_;
};
class GPLATFORM_DIAGNOSTICS_API ParentBasedSampler final : public ISampler {
public:
    explicit ParentBasedSampler(const ISampler& rootSampler) noexcept;
    bool ShouldSample(std::string_view traceId, bool parentSampled = false,
                      bool hasParent = false) const noexcept override;
private: const ISampler& rootSampler_;
};
}
