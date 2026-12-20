#pragma once
#include "ConfigurationContext.hpp"
#include "ConfigurationProfile.hpp"
#include "ConfigurationResult.hpp"
#include "ConfigurationSchema.hpp"
#include "ConfigurationStore.hpp"
#include <cstdint>
#include <filesystem>
#include <functional>
#include <memory>
#include <string>
#include <vector>
namespace GPlatform::Configuration {
class ConfigurationProfileStore {
public:
 struct Change { std::string key; bool before_exists{false}; bool after_exists{false}; ConfigurationValue before; ConfigurationValue after; };
 struct ImportPreview { std::string preview_id; std::uint64_t base_revision{0}; ConfigurationProfile profile; std::vector<Change> changes; std::vector<std::string> warnings; };
 using Migration=std::function<ConfigurationResult<void>(ConfigurationProfile&)>;
private:
 class Impl;
 std::unique_ptr<Impl> impl_;
public:
 explicit ConfigurationProfileStore(std::shared_ptr<ConfigurationStore> store);
 ~ConfigurationProfileStore();
 ConfigurationProfileStore(const ConfigurationProfileStore&)=delete;
 ConfigurationProfileStore& operator=(const ConfigurationProfileStore&)=delete;
 ConfigurationResult<void> SetCurrentFormatVersion(std::uint32_t);
 ConfigurationResult<void> RegisterMigration(std::uint32_t,Migration);
 ConfigurationResult<void> Load(const ConfigurationSchema&,const ConfigurationContext& = {});
 ConfigurationResult<void> Put(ConfigurationProfile,const ConfigurationSchema&,const ConfigurationContext& = {});
 ConfigurationResult<void> Erase(const std::string&,const ConfigurationSchema&,const ConfigurationContext& = {});
 ConfigurationResult<ConfigurationValue::Object> Resolve(const std::string&,const ConfigurationSchema&,const ConfigurationContext& = {})const;
 ConfigurationResult<std::vector<Change>> Compare(const std::string&,const std::string&,const ConfigurationSchema&,const ConfigurationContext& = {})const;
 ConfigurationResult<std::string> Export(const std::string&)const;
 ConfigurationResult<void> Import(const std::string&,const ConfigurationSchema&,const ConfigurationContext& = {});
 ConfigurationResult<ImportPreview> PreviewLegacyFile(const std::filesystem::path&,std::string,const ConfigurationSchema&,
  const ConfigurationContext& = {},ConfigurationScope = ConfigurationScope::Global,std::string owner = {});
 ConfigurationResult<void> CommitImportPreview(const std::string&,std::uint64_t,const ConfigurationSchema&,const ConfigurationContext& = {});
 ConfigurationResult<void> ImportLegacyFile(const std::filesystem::path&,std::string,const ConfigurationSchema&,
  const ConfigurationContext& = {},ConfigurationScope = ConfigurationScope::Global,std::string owner = {});
 ConfigurationResult<ConfigurationProfile> Find(const std::string&)const;
 std::uint64_t Revision()const;
 std::vector<std::string> Names()const;
};
}
