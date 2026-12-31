#include "GPlatform/Editor/AudioEditorWindow.hpp"
#include "GPlatform/Editor/Theme.hpp"
#include "GPlatform/Editor/ThemeChangeDispatcher.hpp"
#include "GPlatform/Audio/AudioPreviewController.hpp"
#include "GPlatform/Audio/AudioWorkstationWorkspace.hpp"
#include "GPlatform/Audio/AudioWaveform.hpp"
#include "GPlatform/Audio/AudioWaveformEditor.hpp"
#include "GPlatform/Audio/AudioAutomation.hpp"
#include "GPlatform/Audio/AudioUndoRedo.hpp"

#include <commctrl.h>
#include <windowsx.h>
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <fstream>
#include <iomanip>
#include <limits>
#include <string>
#include <unordered_map>
#include <vector>

namespace GPlatform::Editor
{
namespace
{
    constexpr wchar_t WindowClassName[] = L"GPlatform.AudioEditor.Window";
    constexpr int AssetListId = 8101;
    constexpr int PlayId = 8102;
    constexpr int StopId = 8103;
    constexpr int LoopId = 8104;
    constexpr int VolumeId = 8105;
    constexpr int StatusId = 8106;
    constexpr int PauseId = 8107;
    constexpr int SeekId = 8108;
    constexpr int PreviewTimerId = 8117;
    constexpr int BusComboId = 8118;
    constexpr int BusVolumeId = 8119;
    constexpr int BusNameId = 8120;
    constexpr int AddBusId = 8121;
    constexpr int EffectListId = 8122;
    constexpr int EffectTypeId = 8123;
    constexpr int AddEffectId = 8124;
    constexpr int ToggleEffectId = 8125;
    constexpr int RemoveEffectId = 8126;
    constexpr int EffectParameterId = 8127;
    constexpr int BusMuteId = 8128, BusSoloId = 8129, BusParentId = 8130, ApplyParentId = 8131;
    constexpr int EffectUpId = 8132, EffectDownId = 8133, ProfilerId = 8134, CreatorSourcesId = 8135;
    constexpr std::size_t MaxWaveformFileBytes = 64u * 1024u * 1024u;
    constexpr int WaveUndoId=8140,WaveRedoId=8141,WaveTrimId=8142,WaveCutId=8143,WaveCopyId=8144,WavePasteId=8145,WaveFadeInId=8146,WaveFadeOutId=8147,WaveNormalizeId=8148,WaveReverseId=8149,WaveDeleteId=8150,WaveSaveId=8151;
    constexpr int AutomationAddKeyId=8160,AutomationClearId=8161;
    constexpr int WaveSplitId=8152;

    // Use the explicit Unicode list-view message because this target does not
    // define UNICODE globally and the generic ListView_SetItemText macro is ANSI.
    void SetListViewItemTextW(HWND list, int row, int subItem, const wchar_t* text)
    {
        LVITEMW item{};
        item.iSubItem = subItem;
        item.pszText = const_cast<wchar_t*>(text);
        SendMessageW(list, LVM_SETITEMTEXTW, static_cast<WPARAM>(row),
            reinterpret_cast<LPARAM>(&item));
    }

    // These helpers are defined below their first call sites.
    void StopPreviewInternal() noexcept;
    void SetStatus(const std::wstring& value);
    std::string SelectedBusName();

    struct AudioAssetRow
    {
        std::string guid;
        std::filesystem::path relativePath;
        std::uintmax_t sizeBytes = 0;
    };

    HWND g_window = nullptr;
    HWND g_list = nullptr;
    HWND g_creatorSources = nullptr;
    bool g_refreshingCreatorSources = false;
    const Scene::World* g_creatorWorld = nullptr;
    Scene::EntityId g_creatorEntity = 0;
    std::string g_creatorSourceId;
    std::function<void(Scene::EntityId, const std::string&)> g_creatorSelectionChanged;
    HWND g_status = nullptr;
    HWND g_volume = nullptr;
    HWND g_loop = nullptr;
    HWND g_seek = nullptr;
    AudioPreviewController g_preview;
    bool g_seekDragging = false;
    HWND g_busCombo = nullptr, g_busVolume = nullptr, g_busName = nullptr;
    HWND g_effectList = nullptr, g_effectType = nullptr, g_effectParameter = nullptr;
    HWND g_busParent = nullptr, g_profiler = nullptr;
    Runtime::GameRuntime* g_runtime = nullptr;
    Project::AssetRegistry* g_assets = nullptr;
    std::filesystem::path g_projectRoot;
    std::vector<AudioAssetRow> g_rows;
    Audio::AudioWaveformData g_waveform;
    Audio::AudioWaveformEditor g_waveformEditor;
    Audio::AudioUndoRedoManager g_audioHistory{256, 64u * 1024u * 1024u};
    bool g_busVolumeDragging=false;
    float g_busVolumeBefore=1.0f;
    std::string g_busVolumeDragTarget;
    Audio::AudioFrameSelection g_waveformSelection{};
    bool g_waveformDragging=false;
    std::size_t g_waveformAnchorFrame=0;
    std::uint64_t g_previewExportSerial=0;
    std::filesystem::path g_previewScratchFile;
    std::unordered_map<std::string,Audio::AudioAutomationLane> g_volumeAutomation;
    std::filesystem::path g_loadedMixerStateProject;
    std::size_t g_selected = std::numeric_limits<std::size_t>::max();
    Audio::AudioWorkstationWorkspace g_workstationWorkspace;
    std::string g_workstationProjectId;
    bool g_workstationWorkspaceLoaded = false;

    std::string WorkstationObjectId(const char* prefix, const std::string& assetId)
    {
        // Asset GUIDs can contain punctuation outside the Workstation model's
        // portable ID alphabet. Derive stable, bounded IDs without persisting paths.
        std::uint64_t hash = 1469598103934665603ull;
        for (const unsigned char byte : assetId)
        {
            hash ^= byte;
            hash *= 1099511628211ull;
        }
        return std::string(prefix) + "-" + std::to_string(hash);
    }

    bool LoadWorkstationWorkspace()
    {
        if (!g_assets || g_projectRoot.empty()) return false;
        const auto snapshot = g_assets->CaptureSnapshot();
        if (!snapshot || !snapshot->registryNamespace.IsValid()) return false;

        const std::string projectId = snapshot->registryNamespace.projectId.value;
        constexpr char SessionId[] = "audio-editor";
        Audio::AudioWorkstationWorkspace candidate;
        const auto sessionPath = Audio::AudioWorkstationSessionStore::SessionPath(g_projectRoot, SessionId);
        const auto workspacePath = Audio::AudioWorkstationWorkspaceStore::WorkspacePath(g_projectRoot, SessionId);
        std::error_code ec;
        const bool hasSession = std::filesystem::exists(sessionPath, ec) && !ec;
        ec.clear();
        const bool hasWorkspace = std::filesystem::exists(workspacePath, ec) && !ec;

        if (hasSession || hasWorkspace)
        {
            std::string error;
            if (!Audio::AudioWorkstationWorkspaceStore::Load(
                    g_projectRoot, projectId, SessionId, candidate, &error))
            {
                SetStatus(L"Workstation session could not be loaded: " +
                    std::wstring(error.begin(), error.end()));
                return false;
            }
        }
        else
        {
            candidate.session.projectId = projectId;
            candidate.session.sessionId = SessionId;
            candidate.session.sampleRate = 48000;
        }

        g_workstationWorkspace = std::move(candidate);
        g_workstationProjectId = projectId;
        g_workstationWorkspaceLoaded = true;
        return true;
    }

    bool SaveWorkstationWorkspace()
    {
        if (!g_workstationWorkspaceLoaded || g_projectRoot.empty()) return false;
        std::string error;
        if (!Audio::AudioWorkstationWorkspaceStore::Save(
                g_projectRoot, g_workstationWorkspace, &error))
        {
            SetStatus(L"Workstation save failed: " + std::wstring(error.begin(), error.end()));
            return false;
        }
        return true;
    }

    bool BindSelectedAssetToWorkstation(const AudioAssetRow& row,
        std::uint32_t sampleRate, double durationSeconds)
    {
        if (!g_workstationWorkspaceLoaded || row.guid.empty() ||
            !std::isfinite(durationSeconds) || durationSeconds <= 0.0 ||
            sampleRate < 8000 || sampleRate > 384000) return false;

        auto& workspace = g_workstationWorkspace;
        const std::string trackId = WorkstationObjectId("asset-track", row.guid);
        const std::string clipId = WorkstationObjectId("asset-clip", row.guid);
        const auto track = std::find_if(workspace.session.tracks.begin(),
            workspace.session.tracks.end(), [&](const auto& item) { return item.id == trackId; });
        if (track == workspace.session.tracks.end())
        {
            Audio::AudioWorkstationTrack newTrack;
            newTrack.id = trackId;
            newTrack.name = row.relativePath.filename().string();
            if (!workspace.session.AddTrack(std::move(newTrack))) return false;
        }

        auto layer = std::find_if(workspace.layers.begin(), workspace.layers.end(),
            [](const auto& item) { return item.id == "audio-assets"; });
        if (layer == workspace.layers.end())
        {
            Audio::AudioWorkstationLayer newLayer;
            newLayer.id = "audio-assets";
            newLayer.name = "Audio Assets";
            if (!workspace.AddLayer(std::move(newLayer))) return false;
        }
        const auto assignedLayer = std::find_if(workspace.layers.begin(), workspace.layers.end(),
            [](const auto& item) { return item.id == "audio-assets"; });
        if (assignedLayer != workspace.layers.end() &&
            std::find(assignedLayer->trackIds.begin(), assignedLayer->trackIds.end(), trackId) ==
                assignedLayer->trackIds.end() &&
            !workspace.AssignTrackToLayer(trackId, "audio-assets")) return false;

        const auto clip = std::find_if(workspace.session.clips.begin(),
            workspace.session.clips.end(), [&](const auto& item) { return item.id == clipId; });
        if (clip == workspace.session.clips.end())
        {
            const long double frameCount = static_cast<long double>(durationSeconds) * sampleRate;
            if (frameCount < 1.0L ||
                frameCount > static_cast<long double>(std::numeric_limits<std::uint64_t>::max()))
                return false;
            Audio::AudioWorkstationClip newClip;
            newClip.id = clipId;
            newClip.trackId = trackId;
            newClip.sourceAssetId = row.guid;
            newClip.sourceUri = row.relativePath.generic_string();
            newClip.durationFrames = static_cast<std::uint64_t>(frameCount + 0.5L);
            if (!workspace.session.AddClip(std::move(newClip))) return false;
        }

        workspace.session.sampleRate = sampleRate;
        workspace.editor.selectedTrackId = trackId;
        workspace.editor.selectedClipId = clipId;
        workspace.editor.playheadFrame = 0;
        return SaveWorkstationWorkspace();
    }

    std::uint16_t ReadU16(const std::vector<std::uint8_t>& bytes, std::size_t offset)
    {
        return static_cast<std::uint16_t>(bytes[offset]) |
            static_cast<std::uint16_t>(static_cast<std::uint16_t>(bytes[offset + 1]) << 8);
    }

    std::uint32_t ReadU32(const std::vector<std::uint8_t>& bytes, std::size_t offset)
    {
        return static_cast<std::uint32_t>(bytes[offset]) |
            (static_cast<std::uint32_t>(bytes[offset + 1]) << 8) |
            (static_cast<std::uint32_t>(bytes[offset + 2]) << 16) |
            (static_cast<std::uint32_t>(bytes[offset + 3]) << 24);
    }

    bool LoadPcmWaveform(const std::filesystem::path& path, Audio::AudioWaveformData& waveform,
        std::uint32_t& sampleRate, std::uint16_t& channels, std::uint16_t& bits,
        double& duration, Audio::AudioWaveformEditor* editor = nullptr)
    {
        waveform.Clear();
        sampleRate = 0; channels = 0; bits = 0; duration = 0.0;
        std::error_code error;
        const auto fileSize = std::filesystem::file_size(path, error);
        if (error || fileSize < 44 || fileSize > MaxWaveformFileBytes) return false;

        std::ifstream input(path, std::ios::binary);
        if (!input) return false;
        std::vector<std::uint8_t> bytes(static_cast<std::size_t>(fileSize));
        input.read(reinterpret_cast<char*>(bytes.data()), static_cast<std::streamsize>(bytes.size()));
        if (!input || bytes.size() < 44 ||
            std::string(reinterpret_cast<const char*>(bytes.data()), 4) != "RIFF" ||
            std::string(reinterpret_cast<const char*>(bytes.data() + 8), 4) != "WAVE") return false;

        std::uint16_t format = 0, blockAlign = 0;
        std::size_t dataOffset = 0, dataSize = 0;
        for (std::size_t offset = 12; offset + 8 <= bytes.size();)
        {
            const std::string chunk(reinterpret_cast<const char*>(bytes.data() + offset), 4);
            const std::uint32_t chunkSize = ReadU32(bytes, offset + 4);
            const std::size_t payload = offset + 8;
            if (chunkSize > bytes.size() - payload) return false;
            if (chunk == "fmt " && chunkSize >= 16)
            {
                format = ReadU16(bytes, payload);
                channels = ReadU16(bytes, payload + 2);
                sampleRate = ReadU32(bytes, payload + 4);
                blockAlign = ReadU16(bytes, payload + 12);
                bits = ReadU16(bytes, payload + 14);
            }
            else if (chunk == "data")
            {
                dataOffset = payload;
                dataSize = chunkSize;
            }
            const std::size_t advance = static_cast<std::size_t>(chunkSize) + (chunkSize & 1u);
            if (advance > bytes.size() - payload) break;
            offset = payload + advance;
        }

        if (format != 1 || channels == 0 || channels > 8 || sampleRate == 0 ||
            (bits != 8 && bits != 16 && bits != 24 && bits != 32) ||
            blockAlign == 0 || dataOffset == 0 || dataSize == 0 ||
            dataOffset > bytes.size() || dataSize > bytes.size() - dataOffset) return false;

        const std::size_t bytesPerSample = bits / 8;
        if (blockAlign < channels * bytesPerSample) return false;
        const std::size_t frames = dataSize / blockAlign;
        if (frames == 0 || frames > (std::numeric_limits<std::size_t>::max)() / channels) return false;

        std::vector<float> pcm;
        pcm.reserve(frames * channels);
        for (std::size_t frame = 0; frame < frames; ++frame)
        {
            const std::size_t frameOffset = dataOffset + frame * blockAlign;
            for (std::size_t channel = 0; channel < channels; ++channel)
            {
                const std::size_t sampleOffset = frameOffset + channel * bytesPerSample;
                float sample = 0.0f;
                if (bits == 8)
                    sample = (static_cast<float>(bytes[sampleOffset]) - 128.0f) / 128.0f;
                else if (bits == 16)
                {
                    const auto value = static_cast<std::int16_t>(ReadU16(bytes, sampleOffset));
                    sample = static_cast<float>(value) / 32768.0f;
                }
                else if (bits == 24)
                {
                    std::int32_t value = static_cast<std::int32_t>(bytes[sampleOffset]) |
                        (static_cast<std::int32_t>(bytes[sampleOffset + 1]) << 8) |
                        (static_cast<std::int32_t>(bytes[sampleOffset + 2]) << 16);
                    if ((value & 0x00800000) != 0) value |= static_cast<std::int32_t>(0xff000000);
                    sample = static_cast<float>(value) / 8388608.0f;
                }
                else
                {
                    const auto value = static_cast<std::int32_t>(ReadU32(bytes, sampleOffset));
                    sample = static_cast<float>(static_cast<double>(value) / 2147483648.0);
                }
                pcm.push_back(sample);
            }
        }

        if (editor && !editor->Load(pcm,sampleRate,channels)) return false;
        if (!waveform.Build(pcm, sampleRate, channels, 256)) return false;
        duration = waveform.DurationSeconds();
        return true;
    }

    void SetStatus(const std::wstring& value)
    {
        if (g_status) SetWindowTextW(g_status, value.c_str());
    }

    void RefreshAudioHistoryControls()
    {
        if(!g_window)return;
        EnableWindow(GetDlgItem(g_window,WaveUndoId),g_audioHistory.CanUndo()?TRUE:FALSE);
        EnableWindow(GetDlgItem(g_window,WaveRedoId),g_audioHistory.CanRedo()?TRUE:FALSE);
    }

    void SetAudioHistoryStatus(const std::wstring& operation)
    {
        const auto info=g_audioHistory.GetHistoryInfo();
        const std::wstring undoName(info.undoLabel.begin(),info.undoLabel.end());
        const std::wstring redoName(info.redoLabel.begin(),info.redoLabel.end());
        SetStatus(operation+L" | Undo: "+std::to_wstring(info.undoCount)+
            (undoName.empty()?L"":L" ("+undoName+L")")+
            L" | Redo: "+std::to_wstring(info.redoCount)+
            (redoName.empty()?L"":L" ("+redoName+L")")+
            L" | History: "+std::to_wstring(info.memoryBytes/1024)+L" KB / "+
            std::to_wstring(info.memoryLimitBytes/1024)+L" KB");
        RefreshAudioHistoryControls();
    }

    std::wstring SafeAssetToken(const std::string& value) {
        std::wstring out; for(unsigned char c:value) out.push_back(((c>='a'&&c<='z')||(c>='A'&&c<='Z')||(c>='0'&&c<='9')||c=='-'||c=='_')?static_cast<wchar_t>(c):L'_');
        return out.empty()?L"audio":out;
    }
    std::filesystem::path EditDir(){return g_projectRoot/L".gplatform"/L"audio-edits";}
    std::filesystem::path LatestEdit(const AudioAssetRow& row){
        const auto token=SafeAssetToken(row.guid);
        for(std::uint32_t v=10000;v>0;--v){auto p=EditDir()/(token+L"-edit-"+std::to_wstring(v)+L".wav");std::error_code ec;if(std::filesystem::is_regular_file(p,ec)&&!ec)return p;}
        return {};
    }
    bool RebuildEditedWaveform(){
        if(g_waveformEditor.Empty())return false;
        if(!g_waveform.Build(g_waveformEditor.Samples(),g_waveformEditor.SampleRate(),g_waveformEditor.ChannelCount(),256))return false;
        g_waveformSelection=g_waveformEditor.Selection(); if(g_window)InvalidateRect(g_window,nullptr,TRUE); return true;
    }
    bool SaveEditedAsset(){
        if(g_selected>=g_rows.size()||g_waveformEditor.Empty())return false;
        if(!g_waveformEditor.IsDirty()){SetStatus(L"No unsaved PCM edits to save.");return false;}
        std::error_code ec;std::filesystem::create_directories(EditDir(),ec);if(ec){SetStatus(L"Cannot create project audio-edits directory.");return false;}
        const auto token=SafeAssetToken(g_rows[g_selected].guid);
        for(std::uint32_t v=1;v<=10000;++v){auto p=EditDir()/(token+L"-edit-"+std::to_wstring(v)+L".wav");if(std::filesystem::exists(p,ec)){ec.clear();continue;}
            std::string error;if(!g_waveformEditor.SaveWavNew(p,&error)){SetStatus(L"Save failed: "+std::wstring(error.begin(),error.end()));return false;}
            RebuildEditedWaveform();SetStatus(L"Saved edited PCM as a new project version; original asset is unchanged.");return true;}
        return false;
    }
    bool ResolvePendingWaveEdits(){
        if(!g_waveformEditor.IsDirty())return true;
        const int choice=MessageBoxW(g_window,L"The current waveform has unsaved PCM edits. Save them as a new project version before continuing?",L"Unsaved Audio Edits",MB_YESNOCANCEL|MB_ICONWARNING);
        if(choice==IDCANCEL)return false;
        if(choice==IDYES)return SaveEditedAsset();
        return choice==IDNO;
    }
    bool ExportSelectedClip(){
        if(g_selected>=g_rows.size()||g_waveformEditor.Empty()){SetStatus(L"Select a PCM waveform range first.");return false;}
        std::vector<float> clip;if(!g_waveformEditor.SplitSelection(clip)){SetStatus(L"Select a valid range to export.");return false;}
        const auto directory=EditDir()/L"clips";std::error_code ec;std::filesystem::create_directories(directory,ec);if(ec){SetStatus(L"Could not create the project clips directory.");return false;}
        Audio::AudioWaveformEditor clipEditor;if(!clipEditor.Load(clip,g_waveformEditor.SampleRate(),g_waveformEditor.ChannelCount()))return false;
        const auto token=SafeAssetToken(g_rows[g_selected].guid);
        for(std::uint32_t v=1;v<=10000;++v){const auto path=directory/(token+L"-clip-"+std::to_wstring(v)+L".wav");if(std::filesystem::exists(path,ec)){ec.clear();continue;}
            std::string error;if(!clipEditor.SaveWavNew(path,&error)){SetStatus(L"Clip export failed: "+std::wstring(error.begin(),error.end()));return false;}
            SetStatus(L"Selected PCM range exported as a separate WAV clip inside the project.");return true;}
        return false;
    }
    bool StartEditedPreview(HWND window){
        StopPreviewInternal();
        if(!g_runtime||g_waveformEditor.Empty()||g_selected>=g_rows.size())return false;
        auto dir=g_projectRoot/L".gplatform"/L"audio-preview";std::error_code ec;std::filesystem::create_directories(dir,ec);if(ec)return false;
        auto token=SafeAssetToken(g_rows[g_selected].guid);std::filesystem::path path;
        for(unsigned i=0;i<1000;++i){path=dir/(token+L"-preview-"+std::to_wstring(++g_previewExportSerial)+L".wav");if(!std::filesystem::exists(path,ec))break;ec.clear();}
        std::string error;if(!g_waveformEditor.SaveWavNew(path,&error,false))return false;
        Audio::AudioPlaybackOptions options{};options.bus=SelectedBusName();if(options.bus.empty())options.bus="Master";
        options.looping=g_loop&&SendMessageW(g_loop,BM_GETCHECK,0,0)==BST_CHECKED;
        options.volume=g_volume?static_cast<float>(SendMessageW(g_volume,TBM_GETPOS,0,0))/100.0f:1.0f;
        if(!g_preview.StartFile(*g_runtime,path,options)){std::filesystem::remove(path,ec);return false;}
        g_previewScratchFile=path;
        SetStatus(L"Playing edited PCM samples through Runtime AudioEngine.");SetTimer(window,PreviewTimerId,50,nullptr);return true;
    }

    std::filesystem::path MixerStatePath(){return g_projectRoot/L".gplatform"/L"audio-mixer.cfg";}
    bool SaveMixerState(){
        if(!g_runtime||!g_runtime->Audio().IsInitialized())return false;
        auto dir=g_projectRoot/L".gplatform";std::error_code ec;std::filesystem::create_directories(dir,ec);if(ec)return false;
        auto path=MixerStatePath(),tmp=path;tmp+=L".tmp";auto backup=path;backup+=L".bak";
        std::ofstream out(tmp,std::ios::trunc);if(!out)return false;
        auto& audio=g_runtime->Audio();out<<"GPAUDIO_MIXER 3\n";
        const auto names=audio.GetBusNames();
        for(const auto& name:names){
            const auto parent=audio.GetBusParent(name);const float volume=audio.GetBusVolume(name);
            const bool muted=audio.IsBusMuted(name),solo=audio.IsBusSolo(name);
            const auto count=audio.GetBusDspEffectCount(name);
            out<<"BUS "<<std::quoted(name)<<' '<<std::quoted(parent)<<' '<<std::setprecision(9)<<volume<<' '<<muted<<' '<<solo<<' '<<count<<'\n';
            for(std::size_t i=0;i<count;++i){
                Audio::AudioDspChain::EffectConfig c{};if(!audio.GetBusDspEffectConfig(name,i,c))return false;
                out<<"FX "<<static_cast<unsigned>(c.type)<<' '<<c.enabled;
                out<<' '<<c.frequencyHz<<' '<<c.gainDb<<' '<<c.q<<' '<<c.wet<<' '<<c.dry<<' '<<c.decaySeconds;
                out<<' '<<c.thresholdDb<<' '<<c.ratio<<' '<<c.kneeDb<<' '<<c.makeupGainDb<<' '<<c.attackSeconds<<' '<<c.releaseSeconds;
                out<<' '<<c.ceilingDb<<' '<<c.lookaheadSeconds<<' '<<c.limiterReleaseSeconds<<' '<<c.delaySeconds<<' '<<c.feedback;
                out<<' '<<c.drive<<' '<<c.roomWidth<<' '<<c.gainStartDb<<' '<<c.gainEndDb<<' '<<c.rampSeconds<<' '<<c.pan<<' '<<c.modulationRateHz<<' '<<c.modulationDepth<<' '<<c.bitDepth<<'\n';
            }
        }
        for(const auto& [bus,lane]:g_volumeAutomation){
            out<<"AUTO "<<std::quoted(bus)<<' '<<lane.Size()<<'\n';
            for(const auto& key:lane.Keys())out<<"KEY "<<key.frame<<' '<<key.value<<'\n';
        }
        out.flush();if(!out){out.close();std::filesystem::remove(tmp,ec);return false;}out.close();
        if(std::filesystem::exists(path,ec)){ec.clear();std::filesystem::remove(backup,ec);ec.clear();std::filesystem::rename(path,backup,ec);if(ec)return false;}
        std::filesystem::rename(tmp,path,ec);
        if(ec){std::error_code restore;if(std::filesystem::exists(backup,restore))std::filesystem::rename(backup,path,restore);std::filesystem::remove(tmp,restore);return false;}
        std::filesystem::remove(backup,ec);return true;
    }
    void LoadMixerState(){
        if(!g_runtime||!g_runtime->Audio().IsInitialized()||g_loadedMixerStateProject==g_projectRoot)return;
        g_loadedMixerStateProject=g_projectRoot;
        g_volumeAutomation.clear();std::ifstream in(MixerStatePath());if(!in)return;std::string magic;unsigned version=0;if(!(in>>magic>>version)||magic!="GPAUDIO_MIXER"||(version!=1&&version!=2&&version!=3))return;
        struct BusState{std::string name,parent;float volume=1;bool muted=false,solo=false;std::vector<Audio::AudioDspChain::EffectConfig> effects;};
        std::vector<BusState> states;std::string tag;
        while(in>>tag){
            if(tag=="AUTO"){
                std::string bus;std::size_t count=0;
                if(version<2||!(in>>std::quoted(bus)>>count)||bus.empty()||count>100000)return;
                std::vector<Audio::AudioAutomationKey> keys;keys.reserve(count);
                for(std::size_t i=0;i<count;++i){Audio::AudioAutomationKey key;if(!(in>>tag)||tag!="KEY"||!(in>>key.frame>>key.value))return;keys.push_back(key);}
                Audio::AudioAutomationLane lane;if(!lane.Assign(keys))return;
                g_volumeAutomation.emplace(std::move(bus),std::move(lane));continue;
            }
            if(tag!="BUS")return;BusState b;std::size_t count=0;
            if(!(in>>std::quoted(b.name)>>std::quoted(b.parent)>>b.volume>>b.muted>>b.solo>>count)||b.name.empty()||!std::isfinite(b.volume)||b.volume<0||b.volume>4||count>128)return;
            for(std::size_t i=0;i<count;++i){
                unsigned type=0;Audio::AudioDspChain::EffectConfig c{};
                if(!(in>>tag)||tag!="FX"||!(in>>type>>c.enabled>>c.frequencyHz>>c.gainDb>>c.q>>c.wet>>c.dry>>c.decaySeconds>>c.thresholdDb>>c.ratio>>c.kneeDb>>c.makeupGainDb>>c.attackSeconds>>c.releaseSeconds>>c.ceilingDb>>c.lookaheadSeconds>>c.limiterReleaseSeconds>>c.delaySeconds>>c.feedback>>c.drive>>c.roomWidth>>c.gainStartDb>>c.gainEndDb>>c.rampSeconds))return;
                if(type>14)return;
                if(version>=3&&!(in>>c.pan>>c.modulationRateHz>>c.modulationDepth>>c.bitDepth))return;
                c.type=static_cast<Audio::AudioDspChain::EffectType>(type);b.effects.push_back(c);
            }
            states.push_back(std::move(b));
        }
        auto& audio=g_runtime->Audio();auto names=audio.GetBusNames();
        for(const auto& b:states)if(std::find(names.begin(),names.end(),b.name)==names.end()&&b.name!="Master"){
            if(audio.CreateBus(Audio::AudioBusConfig{b.name,"Master",1.0f})==0)return;names.push_back(b.name);}
        for(const auto& b:states){
            for(std::size_t i=audio.GetBusDspEffectCount(b.name);i>0;--i)(void)audio.RemoveBusDspEffect(b.name,i-1);
            (void)audio.SetBusVolume(b.name,b.volume);(void)audio.SetBusMuted(b.name,b.muted);(void)audio.SetBusSolo(b.name,b.solo);
            if(!b.parent.empty()&&b.parent!=b.name)(void)audio.SetBusParent(b.name,b.parent);
            for(const auto& c:b.effects){std::size_t index=0;if(!audio.AddBusDspEffect(b.name,c,index))break;}
        }
    }
    void RefreshMixer();
    void SyncEffectParameterSlider();

    void ApplyWaveEdit(int id){
        if(id==WaveUndoId||id==WaveRedoId){
            const bool ok=id==WaveUndoId?g_audioHistory.Undo():g_audioHistory.Redo();
            if(!ok){SetStatus(L"No audio edit is available for this history direction.");return;}
            StopPreviewInternal();RebuildEditedWaveform();RefreshMixer();SyncEffectParameterSlider();
            SetAudioHistoryStatus(id==WaveUndoId?L"Audio edit undone.":L"Audio edit redone.");
            return;
        }
        if(id==WaveSaveId){(void)SaveEditedAsset();return;}
        if(id==WaveSplitId){(void)ExportSelectedClip();return;}
        if(g_waveformEditor.Empty())return;
        const std::vector<float> before(g_waveformEditor.Samples().begin(),g_waveformEditor.Samples().end());
        const auto beforeSelection=g_waveformEditor.Selection();
        bool ok=false;
        switch(id){
        case WaveTrimId:ok=g_waveformEditor.TrimToSelection();break;
        case WaveCutId:ok=g_waveformEditor.CutSelection();break;
        case WaveCopyId:ok=g_waveformEditor.CopySelection();break;
        case WavePasteId:ok=g_waveformEditor.PasteAtSelectionStart();break;
        case WaveFadeInId:ok=g_waveformEditor.FadeSelection(true);break;
        case WaveFadeOutId:ok=g_waveformEditor.FadeSelection(false);break;
        case WaveNormalizeId:ok=g_waveformEditor.NormalizeSelection();break;
        case WaveReverseId:ok=g_waveformEditor.ReverseSelection();break;
        case WaveDeleteId:ok=g_waveformEditor.DeleteSelection();break;
        default:return;
        }
        if(!ok){SetStatus(L"Operation rejected: select a valid range.");return;}
        if(id!=WaveCopyId){
            g_waveformEditor.ClearLocalHistory();
            std::vector<float> after(g_waveformEditor.Samples().begin(),g_waveformEditor.Samples().end());
            const auto afterSelection=g_waveformEditor.Selection();
            const auto sampleRate=g_waveformEditor.SampleRate();
            const auto channels=g_waveformEditor.ChannelCount();
            const std::string assetGuid=g_selected<g_rows.size()?g_rows[g_selected].guid:std::string{};
            Audio::AudioUndoRedoManager::Command command;
            switch(id){
            case WaveTrimId:command.type="Waveform Trim";break;
            case WaveCutId:command.type="Waveform Cut";break;
            case WavePasteId:command.type="Waveform Paste";break;
            case WaveFadeInId:command.type="Waveform Fade In";break;
            case WaveFadeOutId:command.type="Waveform Fade Out";break;
            case WaveNormalizeId:command.type="Waveform Normalize";break;
            case WaveReverseId:command.type="Waveform Reverse";break;
            case WaveDeleteId:command.type="Waveform Delete";break;
            default:command.type="Waveform Edit";break;
            }
            command.target=g_selected<g_rows.size()?g_rows[g_selected].guid:"";
            command.memoryBytes=(before.size()+after.size())*sizeof(float);
            command.isValid=[assetGuid,sampleRate,channels]{
                return g_selected<g_rows.size()&&g_rows[g_selected].guid==assetGuid&&
                    g_waveformEditor.SampleRate()==sampleRate&&g_waveformEditor.ChannelCount()==channels;
            };
            command.undo=[before,beforeSelection,sampleRate,channels]{
                return g_waveformEditor.SampleRate()==sampleRate&&g_waveformEditor.ChannelCount()==channels&&
                    g_waveformEditor.RestoreSnapshot(before,beforeSelection,false);
            };
            command.redo=[after,afterSelection,sampleRate,channels]{
                return g_waveformEditor.SampleRate()==sampleRate&&g_waveformEditor.ChannelCount()==channels&&
                    g_waveformEditor.RestoreSnapshot(after,afterSelection,false);
            };
            if(!g_audioHistory.RecordApplied(std::move(command)))
                SetStatus(L"PCM edit applied, but shared undo history could not record it.");
            else if(!g_audioHistory.CanUndo())
                SetStatus(L"PCM edit applied; snapshot exceeded the configured history memory budget.");
        }
        StopPreviewInternal();RebuildEditedWaveform();
        if(id!=WaveCopyId)SetAudioHistoryStatus(g_waveformEditor.IsDirty()?L"PCM edit applied (unsaved).":L"PCM edit applied.");
        else SetStatus(L"PCM selection copied.");
    }
    RECT WaveArea(HWND w){RECT c{};GetClientRect(w,&c);return RECT{12,c.bottom-435,c.right-12,c.bottom-390};}
    void DragWaveSelection(HWND w,int x){
        auto a=WaveArea(w);auto n=g_waveform.FrameCount();if(!n)return;int width=static_cast<int>((std::max)(1L,a.right-a.left));
        const int px=static_cast<int>((std::clamp)(static_cast<LONG>(x),a.left,a.right));auto f=(std::min)(n-1,static_cast<std::size_t>(static_cast<double>(px-a.left)*n/width));
        auto anchor=g_waveformAnchorFrame;g_waveformSelection={(std::min)(anchor,f),(std::max)(anchor,f)+1};
        g_waveformEditor.SetSelection(g_waveformSelection);InvalidateRect(w,&a,FALSE);
        const double rate=static_cast<double>(g_waveform.SampleRate());
        if(rate>0.0)SetStatus(L"Selection: "+std::to_wstring(static_cast<double>(g_waveformSelection.begin)/rate)+L" - "+std::to_wstring(static_cast<double>(g_waveformSelection.end)/rate)+L" sec");
    }

    void StopPreviewInternal() noexcept
    {
        (void)g_preview.Stop();
        if(!g_previewScratchFile.empty()){std::error_code ec;std::filesystem::remove(g_previewScratchFile,ec);g_previewScratchFile.clear();}
    }

    std::string SelectedBusName()
    {
        if (!g_busCombo) return {};
        const int index = static_cast<int>(SendMessageW(g_busCombo, CB_GETCURSEL, 0, 0));
        if (index == CB_ERR) return {};
        wchar_t name[128]{};
        SendMessageW(g_busCombo, CB_GETLBTEXT, index, reinterpret_cast<LPARAM>(name));
        const std::wstring wide(name);
        return std::string(wide.begin(), wide.end());
    }

    const wchar_t* DspEffectName(Audio::AudioDspChain::EffectType type)
    {
        using Type = Audio::AudioDspChain::EffectType;
        switch (type) {
        case Type::ParametricEq: return L"Parametric EQ";
        case Type::Reverb: return L"Reverb";
        case Type::Compressor: return L"Compressor";
        case Type::Limiter: return L"Limiter";
        case Type::LowPass: return L"Low-pass";
        case Type::HighPass: return L"High-pass";
        case Type::LowShelf: return L"Low Shelf";
        case Type::HighShelf: return L"High Shelf";
        case Type::Delay: return L"Delay";
        case Type::Saturation: return L"Saturation";
        case Type::RoomReverb: return L"Room Reverb";
        case Type::GainRamp: return L"Gain Ramp";
        case Type::StereoPan: return L"Stereo Pan";
        case Type::Tremolo: return L"Tremolo";
        case Type::BitCrusher: return L"Bit Crusher";
        }
        return L"Unknown";
    }

    void RefreshMixer()
    {
        if (!g_runtime || !g_busCombo || !g_runtime->Audio().IsInitialized()) return;
        const std::string previous = SelectedBusName();
        SendMessageW(g_busCombo, CB_RESETCONTENT, 0, 0);
        const auto names = g_runtime->Audio().GetBusNames();
        int selected = CB_ERR;
        for (const auto& name : names) {
            const std::wstring wide(name.begin(), name.end());
            const int index = static_cast<int>(SendMessageW(g_busCombo, CB_ADDSTRING, 0, reinterpret_cast<LPARAM>(wide.c_str())));
            if (name == previous || (previous.empty() && name == "Master")) selected = index;
        }
        if (selected == CB_ERR && !names.empty()) selected = 0;
        if (selected != CB_ERR) SendMessageW(g_busCombo, CB_SETCURSEL, selected, 0);
        const std::string bus = SelectedBusName();
        if (!bus.empty() && g_busVolume) {
            const float volume = g_runtime->Audio().GetBusVolume(bus);
            if (volume >= 0.0f) SendMessageW(g_busVolume, TBM_SETPOS, TRUE,
                static_cast<LPARAM>((std::min)(100, static_cast<int>(volume * 100.0f))));
        }
        if (g_busParent) {
            SendMessageW(g_busParent, CB_RESETCONTENT, 0, 0);
            for (const auto& name : names) {
                const std::wstring wide(name.begin(), name.end());
                SendMessageW(g_busParent, CB_ADDSTRING, 0, reinterpret_cast<LPARAM>(wide.c_str()));
            }
            const std::string parent = g_runtime->Audio().GetBusParent(bus);
            const std::wstring parentWide(parent.begin(), parent.end());
            const int parentIndex = static_cast<int>(SendMessageW(g_busParent, CB_FINDSTRINGEXACT, static_cast<WPARAM>(-1), reinterpret_cast<LPARAM>(parentWide.c_str())));
            if (parentIndex != CB_ERR) SendMessageW(g_busParent, CB_SETCURSEL, parentIndex, 0);
        }
        if (GetDlgItem(g_window, BusMuteId)) CheckDlgButton(g_window, BusMuteId, g_runtime->Audio().IsBusMuted(bus) ? BST_CHECKED : BST_UNCHECKED);
        if (GetDlgItem(g_window, BusSoloId)) CheckDlgButton(g_window, BusSoloId, g_runtime->Audio().IsBusSolo(bus) ? BST_CHECKED : BST_UNCHECKED);
        if (g_effectList) {
            SendMessageW(g_effectList, CB_RESETCONTENT, 0, 0);
            const auto count = g_runtime->Audio().GetBusDspEffectCount(bus);
            for (std::size_t i = 0; i < count; ++i) {
                Audio::AudioDspChain::EffectConfig config;
                if (!g_runtime->Audio().GetBusDspEffectConfig(bus, i, config)) continue;
                std::wstring label = std::to_wstring(i + 1) + L". " + DspEffectName(config.type);
                if (!config.enabled) label += L" (Bypassed)";
                SendMessageW(g_effectList, CB_ADDSTRING, 0, reinterpret_cast<LPARAM>(label.c_str()));
            }
            if (count) SendMessageW(g_effectList, CB_SETCURSEL, 0, 0);
        }
    }

    void SyncEffectParameterSlider()
    {
        if (!g_runtime || !g_effectList || !g_effectParameter || !g_runtime->Audio().IsInitialized()) return;
        const int selected = static_cast<int>(SendMessageW(g_effectList, CB_GETCURSEL, 0, 0));
        const std::string bus = SelectedBusName();
        Audio::AudioDspChain::EffectConfig config;
        if (selected < 0 || bus.empty() ||
            !g_runtime->Audio().GetBusDspEffectConfig(bus, static_cast<std::size_t>(selected), config)) return;
        using Type = Audio::AudioDspChain::EffectType;
        float value = 0.5f;
        switch (config.type) {
        case Type::ParametricEq: case Type::LowPass: case Type::HighPass:
        case Type::LowShelf: case Type::HighShelf:
            value = (config.frequencyHz - 40.0f) / 19960.0f; break;
        case Type::Reverb: case Type::RoomReverb: value = config.wet; break;
        case Type::Compressor: value = (config.thresholdDb + 60.0f) / 60.0f; break;
        case Type::Limiter: value = (config.ceilingDb + 12.0f) / 12.0f; break;
        case Type::Delay: value = (config.delaySeconds - 0.01f) / 1.99f; break;
        case Type::Saturation: value = (config.drive - 1.0f) / 19.0f; break;
        case Type::GainRamp: value = (config.gainEndDb + 60.0f) / 60.0f; break;
        case Type::StereoPan: value = (config.pan + 1.0f) * 0.5f; break;
        case Type::Tremolo: value = config.modulationDepth; break;
        case Type::BitCrusher: value = (config.bitDepth - 2.0f) / 14.0f; break;
        }
        SendMessageW(g_effectParameter, TBM_SETPOS, TRUE,
            static_cast<LPARAM>((std::clamp)(value, 0.0f, 1.0f) * 100.0f));
    }

    void ApplySelectedEffectParameter()
    {
        if (!g_runtime || !g_runtime->Audio().IsInitialized() || !g_effectParameter || !g_effectList) return;
        const std::string bus = SelectedBusName();
        const int selected = static_cast<int>(SendMessageW(g_effectList, CB_GETCURSEL, 0, 0));
        if (bus.empty() || selected < 0) return;
        Audio::AudioDspChain::EffectConfig config;
        auto& audio = g_runtime->Audio();
        if (!audio.GetBusDspEffectConfig(bus, static_cast<std::size_t>(selected), config)) return;
        const float normalized = static_cast<float>(SendMessageW(g_effectParameter, TBM_GETPOS, 0, 0)) / 100.0f;
        using Type = Audio::AudioDspChain::EffectType;
        switch (config.type) {
        case Type::ParametricEq: case Type::LowPass: case Type::HighPass:
        case Type::LowShelf: case Type::HighShelf:
            config.frequencyHz = 40.0f + normalized * 19960.0f; break;
        case Type::Reverb: case Type::RoomReverb:
            config.wet = normalized; config.dry = 1.0f; break;
        case Type::Compressor:
            config.thresholdDb = -60.0f + normalized * 60.0f; break;
        case Type::Limiter:
            config.ceilingDb = -12.0f + normalized * 12.0f; break;
        case Type::Delay:
            config.delaySeconds = 0.01f + normalized * 1.99f; break;
        case Type::Saturation:
            config.drive = 1.0f + normalized * 19.0f; break;
        case Type::GainRamp:
            config.gainEndDb = -60.0f + normalized * 60.0f; break;
        case Type::StereoPan: config.pan = normalized * 2.0f - 1.0f; break;
        case Type::Tremolo: config.modulationDepth = normalized; break;
        case Type::BitCrusher: config.bitDepth = 2.0f + normalized * 14.0f; break;
        }
        Audio::AudioDspChain::EffectConfig before{};
        if(!audio.GetBusDspEffectConfig(bus,static_cast<std::size_t>(selected),before)){
            SetStatus(L"Could not capture the previous DSP parameter state.");return;
        }
        if (!audio.SetBusDspEffect(bus, static_cast<std::size_t>(selected), config))
            SetStatus(L"Could not publish the selected DSP parameter change.");
        else {
            const auto after=config; const auto effectIndex=static_cast<std::size_t>(selected);
            Audio::AudioUndoRedoManager::Command command;
            command.type="Change DSP Effect Parameters";command.target=bus+"/DSP/"+std::to_string(effectIndex);
            command.memoryBytes=sizeof(before)+sizeof(after);
            command.undo=[bus,effectIndex,before]{if(!g_runtime||!g_runtime->Audio().IsInitialized())return false;const bool ok=g_runtime->Audio().SetBusDspEffect(bus,effectIndex,before);if(ok)(void)SaveMixerState();return ok;};
            command.redo=[bus,effectIndex,after]{if(!g_runtime||!g_runtime->Audio().IsInitialized())return false;const bool ok=g_runtime->Audio().SetBusDspEffect(bus,effectIndex,after);if(ok)(void)SaveMixerState();return ok;};
            (void)g_audioHistory.RecordApplied(std::move(command));
            (void)SaveMixerState();
            SetStatus(L"Selected DSP parameter applied to the live processing chain."); }
    }

    void UpdatePreviewPosition()
    {
        if (!g_preview.IsValid() || !g_seek || g_seekDragging) return;
        std::uint64_t position = 0, duration = 0;
        if (!g_preview.GetPosition(position) || !g_preview.GetDuration(duration) || duration == 0) return;
        const auto scaled = static_cast<int>((std::min<std::uint64_t>)(1000, position * 1000 / duration));
        SendMessageW(g_seek, TBM_SETPOS, TRUE, scaled);
        if(g_window){const RECT area=WaveArea(g_window);InvalidateRect(g_window,&area,FALSE);}
        if (!g_preview.IsPlaying() && !g_preview.IsPaused()) KillTimer(g_window, PreviewTimerId);
    }

    void RefreshAssets()
    {
        g_audioHistory.Clear();
        g_busVolumeDragging=false;g_busVolumeDragTarget.clear();
        if (!g_list || !g_assets) return;
        ListView_DeleteAllItems(g_list);
        g_rows.clear();
        g_selected = std::numeric_limits<std::size_t>::max();
        g_waveform.Clear(); g_waveformEditor.Clear(); g_waveformSelection={};
        if (g_window) InvalidateRect(g_window, nullptr, TRUE);

        for (const auto& asset : g_assets->GetAssets())
        {
            if (asset.type != Project::AssetType::Audio) continue;
            AudioAssetRow row{asset.id, asset.relativePath, asset.sizeBytes};
            const int index = static_cast<int>(g_rows.size());
            g_rows.push_back(std::move(row));

            const std::wstring name = asset.relativePath.filename().wstring();
            LVITEMW item{};
            item.mask = LVIF_TEXT | LVIF_PARAM;
            item.iItem = index;
            item.pszText = const_cast<wchar_t*>(name.c_str());
            item.lParam = static_cast<LPARAM>(index);
            ListView_InsertItem(g_list, &item);

            const std::wstring extension = asset.relativePath.extension().wstring();
            SetListViewItemTextW(g_list, index, 1, extension.c_str());
            const std::wstring size = std::to_wstring(asset.sizeBytes) + L" bytes";
            SetListViewItemTextW(g_list, index, 2, size.c_str());
        }
        SetStatus(L"Select an audio asset. Waveform preview currently supports integer PCM WAV files.");
    }

    void SelectAsset(std::size_t index)
    {
        if (index >= g_rows.size()) return;
        if(g_selected<g_rows.size()&&g_selected!=index&&!ResolvePendingWaveEdits()){
            if(g_list)ListView_SetItemState(g_list,static_cast<int>(g_selected),LVIS_SELECTED|LVIS_FOCUSED,LVIS_SELECTED|LVIS_FOCUSED);
            return;
        }
        StopPreviewInternal();
        g_selected = index;
        g_waveform.Clear(); g_waveformEditor.Clear(); g_waveformSelection={};

        std::uint32_t sampleRate = 0;
        std::uint16_t channels = 0, bits = 0;
        double duration = 0.0;
        const auto& row = g_rows[index];
        const auto editedPath=LatestEdit(row);
        const auto loadPath=editedPath.empty()?(g_projectRoot/row.relativePath):editedPath;
        const bool hasWaveform = LoadPcmWaveform(loadPath,g_waveform,sampleRate,channels,bits,duration,&g_waveformEditor);

        std::wstring details = row.relativePath.filename().wstring() + L"  |  " +
            std::to_wstring(row.sizeBytes) + L" bytes";
        if (hasWaveform)
        {
            details += L"  |  " + std::to_wstring(sampleRate) + L" Hz  |  " +
                std::to_wstring(channels) + L" ch  |  " + std::to_wstring(bits) +
                L"-bit PCM  |  " + std::to_wstring(duration) + L" sec";
            if(!editedPath.empty())details+=L"  |  Saved edit loaded";
            SetStatus(details);
        }
        else
        {
            details += L"  |  Waveform metadata unavailable (supported here: PCM WAV up to 64 MiB).";
            SetStatus(details);
        }
        if (hasWaveform && !BindSelectedAssetToWorkstation(row, sampleRate, duration))
            SetStatus(details + L"  |  Workstation session update failed.");
        if (g_window) InvalidateRect(g_window, nullptr, TRUE);
    }

    void RefreshCreatorSources()
    {
        if (!g_creatorSources) return;
        g_refreshingCreatorSources = true;
        ListView_DeleteAllItems(g_creatorSources);
        const auto* entity = g_creatorWorld && g_creatorEntity
            ? g_creatorWorld->FindEntity(g_creatorEntity) : nullptr;
        const auto* audio = entity
            ? g_creatorWorld->GetComponent<Scene::AudioSourceComponent>(g_creatorEntity) : nullptr;
        if (!audio) { g_refreshingCreatorSources = false; return; }
        for (std::size_t i = 0; i < audio->sources.size(); ++i)
        {
            const auto& source = audio->sources[i];
            const std::string& visibleName = source.displayName.empty() ? source.sourceId : source.displayName;
            std::wstring name = visibleName.empty()
                ? L"(invalid source id)" : std::wstring(visibleName.begin(), visibleName.end());
            LVITEMW item{};
            item.mask = LVIF_TEXT | LVIF_PARAM;
            item.iItem = static_cast<int>(i);
            item.pszText = name.data();
            item.lParam = static_cast<LPARAM>(i);
            const int row = ListView_InsertItem(g_creatorSources, &item);
            if (row >= 0)
            {
                const std::wstring clip(source.assetGuid.begin(), source.assetGuid.end());
                SetListViewItemTextW(g_creatorSources, row, 1, clip.c_str());
            }
            if (source.sourceId == g_creatorSourceId)
                ListView_SetItemState(g_creatorSources, static_cast<int>(i),
                    LVIS_SELECTED | LVIS_FOCUSED, LVIS_SELECTED | LVIS_FOCUSED);
        }
        g_refreshingCreatorSources = false;
    }

    void LayoutWindow(HWND window)
    {
        RECT client{};
        GetClientRect(window, &client);
        const int width = client.right;
        const int height = client.bottom;
        if (g_list) MoveWindow(g_list, 12, 12, (width - 36) * 2 / 3, height - 450, TRUE);
        if (g_creatorSources) MoveWindow(g_creatorSources, 24 + (width - 36) * 2 / 3, 12, (width - 36) / 3, height - 445, TRUE);
        if (g_busCombo) MoveWindow(g_busCombo, 12, height - 328, 120, 240, TRUE);
        if (g_busVolume) MoveWindow(g_busVolume, 140, height - 324, 120, 28, TRUE);
        if (g_busName) MoveWindow(g_busName, 268, height - 324, 120, 24, TRUE);
        if (GetDlgItem(window, AddBusId)) MoveWindow(GetDlgItem(window, AddBusId), 394, height - 328, 72, 28, TRUE);
        if (g_effectList) MoveWindow(g_effectList, 474, height - 328, 150, 240, TRUE);
        if (g_effectType) MoveWindow(g_effectType, 632, height - 328, 150, 240, TRUE);
        if (GetDlgItem(window, AddEffectId)) MoveWindow(GetDlgItem(window, AddEffectId), 790, height - 328, 58, 28, TRUE);
        if (GetDlgItem(window, ToggleEffectId)) MoveWindow(GetDlgItem(window, ToggleEffectId), 854, height - 328, 64, 28, TRUE);
        if (GetDlgItem(window, RemoveEffectId)) MoveWindow(GetDlgItem(window, RemoveEffectId), 790, height - 292, 70, 28, TRUE);
        if (g_effectParameter) MoveWindow(g_effectParameter, 12, height - 286, width - 24, 24, TRUE);
        if (g_busParent) MoveWindow(g_busParent, 474, height - 292, 150, 220, TRUE);
        if (GetDlgItem(window, ApplyParentId)) MoveWindow(GetDlgItem(window, ApplyParentId), 632, height - 292, 90, 26, TRUE);
        if (GetDlgItem(window, BusMuteId)) MoveWindow(GetDlgItem(window, BusMuteId), 12, height - 250, 72, 26, TRUE);
        if (GetDlgItem(window, BusSoloId)) MoveWindow(GetDlgItem(window, BusSoloId), 90, height - 250, 72, 26, TRUE);
        if(GetDlgItem(window,AutomationAddKeyId))MoveWindow(GetDlgItem(window,AutomationAddKeyId),170,height-250,96,26,TRUE);
        if(GetDlgItem(window,AutomationClearId))MoveWindow(GetDlgItem(window,AutomationClearId),272,height-250,88,26,TRUE);
        if (GetDlgItem(window, EffectUpId)) MoveWindow(GetDlgItem(window, EffectUpId), 790, height - 256, 58, 26, TRUE);
        if (GetDlgItem(window, EffectDownId)) MoveWindow(GetDlgItem(window, EffectDownId), 854, height - 256, 64, 26, TRUE);
        if (g_profiler) MoveWindow(g_profiler, 12, height - 218, width - 24, 24, TRUE);
        if (g_status) MoveWindow(g_status, 12, height - 184, width - 24, 30, TRUE);
        if (g_seek) MoveWindow(g_seek, 12, height - 144, width - 24, 26, TRUE);
        const int editY=height-384;
        const struct{int id;int x;int w;} editLayout[]={{WaveUndoId,12,58},{WaveRedoId,74,58},{WaveTrimId,136,58},{WaveCutId,198,52},{WaveCopyId,254,58},{WavePasteId,316,58},{WaveFadeInId,378,68},{WaveFadeOutId,450,72},{WaveNormalizeId,526,82},{WaveReverseId,612,70},{WaveDeleteId,686,62},{WaveSaveId,752,88},{WaveSplitId,844,64}};
        for(const auto& b:editLayout)if(GetDlgItem(window,b.id))MoveWindow(GetDlgItem(window,b.id),b.x,editY,b.w,26,TRUE);
        if (g_volume) MoveWindow(g_volume, 12, height - 100, 180, 28, TRUE);
        if (g_loop) MoveWindow(g_loop, 202, height - 100, 100, 28, TRUE);
        if (GetDlgItem(window, PlayId)) MoveWindow(GetDlgItem(window, PlayId), 290, height - 100, 66, 32, TRUE);
        if (GetDlgItem(window, PauseId)) MoveWindow(GetDlgItem(window, PauseId), 364, height - 100, 66, 32, TRUE);
        if (GetDlgItem(window, StopId)) MoveWindow(GetDlgItem(window, StopId), 438, height - 100, 66, 32, TRUE);
    }

    LRESULT CALLBACK AudioEditorProcedure(HWND window, UINT message, WPARAM wParam, LPARAM lParam)
    {
        switch (message)
        {
        case WM_ERASEBKGND:
        {
            RECT client{};
            GetClientRect(window, &client);
            FillRect(reinterpret_cast<HDC>(wParam), &client, ThemeManager::Instance().WindowBrush());
            return TRUE;
        }
        case WM_CTLCOLORMSGBOX:
        case WM_CTLCOLOREDIT:
        case WM_CTLCOLORLISTBOX:
        case WM_CTLCOLORBTN:
        case WM_CTLCOLORDLG:
        case WM_CTLCOLORSCROLLBAR:
        case WM_CTLCOLORSTATIC:
            return reinterpret_cast<LRESULT>(ThemeManager::Instance().HandleColorMessage(message, wParam, lParam));
        case WM_DRAWITEM:
            if (ThemeManager::Instance().DrawButton(reinterpret_cast<const DRAWITEMSTRUCT*>(lParam))) return TRUE;
            break;
        case WM_CREATE:
        {
            const auto instance = reinterpret_cast<HINSTANCE>(GetWindowLongPtrW(window, GWLP_HINSTANCE));
            INITCOMMONCONTROLSEX controls{sizeof(controls), ICC_LISTVIEW_CLASSES | ICC_BAR_CLASSES};
            InitCommonControlsEx(&controls);
            g_list = CreateWindowExW(WS_EX_CLIENTEDGE, WC_LISTVIEWW, L"",
                WS_CHILD | WS_VISIBLE | LVS_REPORT | LVS_SINGLESEL | LVS_SHOWSELALWAYS,
                12, 12, 700, 420, window, reinterpret_cast<HMENU>(static_cast<INT_PTR>(AssetListId)), instance, nullptr);
            if (g_list)
            {
                ListView_SetExtendedListViewStyle(g_list, LVS_EX_FULLROWSELECT | LVS_EX_DOUBLEBUFFER);
                const wchar_t* names[]{L"Audio Asset", L"Format", L"Size"};
                const int widths[]{360, 100, 150};
                for (int i = 0; i < 3; ++i)
                {
                    LVCOLUMNW column{};
                    column.mask = LVCF_TEXT | LVCF_WIDTH;
                    column.pszText = const_cast<wchar_t*>(names[i]);
                    column.cx = widths[i];
                    ListView_InsertColumn(g_list, i, &column);
                }
            }
            g_status = CreateWindowExW(0, L"STATIC", L"", WS_CHILD | WS_VISIBLE | SS_LEFT,
                12, 450, 700, 34, window, reinterpret_cast<HMENU>(static_cast<INT_PTR>(StatusId)), instance, nullptr);
            g_volume = CreateWindowExW(0, TRACKBAR_CLASSW, L"", WS_CHILD | WS_VISIBLE | TBS_AUTOTICKS,
                12, 490, 220, 28, window, reinterpret_cast<HMENU>(static_cast<INT_PTR>(VolumeId)), instance, nullptr);
            if (g_volume)
            {
                SendMessageW(g_volume, TBM_SETRANGE, TRUE, MAKELPARAM(0, 100));
                SendMessageW(g_volume, TBM_SETPOS, TRUE, 100);
            }
            g_loop = CreateWindowExW(0, L"BUTTON", L"Loop Preview",
                WS_CHILD | WS_VISIBLE | BS_AUTOCHECKBOX, 250, 490, 110, 28,
                window, reinterpret_cast<HMENU>(static_cast<INT_PTR>(LoopId)), instance, nullptr);
            g_seek = CreateWindowExW(0, TRACKBAR_CLASSW, L"", WS_CHILD | WS_VISIBLE | TBS_NOTICKS,
                12, 540, 880, 26, window, reinterpret_cast<HMENU>(static_cast<INT_PTR>(SeekId)), instance, nullptr);
            if (g_seek) SendMessageW(g_seek, TBM_SETRANGE, TRUE, MAKELPARAM(0, 1000));
            CreateWindowExW(0, L"BUTTON", L"Play", WS_CHILD | WS_VISIBLE | BS_PUSHBUTTON,
                312, 620, 72, 32, window, reinterpret_cast<HMENU>(static_cast<INT_PTR>(PlayId)), instance, nullptr);
            CreateWindowExW(0, L"BUTTON", L"Pause", WS_CHILD | WS_VISIBLE | BS_PUSHBUTTON,
                392, 620, 72, 32, window, reinterpret_cast<HMENU>(static_cast<INT_PTR>(PauseId)), instance, nullptr);
            CreateWindowExW(0, L"BUTTON", L"Stop", WS_CHILD | WS_VISIBLE | BS_PUSHBUTTON,
                472, 620, 72, 32, window, reinterpret_cast<HMENU>(static_cast<INT_PTR>(StopId)), instance, nullptr);
            g_busCombo = CreateWindowExW(0, WC_COMBOBOXW, L"", WS_CHILD | WS_VISIBLE | CBS_DROPDOWNLIST,
                12, 580, 120, 220, window, reinterpret_cast<HMENU>(static_cast<INT_PTR>(BusComboId)), instance, nullptr);
            g_busVolume = CreateWindowExW(0, TRACKBAR_CLASSW, L"", WS_CHILD | WS_VISIBLE | TBS_AUTOTICKS,
                140, 580, 120, 28, window, reinterpret_cast<HMENU>(static_cast<INT_PTR>(BusVolumeId)), instance, nullptr);
            if (g_busVolume) SendMessageW(g_busVolume, TBM_SETRANGE, TRUE, MAKELPARAM(0, 100));
            g_busName = CreateWindowExW(WS_EX_CLIENTEDGE, L"EDIT", L"", WS_CHILD | WS_VISIBLE | ES_AUTOHSCROLL,
                268, 580, 120, 24, window, reinterpret_cast<HMENU>(static_cast<INT_PTR>(BusNameId)), instance, nullptr);
            CreateWindowExW(0, L"BUTTON", L"Add Bus", WS_CHILD | WS_VISIBLE | BS_PUSHBUTTON,
                394, 580, 72, 28, window, reinterpret_cast<HMENU>(static_cast<INT_PTR>(AddBusId)), instance, nullptr);
            g_effectList = CreateWindowExW(0, WC_COMBOBOXW, L"", WS_CHILD | WS_VISIBLE | CBS_DROPDOWNLIST,
                474, 580, 150, 220, window, reinterpret_cast<HMENU>(static_cast<INT_PTR>(EffectListId)), instance, nullptr);
            g_effectType = CreateWindowExW(0, WC_COMBOBOXW, L"", WS_CHILD | WS_VISIBLE | CBS_DROPDOWNLIST,
                632, 580, 150, 220, window, reinterpret_cast<HMENU>(static_cast<INT_PTR>(EffectTypeId)), instance, nullptr);
            if (g_effectType) {
                const wchar_t* types[]{L"Parametric EQ",L"Reverb",L"Compressor",L"Limiter",L"Low-pass",L"High-pass",L"Low Shelf",L"High Shelf",L"Delay",L"Saturation",L"Room Reverb",L"Gain Ramp",L"Stereo Pan",L"Tremolo",L"Bit Crusher"};
                for (const auto* type : types) SendMessageW(g_effectType, CB_ADDSTRING, 0, reinterpret_cast<LPARAM>(type));
                SendMessageW(g_effectType, CB_SETCURSEL, 1, 0);
            }
            CreateWindowExW(0, L"BUTTON", L"Add FX", WS_CHILD | WS_VISIBLE | BS_PUSHBUTTON,
                790, 580, 58, 28, window, reinterpret_cast<HMENU>(static_cast<INT_PTR>(AddEffectId)), instance, nullptr);
            CreateWindowExW(0, L"BUTTON", L"Bypass", WS_CHILD | WS_VISIBLE | BS_PUSHBUTTON,
                854, 580, 64, 28, window, reinterpret_cast<HMENU>(static_cast<INT_PTR>(ToggleEffectId)), instance, nullptr);
            CreateWindowExW(0, L"BUTTON", L"Remove FX", WS_CHILD | WS_VISIBLE | BS_PUSHBUTTON,
                790, 616, 70, 28, window, reinterpret_cast<HMENU>(static_cast<INT_PTR>(RemoveEffectId)), instance, nullptr);
            g_effectParameter = CreateWindowExW(0, TRACKBAR_CLASSW, L"", WS_CHILD | WS_VISIBLE | TBS_AUTOTICKS,
                12, 620, 880, 24, window, reinterpret_cast<HMENU>(static_cast<INT_PTR>(EffectParameterId)), instance, nullptr);
            if (g_effectParameter) SendMessageW(g_effectParameter, TBM_SETRANGE, TRUE, MAKELPARAM(0, 100));
            g_busParent = CreateWindowExW(0, WC_COMBOBOXW, L"", WS_CHILD | WS_VISIBLE | CBS_DROPDOWNLIST,
                474, 408, 150, 220, window, reinterpret_cast<HMENU>(static_cast<INT_PTR>(BusParentId)), instance, nullptr);
            CreateWindowExW(0, L"BUTTON", L"Set Parent", WS_CHILD | WS_VISIBLE | BS_PUSHBUTTON,
                632, 408, 90, 26, window, reinterpret_cast<HMENU>(static_cast<INT_PTR>(ApplyParentId)), instance, nullptr);
            CreateWindowExW(0, L"BUTTON", L"Mute", WS_CHILD | WS_VISIBLE | BS_AUTOCHECKBOX,
                12, 450, 72, 26, window, reinterpret_cast<HMENU>(static_cast<INT_PTR>(BusMuteId)), instance, nullptr);
            CreateWindowExW(0, L"BUTTON", L"Solo", WS_CHILD | WS_VISIBLE | BS_AUTOCHECKBOX,
                90, 450, 72, 26, window, reinterpret_cast<HMENU>(static_cast<INT_PTR>(BusSoloId)), instance, nullptr);
            CreateWindowExW(0, L"BUTTON", L"FX Up", WS_CHILD | WS_VISIBLE | BS_PUSHBUTTON,
                790, 444, 58, 26, window, reinterpret_cast<HMENU>(static_cast<INT_PTR>(EffectUpId)), instance, nullptr);
            CreateWindowExW(0, L"BUTTON", L"FX Down", WS_CHILD | WS_VISIBLE | BS_PUSHBUTTON,
                854, 444, 64, 26, window, reinterpret_cast<HMENU>(static_cast<INT_PTR>(EffectDownId)), instance, nullptr);
            g_profiler = CreateWindowExW(0, L"STATIC", L"Mixer Profiler: waiting for audio frames", WS_CHILD | WS_VISIBLE | SS_LEFT,
                12, 480, 880, 24, window, reinterpret_cast<HMENU>(static_cast<INT_PTR>(ProfilerId)), instance, nullptr);
            CreateWindowExW(0,L"BUTTON",L"Add Auto Key",WS_CHILD|WS_VISIBLE|BS_PUSHBUTTON,170,580,96,26,window,reinterpret_cast<HMENU>(static_cast<INT_PTR>(AutomationAddKeyId)),instance,nullptr);
            CreateWindowExW(0,L"BUTTON",L"Clear Auto",WS_CHILD|WS_VISIBLE|BS_PUSHBUTTON,272,580,88,26,window,reinterpret_cast<HMENU>(static_cast<INT_PTR>(AutomationClearId)),instance,nullptr);
            const struct{int id;const wchar_t* text;int x;int width;} buttons[]={
                {WaveUndoId,L"Undo",12,58},{WaveRedoId,L"Redo",74,58},{WaveTrimId,L"Trim",136,58},{WaveCutId,L"Cut",198,52},{WaveCopyId,L"Copy",254,58},{WavePasteId,L"Paste",316,58},{WaveFadeInId,L"Fade In",378,68},{WaveFadeOutId,L"Fade Out",450,72},{WaveNormalizeId,L"Normalize",526,82},{WaveReverseId,L"Reverse",612,70},{WaveDeleteId,L"Delete",686,62},{WaveSaveId,L"Save Edit",752,88},{WaveSplitId,L"Split Clip",844,64}};
            for(const auto& b:buttons)CreateWindowExW(0,L"BUTTON",b.text,WS_CHILD|WS_VISIBLE|BS_PUSHBUTTON,b.x,540,b.width,26,window,reinterpret_cast<HMENU>(static_cast<INT_PTR>(b.id)),instance,nullptr);
            g_creatorSources = CreateWindowExW(WS_EX_CLIENTEDGE, WC_LISTVIEWW, L"",
                WS_CHILD | WS_VISIBLE | LVS_REPORT | LVS_SINGLESEL | LVS_SHOWSELALWAYS,
                720, 12, 180, 300, window,
                reinterpret_cast<HMENU>(static_cast<INT_PTR>(CreatorSourcesId)), instance, nullptr);
            if (g_creatorSources)
            {
                ListView_SetExtendedListViewStyle(g_creatorSources, LVS_EX_FULLROWSELECT | LVS_EX_DOUBLEBUFFER);
                const wchar_t* sourceColumns[]{L"Creator Source", L"Asset GUID"};
                const int sourceWidths[]{150, 120};
                for (int i = 0; i < 2; ++i)
                {
                    LVCOLUMNW column{}; column.mask = LVCF_TEXT | LVCF_WIDTH;
                    column.pszText = const_cast<wchar_t*>(sourceColumns[i]); column.cx = sourceWidths[i];
                    ListView_InsertColumn(g_creatorSources, i, &column);
                }
            }
            LayoutWindow(window);
            RefreshAssets();
            RefreshCreatorSources();
            ThemeManager::Instance().ApplyToWindow(window);
            return 0;
        }
        case WM_SIZE:
            LayoutWindow(window);
            return 0;
        case WM_NOTIFY:
        {
            const auto* header = reinterpret_cast<const NMHDR*>(lParam);
            if (header && header->code == NM_CUSTOMDRAW)
                return ThemeManager::Instance().HandleCustomDraw(header);
            if (header && header->idFrom == CreatorSourcesId && header->code == LVN_ITEMCHANGED)
            {
                const auto* change = reinterpret_cast<const NMLISTVIEW*>(lParam);
                if (!g_refreshingCreatorSources && (change->uNewState & LVIS_SELECTED) != 0 && change->iItem >= 0 &&
                    g_creatorWorld && g_creatorEntity && g_creatorSelectionChanged)
                {
                    const auto* audio = g_creatorWorld->GetComponent<Scene::AudioSourceComponent>(g_creatorEntity);
                    const auto index = static_cast<std::size_t>(change->iItem);
                    if (audio && index < audio->sources.size())
                    {
                        g_creatorSourceId = audio->sources[index].sourceId;
                        g_creatorSelectionChanged(g_creatorEntity, g_creatorSourceId);
                    }
                }
                return 0;
            }
            if (header && header->idFrom == AssetListId && header->code == LVN_ITEMCHANGED)
            {
                const auto* change = reinterpret_cast<const NMLISTVIEW*>(lParam);
                if ((change->uNewState & LVIS_SELECTED) != 0 && change->iItem >= 0)
                    SelectAsset(static_cast<std::size_t>(change->iItem));
            }
            return 0;
        }
        case WM_COMMAND:
            if(LOWORD(wParam)==AutomationAddKeyId||LOWORD(wParam)==AutomationClearId){
                const auto bus=SelectedBusName();if(bus.empty()||!g_runtime||!g_runtime->Audio().IsInitialized())return 0;
                const auto found=g_volumeAutomation.find(bus);
                const Audio::AudioAutomationLane before=found==g_volumeAutomation.end()?Audio::AudioAutomationLane{}:found->second;
                Audio::AudioAutomationLane after=before;
                if(LOWORD(wParam)==AutomationAddKeyId){
                    std::uint64_t frame=0;if(!g_preview.IsValid()||!g_preview.GetPosition(frame)){SetStatus(L"Start the preview before inserting a frame-accurate automation key.");return 0;}
                    const float value=g_runtime->Audio().GetBusVolume(bus);
                    if(value<0.0f||!after.Insert(frame,value)){SetStatus(L"Automation key could not be inserted.");return 0;}
                }else after.Clear();
                if(before.Keys().size()==after.Keys().size()&&std::equal(before.Keys().begin(),before.Keys().end(),after.Keys().begin(),
                    [](const auto& a,const auto& b){return a.frame==b.frame&&a.value==b.value;})){
                    SetStatus(L"No automation change to record.");return 0;
                }
                g_volumeAutomation[bus]=after;
                Audio::AudioUndoRedoManager::Command command;
                command.type=LOWORD(wParam)==AutomationAddKeyId?"Add Automation Key":"Clear Automation Lane";
                command.target=bus+"/Automation/Volume";
                command.memoryBytes=(before.Size()+after.Size())*sizeof(Audio::AudioAutomationKey);
                command.undo=[bus,before]{
                    g_volumeAutomation[bus]=before;
                    if(g_runtime&&g_runtime->Audio().IsInitialized()&&g_preview.IsPlaying()){
                        std::uint64_t frame=0;if(g_preview.GetPosition(frame)&&!before.Empty())
                            (void)g_runtime->Audio().SetBusVolume(bus,before.Evaluate(frame,g_runtime->Audio().GetBusVolume(bus)));
                    }
                    (void)SaveMixerState();return true;
                };
                command.redo=[bus,after]{
                    g_volumeAutomation[bus]=after;
                    if(g_runtime&&g_runtime->Audio().IsInitialized()&&g_preview.IsPlaying()){
                        std::uint64_t frame=0;if(g_preview.GetPosition(frame)&&!after.Empty())
                            (void)g_runtime->Audio().SetBusVolume(bus,after.Evaluate(frame,g_runtime->Audio().GetBusVolume(bus)));
                    }
                    (void)SaveMixerState();return true;
                };
                (void)g_audioHistory.RecordApplied(std::move(command));
                SetStatus(LOWORD(wParam)==AutomationAddKeyId?L"Volume automation key inserted at the current playback frame.":L"Volume automation lane cleared for the selected bus.");
                (void)SaveMixerState();return 0;
            }
            if (LOWORD(wParam)>=WaveUndoId&&LOWORD(wParam)<=WaveSplitId){ApplyWaveEdit(LOWORD(wParam));return 0;}
            if (LOWORD(wParam) == PlayId)
            {
                if (!g_runtime || g_selected >= g_rows.size()) { SetStatus(L"Select an audio asset first."); return 0; }
                if(!g_waveformEditor.Empty()){
                    if(!StartEditedPreview(window))SetStatus(L"Edited PCM preview failed to start.");
                } else if (g_preview.IsPaused()) {
                    if (g_preview.Resume()) SetStatus(L"Preview resumed.");
                    else SetStatus(L"Resume failed.");
                } else {
                    Audio::AudioPlaybackOptions options{};
                    options.bus = SelectedBusName();
                    if (options.bus.empty()) options.bus = "Master";
                    options.looping = g_loop && SendMessageW(g_loop, BM_GETCHECK, 0, 0) == BST_CHECKED;
                    options.volume = g_volume ? static_cast<float>(SendMessageW(g_volume, TBM_GETPOS, 0, 0)) / 100.0f : 1.0f;
                    if (g_preview.Start(*g_runtime, g_rows[g_selected].guid, options)) {
                        SetStatus(L"Preview playing through Runtime AudioEngine.");SetTimer(window,PreviewTimerId,50,nullptr);
                    } else SetStatus(L"Preview could not start. Runtime may be playing or audio backend/asset is unavailable.");
                }
                return 0;
            }
            if (LOWORD(wParam) == PauseId) {
                if (g_preview.Pause()) SetStatus(L"Preview paused.");
                else SetStatus(L"Pause unavailable: preview is not playing.");
                return 0;
            }
            if (LOWORD(wParam) == StopId) {
                StopPreviewInternal();
                if (g_seek) SendMessageW(g_seek, TBM_SETPOS, TRUE, 0);
                SetStatus(L"Preview stopped and returned to the beginning.");
                return 0;
            }
            if (LOWORD(wParam) == BusMuteId || LOWORD(wParam) == BusSoloId) {
                if (!g_runtime || !g_runtime->Audio().IsInitialized()) return 0;
                const std::string bus = SelectedBusName();
                if (bus.empty()) return 0;
                auto& audio=g_runtime->Audio();
                const bool checked = IsDlgButtonChecked(window, LOWORD(wParam)) == BST_CHECKED;
                const bool isMute=LOWORD(wParam)==BusMuteId;
                const bool before=isMute?audio.IsBusMuted(bus):audio.IsBusSolo(bus);
                const bool ok = isMute?audio.SetBusMuted(bus,checked):audio.SetBusSolo(bus,checked);
                if (!ok) SetStatus(L"Bus mute/solo change failed.");
                else if(before!=checked){
                    Audio::AudioUndoRedoManager::Command command;
                    command.type=isMute?"Toggle Bus Mute":"Toggle Bus Solo";command.target=bus;command.memoryBytes=sizeof(bool)*2;
                    command.undo=[bus,before,isMute]{if(!g_runtime||!g_runtime->Audio().IsInitialized())return false;const bool ok=isMute?g_runtime->Audio().SetBusMuted(bus,before):g_runtime->Audio().SetBusSolo(bus,before);if(ok)(void)SaveMixerState();return ok;};
                    command.redo=[bus,checked,isMute]{if(!g_runtime||!g_runtime->Audio().IsInitialized())return false;const bool ok=isMute?g_runtime->Audio().SetBusMuted(bus,checked):g_runtime->Audio().SetBusSolo(bus,checked);if(ok)(void)SaveMixerState();return ok;};
                    (void)g_audioHistory.RecordApplied(std::move(command));(void)SaveMixerState();
                }
                RefreshMixer(); return 0;
            }
            if (LOWORD(wParam) == ApplyParentId) {
                if (!g_runtime || !g_busParent || !g_runtime->Audio().IsInitialized()) return 0;
                const std::string bus = SelectedBusName();
                const int index = static_cast<int>(SendMessageW(g_busParent, CB_GETCURSEL, 0, 0));
                if (bus.empty() || index == CB_ERR) return 0;
                wchar_t parentText[128]{}; SendMessageW(g_busParent, CB_GETLBTEXT, index, reinterpret_cast<LPARAM>(parentText));
                const std::wstring parentWide(parentText); const std::string parent(parentWide.begin(), parentWide.end());
                auto& audio=g_runtime->Audio();const std::string before=audio.GetBusParent(bus);
                if (audio.SetBusParent(bus, parent)) {
                    if(before!=parent){
                        Audio::AudioUndoRedoManager::Command command;
                        command.type="Change Bus Parent Routing";command.target=bus;command.memoryBytes=before.size()+parent.size();
                        command.undo=[bus,before]{if(!g_runtime||!g_runtime->Audio().IsInitialized())return false;const bool ok=g_runtime->Audio().SetBusParent(bus,before);if(ok)(void)SaveMixerState();return ok;};
                        command.redo=[bus,parent]{if(!g_runtime||!g_runtime->Audio().IsInitialized())return false;const bool ok=g_runtime->Audio().SetBusParent(bus,parent);if(ok)(void)SaveMixerState();return ok;};
                        (void)g_audioHistory.RecordApplied(std::move(command));
                    }
                    (void)SaveMixerState(); RefreshMixer(); SetStatus(L"Bus routing updated in the live audio graph.");
                } else SetStatus(L"Bus routing change rejected (invalid parent, cycle, or graph error).");
                return 0;
            }
            if (LOWORD(wParam) == EffectUpId || LOWORD(wParam) == EffectDownId) {
                if (!g_runtime || !g_effectList || !g_runtime->Audio().IsInitialized()) return 0;
                const std::string bus = SelectedBusName();
                const int selected = static_cast<int>(SendMessageW(g_effectList, CB_GETCURSEL, 0, 0));
                if (bus.empty() || selected < 0) return 0;
                const std::size_t from = static_cast<std::size_t>(selected);
                const std::size_t to = LOWORD(wParam) == EffectUpId ? (from == 0 ? from : from - 1) : from + 1;
                if (to != from && g_runtime->Audio().MoveBusDspEffect(bus, from, to)) {
                    Audio::AudioUndoRedoManager::Command command;
                    command.type="Move DSP Effect";command.target=bus+"/DSP";command.memoryBytes=sizeof(from)+sizeof(to);
                    command.undo=[bus,from,to]{if(!g_runtime||!g_runtime->Audio().IsInitialized())return false;const bool ok=g_runtime->Audio().MoveBusDspEffect(bus,to,from);if(ok)(void)SaveMixerState();return ok;};
                    command.redo=[bus,from,to]{if(!g_runtime||!g_runtime->Audio().IsInitialized())return false;const bool ok=g_runtime->Audio().MoveBusDspEffect(bus,from,to);if(ok)(void)SaveMixerState();return ok;};
                    (void)g_audioHistory.RecordApplied(std::move(command));
                    (void)SaveMixerState(); RefreshMixer(); SendMessageW(g_effectList, CB_SETCURSEL, static_cast<WPARAM>(to), 0); SyncEffectParameterSlider(); SetStatus(L"DSP effect order updated in the live chain.");
                } else SetStatus(L"Effect cannot move further or chain update was rejected.");
                return 0;
            }
            if (LOWORD(wParam) == AddBusId) {
                if (!g_runtime || !g_runtime->Audio().IsInitialized()) return 0;
                wchar_t name[128]{}; GetWindowTextW(g_busName, name, 127);
                const std::wstring wide(name); const std::string busName(wide.begin(), wide.end());
                if (busName.empty()) { SetStatus(L"Enter a bus name."); return 0; }
                if (g_runtime->Audio().CreateBus(Audio::AudioBusConfig{busName, "Master", 1.0f}) == 0)
                    SetStatus(L"Bus creation failed: duplicate name or capacity limit.");
                else { (void)SaveMixerState(); RefreshMixer(); SetStatus(L"Bus created in the live AudioEngine."); }
                return 0;
            }
            if (LOWORD(wParam) == AddEffectId || LOWORD(wParam) == ToggleEffectId || LOWORD(wParam) == RemoveEffectId) {
                if (!g_runtime || !g_runtime->Audio().IsInitialized()) return 0;
                const std::string bus = SelectedBusName();
                const int selected = static_cast<int>(SendMessageW(g_effectList, CB_GETCURSEL, 0, 0));
                if (bus.empty()) return 0;
                auto& audio = g_runtime->Audio();
                if (LOWORD(wParam) == AddEffectId) {
                    const int type = static_cast<int>(SendMessageW(g_effectType, CB_GETCURSEL, 0, 0));
                    if (type < 0 || type > 14) return 0;
                    Audio::AudioDspChain::EffectConfig config{};
                    config.type = static_cast<Audio::AudioDspChain::EffectType>(type);
                    std::size_t index = 0;
                    if (audio.AddBusDspEffect(bus, config, index)) {
                        Audio::AudioUndoRedoManager::Command command;
                        command.type="Add DSP Effect";command.target=bus+"/DSP";command.memoryBytes=sizeof(config);
                        command.undo=[bus,index]{if(!g_runtime||!g_runtime->Audio().IsInitialized())return false;const bool ok=g_runtime->Audio().RemoveBusDspEffect(bus,index);if(ok)(void)SaveMixerState();return ok;};
                        command.redo=[bus,index,config]{if(!g_runtime||!g_runtime->Audio().IsInitialized())return false;std::size_t added=0;if(!g_runtime->Audio().AddBusDspEffect(bus,config,added))return false;const bool ok=added==index||g_runtime->Audio().MoveBusDspEffect(bus,added,index);if(ok)(void)SaveMixerState();return ok;};
                        (void)g_audioHistory.RecordApplied(std::move(command));
                        (void)SaveMixerState(); RefreshMixer(); SetStatus(L"Effect added to the live DSP chain.");
                    } else SetStatus(L"Effect could not be added to the bus.");
                } else if (selected >= 0 && LOWORD(wParam) == RemoveEffectId) {
                    const auto index=static_cast<std::size_t>(selected);
                    Audio::AudioDspChain::EffectConfig config{};
                    if(audio.GetBusDspEffectConfig(bus,index,config)&&audio.RemoveBusDspEffect(bus,index)){
                        Audio::AudioUndoRedoManager::Command command;
                        command.type="Remove DSP Effect";command.target=bus+"/DSP";command.memoryBytes=sizeof(config);
                        command.undo=[bus,index,config]{if(!g_runtime||!g_runtime->Audio().IsInitialized())return false;std::size_t added=0;if(!g_runtime->Audio().AddBusDspEffect(bus,config,added))return false;const bool ok=added==index||g_runtime->Audio().MoveBusDspEffect(bus,added,index);if(ok)(void)SaveMixerState();return ok;};
                        command.redo=[bus,index]{if(!g_runtime||!g_runtime->Audio().IsInitialized())return false;const bool ok=g_runtime->Audio().RemoveBusDspEffect(bus,index);if(ok)(void)SaveMixerState();return ok;};
                        (void)g_audioHistory.RecordApplied(std::move(command));
                        (void)SaveMixerState(); RefreshMixer(); SetStatus(L"Effect removed from live DSP chain.");
                    }
                } else if (selected >= 0) {
                    const auto index=static_cast<std::size_t>(selected);
                    Audio::AudioDspChain::EffectConfig before{},after{};
                    if (audio.GetBusDspEffectConfig(bus,index,before)&&
                        audio.SetBusDspEffectEnabled(bus,index,!before.enabled)&&
                        audio.GetBusDspEffectConfig(bus,index,after)) {
                        Audio::AudioUndoRedoManager::Command command;
                        command.type="Toggle DSP Effect";command.target=bus+"/DSP";command.memoryBytes=sizeof(before)+sizeof(after);
                        command.undo=[bus,index,before]{if(!g_runtime||!g_runtime->Audio().IsInitialized())return false;const bool ok=g_runtime->Audio().SetBusDspEffect(bus,index,before);if(ok)(void)SaveMixerState();return ok;};
                        command.redo=[bus,index,after]{if(!g_runtime||!g_runtime->Audio().IsInitialized())return false;const bool ok=g_runtime->Audio().SetBusDspEffect(bus,index,after);if(ok)(void)SaveMixerState();return ok;};
                        (void)g_audioHistory.RecordApplied(std::move(command));
                        (void)SaveMixerState(); RefreshMixer(); SetStatus(before.enabled ? L"Effect bypassed." : L"Effect enabled.");
                    }
                }
                return 0;
            }
            if (LOWORD(wParam) == BusComboId && HIWORD(wParam) == CBN_SELCHANGE) { RefreshMixer(); return 0; }
            if (LOWORD(wParam) == EffectListId && HIWORD(wParam) == CBN_SELCHANGE) { SyncEffectParameterSlider(); return 0; }
            if (LOWORD(wParam) == EffectListId && HIWORD(wParam) == CBN_SELCHANGE) {
                if (g_effectParameter) SendMessageW(g_effectParameter, TBM_SETPOS, TRUE, 50);
                return 0;
            }
            return 0;
        case WM_HSCROLL:
            if (reinterpret_cast<HWND>(lParam) == g_volume && g_preview.IsValid())
                (void)g_preview.SetVolume(static_cast<float>(SendMessageW(g_volume, TBM_GETPOS, 0, 0)) / 100.0f);
            if (reinterpret_cast<HWND>(lParam) == g_effectParameter && LOWORD(wParam) != TB_THUMBTRACK)
                ApplySelectedEffectParameter();
            if (reinterpret_cast<HWND>(lParam) == g_busVolume && g_runtime && g_runtime->Audio().IsInitialized()) {
                const std::string bus = SelectedBusName();
                const float volume = static_cast<float>(SendMessageW(g_busVolume, TBM_GETPOS, 0, 0)) / 100.0f;
                const auto code=LOWORD(wParam);
                if(code==TB_THUMBTRACK&&!g_busVolumeDragging){
                    g_busVolumeDragging=true;g_busVolumeDragTarget=bus;
                    g_busVolumeBefore=g_runtime->Audio().GetBusVolume(bus);
                }
                const bool ok = g_runtime->Audio().SetBusVolume(bus, volume);
                if (!ok) SetStatus(L"Bus volume update failed.");
                else if(code==TB_ENDTRACK||code==TB_THUMBPOSITION){
                    const float after=g_runtime->Audio().GetBusVolume(bus);
                    if(g_busVolumeDragging&&g_busVolumeDragTarget==bus&&std::isfinite(g_busVolumeBefore)&&g_busVolumeBefore>=0.0f&&std::abs(after-g_busVolumeBefore)>1e-6f){
                        const float before=g_busVolumeBefore;
                        Audio::AudioUndoRedoManager::Command command;
                        command.type="Change Bus Volume";command.target=bus;command.memoryBytes=sizeof(float)*2;
                        command.undo=[bus,before]{if(!g_runtime||!g_runtime->Audio().IsInitialized())return false;const bool ok=g_runtime->Audio().SetBusVolume(bus,before);if(ok)(void)SaveMixerState();return ok;};
                        command.redo=[bus,after]{if(!g_runtime||!g_runtime->Audio().IsInitialized())return false;const bool ok=g_runtime->Audio().SetBusVolume(bus,after);if(ok)(void)SaveMixerState();return ok;};
                        (void)g_audioHistory.RecordApplied(std::move(command));
                    }
                    g_busVolumeDragging=false;g_busVolumeDragTarget.clear();(void)SaveMixerState();
                }
            }
            if (reinterpret_cast<HWND>(lParam) == g_seek) {
                if (LOWORD(wParam) == TB_THUMBTRACK) g_seekDragging = true;
                if (LOWORD(wParam) == TB_ENDTRACK || LOWORD(wParam) == TB_THUMBPOSITION) {
                    g_seekDragging = false;
                    std::uint64_t duration = 0;
                    if (g_preview.GetDuration(duration)) {
                        const auto value = static_cast<std::uint64_t>(SendMessageW(g_seek, TBM_GETPOS, 0, 0));
                        if (!g_preview.Seek(duration * value / 1000)) SetStatus(L"Seek failed for this stream.");
                    }
                }
            }
            return 0;
        case WM_TIMER:
            if (wParam == PreviewTimerId) {
                RefreshAudioHistoryControls();
                UpdatePreviewPosition();
                if(g_preview.IsPlaying()&&g_runtime&&g_runtime->Audio().IsInitialized()){
                    std::uint64_t frame=0;
                    if(g_preview.GetPosition(frame)){
                        std::vector<Audio::AudioAutomationTrack> tracks;
                        tracks.reserve(g_volumeAutomation.size());
                        for(const auto& [bus,lane]:g_volumeAutomation){
                            Audio::AudioAutomationTrack track;
                            track.binding={Audio::AudioAutomationTargetKind::Bus,bus,0,Audio::AudioAutomationParameter::Volume};
                            track.lane=lane;
                            tracks.push_back(std::move(track));
                        }
                        auto& audio=g_runtime->Audio();
                        if(audio.SetPlaybackAutomationTracks(std::move(tracks))&&audio.EvaluatePlaybackAutomation(frame)){
                            const auto bus=SelectedBusName();
                            const float value=audio.GetBusVolume(bus);
                            if(g_busVolume)SendMessageW(g_busVolume,TBM_SETPOS,TRUE,static_cast<LPARAM>(std::clamp(value,0.0f,1.0f)*100.0f));
                        }
                    }
                }
                if (g_runtime && g_profiler && g_runtime->Audio().IsInitialized()) {
                    const auto stats = g_runtime->Audio().GetBusDspRuntimeStats(SelectedBusName());
                    const auto peakDb = stats.peakLevel > 0.000001f ? 20.0 * std::log10(stats.peakLevel) : -120.0;
                    const auto rmsDb = stats.rmsLevel > 0.000001f ? 20.0 * std::log10(stats.rmsLevel) : -120.0;
                    const std::wstring text = L"Mixer Profiler  |  Peak: " + std::to_wstring(peakDb) + L" dBFS  |  RMS: " + std::to_wstring(rmsDb) + L" dBFS  |  DSP CPU: " + std::to_wstring(stats.estimatedDspCpuLoad * 100.0) + L"%  |  Callback max: " + std::to_wstring(stats.maxCallbackNanoseconds / 1000) + L" us";
                    SetWindowTextW(g_profiler, text.c_str());
                }
            }
            return 0;
        case WM_PAINT:
        {
            PAINTSTRUCT paint{};
            HDC dc = BeginPaint(window, &paint);
            RECT area=WaveArea(window);
            FillRect(dc, &area, ThemeManager::Instance().WindowBrush());
            if (!g_waveform.Empty())
            {
                if(g_waveformSelection.ValidFor(g_waveform.FrameCount())){int w=static_cast<int>((std::max)(1L,area.right-area.left));int l=area.left+static_cast<int>(g_waveformSelection.begin*static_cast<std::size_t>(w)/g_waveform.FrameCount());int r=area.left+static_cast<int>(g_waveformSelection.end*static_cast<std::size_t>(w)/g_waveform.FrameCount());RECT sel{l,area.top,r,area.bottom};HBRUSH brush=CreateSolidBrush(ThemeManager::Instance().Palette().selectionBackground);FillRect(dc,&sel,brush);DeleteObject(brush);}
                const int width = static_cast<int>((std::max)(1L, area.right - area.left));
                const auto framesPerPixel = static_cast<double>(g_waveform.FrameCount()) / width;
                const auto levelIndex = g_waveform.SelectLevelForPixelWidth(framesPerPixel);
                const auto* level = g_waveform.GetLevel(levelIndex);
                const std::uint32_t channelCount = g_waveform.ChannelCount();
                if (level && channelCount > 0)
                {
                    const int laneHeight = static_cast<int>((std::max)(1L, (area.bottom - area.top) /
                        static_cast<LONG>(channelCount)));
                    HPEN pen = CreatePen(PS_SOLID, 1, ThemeManager::Instance().Palette().accent);
                    HPEN rmsPen = CreatePen(PS_SOLID, 1, ThemeManager::Instance().Palette().audioClip);
                    HGDIOBJ old = SelectObject(dc, pen);
                    for (std::uint32_t channel = 0; channel < channelCount; ++channel)
                    {
                        const int laneTop = area.top + static_cast<int>(channel) * laneHeight;
                        const int laneBottom = channel + 1 == channelCount
                            ? area.bottom : laneTop + laneHeight;
                        const int mid = (laneTop + laneBottom) / 2;
                        MoveToEx(dc, area.left, mid, nullptr);
                        LineTo(dc, area.right, mid);
                        const auto& buckets = level->channels[channel];
                        for (int pixel = 0; pixel < width; ++pixel)
                        {
                            const auto frame = static_cast<std::size_t>(
                                static_cast<double>(pixel) * g_waveform.FrameCount() / width);
                            const auto bucketIndex = (std::min)(buckets.size() - 1,
                                frame / level->framesPerBucket);
                            const auto& bucket = buckets[bucketIndex];
                            const int halfHeight = (laneBottom - laneTop) / 2 - 2;
                            const int amplitude = static_cast<int>(bucket.peak * static_cast<float>(halfHeight));
                            const int rmsAmplitude = static_cast<int>(bucket.rms * static_cast<float>(halfHeight));
                            const int x = area.left + pixel;
                            MoveToEx(dc, x, mid - amplitude, nullptr);
                            LineTo(dc, x, mid + amplitude + 1);
                            SelectObject(dc, rmsPen);
                            MoveToEx(dc, x, mid - rmsAmplitude, nullptr);
                            LineTo(dc, x, mid + rmsAmplitude + 1);
                            SelectObject(dc, pen);
                        }
                    }
                    SelectObject(dc, old);
                    DeleteObject(rmsPen);
                    DeleteObject(pen);
                }
                std::uint64_t position = 0, duration = 0;
                if (g_preview.GetPosition(position) && g_preview.GetDuration(duration) && duration > 0)
                {
                    const int x = area.left + static_cast<int>(
                        (std::min<std::uint64_t>)(duration, position) * width / duration);
                    HPEN playhead = CreatePen(PS_SOLID, 1, ThemeManager::Instance().Palette().warning);
                    HGDIOBJ old = SelectObject(dc, playhead);
                    MoveToEx(dc, x, area.top, nullptr);
                    LineTo(dc, x, area.bottom);
                    SelectObject(dc, old);
                    DeleteObject(playhead);
                }
            }
            EndPaint(window, &paint);
            return 0;
        }
        case WM_LBUTTONDOWN:
            if(!g_waveform.Empty()){int x=GET_X_LPARAM(lParam),y=GET_Y_LPARAM(lParam);auto a=WaveArea(window);if(x>=a.left&&x<=a.right&&y>=a.top&&y<=a.bottom){auto n=g_waveform.FrameCount();int w=static_cast<int>((std::max)(1L,a.right-a.left));auto f=(std::min)(n-1,static_cast<std::size_t>(static_cast<double>(x-a.left)*n/w));g_waveformAnchorFrame=f;g_waveformSelection={f,f+1};g_waveformEditor.SetSelection(g_waveformSelection);g_waveformDragging=true;SetCapture(window);InvalidateRect(window,&a,FALSE);return 0;}}
            break;
        case WM_MOUSEMOVE:if(g_waveformDragging){DragWaveSelection(window,GET_X_LPARAM(lParam));return 0;}break;
        case WM_LBUTTONUP:if(g_waveformDragging){DragWaveSelection(window,GET_X_LPARAM(lParam));g_waveformDragging=false;ReleaseCapture();return 0;}break;
        case WM_CAPTURECHANGED:g_waveformDragging=false;return 0;
        case WM_CLOSE:
            StopPreviewInternal();
            KillTimer(window, PreviewTimerId);
            ShowWindow(window, SW_HIDE);
            return 0;
        case WM_DESTROY:
            GetThemeChangeDispatcher().Unsubscribe(window);
            ThemeManager::Instance().ClearRootIdentity(window);
            StopPreviewInternal();
            g_window = nullptr;
            g_list = nullptr;
            g_creatorSources = nullptr;
            g_creatorWorld = nullptr;
            g_creatorEntity = 0;
            g_creatorSourceId.clear();
            g_creatorSelectionChanged = {};
            g_status = nullptr;
            g_volume = nullptr;
            g_loop = nullptr;
            g_seek = nullptr;
            g_busCombo = nullptr; g_busVolume = nullptr; g_busName = nullptr;
            g_effectList = nullptr; g_effectType = nullptr; g_effectParameter = nullptr;
            g_busParent = nullptr; g_profiler = nullptr;
            return 0;
        default:
            return DefWindowProcW(window, message, wParam, lParam);
        }
    }
}

bool ShowAudioEditorWindow(HWND owner, HINSTANCE instance, Runtime::GameRuntime& runtime,
    Project::AssetRegistry& assets, const std::filesystem::path& projectRoot)
{
    if (projectRoot.empty())
    {
        MessageBoxW(owner, L"Open a GPlatform project before opening Audio Editor.", L"Audio Editor", MB_OK | MB_ICONINFORMATION);
        return false;
    }

    if(g_window&&!ResolvePendingWaveEdits())return false;
    g_runtime = &runtime;
    g_assets = &assets;
    g_projectRoot = projectRoot;
    (void)runtime.InitializeAudio();
    if (!LoadWorkstationWorkspace())
    {
        MessageBoxW(owner,
            L"The Audio Workstation session could not be loaded or its project identity is unavailable. "
            L"The existing session was not replaced.",
            L"Audio Workstation", MB_OK | MB_ICONERROR);
        return false;
    }
    LoadMixerState();

    if (!g_window)
    {
        WNDCLASSEXW cls{};
        cls.cbSize = sizeof(cls);
        cls.lpfnWndProc = AudioEditorProcedure;
        cls.hInstance = instance;
        cls.hCursor = LoadCursorW(nullptr, MAKEINTRESOURCEW(32512));
        cls.hbrBackground = reinterpret_cast<HBRUSH>(COLOR_BTNFACE + 1);
        cls.lpszClassName = WindowClassName;
        if (!RegisterClassExW(&cls) && GetLastError() != ERROR_CLASS_ALREADY_EXISTS) return false;

        g_window = CreateWindowExW(WS_EX_TOOLWINDOW, WindowClassName, L"Audio Editor - GPlatform",
            WS_OVERLAPPEDWINDOW | WS_CLIPCHILDREN, CW_USEDEFAULT, CW_USEDEFAULT, 920, 700,
            owner, nullptr, instance, nullptr);
        if (!g_window) return false;
        ThemeManager::Instance().SetRootIdentity(g_window, "gplatform.audio-editor");
        GetThemeChangeDispatcher().Subscribe(g_window,
            [](HWND root, const ThemeChangeSet&) {
                ThemeManager::Instance().ApplyToWindow(root);
                RECT client{};
                if (GetClientRect(root, &client))
                    SendMessageW(root, WM_SIZE, SIZE_RESTORED,
                        MAKELPARAM(client.right - client.left, client.bottom - client.top));
                InvalidateRect(root, nullptr, FALSE);
            });
        (void)ThemeManager::Instance().RegisterWidgetTreeLogicalIdentities(g_window);
        ThemeManager::Instance().ApplyToWindow(g_window);
    }
    RefreshAssets();
    RefreshMixer();
    ShowWindow(g_window, SW_SHOW);
    SetTimer(g_window, PreviewTimerId, 50, nullptr);
    SetForegroundWindow(g_window);
    return true;
}

void SetAudioEditorSelection(const Scene::World* world, Scene::EntityId entity,
    const std::string& sourceId,
    std::function<void(Scene::EntityId, const std::string&)> onSelectionChanged)
{
    const bool changed = g_creatorWorld != world || g_creatorEntity != entity ||
        g_creatorSourceId != sourceId;
    g_creatorWorld = world;
    g_creatorEntity = entity;
    g_creatorSourceId = sourceId;
    g_creatorSelectionChanged = std::move(onSelectionChanged);
    if (changed) RefreshCreatorSources();
}

void StopAudioEditorPreview() noexcept
{
    StopPreviewInternal();
}

void CloseAudioEditorWindow() noexcept
{
    if(g_window&&!ResolvePendingWaveEdits())return;
    if (g_workstationWorkspaceLoaded && !SaveWorkstationWorkspace()) return;
    StopPreviewInternal();
    g_audioHistory.Clear();
    if (g_window) DestroyWindow(g_window);
    g_runtime = nullptr;
    g_assets = nullptr;
    g_projectRoot.clear();
    g_workstationWorkspace = {};
    g_workstationProjectId.clear();
    g_workstationWorkspaceLoaded = false;
    g_creatorWorld = nullptr;
    g_creatorEntity = 0;
    g_creatorSourceId.clear();
    g_creatorSelectionChanged = {};
    g_rows.clear();
    g_waveform.Clear();
    g_waveformEditor.Clear();
    g_waveformSelection = {};
    g_selected = std::numeric_limits<std::size_t>::max();
}
}
