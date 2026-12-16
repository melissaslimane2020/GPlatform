#include "GPlatform/Timeline/TimelinePlaybackScheduler.hpp"
#include "GPlatform/Timeline/TimelineVideoCompositionRuntime.hpp"

#include <Windows.h>
#include <mfapi.h>
#include <mfidl.h>
#include <mfreadwrite.h>
#include <wrl/client.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <cstring>
#include <limits>
#include <string>
#include <thread>
#include <unordered_map>
#include <vector>

namespace {
using Microsoft::WRL::ComPtr;
using namespace GPlatform;
using namespace GPlatform::Timeline;
constexpr UINT32 kWidth=160, kHeight=90, kRate=30, kAudioRate=48000;
constexpr UINT32 kFrames=30, kAudioFrames=kAudioRate;
constexpr Tick kDuration=TicksPerSecond;

bool Check(HRESULT hr) { return SUCCEEDED(hr); }
bool WriteU16(std::ofstream& f, UINT16 v) {
    const char b[]{static_cast<char>(v),static_cast<char>(v>>8)}; f.write(b,2); return !!f;
}
bool WriteU32(std::ofstream& f, UINT32 v) {
    const char b[]{static_cast<char>(v),static_cast<char>(v>>8),static_cast<char>(v>>16),static_cast<char>(v>>24)};
    f.write(b,4); return !!f;
}
bool MakeWave(const std::filesystem::path& path) {
    constexpr UINT16 channels=2,bits=16; constexpr UINT32 bytes=kAudioFrames*channels*2;
    std::ofstream f(path,std::ios::binary); if(!f)return false;
    f.write("RIFF",4); WriteU32(f,36+bytes); f.write("WAVEfmt ",8); WriteU32(f,16);
    WriteU16(f,1); WriteU16(f,channels); WriteU32(f,kAudioRate); WriteU32(f,kAudioRate*channels*2);
    WriteU16(f,channels*2); WriteU16(f,bits); f.write("data",4); WriteU32(f,bytes);
    for(UINT32 i=0;i<kAudioFrames;++i) {
        const auto s=static_cast<INT16>(std::sin(2.0*3.141592653589793*440.0*i/kAudioRate)*12000.0);
        WriteU16(f,static_cast<UINT16>(s)); WriteU16(f,static_cast<UINT16>(s));
    }
    return !!f;
}
bool MakeSourceVideo(const std::filesystem::path& path) {
    ComPtr<IMFSinkWriter> w;
    if(!Check(MFCreateSinkWriterFromURL(path.c_str(),nullptr,nullptr,&w)))return false;
    ComPtr<IMFMediaType> out,in;
    if(!Check(MFCreateMediaType(&out)) ||
       !Check(out->SetGUID(MF_MT_MAJOR_TYPE,MFMediaType_Video)) ||
       !Check(out->SetGUID(MF_MT_SUBTYPE,MFVideoFormat_H264)) ||
       !Check(out->SetUINT32(MF_MT_AVG_BITRATE,400000)) ||
       !Check(out->SetUINT32(MF_MT_INTERLACE_MODE,MFVideoInterlace_Progressive)) ||
       !Check(MFSetAttributeSize(out.Get(),MF_MT_FRAME_SIZE,kWidth,kHeight)) ||
       !Check(MFSetAttributeRatio(out.Get(),MF_MT_FRAME_RATE,kRate,1)) ||
       !Check(MFSetAttributeRatio(out.Get(),MF_MT_PIXEL_ASPECT_RATIO,1,1)))return false;
    DWORD stream=0; if(!Check(w->AddStream(out.Get(),&stream)) || !Check(MFCreateMediaType(&in)) ||
       !Check(in->SetGUID(MF_MT_MAJOR_TYPE,MFMediaType_Video)) ||
       !Check(in->SetGUID(MF_MT_SUBTYPE,MFVideoFormat_RGB32)) ||
       !Check(in->SetUINT32(MF_MT_INTERLACE_MODE,MFVideoInterlace_Progressive)) ||
       !Check(in->SetUINT32(MF_MT_DEFAULT_STRIDE,kWidth*4)) ||
       !Check(MFSetAttributeSize(in.Get(),MF_MT_FRAME_SIZE,kWidth,kHeight)) ||
       !Check(MFSetAttributeRatio(in.Get(),MF_MT_FRAME_RATE,kRate,1)) ||
       !Check(MFSetAttributeRatio(in.Get(),MF_MT_PIXEL_ASPECT_RATIO,1,1)) ||
       !Check(w->SetInputMediaType(stream,in.Get(),nullptr)) || !Check(w->BeginWriting()))return false;
    const LONGLONG dur=TicksPerSecond/kRate;
    for(UINT32 n=0;n<kFrames;++n) {
        ComPtr<IMFMediaBuffer> b; ComPtr<IMFSample> s; BYTE* p=nullptr; DWORD max=0,cur=0;
        const DWORD size=kWidth*kHeight*4;
        if(!Check(MFCreateMemoryBuffer(size,&b)) || !Check(b->Lock(&p,&max,&cur)))return false;
        for(UINT32 y=0;y<kHeight;++y)for(UINT32 x=0;x<kWidth;++x) {
            const auto o=(static_cast<size_t>(y)*kWidth+x)*4;
            p[o]=static_cast<BYTE>((x+n*7)&255); p[o+1]=static_cast<BYTE>((y+n*3)&255);
            p[o+2]=static_cast<BYTE>((x+y+n*5)&255); p[o+3]=255;
        }
        b->Unlock();
        if(!Check(b->SetCurrentLength(size)) || !Check(MFCreateSample(&s)) ||
           !Check(s->AddBuffer(b.Get())) || !Check(s->SetSampleTime(n*dur)) ||
           !Check(s->SetSampleDuration(dur)) || !Check(w->WriteSample(stream,s.Get())))return false;
    }
    return Check(w->Finalize());
}
bool AddVideoSample(IMFSinkWriter* w,DWORD stream,const Media::DecodedSample& frame,Tick pts,Tick duration) {
    if(frame.kind!=Media::DecoderStreamKind::Video || frame.width!=kWidth || frame.height!=kHeight ||
       frame.strideBytes<static_cast<int>(kWidth*4) || frame.data.size()<static_cast<size_t>(frame.strideBytes)*kHeight)return false;
    ComPtr<IMFMediaBuffer>b; ComPtr<IMFSample>s; BYTE*dst=nullptr; DWORD max=0,cur=0;
    const DWORD size=kWidth*kHeight*4;
    if(!Check(MFCreateMemoryBuffer(size,&b)) || !Check(b->Lock(&dst,&max,&cur)))return false;
    for(UINT32 y=0;y<kHeight;++y)
        std::memcpy(dst+static_cast<size_t>(y)*kWidth*4,
            frame.data.data()+static_cast<size_t>(y)*frame.strideBytes,kWidth*4);
    b->Unlock();
    return Check(b->SetCurrentLength(size)) && Check(MFCreateSample(&s)) &&
        Check(s->AddBuffer(b.Get())) && Check(s->SetSampleTime(pts)) &&
        Check(s->SetSampleDuration(duration)) && Check(w->WriteSample(stream,s.Get()));
}
bool AddAudioSample(IMFSinkWriter* w,DWORD stream,const float* pcm,UINT32 frames,Tick pts) {
    if(!pcm||frames==0)return false;
    const DWORD bytes=frames*2*sizeof(INT16); ComPtr<IMFMediaBuffer>b; ComPtr<IMFSample>s;
    BYTE*dst=nullptr; DWORD max=0,cur=0;
    if(!Check(MFCreateMemoryBuffer(bytes,&b)) || !Check(b->Lock(&dst,&max,&cur)))return false;
    auto* encoded=reinterpret_cast<INT16*>(dst);
    for(UINT32 i=0;i<frames*2;++i) {
        const float value=std::clamp(pcm[i],-1.0f,1.0f);
        encoded[i]=static_cast<INT16>(std::lround(value*32767.0f));
    }
    b->Unlock();
    const Tick duration=static_cast<Tick>((static_cast<UINT64>(frames)*TicksPerSecond)/kAudioRate);
    return Check(b->SetCurrentLength(bytes)) && Check(MFCreateSample(&s)) &&
        Check(s->AddBuffer(b.Get())) && Check(s->SetSampleTime(pts)) &&
        Check(s->SetSampleDuration(duration)) && Check(w->WriteSample(stream,s.Get()));
}
bool ConfigureFinalWriter(const std::filesystem::path& path,ComPtr<IMFSinkWriter>& writer,DWORD& video,DWORD& audio) {
    if(!Check(MFCreateSinkWriterFromURL(path.c_str(),nullptr,nullptr,&writer)))return false;
    ComPtr<IMFMediaType> vo,vi,ao,ai;
    if(!Check(MFCreateMediaType(&vo)) || !Check(vo->SetGUID(MF_MT_MAJOR_TYPE,MFMediaType_Video)) ||
       !Check(vo->SetGUID(MF_MT_SUBTYPE,MFVideoFormat_H264)) ||
       !Check(vo->SetUINT32(MF_MT_AVG_BITRATE,700000)) ||
       !Check(vo->SetUINT32(MF_MT_INTERLACE_MODE,MFVideoInterlace_Progressive)) ||
       !Check(MFSetAttributeSize(vo.Get(),MF_MT_FRAME_SIZE,kWidth,kHeight)) ||
       !Check(MFSetAttributeRatio(vo.Get(),MF_MT_FRAME_RATE,kRate,1)) ||
       !Check(MFSetAttributeRatio(vo.Get(),MF_MT_PIXEL_ASPECT_RATIO,1,1)) ||
       !Check(writer->AddStream(vo.Get(),&video)) || !Check(MFCreateMediaType(&vi)) ||
       !Check(vi->SetGUID(MF_MT_MAJOR_TYPE,MFMediaType_Video)) ||
       !Check(vi->SetGUID(MF_MT_SUBTYPE,MFVideoFormat_RGB32)) ||
       !Check(vi->SetUINT32(MF_MT_INTERLACE_MODE,MFVideoInterlace_Progressive)) ||
       !Check(vi->SetUINT32(MF_MT_DEFAULT_STRIDE,kWidth*4)) ||
       !Check(MFSetAttributeSize(vi.Get(),MF_MT_FRAME_SIZE,kWidth,kHeight)) ||
       !Check(MFSetAttributeRatio(vi.Get(),MF_MT_FRAME_RATE,kRate,1)) ||
       !Check(MFSetAttributeRatio(vi.Get(),MF_MT_PIXEL_ASPECT_RATIO,1,1)) ||
       !Check(writer->SetInputMediaType(video,vi.Get(),nullptr)))return false;
    if(!Check(MFCreateMediaType(&ao)) || !Check(ao->SetGUID(MF_MT_MAJOR_TYPE,MFMediaType_Audio)) ||
       !Check(ao->SetGUID(MF_MT_SUBTYPE,MFAudioFormat_AAC)) ||
       !Check(ao->SetUINT32(MF_MT_AUDIO_NUM_CHANNELS,2)) ||
       !Check(ao->SetUINT32(MF_MT_AUDIO_SAMPLES_PER_SECOND,kAudioRate)) ||
       !Check(ao->SetUINT32(MF_MT_AUDIO_BITS_PER_SAMPLE,16)) ||
       !Check(ao->SetUINT32(MF_MT_AUDIO_AVG_BYTES_PER_SECOND,16000)) ||
       !Check(ao->SetUINT32(MF_MT_AAC_PAYLOAD_TYPE,0x1)) ||
       !Check(ao->SetUINT32(MF_MT_AAC_AUDIO_PROFILE_LEVEL_INDICATION,0x29)) ||
       !Check(writer->AddStream(ao.Get(),&audio)) || !Check(MFCreateMediaType(&ai)) ||
       !Check(ai->SetGUID(MF_MT_MAJOR_TYPE,MFMediaType_Audio)) ||
       !Check(ai->SetGUID(MF_MT_SUBTYPE,MFAudioFormat_PCM)) ||
       !Check(ai->SetUINT32(MF_MT_AUDIO_NUM_CHANNELS,2)) ||
       !Check(ai->SetUINT32(MF_MT_AUDIO_SAMPLES_PER_SECOND,kAudioRate)) ||
       !Check(ai->SetUINT32(MF_MT_AUDIO_BITS_PER_SAMPLE,16)) ||
       !Check(ai->SetUINT32(MF_MT_AUDIO_BLOCK_ALIGNMENT,2*sizeof(INT16))) ||
       !Check(ai->SetUINT32(MF_MT_AUDIO_AVG_BYTES_PER_SECOND,kAudioRate*2*sizeof(INT16))) ||
       !Check(writer->SetInputMediaType(audio,ai.Get(),nullptr)))return false;
    return true;
}
}
int main() {
    const auto root=std::filesystem::temp_directory_path()/(L"GPlatformTimelineExport_"+std::to_wstring(GetCurrentProcessId()));
    std::filesystem::remove_all(root); std::filesystem::create_directories(root);
    const auto sourceVideo=root/L"source.mp4",sourceAudio=root/L"source.wav",output=root/L"timeline_export.mp4";
    const HRESULT co=CoInitializeEx(nullptr,COINIT_MULTITHREADED);
    if(FAILED(co)&&co!=RPC_E_CHANGED_MODE)return 1;
    const bool ownCo=SUCCEEDED(co);
    if(FAILED(MFStartup(MF_VERSION,MFSTARTUP_FULL)))return 77;
    int result=1;
    if(!MakeWave(sourceAudio)||!MakeSourceVideo(sourceVideo)) { result=77; goto cleanup; }
    {
        TimelineEngine timeline;
        if(!timeline.SetFrameRate({kRate,1})||!timeline.SetDuration(kDuration))goto cleanup;
        auto vt=timeline.AddTrack(TrackType::Video,"Video");
        auto at=timeline.AddTrack(TrackType::Audio,"Audio");
        if(!vt||!at||!timeline.AddClip(*vt,"source-video",0,kDuration,0)||!timeline.AddClip(*at,"source-audio",0,kDuration,0))goto cleanup;
        PlaybackController playback(timeline);
        if(!playback.Play())goto cleanup;
        const std::unordered_map<std::string,std::filesystem::path> assets{{"source-video",sourceVideo},{"source-audio",sourceAudio}};
        Audio::TimelineAudioMixer mixer; mixer.SetPlaybackEnabled(true); mixer.AnchorDeviceClock(0,0,kAudioRate);
        TimelinePlaybackScheduler scheduler([&](const std::string&id){auto i=assets.find(id);return i==assets.end()?std::filesystem::path{}:i->second;},kAudioRate,2);
        TimelineVideoCompositionRuntime compositor;
        ComPtr<IMFSinkWriter> writer; DWORD videoStream=0,audioStream=0;
        if(!ConfigureFinalWriter(output,writer,videoStream,audioStream)) { scheduler.Shutdown(); result=77; goto cleanup; }
        if(!Check(writer->BeginWriting())) { scheduler.Shutdown(); goto cleanup; }
        UINT64 mixedAudioFrames=0; bool videoSignal=false,audioSignal=false;
        const Tick frameDuration=TicksPerSecond/kRate;
        std::array<float,1600*2> pcm{};
        for(UINT32 n=0;n<kFrames;++n) {
            const Tick pts=static_cast<Tick>(n)*frameDuration;
            if(!playback.Seek(pts)) { scheduler.Shutdown(); goto cleanup; }
            const auto snapshot=playback.Snapshot();
            if(!scheduler.Update(snapshot)||scheduler.FailedDecoderCount()!=0) { scheduler.Shutdown(); goto cleanup; }
            const auto videoClip=std::find_if(snapshot.activeClips.begin(),snapshot.activeClips.end(),
                [](const ActiveClip& c){return c.track.type==TrackType::Video;});
            if(videoClip==snapshot.activeClips.end()){scheduler.Shutdown();goto cleanup;}
            Media::DecodedSample decoded;
            bool got=false;
            const auto deadline=std::chrono::steady_clock::now()+std::chrono::seconds(5);
            while(std::chrono::steady_clock::now()<deadline&&!got) {
                got=scheduler.TryGetVideoFrame(*videoClip,decoded);
                if(!got)std::this_thread::sleep_for(std::chrono::milliseconds(2));
            }
            if(!got) { scheduler.Shutdown(); goto cleanup; }
            Media::DecodedSample composed;
            const std::vector<TimelineVideoCompositionLayer> layers{{&decoded,0,1.0f}};
            if(!compositor.Compose(pts,layers,composed)||!AddVideoSample(writer.Get(),videoStream,composed,pts,frameDuration)) { scheduler.Shutdown(); goto cleanup; }
            for(const auto b:composed.data)if(b!=std::byte{0}){videoSignal=true;break;}
            std::size_t submittedBlocks=0;
            const auto audioDeadline=std::chrono::steady_clock::now()+std::chrono::seconds(5);
            while(submittedBlocks<1 && std::chrono::steady_clock::now()<audioDeadline) {
                submittedBlocks+=scheduler.PumpAudio(mixer,8);
                if(submittedBlocks<1)std::this_thread::sleep_for(std::chrono::milliseconds(2));
            }
            if(submittedBlocks<1){scheduler.Shutdown();goto cleanup;}
            const Tick audioPts=static_cast<Tick>(mixedAudioFrames)*TicksPerSecond/kAudioRate;
            mixer.Mix(pcm.data(),1600,kAudioRate,audioPts);
            for(float v:pcm)if(std::isfinite(v)&&std::abs(v)>0.0005f){audioSignal=true;break;}
            if(!AddAudioSample(writer.Get(),audioStream,pcm.data(),1600,audioPts)){scheduler.Shutdown();goto cleanup;}
            mixedAudioFrames+=1600;
        }
        scheduler.Shutdown();
        if(!videoSignal||!audioSignal||mixedAudioFrames!=kAudioFrames||!Check(writer->Finalize()))goto cleanup;
        writer.Reset();
        // Independent readback: reopen the output with Source Reader and decode
        // every sample from both streams. A non-empty file or Finalize is not enough.
        ComPtr<IMFSourceReader> reader;
        if(!Check(MFCreateSourceReaderFromURL(output.c_str(),nullptr,&reader)))goto cleanup;
        ComPtr<IMFMediaType> videoType,audioType;
        if(!Check(MFCreateMediaType(&videoType))||!Check(videoType->SetGUID(MF_MT_MAJOR_TYPE,MFMediaType_Video))||
           !Check(videoType->SetGUID(MF_MT_SUBTYPE,MFVideoFormat_RGB32))||
           !Check(reader->SetCurrentMediaType(MF_SOURCE_READER_FIRST_VIDEO_STREAM,nullptr,videoType.Get()))||
           !Check(MFCreateMediaType(&audioType))||!Check(audioType->SetGUID(MF_MT_MAJOR_TYPE,MFMediaType_Audio))||
           !Check(audioType->SetGUID(MF_MT_SUBTYPE,MFAudioFormat_Float))||
           !Check(audioType->SetUINT32(MF_MT_AUDIO_NUM_CHANNELS,2))||
           !Check(audioType->SetUINT32(MF_MT_AUDIO_SAMPLES_PER_SECOND,kAudioRate))||
           !Check(reader->SetCurrentMediaType(MF_SOURCE_READER_FIRST_AUDIO_STREAM,nullptr,audioType.Get())))goto cleanup;
        ComPtr<IMFMediaType> actualVideo,actualAudio;
        UINT32 actualWidth=0,actualHeight=0,rateNumerator=0,rateDenominator=0;
        if(!Check(reader->GetCurrentMediaType(MF_SOURCE_READER_FIRST_VIDEO_STREAM,&actualVideo))||
           !Check(MFGetAttributeSize(actualVideo.Get(),MF_MT_FRAME_SIZE,&actualWidth,&actualHeight))||
           !Check(MFGetAttributeRatio(actualVideo.Get(),MF_MT_FRAME_RATE,&rateNumerator,&rateDenominator))||
           actualWidth!=kWidth||actualHeight!=kHeight||rateNumerator!=kRate||rateDenominator!=1)goto cleanup;
        UINT32 actualChannels=0,actualSampleRate=0;
        if(!Check(reader->GetCurrentMediaType(MF_SOURCE_READER_FIRST_AUDIO_STREAM,&actualAudio))||
           !Check(actualAudio->GetUINT32(MF_MT_AUDIO_NUM_CHANNELS,&actualChannels))||
           !Check(actualAudio->GetUINT32(MF_MT_AUDIO_SAMPLES_PER_SECOND,&actualSampleRate))||
           actualChannels!=2||actualSampleRate!=kAudioRate)goto cleanup;
        UINT64 readFrames=0,readSamples=0,audioValueCount=0; bool readVideo=false,readAudio=false;
        double audioSquares=0.0; float audioPeak=0.0f;
        bool videoEos=false,audioEos=false; Tick videoEnd=0,audioEnd=0;
        Tick firstVideoPts=(std::numeric_limits<Tick>::max)(),firstAudioPts=(std::numeric_limits<Tick>::max)();
        Tick lastVideoPts=-1,lastAudioPts=-1;
        std::vector<std::uint64_t> videoSignatures;
        for(;;) {
            DWORD stream=0,flags=0; LONGLONG pts=0; ComPtr<IMFSample> sample;
            if(!Check(reader->ReadSample(MF_SOURCE_READER_ANY_STREAM,0,&stream,&flags,&pts,&sample)))goto cleanup;
            if(flags&MF_SOURCE_READERF_ERROR)goto cleanup;
            if(flags&MF_SOURCE_READERF_ENDOFSTREAM) {
                if(stream==0)videoEos=true; else if(stream==1)audioEos=true;
                if(videoEos&&audioEos)break;
                continue;
            }
            if(!sample)continue;
            ComPtr<IMFMediaBuffer> buffer;
            if(!Check(sample->ConvertToContiguousBuffer(&buffer)))goto cleanup;
            BYTE* data=nullptr; DWORD max=0,current=0;
            if(!Check(buffer->Lock(&data,&max,&current)))goto cleanup;
            if(stream==0) {
                if(current<kWidth*kHeight*4) {buffer->Unlock();goto cleanup;}
                LONGLONG samplePts=0,sampleDuration=0;
                if(!Check(sample->GetSampleTime(&samplePts))||!Check(sample->GetSampleDuration(&sampleDuration))) {buffer->Unlock();goto cleanup;}
                if(samplePts<=lastVideoPts){buffer->Unlock();goto cleanup;}
                lastVideoPts=static_cast<Tick>(samplePts);
                firstVideoPts=(std::min)(firstVideoPts,lastVideoPts);
                videoEnd=(std::max)(videoEnd,static_cast<Tick>(samplePts+sampleDuration));
                std::uint64_t signature=1469598103934665603ULL;
                for(size_t i=0;i<current;i+=97) {
                    signature^=data[i];
                    signature*=1099511628211ULL;
                }
                videoSignatures.push_back(signature);
                ++readFrames; readVideo=true;
            } else if(stream==1) {
                if(current%(2*sizeof(float))!=0) {buffer->Unlock();goto cleanup;}
                const auto* samples=reinterpret_cast<const float*>(data);
                const size_t count=current/sizeof(float);
                for(size_t i=0;i<count;++i) {
                    if(!std::isfinite(samples[i])){buffer->Unlock();goto cleanup;}
                    audioSquares+=static_cast<double>(samples[i])*samples[i];
                    audioPeak=(std::max)(audioPeak,std::abs(samples[i]));
                    if(std::abs(samples[i])>0.0005f)readAudio=true;
                    ++audioValueCount;
                }
                LONGLONG samplePts=0,sampleDuration=0;
                if(!Check(sample->GetSampleTime(&samplePts))||!Check(sample->GetSampleDuration(&sampleDuration))) {buffer->Unlock();goto cleanup;}
                if(samplePts<lastAudioPts){buffer->Unlock();goto cleanup;}
                lastAudioPts=static_cast<Tick>(samplePts);
                firstAudioPts=(std::min)(firstAudioPts,lastAudioPts);
                audioEnd=(std::max)(audioEnd,static_cast<Tick>(samplePts+sampleDuration));
                readSamples+=count/2;
            }
            buffer->Unlock();
        }
        std::sort(videoSignatures.begin(),videoSignatures.end());
        const auto distinctVideoFrames=static_cast<size_t>(std::distance(videoSignatures.begin(),
            std::unique(videoSignatures.begin(),videoSignatures.end())));
        const auto bytes=std::filesystem::file_size(output);
        const bool valid=bytes>0&&readVideo&&readAudio&&readFrames==kFrames&&distinctVideoFrames>1&&
            readSamples>=kAudioFrames-2048&&readSamples<=kAudioFrames+4096&&audioValueCount>0&&
            audioPeak>0.01f&&audioPeak<=1.01f&&
            std::sqrt(audioSquares/static_cast<double>(audioValueCount))>0.001&&
            std::abs(videoEnd-kDuration)<=TicksPerSecond/10&&
            std::abs(audioEnd-kDuration)<=TicksPerSecond/10&&
            std::abs(firstVideoPts-firstAudioPts)<=TicksPerSecond/10;
        reader.Reset();

        result=valid?0:2;
    }
cleanup:
    (void)MFShutdown(); if(ownCo)CoUninitialize(); std::filesystem::remove_all(root);
    return result;
}