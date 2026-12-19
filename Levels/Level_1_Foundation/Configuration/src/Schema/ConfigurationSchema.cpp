#include "GPlatform/Configuration/ConfigurationSchema.hpp"
#include <algorithm>
#include <cmath>
#include <regex>
#include <utility>
#include <iomanip>
#include <sstream>
#include <limits>
#include <cctype>
#include <functional>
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
bool Known(const std::string&t){return t=="null"||t=="bool"||t=="boolean"||t=="integer"||t=="int"||t=="int64"||t=="number"||t=="double"||t=="float"||t=="string"||t=="array"||t=="object";}
bool Matches(const ConfigurationValue&v,const std::string&t){const auto&d=v.Data();if(t=="null")return std::holds_alternative<std::monostate>(d);if(t=="bool"||t=="boolean")return std::holds_alternative<bool>(d);if(t=="integer"||t=="int"||t=="int64")return std::holds_alternative<std::int64_t>(d);if(t=="number"||t=="double"||t=="float")return std::holds_alternative<std::int64_t>(d)||std::holds_alternative<double>(d);if(t=="string")return std::holds_alternative<std::string>(d);if(t=="array")return std::holds_alternative<ConfigurationValue::Array>(d);if(t=="object")return std::holds_alternative<ConfigurationValue::Object>(d);return false;}
ConfigurationResult<void> Check(const ConfigurationRule&r){const auto k=r.path.ToString();
if(r.expected_type&&!Known(*r.expected_type))return ConfigurationResult<void>::Failure(ConfigurationErrorCode::InvalidArgument,"Unknown expected_type",k);if(r.maximum_nesting_depth==0||r.maximum_nesting_depth>64)return ConfigurationResult<void>::Failure(ConfigurationErrorCode::InvalidArgument,"maximum_nesting_depth must be between 1 and 64",k);
std::function<ConfigurationResult<void>(const ConfigurationNestedRule&,std::size_t)> checkNested=[&](const ConfigurationNestedRule& node,std::size_t depth)->ConfigurationResult<void>{
 if(depth>r.maximum_nesting_depth)return ConfigurationResult<void>::Failure(ConfigurationErrorCode::InvalidArgument,"Nested schema exceeds maximum_nesting_depth",k);
 if(node.expected_type&&!Known(*node.expected_type))return ConfigurationResult<void>::Failure(ConfigurationErrorCode::InvalidArgument,"Unknown nested expected_type",k);
 if(node.minimum_items&&node.maximum_items&&*node.minimum_items>*node.maximum_items)return ConfigurationResult<void>::Failure(ConfigurationErrorCode::InvalidArgument,"Nested minimum_items exceeds maximum_items",k);
 for(const auto& property:node.properties){auto valid=checkNested(property.second,depth+1);if(!valid)return valid;}
 if(node.items){auto valid=checkNested(*node.items,depth+1);if(!valid)return valid;}
 return {};
};
if(r.nested){auto nested=checkNested(*r.nested,1);if(!nested)return nested;}

if((r.minimum&&!std::isfinite(*r.minimum))||(r.maximum&&!std::isfinite(*r.maximum))||(r.minimum&&r.maximum&&*r.minimum>*r.maximum))return ConfigurationResult<void>::Failure(ConfigurationErrorCode::InvalidArgument,"Numeric bounds must be finite and ordered",k);
if((r.minimum||r.maximum)&&r.expected_type&&*r.expected_type!="integer"&&*r.expected_type!="int"&&*r.expected_type!="int64"&&*r.expected_type!="number"&&*r.expected_type!="double"&&*r.expected_type!="float")return ConfigurationResult<void>::Failure(ConfigurationErrorCode::InvalidArgument,"Numeric bounds require integer or number type",k);
if((r.minimum_length||r.maximum_length||r.string_pattern||!r.format.empty())&&r.expected_type&&*r.expected_type!="string")return ConfigurationResult<void>::Failure(ConfigurationErrorCode::InvalidArgument,"String constraints require string type",k);
if(r.minimum_length&&r.maximum_length&&*r.minimum_length>*r.maximum_length)return ConfigurationResult<void>::Failure(ConfigurationErrorCode::InvalidArgument,"minimum_length exceeds maximum_length",k);
if(!r.format.empty()&&r.format!="email"&&r.format!="uri")return ConfigurationResult<void>::Failure(ConfigurationErrorCode::InvalidArgument,"Unsupported string format",k);
if(r.string_pattern){try{(void)std::regex(*r.string_pattern);}catch(const std::regex_error&){return ConfigurationResult<void>::Failure(ConfigurationErrorCode::InvalidArgument,"Invalid string_pattern",k);}}
if(!r.allowed_values.empty()&&!r.expected_type)return ConfigurationResult<void>::Failure(ConfigurationErrorCode::InvalidArgument,"allowed_values requires expected_type",k);
for(std::size_t i=0;i<r.allowed_values.size();++i){if(r.expected_type&&!Matches(r.allowed_values[i],*r.expected_type))return ConfigurationResult<void>::Failure(ConfigurationErrorCode::TypeMismatch,"allowed_values type mismatch",k);for(std::size_t j=0;j<i;++j)if(r.allowed_values[i]==r.allowed_values[j])return ConfigurationResult<void>::Failure(ConfigurationErrorCode::InvalidArgument,"allowed_values contains duplicates",k);}
if(r.default_value){const auto&v=*r.default_value;if(r.expected_type&&!Matches(v,*r.expected_type))return ConfigurationResult<void>::Failure(ConfigurationErrorCode::TypeMismatch,"default_value type mismatch",k);
if(!r.allowed_values.empty()&&std::find(r.allowed_values.begin(),r.allowed_values.end(),v)==r.allowed_values.end())return ConfigurationResult<void>::Failure(ConfigurationErrorCode::ValidationFailed,"default_value is not allowed",k);
double n=0;bool num=false;if(auto p=std::get_if<std::int64_t>(&v.Data())){n=static_cast<double>(*p);num=true;}if(auto p=std::get_if<double>(&v.Data())){n=*p;num=true;}
if((r.minimum||r.maximum)&&!num)return ConfigurationResult<void>::Failure(ConfigurationErrorCode::TypeMismatch,"Numeric bounds require numeric default",k);
if(num&&(!std::isfinite(n)||(r.minimum&&n<*r.minimum)||(r.maximum&&n>*r.maximum)))return ConfigurationResult<void>::Failure(ConfigurationErrorCode::ValidationFailed,"default_value violates numeric bounds",k);
if(auto s=std::get_if<std::string>(&v.Data())){std::size_t length{};if(((r.minimum_length||r.maximum_length)&&!Utf8CodePointCount(*s,length))||(r.minimum_length&&length<*r.minimum_length)||(r.maximum_length&&length>*r.maximum_length)||(r.string_pattern&&!std::regex_match(*s,std::regex(*r.string_pattern)))||(r.format=="email"&&(s->find('@')==std::string::npos||s->find('.')==std::string::npos))||(r.format=="uri"&&s->find("://")==std::string::npos))return ConfigurationResult<void>::Failure(ConfigurationErrorCode::ValidationFailed,"default_value violates string constraints or format",k);}}
return{};}
}
ConfigurationResult<void> ConfigurationSchema::AddRule(ConfigurationRule r){if(r.path.Empty())return ConfigurationResult<void>::Failure(ConfigurationErrorCode::InvalidPath,"Schema rule path is empty");if(Find(r.path))return ConfigurationResult<void>::Failure(ConfigurationErrorCode::Conflict,"Duplicate schema rule",r.path.ToString());auto v=Check(r);if(!v)return v;rules_.push_back(std::move(r));++revision_;return{};}
ConfigurationResult<void> ConfigurationSchema::AddConstraint(ConfigurationConstraint c){if(c.when_path.Empty()||c.target_path.Empty())return ConfigurationResult<void>::Failure(ConfigurationErrorCode::InvalidPath,"Constraint paths must not be empty");if(!Find(c.when_path)||!Find(c.target_path))return ConfigurationResult<void>::Failure(ConfigurationErrorCode::NotFound,"Constraint references undefined rule");if((c.kind==ConfigurationConstraintKind::Equals||c.kind==ConfigurationConstraintKind::NotEquals)&&!c.target_equals)return ConfigurationResult<void>::Failure(ConfigurationErrorCode::InvalidArgument,"Equals/NotEquals requires target_equals");
const auto* trigger=Find(c.when_path);const auto* target=Find(c.target_path);
if(trigger->expected_type&&!Matches(c.when_equals,*trigger->expected_type))return ConfigurationResult<void>::Failure(ConfigurationErrorCode::TypeMismatch,"Constraint trigger value does not match its rule",c.when_path.ToString());
if(c.target_equals&&target->expected_type&&!Matches(*c.target_equals,*target->expected_type))return ConfigurationResult<void>::Failure(ConfigurationErrorCode::TypeMismatch,"Constraint target value does not match its rule",c.target_path.ToString());constraints_.push_back(std::move(c));++revision_;return{};}
ConfigurationResult<void> ConfigurationSchema::AddMigration(ConfigurationSchemaMigration m){if(m.identifier.empty()||m.from_version==0||m.to_version<=m.from_version||m.to_version>contract_version_)return ConfigurationResult<void>::Failure(ConfigurationErrorCode::InvalidArgument,"Invalid schema migration descriptor");if(std::any_of(migrations_.begin(),migrations_.end(),[&](const auto&x){return x.from_version==m.from_version;}))return ConfigurationResult<void>::Failure(ConfigurationErrorCode::Conflict,"Migration source version already registered");migrations_.push_back(std::move(m));++revision_;return{};}
ConfigurationResult<void> ConfigurationSchema::ValidateProductionContract() const {
 auto blank=[](const std::string& value){return value.empty()||std::all_of(value.begin(),value.end(),[](unsigned char ch){return std::isspace(ch)!=0;});};
 for(const auto& rule:rules_){
  const auto path=rule.path.ToString();
  if(!blank(rule.production_exception)) continue;
  if(blank(rule.owner)) return ConfigurationResult<void>::Failure(ConfigurationErrorCode::ValidationFailed,"Production schema rule requires a functional owner or an explicit production_exception",path);
  if(blank(rule.category)) return ConfigurationResult<void>::Failure(ConfigurationErrorCode::ValidationFailed,"Production schema rule requires a category",path);
  if(blank(rule.description)&&blank(rule.documentation)) return ConfigurationResult<void>::Failure(ConfigurationErrorCode::ValidationFailed,"Production schema rule requires description or documentation",path);
 }
 return {};
}
ConfigurationResult<void> ConfigurationSchema::SetRejectUnknownKeys(bool reject){if(reject_unknown_keys_==reject)return{};reject_unknown_keys_=reject;++revision_;return{};}
ConfigurationResult<void> ConfigurationSchema::SetContractVersion(std::uint32_t v,std::uint32_t min){if(!v||!min||min>v||v<contract_version_)return ConfigurationResult<void>::Failure(ConfigurationErrorCode::InvalidArgument,"Invalid or backwards contract version");contract_version_=v;minimum_reader_version_=min;++revision_;return{};}
const ConfigurationRule* ConfigurationSchema::Find(const ConfigurationPath&p)const noexcept{for(const auto&r:rules_)if(r.path==p)return&r;return nullptr;}

namespace {
std::string EscapeJson(const std::string& value) {
 std::ostringstream out; out << '"';
 for (unsigned char ch : value) {
  switch (ch) {
   case '"': out << "\\\""; break;
   case '\\': out << "\\\\"; break;
   case '\b': out << "\\b"; break;
   case '\f': out << "\\f"; break;
   case '\n': out << "\\n"; break;
   case '\r': out << "\\r"; break;
   case '\t': out << "\\t"; break;
   default:
    if (ch < 0x20) out << "\\u" << std::hex << std::setw(4) << std::setfill('0') << static_cast<int>(ch) << std::dec;
    else out << static_cast<char>(ch);
  }
 }
 out << '"'; return out.str();
}
bool AppendJsonValue(std::ostringstream& out,const ConfigurationValue& value) {
 const auto& d=value.Data();
 if(std::holds_alternative<std::monostate>(d)){out<<"null";return true;}
 if(auto p=std::get_if<bool>(&d)){out<<(*p?"true":"false");return true;}
 if(auto p=std::get_if<std::int64_t>(&d)){out<<*p;return true;}
 if(auto p=std::get_if<double>(&d)){if(!std::isfinite(*p))return false;out<<std::setprecision(std::numeric_limits<double>::max_digits10)<<*p;return true;}
 if(auto p=std::get_if<std::string>(&d)){out<<EscapeJson(*p);return true;}
 if(auto p=std::get_if<ConfigurationValue::Array>(&d)){out<<'[';bool first=true;for(const auto& item:*p){if(!first)out<<',';first=false;if(!AppendJsonValue(out,item))return false;}out<<']';return true;}
 if(auto p=std::get_if<ConfigurationValue::Object>(&d)){out<<'{';bool first=true;for(const auto& item:*p){if(!first)out<<',';first=false;out<<EscapeJson(item.first)<<':';if(!AppendJsonValue(out,item.second))return false;}out<<'}';return true;}
 return false;
}
std::string StringArray(const std::vector<std::string>& values){std::ostringstream out;out<<'[';for(std::size_t i=0;i<values.size();++i){if(i)out<<',';out<<EscapeJson(values[i]);}out<<']';return out.str();}
const char* JsonType(const std::string& t){if(t=="bool"||t=="boolean")return "boolean";if(t=="int"||t=="int64")return "integer";if(t=="double"||t=="float")return "number";return t.c_str();}
bool AppendNestedSchema(std::ostringstream& out,const ConfigurationNestedRule& node){
 out<<'{';bool first=true;auto prop=[&](const char* key,const std::string& value){if(!first)out<<',';first=false;out<<EscapeJson(key)<<':'<<value;};
 if(node.expected_type)prop("type",EscapeJson(JsonType(*node.expected_type)));
 if(!node.properties.empty()){
  std::ostringstream properties;properties<<'{';bool fp=true;std::vector<std::string> required;
  for(const auto& entry:node.properties){if(!fp)properties<<',';fp=false;properties<<EscapeJson(entry.first)<<':';if(!AppendNestedSchema(properties,entry.second))return false;if(entry.second.required)required.push_back(entry.first);}
  properties<<'}';prop("properties",properties.str());
  if(!required.empty()){std::ostringstream req;req<<'[';for(std::size_t i=0;i<required.size();++i){if(i)req<<',';req<<EscapeJson(required[i]);}req<<']';prop("required",req.str());}
  prop("additionalProperties",node.reject_unknown_properties?"false":"true");
 }
 if(node.items){std::ostringstream item;if(!AppendNestedSchema(item,*node.items))return false;prop("items",item.str());}
 if(node.unique_items)prop("uniqueItems","true");
 if(node.minimum_items)prop("minItems",std::to_string(*node.minimum_items));
 if(node.maximum_items)prop("maxItems",std::to_string(*node.maximum_items));
 out<<'}';return true;
}
}
std::string ConfigurationSchema::ToJsonSchema() const {
 std::ostringstream out;
 out<<"{\n  \"$schema\": \"https://json-schema.org/draft/2020-12/schema\",\n  \"title\": \"GPlatform Configuration Contract v"<<contract_version_<<"\",\n  \"type\": \"object\",\n  \"additionalProperties\": "<<(reject_unknown_keys_?"false":"true")<<",\n  \"properties\": {";
 for(std::size_t i=0;i<rules_.size();++i){const auto&r=rules_[i];out<<(i?",":"")<<"\n    "<<EscapeJson(r.path.ToString())<<": {";bool field=false;
 auto prop=[&](const std::string& name,const std::string& value){out<<(field?", ":"")<<EscapeJson(name)<<": "<<value;field=true;};
 if(r.expected_type)prop("type",EscapeJson(JsonType(*r.expected_type)));\n if(r.nested){auto nestedRule=*r.nested;nestedRule.expected_type.reset();std::ostringstream nested;if(!AppendNestedSchema(nested,nestedRule))return {};const auto nestedText=nested.str();if(nestedText.size()>2){out<<(field?", ":"")<<nestedText.substr(1,nestedText.size()-2);field=true;}}
 if(!r.allowed_values.empty()){std::ostringstream values;values<<'[';for(std::size_t j=0;j<r.allowed_values.size();++j){if(j)values<<',';if(!AppendJsonValue(values,r.allowed_values[j]))return {}; }values<<']';prop("enum",values.str());}
 if(r.minimum){std::ostringstream number;number<<std::setprecision(std::numeric_limits<double>::max_digits10)<<*r.minimum;prop("minimum",number.str());}if(r.maximum){std::ostringstream number;number<<std::setprecision(std::numeric_limits<double>::max_digits10)<<*r.maximum;prop("maximum",number.str());}
 if(r.minimum_length)prop("minLength",std::to_string(*r.minimum_length));if(r.maximum_length)prop("maxLength",std::to_string(*r.maximum_length));
 if(r.string_pattern)prop("pattern",EscapeJson("^("+*r.string_pattern+")$"));else if(r.format=="email")prop("pattern",EscapeJson("(?=.*@)(?=.*\\.).*"));else if(r.format=="uri")prop("pattern",EscapeJson(".*://.*"));if(!r.format.empty())prop("x-gplatform-format",EscapeJson(r.format));
 if(r.default_value){std::ostringstream value;if(!AppendJsonValue(value,*r.default_value))return {};prop("default",value.str());}
 if(!r.description.empty())prop("description",EscapeJson(r.description));
 if(r.required)prop("x-gplatform-required","true");
 prop("x-gplatform-owner",EscapeJson(r.owner));
 prop("x-gplatform-sensitivity",EscapeJson(r.sensitivity==ConfigurationSensitivity::Public?"public":r.sensitivity==ConfigurationSensitivity::Internal?"internal":r.sensitivity==ConfigurationSensitivity::Confidential?"confidential":"sensitive"));
 prop("x-gplatform-scope",EscapeJson(r.scope==ConfigurationScope::Global?"global":r.scope==ConfigurationScope::Project?"project":r.scope==ConfigurationScope::User?"user":"organization"));
 prop("x-gplatform-mutability",EscapeJson(r.mutability==ConfigurationMutability::Mutable?"mutable":r.mutability==ConfigurationMutability::Immutable?"immutable":"startupOnly"));
 prop("x-gplatform-apply-policy",EscapeJson(r.apply_policy==ConfigurationApplyPolicy::Immediate?"immediate":r.apply_policy==ConfigurationApplyPolicy::ReloadRequired?"reloadRequired":"restartRequired"));
 prop("x-gplatform-contract-version",std::to_string(contract_version_));
 if(!r.applications.empty())prop("x-gplatform-applications",StringArray(r.applications));
 if(!r.environments.empty())prop("x-gplatform-environments",StringArray(r.environments));
 if(!r.platforms.empty())prop("x-gplatform-platforms",StringArray(r.platforms));
 if(!r.features.empty())prop("x-gplatform-features",StringArray(r.features));
 if(!r.documentation.empty())prop("x-gplatform-documentation",EscapeJson(r.documentation));
 if(!r.production_exception.empty())prop("x-gplatform-production-exception",EscapeJson(r.production_exception));
 if(!r.translation_key.empty())prop("x-gplatform-translation-key",EscapeJson(r.translation_key));
 if(!r.category.empty())prop("x-gplatform-category",EscapeJson(r.category));
 if(!r.unit.empty())prop("x-gplatform-unit",EscapeJson(r.unit));
 if(r.deprecated)prop("deprecated","true");
 if(r.replacement_path)prop("x-gplatform-replacement-path",EscapeJson(*r.replacement_path));
 out<<'}';
 }
 out<<"\n  },\n  \"required\": [";bool first=true;for(const auto&r:rules_)if(r.required&&r.applications.empty()&&r.environments.empty()&&r.platforms.empty()&&r.features.empty()&&r.scope==ConfigurationScope::Global){if(!first)out<<',';first=false;out<<EscapeJson(r.path.ToString());}out<<"],\n  \"allOf\": [";
 for(std::size_t i=0;i<constraints_.size();++i){const auto&c=constraints_[i];if(i)out<<',';out<<"{\n    \"if\": {\"properties\": {"<<EscapeJson(c.when_path.ToString())<<": {\"const\": ";if(!AppendJsonValue(out,c.when_equals))return {};out<<"}}, \"required\": ["<<EscapeJson(c.when_path.ToString())<<"]},\n    \"then\": ";
 if(c.kind==ConfigurationConstraintKind::Requires)out<<"{\"required\": ["<<EscapeJson(c.target_path.ToString())<<"]}";
 else if(c.kind==ConfigurationConstraintKind::Forbids)out<<"{\"not\": {\"required\": ["<<EscapeJson(c.target_path.ToString())<<"]}}";
 else {out<<"{\"required\": ["<<EscapeJson(c.target_path.ToString())<<"], \"properties\": {"<<EscapeJson(c.target_path.ToString())<<": ";if(c.kind==ConfigurationConstraintKind::Equals){out<<"{\"const\": ";if(!AppendJsonValue(out,*c.target_equals))return {};out<<"}";}else{out<<"{\"not\": {\"const\": ";if(!AppendJsonValue(out,*c.target_equals))return {};out<<"}}";}out<<"}}";}
 out<<"\n  }";
 }
 out<<"],\n  \"x-gplatform-minimum-reader-version\": "<<minimum_reader_version_<<",\n  \"x-gplatform-migrations\": [";
 for(std::size_t i=0;i<migrations_.size();++i){const auto&m=migrations_[i];if(i)out<<',';out<<"{\"fromVersion\":"<<m.from_version<<",\"toVersion\":"<<m.to_version<<",\"identifier\":"<<EscapeJson(m.identifier)<<",\"description\":"<<EscapeJson(m.description)<<'}';}
 out<<"]\n}\n";
 return out.str();
}
}