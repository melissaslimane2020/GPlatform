#pragma once
#include <string_view>
namespace Engine {class IService{public:virtual ~IService()=default;virtual std::string_view service_id()const noexcept=0;};}
