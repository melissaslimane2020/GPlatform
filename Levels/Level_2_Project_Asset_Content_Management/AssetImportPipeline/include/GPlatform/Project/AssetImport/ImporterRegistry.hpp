#pragma once

#include "GPlatform/Project/AssetImport/CIR.hpp"

#include <cstdint>
#include <filesystem>
#include <memory>
#include <shared_mutex>
#include <string>
#include <stop_token>
#include <vector>
#include <unordered_map>

namespace GPlatform::Project::AssetImport
{
    struct ImportRequest
    {
        std::filesystem::path source;
        std::filesystem::path projectRoot;
        ImportLimits limits{};
    };
    struct ImporterCapability
    {
        std::string formatId;
        std::vector<std::string> extensions;
        bool preservesSceneHierarchy=false;
        bool preservesPBR=false;
        bool preservesSkinning=false;
        bool preservesAnimations=false;
        bool preservesMorphTargets=false;
    };
    struct ImportProbe
    {
        std::uint8_t confidence=0;
        std::string reason;
        [[nodiscard]] bool Supported() const noexcept { return confidence>0; }
    };

    class IAssetImporter
    {
    public:
        virtual ~IAssetImporter()=default;
        [[nodiscard]] virtual std::string Id() const=0;
        // Bump when importer behavior or its output contract changes.
        [[nodiscard]] virtual std::uint32_t Version() const noexcept { return 1; }
        [[nodiscard]] virtual ImporterCapability Capabilities() const=0;
        [[nodiscard]] virtual ImportProbe Probe(const ImportRequest& request) const=0;
        [[nodiscard]] virtual ImportResult<CIRDocument> Import(const ImportRequest& request) const=0;
        // Compatibility default for existing importers; cancellable importers override this.
        [[nodiscard]] virtual ImportResult<CIRDocument> Import(const ImportRequest& request,std::stop_token token) const
        {
            if(token.stop_requested()) { ImportResult<CIRDocument> result; result.AddDiagnostic({DiagnosticSeverity::Warning,ImportStage::Preflight,ImportError::ImportFailed,request.source,"Import cancelled before dispatch.",0,0}); return result; }
            return Import(request);
        }
    };

    struct ImporterProbeMatch
    {
        std::string importerId;
        std::uint32_t importerVersion=1;
        ImportProbe probe;
        ImporterCapability capabilities;
    };

    class ImporterRegistry final
    {
    public:
        [[nodiscard]] bool Register(std::shared_ptr<IAssetImporter> importer);
        [[nodiscard]] bool Unregister(const std::string& importerId);
        [[nodiscard]] std::vector<ImporterProbeMatch> Probe(const ImportRequest& request) const;
        [[nodiscard]] std::vector<ImporterCapability> DiscoverCapabilities() const;
        [[nodiscard]] std::unordered_map<std::string,std::uint32_t> DiscoverVersions() const;
        [[nodiscard]] ImportResult<CIRDocument> ImportBest(const ImportRequest& request) const;
        [[nodiscard]] ImportResult<CIRDocument> ImportBest(const ImportRequest& request,std::stop_token token) const;
        [[nodiscard]] std::size_t Size() const noexcept;
    private:
        mutable std::shared_mutex m_mutex;
        std::vector<std::shared_ptr<IAssetImporter>> m_importers;
    };

    [[nodiscard]] std::shared_ptr<IAssetImporter> CreateAssimpCIRImporter();
}
