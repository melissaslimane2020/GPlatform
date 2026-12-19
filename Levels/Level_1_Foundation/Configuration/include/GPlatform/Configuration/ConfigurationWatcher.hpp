#pragma once
#include "ConfigurationEvents.hpp"
#include <cstddef>
#include <cstdint>
#include <functional>
#include <map>
#include <mutex>
#include <set>
#include <vector>

namespace GPlatform::Configuration {

enum class ConfigurationDispatchFailurePolicy {
    MarkOutOfSync,
    RetryOnce
};

struct ConfigurationDispatchFailure {
    std::uint64_t subscriber_id{};
    // Deliberately generic: exception text may contain configuration values.
    std::string category{"callback_exception"};
};

struct ConfigurationDispatchResult {
    std::size_t attempted{};
    std::size_t succeeded{};
    std::size_t failed{};
    std::vector<ConfigurationDispatchFailure> failures;
    bool Complete() const noexcept { return failed == 0; }
};

class ConfigurationWatcher {
    struct Subscriber {
        std::function<void(const ConfigurationChangedEvent&)> callback;
        ConfigurationDispatchFailurePolicy failure_policy{ConfigurationDispatchFailurePolicy::MarkOutOfSync};
    };
    mutable std::mutex mutex_;
    std::map<std::uint64_t, Subscriber> callbacks_;
    mutable std::set<std::uint64_t> out_of_sync_;
    mutable ConfigurationDispatchResult last_result_;
    mutable std::uint64_t cumulative_failures_{0};
    std::uint64_t next_{1};

public:
    std::uint64_t Subscribe(std::function<void(const ConfigurationChangedEvent&)> callback,
                            ConfigurationDispatchFailurePolicy policy = ConfigurationDispatchFailurePolicy::MarkOutOfSync) {
        if (!callback) return 0;
        std::lock_guard lock(mutex_);
        const auto id = next_++;
        callbacks_.emplace(id, Subscriber{std::move(callback), policy});
        return id;
    }

    bool Unsubscribe(std::uint64_t id) {
        std::lock_guard lock(mutex_);
        out_of_sync_.erase(id);
        return callbacks_.erase(id) != 0;
    }

    ConfigurationDispatchResult Notify(const ConfigurationChangedEvent& event) const {
        std::map<std::uint64_t, Subscriber> snapshot;
        {
            std::lock_guard lock(mutex_);
            snapshot = callbacks_;
        }

        ConfigurationDispatchResult result;
        result.attempted = snapshot.size();
        for (const auto& [id, subscriber] : snapshot) {
            bool succeeded = false;
            try {
                subscriber.callback(event);
                succeeded = true;
            } catch (...) {
                if (subscriber.failure_policy == ConfigurationDispatchFailurePolicy::RetryOnce) {
                    try {
                        subscriber.callback(event);
                        succeeded = true;
                    } catch (...) {
                        // Keep callback isolation; record only a non-sensitive category.
                    }
                }
            }

            if (succeeded) {
                ++result.succeeded;
                std::lock_guard lock(mutex_);
                out_of_sync_.erase(id);
            } else {
                ++result.failed;
                result.failures.push_back({id, "callback_exception"});
                std::lock_guard lock(mutex_);
                if (callbacks_.contains(id)) out_of_sync_.insert(id);
                ++cumulative_failures_;
            }
        }

        {
            std::lock_guard lock(mutex_);
            last_result_ = result;
        }
        return result;
    }

    ConfigurationDispatchResult LastDispatchResult() const {
        std::lock_guard lock(mutex_);
        return last_result_;
    }

    bool IsOutOfSync(std::uint64_t subscriberId) const {
        std::lock_guard lock(mutex_);
        return out_of_sync_.contains(subscriberId);
    }

    std::uint64_t CumulativeFailureCount() const {
        std::lock_guard lock(mutex_);
        return cumulative_failures_;
    }

    bool MarkSynchronized(std::uint64_t subscriberId) {
        std::lock_guard lock(mutex_);
        return out_of_sync_.erase(subscriberId) != 0;
    }
};

}
