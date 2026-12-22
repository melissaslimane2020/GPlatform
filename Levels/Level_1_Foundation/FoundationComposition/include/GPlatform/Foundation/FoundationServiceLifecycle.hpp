#pragma once
#include <GPlatform/Subsystems/SubsystemErrors.hpp>
#include <functional>
namespace GPlatform::Foundation {
template<class Service>
struct FoundationServiceLifecycle final {
    using Operation = std::function<Subsystems::Result<void>(Service&)>;
    Operation initialize;
    Operation start;
    Operation stop;
    Operation shutdown;
};
}
