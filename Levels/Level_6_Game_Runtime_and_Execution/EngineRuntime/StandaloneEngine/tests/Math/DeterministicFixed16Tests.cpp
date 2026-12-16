#include "Engine/Math/DeterministicFixed16.hpp"
#include <array>
#include <atomic>
#include <cassert>
#include <chrono>
#include <cstdint>
#include <iostream>
#include <limits>
#include <string>
#include <thread>
#include <vector>
using Engine::DeterministicFixed16;
using F = DeterministicFixed16;

static std::uint64_t workload(std::uint32_t rounds) {
    F x = F::from_raw(12345), y = F::from_raw(54321);
    for (std::uint32_t i = 0; i < rounds; ++i) {
        x = x * F::from_raw(65500) + y;
        y = y * F::from_raw(65400) - F::from_raw(static_cast<std::int32_t>(i & 255));
    }
    const std::array<F,2> state{x,y};
    return F::canonical_hash(state);
}
static void unit() {
    assert((F::from_integer(2) * F::from_integer(3)).raw() == 6 * F::Scale);
    assert((F::from_integer(7) - F::from_integer(2)).raw() == 5 * F::Scale);
    F third{}; assert(F::from_ratio(1,3,third)); assert(third.raw()==21845);
    F quotient{}; assert(F::try_divide(F::from_integer(3),F::from_integer(2),quotient));
    assert(quotient.raw()==98304);
}
static void integration() {
    const std::array<F,4> values{F::from_raw(1),F::from_raw(-2),F::from_raw(65536),F::from_raw(-65536)};
    assert(F::canonical_hash(values)==12053704364326901486ull);
    assert(workload(10000)==workload(10000));
    assert(workload(10000)!=workload(10001));
}
static void concurrency() {
    std::atomic<bool> ok{true}; std::vector<std::thread> threads;
    for(int i=0;i<8;++i) threads.emplace_back([&]{for(int n=0;n<1000;++n) if(workload(2000)!=workload(2000)) ok=false;});
    for(auto& thread:threads) thread.join(); assert(ok.load());
}
static void stress() {
    const auto begin=std::chrono::steady_clock::now(); const auto digest=workload(1000000);
    const auto ns=std::chrono::duration_cast<std::chrono::nanoseconds>(std::chrono::steady_clock::now()-begin).count();
    std::cout<<"iterations=1000000 elapsed_ns="<<ns<<" digest="<<digest<<std::endl;
}
static void recovery() {
    F out=F::from_raw(777); assert(!F::try_divide(F::from_integer(1),F{},out)); assert(out.raw()==777);
    assert(!F::from_ratio(9,0,out)); assert(out.raw()==777);
}
static void security() {
    assert((F::from_raw(std::numeric_limits<std::int32_t>::max())+F::from_raw(1)).raw()==std::numeric_limits<std::int32_t>::max());
    assert((F::from_raw(std::numeric_limits<std::int32_t>::min())-F::from_raw(1)).raw()==std::numeric_limits<std::int32_t>::min());
    assert((F::from_raw(std::numeric_limits<std::int32_t>::min())*F::from_integer(-1)).raw()==std::numeric_limits<std::int32_t>::max());
    F out{}; assert(F::try_divide(F::from_raw(std::numeric_limits<std::int32_t>::min()),F::from_raw(-1),out));
    assert(out.raw()==std::numeric_limits<std::int32_t>::max());
}
int main(int argc,char**argv) {
    assert(argc==2); const std::string mode=argv[1];
    if(mode=="unit")unit(); else if(mode=="integration")integration(); else if(mode=="concurrency")concurrency();
    else if(mode=="stress")stress(); else if(mode=="recovery")recovery(); else if(mode=="security")security(); else assert(false);
    std::cout<<"deterministic fixed-point "<<mode<<" passed"<<std::endl;
}
