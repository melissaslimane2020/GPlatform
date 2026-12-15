#pragma once
#include <cstdint>
#include <string>
#include <type_traits>
namespace GPlatform::Events {template<class T>struct EventSchema{static constexpr std::uint32_t Version=1;static bool Validate(const T&,std::string&){return true;}};template<class T>concept EventType=std::is_object_v<T>&&std::is_destructible_v<T>;}
