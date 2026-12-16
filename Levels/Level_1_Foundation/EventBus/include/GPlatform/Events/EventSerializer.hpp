#pragma once
#include <cstddef>
#include <span>
#include <string>
#include <vector>
namespace GPlatform::Events {template<class T>class EventSerializer{public:virtual~EventSerializer()=default;virtual bool Encode(const T&,std::vector<std::byte>&,std::string&)const=0;virtual bool Decode(std::span<const std::byte>,T&,std::string&)const=0;};}
