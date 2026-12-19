#if defined(NDEBUG)
#error "GPlatform configuration tests require assertions enabled in every build configuration"
#endif
#include "GPlatform/Configuration/Configuration.hpp"
#include "GPlatform/Configuration/ConfigurationIntegrity.hpp"
#include "GPlatform/Configuration/ConfigurationRecovery.hpp"
#include "GPlatform/Configuration/PlatformPaths.hpp"
#include "GPlatform/Configuration/ConfigurationDefaults.hpp"

#include <cassert>
#include <algorithm>
#include <chrono>
#include <atomic>
#include <cmath>
#include <condition_variable>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <limits>
#include <mutex>
#include <optional>
#include <string>
#include <system_error>
#include <string_view>
#include <stdexcept>
#include <thread>
#include <type_traits>
#include <vector>
#if defined(_WIN32)
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#else
#include <sys/wait.h>
#include <sys/stat.h>
#include <unistd.h>
#endif

using namespace GPlatform::Configuration;

namespace {
std::filesystem::path PrivateTestDirectory() {
    const auto directory = std::filesystem::temp_directory_path() /
                           "gplatform_configuration_unit_tests_private";
    std::error_code error;
    std::filesystem::create_directories(directory, error);
    if (error) throw std::runtime_error("could not create private configuration test directory");
#if !defined(_WIN32)
    if (::chmod(directory.c_str(), S_IRWXU) != 0)
        throw std::runtime_error("could not secure configuration test directory");
#endif
    return directory;
}

void TestDurableTypedProfileStoreCompositionAndRoundTrip() {
    ConfigurationSchema schema;
    ConfigurationRule enabled;
    enabled.path = ConfigurationPath::Parse("renderer.vsync").Value();
    enabled.expected_type = "boolean";
    assert(schema.AddRule(enabled));
    ConfigurationRule workers;
    workers.path = ConfigurationPath::Parse("jobs.worker_count").Value();
    workers.expected_type = "integer";
    workers.minimum = 0.0;
    workers.maximum = 256.0;
    assert(schema.AddRule(workers));
    assert(schema.SetRejectUnknownKeys(true));

    const auto repositoryFile = PrivateTestDirectory() / "typed_profile_repository.gpc";
    std::error_code repositoryCleanup;
    std::filesystem::remove(repositoryFile, repositoryCleanup);
    std::filesystem::remove(repositoryFile.string() + ".bak", repositoryCleanup);
    auto backing = CreateFileConfigurationStore(repositoryFile.string());
    auto profiles = std::make_shared<ConfigurationProfileStore>(backing);
    assert(profiles->Load(schema));

    ConfigurationProfile base;
    base.name = "base";
    base.values.emplace("renderer.vsync", ConfigurationValue(true));
    base.values.emplace("jobs.worker_count", ConfigurationValue(std::int64_t{4}));
    assert(profiles->Put(base, schema));

    ConfigurationProfile child;
    child.name = "child";
    child.parents.push_back("base");
    child.values.emplace("jobs.worker_count", ConfigurationValue(std::int64_t{8}));
    assert(profiles->Put(child, schema));

    const auto resolved = profiles->Resolve("child", schema);
    assert(resolved);
    assert(std::get<bool>(resolved.Value().at("renderer.vsync").Data()));
    assert(std::get<std::int64_t>(resolved.Value().at("jobs.worker_count").Data()) == 8);

    const auto difference = profiles->Compare("base", "child", schema);
    assert(difference && difference.Value().size() == 1);
    assert(difference.Value().front().key == "jobs.worker_count");
    assert(std::get<std::int64_t>(difference.Value().front().before.Data()) == 4);
    assert(std::get<std::int64_t>(difference.Value().front().after.Data()) == 8);

    const auto exported = profiles->Export("child");
    assert(exported);
    auto importedBacking = CreateMemoryConfigurationStore();
    auto importedProfiles = std::make_shared<ConfigurationProfileStore>(importedBacking);
    assert(importedProfiles->Load(schema));
    const auto exportedBase = profiles->Export("base");
    assert(exportedBase);
    assert(importedProfiles->Import(exportedBase.Value(), schema));
    assert(importedProfiles->Import(exported.Value(), schema));
    const auto imported = importedProfiles->Resolve("child", schema);
    assert(imported && imported.Value() == resolved.Value());

    auto reopened = std::make_shared<ConfigurationProfileStore>(
        CreateFileConfigurationStore(repositoryFile.string()));
    assert(reopened->Load(schema));
    const auto durable = reopened->Resolve("child", schema);
    assert(durable && durable.Value() == resolved.Value());

    const auto revisionBeforeInvalid = profiles->Revision();
    ConfigurationProfile invalid;
    invalid.name = "invalid";
    invalid.values.emplace("renderer.vsync", ConfigurationValue(std::string("not-bool")));
    assert(!profiles->Put(invalid, schema));
    assert(profiles->Revision() == revisionBeforeInvalid);
    assert(!profiles->Find("invalid"));

    ConfigurationProfile conflictingA;
    conflictingA.name = "parent-a";
    conflictingA.values.emplace("jobs.worker_count", ConfigurationValue(std::int64_t{2}));
    assert(profiles->Put(conflictingA, schema));
    ConfigurationProfile conflictingB;
    conflictingB.name = "parent-b";
    conflictingB.values.emplace("jobs.worker_count", ConfigurationValue(std::int64_t{3}));
    assert(profiles->Put(conflictingB, schema));
    ConfigurationProfile conflictChild;
    conflictChild.name = "conflict-child";
    conflictChild.parents = {"parent-a", "parent-b"};
    const auto conflict = profiles->Put(conflictChild, schema);
    assert(!conflict && conflict.Error().code == ConfigurationErrorCode::Conflict);

    ConfigurationProfile explicitOverride;
    explicitOverride.name = "explicit-override";
    explicitOverride.parents = {"parent-a", "parent-b"};
    explicitOverride.values.emplace("jobs.worker_count", ConfigurationValue(std::int64_t{7}));
    assert(profiles->Put(explicitOverride, schema));
    const auto overriddenComposition = profiles->Resolve("explicit-override", schema);
    assert(overriddenComposition);
    assert(std::get<std::int64_t>(
        overriddenComposition.Value().at("jobs.worker_count").Data()) == 7);

    ConfigurationProfile cycle;
    cycle.name = "base";
    cycle.parents = {"child"};
    cycle.values = base.values;
    const auto cycleRejected = profiles->Put(cycle, schema);
    assert(!cycleRejected && cycleRejected.Error().code == ConfigurationErrorCode::ValidationFailed);
    assert(profiles->Revision() == revisionBeforeInvalid + 3);
    std::filesystem::remove(repositoryFile, repositoryCleanup);
    std::filesystem::remove(repositoryFile.string() + ".bak", repositoryCleanup);
}

void TestLegacyProfileFilesAreConvertedThroughTypedSchema() {
    ConfigurationSchema schema;
    ConfigurationRule vsync;
    vsync.path = ConfigurationPath::Parse("renderer.vsync").Value();
    vsync.expected_type = "boolean";
    assert(schema.AddRule(vsync));
    ConfigurationRule workers;
    workers.path = ConfigurationPath::Parse("jobs.worker_count").Value();
    workers.expected_type = "integer";
    workers.minimum = 0.0;
    workers.maximum = 256.0;
    assert(schema.AddRule(workers));
    assert(schema.SetRejectUnknownKeys(true));

    const auto file = PrivateTestDirectory() / "typed_profile_import.cfg";
    {
        std::ofstream output(file, std::ios::binary | std::ios::trunc);
        output << "# legacy profile\nrenderer.vsync = false\njobs.worker_count = 12\n";
    }
    auto profiles = std::make_shared<ConfigurationProfileStore>(CreateMemoryConfigurationStore());
    assert(profiles->Load(schema));
    assert(profiles->ImportLegacyFile(file, "legacy", schema));
    const auto resolved = profiles->Resolve("legacy", schema);
    assert(resolved);
    assert(!std::get<bool>(resolved.Value().at("renderer.vsync").Data()));
    assert(std::get<std::int64_t>(resolved.Value().at("jobs.worker_count").Data()) == 12);

    const auto invalidFile = PrivateTestDirectory() / "typed_profile_import_invalid.cfg";
    {
        std::ofstream output(invalidFile, std::ios::binary | std::ios::trunc);
        output << "renderer.vsync = maybe\n";
    }
    const auto before = profiles->Revision();
    const auto invalid = profiles->ImportLegacyFile(invalidFile, "invalid-legacy", schema);
    assert(!invalid && invalid.Error().code == ConfigurationErrorCode::TypeMismatch);
    assert(profiles->Revision() == before);
    std::error_code ignored;
    std::filesystem::remove(file, ignored);
    std::filesystem::remove(invalidFile, ignored);
}

void TestServiceUsesPersistentProfilesAndPublishesActivationAtomically() {
    ConfigurationService service;
    ConfigurationRule immutable;
    immutable.path = ConfigurationPath::Parse("display.enabled").Value();
    immutable.expected_type = "boolean";
    immutable.mutability = ConfigurationMutability::Immutable;
    immutable.default_value = ConfigurationValue(true);
    assert(service.Define(immutable));
    ConfigurationRule overlay;
    overlay.path = ConfigurationPath::Parse("display.overlay").Value();
    overlay.expected_type = "boolean";
    assert(service.Define(overlay));
    assert(service.SetRejectUnknownKeys(true));

    auto store = std::make_shared<ConfigurationProfileStore>(CreateMemoryConfigurationStore());
    assert(service.AttachProfileStore(store));
    const auto legacyFile = PrivateTestDirectory() / "service_profile_import.cfg";
    {
        std::ofstream output(legacyFile, std::ios::binary | std::ios::trunc);
        output << "display.enabled = true\ndisplay.overlay = true\n";
    }
    assert(service.ImportProfileFile(legacyFile, "from-file"));
    assert(service.ExportProfile("from-file"));
    std::error_code legacyCleanup;
    std::filesystem::remove(legacyFile, legacyCleanup);

    ConfigurationProfile stable;
    stable.name = "stable";
    stable.values.emplace("display.enabled", ConfigurationValue(true));
    stable.values.emplace("display.overlay", ConfigurationValue(true));
    assert(service.RegisterProfile(stable));
    assert(service.ActivateProfile("stable"));
    assert(service.Set(ConfigurationPath::Parse("display.overlay").Value(), ConfigurationValue(false)));

    ConfigurationProfile next;
    next.name = "next";
    next.values.emplace("display.enabled", ConfigurationValue(true));
    assert(service.RegisterProfile(next));
    assert(service.ActivateProfile("next"));
    assert(!service.Snapshot().values.contains("display.overlay"));

    const auto beforeFailure = service.Snapshot();
    assert(beforeFailure.active_profile == "next");
    assert(beforeFailure.value_sources.at("display.enabled") == "profile:next");

    ConfigurationProfile rejected;
    rejected.name = "rejected";
    rejected.values.emplace("display.enabled", ConfigurationValue(false));
    assert(service.RegisterProfile(rejected));
    const auto activation = service.ActivateProfile("rejected");
    assert(!activation && activation.Error().code == ConfigurationErrorCode::Security);

    const auto afterFailure = service.Snapshot();
    assert(afterFailure.revision == beforeFailure.revision);
    assert(afterFailure.active_profile == beforeFailure.active_profile);
    assert(afterFailure.values == beforeFailure.values);
    assert(afterFailure.value_sources == beforeFailure.value_sources);

    const auto exported = service.ExportProfile("stable");
    assert(exported);
    const auto comparison = service.CompareProfiles("next", "rejected");
    assert(comparison && comparison.Value().size() == 1);
}

void TestProfileFormatMigrationAndScopedOwnership() {
    ConfigurationSchema schema;
    ConfigurationRule workers;
    workers.path = ConfigurationPath::Parse("jobs.worker_count").Value();
    workers.expected_type = "integer";
    workers.minimum = 0.0;
    workers.maximum = 256.0;
    assert(schema.AddRule(workers));
    assert(schema.SetRejectUnknownKeys(true));

    const auto file = PrivateTestDirectory() / "profile_migration_repository.gpc";
    std::error_code ignored;
    std::filesystem::remove(file, ignored);
    std::filesystem::remove(file.string() + ".bak", ignored);
    {
        auto initial = std::make_shared<ConfigurationProfileStore>(
            CreateFileConfigurationStore(file.string()));
        assert(initial->Load(schema));
        ConfigurationProfile legacy;
        legacy.name = "legacy-profile";
        assert(initial->Put(legacy, schema));
    }

    auto migrated = std::make_shared<ConfigurationProfileStore>(
        CreateFileConfigurationStore(file.string()));
    assert(migrated->SetCurrentFormatVersion(2));
    assert(migrated->RegisterMigration(1, [](ConfigurationProfile& profile) {
        profile.values.insert_or_assign("jobs.worker_count", ConfigurationValue(std::int64_t{6}));
        return ConfigurationResult<void>::Success();
    }));
    assert(migrated->Load(schema));
    assert(migrated->Revision() == 2);
    const auto upgraded = migrated->Find("legacy-profile");
    assert(upgraded && upgraded.Value().format_version == 2);
    assert(std::get<std::int64_t>(upgraded.Value().values.at("jobs.worker_count").Data()) == 6);

    ConfigurationContext projectContext;
    projectContext.project = "project-alpha";
    projectContext.user = "editor-one";
    ConfigurationProfile scoped;
    scoped.name = "project-profile";
    scoped.scope = ConfigurationScope::Project;
    scoped.scope_id = "project-alpha";
    scoped.owner = "editor-one";
    scoped.values.emplace("jobs.worker_count", ConfigurationValue(std::int64_t{3}));
    assert(migrated->Put(scoped, schema, projectContext));

    ConfigurationContext wrongProject;
    wrongProject.project = "project-beta";
    wrongProject.user = "editor-one";
    const auto denied = migrated->Put(scoped, schema, wrongProject);
    assert(!denied && denied.Error().code == ConfigurationErrorCode::Security);

    std::filesystem::remove(file, ignored);
    std::filesystem::remove(file.string() + ".bak", ignored);
}

void TestPathAndValidation() {
    auto path = ConfigurationPath::Parse("graphics.vsync");
    assert(path);
    assert(path.Value().Segments().size() == 2);

    ConfigurationService service;
    ConfigurationRule rule;
    rule.path = path.Value();
    rule.expected_type = "boolean";
    assert(service.Define(rule));
    assert(service.Set(path.Value(), true));

    const auto value = service.Get(path.Value());
    assert(value.has_value());
    assert(std::get<bool>(value->Data()));
}

void TestTransactionAndSnapshot() {
    ConfigurationService service;
    auto transaction = service.BeginTransaction();
    transaction.Set("audio.volume", 0.75);
    assert(service.Commit(transaction));
    assert(transaction.Committed());

    const auto snapshot = service.Snapshot();
    assert(snapshot.revision == 1);
    const auto value = snapshot.values.find("audio.volume");
    assert(value != snapshot.values.end());
    assert(std::get<double>(value->second.Data()) == 0.75);
    assert(snapshot.value_sources.at("audio.volume") == "runtime");
}

void TestNullValuesAndEraseOperationsRemainDistinct() {
    ConfigurationService service;
    const auto path = ConfigurationPath::Parse("nullable.value").Value();

    ConfigurationRule nullRule;
    nullRule.path = path;
    nullRule.expected_type = "null";
    assert(service.Define(nullRule));

    std::vector<ConfigurationChangedEvent> events;
    service.Watcher().Subscribe(
        [&](const ConfigurationChangedEvent& event) { events.push_back(event); });

    // Set(null) stores a present null value; it is not a deletion command.
    assert(service.Set(path, ConfigurationValue{}));
    const auto stored = service.Get(path);
    assert(stored.has_value());
    assert(stored->IsNull());
    const auto storedSnapshot = service.Snapshot();
    assert(storedSnapshot.values.contains("nullable.value"));
    assert(storedSnapshot.values.at("nullable.value").IsNull());
    assert(storedSnapshot.value_sources.at("nullable.value") == "runtime");
    assert(events.size() == 1);
    assert(events.back().operation == ConfigurationChangeOperation::Set);
    assert(events.back().new_value.IsNull());

    ConfigurationRule integerRule;
    integerRule.path = ConfigurationPath::Parse("nullable.integer").Value();
    integerRule.expected_type = "integer";
    assert(service.Define(integerRule));
    const auto revisionBeforeInvalidNull = service.Snapshot().revision;
    auto invalidNull = service.BeginTransaction();
    invalidNull.Set("nullable.integer", ConfigurationValue{});
    const auto rejectedNull = service.Commit(invalidNull);
    assert(!rejectedNull && rejectedNull.Error().code == ConfigurationErrorCode::TypeMismatch);
    assert(!service.Snapshot().values.contains("nullable.integer"));
    assert(service.Snapshot().revision == revisionBeforeInvalidNull);

    // The transaction API preserves the same distinction.
    auto transaction = service.BeginTransaction();
    transaction.Set("nullable.transaction", ConfigurationValue{});
    assert(service.Commit(transaction));
    assert(service.Snapshot().values.contains("nullable.transaction"));
    assert(service.Snapshot().values.at("nullable.transaction").IsNull());
    assert(events.back().operation == ConfigurationChangeOperation::Set);

    // Erase is an explicit operation and produces a separately typed event.
    auto erase = service.BeginTransaction();
    erase.Erase("nullable.value");
    assert(service.Commit(erase));
    const auto erasedSnapshot = service.Snapshot();
    assert(!erasedSnapshot.values.contains("nullable.value"));
    assert(!erasedSnapshot.value_sources.contains("nullable.value"));
    assert(!service.Get(path).has_value());
    assert(events.size() == 3);
    assert(events.back().key == "nullable.value");
    assert(events.back().operation == ConfigurationChangeOperation::Erase);
    assert(events.back().new_value.IsNull());

    // A null schema default is also a real stored value.
    ConfigurationRule nullDefault;
    nullDefault.path = ConfigurationPath::Parse("nullable.default").Value();
    nullDefault.expected_type = "null";
    nullDefault.required = true;
    nullDefault.default_value = ConfigurationValue{};
    assert(service.Define(nullDefault));
    const auto defaultValue = service.Get(nullDefault.path);
    assert(defaultValue.has_value());
    assert(defaultValue->IsNull());
    assert(service.Snapshot().values.contains("nullable.default"));
    assert(events.back().operation == ConfigurationChangeOperation::Set);

    // Sensitive deletion has its own authorization operation.
    ConfigurationRule secretRule;
    secretRule.path = ConfigurationPath::Parse("nullable.secret").Value();
    secretRule.expected_type = "string";
    secretRule.sensitivity = ConfigurationSensitivity::Sensitive;
    assert(service.Define(secretRule));
    service.SetSecretAuthorizer(
        [](const std::string& principal, const ConfigurationPath&,
           ConfigurationSecretOperation operation) {
            return principal == "operator" &&
                (operation == ConfigurationSecretOperation::Write ||
                 operation == ConfigurationSecretOperation::Erase);
        });
    assert(service.SetSecret(secretRule.path, ConfigurationValue("secret-value"), "operator"));
    const auto deniedErase = service.EraseSecret(secretRule.path, "guest");
    assert(!deniedErase && deniedErase.Error().code == ConfigurationErrorCode::Security);
    const auto deniedPublicErase = service.Erase(secretRule.path);
    assert(!deniedPublicErase && deniedPublicErase.Error().code == ConfigurationErrorCode::Security);
    assert(service.Get(secretRule.path).has_value());
    assert(service.EraseSecret(secretRule.path, "operator"));
    assert(!service.Get(secretRule.path).has_value());
    assert(events.back().operation == ConfigurationChangeOperation::Erase);
}

void TestStaleTransactionsAreRejectedWithoutPublishing() {
    ConfigurationService service;
    auto winner = service.BeginTransaction();
    auto stale = service.BeginTransaction();

    winner.Set("render.quality", std::int64_t{3});
    assert(service.Commit(winner));

    stale.Set("render.quality", std::int64_t{1});
    stale.Set("render.shadows", true);
    const auto rejected = service.Commit(stale);
    assert(!rejected);
    assert(rejected.Error().code == ConfigurationErrorCode::Conflict);

    const auto snapshot = service.Snapshot();
    assert(snapshot.revision == 1);
    assert(std::get<std::int64_t>(snapshot.values.at("render.quality").Data()) == 3);
    assert(snapshot.values.find("render.shadows") == snapshot.values.end());
}

void TestNestedLosslessSerializationRoundTrip() {
    ConfigurationValue::Object nested;
    nested.emplace("empty", ConfigurationValue::Array{});
    nested.emplace("unicode-or-utf8", ConfigurationValue(std::string("\xD9\x85\xD8\xB1\xD8\xAD\xD8\xA8\xD8\xA7")));
    nested.emplace("text", ConfigurationValue(std::string("line 1\nline=2\\tail")));
    nested.emplace("precise", ConfigurationValue(1.2345678901234567));
    nested.emplace("minimum-integer", ConfigurationValue(std::numeric_limits<std::int64_t>::min()));

    ConfigurationValue::Array items;
    items.emplace_back(true);
    items.emplace_back(false);
    items.emplace_back(nullptr);
    items.emplace_back(std::int64_t{42});
    items.emplace_back(-0.000000000000000123);
    items.emplace_back(std::string("array item"));
    items.emplace_back(nested);

    ConfigurationValue::Object values;
    values.emplace("enabled", ConfigurationValue(true));
    values.emplace("count", ConfigurationValue(std::int64_t{42}));
    values.emplace("ratio", ConfigurationValue(0.625));
    values.emplace("label", ConfigurationValue(std::string("line 1\nline=2")));
    values.emplace("unset", ConfigurationValue{});
    values.emplace("nested", ConfigurationValue(std::move(nested)));
    values.emplace("items", ConfigurationValue(std::move(items)));

    ConfigurationSerializer serializer;
    const auto encoded = serializer.Serialize(values);
    assert(encoded);
    assert(encoded.Value().rfind("GPC2\n", 0) == 0);

    ConfigurationDeserializer deserializer;
    const auto decoded = deserializer.Deserialize(encoded.Value());
    assert(decoded);
    assert(decoded.Value() == values);
}

void TestMalformedDocumentsAreRejected() {
    ConfigurationDeserializer deserializer;
    assert(!deserializer.Deserialize("GPC2\no2:s1:ai1;s1:ai2;"));
    assert(!deserializer.Deserialize("GPC2\nb2"));
    assert(!deserializer.Deserialize("GPC2\ni999999999999999999999999;"));
    assert(!deserializer.Deserialize("GPC2\ndnan;"));
    assert(!deserializer.Deserialize("GPC2\nntrailing"));
    assert(!deserializer.Deserialize("GPC2\ns5:abc"));
}

void TestLegacyV1ConfigurationRemainsReadable() {
    constexpr std::string_view legacy =
        "# GPlatform Configuration v1\n"
        "enabled=b:true\n"
        "count=i:17\n"
        "ratio=d:0.125\n"
        "label=s:line 1\\0aline\\3d2\n"
        "unset=n:\n";
    ConfigurationDeserializer deserializer;
    const auto decoded = deserializer.Deserialize(legacy);
    assert(decoded);
    assert(std::get<bool>(decoded.Value().at("enabled").Data()));
    assert(std::get<std::int64_t>(decoded.Value().at("count").Data()) == 17);
    assert(std::get<double>(decoded.Value().at("ratio").Data()) == 0.125);
    assert(std::get<std::string>(decoded.Value().at("label").Data()) == "line 1\nline=2");
    assert(decoded.Value().at("unset").IsNull());
}

void TestFileStoreCanReplaceExistingConfiguration() {
    const auto filePath = PrivateTestDirectory() /
                          "gplatform_configuration_roundtrip_test.gpc";
    std::error_code cleanupError;
    std::filesystem::remove(filePath, cleanupError);

    auto store = CreateFileConfigurationStore(filePath.string());
    ConfigurationSnapshot first;
    first.revision = 1;
    first.values.emplace("generation", ConfigurationValue(std::int64_t{1}));
    assert(store->Save(first));

    ConfigurationSnapshot second;
    second.revision = 2;
    second.format_version = 2;
    second.active_profile = "desktop";
    second.value_sources.emplace("generation", "profile:desktop");
    second.value_sources.emplace("nested", "runtime");
    second.values.emplace("generation", ConfigurationValue(std::int64_t{2}));
    second.values.emplace("nested", ConfigurationValue(ConfigurationValue::Array{true, 3.5, "value"}));
    assert(store->Save(second));

    const auto loaded = store->Load();
    assert(loaded);
    assert(loaded.Value().values == second.values);
    assert(loaded.Value().revision == 2);
    assert(loaded.Value().format_version == 2);
    assert(loaded.Value().active_profile == "desktop");
    assert(loaded.Value().value_sources.at("generation") == "profile:desktop");
    assert(loaded.Value().value_sources.at("nested") == "runtime");
    ConfigurationRecovery recovery;
    const auto directRecovery = recovery.Recover(filePath.string(), filePath.string() + ".bak");
    assert(directRecovery);
    assert(directRecovery.Value().revision == 2);
    assert(directRecovery.Value().format_version == 2);
    assert(directRecovery.Value().active_profile == "desktop");
    assert(directRecovery.Value().value_sources == second.value_sources);
    {
        std::ofstream corrupt(filePath, std::ios::binary | std::ios::trunc);
        corrupt << "truncated snapshot";
    }
    const auto recovered = store->Load();
    assert(recovered);
    assert(recovered.Value().revision == 1);
    assert(recovered.Value().format_version == 1);
    const auto backupRecovery = recovery.Recover(filePath.string(), filePath.string() + ".bak");
    assert(backupRecovery);
    assert(backupRecovery.Value().revision == 1);
    assert(recovered.Value().values.at("generation") == ConfigurationValue(std::int64_t{1}));
    std::filesystem::remove(filePath, cleanupError);
    std::filesystem::remove(filePath.string() + ".bak", cleanupError);
}

void TestGpcs2SnapshotsRemainReadableAfterGpcs3Upgrade() {
    const auto filePath = PrivateTestDirectory() /
                          "gplatform_configuration_gpcs2_compatibility_test.gpc";
    ConfigurationValue::Object values;
    values.emplace("legacy", ConfigurationValue(std::string("kept")));
    ConfigurationSerializer serializer;
    const auto encoded = serializer.Serialize(values);
    assert(encoded);
    {
        std::ofstream file(filePath, std::ios::binary | std::ios::trunc);
        file << "GPCS2\n7\n3\n" << encoded.Value();
    }
    auto store = CreateFileConfigurationStore(filePath.string());
    const auto loaded = store->Load();
    assert(loaded);
    assert(loaded.Value().revision == 7);
    assert(loaded.Value().format_version == 3);
    assert(loaded.Value().active_profile.empty());
    assert(loaded.Value().value_sources.empty());
    ConfigurationRecovery recovery;
    const auto recovered = recovery.Recover(filePath.string(), filePath.string() + ".missing-backup");
    assert(recovered);
    assert(recovered.Value().revision == 7);
    assert(recovered.Value().values == values);
    std::error_code cleanupError;
    std::filesystem::remove(filePath, cleanupError);
}

void TestFileStoreRejectsOversizedInputBeforeParsing() {
    const auto filePath = PrivateTestDirectory() /
                          "gplatform_configuration_oversized_test.gpc";
    {
        std::ofstream file(filePath, std::ios::binary | std::ios::trunc);
        assert(file.good());
    }
    std::filesystem::resize_file(filePath, 16u * 1024u * 1024u + 1u);

    auto store = CreateFileConfigurationStore(filePath.string());
    const auto loaded = store->Load();
    assert(!loaded);
    assert(loaded.Error().code == ConfigurationErrorCode::Corrupt);

    std::error_code cleanupError;
    std::filesystem::remove(filePath, cleanupError);
}


void TestConcurrentSavesUseIndependentTemporaryFiles() {
    const auto filePath = PrivateTestDirectory() /
                          "gplatform_configuration_concurrent_test.gpc";
    std::error_code cleanupError;
    std::filesystem::remove(filePath, cleanupError);
    std::filesystem::remove(filePath.string() + ".bak", cleanupError);
    auto store = CreateFileConfigurationStore(filePath.string());
    auto secondStore = CreateFileConfigurationStore(filePath.string());
    std::vector<std::thread> writers;
    std::atomic<bool> unexpectedFailure{false};
    for (std::int64_t i = 1; i <= 8; ++i) {
        auto selectedStore = (i % 2 == 0) ? store : secondStore;
        writers.emplace_back([selectedStore, i, &unexpectedFailure] {
            ConfigurationSnapshot snapshot;
            snapshot.revision = static_cast<std::uint64_t>(i);
            snapshot.values.emplace("writer", ConfigurationValue(i));
            const auto saved = selectedStore->Save(snapshot);
            if (!saved && saved.Error().code != ConfigurationErrorCode::Conflict) {
                unexpectedFailure.store(true, std::memory_order_relaxed);
            }
        });
    }
    for (auto& writer : writers) writer.join();
    assert(!unexpectedFailure.load(std::memory_order_relaxed));
    const auto loaded = store->Load();
    assert(loaded);
    assert(loaded.Value().revision >= 1 && loaded.Value().revision <= 8);
    const auto writer = std::get<std::int64_t>(loaded.Value().values.at("writer").Data());
    assert(writer >= 1 && writer <= 8);
    std::filesystem::remove(filePath, cleanupError);
    std::filesystem::remove(filePath.string() + ".bak", cleanupError);
}


#if !defined(_WIN32)
void TestConcurrentProcessSavesRemainReadable() {
    const auto filePath = PrivateTestDirectory() /
                          "gplatform_configuration_process_concurrent_test.gpc";
    std::error_code cleanupError;
    std::filesystem::remove(filePath, cleanupError);
    std::filesystem::remove(filePath.string() + ".bak", cleanupError);
    const pid_t first = ::fork();
    assert(first >= 0);
    if (first == 0) {
        auto store = CreateFileConfigurationStore(filePath.string());
        for (std::int64_t i = 1; i <= 12; ++i) {
            ConfigurationSnapshot snapshot;
            snapshot.revision = static_cast<std::uint64_t>(i);
            snapshot.values.emplace("process", ConfigurationValue(std::string("first")));
            snapshot.values.emplace("iteration", ConfigurationValue(i));
            const auto saved = store->Save(snapshot);
            if (!saved && saved.Error().code != ConfigurationErrorCode::Conflict) ::_exit(10);
            if (!saved) break;
        }
        ::_exit(0);
    }
    const pid_t second = ::fork();
    assert(second >= 0);
    if (second == 0) {
        auto store = CreateFileConfigurationStore(filePath.string());
        for (std::int64_t i = 1; i <= 12; ++i) {
            ConfigurationSnapshot snapshot;
            snapshot.revision = static_cast<std::uint64_t>(100 + i);
            snapshot.values.emplace("process", ConfigurationValue(std::string("second")));
            snapshot.values.emplace("iteration", ConfigurationValue(i));
            const auto saved = store->Save(snapshot);
            if (!saved && saved.Error().code != ConfigurationErrorCode::Conflict) ::_exit(11);
            if (!saved) break;
        }
        ::_exit(0);
    }
    int firstStatus = 0;
    int secondStatus = 0;
    assert(::waitpid(first, &firstStatus, 0) == first);
    assert(::waitpid(second, &secondStatus, 0) == second);
    assert(WIFEXITED(firstStatus) && WEXITSTATUS(firstStatus) == 0);
    assert(WIFEXITED(secondStatus) && WEXITSTATUS(secondStatus) == 0);

    auto store = CreateFileConfigurationStore(filePath.string());
    const auto primary = store->Load();
    assert(primary);
    assert(primary.Value().revision == 12 || primary.Value().revision == 112);
    assert(primary.Value().values.find("process") != primary.Value().values.end());

    std::filesystem::remove(filePath, cleanupError);
    std::filesystem::remove(filePath.string() + ".bak", cleanupError);
    std::filesystem::remove(filePath.string() + ".lock", cleanupError);
}
#endif



void TestPrimaryReplacementFailureFallsBackToPreviousBackup() {
    const auto filePath = PrivateTestDirectory() /
                          "gplatform_configuration_replace_failure_test.gpc";
    const auto backupPath = std::filesystem::path(filePath.string() + ".bak");
    std::error_code cleanupError;
    std::filesystem::remove_all(filePath, cleanupError);
    std::filesystem::remove(backupPath, cleanupError);

    auto backupStore = CreateFileConfigurationStore(backupPath.string());
    ConfigurationSnapshot previous;
    previous.revision = 31;
    previous.values.emplace("recovered", ConfigurationValue(true));
    assert(backupStore->Save(previous));

    std::filesystem::create_directory(filePath);
    auto store = CreateFileConfigurationStore(filePath.string());
    ConfigurationSnapshot replacement;
    replacement.revision = 32;
    replacement.values.emplace("recovered", ConfigurationValue(false));
    const auto failed = store->Save(replacement);
    assert(!failed);

    const auto recovered = store->Load();
    assert(recovered);
    assert(recovered.Value().revision == 31);
    assert(std::get<bool>(recovered.Value().values.at("recovered").Data()));

    std::filesystem::remove_all(filePath, cleanupError);
    std::filesystem::remove(backupPath, cleanupError);
    std::filesystem::remove(backupPath.string() + ".lock", cleanupError);
    std::filesystem::remove(filePath.string() + ".lock", cleanupError);
}

void TestBackupPublicationFailurePreservesPrimarySnapshot() {
    const auto filePath = PrivateTestDirectory() /
                          "gplatform_configuration_backup_failure_test.gpc";
    const auto backupPath = std::filesystem::path(filePath.string() + ".bak");
    std::error_code cleanupError;
    std::filesystem::remove(filePath, cleanupError);
    std::filesystem::remove_all(backupPath, cleanupError);

    auto store = CreateFileConfigurationStore(filePath.string());
    ConfigurationSnapshot original;
    original.revision = 21;
    original.values.emplace("stable", ConfigurationValue(std::string("original")));
    assert(store->Save(original));

    std::filesystem::create_directory(backupPath);
    ConfigurationSnapshot replacement;
    replacement.revision = 22;
    replacement.values.emplace("stable", ConfigurationValue(std::string("replacement")));
    const auto failed = store->Save(replacement);
    assert(!failed);

    const auto stillOriginal = store->Load();
    assert(stillOriginal);
    assert(stillOriginal.Value().revision == 21);
    assert(std::get<std::string>(stillOriginal.Value().values.at("stable").Data()) == "original");

    std::filesystem::remove(filePath, cleanupError);
    std::filesystem::remove_all(backupPath, cleanupError);
    std::filesystem::remove(filePath.string() + ".lock", cleanupError);
}


void TestFileStoreRejectsStaleAndConflictingWriters() {
    const auto filePath = PrivateTestDirectory() /
                          "gplatform_configuration_stale_writer_test.gpc";
    std::error_code cleanupError;
    std::filesystem::remove(filePath, cleanupError);
    std::filesystem::remove(filePath.string() + ".bak", cleanupError);
    auto store = CreateFileConfigurationStore(filePath.string());

    ConfigurationSnapshot newest;
    newest.revision = 50;
    newest.values.emplace("value", ConfigurationValue(std::int64_t{50}));
    assert(store->Save(newest));

    ConfigurationSnapshot stale;
    stale.revision = 49;
    stale.values.emplace("value", ConfigurationValue(std::int64_t{49}));
    const auto staleResult = store->Save(stale);
    assert(!staleResult);
    assert(staleResult.Error().code == ConfigurationErrorCode::Conflict);

    ConfigurationSnapshot conflicting;
    conflicting.revision = 50;
    conflicting.values.emplace("value", ConfigurationValue(std::int64_t{500}));
    const auto sameRevisionResult = store->Save(conflicting);
    assert(!sameRevisionResult);
    assert(sameRevisionResult.Error().code == ConfigurationErrorCode::Conflict);

    const auto persisted = store->Load();
    assert(persisted);
    assert(persisted.Value().revision == 50);
    assert(std::get<std::int64_t>(persisted.Value().values.at("value").Data()) == 50);

    std::filesystem::remove(filePath, cleanupError);
    std::filesystem::remove(filePath.string() + ".bak", cleanupError);
    std::filesystem::remove(filePath.string() + ".lock", cleanupError);
}

#if !defined(_WIN32)
void TestAbruptProcessTerminationAtEverySaveBoundaryRecoversCommittedSnapshot() {
    const std::vector<ConfigurationSaveStage> stages{
        ConfigurationSaveStage::TemporaryCreated,
        ConfigurationSaveStage::TemporaryWritten,
        ConfigurationSaveStage::TemporaryFlushed,
        ConfigurationSaveStage::BackupCopied,
        ConfigurationSaveStage::BackupFlushed,
        ConfigurationSaveStage::BackupPublished,
        ConfigurationSaveStage::BackupDirectoryFlushed,
        ConfigurationSaveStage::PrimaryReplaced,
        ConfigurationSaveStage::PrimaryDirectoryFlushed
    };
    std::size_t index = 0;
    for (const auto stage : stages) {
        const auto filePath = PrivateTestDirectory() /
            ("gplatform_configuration_crash_recovery_" + std::to_string(index++) + ".gpc");
        std::error_code cleanupError;
        std::filesystem::remove(filePath, cleanupError);
        std::filesystem::remove(filePath.string() + ".bak", cleanupError);
        std::filesystem::remove(filePath.string() + ".lock", cleanupError);
        auto initialStore = CreateFileConfigurationStore(filePath.string());
        ConfigurationSnapshot initial;
        initial.revision = 1;
        initial.values.emplace("generation", ConfigurationValue(std::int64_t{1}));
        assert(initialStore->Save(initial));

        const pid_t child = ::fork();
        assert(child >= 0);
        if (child == 0) {
            auto crashingStore = CreateFileConfigurationStore(filePath.string(),
                [stage](ConfigurationSaveStage current) {
                    if (current == stage) ::_exit(77);
                    return false;
                });
            ConfigurationSnapshot replacement;
            replacement.revision = 2;
            replacement.values.emplace("generation", ConfigurationValue(std::int64_t{2}));
            const auto result = crashingStore->Save(replacement);
            ::_exit(result ? 0 : 78);
        }
        int status = 0;
        assert(::waitpid(child, &status, 0) == child);
        assert(WIFEXITED(status) && WEXITSTATUS(status) == 77);

        auto recoveryStore = CreateFileConfigurationStore(filePath.string());
        const auto recovered = recoveryStore->Load();
        assert(recovered);
        const bool replacementWasPublished =
            stage == ConfigurationSaveStage::PrimaryReplaced ||
            stage == ConfigurationSaveStage::PrimaryDirectoryFlushed;
        assert(recovered.Value().revision == (replacementWasPublished ? 2u : 1u));
        assert(std::get<std::int64_t>(recovered.Value().values.at("generation").Data()) ==
               (replacementWasPublished ? 2 : 1));

        std::filesystem::remove(filePath, cleanupError);
        std::filesystem::remove(filePath.string() + ".bak", cleanupError);
        std::filesystem::remove(filePath.string() + ".lock", cleanupError);
        const auto prefix = filePath.filename().string();
        for (const auto& entry : std::filesystem::directory_iterator(filePath.parent_path())) {
            const auto name = entry.path().filename().string();
            if (name.rfind(prefix + ".tmp.", 0) == 0 || name.rfind(prefix + ".bak.tmp.", 0) == 0)
                std::filesystem::remove(entry.path(), cleanupError);
        }
    }
}
#endif

#if defined(_WIN32)
void TestWindowsAbruptProcessTerminationAtEverySaveBoundary(const std::string& executablePath) {
    const std::vector<ConfigurationSaveStage> stages{
        ConfigurationSaveStage::TemporaryCreated,
        ConfigurationSaveStage::TemporaryWritten,
        ConfigurationSaveStage::TemporaryFlushed,
        ConfigurationSaveStage::BackupCopied,
        ConfigurationSaveStage::BackupFlushed,
        ConfigurationSaveStage::BackupPublished,
        ConfigurationSaveStage::BackupDirectoryFlushed,
        ConfigurationSaveStage::PrimaryReplaced,
        ConfigurationSaveStage::PrimaryDirectoryFlushed
    };
    std::size_t index = 0;
    for (const auto stage : stages) {
        const auto filePath = PrivateTestDirectory() /
            ("gplatform_configuration_windows_crash_" + std::to_string(index++) + ".gpc");
        std::error_code cleanupError;
        std::filesystem::remove(filePath, cleanupError);
        std::filesystem::remove(filePath.string() + ".bak", cleanupError);
        std::filesystem::remove(filePath.string() + ".lock", cleanupError);
        auto initialStore = CreateFileConfigurationStore(filePath.string());
        ConfigurationSnapshot initial;
        initial.revision = 1;
        initial.values.emplace("generation", ConfigurationValue(std::int64_t{1}));
        assert(initialStore->Save(initial));

        std::string command = "\"" + executablePath + "\" --configuration-crash-child \"" +
                              filePath.string() + "\" " + std::to_string(static_cast<int>(stage));
        STARTUPINFOA startup{};
        startup.cb = sizeof(startup);
        PROCESS_INFORMATION process{};
        const BOOL created = ::CreateProcessA(nullptr, command.data(), nullptr, nullptr, FALSE,
                                               CREATE_NO_WINDOW, nullptr, nullptr, &startup, &process);
        assert(created != FALSE);
        ::CloseHandle(process.hThread);
        assert(::WaitForSingleObject(process.hProcess, INFINITE) == WAIT_OBJECT_0);
        DWORD exitCode = 0;
        assert(::GetExitCodeProcess(process.hProcess, &exitCode) != FALSE);
        ::CloseHandle(process.hProcess);
        assert(exitCode == 77);

        auto recoveryStore = CreateFileConfigurationStore(filePath.string());
        const auto recovered = recoveryStore->Load();
        assert(recovered);
        const bool replacementWasPublished =
            stage == ConfigurationSaveStage::PrimaryReplaced ||
            stage == ConfigurationSaveStage::PrimaryDirectoryFlushed;
        assert(recovered.Value().revision == (replacementWasPublished ? 2u : 1u));
        assert(std::get<std::int64_t>(recovered.Value().values.at("generation").Data()) ==
               (replacementWasPublished ? 2 : 1));

        std::filesystem::remove(filePath, cleanupError);
        std::filesystem::remove(filePath.string() + ".bak", cleanupError);
        std::filesystem::remove(filePath.string() + ".lock", cleanupError);
        const auto prefix = filePath.filename().string();
        for (const auto& entry : std::filesystem::directory_iterator(filePath.parent_path())) {
            const auto name = entry.path().filename().string();
            if (name.rfind(prefix + ".tmp.", 0) == 0 || name.rfind(prefix + ".bak.tmp.", 0) == 0)
                std::filesystem::remove(entry.path(), cleanupError);
        }
    }
}
#endif

void TestInjectedSaveErrorsRecoverTheLastCommittedGenerationAtEveryBoundary() {
    const std::vector<ConfigurationSaveStage> stages{
        ConfigurationSaveStage::TemporaryCreated,
        ConfigurationSaveStage::TemporaryWritten,
        ConfigurationSaveStage::TemporaryFlushed,
        ConfigurationSaveStage::BackupCopied,
        ConfigurationSaveStage::BackupFlushed,
        ConfigurationSaveStage::BackupPublished,
        ConfigurationSaveStage::BackupDirectoryFlushed,
        ConfigurationSaveStage::PrimaryReplaced,
        ConfigurationSaveStage::PrimaryDirectoryFlushed
    };
    std::size_t index = 0;
    for (const auto stage : stages) {
        const auto filePath = PrivateTestDirectory() /
            ("gplatform_configuration_injected_failure_" + std::to_string(index++) + ".gpc");
        std::error_code cleanupError;
        std::filesystem::remove(filePath, cleanupError);
        std::filesystem::remove(filePath.string() + ".bak", cleanupError);
        std::filesystem::remove(filePath.string() + ".lock", cleanupError);

        auto initialStore = CreateFileConfigurationStore(filePath.string());
        ConfigurationSnapshot initial;
        initial.revision = 1;
        initial.values.emplace("generation", ConfigurationValue(std::int64_t{1}));
        assert(initialStore->Save(initial));

        auto failingStore = CreateFileConfigurationStore(filePath.string(),
            [stage](ConfigurationSaveStage current) { return current == stage; });
        ConfigurationSnapshot replacement;
        replacement.revision = 2;
        replacement.values.emplace("generation", ConfigurationValue(std::int64_t{2}));
        const auto failed = failingStore->Save(replacement);
        assert(!failed);
        assert(failed.Error().code == ConfigurationErrorCode::Io);

        auto recoveryStore = CreateFileConfigurationStore(filePath.string());
        const auto recovered = recoveryStore->Load();
        assert(recovered);
        const bool replacementWasPublished =
            stage == ConfigurationSaveStage::PrimaryReplaced ||
            stage == ConfigurationSaveStage::PrimaryDirectoryFlushed;
        assert(recovered.Value().revision == (replacementWasPublished ? 2u : 1u));
        assert(std::get<std::int64_t>(recovered.Value().values.at("generation").Data()) ==
               (replacementWasPublished ? 2 : 1));

        std::filesystem::remove(filePath, cleanupError);
        std::filesystem::remove(filePath.string() + ".bak", cleanupError);
        std::filesystem::remove(filePath.string() + ".lock", cleanupError);
        const auto prefix = filePath.filename().string();
        for (const auto& entry : std::filesystem::directory_iterator(filePath.parent_path())) {
            const auto name = entry.path().filename().string();
            if (name.rfind(prefix + ".tmp.", 0) == 0 || name.rfind(prefix + ".bak.tmp.", 0) == 0)
                std::filesystem::remove(entry.path(), cleanupError);
        }
    }
}

void TestSameRevisionSaveRepairsCorruptPrimaryFromBackup() {
    const auto filePath = PrivateTestDirectory() /
                          "gplatform_configuration_same_revision_repair_test.gpc";
    const auto backupPath = std::filesystem::path(filePath.string() + ".bak");
    std::error_code cleanupError;
    std::filesystem::remove(filePath, cleanupError);
    std::filesystem::remove(backupPath, cleanupError);
    std::filesystem::remove(filePath.string() + ".lock", cleanupError);

    auto store = CreateFileConfigurationStore(filePath.string());
    ConfigurationSnapshot first;
    first.revision = 40;
    first.values.emplace("durable", ConfigurationValue(std::string("committed")));
    assert(store->Save(first));

    ConfigurationSnapshot second = first;
    second.revision = 41;
    second.values.insert_or_assign("durable", ConfigurationValue(std::string("newer")));
    assert(store->Save(second));

    // The backup now contains revision 40. Damage the primary, then load the
    // recoverable revision and save it unchanged. Save must heal the primary,
    // not return early merely because the backup already matches.
    {
        std::ofstream corrupt(filePath, std::ios::binary | std::ios::trunc);
        assert(corrupt.good());
        corrupt << "truncated primary";
    }
    const auto recovered = store->Load();
    assert(recovered);
    assert(recovered.Value().revision == 40);
    assert(store->Save(recovered.Value()));
#if !defined(_WIN32)
    struct stat restoredPrimaryInfo{}, restoredBackupInfo{};
    assert(::stat(filePath.c_str(), &restoredPrimaryInfo) == 0);
    assert(::stat(backupPath.c_str(), &restoredBackupInfo) == 0);
    assert((restoredPrimaryInfo.st_mode & 0777) == 0600);
    assert((restoredBackupInfo.st_mode & 0777) == 0600);
#endif

    // Remove the backup so this assertion can only pass if the primary itself
    // was rewritten successfully by the same-revision Save operation.
    std::filesystem::remove(backupPath, cleanupError);
    const auto healedPrimary = store->Load();
    assert(healedPrimary);
    assert(healedPrimary.Value().revision == 40);
    assert(healedPrimary.Value().values == first.values);

    std::filesystem::remove(filePath, cleanupError);
    std::filesystem::remove(filePath.string() + ".lock", cleanupError);
}

void TestCorruptPrimaryRecoversGpcs3ProfileAndProvenanceFromBackup() {
    const auto filePath = PrivateTestDirectory() /
                          "gplatform_configuration_corrupt_primary_gpcs3_test.gpc";
    std::error_code cleanupError;
    std::filesystem::remove(filePath, cleanupError);
    std::filesystem::remove(filePath.string() + ".bak", cleanupError);
    std::filesystem::remove(filePath.string() + ".lock", cleanupError);
    auto store = CreateFileConfigurationStore(filePath.string());

    ConfigurationSnapshot first;
    first.revision = 10;
    first.active_profile = "desktop";
    first.value_sources.emplace("quality", "profile:desktop");
    first.values.emplace("quality", ConfigurationValue(std::string("high")));
    assert(store->Save(first));

    ConfigurationSnapshot second = first;
    second.revision = 11;
    second.values.insert_or_assign("quality", ConfigurationValue(std::string("ultra")));
    assert(store->Save(second));

    {
        std::ofstream corrupt(filePath, std::ios::binary | std::ios::trunc);
        corrupt << "GPCS3\ncorrupt-primary";
    }
    const auto recovered = store->Load();
    assert(recovered);
    assert(recovered.Value().revision == 10);
    assert(recovered.Value().active_profile == "desktop");
    assert(recovered.Value().value_sources.at("quality") == "profile:desktop");
    assert(std::get<std::string>(recovered.Value().values.at("quality").Data()) == "high");

    std::filesystem::remove(filePath, cleanupError);
    std::filesystem::remove(filePath.string() + ".bak", cleanupError);
    std::filesystem::remove(filePath.string() + ".lock", cleanupError);
}

void TestSaveCreatesPrivateStorageDirectory() {
    const auto missingParent = std::filesystem::temp_directory_path() /
                               "gplatform_configuration_missing_parent" / "settings.gpc";
    std::error_code cleanupError;
    std::filesystem::remove_all(missingParent.parent_path(), cleanupError);
    auto store = CreateFileConfigurationStore(missingParent.string());
    ConfigurationSnapshot snapshot;
    snapshot.revision = 9;
    snapshot.values.emplace("must-not-appear", ConfigurationValue(true));
    const auto saved = store->Save(snapshot);
    assert(saved);
    assert(std::filesystem::exists(missingParent));
#if !defined(_WIN32)
    struct stat directoryInfo{}, fileInfo{};
    assert(::stat(missingParent.parent_path().c_str(), &directoryInfo) == 0);
    assert(::stat(missingParent.c_str(), &fileInfo) == 0);
    assert((directoryInfo.st_mode & 0777) == 0700);
    assert((fileInfo.st_mode & 0777) == 0600);
#endif
    std::filesystem::remove_all(missingParent.parent_path(), cleanupError);
}


class TestConfigurationProvider final : public ConfigurationProvider {
    ConfigurationValue::Object values_;
    std::string source_;
public:
    explicit TestConfigurationProvider(ConfigurationValue::Object values, std::string source = "test-provider")
        : values_(std::move(values)), source_(std::move(source)) {}
    std::optional<ConfigurationValue> Get(const std::string& key) const override {
        const auto found = values_.find(key);
        return found == values_.end() ? std::nullopt : std::optional<ConfigurationValue>(found->second);
    }
    std::string SourceName() const override { return source_; }
};

void TestProviderOwnershipRemovalPriorityScopeAndIdentity() {
    ConfigurationService service;
    auto low = std::make_shared<TestConfigurationProvider>(
        ConfigurationValue::Object{{"ui.scale", ConfigurationValue(1.1)},
                                   {"security.locked", ConfigurationValue(true)}},
        "machine-policy");
    auto high = std::make_shared<TestConfigurationProvider>(
        ConfigurationValue::Object{{"ui.scale", ConfigurationValue(1.6)},
                                   {"security.locked", ConfigurationValue(false)}},
        "session-overrides");
    std::weak_ptr<const ConfigurationProvider> lifetime = low;
    assert(service.AddProviderLayer(low, 10, "global"));
    assert(service.AddProviderLayer(high, 20, "ui"));
    assert(!service.AddProviderLayer(high, 30, "ui"));
    assert(std::get<double>(service.Resolve("ui.scale")->Data()) == 1.6);
    // The higher-priority provider is scoped to ui and cannot override global security values.
    assert(std::get<bool>(service.Resolve("security.locked")->Data()));
    assert(service.ResolveWithProvenance("security.locked")->source == "provider:machine-policy");
    low.reset();
    assert(!lifetime.expired());
    assert(service.RemoveProviderLayer("machine-policy"));
    assert(lifetime.expired());
    assert(!service.RemoveProviderLayer("machine-policy"));
    assert(!service.Resolve("security.locked"));
    assert(service.ResolveWithProvenance("ui.scale")->source == "provider:session-overrides");

    ConfigurationResolver resolver;
    auto unnamed = std::make_shared<TestConfigurationProvider>(ConfigurationValue::Object{}, "");
    auto blankIdentity = std::make_shared<TestConfigurationProvider>(ConfigurationValue::Object{}, " \t ");
    assert(!resolver.AddLayer(unnamed));
    assert(!resolver.AddLayer(blankIdentity));
    assert(!resolver.AddLayer(high, 0, ""));
    assert(!resolver.AddLayer(high, 0, "ui..invalid"));
}

class BlockingConfigurationProvider final : public ConfigurationProvider {
    mutable std::mutex mutex_;
    mutable std::condition_variable condition_;
    mutable bool entered_{false};
    mutable bool released_{false};
public:
    std::optional<ConfigurationValue> Get(const std::string&) const override {
        std::unique_lock lock(mutex_);
        entered_ = true;
        condition_.notify_all();
        condition_.wait(lock, [&] { return released_; });
        return ConfigurationValue(true);
    }
    std::string SourceName() const override { return "blocking-provider"; }
    void WaitUntilEntered() const {
        std::unique_lock lock(mutex_);
        condition_.wait(lock, [&] { return entered_; });
    }
    void Release() const {
        std::lock_guard lock(mutex_);
        released_ = true;
        condition_.notify_all();
    }
};

void TestExternalProviderValuesAreValidatedAgainstCurrentSchema() {
    ConfigurationService service;
    ConfigurationRule bounded;
    bounded.path = ConfigurationPath::Parse("audio.volume").Value();
    bounded.expected_type = "double";
    bounded.minimum = 0.0;
    bounded.maximum = 1.0;
    assert(service.Define(bounded));

    auto invalidType = std::make_shared<TestConfigurationProvider>(
        ConfigurationValue::Object{{"audio.volume", ConfigurationValue(std::string("loud"))}},
        "invalid-type-provider");
    assert(service.AddProviderLayer(invalidType, 50));
    assert(!service.Resolve("audio.volume"));
    assert(service.Diagnostics().rejected_updates == 1);
    assert(service.RemoveProviderLayer("invalid-type-provider"));

    auto outOfRange = std::make_shared<TestConfigurationProvider>(
        ConfigurationValue::Object{{"audio.volume", ConfigurationValue(1.5)}},
        "out-of-range-provider");
    assert(service.AddProviderLayer(outOfRange, 50));
    assert(!service.Resolve("audio.volume"));
    assert(service.Diagnostics().rejected_updates == 2);
    assert(service.RemoveProviderLayer("out-of-range-provider"));

    auto nonFinite = std::make_shared<TestConfigurationProvider>(
        ConfigurationValue::Object{{"audio.volume", ConfigurationValue(std::numeric_limits<double>::quiet_NaN())}},
        "non-finite-provider");
    assert(service.AddProviderLayer(nonFinite, 60));
    assert(!service.Resolve("audio.volume"));
    assert(service.Diagnostics().rejected_updates == 3);
    assert(service.RemoveProviderLayer("non-finite-provider"));

    auto valid = std::make_shared<TestConfigurationProvider>(
        ConfigurationValue::Object{{"audio.volume", ConfigurationValue(0.75)}},
        "valid-provider");
    assert(service.AddProviderLayer(valid, 50));
    const auto accepted = service.ResolveWithProvenance("audio.volume");
    assert(accepted);
    assert(std::get<double>(accepted->value.Data()) == 0.75);
    assert(accepted->source == "provider:valid-provider");
    assert(accepted->schema_revision == 1);
    assert(accepted->policy_revision > 0);

    ConfigurationService schemaChange;
    auto initiallyUnconstrained = std::make_shared<TestConfigurationProvider>(
        ConfigurationValue::Object{{"render.quality", ConfigurationValue(std::string("ultra"))}},
        "schema-change-provider");
    assert(schemaChange.AddProviderLayer(initiallyUnconstrained));
    const auto beforeDefinition = schemaChange.ResolveWithProvenance("render.quality");
    assert(beforeDefinition && beforeDefinition->schema_revision == 0);

    ConfigurationRule newContract;
    newContract.path = ConfigurationPath::Parse("render.quality").Value();
    newContract.expected_type = "integer";
    assert(schemaChange.Define(newContract));
    assert(!schemaChange.Resolve("render.quality"));
    assert(schemaChange.Diagnostics().rejected_updates == 1);

    ConfigurationService existingSnapshot;
    const auto existingPath = ConfigurationPath::Parse("window.width").Value();
    assert(existingSnapshot.Set(existingPath, ConfigurationValue(std::string("wide"))));
    ConfigurationRule incompatible;
    incompatible.path = existingPath;
    incompatible.expected_type = "integer";
    const auto rejectedSchema = existingSnapshot.Define(incompatible);
    assert(!rejectedSchema && rejectedSchema.Error().code == ConfigurationErrorCode::TypeMismatch);
    assert(existingSnapshot.Resolve("window.width"));
}

class ContextAwareConfigurationProvider final : public ConfigurationProvider {
public:
    std::optional<ConfigurationValue> Get(const std::string& key) const override {
        (void)key;
        return std::nullopt;
    }
    std::optional<ConfigurationValue> Get(
        const std::string& key, const ConfigurationContext& context) const override {
        if (key != "context.value") return std::nullopt;
        if (context.environment == "production")
            return ConfigurationValue(std::string("invalid-for-production"));
        return ConfigurationValue(std::int64_t{7});
    }
    std::string SourceName() const override { return "context-aware-provider"; }
};

void TestResolutionTracksAndRevalidatesApplicationContext() {
    ConfigurationService service;
    ConfigurationRule rule;
    rule.path = ConfigurationPath::Parse("context.value").Value();
    rule.expected_type = "integer";
    assert(service.Define(rule));
    assert(service.SetContext(ConfigurationContext{"gplatform", "development", "default"}));
    assert(service.ContextRevision() == 1);

    auto provider = std::make_shared<ContextAwareConfigurationProvider>();
    assert(service.AddProviderLayer(provider));
    const auto development = service.ResolveWithProvenance("context.value");
    assert(development);
    assert(std::get<std::int64_t>(development->value.Data()) == 7);
    assert(development->context_revision == 1);

    assert(service.SetContext(ConfigurationContext{"gplatform", "production", "default"}));
    const auto rejectedProduction = service.ResolveWithProvenance("context.value");
    assert(!rejectedProduction);
    assert(service.Diagnostics().rejected_updates == 1);

    assert(service.SetContext(ConfigurationContext{"gplatform", "staging", "default"}));
    const auto staging = service.ResolveWithProvenance("context.value");
    assert(staging);
    assert(std::get<std::int64_t>(staging->value.Data()) == 7);
    assert(staging->context_revision == 3);
    assert(staging->schema_revision == 1);
}

void TestRemovingProviderDuringResolveKeepsInFlightProviderAlive() {
    ConfigurationService service;
    auto provider = std::make_shared<BlockingConfigurationProvider>();
    std::weak_ptr<const ConfigurationProvider> lifetime = provider;
    assert(service.AddProviderLayer(provider));
    std::thread resolving([&] {
        const auto value = service.Resolve("runtime.value");
        assert(value && std::get<bool>(value->Data()));
    });
    provider->WaitUntilEntered();
    provider.reset();
    assert(!lifetime.expired());
    assert(service.RemoveProviderLayer("blocking-provider"));
    assert(!lifetime.expired());
    auto releaseHandle = lifetime.lock();
    assert(releaseHandle);
    static_cast<const BlockingConfigurationProvider&>(*releaseHandle).Release();
    releaseHandle.reset();
    resolving.join();
    assert(lifetime.expired());
    assert(!service.Resolve("runtime.value"));
}

void TestConfigurationLayerPublishesThreadSafeSnapshots() {
    auto layer = std::make_shared<ConfigurationLayer>("runtime-overrides");
    layer->Set("render.quality", ConfigurationValue(std::int64_t{1}));
    const auto stable = layer->Snapshot();
    assert(std::get<std::int64_t>(stable->at("render.quality").Data()) == 1);

    std::atomic<bool> failed{false};
    std::vector<std::thread> readers;
    for (int reader = 0; reader < 4; ++reader) {
        readers.emplace_back([layer, &failed] {
            for (int i = 0; i < 2000; ++i) {
                const auto value = layer->Get("render.quality");
                if (value && !std::holds_alternative<std::int64_t>(value->Data()))
                    failed.store(true, std::memory_order_relaxed);
                if (!layer->Snapshot()) failed.store(true, std::memory_order_relaxed);
            }
        });
    }
    std::thread writer([layer] {
        for (std::int64_t i = 2; i < 2000; ++i) {
            layer->Set("render.quality", ConfigurationValue(i));
            if (i % 3 == 0) layer->Erase("temporary");
            else layer->Set("temporary", ConfigurationValue(true));
        }
    });
    for (auto& reader : readers) reader.join();
    writer.join();
    assert(!failed.load(std::memory_order_relaxed));
    assert(std::get<std::int64_t>(stable->at("render.quality").Data()) == 1);
    assert(layer->SourceName() == "runtime-overrides");
}

void TestProfileActivationAndResolverLifecycle() {
    auto store = CreateMemoryConfigurationStore();
    ConfigurationService service(store);
    ConfigurationProfile first;
    first.name = "desktop";
    first.values.emplace("ui.scale", ConfigurationValue(1.25));
    first.values.emplace("render.mode", ConfigurationValue(std::string("quality")));
    assert(service.RegisterProfile(std::move(first)));

    ConfigurationProfile second;
    second.name = "mobile";
    second.values.emplace("ui.scale", ConfigurationValue(0.9));
    second.values.emplace("mobile.only", ConfigurationValue(true));
    assert(service.RegisterProfile(std::move(second)));
    assert(service.ActivateProfile("desktop"));
    assert(service.Resolve("render.mode").has_value());
    assert(service.ActivateProfile("mobile"));
    assert(!service.Resolve("render.mode").has_value());
    assert(std::get<double>(service.Resolve("ui.scale")->Data()) == 0.9);
    assert(service.Snapshot().active_profile == "mobile");
    assert(service.Snapshot().value_sources.at("ui.scale") == "profile:mobile");
    assert(service.Save());

    ConfigurationService restored(store);
    ConfigurationProfile restoredDesktop;
    restoredDesktop.name = "desktop";
    restoredDesktop.values.emplace("ui.scale", ConfigurationValue(1.25));
    restoredDesktop.values.emplace("render.mode", ConfigurationValue(std::string("quality")));
    assert(restored.RegisterProfile(std::move(restoredDesktop)));
    ConfigurationProfile restoredMobile;
    restoredMobile.name = "mobile";
    restoredMobile.values.emplace("ui.scale", ConfigurationValue(0.9));
    restoredMobile.values.emplace("mobile.only", ConfigurationValue(true));
    assert(restored.RegisterProfile(std::move(restoredMobile)));
    assert(restored.Load());
    assert(restored.Snapshot().active_profile == "mobile");
    assert(restored.Snapshot().value_sources.at("ui.scale") == "profile:mobile");
    assert(restored.ActivateProfile("desktop"));
    assert(!restored.Snapshot().values.contains("mobile.only"));
    assert(restored.Snapshot().active_profile == "desktop");

    auto machinePolicyProvider = std::make_shared<TestConfigurationProvider>(
        ConfigurationValue::Object{{"security.read_only", ConfigurationValue(true)},
                                   {"ui.scale", ConfigurationValue(1.1)}}, "machine-policy");
    auto sessionOverridesProvider = std::make_shared<TestConfigurationProvider>(
        ConfigurationValue::Object{{"ui.scale", ConfigurationValue(1.4)}}, "session-overrides");
    assert(service.AddProviderLayer(machinePolicyProvider, 10));
    assert(service.AddProviderLayer(sessionOverridesProvider, 20));
    assert(std::get<bool>(service.Resolve("security.read_only")->Data()));
    const auto providerResolution = service.ResolveWithProvenance("ui.scale");
    assert(providerResolution);
    assert(std::get<double>(providerResolution->value.Data()) == 1.4);
    assert(providerResolution->source == "provider:session-overrides");
    const auto machineResolution = service.ResolveWithProvenance("security.read_only");
    assert(machineResolution && machineResolution->source == "provider:machine-policy");
    const auto snapshotResolution = restored.ResolveWithProvenance("render.mode");
    assert(snapshotResolution && snapshotResolution->source == "snapshot:profile:desktop");
}

void TestProfileActivationWatcherCanReenterWithoutDeadlock() {
    ConfigurationService service;
    ConfigurationProfile desktop;
    desktop.name = "desktop";
    desktop.values.emplace("display.mode", ConfigurationValue(std::string("wide")));
    assert(service.RegisterProfile(std::move(desktop)));
    ConfigurationProfile mobile;
    mobile.name = "mobile";
    mobile.values.emplace("display.mode", ConfigurationValue(std::string("compact")));
    assert(service.RegisterProfile(std::move(mobile)));

    bool reentered = false;
    service.Watcher().Subscribe([&](const ConfigurationChangedEvent&) {
        if (!reentered) {
            reentered = true;
            const auto nested = service.ActivateProfile("mobile");
            assert(nested);
        }
    });
    assert(service.ActivateProfile("desktop"));
    assert(reentered);
    assert(service.Snapshot().active_profile == "mobile");
    assert(std::get<std::string>(service.Snapshot().values.at("display.mode").Data()) == "compact");
}

void TestLoadRunsAndPersistsRegisteredMigrations() {
    auto store = CreateMemoryConfigurationStore();
    ConfigurationSnapshot oldSnapshot;
    oldSnapshot.revision = 4;
    oldSnapshot.format_version = 1;
    oldSnapshot.values.emplace("old.setting", ConfigurationValue(std::int64_t{7}));
    assert(store->Save(oldSnapshot));

    ConfigurationService service(store);
    assert(service.SetCurrentFormatVersion(2));
    assert(service.RegisterMigration(1, [](ConfigurationSnapshot& snapshot) {
        const auto found = snapshot.values.find("old.setting");
        if (found != snapshot.values.end()) {
            snapshot.values.insert_or_assign("new.setting", found->second);
            snapshot.values.erase(found);
        }
        return ConfigurationResult<void>::Success();
    }));
    assert(service.Load());

    const auto migrated = service.Snapshot();
    assert(migrated.format_version == 2);
    assert(migrated.values.find("old.setting") == migrated.values.end());
    assert(std::get<std::int64_t>(migrated.values.at("new.setting").Data()) == 7);

    const auto persisted = store->Load();
    assert(persisted);
    assert(persisted.Value().format_version == 2);
    assert(persisted.Value().values == migrated.values);
}

void TestNonFiniteNumbersCannotBeSerialized() {
    ConfigurationValue::Object values;
    values.emplace("not-a-number", ConfigurationValue(std::numeric_limits<double>::quiet_NaN()));
    ConfigurationSerializer serializer;
    assert(!serializer.Serialize(values));
}


class ControlledConfigurationStore final : public ConfigurationStore {
    mutable std::mutex mutex_;
    ConfigurationSnapshot snapshot_;
    std::optional<ConfigurationError> loadFailure_;
    std::optional<ConfigurationError> saveFailure_;

public:
    explicit ControlledConfigurationStore(ConfigurationSnapshot initial = {})
        : snapshot_(std::move(initial)) {}

    ConfigurationResult<ConfigurationSnapshot> Load() override {
        std::lock_guard lock(mutex_);
        if (loadFailure_) return *loadFailure_;
        return snapshot_;
    }

    ConfigurationResult<void> Save(const ConfigurationSnapshot& snapshot) override {
        std::lock_guard lock(mutex_);
        if (saveFailure_) return *saveFailure_;
        if (snapshot.revision < snapshot_.revision) {
            return ConfigurationResult<void>::Failure(
                ConfigurationErrorCode::Conflict, "Refusing stale test snapshot");
        }
        snapshot_ = snapshot;
        return {};
    }

    void FailLoad(ConfigurationErrorCode code, std::string message) {
        std::lock_guard lock(mutex_);
        loadFailure_ = ConfigurationError{code, std::move(message), {}};
    }

    void FailSave(ConfigurationErrorCode code, std::string message) {
        std::lock_guard lock(mutex_);
        saveFailure_ = ConfigurationError{code, std::move(message), {}};
    }

    void ClearFailures() {
        std::lock_guard lock(mutex_);
        loadFailure_.reset();
        saveFailure_.reset();
    }

    void Seed(ConfigurationSnapshot snapshot) {
        std::lock_guard lock(mutex_);
        snapshot_ = std::move(snapshot);
    }

    ConfigurationSnapshot StoredSnapshot() const {
        std::lock_guard lock(mutex_);
        return snapshot_;
    }
};

void TestRevisionOverflowRejectsCommitWithoutPublishing() {
    ConfigurationSnapshot maximum;
    maximum.revision = std::numeric_limits<std::uint64_t>::max();
    maximum.values.emplace("stable.value", ConfigurationValue(std::int64_t{7}));
    maximum.value_sources.emplace("stable.value", "persisted");
    auto store = std::make_shared<ControlledConfigurationStore>(maximum);
    ConfigurationService service(store);
    assert(service.Load());

    std::vector<ConfigurationChangedEvent> events;
    service.Watcher().Subscribe(
        [&](const ConfigurationChangedEvent& event) { events.push_back(event); });

    const auto before = service.Snapshot();
    auto transaction = service.BeginTransaction();
    transaction.Set("overflow.new", ConfigurationValue(true));
    const auto rejected = service.Commit(transaction);

    assert(!rejected);
    assert(rejected.Error().code == ConfigurationErrorCode::InvalidArgument);
    assert(!transaction.Committed());
    const auto after = service.Snapshot();
    assert(after.revision == std::numeric_limits<std::uint64_t>::max());
    assert(after.revision == before.revision);
    assert(after.values == before.values);
    assert(after.value_sources == before.value_sources);
    assert(!after.values.contains("overflow.new"));
    assert(events.empty());

    // Define without a default does not advance state revision; a default does.
    ConfigurationRule noDefault;
    noDefault.path = ConfigurationPath::Parse("overflow.schema_only").Value();
    assert(service.Define(noDefault));
    ConfigurationRule withDefault;
    withDefault.path = ConfigurationPath::Parse("overflow.default").Value();
    withDefault.default_value = ConfigurationValue(true);
    const auto defineRejected = service.Define(withDefault);
    assert(!defineRejected);
    assert(defineRejected.Error().code == ConfigurationErrorCode::InvalidArgument);
    assert(!service.Snapshot().values.contains("overflow.default"));
    assert(service.Snapshot().revision == std::numeric_limits<std::uint64_t>::max());
    assert(events.empty());
}

void TestServiceReportsMissingStoreAndPersistenceFailures() {
    ConfigurationService withoutStore;
    const auto load = withoutStore.Load();
    assert(!load && load.Error().code == ConfigurationErrorCode::Unsupported);
    const auto save = withoutStore.Save();
    assert(!save && save.Error().code == ConfigurationErrorCode::Unsupported);

    ConfigurationSnapshot initial;
    initial.revision = 3;
    initial.values.emplace("persisted.value", ConfigurationValue(std::int64_t{3}));
    auto store = std::make_shared<ControlledConfigurationStore>(initial);
    ConfigurationService service(store);
    const auto before = service.Snapshot();

    store->FailLoad(ConfigurationErrorCode::Io, "injected load failure");
    const auto failedLoad = service.Load();
    assert(!failedLoad && failedLoad.Error().code == ConfigurationErrorCode::Io);
    assert(service.Snapshot().revision == before.revision);
    assert(service.Snapshot().values == before.values);

    store->ClearFailures();
    assert(service.Set(ConfigurationPath::Parse("runtime.value").Value(), ConfigurationValue(true)));
    const auto inMemory = service.Snapshot();
    store->FailSave(ConfigurationErrorCode::Io, "injected save failure");
    const auto failedSave = service.Save();
    assert(!failedSave && failedSave.Error().code == ConfigurationErrorCode::Io);
    assert(service.Snapshot().revision == inMemory.revision);
    assert(service.Snapshot().values == inMemory.values);
    assert(store->StoredSnapshot().revision == initial.revision);
}

void TestServiceCommitValidationRejectsAtomicallyAndUpdatesDiagnostics() {
    ConfigurationService service;

    ConfigurationRule required;
    required.path = ConfigurationPath::Parse("security.enabled").Value();
    required.expected_type = "boolean";
    required.required = true;
    assert(service.Define(required));

    ConfigurationRule bounded;
    bounded.path = ConfigurationPath::Parse("audio.volume").Value();
    bounded.expected_type = "double";
    bounded.minimum = 0.0;
    bounded.maximum = 1.0;
    assert(service.Define(bounded));

    assert(service.Set(ConfigurationPath::Parse("security.enabled").Value(), ConfigurationValue(true)));
    assert(service.Set(ConfigurationPath::Parse("audio.volume").Value(), ConfigurationValue(0.5)));
    const auto baseline = service.Snapshot();

    auto wrongType = service.BeginTransaction();
    wrongType.Set("security.enabled", ConfigurationValue(std::string("yes")));
    wrongType.Set("must.not.publish", ConfigurationValue(true));
    const auto rejectedType = service.Commit(wrongType);
    assert(!rejectedType && rejectedType.Error().code == ConfigurationErrorCode::TypeMismatch);
    assert(rejectedType.Error().path == "security.enabled");
    assert(service.Snapshot().revision == baseline.revision);
    assert(service.Snapshot().values == baseline.values);
    assert(!service.Get(ConfigurationPath::Parse("must.not.publish").Value()).has_value());

    auto missingRequired = service.BeginTransaction();
    missingRequired.Erase("security.enabled");
    const auto rejectedMissing = service.Commit(missingRequired);
    assert(!rejectedMissing && rejectedMissing.Error().code == ConfigurationErrorCode::ValidationFailed);
    assert(service.Snapshot().revision == baseline.revision);
    assert(service.Snapshot().values == baseline.values);

    const auto rejectedBound = service.Set(
        ConfigurationPath::Parse("audio.volume").Value(), ConfigurationValue(1.5));
    assert(!rejectedBound && rejectedBound.Error().code == ConfigurationErrorCode::ValidationFailed);
    assert(service.Snapshot().revision == baseline.revision);
    assert(service.Snapshot().values == baseline.values);

    const auto diagnostics = service.Diagnostics();
    assert(diagnostics.rejected_updates == 3);
    assert(!diagnostics.last_error.empty());

    const auto invalidPath = service.Set(ConfigurationPath{}, ConfigurationValue(true));
    assert(!invalidPath && invalidPath.Error().code == ConfigurationErrorCode::InvalidPath);
}

void TestServiceLoadRejectsFutureAndStaleSnapshotsWithoutPublishing() {
    ConfigurationSnapshot future;
    future.revision = 8;
    future.format_version = 99;
    future.values.emplace("future.value", ConfigurationValue(true));
    auto futureStore = std::make_shared<ControlledConfigurationStore>(future);
    ConfigurationService futureService(futureStore);
    const auto unsupported = futureService.Load();
    assert(!unsupported && unsupported.Error().code == ConfigurationErrorCode::Unsupported);
    assert(futureService.Snapshot().revision == 0);
    assert(futureService.Snapshot().values.empty());

    ConfigurationSnapshot stale;
    stale.revision = 0;
    stale.values.emplace("persisted.value", ConfigurationValue(std::int64_t{1}));
    auto staleStore = std::make_shared<ControlledConfigurationStore>(stale);
    ConfigurationService staleService(staleStore);
    assert(staleService.Set(ConfigurationPath::Parse("newer.value").Value(), ConfigurationValue(true)));
    const auto before = staleService.Snapshot();
    const auto conflict = staleService.Load();
    assert(!conflict && conflict.Error().code == ConfigurationErrorCode::Conflict);
    assert(staleService.Snapshot().revision == before.revision);
    assert(staleService.Snapshot().values == before.values);

    ConfigurationSnapshot invalidSchemaSnapshot;
    invalidSchemaSnapshot.revision = 6;
    invalidSchemaSnapshot.values.emplace("schema.protected", ConfigurationValue(std::string("wrong")));
    auto invalidSchemaStore = std::make_shared<ControlledConfigurationStore>(invalidSchemaSnapshot);
    ConfigurationService invalidSchemaService(invalidSchemaStore);
    ConfigurationRule protectedRule;
    protectedRule.path = ConfigurationPath::Parse("schema.protected").Value();
    protectedRule.expected_type = "boolean";
    assert(invalidSchemaService.Define(protectedRule));
    const auto invalidLoadedValues = invalidSchemaService.Load();
    assert(!invalidLoadedValues && invalidLoadedValues.Error().code == ConfigurationErrorCode::TypeMismatch);
    assert(invalidSchemaService.Snapshot().revision == 0);
    assert(invalidSchemaService.Snapshot().values.empty());
}

void TestServiceMigrationFailuresAreTransactionalAndSuccessfulChainsPersist() {
    ConfigurationSnapshot legacy;
    legacy.revision = 12;
    legacy.format_version = 1;
    legacy.values.emplace("legacy.value", ConfigurationValue(std::int64_t{7}));

    auto missingStore = std::make_shared<ControlledConfigurationStore>(legacy);
    ConfigurationService missingMigration(missingStore);
    assert(missingMigration.SetCurrentFormatVersion(2));
    const auto missing = missingMigration.Load();
    assert(!missing && missing.Error().code == ConfigurationErrorCode::Unsupported);
    assert(missingMigration.Snapshot().revision == 0);
    assert(missingStore->StoredSnapshot().format_version == 1);

    auto callbackFailureStore = std::make_shared<ControlledConfigurationStore>(legacy);
    ConfigurationService callbackFailure(callbackFailureStore);
    assert(callbackFailure.SetCurrentFormatVersion(2));
    assert(callbackFailure.RegisterMigration(1, [](ConfigurationSnapshot& candidate) {
        candidate.values.insert_or_assign("partially.changed", ConfigurationValue(true));
        return ConfigurationResult<void>::Failure(
            ConfigurationErrorCode::ValidationFailed, "injected migration failure");
    }));
    const auto failedMigration = callbackFailure.Load();
    assert(!failedMigration && failedMigration.Error().code == ConfigurationErrorCode::ValidationFailed);
    assert(callbackFailure.Snapshot().revision == 0);
    assert(callbackFailure.Snapshot().values.empty());
    assert(callbackFailureStore->StoredSnapshot().values == legacy.values);
    assert(callbackFailureStore->StoredSnapshot().format_version == 1);

    auto persistenceFailureStore = std::make_shared<ControlledConfigurationStore>(legacy);
    ConfigurationService persistenceFailure(persistenceFailureStore);
    assert(persistenceFailure.SetCurrentFormatVersion(3));
    assert(persistenceFailure.RegisterMigration(1, [](ConfigurationSnapshot& candidate) {
        candidate.values.insert_or_assign("middle.value", ConfigurationValue(std::int64_t{8}));
        candidate.values.erase("legacy.value");
        return ConfigurationResult<void>::Success();
    }));
    assert(persistenceFailure.RegisterMigration(2, [](ConfigurationSnapshot& candidate) {
        candidate.values.insert_or_assign("current.value", ConfigurationValue(std::int64_t{9}));
        candidate.values.erase("middle.value");
        return ConfigurationResult<void>::Success();
    }));
    persistenceFailureStore->FailSave(ConfigurationErrorCode::Io, "migration persistence failure");
    const auto failedPersistence = persistenceFailure.Load();
    assert(!failedPersistence && failedPersistence.Error().code == ConfigurationErrorCode::Io);
    assert(persistenceFailure.Snapshot().revision == 0);
    assert(persistenceFailure.Snapshot().values.empty());
    assert(persistenceFailureStore->StoredSnapshot().revision == legacy.revision);
    assert(persistenceFailureStore->StoredSnapshot().format_version == 1);
    assert(persistenceFailureStore->StoredSnapshot().values == legacy.values);

    persistenceFailureStore->ClearFailures();
    assert(persistenceFailure.Load());
    const auto migrated = persistenceFailure.Snapshot();
    assert(migrated.revision == 13);
    assert(migrated.format_version == 3);
    assert(!migrated.values.contains("legacy.value"));
    assert(!migrated.values.contains("middle.value"));
    assert(std::get<std::int64_t>(migrated.values.at("current.value").Data()) == 9);
    const auto persisted = persistenceFailureStore->StoredSnapshot();
    assert(persisted.revision == 13);
    assert(persisted.format_version == 3);
    assert(persisted.values == migrated.values);
}

void TestConcurrentServiceCommitsPreserveEveryWriteAndNotification() {
    ConfigurationService service;
    constexpr int threadCount = 6;
    constexpr int writesPerThread = 24;
    constexpr int expectedWrites = threadCount * writesPerThread;

    std::atomic<bool> start{false};
    std::atomic<bool> writersDone{false};
    std::atomic<bool> unexpectedFailure{false};
    std::atomic<int> notifications{0};
    std::atomic<int> observedRevisionRegressions{0};
    service.Watcher().Subscribe([&](const ConfigurationChangedEvent&) {
        notifications.fetch_add(1, std::memory_order_relaxed);
    });

    std::thread reader([&] {
        std::uint64_t previousRevision = 0;
        while (!writersDone.load(std::memory_order_acquire)) {
            const auto snapshot = service.Snapshot();
            if (snapshot.revision < previousRevision || snapshot.values.size() > snapshot.revision)
                observedRevisionRegressions.fetch_add(1, std::memory_order_relaxed);
            previousRevision = snapshot.revision;
            std::this_thread::yield();
        }
    });

    std::vector<std::thread> writers;
    writers.reserve(threadCount);
    for (int threadIndex = 0; threadIndex < threadCount; ++threadIndex) {
        writers.emplace_back([&, threadIndex] {
            while (!start.load(std::memory_order_acquire)) std::this_thread::yield();
            for (int writeIndex = 0; writeIndex < writesPerThread; ++writeIndex) {
                const std::string key = "parallel.worker" + std::to_string(threadIndex) +
                                        ".entry" + std::to_string(writeIndex);
                bool committed = false;
                for (int attempt = 0; attempt < expectedWrites && !committed; ++attempt) {
                    auto transaction = service.BeginTransaction();
                    transaction.Set(key, ConfigurationValue(
                        static_cast<std::int64_t>(threadIndex * writesPerThread + writeIndex)));
                    const auto result = service.Commit(transaction);
                    if (result) {
                        committed = true;
                    } else if (result.Error().code == ConfigurationErrorCode::Conflict) {
                        std::this_thread::yield();
                    } else {
                        unexpectedFailure.store(true, std::memory_order_relaxed);
                        break;
                    }
                }
                if (!committed) unexpectedFailure.store(true, std::memory_order_relaxed);
            }
        });
    }

    start.store(true, std::memory_order_release);
    for (auto& writer : writers) writer.join();
    writersDone.store(true, std::memory_order_release);
    reader.join();

    const auto finalSnapshot = service.Snapshot();
    assert(!unexpectedFailure.load(std::memory_order_relaxed));
    assert(observedRevisionRegressions.load(std::memory_order_relaxed) == 0);
    assert(finalSnapshot.revision == static_cast<std::uint64_t>(expectedWrites));
    assert(finalSnapshot.values.size() == static_cast<std::size_t>(expectedWrites));
    assert(notifications.load(std::memory_order_relaxed) == expectedWrites);
    for (int threadIndex = 0; threadIndex < threadCount; ++threadIndex) {
        for (int writeIndex = 0; writeIndex < writesPerThread; ++writeIndex) {
            const std::string key = "parallel.worker" + std::to_string(threadIndex) +
                                    ".entry" + std::to_string(writeIndex);
            assert(finalSnapshot.values.contains(key));
        }
    }
}

void TestCommittedTransactionCannotBeReusedAndWatcherCanReenter() {
    ConfigurationService service;
    std::atomic<int> notifications{0};
    service.Watcher().Subscribe([&](const ConfigurationChangedEvent&) {
        const int count = notifications.fetch_add(1, std::memory_order_relaxed);
        if (count == 0) {
            const auto nested = service.Set(
                ConfigurationPath::Parse("watcher.reentered").Value(), ConfigurationValue(true));
            assert(nested);
        }
    });

    auto transaction = service.BeginTransaction();
    transaction.Set("watcher.initial", ConfigurationValue(true));
    assert(service.Commit(transaction));
    assert(transaction.Committed());
    const auto reused = service.Commit(transaction);
    assert(!reused && reused.Error().code == ConfigurationErrorCode::Conflict);

    const auto snapshot = service.Snapshot();
    assert(snapshot.revision == 2);
    assert(snapshot.values.contains("watcher.initial"));
    assert(snapshot.values.contains("watcher.reentered"));
    assert(notifications.load(std::memory_order_relaxed) == 2);
}

void TestFailedProfileActivationLeavesActiveProfileAndStateUntouched() {
    ConfigurationService service;
    ConfigurationRule rule;
    rule.path = ConfigurationPath::Parse("display.enabled").Value();
    rule.expected_type = "boolean";
    assert(service.Define(rule));

    ConfigurationProfile valid;
    valid.name = "valid";
    valid.values.emplace("display.enabled", ConfigurationValue(true));
    assert(service.RegisterProfile(std::move(valid)));

    ConfigurationProfile invalid;
    invalid.name = "invalid";
    invalid.values.emplace("display.enabled", ConfigurationValue(std::string("not-a-boolean")));
    invalid.values.emplace("partial.profile.value", ConfigurationValue(true));
    assert(service.RegisterProfile(std::move(invalid)));

    assert(service.ActivateProfile("valid"));
    const auto before = service.Snapshot();
    const auto failed = service.ActivateProfile("invalid");
    assert(!failed && failed.Error().code == ConfigurationErrorCode::TypeMismatch);
    const auto after = service.Snapshot();
    assert(after.revision == before.revision);
    assert(after.active_profile == "valid");
    assert(after.values == before.values);
    assert(after.values.contains("display.enabled"));
    assert(!after.values.contains("partial.profile.value"));

    const auto missing = service.ActivateProfile("does-not-exist");
    assert(!missing && missing.Error().code == ConfigurationErrorCode::NotFound);
    assert(service.Snapshot().active_profile == "valid");
}



void TestServiceEraseEventsAndPublicLifecycleValidation() {
    ConfigurationService service;
    const auto path = ConfigurationPath::Parse("ui.scale").Value();
    std::vector<ConfigurationChangedEvent> events;
    const auto subscription = service.Watcher().Subscribe(
        [&](const ConfigurationChangedEvent& event) { events.push_back(event); });

    assert(service.Set(path, ConfigurationValue(1.0)));
    assert(service.Set(path, ConfigurationValue(1.5)));
    assert(service.Erase(path));
    assert(!service.Get(path).has_value());
    assert(!service.Snapshot().values.contains("ui.scale"));
    assert(!service.Snapshot().value_sources.contains("ui.scale"));
    assert(events.size() == 3);
    assert(events[0].key == "ui.scale");
    assert(events[0].old_value.IsNull());
    assert(std::get<double>(events[0].new_value.Data()) == 1.0);
    assert(events[0].revision == 1);
    assert(std::get<double>(events[1].old_value.Data()) == 1.0);
    assert(std::get<double>(events[1].new_value.Data()) == 1.5);
    assert(events[1].revision == 2);
    assert(std::get<double>(events[2].old_value.Data()) == 1.5);
    assert(events[2].new_value.IsNull());
    assert(events[2].operation == ConfigurationChangeOperation::Erase);
    assert(events[2].revision == 3);
    assert(service.Watcher().Unsubscribe(subscription));
    assert(!service.Watcher().Unsubscribe(subscription));
    assert(service.Set(path, ConfigurationValue(2.0)));
    assert(events.size() == 3);

    ConfigurationService lifecycle;
    assert(!lifecycle.SetCurrentFormatVersion(0));
    assert(lifecycle.SetCurrentFormatVersion(2));
    const auto backwards = lifecycle.SetCurrentFormatVersion(1);
    assert(!backwards && backwards.Error().code == ConfigurationErrorCode::InvalidArgument);

    const auto emptyMigration = lifecycle.RegisterMigration(1, {});
    assert(!emptyMigration && emptyMigration.Error().code == ConfigurationErrorCode::InvalidArgument);
    const auto migration = [](ConfigurationSnapshot&) { return ConfigurationResult<void>::Success(); };
    assert(lifecycle.RegisterMigration(1, migration));
    const auto duplicateMigration = lifecycle.RegisterMigration(1, migration);
    assert(!duplicateMigration && duplicateMigration.Error().code == ConfigurationErrorCode::InvalidArgument);

    ConfigurationProfile unnamed;
    const auto invalidProfile = lifecycle.RegisterProfile(std::move(unnamed));
    assert(!invalidProfile && invalidProfile.Error().code == ConfigurationErrorCode::InvalidArgument);

    ConfigurationRule defaulted;
    defaulted.path = ConfigurationPath::Parse("startup.count").Value();
    defaulted.default_value = ConfigurationValue(std::int64_t{5});
    assert(lifecycle.Define(defaulted));
    assert(std::get<std::int64_t>(
        lifecycle.Get(ConfigurationPath::Parse("startup.count").Value())->Data()) == 5);

    const auto duplicateRule = lifecycle.Define(defaulted);
    assert(!duplicateRule && duplicateRule.Error().code == ConfigurationErrorCode::Conflict);

    ConfigurationRule invalidBounds;
    invalidBounds.path = ConfigurationPath::Parse("invalid.range").Value();
    invalidBounds.minimum = 2.0;
    invalidBounds.maximum = 1.0;
    const auto rejectedRule = lifecycle.Define(invalidBounds);
    assert(!rejectedRule && rejectedRule.Error().code == ConfigurationErrorCode::InvalidArgument);
}


void TestDefinePublishesSchemaAndDefaultAtomically() {
    ConfigurationService service;

    ConfigurationRule invalidType;
    invalidType.path = ConfigurationPath::Parse("atomic.invalid_type").Value();
    invalidType.expected_type = "integer";
    invalidType.default_value = ConfigurationValue(std::string("not-an-integer"));
    const auto rejectedType = service.Define(invalidType);
    assert(!rejectedType && rejectedType.Error().code == ConfigurationErrorCode::TypeMismatch);
    assert(service.Snapshot().revision == 0);
    assert(service.Set(invalidType.path, ConfigurationValue(std::string("still-unconstrained"))));

    ConfigurationRule invalidRange;
    invalidRange.path = ConfigurationPath::Parse("atomic.invalid_range").Value();
    invalidRange.expected_type = "integer";
    invalidRange.minimum = 10.0;
    invalidRange.maximum = 20.0;
    invalidRange.default_value = ConfigurationValue(std::int64_t{5});
    const auto rejectedRange = service.Define(invalidRange);
    assert(!rejectedRange && rejectedRange.Error().code == ConfigurationErrorCode::ValidationFailed);
    assert(service.Set(invalidRange.path, ConfigurationValue(std::string("schema-was-not-published"))));

    ConfigurationRule missingRequired;
    missingRequired.path = ConfigurationPath::Parse("atomic.required").Value();
    missingRequired.expected_type = "integer";
    missingRequired.required = true;
    missingRequired.default_value = ConfigurationValue{};
    const auto rejectedRequired = service.Define(missingRequired);
    assert(!rejectedRequired && rejectedRequired.Error().code == ConfigurationErrorCode::TypeMismatch);
    assert(service.Set(missingRequired.path, ConfigurationValue(std::string("required-rule-was-not-published"))));

    ConfigurationService successful;
    std::vector<ConfigurationChangedEvent> events;
    successful.Watcher().Subscribe([&](const ConfigurationChangedEvent& event) {
        events.push_back(event);
    });
    ConfigurationRule defaulted;
    defaulted.path = ConfigurationPath::Parse("atomic.defaulted").Value();
    defaulted.expected_type = "integer";
    defaulted.required = true;
    defaulted.minimum = 1.0;
    defaulted.maximum = 9.0;
    defaulted.default_value = ConfigurationValue(std::int64_t{4});
    assert(successful.Define(defaulted));
    const auto snapshot = successful.Snapshot();
    assert(snapshot.revision == 1);
    assert(std::get<std::int64_t>(snapshot.values.at("atomic.defaulted").Data()) == 4);
    assert(events.size() == 1);
    assert(events.front().revision == 1);
    assert(events.front().old_value.IsNull());
    assert(std::get<std::int64_t>(events.front().new_value.Data()) == 4);
}

void TestConcurrentDefineSetAndLoadRemainConsistent() {
    const auto filePath = PrivateTestDirectory() / "gplatform_configuration_define_load_race.gpc";
    std::error_code cleanupError;
    std::filesystem::remove(filePath, cleanupError);
    std::filesystem::remove(filePath.string() + ".bak", cleanupError);

    auto store = CreateFileConfigurationStore(filePath.string());
    ConfigurationSnapshot persisted;
    persisted.revision = 1;
    persisted.values.emplace("persisted.seed", ConfigurationValue(std::int64_t{1}));
    assert(store->Save(persisted));

    ConfigurationService service(store);
    assert(service.Load());
    std::atomic<bool> unexpectedFailure{false};
    std::thread definitions([&] {
        for (int i = 0; i < 80; ++i) {
            ConfigurationRule rule;
            rule.path = ConfigurationPath::Parse("concurrent.definition_" + std::to_string(i)).Value();
            rule.expected_type = "integer";
            rule.default_value = ConfigurationValue(static_cast<std::int64_t>(i));
            const auto result = service.Define(std::move(rule));
            if (!result) unexpectedFailure.store(true, std::memory_order_relaxed);
        }
    });
    std::thread writes([&] {
        for (int i = 0; i < 160; ++i) {
            const auto path = ConfigurationPath::Parse("concurrent.runtime").Value();
            const auto result = service.Set(path, ConfigurationValue(static_cast<std::int64_t>(i)));
            if (!result) unexpectedFailure.store(true, std::memory_order_relaxed);
        }
    });
    std::thread loads([&] {
        for (int i = 0; i < 80; ++i) {
            const auto result = service.Load();
            if (!result && result.Error().code != ConfigurationErrorCode::Conflict)
                unexpectedFailure.store(true, std::memory_order_relaxed);
        }
    });

    definitions.join();
    writes.join();
    loads.join();
    assert(!unexpectedFailure.load(std::memory_order_relaxed));

    const auto finalSnapshot = service.Snapshot();
    assert(finalSnapshot.values.contains("concurrent.runtime"));
    for (int i = 0; i < 80; ++i) {
        const auto key = "concurrent.definition_" + std::to_string(i);
        assert(finalSnapshot.values.contains(key));
        assert(std::get<std::int64_t>(finalSnapshot.values.at(key).Data()) == i);
    }
    std::filesystem::remove(filePath, cleanupError);
    std::filesystem::remove(filePath.string() + ".bak", cleanupError);
}

} // namespace


void TestStandardLayerPrecedenceEnforcementAndExtendedContext() {
    ConfigurationService service;
    ConfigurationRule rule;
    rule.path = ConfigurationPath::Parse("policy.value").Value();
    rule.expected_type = "integer";
    assert(service.Define(rule));

    auto defaults = std::make_shared<TestConfigurationProvider>(
        ConfigurationValue::Object{{"policy.value", ConfigurationValue(std::int64_t{1})}}, "defaults");
    auto user = std::make_shared<TestConfigurationProvider>(
        ConfigurationValue::Object{{"policy.value", ConfigurationValue(std::int64_t{2})}}, "user");
    auto task = std::make_shared<TestConfigurationProvider>(
        ConfigurationValue::Object{{"policy.value", ConfigurationValue(std::int64_t{3})}}, "task");
    auto enforced = std::make_shared<TestConfigurationProvider>(
        ConfigurationValue::Object{{"policy.value", ConfigurationValue(std::int64_t{4})}}, "enforced-policy");

    // Register in reverse precedence order: the result must not depend on insertion order.
    assert(service.AddProviderLayer(task, ConfigurationLayerKind::Task));
    assert(service.AddProviderLayer(user, ConfigurationLayerKind::User));
    assert(service.AddProviderLayer(defaults, ConfigurationLayerKind::Defaults));
    auto ordinary = service.ResolveWithProvenance("policy.value");
    assert(ordinary && std::get<std::int64_t>(ordinary->value.Data()) == 3);
    assert(ordinary->layer_kind == ConfigurationLayerKind::Task);
    assert(ordinary->precedence == ConfigurationLayerPrecedence(ConfigurationLayerKind::Task));
    assert(!ordinary->enforced);
    assert(ordinary->decision_trace.size() == 3);

    assert(service.AddProviderLayer(enforced, ConfigurationLayerKind::Defaults, "global",
                                    ConfigurationOverridePolicy::Enforced));
    auto constrained = service.ResolveWithProvenance("policy.value");
    assert(constrained && std::get<std::int64_t>(constrained->value.Data()) == 4);
    assert(constrained->source == "provider:enforced-policy");
    assert(constrained->enforced);
    bool sawBlockedCandidate = false;
    for (const auto& decision : constrained->decision_trace)
        if (decision.identity == "task")
            sawBlockedCandidate = decision.reason == "blocked_by_enforced_policy";
    assert(sawBlockedCandidate);

    ConfigurationContext context{"gplatform", "development", "default"};
    context.device = "device-17";
    context.workspace = "workspace-main";
    context.session = "session-9";
    context.task = "build";
    context.tenant = "tenant-a";
    context.policy_scope = "organization/security";
    assert(service.SetContext(context));
    assert(service.ContextRevision() == 1);
    context.task = "test";
    assert(service.SetContext(context));
    assert(service.ContextRevision() == 2);
}

void TestProfileActivationPublishesOneConsistentSnapshot() {
    auto backingStore = CreateMemoryConfigurationStore();
    ConfigurationService service(backingStore);
    ConfigurationProfile first;
    first.name = "profile-a";
    first.values.emplace("state.mode", ConfigurationValue(std::string("A")));
    first.values.emplace("state.level", ConfigurationValue(std::int64_t{1}));
    assert(service.RegisterProfile(first));
    ConfigurationProfile second;
    second.name = "profile-b";
    second.values.emplace("state.mode", ConfigurationValue(std::string("B")));
    second.values.emplace("state.level", ConfigurationValue(std::int64_t{2}));
    assert(service.RegisterProfile(second));
    assert(service.ActivateProfile("profile-a"));

    std::atomic<bool> finished{false};
    std::atomic<bool> inconsistent{false};
    std::thread writer([&] {
        for (int i = 0; i < 500; ++i) {
            const auto activated = service.ActivateProfile((i % 2) == 0 ? "profile-b" : "profile-a");
            if (!activated) inconsistent.store(true, std::memory_order_relaxed);
        }
        finished.store(true, std::memory_order_release);
    });
    std::vector<std::thread> readers;
    for (int i = 0; i < 3; ++i) {
        readers.emplace_back([&] {
            while (!finished.load(std::memory_order_acquire)) {
                const auto snapshot = service.Snapshot();
                const auto mode = snapshot.values.find("state.mode");
                const auto level = snapshot.values.find("state.level");
                if (mode == snapshot.values.end() || level == snapshot.values.end()) {
                    inconsistent.store(true, std::memory_order_relaxed);
                    continue;
                }
                const auto* modeValue = std::get_if<std::string>(&mode->second.Data());
                const auto* levelValue = std::get_if<std::int64_t>(&level->second.Data());
                const bool isA = snapshot.active_profile == "profile-a";
                const bool isB = snapshot.active_profile == "profile-b";
                if (!modeValue || !levelValue || (!isA && !isB) ||
                    (isA && (*modeValue != "A" || *levelValue != 1 ||
                             snapshot.value_sources.at("state.mode") != "profile-a")) ||
                    (isB && (*modeValue != "B" || *levelValue != 2 ||
                             snapshot.value_sources.at("state.mode") != "profile-b")))
                    inconsistent.store(true, std::memory_order_relaxed);
            }
        });
    }
    writer.join();
    for (auto& reader : readers) reader.join();
    assert(!inconsistent.load(std::memory_order_relaxed));
    assert(service.Save());
    const auto persisted = service.Snapshot();
    assert(persisted.active_profile == "profile-a" || persisted.active_profile == "profile-b");
    const auto durable = backingStore->Load();
    assert(durable);
    assert(durable.Value().active_profile == persisted.active_profile);
    assert(durable.Value().values == persisted.values);
    assert(durable.Value().value_sources == persisted.value_sources);
}


void TestNoOpCommitsDoNotAdvanceRevisionOrNotify() {
    ConfigurationService service;
    std::size_t notifications = 0;
    const auto subscription = service.Watcher().Subscribe([&](const ConfigurationChangedEvent&) {
        ++notifications;
    });
    const auto path = ConfigurationPath::Parse("runtime.enabled").Value();
    auto initial = service.Set(path, ConfigurationValue(true));
    assert(initial);
    const auto committed = service.Snapshot();
    assert(committed.revision == 1);
    assert(notifications == 1);

    auto empty = service.BeginTransaction();
    auto emptyCommit = service.Commit(empty);
    assert(emptyCommit);
    assert(empty.Committed());
    assert(service.Snapshot().revision == committed.revision);
    assert(notifications == 1);

    auto sameValue = service.Set(path, ConfigurationValue(true));
    assert(sameValue);
    assert(service.Snapshot().revision == committed.revision);
    assert(notifications == 1);

    auto absentErase = service.Erase(ConfigurationPath::Parse("runtime.not_present").Value());
    assert(absentErase);
    assert(service.Snapshot().revision == committed.revision);
    assert(notifications == 1);

    service.Watcher().Unsubscribe(subscription);
}


void TestNonFiniteNumbersAreRejectedWithoutNumericBounds() {
    ConfigurationService service;
    ConfigurationRule rule;
    rule.path = ConfigurationPath::Parse("metrics.unbounded").Value();
    rule.expected_type = "number";
    auto defined = service.Define(rule);
    assert(defined);
    const auto path = ConfigurationPath::Parse("metrics.unbounded").Value();
    const double invalidValues[] = {
        std::numeric_limits<double>::quiet_NaN(),
        std::numeric_limits<double>::infinity(),
        -std::numeric_limits<double>::infinity()
    };
    for (const auto value : invalidValues) {
        auto result = service.Set(path, ConfigurationValue(value));
        assert(!result);
        assert(result.Error().code == ConfigurationErrorCode::ValidationFailed);
        assert(service.Snapshot().revision == 0);
        assert(!service.Get(path));
    }
}


void TestLoadPublishesTypedChangeEventsForRestoredValues() {
    auto store = CreateMemoryConfigurationStore();
    ConfigurationService service(store);
    ConfigurationRule rule;
    rule.path = ConfigurationPath::Parse("restore.counter").Value();
    rule.expected_type = "integer";
    auto defined = service.Define(rule);
    assert(defined);
    auto set = service.Set(rule.path, ConfigurationValue(std::int64_t{1}));
    assert(set);
    auto saved = service.Save();
    assert(saved);

    std::vector<ConfigurationChangedEvent> events;
    const auto subscription = service.Watcher().Subscribe([&](const ConfigurationChangedEvent& event) {
        events.push_back(event);
    });

    auto replacement = store->Load();
    assert(replacement);
    replacement.Value().revision += 1;
    replacement.Value().values.insert_or_assign("restore.counter", ConfigurationValue(std::int64_t{2}));
    replacement.Value().value_sources.insert_or_assign("restore.counter", "external-restore");
    auto externalSave = store->Save(replacement.Value());
    assert(externalSave);
    auto loaded = service.Load();
    assert(loaded);
    assert(events.size() == 1);
    assert(events.back().key == "restore.counter");
    assert(events.back().operation == ConfigurationChangeOperation::Set);
    assert(events.back().revision == service.Snapshot().revision);
    assert(std::get<std::int64_t>(events.back().old_value.Data()) == 1);
    assert(std::get<std::int64_t>(events.back().new_value.Data()) == 2);

    events.clear();
    auto erasedSnapshot = store->Load();
    assert(erasedSnapshot);
    erasedSnapshot.Value().revision += 1;
    erasedSnapshot.Value().values.erase("restore.counter");
    erasedSnapshot.Value().value_sources.erase("restore.counter");
    auto eraseSave = store->Save(erasedSnapshot.Value());
    assert(eraseSave);
    auto eraseLoad = service.Load();
    assert(eraseLoad);
    assert(events.size() == 1);
    assert(events.back().operation == ConfigurationChangeOperation::Erase);
    assert(events.back().revision == service.Snapshot().revision);
    assert(events.back().old_value == ConfigurationValue(std::int64_t{2}));
    assert(events.back().new_value.IsNull());

    service.Watcher().Unsubscribe(subscription);
}


void TestWatcherReportsFailuresWithoutLeakingCallbackExceptions() {
    ConfigurationWatcher watcher;
    std::size_t failingCalls = 0;
    std::size_t retryCalls = 0;
    const auto failingId = watcher.Subscribe([&](const ConfigurationChangedEvent&) {
        ++failingCalls;
        throw std::runtime_error("sensitive-value-must-not-appear-in-diagnostics");
    });
    const auto retryId = watcher.Subscribe([&](const ConfigurationChangedEvent&) {
        ++retryCalls;
        if (retryCalls == 1) throw std::runtime_error("retry-once");
    }, ConfigurationDispatchFailurePolicy::RetryOnce);

    ConfigurationChangedEvent event{
        "diagnostics.safe", ConfigurationValue(std::int64_t{1}),
        ConfigurationValue(std::int64_t{2}), 9, ConfigurationChangeOperation::Set};
    const auto dispatch = watcher.Notify(event);
    assert(dispatch.attempted == 2);
    assert(dispatch.succeeded == 1);
    assert(dispatch.failed == 1);
    assert(dispatch.failures.size() == 1);
    assert(dispatch.failures.front().subscriber_id == failingId);
    assert(dispatch.failures.front().category == "callback_exception");
    assert(watcher.IsOutOfSync(failingId));
    assert(!watcher.IsOutOfSync(retryId));
    assert(watcher.CumulativeFailureCount() == 1);
    assert(failingCalls == 1);
    assert(retryCalls == 2);
    assert(watcher.LastDispatchResult().failed == 1);
    assert(watcher.MarkSynchronized(failingId));
    assert(!watcher.IsOutOfSync(failingId));

    const auto second = watcher.Notify(event);
    assert(second.failed == 1);
    assert(failingCalls == 2);
    assert(retryCalls == 3);
    assert(watcher.CumulativeFailureCount() == 2);
}


static_assert(!std::is_constructible_v<ConfigurationPath, std::vector<std::string>>,
    "ConfigurationPath must not expose an unchecked segment-vector constructor");

void TestConfigurationPathFactoriesRejectInvalidSegments() {
    auto valid = ConfigurationPath::Create({"renderer", "quality"});
    assert(valid);
    assert(valid.Value().ToString() == "renderer.quality");

    const std::vector<std::vector<std::string>> invalid = {
        {}, {""}, {"renderer", ""}, {"renderer", "bad.segment"},
        {"renderer", "../escape"}, {"renderer", "space key"}, {"renderer", "ümlaut"}
    };
    for (const auto& segments : invalid)
        assert(!ConfigurationPath::Create(segments));

    auto root = ConfigurationPath::Parse("renderer");
    assert(root);
    assert(root.Value().Child("quality"));
    assert(!root.Value().Child(""));
    assert(!root.Value().Child("bad.segment"));
    assert(!root.Value().Child("../escape"));
    assert(!ConfigurationPath::Parse("renderer..quality"));
    assert(!ConfigurationPath::Parse("renderer.ümlaut"));
}


void TestExplicitPersistenceDirtyStateAndFlushRevision() {
    auto store = CreateMemoryConfigurationStore();
    ConfigurationService service(store);
    assert(!service.IsDirty());
    assert(!service.PersistedRevision());

    const auto key = ConfigurationPath::Parse("persistence.mode").Value();
    auto set = service.Set(key, ConfigurationValue(std::string("memory-only")));
    assert(set);
    const auto committedRevision = service.Snapshot().revision;
    assert(service.IsDirty());
    assert(!service.PersistedRevision());

    auto flushed = service.Flush();
    assert(flushed);
    assert(!service.IsDirty());
    assert(service.PersistedRevision() == committedRevision);

    auto changed = service.Set(key, ConfigurationValue(std::string("newer-memory-state")));
    assert(changed);
    assert(service.IsDirty());
    assert(service.PersistedRevision() == committedRevision);

    auto saved = service.Save();
    assert(saved);
    assert(!service.IsDirty());
    assert(service.PersistedRevision() == service.Snapshot().revision);

    ConfigurationService restored(store);
    ConfigurationRule rule;
    rule.path = key;
    rule.expected_type = "string";
    assert(restored.Define(rule));
    assert(restored.Load());
    assert(!restored.IsDirty());
    assert(restored.PersistedRevision() == restored.Snapshot().revision);
    assert(std::get<std::string>(restored.Get(key)->Data()) == "newer-memory-state");
}


class TestConfigurationApplyConsumer final : public ConfigurationApplyConsumer {
    std::string id_;
    std::vector<std::string> dependencies_;
    std::shared_ptr<std::vector<std::string>> trace_;
    ConfigurationApplyState outcome_;
    std::chrono::milliseconds timeout_;
public:
    TestConfigurationApplyConsumer(std::string id, std::vector<std::string> dependencies,
        std::shared_ptr<std::vector<std::string>> trace,
        ConfigurationApplyState outcome = ConfigurationApplyState::Applied,
        std::chrono::milliseconds timeout = std::chrono::seconds(5))
        : id_(std::move(id)), dependencies_(std::move(dependencies)), trace_(std::move(trace)),
          outcome_(outcome), timeout_(timeout) {}
    std::string Id() const override { return id_; }
    std::vector<std::string> Dependencies() const override { return dependencies_; }
    std::chrono::milliseconds Timeout() const override { return timeout_; }
    ConfigurationApplyConsumerResult Prepare(
        const ConfigurationApplyChangeSet& change, Clock::time_point) override {
        trace_->push_back(id_ + ".prepare");
        assert(change.target_revision == change.proposed.revision);
        return {id_, ConfigurationApplyState::Applied, {}};
    }
    ConfigurationApplyConsumerResult Apply(
        const ConfigurationApplyChangeSet& change, Clock::time_point) override {
        trace_->push_back(id_ + ".stage");
        assert(std::find(change.changed_keys.begin(), change.changed_keys.end(), "runtime.apply_value")
            != change.changed_keys.end());
        return {id_, outcome_, outcome_ == ConfigurationApplyState::Applied ? "" : "test rejection"};
    }
    void Commit(const ConfigurationApplyChangeSet&) noexcept override {
        trace_->push_back(id_ + ".commit");
    }
    void Rollback(const ConfigurationApplyChangeSet&) noexcept override {
        trace_->push_back(id_ + ".rollback");
    }
};

void TestApplyPlanOrdersConsumersAndRollsBackBeforePublication() {
    ConfigurationService service;
    auto trace = std::make_shared<std::vector<std::string>>();
    // Register in reverse dependency order: the graph, not registration order,
    // determines the prepare/apply/commit order.
    assert(service.RegisterApplyConsumer(std::make_shared<TestConfigurationApplyConsumer>(
        "consumer.a", std::vector<std::string>{"consumer.z"}, trace)));
    assert(service.RegisterApplyConsumer(std::make_shared<TestConfigurationApplyConsumer>(
        "consumer.z", std::vector<std::string>{}, trace)));

    std::vector<ConfigurationChangedEvent> observed;
    const auto subscription = service.Watcher().Subscribe(
        [&](const ConfigurationChangedEvent& event) { observed.push_back(event); });
    const auto path = ConfigurationPath::Parse("runtime.apply_value").Value();
    auto first = service.Set(path, ConfigurationValue(std::int64_t{1}));
    assert(first);
    assert(((*trace) == std::vector<std::string>{
        "consumer.z.prepare", "consumer.z.stage",
        "consumer.a.prepare", "consumer.a.stage",
        "consumer.z.commit", "consumer.a.commit"}));
    assert(observed.size() == 1);
    assert(observed.back().application_state == ConfigurationApplyState::Applied);
    assert(observed.back().application_results.size() == 2);
    const auto publishedRevision = service.Snapshot().revision;

    trace->clear();
    assert(service.RegisterApplyConsumer(std::make_shared<TestConfigurationApplyConsumer>(
        "consumer.reject", std::vector<std::string>{"consumer.a"}, trace,
        ConfigurationApplyState::Rejected)));
    auto rejected = service.Set(path, ConfigurationValue(std::int64_t{2}));
    assert(!rejected);
    assert(service.Snapshot().revision == publishedRevision);
    assert(std::get<std::int64_t>(service.Get(path)->Data()) == 1);
    assert(observed.size() == 1);
    assert(((*trace) == std::vector<std::string>{
        "consumer.z.prepare", "consumer.z.stage",
        "consumer.a.prepare", "consumer.a.stage",
        "consumer.reject.prepare", "consumer.reject.stage",
        "consumer.reject.rollback", "consumer.a.rollback", "consumer.z.rollback"}));
    const auto failure = service.LastApplyResult();
    assert(!failure.Complete());
    assert(failure.consumers.back().state == ConfigurationApplyState::Rejected);
    service.Watcher().Unsubscribe(subscription);
}

void TestApplyPlanRejectsDependencyCyclesAndReportsRestartRequirement() {
    ConfigurationService service;
    auto trace = std::make_shared<std::vector<std::string>>();
    assert(service.RegisterApplyConsumer(std::make_shared<TestConfigurationApplyConsumer>(
        "cycle.a", std::vector<std::string>{"cycle.b"}, trace)));
    assert(service.RegisterApplyConsumer(std::make_shared<TestConfigurationApplyConsumer>(
        "cycle.b", std::vector<std::string>{"cycle.a"}, trace)));
    const auto path = ConfigurationPath::Parse("runtime.apply_value").Value();
    auto cycle = service.Set(path, ConfigurationValue(std::int64_t{3}));
    assert(!cycle);
    assert(service.Snapshot().revision == 0);
    assert(trace->empty());

    ConfigurationService restartService;
    auto restartTrace = std::make_shared<std::vector<std::string>>();
    assert(restartService.RegisterApplyConsumer(std::make_shared<TestConfigurationApplyConsumer>(
        "consumer.restart", std::vector<std::string>{}, restartTrace,
        ConfigurationApplyState::RequiresRestart)));
    auto restart = restartService.Set(path, ConfigurationValue(std::int64_t{4}));
    assert(!restart);
    assert(restartService.Snapshot().revision == 0);
    assert(restartService.LastApplyResult().consumers.front().state ==
        ConfigurationApplyState::RequiresRestart);

    ConfigurationService timeoutService;
    auto timeoutTrace = std::make_shared<std::vector<std::string>>();
    assert(timeoutService.RegisterApplyConsumer(std::make_shared<TestConfigurationApplyConsumer>(
        "consumer.timeout", std::vector<std::string>{}, timeoutTrace,
        ConfigurationApplyState::Applied, std::chrono::milliseconds(0))));
    auto timedOut = timeoutService.Set(path, ConfigurationValue(std::int64_t{5}));
    assert(!timedOut);
    assert(timeoutService.Snapshot().revision == 0);
    assert(timeoutService.LastApplyResult().consumers.front().state ==
        ConfigurationApplyState::TimedOut);
}


void TestGpcs3Sha256IntegrityDetectsPayloadAndMetadataTampering() {
    assert(Integrity::Sha256Hex("abc") ==
        "ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad");

    const auto directory = PrivateTestDirectory();
    const auto payloadPath = directory / "integrity-payload.gpcs";
    auto payloadStore = CreateFileConfigurationStore(payloadPath.string());
    ConfigurationSnapshot snapshot;
    snapshot.revision = 7;
    snapshot.values.emplace("integrity.value", ConfigurationValue(std::string("original")));
    assert(payloadStore->Save(snapshot));

    std::ifstream input(payloadPath, std::ios::binary);
    const std::string original((std::istreambuf_iterator<char>(input)), std::istreambuf_iterator<char>());
    assert(original.find("GPCS3-INTEGRITY-SHA256-V1=") != std::string::npos);
    assert(payloadStore->Load());

    auto payloadTampered = original;
    const auto revisionOffset = std::string("GPCS3\n").size();
    payloadTampered[revisionOffset] = payloadTampered[revisionOffset] == '7' ? '8' : '7';
    {
        std::ofstream output(payloadPath, std::ios::binary | std::ios::trunc);
        output.write(payloadTampered.data(), static_cast<std::streamsize>(payloadTampered.size()));
    }
    const auto payloadRejected = payloadStore->Load();
    assert(!payloadRejected);
    assert(payloadRejected.Error().code == ConfigurationErrorCode::Corrupt);

    const auto metadataPath = directory / "integrity-metadata.gpcs";
    auto metadataStore = CreateFileConfigurationStore(metadataPath.string());
    assert(metadataStore->Save(snapshot));
    std::ifstream metadataInput(metadataPath, std::ios::binary);
    std::string metadataBytes((std::istreambuf_iterator<char>(metadataInput)),
                              std::istreambuf_iterator<char>());
    const auto metadataStart = metadataBytes.find("integrity.value");
    assert(metadataStart != std::string::npos);
    metadataBytes[metadataStart] = metadataBytes[metadataStart] == 'i' ? 'j' : 'i';
    {
        std::ofstream output(metadataPath, std::ios::binary | std::ios::trunc);
        output.write(metadataBytes.data(), static_cast<std::streamsize>(metadataBytes.size()));
    }
    const auto metadataRejected = metadataStore->Load();
    assert(!metadataRejected);
    assert(metadataRejected.Error().code == ConfigurationErrorCode::Corrupt);
}


void TestRecoveryUsesHighestRevisionAndSharedFileStoreParser() {
    const auto directory = PrivateTestDirectory();
    const auto primaryPath = directory / "recovery-highest.gpcs";
    auto primaryWriter = CreateFileConfigurationStore(primaryPath.string());
    ConfigurationSnapshot older;
    older.revision = 4;
    older.values.emplace("recovery.generation", ConfigurationValue(std::int64_t{4}));
    assert(primaryWriter->Save(older));

    auto backupWriter = CreateFileConfigurationStore(primaryPath.string() + ".bak");
    ConfigurationSnapshot newer;
    newer.revision = 9;
    newer.values.emplace("recovery.generation", ConfigurationValue(std::int64_t{9}));
    assert(backupWriter->Save(newer));

    auto primaryReader = CreateFileConfigurationStore(primaryPath.string());
    auto loaded = primaryReader->Load();
    assert(loaded);
    assert(loaded.Value().revision == 9);
    assert(std::get<std::int64_t>(loaded.Value().values.at("recovery.generation").Data()) == 9);

    ConfigurationRecovery recovery;
    auto detailed = recovery.RecoverDetailed(primaryPath.string(), primaryPath.string() + ".bak");
    assert(detailed);
    assert(detailed.Value().snapshot.revision == 9);
    assert(detailed.Value().selected_candidate == "backup");
    assert(detailed.Value().selection_reason == "backup_has_highest_valid_revision");
    assert(detailed.Value().candidates.size() == 2);
    assert(detailed.Value().candidates[0].accepted);
    assert(detailed.Value().candidates[0].revision == 4);
    assert(detailed.Value().candidates[1].accepted);
    assert(detailed.Value().candidates[1].revision == 9);

    auto recovered = recovery.Recover(primaryPath.string(), primaryPath.string() + ".bak");
    assert(recovered);
    assert(recovered.Value().revision == 9);

    auto repaired = recovery.RecoverAndRepair(primaryPath.string(), primaryPath.string() + ".bak");
    assert(repaired);
    assert(repaired.Value().selected_candidate == "backup");
    assert(repaired.Value().selection_reason.find("primary_repaired_from_backup") != std::string::npos);
    auto healedPrimary = primaryReader->Load();
    assert(healedPrimary && healedPrimary.Value().revision == 9);

    auto staleSave = primaryReader->Save(older);
    assert(!staleSave);
    assert(staleSave.Error().code == ConfigurationErrorCode::Conflict);

    ConfigurationSnapshot newest;
    newest.revision = 10;
    newest.values.emplace("recovery.generation", ConfigurationValue(std::int64_t{10}));
    assert(primaryReader->Save(newest));
    auto afterSave = primaryReader->Load();
    assert(afterSave);
    assert(afterSave.Value().revision == 10);
    auto preservedBackup = backupWriter->Load();
    assert(preservedBackup);
    assert(preservedBackup.Value().revision == 9);
}


void TestPlatformPathsPreparePrivateProjectDirectoriesAndRejectTraversal() {
    const auto root = PrivateTestDirectory() / "platform-path-root";
    auto project = Platform::ResolveProjectConfigurationDirectory(root, "project_42");
    assert(project);
    assert(project.Value().filename() == "Configuration");
    assert(std::filesystem::is_directory(project.Value()));
    assert(!Platform::ResolveProjectConfigurationDirectory(root, "../escape"));
    assert(!Platform::ResolveProjectConfigurationDirectory(root, "nested/project"));
    assert(!Platform::ResolveProjectConfigurationDirectory(root, ""));

#if !defined(_WIN32)
    const auto link = root / "linked";
    std::error_code error;
    std::filesystem::create_directory_symlink(PrivateTestDirectory(), link, error);
    if (!error) {
        auto rejected = Platform::PreparePrivateDirectory(link / "child");
        assert(!rejected);
        assert(rejected.Error().code == ConfigurationErrorCode::Security);
    }
#endif
}


void TestLoadRequiresSuccessfulConsumerApplyBeforePublishingSnapshot() {
    auto store = CreateMemoryConfigurationStore();
    ConfigurationSnapshot persisted;
    persisted.revision = 1;
    persisted.values.emplace("runtime.apply_value", ConfigurationValue(std::int64_t{42}));
    persisted.value_sources.emplace("runtime.apply_value", "restored");
    assert(store->Save(persisted));

    ConfigurationService service(store);
    ConfigurationRule rule;
    rule.path = ConfigurationPath::Parse("runtime.apply_value").Value();
    rule.expected_type = "integer";
    assert(service.Define(rule));

    auto trace = std::make_shared<std::vector<std::string>>();
    assert(service.RegisterApplyConsumer(std::make_shared<TestConfigurationApplyConsumer>(
        "load.consumer", std::vector<std::string>{}, trace, ConfigurationApplyState::Rejected)));
    const auto rejected = service.Load();
    assert(!rejected);
    assert(service.Snapshot().revision == 0);
    assert(!service.Get(rule.path));
    assert(trace->back() == "load.consumer.rollback");

    trace->clear();
    assert(service.UnregisterApplyConsumer("load.consumer"));
    assert(service.RegisterApplyConsumer(std::make_shared<TestConfigurationApplyConsumer>(
        "load.consumer", std::vector<std::string>{}, trace)));
    std::vector<ConfigurationChangedEvent> events;
    const auto subscription = service.Watcher().Subscribe(
        [&](const ConfigurationChangedEvent& event) { events.push_back(event); });
    auto loaded = service.Load();
    assert(loaded);
    assert(service.Snapshot().revision == 1);
    assert(std::get<std::int64_t>(service.Get(rule.path)->Data()) == 42);
    assert(events.size() == 1);
    assert(events.front().application_state == ConfigurationApplyState::Applied);
    assert(events.front().application_results.size() == 1);
    assert(trace->back() == "load.consumer.commit");
    service.Watcher().Unsubscribe(subscription);
}

void TestRecoveryReportsBothRejectedCandidates() {
    const auto directory = PrivateTestDirectory();
    const auto primaryPath = directory / "recovery-both-invalid.gpcs";
    auto primaryStore = CreateFileConfigurationStore(primaryPath.string());
    auto backupStore = CreateFileConfigurationStore(primaryPath.string() + ".bak");
    ConfigurationSnapshot snapshot;
    snapshot.revision = 1;
    snapshot.values.emplace("recovery.value", ConfigurationValue(std::int64_t{1}));
    assert(primaryStore->Save(snapshot));
    assert(backupStore->Save(snapshot));

    for (const auto& path : {primaryPath, std::filesystem::path(primaryPath.string() + ".bak")}) {
        std::ofstream output(path, std::ios::binary | std::ios::trunc);
        output << "corrupt snapshot bytes";
    }
    ConfigurationRecovery recovery;
    auto failed = recovery.RecoverDetailed(primaryPath.string(), primaryPath.string() + ".bak");
    assert(!failed);
    assert(failed.Error().code == ConfigurationErrorCode::Corrupt);
    assert(failed.Error().message.find("primary:") != std::string::npos);
    assert(failed.Error().message.find("backup:") != std::string::npos);
}


void TestDefaultsRegistryDerivesOwnedDefaultsFromActiveSchema() {
    ConfigurationSchema schema;
    ConfigurationRule rule;
    rule.path = ConfigurationPath::Parse("renderer.vsync").Value();
    rule.expected_type = "boolean";
    rule.default_value = ConfigurationValue(true);
    rule.owner = "Rendering";
    rule.documentation = "Keep frame pacing stable by default.";
    assert(schema.AddRule(rule));

    ConfigurationValidator validator;
    auto defaults = MakeDefaultConfiguration(schema, validator);
    assert(defaults);
    assert(defaults.Value().size() == 1);
    assert(std::get<bool>(defaults.Value().at("renderer.vsync").Data()));

    auto registry = ConfigurationDefaultsRegistry::FromSchema(schema, validator);
    assert(registry);
    assert(registry.Value().Entries().size() == 1);
    assert(registry.Value().Entries().front().owner == "Rendering");
    assert(registry.Value().Entries().front().contract_version == schema.ContractVersion());
    assert(registry.Value().Entries().front().rationale == "Keep frame pacing stable by default.");

    ConfigurationSchema undocumented;
    rule.owner.clear();
    rule.documentation.clear();
    rule.description.clear();
    assert(undocumented.AddRule(rule));
    assert(!MakeDefaultConfiguration(undocumented, validator));
}


void TestSnapshotResolutionExplainsSelectedSourceAndDiagnostics() {
    ConfigurationService service;
    const auto path = ConfigurationPath::Parse("diagnostics.trace_value").Value();
    assert(service.Set(path, ConfigurationValue(std::int64_t{17})));
    auto resolution = service.ResolveWithProvenance(path.ToString());
    assert(resolution);
    assert(resolution->source == "snapshot:runtime");
    assert(resolution->decision_trace.size() == 1);
    assert(resolution->decision_trace.front().identity == "configuration_snapshot");
    assert(resolution->decision_trace.front().selected);
    assert(resolution->decision_trace.front().reason == "selected_snapshot_value");

    const auto diagnostics = service.Diagnostics();
    assert(diagnostics.key_count == 1);
    assert(diagnostics.rejected_updates == 0);
}

class DefaultApplyConsumer final : public ConfigurationApplyConsumer {
    std::shared_ptr<std::vector<std::string>> trace_;
    ConfigurationApplyState outcome_;
public:
    DefaultApplyConsumer(std::shared_ptr<std::vector<std::string>> trace,
        ConfigurationApplyState outcome = ConfigurationApplyState::Applied)
        : trace_(std::move(trace)), outcome_(outcome) {}
    std::string Id() const override { return "default.apply.consumer"; }
    ConfigurationApplyConsumerResult Prepare(
        const ConfigurationApplyChangeSet& change, Clock::time_point) override {
        trace_->push_back("prepare");
        assert(change.changed_keys.size() == 1);
        assert(change.changed_keys.front() == "schema.default_value");
        return {Id(), ConfigurationApplyState::Applied, {}};
    }
    ConfigurationApplyConsumerResult Apply(
        const ConfigurationApplyChangeSet&, Clock::time_point) override {
        trace_->push_back("stage");
        return {Id(), outcome_, {}};
    }
    void Commit(const ConfigurationApplyChangeSet&) noexcept override { trace_->push_back("commit"); }
    void Rollback(const ConfigurationApplyChangeSet&) noexcept override { trace_->push_back("rollback"); }
};

void TestDefineRoutesDefaultsThroughApplyConsumers() {
    ConfigurationService service;
    auto trace = std::make_shared<std::vector<std::string>>();
    assert(service.RegisterApplyConsumer(std::make_shared<DefaultApplyConsumer>(trace)));
    std::vector<ConfigurationChangedEvent> events;
    service.Watcher().Subscribe([&](const ConfigurationChangedEvent& event) { events.push_back(event); });

    ConfigurationRule rule;
    rule.path = ConfigurationPath::Parse("schema.default_value").Value();
    rule.expected_type = "integer";
    rule.default_value = ConfigurationValue(std::int64_t{7});
    assert(service.Define(rule));
    assert((*trace == std::vector<std::string>{"prepare", "stage", "commit"}));
    assert(service.Snapshot().revision == 1);
    assert(std::get<std::int64_t>(service.Get(rule.path)->Data()) == 7);
    assert(events.size() == 1);
    assert(events.front().application_state == ConfigurationApplyState::Applied);
    assert(events.front().application_results.size() == 1);

    ConfigurationService rejecting;
    auto rejectedTrace = std::make_shared<std::vector<std::string>>();
    assert(rejecting.RegisterApplyConsumer(std::make_shared<DefaultApplyConsumer>(
        rejectedTrace, ConfigurationApplyState::Rejected)));
    ConfigurationRule rejectedRule;
    rejectedRule.path = ConfigurationPath::Parse("schema.default_value").Value();
    rejectedRule.expected_type = "integer";
    rejectedRule.default_value = ConfigurationValue(std::int64_t{9});
    const auto rejected = rejecting.Define(rejectedRule);
    assert(!rejected);
    assert(rejecting.Snapshot().revision == 0);
    assert(!rejecting.Get(rejectedRule.path));
    assert((*rejectedTrace == std::vector<std::string>{"prepare", "stage", "rollback"}));
    assert(rejecting.LastApplyResult().consumers.front().state == ConfigurationApplyState::Rejected);
    assert(rejecting.Set(rejectedRule.path, ConfigurationValue(std::string("schema-not-published"))));
}

void TestServiceAccountsWatcherDispatchFailures() {
    ConfigurationService service;
    const auto subscription = service.Watcher().Subscribe(
        [](const ConfigurationChangedEvent&) { throw std::runtime_error("sensitive callback detail"); });
    ConfigurationRule rule;
    rule.path = ConfigurationPath::Parse("watcher.audit_default").Value();
    rule.expected_type = "integer";
    rule.default_value = ConfigurationValue(std::int64_t{1});
    assert(service.Define(rule));
    const auto diagnostics = service.Diagnostics();
    assert(diagnostics.watcher_failures == 1);
    assert(diagnostics.last_error == "configuration_watcher_dispatch_failed");
    assert(service.Watcher().IsOutOfSync(subscription));
    service.Watcher().Unsubscribe(subscription);
}

int main(int argc, char** argv) {
#if defined(_WIN32)
    if (argc == 4 && std::string(argv[1]) == "--configuration-crash-child") {
        const std::filesystem::path filePath(argv[2]);
        const auto targetStage = static_cast<ConfigurationSaveStage>(std::stoi(argv[3]));
        auto crashingStore = CreateFileConfigurationStore(filePath.string(),
            [targetStage](ConfigurationSaveStage current) {
                if (current == targetStage) ::ExitProcess(77);
                return false;
            });
        ConfigurationSnapshot replacement;
        replacement.revision = 2;
        replacement.values.emplace("generation", ConfigurationValue(std::int64_t{2}));
        const auto saved = crashingStore->Save(replacement);
        return saved ? 0 : 78;
    }
#endif
    TestDefineRoutesDefaultsThroughApplyConsumers();
    TestServiceAccountsWatcherDispatchFailures();
    TestSnapshotResolutionExplainsSelectedSourceAndDiagnostics();
    TestDefaultsRegistryDerivesOwnedDefaultsFromActiveSchema();
    TestRecoveryReportsBothRejectedCandidates();
    TestLoadRequiresSuccessfulConsumerApplyBeforePublishingSnapshot();
    TestPlatformPathsPreparePrivateProjectDirectoriesAndRejectTraversal();
    TestRecoveryUsesHighestRevisionAndSharedFileStoreParser();
    TestGpcs3Sha256IntegrityDetectsPayloadAndMetadataTampering();
    TestApplyPlanRejectsDependencyCyclesAndReportsRestartRequirement();
    TestApplyPlanOrdersConsumersAndRollsBackBeforePublication();
    TestExplicitPersistenceDirtyStateAndFlushRevision();
    TestConfigurationPathFactoriesRejectInvalidSegments();
    TestWatcherReportsFailuresWithoutLeakingCallbackExceptions();
    TestLoadPublishesTypedChangeEventsForRestoredValues();
    TestNonFiniteNumbersAreRejectedWithoutNumericBounds();
    TestNoOpCommitsDoNotAdvanceRevisionOrNotify();
    TestStandardLayerPrecedenceEnforcementAndExtendedContext();
    TestProfileActivationPublishesOneConsistentSnapshot();
    TestDurableTypedProfileStoreCompositionAndRoundTrip();
    TestProfileFormatMigrationAndScopedOwnership();
    TestServiceUsesPersistentProfilesAndPublishesActivationAtomically();
    TestLegacyProfileFilesAreConvertedThroughTypedSchema();
    TestPathAndValidation();
    TestTransactionAndSnapshot();
    TestRevisionOverflowRejectsCommitWithoutPublishing();
    TestNullValuesAndEraseOperationsRemainDistinct();
    TestStaleTransactionsAreRejectedWithoutPublishing();
    TestNestedLosslessSerializationRoundTrip();
    TestMalformedDocumentsAreRejected();
    TestLegacyV1ConfigurationRemainsReadable();
    TestFileStoreCanReplaceExistingConfiguration();
    TestGpcs2SnapshotsRemainReadableAfterGpcs3Upgrade();
    TestFileStoreRejectsOversizedInputBeforeParsing();
    TestConcurrentSavesUseIndependentTemporaryFiles();
#if !defined(_WIN32)
    TestConcurrentProcessSavesRemainReadable();
    TestAbruptProcessTerminationAtEverySaveBoundaryRecoversCommittedSnapshot();
#else
    char executablePath[MAX_PATH]{};
    const DWORD executableLength = ::GetModuleFileNameA(nullptr, executablePath, MAX_PATH);
    assert(executableLength > 0 && executableLength < MAX_PATH);
    TestWindowsAbruptProcessTerminationAtEverySaveBoundary(executablePath);
#endif
    TestInjectedSaveErrorsRecoverTheLastCommittedGenerationAtEveryBoundary();
    TestSameRevisionSaveRepairsCorruptPrimaryFromBackup();
    TestCorruptPrimaryRecoversGpcs3ProfileAndProvenanceFromBackup();
    TestSaveCreatesPrivateStorageDirectory();
    TestFileStoreRejectsStaleAndConflictingWriters();
    TestBackupPublicationFailurePreservesPrimarySnapshot();
    TestPrimaryReplacementFailureFallsBackToPreviousBackup();
    TestProfileActivationAndResolverLifecycle();
    TestProviderOwnershipRemovalPriorityScopeAndIdentity();
    TestExternalProviderValuesAreValidatedAgainstCurrentSchema();
    TestResolutionTracksAndRevalidatesApplicationContext();
    TestRemovingProviderDuringResolveKeepsInFlightProviderAlive();
    TestConfigurationLayerPublishesThreadSafeSnapshots();
    TestProfileActivationWatcherCanReenterWithoutDeadlock();
    TestLoadRunsAndPersistsRegisteredMigrations();
    TestNonFiniteNumbersCannotBeSerialized();
    TestServiceReportsMissingStoreAndPersistenceFailures();
    TestServiceCommitValidationRejectsAtomicallyAndUpdatesDiagnostics();
    TestServiceLoadRejectsFutureAndStaleSnapshotsWithoutPublishing();
    TestServiceMigrationFailuresAreTransactionalAndSuccessfulChainsPersist();
    TestConcurrentServiceCommitsPreserveEveryWriteAndNotification();
    TestCommittedTransactionCannotBeReusedAndWatcherCanReenter();
    TestFailedProfileActivationLeavesActiveProfileAndStateUntouched();
    TestServiceEraseEventsAndPublicLifecycleValidation();
    TestDefinePublishesSchemaAndDefaultAtomically();
    TestConcurrentDefineSetAndLoadRemainConsistent();
    return 0;
}
