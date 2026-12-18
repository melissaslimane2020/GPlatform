#include "GPlatform/Project/ProjectExportService.hpp"

#include "GPlatform/Project/AssetCooker.hpp"
#include "GPlatform/Project/DependencyExtractionService.hpp"
#include "GPlatform/Project/ProjectManifest.hpp"
#include "GPlatform/Scene/SceneSerializer.hpp"
#include "GPlatform/Timeline/TimelineSerializer.hpp"

#include <Windows.h>
#include <bcrypt.h>

#include <algorithm>
#include <cctype>
#include <array>
#include <fstream>
#include <iomanip>
#include <map>
#include <regex>
#include <functional>
#include <unordered_set>
#include <set>
#include <sstream>
#include <stdexcept>
#include <unordered_map>

namespace GPlatform::Project
{
    namespace
    {
        void SetSnapshot(ProjectExportSnapshot& snapshot, ExportJobStatus status,
            double progress, std::string message)
        {
            snapshot.status = status;
            snapshot.progress = std::clamp(progress, 0.0, 1.0);
            snapshot.message = std::move(message);
        }

        std::string Utf8Path(const std::filesystem::path& path)
        {
            const auto value = path.generic_u8string();
            return {reinterpret_cast<const char*>(value.data()), value.size()};
        }

        std::string JsonEscape(const std::string& value)
        {
            std::string out;
            out.reserve(value.size() + 8);
            for (unsigned char c : value)
            {
                switch (c)
                {
                case '"': out += "\\\""; break;
                case '\\': out += "\\\\"; break;
                case '\n': out += "\\n"; break;
                case '\r': out += "\\r"; break;
                case '\t': out += "\\t"; break;
                default:
                    if (c < 0x20) { constexpr char hex[] = "0123456789abcdef"; out += "\\u00"; out += hex[c >> 4]; out += hex[c & 15]; }
                    else out += static_cast<char>(c);
                }
            }
            return out;
        }

        std::string Sha256(const std::filesystem::path& path)
        {
            BCRYPT_ALG_HANDLE algorithm = nullptr;
            BCRYPT_HASH_HANDLE hash = nullptr;
            DWORD objectLength = 0, returned = 0;
            std::vector<UCHAR> object;
            std::array<UCHAR, 32> digest{};
            if (BCryptOpenAlgorithmProvider(&algorithm, BCRYPT_SHA256_ALGORITHM, nullptr, 0) < 0) return {};
            const auto close = [&] { if (algorithm) BCryptCloseAlgorithmProvider(algorithm, 0); };
            if (BCryptGetProperty(algorithm, BCRYPT_OBJECT_LENGTH, reinterpret_cast<PUCHAR>(&objectLength),
                sizeof(objectLength), &returned, 0) < 0 || objectLength == 0) { close(); return {}; }
            object.resize(objectLength);
            if (BCryptCreateHash(algorithm, &hash, object.data(), objectLength, nullptr, 0, 0) < 0) { close(); return {}; }
            std::ifstream input(path, std::ios::binary);
            if (!input) { BCryptDestroyHash(hash); close(); return {}; }
            std::array<char, 1024 * 1024> buffer{};
            while (input)
            {
                input.read(buffer.data(), static_cast<std::streamsize>(buffer.size()));
                const auto count = input.gcount();
                if (count > 0 && BCryptHashData(hash, reinterpret_cast<PUCHAR>(buffer.data()),
                    static_cast<ULONG>(count), 0) < 0) { BCryptDestroyHash(hash); close(); return {}; }
            }
            if (!input.eof() || BCryptFinishHash(hash, digest.data(), static_cast<ULONG>(digest.size()), 0) < 0)
            { BCryptDestroyHash(hash); close(); return {}; }
            BCryptDestroyHash(hash); close();
            constexpr char digits[] = "0123456789abcdef";
            std::string result(64, '0');
            for (std::size_t i = 0; i < digest.size(); ++i)
            { result[i * 2] = digits[digest[i] >> 4]; result[i * 2 + 1] = digits[digest[i] & 15]; }
            return result;
        }

        bool WriteJson(const std::filesystem::path& path, const ProjectExportSnapshot& snapshot,
            const ProjectManifest& project)
        {
            const auto temporary = std::filesystem::path(path.wstring() + L".tmp");
            {
                std::ofstream out(temporary, std::ios::binary | std::ios::trunc);
                if (!out) return false;
                out << "{\n  \"schema\": \"gplatform.export-manifest.v1\",\n"
                    << "  \"projectId\": \"" << JsonEscape(project.id) << "\",\n"
                    << "  \"projectName\": \"" << JsonEscape(Utf8Path(project.name)) << "\",\n"
                    << "  \"package\": \"" << JsonEscape(snapshot.packagePath.filename().string()) << "\",\n"
                    << "  \"dependencies\": [\n";
                for (std::size_t i = 0; i < snapshot.dependencies.size(); ++i)
                {
                    const auto& item = snapshot.dependencies[i];
                    out << "    {\"assetId\":\"" << JsonEscape(item.assetId) << "\",\"path\":\""
                        << JsonEscape(Utf8Path(item.relativePath)) << "\",\"sizeBytes\":" << item.sizeBytes
                        << ",\"sha256\":\"" << item.sha256 << "\",\"dependencies\":[";
                    for (std::size_t j = 0; j < item.dependencies.size(); ++j)
                    { if (j) out << ','; out << '\"' << JsonEscape(item.dependencies[j]) << '\"'; }
                    out << "]}" << (i + 1 == snapshot.dependencies.size() ? "\n" : ",\n");
                }
                out << "  ]\n}\n";
                out.flush();
                if (!out) { out.close(); std::error_code ec; std::filesystem::remove(temporary, ec); return false; }
            }
            return MoveFileExW(temporary.c_str(), path.c_str(), MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH) != FALSE;
        }

        class TemporaryFileCleanup final
        {
        public:
            explicit TemporaryFileCleanup(std::filesystem::path path) : m_path(std::move(path)) {}
            ~TemporaryFileCleanup()
            {
                if (!m_released)
                {
                    std::error_code error;
                    std::filesystem::remove(m_path, error);
                }
            }
            void Release() noexcept { m_released = true; }
            TemporaryFileCleanup(const TemporaryFileCleanup&) = delete;
            TemporaryFileCleanup& operator=(const TemporaryFileCleanup&) = delete;
        private:
            std::filesystem::path m_path;
            bool m_released = false;
        };

        class TemporaryDirectoryCleanup final
        {
        public:
            explicit TemporaryDirectoryCleanup(std::filesystem::path path) : m_path(std::move(path)) {}
            ~TemporaryDirectoryCleanup()
            {
                std::error_code error;
                std::filesystem::remove_all(m_path, error);
            }
            TemporaryDirectoryCleanup(const TemporaryDirectoryCleanup&) = delete;
            TemporaryDirectoryCleanup& operator=(const TemporaryDirectoryCleanup&) = delete;
        private:
            std::filesystem::path m_path;
        };

        bool WriteReport(const std::filesystem::path& path, const ProjectExportSnapshot& snapshot)
        {
            const auto temporary = std::filesystem::path(path.wstring() + L".tmp");
            {
                std::ofstream out(temporary, std::ios::binary | std::ios::trunc);
                if (!out) return false;
                out << "{\n  \"schema\": \"gplatform.export-report.v1\",\n"
                    << "  \"jobId\": \"" << JsonEscape(snapshot.jobId) << "\",\n"
                    << "  \"status\": \"completed\",\n"
                    << "  \"package\": \"" << JsonEscape(Utf8Path(snapshot.packagePath)) << "\",\n"
                    << "  \"dependencyCount\": " << snapshot.dependencies.size() << ",\n"
                    << "  \"manifest\": \"" << JsonEscape(Utf8Path(snapshot.manifestPath)) << "\"\n}\n";
                out.flush();
                if (!out) { out.close(); std::error_code ec; std::filesystem::remove(temporary, ec); return false; }
            }
            return MoveFileExW(temporary.c_str(), path.c_str(), MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH) != FALSE;
        }
    }


    bool ProjectExportService::VerifyEmbeddedManifest(const std::filesystem::path& projectRoot,
        std::string* error) noexcept
    {
        const auto fail = [&](const std::string& message) { if (error) *error = message; return false; };
        try
        {
            const auto root = std::filesystem::weakly_canonical(std::filesystem::absolute(projectRoot));
            const auto manifestPath = root / L"GPlatformExportManifest.json";
            std::ifstream input(manifestPath, std::ios::binary);
            if (!input) return fail("Package is missing its embedded GPlatform export manifest");
            const std::string json((std::istreambuf_iterator<char>(input)), std::istreambuf_iterator<char>());
            if (input.bad() || json.empty()) return fail("Embedded export manifest is unreadable");
            if (!std::regex_search(json, std::regex(R"re("schema"\s*:\s*"gplatform\.export-manifest\.v1")re")))
                return fail("Embedded export manifest schema is unsupported");

            ProjectManifest project;
            if (!ProjectManifest::Load(root / L"Project.gproj", project))
                return fail("Packaged project manifest could not be loaded");
            const std::filesystem::path assetDirectory(project.assetDirectory);
            if (assetDirectory.empty() || assetDirectory.is_absolute() ||
                assetDirectory.has_root_name() || assetDirectory.has_root_directory())
                return fail("Packaged project declares an unsafe asset directory");
            for (const auto& part : assetDirectory)
                if (part == L".." || part == L".")
                    return fail("Packaged project asset directory escapes the project root");
            const auto absoluteAssetRoot = std::filesystem::weakly_canonical(root / assetDirectory);
            std::smatch projectIdMatch;
            if (!std::regex_search(json, projectIdMatch,
                std::regex(R"re("projectId"\s*:\s*"((?:\\.|[^"\\])*)")re")) ||
                projectIdMatch.size() < 2 || projectIdMatch[1].str() != project.id)
                return fail("Embedded export manifest project identity does not match Project.gproj");

            const auto arrayStart = json.find("\"dependencies\"");
            const auto open = arrayStart == std::string::npos ? std::string::npos : json.find('[', arrayStart);
            if (open == std::string::npos) return fail("Embedded dependency manifest array is malformed");
            std::size_t close = std::string::npos;
            std::size_t depth = 0; bool inString = false; bool escaped = false;
            for (std::size_t i = open; i < json.size(); ++i)
            {
                const char c = json[i];
                if (inString)
                {
                    if (escaped) escaped = false;
                    else if (c == '\\\\') escaped = true;
                    else if (c == '"') inString = false;
                    continue;
                }
                if (c == '"') { inString = true; continue; }
                if (c == '[') ++depth;
                else if (c == ']' && --depth == 0) { close = i; break; }
            }
            if (close == std::string::npos) return fail("Embedded dependency manifest array is unterminated");
            const std::string array = json.substr(open + 1, close - open - 1);
            const std::regex itemPattern(R"re(\{\s*"assetId"\s*:\s*"((?:\\.|[^"\\])*)"\s*,\s*"path"\s*:\s*"((?:\\.|[^"\\])*)"\s*,\s*"sizeBytes"\s*:\s*([0-9]+)\s*,\s*"sha256"\s*:\s*"([0-9a-f]{64})"\s*,\s*"dependencies"\s*:\s*\[([^\]]*)\]\s*\})re");
            const std::regex stringPattern(R"re("((?:\\.|[^"\\])*)")re");
            const auto unescape = [](const std::string& value)
            {
                std::string result;
                for (std::size_t i = 0; i < value.size(); ++i)
                {
                    if (value[i] != '\\\\' || i + 1 >= value.size()) { result.push_back(value[i]); continue; }
                    const char c = value[++i];
                    switch (c)
                    {
                    case '"': result.push_back('"'); break; case '\\\\': result.push_back('\\\\'); break;
                    case '/': result.push_back('/'); break; case 'n': result.push_back('\\n'); break;
                    case 'r': result.push_back('\\r'); break; case 't': result.push_back('\\t'); break;
                    case 'b': result.push_back('\\b'); break; case 'f': result.push_back('\\f'); break;
                    case 'u':
                        if (i + 4 < value.size() && value.compare(i + 1, 2, "00") == 0)
                        {
                            const auto hex = [](char x) -> int { if (x >= '0' && x <= '9') return x - '0'; x = static_cast<char>(std::tolower(static_cast<unsigned char>(x))); return x >= 'a' && x <= 'f' ? x - 'a' + 10 : 0; };
                            result.push_back(static_cast<char>((hex(value[i + 3]) << 4) | hex(value[i + 4]))); i += 4;
                        }
                        break;
                    default: result.push_back(c); break;
                    }
                }
                return result;
            };
            std::unordered_map<std::string, std::vector<std::string>> graph;
            std::unordered_set<std::wstring> uniquePaths;
            std::size_t parsed = 0;
            for (std::sregex_iterator it(array.begin(), array.end(), itemPattern), end; it != end; ++it)
            {
                const auto id = unescape((*it)[1].str());
                const auto pathText = unescape((*it)[2].str());
                const auto size = std::stoull((*it)[3].str());
                const auto digest = (*it)[4].str();
                if (id.empty() || graph.contains(id)) return fail("Embedded manifest contains an empty or duplicate asset GUID");
                const auto relative = std::filesystem::u8path(pathText);
                if (relative.empty() || relative.is_absolute() || relative.has_root_name() || relative.has_root_directory())
                    return fail("Embedded manifest contains an unsafe dependency path");
                for (const auto& part : relative) if (part == L".." || part == L".")
                    return fail("Embedded manifest dependency path escapes the project root");
                const auto absolute = std::filesystem::weakly_canonical(root / relative);
                const auto within = absolute.lexically_relative(root);
                const auto withinAssets = absolute.lexically_relative(absoluteAssetRoot);
                if (within.empty() || within.is_absolute() ||
                    std::any_of(within.begin(), within.end(), [](const auto& part) { return part == L".."; }) ||
                    withinAssets.empty() || withinAssets.is_absolute() ||
                    std::any_of(withinAssets.begin(), withinAssets.end(), [](const auto& part) { return part == L".."; }) ||
                    !std::filesystem::is_regular_file(absolute))
                    return fail("Packaged dependency is missing or escapes the configured asset directory: " + pathText);
                if (!uniquePaths.insert(relative.lexically_normal().generic_wstring()).second)
                    return fail("Embedded manifest contains duplicate dependency paths");
                if (std::filesystem::file_size(absolute) != size || Sha256(absolute) != digest)
                    return fail("Packaged dependency failed size or SHA-256 verification: " + pathText);
                auto& edges = graph[id];
                const auto edgeText = (*it)[5].str();
                for (std::sregex_iterator edge(edgeText.begin(), edgeText.end(), stringPattern), edgeEnd; edge != edgeEnd; ++edge)
                    edges.push_back(unescape((*edge)[1].str()));
                ++parsed;
            }
            if (parsed == 0 && array.find_first_not_of(" \\t\\r\\n") != std::string::npos)
                return fail("Embedded dependency manifest contains malformed entries");
            for (const auto& [id, edges] : graph)
                for (const auto& edge : edges)
                    if (!graph.contains(edge)) return fail("Embedded manifest references a missing dependency GUID: " + edge);
            enum class Mark : unsigned char { Visiting, Visited };
            std::unordered_map<std::string, Mark> marks;
            std::function<bool(const std::string&)> visit = [&](const std::string& id)
            {
                const auto found = marks.find(id);
                if (found != marks.end()) return found->second == Mark::Visited;
                marks.emplace(id, Mark::Visiting);
                for (const auto& edge : graph.at(id))
                {
                    const auto child = marks.find(edge);
                    if (child != marks.end() && child->second == Mark::Visiting) return false;
                    if (!visit(edge)) return false;
                }
                marks[id] = Mark::Visited;
                return true;
            };
            for (const auto& [id, edges] : graph)
                if (!visit(id)) return fail("Embedded manifest dependency graph contains a cycle");

            const auto requirePackagedAsset = [&](const std::string& id)
            {
                return id.empty() || graph.contains(id);
            };
            const auto scenesDirectory = root / L"Scenes";
            if (!std::filesystem::is_directory(scenesDirectory))
                return fail("Packaged project is missing its Scenes directory");
            for (const auto& entry : std::filesystem::recursive_directory_iterator(scenesDirectory))
            {
                if (!entry.is_regular_file() || entry.path().extension() != L".gscene") continue;
                Scene::Scene packagedScene;
                if (!Scene::SceneSerializer::Load(packagedScene, entry.path()))
                    return fail("Player could not validate a packaged scene: " + Utf8Path(entry.path()));
                bool validReferences = true;
                packagedScene.world.ForEach<Scene::ModelComponent>([&](Scene::EntityId, const Scene::ModelComponent& c)
                    { if (!requirePackagedAsset(c.assetGuid)) validReferences = false; });
                packagedScene.world.ForEach<Scene::MaterialComponent>([&](Scene::EntityId, const Scene::MaterialComponent& c)
                    { if (!requirePackagedAsset(c.assetGuid)) validReferences = false; });
                packagedScene.world.ForEach<Scene::TextureComponent>([&](Scene::EntityId, const Scene::TextureComponent& c)
                    { if (!requirePackagedAsset(c.assetGuid)) validReferences = false; });
                packagedScene.world.ForEach<Scene::AudioSourceComponent>([&](Scene::EntityId, const Scene::AudioSourceComponent& c)
                    { for (const auto& source : c.sources) if (!requirePackagedAsset(source.assetGuid)) validReferences = false; });
                if (!validReferences)
                    return fail("A packaged scene references an asset absent from the verified export manifest");
            }
            const auto timelinesDirectory = root / L"Timelines";
            if (!std::filesystem::is_directory(timelinesDirectory))
                return fail("Packaged project is missing its Timelines directory");
            for (const auto& entry : std::filesystem::recursive_directory_iterator(timelinesDirectory))
            {
                if (!entry.is_regular_file() || entry.path().extension() != L".gtimeline") continue;
                Timeline::TimelineEngine packagedTimeline;
                if (!Timeline::TimelineSerializer::Load(packagedTimeline, entry.path()))
                    return fail("Player could not validate a packaged Timeline: " + Utf8Path(entry.path()));
                const auto state = packagedTimeline.Snapshot();
                for (const auto& clip : state.clips)
                    if (!requirePackagedAsset(clip.assetId))
                        return fail("A packaged Timeline references an asset absent from the verified export manifest");
            }
            return true;
        }
        catch (const std::exception& exception) { return fail(std::string("Embedded manifest verification failed: ") + exception.what()); }
        catch (...) { return fail("Embedded manifest verification failed with an unknown error"); }
    }

    ProjectExportService::~ProjectExportService() { Cancel(); Wait(); }

    bool ProjectExportService::StartExport(const std::filesystem::path& manifestPath,
        const std::filesystem::path& packagePath, ProjectExportOptions options)
    {
        std::lock_guard lock(m_mutex);
        if (manifestPath.empty() || packagePath.empty()) return false;
        if (m_worker.joinable())
        {
            if (m_snapshot.status == ExportJobStatus::Queued ||
                m_snapshot.status == ExportJobStatus::Validating ||
                m_snapshot.status == ExportJobStatus::ResolvingDependencies ||
                m_snapshot.status == ExportJobStatus::Cooking) return false;
            m_worker.join();
        }
        m_cancelRequested.store(false);
        m_snapshot = {};
        m_snapshot.jobId = std::to_string(GetTickCount64());
        m_snapshot.packagePath = packagePath;
        m_snapshot.manifestPath = std::filesystem::path(packagePath.wstring() + L".manifest.json");
        m_snapshot.reportPath = std::filesystem::path(packagePath.wstring() + L".report.json");
        m_snapshot.startedAt = std::chrono::system_clock::now();
        SetSnapshot(m_snapshot, ExportJobStatus::Queued, 0.0, "Export queued");
        m_worker = std::jthread([this, manifestPath, packagePath, options](std::stop_token stop)
            { Run(manifestPath, packagePath, options, stop); });
        return true;
    }

    ProjectExportSnapshot ProjectExportService::Snapshot() const
    {
        std::lock_guard lock(m_mutex);
        return m_snapshot;
    }

    void ProjectExportService::Cancel() noexcept
    {
        m_cancelRequested.store(true);
        if (m_worker.joinable()) m_worker.request_stop();
    }

    void ProjectExportService::Wait() noexcept
    {
        if (m_worker.joinable()) m_worker.join();
    }

    void ProjectExportService::Run(std::filesystem::path manifestPath,
        std::filesystem::path packagePath, ProjectExportOptions options, std::stop_token stop) noexcept
    {
        const auto cancelled = [&] { return stop.stop_requested() || m_cancelRequested.load(); };
        const auto update = [&](ExportJobStatus status, double progress, std::string message)
        { std::lock_guard lock(m_mutex); SetSnapshot(m_snapshot, status, progress, std::move(message)); };
        try
        {
            update(ExportJobStatus::Validating, 0.05, "Validating project manifest and startup content");
            ProjectManifest manifest;
            if (!ProjectManifest::Load(manifestPath, manifest)) throw std::runtime_error("Project manifest is invalid");
            const auto root = std::filesystem::weakly_canonical(std::filesystem::absolute(manifestPath)).parent_path();
            const std::filesystem::path sceneRelative(manifest.startScene), timelineRelative(manifest.startTimeline);
            const auto isSafeProjectPath = [](const std::filesystem::path& path)
            {
                if (path.empty() || path.is_absolute() || path.has_root_name() || path.has_root_directory())
                    return false;
                for (const auto& part : path)
                    if (part == L".." || part == L".") return false;
                return true;
            };
            if (!isSafeProjectPath(sceneRelative) || !isSafeProjectPath(timelineRelative))
                throw std::runtime_error("Manifest contains an unsafe startup path");
            Scene::Scene scene;
            if (!Scene::SceneSerializer::Load(scene, root / sceneRelative))
                throw std::runtime_error("Startup scene could not be deserialized");
            Timeline::TimelineEngine timeline;
            if (!Timeline::TimelineSerializer::Load(timeline, root / timelineRelative))
                throw std::runtime_error("Startup Timeline could not be deserialized");
            if (cancelled()) throw std::runtime_error("Export cancelled");

            // The package must reproduce the complete project, not only its startup
            // documents. Collect every nested Scene and Timeline and reject links
            // whose resolved targets escape the project root.
            std::set<std::filesystem::path> sceneDocuments{sceneRelative};
            std::set<std::filesystem::path> timelineDocuments{timelineRelative};
            const auto collectDocuments = [&](const std::filesystem::path& directory,
                const std::filesystem::path& extension, std::set<std::filesystem::path>& documents)
            {
                const auto contentRoot = root / directory;
                if (!std::filesystem::is_directory(contentRoot))
                    throw std::runtime_error("Project is missing its " + Utf8Path(directory) + " directory");
                for (const auto& entry : std::filesystem::recursive_directory_iterator(contentRoot))
                {
                    if (!entry.is_regular_file() || entry.path().extension() != extension) continue;
                    const auto canonical = std::filesystem::weakly_canonical(entry.path());
                    const auto relative = canonical.lexically_relative(root);
                    if (relative.empty() || relative.is_absolute() ||
                        std::any_of(relative.begin(), relative.end(), [](const auto& part) { return part == L".."; }) ||
                        !std::filesystem::is_regular_file(canonical))
                        throw std::runtime_error("Project content document escapes the project root: " + Utf8Path(entry.path()));
                    documents.insert(relative.lexically_normal());
                }
            };
            collectDocuments(L"Scenes", L".gscene", sceneDocuments);
            collectDocuments(L"Timelines", L".gtimeline", timelineDocuments);
            std::map<std::filesystem::path, std::string> contentDocumentHashes;
            for (const auto& relative : sceneDocuments)
                contentDocumentHashes.emplace(relative, Sha256(root / relative));
            for (const auto& relative : timelineDocuments)
                contentDocumentHashes.emplace(relative, Sha256(root / relative));
            for (const auto& [relative, digest] : contentDocumentHashes)
                if (digest.empty())
                    throw std::runtime_error("Could not fingerprint project content document: " + Utf8Path(relative));

            update(ExportJobStatus::ResolvingDependencies, 0.20, "Building complete project Scene and Timeline dependency graph");
            AssetRegistry registry;
            if (!registry.Scan(root, manifest.assetDirectory))
                throw std::runtime_error("Asset registry scan failed; dependency graph cannot be trusted");
            const auto registrySnapshot = registry.CaptureSnapshot();
            if (!registrySnapshot)
                throw std::runtime_error("Asset registry snapshot could not be captured");
            std::unordered_map<std::string, const AssetRecord*> byId;
            for (const auto& asset : registrySnapshot->assets)
            {
                if (asset.id.empty() || !byId.emplace(asset.id, &asset).second)
                    throw std::runtime_error("Asset registry contains an empty or duplicate asset GUID");
            }
            std::map<std::string, std::set<std::string>> graph;
            const auto addReference = [&](const std::string& owner, const std::string& id)
            {
                if (id.empty()) return;
                const auto found = byId.find(id);
                if (found == byId.end())
                    throw std::runtime_error("Unresolved asset GUID referenced by project content: " + id);
                graph[owner].insert(id);
                graph.try_emplace(id);
            };
            const auto collectSceneReferences = [&](Scene::Scene& candidate)
            {
                const std::string owner = "scene:" + candidate.id;
                candidate.world.ForEach<Scene::ModelComponent>(
                    [&](Scene::EntityId, const Scene::ModelComponent& c) { addReference(owner, c.assetGuid); });
                candidate.world.ForEach<Scene::MaterialComponent>(
                    [&](Scene::EntityId, const Scene::MaterialComponent& c) { addReference(owner, c.assetGuid); });
                candidate.world.ForEach<Scene::TextureComponent>(
                    [&](Scene::EntityId, const Scene::TextureComponent& c) { addReference(owner, c.assetGuid); });
                candidate.world.ForEach<Scene::AudioSourceComponent>(
                    [&](Scene::EntityId, const Scene::AudioSourceComponent& c) {
                        for (const auto& source : c.sources) addReference(owner, source.assetGuid);
                    });
            };
            for (const auto& relative : sceneDocuments)
            {
                Scene::Scene candidate;
                if (!Scene::SceneSerializer::Load(candidate, root / relative))
                    throw std::runtime_error("Project Scene could not be deserialized: " + Utf8Path(relative));
                collectSceneReferences(candidate);
            }
            const auto collectTimelineReferences = [&](Timeline::TimelineEngine& candidate)
            {
                const auto state = candidate.Snapshot();
                const std::string owner = "timeline:" + state.id;
                for (const auto& clip : state.clips)
                    addReference(owner, clip.assetId);
            };
            for (const auto& relative : timelineDocuments)
            {
                Timeline::TimelineEngine candidate;
                if (!Timeline::TimelineSerializer::Load(candidate, root / relative))
                    throw std::runtime_error("Project Timeline could not be deserialized: " + Utf8Path(relative));
                collectTimelineReferences(candidate);
            }

            std::vector<std::string> dependencyRoots;
            for (const auto& [owner, dependencies] : graph)
                if (owner.starts_with("scene:") || owner.starts_with("timeline:"))
                    dependencyRoots.insert(dependencyRoots.end(), dependencies.begin(), dependencies.end());

            if (!dependencyRoots.empty())
            {
                DependencyExtractionService dependencyExtraction;
                DependencyAnalysisRequest request;
                request.projectRoot = root;
                request.assets = registrySnapshot->assets;
                request.rootAssetIds = std::move(dependencyRoots);
                request.cancellation = stop;
                const auto analysis = dependencyExtraction.Analyze(request);
                if (!analysis.Succeeded())
                    throw std::runtime_error(analysis.diagnostics.empty()
                        ? "Dependency extraction or resolution failed"
                        : analysis.diagnostics.front().message);
                for (const auto& [assetId, dependencies] : analysis.graph)
                    graph[assetId] = dependencies;
            }
            if (cancelled()) throw std::runtime_error("Export cancelled");

            ProjectExportSnapshot local;
            {
                std::lock_guard lock(m_mutex);
                local = m_snapshot;
            }
            std::set<std::string> selected;
            for (const auto& [owner, dependencies] : graph)
                if (!owner.starts_with("scene:") && !owner.starts_with("timeline:"))
                    selected.insert(owner);
            for (const auto& [owner, dependencies] : graph)
                if (owner.starts_with("scene:") || owner.starts_with("timeline:"))
                    selected.insert(dependencies.begin(), dependencies.end());
            for (const auto& id : selected)
            {
                if (cancelled()) throw std::runtime_error("Export cancelled");
                const auto found = byId.find(id);
                if (found == byId.end()) throw std::runtime_error("Dependency graph contains an unknown asset");
                const auto* asset = found->second;
                ExportDependency item;
                item.assetId = id;
                item.relativePath = asset->relativePath;
                item.sizeBytes = asset->sizeBytes;
                item.sha256 = Sha256(root / asset->relativePath);
                if (item.sha256.empty()) throw std::runtime_error("SHA-256 computation failed for " + Utf8Path(asset->relativePath));
                const auto edges = graph.find(id);
                if (edges != graph.end()) item.dependencies.assign(edges->second.begin(), edges->second.end());
                local.dependencies.push_back(std::move(item));
            }
            {
                std::lock_guard lock(m_mutex);
                m_snapshot.dependencies = local.dependencies;
            }
            {
                std::lock_guard lock(m_mutex);
                local = m_snapshot;
            }
            if (!WriteJson(local.manifestPath, local, manifest))
                throw std::runtime_error("Could not prepare export manifest for package embedding");
            std::ifstream manifestInput(local.manifestPath, std::ios::binary);
            if (!manifestInput) throw std::runtime_error("Could not read prepared export manifest");
            std::string embeddedManifest((std::istreambuf_iterator<char>(manifestInput)), std::istreambuf_iterator<char>());
            if (manifestInput.bad() || embeddedManifest.empty())
                throw std::runtime_error("Prepared export manifest is incomplete");

            update(ExportJobStatus::Cooking, 0.55, "Cooking validated project package");
            const auto stagedPackagePath = std::filesystem::path(
                packagePath.wstring() + L".pending-" + std::filesystem::path(local.jobId).wstring());
            if (std::filesystem::exists(stagedPackagePath))
                throw std::runtime_error("A previous staged export package already exists");
            TemporaryFileCleanup stagedPackageCleanup(stagedPackagePath);
            AssetCookOptions cookOptions;
            cookOptions.embeddedManifestJson = std::move(embeddedManifest);
            cookOptions.useExplicitAssetList = true;
            cookOptions.includedAssetPaths.reserve(local.dependencies.size());
            for (const auto& dependency : local.dependencies)
                cookOptions.includedAssetPaths.push_back(dependency.relativePath);
            cookOptions.onProgress = [&](std::uint64_t completed, std::uint64_t total)
            {
                if (cancelled()) return false;
                const double fraction = total == 0 ? 1.0 : static_cast<double>(completed) / static_cast<double>(total);
                update(ExportJobStatus::Cooking, 0.55 + 0.40 * fraction,
                    "Cooking package data: " + std::to_string(completed) + " / " + std::to_string(total) + " bytes");
                return !cancelled();
            };
            std::string error;
            if (!AssetCooker::CookProject(manifestPath, stagedPackagePath, cookOptions, &error))
                throw std::runtime_error(error.empty() ? "AssetCooker failed" : error);
            if (cancelled()) throw std::runtime_error("Export cancelled before package publication");
            for (const auto& [relative, digest] : contentDocumentHashes)
            {
                if (cancelled()) throw std::runtime_error("Export cancelled during project-content verification");
                if (Sha256(root / relative) != digest)
                    throw std::runtime_error("Project content changed during export: " + Utf8Path(relative));
            }
            if (options.verifyHashesAfterCook)
            {
                for (const auto& item : local.dependencies)
                {
                    if (cancelled()) throw std::runtime_error("Export cancelled during integrity verification");
                    if (Sha256(root / item.relativePath) != item.sha256)
                        throw std::runtime_error("Source asset changed during export: " + Utf8Path(item.relativePath));
                }
            }
            {
                std::lock_guard lock(m_mutex);
                local = m_snapshot;
            }
            const auto verificationRoot = std::filesystem::path(
                stagedPackagePath.wstring() + L".verify-" + std::to_wstring(GetTickCount64()));
            if (std::filesystem::exists(verificationRoot))
                throw std::runtime_error("Project export verification directory already exists");
            TemporaryDirectoryCleanup verificationCleanup(verificationRoot);
            std::string verificationError;
            if (!AssetCooker::ExtractPackage(stagedPackagePath, verificationRoot, &verificationError))
                throw std::runtime_error("Cooked package could not be imported for round-trip verification: " +
                    (verificationError.empty() ? std::string("unknown extraction error") : verificationError));
            if (!ProjectExportService::VerifyEmbeddedManifest(verificationRoot, &verificationError))
                throw std::runtime_error("Cooked package failed project reconstruction verification: " +
                    (verificationError.empty() ? std::string("unknown manifest verification error") : verificationError));
            if (cancelled()) throw std::runtime_error("Export cancelled before package publication");
            if (!MoveFileExW(stagedPackagePath.c_str(), packagePath.c_str(),
                MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH))
                throw std::runtime_error("Could not atomically publish the fully verified project package");
            stagedPackageCleanup.Release();
            if (!WriteReport(local.reportPath, local))
                throw std::runtime_error("Could not atomically write export report");
            std::lock_guard lock(m_mutex);
            SetSnapshot(m_snapshot, ExportJobStatus::Completed, 1.0, "Project package and export reports completed");
            m_snapshot.finishedAt = std::chrono::system_clock::now();
        }
        catch (const std::exception& e)
        {
            std::lock_guard lock(m_mutex);
            m_snapshot.error = e.what();
            const bool wasCancelled = cancelled() || m_snapshot.error == "Export cancelled";
            SetSnapshot(m_snapshot, wasCancelled ? ExportJobStatus::Cancelled : ExportJobStatus::Failed,
                m_snapshot.progress, wasCancelled ? "Export cancelled" : "Export failed");
            m_snapshot.finishedAt = std::chrono::system_clock::now();
        }
        catch (...)
        {
            std::lock_guard lock(m_mutex);
            m_snapshot.error = "Unknown export failure";
            SetSnapshot(m_snapshot, ExportJobStatus::Failed, m_snapshot.progress, "Export failed");
            m_snapshot.finishedAt = std::chrono::system_clock::now();
        }
    }
}
