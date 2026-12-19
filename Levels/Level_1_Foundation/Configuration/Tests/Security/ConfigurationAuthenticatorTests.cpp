#include "GPlatform/Configuration/ConfigurationAuthenticator.hpp"
#include <cassert>
#include <filesystem>
using namespace GPlatform::Configuration;
class TestProtector final:public ConfigurationSecretProtector {
public:
 ConfigurationResult<std::string> Protect(const std::string& value) override {
  static constexpr char hex[]="0123456789abcdef";std::string out="wrapped:";
  for(unsigned char c:value){const auto v=static_cast<unsigned char>(c^0x5au);out.push_back(hex[v>>4]);out.push_back(hex[v&15]);}
  return out;
 }
 ConfigurationResult<std::string> Unprotect(const std::string& value) override {
  if(value.rfind("wrapped:",0)!=0)return ConfigurationResult<std::string>::Failure(ConfigurationErrorCode::Security,"bad wrapper");
  std::string out;const auto hex=value.substr(8);if(hex.size()%2)return ConfigurationResult<std::string>::Failure(ConfigurationErrorCode::Corrupt,"bad hex");
  auto digit=[](char c)->int{if(c>='0'&&c<='9')return c-'0';if(c>='a'&&c<='f')return c-'a'+10;return -1;};
  for(std::size_t i=0;i<hex.size();i+=2){int a=digit(hex[i]),b=digit(hex[i+1]);if(a<0||b<0)return ConfigurationResult<std::string>::Failure(ConfigurationErrorCode::Corrupt,"bad hex");out.push_back(static_cast<char>(((a<<4)|b)^0x5a));}
  return out;
 }
};
int main(){
 assert(Integrity::HmacSha256Hex("key","The quick brown fox jumps over the lazy dog")=="f7bc83f430538424b13298e6aa6fb143ef4d59a14946175997479dbc2d1a3cd8");
 const auto path=std::filesystem::temp_directory_path()/"gplatform_integrity_auth.key";
 std::error_code ec;std::filesystem::remove(path,ec);std::filesystem::remove(path.string()+".tmp",ec);
 auto authenticator=std::make_shared<ConfigurationAuthenticator>(path.string(),std::make_shared<TestProtector>());
 assert(authenticator->Initialize());auto tag=authenticator->Sign(2,"tenant=acme;schema=7","renderer.backend=vulkan");assert(tag);
 assert(authenticator->Verify(2,"tenant=acme;schema=7","renderer.backend=vulkan",tag.Value()));
 assert(!authenticator->Verify(2,"tenant=acme;schema=7","renderer.backend=software",tag.Value()));
 assert(!authenticator->Verify(2,"tenant=other;schema=7","renderer.backend=vulkan",tag.Value()));
 assert(!authenticator->Verify(3,"tenant=acme;schema=7","renderer.backend=vulkan",tag.Value()));
 std::filesystem::remove(path,ec);return 0;
}
