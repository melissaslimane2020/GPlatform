#include <GPlatform/Events/DistributedOutboxRetryWorker.hpp>

#include <cassert>
#include <chrono>
#include <filesystem>
#include <memory>
#include <stdexcept>
#include <string>

using namespace GPlatform::Events;

namespace {
template <typename Operation>
void ExpectInvalidArgument(Operation&& operation) {
    bool rejected = false;
    try {
        operation();
    } catch (const std::invalid_argument&) {
        rejected = true;
    }
    assert(rejected);
}

DistributedOutboxRetryWorker::Sender ValidSender() {
    return [](const OutboxEvent&, std::string&, std::stop_token,
              std::chrono::steady_clock::time_point) {
        return true;
    };
}
}

int main() {
    const auto path = std::filesystem::temp_directory_path() /
        ("gplatform-retry-worker-validation-" +
         std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()) +
         ".journal");
    auto outbox = std::make_shared<EventOutbox>(path);
    auto lifetime = std::make_shared<int>(1);

    const auto validPolicy = EventRetryPolicy{};
    const auto validAckTimeout = std::chrono::milliseconds(10);
    const auto validPollInterval = std::chrono::milliseconds(1);

    // Shared dependencies are mandatory: a worker must never start with a
    // dangling Outbox or an unowned sender dependency bundle.
    ExpectInvalidArgument([&] {
        DistributedOutboxRetryWorker worker(
            std::shared_ptr<EventOutbox>{}, lifetime, ValidSender(),
            validPolicy, validAckTimeout, {}, validPollInterval);
    });
    ExpectInvalidArgument([&] {
        DistributedOutboxRetryWorker worker(
            outbox, std::shared_ptr<void>{}, ValidSender(),
            validPolicy, validAckTimeout, {}, validPollInterval);
    });

    // Reject an empty callback and invalid retry/timing configurations before
    // the background thread is created.
    ExpectInvalidArgument([&] {
        DistributedOutboxRetryWorker worker(
            outbox, lifetime, DistributedOutboxRetryWorker::Sender{},
            validPolicy, validAckTimeout, {}, validPollInterval);
    });

    auto invalidPolicy = validPolicy;
    invalidPolicy.maxAttempts = 0;
    ExpectInvalidArgument([&] {
        DistributedOutboxRetryWorker worker(
            outbox, lifetime, ValidSender(), invalidPolicy,
            validAckTimeout, {}, validPollInterval);
    });

    ExpectInvalidArgument([&] {
        DistributedOutboxRetryWorker worker(
            outbox, lifetime, ValidSender(), validPolicy,
            std::chrono::milliseconds(0), {}, validPollInterval);
    });
    ExpectInvalidArgument([&] {
        DistributedOutboxRetryWorker worker(
            outbox, lifetime, ValidSender(), validPolicy,
            validAckTimeout, {}, std::chrono::milliseconds(0));
    });

    outbox.reset();
    std::error_code ignored;
    std::filesystem::remove(path, ignored);
    auto lockPath = path;
    lockPath += ".lock";
    std::filesystem::remove(lockPath, ignored);
    return 0;
}
