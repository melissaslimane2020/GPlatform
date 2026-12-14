#pragma once

#include "GPlatform/Core/JobSystem.hpp"

#include <exception>
#include <future>
#include <memory>
#include <type_traits>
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
}
