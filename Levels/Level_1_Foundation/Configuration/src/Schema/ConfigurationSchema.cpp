#include "GPlatform/Configuration/ConfigurationSchema.hpp"
namespace GPlatform::Configuration {
ConfigurationResult<void> ConfigurationSchema::AddRule(ConfigurationRule rule){
 if(rule.path.Empty())return ConfigurationResult<void>::Failure(ConfigurationErrorCode::InvalidPath,"Schema rule path is empty");
 if(rule.minimum&&rule.maximum&&*rule.minimum>*rule.maximum)return ConfigurationResult<void>::Failure(ConfigurationErrorCode::InvalidArgument,"Minimum exceeds maximum",rule.path.ToString());
 if(Find(rule.path))return ConfigurationResult<void>::Failure(ConfigurationErrorCode::Conflict,"Duplicate schema rule",rule.path.ToString());
 rules_.push_back(std::move(rule));++revision_;return{};
}
const ConfigurationRule* ConfigurationSchema::Find(const ConfigurationPath& p)const noexcept{for(const auto& r:rules_)if(r.path==p)return &r;return nullptr;}
}
