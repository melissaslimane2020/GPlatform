#pragma once
#include <chrono>
#include <condition_variable>
#include <cstddef>
#include <mutex>
#include <shared_mutex>
#include <stop_token>
#include <stdexcept>
namespace GPlatform::Core {
using JobMutex=std::mutex; using JobSharedMutex=std::shared_mutex;
class JobEvent {
public: explicit JobEvent(bool manualReset=false,bool signalled=false):m_manual(manualReset),m_signalled(signalled){}
 void Signal(){std::scoped_lock l(m_mutex);m_signalled=true;if(m_manual)m_cv.notify_all();else m_cv.notify_one();}
 void Reset(){std::scoped_lock l(m_mutex);m_signalled=false;}
 bool Wait(){std::unique_lock l(m_mutex);m_cv.wait(l,[&]{return m_signalled;});if(!m_manual)m_signalled=false;return true;}
 template<class Rep,class Period> bool WaitFor(std::chrono::duration<Rep,Period> d){std::unique_lock l(m_mutex);if(!m_cv.wait_for(l,d,[&]{return m_signalled;}))return false;if(!m_manual)m_signalled=false;return true;}
 bool Wait(std::stop_token token){std::unique_lock l(m_mutex);while(!m_signalled&&!token.stop_requested())m_cv.wait_for(l,std::chrono::milliseconds(2));if(token.stop_requested()&&!m_signalled)return false;if(!m_manual)m_signalled=false;return true;}
private: bool m_manual,m_signalled;std::mutex m_mutex;std::condition_variable m_cv;
};
class JobSemaphore {
public: JobSemaphore(std::size_t initial,std::size_t maximum):m_count(initial),m_max(maximum){if(maximum==0||initial>maximum)throw std::invalid_argument("invalid semaphore bounds");}
 bool Acquire(){std::unique_lock l(m_mutex);m_cv.wait(l,[&]{return m_count>0;});--m_count;return true;}
 bool Acquire(std::stop_token t){std::unique_lock l(m_mutex);while(!m_count&&!t.stop_requested())m_cv.wait_for(l,std::chrono::milliseconds(2));if(!m_count)return false;--m_count;return true;}
 bool TryAcquire(){std::scoped_lock l(m_mutex);if(!m_count)return false;--m_count;return true;}
 void Release(std::size_t n=1){std::scoped_lock l(m_mutex);if(n>m_max-m_count)throw std::overflow_error("semaphore maximum exceeded");m_count+=n;m_cv.notify_all();}
 std::size_t Available()const{std::scoped_lock l(m_mutex);return m_count;}
private:mutable std::mutex m_mutex;std::condition_variable m_cv;std::size_t m_count,m_max;
};
class JobLatch {
public: explicit JobLatch(std::size_t count):m_remaining(count){}
 void Arrive(std::size_t n=1){std::scoped_lock l(m_mutex);if(n>m_remaining)throw std::logic_error("latch over-arrival");m_remaining-=n;if(!m_remaining)m_cv.notify_all();}
 void Wait()const{std::unique_lock l(m_mutex);m_cv.wait(l,[&]{return !m_remaining;});}
 template<class Rep,class Period>bool WaitFor(std::chrono::duration<Rep,Period>d)const{std::unique_lock l(m_mutex);return m_cv.wait_for(l,d,[&]{return !m_remaining;});}
 std::size_t Remaining()const{std::scoped_lock l(m_mutex);return m_remaining;}
private:mutable std::mutex m_mutex;mutable std::condition_variable m_cv;std::size_t m_remaining;
};
class JobBarrier {
public: explicit JobBarrier(std::size_t count):m_expected(count),m_remaining(count){if(!count)throw std::invalid_argument("barrier requires participants");}
 void ArriveAndWait(){std::unique_lock l(m_mutex);const auto phase=m_phase;if(--m_remaining==0){m_remaining=m_expected;++m_phase;m_cv.notify_all();}else m_cv.wait(l,[&]{return m_phase!=phase;});}
 void ArriveAndDrop(){std::scoped_lock l(m_mutex);if(!m_expected)throw std::logic_error("barrier has no participants");--m_expected;if(--m_remaining==0){m_remaining=m_expected;++m_phase;m_cv.notify_all();}}
 std::size_t Phase()const{std::scoped_lock l(m_mutex);return m_phase;}
private:mutable std::mutex m_mutex;std::condition_variable m_cv;std::size_t m_expected,m_remaining,m_phase{};
};
}