#include "GPlatform/Scene/SceneSerializer.hpp"
#include "GPlatform/Scene/SceneIntegrity.hpp"
#include "GPlatform/Scene/SceneSchemaMigration.hpp"
#include "GPlatform/Transform/TransformComponent.hpp"
#include <cmath>
#include <fstream>
#include <iomanip>
#include <limits>
#include <sstream>
#include <stdexcept>
#include <utility>
#include <unordered_set>
#include <vector>
#include <Windows.h>

namespace
{
    std::string ToUtf8(const std::wstring& value)
    {
        if (value.empty()) return {};
        const int size = WideCharToMultiByte(CP_UTF8, WC_ERR_INVALID_CHARS, value.data(), static_cast<int>(value.size()), nullptr, 0, nullptr, nullptr);
        if (size <= 0) throw std::runtime_error("Invalid scene name");
        std::string result(static_cast<std::size_t>(size), '\0');
        WideCharToMultiByte(CP_UTF8, WC_ERR_INVALID_CHARS, value.data(), static_cast<int>(value.size()), result.data(), size, nullptr, nullptr);
        return result;
    }

    std::wstring FromUtf8(const std::string& value)
    {
        if (value.empty()) return {};
        const int size = MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, value.data(), static_cast<int>(value.size()), nullptr, 0);
        if (size <= 0) throw std::runtime_error("Invalid UTF-8 scene name");
        std::wstring result(static_cast<std::size_t>(size), L'\0');
        MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, value.data(), static_cast<int>(value.size()), result.data(), size);
        return result;
    }

    bool HasOnlyWhitespaceRemaining(std::istringstream& row)
    {
        row >> std::ws;
        return row.eof();
    }

    bool ValidateSceneInputEnvelope(const std::filesystem::path& path)
    {
        // Reject oversized and adversarially structured archives before checksum
        // verification or any parser allocation is attempted.
        constexpr std::uintmax_t maxBytes = GPlatform::Scene::SceneIntegrity::MaximumSceneFileBytes;
        constexpr std::size_t maxLineBytes = 1024u * 1024u;
        constexpr std::size_t maxRecords = 1'000'000u;
        constexpr std::size_t maxEntities = 500'000u;
        std::error_code ec;
        const auto bytes = std::filesystem::file_size(path, ec);
        if (ec || bytes == 0 || bytes > maxBytes) return false;

        std::ifstream input(path, std::ios::binary);
        if (!input) return false;
        std::size_t lineBytes = 0, records = 0, entities = 0;
        std::string prefix;
        bool commandEnded = false;
        char value = 0;
        while (input.get(value))
        {
            const auto byte = static_cast<unsigned char>(value);
            if (byte == 0 || (byte < 0x20 && value != '\n' && value != '\r' && value != '\t'))
                return false;
            if (value == '\n')
            {
                if (!prefix.empty())
                {
                    ++records;
                    if (prefix == "ENTITY" && ++entities > maxEntities) return false;
                }
                lineBytes = 0;
                prefix.clear();
                commandEnded = false;
                continue;
            }
            if (++lineBytes > maxLineBytes) return false;
            if (value == ' ' || value == '\t') commandEnded = true;
            else if (value != '\r' && !commandEnded && prefix.size() < 32)
                prefix.push_back(value);
        }
        if (!input.eof() || records > maxRecords) return false;
        if (lineBytes != 0 && ++records > maxRecords) return false;
        return true;
    }

    bool IsValidAssetReference(const GPlatform::Project::AssetReference& reference,
        const std::string& legacyGuid)
    {
        using namespace GPlatform::Project;
        if (reference.assetGuid.empty())
            return reference.expectedType == AssetType::Unknown &&
                reference.lastKnownRelativePath.empty() && reference.contentSha256.empty() &&
                reference.registryNamespace.projectId.value.empty();
        if (reference.assetGuid != legacyGuid ||
            static_cast<std::uint8_t>(reference.expectedType) > static_cast<std::uint8_t>(AssetType::Video))
            return false;
        if (!reference.registryNamespace.projectId.value.empty() &&
            !reference.registryNamespace.IsValid()) return false;
        if (!reference.lastKnownRelativePath.empty())
        {
            const auto& path = reference.lastKnownRelativePath;
            if (path.is_absolute() || path.has_root_name() || path.has_root_directory()) return false;
            for (const auto& part : path)
                if (part == L"." || part == L"..") return false;
        }
        if (!reference.contentSha256.empty())
        {
            if (reference.contentSha256.size() != 64) return false;
            for (const unsigned char ch : reference.contentSha256)
                if (!((ch >= '0' && ch <= '9') || (ch >= 'a' && ch <= 'f'))) return false;
        }
        return true;
    }

    bool WriteAssetReference(std::ostream& file, GPlatform::Scene::EntityId entity,
        const char* kind, const std::string& sourceId,
        const GPlatform::Project::AssetReference& reference, const std::string& legacyGuid)
    {
        if (!IsValidAssetReference(reference, legacyGuid)) return false;
        if (reference.assetGuid.empty()) return true;
        file << "ASSET_REFERENCE " << entity << ' ' << kind << ' '
             << std::quoted(sourceId) << ' ' << std::quoted(reference.assetGuid) << ' '
             << static_cast<unsigned>(reference.expectedType) << ' '
             << std::quoted(ToUtf8(reference.lastKnownRelativePath.generic_wstring())) << ' '
             << std::quoted(reference.contentSha256) << ' '
             << std::quoted(reference.registryNamespace.projectId.value) << '\n';
        return file.good();
    }

    bool IsValidAudioSource(const GPlatform::Scene::AudioSourceSettings& source)
    {
        if (source.sourceId.empty() || source.assetGuid.empty() || source.bus.empty()) return false;
        if (!std::isfinite(source.volume) || source.volume < 0.0f || source.volume > 8.0f) return false;
        if (!std::isfinite(source.pitch) || source.pitch < 0.01f || source.pitch > 4.0f) return false;
        if (!std::isfinite(source.minDistance) || !std::isfinite(source.maxDistance) ||
            source.minDistance < 0.0f || source.maxDistance <= source.minDistance) return false;
        if (!std::isfinite(source.dopplerFactor) || source.dopplerFactor < 0.0f || source.dopplerFactor > 10.0f) return false;
        if (!std::isfinite(source.priority) || source.priority < 0.0f || source.priority > 1.0f) return false;
        if (source.displayName.size() > 256) return false;
        if (!std::isfinite(source.spatialBlend) || source.spatialBlend < 0.0f || source.spatialBlend > 1.0f) return false;
        for (const float value : source.localPosition)
            if (!std::isfinite(value)) return false;
        return true;
    }
}

namespace GPlatform::Scene
{
    bool SceneSerializer::Save(const Scene& scene, const std::filesystem::path& path)
    {
        try
        {
            std::filesystem::create_directories(path.parent_path());
            const auto temporary = path.wstring() + L".tmp";
            {
                std::ofstream file(temporary, std::ios::binary | std::ios::trunc);
                if (!file) return false;
                file << "GPLATFORM_SCENE " << SceneSchemaMigrationRegistry::CurrentVersion << "\n";
                file << "SCENE " << std::quoted(scene.id) << ' ' << std::quoted(ToUtf8(scene.name)) << '\n';
                file << std::setprecision(std::numeric_limits<float>::max_digits10);
                for (const auto& entity : scene.world.GetEntities())
                {
                    file << "ENTITY " << entity.id << ' ' << (entity.enabled ? 1 : 0) << ' ' << std::quoted(entity.name) << '\n';
                    if (const auto* actor = scene.world.GetComponent<ActorKindComponent>(entity.id))
                        file << "ACTOR_KIND " << entity.id << ' ' << static_cast<unsigned>(actor->kind) << '\n';
                    if (const auto* model = scene.world.GetComponent<ModelComponent>(entity.id))
                        file << "MODEL " << entity.id << ' ' << std::quoted(model->assetGuid) << '\n';
                    if (const auto* material = scene.world.GetComponent<MaterialComponent>(entity.id))
                        file << "MATERIAL " << entity.id << ' ' << std::quoted(material->assetGuid) << '\n';
                    if (const auto* texture = scene.world.GetComponent<TextureComponent>(entity.id))
                        file << "TEXTURE " << entity.id << ' ' << std::quoted(texture->assetGuid) << '\n';
                    if (const auto* audio = scene.world.GetComponent<AudioSourceComponent>(entity.id))
                    {
                        for (const auto& source : audio->sources)
                        {
                            if (!IsValidAudioSource(source)) return false;
                            file << "AUDIO_SOURCE " << entity.id << ' '
                                 << std::quoted(source.sourceId) << ' ' << std::quoted(source.assetGuid) << ' '
                                 << std::quoted(source.bus) << ' ' << source.volume << ' ' << source.pitch << ' '
                                 << (source.looping ? 1 : 0) << ' ' << (source.stream ? 1 : 0) << ' '
                                 << (source.spatialized ? 1 : 0);
                            for (const float value : source.localPosition) file << ' ' << value;
                            file << ' ' << source.minDistance << ' ' << source.maxDistance << ' '
                                 << std::quoted(source.displayName) << ' ' << source.dopplerFactor << ' '
                                 << source.priority << ' ' << (source.playOnAwake ? 1 : 0) << ' '
                                 << source.spatialBlend << '\n';
                        }
                    }
                    if (const auto* model = scene.world.GetComponent<ModelComponent>(entity.id))
                        if (!WriteAssetReference(file, entity.id, "MODEL", {}, model->assetReference, model->assetGuid)) return false;
                    if (const auto* material = scene.world.GetComponent<MaterialComponent>(entity.id))
                        if (!WriteAssetReference(file, entity.id, "MATERIAL", {}, material->assetReference, material->assetGuid)) return false;
                    if (const auto* texture = scene.world.GetComponent<TextureComponent>(entity.id))
                        if (!WriteAssetReference(file, entity.id, "TEXTURE", {}, texture->assetReference, texture->assetGuid)) return false;
                    if (const auto* audio = scene.world.GetComponent<AudioSourceComponent>(entity.id))
                        for (const auto& source : audio->sources)
                            if (!WriteAssetReference(file, entity.id, "AUDIO", source.sourceId,
                                source.assetReference, source.assetGuid)) return false;
                    if (const auto* transform = scene.world.GetComponent<GPlatform::Transform::TransformComponent>(entity.id))
                    {
                        file << "TRANSFORM " << entity.id;
                        for (float value : transform->position) file << ' ' << value;
                        for (float value : transform->rotation) file << ' ' << value;
                        for (float value : transform->scale) file << ' ' << value;
                        file << '\n';
                    }
                }
                // Preserve forward-compatible component records byte-for-byte (apart from
                // the record line terminator) when saving with an older runtime.
                for (const auto& opaqueRecord : scene.unknownComponentRecords)
                {
                    if (opaqueRecord.empty() || opaqueRecord.find_first_of("\r\n") != std::string::npos)
                        return false;
                    std::istringstream opaqueRow(opaqueRecord);
                    std::string opaqueCommand;
                    if (!(opaqueRow >> opaqueCommand) || opaqueCommand == "GPLATFORM_SHA256")
                        return false;
                    file << opaqueRecord << '\n';
                }
                // Parent records are emitted after entities so loading never depends on
                // whether a parent appeared before or after its child in entity order.
                for (const auto& entity : scene.world.GetEntities())
                {
                    const EntityId parent = scene.world.GetParent(entity.id);
                    if (parent != 0) file << "PARENT " << entity.id << ' ' << parent << '\n';
                }
                file.flush();
                if (!file) return false;
            }
            // Seal the complete temporary archive before replacing the last good file.
            // A failed digest write leaves the committed scene untouched.
            if (!SceneIntegrity::AppendChecksum(temporary)) return false;
            return MoveFileExW(temporary.c_str(), path.c_str(),
                MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH) != FALSE;
        }
        catch (...) { return false; }
    }

    bool SceneSerializer::Load(Scene& scene, const std::filesystem::path& path)
    {
        try
        {
            if (!ValidateSceneInputEnvelope(path)) return false;
            bool hasChecksum = false;
            if (!SceneIntegrity::Verify(path, &hasChecksum)) return false;
            std::ifstream file(path, std::ios::binary);
            std::string signature;
            unsigned version = 0;
            if (!(file >> signature >> version) || signature != "GPLATFORM_SCENE" ||
                (version == 0 || version > SceneSchemaMigrationRegistry::CurrentVersion))
                return false;
            // Current-format files must carry a verified integrity trailer.
            // Only pre-checksum legacy versions are eligible for migration reads.
            if (!hasChecksum && version >= SceneSchemaMigrationRegistry::CurrentVersion)
                return false;

            // Parse the envelope and SCENE metadata as complete physical lines.
            // Formatted extraction alone would otherwise accept a second command
            // appended to either header line.
            std::string line;
            if (!std::getline(file, line) || line.find_first_not_of(" \t\r") != std::string::npos)
                return false;
            if (!std::getline(file, line)) return false;
            std::istringstream sceneRow(line);
            Scene candidate;
            std::string command, wideName;
            if (!(sceneRow >> command >> std::quoted(candidate.id) >> std::quoted(wideName)) ||
                command != "SCENE" || !HasOnlyWhitespaceRemaining(sceneRow))
                return false;
            candidate.name = FromUtf8(wideName);

            std::vector<std::pair<EntityId, EntityId>> parentRecords;
            std::unordered_set<EntityId> parentedEntities;
            std::unordered_set<std::string> audioSourceKeys;
            std::unordered_set<std::string> assetReferenceKeys;
            SceneSchemaMigrationRegistry::Records records;
            while (std::getline(file, line))
                if (!line.empty()) records.push_back(line);
            auto migrations = SceneSchemaMigrationRegistry::CreateDefault();
            std::string migrationError;
            if (!migrations.Migrate(records, version, SceneSchemaMigrationRegistry::CurrentVersion, &migrationError)) return false;
            for (const auto& migratedLine : records)
            {
                const std::string& line = migratedLine;
                std::istringstream row(line);
                row >> command;
                if (command == "ENTITY")
                {
                    EntityId id = 0;
                    int enabled = 1;
                    std::string name;
                    if (!(row >> id >> enabled >> std::quoted(name)) || id == 0 ||
                        (enabled != 0 && enabled != 1) || candidate.world.FindEntity(id) ||
                        !HasOnlyWhitespaceRemaining(row))
                        return false;
                    const EntityId created = candidate.world.CreateEntity(name, id);
                    auto* entity = candidate.world.FindEntity(created);
                    entity->enabled = enabled != 0;
                }
                else if (command == "ACTOR_KIND")
                {
                    EntityId id = 0;
                    unsigned kind = 0;
                    if (!(row >> id >> kind) || !candidate.world.FindEntity(id) ||
                        kind > static_cast<unsigned>(ActorKind::Vehicle) ||
                        candidate.world.GetComponent<ActorKindComponent>(id) ||
                        !HasOnlyWhitespaceRemaining(row))
                        return false;
                    candidate.world.AddComponent<ActorKindComponent>(id,
                        ActorKindComponent{static_cast<ActorKind>(kind)});
                }
                else if (command == "MODEL")
                {
                    EntityId id = 0;
                    std::string assetGuid;
                    if (!(row >> id >> std::quoted(assetGuid)) || assetGuid.empty() ||
                        !candidate.world.FindEntity(id) || candidate.world.GetComponent<ModelComponent>(id) ||
                        !HasOnlyWhitespaceRemaining(row))
                        return false;
                    candidate.world.AddComponent<ModelComponent>(id, ModelComponent{std::move(assetGuid)});
                }
                else if (command == "MATERIAL")
                {
                    EntityId id = 0; std::string guid;
                    if (!(row >> id >> std::quoted(guid)) || guid.empty() ||
                        !candidate.world.FindEntity(id) || candidate.world.GetComponent<MaterialComponent>(id) ||
                        !HasOnlyWhitespaceRemaining(row))
                        return false;
                    candidate.world.AddComponent<MaterialComponent>(id, MaterialComponent{std::move(guid)});
                }
                else if (command == "TEXTURE")
                {
                    EntityId id = 0; std::string guid;
                    if (!(row >> id >> std::quoted(guid)) || guid.empty() ||
                        !candidate.world.FindEntity(id) || candidate.world.GetComponent<TextureComponent>(id) ||
                        !HasOnlyWhitespaceRemaining(row))
                        return false;
                    candidate.world.AddComponent<TextureComponent>(id, TextureComponent{std::move(guid)});
                }
                else if (command == "AUDIO_SOURCE")
                {
                    EntityId id = 0;
                    AudioSourceSettings source;
                    int looping = 0, stream = 0, spatialized = 0;
                    if (!(row >> id >> std::quoted(source.sourceId) >> std::quoted(source.assetGuid) >>
                        std::quoted(source.bus) >> source.volume >> source.pitch >> looping >> stream >> spatialized) ||
                        (looping != 0 && looping != 1) || (stream != 0 && stream != 1) ||
                        (spatialized != 0 && spatialized != 1))
                        return false;
                    for (float& value : source.localPosition) if (!(row >> value)) return false;
                    if (!(row >> source.minDistance >> source.maxDistance) || !candidate.world.FindEntity(id))
                        return false;
                    {
                        int playOnAwake = 1;
                        if (!(row >> std::quoted(source.displayName) >> source.dopplerFactor >>
                            source.priority >> playOnAwake) || (playOnAwake != 0 && playOnAwake != 1))
                            return false;
                        source.playOnAwake = playOnAwake != 0;
                        {
                            if (!(row >> source.spatialBlend)) return false;
                        }
                    }
                    source.looping = looping != 0;
                    source.stream = stream != 0;
                    source.spatialized = spatialized != 0;
                    if (!IsValidAudioSource(source) || !HasOnlyWhitespaceRemaining(row)) return false;
                    const std::string key = std::to_string(id) + ":" + source.sourceId;
                    if (!audioSourceKeys.insert(key).second) return false;
                    auto* component = candidate.world.GetComponent<AudioSourceComponent>(id);
                    if (!component) component = &candidate.world.AddComponent<AudioSourceComponent>(id);
                    component->sources.push_back(std::move(source));
                }
                else if (command == "ASSET_REFERENCE")
                {
                    EntityId id = 0;
                    std::string kind, sourceId, guid, relativePath, digest, projectId;
                    unsigned rawType = 0;
                    if (!(row >> id >> kind >> std::quoted(sourceId) >> std::quoted(guid) >>
                        rawType >> std::quoted(relativePath) >> std::quoted(digest) >>
                        std::quoted(projectId)) || guid.empty() ||
                        rawType > static_cast<unsigned>(Project::AssetType::Video) ||
                        !candidate.world.FindEntity(id)) return false;
                    row >> std::ws;
                    if (!row.eof()) return false;
                    const std::string key = std::to_string(id) + ":" + kind + ":" + sourceId;
                    if (!assetReferenceKeys.insert(key).second) return false;
                    Project::AssetReference reference;
                    reference.assetGuid = guid;
                    reference.expectedType = static_cast<Project::AssetType>(rawType);
                    reference.lastKnownRelativePath = std::filesystem::u8path(relativePath);
                    reference.contentSha256 = std::move(digest);
                    reference.registryNamespace.projectId.value = std::move(projectId);
                    if (!IsValidAssetReference(reference, guid)) return false;
                    if (kind == "MODEL")
                    {
                        if (!sourceId.empty()) return false;
                        auto* component = candidate.world.GetComponent<ModelComponent>(id);
                        if (!component || component->assetGuid != guid) return false;
                        component->assetReference = std::move(reference);
                    }
                    else if (kind == "MATERIAL")
                    {
                        if (!sourceId.empty()) return false;
                        auto* component = candidate.world.GetComponent<MaterialComponent>(id);
                        if (!component || component->assetGuid != guid) return false;
                        component->assetReference = std::move(reference);
                    }
                    else if (kind == "TEXTURE")
                    {
                        if (!sourceId.empty()) return false;
                        auto* component = candidate.world.GetComponent<TextureComponent>(id);
                        if (!component || component->assetGuid != guid) return false;
                        component->assetReference = std::move(reference);
                    }
                    else if (kind == "AUDIO")
                    {
                        auto* component = candidate.world.GetComponent<AudioSourceComponent>(id);
                        if (!component) return false;
                        const auto source = std::find_if(component->sources.begin(), component->sources.end(),
                            [&](const AudioSourceSettings& value) { return value.sourceId == sourceId; });
                        if (source == component->sources.end() || source->assetGuid != guid) return false;
                        source->assetReference = std::move(reference);
                    }
                    else return false;
                }
                else if (command == "TRANSFORM")
                {
                    EntityId id = 0;
                    GPlatform::Transform::TransformComponent transform;
                    if (!(row >> id)) return false;
                    for (float& value : transform.position) if (!(row >> value)) return false;
                    for (float& value : transform.rotation) if (!(row >> value)) return false;
                    for (float& value : transform.scale) if (!(row >> value)) return false;
                    if (!candidate.world.FindEntity(id) || !HasOnlyWhitespaceRemaining(row)) return false;
                    for (const float value : transform.position)
                        if (!std::isfinite(value) || std::abs(value) > 1.0e6f) return false;
                    for (const float value : transform.rotation)
                        if (!std::isfinite(value) || std::abs(value) > 1.0e6f) return false;
                    for (const float value : transform.scale)
                        if (!std::isfinite(value) || std::abs(value) > 1.0e6f) return false;
                    if (candidate.world.GetComponent<GPlatform::Transform::TransformComponent>(id)) return false;
                    candidate.world.AddComponent<GPlatform::Transform::TransformComponent>(id, transform);
                }
                else if (command == "PARENT")
                {
                    EntityId child = 0, parent = 0;
                    if (!(row >> child >> parent) || child == 0 || parent == 0 ||
                        !HasOnlyWhitespaceRemaining(row) || !parentedEntities.insert(child).second)
                        return false;
                    parentRecords.emplace_back(child, parent);
                }
                else if (command == "GPLATFORM_SHA256" && hasChecksum)
                {
                    // The trailer has already been verified over all preceding bytes.
                    break;
                }
                else
                {
                    // Unknown command records are opaque forward-version components.
                    // Retain the complete original line; do not parse, normalize, or discard payload fields.
                    candidate.unknownComponentRecords.push_back(line);
                }
            }
            for (const auto& [child, parent] : parentRecords)
                if (!candidate.world.SetParent(child, parent)) return false;
            candidate.dirty = false;
            scene = std::move(candidate);
            return true;
        }
        catch (...) { return false; }
    }
}
