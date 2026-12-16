#include "GPlatform/Scene/SystemScheduler.hpp"

#include <cassert>
#include <stdexcept>
#include <string>
#include <vector>

using namespace GPlatform::Scene;

int main()
{
    World world;
    SystemScheduler scheduler;
    std::vector<std::string> order;

    const auto late = scheduler.RegisterSystem("late", 20,
        [&](World&, float dt) { assert(dt == 0.25f); order.emplace_back("late"); });
    const auto earlyA = scheduler.RegisterSystem("early-a", -5,
        [&](World&, float) { order.emplace_back("early-a"); });
    const auto earlyB = scheduler.RegisterSystem("early-b", -5,
        [&](World&, float) { order.emplace_back("early-b"); });

    assert(scheduler.SystemCount() == 3);
    scheduler.Update(world, 0.25f);
    assert((order == std::vector<std::string>{"early-a", "early-b", "late"}));

    order.clear();
    assert(scheduler.SetEnabled(earlyA, false));
    scheduler.Update(world, 0.25f);
    assert((order == std::vector<std::string>{"early-b", "late"}));

    assert(scheduler.UnregisterSystem(earlyB));
    assert(!scheduler.UnregisterSystem(earlyB));
    assert(scheduler.SystemCount() == 2);

    std::size_t observed = 0;
    scheduler.SetExecutionObserver([&](const std::string&, double elapsed, bool success, const std::string& error) {
        assert(elapsed >= 0.0);
        assert(success);
        assert(error.empty());
        ++observed;
    });
    order.clear();
    scheduler.Update(world, 0.0f);
    assert(observed == 1);
    assert((order == std::vector<std::string>{"late"}));

    bool invalidDeltaRejected = false;
    try { scheduler.Update(world, -0.1f); }
    catch (const std::invalid_argument&) { invalidDeltaRejected = true; }
    assert(invalidDeltaRejected);

    SystemScheduler guarded;
    bool mutationRejected = false;
    (void)guarded.RegisterSystem("mutator", 0, [&](World&, float) {
        try { (void)guarded.RegisterSystem("illegal-during-update", 0, [](World&, float) {}); }
        catch (const std::logic_error&) { mutationRejected = true; }
    });
    guarded.Update(world, 0.016f);
    assert(mutationRejected);
    assert(!guarded.IsUpdating());

    bool duplicateRejected = false;
    (void)scheduler.RegisterSystem("unique", 0, [](World&, float) {});
    try { (void)scheduler.RegisterSystem("unique", 1, [](World&, float) {}); }
    catch (const std::invalid_argument&) { duplicateRejected = true; }
    assert(duplicateRejected);

    return 0;
}
