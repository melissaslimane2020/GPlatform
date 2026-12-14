#pragma once

#include "GPlatform/Core/JobSystem.hpp"

#include <cstddef>
#include <exception>
#include <functional>
#include <future>
#include <memory>
#include <type_traits>
#include <vector>
#include <utility>

namespace GPlatform::Core
{
    // Schedules a continuation only after its prerequisite has returned.
    // Both stages are ordinary JobSystem jobs, so each stage participates in
    // worker scheduling and priority selection without blocking a worker on a
    // future. Exceptions from either stage are transferred to the returned future.
    template<class Parent, class Continuation>
    auto SubmitWithContinuation(
        JobSystem& jobs,
        Parent&& parent,
        Continuation&& continuation,
        JobPriority priority = JobPriority::Normal)
        -> std::future<std::invoke_result_t<std::decay_t<Continuation>&,
            std::invoke_result_t<std::decay_t<Parent>&>>>
    {
        using ParentType = std::decay_t<Parent>;
        using ContinuationType = std::decay_t<Continuation>;
        using ParentResult = std::invoke_result_t<ParentType&>;
        using Result = std::invoke_result_t<ContinuationType&, ParentResult>;

        static_assert(!std::is_void_v<ParentResult>,
            "The prerequisite must return a value so it can be passed to the continuation.");

        auto completion = std::make_shared<std::promise<Result>>();
        auto result = completion->get_future();

        try
        {
            (void)jobs.Submit(priority,
                [&jobs, completion,
                    parentTask = ParentType(std::forward<Parent>(parent)),
                    continuationTask = ContinuationType(std::forward<Continuation>(continuation)),
                    priority]() mutable
                {
                    try
                    {
                        ParentResult parentValue = std::invoke(parentTask);
                        try
                        {
                            (void)jobs.Submit(priority,
                                [completion,
                                    continuationTask = std::move(continuationTask),
                                    value = std::move(parentValue)]() mutable
                                {
                                    try
                                    {
                                        if constexpr (std::is_void_v<Result>)
                                        {
                                            std::invoke(continuationTask, std::move(value));
                                            completion->set_value();
                                        }
                                        else
                                        {
                                            completion->set_value(
                                                std::invoke(continuationTask, std::move(value)));
                                        }
                                    }
                                    catch (...)
                                    {
                                        completion->set_exception(std::current_exception());
                                    }
                                });
                        }
                        catch (...)
                        {
                            completion->set_exception(std::current_exception());
                        }
                    }
                    catch (...)
                    {
                        completion->set_exception(std::current_exception());
                    }
                });
        }
        catch (...)
        {
            completion->set_exception(std::current_exception());
        }

        return result;
    }

    namespace Detail
    {
        template<class Value>
        struct ContinuationChainState
        {
            JobSystem* jobs = nullptr;
            std::vector<std::function<Value(Value)>> continuations;
            std::size_t next = 0;
            JobPriority priority = JobPriority::Normal;
            std::shared_ptr<std::promise<Value>> completion;
        };

        template<class Value>
        void ScheduleNextContinuation(
            const std::shared_ptr<ContinuationChainState<Value>>& state,
            Value value) noexcept
        {
            if (state->next >= state->continuations.size())
            {
                try { state->completion->set_value(std::move(value)); }
                catch (...) { }
                return;
            }

            auto continuation = std::move(state->continuations[state->next++]);
            try
            {
                (void)state->jobs->Submit(state->priority,
                    [state, continuation = std::move(continuation),
                        value = std::move(value)]() mutable
                    {
                        try
                        {
                            auto nextValue = std::invoke(continuation, std::move(value));
                            ScheduleNextContinuation(state, std::move(nextValue));
                        }
                        catch (...)
                        {
                            try { state->completion->set_exception(std::current_exception()); }
                            catch (...) { }
                        }
                    });
            }
            catch (...)
            {
                try { state->completion->set_exception(std::current_exception()); }
                catch (...) { }
            }
        }
    }

    // A typed, non-blocking chain. Every continuation is submitted as a new
    // scheduler job after the preceding stage completes; no worker waits on a future.
    template<class Parent, class Value = std::invoke_result_t<std::decay_t<Parent>&>>
        requires (!std::is_void_v<Value>)
    std::future<Value> SubmitContinuationChain(
        JobSystem& jobs,
        Parent&& parent,
        std::vector<std::function<Value(Value)>> continuations,
        JobPriority priority = JobPriority::Normal)
    {
        static_assert(!std::is_void_v<Value>,
            "Continuation chains require a value type shared by all stages.");

        auto state = std::make_shared<Detail::ContinuationChainState<Value>>();
        state->jobs = &jobs;
        state->continuations = std::move(continuations);
        state->priority = priority;
        state->completion = std::make_shared<std::promise<Value>>();
        auto result = state->completion->get_future();

        try
        {
            (void)jobs.Submit(priority,
                [state, parentTask = std::decay_t<Parent>(std::forward<Parent>(parent))]() mutable
                {
                    try
                    {
                        auto value = std::invoke(parentTask);
                        Detail::ScheduleNextContinuation(state, std::move(value));
                    }
                    catch (...)
                    {
                        try { state->completion->set_exception(std::current_exception()); }
                        catch (...) { }
                    }
                });
        }
        catch (...)
        {
            try { state->completion->set_exception(std::current_exception()); }
            catch (...) { }
        }

        return result;
    }
}
