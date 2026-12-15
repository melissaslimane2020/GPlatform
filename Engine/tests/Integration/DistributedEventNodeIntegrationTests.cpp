#include "Engine/Events/DistributedEventNode.hpp"
#include <atomic>
#include <cassert>
#include <chrono>
#include <thread>
int main(){using namespace std::chrono_literals;Engine::DistributedEventConfig a;a.node_id="zone-a";a.cluster_id="integration";a.bind_address="127.0.0.1";a.io_timeout=1s;Engine::DistributedEventNode node_a(a);a.node_id="zone-b";Engine::DistributedEventNode node_b(a);a.node_id="zone-c";Engine::DistributedEventNode node_c(a);std::atomic<int> b{0},c{0};assert(node_b.subscribe("world",[&](const auto&){++b;}));assert(node_c.subscribe("world",[&](const auto&){++c;}));assert(node_a.start()&&node_b.start()&&node_c.start());assert(node_a.publish("127.0.0.1",node_b.port(),"world",{7}));assert(node_a.publish("127.0.0.1",node_c.port(),"world",{8}));for(int i=0;i<500&&(b.load()!=1||c.load()!=1);++i)std::this_thread::sleep_for(2ms);assert(b==1&&c==1);assert(node_b.stats().received==1&&node_c.stats().received==1);node_a.stop();node_b.stop();node_c.stop();}