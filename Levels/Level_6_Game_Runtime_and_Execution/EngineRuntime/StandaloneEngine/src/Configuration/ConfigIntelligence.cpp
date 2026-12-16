#include "Engine/Configuration/ConfigIntelligence.hpp"
#include <algorithm>
#include <cmath>
#include <mutex>
#include <type_traits>

namespace Engine {
namespace {
bool selector_matches(std::string_view wanted, std::string_view actual) noexcept {
    return wanted.empty() || wanted == actual;
}
int scope_rank(ConfigScope scope) noexcept { return static_cast<int>(scope); }
bool numeric(const ConfigValue& value, double& out) noexcept {
    if (const auto* v=std::get_if<std::int64_t>(&value)) { out=static_cast<double>(*v); return true; }
    if (const auto* v=std::get_if<double>(&value)) { out=*v; return true; }
    return false;
}
}
bool ConfigSelector::matches(const ConfigContext& c) const noexcept {
    return selector_matches(platform,c.platform) && selector_matches(build_type,c.build_type) &&
        selector_matches(environment,c.environment) && selector_matches(project,c.project) &&
        selector_matches(profile,c.profile);
}
std::size_t ConfigSelector::specificity() const noexcept {
    return static_cast<std::size_t>(!platform.empty())+static_cast<std::size_t>(!build_type.empty())+
        static_cast<std::size_t>(!environment.empty())+static_cast<std::size_t>(!project.empty())+
        static_cast<std::size_t>(!profile.empty());
}
Result<void> ConfigIntelligence::validate_value(const ConfigSetting& s,const ConfigValue& v) {
    if(v.index()!=s.default_value.index())
        return Result<void>::failure(ErrorCode::InvalidArgument,"Configuration value has wrong type",s.key);
    if(s.minimum||s.maximum){
        double n{};
        if(!numeric(v,n)||!std::isfinite(n))
            return Result<void>::failure(ErrorCode::InvalidArgument,"Numeric finite value required by configured bounds",s.key);
        if(s.minimum&&n<*s.minimum)return Result<void>::failure(ErrorCode::InvalidArgument,"Value is below minimum",s.key);
        if(s.maximum&&n>*s.maximum)return Result<void>::failure(ErrorCode::InvalidArgument,"Value exceeds maximum",s.key);
    }
    if(!s.choices.empty()){
        const auto* text=std::get_if<std::string>(&v);
        if(!text||std::find(s.choices.begin(),s.choices.end(),*text)==s.choices.end())
            return Result<void>::failure(ErrorCode::InvalidArgument,"Value is not in the allowed choice set",s.key);
    }
    return Result<void>::success();
}
Result<void> ConfigIntelligence::register_setting(ConfigSetting s) {
    if(s.key.empty())return Result<void>::failure(ErrorCode::InvalidArgument,"Setting key cannot be empty");
    if(s.minimum&&s.maximum&&*s.minimum>*s.maximum)
        return Result<void>::failure(ErrorCode::InvalidArgument,"Minimum exceeds maximum",s.key);
    auto valid=validate_value(s,s.default_value);if(!valid)return valid;
    std::unique_lock lock(mutex_);
    if(settings_.contains(s.key))return Result<void>::failure(ErrorCode::AlreadyExists,"Setting already registered",s.key);
    settings_.emplace(s.key,std::move(s));++generation_;return Result<void>::success();
}
Result<void> ConfigIntelligence::add_layer(ConfigLayer layer) {
    if(layer.name.empty())return Result<void>::failure(ErrorCode::InvalidArgument,"Layer name cannot be empty");
    if(layer.scope==ConfigScope::Defaults)return Result<void>::failure(ErrorCode::InvalidArgument,"Defaults are declared by the schema");
    std::unique_lock lock(mutex_);
    if(std::any_of(layers_.begin(),layers_.end(),[&](const auto& x){return x.name==layer.name;}))
        return Result<void>::failure(ErrorCode::AlreadyExists,"Configuration layer name already exists",layer.name);
    for(const auto& [key,value]:layer.values){
        auto setting=settings_.find(key);
        if(setting==settings_.end())return Result<void>::failure(ErrorCode::NotFound,"Layer references an unknown setting",key);
        auto valid=validate_value(setting->second,value);if(!valid)return valid;
    }
    layers_.push_back(std::move(layer));++generation_;return Result<void>::success();
}
Result<void> ConfigIntelligence::add_validator(ConfigIntelligence::CrossValidator validator) {
    if(!validator)return Result<void>::failure(ErrorCode::InvalidArgument,"Cross-validator is empty");
    std::unique_lock lock(mutex_);validators_.push_back(std::move(validator));++generation_;
    return Result<void>::success();
}
Result<ConfigSnapshot> ConfigIntelligence::resolve(const ConfigContext& context) const {
    std::shared_lock lock(mutex_);
    ConfigSnapshot snapshot;snapshot.generation=generation_;
    for(const auto& [key,setting]:settings_){
        snapshot.values.emplace(key,setting.default_value);
        snapshot.origins.emplace(key,ConfigOrigin{"schema-default",ConfigScope::Defaults,0,setting.sensitive});
        const ConfigLayer* winner=nullptr;std::size_t winner_specificity=0;std::size_t winner_index=0;
        for(std::size_t i=0;i<layers_.size();++i){
            const auto& layer=layers_[i];auto value=layer.values.find(key);
            if(value==layer.values.end()||!layer.selector.matches(context))continue;
            const auto specificity=layer.selector.specificity();
            if(!winner||scope_rank(layer.scope)>scope_rank(winner->scope)||
               (layer.scope==winner->scope&&specificity>winner_specificity)||
               (layer.scope==winner->scope&&specificity==winner_specificity&&i>winner_index)){
                winner=&layer;winner_specificity=specificity;winner_index=i;
            }
        }
        if(winner){
            const auto& value=winner->values.find(key)->second;
            auto valid=validate_value(setting,value);if(!valid)return Result<ConfigSnapshot>::failure(valid.error());
            snapshot.values.insert_or_assign(key,value);
            snapshot.origins.insert_or_assign(key,ConfigOrigin{winner->name,winner->scope,winner_specificity,setting.sensitive});
        }
    }
    for(const auto& validator:validators_){
        Result<void> result=Result<void>::failure(ErrorCode::Internal,"Cross-validator did not complete");
        try{result=validator(snapshot);}catch(...){return Result<ConfigSnapshot>::failure(ErrorCode::InvalidState,"Configuration cross-validator threw");}
        if(!result)return Result<ConfigSnapshot>::failure(result.error());
    }
    return Result<ConfigSnapshot>::success(std::move(snapshot));
}
Result<void> ConfigIntelligence::validate_candidate(const ConfigSnapshot& candidate) const {
    std::vector<ConfigIntelligence::CrossValidator> validators;
    {
        std::shared_lock lock(mutex_);
        if (candidate.values.size() != settings_.size())
            return Result<void>::failure(ErrorCode::InvalidArgument, "Candidate does not contain the complete registered schema");
        for (const auto& [key, setting] : settings_) {
            auto value = candidate.values.find(key);
            if (value == candidate.values.end())
                return Result<void>::failure(ErrorCode::NotFound, "Candidate is missing a registered setting", key);
            auto valid = validate_value(setting, value->second);
            if (!valid) return valid;
            auto origin = candidate.origins.find(key);
            if (origin == candidate.origins.end())
                return Result<void>::failure(ErrorCode::InvalidArgument, "Candidate is missing setting provenance", key);
            if (origin->second.sensitive != setting.sensitive)
                return Result<void>::failure(ErrorCode::InvalidArgument, "Candidate provenance sensitivity does not match the schema", key);
        }
        if (candidate.origins.size() != settings_.size())
            return Result<void>::failure(ErrorCode::InvalidArgument, "Candidate provenance does not match the registered schema");
        for (const auto& [key, origin] : candidate.origins) {
            (void)origin;
            if (!settings_.contains(key))
                return Result<void>::failure(ErrorCode::InvalidArgument, "Candidate contains an unknown origin key", key);
        }
        validators = validators_;
    }
    for (const auto& validator : validators) {
        try {
            auto result = validator(candidate);
            if (!result) return result;
        } catch (...) {
            return Result<void>::failure(ErrorCode::InvalidState, "Configuration cross-validator threw");
        }
    }
    return Result<void>::success();
}
Result<ConfigExplanation> ConfigIntelligence::explain(const ConfigSnapshot& snapshot,std::string_view key) const {
    auto value=snapshot.values.find(key);auto origin=snapshot.origins.find(key);
    if(value==snapshot.values.end()||origin==snapshot.origins.end())
        return Result<ConfigExplanation>::failure(ErrorCode::NotFound,"Configuration key is absent from snapshot",std::string(key));
    return Result<ConfigExplanation>::success(ConfigExplanation{origin->second.sensitive ? std::optional<ConfigValue>{} : std::optional<ConfigValue>{value->second},origin->second,origin->second.sensitive});
}
std::size_t ConfigIntelligence::setting_count() const {std::shared_lock lock(mutex_);return settings_.size();}
std::size_t ConfigIntelligence::layer_count() const {std::shared_lock lock(mutex_);return layers_.size();}
} // namespace Engine
