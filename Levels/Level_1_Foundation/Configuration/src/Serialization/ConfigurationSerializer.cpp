#include "GPlatform/Configuration/ConfigurationSerializer.hpp"
#include "GPlatform/Configuration/ConfigurationDeserializer.hpp"
#include <iomanip>
#include <sstream>
#include <type_traits>
namespace GPlatform::Configuration {
namespace {
std::string Escape(const std::string& s){std::ostringstream o;for(unsigned char c:s){if(c=='\\'||c=='='||c=='\n'||c=='\r')o<<'\\'<<std::hex<<std::setw(2)<<std::setfill('0')<<int(c)<<std::dec;else o<<char(c);}return o.str();}
std::string Unescape(const std::string& s){std::string o;for(std::size_t i=0;i<s.size();++i){if(s[i]=='\\'&&i+2<s.size()){try{o.push_back(static_cast<char>(std::stoi(s.substr(i+1,2),nullptr,16)));i+=2;}catch(...){o.push_back(s[i]);}}else o.push_back(s[i]);}return o;}
std::string Encode(const ConfigurationValue& v){if(auto p=std::get_if<std::string>(&v.Data()))return "s:"+Escape(*p);if(auto p=std::get_if<bool>(&v.Data()))return *p?"b:true":"b:false";if(auto p=std::get_if<std::int64_t>(&v.Data()))return "i:"+std::to_string(*p);if(auto p=std::get_if<double>(&v.Data()))return "d:"+std::to_string(*p);if(v.IsNull())return "n:";return "x:"+v.ToString();}
}
ConfigurationResult<std::string> ConfigurationSerializer::Serialize(const ConfigurationValue::Object& values)const{std::ostringstream o;o<<"# GPlatform Configuration v1\n";for(const auto& [k,v]:values)o<<Escape(k)<<'='<<Encode(v)<<'\n';return o.str();}
ConfigurationResult<ConfigurationValue::Object> ConfigurationDeserializer::Deserialize(std::string_view data)const{
 ConfigurationValue::Object out;std::size_t pos=0;while(pos<data.size()){auto end=data.find('\n',pos);if(end==std::string_view::npos)end=data.size();auto line=data.substr(pos,end-pos);pos=end+1;if(line.empty()||line[0]=='#')continue;auto eq=line.find('=');if(eq==line.npos)return ConfigurationResult<ConfigurationValue::Object>::Failure(ConfigurationErrorCode::Parse,"Missing '=' in configuration line");std::string key=Unescape(std::string(line.substr(0,eq)));std::string val(line.substr(eq+1));if(val.rfind("s:",0)==0)out.emplace(std::move(key),ConfigurationValue(Unescape(val.substr(2))));else if(val=="b:true")out.emplace(std::move(key),true);else if(val=="b:false")out.emplace(std::move(key),false);else if(val.rfind("i:",0)==0){try{out.emplace(std::move(key),static_cast<std::int64_t>(std::stoll(val.substr(2))));}catch(...){return ConfigurationResult<ConfigurationValue::Object>::Failure(ConfigurationErrorCode::Parse,"Invalid integer");}}else if(val.rfind("d:",0)==0){try{out.emplace(std::move(key),std::stod(val.substr(2)));}catch(...){return ConfigurationResult<ConfigurationValue::Object>::Failure(ConfigurationErrorCode::Parse,"Invalid number");}}else if(val=="n:")out.emplace(std::move(key),ConfigurationValue{});else return ConfigurationResult<ConfigurationValue::Object>::Failure(ConfigurationErrorCode::Unsupported,"Unsupported serialized value");}
 return out;
}
}
