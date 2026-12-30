#include "GPlatform/Audio/AudioEngine.hpp"
#include "GPlatform/Audio/AudioCommandQueue.hpp"
#include "GPlatform/AudioDSP/AudioDspChain.hpp"
#include "GPlatform/Audio/FixedMemoryPool.hpp"
#include "GPlatform/Audio/AudioHeapInstrumentation.hpp"
#include <algorithm>
#include <array>
#include <bit>
#include <cstdint>
#include <cmath>
#include <initializer_list>
#include <limits>
#include "GPlatform/Runtime/Internal/GameRuntime.hpp"
#include <cassert>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <utility>
#include <array>
#include <atomic>
#include <cstdlib>
#include <new>
#include <thread>
#include <vector>
#ifdef _MSC_VER
#include <malloc.h>
#endif
namespace {
std::atomic<bool> gTrackHeapOperations{false};
std::atomic<std::uint64_t> gTrackedAllocations{0};
std::atomic<std::uint64_t> gTrackedDeallocations{0};
}
void* operator new(std::size_t size) {
    if (gTrackHeapOperations.load(std::memory_order_acquire)) gTrackedAllocations.fetch_add(1, std::memory_order_relaxed);
    if (void* p = std::malloc(size == 0 ? 1 : size)) return p;
    throw std::bad_alloc();
}
void* operator new[](std::size_t size) {
    if (gTrackHeapOperations.load(std::memory_order_acquire)) gTrackedAllocations.fetch_add(1, std::memory_order_relaxed);
    if (void* p = std::malloc(size == 0 ? 1 : size)) return p;
    throw std::bad_alloc();
}
void operator delete(void* p) noexcept {
    if (gTrackHeapOperations.load(std::memory_order_acquire) && p) gTrackedDeallocations.fetch_add(1, std::memory_order_relaxed);
    std::free(p);
}
void operator delete[](void* p) noexcept {
    if (gTrackHeapOperations.load(std::memory_order_acquire) && p) gTrackedDeallocations.fetch_add(1, std::memory_order_relaxed);
    std::free(p);
}
void operator delete(void* p, std::size_t) noexcept { ::operator delete(p); }
void operator delete[](void* p, std::size_t) noexcept { ::operator delete[](p); }
void* operator new(std::size_t size, std::align_val_t alignment) {
    if (gTrackHeapOperations.load(std::memory_order_acquire)) gTrackedAllocations.fetch_add(1, std::memory_order_relaxed);
#ifdef _MSC_VER
    void* p = _aligned_malloc(size == 0 ? 1 : size, static_cast<std::size_t>(alignment));
#else
    const std::size_t a = static_cast<std::size_t>(alignment);
    const std::size_t n = size == 0 ? a : ((size + a - 1) / a) * a;
    void* p = std::aligned_alloc(a, n);
#endif
    if (p) return p;
    throw std::bad_alloc();
}
void* operator new[](std::size_t size, std::align_val_t alignment) {
    return ::operator new(size, alignment);
}
void operator delete(void* p, std::align_val_t) noexcept {
    if (gTrackHeapOperations.load(std::memory_order_acquire) && p) gTrackedDeallocations.fetch_add(1, std::memory_order_relaxed);
#ifdef _MSC_VER
    _aligned_free(p);
#else
    std::free(p);
#endif
}
void operator delete[](void* p, std::align_val_t alignment) noexcept {
    ::operator delete(p, alignment);
}
void operator delete(void* p, std::size_t, std::align_val_t alignment) noexcept {
    ::operator delete(p, alignment);
}
void operator delete[](void* p, std::size_t, std::align_val_t alignment) noexcept {
    ::operator delete(p, alignment);
}

namespace {
struct QueueTestCommand { std::uint32_t producer = 0; std::uint32_t sequence = 0; };
void TestBoundedMpscQueue() {
    using Queue = GPlatform::Audio::Detail::BoundedMpscQueue<QueueTestCommand, 1024>;
    Queue basic;
    assert(!basic.Initialize(3));
    QueueTestCommand value{};
    assert(!basic.TryPop(value));
    assert(basic.Initialize(2));
    assert(!basic.TryPop(value));
    assert(basic.TryPush({0, 0}) == Queue::PushResult::Accepted);
    assert(basic.TryPush({0, 1}) == Queue::PushResult::Accepted);
    assert(basic.TryPush({0, 2}) == Queue::PushResult::Full);
    assert(basic.TryPop(value) && value.sequence == 0);
    assert(basic.TryPush({0, 2}) == Queue::PushResult::Accepted);
    assert(basic.TryPop(value) && value.sequence == 1);
    assert(basic.TryPop(value) && value.sequence == 2);
    assert(!basic.TryPop(value));
    assert(basic.ApproximateSize() == 0);
    basic.Reset();

    Queue stress;
    constexpr std::uint32_t producerCount = 4;
    constexpr std::uint32_t commandsPerProducer = 2000;
    constexpr std::uint32_t totalCommands = producerCount * commandsPerProducer;
    assert(stress.Initialize(256));
    std::array<std::uint32_t, producerCount> nextExpected{};
    std::thread consumer([&] {
        std::uint32_t consumed = 0;
        while (consumed < totalCommands) {
            if (!stress.TryPop(value)) { std::this_thread::yield(); continue; }
            assert(value.producer < producerCount);
            assert(value.sequence == nextExpected[value.producer]);
            ++nextExpected[value.producer];
            ++consumed;
        }
    });
    std::array<std::thread, producerCount> producers;
    for (std::uint32_t producer = 0; producer < producerCount; ++producer) {
        producers[producer] = std::thread([&, producer] {
            for (std::uint32_t sequence = 0; sequence < commandsPerProducer; ++sequence) {
                const QueueTestCommand command{producer, sequence};
                for (;;) {
                    const auto result = stress.TryPush(command);
                    if (result == Queue::PushResult::Accepted) break;
                    assert(result == Queue::PushResult::Full || result == Queue::PushResult::Contended);
                    std::this_thread::yield();
                }
            }
        });
    }
    for (auto& producer : producers) producer.join();
    consumer.join();
    assert(stress.ApproximateSize() == 0);
    for (auto count : nextExpected) assert(count == commandsPerProducer);
    stress.Reset();
}

void TestAudioDspQuality() {
    using namespace GPlatform::Audio;
    constexpr float Pi = 3.14159265358979323846f;
    for (const std::uint32_t rate : {22050u, 44100u, 48000u, 96000u}) {
        AudioDspChain lowPass(rate, 1);
        AudioDspChain::EffectConfig filter;
        filter.type = AudioDspChain::EffectType::LowPass;
        filter.frequencyHz = 2000.0f;
        filter.q = 0.70710678f;
        std::size_t index = 0;
        assert(lowPass.AddEffect(filter, index));
        constexpr std::size_t frames = 8192;
        std::vector<float> passband(frames), stopband(frames);
        for (std::size_t i=0;i<frames;++i) {
            passband[i]=0.5f*std::sin(2.0f*Pi*500.0f*static_cast<float>(i)/rate);
            stopband[i]=0.5f*std::sin(2.0f*Pi*std::min(10000.0f,static_cast<float>(rate)*0.40f)*static_cast<float>(i)/rate);
        }
        lowPass.Process(passband.data(), frames);
        AudioDspChain stopFilter(rate, 1);
        assert(stopFilter.AddEffect(filter, index));
        stopFilter.Process(stopband.data(), frames);
        double passEnergy=0.0, stopEnergy=0.0;
        for(std::size_t i=frames/2;i<frames;++i) { passEnergy+=passband[i]*passband[i]; stopEnergy+=stopband[i]*stopband[i]; }
        const double passRms=std::sqrt(passEnergy/static_cast<double>(frames/2));
        const double stopRms=std::sqrt(stopEnergy/static_cast<double>(frames/2));
        assert(passRms > 0.25 && stopRms < passRms*0.20);
    }

    AudioDspChain highPass(48000,1);
    AudioDspChain::EffectConfig highPassConfig;
    highPassConfig.type=AudioDspChain::EffectType::HighPass;
    highPassConfig.frequencyHz=200.0f; highPassConfig.q=0.70710678f;
    std::size_t highPassIndex = 0;
    assert(highPass.AddEffect(highPassConfig,highPassIndex));
    std::vector<float> dc(8192,0.5f);
    highPass.Process(dc.data(),dc.size());
    double dcEnergy=0.0;
    for(std::size_t i=dc.size()/2;i<dc.size();++i) dcEnergy+=dc[i]*dc[i];
    assert(std::sqrt(dcEnergy/static_cast<double>(dc.size()/2))<0.01);

    AudioDspChain reverb(48000,1);
    AudioDspChain::EffectConfig room;
    room.type=AudioDspChain::EffectType::Reverb; room.decaySeconds=0.5f;
    room.wet=0.5f; room.dry=0.5f;
    std::size_t reverbIndex = 0;
    assert(reverb.AddEffect(room,reverbIndex));
    std::vector<float> impulse(96000,0.0f); impulse[0]=0.8f;
    reverb.Process(impulse.data(),impulse.size());
    double earlyEnergy=0.0, lateEnergy=0.0;
    for(std::size_t i=0;i<impulse.size();++i) {
        assert(std::isfinite(impulse[i]));
        if(i<4800) earlyEnergy+=impulse[i]*impulse[i];
        if(i>=48000) lateEnergy+=impulse[i]*impulse[i];
    }
    assert(earlyEnergy>0.0 && lateEnergy<earlyEnergy*0.1);

    AudioDspChain compressor(48000, 2);
    AudioDspChain::EffectConfig comp;
    comp.type=AudioDspChain::EffectType::Compressor; comp.thresholdDb=-18.0f;
    comp.ratio=4.0f; comp.kneeDb=0.0f; comp.attackSeconds=0.001f; comp.releaseSeconds=0.05f;
    std::size_t effect=0; assert(compressor.AddEffect(comp,effect));
    std::vector<float> stereo(96000);
    double inputPower=0.0;
    for(std::size_t frame=0;frame<stereo.size()/2;++frame) {
        const float v=0.8f*std::sin(2.0f*Pi*1000.0f*static_cast<float>(frame)/48000.0f);
        stereo[frame*2]=v; stereo[frame*2+1]=v; inputPower+=2.0*static_cast<double>(v)*v;
    }
    compressor.Process(stereo.data(),stereo.size()/2);
    double outputPower=0.0;
    for(float v:stereo) outputPower+=static_cast<double>(v)*v;
    assert(std::sqrt(outputPower/inputPower)<0.45);

    AudioDspChain limiter(48000,2);
    AudioDspChain::EffectConfig limit;
    limit.type=AudioDspChain::EffectType::Limiter; limit.ceilingDb=-6.0f;
    limit.lookaheadSeconds=0.005f; limit.limiterReleaseSeconds=0.05f;
    assert(limiter.AddEffect(limit,effect));
    std::vector<float> hot(96000);
    for(std::size_t frame=0;frame<hot.size()/2;++frame) {
        const float v=0.95f*std::sin(2.0f*Pi*997.0f*static_cast<float>(frame)/48000.0f);
        hot[frame*2]=v; hot[frame*2+1]=v;
    }
    limiter.Process(hot.data(),hot.size()/2);
    float peak=0.0f;
    for(float v:hot) { assert(std::isfinite(v)); peak=std::max(peak,std::abs(v)); }
    assert(peak<=std::pow(10.0f,-6.0f/20.0f)+0.0001f);

    AudioDspChain sanitization(48000, 1);
    // Construct exceptional samples from raw IEEE-754 bit patterns so the
    // trust-boundary test is independent of compiler floating-point handling
    // of quiet_NaN()/infinity() (which can canonicalize or quiet payloads
    // under MSVC release/optimized builds before the pointer reaches Process).
    std::array<float, 4> invalid{};
    {
        const std::uint32_t kPass = 0x3e800000u;      // +0.25f
        const std::uint32_t kQuietNaN = 0x7fc00000u;  // quiet NaN
        const std::uint32_t kPosInf = 0x7f800000u;    // +inf
        const std::uint32_t kNegPass = 0xbe800000u;   // -0.25f
        std::memcpy(&invalid[0], &kPass, sizeof(kPass));
        std::memcpy(&invalid[1], &kQuietNaN, sizeof(kQuietNaN));
        std::memcpy(&invalid[2], &kPosInf, sizeof(kPosInf));
        std::memcpy(&invalid[3], &kNegPass, sizeof(kNegPass));
    }
    sanitization.Process(invalid.data(), invalid.size());
    // Verify the PCM boundary by representation, not floating-point
    // predicates. This keeps the regression check independent of compiler
    // floating-point classification/optimization around exceptional inputs.
    std::array<std::uint32_t, 4> normalizedBits{};
    for (std::size_t i = 0; i < invalid.size(); ++i)
        std::memcpy(&normalizedBits[i], &invalid[i], sizeof(normalizedBits[i]));
    assert(normalizedBits[0] == 0x3e800000u &&
        normalizedBits[1] == 0x00000000u &&
        normalizedBits[2] == 0x00000000u &&
        normalizedBits[3] == 0xbe800000u);
    const auto stats = sanitization.GetProcessingStats();
    assert(stats.processedFrames == 4 && stats.processedBuffers == 1 && stats.nonFiniteSamplesDetected == 2);
    assert(stats.clippedSamplesDetected == 0);

    // Exercise the integer-only no-effect PCM boundary with both NaN signs,
    // both infinities, and finite samples outside the normalized PCM range.
    // Again use raw bit patterns for exceptional values.
    std::array<float, 6> invalidAndClipped{};
    {
        const std::uint32_t kQuietNaN = 0x7fc00000u;
        const std::uint32_t kNegQuietNaN = 0xffc00000u;
        const std::uint32_t kPosInf = 0x7f800000u;
        const std::uint32_t kNegInf = 0xff800000u;
        const std::uint32_t kTwo = 0x40000000u;       // 2.0f
        const std::uint32_t kNegTwo = 0xc0000000u;    // -2.0f
        std::memcpy(&invalidAndClipped[0], &kQuietNaN, sizeof(kQuietNaN));
        std::memcpy(&invalidAndClipped[1], &kNegQuietNaN, sizeof(kNegQuietNaN));
        std::memcpy(&invalidAndClipped[2], &kPosInf, sizeof(kPosInf));
        std::memcpy(&invalidAndClipped[3], &kNegInf, sizeof(kNegInf));
        std::memcpy(&invalidAndClipped[4], &kTwo, sizeof(kTwo));
        std::memcpy(&invalidAndClipped[5], &kNegTwo, sizeof(kNegTwo));
    }
    sanitization.Process(invalidAndClipped.data(), invalidAndClipped.size());
    // Bit-exact verification for the sanitized results.
    std::array<std::uint32_t, 6> edgeBits{};
    for (std::size_t i = 0; i < invalidAndClipped.size(); ++i)
        std::memcpy(&edgeBits[i], &invalidAndClipped[i], sizeof(edgeBits[i]));
    assert(edgeBits[0] == 0x00000000u && edgeBits[1] == 0x00000000u &&
        edgeBits[2] == 0x00000000u && edgeBits[3] == 0x00000000u);
    assert(edgeBits[4] == 0x3f800000u && edgeBits[5] == 0xbf800000u); // +1.0f, -1.0f
    const auto edgeStats = sanitization.GetProcessingStats();
    assert(edgeStats.processedFrames == 10 && edgeStats.processedBuffers == 2);
    assert(edgeStats.nonFiniteSamplesDetected == 6 && edgeStats.clippedSamplesDetected == 2);
	
    AudioDspChain invalidConfig(48000,2);
    AudioDspChain::EffectConfig bad; bad.type=AudioDspChain::EffectType::Limiter;
    bad.lookaheadSeconds=1.0f;
    assert(!invalidConfig.AddEffect(bad,effect));
}
void U16(std::ostream& o, std::uint16_t v) { const char b[]{char(v & 255), char((v >> 8) & 255)}; o.write(b, 2); }
void U32(std::ostream& o, std::uint32_t v) { const char b[]{char(v & 255), char((v >> 8) & 255), char((v >> 16) & 255), char((v >> 24) & 255)}; o.write(b, 4); }
std::filesystem::path MakeWave() {
    const auto p = std::filesystem::temp_directory_path() / "gplatform-audio-test.wav";
    constexpr std::uint32_t rate = 48000, frames = 4800, bytes = frames * 2;
    std::ofstream o(p, std::ios::binary | std::ios::trunc);
    o.write("RIFF", 4); U32(o, 36 + bytes); o.write("WAVEfmt ", 8); U32(o, 16);
    U16(o, 1); U16(o, 1); U32(o, rate); U32(o, rate * 2); U16(o, 2); U16(o, 16);
    o.write("data", 4); U32(o, bytes);
    for (std::uint32_t i = 0; i < frames; ++i) {
        const float sample = 0.4f * std::sin(2.0f * 3.14159265358979323846f * 440.0f * static_cast<float>(i) / rate);
        const auto pcm = static_cast<std::int16_t>(sample * 32767.0f);
        U16(o, static_cast<std::uint16_t>(pcm));
    }
    return p;
}

struct PcmMetrics {
    double peak = 0.0;
    double rms = 0.0;
    double mean = 0.0;
    std::uint64_t nonFinite = 0;
    std::uint64_t clipped = 0;
    std::uint64_t zeroSamples = 0;
};

PcmMetrics MeasurePcm(const std::vector<float>& pcm) {
    PcmMetrics result{};
    if (pcm.empty()) return result;
    double sum = 0.0;
    double sumSquares = 0.0;
    for (const float sample : pcm) {
        if (!std::isfinite(sample)) {
            ++result.nonFinite;
            continue;
        }
        const double value = static_cast<double>(sample);
        result.peak = std::max(result.peak, std::abs(value));
        sum += value;
        sumSquares += value * value;
        if (std::abs(value) >= 1.0) ++result.clipped;
        if (value == 0.0) ++result.zeroSamples;
    }
    const double finiteCount = static_cast<double>(pcm.size() - result.nonFinite);
    if (finiteCount != 0.0) {
        result.mean = sum / finiteCount;
        result.rms = std::sqrt(sumSquares / finiteCount);
    }
    return result;
}

double MeasureToneAmplitude(const std::vector<float>& interleaved,
    std::uint32_t channels, std::uint32_t channel, std::uint32_t sampleRate,
    double frequencyHz) {
    if (channels == 0 || channel >= channels || interleaved.size() % channels != 0)
        return 0.0;
    const std::size_t frames = interleaved.size() / channels;
    if (frames == 0) return 0.0;
    double real = 0.0;
    double imaginary = 0.0;
    constexpr double Pi = 3.1415926535897932384626433832795;
    for (std::size_t frame = 0; frame < frames; ++frame) {
        const double phase = 2.0 * Pi * frequencyHz *
            static_cast<double>(frame) / static_cast<double>(sampleRate);
        const double sample = static_cast<double>(interleaved[frame * channels + channel]);
        real += sample * std::cos(phase);
        imaginary -= sample * std::sin(phase);
    }
    return 2.0 * std::sqrt(real * real + imaginary * imaginary) /
        static_cast<double>(frames);
}

std::vector<float> RenderHeadlessFixture(const std::filesystem::path& fixture,
    std::uint32_t sampleRate, std::uint32_t channels, std::uint32_t totalFrames,
    const std::vector<std::uint32_t>& chunks) {
    using namespace GPlatform::Audio;
    AudioEngine engine;
    AudioEngineConfig config;
    config.noDevice = true;
    config.sampleRate = sampleRate;
    config.channels = channels;
    assert(engine.Initialize(config));
    AudioPlaybackOptions options;
    options.looping = true;
    auto voice = engine.PlayFile(fixture, options);
    assert(static_cast<bool>(voice));

    std::vector<float> output(static_cast<std::size_t>(totalFrames) * channels, 0.0f);
    std::uint32_t renderedFrames = 0;
    std::size_t chunkIndex = 0;
    while (renderedFrames < totalFrames) {
        const std::uint32_t requested = chunks.empty()
            ? totalFrames - renderedFrames
            : std::min(chunks[chunkIndex++ % chunks.size()], totalFrames - renderedFrames);
        assert(requested != 0);
        std::uint64_t framesRead = 0;
        float* destination = output.data() + static_cast<std::size_t>(renderedFrames) * channels;
        assert(engine.ReadPcmFrames(destination, requested, framesRead));
        assert(framesRead == requested);
        renderedFrames += requested;
    }
    assert(voice.Stop());
    engine.Shutdown();
    assert(!engine.IsInitialized());
    return output;
}

void TestHeadlessPcmOutput(const std::filesystem::path& fixture) {
    using namespace GPlatform::Audio;
    AudioEngine silenceEngine;
    AudioEngineConfig silenceConfig;
    silenceConfig.noDevice = true;
    assert(silenceEngine.Initialize(silenceConfig));
    std::array<float, 512> silence{};
    silence.fill(123.0f);
    std::uint64_t framesRead = 99;
    assert(!silenceEngine.ReadPcmFrames(nullptr, 128, framesRead) && framesRead == 0);
    assert(!silenceEngine.ReadPcmFrames(silence.data(), 0, framesRead) && framesRead == 0);
    assert(silenceEngine.ReadPcmFrames(silence.data(), 256, framesRead) && framesRead == 256);
    for (std::size_t i = 0; i < 256 * silenceConfig.channels; ++i)
        assert(silence[i] == 0.0f);
    silenceEngine.Shutdown();
    assert(!silenceEngine.ReadPcmFrames(silence.data(), 1, framesRead) && framesRead == 0);

    constexpr std::uint32_t sampleRate = 48000;
    constexpr std::uint32_t channels = 2;
    constexpr std::uint32_t totalFrames = 8192;
    const auto contiguous = RenderHeadlessFixture(fixture, sampleRate, channels,
        totalFrames, {});
    const auto chunked = RenderHeadlessFixture(fixture, sampleRate, channels,
        totalFrames, {1, 16, 37, 64, 128, 256, 511, 1024});
    const auto repeated = RenderHeadlessFixture(fixture, sampleRate, channels,
        totalFrames, {});
    assert(contiguous.size() == static_cast<std::size_t>(totalFrames) * channels);
    const PcmMetrics metrics = MeasurePcm(contiguous);
    assert(metrics.nonFinite == 0);
    assert(metrics.clipped == 0);
    assert(metrics.peak > 0.35 && metrics.peak < 0.42);
    assert(metrics.rms > 0.18 && metrics.rms < 0.31);
    assert(std::abs(metrics.mean) < 0.002);
    assert(metrics.zeroSamples < (contiguous.size() * 3) / 4);
    const double tone440 = MeasureToneAmplitude(contiguous, channels, 0, sampleRate, 440.0);
    const double tone1000 = MeasureToneAmplitude(contiguous, channels, 0, sampleRate, 1000.0);
    std::cout << "[HeadlessPCM] rate=" << sampleRate << " channels=" << channels
        << " frames=" << totalFrames << " peak=" << metrics.peak
        << " rms=" << metrics.rms << " mean=" << metrics.mean
        << " clipped=" << metrics.clipped << " nonFinite=" << metrics.nonFinite
        << " zero=" << metrics.zeroSamples << " tone440=" << tone440
        << " tone1000=" << tone1000 << '\n';
    assert(tone440 > 0.30);
    assert(tone1000 < tone440 * 0.03);

    double chunkDifference = 0.0;
    double repeatDifference = 0.0;
    for (std::size_t i = 0; i < contiguous.size(); ++i) {
        chunkDifference = std::max(chunkDifference,
            std::abs(static_cast<double>(contiguous[i]) - chunked[i]));
        repeatDifference = std::max(repeatDifference,
            std::abs(static_cast<double>(contiguous[i]) - repeated[i]));
    }
    std::cout << "[HeadlessPCM-Continuity] maxChunkDifference=" << chunkDifference
        << " maxRepeatDifference=" << repeatDifference << '\n';
    assert(chunkDifference < 1.0e-5);
    assert(repeatDifference < 1.0e-6);

    // The same real file source must survive the supported mono/stereo/5.1
    // endpoint layouts and a non-native output sample rate.
    for (const auto layout : {std::pair<std::uint32_t, std::uint32_t>{44100, 1},
                              {48000, 2}, {48000, 6}}) {
        const auto rendered = RenderHeadlessFixture(fixture, layout.first,
            layout.second, 2048, {1, 31, 127, 256});
        const PcmMetrics layoutMetrics = MeasurePcm(rendered);
        std::cout << "[HeadlessPCM-Layout] rate=" << layout.first
            << " channels=" << layout.second << " frames=2048 peak="
            << layoutMetrics.peak << " rms=" << layoutMetrics.rms
            << " nonFinite=" << layoutMetrics.nonFinite << '\n';
        assert(layoutMetrics.nonFinite == 0);
        assert(layoutMetrics.peak > 0.20 && layoutMetrics.peak < 0.45);
        assert(layoutMetrics.rms > 0.07 && layoutMetrics.rms < 0.35);
    }
}

}
int main() {
    using namespace GPlatform::Audio;
    TestBoundedMpscQueue();
    TestAudioDspQuality();

    // Shutdown must reclaim both sides of a published transition even when a
    // headless graph has not rendered a callback to finish the crossfade.
    {
        const auto lifetimeBefore = AudioDspChain::GetLifetimeStats();
        AudioEngine transitionShutdownEngine;
        AudioEngineConfig transitionShutdownConfig;
        transitionShutdownConfig.noDevice = true;
        assert(transitionShutdownEngine.Initialize(transitionShutdownConfig));
        assert(transitionShutdownEngine.CreateBus({"TransitionShutdown", "Master", 1.0f}) != 0);
        AudioDspChain::EffectConfig transitionEffect;
        transitionEffect.type = AudioDspChain::EffectType::RoomReverb;
        transitionEffect.wet = 0.5f;
        std::size_t transitionEffectIndex = 0;
        assert(transitionShutdownEngine.AddBusDspEffect(
            "TransitionShutdown", transitionEffect, transitionEffectIndex));
        const auto pendingTransition =
            transitionShutdownEngine.GetBusDspRuntimeStats("TransitionShutdown");
        assert(pendingTransition.transitionActive);
        assert(pendingTransition.retiredChainsPending == 1);
        transitionShutdownEngine.Shutdown();
        assert(!transitionShutdownEngine.IsInitialized());
        const auto lifetimeAfter = AudioDspChain::GetLifetimeStats();
        assert(lifetimeAfter.chainsCreated - lifetimeBefore.chainsCreated >= 3);
        assert(lifetimeAfter.chainsCreated - lifetimeBefore.chainsCreated ==
            lifetimeAfter.chainsDestroyed - lifetimeBefore.chainsDestroyed);
        assert(lifetimeAfter.effectsCreated - lifetimeBefore.effectsCreated ==
            lifetimeAfter.effectsDestroyed - lifetimeBefore.effectsDestroyed);
    }
    // The pool is fixed-capacity, aligned, rejects invalid/double releases, and never falls back.
    FixedMemoryPool fixedPool;
    assert(fixedPool.Initialize(48, 2, 64));
    void* poolBlockA = fixedPool.TryAcquire();
    void* poolBlockB = fixedPool.TryAcquire();
    assert(poolBlockA && poolBlockB && poolBlockA != poolBlockB);
    assert(reinterpret_cast<std::uintptr_t>(poolBlockA) % 64 == 0);
    assert(fixedPool.TryAcquire() == nullptr);
    assert(fixedPool.BlockSize() == 48 && fixedPool.Alignment() == 64);
    assert(!fixedPool.Reset());
    assert(fixedPool.Contains(poolBlockA));
    assert(!fixedPool.Contains(static_cast<std::byte*>(poolBlockA) + 1));
    assert(!fixedPool.Release(static_cast<std::byte*>(poolBlockA) + 1));
    assert(fixedPool.Release(poolBlockA));
    assert(!fixedPool.Release(poolBlockA));
    void* poolBlockReuse = fixedPool.TryAcquire(); assert(poolBlockReuse == poolBlockA);
    assert(fixedPool.Release(poolBlockReuse)); assert(fixedPool.Release(poolBlockB));
    assert(fixedPool.AvailableBlocks() == 2); assert(fixedPool.Reset());
    assert(!fixedPool.Initialize(0, 2, 64));
    assert(!fixedPool.Initialize(16, 2, 3));

    const auto fixture = MakeWave();
    TestHeadlessPcmOutput(fixture);
    GPlatform::Audio::AudioEngine engine;
    GPlatform::Audio::AudioEngineConfig config; config.noDevice = true;
    AudioEngine invalidConfigEngine;
    auto invalidQueueConfig = config; invalidQueueConfig.commandQueueCapacity = 3;
    assert(!invalidConfigEngine.Initialize(invalidQueueConfig));
    invalidQueueConfig = config; invalidQueueConfig.maxCommandsPerCallback = 0;
    assert(!invalidConfigEngine.Initialize(invalidQueueConfig));
    assert(engine.Initialize(config)); assert(engine.IsInitialized());
    using namespace GPlatform::Audio;
    const AudioBusId musicBusId = engine.CreateBus({"Music", "Master", 0.8f});
    assert(musicBusId != 0);
    const AudioBusCommandHandle musicCommandHandle = engine.GetBusCommandHandle("Music");
    const AudioBusCommandHandle staleMasterHandle = engine.GetBusCommandHandle("Master");
    assert(musicCommandHandle && staleMasterHandle);
    assert(!engine.GetBusCommandHandle("Missing"));
    assert(engine.SubmitBusDspGainCommand({}, 0.5f) == AudioCommandSubmissionResult::InvalidCommand);
    assert(engine.SubmitBusDspGainCommand({999999u, musicCommandHandle.generation}, 0.5f) ==
        AudioCommandSubmissionResult::InvalidTarget);
    assert(engine.CreateBus({"Dialogue", "Master", 1.0f}) != 0);
    assert(engine.CreateBus({"UI", "Master", 0.7f}) != 0);
    assert(engine.CreateBus({"Music", "Master", 1.0f}) == 0);
    assert(engine.SetBusVolume("Music", 0.6f)); assert(engine.GetBusVolume("Music") == 0.6f);
    AudioDuckingConfig ducking; ducking.sourceBus = "Dialogue"; ducking.targetBus = "Music";
    std::uint32_t duckingId = 0; assert(engine.AddDuckingRule(ducking, duckingId));
    assert(engine.UpdateDucking(duckingId, -10.0f, 0.1f));
    assert(engine.UpdateDucking(duckingId, -60.0f, 0.5f));
    assert(!engine.UpdateDucking(99999, -10.0f, 0.1f));
    AudioPlaybackOptions options; options.stream = true; options.bus = "Music";
    auto voice = engine.PlayFile(fixture, options);
    assert(static_cast<bool>(voice)); assert(voice.Stop()); assert(voice.SetVolume(0.5f));
    assert(voice.SetPitch(1.1f)); assert(voice.SetLooping(true)); assert(voice.SetPosition({1, 2, 3}));
    assert(engine.SetBusDspGain("Music", 1.0f));
    AudioPlaybackOptions renderOptions; renderOptions.bus = "Music"; renderOptions.looping = true;
    auto renderVoice = engine.PlayFile(fixture, renderOptions); assert(static_cast<bool>(renderVoice));
    std::array<float, 4096> rendered{}; std::uint64_t framesRead = 0;
    gTrackedAllocations.store(0, std::memory_order_relaxed);
    gTrackedDeallocations.store(0, std::memory_order_relaxed);
    gTrackHeapOperations.store(true, std::memory_order_release);
    GPlatform::Audio::Testing::BeginMiniaudioAllocatorTracking();
    assert(engine.SubmitBusDspGainCommand(musicCommandHandle, 0.25f) == AudioCommandSubmissionResult::Accepted);
    assert(engine.SubmitBusDspGainCommand(musicCommandHandle, 0.5f) == AudioCommandSubmissionResult::Accepted);
    assert(engine.SubmitBusDspEnabledCommand(musicCommandHandle, false) == AudioCommandSubmissionResult::Accepted);
    assert(engine.SubmitBusDspEnabledCommand(musicCommandHandle, true) == AudioCommandSubmissionResult::Accepted);
    const bool trackedCallbackRead = engine.ReadPcmFrames(rendered.data(), 2048, framesRead);
    GPlatform::Audio::Testing::EndMiniaudioAllocatorTracking();
    gTrackHeapOperations.store(false, std::memory_order_release);
    assert(trackedCallbackRead && framesRead == 2048);
    assert(gTrackedAllocations.load(std::memory_order_relaxed) == 0);
    assert(gTrackedDeallocations.load(std::memory_order_relaxed) == 0);
    assert(GPlatform::Audio::Testing::MiniaudioAllocationCount() == 0);
    assert(GPlatform::Audio::Testing::MiniaudioReallocationCount() == 0);
    assert(GPlatform::Audio::Testing::MiniaudioDeallocationCount() == 0);
    auto commandStats = engine.GetCommandQueueStats();
    assert(commandStats.submitted == 4 && commandStats.executed == 4);
    assert(commandStats.approximateDepth == 0 && commandStats.maxObservedOccupancy >= 1);
    assert(commandStats.capacity == config.commandQueueCapacity);
    const auto beforeQueuedGain = rendered;
    assert(engine.ReadPcmFrames(rendered.data(), 2048, framesRead) && framesRead == 2048);
    float beforeCommandPeak = 0.0f;
    float afterCommandPeak = 0.0f;
    for (std::size_t i = 0; i < rendered.size(); ++i) {
        beforeCommandPeak = std::max(beforeCommandPeak, std::abs(beforeQueuedGain[i]));
        afterCommandPeak = std::max(afterCommandPeak, std::abs(rendered[i]));
    }
    assert(beforeCommandPeak > 0.08f && afterCommandPeak > 0.04f);
    assert(afterCommandPeak < beforeCommandPeak * 0.75f);

    // Verify the queued DSP-enable command bypasses and restores a real effect chain.
    assert(engine.CreateBus({"CommandDspTest", "Master", 1.0f}) != 0);
    const auto commandDspHandle = engine.GetBusCommandHandle("CommandDspTest");
    assert(commandDspHandle);
    AudioDspChain::EffectConfig commandEq;
    commandEq.type = AudioDspChain::EffectType::ParametricEq;
    commandEq.frequencyHz = 440.0f;
    commandEq.gainDb = 12.0f;
    commandEq.q = 1.0f;
    std::size_t commandEqIndex = 0;
    assert(engine.AddBusDspEffect("CommandDspTest", commandEq, commandEqIndex));
    AudioPlaybackOptions commandDspOptions;
    commandDspOptions.bus = "CommandDspTest";
    commandDspOptions.looping = true;
    std::array<float, 4096> commandBypassPcm{};
    std::array<float, 4096> commandEnabledPcm{};
    assert(engine.SubmitBusDspEnabledCommand(commandDspHandle, false) == AudioCommandSubmissionResult::Accepted);
    assert(engine.ReadPcmFrames(rendered.data(), 2048, framesRead) && framesRead == 2048);
    auto commandBypassVoice = engine.PlayFile(fixture, commandDspOptions);
    assert(static_cast<bool>(commandBypassVoice));
    assert(engine.ReadPcmFrames(commandBypassPcm.data(), 2048, framesRead) && framesRead == 2048);
    assert(commandBypassVoice.Stop());
    assert(engine.SubmitBusDspEnabledCommand(commandDspHandle, true) == AudioCommandSubmissionResult::Accepted);
    assert(engine.ReadPcmFrames(rendered.data(), 2048, framesRead) && framesRead == 2048);
    auto commandEnabledVoice = engine.PlayFile(fixture, commandDspOptions);
    assert(static_cast<bool>(commandEnabledVoice));
    assert(engine.ReadPcmFrames(commandEnabledPcm.data(), 2048, framesRead) && framesRead == 2048);
    float commandDspDifference = 0.0f;
    for (std::size_t i = 0; i < commandEnabledPcm.size(); ++i)
        commandDspDifference = std::max(commandDspDifference,
            std::abs(commandEnabledPcm[i] - commandBypassPcm[i]));
    assert(commandDspDifference > 0.02f);
    assert(commandEnabledVoice.Stop());
    assert(engine.RemoveBusDspEffect("CommandDspTest", commandEqIndex));
    commandStats = engine.GetCommandQueueStats();
    assert(commandStats.submitted == 6 && commandStats.executed == 6);

    // Fill the fixed queue without rendering; the next submission must report
    // deterministic saturation rather than silently dropping a command.
    for (unsigned int i = 0; i < config.commandQueueCapacity; ++i)
        assert(engine.SubmitBusDspGainCommand(musicCommandHandle, 0.5f) == AudioCommandSubmissionResult::Accepted);
    assert(engine.SubmitBusDspGainCommand(musicCommandHandle, 0.75f) == AudioCommandSubmissionResult::QueueFull);
    commandStats = engine.GetCommandQueueStats();
    assert(commandStats.queueFull == 1 && commandStats.approximateDepth == config.commandQueueCapacity);
    for (unsigned int drain = 0; drain < 32 && engine.GetCommandQueueStats().approximateDepth != 0; ++drain)
        assert(engine.ReadPcmFrames(rendered.data(), 256, framesRead));
    commandStats = engine.GetCommandQueueStats();
    assert(commandStats.approximateDepth == 0 && commandStats.executed == 6 + config.commandQueueCapacity);
    assert(commandStats.deferredCallbacks > 0);

    // Concurrent application producers submit while the no-device graph is
    // consumed. This exercises the engine's public MPSC submission path.
    std::atomic<unsigned int> producersRemaining{4};
    std::array<std::thread, 4> commandProducers;
    for (std::uint32_t producer = 0; producer < commandProducers.size(); ++producer) {
        commandProducers[producer] = std::thread([&, producer] {
            for (unsigned int i = 0; i < 500; ++i) {
                for (;;) {
                    const auto result = engine.SubmitBusDspGainCommand(
                        musicCommandHandle, ((i + producer) & 1u) ? 0.6f : 0.4f);
                    if (result == AudioCommandSubmissionResult::Accepted) break;
                    assert(result == AudioCommandSubmissionResult::QueueFull ||
                        result == AudioCommandSubmissionResult::QueueContended);
                    std::this_thread::yield();
                }
            }
            producersRemaining.fetch_sub(1, std::memory_order_release);
        });
    }
    unsigned int drainIterations = 0;
    while (producersRemaining.load(std::memory_order_acquire) != 0 ||
        engine.GetCommandQueueStats().approximateDepth != 0) {
        assert(drainIterations++ < 100000);
        assert(engine.ReadPcmFrames(rendered.data(), 128, framesRead));
    }
    for (auto& producer : commandProducers) producer.join();
    commandStats = engine.GetCommandQueueStats();
    assert(commandStats.approximateDepth == 0);
    assert(commandStats.submitted >= 6 + config.commandQueueCapacity + 2000);
    assert(commandStats.executed == commandStats.submitted);

    assert(renderVoice.Stop());
    assert(engine.SetBusDspGain("Music", 0.5f));
    AudioPlaybackOptions halfGainOptions; halfGainOptions.bus = "Music"; halfGainOptions.looping = true;
    auto halfGainVoice = engine.PlayFile(fixture, halfGainOptions);
    assert(static_cast<bool>(halfGainVoice));
    assert(engine.ReadPcmFrames(rendered.data(), 2048, framesRead)); assert(framesRead == 2048);
    const auto halfGainRendered = rendered;
    float halfGainPeak = 0.0f; for (float sample : rendered) halfGainPeak = std::max(halfGainPeak, std::abs(sample));
    assert(halfGainPeak > 0.08f && halfGainPeak < 0.30f);
    assert(halfGainVoice.Stop());

    // Restart the same deterministic WAV from frame zero so the two graph renders
    // can be compared sample-for-sample rather than comparing unrelated peaks.
    assert(engine.SetBusDspGain("Music", 1.0f));
    AudioPlaybackOptions unityOptions; unityOptions.bus = "Music"; unityOptions.looping = true;
    auto unityVoice = engine.PlayFile(fixture, unityOptions); assert(static_cast<bool>(unityVoice));
    assert(engine.ReadPcmFrames(rendered.data(), 2048, framesRead)); assert(framesRead == 2048);
    float unityGainPeak = 0.0f; for (float sample : rendered) unityGainPeak = std::max(unityGainPeak, std::abs(sample));
    assert(unityGainPeak > 0.20f && unityGainPeak < 0.50f);
    float gainError = 0.0f;
    for (std::size_t i = 960; i < rendered.size(); ++i)
        gainError = std::max(gainError, std::abs(rendered[i] - halfGainRendered[i] * 2.0f));
    assert(gainError < 0.0001f);
    assert(unityVoice.Stop());

    assert(engine.CreateBus({"MusicSub", "Music", 1.0f}) != 0);
    assert(engine.SetBusDspGain("MusicSub", 0.5f));
    AudioPlaybackOptions nestedOptions; nestedOptions.bus = "MusicSub"; nestedOptions.looping = true;
    auto nestedVoice = engine.PlayFile(fixture, nestedOptions); assert(static_cast<bool>(nestedVoice));
    std::array<float, 4096> nestedRendered{};
    assert(engine.ReadPcmFrames(nestedRendered.data(), 2048, framesRead)); assert(framesRead == 2048);
    float nestedPeak = 0.0f; for (float sample : nestedRendered) nestedPeak = std::max(nestedPeak, std::abs(sample));
    assert(nestedPeak > 0.03f && nestedPeak < 0.18f);
    float nestedError = 0.0f;
    for (std::size_t i = 960; i < nestedRendered.size(); ++i)
        nestedError = std::max(nestedError, std::abs(nestedRendered[i] - rendered[i] * 0.5f));
    assert(nestedError < 0.0001f);
    assert(nestedVoice.Stop());

    // A four-level hierarchy must apply every bus DSP exactly once.
    assert(engine.CreateBus({"DeepBaseline", "Master", 1.0f}) != 0);
    AudioPlaybackOptions deepBaselineOptions; deepBaselineOptions.bus = "DeepBaseline"; deepBaselineOptions.looping = true;
    auto deepBaselineVoice = engine.PlayFile(fixture, deepBaselineOptions); assert(static_cast<bool>(deepBaselineVoice));
    std::array<float, 4096> deepBaselinePcm{};
    assert(engine.ReadPcmFrames(deepBaselinePcm.data(), 2048, framesRead)); assert(framesRead == 2048);
    assert(deepBaselineVoice.Stop());
    assert(engine.CreateBus({"DeepA", "Master", 1.0f}) != 0);
    assert(engine.CreateBus({"DeepB", "DeepA", 1.0f}) != 0);
    assert(engine.CreateBus({"DeepC", "DeepB", 1.0f}) != 0);
    assert(engine.CreateBus({"DeepD", "DeepC", 1.0f}) != 0);
    assert(engine.SetBusDspGain("DeepA", 0.5f));
    assert(engine.SetBusDspGain("DeepB", 0.5f));
    assert(engine.SetBusDspGain("DeepC", 0.5f));
    assert(engine.SetBusDspGain("DeepD", 0.5f));
    AudioPlaybackOptions deepOptions; deepOptions.bus = "DeepD"; deepOptions.looping = true;
    auto deepVoice = engine.PlayFile(fixture, deepOptions); assert(static_cast<bool>(deepVoice));
    std::array<float, 4096> deepPcm{};
    assert(engine.ReadPcmFrames(deepPcm.data(), 2048, framesRead)); assert(framesRead == 2048);
    float deepError = 0.0f;
    for (std::size_t i = 0; i < deepPcm.size(); ++i)
        deepError = std::max(deepError, std::abs(deepPcm[i] - deepBaselinePcm[i] * 0.0625f));
    assert(deepError < 0.0001f);
    assert(deepVoice.Stop());

    // Sibling buses must process independently before their signals are summed.
    assert(engine.CreateBus({"MultiParent", "Master", 1.0f}) != 0);
    assert(engine.CreateBus({"MultiLeft", "MultiParent", 1.0f}) != 0);
    assert(engine.CreateBus({"MultiRight", "MultiParent", 1.0f}) != 0);
    assert(engine.SetBusDspGain("MultiLeft", 0.25f));
    assert(engine.SetBusDspGain("MultiRight", 0.75f));
    AudioPlaybackOptions multiLeftOptions; multiLeftOptions.bus = "MultiLeft"; multiLeftOptions.looping = true;
    AudioPlaybackOptions multiRightOptions; multiRightOptions.bus = "MultiRight"; multiRightOptions.looping = true;
    auto multiLeftVoice = engine.PlayFile(fixture, multiLeftOptions);
    auto multiRightVoice = engine.PlayFile(fixture, multiRightOptions);
    assert(static_cast<bool>(multiLeftVoice) && static_cast<bool>(multiRightVoice));
    std::array<float, 4096> multiPcm{};
    assert(engine.ReadPcmFrames(multiPcm.data(), 2048, framesRead)); assert(framesRead == 2048);
    float multiError = 0.0f;
    for (std::size_t i = 0; i < multiPcm.size(); ++i)
        multiError = std::max(multiError, std::abs(multiPcm[i] - deepBaselinePcm[i]));
    assert(multiError < 0.0001f);
    assert(multiLeftVoice.Stop()); assert(multiRightVoice.Stop());

    // Non-commutative DSP stages on different bus levels must produce different
    // PCM when their hierarchy order is reversed (EQ -> compressor vs compressor -> EQ).
    assert(engine.CreateBus({"OrderParentEqThenComp", "Master", 1.0f}) != 0);
    assert(engine.CreateBus({"OrderChildEqThenComp", "OrderParentEqThenComp", 1.0f}) != 0);
    assert(engine.CreateBus({"OrderParentCompThenEq", "Master", 1.0f}) != 0);
    assert(engine.CreateBus({"OrderChildCompThenEq", "OrderParentCompThenEq", 1.0f}) != 0);
    AudioDspChain::EffectConfig orderEq;
    orderEq.type = AudioDspChain::EffectType::ParametricEq;
    orderEq.frequencyHz = 440.0f; orderEq.gainDb = 12.0f; orderEq.q = 1.0f;
    AudioDspChain::EffectConfig orderCompressor;
    orderCompressor.type = AudioDspChain::EffectType::Compressor;
    orderCompressor.thresholdDb = -18.0f; orderCompressor.ratio = 8.0f;
    orderCompressor.attackSeconds = 0.001f; orderCompressor.releaseSeconds = 0.05f;
    std::size_t orderIndex = 0;
    assert(engine.AddBusDspEffect("OrderChildEqThenComp", orderEq, orderIndex));
    assert(engine.AddBusDspEffect("OrderParentEqThenComp", orderCompressor, orderIndex));
    assert(engine.AddBusDspEffect("OrderChildCompThenEq", orderCompressor, orderIndex));
    assert(engine.AddBusDspEffect("OrderParentCompThenEq", orderEq, orderIndex));
    AudioPlaybackOptions eqThenCompOptions; eqThenCompOptions.bus = "OrderChildEqThenComp"; eqThenCompOptions.looping = true;
    auto eqThenCompVoice = engine.PlayFile(fixture, eqThenCompOptions); assert(static_cast<bool>(eqThenCompVoice));
    std::array<float, 4096> eqThenCompPcm{};
    assert(engine.ReadPcmFrames(eqThenCompPcm.data(), 2048, framesRead)); assert(framesRead == 2048);
    assert(eqThenCompVoice.Stop());
    AudioPlaybackOptions compThenEqOptions; compThenEqOptions.bus = "OrderChildCompThenEq"; compThenEqOptions.looping = true;
    auto compThenEqVoice = engine.PlayFile(fixture, compThenEqOptions); assert(static_cast<bool>(compThenEqVoice));
    std::array<float, 4096> compThenEqPcm{};
    assert(engine.ReadPcmFrames(compThenEqPcm.data(), 2048, framesRead)); assert(framesRead == 2048);
    float orderDifference = 0.0f;
    for (std::size_t i = 0; i < compThenEqPcm.size(); ++i)
        orderDifference = std::max(orderDifference, std::abs(compThenEqPcm[i] - eqThenCompPcm[i]));
    assert(orderDifference > 0.001f);
    assert(compThenEqVoice.Stop());

    // The Master DSP node is mandatory too: changing its gain must change PCM
    // from a child bus at the engine endpoint, after the parent bus has mixed it.
    assert(engine.SetBusDspGain("Master", 0.5f));
    auto masterGainVoice = engine.PlayFile(fixture, unityOptions);
    assert(static_cast<bool>(masterGainVoice));
    std::array<float, 4096> masterGainPcm{};
    assert(engine.ReadPcmFrames(masterGainPcm.data(), 2048, framesRead)); assert(framesRead == 2048);
    float masterGainError = 0.0f;
    for (std::size_t i = 960; i < masterGainPcm.size(); ++i)
        masterGainError = std::max(masterGainError, std::abs(masterGainPcm[i] - rendered[i] * 0.5f));
    assert(masterGainError < 0.0001f);
    assert(masterGainVoice.Stop());
    assert(engine.SetBusDspGain("Master", 1.0f));

    // Verify that an enabled effect changes the actual no-device graph endpoint.
    assert(engine.CreateBus({"EffectTest", "Master", 1.0f}) != 0);
    auto drainTransition = [&]() {
        assert(engine.ReadPcmFrames(rendered.data(), 2048, framesRead));
        assert(framesRead == 2048);
    };
    AudioDspChain::EffectConfig liveEq;
    liveEq.type = AudioDspChain::EffectType::ParametricEq;
    liveEq.frequencyHz = 440.0f; liveEq.gainDb = 12.0f; liveEq.q = 1.0f;
    std::size_t liveEqIndex = 99;
    assert(engine.AddBusDspEffect("EffectTest", liveEq, liveEqIndex));
    assert(!engine.SetBusDspEffectEnabled("EffectTest", liveEqIndex, false));
    drainTransition();
    assert(liveEqIndex == 0 && engine.GetBusDspEffectCount("EffectTest") == 1);
    AudioDspChain::EffectConfig liveCompressor;
    liveCompressor.type = AudioDspChain::EffectType::Compressor;
    std::size_t compressorIndex = 99;
    assert(engine.AddBusDspEffect("EffectTest", liveCompressor, compressorIndex));
    drainTransition();
    assert(compressorIndex == 1 && engine.GetBusDspEffectCount("EffectTest") == 2);
    assert(engine.MoveBusDspEffect("EffectTest", 1, 0));
    drainTransition();
    assert(engine.MoveBusDspEffect("EffectTest", 0, 1));
    drainTransition();
    liveEq.gainDb = 12.0f;
    assert(engine.SetBusDspEffect("EffectTest", liveEqIndex, liveEq));
    drainTransition();
    assert(engine.RemoveBusDspEffect("EffectTest", compressorIndex));
    drainTransition();
    assert(engine.GetBusDspEffectCount("EffectTest") == 1);
    assert(engine.SetBusDspEffectEnabled("EffectTest", liveEqIndex, false));
    drainTransition();
    AudioPlaybackOptions effectOptions; effectOptions.bus = "EffectTest"; effectOptions.looping = true;
    auto bypassVoice = engine.PlayFile(fixture, effectOptions); assert(static_cast<bool>(bypassVoice));
    std::array<float, 4096> bypassPcm{};
    assert(engine.ReadPcmFrames(bypassPcm.data(), 2048, framesRead)); assert(framesRead == 2048);
    assert(bypassVoice.Stop());
    assert(engine.SetBusDspEffectEnabled("EffectTest", liveEqIndex, true));
    drainTransition();
    auto enabledVoice = engine.PlayFile(fixture, effectOptions); assert(static_cast<bool>(enabledVoice));
    std::array<float, 4096> enabledPcm{};
    gTrackedAllocations.store(0, std::memory_order_relaxed);
    gTrackedDeallocations.store(0, std::memory_order_relaxed);
    gTrackHeapOperations.store(true, std::memory_order_release);
    GPlatform::Audio::Testing::BeginMiniaudioAllocatorTracking();
    const bool trackedDspRead = engine.ReadPcmFrames(enabledPcm.data(), 2048, framesRead);
    GPlatform::Audio::Testing::EndMiniaudioAllocatorTracking();
    gTrackHeapOperations.store(false, std::memory_order_release);
    assert(trackedDspRead && framesRead == 2048);
    assert(gTrackedAllocations.load(std::memory_order_relaxed) == 0);
    assert(gTrackedDeallocations.load(std::memory_order_relaxed) == 0);
    assert(GPlatform::Audio::Testing::MiniaudioAllocationCount() == 0);
    assert(GPlatform::Audio::Testing::MiniaudioReallocationCount() == 0);
    assert(GPlatform::Audio::Testing::MiniaudioDeallocationCount() == 0);
    float liveEffectDifference = 0.0f;
    for (std::size_t i = 0; i < enabledPcm.size(); ++i)
        liveEffectDifference = std::max(liveEffectDifference, std::abs(enabledPcm[i] - bypassPcm[i]));
    assert(liveEffectDifference > 0.02f);
    const auto liveDspStats = engine.GetBusDspProcessingStats("EffectTest");
    assert(liveDspStats.processedFrames >= 2048 && liveDspStats.processedBuffers > 0);
    assert(liveDspStats.nonFiniteSamplesDetected == 0);
    const auto runtimeStats = engine.GetBusDspRuntimeStats("EffectTest");
    const auto masterRuntimeStats = engine.GetBusDspRuntimeStats("Master");
    assert(masterRuntimeStats.gainRampFrames > 0);
    assert(runtimeStats.callbackFrames >= 2048);
    assert(runtimeStats.chainPublications >= 2);
    assert(runtimeStats.chainsRetired >= runtimeStats.chainPublications);
    assert(runtimeStats.chainsReclaimed > 0);
    assert(runtimeStats.retirementBackpressure > 0);
    assert(runtimeStats.crossfadeFrames > 0);
    assert(runtimeStats.activeReaders == 0 && runtimeStats.maxActiveReaders > 0);
    assert(!runtimeStats.transitionActive && runtimeStats.retiredChainsPending <= 1);
    assert(runtimeStats.chainsCreated > 0 && runtimeStats.chainsCreated >= runtimeStats.chainsDestroyed);
    assert(runtimeStats.effectSlotsCreated > 0 && runtimeStats.effectSlotsCreated >= runtimeStats.effectSlotsDestroyed);
    assert(runtimeStats.averageCallbackNanoseconds > 0.0);
    assert(runtimeStats.dspProcessingNanoseconds > 0 && runtimeStats.maxDspProcessingNanoseconds > 0);
    assert(runtimeStats.averageDspProcessingNanoseconds > 0.0 && runtimeStats.estimatedDspCpuLoad > 0.0);
    assert(enabledVoice.Stop());
    assert(engine.RemoveBusDspEffect("EffectTest", liveEqIndex));
    assert(engine.GetBusDspEffectCount("EffectTest") == 0);
    assert(!engine.RemoveBusDspEffect("EffectTest", 0));

    // The graph must also process caller-selected frame counts that are not the
    // engine's preferred processing quantum.
    std::array<float, 1024> variableBlocks{};
    assert(engine.ReadPcmFrames(variableBlocks.data(), 127, framesRead)); assert(framesRead == 127);
    assert(engine.ReadPcmFrames(variableBlocks.data(), 509, framesRead)); assert(framesRead == 509);

    // Internal engine PCM is fixed at 48 kHz and requires an explicit matching layout.
    AudioEngine invalidRateEngine;
    AudioEngineConfig invalidRateConfig; invalidRateConfig.noDevice = true;
    invalidRateConfig.sampleRate = 44100;
    assert(!invalidRateEngine.Initialize(invalidRateConfig));

    AudioEngine invalidLayoutEngine;
    AudioEngineConfig invalidLayoutConfig; invalidLayoutConfig.noDevice = true;
    invalidLayoutConfig.channels = 6;
    assert(!invalidLayoutEngine.Initialize(invalidLayoutConfig));

    // Verify the node's channel configuration follows a multichannel engine.
    AudioEngine surroundEngine;
    AudioEngineConfig surroundConfig; surroundConfig.noDevice = true; surroundConfig.channels = 6;
    assert(surroundEngine.Initialize(surroundConfig));
    assert(surroundEngine.CreateBus({"Surround", "Master", 1.0f}) != 0);
    assert(surroundEngine.SetBusDspGain("Surround", 0.75f));
    AudioPlaybackOptions surroundOptions; surroundOptions.bus = "Surround"; surroundOptions.looping = true;
    auto surroundVoice = surroundEngine.PlayFile(fixture, surroundOptions); assert(static_cast<bool>(surroundVoice));
    std::array<float, 384> surroundPcm{};
    assert(surroundEngine.ReadPcmFrames(surroundPcm.data(), 64, framesRead)); assert(framesRead == 64);
    float surroundPeak = 0.0f;
    for (float sample : surroundPcm) surroundPeak = std::max(surroundPeak, std::abs(sample));
    assert(surroundPeak > 0.01f && surroundPeak < 0.5f);
    surroundEngine.Shutdown(); assert(!surroundEngine.IsInitialized()); assert(!static_cast<bool>(surroundVoice));

    // Pool capacity includes Master; exhaustion rejects new buses deterministically.
    AudioEngine constrainedEngine;
    AudioEngineConfig constrainedConfig; constrainedConfig.noDevice = true; constrainedConfig.maxBuses = 2;
    assert(constrainedEngine.Initialize(constrainedConfig));
    assert(constrainedEngine.CreateBus({"OnlyChild", "Master", 1.0f}) != 0);
    assert(constrainedEngine.CreateBus({"PoolExhausted", "Master", 1.0f}) == 0);
    constrainedEngine.Shutdown();
    constrainedConfig.maxBuses = 1;
    assert(constrainedEngine.Initialize(constrainedConfig));
    assert(constrainedEngine.CreateBus({"NoCapacity", "Master", 1.0f}) == 0);
    constrainedEngine.Shutdown();

    assert(engine.SetMasterVolume(0.75f));
    assert(engine.SetListener({0, 0, 0}, {0, 0, -1}, {0, 1, 0}));
    auto invalidBusOptions = options; invalidBusOptions.bus = "Missing";
    assert(!static_cast<bool>(engine.PlayFile(fixture, invalidBusOptions)));
    auto invalid = engine.PlayFile(fixture.string() + ".missing"); assert(!static_cast<bool>(invalid));
    assert(engine.SubmitBusDspGainCommand(musicCommandHandle, 0.9f) == AudioCommandSubmissionResult::Accepted);
    const auto lifetimeBeforeEngineShutdown = AudioDspChain::GetLifetimeStats();
    engine.Shutdown(); assert(!engine.IsInitialized()); assert(!static_cast<bool>(voice));
    const auto lifetimeAfterEngineShutdown = AudioDspChain::GetLifetimeStats();
    assert(lifetimeAfterEngineShutdown.chainsDestroyed > lifetimeBeforeEngineShutdown.chainsDestroyed);
    const auto shutdownCommandStats = engine.GetCommandQueueStats();
    assert(shutdownCommandStats.cancelledOnShutdown == 1 && shutdownCommandStats.approximateDepth == 0);
    assert(engine.Initialize(config));
    assert(engine.SubmitBusDspGainCommand(staleMasterHandle, 0.5f) == AudioCommandSubmissionResult::InvalidTarget);
    engine.Shutdown(); assert(!static_cast<bool>(renderVoice)); assert(!static_cast<bool>(unityVoice)); assert(!static_cast<bool>(nestedVoice)); assert(!static_cast<bool>(bypassVoice)); assert(!static_cast<bool>(enabledVoice));
    // Opt-in hardware integration stress. Set GPLATFORM_AUDIO_REAL_DEVICE_STRESS=1
    // on a Windows machine with a working output device to exercise callback/DSP
    // replacement concurrency and repeated device lifecycle transitions.
    if (const char* liveStress = std::getenv("GPLATFORM_AUDIO_REAL_DEVICE_STRESS");
        liveStress != nullptr && liveStress[0] == '1') {
        for (int lifecycle = 0; lifecycle < 3; ++lifecycle) {
            AudioEngine liveEngine;
            AudioEngineConfig liveConfig;
            liveConfig.noDevice = false;
            liveConfig.sampleRate = 48000;
            liveConfig.channels = 2;
            liveConfig.commandQueueCapacity = 2;
            liveConfig.maxCommandsPerCallback = 1;
            assert(liveEngine.Initialize(liveConfig));
            assert(liveEngine.CreateBus({"LiveStress", "Master", 1.0f}) != 0);
            AudioDspChain::EffectConfig liveEffect;
            liveEffect.type = AudioDspChain::EffectType::ParametricEq;
            liveEffect.frequencyHz = 1000.0f;
            liveEffect.gainDb = 0.0f;
            liveEffect.q = 1.0f;
            std::size_t liveEffectIndex = 0;
            assert(liveEngine.AddBusDspEffect("LiveStress", liveEffect, liveEffectIndex));
            AudioPlaybackOptions liveOptions;
            liveOptions.bus = "LiveStress";
            liveOptions.looping = true;
            auto liveVoice = liveEngine.PlayFile(fixture, liveOptions);
            assert(static_cast<bool>(liveVoice));
            const auto liveBusHandle = liveEngine.GetBusCommandHandle("LiveStress");
            assert(liveBusHandle);

            // First isolate command submission/consumption while a real device is
            // active. The global C++ allocator flag observes allocations on all
            // threads; producer threads are held alive until tracking is disabled
            // so their runtime teardown is outside the measurement window.
            std::atomic<bool> startCommandProducers{false};
            std::atomic<bool> allowProducerExit{false};
            std::atomic<unsigned int> producersRemaining{2};
            std::array<std::thread, 2> liveCommandProducers;
            for (std::uint32_t producer = 0; producer < liveCommandProducers.size(); ++producer) {
                liveCommandProducers[producer] = std::thread([&, producer] {
                    while (!startCommandProducers.load(std::memory_order_acquire))
                        std::this_thread::yield();
                    for (unsigned int i = 0; i < 1000; ++i) {
                        for (;;) {
                            const auto result = liveEngine.SubmitBusDspGainCommand(
                                liveBusHandle, ((i + producer) & 1u) ? 0.75f : 0.5f);
                            if (result == AudioCommandSubmissionResult::Accepted) break;
                            assert(result == AudioCommandSubmissionResult::QueueFull ||
                                result == AudioCommandSubmissionResult::QueueContended);
                            std::this_thread::yield();
                        }
                    }
                    producersRemaining.fetch_sub(1, std::memory_order_release);
                    while (!allowProducerExit.load(std::memory_order_acquire))
                        std::this_thread::yield();
                });
            }
            gTrackedAllocations.store(0, std::memory_order_relaxed);
            gTrackedDeallocations.store(0, std::memory_order_relaxed);
            gTrackHeapOperations.store(true, std::memory_order_release);
            GPlatform::Audio::Testing::BeginMiniaudioAllocatorTracking();
            startCommandProducers.store(true, std::memory_order_release);
            unsigned int liveDrainAttempts = 0;
            while (producersRemaining.load(std::memory_order_acquire) != 0 ||
                liveEngine.GetCommandQueueStats().approximateDepth != 0) {
                assert(liveDrainAttempts++ < 100000);
                std::this_thread::yield();
            }
            gTrackHeapOperations.store(false, std::memory_order_release);
            GPlatform::Audio::Testing::EndMiniaudioAllocatorTracking();
            allowProducerExit.store(true, std::memory_order_release);
            for (auto& producer : liveCommandProducers) producer.join();
            const auto liveCommandStats = liveEngine.GetCommandQueueStats();
            assert(liveCommandStats.submitted == 2000 && liveCommandStats.executed == 2000);
            assert(liveCommandStats.queueFull > 0);
            assert(gTrackedAllocations.load(std::memory_order_relaxed) == 0);
            assert(gTrackedDeallocations.load(std::memory_order_relaxed) == 0);
            assert(GPlatform::Audio::Testing::MiniaudioAllocationCount() == 0);
            assert(GPlatform::Audio::Testing::MiniaudioReallocationCount() == 0);
            assert(GPlatform::Audio::Testing::MiniaudioDeallocationCount() == 0);

            // DSP chain replacement remains a control-thread preparation operation.
            // Measure miniaudio's own allocator hooks separately; C++ allocations
            // here are expected because replacement chains are built off-callback.
            GPlatform::Audio::Testing::BeginMiniaudioAllocatorTracking();
            for (int replacement = 0; replacement < 2000; ++replacement) {
                liveEffect.gainDb = (replacement & 1) ? 6.0f : -6.0f;
                // A full bounded retirement set rejects publication without
                // disturbing the currently published chain. Retry on this
                // control thread, never from the audio callback.
                unsigned int attempts = 0;
                while (!liveEngine.SetBusDspEffect("LiveStress", liveEffectIndex, liveEffect))
                    assert(attempts++ < 100000);
                if ((replacement % 64) == 0) {
                    attempts = 0;
                    while (!liveEngine.SetBusDspEffectEnabled("LiveStress", liveEffectIndex,
                        (replacement & 128) == 0))
                        assert(attempts++ < 100000);
                }
            }
            GPlatform::Audio::Testing::EndMiniaudioAllocatorTracking();
            assert(GPlatform::Audio::Testing::MiniaudioAllocationCount() == 0);
            assert(GPlatform::Audio::Testing::MiniaudioReallocationCount() == 0);
            assert(GPlatform::Audio::Testing::MiniaudioDeallocationCount() == 0);
            const auto liveRuntimeStats = liveEngine.GetBusDspRuntimeStats("LiveStress");
            assert(liveRuntimeStats.callbackCount > 0);
            assert(liveRuntimeStats.chainPublications >= 2000);
            assert(liveRuntimeStats.chainsRetired >= liveRuntimeStats.chainPublications);
            assert(liveRuntimeStats.retirementBackpressure > 0);
            assert(liveRuntimeStats.crossfadeFrames > 0);
            assert(liveRuntimeStats.maxActiveReaders > 0);
            const auto liveLifetimeBeforeShutdown = AudioDspChain::GetLifetimeStats();
            assert(liveVoice.Stop());
            liveEngine.Shutdown();
            const auto liveLifetimeAfterShutdown = AudioDspChain::GetLifetimeStats();
            assert(liveLifetimeAfterShutdown.chainsDestroyed > liveLifetimeBeforeShutdown.chainsDestroyed);
            assert(!liveEngine.IsInitialized());
        }
    }

    GPlatform::Runtime::GameRuntime runtime;
    assert(runtime.Initialize());
    assert(runtime.InitializeAudio(config));
    assert(runtime.Audio().IsInitialized());
    runtime.Shutdown();
    assert(!runtime.Audio().IsInitialized());


    // Exercise real PCM processing and verify measurable output changes.
    AudioDspChain dsp(48000, 1);
    AudioDspChain::EffectConfig eq; eq.type = AudioDspChain::EffectType::ParametricEq;
    eq.frequencyHz = 1000.0f; eq.gainDb = 12.0f; eq.q = 1.0f;
    std::size_t eqIndex = 99; assert(dsp.AddEffect(eq, eqIndex)); assert(eqIndex == 0);
    float tone[512]{}; for (std::size_t i = 0; i < 512; ++i) tone[i] = 0.1f * std::sin(2.0f * 3.14159265f * 1000.0f * static_cast<float>(i) / 48000.0f);
    const float inputPeak = 0.1f; dsp.Process(tone, 512);
    float eqPeak = 0.0f; for (float sample : tone) eqPeak = std::max(eqPeak, std::abs(sample));
    assert(eqPeak > inputPeak * 1.2f);
    assert(dsp.SetEnabled(eqIndex, false));
    AudioDspChain::EffectConfig compressor; compressor.type = AudioDspChain::EffectType::Compressor;
    compressor.thresholdDb = -24.0f; compressor.ratio = 8.0f; compressor.attackSeconds = 0.001f;
    std::size_t dspCompressorIndex = 0; assert(dsp.AddEffect(compressor, dspCompressorIndex));
    float loud[4096]; for (float& sample : loud) sample = 0.9f;
    dsp.Process(loud, 4096); assert(std::abs(loud[4095]) < 0.9f);
    AudioDspChain reverb(48000, 1);
    AudioDspChain::EffectConfig reverbConfig; reverbConfig.type = AudioDspChain::EffectType::Reverb;
    reverbConfig.wet = 1.0f; reverbConfig.dry = 0.0f; reverbConfig.decaySeconds = 1.0f;
    std::size_t reverbIndex = 0; assert(reverb.AddEffect(reverbConfig, reverbIndex));
    float impulse[5000]{}; impulse[0] = 1.0f; reverb.Process(impulse, 5000);
    assert(std::abs(impulse[3408]) > 0.001f);
    AudioDspChain unrelatedParameters(48000, 1);
    AudioDspChain::EffectConfig unrelatedConfig; unrelatedConfig.type = AudioDspChain::EffectType::LowPass;
    unrelatedConfig.delaySeconds = std::numeric_limits<float>::max();
    unrelatedConfig.lookaheadSeconds = std::numeric_limits<float>::max();
    unrelatedConfig.rampSeconds = std::numeric_limits<float>::max();
    unrelatedConfig.gainStartDb = std::numeric_limits<float>::max();
    unrelatedConfig.gainEndDb = std::numeric_limits<float>::max();
    unrelatedConfig.decaySeconds = std::numeric_limits<float>::max();
    unrelatedConfig.attackSeconds = std::numeric_limits<float>::max();
    unrelatedConfig.releaseSeconds = std::numeric_limits<float>::max();
    unrelatedConfig.limiterReleaseSeconds = std::numeric_limits<float>::max();
    unrelatedConfig.feedback = std::numeric_limits<float>::max();
    unrelatedConfig.drive = std::numeric_limits<float>::max();
    unrelatedConfig.roomWidth = std::numeric_limits<float>::max();
    std::size_t unrelatedIndex = 0; assert(unrelatedParameters.AddEffect(unrelatedConfig, unrelatedIndex));

    AudioDspChain delay(48000, 1);
    AudioDspChain::EffectConfig delayConfig; delayConfig.type = AudioDspChain::EffectType::Delay;
    delayConfig.delaySeconds = 0.01f; delayConfig.feedback = 0.25f; delayConfig.wet = 0.5f; delayConfig.dry = 0.0f;
    std::size_t delayIndex = 0; assert(delay.AddEffect(delayConfig, delayIndex));
    std::array<float, 2048> delayImpulse{}; delayImpulse[0] = 0.5f;
    delay.Process(delayImpulse.data(), delayImpulse.size());
    assert(std::abs(delayImpulse[480]) > 0.1f);

    AudioDspChain saturation(48000, 1);
    AudioDspChain::EffectConfig saturationConfig; saturationConfig.type = AudioDspChain::EffectType::Saturation;
    saturationConfig.drive = 4.0f; saturationConfig.wet = 1.0f;
    std::size_t saturationIndex = 0; assert(saturation.AddEffect(saturationConfig, saturationIndex));
    std::array<float, 64> saturationSignal{}; saturationSignal.fill(0.2f);
    saturation.Process(saturationSignal.data(), saturationSignal.size());
    assert(saturationSignal[63] < 0.2f && saturationSignal[63] > 0.0f);

    AudioDspChain roomReverb(48000, 2);
    AudioDspChain::EffectConfig roomConfig; roomConfig.type = AudioDspChain::EffectType::RoomReverb;
    roomConfig.wet = 1.0f; roomConfig.dry = 0.0f; roomConfig.decaySeconds = 1.2f; roomConfig.roomWidth = 1.0f;
    std::size_t roomIndex = 0; assert(roomReverb.AddEffect(roomConfig, roomIndex));
    std::array<float, 2400> roomImpulse{}; roomImpulse[0] = 0.5f;
    roomReverb.Process(roomImpulse.data(), 1200);
    assert(std::abs(roomImpulse[912 * 2 + 1]) > 0.001f);

    // A left-only impulse must excite a distinct right-channel reflection
    // pattern, while the late diffuse tail decays relative to the early field.
    AudioDspChain spatialRoom(48000, 2);
    AudioDspChain::EffectConfig spatialRoomConfig;
    spatialRoomConfig.type = AudioDspChain::EffectType::RoomReverb;
    spatialRoomConfig.wet = 1.0f;
    spatialRoomConfig.dry = 0.0f;
    spatialRoomConfig.decaySeconds = 1.2f;
    spatialRoomConfig.roomWidth = 1.0f;
    std::size_t spatialRoomIndex = 0;
    assert(spatialRoom.AddEffect(spatialRoomConfig, spatialRoomIndex));
    constexpr std::size_t spatialRoomFrames = 96000;
    std::vector<float> spatialImpulse(spatialRoomFrames * 2, 0.0f);
    spatialImpulse[0] = 0.8f;
    spatialRoom.Process(spatialImpulse.data(), spatialRoomFrames);
    double spatialLeftEnergy = 0.0, spatialRightEnergy = 0.0;
    double spatialEarlyEnergy = 0.0, spatialLateEnergy = 0.0;
    double spatialChannelDifference = 0.0;
    for (std::size_t frame = 0; frame < spatialRoomFrames; ++frame) {
        const float left = spatialImpulse[frame * 2];
        const float right = spatialImpulse[frame * 2 + 1];
        assert(std::isfinite(left) && std::isfinite(right));
        spatialLeftEnergy += static_cast<double>(left) * left;
        spatialRightEnergy += static_cast<double>(right) * right;
        spatialChannelDifference += std::abs(static_cast<double>(left) - right);
        if (frame < 4800) spatialEarlyEnergy += static_cast<double>(left) * left +
            static_cast<double>(right) * right;
        if (frame >= 48000) spatialLateEnergy += static_cast<double>(left) * left +
            static_cast<double>(right) * right;
    }
    assert(spatialLeftEnergy > 1.0e-5 && spatialRightEnergy > 1.0e-5);
    assert(spatialChannelDifference > 1.0e-3);
    assert(spatialEarlyEnergy > 0.0 && spatialLateEnergy < spatialEarlyEnergy * 0.05);


    AudioDspChain truePeakLimiter(48000, 1);
    AudioDspChain::EffectConfig truePeakConfig; truePeakConfig.type = AudioDspChain::EffectType::Limiter;
    truePeakConfig.ceilingDb = -3.0f; truePeakConfig.lookaheadSeconds = 0.005f;
    std::size_t truePeakIndex = 0; assert(truePeakLimiter.AddEffect(truePeakConfig, truePeakIndex));
    std::vector<float> intersampleTone(8192);
    for (std::size_t i = 0; i < intersampleTone.size(); ++i)
        intersampleTone[i] = 0.9f * std::sin(2.0f * 3.14159265358979323846f * 12000.0f *
            static_cast<float>(i) / 48000.0f + 0.7853981633974483f);
    const float unprocessedTruePeak = AudioDspChain::MeasureTruePeak(intersampleTone.data(), intersampleTone.size(), 1, 0);
    assert(unprocessedTruePeak > 0.9f);
    truePeakLimiter.Process(intersampleTone.data(), intersampleTone.size());
    float truePeakLimitedSamplePeak = 0.0f;
    for (std::size_t i = 512; i < intersampleTone.size(); ++i)
        truePeakLimitedSamplePeak = std::max(truePeakLimitedSamplePeak, std::abs(intersampleTone[i]));
    assert(truePeakLimitedSamplePeak < 0.71f);
    const float limitedTruePeak = AudioDspChain::MeasureTruePeak(intersampleTone.data(), intersampleTone.size(), 1, 0);
    assert(limitedTruePeak <= 0.72f);
    assert(truePeakLimiter.GetProcessingStats().truePeakOvershootsDetected > 0);

    AudioDspChain gainRamp(48000, 1);
    AudioDspChain::EffectConfig gainRampConfig; gainRampConfig.type = AudioDspChain::EffectType::GainRamp;
    gainRampConfig.gainStartDb = 0.0f; gainRampConfig.gainEndDb = -12.0f; gainRampConfig.rampSeconds = 0.01f;
    std::size_t gainRampIndex = 0; assert(gainRamp.AddEffect(gainRampConfig, gainRampIndex));
    std::array<float, 480> gainRampSignal{}; gainRampSignal.fill(0.5f);
    gainRamp.Process(gainRampSignal.data(), gainRampSignal.size());
    assert(gainRampSignal.front() > 0.49f && gainRampSignal.front() < 0.51f);
    assert(gainRampSignal.back() > 0.12f && gainRampSignal.back() < 0.14f);

    AudioDspChain limiter(48000, 1);
    AudioDspChain::EffectConfig limiterConfig; limiterConfig.type = AudioDspChain::EffectType::Limiter;
    limiterConfig.ceilingDb = -6.0f; limiterConfig.lookaheadSeconds = 0.002f;
    std::size_t limiterIndex = 0; assert(limiter.AddEffect(limiterConfig, limiterIndex));
    float transient[256]{}; transient[0] = 0.95f; limiter.Process(transient, 256);
    assert(std::abs(transient[102]) > 0.0f);
    assert(AudioDspChain::MeasureTruePeak(transient, 256, 1, 0) <= 0.51f);
    assert(limiter.MoveEffect(0, 0)); assert(limiter.RemoveEffect(0));

    std::error_code ignored; std::filesystem::remove(fixture, ignored);
    return 0;
}
