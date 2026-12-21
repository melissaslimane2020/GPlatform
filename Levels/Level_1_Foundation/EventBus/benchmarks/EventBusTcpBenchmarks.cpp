#include <GPlatform/Events/Distributed/TcpTransport.hpp>
#include "BenchmarkProcessMetrics.hpp"

#include <algorithm>
#include <atomic>
#include <climits>
#include <array>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <iostream>
#include <string>
#include <thread>
#include <vector>

#ifdef _WIN32
#include <winsock2.h>
#include <ws2tcpip.h>
using NativeSocket = SOCKET;
constexpr NativeSocket InvalidSocket = INVALID_SOCKET;
void CloseSocket(NativeSocket value) { if (value != InvalidSocket) closesocket(value); }
#else
#include <arpa/inet.h>
#include <netinet/in.h>
#include <sys/socket.h>
#include <unistd.h>
using NativeSocket = int;
constexpr NativeSocket InvalidSocket = -1;
void CloseSocket(NativeSocket value) { if (value != InvalidSocket) ::close(value); }
#endif

using namespace GPlatform::Events::Distributed;
using Clock = std::chrono::steady_clock;

namespace {
bool ReadExact(NativeSocket socket, std::byte* data, std::size_t size) {
    std::size_t offset = 0;
    while (offset < size) {
#ifdef _WIN32
        const int count = recv(socket, reinterpret_cast<char*>(data + offset),
            static_cast<int>(std::min<std::size_t>(size - offset, INT_MAX)), 0);
#else
        const auto count = recv(socket, data + offset, size - offset, 0);
#endif
        if (count <= 0) return false;
        offset += static_cast<std::size_t>(count);
    }
    return true;
}

bool WriteExact(NativeSocket socket, const std::byte* data, std::size_t size) {
    std::size_t offset = 0;
    while (offset < size) {
#ifdef _WIN32
        const int count = send(socket, reinterpret_cast<const char*>(data + offset),
            static_cast<int>(std::min<std::size_t>(size - offset, INT_MAX)), 0);
#else
        const auto count = send(socket, data + offset, size - offset,
#ifdef MSG_NOSIGNAL
            MSG_NOSIGNAL
#else
            0
#endif
        );
#endif
        if (count <= 0) return false;
        offset += static_cast<std::size_t>(count);
    }
    return true;
}

bool Run(std::size_t count, std::size_t payloadBytes) {
    const auto processBefore = GPlatform::Events::Benchmarks::CaptureProcessMetrics();
    NativeSocket listener = ::socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
    if (listener == InvalidSocket) return false;
    int reuse = 1;
#ifdef _WIN32
    setsockopt(listener, SOL_SOCKET, SO_REUSEADDR, reinterpret_cast<const char*>(&reuse), sizeof(reuse));
#else
    setsockopt(listener, SOL_SOCKET, SO_REUSEADDR, &reuse, sizeof(reuse));
#endif
    sockaddr_in address{};
    address.sin_family = AF_INET;
    address.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    address.sin_port = 0;
    if (bind(listener, reinterpret_cast<sockaddr*>(&address), sizeof(address)) != 0
        || listen(listener, 1) != 0) {
        CloseSocket(listener);
        return false;
    }
#ifdef _WIN32
    int addressLength = sizeof(address);
#else
    socklen_t addressLength = sizeof(address);
#endif
    if (getsockname(listener, reinterpret_cast<sockaddr*>(&address), &addressLength) != 0) {
        CloseSocket(listener);
        return false;
    }
    const auto port = ntohs(address.sin_port);
    std::atomic<bool> serverOk{true};
    std::thread server([&] {
        const NativeSocket peer = accept(listener, nullptr, nullptr);
        if (peer == InvalidSocket) { serverOk = false; return; }
        for (std::size_t i = 0; i < count; ++i) {
            std::array<std::byte, 4> header{};
            if (!ReadExact(peer, header.data(), header.size())) { serverOk = false; break; }
            const auto length =
                (static_cast<std::uint32_t>(std::to_integer<unsigned char>(header[0])) << 24)
              | (static_cast<std::uint32_t>(std::to_integer<unsigned char>(header[1])) << 16)
              | (static_cast<std::uint32_t>(std::to_integer<unsigned char>(header[2])) << 8)
              | static_cast<std::uint32_t>(std::to_integer<unsigned char>(header[3]));
            if (length != payloadBytes || length == 0 || length > 16u * 1024u * 1024u) {
                serverOk = false; break;
            }
            std::vector<std::byte> payload(length);
            if (!ReadExact(peer, payload.data(), payload.size())
                || !WriteExact(peer, header.data(), header.size())
                || !WriteExact(peer, payload.data(), payload.size())) {
                serverOk = false; break;
            }
        }
        CloseSocket(peer);
    });

    TcpTransportConfig config;
    config.host = "127.0.0.1";
    config.port = port;
    config.maxFrameBytes = 16u * 1024u * 1024u;
    config.ioTimeout = std::chrono::seconds(10);
    TcpTransport transport(config);
    std::vector<std::uint64_t> latencies;
    latencies.reserve(count);
    std::vector<std::byte> payload(payloadBytes, std::byte{0x5a});
    std::size_t completed = 0;
    const auto started = Clock::now();
    for (std::size_t i = 0; i < count; ++i) {
        const auto begin = Clock::now();
        std::string error;
        std::vector<std::byte> response;
        if (!transport.Send(payload, error) || !transport.Receive(response, error)
            || response != payload) {
            std::cerr << "TCP round trip failed: " << error << '\n';
            break;
        }
        latencies.push_back(static_cast<std::uint64_t>(
            std::chrono::duration_cast<std::chrono::nanoseconds>(Clock::now() - begin).count()));
        ++completed;
    }
    const auto elapsed = Clock::now() - started;
    transport.Close();
    server.join();
    CloseSocket(listener);
    const auto processAfter = GPlatform::Events::Benchmarks::CaptureProcessMetrics();

    std::sort(latencies.begin(), latencies.end());
    const auto percentile = [&](double p) -> std::uint64_t {
        if (latencies.empty()) return 0;
        return latencies[static_cast<std::size_t>(p * static_cast<double>(latencies.size() - 1))];
    };
    const double seconds = std::chrono::duration<double>(elapsed).count();
    std::cout << "scenario=tcp_loopback_echo"
              << " payload_bytes=" << payloadBytes
              << " frames=" << completed
              << " throughput_roundtrips_s=" << (seconds > 0 ? static_cast<std::uint64_t>(completed / seconds) : 0)
              << " p50_ns=" << percentile(.50)
              << " p95_ns=" << percentile(.95)
              << " p99_ns=" << percentile(.99)
              << " max_ns=" << (latencies.empty() ? 0 : latencies.back())
              << " server_ok=" << (serverOk.load() ? 1 : 0);
    GPlatform::Events::Benchmarks::PrintProcessMetricDelta(processBefore, processAfter, seconds);
    std::cout << '\n';
    return completed == count && serverOk.load();
}
} // namespace

int main(int argc, char** argv) {
    const std::size_t count = argc > 1
        ? static_cast<std::size_t>(std::strtoull(argv[1], nullptr, 10)) : 10000;
    if (count == 0 || count > 1000000) {
        std::cerr << "frame count must be in [1,1000000]\n";
        return 2;
    }
#ifdef _WIN32
    WSADATA data{};
    if (WSAStartup(MAKEWORD(2, 2), &data) != 0) return 3;
#endif
    bool success = true;
    for (const auto bytes : {std::size_t{64}, std::size_t{1024}, std::size_t{16384}})
        success = Run(count, bytes) && success;
#ifdef _WIN32
    WSACleanup();
#endif
    return success ? 0 : 4;
}
