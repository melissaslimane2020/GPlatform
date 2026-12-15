#include "GPlatform/Configuration/ConfigurationPath.hpp"
#include <cctype>
namespace GPlatform::Configuration {
ConfigurationResult<ConfigurationPath> ConfigurationPath::Parse(std::string_view s){
 if(s.empty())return ConfigurationResult<ConfigurationPath>::Failure(ConfigurationErrorCode::InvalidPath,"Path is empty");
 std::vector<std::string> parts;std::string part;
 for(unsigned char c:s){if(c=='.'){if(part.empty())return ConfigurationResult<ConfigurationPath>::Failure(ConfigurationErrorCode::InvalidPath,"Path contains an empty segment");parts.push_back(std::move(part));part.clear();}else if(std::isalnum(c)||c=='_'||c=='-')part.push_back(static_cast<char>(c));else return ConfigurationResult<ConfigurationPath>::Failure(ConfigurationErrorCode::InvalidPath,"Path contains an unsupported character");}
 if(part.empty())return ConfigurationResult<ConfigurationPath>::Failure(ConfigurationErrorCode::InvalidPath,"Path ends with a separator");parts.push_back(std::move(part));return ConfigurationPath(std::move(parts));
}
std::string ConfigurationPath::ToString()const{std::string out;for(const auto& p:segments_){if(!out.empty())out+='.';out+=p;}return out;}
ConfigurationPath ConfigurationPath::Child(std::string s)const{auto copy=segments_;copy.push_back(std::move(s));return ConfigurationPath(std::move(copy));}
}
