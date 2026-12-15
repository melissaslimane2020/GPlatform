#include <GPlatform/Events/Events.hpp>
#include <iostream>
struct SelectionChanged{int entity=0;};
int main(){GPlatform::Events::EventBus bus;{auto scoped=bus.Subscribe<SelectionChanged>([](const auto&e){std::cout<<e.entity<<'\n';});bus.Publish(SelectionChanged{7});}auto result=bus.Publish(SelectionChanged{8});return result.status==GPlatform::Events::EventStatus::NoSubscribers?0:1;}
