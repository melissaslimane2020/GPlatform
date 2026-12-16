#pragma once
#include <cstddef>
#include <cstdint>
#include <map>
#include <string>
#include <utility>
#include <variant>
#include <vector>
#include <string_view>
namespace GPlatform::Configuration {
class ConfigurationValue {
public:
 using Array=std::vector<ConfigurationValue>; using Object=std::map<std::string,ConfigurationValue,std::less<>>;
 using Storage=std::variant<std::monostate,bool,std::int64_t,double,std::string,Array,Object>;
 ConfigurationValue()=default; ConfigurationValue(std::nullptr_t):data_(std::monostate{}){}
 ConfigurationValue(bool v):data_(v){} ConfigurationValue(int v):data_(static_cast<std::int64_t>(v)){}
 ConfigurationValue(std::int64_t v):data_(v){} ConfigurationValue(double v):data_(v){}
 ConfigurationValue(const char* v):data_(std::string(v)){} ConfigurationValue(std::string v):data_(std::move(v)){}
 ConfigurationValue(Array v):data_(std::move(v)){} ConfigurationValue(Object v):data_(std::move(v)){}
 const Storage& Data()const noexcept{return data_;} Storage& Data()noexcept{return data_;}
 bool IsNull()const noexcept; std::string TypeName()const; std::string ToString()const;
 friend bool operator==(const ConfigurationValue&,const ConfigurationValue&)=default;
private: Storage data_;
};
}
