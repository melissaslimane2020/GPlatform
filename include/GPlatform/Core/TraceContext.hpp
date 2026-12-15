#pragma once

#include <atomic>
#include <cstdint>
#include <functional>
#include <iomanip>
#include <mutex>
#include <random>
#include <sstream>
#include <string>
#include <type_traits>
#include <utility>

namespace GPlatform::Core
{
    struct TraceContextSnapshot final
    {
        std::string traceId;
        std::string spanId;
        std::string parentSpanId;
        std::string correlationId;
        std::string operation;
        [[nodiscard]] bool Valid() const noexcept
        { return !traceId.empty() && !spanId.empty() && !correlationId.empty(); }
    };

    class TraceContext final
    {
    public:
        TraceContext() = delete;
        [[nodiscard]] static TraceContextSnapshot Current() { return s_current; }
        [[nodiscard]] static TraceContextSnapshot Capture() { return s_current; }

        // Executes work under a captured context and restores the caller context,
        // including when the callable throws. Suitable for thread-pool hand-off.
        template<class Function>
        static decltype(auto) RunWithContext(const TraceContextSnapshot& context, Function&& function)
        {
            ContextGuard guard(context);
            return std::invoke(std::forward<Function>(function));
        }

        [[nodiscard]] static std::string NewId()
        {
            static std::mutex mutex;
            static std::mt19937_64 generator(std::random_device{}());
            std::uint64_t high = 0, low = 0;
            { std::lock_guard lock(mutex); high = generator(); low = generator(); }
            std::ostringstream out;
            out << std::hex << std::setfill('0') << std::setw(16) << high << std::setw(16) << low;
            return out.str();
        }

    private:
        class ContextGuard
        {
        public:
            explicit ContextGuard(const TraceContextSnapshot& next) : previous(s_current) { s_current = next; }
            ~ContextGuard() { s_current = std::move(previous); }
            ContextGuard(const ContextGuard&) = delete;
            ContextGuard& operator=(const ContextGuard&) = delete;
        private: TraceContextSnapshot previous;
        };
        inline static thread_local TraceContextSnapshot s_current{};
        friend class TraceSpan;
    };

    // RAII span. A root creates a trace and correlation ID; nested spans retain
    // both IDs and link to the active parent span. Destruction restores context.
    class TraceSpan final
    {
    public:
        explicit TraceSpan(std::string operation, std::string correlationId = {})
            : m_previous(TraceContext::s_current)
        {
            m_current.traceId = m_previous.Valid() ? m_previous.traceId : TraceContext::NewId();
            m_current.correlationId = !correlationId.empty() ? std::move(correlationId) :
                (m_previous.Valid() ? m_previous.correlationId : TraceContext::NewId());
            m_current.parentSpanId = m_previous.Valid() ? m_previous.spanId : std::string{};
            m_current.spanId = TraceContext::NewId();
            m_current.operation = std::move(operation);
            TraceContext::s_current = m_current;
        }
        ~TraceSpan() { TraceContext::s_current = std::move(m_previous); }
        TraceSpan(const TraceSpan&) = delete;
        TraceSpan& operator=(const TraceSpan&) = delete;
        TraceSpan(TraceSpan&&) = delete;
        TraceSpan& operator=(TraceSpan&&) = delete;

        [[nodiscard]] const TraceContextSnapshot& Context() const noexcept { return m_current; }
        [[nodiscard]] static TraceSpan Child(std::string operation)
        { return TraceSpan(std::move(operation)); }

    private:
        TraceContextSnapshot m_previous;
        TraceContextSnapshot m_current;
    };

    // Capture once at submission and wrap the callable; the worker receives the
    // submitting trace context instead of an unrelated worker-thread context.
    template<class Function>
    auto BindTraceContext(Function&& function)
    {
        auto context = TraceContext::Capture();
        return [context = std::move(context), fn = std::decay_t<Function>(
            std::forward<Function>(function))](auto&&... args) mutable -> decltype(auto)
        {
            return TraceContext::RunWithContext(context, [&]() -> decltype(auto)
            {
                return std::invoke(fn, std::forward<decltype(args)>(args)...);
            });
        };
    }
}
