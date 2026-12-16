#include <GPlatform/Events/Events.hpp>
#include <iostream>
struct AssetLoaded{std::string path;};
int main(){GPlatform::Events::EventBus bus;auto subscription=bus.Subscribe<AssetLoaded>([](const AssetLoaded&e){std::cout<<"Loaded: "<<e.path<<'\n';});auto result=bus.Publish(AssetLoaded{"assets/hero.glb"});return result.delivered==1?0:1;}
