#pragma once
#include "ConfigurationPath.hpp"
#include "ConfigurationValue.hpp"
#include <cstdint>
#include <optional>
#include <string>
#include <vector>
#include <map>
#include <memory>
namespace GPlatform::Configuration {
enum class ConfigurationSensitivity { Public, Internal, Confidential, Sensitive };
enum class ConfigurationScope { Global, Project, User, Organization };
enum class ConfigurationMutability { Mutable, Immutable, StartupOnly };
enum class ConfigurationApplyPolicy { Immediate, ReloadRequired, RestartRequired };
enum class ConfigurationConstraintKind { Requires, Forbids, Equals, NotEquals };
struct ConfigurationNestedRule {
 std::optional<std::string> expected_type;
 bool required{false};
 bool reject_unknown_properties{true};
 bool unique_items{false};
 std::optional<std::size_t> minimum_items, maximum_items;
 std::map<std::string, ConfigurationNestedRule, std::less<>> properties;
 std::shared_ptr<ConfigurationNestedRule> items;
};
struct ConfigurationRule {
 ConfigurationPath path; std::optional<std::string> expected_type; std::optional<ConfigurationValue> default_value;
 bool required{false}; std::optional<double> minimum, maximum; ConfigurationSensitivity sensitivity{ConfigurationSensitivity::Public};
 std::vector<ConfigurationValue> allowed_values; std::optional<std::size_t> minimum_length, maximum_length;
 std::optional<std::string> string_pattern; std::string format;
 std::vector<std::string> applications, environments, platforms, features;
 ConfigurationScope scope{ConfigurationScope::Global}; ConfigurationMutability mutability{ConfigurationMutability::Mutable};
 ConfigurationApplyPolicy apply_policy{ConfigurationApplyPolicy::Immediate};
 std::string owner, description, documentation, translation_key, category, unit;
 std::string production_exception;
 std::shared_ptr<ConfigurationNestedRule> nested;
 std::size_t maximum_nesting_depth{16};
 bool deprecated{false}; std::optional<std::string> replacement_path;
};
struct ConfigurationConstraint {
 ConfigurationPath when_path; ConfigurationValue when_equals; ConfigurationPath target_path;
 std::optional<ConfigurationValue> target_equals; ConfigurationConstraintKind kind{ConfigurationConstraintKind::Requires}; std::string message;
};
struct ConfigurationSchemaMigration { std::uint32_t from_version{0}, to_version{0}; std::string identifier, description; };
class ConfigurationSchema {
 std::vector<ConfigurationRule> rules_; std::vector<ConfigurationConstraint> constraints_;
 std::vector<ConfigurationSchemaMigration> migrations_; std::uint64_t revision_{0};
 std::uint32_t contract_version_{1}, minimum_reader_version_{1};
 bool reject_unknown_keys_{false};
public:
 ConfigurationResult<void> AddRule(ConfigurationRule);
 ConfigurationResult<void> AddConstraint(ConfigurationConstraint);
 ConfigurationResult<void> AddMigration(ConfigurationSchemaMigration);
 ConfigurationResult<void> SetContractVersion(std::uint32_t,std::uint32_t);
 ConfigurationResult<void> SetRejectUnknownKeys(bool);
 ConfigurationResult<void> ValidateProductionContract() const;
 bool RejectUnknownKeys()const noexcept{return reject_unknown_keys_;}
 const std::vector<ConfigurationRule>& Rules()const noexcept{return rules_;}
 const std::vector<ConfigurationConstraint>& Constraints()const noexcept{return constraints_;}
 const std::vector<ConfigurationSchemaMigration>& Migrations()const noexcept{return migrations_;}
 std::uint64_t Revision()const noexcept{return revision_;}
 std::uint32_t ContractVersion()const noexcept{return contract_version_;}
 std::uint32_t MinimumReaderVersion()const noexcept{return minimum_reader_version_;}
 const ConfigurationRule* Find(const ConfigurationPath&)const noexcept;
 std::string ToJsonSchema() const;
};
}