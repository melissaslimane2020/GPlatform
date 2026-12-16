#pragma once
#include "ConfigurationError.hpp"
#include <optional>
#include <utility>
namespace GPlatform::Configuration {
template<class T> class ConfigurationResult {
 std::optional<T> value_; ConfigurationError error_;
public:
 ConfigurationResult(T value):value_(std::move(value)){}
 ConfigurationResult(ConfigurationError error):error_(std::move(error)){}
 static ConfigurationResult Failure(ConfigurationErrorCode c,std::string m,std::string p={}) { return ConfigurationError{c,std::move(m),std::move(p)}; }
 bool HasValue() const noexcept{return value_.has_value();}
 explicit operator bool() const noexcept{return HasValue();}
 T& Value(){return value_.value();} const T& Value()const{return value_.value();}
 const ConfigurationError& Error()const noexcept{return error_;}
};
template<> class ConfigurationResult<void> {
 bool ok_{true}; ConfigurationError error_;
public:
 ConfigurationResult()=default; ConfigurationResult(ConfigurationError e):ok_(false),error_(std::move(e)){}
 static ConfigurationResult Success(){return{};}
 static ConfigurationResult Failure(ConfigurationErrorCode c,std::string m,std::string p={}){return ConfigurationError{c,std::move(m),std::move(p)};}
 bool HasValue()const noexcept{return ok_;} explicit operator bool()const noexcept{return ok_;}
 const ConfigurationError& Error()const noexcept{return error_;}
};
}

