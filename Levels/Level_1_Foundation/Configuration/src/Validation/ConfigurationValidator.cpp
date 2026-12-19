#include "GPlatform/Configuration/ConfigurationValidator.hpp"
#include <algorithm>
#include <cmath>
#include <regex>
namespace GPlatform::Configuration { namespace {
bool Utf8CodePointCount(const std::string& text,std::size_t& count) {
 count=0;
 for(std::size_t i=0;i<text.size();){
  const auto lead=static_cast<unsigned char>(text[i]);
  std::size_t width=0;
  if(lead<=0x7f)width=1;
  else if(lead>=0xc2&&lead<=0xdf)width=2;
  else if(lead>=0xe0&&lead<=0xef)width=3;
  else if(lead>=0xf0&&lead<=0xf4)width=4;
  else return false;
  if(i+width>text.size())return false;
  for(std::size_t j=1;j<width;++j){const auto ch=static_cast<unsigned char>(text[i+j]);if((ch&0xc0)!=0x80)return false;}
  if(width==3){const auto second=static_cast<unsigned char>(text[i+1]);if((lead==0xe0&&second<0xa0)||(lead==0xed&&second>0x9f))return false;}
  if(width==4){const auto second=static_cast<unsigned char>(text[i+1]);if((lead==0xf0&&second<0x90)||(lead==0xf4&&second>0x8f))return false;}
  i+=width;++count;
 }
 return true;
}
bool Applies(const ConfigurationRule&r,const ConfigurationContext&c){auto has=[](const auto&v,const auto&s){return v.empty()||std::find(v.begin(),v.end(),s)!=v.end();};if(!has(r.applications,c.application)||!has(r.environments,c.environment)||!has(r.platforms,c.platform))return false;if(r.scope==ConfigurationScope::Project&&c.project.empty())return false;if(r.scope==ConfigurationScope::User&&c.user.empty())return false;if(r.scope==ConfigurationScope::Organization&&c.organization.empty())return false;for(const auto&f:r.features)if(!has(c.features,f))return false;return true;}
bool Type(const ConfigurationValue&v,const std::string&t){const auto&d=v.Data();if(t=="null")return std::holds_alternative<std::monostate>(d);if(t=="bool"||t=="boolean")return std::holds_alternative<bool>(d);if(t=="integer"||t=="int"||t=="int64")return std::holds_alternative<std::int64_t>(d);if(t=="number"||t=="double"||t=="float")return std::holds_alternative<std::int64_t>(d)||std::holds_alternative<double>(d);if(t=="string")return std::holds_alternative<std::string>(d);if(t=="array")return std::holds_alternative<ConfigurationValue::Array>(d);if(t=="object")return std::holds_alternative<ConfigurationValue::Object>(d);return false;}
}
ConfigurationResult<void> ConfigurationValidator::ValidateValue(const ConfigurationPath&p,const ConfigurationValue&v,const ConfigurationSchema&s)const{return ValidateValue(p,v,s,ConfigurationContext{});}
namespace {
ConfigurationResult<void> ValidateNestedValue(const ConfigurationValue& value,const ConfigurationNestedRule& rule,
 std::size_t depth,std::size_t maximumDepth,const std::string& path) {
 if(depth>maximumDepth) return ConfigurationResult<void>::Failure(ConfigurationErrorCode::ValidationFailed,"Maximum nested configuration depth exceeded",path);
 if(rule.expected_type&&!Type(value,*rule.expected_type)) return ConfigurationResult<void>::Failure(ConfigurationErrorCode::TypeMismatch,"Nested value expected "+*rule.expected_type+", received "+value.TypeName(),path);
 if(auto object=std::get_if<ConfigurationValue::Object>(&value.Data())) {
  for(const auto& [name,childRule]:rule.properties) {
   auto found=object->find(name);
   if(found==object->end()) { if(childRule.required) return ConfigurationResult<void>::Failure(ConfigurationErrorCode::ValidationFailed,"Required nested property is missing",path+"."+name); continue; }
   auto valid=ValidateNestedValue(found->second,childRule,depth+1,maximumDepth,path+"."+name); if(!valid)return valid;
  }
  if(rule.reject_unknown_properties) for(const auto& [name,child]:*object) {
   (void)child;
   if(rule.properties.find(name)==rule.properties.end()) return ConfigurationResult<void>::Failure(ConfigurationErrorCode::ValidationFailed,"Unknown nested property is not permitted",path+"."+name);
  }
 }
 if(auto array=std::get_if<ConfigurationValue::Array>(&value.Data())) {
  if((rule.minimum_items&&array->size()<*rule.minimum_items)||(rule.maximum_items&&array->size()>*rule.maximum_items))
   return ConfigurationResult<void>::Failure(ConfigurationErrorCode::ValidationFailed,"Nested array item count constraint failed",path);
  if(rule.unique_items) for(std::size_t i=0;i<array->size();++i) for(std::size_t j=0;j<i;++j)
   if((*array)[i]==(*array)[j]) return ConfigurationResult<void>::Failure(ConfigurationErrorCode::ValidationFailed,"Nested array items must be unique",path);
  if(rule.items) for(std::size_t i=0;i<array->size();++i) { auto valid=ValidateNestedValue((*array)[i],*rule.items,depth+1,maximumDepth,path+"["+std::to_string(i)+"]"); if(!valid)return valid; }
 }
 return {};
}
}
ConfigurationResult<void> ConfigurationValidator::ValidateValue(const ConfigurationPath&p,const ConfigurationValue&v,const ConfigurationSchema&s,const ConfigurationContext&c)const{const auto*r=s.Find(p);if(!r){if(s.RejectUnknownKeys())return ConfigurationResult<void>::Failure(ConfigurationErrorCode::ValidationFailed,"Unknown configuration key is not permitted by the closed schema",p.ToString());return{};}if(!Applies(*r,c))return{};if(r->expected_type&&!Type(v,*r->expected_type))return ConfigurationResult<void>::Failure(ConfigurationErrorCode::TypeMismatch,"Expected "+*r->expected_type+", received "+v.TypeName(),p.ToString());if(r->nested){auto nested=ValidateNestedValue(v,*r->nested,1,r->maximum_nesting_depth,p.ToString());if(!nested)return nested;}if(!r->allowed_values.empty()&&std::find(r->allowed_values.begin(),r->allowed_values.end(),v)==r->allowed_values.end())return ConfigurationResult<void>::Failure(ConfigurationErrorCode::ValidationFailed,"Value is not in allowed_values",p.ToString());
double n=0;bool num=false;if(auto x=std::get_if<std::int64_t>(&v.Data())){n=static_cast<double>(*x);num=true;}else if(auto x=std::get_if<double>(&v.Data())){n=*x;num=true;}if(num&&!std::isfinite(n))return ConfigurationResult<void>::Failure(ConfigurationErrorCode::ValidationFailed,"Non-finite numeric value",p.ToString());if((r->minimum||r->maximum)&&!num)return ConfigurationResult<void>::Failure(ConfigurationErrorCode::TypeMismatch,"Numeric bounds require numeric value",p.ToString());if((r->minimum&&n<*r->minimum)||(r->maximum&&n>*r->maximum))return ConfigurationResult<void>::Failure(ConfigurationErrorCode::ValidationFailed,"Value violates numeric bounds",p.ToString());
if(auto x=std::get_if<std::string>(&v.Data())){std::size_t length{};if((r->minimum_length||r->maximum_length)&&!Utf8CodePointCount(*x,length))return ConfigurationResult<void>::Failure(ConfigurationErrorCode::ValidationFailed,"String is not valid UTF-8",p.ToString());if((r->minimum_length&&length<*r->minimum_length)||(r->maximum_length&&length>*r->maximum_length))return ConfigurationResult<void>::Failure(ConfigurationErrorCode::ValidationFailed,"String length constraint failed",p.ToString());if(r->string_pattern&&!std::regex_match(*x,std::regex(*r->string_pattern)))return ConfigurationResult<void>::Failure(ConfigurationErrorCode::ValidationFailed,"String pattern constraint failed",p.ToString());if(r->format=="email"&&(x->find('@')==std::string::npos||x->find('.')==std::string::npos))return ConfigurationResult<void>::Failure(ConfigurationErrorCode::ValidationFailed,"Invalid email format",p.ToString());if(r->format=="uri"&&x->find("://")==std::string::npos)return ConfigurationResult<void>::Failure(ConfigurationErrorCode::ValidationFailed,"Invalid URI format",p.ToString());}else if(r->minimum_length||r->maximum_length||r->string_pattern||!r->format.empty())return ConfigurationResult<void>::Failure(ConfigurationErrorCode::TypeMismatch,"String constraint applied to non-string",p.ToString());return{};}
ConfigurationResult<void> ConfigurationValidator::Validate(const ConfigurationValue::Object&v,const ConfigurationSchema&s)const{return Validate(v,s,ConfigurationContext{});}
ConfigurationResult<void> ConfigurationValidator::Validate(const ConfigurationValue::Object&v,const ConfigurationSchema&s,const ConfigurationContext&c)const{if(s.RejectUnknownKeys()){for(const auto&entry:v){auto path=ConfigurationPath::Parse(entry.first);if(!path||!s.Find(path.Value()))return ConfigurationResult<void>::Failure(ConfigurationErrorCode::ValidationFailed,"Unknown configuration key is not permitted by the closed schema",entry.first);}}for(const auto&r:s.Rules()){if(!Applies(r,c))continue;auto i=v.find(r.path.ToString());if(i==v.end()){if(r.required)return ConfigurationResult<void>::Failure(ConfigurationErrorCode::ValidationFailed,"Required value is missing",r.path.ToString());continue;}auto ok=ValidateValue(r.path,i->second,s,c);if(!ok)return ok;}
for(const auto&x:s.Constraints()){const auto* whenRule=s.Find(x.when_path);const auto* targetRule=s.Find(x.target_path);if(!whenRule||!targetRule||!Applies(*whenRule,c)||!Applies(*targetRule,c))continue;auto a=v.find(x.when_path.ToString());if(a==v.end()||!(a->second==x.when_equals))continue;auto b=v.find(x.target_path.ToString());bool exists=b!=v.end(),ok=true;switch(x.kind){case ConfigurationConstraintKind::Requires:ok=exists;break;case ConfigurationConstraintKind::Forbids:ok=!exists;break;case ConfigurationConstraintKind::Equals:ok=exists&&x.target_equals&&b->second==*x.target_equals;break;case ConfigurationConstraintKind::NotEquals:ok=exists&&x.target_equals&&!(b->second==*x.target_equals);break;}if(!ok)return ConfigurationResult<void>::Failure(ConfigurationErrorCode::ValidationFailed,x.message.empty()?"Cross-setting constraint failed":x.message,x.target_path.ToString());}return{};}
}