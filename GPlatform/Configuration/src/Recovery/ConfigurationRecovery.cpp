#include "GPlatform/Configuration/ConfigurationRecovery.hpp"
#include "GPlatform/Configuration/ConfigurationDeserializer.hpp"
#include <fstream>
namespace GPlatform::Configuration {
ConfigurationResult<ConfigurationSnapshot> ConfigurationRecovery::Recover(const std::string& primary,const std::string& backup)const{
 for(const auto& path:{primary,backup}){std::ifstream f(path,std::ios::binary);if(!f)continue;std::string data((std::istreambuf_iterator<char>(f)),{});ConfigurationDeserializer d;auto parsed=d.Deserialize(data);if(parsed){ConfigurationSnapshot s;s.values=std::move(parsed.Value());return s;}}
 return ConfigurationResult<ConfigurationSnapshot>::Failure(ConfigurationErrorCode::Corrupt,"Neither primary nor backup configuration is readable");
}
}

