#include "Engine/Events/DistributedEventNode.hpp"

#include <algorithm>
#include <array>
#include <atomic>
#include <cstring>
#include <deque>
#include <mutex>
#include <thread>
#include <unordered_map>
#include <unordered_set>
#include <utility>

#ifdef _WIN32
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <winsock2.h>
#include <ws2tcpip.h>
#else
#include <arpa/inet.h>
#include <netdb.h>
#include <sys/socket.h>
#include <sys/time.h>
#include <unistd.h>
#endif

namespace Engine
{
    namespace
    {
#ifdef _WIN32
        using Socket = SOCKET;
        constexpr Socket InvalidSocket = INVALID_SOCKET;
        void CloseSocket(Socket socket) noexcept { if (socket != InvalidSocket) closesocket(socket); }
#else
        using Socket = int;
        constexpr Socket InvalidSocket = -1;
        void CloseSocket(Socket socket) noexcept { if (socket != InvalidSocket) ::close(socket); }
#endif

        void AppendU16(std::vector<std::uint8_t>& out, std::uint16_t value)
        {
            out.push_back(static_cast<std::uint8_t>(value >> 8));
            out.push_back(static_cast<std::uint8_t>(value));
        }
        void AppendU32(std::vector<std::uint8_t>& out, std::uint32_t value)
        {
            for (int shift = 24; shift >= 0; shift -= 8)
                out.push_back(static_cast<std::uint8_t>(value >> shift));
        }
        void AppendU64(std::vector<std::uint8_t>& out, std::uint64_t value)
        {
            for (int shift = 56; shift >= 0; shift -= 8)
                out.push_back(static_cast<std::uint8_t>(value >> shift));
        }
        bool ReadU16(const std::vector<std::uint8_t>& data, std::size_t& offset, std::uint16_t& value)
        {
            if (offset + 2 > data.size()) return false;
            value = static_cast<std::uint16_t>((static_cast<std::uint16_t>(data[offset]) << 8) |
                static_cast<std::uint16_t>(data[offset + 1]));
            offset += 2;
            return true;
        }
        bool ReadU32(const std::vector<std::uint8_t>& data, std::size_t& offset, std::uint32_t& value)
        {
            if (offset + 4 > data.size()) return false;
            value = 0;
            for (int i = 0; i < 4; ++i) value = (value << 8) | data[offset++];
            return true;
        }
        bool ReadU64(const std::vector<std::uint8_t>& data, std::size_t& offset, std::uint64_t& value)
        {
            if (offset + 8 > data.size()) return false;
            value = 0;
            for (int i = 0; i < 8; ++i) value = (value << 8) | data[offset++];
            return true;
        }
        std::uint32_t Checksum(const std::uint8_t* data, std::size_t size) noexcept
        {
            std::uint32_t value = 2166136261u;
            for (std::size_t i = 0; i < size; ++i)
            {
                value ^= data[i];
                value *= 16777619u;
            }
            return value;
        }
        bool ValidText(const std::string& value, std::size_t maximum) noexcept
        {
            return !value.empty() && value.size() <= maximum &&
                value.find('\0') == std::string::npos;
        }
    }

    struct DistributedEventNode::Impl
    {
        explicit Impl(DistributedEventNodeConfig value) : config(std::move(value)) {}

        DistributedEventNodeConfig config;
        std::atomic<bool> active{false};
        std::atomic<std::uint16_t> boundPort{0};
        Socket socket = InvalidSocket;
        std::vector<std::thread> receivers;
        std::mutex socketMutex;
        std::mutex handlersMutex;
        std::unordered_map<std::string, std::vector<Handler>> handlers;
        std::mutex seenMutex;
        std::unordered_set<std::string> seen;
        std::deque<std::string> seenOrder;
        std::unordered_set<std::string> peers;

        bool Start()
        {
            if (active.load(std::memory_order_acquire)) return true;
            if (!ValidText(config.node_id, 128) || !ValidText(config.cluster_id, 128) ||
                !ValidText(config.bind_address, 64) || config.worker_count == 0 || config.max_peers == 0 ||
                config.queue_capacity == 0 || config.max_message_bytes == 0 ||
                config.timeout.count() <= 0)
                return false;

#ifdef _WIN32
            WSADATA data{};
            if (WSAStartup(MAKEWORD(2, 2), &data) != 0) return false;
#endif
            addrinfo hints{};
            hints.ai_family = AF_INET;
            hints.ai_socktype = SOCK_DGRAM;
            hints.ai_protocol = IPPROTO_UDP;
            addrinfo* addresses = nullptr;
            const auto service = std::to_string(config.port);
            if (getaddrinfo(config.bind_address.c_str(), service.c_str(), &hints, &addresses) != 0)
            {
#ifdef _WIN32
                WSACleanup();
#endif
                return false;
            }

            Socket created = InvalidSocket;
            for (auto* address = addresses; address; address = address->ai_next)
            {
                created = ::socket(address->ai_family, address->ai_socktype, address->ai_protocol);
                if (created == InvalidSocket) continue;
                int reuse = 1;
                (void)setsockopt(created, SOL_SOCKET, SO_REUSEADDR,
                    reinterpret_cast<const char*>(&reuse), sizeof(reuse));
                if (::bind(created, address->ai_addr,
#ifdef _WIN32
                    static_cast<int>(address->ai_addrlen)
#else
                    static_cast<socklen_t>(address->ai_addrlen)
#endif
                    ) == 0)
                    break;
                CloseSocket(created);
                created = InvalidSocket;
            }
            freeaddrinfo(addresses);
            if (created == InvalidSocket)
            {
#ifdef _WIN32
                WSACleanup();
#endif
                return false;
            }

#ifdef _WIN32
            const DWORD receiveTimeout = static_cast<DWORD>(std::clamp<std::int64_t>(config.timeout.count(), 1, 1000));
            (void)setsockopt(created, SOL_SOCKET, SO_RCVTIMEO,
                reinterpret_cast<const char*>(&receiveTimeout), sizeof(receiveTimeout));
            int addressLength = sizeof(sockaddr_in);
#else
            const auto timeoutMs = std::clamp<std::int64_t>(config.timeout.count(), 1, 1000);
            const timeval receiveTimeout{static_cast<time_t>(timeoutMs / 1000), static_cast<suseconds_t>((timeoutMs % 1000) * 1000)};
            (void)setsockopt(created, SOL_SOCKET, SO_RCVTIMEO, &receiveTimeout, sizeof(receiveTimeout));
            socklen_t addressLength = sizeof(sockaddr_in);
#endif
            sockaddr_in local{};
            if (getsockname(created, reinterpret_cast<sockaddr*>(&local), &addressLength) != 0)
            {
                CloseSocket(created);
#ifdef _WIN32
                WSACleanup();
#endif
                return false;
            }

            {
                std::scoped_lock lock(socketMutex);
                socket = created;
            }
            boundPort.store(ntohs(local.sin_port), std::memory_order_release);
            active.store(true, std::memory_order_release);
            try
            {
                const auto workerCount = std::min<std::size_t>(config.worker_count, 8);
                receivers.reserve(workerCount);
                for (std::size_t worker = 0; worker < workerCount; ++worker)
                    receivers.emplace_back([this] { ReceiveLoop(); });
            }
            catch (...)
            {
                active.store(false, std::memory_order_release);
                {
                    std::scoped_lock lock(socketMutex);
                    CloseSocket(socket);
                    socket = InvalidSocket;
                }
                for (auto& worker : receivers)
                    if (worker.joinable()) worker.join();
                receivers.clear();
                boundPort.store(0, std::memory_order_release);
#ifdef _WIN32
                WSACleanup();
#endif
                return false;
            }
            return true;
        }

        void Stop() noexcept
        {
            const bool wasActive = active.exchange(false, std::memory_order_acq_rel);
            if (wasActive)
            {
                std::scoped_lock lock(socketMutex);
                CloseSocket(socket);
                socket = InvalidSocket;
            }
            bool calledFromWorker = false;
            for (auto& worker : receivers)
            {
                if (!worker.joinable()) continue;
                if (worker.get_id() == std::this_thread::get_id())
                {
                    calledFromWorker = true;
                    continue;
                }
                worker.join();
            }
            if (calledFromWorker) return;
            receivers.clear();
            boundPort.store(0, std::memory_order_release);
#ifdef _WIN32
            if (wasActive) WSACleanup();
#endif
        }

        bool Encode(const std::string& topic, const std::vector<std::uint8_t>& payload,
            std::uint64_t id, std::vector<std::uint8_t>& packet) const
        {
            if (!ValidText(topic, 256) || id == 0 ||
                payload.size() > config.max_message_bytes || payload.size() > 60000 ||
                config.cluster_id.size() > 128 || config.node_id.size() > 128)
                return false;
            packet.clear();
            packet.reserve(27 + config.cluster_id.size() + config.node_id.size() + topic.size() + payload.size());
            packet.insert(packet.end(), {'G', 'P', 'D', 'N'});
            packet.push_back(1);
            AppendU16(packet, static_cast<std::uint16_t>(config.cluster_id.size()));
            AppendU16(packet, static_cast<std::uint16_t>(config.node_id.size()));
            AppendU16(packet, static_cast<std::uint16_t>(topic.size()));
            AppendU32(packet, static_cast<std::uint32_t>(payload.size()));
            AppendU64(packet, id);
            packet.insert(packet.end(), config.cluster_id.begin(), config.cluster_id.end());
            packet.insert(packet.end(), config.node_id.begin(), config.node_id.end());
            packet.insert(packet.end(), topic.begin(), topic.end());
            packet.insert(packet.end(), payload.begin(), payload.end());
            AppendU32(packet, Checksum(packet.data(), packet.size()));
            return packet.size() <= 65507;
        }

        void ReceiveLoop() noexcept
        {
            std::vector<std::uint8_t> buffer(65507);
            while (active.load(std::memory_order_acquire))
            {
                Socket current = InvalidSocket;
                {
                    std::scoped_lock lock(socketMutex);
                    current = socket;
                }
                if (current == InvalidSocket) break;

                sockaddr_in remote{};
#ifdef _WIN32
                int remoteLength = sizeof(remote);
                const int received = recvfrom(current, reinterpret_cast<char*>(buffer.data()),
                    static_cast<int>(buffer.size()), 0, reinterpret_cast<sockaddr*>(&remote), &remoteLength);
#else
                socklen_t remoteLength = sizeof(remote);
                const auto received = recvfrom(current, buffer.data(), buffer.size(), 0,
                    reinterpret_cast<sockaddr*>(&remote), &remoteLength);
#endif
                if (received <= 0)
                {
                    if (!active.load(std::memory_order_acquire)) break;
                    continue;
                }

                const auto size = static_cast<std::size_t>(received);
                if (size < 27 || buffer[0] != 'G' || buffer[1] != 'P' ||
                    buffer[2] != 'D' || buffer[3] != 'N' || buffer[4] != 1)
                    continue;

                std::vector<std::uint8_t> packet(buffer.begin(), buffer.begin() + static_cast<std::ptrdiff_t>(size));
                const std::size_t checksumOffset = size - 4;
                std::size_t checksumReadOffset = checksumOffset;
                std::uint32_t suppliedChecksum = 0;
                if (!ReadU32(packet, checksumReadOffset, suppliedChecksum) ||
                    suppliedChecksum != Checksum(packet.data(), checksumOffset))
                    continue;

                std::size_t offset = 5;
                std::uint16_t clusterLength = 0, nodeLength = 0, topicLength = 0;
                std::uint32_t payloadLength = 0;
                std::uint64_t id = 0;
                if (!ReadU16(packet, offset, clusterLength) || !ReadU16(packet, offset, nodeLength) ||
                    !ReadU16(packet, offset, topicLength) || !ReadU32(packet, offset, payloadLength) ||
                    !ReadU64(packet, offset, id) || clusterLength == 0 || clusterLength > 128 ||
                    nodeLength == 0 || nodeLength > 128 || topicLength == 0 || topicLength > 256 ||
                    payloadLength > config.max_message_bytes || offset + clusterLength + nodeLength +
                        topicLength + payloadLength != checksumOffset || id == 0)
                    continue;

                const std::string cluster(reinterpret_cast<const char*>(packet.data() + offset), clusterLength);
                offset += clusterLength;
                if (cluster != config.cluster_id) continue;
                const std::string senderNode(reinterpret_cast<const char*>(packet.data() + offset), nodeLength);
                offset += nodeLength;
                if (!ValidText(senderNode, 128)) continue;
                const std::string topic(reinterpret_cast<const char*>(packet.data() + offset), topicLength);
                offset += topicLength;
                if (!ValidText(topic, 256)) continue;

                char host[NI_MAXHOST]{};
#ifdef _WIN32
                const int nameStatus = getnameinfo(reinterpret_cast<const sockaddr*>(&remote), remoteLength,
                    host, static_cast<DWORD>(sizeof(host)), nullptr, 0, NI_NUMERICHOST);
#else
                const int nameStatus = getnameinfo(reinterpret_cast<const sockaddr*>(&remote), remoteLength,
                    host, static_cast<socklen_t>(sizeof(host)), nullptr, 0, NI_NUMERICHOST);
#endif
                if (nameStatus != 0) continue;
                const std::string peer = senderNode + "@" + std::string(host) + ":" + std::to_string(ntohs(remote.sin_port));
                const std::string identity = peer + "|" + topic + "|" + std::to_string(id);
                {
                    std::scoped_lock lock(seenMutex);
                    if (!peers.contains(peer) && peers.size() >= config.max_peers) continue;
                    peers.insert(peer);
                    if (!seen.insert(identity).second) continue;
                    seenOrder.push_back(identity);
                    while (seenOrder.size() > config.queue_capacity)
                    {
                        seen.erase(seenOrder.front());
                        seenOrder.pop_front();
                    }
                }

                std::vector<Handler> callbacks;
                {
                    std::scoped_lock lock(handlersMutex);
                    const auto found = handlers.find(topic);
                    if (found != handlers.end()) callbacks = found->second;
                }
                if (callbacks.empty()) continue;
                std::vector<std::uint8_t> payload(packet.begin() + static_cast<std::ptrdiff_t>(offset),
                    packet.begin() + static_cast<std::ptrdiff_t>(offset + payloadLength));
                for (const auto& callback : callbacks)
                {
                    try { callback(payload); }
                    catch (...) {}
                }
            }
        }

        bool Publish(const std::string& host, std::uint16_t destinationPort,
            const std::string& topic, const std::vector<std::uint8_t>& payload, std::uint64_t id)
        {
            if (!active.load(std::memory_order_acquire) || !ValidText(host, 255) ||
                destinationPort == 0)
                return false;
            std::vector<std::uint8_t> packet;
            if (!Encode(topic, payload, id, packet)) return false;

            addrinfo hints{};
            hints.ai_family = AF_INET;
            hints.ai_socktype = SOCK_DGRAM;
            hints.ai_protocol = IPPROTO_UDP;
            addrinfo* addresses = nullptr;
            const auto service = std::to_string(destinationPort);
            if (getaddrinfo(host.c_str(), service.c_str(), &hints, &addresses) != 0) return false;

            bool sent = false;
            const auto attempts = std::min<std::size_t>(config.retry_count, 8) + 1;
            for (std::size_t attempt = 0; attempt < attempts && !sent; ++attempt)
            {
                {
                    std::scoped_lock lock(socketMutex);
                    if (socket != InvalidSocket)
                    {
                        for (auto* address = addresses; address; address = address->ai_next)
                        {
#ifdef _WIN32
                            const int result = sendto(socket, reinterpret_cast<const char*>(packet.data()),
                                static_cast<int>(packet.size()), 0, address->ai_addr,
                                static_cast<int>(address->ai_addrlen));
#else
                            const auto result = sendto(socket, packet.data(), packet.size(), 0,
                                address->ai_addr, static_cast<socklen_t>(address->ai_addrlen));
#endif
                            if (result == static_cast<decltype(result)>(packet.size()))
                            {
                                sent = true;
                                break;
                            }
                        }
                    }
                }
                if (!sent && attempt + 1 < attempts)
                    std::this_thread::sleep_for(std::chrono::milliseconds(2));
            }
            freeaddrinfo(addresses);
            return sent;
        }
    };

    DistributedEventNode::DistributedEventNode(DistributedEventNodeConfig config)
        : m_impl(std::make_unique<Impl>(std::move(config))) {}

    DistributedEventNode::~DistributedEventNode() { stop(); }

    bool DistributedEventNode::start() { return m_impl && m_impl->Start(); }
    void DistributedEventNode::stop() noexcept { if (m_impl) m_impl->Stop(); }
    bool DistributedEventNode::running() const noexcept
    {
        return m_impl && m_impl->active.load(std::memory_order_acquire);
    }
    std::uint16_t DistributedEventNode::port() const noexcept
    {
        return m_impl ? m_impl->boundPort.load(std::memory_order_acquire) : 0;
    }

    bool DistributedEventNode::subscribe(std::string topic, Handler handler)
    {
        if (!m_impl || !ValidText(topic, 256) || !handler) return false;
        std::scoped_lock lock(m_impl->handlersMutex);
        m_impl->handlers[std::move(topic)].push_back(std::move(handler));
        return true;
    }

    bool DistributedEventNode::publish_with_id(const std::string& host, std::uint16_t destinationPort,
        const std::string& topic, const std::vector<std::uint8_t>& payload, std::uint64_t idempotencyKey)
    {
        return m_impl && m_impl->Publish(host, destinationPort, topic, payload, idempotencyKey);
    }
}
