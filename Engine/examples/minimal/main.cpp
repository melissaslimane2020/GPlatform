#include "Engine/Runtime/Engine.hpp"
#include <iostream>
struct Demo final:Engine::ISubsystem{std::string_view name()const noexcept override{return "demo";}Engine::Result<void> initialize()override{return Engine::Result<void>::success();}void update(double dt)override{std::cout<<"delta="<<dt<<'\n';}void shutdown()noexcept override{}};
int main(){Engine::EngineRuntime e;if(!e.add_subsystem(std::make_unique<Demo>()))return 1;if(!e.initialize()||!e.start())return 2;if(!e.tick())return 3;e.shutdown();}
