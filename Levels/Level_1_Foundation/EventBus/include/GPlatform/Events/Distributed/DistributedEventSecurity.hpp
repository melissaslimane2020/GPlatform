#pragma once
#include <cstddef>
#include <span>
#include <string_view>
namespace GPlatform::Events::Distributed {class SecurityProvider{public:virtual~SecurityProvider()=default;virtual bool Authenticate(std::string_view,std::span<const std::byte>)=0;virtual bool Authorize(std::string_view,std::string_view)=0;};}
