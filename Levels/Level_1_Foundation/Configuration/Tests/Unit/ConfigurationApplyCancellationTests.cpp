#include "GPlatform/Configuration/ConfigurationApply.hpp"

#include <cassert>
#include <chrono>
#include <memory>
#include <thread>

using namespace GPlatform::Configuration;

namespace {
class CooperativeConsumer final : public ConfigurationApplyConsumer {
public:
    bool rolled_back{false};
    std::string Id() const override { return "cooperative.deadline"; }
    std::chrono::milliseconds Timeout() const override { return std::chrono::milliseconds(2); }
    ConfigurationApplyConsumerResult Prepare(
        const ConfigurationApplyChangeSet&, Clock::time_point) override {
        assert(false && "cooperative entry point must be used");
        return {Id(), ConfigurationApplyState::Rejected, "unexpected_legacy_prepare"};
    }
    ConfigurationApplyConsumerResult Apply(
        const ConfigurationApplyChangeSet&, Clock::time_point) override {
        assert(false && "Apply must not run after Prepare cancellation");
        return {Id(), ConfigurationApplyState::Rejected, "unexpected_apply"};
    }
    ConfigurationApplyConsumerResult PrepareWithCancellation(
        const ConfigurationApplyChangeSet&, Clock::time_point,
        const ConfigurationApplyCancellationToken& token) override {
        while (!token.StopRequested()) std::this_thread::yield();
        return {Id(), ConfigurationApplyState::TimedOut, "consumer_observed_cancellation"};
    }
    void Commit(const ConfigurationApplyChangeSet&) noexcept override {}
    void Rollback(const ConfigurationApplyChangeSet&) noexcept override { rolled_back = true; }
};
}

int main() {
    ConfigurationApplyCoordinator coordinator;
    auto consumer = std::make_shared<CooperativeConsumer>();
    assert(coordinator.Register(consumer));
    ConfigurationApplyChangeSet change;
    change.before_revision = 4;
    change.target_revision = 5;
    change.changed_keys.push_back("render.vsync");
    const auto staged = coordinator.Stage(change);
    assert(!staged);
    assert(consumer->rolled_back);
    const auto result = coordinator.LastResult();
    assert(result.consumers.size() == 1);
    assert(result.consumers.front().state == ConfigurationApplyState::TimedOut);
    assert(result.consumers.front().reason == "prepare_cooperative_deadline_exceeded");
}
