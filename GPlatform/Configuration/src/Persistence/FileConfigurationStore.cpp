#include "GPlatform/Configuration/ConfigurationStore.hpp"
#include "GPlatform/Configuration/ConfigurationSerializer.hpp"
#include "GPlatform/Configuration/ConfigurationDeserializer.hpp"
#include <filesystem>
#include <fstream>
namespace GPlatform::Configuration {
namespace {class FileStore final:public ConfigurationStore{
 std::string path_;
public:explicit FileStore(std::string p):path_(std::move(p)){}
 ConfigurationResult<ConfigurationSnapshot> Load()override{std::ifstream f(path_,std::ios::binary);if(!f)return ConfigurationResult<ConfigurationSnapshot>::Failure(ConfigurationErrorCode::Io,"Cannot open configuration file",path_);std::string data((std::istreambuf_iterator<char>(f)),{});ConfigurationDeserializer d;auto parsed=d.Deserialize(data);if(!parsed)return parsed.Error();ConfigurationSnapshot s;s.values=std::move(parsed.Value());return s;}
 ConfigurationResult<void> Save(const ConfigurationSnapshot& s)override{ConfigurationSerializer z;auto data=z.Serialize(s.values);if(!data)return data.Error();auto temp=path_+".tmp";{std::ofstream f(temp,std::ios::binary|std::ios::trunc);if(!f)return ConfigurationResult<void>::Failure(ConfigurationErrorCode::Io,"Cannot create temporary configuration file",temp);f<<data.Value();f.flush();if(!f)return ConfigurationResult<void>::Failure(ConfigurationErrorCode::Io,"Failed writing temporary configuration file",temp);}std::error_code ec;std::filesystem::rename(temp,path_,ec);if(ec){std::filesystem::remove(temp);return ConfigurationResult<void>::Failure(ConfigurationErrorCode::Io,ec.message(),path_);}return{};}
};}
std::shared_ptr<ConfigurationStore> CreateFileConfigurationStore(std::string p){return std::make_shared<FileStore>(std::move(p));}
}
