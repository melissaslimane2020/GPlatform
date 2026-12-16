#include "GPlatform/Configuration/ConfigurationValidator.hpp"
#include <type_traits>
namespace GPlatform::Configuration {
ConfigurationResult<void> ConfigurationValidator::Validate(const ConfigurationValue::Object& values,const ConfigurationSchema& schema)const{
 for(const auto& r:schema.Rules()){
  const auto key=r.path.ToString();auto i=values.find(key);
  if(i==values.end()){if(r.required)return ConfigurationResult<void>::Failure(ConfigurationErrorCode::ValidationFailed,"Required value is missing",key);continue;}
  if(r.expected_type&&i->second.TypeName()!=*r.expected_type)return ConfigurationResult<void>::Failure(ConfigurationErrorCode::TypeMismatch,"Expected "+*r.expected_type+", received "+i->second.TypeName(),key);
  double number=0;bool numeric=false;
  if(auto p=std::get_if<std::int64_t>(&i->second.Data())){number=static_cast<double>(*p);numeric=true;}
  if(auto p=std::get_if<double>(&i->second.Data())){number=*p;numeric=true;}
  if((r.minimum||r.maximum)&&!numeric)return ConfigurationResult<void>::Failure(ConfigurationErrorCode::TypeMismatch,"Numeric bounds require a numeric value",key);
  if(r.minimum&&number<*r.minimum)return ConfigurationResult<void>::Failure(ConfigurationErrorCode::ValidationFailed,"Value is below minimum",key);
  if(r.maximum&&number>*r.maximum)return ConfigurationResult<void>::Failure(ConfigurationErrorCode::ValidationFailed,"Value exceeds maximum",key);
 }
 return{};
}
}
