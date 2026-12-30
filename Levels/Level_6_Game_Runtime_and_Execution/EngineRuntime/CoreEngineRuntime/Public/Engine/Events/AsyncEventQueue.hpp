#pragma once

#include "GPlatform/Events/EventQueue.hpp"

#include <atomic>
#include <cstddef>
#include <functional>
#include <mutex>
#include <thread>
#include <utility>

namespace Engine
{
    enum class BackpressurePolicy : unsigned char { Block, RejectNewest, DropOldest };

    // Engine-facing worker adapter over the canonical Level 1 bounded queue.
    class AsyncEventQueue final
    {
    public:
        explicit AsyncEventQueue(std::size_t capacity,
            BackpressurePolicy policy = BackpressurePolicy::Block)
            : m_queue(GPlatform::Events::EventQueuePolicy{capacity, ToQueueOverflow(policy)}) {}
        AsyncEventQueue(const AsyncEventQueue&) = delete;
        AsyncEventQueue& operator=(const AsyncEventQueue&) = delete;
        ~AsyncEventQueue() { stop(); }

        [[nodiscard]] bool start() noexcept
        {
            std::scoped_lock lock(m_lifecycleMutex);
            if (m_started || m_stopped) return m_running.load(std::memory_order_acquire);
            m_running.store(true, std::memory_order_release);
            try { m_worker = std::thread([this] { Dispatch(); }); m_started = true; return true; }
            catch (...) { m_running.store(false, std::memory_order_release); (void)m_queue.Close(false); return false; }
        }

        [[nodiscard]] bool post(std::function<void()> task) noexcept
        {
            if (!m_running.load(std::memory_order_acquire) || !task) return false;
            try { return m_queue.Push(std::move(task)); }
            catch (...) { return false; }
        }

        void stop() noexcept
        {
            std::thread worker;
            {
                std::scoped_lock lock(m_lifecycleMutex);
                if (!m_started) return;
                m_running.store(false, std::memory_order_release);
                (void)m_queue.Close(true);
                if (m_worker.joinable()) worker = std::move(m_worker);
                m_started = false;
                m_stopped = true;
            }
            if (worker.joinable()) worker.join();
        }

    private:
        static GPlatform::Events::QueueOverflow ToQueueOverflow(BackpressurePolicy policy) noexcept
        {
            switch (policy)
            {
            case BackpressurePolicy::RejectNewest: return GPlatform::Events::QueueOverflow::RejectNewest;
            case BackpressurePolicy::DropOldest: return GPlatform::Events::QueueOverflow::DropOldest;
            case BackpressurePolicy::Block:
            default: return GPlatform::Events::QueueOverflow::BlockProducer;
            }
        }
        void Dispatch() noexcept
        {
            std::function<void()> task;
            while (m_queue.WaitPop(task))
            {
                try { task(); } catch (...) { /* Keep the worker alive after a failed task. */ }
                task = {};
            }
        }

        GPlatform::Events::EventQueue m_queue;
        std::mutex m_lifecycleMutex;
        std::thread m_worker;
        std::atomic_bool m_running{false};
        bool m_started = false;
        bool m_stopped = false;
    };
}
