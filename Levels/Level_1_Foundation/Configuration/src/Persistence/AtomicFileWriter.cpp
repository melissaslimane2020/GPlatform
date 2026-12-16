#include <filesystem>
#include <fstream>
#include <string>
namespace GPlatform::Configuration::Storage {
bool WriteAtomically(const std::filesystem::path& target,const std::string& bytes,std::string* error){
 auto temp=target;temp += ".tmp";{std::ofstream out(temp,std::ios::binary|std::ios::trunc);if(!out){if(error)*error="cannot open temporary file";return false;}out.write(bytes.data(),static_cast<std::streamsize>(bytes.size()));out.flush();if(!out){if(error)*error="write failed";return false;}}
 std::error_code ec;std::filesystem::rename(temp,target,ec);if(ec){std::filesystem::remove(temp);if(error)*error=ec.message();return false;}return true;
}
}

