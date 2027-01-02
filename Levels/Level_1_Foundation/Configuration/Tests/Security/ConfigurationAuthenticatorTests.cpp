#include "GPlatform/Configuration/ConfigurationAuthenticator.hpp"
#include "GPlatform/Configuration/ConfigurationStore.hpp"
#include "../../src/Persistence/AuthenticatedStoreCapability.hpp"
#include "GPlatform/Configuration/PlatformPaths.hpp"
#include <fstream>
#include <iterator>
#include <cassert>
#include <filesystem>
#include <iostream>
using namespace GPlatform::Configuration;
class SelfAttestingStore final : public ConfigurationStore, public AuthenticatedConfigurationStoreCapability {
public:
 ConfigurationResult<ConfigurationSnapshot> Load() override { return ConfigurationSnapshot{}; }
 ConfigurationResult<void> Save(const ConfigurationSnapshot&) override { return {}; }
 bool RequiresAuthenticatedIntegrity() const noexcept override { return true; }
 bool SupportsAuthenticatedIntegrity() const noexcept override { return true; }
 std::shared_ptr<const AuthenticatedStoreToken> AuthenticatedToken() const noexcept override { return nullptr; }
};
class TokenLaunderingStore final : public ConfigurationStore, public AuthenticatedConfigurationStoreCapability {
 std::shared_ptr<const AuthenticatedStoreToken> token_;
public:
 explicit TokenLaunderingStore(std::shared_ptr<const AuthenticatedStoreToken> token) : token_(std::move(token)) {}
 ConfigurationResult<ConfigurationSnapshot> Load() override { return ConfigurationSnapshot{}; }
 ConfigurationResult<void> Save(const ConfigurationSnapshot&) override { return {}; }
 std::shared_ptr<const AuthenticatedStoreToken> AuthenticatedToken() const noexcept override { return token_; }
};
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
 SelfAttestingStore selfAttesting;
 assert(selfAttesting.SupportsAuthenticatedIntegrity());
 assert(!IsTrustedAuthenticatedConfigurationStore(&selfAttesting));
 assert(Integrity::HmacSha256Hex("key","The quick brown fox jumps over the lazy dog")=="f7bc83f430538424b13298e6aa6fb143ef4d59a14946175997479dbc2d1a3cd8");
 const auto testDirectory=std::filesystem::temp_directory_path()/"gplatform-authenticator-test";
 std::error_code ec;std::filesystem::remove_all(testDirectory,ec);
 assert(Platform::PreparePrivateDirectory(testDirectory));
 const auto path=testDirectory/"gplatform_integrity_auth.key";
 std::filesystem::remove(path,ec);std::filesystem::remove(path.string()+".tmp",ec);
 auto authenticator=std::make_shared<ConfigurationAuthenticator>(path.string(),std::make_shared<TestProtector>());
 assert(authenticator->Initialize());auto tag=authenticator->Sign(2,"tenant=acme;schema=7","renderer.backend=vulkan");assert(tag);
 assert(authenticator->Verify(2,"tenant=acme;schema=7","renderer.backend=vulkan",tag.Value()));
 auto reopened=std::make_shared<ConfigurationAuthenticator>(path.string(),std::make_shared<TestProtector>());
 assert(reopened->Initialize());assert(reopened->Verify(2,"tenant=acme;schema=7","renderer.backend=vulkan",tag.Value()));
 assert(!authenticator->Verify(2,"tenant=acme;schema=7","renderer.backend=software",tag.Value()));
 assert(!authenticator->Verify(2,"tenant=other;schema=7","renderer.backend=vulkan",tag.Value()));
 assert(!authenticator->Verify(3,"tenant=acme;schema=7","renderer.backend=vulkan",tag.Value()));
 const auto snapshotPath=testDirectory/"gplatform_authenticated_snapshot.gpc";
 std::filesystem::remove(snapshotPath,ec);std::filesystem::remove(snapshotPath.string()+".bak",ec);
 auto fileStore=CreateFileConfigurationStore(snapshotPath.string(),{},std::make_shared<TestProtector>(),authenticator);
 assert(IsTrustedAuthenticatedConfigurationStore(fileStore.get()));
 const auto* fileCapability=dynamic_cast<const AuthenticatedConfigurationStoreCapability*>(fileStore.get());
 assert(fileCapability);
 TokenLaunderingStore laundering(fileCapability->AuthenticatedToken());
 assert(!IsTrustedAuthenticatedConfigurationStore(&laundering));
 ConfigurationSnapshot snapshot;snapshot.revision=1;snapshot.format_version=1;snapshot.values.emplace("renderer.backend","vulkan");
 auto initialSave=fileStore->Save(snapshot);
 if(!initialSave)std::cerr<<"Initial authenticated snapshot save failed: "<<initialSave.Error().message<<" ["<<initialSave.Error().path<<"]\\n";
 assert(initialSave);auto loaded=fileStore->Load();assert(loaded&&loaded.Value().values.at("renderer.backend")==ConfigurationValue("vulkan"));
 snapshot.revision=2;snapshot.values["renderer.backend"]="software";
 auto secondSave=fileStore->Save(snapshot);
 if(!secondSave)std::cerr<<"Second authenticated snapshot save failed: "<<secondSave.Error().message<<" ["<<secondSave.Error().path<<"]\\n";
 assert(secondSave);
 auto primaryLoad=fileStore->Load();assert(primaryLoad&&primaryLoad.Value().revision==2);
 std::filesystem::remove(snapshotPath,ec);
 auto backupLoad=fileStore->Load();assert(backupLoad&&backupLoad.Value().revision==1&&backupLoad.Value().values.at("renderer.backend")==ConfigurationValue("vulkan"));
 assert(fileStore->Save(snapshot));
 std::ifstream input(snapshotPath,std::ios::binary);std::string bytes((std::istreambuf_iterator<char>(input)),std::istreambuf_iterator<char>());input.close();
 const std::string authMarker="\nGPCS3-AUTH-HMAC-SHA256-V1=";const std::string shaMarker="\nGPCS3-INTEGRITY-SHA256-V1=";
 const auto authAt=bytes.rfind(authMarker);assert(authAt!=std::string::npos);const auto originalTag=bytes.substr(authAt+authMarker.size());
 std::string payload=bytes.substr(0,authAt);const auto shaAt=payload.rfind(shaMarker);assert(shaAt!=std::string::npos);
 const auto prefix=payload.substr(0,shaAt);auto changed=prefix;const auto valueAt=changed.find("software");assert(valueAt!=std::string::npos);changed.replace(valueAt,8,"tampered");
 const std::string forged=changed+shaMarker+Integrity::Sha256Hex(changed)+authMarker+originalTag;
 std::filesystem::remove(snapshotPath.string()+".bak",ec);
 {std::ofstream output(snapshotPath,std::ios::binary|std::ios::trunc);output.write(forged.data(),static_cast<std::streamsize>(forged.size()));}
 assert(!fileStore->Load());
 auto unauthenticatedStore=CreateFileConfigurationStore(snapshotPath.string(),{},std::make_shared<TestProtector>());
 assert(!IsTrustedAuthenticatedConfigurationStore(unauthenticatedStore.get()));
 assert(!unauthenticatedStore->Load());
 std::filesystem::remove(snapshotPath,ec);std::filesystem::remove(snapshotPath.string()+".bak",ec);
 std::filesystem::remove(path,ec);return 0;
}
