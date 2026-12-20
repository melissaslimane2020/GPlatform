#pragma once
#include "GPlatform/Core/JobSystem.hpp"
#include <condition_variable>
#include <functional>
#include <memory>
#include <mutex>
#include <stop_token>
#include <stdexcept>
#include <type_traits>
#include <vector>
namespace GPlatform::Core {
struct JobGroupSnapshot{std::size_t submitted{},succeeded{},failed{},outstanding{},cancelled{};bool accepting{true},completed{false},stopRequested{false};};
namespace detail {template<class F>decltype(auto)InvokeGroupTask(F&f,std::stop_token t){if constexpr(std::is_invocable_v<F,std::stop_token>)return std::invoke(f,t);else return std::invoke(f);}}
class JobGroup{
 struct State{mutable std::mutex mutex;std::condition_variable condition;std::stop_source stop;JobGroupSnapshot stats;};
public:
 explicit JobGroup(JobSystem&j):m_jobs(j),m_state(std::make_shared<State>()){}JobGroup(const JobGroup&)=delete;JobGroup&operator=(const JobGroup&)=delete;
 template<class F>auto Submit(F&&fn,JobPriority p=JobPriority::Normal){
  using Fn=std::decay_t<F>;using R=decltype(detail::InvokeGroupTask(std::declval<Fn&>(),std::declval<std::stop_token>()));auto s=m_state;
  {std::scoped_lock l(s->mutex);if(!s->stats.accepting)throw std::logic_error("JobGroup is closed");++s->stats.submitted;++s->stats.outstanding;}
  try{return m_jobs.Submit(p,[s,call=Fn(std::forward<F>(fn))]()mutable->R{try{
   if constexpr(std::is_void_v<R>)detail::InvokeGroupTask(call,s->stop.get_token());
   else{auto value=detail::InvokeGroupTask(call,s->stop.get_token());std::scoped_lock l(s->mutex);if(s->stop.stop_requested())++s->stats.cancelled;else ++s->stats.succeeded;--s->stats.outstanding;s->condition.notify_all();return value;}
   std::scoped_lock l(s->mutex);if(s->stop.stop_requested())++s->stats.cancelled;else ++s->stats.succeeded;--s->stats.outstanding;s->condition.notify_all();
  }catch(...){std::scoped_lock l(s->mutex);++s->stats.failed;if(s->stop.stop_requested())++s->stats.cancelled;--s->stats.outstanding;s->condition.notify_all();throw;}});}
  catch(...){std::scoped_lock l(s->mutex);--s->stats.submitted;--s->stats.outstanding;s->condition.notify_all();throw;}
 }
 JobBatchResult SubmitBatch(std::vector<std::function<void(std::stop_token)>>,JobPriority=JobPriority::Normal);
 bool Cancel()noexcept{bool v=m_state->stop.request_stop();std::scoped_lock l(m_state->mutex);m_state->stats.stopRequested=true;return v;}
 void Wait()const{
  std::unique_lock l(m_state->mutex);
  if(m_state->stats.outstanding!=0&&m_jobs.CurrentWorkerIndex()!=JobSystem::ExternalThreadIndex)
   throw std::logic_error("JobGroup::Wait cannot block a JobSystem worker while group work is outstanding");
  m_state->condition.wait(l,[&]{return m_state->stats.outstanding==0;});
 }
 void CloseAndWait(){{std::scoped_lock l(m_state->mutex);m_state->stats.accepting=false;}Wait();}
 JobGroupSnapshot Snapshot()const{std::scoped_lock l(m_state->mutex);auto s=m_state->stats;s.completed=!s.accepting&&s.outstanding==0;return s;}
private:JobSystem&m_jobs;std::shared_ptr<State>m_state;
};
}