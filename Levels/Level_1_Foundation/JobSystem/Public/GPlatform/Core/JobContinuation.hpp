#pragma once
#include "GPlatform/Core/JobSystem.hpp"
#include <functional>
#include <type_traits>
#include <utility>
#include <vector>
namespace GPlatform::Core {
template<class Work,class Next>auto SubmitWithContinuation(JobSystem&jobs,Work&&work,Next&&next,JobPriority priority=JobPriority::Normal){
 auto task=[w=std::forward<Work>(work),n=std::forward<Next>(next)]()mutable{using R=std::invoke_result_t<Work>;if constexpr(std::is_void_v<R>){std::invoke(w);return std::invoke(n);}else return std::invoke(n,std::invoke(w));};
 return jobs.Submit(priority,std::move(task));
}
template<class Work,class T>auto SubmitContinuationChain(JobSystem&jobs,Work&&work,std::vector<std::function<T(T)>>stages,JobPriority priority=JobPriority::Normal){
 return jobs.Submit(priority,[w=std::forward<Work>(work),stages=std::move(stages)]()mutable->T{T value=std::invoke(w);for(auto&stage:stages)value=stage(std::move(value));return value;});
}
}