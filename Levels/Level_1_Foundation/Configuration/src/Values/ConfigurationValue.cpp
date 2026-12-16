#include "GPlatform/Configuration/ConfigurationValue.hpp"
#include <type_traits>
namespace GPlatform::Configuration {
bool ConfigurationValue::IsNull()const noexcept{return std::holds_alternative<std::monostate>(data_);}
std::string ConfigurationValue::TypeName()const{static constexpr const char* names[]={"null","boolean","integer","number","string","array","object"};return names[data_.index()];}
std::string ConfigurationValue::ToString()const{return std::visit([](const auto& v)->std::string{using T=std::decay_t<decltype(v)>;if constexpr(std::is_same_v<T,std::monostate>)return "null";else if constexpr(std::is_same_v<T,bool>)return v?"true":"false";else if constexpr(std::is_same_v<T,std::string>)return v;else if constexpr(std::is_arithmetic_v<T>)return std::to_string(v);else if constexpr(std::is_same_v<T,Array>)return "[array:"+std::to_string(v.size())+"]";else return "{object:"+std::to_string(v.size())+"}";},data_);}
}
