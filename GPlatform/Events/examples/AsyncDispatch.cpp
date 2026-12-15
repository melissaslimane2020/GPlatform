#include <GPlatform/Events/Events.hpp>
#include <atomic>
#include <chrono>
#include <thread>
struct BackgroundTaskFinished{int task=0;};
int main(){GPlatform::Events::EventBus bus;std::atomic_bool done=false;auto sub=bus.Subscribe<BackgroundTaskFinished>([&](const auto&){done=true;});if(!bus.PublishAsync(BackgroundTaskFinished{42}))return 1;for(int i=0;i<200&&!done.load();++i)std::this_thread::sleep_for(std::chrono::milliseconds(5));bus.Shutdown(true);return done?0:2;}
