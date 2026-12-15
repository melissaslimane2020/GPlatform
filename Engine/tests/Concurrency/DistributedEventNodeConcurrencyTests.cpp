#include "Engine/Events/DistributedEventNode.hpp"
#include <atomic>
#include <cassert>
#include <chrono>
#include <thread>
#include <vector>
int main(){using namespace std::chrono_literals;Engine::DistributedEventConfig cfg;cfg.node_id="receiver";cfg.cluster_id="concurrency";cfg.bind_address="127.0.0.1";cfg.worker_count=8;cfg.max_connections=1024;cfg.io_timeout=2s;Engine::DistributedEventNode receiver(cfg);std::atomic<int> got{0};assert(receiver.subscribe("load",[&](const auto&){got.fetch_add(1,std::memory_order_relaxed);}));assert(receiver.start());cfg.node_id="producer";Engine::DistributedEventNode sender(cfg);assert(sender.start());std::vector<std::thread> producers;std::atomic<int> failures{0};for(int p=0;p<4;++p)producers.emplace_back([&]{for(int i=0;i<100;++i)if(!sender.publish("127.0.0.1",receiver.port(),"load",{static_cast<unsigned char>(i)}))++failures;});for(auto& t:producers)t.join();for(int i=0;i<5000&&got.load()!=400;++i)std::this_thread::sleep_for(1ms);assert(failures==0&&got==400);assert(receiver.stats().delivered==400);sender.stop();receiver.stop();}