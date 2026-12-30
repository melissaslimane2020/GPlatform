#pragma once

#include <chrono>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <memory>
#include <string>
#include <vector>

namespace Engine
{
    struct DistributedEventNodeConfig
    {
        std::string node_id;
        std::string cluster_id;
        std::string bind_address;
        std::uint16_t port = 0;
        std::size_t worker_count = 1;
        std::size_t max_peers = 64;
        std::size_t max_message_bytes = 60000;
        std::size_t queue_capacity = 1024;
        std::size_t retry_count = 1;
        std::chrono::milliseconds timeout{1000};
    };

    // Best-effort UDP transport used by the Engine diagnostics compatibility layer.
    // Frames are cluster-scoped, length-bounded and carry a non-cryptographic
    // corruption-detection checksum. Retries cover local send failures only.
    // This transport does not claim peer authentication; authenticated production
    // delivery is provided by the Level 1 EventBus distributed transport.
    class DistributedEventNode final
    {
    public:
        using Handler = std::function<void(const std::vector<std::uint8_t>&)>;

        explicit DistributedEventNode(DistributedEventNodeConfig config);
        ~DistributedEventNode();

        DistributedEventNode(const DistributedEventNode&) = delete;
        DistributedEventNode& operator=(const DistributedEventNode&) = delete;
        DistributedEventNode(DistributedEventNode&&) = delete;
        DistributedEventNode& operator=(DistributedEventNode&&) = delete;

        [[nodiscard]] bool start();
        void stop() noexcept;
        [[nodiscard]] bool running() const noexcept;
        [[nodiscard]] std::uint16_t port() const noexcept;

        [[nodiscard]] bool subscribe(std::string topic, Handler handler);
        [[nodiscard]] bool publish_with_id(const std::string& host, std::uint16_t port,
            const std::string& topic, const std::vector<std::uint8_t>& payload,
            std::uint64_t idempotency_key);

    private:
        struct Impl;
        std::unique_ptr<Impl> m_impl;
    };
}
