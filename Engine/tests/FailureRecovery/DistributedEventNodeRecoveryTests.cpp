#include "Engine/Events/DistributedEventNode.hpp"
#include <atomic>
#include <cassert>
#include <chrono>
#include <thread>
#include <stdexcept>
int main(){using namespace std::chrono_literals;Engine::DistributedEventConfig cfg;cfg.node_id="recover-receiver";cfg.cluster_id="recovery";cfg.bind_address="127.0.0.1";cfg.retry_count=2;cfg.io_timeout=1s;Engine::DistributedEventNode receiver(cfg);std::atomic<int> attempts{0},success{0};assert(receiver.subscribe("recover",[&](const auto&){if(++attempts==1)throw std::runtime_error("transient handler failure");++success;}));assert(receiver.start());cfg.node_id="recover-sender";Engine::DistributedEventNode sender(cfg);assert(sender.start());assert(sender.publish("127.0.0.1",receiver.port(),"recover",{42}));assert(attempts==2&&success==1);assert(receiver.stats().failed==1&&receiver.stats().delivered==1);sender.stop();receiver.stop();}