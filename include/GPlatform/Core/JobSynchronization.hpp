#pragma once

#include <chrono>
#include <condition_variable>
#include <cstddef>
#include <cstdint>
#include <limits>
#include <mutex>
#include <shared_mutex>
#include <stop_token>
#include <stdexcept>
#include <utility>

namespace GPlatform::Core
{
    // BasicLockable/SharedLockable adapters for job code. They deliberately
    // retain standard C++ locking semantics and can be used with lock_guard,
    // unique_lock and shared_lock.
    class JobMutex final
    {
    public:
        void lock() { m_mutex.lock(); }
        [[nodiscard]] bool try_lock() { return m_mutex.try_lock(); }
        void unlock() noexcept { m_mutex.unlock(); }
    private:
        std::mutex m_mutex;
    };

    class JobSharedMutex final
    {
    public:
        void lock() { m_mutex.lock(); }
        [[nodiscard]] bool try_lock() { return m_mutex.try_lock(); }
        void unlock() noexcept { m_mutex.unlock(); }
        void lock_shared() { m_mutex.lock_shared(); }
        [[nodiscard]] bool try_lock_shared() { return m_mutex.try_lock_shared(); }
        void unlock_shared() noexcept { m_mutex.unlock_shared(); }
    private:
        std::shared_mutex m_mutex;
    };

    // Manual-reset events remain signalled until Reset(); auto-reset events
    // release one waiter and consume the signal. Stop-aware waits never poll.
    class JobEvent final
    {
    public:
        explicit JobEvent(bool manualReset = true, bool initiallySignalled = false) noexcept
            : m_manualReset(manualReset), m_signalled(initiallySignalled) {}

        void Signal() noexcept
        {
            {
                std::lock_guard lock(m_mutex);
                m_signalled = true;
            }
            if (m_manualReset) m_condition.notify_all();
            else m_condition.notify_one();
        }

        void Reset() noexcept
        {
            std::lock_guard lock(m_mutex);
            m_signalled = false;
        }

        [[nodiscard]] bool IsSignalled() const noexcept
        {
            std::lock_guard lock(m_mutex);
            return m_signalled;
        }

        [[nodiscard]] bool Wait(std::stop_token stop = {})
        {
            std::unique_lock lock(m_mutex);
            std::stop_callback wake(stop, [this] { m_condition.notify_all(); });
            m_condition.wait(lock, [&] { return m_signalled || stop.stop_requested(); });
            if (stop.stop_requested()) return false;
            if (!m_manualReset) m_signalled = false;
            return true;
        }

        template<class Rep, class Period>
        [[nodiscard]] bool WaitFor(const std::chrono::duration<Rep, Period>& timeout,
            std::stop_token stop = {})
        {
            std::unique_lock lock(m_mutex);
            std::stop_callback wake(stop, [this] { m_condition.notify_all(); });
            if (!m_condition.wait_for(lock, timeout,
                [&] { return m_signalled || stop.stop_requested(); })) return false;
            if (stop.stop_requested()) return false;
            if (!m_manualReset) m_signalled = false;
            return true;
        }

    private:
        const bool m_manualReset;
        mutable std::mutex m_mutex;
        std::condition_variable m_condition;
        bool m_signalled = false;
    };

    // A bounded counting semaphore. Release overflow is rejected rather than
    // silently wrapping; Acquire is cancellation-aware for cooperative jobs.
    class JobSemaphore final
    {
    public:
        explicit JobSemaphore(std::ptrdiff_t initialCount = 0,
            std::ptrdiff_t maximumCount = (std::numeric_limits<std::ptrdiff_t>::max)())
            : m_count(initialCount), m_maximum(maximumCount)
        {
            if (maximumCount <= 0 || initialCount < 0 || initialCount > maximumCount)
                throw std::invalid_argument("Invalid JobSemaphore count or maximum.");
        }

        void Release(std::ptrdiff_t update = 1)
        {
            if (update <= 0) throw std::invalid_argument("Semaphore release must be positive.");
            {
                std::lock_guard lock(m_mutex);
                if (update > m_maximum - m_count)
                    throw std::overflow_error("JobSemaphore maximum count exceeded.");
                m_count += update;
            }
            if (update == 1) m_condition.notify_one();
            else m_condition.notify_all();
        }

        [[nodiscard]] bool Acquire(std::stop_token stop = {})
        {
            std::unique_lock lock(m_mutex);
            std::stop_callback wake(stop, [this] { m_condition.notify_all(); });
            m_condition.wait(lock, [&] { return m_count > 0 || stop.stop_requested(); });
            if (stop.stop_requested()) return false;
            --m_count;
            return true;
        }

        template<class Rep, class Period>
        [[nodiscard]] bool TryAcquireFor(const std::chrono::duration<Rep, Period>& timeout,
            std::stop_token stop = {})
        {
            std::unique_lock lock(m_mutex);
            std::stop_callback wake(stop, [this] { m_condition.notify_all(); });
            if (!m_condition.wait_for(lock, timeout,
                [&] { return m_count > 0 || stop.stop_requested(); })) return false;
            if (stop.stop_requested()) return false;
            --m_count;
            return true;
        }

        [[nodiscard]] bool TryAcquire()
        {
            std::lock_guard lock(m_mutex);
            if (m_count == 0) return false;
            --m_count;
            return true;
        }

        [[nodiscard]] std::ptrdiff_t Available() const noexcept
        {
            std::lock_guard lock(m_mutex);
            return m_count;
        }

    private:
        mutable std::mutex m_mutex;
        std::condition_variable m_condition;
        std::ptrdiff_t m_count;
        const std::ptrdiff_t m_maximum;
    };

    // One-shot countdown used to join a known number of jobs without creating
    // one future per task. Arrive validates underflow and wakes all waiters at 0.
    class JobLatch final
    {
    public:
        explicit JobLatch(std::ptrdiff_t count) : m_count(count)
        {
            if (count < 0) throw std::invalid_argument("JobLatch count cannot be negative.");
        }

        void Arrive(std::ptrdiff_t update = 1)
        {
            if (update <= 0) throw std::invalid_argument("Latch arrival must be positive.");
            {
                std::lock_guard lock(m_mutex);
                if (update > m_count)
                    throw std::logic_error("JobLatch arrival exceeds its remaining count.");
                m_count -= update;
            }
            if (m_countSnapshot() == 0) m_condition.notify_all();
        }

        [[nodiscard]] bool Wait(std::stop_token stop = {}) const
        {
            std::unique_lock lock(m_mutex);
            std::stop_callback wake(stop, [this] { m_condition.notify_all(); });
            m_condition.wait(lock, [&] { return m_count == 0 || stop.stop_requested(); });
            return m_count == 0 && !stop.stop_requested();
        }

        template<class Rep, class Period>
        [[nodiscard]] bool WaitFor(const std::chrono::duration<Rep, Period>& timeout,
            std::stop_token stop = {}) const
        {
            std::unique_lock lock(m_mutex);
            std::stop_callback wake(stop, [this] { m_condition.notify_all(); });
            return m_condition.wait_for(lock, timeout,
                [&] { return m_count == 0 || stop.stop_requested(); }) &&
                m_count == 0 && !stop.stop_requested();
        }

        [[nodiscard]] std::ptrdiff_t Remaining() const noexcept
        {
            std::lock_guard lock(m_mutex);
            return m_count;
        }

    private:
        [[nodiscard]] std::ptrdiff_t m_countSnapshot() const noexcept
        {
            std::lock_guard lock(m_mutex);
            return m_count;
        }
        mutable std::mutex m_mutex;
        mutable std::condition_variable m_condition;
        std::ptrdiff_t m_count;
    };

    // Reusable generation barrier. The last arriving job advances the phase
    // and releases the others; Drop permanently reduces the next phase size.
    class JobBarrier final
    {
    public:
        explicit JobBarrier(std::ptrdiff_t participants) : m_expected(participants)
        {
            if (participants <= 0)
                throw std::invalid_argument("JobBarrier requires at least one participant.");
        }

        [[nodiscard]] bool ArriveAndWait(std::stop_token stop = {})
        {
            std::unique_lock lock(m_mutex);
            if (stop.stop_requested()) return false;
            const auto phase = m_phase;
            if (--m_remaining == 0)
            {
                m_remaining = m_expected;
                ++m_phase;
                lock.unlock();
                m_condition.notify_all();
                return true;
            }
            std::stop_callback wake(stop, [this] { m_condition.notify_all(); });
            m_condition.wait(lock, [&] { return m_phase != phase || stop.stop_requested(); });
            return m_phase != phase && !stop.stop_requested();
        }

        void ArriveAndDrop()
        {
            std::unique_lock lock(m_mutex);
            if (m_expected <= 1 || m_remaining <= 0)
                throw std::logic_error("JobBarrier cannot drop its final participant.");
            --m_expected;
            if (--m_remaining == 0)
            {
                m_remaining = m_expected;
                ++m_phase;
                lock.unlock();
                m_condition.notify_all();
            }
        }

        [[nodiscard]] std::uint64_t Phase() const noexcept
        {
            std::lock_guard lock(m_mutex);
            return m_phase;
        }

    private:
        mutable std::mutex m_mutex;
        std::condition_variable m_condition;
        std::ptrdiff_t m_expected;
        std::ptrdiff_t m_remaining;
        std::uint64_t m_phase = 0;
    };
}
