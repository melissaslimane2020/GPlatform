#include "GPlatform/Timeline/Keyframes.hpp"

#include <cassert>
#include <cmath>

using namespace GPlatform::Timeline;

int main()
{
    AutomationLane opacity;
    opacity.property = ClipProperty::Opacity;
    assert(opacity.SetKey({0, 0.0, Interpolation::Linear}));
    assert(opacity.SetKey({TicksPerSecond, 1.0, Interpolation::Linear}));
    assert(opacity.SetKey({TicksPerSecond / 2, 0.25, Interpolation::Linear}));
    assert(opacity.keys.size() == 3);
    assert(opacity.Evaluate(0).value() == 0.0);
    assert(std::abs(opacity.Evaluate(TicksPerSecond / 4).value() - 0.125) < 1e-9);
    assert(std::abs(opacity.Evaluate(TicksPerSecond / 2).value() - 0.25) < 1e-9);
    assert(opacity.RemoveKey(TicksPerSecond / 2));
    assert(!opacity.RemoveKey(TicksPerSecond / 2));

    AutomationLane constant;
    constant.keys = {{0, 4.0, Interpolation::Constant}, {100, 9.0, Interpolation::Linear}};
    assert(std::abs(constant.Evaluate(50).value() - 4.0) < 1e-9);

    AutomationLane eased;
    eased.keys = {{0, 0.0, Interpolation::EaseInOut}, {100, 1.0, Interpolation::Linear}};
    assert(std::abs(eased.Evaluate(50).value() - 0.5) < 1e-9);

    TemporalAutomation automation;
    assert(automation.SetLane(opacity));
    assert(automation.Evaluate(ClipProperty::Opacity, TicksPerSecond).value() == 1.0);
    assert(automation.RemoveLane(ClipProperty::Opacity));
    assert(!automation.Evaluate(ClipProperty::Opacity, 0).has_value());

    AutomationLane invalid;
    invalid.keys = {{10, 1.0, Interpolation::Linear}, {10, 2.0, Interpolation::Linear}};
    assert(!invalid.NormalizeAndValidate());
    return 0;
}
