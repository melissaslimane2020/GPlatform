#include "GPlatform/Project/AssetImport/ImporterRegistry.hpp"

#include <algorithm>
#include <cctype>
#include <mutex>
#include <utility>
#include <stop_token>

namespace GPlatform::Project::AssetImport
{
namespace
{
    class AssimpCIRImporter final : public IAssetImporter
    {
    public:
        std::string Id() const override { return "gplatform.assimp.cir"; }
        ImporterCapability Capabilities() const override
        {
            return {"assimp.interchange",{"fbx","gltf","glb","dae","3ds","obj"},true,true,true,true,true};
        }
        ImportProbe Probe(const ImportRequest& request) const override
        {
            ImportProbe probe;
            const auto extension=request.source.extension().string();
            std::string normalized; normalized.reserve(extension.size());
            for(unsigned char c:extension) if(c!='.') normalized.push_back(static_cast<char>(std::tolower(c)));
            const auto caps=Capabilities();
            if(std::find(caps.extensions.begin(),caps.extensions.end(),normalized)!=caps.extensions.end()) {
                probe.confidence=80; probe.reason="File extension is supported by the Assimp CIR backend.";
            }
            return probe;
        }
        ImportResult<CIRDocument> Import(const ImportRequest& request) const override
        {
            return Import(request,{});
        }
        ImportResult<CIRDocument> Import(const ImportRequest& request,std::stop_token token) const override
        {
            return CIRInterchangeImporter::ImportAssimp(request.source,request.projectRoot,request.limits,token);
        }
    };
}

bool ImporterRegistry::Register(std::shared_ptr<IAssetImporter> importer)
{
    if(!importer || importer->Id().empty()) return false;
    std::unique_lock lock(m_mutex);
    if(std::any_of(m_importers.begin(),m_importers.end(),[&](const auto& item){return item->Id()==importer->Id();}))
        return false;
    m_importers.push_back(std::move(importer));
    return true;
}

bool ImporterRegistry::Unregister(const std::string& importerId)
{
    std::unique_lock lock(m_mutex);
    const auto oldSize=m_importers.size();
    std::erase_if(m_importers,[&](const auto& item){return item->Id()==importerId;});
    return m_importers.size()!=oldSize;
}

std::vector<ImporterProbeMatch> ImporterRegistry::Probe(const ImportRequest& request) const
{
    std::vector<std::shared_ptr<IAssetImporter>> snapshot;
    { std::shared_lock lock(m_mutex); snapshot=m_importers; }
    std::vector<ImporterProbeMatch> matches;
    for(const auto& importer:snapshot) {
        auto probe=importer->Probe(request);
        if(probe.Supported()) matches.push_back({importer->Id(),importer->Version(),std::move(probe),importer->Capabilities()});
    }
    std::stable_sort(matches.begin(),matches.end(),[](const auto& a,const auto& b){
        return a.probe.confidence>b.probe.confidence;
    });
    return matches;
}

std::vector<ImporterCapability> ImporterRegistry::DiscoverCapabilities() const
{
    std::shared_lock lock(m_mutex);
    std::vector<ImporterCapability> capabilities; capabilities.reserve(m_importers.size());
    for(const auto& importer:m_importers) capabilities.push_back(importer->Capabilities());
    return capabilities;
}

std::unordered_map<std::string,std::uint32_t> ImporterRegistry::DiscoverVersions() const
{
    std::shared_lock lock(m_mutex);
    std::unordered_map<std::string,std::uint32_t> versions;
    versions.reserve(m_importers.size());
    for(const auto& importer:m_importers)
        if(importer) versions.emplace(importer->Id(),importer->Version());
    return versions;
}

ImportResult<CIRDocument> ImporterRegistry::ImportBest(const ImportRequest& request) const
{
    return ImportBest(request,{});
}

ImportResult<CIRDocument> ImporterRegistry::ImportBest(const ImportRequest& request,std::stop_token token) const
{
    if(token.stop_requested()) {
        ImportResult<CIRDocument> result;
        result.AddDiagnostic({DiagnosticSeverity::Warning,ImportStage::Preflight,ImportError::ImportFailed,
            request.source,"Import cancelled before importer selection.",0,0});
        return result;
    }
    const auto matches=Probe(request);
    if(matches.empty()) {
        ImportResult<CIRDocument> result;
        result.AddDiagnostic({DiagnosticSeverity::Error,ImportStage::Probe,ImportError::UnsupportedFormat,
            request.source,"No registered importer accepts this asset format.",0,0});
        return result;
    }
    std::shared_ptr<IAssetImporter> selected;
    {
        std::shared_lock lock(m_mutex);
        const auto found=std::find_if(m_importers.begin(),m_importers.end(),
            [&](const auto& item){return item->Id()==matches.front().importerId;});
        if(found!=m_importers.end()) selected=*found;
    }
    if(!selected) {
        ImportResult<CIRDocument> result;
        result.AddDiagnostic({DiagnosticSeverity::Error,ImportStage::Probe,ImportError::ImportFailed,
            request.source,"Selected importer was unregistered before dispatch.",0,0});
        return result;
    }
    return selected->Import(request,token);
}

std::size_t ImporterRegistry::Size() const noexcept
{
    std::shared_lock lock(m_mutex); return m_importers.size();
}

std::shared_ptr<IAssetImporter> CreateAssimpCIRImporter()
{
    return std::make_shared<AssimpCIRImporter>();
}
}
