#pragma once
#include <GPlatform/AudioDSP/AudioDspChain.hpp>
#include <GPlatform/AudioDSP/AudioPcmFormat.hpp>
#include <algorithm>
#include <array>
#include <atomic>
#include <bit>
#include <cmath>
#include <cstdint>
#include <fstream>
#include <limits>
#include <memory>
#include <string>
namespace GPlatform::Audio {
class AudioMixingGraph final {
public:
 static constexpr std::size_t MaxBuses=32,MaxSends=96,MaxChannels=8;
 static constexpr std::uint32_t InvalidBus=0xffffffffu;
 enum class Kind:std::uint8_t{Track,Group,AuxReturn,Master};
 enum class Tap:std::uint8_t{PreFader=0,PostFaderPrePan=1,PostFaderPostPan=2,PostFader=PostFaderPostPan};
 enum class AutomationMode:std::uint8_t{Off,Read,Touch,Latch,Write};
 struct Bus{std::uint32_t id=InvalidBus;Kind kind=Kind::Track;float gain=1,pan=0;bool mute=false,solo=false;};
 struct Send{std::uint32_t source=InvalidBus,destination=InvalidBus;float level=1;Tap tap=Tap::PostFader;bool enabled=true;};
 struct Sidechain{std::uint32_t source=InvalidBus;float thresholdDb=-24,ratio=4,attack=.01f,release=.15f;};
 struct Meter{float peak=0,rms=0,truePeak=0;std::uint64_t clipped=0,invalid=0;};
 bool AddBus(Bus b)noexcept{if(ready||n==MaxBuses||b.id==InvalidBus||Find(b.id)!=InvalidBus||!std::isfinite(b.gain)||b.gain<0||b.gain>16||!std::isfinite(b.pan)||b.pan< -1||b.pan>1)return false;nodes[n++].cfg=b;return true;}
 bool AddSend(Send s)noexcept{auto a=Find(s.source),b=Find(s.destination);if(ready||ns==MaxSends||a==InvalidBus||b==InvalidBus||a==b||nodes[a].cfg.kind==Kind::Master||!std::isfinite(s.level)||s.level<0||s.level>4||(s.tap!=Tap::PreFader&&s.tap!=Tap::PostFaderPrePan&&s.tap!=Tap::PostFaderPostPan))return false;for(std::size_t i=0;i<ns;++i)if(sends[i].source==s.source&&sends[i].destination==s.destination)return false;sends[ns++]=s;return true;}
 bool SetSidechain(std::uint32_t target,Sidechain s)noexcept{auto t=Find(target),a=Find(s.source);if(ready||t==InvalidBus||a==InvalidBus||t==a||nodes[a].cfg.kind==Kind::Master||!std::isfinite(s.thresholdDb)||s.thresholdDb< -96||s.thresholdDb>0||!std::isfinite(s.ratio)||s.ratio<1||s.ratio>20||!std::isfinite(s.attack)||s.attack<=0||s.attack>5||!std::isfinite(s.release)||s.release<=0||s.release>10)return false;nodes[t].side=s;nodes[t].hasSide=true;return true;}
 bool Compile()noexcept{ready=false;if(!n)return false;std::size_t masters=0;master=InvalidBus;std::array<std::uint32_t,MaxBuses>d{};std::array<bool,MaxBuses>reach{};for(std::size_t i=0;i<n;++i){if(nodes[i].cfg.kind==Kind::Master){++masters;master=static_cast<std::uint32_t>(i);}nodes[i].env=0;}if(masters!=1)return false;for(std::size_t i=0;i<ns;++i)if(sends[i].enabled)++d[Find(sends[i].destination)];for(std::size_t i=0;i<n;++i)if(nodes[i].hasSide)++d[i];std::array<std::uint32_t,MaxBuses>q{};std::size_t h=0,t=0,k=0;for(std::size_t i=0;i<n;++i)if(!d[i])q[t++]=static_cast<std::uint32_t>(i);while(h<t){auto x=q[h++];order[k++]=x;for(std::size_t i=0;i<ns;++i)if(sends[i].enabled&&Find(sends[i].source)==x){auto y=Find(sends[i].destination);if(--d[y]==0)q[t++]=y;}for(std::size_t i=0;i<n;++i)if(nodes[i].hasSide&&Find(nodes[i].side.source)==x)if(--d[i]==0)q[t++]=static_cast<std::uint32_t>(i);}if(k!=n||order[k-1]!=master)return false;reach[master]=true;for(std::size_t p=0;p<n;++p){bool change=false;for(std::size_t i=0;i<ns;++i)if(sends[i].enabled&&reach[Find(sends[i].destination)]&&!reach[Find(sends[i].source)]){reach[Find(sends[i].source)]=true;change=true;}if(!change)break;}for(std::size_t i=0;i<n;++i)if(i!=master&&!reach[i])return false;ready=true;return true;}
 bool ProcessBlock(float*const* buffers,std::size_t count,std::size_t frames,std::uint32_t ch,std::uint32_t rate,AudioPcmChannelLayout layout=AudioPcmChannelLayout::Stereo)noexcept{
  if(!ready||!buffers||count<n||!AudioPcmFormat{rate,layout}.IsCanonical()||!AudioPcmFormat::ChannelCountMatches(ch,layout)||ch>MaxChannels||frames>std::numeric_limits<std::size_t>::max()/ch)return false;
  for(std::size_t i=0;i<n;++i)if(!buffers[i])return false;
  bool solo=false;
  std::array<bool,MaxBuses>audible{};
  for(std::size_t i=0;i<n;++i)if(nodes[i].cfg.solo){solo=true;audible[i]=true;}
  if(solo)for(std::size_t pass=0;pass<n;++pass){
   bool changed=false;
   for(std::size_t i=0;i<ns;++i)if(sends[i].enabled&&audible[Find(sends[i].source)]&&!audible[Find(sends[i].destination)]){
    audible[Find(sends[i].destination)]=true;changed=true;
   }
   if(!changed)break;
  }
  for(std::size_t oi=0;oi<n;++oi){
   auto bi=order[oi];auto&b=nodes[bi];auto*x=buffers[bi];
   if(b.cfg.mute||(solo&&!audible[bi])){
    std::fill_n(x,frames*ch,0);Publish(b,0,0,0,0,0);continue;
   }
   const float lp=ch>1?1.41421356f*std::cos((b.cfg.pan+1)*.78539816f):1.0f;
   const float rp=ch>1?1.41421356f*std::sin((b.cfg.pan+1)*.78539816f):1.0f;
   const float ac=b.hasSide?std::exp(-1.0f/(b.side.attack*static_cast<float>(rate))):0.0f;
   const float rc=b.hasSide?std::exp(-1.0f/(b.side.release*static_cast<float>(rate))):0.0f;
   const float th=b.hasSide?std::pow(10.0f,b.side.thresholdDb/20.0f):1.0f;
   const auto detectorIndex=b.hasSide?Find(b.side.source):InvalidBus;
   const auto*det=detectorIndex!=InvalidBus?buffers[detectorIndex]:nullptr;
   std::uint64_t bad=0;
   // Sidechain dynamics precede the fader, so pre-fader sends retain dynamics.
   for(std::size_t f=0;f<frames;++f){
    float level=0.0f;
    if(det)for(std::size_t c=0;c<ch;++c){
     const float sample=det[f*ch+c];
     if(std::isfinite(sample))level=std::max(level,std::abs(sample));
    }
    if(det){const float coefficient=level>b.env?ac:rc;b.env=coefficient*b.env+(1.0f-coefficient)*level;}
    float duck=1.0f;
    if(det&&b.env>th){
     const float db=20.0f*std::log10(std::max(b.env,1.0e-12f));
     duck=std::pow(10.0f,((db-b.side.thresholdDb)*(1.0f/b.side.ratio-1.0f))/20.0f);
    }
    for(std::size_t c=0;c<ch;++c){
     auto&sample=x[f*ch+c];
     if(!std::isfinite(sample)){sample=0.0f;++bad;}
     sample*=duck;
     if(!std::isfinite(sample)){sample=0.0f;++bad;}
    }
   }
   // Pre-fader: after sidechain dynamics, before channel gain and pan.
   for(std::size_t i=0;i<ns;++i)
    if(sends[i].enabled&&sends[i].tap==Tap::PreFader&&Find(sends[i].source)==bi)
     Mix(x,buffers[Find(sends[i].destination)],frames*ch,sends[i].level);
   // Preserve floating-point headroom through all intermediate buses.
   for(std::size_t i=0;i<frames*ch;++i){
    x[i]*=b.cfg.gain;
    if(!std::isfinite(x[i])){x[i]=0.0f;++bad;}
   }
   // Post-fader/pre-pan tap.
   for(std::size_t i=0;i<ns;++i)
    if(sends[i].enabled&&sends[i].tap==Tap::PostFaderPrePan&&Find(sends[i].source)==bi)
     Mix(x,buffers[Find(sends[i].destination)],frames*ch,sends[i].level);
   if(ch>1)for(std::size_t f=0;f<frames;++f){x[f*ch]*=lp;x[f*ch+1]*=rp;}
   float peak=0.0f;double squareSum=0.0;std::uint64_t clipped=0;
   // Only Master is the PCM output boundary; intermediate buses never clip.
   for(std::size_t i=0;i<frames*ch;++i){
    auto&sample=x[i];
    if(!std::isfinite(sample)){sample=0.0f;++bad;}
    if(b.cfg.kind==Kind::Master){
     if(std::abs(sample)>1.0f)++clipped;
     sample=std::clamp(sample,-1.0f,1.0f);
    }
    peak=std::max(peak,std::abs(sample));squareSum+=double(sample)*sample;
   }
   const float rms=frames?static_cast<float>(std::sqrt(squareSum/double(frames*ch))):0.0f;
   float truePeak=0.0f;
   for(std::size_t c=0;c<ch;++c)truePeak=std::max(truePeak,AudioDspChain::MeasureTruePeak(x,frames,ch,c));
   Publish(b,peak,rms,truePeak,clipped,bad);
   // Post-fader/post-pan; the legacy PostFader enumerator aliases this point.
   for(std::size_t i=0;i<ns;++i)
    if(sends[i].enabled&&sends[i].tap==Tap::PostFaderPostPan&&Find(sends[i].source)==bi)
     Mix(x,buffers[Find(sends[i].destination)],frames*ch,sends[i].level);
  }
  return true;
 }
 bool GetMeter(std::uint32_t id,Meter&m)const noexcept{auto i=Find(id);if(i==InvalidBus)return false;auto&b=nodes[i];m={b.peak.load(),b.rms.load(),b.truePeak.load(),b.clipped.load(),b.invalid.load()};return true;}
private:
 struct Node{Bus cfg{};Sidechain side{};bool hasSide=false;float env=0;std::atomic<float>peak{0},rms{0},truePeak{0};std::atomic<std::uint64_t>clipped{0},invalid{0};};
 std::uint32_t Find(std::uint32_t id)const noexcept{for(std::size_t i=0;i<n;++i)if(nodes[i].cfg.id==id)return static_cast<std::uint32_t>(i);return InvalidBus;}
 static void Mix(const float*a,float*b,std::size_t size,float g)noexcept{for(std::size_t i=0;i<size;++i){float v=b[i]+a[i]*g;b[i]=std::isfinite(v)?v:0;}}
 static void Publish(Node&b,float p,float r,float tp,std::uint64_t c,std::uint64_t bad)noexcept{b.peak.store(p);b.rms.store(r);b.truePeak.store(tp);b.clipped.fetch_add(c);b.invalid.fetch_add(bad);}
 std::array<Node,MaxBuses>nodes{};std::array<Send,MaxSends>sends{};std::array<std::uint32_t,MaxBuses>order{};std::size_t n=0,ns=0;std::uint32_t master=InvalidBus;bool ready=false;
};
class AudioAutomationModeState final{
public:using Mode=AudioMixingGraph::AutomationMode;void SetMode(Mode m)noexcept{mode=m;touch=false;latched=false;}void BeginTouch()noexcept{touch=true;}void EndTouch()noexcept{touch=false;}bool ShouldWrite(bool play)const noexcept{return play&&(mode==Mode::Write||(mode==Mode::Touch&&touch)||(mode==Mode::Latch&&(touch||latched)));}void Capture(float v)noexcept{if(std::isfinite(v)){last=v;latched=true;}}float Resolve(float read,float live,bool play)const noexcept{if(mode==Mode::Off)return live;if(mode==Mode::Read)return read;if(mode==Mode::Touch)return play&&touch?live:read;if(mode==Mode::Latch)return play&&latched?last:read;return play?live:read;}
private:Mode mode=Mode::Read;bool touch=false,latched=false;float last=0;
};
struct AudioMasteringSettings{std::uint32_t sampleRate=48000,channels=2;bool compressor=true;float thresholdDb=-12,ratio=2,ceilingDb=-1,lookahead=.005f;};
class AudioMasteringProcessor final{
public:bool Configure(const AudioMasteringSettings&s)noexcept{if(s.sampleRate<8000||s.sampleRate>192000||!s.channels||s.channels>AudioDspChain::MaxChannels||!std::isfinite(s.thresholdDb)||s.thresholdDb< -60||s.thresholdDb>0||!std::isfinite(s.ratio)||s.ratio<1||s.ratio>20||!std::isfinite(s.ceilingDb)||s.ceilingDb< -12||s.ceilingDb>0||!std::isfinite(s.lookahead)||s.lookahead<.001f||s.lookahead>.05f)return false;std::unique_ptr<AudioDspChain>c;try{c=std::make_unique<AudioDspChain>(s.sampleRate,s.channels);}catch(...){return false;}std::size_t i=0;if(s.compressor){AudioDspChain::EffectConfig e{};e.type=AudioDspChain::EffectType::Compressor;e.thresholdDb=s.thresholdDb;e.ratio=s.ratio;e.attackSeconds=.01f;e.releaseSeconds=.12f;if(!c->AddEffect(e,i))return false;}AudioDspChain::EffectConfig l{};l.type=AudioDspChain::EffectType::Limiter;l.ceilingDb=s.ceilingDb;l.lookaheadSeconds=s.lookahead;if(!c->AddEffect(l,i))return false;chain=std::move(c);return true;}bool Process(float*p,std::size_t frames)noexcept{if(!chain||!p)return false;chain->Process(p,frames);return true;}
private:std::unique_ptr<AudioDspChain>chain;
};
class AudioWaveFileWriter final{
public:enum class Encoding:std::uint16_t{Pcm16=16,Pcm24=24,Float32=32};~AudioWaveFileWriter(){if(file.is_open())(void)Finalize();}bool Begin(const std::string&path,std::uint32_t rate,std::uint16_t ch,Encoding e){if(file.is_open()||path.empty()||rate<8000||rate>192000||!ch||ch>8||(e!=Encoding::Pcm16&&e!=Encoding::Pcm24&&e!=Encoding::Float32))return false;sampleRate=rate;channels=ch;encoding=e;bytes=0;failed=false;file.open(path,std::ios::binary|std::ios::in|std::ios::out|std::ios::trunc);if(!file)return false;Header(0);if(!file){file.close();return false;}return true;}bool Write(const float*x,std::size_t frames){if(!file.is_open()||failed||(!x&&frames))return false;auto bps=static_cast<std::uint16_t>(encoding)/8;if(frames>std::numeric_limits<std::uint64_t>::max()/(std::uint64_t(channels)*bps)){failed=true;return false;}auto amount=std::uint64_t(frames)*channels*bps;if(amount>0xffffffffull-36-bytes){failed=true;return false;}auto newBytes=bytes+amount;if(newBytes+(newBytes&1)>0xffffffffull-36){failed=true;return false;}for(std::size_t i=0;i<frames*channels;++i){float v=std::isfinite(x[i])?std::clamp(x[i],-1.0f,1.0f):0;if(encoding==Encoding::Float32)U32(std::bit_cast<std::uint32_t>(v));else if(encoding==Encoding::Pcm16){auto q=static_cast<std::int16_t>(std::lrint(std::clamp(v+Dither(1.0f/32768),-1.0f,1.0f)*32767));U16(static_cast<std::uint16_t>(q));}else{auto q=static_cast<std::int32_t>(std::llround(std::clamp(v+Dither(1.0f/8388608),-1.0f,1.0f)*8388607));auto u=static_cast<std::uint32_t>(q);file.put(char(u));file.put(char(u>>8));file.put(char(u>>16));}if(!file){failed=true;return false;}}bytes+=amount;return true;}bool Finalize(){if(!file.is_open())return false;if(!failed){if(bytes&1)file.put(char(0));file.seekp(0);Header(static_cast<std::uint32_t>(bytes));}bool ok=!failed&&bool(file);file.close();return ok;}
private:void Tag(const char*s){file.write(s,4);}void U16(std::uint16_t v){file.put(char(v));file.put(char(v>>8));}void U32(std::uint32_t v){for(unsigned i=0;i<4;++i)file.put(char(v>>(8*i)));}void Header(std::uint32_t size){auto bits=static_cast<std::uint16_t>(encoding);auto align=std::uint32_t(channels)*(bits/8);Tag("RIFF");U32(36+size+(size&1));Tag("WAVE");Tag("fmt ");U32(16);U16(encoding==Encoding::Float32?3:1);U16(channels);U32(sampleRate);U32(sampleRate*align);U16(static_cast<std::uint16_t>(align));U16(bits);Tag("data");U32(size);}float Dither(float scale){auto next=[this](){rng^=rng<<13;rng^=rng>>17;rng^=rng<<5;return float(rng&0xffffff)/16777216.0f;};return(next()-next())*scale;}std::fstream file;std::uint64_t bytes=0;std::uint32_t sampleRate=48000,rng=0x9e3779b9;std::uint16_t channels=2;Encoding encoding=Encoding::Pcm16;bool failed=false;
};
} // namespace GPlatform::Audio
