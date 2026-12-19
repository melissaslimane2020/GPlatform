#include "Engine/Configuration/GPlatformConfigurationAdapter.hpp"
#include <charconv>
#include <set>
#include <system_error>
#include <type_traits>

namespace Engine {
Error GPlatformConfigurationAdapter::ConvertError(const GPlatform::Configuration::ConfigurationError& error) {
    using G=GPlatform::Configuration::ConfigurationErrorCode;
    ErrorCode code=ErrorCode::Internal;
    switch(error.code){
    case G::NotFound:code=ErrorCode::NotFound;break;
    case G::Io:code=ErrorCode::Io;break;
    case G::Parse:code=ErrorCode::Parse;break;
    case G::Corrupt:code=ErrorCode::CorruptData;break;
    case G::InvalidPath:case G::InvalidArgument:case G::TypeMismatch:case G::ValidationFailed:code=ErrorCode::InvalidArgument;break;
    case G::Security:case G::Conflict:case G::Unsupported:code=ErrorCode::InvalidState;break;
    default:break;
    }
    return {code,error.message,error.path};
}
Result<void> GPlatformConfigurationAdapter::ValidateBindings(const std::vector<ConfigurationBinding>& bindings) {
    std::set<std::string,std::less<>> engineKeys,serviceKeys;
    for(const auto& binding:bindings){
        if(binding.engine_key.empty()||binding.service_path.Empty())
            return Result<void>::failure(ErrorCode::InvalidArgument,"Configuration binding contains an empty key");
        if(!engineKeys.insert(binding.engine_key).second||!serviceKeys.insert(binding.service_path.ToString()).second)
            return Result<void>::failure(ErrorCode::InvalidArgument,"Configuration bindings must be one-to-one",binding.engine_key);
    }
    return Result<void>::success();
}
Result<std::string> GPlatformConfigurationAdapter::ToEngineString(
    const GPlatform::Configuration::ConfigurationValue& value,ConfigurationBindingKind kind,const std::string& key) {
    using Storage=GPlatform::Configuration::ConfigurationValue::Storage;
    switch(kind){
    case ConfigurationBindingKind::String:
        if(const auto* v=std::get_if<std::string>(&value.Data()))return Result<std::string>::success(*v);
        break;
    case ConfigurationBindingKind::Integer:
        if(const auto* v=std::get_if<std::int64_t>(&value.Data()))return Result<std::string>::success(std::to_string(*v));
        break;
    case ConfigurationBindingKind::Boolean:
        if(const auto* v=std::get_if<bool>(&value.Data()))return Result<std::string>::success(*v?"true":"false");
        break;
    case ConfigurationBindingKind::Real:
        if(const auto* v=std::get_if<double>(&value.Data()))return Result<std::string>::success(std::to_string(*v));
        break;
    }
    (void)sizeof(Storage);
    return Result<std::string>::failure(ErrorCode::InvalidArgument,"Foundation configuration value does not match the declared Engine binding kind",key);
}
Result<GPlatform::Configuration::ConfigurationValue> GPlatformConfigurationAdapter::FromEngineString(
    const std::string& value,ConfigurationBindingKind kind,const std::string& key) {
    using V=GPlatform::Configuration::ConfigurationValue;
    switch(kind){
    case ConfigurationBindingKind::String:return Result<V>::success(V(value));
    case ConfigurationBindingKind::Boolean:
        if(value=="true"||value=="1")return Result<V>::success(V(true));
        if(value=="false"||value=="0")return Result<V>::success(V(false));
        return Result<V>::failure(ErrorCode::Parse,"Invalid boolean in Engine configuration",key);
    case ConfigurationBindingKind::Integer:{
        std::int64_t parsed{};const auto result=std::from_chars(value.data(),value.data()+value.size(),parsed);
        if(result.ec!=std::errc{}||result.ptr!=value.data()+value.size())return Result<V>::failure(ErrorCode::Parse,"Invalid integer in Engine configuration",key);
        return Result<V>::success(V(parsed));}
    case ConfigurationBindingKind::Real:{
        double parsed{};const auto result=std::from_chars(value.data(),value.data()+value.size(),parsed);
        if(result.ec!=std::errc{}||result.ptr!=value.data()+value.size()||!std::isfinite(parsed))return Result<V>::failure(ErrorCode::Parse,"Invalid real number in Engine configuration",key);
        return Result<V>::success(V(parsed));}
    }
    return Result<V>::failure(ErrorCode::InvalidArgument,"Unknown Engine configuration binding kind",key);
}
Result<void> GPlatformConfigurationAdapter::Pull(ConfigStore& destination,const std::vector<ConfigurationBinding>& bindings) const {
    auto valid=ValidateBindings(bindings);if(!valid)return valid;
    ConfigStore candidate=destination;
    for(const auto& binding:bindings){
        auto value=service_.GetAuthorized(binding.service_path,principal_);
        if(!value)return Result<void>::failure(ConvertError(value.Error()));
        auto text=ToEngineString(value.Value(),binding.kind,binding.engine_key);
        if(!text)return Result<void>::failure(text.error());
        auto set=candidate.set(binding.engine_key,std::move(text.value()));
        if(!set)return set;
    }
    destination=std::move(candidate);return Result<void>::success();
}
Result<void> GPlatformConfigurationAdapter::Push(const ConfigStore& source,const std::vector<ConfigurationBinding>& bindings) const {
    auto valid=ValidateBindings(bindings);if(!valid)return valid;
    auto transaction=service_.BeginTransaction();
    for(const auto& binding:bindings){
        auto text=source.get_string(binding.engine_key);
        if(!text)return Result<void>::failure(text.error());
        auto value=FromEngineString(text.value(),binding.kind,binding.engine_key);
        if(!value)return Result<void>::failure(value.error());
        transaction.Set(binding.service_path.ToString(),std::move(value.value()));
    }
    auto committed=service_.Commit(transaction,principal_);
    if(!committed)return Result<void>::failure(ConvertError(committed.Error()));
    return Result<void>::success();
}
} // namespace Engine
