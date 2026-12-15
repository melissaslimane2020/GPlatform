#pragma once
#include <atomic>
#include <chrono>
#include <condition_variable>
#include <cstddef>
#include <cstdint>
#include <deque>
#include <functional>
#include <mutex>
#include <string>
#include <thread>
#include <unordered_map>
#include <unordered_set>
#include <vector>
namespace Engine {
struct DistributedEventConfig {
 std::string node_id,cluster_id,bind_address{"0.0.0.0"};
 std::uint16_t port{0};std::size_t worker_count{2},max_connections{64},max_payload_bytes{1024*1024},deduplication_capacity{8192};
 std::uint32_t retry_count{2};std::chrono::milliseconds io_timeout{2000};
};
struct DistributedEventStats {std::uint64_t received{0},delivered{0},duplicates{0},rejected{0},failed{0},published{0},publish_retries{0};std::size_t active_connections{0},queued_connections{0},subscribers{0};};
class DistributedEventNode {
 using Socket=std::intptr_t;struct Incoming{Socket socket{-1};};
 DistributedEventConfig config_;std::string session_node_id_;Socket listener_{-1};std::uint16_t bound_port_{0};std::atomic<bool> running_{false};
 std::thread accept_thread_;std::vector<std::thread> workers_;
 mutable std::mutex queue_mutex_,subscriber_mutex_,dedup_mutex_;std::condition_variable queue_ready_,dedup_ready_;
 std::deque<Incoming> accepted_;
 std::unordered_map<std::string,std::vector<std::function<void(const std::vector<std::uint8_t>&)>>> subscribers_;
 std::unordered_set<std::string> seen_,inflight_;std::deque<std::string> seen_order_;
 std::atomic<std::uint64_t> received_{0},delivered_{0},duplicates_{0},rejected_{0},failed_{0},published_{0},publish_retries_{0},next_sequence_{1};
 std::atomic<std::size_t> active_connections_{0};
 void accept_loop();void worker_loop();void handle_connection(Socket socket);
 static void close_socket(Socket socket)noexcept;
public:
 explicit DistributedEventNode(DistributedEventConfig config);~DistributedEventNode();
 DistributedEventNode(const DistributedEventNode&)=delete;DistributedEventNode& operator=(const DistributedEventNode&)=delete;
 bool start();void stop()noexcept;std::uint16_t port()const noexcept{return bound_port_;}bool running()const noexcept{return running_.load(std::memory_order_acquire);}
 bool subscribe(const std::string& topic,std::function<void(const std::vector<std::uint8_t>&)> handler);
 bool publish(const std::string& host,std::uint16_t port,const std::string& topic,const std::vector<std::uint8_t>& payload);
 bool publish_with_id(const std::string& host,std::uint16_t port,const std::string& topic,const std::vector<std::uint8_t>& payload,std::uint64_t idempotency_key);
 DistributedEventStats stats()const;
};
}
