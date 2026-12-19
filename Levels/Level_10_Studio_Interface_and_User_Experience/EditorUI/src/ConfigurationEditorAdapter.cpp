#include "GPlatform/Editor/ConfigurationEditorAdapter.hpp"
#include <algorithm>
#include <cctype>

namespace GPlatform::Editor {
namespace {
std::string Lower(std::string value){std::transform(value.begin(),value.end(),value.begin(),[](unsigned char c){return static_cast<char>(std::tolower(c));});return value;}
}
GPlatform::Configuration::ConfigurationResult<std::vector<ConfigurationEditorEntry>>
ConfigurationEditorAdapter::Search(std::string filter) const {
    auto rules=service_.ListAuthorizedRules(principal_);if(!rules)return rules.Error();
    const auto needle=Lower(std::move(filter));std::vector<ConfigurationEditorEntry> entries;
    for(const auto& rule:rules.Value()){
        ConfigurationEditorEntry entry;entry.path=rule.path.ToString();entry.category=rule.category;
        entry.owner=rule.owner;entry.description=rule.description;
        entry.type=rule.expected_type.value_or("any");entry.sensitivity=rule.sensitivity;
        entry.mutability=rule.mutability;entry.apply_policy=rule.apply_policy;entry.deprecated=rule.deprecated;
        const auto haystack=Lower(entry.path+" "+entry.category+" "+entry.owner+" "+entry.description);
        if(needle.empty()||haystack.find(needle)!=std::string::npos)entries.push_back(std::move(entry));
    }
    return entries;
}
GPlatform::Configuration::ConfigurationResult<GPlatform::Configuration::ConfigurationValue>
ConfigurationEditorAdapter::Read(const GPlatform::Configuration::ConfigurationPath& path) const {
    return service_.GetAuthorized(path,principal_);
}
GPlatform::Configuration::ConfigurationResult<void> ConfigurationEditorAdapter::Write(
    const GPlatform::Configuration::ConfigurationPath& path,GPlatform::Configuration::ConfigurationValue value) {
    auto rules=service_.ListAuthorizedRules(principal_);if(!rules)return rules.Error();
    const auto found=std::find_if(rules.Value().begin(),rules.Value().end(),[&](const auto& rule){return rule.path==path;});
    if(found==rules.Value().end())return GPlatform::Configuration::ConfigurationResult<void>::Failure(
        GPlatform::Configuration::ConfigurationErrorCode::NotFound,"Configuration entry is not visible to this principal",path.ToString());
    if(found->sensitivity==GPlatform::Configuration::ConfigurationSensitivity::Sensitive||found->sensitivity==GPlatform::Configuration::ConfigurationSensitivity::Confidential)
        return service_.SetSecret(path,std::move(value),principal_);
    return service_.Set(path,std::move(value),principal_);
}
GPlatform::Configuration::ConfigurationResult<GPlatform::Configuration::ConfigurationSecretValue>
ConfigurationEditorAdapter::RevealSecret(const GPlatform::Configuration::ConfigurationPath& path) const {
    return service_.GetSecret(path,principal_);
}
GPlatform::Configuration::ConfigurationResult<GPlatform::Configuration::ConfigurationProfileStore::ImportPreview>
ConfigurationEditorAdapter::PreviewImport(const std::filesystem::path& file,std::string profileName,
    GPlatform::Configuration::ConfigurationScope scope) {
    return service_.PreviewProfileImport(file,std::move(profileName),principal_,scope);
}
GPlatform::Configuration::ConfigurationResult<void> ConfigurationEditorAdapter::CommitImport(
    const std::string& previewId,std::uint64_t expectedRevision) {
    return service_.CommitProfileImport(previewId,expectedRevision,principal_);
}
GPlatform::Configuration::ConfigurationResult<std::vector<GPlatform::Configuration::ConfigurationAuditEvent>>
ConfigurationEditorAdapter::Audit(std::uint64_t from,std::uint64_t to,std::size_t limit) const {
    return service_.QueryAudit(principal_,from,to,limit);
}
} // namespace GPlatform::Editor
