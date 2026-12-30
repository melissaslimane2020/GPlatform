#pragma once

#include "GPlatform/Diagnostics/Export.hpp"

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <deque>
#include <functional>
#include <map>
#include <memory>
#include <mutex>
#include <string>
#include <type_traits>
#include <thread>
#include <utility>
#include <vector>

namespace GPlatform::Diagnostics
{
    struct TraceId
    {
        std::string value;
        [[nodiscard]] bool Empty() const noexcept { return value.empty(); }
        [[nodiscard]] static TraceId Generate();
    };

    using SpanId = std::string;

    struct TraceContext
    {
        TraceId traceId{};
        SpanId spanId{};
        SpanId parentSpanId{};
        std::uint8_t flags{};

        [[nodiscard]] bool Valid() const noexcept
        {
            return traceId.value.size() == 32 && spanId.size() == 16;
        }
    };

    class Tracer;
    struct Span
    {
        TraceContext context{};
        std::string name;
        std::chrono::steady_clock::time_point start{};
        std::chrono::steady_clock::time_point end{};
        std::thread::id threadId{};

        [[nodiscard]] bool IsEnded() const noexcept
        {
            return ended_->load(std::memory_order_acquire);
        }

    private:
        std::shared_ptr<std::atomic<bool>> ended_{std::make_shared<std::atomic<bool>>(false)};
        friend class Tracer;
    };

    struct ContextToken
    {
        TraceContext context{};
        [[nodiscard]] bool Valid() const noexcept { return context.Valid(); }
    };

    inline TraceContext& CurrentTraceContextStorage()
    {
        static thread_local TraceContext current{};
        return current;
    }
    [[nodiscard]] inline TraceContext CurrentTraceContext() { return CurrentTraceContextStorage(); }
    inline void SetCurrentTraceContext(TraceContext context)
    {
        CurrentTraceContextStorage() = std::move(context);
    }
    [[nodiscard]] inline ContextToken CaptureTraceContext()
    {
        return ContextToken{CurrentTraceContext()};
    }

    class GPLATFORM_DIAGNOSTICS_API ContextScope final
    {
    public:
        explicit ContextScope(const ContextToken& token)
            : previous_(CurrentTraceContext()) { SetCurrentTraceContext(token.context); }
        explicit ContextScope(TraceContext context)
            : ContextScope(ContextToken{std::move(context)}) {}
        ~ContextScope() { SetCurrentTraceContext(std::move(previous_)); }
        ContextScope(const ContextScope&) = delete;
        ContextScope& operator=(const ContextScope&) = delete;
        ContextScope(ContextScope&&) = delete;
        ContextScope& operator=(ContextScope&&) = delete;
    private:
        TraceContext previous_{};
    };

    template <typename Callable>
    auto BindTraceContext(Callable&& callable)
    {
        using Function = std::decay_t<Callable>;
        const auto token = CaptureTraceContext();
        return [token, function = Function(std::forward<Callable>(callable))](auto&&... arguments) mutable
            -> decltype(auto)
        {
            ContextScope restore(token);
            return std::invoke(function, std::forward<decltype(arguments)>(arguments)...);
        };
    }

    class GPLATFORM_DIAGNOSTICS_API Tracer final
    {
    public:
        explicit Tracer(std::size_t capacity = 8192)
            : capacity_((std::min)((std::max)(std::size_t{1}, capacity), std::size_t{65536}))
        {
            spans_.reserve(capacity_);
        }
        [[nodiscard]] std::shared_ptr<Span> StartSpan(std::string name,
            const TraceContext* parent = nullptr);
        bool EndSpan(const std::shared_ptr<Span>& span);
        [[nodiscard]] std::vector<Span> Snapshot() const;
        void Clear();
        [[nodiscard]] std::size_t Capacity() const noexcept { return capacity_; }
        [[nodiscard]] std::uint64_t DroppedSpans() const noexcept;

    private:
        const std::size_t capacity_;
        mutable std::mutex mutex_;
        std::vector<Span> spans_;
        std::size_t nextWrite_{0};
        std::uint64_t dropped_{0};
    };

    class GPLATFORM_DIAGNOSTICS_API SpanScope final
    {
    public:
        SpanScope(Tracer& tracer, std::string name);
        SpanScope(Tracer& tracer, std::string name, const TraceContext& parent);
        ~SpanScope();
        SpanScope(const SpanScope&) = delete;
        SpanScope& operator=(const SpanScope&) = delete;
        SpanScope(SpanScope&&) = delete;
        SpanScope& operator=(SpanScope&&) = delete;
        [[nodiscard]] const TraceContext& Context() const noexcept { return span_->context; }

    private:
        Tracer* tracer_;
        std::shared_ptr<Span> span_;
        TraceContext previous_{};
    };

    struct ProfileEntry
    {
        std::uint64_t calls{0};
        double totalMs{0.0};
        double minMs{0.0};
        double maxMs{0.0};
        double p50Ms{0.0};
        double p90Ms{0.0};
        double p95Ms{0.0};
        double p99Ms{0.0};
    };
    struct ProfileSnapshot
    {
        std::map<std::string, ProfileEntry, std::less<>> entries;
        std::uint64_t droppedEntries{0};
        std::uint64_t droppedSamples{0};
    };

    class GPLATFORM_DIAGNOSTICS_API Profiler final
    {
    public:
        explicit Profiler(std::size_t maximumEntries = 512, std::size_t samplesPerEntry = 2048)
            : maximumEntries_((std::min)((std::max)(std::size_t{1}, maximumEntries), std::size_t{4096})),
              samplesPerEntry_((std::min)((std::max)(std::size_t{1}, samplesPerEntry), std::size_t{4096})) {}
        void Record(std::string name, double milliseconds);
        [[nodiscard]] ProfileSnapshot Snapshot() const;
        void Reset();

    private:
        const std::size_t maximumEntries_;
        const std::size_t samplesPerEntry_;
        mutable std::mutex mutex_;
        ProfileSnapshot data_{};
        std::map<std::string, std::deque<double>, std::less<>> samples_;
    };

    class GPLATFORM_DIAGNOSTICS_API ProfileScope final
    {
    public:
        ProfileScope(Profiler& profiler, std::string name);
        ~ProfileScope();
        ProfileScope(const ProfileScope&) = delete;
        ProfileScope& operator=(const ProfileScope&) = delete;
        ProfileScope(ProfileScope&&) = delete;
        ProfileScope& operator=(ProfileScope&&) = delete;

    private:
        Profiler* profiler_;
        std::string name_;
        std::chrono::steady_clock::time_point start_;
    };

    class GPLATFORM_DIAGNOSTICS_API TraceExporter
    {
    public:
        virtual ~TraceExporter() = default;
        [[nodiscard]] virtual bool Export(const std::vector<Span>& spans,
            std::string& output, std::string& error) const = 0;
        [[nodiscard]] static std::string ToChromeTrace(const std::vector<Span>& spans);
    };
}
