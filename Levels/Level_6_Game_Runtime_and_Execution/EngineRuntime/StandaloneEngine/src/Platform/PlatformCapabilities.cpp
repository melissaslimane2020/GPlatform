#include "Engine/Platform/PlatformCapabilities.hpp"
#include <bit>
#include <limits>
#include <thread>
#if defined(_WIN32)
#define NOMINMAX
#include <windows.h>
#if defined(_M_X64) || defined(_M_IX86)
#include <intrin.h>
#endif
#elif defined(__linux__) || defined(__ANDROID__)
#include <sys/sysinfo.h>
#include <unistd.h>
#if defined(__aarch64__) || defined(__arm__)
#include <sys/auxv.h>
#include <asm/hwcap.h>
#endif
#elif defined(__APPLE__)
#include <sys/types.h>
#include <sys/sysctl.h>
#include <unistd.h>
#endif
#if (defined(__i386__) || defined(__x86_64__)) && (defined(__GNUC__) || defined(__clang__))
#include <cpuid.h>
#endif
namespace Engine {
namespace {
void detect_x86(PlatformCapabilities& out) noexcept {
#if defined(_M_X64) || defined(_M_IX86)
 int r[4]{}; __cpuid(r,0); const unsigned max_leaf=static_cast<unsigned>(r[0]);
 out.cpu_vendor[0]=static_cast<char>(r[1]);out.cpu_vendor[1]=static_cast<char>(r[1]>>8);out.cpu_vendor[2]=static_cast<char>(r[1]>>16);out.cpu_vendor[3]=static_cast<char>(r[1]>>24);
 out.cpu_vendor[4]=static_cast<char>(r[3]);out.cpu_vendor[5]=static_cast<char>(r[3]>>8);out.cpu_vendor[6]=static_cast<char>(r[3]>>16);out.cpu_vendor[7]=static_cast<char>(r[3]>>24);
 out.cpu_vendor[8]=static_cast<char>(r[2]);out.cpu_vendor[9]=static_cast<char>(r[2]>>8);out.cpu_vendor[10]=static_cast<char>(r[2]>>16);out.cpu_vendor[11]=static_cast<char>(r[2]>>24);
 if(max_leaf>=1){__cpuid(r,1);const unsigned ecx=static_cast<unsigned>(r[2]),edx=static_cast<unsigned>(r[3]);out.runtime_sse2=(edx&(1u<<26))!=0;
 const bool osxsave=(ecx&(1u<<27))!=0,avx_cpu=(ecx&(1u<<28))!=0;out.runtime_fma=(ecx&(1u<<12))!=0;
 unsigned __int64 xcr0=0;if(osxsave)xcr0=_xgetbv(0);out.runtime_avx=avx_cpu&&((xcr0&0x6)==0x6);out.runtime_fma=out.runtime_avx&&((ecx&(1u<<12))!=0);
 if(max_leaf>=7){__cpuidex(r,7,0);out.runtime_avx2=out.runtime_avx&&((static_cast<unsigned>(r[1])&(1u<<5))!=0);}}
#elif (defined(__i386__) || defined(__x86_64__)) && (defined(__GNUC__) || defined(__clang__))
 unsigned a=0,b=0,c=0,d=0;const unsigned max_leaf=__get_cpuid_max(0,nullptr);
 if(__get_cpuid(0,&a,&b,&c,&d)){out.cpu_vendor[0]=static_cast<char>(b);out.cpu_vendor[1]=static_cast<char>(b>>8);out.cpu_vendor[2]=static_cast<char>(b>>16);out.cpu_vendor[3]=static_cast<char>(b>>24);out.cpu_vendor[4]=static_cast<char>(d);out.cpu_vendor[5]=static_cast<char>(d>>8);out.cpu_vendor[6]=static_cast<char>(d>>16);out.cpu_vendor[7]=static_cast<char>(d>>24);out.cpu_vendor[8]=static_cast<char>(c);out.cpu_vendor[9]=static_cast<char>(c>>8);out.cpu_vendor[10]=static_cast<char>(c>>16);out.cpu_vendor[11]=static_cast<char>(c>>24);}
 if(max_leaf>=1&&__get_cpuid(1,&a,&b,&c,&d)){out.runtime_sse2=(d&(1u<<26))!=0;const bool osxsave=(c&(1u<<27))!=0,avx_cpu=(c&(1u<<28))!=0;out.runtime_fma=(c&(1u<<12))!=0;unsigned lo=0,hi=0;if(osxsave)__asm__ volatile("xgetbv":"=a"(lo),"=d"(hi):"c"(0));out.runtime_avx=avx_cpu&&osxsave&&((lo&0x6)==0x6);out.runtime_fma=out.runtime_avx&&((c&(1u<<12))!=0);if(max_leaf>=7&&__get_cpuid_count(7,0,&a,&b,&c,&d))out.runtime_avx2=out.runtime_avx&&((b&(1u<<5))!=0);}
#endif
}
}
PlatformCapabilities PlatformCapabilitiesDetector::detect() noexcept {
 PlatformCapabilities out;
#if defined(_WIN32)
 out.operating_system="Windows";
#elif defined(__ANDROID__)
 out.operating_system="Android";
#elif defined(__APPLE__)
 out.operating_system="Apple";
#elif defined(__linux__)
 out.operating_system="Linux";
#elif defined(__EMSCRIPTEN__)
 out.operating_system="Emscripten";
#endif
#if defined(__x86_64__) || defined(_M_X64)
 out.architecture=CpuArchitecture::X86_64;
#elif defined(__i386__) || defined(_M_IX86)
 out.architecture=CpuArchitecture::X86;
#elif defined(__aarch64__) || defined(_M_ARM64)
 out.architecture=CpuArchitecture::Arm64;
#elif defined(__arm__) || defined(_M_ARM)
 out.architecture=CpuArchitecture::Arm32;
#elif defined(__wasm64__)
 out.architecture=CpuArchitecture::Wasm64;
#elif defined(__wasm32__)
 out.architecture=CpuArchitecture::Wasm32;
#endif
 out.pointer_bits=static_cast<std::uint32_t>(sizeof(void*)*std::numeric_limits<unsigned char>::digits);
 out.little_endian=std::endian::native==std::endian::little;
 const auto count=std::thread::hardware_concurrency();out.logical_processors=count?count:1;
#if defined(__SSE2__) || defined(_M_X64) || (defined(_M_IX86_FP) && _M_IX86_FP>=2)
 out.compiled_sse2=true;
#endif
#if defined(__AVX__) || defined(_M_AVX)
 out.compiled_avx=true;
#endif
#if defined(__AVX2__) || defined(_M_AVX2)
 out.compiled_avx2=true;
#endif
#if defined(__ARM_NEON) || defined(__ARM_NEON__)
 out.compiled_neon=true;
#endif
 detect_x86(out);
#if defined(_WIN32)
 MEMORYSTATUSEX mem{};mem.dwLength=sizeof(mem);if(GlobalMemoryStatusEx(&mem))out.physical_memory_bytes=mem.ullTotalPhys;
#elif defined(__linux__) || defined(__ANDROID__)
 struct sysinfo info{};if(sysinfo(&info)==0)out.physical_memory_bytes=static_cast<std::uint64_t>(info.totalram)*info.mem_unit;
#elif defined(__APPLE__)
 std::uint64_t bytes=0;std::size_t size=sizeof(bytes);if(sysctlbyname("hw.memsize",&bytes,&size,nullptr,0)==0)out.physical_memory_bytes=bytes;
#endif
#if defined(__aarch64__) && (defined(__linux__) || defined(__ANDROID__))
#if defined(HWCAP_ASIMD)
 out.runtime_neon=(getauxval(AT_HWCAP)&HWCAP_ASIMD)!=0;
#else
 out.runtime_neon=true;
#endif
#elif defined(__arm__) && (defined(__linux__) || defined(__ANDROID__))
#if defined(HWCAP_NEON)
 out.runtime_neon=(getauxval(AT_HWCAP)&HWCAP_NEON)!=0;
#endif
#elif defined(__aarch64__) && defined(__APPLE__)
 out.runtime_neon=true;
#elif defined(_M_ARM64)
 out.runtime_neon=true;
#endif
 return out;
}
} // namespace Engine
