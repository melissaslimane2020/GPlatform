#pragma once
#include <cstddef>
#include <span>
#include <string>
#include <vector>
namespace GPlatform::Events::Distributed {class Transport{public:virtual~Transport()=default;virtual bool Send(std::span<const std::byte>,std::string&)=0;virtual bool Receive(std::vector<std::byte>&,std::string&)=0;virtual void Close()noexcept=0;};}
