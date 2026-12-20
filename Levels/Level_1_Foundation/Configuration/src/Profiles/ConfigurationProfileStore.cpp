#include "GPlatform/Configuration/ConfigurationProfileStore.hpp"
#include "GPlatform/Configuration/ConfigurationDeserializer.hpp"
#include "GPlatform/Configuration/ConfigurationSecretValue.hpp"
#include "GPlatform/Configuration/ConfigurationSerializer.hpp"
#include "GPlatform/Configuration/ConfigurationValidator.hpp"
#include <charconv>
#include <cmath>
#include <fstream>
#include <limits>
#include <map>
#include <mutex>
#include <set>
#include <string_view>
#include <utility>
namespace GPlatform::Configuration {
class ConfigurationProfileStore::Impl {
    using Change = ConfigurationProfileStore::Change;
    using ImportPreview = ConfigurationProfileStore::ImportPreview;
    using Migration = ConfigurationProfileStore::Migration;
    mutable std::mutex mutex_;
    std::shared_ptr<ConfigurationStore> store_;
    std::map<std::string, ConfigurationProfile, std::less<>> profiles_;
    std::uint64_t revision_{0};
    std::uint32_t current_format_version_{1};
    std::map<std::uint32_t, Migration> migrations_;
    std::map<std::string, ImportPreview, std::less<>> pending_imports_;
    std::uint64_t next_preview_id_{1};

    static void WipeProfile(ConfigurationProfile& profile) noexcept {
        for(auto& [key,value]:profile.values){(void)key;ConfigurationSecretValue::SecureErase(value);}
        profile.values.clear();
    }
    template<class ProfileMap>
    struct ProfileMapWiper {
        ProfileMap& profiles;
        ~ProfileMapWiper(){for(auto& item:profiles)WipeProfile(item.second);}
    };
    static void WipeImportPreview(ImportPreview& preview) noexcept {
        WipeProfile(preview.profile);
        for(auto& change:preview.changes){
            ConfigurationSecretValue::SecureErase(change.before);
            ConfigurationSecretValue::SecureErase(change.after);
        }
        preview.changes.clear();
    }

    static ConfigurationValue::Object Encode(const ConfigurationProfile& profile) {
        ConfigurationValue::Object record;
        record.emplace("name", profile.name);
        record.emplace("format_version", static_cast<std::int64_t>(profile.format_version));
        record.emplace("schema_contract_version", static_cast<std::int64_t>(profile.schema_contract_version));
        record.emplace("minimum_reader_version", static_cast<std::int64_t>(profile.minimum_reader_version));
        record.emplace("scope", static_cast<std::int64_t>(profile.scope));
        record.emplace("scope_id", profile.scope_id);
        record.emplace("source", profile.source);
        record.emplace("owner", profile.owner);
        record.emplace("description", profile.description);
        ConfigurationValue::Array parents;
        for (const auto& parent : profile.parents) parents.emplace_back(parent);
        record.emplace("parents", std::move(parents));
        record.emplace("values", profile.values);
        return record;
    }

    static ConfigurationResult<ConfigurationProfile> Decode(
        const std::string& key, const ConfigurationValue& encoded) {
        const auto* object = std::get_if<ConfigurationValue::Object>(&encoded.Data());
        if (!object) return ConfigurationResult<ConfigurationProfile>::Failure(
            ConfigurationErrorCode::Corrupt, "Profile record must be an object", key);
        static const std::set<std::string, std::less<>> allowedFields{
            "name", "format_version", "schema_contract_version", "minimum_reader_version",
            "scope", "scope_id", "source", "owner", "description", "parents", "values"};
        if (object->size() != allowedFields.size())
            return ConfigurationResult<ConfigurationProfile>::Failure(
                ConfigurationErrorCode::Corrupt, "Profile record has missing or unknown fields", key);
        for (const auto& [field, value] : *object) {
            (void)value;
            if (!allowedFields.contains(field))
                return ConfigurationResult<ConfigurationProfile>::Failure(
                    ConfigurationErrorCode::Corrupt, "Profile record contains an unknown field", field);
        }
        const auto stringField = [&](const char* name, std::string& output, bool required = false) -> bool {
            const auto it = object->find(name);
            if (it == object->end()) return !required;
            const auto* value = std::get_if<std::string>(&it->second.Data());
            if (!value) return false;
            output = *value;
            return true;
        };
        const auto integerField = [&](const char* name, std::uint32_t& output) -> bool {
            const auto it = object->find(name);
            if (it == object->end()) return false;
            const auto* value = std::get_if<std::int64_t>(&it->second.Data());
            if (!value || *value < 1 || static_cast<std::uint64_t>(*value) >
                std::numeric_limits<std::uint32_t>::max()) return false;
            output = static_cast<std::uint32_t>(*value);
            return true;
        };

        ConfigurationProfile profile;
        if (!stringField("name", profile.name, true) || (key != "import" && profile.name != key) ||
            !integerField("format_version", profile.format_version) ||
            !integerField("schema_contract_version", profile.schema_contract_version) ||
            !integerField("minimum_reader_version", profile.minimum_reader_version) ||
            !stringField("source", profile.source, true) ||
            !stringField("scope_id", profile.scope_id) ||
            !stringField("owner", profile.owner) ||
            !stringField("description", profile.description)) {
            return ConfigurationResult<ConfigurationProfile>::Failure(
                ConfigurationErrorCode::Corrupt, "Profile metadata is missing, mistyped or inconsistent", key);
        }
        const auto scope = object->find("scope");
        const auto* scopeValue = scope == object->end() ? nullptr :
            std::get_if<std::int64_t>(&scope->second.Data());
        if (!scopeValue || *scopeValue < 0 ||
            *scopeValue > static_cast<std::int64_t>(ConfigurationScope::Organization)) {
            return ConfigurationResult<ConfigurationProfile>::Failure(
                ConfigurationErrorCode::Corrupt, "Profile scope is invalid", key);
        }
        profile.scope = static_cast<ConfigurationScope>(*scopeValue);

        const auto parents = object->find("parents");
        const auto* parentArray = parents == object->end() ? nullptr :
            std::get_if<ConfigurationValue::Array>(&parents->second.Data());
        if (!parentArray) return ConfigurationResult<ConfigurationProfile>::Failure(
            ConfigurationErrorCode::Corrupt, "Profile parent list is invalid", key);
        std::set<std::string, std::less<>> uniqueParents;
        for (const auto& item : *parentArray) {
            const auto* parent = std::get_if<std::string>(&item.Data());
            if (!parent || parent->empty() || *parent == key || !uniqueParents.insert(*parent).second)
                return ConfigurationResult<ConfigurationProfile>::Failure(
                    ConfigurationErrorCode::Corrupt, "Profile parent list contains an invalid or duplicate entry", key);
            profile.parents.push_back(*parent);
        }
        const auto values = object->find("values");
        const auto* typedValues = values == object->end() ? nullptr :
            std::get_if<ConfigurationValue::Object>(&values->second.Data());
        if (!typedValues) return ConfigurationResult<ConfigurationProfile>::Failure(
            ConfigurationErrorCode::Corrupt, "Profile values must be a typed object", key);
        profile.values = *typedValues;
        if (profile.name.empty() || profile.source.empty())
            return ConfigurationResult<ConfigurationProfile>::Failure(
                ConfigurationErrorCode::Corrupt, "Profile identity and source must not be empty", key);
        return profile;
    }

    static ConfigurationResult<ConfigurationValue::Object> ResolveRecursive(
        const std::string& name,
        const std::map<std::string, ConfigurationProfile, std::less<>>& profiles,
        std::set<std::string, std::less<>>& visiting,
        std::set<std::string, std::less<>>& completed) {
        const auto found = profiles.find(name);
        if (found == profiles.end()) return ConfigurationResult<ConfigurationValue::Object>::Failure(
            ConfigurationErrorCode::NotFound, "Parent profile does not exist", name);
        if (visiting.size() >= 256) return ConfigurationResult<ConfigurationValue::Object>::Failure(
            ConfigurationErrorCode::ValidationFailed, "Profile inheritance depth exceeds the safety limit", name);
        if (visiting.contains(name)) return ConfigurationResult<ConfigurationValue::Object>::Failure(
            ConfigurationErrorCode::ValidationFailed, "Profile inheritance cycle detected", name);
        visiting.insert(name);
        ConfigurationValue::Object merged;
        std::set<std::string, std::less<>> inheritedConflicts;
        for (const auto& parent : found->second.parents) {
            auto inherited = ResolveRecursive(parent, profiles, visiting, completed);
            if (!inherited) return inherited.Error();
            for (const auto& [key, value] : inherited.Value()) {
                const auto existing = merged.find(key);
                if (existing != merged.end() && !(existing->second == value))
                    inheritedConflicts.insert(key);
                else
                    merged.insert_or_assign(key, value);
            }
        }
        for (const auto& key : inheritedConflicts) {
            if (!found->second.values.contains(key))
                return ConfigurationResult<ConfigurationValue::Object>::Failure(
                    ConfigurationErrorCode::Conflict,
                    "Conflicting inherited values require an explicit override in the child profile", key);
        }
        for (const auto& [key, value] : found->second.values)
            merged.insert_or_assign(key, value);
        visiting.erase(name);
        completed.insert(name);
        return merged;
    }

    static ConfigurationResult<void> ValidateResolvedValues(
        const ConfigurationValue::Object& values, const ConfigurationSchema& schema,
        const ConfigurationContext& context) {
        if (!schema.RejectUnknownKeys())
            return ConfigurationResult<void>::Failure(
                ConfigurationErrorCode::ValidationFailed,
                "Persistent profile operations require a closed configuration schema");
        ConfigurationValue::Object complete;
        for (const auto& rule : schema.Rules())
            if (rule.default_value)
                complete.insert_or_assign(rule.path.ToString(), *rule.default_value);
        for (const auto& [key, value] : values)
            complete.insert_or_assign(key, value);
        for (const auto& [key, value] : values) {
            (void)value;
            const auto parsed = ConfigurationPath::Parse(key);
            const auto* rule = parsed ? schema.Find(parsed.Value()) : nullptr;
            if (rule && (rule->sensitivity == ConfigurationSensitivity::Sensitive ||
                         rule->sensitivity == ConfigurationSensitivity::Confidential))
                return ConfigurationResult<void>::Failure(
                    ConfigurationErrorCode::Security,
                    "Secrets cannot be stored in exportable configuration profiles", key);
        }
        ConfigurationValidator validator;
        return validator.Validate(complete, schema, context);
    }

    ConfigurationResult<void> ValidateCandidate(
        const std::map<std::string, ConfigurationProfile, std::less<>>& candidate,
        const ConfigurationSchema& schema, const ConfigurationContext& context) const {
        if (!schema.RejectUnknownKeys())
            return ConfigurationResult<void>::Failure(
                ConfigurationErrorCode::ValidationFailed,
                "Persistent profile repositories require a closed configuration schema");
        for (const auto& rule : schema.Rules()) {
            if (rule.default_value &&
                (rule.sensitivity == ConfigurationSensitivity::Sensitive ||
                 rule.sensitivity == ConfigurationSensitivity::Confidential))
                return ConfigurationResult<void>::Failure(
                    ConfigurationErrorCode::Security,
                    "Sensitive schema rules cannot define plaintext profile defaults",
                    rule.path.ToString());
        }
        for (const auto& [name, profile] : candidate) {
            std::set<std::string, std::less<>> uniqueParents;
            bool invalidParent = false;
            for (const auto& parent : profile.parents)
                if (parent.empty() || parent == name || !uniqueParents.insert(parent).second)
                    invalidParent = true;
            if (name.empty() || profile.name != name || profile.format_version == 0 ||
                profile.schema_contract_version == 0 || profile.minimum_reader_version == 0 ||
                profile.source.empty() || invalidParent ||
                static_cast<std::int64_t>(profile.scope) < 0 ||
                static_cast<std::int64_t>(profile.scope) > static_cast<std::int64_t>(ConfigurationScope::Organization) ||
                (profile.scope == ConfigurationScope::Global && !profile.scope_id.empty()) ||
                (profile.scope != ConfigurationScope::Global && profile.scope_id.empty())) {
                return ConfigurationResult<void>::Failure(
                    ConfigurationErrorCode::InvalidArgument, "Profile metadata is incomplete or inconsistent", name);
            }
            if (profile.minimum_reader_version > current_format_version_)
                return ConfigurationResult<void>::Failure(
                    ConfigurationErrorCode::Unsupported, "Profile requires a newer reader", name);
            if (profile.schema_contract_version > schema.ContractVersion())
                return ConfigurationResult<void>::Failure(
                    ConfigurationErrorCode::Unsupported, "Profile requires a newer configuration schema contract", name);
            std::set<std::string, std::less<>> visiting, completed;
            if(!profile.secret_keys.empty())return ConfigurationResult<void>::Failure(
                ConfigurationErrorCode::Security,"Profiles cannot contain secret payloads",name);
            auto resolved = ResolveRecursive(name, candidate, visiting, completed);
            if (!resolved) return resolved.Error();
            for(const auto& rule:schema.Rules()) {
                if(rule.sensitivity!=ConfigurationSensitivity::Sensitive&&rule.sensitivity!=ConfigurationSensitivity::Confidential)continue;
                if(resolved.Value().find(rule.path.ToString())!=resolved.Value().end())
                    return ConfigurationResult<void>::Failure(ConfigurationErrorCode::Security,
                        "Profiles cannot contain protected secret configuration values",rule.path.ToString());
            }
            auto valid = ValidateResolvedValues(resolved.Value(), schema, context);
            if (!valid) return valid;
        }
        return {};
    }

    ConfigurationResult<void> Persist(
        const std::map<std::string, ConfigurationProfile, std::less<>>& candidate,
        std::uint64_t nextRevision) {
        if (!store_) return ConfigurationResult<void>::Failure(
            ConfigurationErrorCode::Unsupported, "Profile store has no durable ConfigurationStore");
        ConfigurationSnapshot snapshot;
        snapshot.revision = nextRevision;
        snapshot.format_version = current_format_version_;
        for (const auto& [name, profile] : candidate)
            snapshot.values.emplace(name, ConfigurationValue(Encode(profile)));
        return store_->Save(snapshot);
    }

public:
    ~Impl() {
        std::lock_guard lock(mutex_);
        for(auto& [id,preview]:pending_imports_){(void)id;WipeImportPreview(preview);}
        pending_imports_.clear();
    }

    explicit Impl(std::shared_ptr<ConfigurationStore> store)
        : store_(std::move(store)) {}

    ConfigurationResult<void> SetCurrentFormatVersion(std::uint32_t version) {
        if (version == 0) return ConfigurationResult<void>::Failure(
            ConfigurationErrorCode::InvalidArgument, "Profile format version must be positive");
        std::lock_guard lock(mutex_);
        if (version < current_format_version_) return ConfigurationResult<void>::Failure(
            ConfigurationErrorCode::InvalidArgument, "Profile format version cannot move backwards");
        current_format_version_ = version;
        return {};
    }

    ConfigurationResult<void> RegisterMigration(std::uint32_t fromVersion, Migration migration) {
        if (fromVersion == 0 || !migration) return ConfigurationResult<void>::Failure(
            ConfigurationErrorCode::InvalidArgument, "Profile migration requires a positive source version and callback");
        std::lock_guard lock(mutex_);
        if (!migrations_.emplace(fromVersion, std::move(migration)).second)
            return ConfigurationResult<void>::Failure(
                ConfigurationErrorCode::Conflict, "A profile migration is already registered for this version");
        return {};
    }

    ConfigurationResult<void> Load(
        const ConfigurationSchema& schema, const ConfigurationContext& context = {}) {
        if (!store_) return ConfigurationResult<void>::Failure(
            ConfigurationErrorCode::Unsupported, "Profile store has no durable ConfigurationStore");
        auto loaded = store_->Load();
        if (!loaded) return loaded.Error();
        struct LoadedSnapshotWiper {
            ConfigurationSnapshot& snapshot;
            ~LoadedSnapshotWiper(){for(auto& item:snapshot.values)ConfigurationSecretValue::SecureErase(item.second);}
        } loadedWiper{loaded.Value()};
        std::lock_guard lock(mutex_);
        if (loaded.Value().revision < revision_)
            return ConfigurationResult<void>::Failure(
                ConfigurationErrorCode::Conflict, "Loaded profile repository is older than the in-memory repository");
        std::map<std::string, ConfigurationProfile, std::less<>> candidate;
        ProfileMapWiper<decltype(candidate)> candidateWiper{candidate};
        bool migrationApplied = false;
        for (const auto& [key, encoded] : loaded.Value().values) {
            auto decoded = Decode(key, encoded);
            if (!decoded) return decoded.Error();
            auto profile = std::move(decoded.Value());
            while (profile.format_version < current_format_version_) {
                const auto migration = migrations_.find(profile.format_version);
                if (migration == migrations_.end()) return ConfigurationResult<void>::Failure(
                    ConfigurationErrorCode::Unsupported, "No profile migration is registered for stored version", key);
                auto migrated = migration->second(profile);
                if (!migrated) return migrated;
                ++profile.format_version;
                migrationApplied = true;
            }
            if (profile.format_version > current_format_version_)
                return ConfigurationResult<void>::Failure(
                    ConfigurationErrorCode::Unsupported, "Stored profile was written by a newer version", key);
            candidate.emplace(key, std::move(profile));
        }
        auto valid = ValidateCandidate(candidate, schema, context);
        if (!valid) return valid;
        std::uint64_t publishedRevision = loaded.Value().revision;
        if (migrationApplied) {
            if (publishedRevision == std::numeric_limits<std::uint64_t>::max())
                return ConfigurationResult<void>::Failure(
                    ConfigurationErrorCode::InvalidArgument, "Profile repository revision overflow during migration");
            ++publishedRevision;
            auto persisted = Persist(candidate, publishedRevision);
            if (!persisted) return persisted;
        }
        profiles_ = std::move(candidate);
        revision_ = publishedRevision;
        return {};
    }

    ConfigurationResult<void> Put(
        ConfigurationProfile profile, const ConfigurationSchema& schema,
        const ConfigurationContext& context = {}) {
        struct LocalProfileWiper { ConfigurationProfile& profile; ~LocalProfileWiper(){Impl::WipeProfile(profile);} } profileWiper{profile};
        std::lock_guard lock(mutex_);
        if (profile.name.empty()) return ConfigurationResult<void>::Failure(
            ConfigurationErrorCode::InvalidArgument, "Profile name is empty");
        // Put creates a current-version document. Older documents enter through
        // Import(), where their declared versions and migration chain are honored.
        if (profile.format_version == 1) profile.format_version = current_format_version_;
        if (profile.minimum_reader_version == 1)
            profile.minimum_reader_version = current_format_version_;
        if (profile.schema_contract_version == 1)
            profile.schema_contract_version = schema.ContractVersion();
        if (profile.format_version != current_format_version_)
            return ConfigurationResult<void>::Failure(
                ConfigurationErrorCode::Unsupported, "Profile must use the current format version", profile.name);
        const std::string expectedScope = profile.scope == ConfigurationScope::Project ? context.project :
            profile.scope == ConfigurationScope::User ? context.user :
            profile.scope == ConfigurationScope::Organization ? context.organization : std::string{};
        if ((profile.scope == ConfigurationScope::Global && !profile.scope_id.empty()) ||
            (profile.scope != ConfigurationScope::Global && expectedScope != profile.scope_id) ||
            (!profile.owner.empty() && profile.owner != context.user))
            return ConfigurationResult<void>::Failure(
                ConfigurationErrorCode::Security, "Profile scope or owner does not match the active context", profile.name);
        auto candidate = profiles_;
        ProfileMapWiper<decltype(candidate)> candidateWiper{candidate};
        candidate.insert_or_assign(profile.name, std::move(profile));
        auto valid = ValidateCandidate(candidate, schema, context);
        if (!valid) return valid;
        if (revision_ == std::numeric_limits<std::uint64_t>::max())
            return ConfigurationResult<void>::Failure(
                ConfigurationErrorCode::InvalidArgument, "Profile repository revision overflow");
        const auto nextRevision = revision_ + 1;
        auto saved = Persist(candidate, nextRevision);
        if (!saved) return saved;
        profiles_ = std::move(candidate);
        revision_ = nextRevision;
        return {};
    }

    ConfigurationResult<void> Erase(
        const std::string& name, const ConfigurationSchema& schema,
        const ConfigurationContext& context = {}) {
        std::lock_guard lock(mutex_);
        const auto existingProfile = profiles_.find(name);
        if (existingProfile == profiles_.end()) return ConfigurationResult<void>::Failure(
            ConfigurationErrorCode::NotFound, "Profile was not found", name);
        const auto& selected = existingProfile->second;
        const std::string expectedScope = selected.scope == ConfigurationScope::Project ? context.project :
            selected.scope == ConfigurationScope::User ? context.user :
            selected.scope == ConfigurationScope::Organization ? context.organization : std::string{};
        if ((selected.scope == ConfigurationScope::Global && !selected.scope_id.empty()) ||
            (selected.scope != ConfigurationScope::Global && expectedScope != selected.scope_id) ||
            (!selected.owner.empty() && selected.owner != context.user))
            return ConfigurationResult<void>::Failure(
                ConfigurationErrorCode::Security, "Profile deletion is not authorized in the active context", name);
        auto candidate = profiles_;
        ProfileMapWiper<decltype(candidate)> candidateWiper{candidate};
        candidate.erase(name);
        auto valid = ValidateCandidate(candidate, schema, context);
        if (!valid) return valid;
        if (revision_ == std::numeric_limits<std::uint64_t>::max())
            return ConfigurationResult<void>::Failure(
                ConfigurationErrorCode::InvalidArgument, "Profile repository revision overflow");
        const auto nextRevision = revision_ + 1;
        auto saved = Persist(candidate, nextRevision);
        if (!saved) return saved;
        profiles_ = std::move(candidate);
        revision_ = nextRevision;
        return {};
    }

    ConfigurationResult<ConfigurationValue::Object> Resolve(
        const std::string& name, const ConfigurationSchema& schema,
        const ConfigurationContext& context = {}) const {
        std::lock_guard lock(mutex_);
        std::set<std::string, std::less<>> visiting, completed;
        auto resolved = ResolveRecursive(name, profiles_, visiting, completed);
        if (!resolved) return resolved.Error();
        auto valid = ValidateResolvedValues(resolved.Value(), schema, context);
        if (!valid) return valid.Error();
        return resolved;
    }

    ConfigurationResult<std::vector<Change>> Compare(
        const std::string& left, const std::string& right,
        const ConfigurationSchema& schema, const ConfigurationContext& context = {}) const {
        std::map<std::string, ConfigurationProfile, std::less<>> snapshot;
        {
            std::lock_guard lock(mutex_);
            snapshot = profiles_;
        }
        std::set<std::string, std::less<>> leftVisiting, leftCompleted;
        std::set<std::string, std::less<>> rightVisiting, rightCompleted;
        auto before = ResolveRecursive(left, snapshot, leftVisiting, leftCompleted);
        if (!before) return before.Error();
        auto after = ResolveRecursive(right, snapshot, rightVisiting, rightCompleted);
        if (!after) return after.Error();
        auto beforeValid = ValidateResolvedValues(before.Value(), schema, context);
        if (!beforeValid) return beforeValid.Error();
        auto afterValid = ValidateResolvedValues(after.Value(), schema, context);
        if (!afterValid) return afterValid.Error();

        std::set<std::string, std::less<>> keys;
        for (const auto& [key, value] : before.Value()) { (void)value; keys.insert(key); }
        for (const auto& [key, value] : after.Value()) { (void)value; keys.insert(key); }
        std::vector<Change> changes;
        for (const auto& key : keys) {
            const auto a = before.Value().find(key), b = after.Value().find(key);
            const bool hasA = a != before.Value().end(), hasB = b != after.Value().end();
            if (hasA && hasB && a->second == b->second) continue;
            changes.push_back({key, hasA, hasB,
                hasA ? a->second : ConfigurationValue{},
                hasB ? b->second : ConfigurationValue{}});
        }
        return changes;
    }

    ConfigurationResult<std::string> Export(const std::string& name) const {
        std::lock_guard lock(mutex_);
        const auto found = profiles_.find(name);
        if (found == profiles_.end()) return ConfigurationResult<std::string>::Failure(
            ConfigurationErrorCode::NotFound, "Profile was not found", name);
        ConfigurationValue::Object envelope;
        envelope.emplace("profile", ConfigurationValue(Encode(found->second)));
        ConfigurationSerializer serializer;
        return serializer.Serialize(envelope);
    }

    ConfigurationResult<void> Import(
        const std::string& document, const ConfigurationSchema& schema,
        const ConfigurationContext& context = {}) {
        ConfigurationDeserializer deserializer;
        auto decoded = deserializer.Deserialize(document);
        if (!decoded) return decoded.Error();
        const auto item = decoded.Value().find("profile");
        if (decoded.Value().size() != 1 || item == decoded.Value().end()) return ConfigurationResult<void>::Failure(
            ConfigurationErrorCode::Corrupt, "Import document has no profile record");
        auto profileResult = Decode("import", item->second);
        if (!profileResult) return profileResult.Error();
        auto profile = std::move(profileResult.Value());
        struct LocalProfileWiper { ConfigurationProfile& profile; ~LocalProfileWiper(){ConfigurationProfileStore::WipeProfile(profile);} } profileWiper{profile};
        std::lock_guard lock(mutex_);
        if (profile.format_version > current_format_version_ ||
            profile.minimum_reader_version > current_format_version_)
            return ConfigurationResult<void>::Failure(
                ConfigurationErrorCode::Unsupported, "Imported profile requires a newer reader", profile.name);
        while (profile.format_version < current_format_version_) {
            const auto migration = migrations_.find(profile.format_version);
            if (migration == migrations_.end()) return ConfigurationResult<void>::Failure(
                ConfigurationErrorCode::Unsupported, "No migration is registered for imported profile version", profile.name);
            auto migrated = migration->second(profile);
            if (!migrated) return migrated;
            ++profile.format_version;
        }
        const std::string expectedScope = profile.scope == ConfigurationScope::Project ? context.project :
            profile.scope == ConfigurationScope::User ? context.user :
            profile.scope == ConfigurationScope::Organization ? context.organization : std::string{};
        if ((profile.scope == ConfigurationScope::Global && !profile.scope_id.empty()) ||
            (profile.scope != ConfigurationScope::Global && expectedScope != profile.scope_id) ||
            (!profile.owner.empty() && profile.owner != context.user))
            return ConfigurationResult<void>::Failure(
                ConfigurationErrorCode::Security, "Imported profile scope or owner does not match the active context", profile.name);
        auto candidate = profiles_;
        ProfileMapWiper<decltype(candidate)> candidateWiper{candidate};
        candidate.insert_or_assign(profile.name, std::move(profile));
        auto valid = ValidateCandidate(candidate, schema, context);
        if (!valid) return valid;
        if (revision_ == std::numeric_limits<std::uint64_t>::max())
            return ConfigurationResult<void>::Failure(
                ConfigurationErrorCode::InvalidArgument, "Profile repository revision overflow");
        const auto nextRevision = revision_ + 1;
        auto saved = Persist(candidate, nextRevision);
        if (!saved) return saved;
        profiles_ = std::move(candidate);
        revision_ = nextRevision;
        return {};
    }

    // Import the repository's historical key=value profile files. Every
    // value is converted using the active C++ schema; unknown keys and
    // ambiguous/unsupported types are rejected instead of silently becoming
    // strings.
    ConfigurationResult<ImportPreview> PreviewLegacyFile(
        const std::filesystem::path& path, std::string name,
        const ConfigurationSchema& schema, const ConfigurationContext& context = {},
        ConfigurationScope scope = ConfigurationScope::Global, std::string owner = {}) {
        std::ifstream input(path, std::ios::binary);
        if (!input) return ConfigurationResult<ImportPreview>::Failure(
            ConfigurationErrorCode::Io, "Cannot open legacy profile file", path.string());
        ConfigurationProfile profile;
        struct LocalProfileWiper { ConfigurationProfile& profile; ~LocalProfileWiper(){WipeProfile(profile);} } profileWiper{profile};
        profile.name = std::move(name);
        profile.scope = scope;
        profile.source = "legacy-file:" + path.generic_string();
        profile.owner = std::move(owner);
        { std::lock_guard lock(mutex_); profile.format_version = current_format_version_; profile.minimum_reader_version = current_format_version_; }
        if (scope == ConfigurationScope::Project) profile.scope_id = context.project;
        else if (scope == ConfigurationScope::User) profile.scope_id = context.user;
        else if (scope == ConfigurationScope::Organization) profile.scope_id = context.organization;
        if (scope != ConfigurationScope::Global && profile.scope_id.empty())
            return ConfigurationResult<ImportPreview>::Failure(ConfigurationErrorCode::InvalidArgument,
                "A scoped legacy profile requires a matching context identity", path.string());
        profile.schema_contract_version = schema.ContractVersion();

        std::string line;
        std::size_t lineNumber = 0;
        std::size_t totalBytes = 0;
        while (std::getline(input, line)) {
            totalBytes += line.size() + 1;
            if (totalBytes > 16u * 1024u * 1024u || line.size() > 1024u * 1024u ||
                lineNumber >= 100000u)
                return ConfigurationResult<ImportPreview>::Failure(
                    ConfigurationErrorCode::Parse, "Legacy profile exceeds import size or entry limits", path.string());
            ++lineNumber;
            const auto trim = [](std::string_view value) {
                while (!value.empty() && (value.front() == ' ' || value.front() == '\t' ||
                       value.front() == '\r')) value.remove_prefix(1);
                while (!value.empty() && (value.back() == ' ' || value.back() == '\t' ||
                       value.back() == '\r')) value.remove_suffix(1);
                return value;
            };
            const auto text = trim(line);
            if (text.empty() || text.front() == '#' || text.front() == ';') continue;
            const auto separator = text.find('=');
            if (separator == std::string_view::npos) return ConfigurationResult<ImportPreview>::Failure(
                ConfigurationErrorCode::Parse, "Malformed legacy profile line " +
                std::to_string(lineNumber), path.string());
            const auto key = trim(text.substr(0, separator));
            const auto raw = trim(text.substr(separator + 1));
            auto parsedPath = ConfigurationPath::Parse(key);
            if (!parsedPath) return parsedPath.Error();
            const auto* rule = schema.Find(parsedPath.Value());
            if (!rule || !rule->expected_type) return ConfigurationResult<ImportPreview>::Failure(
                ConfigurationErrorCode::ValidationFailed,
                "Legacy profile key has no declared typed schema rule", std::string(key));

            ConfigurationValue value;
            const auto& type = *rule->expected_type;
            if (type == "string") {
                value = ConfigurationValue(std::string(raw));
            } else if (type == "boolean" || type == "bool") {
                if (raw == "true" || raw == "1") value = ConfigurationValue(true);
                else if (raw == "false" || raw == "0") value = ConfigurationValue(false);
                else return ConfigurationResult<ImportPreview>::Failure(
                    ConfigurationErrorCode::TypeMismatch, "Invalid boolean in legacy profile", std::string(key));
            } else if (type == "integer" || type == "int" || type == "int64") {
                std::int64_t number{};
                const auto parsed = std::from_chars(raw.data(), raw.data() + raw.size(), number);
                if (raw.empty() || parsed.ec != std::errc{} || parsed.ptr != raw.data() + raw.size())
                    return ConfigurationResult<ImportPreview>::Failure(
                        ConfigurationErrorCode::TypeMismatch, "Invalid integer in legacy profile", std::string(key));
                value = ConfigurationValue(number);
            } else if (type == "number" || type == "double" || type == "float") {
                double number{};
                const auto parsed = std::from_chars(raw.data(), raw.data() + raw.size(), number,
                    std::chars_format::general);
                if (raw.empty() || parsed.ec != std::errc{} ||
                    parsed.ptr != raw.data() + raw.size() || !std::isfinite(number))
                    return ConfigurationResult<ImportPreview>::Failure(
                        ConfigurationErrorCode::TypeMismatch, "Invalid finite number in legacy profile", std::string(key));
                value = ConfigurationValue(number);
            } else if (type == "null" && raw == "null") {
                value = ConfigurationValue{};
            } else {
                return ConfigurationResult<ImportPreview>::Failure(
                    ConfigurationErrorCode::Unsupported,
                    "Legacy key=value import cannot safely decode this schema type", std::string(key));
            }
            if (!profile.values.emplace(std::string(key), std::move(value)).second)
                return ConfigurationResult<ImportPreview>::Failure(
                    ConfigurationErrorCode::Parse, "Duplicate key in legacy profile", std::string(key));
        }
        if (input.bad()) return ConfigurationResult<ImportPreview>::Failure(
            ConfigurationErrorCode::Io, "Failed while reading legacy profile", path.string());
        std::lock_guard lock(mutex_);
        auto candidate=profiles_;
        ProfileMapWiper<decltype(candidate)> candidateWiper{candidate};
        const auto existing=candidate.find(profile.name);
        ImportPreview preview;
        preview.base_revision=revision_;
        preview.profile=profile;
        if(existing!=candidate.end()) preview.warnings.push_back("The import will replace the existing profile with the same name.");
        std::set<std::string,std::less<>> keys;
        if(existing!=candidate.end())for(const auto& item:existing->second.values)keys.insert(item.first);
        for(const auto& item:profile.values)keys.insert(item.first);
        for(const auto& key:keys){
            const auto before=existing==candidate.end()?profile.values.end():existing->second.values.find(key);
            const auto after=profile.values.find(key);
            const bool hasBefore=existing!=candidate.end()&&before!=existing->second.values.end();
            const bool hasAfter=after!=profile.values.end();
            if(hasBefore&&hasAfter&&before->second==after->second)continue;
            preview.changes.push_back({key,hasBefore,hasAfter,
                hasBefore?before->second:ConfigurationValue{},hasAfter?after->second:ConfigurationValue{}});
        }
        candidate.insert_or_assign(profile.name,profile);
        auto valid=ValidateCandidate(candidate,schema,context);
        if(!valid){WipeImportPreview(preview);return valid.Error();}
        if(next_preview_id_==std::numeric_limits<std::uint64_t>::max())
            return ConfigurationResult<ImportPreview>::Failure(ConfigurationErrorCode::InvalidArgument,"Import preview identifier overflow");
        preview.preview_id="legacy-import-"+std::to_string(next_preview_id_++);
        while(pending_imports_.size()>=128){WipeImportPreview(pending_imports_.begin()->second);pending_imports_.erase(pending_imports_.begin());}
        pending_imports_.insert_or_assign(preview.preview_id,preview);
        return preview;
    }

    ConfigurationResult<void> CommitImportPreview(const std::string& previewId,std::uint64_t expectedRevision,
        const ConfigurationSchema& schema,const ConfigurationContext& context = {}) {
        std::lock_guard lock(mutex_);
        const auto pending=pending_imports_.find(previewId);
        if(pending==pending_imports_.end())return ConfigurationResult<void>::Failure(
            ConfigurationErrorCode::NotFound,"Import preview is unknown or already consumed",previewId);
        if(pending->second.base_revision!=revision_||expectedRevision!=revision_) {
            WipeImportPreview(pending->second);
            pending_imports_.erase(pending);
            return ConfigurationResult<void>::Failure(ConfigurationErrorCode::Conflict,
                "Profile repository changed after import preview; generate a new preview",previewId);
        }
        auto candidate=profiles_;
        ProfileMapWiper<decltype(candidate)> candidateWiper{candidate};
        candidate.insert_or_assign(pending->second.profile.name,pending->second.profile);
        auto valid=ValidateCandidate(candidate,schema,context);
        if(!valid){WipeImportPreview(pending->second);pending_imports_.erase(pending);return valid;}
        if(revision_==std::numeric_limits<std::uint64_t>::max()) {
            WipeImportPreview(pending->second);pending_imports_.erase(pending);
            return ConfigurationResult<void>::Failure(ConfigurationErrorCode::InvalidArgument,"Profile repository revision overflow");
        }
        const auto nextRevision=revision_+1;
        auto saved=Persist(candidate,nextRevision);
        if(!saved){WipeImportPreview(pending->second);pending_imports_.erase(pending);return saved;}
        profiles_=std::move(candidate);revision_=nextRevision;WipeImportPreview(pending->second);pending_imports_.erase(pending);
        return {};
    }

    ConfigurationResult<void> ImportLegacyFile(
        const std::filesystem::path& path,std::string name,const ConfigurationSchema& schema,
        const ConfigurationContext& context = {},ConfigurationScope scope = ConfigurationScope::Global,
        std::string owner = {}) {
        auto preview=PreviewLegacyFile(path,std::move(name),schema,context,scope,std::move(owner));
        if(!preview)return preview.Error();
        return CommitImportPreview(preview.Value().preview_id,preview.Value().base_revision,schema,context);
    }

    ConfigurationResult<ConfigurationProfile> Find(const std::string& name) const {
        std::lock_guard lock(mutex_);
        const auto found = profiles_.find(name);
        if (found == profiles_.end()) return ConfigurationResult<ConfigurationProfile>::Failure(
            ConfigurationErrorCode::NotFound, "Profile was not found", name);
        return found->second;
    }

    std::uint64_t Revision() const {
        std::lock_guard lock(mutex_);
        return revision_;
    }

    std::vector<std::string> Names() const {
        std::lock_guard lock(mutex_);
        std::vector<std::string> names;
        names.reserve(profiles_.size());
        for (const auto& [name, profile] : profiles_) { (void)profile; names.push_back(name); }
        return names;
    }
};

} // namespace GPlatform::Configuration

ConfigurationProfileStore::ConfigurationProfileStore(std::shared_ptr<ConfigurationStore> store)
 :impl_(std::make_unique<Impl>(std::move(store))){}
ConfigurationProfileStore::~ConfigurationProfileStore()=default;
ConfigurationResult<void> ConfigurationProfileStore::SetCurrentFormatVersion(std::uint32_t v){return impl_->SetCurrentFormatVersion(v);}
ConfigurationResult<void> ConfigurationProfileStore::RegisterMigration(std::uint32_t v,Migration m){return impl_->RegisterMigration(v,std::move(m));}
ConfigurationResult<void> ConfigurationProfileStore::Load(const ConfigurationSchema&s,const ConfigurationContext&c){return impl_->Load(s,c);}
ConfigurationResult<void> ConfigurationProfileStore::Put(ConfigurationProfile p,const ConfigurationSchema&s,const ConfigurationContext&c){return impl_->Put(std::move(p),s,c);}
ConfigurationResult<void> ConfigurationProfileStore::Erase(const std::string&n,const ConfigurationSchema&s,const ConfigurationContext&c){return impl_->Erase(n,s,c);}
ConfigurationResult<ConfigurationValue::Object> ConfigurationProfileStore::Resolve(const std::string&n,const ConfigurationSchema&s,const ConfigurationContext&c)const{return impl_->Resolve(n,s,c);}
ConfigurationResult<std::vector<ConfigurationProfileStore::Change>> ConfigurationProfileStore::Compare(const std::string&a,const std::string&b,const ConfigurationSchema&s,const ConfigurationContext&c)const{return impl_->Compare(a,b,s,c);}
ConfigurationResult<std::string> ConfigurationProfileStore::Export(const std::string&n)const{return impl_->Export(n);}
ConfigurationResult<void> ConfigurationProfileStore::Import(const std::string&d,const ConfigurationSchema&s,const ConfigurationContext&c){return impl_->Import(d,s,c);}
ConfigurationResult<ConfigurationProfileStore::ImportPreview> ConfigurationProfileStore::PreviewLegacyFile(const std::filesystem::path&p,std::string n,const ConfigurationSchema&s,const ConfigurationContext&c,ConfigurationScope scope,std::string owner){return impl_->PreviewLegacyFile(p,std::move(n),s,c,scope,std::move(owner));}
ConfigurationResult<void> ConfigurationProfileStore::CommitImportPreview(const std::string&id,std::uint64_t rev,const ConfigurationSchema&s,const ConfigurationContext&c){return impl_->CommitImportPreview(id,rev,s,c);}
ConfigurationResult<void> ConfigurationProfileStore::ImportLegacyFile(const std::filesystem::path&p,std::string n,const ConfigurationSchema&s,const ConfigurationContext&c,ConfigurationScope scope,std::string owner){return impl_->ImportLegacyFile(p,std::move(n),s,c,scope,std::move(owner));}
ConfigurationResult<ConfigurationProfile> ConfigurationProfileStore::Find(const std::string&n)const{return impl_->Find(n);}
std::uint64_t ConfigurationProfileStore::Revision()const{return impl_->Revision();}
std::vector<std::string> ConfigurationProfileStore::Names()const{return impl_->Names();}
}
