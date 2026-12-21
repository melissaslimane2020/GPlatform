#pragma once
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <exception>
#include <future>
#include <stdexcept>
#include <vector>
namespace GPlatform::Core {
enum class JobPriority : std::uint8_t { Critical=0, High=1, Normal=2, Low=3, Background=4 };
enum class JobServiceClass : std::uint8_t { Interactive=0, Production=1, Background=2, Maintenance=3 };
class JobDeadlineExceeded final : public std::runtime_error
{
public:
    JobDeadlineExceeded() : std::runtime_error("job start deadline expired before execution") {}
};
struct JobAffinity { std::uint32_t workerMask{0xffffffffu}; static JobAffinity Any() noexcept{return{};} static JobAffinity Worker(std::size_t i){if(i>=32)throw std::invalid_argument("worker index exceeds affinity mask");return{std::uint32_t{1}<<i};} static JobAffinity Workers(std::uint32_t mask){if(!mask)throw std::invalid_argument("empty worker affinity");return{mask};} };
struct JobFailure
{
    std::uint64_t jobId{};
    JobPriority priority{JobPriority::Normal};
    std::size_t workerIndex{};
    std::exception_ptr exception;
    std::uint64_t tenantId{};
    JobServiceClass serviceClass{JobServiceClass::Production};
};
struct JobSystemShutdownReport { bool completed{false}; bool exceededTimeout{false}; std::size_t pendingJobsAtTimeout{}; std::size_t activeWorkersAtTimeout{}; };
struct QueueBackpressureSnapshot { std::size_t pendingJobs{},capacity{},blockedProducers{},rejectedSubmissions{}; bool backpressured{}; };
struct TenantQueueSnapshot
{
    std::uint64_t tenantId{};
    std::size_t pendingJobs{};
    std::uint64_t dispatchedJobs{};
};
struct JobBatchResult { std::vector<std::future<void>> jobs; bool fullySubmitted{true}; bool FullySubmitted()const noexcept{return fullySubmitted;} };
}