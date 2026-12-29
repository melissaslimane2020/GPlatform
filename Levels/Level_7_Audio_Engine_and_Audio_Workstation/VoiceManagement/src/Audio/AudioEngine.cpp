#include "GPlatform/Audio/AudioHeapInstrumentation.hpp"
#include "GPlatform/Audio/AudioVoicePriorityPolicy.hpp"
#include "GPlatform/AudioDSP/AudioPcmFormat.hpp"
#include "GPlatform/Audio/AudioCommandQueue.hpp"
#include "GPlatform/Audio/Detail/AudioIdentity.hpp"
#include <atomic>
#include <condition_variable>
#include <cstdlib>
#include <iterator>

namespace GPlatform::Audio::Testing {
namespace {
std::atomic<bool> g_trackMiniaudioAllocators{false};
std::atomic<std::uint64_t> g_miniaudioAllocations{0};
std::atomic<std::uint64_t> g_miniaudioReallocations{0};
std::atomic<std::uint64_t> g_miniaudioDeallocations{0};
}
void BeginMiniaudioAllocatorTracking() noexcept {
    g_miniaudioAllocations.store(0, std::memory_order_relaxed);
    g_miniaudioReallocations.store(0, std::memory_order_relaxed);
    g_miniaudioDeallocations.store(0, std::memory_order_relaxed);
    g_trackMiniaudioAllocators.store(true, std::memory_order_release);
}
void EndMiniaudioAllocatorTracking() noexcept {
    g_trackMiniaudioAllocators.store(false, std::memory_order_release);
}
std::uint64_t MiniaudioAllocationCount() noexcept { return g_miniaudioAllocations.load(std::memory_order_relaxed); }
std::uint64_t MiniaudioReallocationCount() noexcept { return g_miniaudioReallocations.load(std::memory_order_relaxed); }
std::uint64_t MiniaudioDeallocationCount() noexcept { return g_miniaudioDeallocations.load(std::memory_order_relaxed); }
void* MiniaudioTrackedMalloc(std::size_t size) noexcept {
    if (g_trackMiniaudioAllocators.load(std::memory_order_relaxed)) g_miniaudioAllocations.fetch_add(1, std::memory_order_relaxed);
    return std::malloc(size);
}
void* MiniaudioTrackedRealloc(void* pointer, std::size_t size) noexcept {
    if (g_trackMiniaudioAllocators.load(std::memory_order_relaxed)) g_miniaudioReallocations.fetch_add(1, std::memory_order_relaxed);
    return std::realloc(pointer, size);
}
void MiniaudioTrackedFree(void* pointer) noexcept {
    if (g_trackMiniaudioAllocators.load(std::memory_order_relaxed) && pointer != nullptr) g_miniaudioDeallocations.fetch_add(1, std::memory_order_relaxed);
    std::free(pointer);
}
} // namespace GPlatform::Audio::Testing

#ifndef MA_MALLOC
#define MA_MALLOC(sz) ::GPlatform::Audio::Testing::MiniaudioTrackedMalloc(sz)
#endif
#ifndef MA_REALLOC
#define MA_REALLOC(p, sz) ::GPlatform::Audio::Testing::MiniaudioTrackedRealloc(p, sz)
#endif
#ifndef MA_FREE
#define MA_FREE(p) ::GPlatform::Audio::Testing::MiniaudioTrackedFree(p)
#endif

#define MINIAUDIO_IMPLEMENTATION
#include <miniaudio.h>
#include "GPlatform/Audio/AudioEngine.hpp"
#include "GPlatform/AudioDSP/AudioDspChain.hpp"
#include "GPlatform/Audio/FixedMemoryPool.hpp"
#include <algorithm>
#include <atomic>
#include <cstring>
#include <cmath>
#include <system_error>
#include <mutex>
#include <vector>
#include <unordered_map>
#include <unordered_set>
#include <thread>
#include <chrono>
#include <limits>
#include <fstream>
#include <iomanip>
namespace GPlatform::Audio::Detail {
struct AudioEngineState;
static void DestroyOutputDevice(AudioEngineState& state) noexcept;
enum class AudioCommandType : std::uint8_t { SetBusDspGain, SetBusDspEnabled };
struct AudioCommand {
    AudioCommandType type;
    std::uint32_t targetSlot;
    std::uint32_t targetId;
    std::uint64_t targetGeneration;
    float value;
};
static_assert(std::is_trivial_v<AudioCommand>);
struct QueuedAudioVoiceCommand {
    AudioVoiceCommand command{};
    std::uint64_t sequence = 0;
};
static_assert(std::is_trivially_copyable_v<QueuedAudioVoiceCommand>);
static_assert(std::is_standard_layout_v<AudioCommand>);
static_assert(std::is_trivially_copyable_v<AudioCommand>);
static void ProcessAudioCommands(AudioEngineState* state) noexcept;
struct AudioDspTransition {
    AudioDspChain* previous = nullptr;
    AudioDspChain* current = nullptr;
    std::uint32_t totalFrames = 0;
    std::uint32_t remainingFrames = 0;
};
struct AudioBusDspNode {
    ma_node_base base{};
    std::atomic<AudioDspChain*> chain{nullptr};
    AudioDspTransition transitionState{};
    std::atomic<AudioDspTransition*> transition{nullptr};
    std::atomic<std::uint32_t> activeReaders{0};
    std::atomic<float> gainTarget{1.0f};
    float gainCurrent = 1.0f;
    float gainObservedTarget = 1.0f;
    float gainRampStep = 0.0f;
    std::uint32_t gainRampRemaining = 0;
    std::uint32_t gainRampFrames = 480;
    std::atomic<std::uint64_t> callbackCount{0}, callbackFrames{0}, callbackNanoseconds{0}, maxCallbackNanoseconds{0};
    std::atomic<std::uint64_t> dspProcessingNanoseconds{0}, maxDspProcessingNanoseconds{0};
    std::atomic<std::uint64_t> chainPublications{0}, chainsRetired{0}, chainsReclaimed{0}, retirementBackpressure{0};
    std::atomic<std::uint64_t> crossfadeFrames{0}, gainRampFramesProcessed{0};
    AudioQualityDiagnostics qualityDiagnostics;
    std::atomic<std::uint32_t> maxActiveReaders{0};
    std::uint32_t sampleRate = 48000;
    std::atomic<bool> processingEnabled{true};
    AudioEngineState* commandOwner = nullptr;
    std::uint32_t commandSlot = 0;
    std::uint64_t commandGeneration = 0;
    bool consumesCommands = false;
    float* scratchBuffer = nullptr;
    bool initialized = false;
};
struct AudioTimelineSourceNode
{
    ma_node_base base{};
    std::atomic<AudioPcmCallback> callback{nullptr};
    std::atomic<void*> context{nullptr};
    // High bit closes callback admission; low bits count readers. This single
    // atomic closes the "reader starts after zero was observed" reclamation race.
    static constexpr std::uint32_t CallbackReadersClosed = std::uint32_t{1} << 31;
    static constexpr std::uint32_t CallbackReaderCountMask = ~CallbackReadersClosed;
    std::atomic<std::uint32_t> callbackAccess{0};
    AudioFrameClock mixClock{};
    std::vector<float> ringBuffer;
    std::uint64_t ringCapacityFrames = 0;
    std::uint32_t ringChannels = 0;
    std::atomic<std::uint64_t> ringReadFrame{0}, ringWriteFrame{0};
    std::atomic<bool> clearRequested{false};
    std::atomic<std::uint64_t> framesWritten{0}, framesConsumed{0};
    std::atomic<std::uint64_t> underflowEvents{0}, underflowFrames{0};
    std::atomic<std::uint64_t> producerContentionEvents{0};
    std::atomic<std::uint64_t> overflowEvents{0}, overflowFrames{0};
    std::atomic<std::uint64_t> peakOccupancyFrames{0};
    AudioQualityDiagnostics stutterDiagnostics;
    std::uint32_t sampleRate = 48000;
    bool initialized = false;
};
static_assert(std::atomic<AudioPcmCallback>::is_always_lock_free);
static_assert(std::atomic<void*>::is_always_lock_free);
static_assert(std::atomic<std::uint32_t>::is_always_lock_free);
// The frame clock is advanced on the real-time render path. Reject targets
// where 64-bit atomic operations could fall back to an internal blocking lock.
static_assert(std::atomic<std::uint64_t>::is_always_lock_free,
    "The real-time audio frame clock requires lock-free 64-bit atomics.");

// Callback admission and reader ownership are one atomic state. A plain reader
// counter is insufficient: a control thread can observe zero just before a new
// callback increments it, then destroy the callback context while it is in use.
static bool TryEnterTimelineSourceCallback(AudioTimelineSourceNode& source) noexcept
{
    auto access = source.callbackAccess.load(std::memory_order_acquire);
    for (;;) {
        if ((access & AudioTimelineSourceNode::CallbackReadersClosed) != 0)
            return false;
        if ((access & AudioTimelineSourceNode::CallbackReaderCountMask) ==
            AudioTimelineSourceNode::CallbackReaderCountMask)
            return false;
        if (source.callbackAccess.compare_exchange_weak(
                access, access + 1, std::memory_order_acq_rel, std::memory_order_acquire))
            return true;
    }
}

static void LeaveTimelineSourceCallback(AudioTimelineSourceNode& source) noexcept
{
    source.callbackAccess.fetch_sub(1, std::memory_order_release);
}

// Control-thread only. Once closed, no later callback can acquire the context;
// readers admitted before closure remain counted until their last access ends.
static void CloseTimelineSourceCallbacks(AudioTimelineSourceNode& source) noexcept
{
    source.callbackAccess.fetch_or(
        AudioTimelineSourceNode::CallbackReadersClosed, std::memory_order_acq_rel);
    while ((source.callbackAccess.load(std::memory_order_acquire) &
            AudioTimelineSourceNode::CallbackReaderCountMask) != 0)
        std::this_thread::yield();
}

static void OpenTimelineSourceCallbacks(AudioTimelineSourceNode& source) noexcept
{
    source.callbackAccess.store(0, std::memory_order_release);
}

static void AudioTimelineSourceProcess(ma_node* node, const float**, ma_uint32* inputFrames,
    float** output, ma_uint32* outputFrames) noexcept
{
    auto* source = reinterpret_cast<AudioTimelineSourceNode*>(node);
    if (output == nullptr || output[0] == nullptr || outputFrames == nullptr) return;
    const ma_uint32 channels = ma_node_get_output_channels(node, 0);
    const ma_uint32 frames = *outputFrames;
    if (!TryEnterTimelineSourceCallback(*source)) {
        std::memset(output[0], 0, static_cast<std::size_t>(frames) * channels * sizeof(float));
        if (inputFrames != nullptr) *inputFrames = 0;
        *outputFrames = frames;
        return;
    }
    const auto callbackStart = std::chrono::steady_clock::now();
    std::uint64_t firstMixFrame = 0;
    const bool mixClockAvailable = source->mixClock.TryAdvance(frames, firstMixFrame);
    const auto callback = source->callback.load(std::memory_order_acquire);
    void* context = callback != nullptr ? source->context.load(std::memory_order_acquire) : nullptr;
    if (callback != nullptr && context != nullptr) {
        // Never invoke a timestamped producer with a wrapped or ambiguous frame.
        // The stream remains structurally valid and emits silence after exhaustion.
        if (mixClockAvailable)
            callback(context, output[0], frames, channels, source->sampleRate, firstMixFrame);
        else
            std::memset(output[0], 0, static_cast<std::size_t>(frames) * channels * sizeof(float));
    } else if (source->ringCapacityFrames != 0 && source->ringChannels == channels) {
        if (source->clearRequested.exchange(false, std::memory_order_acq_rel)) {
            const std::uint64_t latestWrite = source->ringWriteFrame.load(std::memory_order_acquire);
            source->ringReadFrame.store(latestWrite, std::memory_order_release);
        }
        const std::uint64_t readFrame = source->ringReadFrame.load(std::memory_order_relaxed);
        const std::uint64_t writeFrame = source->ringWriteFrame.load(std::memory_order_acquire);
        const std::uint64_t available = writeFrame >= readFrame
            ? (std::min<std::uint64_t>)(writeFrame - readFrame, source->ringCapacityFrames) : 0;
        const std::uint64_t consumed = (std::min<std::uint64_t>)(available, frames);
        const std::size_t firstFrames = static_cast<std::size_t>(
            (std::min<std::uint64_t>)(consumed, source->ringCapacityFrames -
                (readFrame % source->ringCapacityFrames)));
        const std::size_t secondFrames = static_cast<std::size_t>(consumed) - firstFrames;
        const std::size_t channelCount = channels;
        if (firstFrames != 0)
            std::memcpy(output[0], source->ringBuffer.data() +
                static_cast<std::size_t>(readFrame % source->ringCapacityFrames) * channelCount,
                firstFrames * channelCount * sizeof(float));
        if (secondFrames != 0)
            std::memcpy(output[0] + firstFrames * channelCount, source->ringBuffer.data(),
                secondFrames * channelCount * sizeof(float));
        if (consumed < frames)
            std::memset(output[0] + static_cast<std::size_t>(consumed) * channelCount, 0,
                (static_cast<std::size_t>(frames) - static_cast<std::size_t>(consumed)) *
                    channelCount * sizeof(float));
        source->ringReadFrame.store(readFrame + consumed, std::memory_order_release);
        source->framesConsumed.fetch_add(consumed, std::memory_order_relaxed);
        if (consumed < frames) {
            source->underflowEvents.fetch_add(1, std::memory_order_relaxed);
            source->underflowFrames.fetch_add(frames - consumed, std::memory_order_relaxed);
            source->stutterDiagnostics.RecordUnderrun(frames - consumed);
        }
    } else {
        std::memset(output[0], 0, static_cast<std::size_t>(frames) * channels * sizeof(float));
    }
    LeaveTimelineSourceCallback(*source);
    const auto callbackElapsed = static_cast<std::uint64_t>(std::chrono::duration_cast<std::chrono::nanoseconds>(std::chrono::steady_clock::now() - callbackStart).count());
    const auto callbackDeadline = source->sampleRate == 0 ? 0ull : (static_cast<std::uint64_t>(frames) * 1000000000ull) / source->sampleRate;
    source->stutterDiagnostics.RecordCallbackTiming(callbackElapsed, callbackDeadline);
    if (inputFrames != nullptr) *inputFrames = 0;
    *outputFrames = frames;
}
static const ma_node_vtable gAudioTimelineSourceVtable{
    AudioTimelineSourceProcess, nullptr, 0, 1,
    MA_NODE_FLAG_CONTINUOUS_PROCESSING | MA_NODE_FLAG_ALLOW_NULL_INPUT
};
static ma_result InitializeTimelineSourceNode(ma_engine* engine, AudioTimelineSourceNode& source,
    ma_node* destination)
{
    const ma_uint32 channels = ma_engine_get_channels(engine);
    ma_node_config config = ma_node_config_init();
    config.vtable = &gAudioTimelineSourceVtable;
    config.pInputChannels = nullptr;
    config.pOutputChannels = &channels;
    source.sampleRate = ma_engine_get_sample_rate(engine);
    ma_result result = ma_node_init(ma_engine_get_node_graph(engine), &config, nullptr,
        reinterpret_cast<ma_node*>(&source));
    if (result != MA_SUCCESS) return result;
    source.initialized = true;
    result = ma_node_attach_output_bus(reinterpret_cast<ma_node*>(&source), 0, destination, 0);
    if (result != MA_SUCCESS)
    {
        ma_node_uninit(reinterpret_cast<ma_node*>(&source), nullptr);
        source.initialized = false;
    }
    return result;
}

static_assert(std::atomic<AudioDspChain*>::is_always_lock_free);
static_assert(std::atomic<std::uint32_t>::is_always_lock_free);
static_assert(std::atomic<float>::is_always_lock_free);
static_assert(std::atomic<bool>::is_always_lock_free);

static void AudioBusDspProcess(ma_node* node, const float** input, ma_uint32* inputFrames,
    float** output, ma_uint32* outputFrames) noexcept {
    auto* dsp = reinterpret_cast<AudioBusDspNode*>(node);
    if (output == nullptr || output[0] == nullptr || outputFrames == nullptr || inputFrames == nullptr) return;

    const auto callbackStart = std::chrono::steady_clock::now();
    if (dsp->consumesCommands && dsp->commandOwner != nullptr)
        ProcessAudioCommands(dsp->commandOwner);

    const ma_uint32 channels = ma_node_get_output_channels(node, 0);
    const bool hasInput = input != nullptr && input[0] != nullptr;
    const ma_uint32 frames = hasInput ? std::min(*inputFrames, *outputFrames) : *outputFrames;
    const std::size_t sampleCount = static_cast<std::size_t>(frames) * channels;
    if (hasInput) std::memcpy(output[0], input[0], sampleCount * sizeof(float));
    else std::memset(output[0], 0, sampleCount * sizeof(float));

    const std::uint32_t activeReaders = dsp->activeReaders.fetch_add(1, std::memory_order_seq_cst) + 1;
    auto maxReaders = dsp->maxActiveReaders.load(std::memory_order_relaxed);
    if (activeReaders > maxReaders) {
        (void)dsp->maxActiveReaders.compare_exchange_strong(
            maxReaders, activeReaders, std::memory_order_relaxed, std::memory_order_relaxed);
    }
    AudioDspTransition* transition = dsp->transition.load(std::memory_order_seq_cst);
    AudioDspChain* chain = transition != nullptr ? transition->current : dsp->chain.load(std::memory_order_seq_cst);
    const bool processDsp = frames != 0 && dsp->processingEnabled.load(std::memory_order_relaxed);
    const auto dspProcessingStart = processDsp ? std::chrono::steady_clock::now() : std::chrono::steady_clock::time_point{};
    if (processDsp) {
        if (transition != nullptr && transition->previous != nullptr && transition->totalFrames != 0) {
            std::array<float, AudioDspChain::MaxChannels> oldFrame{}, newFrame{};
            ma_uint32 frame = 0;
            for (; frame < frames && transition->remainingFrames != 0; ++frame) {
                float* destinationFrame = output[0] + static_cast<std::size_t>(frame) * channels;
                for (ma_uint32 ch = 0; ch < channels; ++ch)
                    oldFrame[ch] = newFrame[ch] = destinationFrame[ch];
                transition->previous->ProcessFrame(oldFrame.data(), dsp->scratchBuffer);
                transition->current->ProcessFrame(newFrame.data(), dsp->scratchBuffer);
                const float blend = 1.0f - static_cast<float>(transition->remainingFrames - 1) /
                    static_cast<float>(transition->totalFrames);
                for (ma_uint32 ch = 0; ch < channels; ++ch)
                    destinationFrame[ch] = oldFrame[ch] + (newFrame[ch] - oldFrame[ch]) * blend;
                --transition->remainingFrames;
            }
            transition->previous->RecordProcessedBuffer();
            transition->current->RecordProcessedBuffer();
            dsp->crossfadeFrames.fetch_add(frame, std::memory_order_relaxed);
            if (transition->remainingFrames == 0) {
                dsp->chain.store(transition->current, std::memory_order_seq_cst);
                dsp->transition.store(nullptr, std::memory_order_seq_cst);
                transition = nullptr;
            }
            for (; frame < frames; ++frame)
                chain->ProcessFrame(output[0] + static_cast<std::size_t>(frame) * channels, dsp->scratchBuffer);
        } else if (chain != nullptr) {
            chain->Process(output[0], frames, dsp->scratchBuffer);
        }
    } else if (frames != 0 && transition != nullptr) {
        dsp->chain.store(transition->current, std::memory_order_seq_cst);
        dsp->transition.store(nullptr, std::memory_order_seq_cst);
    }
    if (processDsp) {
        const auto dspProcessingEnd = std::chrono::steady_clock::now();
        const auto dspElapsed = static_cast<std::uint64_t>(std::chrono::duration_cast<std::chrono::nanoseconds>(dspProcessingEnd - dspProcessingStart).count());
        dsp->dspProcessingNanoseconds.fetch_add(dspElapsed, std::memory_order_relaxed);
        auto maxDspElapsed = dsp->maxDspProcessingNanoseconds.load(std::memory_order_relaxed);
        if (dspElapsed > maxDspElapsed) {
            (void)dsp->maxDspProcessingNanoseconds.compare_exchange_strong(
                maxDspElapsed, dspElapsed, std::memory_order_relaxed, std::memory_order_relaxed);
        }
    }
    const float targetGain = dsp->gainTarget.load(std::memory_order_relaxed);
    if (targetGain != dsp->gainObservedTarget) {
        dsp->gainObservedTarget = targetGain;
        dsp->gainRampRemaining = std::max<std::uint32_t>(1, dsp->gainRampFrames);
        dsp->gainRampStep = (targetGain - dsp->gainCurrent) / static_cast<float>(dsp->gainRampRemaining);
    }
    std::uint64_t gainRampFramesProcessed = 0;
    for (ma_uint32 frame = 0; frame < frames; ++frame) {
        if (dsp->gainRampRemaining != 0) {
            ++gainRampFramesProcessed;
            dsp->gainCurrent += dsp->gainRampStep;
            if (--dsp->gainRampRemaining == 0) dsp->gainCurrent = dsp->gainObservedTarget;
        }
        if (dsp->gainCurrent != 1.0f) {
            float* frameSamples = output[0] + static_cast<std::size_t>(frame) * channels;
            for (ma_uint32 ch = 0; ch < channels; ++ch) frameSamples[ch] *= dsp->gainCurrent;
        }
    }
    dsp->gainRampFramesProcessed.fetch_add(gainRampFramesProcessed, std::memory_order_relaxed);
    dsp->qualityDiagnostics.ProcessBlock(output[0], frames, channels);
    dsp->activeReaders.fetch_sub(1, std::memory_order_seq_cst);
    const auto callbackEnd = std::chrono::steady_clock::now();
    const auto elapsed = static_cast<std::uint64_t>(std::chrono::duration_cast<std::chrono::nanoseconds>(callbackEnd - callbackStart).count());
    const auto callbackDeadline = frames == 0 ? 0ull :
        (static_cast<std::uint64_t>(frames) * 1000000000ull) / dsp->sampleRate;
    dsp->qualityDiagnostics.RecordCallbackTiming(elapsed, callbackDeadline);
    dsp->callbackCount.fetch_add(1, std::memory_order_relaxed);
    dsp->callbackFrames.fetch_add(frames, std::memory_order_relaxed);
    dsp->callbackNanoseconds.fetch_add(elapsed, std::memory_order_relaxed);
    auto maxElapsed = dsp->maxCallbackNanoseconds.load(std::memory_order_relaxed);
    if (elapsed > maxElapsed) {
        (void)dsp->maxCallbackNanoseconds.compare_exchange_strong(
            maxElapsed, elapsed, std::memory_order_relaxed, std::memory_order_relaxed);
    }
    *inputFrames = hasInput ? frames : 0;
    *outputFrames = frames;
}
static_assert(noexcept(AudioTimelineSourceProcess(nullptr, nullptr, nullptr, nullptr, nullptr)));
static_assert(noexcept(AudioBusDspProcess(nullptr, nullptr, nullptr, nullptr, nullptr)));

static const ma_node_vtable gAudioBusDspVtable{
    AudioBusDspProcess, nullptr, 1, 1,
    MA_NODE_FLAG_CONTINUOUS_PROCESSING | MA_NODE_FLAG_ALLOW_NULL_INPUT
};
static ma_result InitializeBusDspNode(ma_engine* engine, AudioBusDspNode& dsp,
    AudioDspChain& chain, float* scratchBuffer, ma_node* destination) {
    const ma_uint32 channels = ma_engine_get_channels(engine);
    ma_node_config config = ma_node_config_init();
    config.vtable = &gAudioBusDspVtable;
    config.pInputChannels = &channels;
    config.pOutputChannels = &channels;
    dsp.chain.store(&chain, std::memory_order_relaxed);
    dsp.sampleRate = ma_engine_get_sample_rate(engine);
    dsp.gainRampFrames = std::max<std::uint32_t>(1, dsp.sampleRate / 100);
    dsp.scratchBuffer = scratchBuffer;
    ma_result result = ma_node_init(ma_engine_get_node_graph(engine), &config, nullptr,
        reinterpret_cast<ma_node*>(&dsp));
    if (result != MA_SUCCESS) return result;
    dsp.initialized = true;
    result = ma_node_attach_output_bus(reinterpret_cast<ma_node*>(&dsp), 0, destination, 0);
    if (result != MA_SUCCESS) {
        ma_node_uninit(reinterpret_cast<ma_node*>(&dsp), nullptr);
        dsp.initialized = false;
        return result;
    }
    return MA_SUCCESS;
}
struct AudioBusState {
    explicit AudioBusState(std::uint32_t rate, std::uint32_t channelCount)
        : sampleRate(rate), channels(channelCount), dspChain(std::make_unique<AudioDspChain>(rate, channelCount)) {}
    ma_sound_group group{};
    std::uint32_t sampleRate = 48000;
    std::uint32_t channels = 2;
    std::unique_ptr<AudioDspChain> dspChain;
    bool acousticEnvironmentConfigured = false;
    std::size_t acousticReverbIndex = 0;
    std::size_t acousticDampingIndex = 0;
    AudioAcousticEnvironment acousticEnvironment{};
    // At most one retired chain may remain while callback readers are active.
    // This bounds replacement peak memory to the current and one retiring chain;
    // another publication waits for control-thread reclamation.
    static constexpr std::size_t RetiredChainCapacity = 1;
    std::array<std::unique_ptr<AudioDspChain>, RetiredChainCapacity> retiredChains{};
    std::size_t retiredChainCount = 0;
    float* scratchBuffer = nullptr;
    AudioBusDspNode dspNode{};
    std::string name;
    std::string parentName;
    AudioBusId id = 0;
    float baseVolume = 1.0f;
    bool muted = false;
    bool solo = false;
    bool initialized = false;
};

// Called only from a control thread. A zero reader count is a safe
// reclamation point because callback entry, pointer acquisition, publication,
// and reader exit participate in the same sequentially-consistent order.
void CollectRetiredBusDspChains(AudioBusState& bus) noexcept {
    if (bus.dspNode.activeReaders.load(std::memory_order_seq_cst) != 0 ||
        bus.dspNode.transition.load(std::memory_order_seq_cst) != nullptr) return;
    for (std::size_t i = 0; i < bus.retiredChainCount; ++i)
        bus.retiredChains[i].reset();
    bus.dspNode.chainsReclaimed.fetch_add(bus.retiredChainCount, std::memory_order_relaxed);
    bus.retiredChainCount = 0;
}

template <typename Mutation>
bool ReplaceBusDspChain(AudioBusState& bus, Mutation&& mutation) {
    if (!bus.dspChain || !bus.dspNode.initialized) return false;

    CollectRetiredBusDspChains(bus);
    if (bus.dspNode.transition.load(std::memory_order_seq_cst) != nullptr) {
        bus.dspNode.retirementBackpressure.fetch_add(1, std::memory_order_relaxed);
        return false; // Never overwrite a transition descriptor still owned by the callback.
    }
    if (bus.retiredChainCount == AudioBusState::RetiredChainCapacity) {
        bus.dspNode.retirementBackpressure.fetch_add(1, std::memory_order_relaxed);
        return false; // Backpressure: preserve the currently published chain.
    }

    std::unique_ptr<AudioDspChain> replacement;
    try {
        replacement = std::make_unique<AudioDspChain>(bus.sampleRate, bus.channels);
        for (std::size_t i = 0; i < bus.dspChain->EffectCount(); ++i) {
            AudioDspChain::EffectConfig config;
            std::size_t newIndex = 0;
            if (!bus.dspChain->GetEffectConfig(i, config) ||
                !replacement->AddEffect(config, newIndex)) return false;
        }
        if (!mutation(*replacement)) return false;
    } catch (...) {
        return false;
    }

    // Reserve retirement capacity before publishing. From this point onward,
    // ownership transfer is noexcept and the old chain cannot be destroyed
    // until a later control-thread collection observes zero active readers.
    AudioDspChain* previous = bus.dspChain.get();
    AudioDspChain* next = replacement.get();
    bus.dspNode.transitionState.previous = previous;
    bus.dspNode.transitionState.current = next;
    bus.dspNode.transitionState.totalFrames = std::max<std::uint32_t>(1, bus.sampleRate / 50);
    bus.dspNode.transitionState.remainingFrames = bus.dspNode.transitionState.totalFrames;
    bus.dspNode.transition.store(&bus.dspNode.transitionState, std::memory_order_seq_cst);
    bus.retiredChains[bus.retiredChainCount++] = std::move(bus.dspChain);
    bus.dspChain = std::move(replacement);
    bus.dspNode.chainPublications.fetch_add(1, std::memory_order_relaxed);
    bus.dspNode.chainsRetired.fetch_add(1, std::memory_order_relaxed);
    return true;
}

struct AudioDuckingState { std::uint32_t id = 0; std::string sourceBus; std::string targetBus; float thresholdDb = -24.0f; float attenuationDb = -12.0f; float attackSeconds = 0.02f; float releaseSeconds = 0.25f; float gain = 1.0f; };
static std::atomic<std::uint64_t> gNextVoiceIdentity{1};
static std::atomic<std::uint64_t> gNextEngineIdentity{1};
static std::uint64_t AllocateEngineIdentity() noexcept {
    return AllocateMonotonicAudioIdentity(gNextEngineIdentity);
}
static std::uint64_t AllocateVoiceIdentity() noexcept {
    return AllocateMonotonicAudioIdentity(gNextVoiceIdentity);
}
struct AudioVoiceState {
    std::uint64_t identity = 0;
    std::uint64_t ownerEngineIdentity = 0;
    ma_sound sound{};
    ma_sound nonSpatialSound{};
    std::weak_ptr<AudioEngineState> owner;
    std::string sourcePath;
    AudioFormatInfo sourceFormat{};
    AudioPlaybackMetadata metadata{};
    AudioPlaybackError lastError{};
    std::string busName;
    bool streamSource = false;
    bool looping = false;
    float minDistance = 1.0f;
    float dopplerFactor = 1.0f;
    std::atomic_bool initialized{false};
    bool nonSpatialInitialized = false;
    std::uint64_t memoryReservationBytes = 0;
    std::uint64_t memoryDecoderReservationBytes = 0;
    std::uint64_t memoryStateReservationBytes = 0;
    std::uint64_t memorySpatialReservationBytes = 0;
    bool memoryReservationActive = false;
    bool lifecycleRegistered = false;
    AudioPlaybackState playbackState = AudioPlaybackState::Ready;
    float priority = 1.0f;
    bool stealable = true;
    bool virtualizable = true;
    bool isVirtualized = false;
    std::string concurrencySource, concurrencyCategory, concurrencyGroup;
    float groupGain = 1.0f;
    bool groupMuted = false;
    float volume = 1.0f;
    AudioVoiceEnvelopeConfig envelopeConfig{};
    AudioVoiceEnvelopeState envelopeState{};
    float envelopeReleaseStartGain = 1.0f;
    float acousticOcclusionGain = 1.0f;
    AudioVoiceOcclusionState occlusionState{};
    std::string baseBusName;
    std::string requestedBusName;
    std::string acousticZoneName;
    float spatialBlend = 0.0f;
    std::array<float, 3> position{0.0f, 0.0f, 0.0f};
    std::array<float, 3> direction{0.0f, 0.0f, -1.0f};
    std::array<float, 3> velocity{0.0f, 0.0f, 0.0f};
    std::uint32_t pinnedListenerIndex = (std::numeric_limits<std::uint32_t>::max)();
    std::uint64_t spatialRevision = 1;
    std::uint64_t cachedSpatialRevision = 0;
    std::uint64_t cachedListenerRevision = 0;
    AudioVoiceSpatialState cachedSpatialState{};
    float maxDistance = 100.0f;
    ma_uint64 pausedFrame = 0;
    ma_uint64 scheduledStartFrame = 0;
    ma_uint64 scheduledStopFrame = 0;
    ma_uint64 startEngineFrame = 0;
    float pitch = 1.0f;
    void DestroyLocked(bool duringEngineShutdown = false) noexcept;
    void ResetForReuseLocked(const std::shared_ptr<AudioEngineState>& engine) noexcept;
    ~AudioVoiceState();
};
struct AudioListenerTransform {
    std::array<float, 3> position{0.0f,0.0f,0.0f};
    std::array<float, 3> direction{0.0f,0.0f,-1.0f};
    std::array<float, 3> worldUp{0.0f,1.0f,0.0f};
    std::array<float, 3> velocity{0.0f,0.0f,0.0f};
    std::uint64_t revision = 1;
};
struct AudioEngineState {
    AudioEngineState() noexcept : identity(AllocateEngineIdentity()) {}
    const std::uint64_t identity;
    AudioVoiceOwnershipStats ownershipStats{};
    ma_engine engine{};
    ma_context outputContext{};
    ma_device outputDevice{};
    bool outputContextInitialized = false;
    bool outputDeviceInitialized = false;
    unsigned int outputSampleRate = 48000;
    unsigned int outputChannels = 2;
    std::uint32_t outputDeviceSampleRate = 0;
    std::atomic<std::uint64_t> deviceOutputFrames{0}, deviceOutputCallbacks{0};
    std::atomic<std::uint64_t> deviceOutputLastCallbackNanoseconds{0}, deviceOutputGeneration{0};
    std::atomic<bool> deviceRestartRequested{false};
    std::atomic<bool> deviceAccessGranted{true};
    AudioTimelineSourceNode timelineSourceNode{};
    // Serializes all control-plane mutations/queries of engine and voice state, including
    // both native sound nodes belonging to a logical voice. Never acquire this mutex from
    // an audio processing callback.
    // Serializes the complete lifecycle transition, including monitor Stop/Start.
    // It is always acquired before mutex; the recovery worker only acquires mutex.
    mutable std::mutex lifecycleMutex;
    mutable std::mutex mutex;
    FixedMemoryPool audioScratchPool;
    BoundedMpscQueue<AudioCommand, 1024> commandQueue;
    BoundedMpscQueue<QueuedAudioVoiceCommand, 1024> voiceCommandQueue;
    // Reserved bounded lane for Stop: normal traffic cannot consume its capacity.
    BoundedMpscQueue<QueuedAudioVoiceCommand, 1024> criticalVoiceCommandQueue;
    // Timeline PCM is a strict SPSC ring. Admission closes before shutdown waits
    // for active writers; the atomic_flag rejects accidental concurrent producers.
    std::atomic<bool> acceptingTimelinePcmWrites{false};
    std::atomic<std::uint32_t> activeTimelinePcmWriters{0};
    std::atomic_flag timelinePcmWriterActive = ATOMIC_FLAG_INIT;
    std::atomic<bool> acceptingVoiceCommands{false};
    std::atomic<std::uint32_t> activeVoiceCommandProducers{0}, activeVoiceCommandConsumers{0};
    std::atomic<bool> voiceCommandConsumerActive{false};
    std::atomic<std::uint64_t> voiceCommandsSubmitted{0}, voiceCommandsExecuted{0}, voiceCommandsRejected{0};
    std::atomic<std::uint64_t> voiceCommandQueueFull{0}, voiceCommandProducerContention{0}, voiceCommandInvalidVoice{0};
    std::atomic<std::uint64_t> criticalVoiceCommandsSubmitted{0}, criticalVoiceCommandQueueFull{0};
    std::atomic<std::uint64_t> nextVoiceCommandSequence{1};
    std::uint64_t nextVoiceCommandToExecute = 1;
    std::atomic<std::uint64_t> voiceCommandsCancelledOnShutdown{0}, voiceCommandDeferredBatches{0}, voiceCommandMaxOccupancy{0};
    std::array<std::atomic<AudioBusDspNode*>, FixedMemoryPool::MaxBlocks> commandBusNodes{};
    std::array<std::atomic<AudioBusId>, FixedMemoryPool::MaxBlocks> commandBusIds{};
    std::array<std::atomic<std::uint64_t>, FixedMemoryPool::MaxBlocks> commandBusGenerations{};
    std::atomic<bool> acceptingCommands{false};
    std::atomic<std::uint32_t> activeCommandProducers{0};
    std::atomic<std::uint64_t> commandsSubmitted{0};
    std::atomic<std::uint64_t> commandsExecuted{0};
    std::atomic<std::uint64_t> commandsRejected{0};
    std::atomic<std::uint64_t> commandQueueFull{0};
    std::atomic<std::uint64_t> commandProducerContention{0};
    std::atomic<std::uint64_t> commandInvalidTarget{0};
    std::atomic<std::uint64_t> commandDeferredCallbacks{0};
    std::atomic<std::uint64_t> commandCancelledOnShutdown{0};
    std::atomic<std::uint64_t> commandMaxOccupancy{0};
    unsigned int maxCommandsPerCallback = 32;
    unsigned int maxCallbackFrames = 1024;
    unsigned int maxEffectsPerBus = 8;
    unsigned int maxBusSlots = 64;
    unsigned int maxVoices = 256;
    AudioVoiceStealingStats voiceStealingStats{};
    AudioVoiceVirtualizationStats voiceVirtualizationStats{};
    AudioConcurrencyStats concurrencyStats{};
    struct VoiceGroupControl { float volume = 1.0f; bool muted = false; };
    std::unordered_map<std::string, VoiceGroupControl> voiceGroups;
    std::unordered_map<std::string, AudioConcurrencyRule> concurrencyRules;
    std::array<float, 3> listenerPosition{0.0f, 0.0f, 0.0f};
    std::array<float, 3> listenerDirection{0.0f, 0.0f, -1.0f};
    std::array<float, 3> listenerWorldUp{0.0f, 1.0f, 0.0f};
    std::array<float, 3> listenerVelocity{0.0f, 0.0f, 0.0f};
    std::uint64_t listenerSpatialRevision = 1;
    AudioVoiceSpatialManagerStats spatialManagerStats{};
    std::array<AudioListenerTransform, 4> listeners{};
    std::uint32_t listenerCount = 1;
    std::vector<AudioAcousticTriangle> acousticGeometry;
    std::vector<AudioAcousticZone> acousticZones;
    AudioAcousticStats acousticStats{};
    unsigned int nextCommandSlot = 0;
    std::uint64_t commandGeneration = 0;
    std::vector<std::weak_ptr<AudioVoiceState>> voices;
    // Pool ownership prevents reuse while any external AudioVoice copy is alive.
    std::vector<std::shared_ptr<AudioVoiceState>> voicePool;
    unsigned int maxPooledVoices = 256;
    unsigned int maxQueuedVoiceRequests = 256;
    AudioVoicePoolStats voicePoolStats{};
    AudioVoiceAllocationStats voiceAllocationStats{};
    struct PendingVoiceRequest { std::uint64_t id = 0; std::uint64_t sequence = 0; std::filesystem::path path; AudioPlaybackOptions options; };
    std::vector<PendingVoiceRequest> pendingVoiceRequests;
    AudioVoicePrioritySchedulerStats voicePrioritySchedulerStats{};
    std::uint64_t nextVoiceRequestId = 1;
    std::uint64_t nextVoiceRequestSequence = 1;
    std::unordered_map<std::string, std::unique_ptr<AudioBusState>> buses;
    std::vector<AudioVoiceRoutingRule> voiceRoutingRules;
    AudioVoiceRoutingStats voiceRoutingStats{};
    std::unordered_map<std::uint32_t, AudioDuckingState> duckingRules;
    AudioBusId nextBusId = MasterAudioBus + 1;
    std::uint32_t nextDuckingId = 1;
    std::string lastError;
    AudioPlaybackError lastErrorInfo{};
    AudioResourceOwnershipStats resourceOwnershipStats{};
    AudioVoiceLifecycleStats voiceLifecycleStats{};
    AudioVoiceStateMachineStats voiceStateMachineStats{};
    AudioMemoryBudgetStats memoryBudgetStats{};
    std::vector<AudioPlaybackHistoryEntry> playbackHistory;
    std::vector<AudioPlaybackEvent> playbackEvents;
    std::vector<AudioAutomationTrack> automationTracks;
    AudioAutomationStats automationStats{};
    AudioVoiceEnvelopeStats envelopeStats{};
    std::uint64_t nextPlaybackEventSequence = 1;
    AudioPlaybackEventStats playbackEventStats{};
    mutable std::mutex callbackMutex;
    std::unordered_map<AudioPlaybackCallbackHandle, AudioPlaybackCallback> playbackCallbacks;
    AudioPlaybackCallbackHandle nextPlaybackCallbackHandle = 1;
    AudioVoiceCallbackStats voiceCallbackStats{};
    static constexpr std::size_t MaxPlaybackEvents = 1024;
    std::uint64_t streamVoiceReservationBytes = 0;
    std::uint64_t decodedVoiceReservationBytes = 0;
    bool initialized = false;
    bool noDevice = false;
    AudioInterruptionController interruptionController;
    AudioDeviceRecoveryMonitor deviceRecoveryMonitor;
    void Shutdown() noexcept {
        // Keep monitor teardown and the engine-state transition indivisible with
        // respect to Initialize. Stop must precede mutex acquisition because the
        // recovery worker may itself be waiting to enter the control mutex.
        std::scoped_lock lifecycleLock(lifecycleMutex);
        deviceRecoveryMonitor.Stop();
        acceptingTimelinePcmWrites.store(false, std::memory_order_seq_cst);
        while (activeTimelinePcmWriters.load(std::memory_order_seq_cst) != 0)
            std::this_thread::yield();
        // Stop voice-command producers/consumer before taking the engine mutex: the
        // consumer executes AudioVoice methods that acquire this mutex themselves.
        acceptingVoiceCommands.store(false, std::memory_order_seq_cst);
        while (activeVoiceCommandProducers.load(std::memory_order_seq_cst) != 0 ||
            activeVoiceCommandConsumers.load(std::memory_order_seq_cst) != 0) std::this_thread::yield();
        std::scoped_lock lock(mutex);
        // Close again under the lifecycle mutex so a concurrent Initialize cannot
        // reopen producer admission after the first shutdown gate publication.
        acceptingTimelinePcmWrites.store(false, std::memory_order_seq_cst);
        while (activeTimelinePcmWriters.load(std::memory_order_seq_cst) != 0)
            std::this_thread::yield();
        acceptingCommands.store(false, std::memory_order_seq_cst);
        interruptionController.Reset();
        while (activeCommandProducers.load(std::memory_order_seq_cst) != 0) std::this_thread::yield();
        // Close callback admission before stopping the backend. The packed gate
        // drains callbacks that already acquired the user context and prevents a
        // late callback from racing the zero-reader observation.
        CloseTimelineSourceCallbacks(timelineSourceNode);
        timelineSourceNode.callback.store(nullptr, std::memory_order_release);
        timelineSourceNode.context.store(nullptr, std::memory_order_release);
        if (initialized && !noDevice) (void)ma_engine_stop(&engine);
        DestroyOutputDevice(*this);
        if (timelineSourceNode.initialized) {
            ma_node_uninit(reinterpret_cast<ma_node*>(&timelineSourceNode), nullptr);
            timelineSourceNode.initialized = false;
        }
        commandCancelledOnShutdown.fetch_add(commandQueue.ApproximateSize(), std::memory_order_relaxed);
        commandQueue.Reset();
        voiceCommandsCancelledOnShutdown.fetch_add(voiceCommandQueue.ApproximateSize() + criticalVoiceCommandQueue.ApproximateSize(), std::memory_order_relaxed);
        voiceCommandQueue.Reset();
        criticalVoiceCommandQueue.Reset();
        for (std::size_t i = 0; i < commandBusNodes.size(); ++i) {
            commandBusNodes[i].store(nullptr, std::memory_order_release);
            commandBusIds[i].store(0, std::memory_order_relaxed);
            commandBusGenerations[i].store(0, std::memory_order_relaxed);
        }
        nextCommandSlot = 0;
        for (auto& weakVoice : voices) if (auto voice = weakVoice.lock()) voice->DestroyLocked(true);
        std::vector<std::weak_ptr<AudioVoiceState>>().swap(voices);
        voicePrioritySchedulerStats.requestsCancelled += pendingVoiceRequests.size();
        pendingVoiceRequests.clear();
        voicePrioritySchedulerStats.pendingRequests = 0;
        std::vector<std::shared_ptr<AudioVoiceState>>().swap(voicePool);
        voicePoolStats.pooledSlots = 0;
        voicePoolStats.availableSlots = 0;
        while (!buses.empty()) {
            auto leaf = buses.end();
            for (auto candidate = buses.begin(); candidate != buses.end(); ++candidate) {
                bool hasChild = false;
                for (const auto& other : buses) if (other.second->parentName == candidate->first) { hasChild = true; break; }
                if (!hasChild) { leaf = candidate; break; }
            }
            if (leaf == buses.end()) break;
            if (leaf->second->initialized) ma_sound_group_uninit(&leaf->second->group);
            if (leaf->second->dspNode.initialized) {
                ma_node_uninit(reinterpret_cast<ma_node*>(&leaf->second->dspNode), nullptr);
                leaf->second->dspNode.initialized = false;
                while (leaf->second->dspNode.activeReaders.load(std::memory_order_seq_cst) != 0) std::this_thread::yield();
            }
            if (leaf->second->scratchBuffer != nullptr) {
                (void)audioScratchPool.Release(leaf->second->scratchBuffer);
                leaf->second->scratchBuffer = nullptr;
            }
            buses.erase(leaf);
        }
        duckingRules.clear();
        if (initialized) { ma_engine_uninit(&engine); initialized = false; }
        (void)audioScratchPool.Reset();
        std::vector<float>().swap(timelineSourceNode.ringBuffer);
        std::vector<AudioAcousticTriangle>().swap(acousticGeometry);
        std::vector<AudioAcousticZone>().swap(acousticZones);
        timelineSourceNode.ringCapacityFrames = 0;
        timelineSourceNode.ringChannels = 0;
        memoryBudgetStats.engineOwnedBytes = 0;
        memoryBudgetStats.engineControlStateBytes = 0;
        memoryBudgetStats.spatialListenerStateBytes = 0;
        memoryBudgetStats.timelineBufferBytes = 0;
        memoryBudgetStats.dspScratchBytes = 0;
        memoryBudgetStats.dspBusStateBytes = 0;
        memoryBudgetStats.dspEffectCapacityBytes = 0;
        memoryBudgetStats.reverbStateCapacityBytes = 0;
        memoryBudgetStats.voicePoolCapacityBytes = 0;
        memoryBudgetStats.voiceRegistryCapacityBytes = 0;
        memoryBudgetStats.spatialStateCapacityBytes = 0;
        memoryBudgetStats.spatialGeometryBytes = 0;
        memoryBudgetStats.spatialZoneStateBytes = 0;
        memoryBudgetStats.spatialSceneStateBytes = 0;
        memoryBudgetStats.committedBytes = 0;
        memoryBudgetStats.reservedVoiceBytes = 0;
        memoryBudgetStats.decoderReservationBytes = 0;
        memoryBudgetStats.streamingBufferReservationBytes = 0;
        memoryBudgetStats.decodedBufferReservationBytes = 0;
        memoryBudgetStats.voiceStateReservationBytes = 0;
        memoryBudgetStats.spatialStateReservationBytes = 0;
        memoryBudgetStats.currentVoiceReservations = 0;
        memoryBudgetStats.streamVoiceReservations = 0;
        memoryBudgetStats.decodedVoiceReservations = 0;
        memoryBudgetStats.withinBudget = true;
    }
    ~AudioEngineState() { Shutdown(); }
};

static void AudioEngineOutputDataCallback(ma_device* device, void* output,
    const void*, ma_uint32 frameCount) noexcept {
    auto* state = device != nullptr
        ? static_cast<AudioEngineState*>(device->pUserData) : nullptr;
    if (output == nullptr) return;
    if (state == nullptr || !state->initialized) {
        std::memset(output, 0, static_cast<std::size_t>(frameCount) *
            (state != nullptr ? state->outputChannels : 2u) * sizeof(float));
        return;
    }
    // Never feed an oversized native block into the mixer graph. The remainder is silent.
    const ma_uint32 boundedFrames = (std::min)(frameCount, state->maxCallbackFrames);
    ma_uint64 framesRead = 0;
    const ma_result result = ma_engine_read_pcm_frames(
        &state->engine, output, boundedFrames, &framesRead);
    const std::size_t renderedSamples = static_cast<std::size_t>(framesRead) * state->outputChannels;
    const std::size_t boundedSamples = static_cast<std::size_t>(boundedFrames) * state->outputChannels;
    const std::size_t totalSamples = static_cast<std::size_t>(frameCount) * state->outputChannels;
    auto* samples = static_cast<float*>(output);
    if (result != MA_SUCCESS || framesRead < boundedFrames) {
        if (renderedSamples < boundedSamples)
            std::memset(samples + renderedSamples, 0, (boundedSamples - renderedSamples) * sizeof(float));
    }
    if (boundedSamples < totalSamples)
        std::memset(samples + boundedSamples, 0, (totalSamples - boundedSamples) * sizeof(float));
    state->deviceOutputFrames.fetch_add(frameCount, std::memory_order_relaxed);
    state->deviceOutputCallbacks.fetch_add(1, std::memory_order_relaxed);
    const auto now = std::chrono::steady_clock::now().time_since_epoch();
    const auto nanoseconds = std::chrono::duration_cast<std::chrono::nanoseconds>(now).count();
    if (nanoseconds >= 0) state->deviceOutputLastCallbackNanoseconds.store(static_cast<std::uint64_t>(nanoseconds), std::memory_order_release);
}

static void AudioEngineOutputNotificationCallback(
    const ma_device_notification* notification) noexcept {
    if (notification == nullptr || notification->pDevice == nullptr) return;
    auto* state = static_cast<AudioEngineState*>(notification->pDevice->pUserData);
    if (state == nullptr) return;
    switch (notification->type) {
    case ma_device_notification_type_stopped:
    case ma_device_notification_type_rerouted:
        state->deviceRestartRequested.store(true, std::memory_order_release);
        break;
    case ma_device_notification_type_interruption_began:
    case ma_device_notification_type_interruption_ended:
    case ma_device_notification_type_started:
    default:
        break;
    }
}

// The mixer graph is intentionally independent of the native endpoint. Rebuilding
// this endpoint preserves live ma_sound objects, buses, DSP nodes and engine time.
static void SetOutputRecoveryError(AudioEngineState& state, ma_result result,
    const char* operation) noexcept {
    try {
        const std::string message = std::string(operation) + ": " + ma_result_description(result);
        state.lastError = message;
        state.lastErrorInfo = {AudioPlaybackErrorCode::RecoveryFailed,
            static_cast<std::int32_t>(result), message, {}};
    } catch (...) {
        state.lastErrorInfo.code = AudioPlaybackErrorCode::RecoveryFailed;
        state.lastErrorInfo.nativeResult = static_cast<std::int32_t>(result);
    }
}

static ma_result CreateOutputDevice(AudioEngineState& state) noexcept {
    if (!state.outputContextInitialized) {
        const ma_result contextResult = ma_context_init(nullptr, 0, nullptr, &state.outputContext);
        if (contextResult != MA_SUCCESS) {
            SetOutputRecoveryError(state, contextResult, "Audio output context initialization failed");
            if (contextResult == MA_ACCESS_DENIED)
                state.deviceAccessGranted.store(false, std::memory_order_release);
            return contextResult;
        }
        state.outputContextInitialized = true;
    }
    ma_device_config deviceConfig = ma_device_config_init(ma_device_type_playback);
    deviceConfig.playback.format = ma_format_f32;
    deviceConfig.playback.channels = state.outputChannels;
    deviceConfig.sampleRate = state.outputSampleRate;
    // The native endpoint may run at a different rate/format/channel layout.
    // Ask miniaudio's preallocated device converter for its strongest built-in
    // anti-alias low-pass filter when adapting engine PCM to that endpoint.
    deviceConfig.resampling.linear.lpfOrder = MA_MAX_FILTER_ORDER;
    deviceConfig.periodSizeInFrames = state.maxCallbackFrames;
    deviceConfig.dataCallback = AudioEngineOutputDataCallback;
    deviceConfig.notificationCallback = AudioEngineOutputNotificationCallback;
    deviceConfig.pUserData = &state;
    const ma_result result = ma_device_init(
        &state.outputContext, &deviceConfig, &state.outputDevice);
    if (result != MA_SUCCESS) {
        SetOutputRecoveryError(state, result, "Audio output device initialization failed");
        if (result == MA_ACCESS_DENIED)
            state.deviceAccessGranted.store(false, std::memory_order_release);
        return result;
    }
    state.lastError.clear();
    state.lastErrorInfo = {};
    state.outputDeviceInitialized = true;
    state.outputDeviceSampleRate = state.outputDevice.sampleRate;
    state.deviceOutputFrames.store(0, std::memory_order_relaxed);
    state.deviceOutputCallbacks.store(0, std::memory_order_relaxed);
    state.deviceOutputLastCallbackNanoseconds.store(0, std::memory_order_relaxed);
    state.deviceOutputGeneration.fetch_add(1, std::memory_order_acq_rel);
    state.engine.pDevice = &state.outputDevice;
    state.engine.ownsDevice = MA_FALSE;
    state.deviceRestartRequested.store(false, std::memory_order_release);
    return MA_SUCCESS;
}

static void DestroyOutputDevice(AudioEngineState& state) noexcept {
    if (state.outputDeviceInitialized) {
        (void)ma_device_stop(&state.outputDevice);
        ma_device_uninit(&state.outputDevice);
        state.outputDeviceInitialized = false;
    }
    state.outputDeviceSampleRate = 0;
    state.engine.pDevice = nullptr;
    state.engine.ownsDevice = MA_FALSE;
    if (state.outputContextInitialized) {
        ma_context_uninit(&state.outputContext);
        state.outputContextInitialized = false;
    }
}

static ma_result RecreateOutputDevice(AudioEngineState& state) noexcept {
    if (!state.deviceAccessGranted.load(std::memory_order_acquire)) return MA_ERROR;
    DestroyOutputDevice(state);
    const ma_result createResult = CreateOutputDevice(state);
    if (createResult != MA_SUCCESS) return createResult;
    const ma_result startResult = ma_device_start(&state.outputDevice);
    if (startResult != MA_SUCCESS) {
        SetOutputRecoveryError(state, startResult, "Audio output device start failed");
        if (startResult == MA_ACCESS_DENIED)
            state.deviceAccessGranted.store(false, std::memory_order_release);
        DestroyOutputDevice(state);
        return startResult;
    }
    state.deviceRestartRequested.store(false, std::memory_order_release);
    state.lastError.clear();
    state.lastErrorInfo = {};
    return MA_SUCCESS;
}

static void PublishPlaybackEventLocked(AudioEngineState& engine,
    const AudioVoiceState& voice, AudioPlaybackEventType type) noexcept {
    try {
        AudioPlaybackEvent event{};
        event.sequence = engine.nextPlaybackEventSequence++;
        event.voiceId = voice.identity;
        event.type = type;
        event.playbackState = voice.playbackState;
        event.sourcePath = voice.sourcePath;
        event.metadata = voice.metadata;
        event.engineFrame = engine.initialized ? ma_engine_get_time_in_pcm_frames(&engine.engine) : 0;
        event.engineSampleRate = engine.initialized ? ma_engine_get_sample_rate(&engine.engine) : 0;
        if (engine.initialized && voice.initialized.load(std::memory_order_acquire)) {
            ma_uint64 cursor = 0; ma_format sourceFormat = ma_format_unknown;
            ma_uint32 sourceChannels = 0, sourceSampleRate = 0;
            if (voice.playbackState == AudioPlaybackState::Paused ||
                voice.playbackState == AudioPlaybackState::Virtualized)
                cursor = voice.pausedFrame;
            else if (ma_sound_get_cursor_in_pcm_frames(&voice.sound, &cursor) != MA_SUCCESS)
                cursor = 0;
            event.sourceFrame = static_cast<std::uint64_t>(cursor);
            if (ma_sound_get_data_format(&voice.sound, &sourceFormat, &sourceChannels, &sourceSampleRate, nullptr, 0) == MA_SUCCESS) event.sourceSampleRate = sourceSampleRate;
        }
        if (type == AudioPlaybackEventType::Failed) event.error = voice.lastError;
        ++engine.playbackEventStats.emitted;
        if (engine.playbackEvents.size() == AudioEngineState::MaxPlaybackEvents) {
            engine.playbackEvents.erase(engine.playbackEvents.begin());
            ++engine.playbackEventStats.dropped;
        }
        engine.playbackEvents.push_back(std::move(event));
        engine.playbackEventStats.queued = engine.playbackEvents.size();
        engine.playbackEventStats.peakQueued = (std::max)(engine.playbackEventStats.peakQueued,
            engine.playbackEventStats.queued);
    } catch (...) {
        ++engine.playbackEventStats.dropped;
    }
}
static void RecordPlaybackHistoryLocked(AudioEngineState& engine,
    const AudioVoiceState& voice) noexcept {
    try {
        ma_uint64 cursor = 0, length = 0;
        if (!voice.initialized.load(std::memory_order_acquire)) return;
        ma_uint32 sourceChannels = 0, sourceSampleRate = 0; ma_format sourceFormat = ma_format_unknown;
        if (ma_sound_get_data_format(&voice.sound, &sourceFormat, &sourceChannels, &sourceSampleRate, nullptr, 0) != MA_SUCCESS || sourceSampleRate == 0) return;
        if (voice.playbackState == AudioPlaybackState::Paused ||
            voice.playbackState == AudioPlaybackState::Virtualized)
            cursor = voice.pausedFrame;
        else if (ma_sound_get_cursor_in_pcm_frames(&voice.sound, &cursor) != MA_SUCCESS) return;
        (void)ma_sound_get_length_in_pcm_frames(&voice.sound, &length);
        const auto it = std::find_if(engine.playbackHistory.begin(), engine.playbackHistory.end(),
            [&](const AudioPlaybackHistoryEntry& item) { return item.sourcePath == voice.sourcePath; });
        if (it == engine.playbackHistory.end()) {
            AudioPlaybackHistoryEntry item{};
            item.sourcePath = voice.sourcePath; item.metadata = voice.metadata;
            item.positionFrames = cursor; item.durationFrames = length;
            item.sampleRate = sourceSampleRate;
            item.playCount = 1; item.completed = voice.playbackState == AudioPlaybackState::Finished;
            engine.playbackHistory.push_back(std::move(item));
        } else {
            it->metadata = voice.metadata; it->positionFrames = cursor; it->durationFrames = length;
            it->sampleRate = sourceSampleRate;
            it->completed = voice.playbackState == AudioPlaybackState::Finished;
        }
    } catch (...) {}
}
static void UpdateCommandHighWater(AudioEngineState& state) noexcept {
    const auto depth = static_cast<std::uint64_t>(state.commandQueue.ApproximateSize());
    auto observed = state.commandMaxOccupancy.load(std::memory_order_relaxed);
    for (unsigned int attempt = 0; attempt < 8 && depth > observed; ++attempt) {
        if (state.commandMaxOccupancy.compare_exchange_weak(
            observed, depth, std::memory_order_relaxed, std::memory_order_relaxed)) return;
    }
}

static void ProcessAudioCommands(AudioEngineState* state) noexcept {
    if (state == nullptr) return;
    const std::size_t pendingAtBoundary = state->commandQueue.ApproximateSize();
    const std::size_t processingLimit = std::min<std::size_t>(
        state->maxCommandsPerCallback, pendingAtBoundary);
    AudioCommand command;
    std::size_t processed = 0;
    while (processed < processingLimit && state->commandQueue.TryPop(command)) {
        ++processed;
        bool valid = command.targetSlot < state->maxBusSlots &&
            command.targetSlot < state->commandBusNodes.size() &&
            state->commandBusIds[command.targetSlot].load(std::memory_order_acquire) == command.targetId &&
            state->commandBusGenerations[command.targetSlot].load(std::memory_order_acquire) == command.targetGeneration;
        AudioBusDspNode* target = valid
            ? state->commandBusNodes[command.targetSlot].load(std::memory_order_acquire) : nullptr;
        if (target == nullptr) {
            state->commandInvalidTarget.fetch_add(1, std::memory_order_relaxed);
            state->commandsRejected.fetch_add(1, std::memory_order_relaxed);
            continue;
        }
        switch (command.type) {
        case AudioCommandType::SetBusDspGain:
            target->gainTarget.store(command.value, std::memory_order_release);
            state->commandsExecuted.fetch_add(1, std::memory_order_relaxed);
            break;
        case AudioCommandType::SetBusDspEnabled:
            target->processingEnabled.store(command.value != 0.0f, std::memory_order_release);
            state->commandsExecuted.fetch_add(1, std::memory_order_relaxed);
            break;
        default:
            state->commandsRejected.fetch_add(1, std::memory_order_relaxed);
            break;
        }
    }
    if (pendingAtBoundary > state->maxCommandsPerCallback && processed == processingLimit)
        state->commandDeferredCallbacks.fetch_add(1, std::memory_order_relaxed);
}
static bool TransitionVoiceStateLocked(AudioEngineState& engine, AudioVoiceState& voice,
    AudioPlaybackState next) noexcept;
void AudioVoiceState::DestroyLocked(bool duringEngineShutdown) noexcept {
    const auto engineState = owner.lock();
    if (playbackState != AudioPlaybackState::Finished && engineState)
        (void)TransitionVoiceStateLocked(*engineState, *this, AudioPlaybackState::Invalidated);
    else if (playbackState != AudioPlaybackState::Finished)
        playbackState = AudioPlaybackState::Invalidated;
    if (lifecycleRegistered && engineState) {
        lifecycleRegistered = false;
        ++engineState->voiceLifecycleStats.voicesReleased;
        if (engineState->voiceLifecycleStats.activeVoices != 0)
            --engineState->voiceLifecycleStats.activeVoices;
    }
    if (initialized.exchange(false, std::memory_order_acq_rel)) {
        ma_sound_uninit(&sound);
        if (engineState) {
            ++engineState->resourceOwnershipStats.nativeSoundsReleased;
            if (engineState->resourceOwnershipStats.activeNativeSounds != 0)
                --engineState->resourceOwnershipStats.activeNativeSounds;
            if (duringEngineShutdown) ++engineState->resourceOwnershipStats.shutdownReleasedSounds;
        }
    }
    if (nonSpatialInitialized) {
        ma_sound_uninit(&nonSpatialSound);
        nonSpatialInitialized = false;
        if (engineState) {
            ++engineState->resourceOwnershipStats.nativeSoundsReleased;
            if (engineState->resourceOwnershipStats.activeNativeSounds != 0)
                --engineState->resourceOwnershipStats.activeNativeSounds;
            if (duringEngineShutdown) ++engineState->resourceOwnershipStats.shutdownReleasedSounds;
        }
    }
    if (memoryReservationActive) {
        if (engineState) {
            auto& budget = engineState->memoryBudgetStats;
            budget.committedBytes = budget.committedBytes >= memoryReservationBytes
                ? budget.committedBytes - memoryReservationBytes : budget.engineOwnedBytes;
            budget.reservedVoiceBytes = budget.reservedVoiceBytes >= memoryReservationBytes
                ? budget.reservedVoiceBytes - memoryReservationBytes : 0;
            budget.decoderReservationBytes = budget.decoderReservationBytes >= memoryDecoderReservationBytes
                ? budget.decoderReservationBytes - memoryDecoderReservationBytes : 0;
            if (streamSource) {
                budget.streamingBufferReservationBytes =
                    budget.streamingBufferReservationBytes >= memoryDecoderReservationBytes
                    ? budget.streamingBufferReservationBytes - memoryDecoderReservationBytes : 0;
            } else {
                budget.decodedBufferReservationBytes =
                    budget.decodedBufferReservationBytes >= memoryDecoderReservationBytes
                    ? budget.decodedBufferReservationBytes - memoryDecoderReservationBytes : 0;
            }
            budget.voiceStateReservationBytes = budget.voiceStateReservationBytes >= memoryStateReservationBytes
                ? budget.voiceStateReservationBytes - memoryStateReservationBytes : 0;
            budget.spatialStateReservationBytes = budget.spatialStateReservationBytes >= memorySpatialReservationBytes
                ? budget.spatialStateReservationBytes - memorySpatialReservationBytes : 0;
            if (budget.currentVoiceReservations != 0) --budget.currentVoiceReservations;
            if (streamSource) {
                if (budget.streamVoiceReservations != 0) --budget.streamVoiceReservations;
            } else if (budget.decodedVoiceReservations != 0) --budget.decodedVoiceReservations;
            budget.withinBudget = budget.committedBytes <= budget.budgetBytes;
        }
        memoryReservationActive = false;
        memoryReservationBytes = 0;
        memoryDecoderReservationBytes = 0;
        memoryStateReservationBytes = 0;
        memorySpatialReservationBytes = 0;
    }
}
void AudioVoiceState::ResetForReuseLocked(const std::shared_ptr<AudioEngineState>& engine) noexcept {
    sound = {};
    nonSpatialSound = {};
    identity = AllocateVoiceIdentity();
    owner = engine;
    ownerEngineIdentity = engine ? engine->identity : 0;
    sourcePath.clear(); sourceFormat = {}; metadata = {}; lastError = {}; busName.clear();
    streamSource = false; looping = false; minDistance = 1.0f; dopplerFactor = 1.0f;
    initialized.store(false, std::memory_order_release); nonSpatialInitialized = false;
    memoryReservationBytes = 0; memoryDecoderReservationBytes = 0;
    memoryStateReservationBytes = 0; memorySpatialReservationBytes = 0;
    memoryReservationActive = false; lifecycleRegistered = false;
    playbackState = AudioPlaybackState::Ready; priority = 1.0f; stealable = true;
    virtualizable = true; isVirtualized = false;
    concurrencySource.clear(); concurrencyCategory.clear(); concurrencyGroup.clear();
    groupGain = 1.0f; groupMuted = false;
    volume = 1.0f; envelopeConfig = {}; envelopeState = {}; envelopeReleaseStartGain = 1.0f;
    acousticOcclusionGain = 1.0f; occlusionState = {}; baseBusName.clear(); acousticZoneName.clear();
    spatialBlend = 0.0f; position = {0.0f,0.0f,0.0f}; direction = {0.0f,0.0f,-1.0f};
    velocity = {0.0f,0.0f,0.0f}; pinnedListenerIndex = (std::numeric_limits<std::uint32_t>::max)(); spatialRevision = 1;
    cachedSpatialRevision = cachedListenerRevision = 0; cachedSpatialState = {};
    maxDistance = 100.0f;
    pausedFrame = scheduledStartFrame = scheduledStopFrame = startEngineFrame = 0;
    pitch = 1.0f;
}
static bool IsValidVoiceStateTransition(AudioPlaybackState from, AudioPlaybackState to) noexcept {
    if (from == to) return true;
    switch (from) {
    case AudioPlaybackState::Ready:
        return to == AudioPlaybackState::Scheduled || to == AudioPlaybackState::Playing ||
            to == AudioPlaybackState::Stopped || to == AudioPlaybackState::Failed ||
            to == AudioPlaybackState::Invalidated;
    case AudioPlaybackState::Scheduled:
        return to == AudioPlaybackState::Playing || to == AudioPlaybackState::Stopped ||
            to == AudioPlaybackState::Failed || to == AudioPlaybackState::Invalidated;
    case AudioPlaybackState::Playing:
        return to == AudioPlaybackState::Paused || to == AudioPlaybackState::Virtualized ||
            to == AudioPlaybackState::Stopped || to == AudioPlaybackState::Finished ||
            to == AudioPlaybackState::Failed || to == AudioPlaybackState::Invalidated;
    case AudioPlaybackState::Paused:
        return to == AudioPlaybackState::Playing || to == AudioPlaybackState::Scheduled ||
            to == AudioPlaybackState::Stopped || to == AudioPlaybackState::Failed ||
            to == AudioPlaybackState::Invalidated;
    case AudioPlaybackState::Virtualized:
        return to == AudioPlaybackState::Playing || to == AudioPlaybackState::Stopped ||
            to == AudioPlaybackState::Failed || to == AudioPlaybackState::Invalidated;
    case AudioPlaybackState::Stopped:
        return to == AudioPlaybackState::Playing || to == AudioPlaybackState::Scheduled ||
            to == AudioPlaybackState::Failed || to == AudioPlaybackState::Invalidated;
    case AudioPlaybackState::Finished:
        return to == AudioPlaybackState::Playing || to == AudioPlaybackState::Invalidated;
    case AudioPlaybackState::Failed:
        // An explicit successful decoder recovery returns a failed voice to Stopped.
        return to == AudioPlaybackState::Stopped || to == AudioPlaybackState::Invalidated;
    case AudioPlaybackState::Invalidated:
        return false;
    }
    return false;
}
static bool TransitionVoiceStateLocked(AudioEngineState& engine, AudioVoiceState& voice,
    AudioPlaybackState next) noexcept {
    const auto from = voice.playbackState;
    if (!IsValidVoiceStateTransition(from, next)) {
        ++engine.voiceStateMachineStats.rejectedTransitions;
        return false;
    }
    if (from == next) return true;
    const auto fromIndex = static_cast<std::size_t>(from);
    const auto toIndex = static_cast<std::size_t>(next);
    if (fromIndex >= 9 || toIndex >= 9) {
        ++engine.voiceStateMachineStats.rejectedTransitions;
        return false;
    }
    ++engine.voiceStateMachineStats.acceptedTransitions;
    ++engine.voiceStateMachineStats.transitions[fromIndex][toIndex];
    voice.playbackState = next;
    ++voice.spatialRevision;
    return true;
}
AudioVoiceState::~AudioVoiceState() {
    if (!initialized.load(std::memory_order_acquire) && !memoryReservationActive) return;
    if (auto engineState = owner.lock()) { std::scoped_lock lock(engineState->mutex); DestroyLocked(); }
}
}
namespace GPlatform::Audio {
namespace {
bool IsFiniteVector(const std::array<float, 3>& v) noexcept {
    return std::isfinite(v[0]) && std::isfinite(v[1]) && std::isfinite(v[2]);
}
float CalculateVoiceBusPathGain(const Detail::AudioEngineState& engine,
    const Detail::AudioVoiceState& voice) noexcept {
    float gain = 1.0f;
    bool anySolo = false;
    for (const auto& entry : engine.buses) {
        if (entry.second && entry.second->solo) { anySolo = true; break; }
    }
    bool underSolo = false;
    const std::string* currentName = &voice.busName;
    for (std::size_t depth = 0; depth < engine.buses.size(); ++depth) {
        if (currentName == nullptr || currentName->empty()) break;
        const auto it = engine.buses.find(*currentName);
        if (it == engine.buses.end() || !it->second || !it->second->initialized) return 0.0f;
        const auto& bus = *it->second;
        if (bus.muted) return 0.0f;
        if (bus.solo) underSolo = true;
        if (!std::isfinite(bus.baseVolume) || bus.baseVolume < 0.0f) return 0.0f;
        gain *= bus.baseVolume;
        if (!std::isfinite(gain)) return 4.0f;
        if (bus.parentName.empty() || bus.parentName == *currentName) {
            if (anySolo && !underSolo) return 0.0f;
            return std::clamp(gain, 0.0f, 4.0f);
        }
        currentName = &bus.parentName;
    }
    // A cycle or a path longer than the registered bus count is not audible.
    return 0.0f;
}
float EstimateVoiceAudibility(const Detail::AudioEngineState& engine,
    const Detail::AudioVoiceState& voice) noexcept {
    const std::array<float, 3>* listenerPosition = &engine.listenerPosition;
    if (voice.pinnedListenerIndex != AudioClosestListenerIndex &&
        voice.pinnedListenerIndex < engine.listenerCount) {
        listenerPosition = &engine.listeners[voice.pinnedListenerIndex].position;
    } else {
        float nearestDistanceSquared = (std::numeric_limits<float>::max)();
        const std::size_t listenerCount = (std::min)(
            static_cast<std::size_t>(engine.listenerCount), engine.listeners.size());
        for (std::size_t index = 0; index < listenerCount; ++index) {
            const auto& candidate = engine.listeners[index].position;
            const float dx = voice.position[0] - candidate[0];
            const float dy = voice.position[1] - candidate[1];
            const float dz = voice.position[2] - candidate[2];
            const float distanceSquared = dx * dx + dy * dy + dz * dz;
            if (distanceSquared < nearestDistanceSquared) {
                nearestDistanceSquared = distanceSquared;
                listenerPosition = &candidate;
            }
        }
    }
    const float dx = voice.position[0] - (*listenerPosition)[0];
    const float dy = voice.position[1] - (*listenerPosition)[1];
    const float dz = voice.position[2] - (*listenerPosition)[2];
    const float distance = std::sqrt(dx * dx + dy * dy + dz * dz);
    float distanceGain = 1.0f;
    if (voice.spatialBlend > 0.0f) {
        const float range = (std::max)(voice.maxDistance - voice.minDistance, 1.0e-4f);
        distanceGain = distance <= voice.minDistance ? 1.0f :
            distance >= voice.maxDistance ? 0.0f :
            1.0f - (distance - voice.minDistance) / range;
    }
    constexpr float halfPi = 1.57079632679489661923f;
    const float spatialGain = std::cos(voice.spatialBlend * halfPi) +
        std::sin(voice.spatialBlend * halfPi) * distanceGain;
    const float envelopeGain = voice.envelopeState.active
        ? voice.envelopeState.gain : 1.0f;
    return Detail::CalculateVoiceAudibility(voice.volume, voice.groupGain,
        envelopeGain, voice.acousticOcclusionGain, spatialGain,
        CalculateVoiceBusPathGain(engine, voice), voice.groupMuted);
}
void ApplySpatialBlendGains(Detail::AudioVoiceState& voice) noexcept {
    constexpr float halfPi = 1.57079632679489661923f;
    const float groupGain = voice.groupMuted ? 0.0f : voice.groupGain;
    const float envelopeGain = voice.envelopeState.active ? voice.envelopeState.gain : 1.0f;
    const float effectiveGain = voice.volume * groupGain * voice.acousticOcclusionGain * envelopeGain;
    ma_sound_set_volume(&voice.sound, effectiveGain * std::sin(voice.spatialBlend * halfPi));
    if (voice.nonSpatialInitialized)
        ma_sound_set_volume(&voice.nonSpatialSound, effectiveGain * std::cos(voice.spatialBlend * halfPi));
}
}
AudioEngine::AudioEngine() : m_state(std::make_shared<Detail::AudioEngineState>()) {}
AudioEngine::~AudioEngine() { Shutdown(); }
bool AudioEngine::Initialize(const AudioEngineConfig& config) {
    std::size_t timelineSamples = 0, timelineBytesSize = 0;
    if (!m_state || m_state->identity == 0 || config.sampleRate != CanonicalAudioPcmSampleRate ||
        !AudioPcmFormat{config.sampleRate, config.channelLayout}.IsCanonical() ||
        config.channels != AudioPcmFormat::ChannelCount(config.channelLayout) ||
        !TryGetAudioPcmBufferSize(
            AudioPcmFormat{config.sampleRate, config.channelLayout},
            config.timelineBufferFrames, timelineSamples, timelineBytesSize) ||
        config.maxBuses == 0 ||
        config.maxBuses > FixedMemoryPool::MaxBlocks || config.commandQueueCapacity < 2 ||
        config.commandQueueCapacity > 1024 ||
        (config.commandQueueCapacity & (config.commandQueueCapacity - 1)) != 0 ||
        config.maxCommandsPerCallback == 0 || config.maxCommandsPerCallback > 256 ||
        config.maxCallbackFrames < 64 || config.maxCallbackFrames > 8192 ||
        config.maxEffectsPerBus > AudioDspChain::MaxEffects ||
        config.maxVoices == 0 || config.maxVoices > 4096 || config.maxListeners == 0 || config.maxListeners > 4 || config.maxPooledVoices == 0 || config.maxPooledVoices > 4096 ||
        config.maxQueuedVoiceRequests == 0 || config.maxQueuedVoiceRequests > 65536 ||
        config.timelineBufferFrames == 0 || config.timelineBufferFrames > 1048576 ||
        config.memoryBudgetBytes == 0 || config.streamVoiceReservationBytes == 0 ||
        config.decodedVoiceReservationBytes == 0) return false;
    std::scoped_lock lifecycleLock(m_state->lifecycleMutex);
    std::scoped_lock lock(m_state->mutex);
    if (m_state->initialized || m_state->audioScratchPool.IsInitialized()) return false;
    if (m_state->commandGeneration == (std::numeric_limits<std::uint64_t>::max)()) {
        m_state->lastError = "Audio bus command generation space is exhausted.";
        return false;
    }
    const std::uint64_t timelineBytes = static_cast<std::uint64_t>(timelineBytesSize);
    constexpr std::uint64_t scratchStrideBytes = 64; // 32-byte max-channel block aligned to 64.
    const std::uint64_t scratchBytes = scratchStrideBytes * config.maxBuses;
    const std::uint64_t dspSlotBytes = static_cast<std::uint64_t>(AudioDspChain::EffectSlotMemoryBytes());
    // DSP chain replacement keeps the old chain alive during the callback
    // crossfade, so peak admission must cover two complete configured chains.
    const std::uint64_t dspSlotCount = static_cast<std::uint64_t>(config.maxBuses) *
        config.maxEffectsPerBus * 2u;
    if (dspSlotCount != 0 && dspSlotBytes >
        (std::numeric_limits<std::uint64_t>::max)() / dspSlotCount) {
        m_state->lastError = "Audio DSP memory capacity calculation overflowed.";
        return false;
    }
    const std::uint64_t dspCapacityBytes = dspSlotCount * dspSlotBytes;
    const std::uint64_t reverbCapacityBytes = dspSlotCount *
        static_cast<std::uint64_t>(AudioDspChain::ReverbStateMemoryBytes());
    const std::uint64_t dspBusStateBytes = static_cast<std::uint64_t>(config.maxBuses) *
        static_cast<std::uint64_t>(sizeof(Detail::AudioBusState) + sizeof(AudioDspChain));
    const std::uint64_t pooledVoiceCount = static_cast<std::uint64_t>(config.maxPooledVoices);
    const std::uint64_t voicePoolCapacityBytes = pooledVoiceCount *
        static_cast<std::uint64_t>(sizeof(Detail::AudioVoiceState) +
            sizeof(std::shared_ptr<Detail::AudioVoiceState>));
    const std::uint64_t voiceRegistryCapacityBytes =
        static_cast<std::uint64_t>(config.maxVoices + 1u) *
        static_cast<std::uint64_t>(sizeof(std::weak_ptr<Detail::AudioVoiceState>));
    const std::uint64_t spatialStateCapacityBytes = pooledVoiceCount *
        static_cast<std::uint64_t>(sizeof(AudioVoiceSpatialState));
    const std::uint64_t engineControlStateBytes =
        static_cast<std::uint64_t>(sizeof(Detail::AudioEngineState));
    const std::uint64_t spatialListenerStateBytes =
        static_cast<std::uint64_t>(sizeof(Detail::AudioListenerTransform) * 4u);
    const std::uint64_t fixedBytes = timelineBytes + scratchBytes + dspBusStateBytes +
        dspCapacityBytes + engineControlStateBytes;
    if (fixedBytes > config.memoryBudgetBytes ||
        voicePoolCapacityBytes > config.memoryBudgetBytes - fixedBytes ||
        voiceRegistryCapacityBytes > config.memoryBudgetBytes - fixedBytes - voicePoolCapacityBytes) {
        m_state->lastError = "Audio memory budget is too small for timeline PCM, DSP state/crossfade capacity, voice pool and voice registry.";
        return false;
    }
    const std::uint64_t engineOwnedBytes =
        fixedBytes + voicePoolCapacityBytes + voiceRegistryCapacityBytes;
    m_state->memoryBudgetStats = {};
    m_state->memoryBudgetStats.budgetBytes = config.memoryBudgetBytes;
    m_state->memoryBudgetStats.timelineBufferBytes = timelineBytes;
    m_state->memoryBudgetStats.dspScratchBytes = scratchBytes;
    m_state->memoryBudgetStats.dspBusStateBytes = dspBusStateBytes;
    m_state->memoryBudgetStats.dspEffectCapacityBytes = dspCapacityBytes;
    m_state->memoryBudgetStats.reverbStateCapacityBytes = reverbCapacityBytes;
    m_state->memoryBudgetStats.voicePoolCapacityBytes = voicePoolCapacityBytes;
    m_state->memoryBudgetStats.voiceRegistryCapacityBytes = voiceRegistryCapacityBytes;
    m_state->memoryBudgetStats.spatialStateCapacityBytes = spatialStateCapacityBytes;
    m_state->memoryBudgetStats.engineControlStateBytes = engineControlStateBytes;
    m_state->memoryBudgetStats.spatialListenerStateBytes = spatialListenerStateBytes;
    m_state->memoryBudgetStats.engineOwnedBytes = engineOwnedBytes;
    m_state->memoryBudgetStats.committedBytes = engineOwnedBytes;
    m_state->memoryBudgetStats.peakCommittedBytes = engineOwnedBytes;
    m_state->streamVoiceReservationBytes = config.streamVoiceReservationBytes;
    m_state->decodedVoiceReservationBytes = config.decodedVoiceReservationBytes;
    if (!m_state->commandQueue.Initialize(config.commandQueueCapacity)) return false;
    if (!m_state->voiceCommandQueue.Initialize(config.commandQueueCapacity)) {
        m_state->commandQueue.Reset();
        m_state->voiceCommandQueue.Reset();
        m_state->criticalVoiceCommandQueue.Reset();
        return false;
    }
    if (!m_state->criticalVoiceCommandQueue.Initialize(config.commandQueueCapacity)) {
        m_state->commandQueue.Reset();
        m_state->voiceCommandQueue.Reset();
        m_state->criticalVoiceCommandQueue.Reset();
        return false;
    }
    m_state->acceptingVoiceCommands.store(false, std::memory_order_release);
    m_state->activeVoiceCommandProducers.store(0, std::memory_order_relaxed);
    m_state->activeVoiceCommandConsumers.store(0, std::memory_order_relaxed);
    m_state->voiceCommandConsumerActive.store(false, std::memory_order_relaxed);
    m_state->voiceCommandsSubmitted.store(0, std::memory_order_relaxed);
    m_state->voiceCommandsExecuted.store(0, std::memory_order_relaxed);
    m_state->voiceCommandsRejected.store(0, std::memory_order_relaxed);
    m_state->voiceCommandQueueFull.store(0, std::memory_order_relaxed);
    m_state->criticalVoiceCommandsSubmitted.store(0, std::memory_order_relaxed);
    m_state->criticalVoiceCommandQueueFull.store(0, std::memory_order_relaxed);
    m_state->nextVoiceCommandSequence.store(1, std::memory_order_relaxed);
    m_state->nextVoiceCommandToExecute = 1;
    m_state->voiceCommandProducerContention.store(0, std::memory_order_relaxed);
    m_state->voiceCommandInvalidVoice.store(0, std::memory_order_relaxed);
    m_state->voiceCommandsCancelledOnShutdown.store(0, std::memory_order_relaxed);
    m_state->voiceCommandDeferredBatches.store(0, std::memory_order_relaxed);
    m_state->voiceCommandMaxOccupancy.store(0, std::memory_order_relaxed);
    m_state->maxCommandsPerCallback = config.maxCommandsPerCallback;
    m_state->maxCallbackFrames = config.maxCallbackFrames;
    m_state->maxEffectsPerBus = config.maxEffectsPerBus;
    m_state->timelineSourceNode.callback.store(nullptr, std::memory_order_relaxed);
    m_state->timelineSourceNode.context.store(nullptr, std::memory_order_relaxed);
    m_state->timelineSourceNode.callbackAccess.store(0, std::memory_order_relaxed);
    m_state->timelineSourceNode.mixClock.Reset();
    auto& timelineBuffer = m_state->timelineSourceNode;
    timelineBuffer.ringBuffer.clear();
    timelineBuffer.ringCapacityFrames = config.timelineBufferFrames;
    timelineBuffer.ringChannels = config.channels;
    timelineBuffer.ringReadFrame.store(0, std::memory_order_relaxed);
    timelineBuffer.ringWriteFrame.store(0, std::memory_order_relaxed);
    timelineBuffer.framesWritten.store(0, std::memory_order_relaxed);
    timelineBuffer.framesConsumed.store(0, std::memory_order_relaxed);
    timelineBuffer.producerContentionEvents.store(0, std::memory_order_relaxed);
    m_state->acceptingTimelinePcmWrites.store(false, std::memory_order_relaxed);
    m_state->activeTimelinePcmWriters.store(0, std::memory_order_relaxed);
    m_state->timelinePcmWriterActive.clear(std::memory_order_relaxed);
    timelineBuffer.stutterDiagnostics.ResetStutterStats();
    timelineBuffer.underflowEvents.store(0, std::memory_order_relaxed);
    timelineBuffer.underflowFrames.store(0, std::memory_order_relaxed);
    timelineBuffer.overflowEvents.store(0, std::memory_order_relaxed);
    timelineBuffer.overflowFrames.store(0, std::memory_order_relaxed);
    timelineBuffer.peakOccupancyFrames.store(0, std::memory_order_relaxed);
    try { timelineBuffer.ringBuffer.resize(timelineSamples); }
    catch (...) {
        timelineBuffer.ringCapacityFrames = 0;
        timelineBuffer.ringChannels = 0;
        timelineBuffer.ringBuffer.clear();
        m_state->commandQueue.Reset();
        m_state->voiceCommandQueue.Reset();
        m_state->criticalVoiceCommandQueue.Reset();
        return false;
    }
    m_state->maxBusSlots = config.maxBuses;
    m_state->maxVoices = config.maxVoices;
    m_state->maxPooledVoices = config.maxPooledVoices;
    m_state->maxQueuedVoiceRequests = config.maxQueuedVoiceRequests;
    m_state->pendingVoiceRequests.clear();
    m_state->voicePrioritySchedulerStats = {};
    m_state->voicePoolStats = {};
    m_state->voiceAllocationStats = {};
    try {
        m_state->voicePool.reserve(config.maxPooledVoices);
        m_state->voices.reserve(config.maxVoices + 1u);
    } catch (...) {
        m_state->lastError = "Could not reserve voice pool and registry storage.";
        return false;
    }
    const std::uint64_t actualPoolCapacityBytes =
        static_cast<std::uint64_t>(config.maxPooledVoices) * sizeof(Detail::AudioVoiceState) +
        static_cast<std::uint64_t>(m_state->voicePool.capacity()) *
            sizeof(std::shared_ptr<Detail::AudioVoiceState>);
    const std::uint64_t actualRegistryCapacityBytes =
        static_cast<std::uint64_t>(m_state->voices.capacity()) *
            sizeof(std::weak_ptr<Detail::AudioVoiceState>);
    const std::uint64_t actualEngineOwnedBytes = m_state->memoryBudgetStats.engineOwnedBytes -
        m_state->memoryBudgetStats.voicePoolCapacityBytes -
        m_state->memoryBudgetStats.voiceRegistryCapacityBytes +
        actualPoolCapacityBytes + actualRegistryCapacityBytes;
    if (actualEngineOwnedBytes > config.memoryBudgetBytes) {
        m_state->lastError = "Actual voice pool/registry capacity exceeds the configured audio memory budget.";
        return false;
    }
    m_state->memoryBudgetStats.voicePoolCapacityBytes = actualPoolCapacityBytes;
    m_state->memoryBudgetStats.voiceRegistryCapacityBytes = actualRegistryCapacityBytes;
    m_state->memoryBudgetStats.engineOwnedBytes = actualEngineOwnedBytes;
    m_state->memoryBudgetStats.committedBytes = actualEngineOwnedBytes;
    m_state->memoryBudgetStats.peakCommittedBytes =
        (std::max)(m_state->memoryBudgetStats.peakCommittedBytes, actualEngineOwnedBytes);
    m_state->voiceStealingStats = {};
    m_state->voiceVirtualizationStats = {};
    m_state->spatialManagerStats = {};
    m_state->concurrencyStats = {};
    m_state->interruptionController.Reset();
    m_state->deviceRecoveryMonitor.Reset();
    m_state->concurrencyRules.clear();
    m_state->voiceGroups.clear();
    m_state->voiceRoutingRules.clear();
    m_state->voiceRoutingStats = {};
    m_state->listenerPosition = {0.0f, 0.0f, 0.0f};
    m_state->nextCommandSlot = 0;
    ++m_state->commandGeneration;
    m_state->commandsSubmitted.store(0, std::memory_order_relaxed);
    m_state->commandsExecuted.store(0, std::memory_order_relaxed);
    m_state->commandsRejected.store(0, std::memory_order_relaxed);
    m_state->commandQueueFull.store(0, std::memory_order_relaxed);
    m_state->commandProducerContention.store(0, std::memory_order_relaxed);
    m_state->commandInvalidTarget.store(0, std::memory_order_relaxed);
    m_state->commandDeferredCallbacks.store(0, std::memory_order_relaxed);
    m_state->commandCancelledOnShutdown.store(0, std::memory_order_relaxed);
    m_state->commandMaxOccupancy.store(0, std::memory_order_relaxed);
    if (!m_state->audioScratchPool.Initialize(AudioDspChain::MaxChannels * sizeof(float), config.maxBuses, 64)) {
        m_state->commandQueue.Reset();
        m_state->voiceCommandQueue.Reset();
        m_state->criticalVoiceCommandQueue.Reset();
        m_state->lastError = "Unable to initialize the fixed audio scratch pool.";
        return false;
    }
    ma_engine_config nativeConfig = ma_engine_config_init();
    nativeConfig.sampleRate = config.sampleRate;
    nativeConfig.channels = config.channels;
    // Keep the mixer graph alive independently from the replaceable OS endpoint.
    nativeConfig.noDevice = MA_TRUE;
    nativeConfig.listenerCount = config.maxListeners;
    // Decoded source PCM is converted to the fixed engine mix format by the
    // resource manager. Use the strongest built-in anti-alias low-pass setting
    // rather than miniaudio's lower-latency fourth-order default.
    nativeConfig.resourceManagerResampling.linear.lpfOrder = MA_MAX_FILTER_ORDER;
    const ma_result result = ma_engine_init(&nativeConfig, &m_state->engine);
    if (result != MA_SUCCESS) { (void)m_state->audioScratchPool.Reset(); m_state->commandQueue.Reset(); m_state->voiceCommandQueue.Reset();
        m_state->criticalVoiceCommandQueue.Reset(); m_state->lastError = ma_result_description(result); return false; }
    m_state->lastError.clear(); m_state->lastErrorInfo = {};
    m_state->initialized = true; m_state->noDevice = config.noDevice;
    m_state->outputSampleRate = config.sampleRate;
    m_state->outputChannels = config.channels;
    m_state->deviceAccessGranted.store(true, std::memory_order_release);
    m_state->deviceRestartRequested.store(false, std::memory_order_release);
    if (!m_state->noDevice) {
        const ma_result outputResult = Detail::CreateOutputDevice(*m_state);
        if (outputResult != MA_SUCCESS) {
            m_state->lastError = std::string("Audio output device initialization failed: ") +
                ma_result_description(outputResult);
            Detail::DestroyOutputDevice(*m_state);
            ma_engine_uninit(&m_state->engine);
            m_state->initialized = false;
            (void)m_state->audioScratchPool.Reset();
            m_state->commandQueue.Reset();
            m_state->voiceCommandQueue.Reset();
            m_state->criticalVoiceCommandQueue.Reset();
            return false;
        }
    }
    m_state->acceptingVoiceCommands.store(true, std::memory_order_release);
    m_state->listenerCount = config.maxListeners;
    for (std::uint32_t i = 0; i < m_state->listenerCount; ++i) m_state->listeners[i] = {};
    m_state->listenerPosition = m_state->listeners[0].position;
    m_state->listenerDirection = m_state->listeners[0].direction;
    m_state->listenerWorldUp = m_state->listeners[0].worldUp;
    m_state->listenerVelocity = m_state->listeners[0].velocity;
    std::unique_ptr<Detail::AudioBusState> master;
    try {
        master = std::make_unique<Detail::AudioBusState>(config.sampleRate, config.channels);
        master->name = "Master";
    } catch (...) {
        if (!m_state->noDevice) (void)ma_engine_stop(&m_state->engine);
        Detail::DestroyOutputDevice(*m_state);
        ma_engine_uninit(&m_state->engine); m_state->initialized = false;
        (void)m_state->audioScratchPool.Reset(); m_state->commandQueue.Reset();
        m_state->voiceCommandQueue.Reset();
        m_state->criticalVoiceCommandQueue.Reset();
        return false;
    }
    master->scratchBuffer = static_cast<float*>(m_state->audioScratchPool.TryAcquire());
    if (master->scratchBuffer == nullptr) {
        if (!m_state->noDevice) (void)ma_engine_stop(&m_state->engine);
        Detail::DestroyOutputDevice(*m_state);
        ma_engine_uninit(&m_state->engine); m_state->initialized = false;
        (void)m_state->audioScratchPool.Reset(); m_state->commandQueue.Reset();
        m_state->voiceCommandQueue.Reset();
        m_state->criticalVoiceCommandQueue.Reset();
        return false;
    }
    master->id = MasterAudioBus;
    auto masterMapIt = m_state->buses.end();
    try {
        auto inserted = m_state->buses.try_emplace(master->name);
        if (!inserted.second) {
            (void)m_state->audioScratchPool.Release(master->scratchBuffer);
            Detail::DestroyOutputDevice(*m_state);
            ma_engine_uninit(&m_state->engine); m_state->initialized = false;
            (void)m_state->audioScratchPool.Reset(); m_state->commandQueue.Reset();
            m_state->voiceCommandQueue.Reset();
            m_state->criticalVoiceCommandQueue.Reset();
            return false;
        }
        masterMapIt = inserted.first;
    } catch (...) {
        (void)m_state->audioScratchPool.Release(master->scratchBuffer);
        Detail::DestroyOutputDevice(*m_state);
        ma_engine_uninit(&m_state->engine); m_state->initialized = false;
        (void)m_state->audioScratchPool.Reset(); m_state->commandQueue.Reset();
        m_state->voiceCommandQueue.Reset();
        m_state->criticalVoiceCommandQueue.Reset();
        return false;
    }
    master->dspNode.commandOwner = m_state.get();
    master->dspNode.commandSlot = 0;
    master->dspNode.commandGeneration = m_state->commandGeneration;
    master->dspNode.consumesCommands = true;
    ma_result busResult = ma_sound_group_init(&m_state->engine, 0, nullptr, &master->group);
    if (busResult == MA_SUCCESS) {
        master->initialized = true;
        busResult = Detail::InitializeTimelineSourceNode(&m_state->engine, m_state->timelineSourceNode,
            reinterpret_cast<ma_node*>(&master->group));
    }
    if (busResult == MA_SUCCESS) {
        busResult = Detail::InitializeBusDspNode(&m_state->engine, master->dspNode, *master->dspChain,
            master->scratchBuffer, ma_engine_get_endpoint(&m_state->engine));
    }
    if (busResult == MA_SUCCESS) {
        m_state->commandBusIds[0].store(master->id, std::memory_order_relaxed);
        m_state->commandBusGenerations[0].store(m_state->commandGeneration, std::memory_order_relaxed);
        m_state->commandBusNodes[0].store(&master->dspNode, std::memory_order_release);
        busResult = ma_node_attach_output_bus(reinterpret_cast<ma_node*>(&master->group), 0,
            reinterpret_cast<ma_node*>(&master->dspNode), 0);
    }
    if (busResult != MA_SUCCESS) {
        if (!m_state->noDevice) (void)ma_engine_stop(&m_state->engine);
        if (m_state->timelineSourceNode.initialized) {
            Detail::CloseTimelineSourceCallbacks(m_state->timelineSourceNode);
            m_state->timelineSourceNode.callback.store(nullptr, std::memory_order_release);
            m_state->timelineSourceNode.context.store(nullptr, std::memory_order_release);
            ma_node_uninit(reinterpret_cast<ma_node*>(&m_state->timelineSourceNode), nullptr);
            m_state->timelineSourceNode.initialized = false;
        }
        if (master->dspNode.initialized) {
            ma_node_uninit(reinterpret_cast<ma_node*>(&master->dspNode), nullptr);
            while (master->dspNode.activeReaders.load(std::memory_order_seq_cst) != 0) std::this_thread::yield();
        }
        if (master->initialized) ma_sound_group_uninit(&master->group);
        (void)m_state->audioScratchPool.Release(master->scratchBuffer);
        master->scratchBuffer = nullptr;
        Detail::DestroyOutputDevice(*m_state);
        ma_engine_uninit(&m_state->engine); m_state->initialized = false;
        m_state->commandBusNodes[0].store(nullptr, std::memory_order_release);
        m_state->buses.erase(masterMapIt);
        (void)m_state->audioScratchPool.Reset();
        m_state->commandQueue.Reset();
        m_state->voiceCommandQueue.Reset();
        m_state->criticalVoiceCommandQueue.Reset();
        m_state->lastError = ma_result_description(busResult); return false;
    }
    masterMapIt->second = std::move(master);
    m_state->nextCommandSlot = 1;
    m_state->acceptingCommands.store(true, std::memory_order_release);
    m_state->acceptingTimelinePcmWrites.store(true, std::memory_order_release);
    if (!m_state->noDevice) {
        ma_device* outputDevice = ma_engine_get_device(&m_state->engine);
        if (outputDevice != nullptr) {
            const ma_result initialStart = ma_engine_start(&m_state->engine);
            if (initialStart != MA_SUCCESS) {
                m_state->lastError = std::string("Initial audio output start failed: ") +
                    ma_result_description(initialStart);
                m_state->deviceRestartRequested.store(true, std::memory_order_release);
            }
            const bool started = m_state->deviceRecoveryMonitor.Start(
                [state = m_state.get()]() noexcept {
                    std::scoped_lock lock(state->mutex);
                    if (!state->initialized || state->noDevice || state->interruptionController.IsInterrupted() ||
                        !state->deviceAccessGranted.load(std::memory_order_acquire))
                        return AudioDeviceProbeResult::Interrupted;
                    ma_device* device = ma_engine_get_device(&state->engine);
                    if (device == nullptr || !state->outputDeviceInitialized) return AudioDeviceProbeResult::Stopped;
                    if (state->deviceRestartRequested.load(std::memory_order_acquire))
                        return AudioDeviceProbeResult::Stopped;
                    // Device state is a safe atomic snapshot. Native endpoint queries are
                    // deliberately avoided here because miniaudio marks them thread-unsafe.
                    const auto nativeState = ma_device_get_state(device);
                    if (nativeState == ma_device_state_started || nativeState == ma_device_state_starting)
                        return AudioDeviceProbeResult::Started;
                    return nativeState == ma_device_state_stopped ||
                        nativeState == ma_device_state_uninitialized ||
                        nativeState == ma_device_state_stopping
                        ? AudioDeviceProbeResult::Stopped : AudioDeviceProbeResult::Unavailable;
                },
                [state = m_state.get()]() -> std::string {
                    std::scoped_lock lock(state->mutex);
                    if (!state->initialized || state->noDevice || state->interruptionController.IsInterrupted())
                        return "Recovery deferred while the audio engine is interrupted or unavailable.";
                    if (!state->deviceAccessGranted.load(std::memory_order_acquire))
                        return "Audio output recovery is paused because device permission was denied.";
                    const ma_result recovery = Detail::RecreateOutputDevice(*state);
                    if (recovery == MA_SUCCESS) {
                        state->lastError.clear();
                        return {};
                    }
                    state->lastError = std::string("Audio output recovery failed: ") +
                        ma_result_description(recovery);
                    return state->lastError;
                });
            if (!started) m_state->lastError = "Unable to start the audio device recovery monitor.";
        } else {
            m_state->lastError = "Audio engine initialized without a native output device.";
        }
    }
    return true;
}
void AudioEngine::Shutdown() noexcept { if (m_state) m_state->Shutdown(); }
bool AudioEngine::SetInterruptionActive(AudioInterruptionReason reason, bool active) noexcept
{
    if (!m_state) return false;
    return m_state->interruptionController.SetActive(reason, active,
        [state = m_state.get()](bool interrupted) noexcept {
            std::scoped_lock lock(state->mutex);
            if (!state->initialized) return false;
            if (state->noDevice) return true;
            if (!state->deviceAccessGranted.load(std::memory_order_acquire))
                return true; // Preserve interruption state while permission is unavailable.
            ma_result result = interrupted
                ? ma_engine_stop(&state->engine)
                : ma_engine_start(&state->engine);
            if (!interrupted && result != MA_SUCCESS && !state->noDevice)
                result = Detail::RecreateOutputDevice(*state);
            if (result == MA_SUCCESS && !interrupted)
                state->deviceRestartRequested.store(false, std::memory_order_release);
            if (result != MA_SUCCESS) {
                state->lastError = std::string("Audio interruption transition failed: ") +
                    ma_result_description(result);
                return false;
            }
            return true;
        });
}
bool AudioEngine::SetDeviceAccessGranted(bool granted) noexcept
{
    if (!m_state) return false;
    std::scoped_lock lock(m_state->mutex);
    if (!m_state->initialized) return false;
    if (m_state->noDevice) return true;

    m_state->deviceAccessGranted.store(granted, std::memory_order_release);
    if (!granted) {
        if (m_state->outputDeviceInitialized &&
            ma_device_get_state(&m_state->outputDevice) != ma_device_state_stopped &&
            ma_device_get_state(&m_state->outputDevice) != ma_device_state_uninitialized) {
            const ma_result stopped = ma_engine_stop(&m_state->engine);
            if (stopped != MA_SUCCESS &&
                ma_device_get_state(&m_state->outputDevice) != ma_device_state_stopped) {
                m_state->lastError = std::string("Unable to suspend audio after permission denial: ") +
                    ma_result_description(stopped);
                return false;
            }
        }
        return true;
    }

    // The monitor performs context/device recreation on its serialized control thread.
    m_state->deviceRestartRequested.store(true, std::memory_order_release);
    return true;
}

AudioDeviceRecoveryStats AudioEngine::GetDeviceRecoveryStats() const noexcept
{
    if (!m_state) return {};
    auto stats = m_state->deviceRecoveryMonitor.GetStats();
    std::scoped_lock lock(m_state->mutex);
    if (m_state->initialized && !m_state->noDevice) {
        ma_device* device = ma_engine_get_device(&m_state->engine);
        stats.deviceStarted = device != nullptr &&
            ma_device_get_state(device) == ma_device_state_started;
    }
    return stats;
}
AudioInterruptionStats AudioEngine::GetInterruptionStats() const noexcept
{
    return m_state ? m_state->interruptionController.GetStats() : AudioInterruptionStats{};
}
bool AudioEngine::SetTimelinePcmCallback(AudioPcmCallback callback, void* context) noexcept
{
    if (!m_state) return false;
    std::scoped_lock lock(m_state->mutex);
    if (!m_state->initialized || !m_state->timelineSourceNode.initialized) return false;
    auto& source = m_state->timelineSourceNode;
    Detail::CloseTimelineSourceCallbacks(source);
    source.callback.store(nullptr, std::memory_order_release);
    source.context.store(callback != nullptr ? context : nullptr, std::memory_order_release);
    source.callback.store(callback, std::memory_order_release);
    Detail::OpenTimelineSourceCallbacks(source);
    return true;
}
bool AudioEngine::WriteTimelinePcmFrames(const float* input, std::uint64_t frameCount,
    std::uint64_t& framesWritten) noexcept
{
    framesWritten = 0;
    if (!m_state || input == nullptr || frameCount == 0) return false;
    auto& state = *m_state;
    if (!state.acceptingTimelinePcmWrites.load(std::memory_order_seq_cst)) return false;

    // Close the shutdown race: a writer that observed the open gate either becomes
    // visible to Shutdown's drain count, or observes the closed gate before touching
    // the ring. No engine mutex is acquired on this producer handoff.
    state.activeTimelinePcmWriters.fetch_add(1, std::memory_order_seq_cst);
    struct ActiveWriterGuard {
        std::atomic<std::uint32_t>& active;
        ~ActiveWriterGuard() { active.fetch_sub(1, std::memory_order_seq_cst); }
    } activeGuard{state.activeTimelinePcmWriters};
    if (!state.acceptingTimelinePcmWrites.load(std::memory_order_seq_cst)) return false;

    // SPSC is part of the API contract. Reject a concurrent second producer rather
    // than silently corrupting the producer-owned write cursor or PCM storage.
    if (state.timelinePcmWriterActive.test_and_set(std::memory_order_acquire)) {
        state.timelineSourceNode.producerContentionEvents.fetch_add(1, std::memory_order_relaxed);
        return false;
    }
    struct ProducerGuard {
        std::atomic_flag& active;
        ~ProducerGuard() { active.clear(std::memory_order_release); }
    } producerGuard{state.timelinePcmWriterActive};

    auto& source = state.timelineSourceNode;
    const std::uint64_t capacity = source.ringCapacityFrames;
    const std::size_t channels = source.ringChannels;
    if (capacity == 0 || channels == 0) return false;

    // Producer owns writeFrame; acquire pairs with the callback's release of
    // ringReadFrame before the producer reuses the corresponding PCM storage.
    const std::uint64_t writeFrame = source.ringWriteFrame.load(std::memory_order_relaxed);
    const std::uint64_t readFrame = source.ringReadFrame.load(std::memory_order_acquire);
    const std::uint64_t occupied = writeFrame >= readFrame ? writeFrame - readFrame : capacity;
    const std::uint64_t available = occupied < capacity ? capacity - occupied : 0;
    framesWritten = (std::min)(frameCount, available);
    if (framesWritten != 0) {
        const std::uint64_t offset = writeFrame % capacity;
        const std::uint64_t firstFrames = (std::min)(framesWritten, capacity - offset);
        std::memcpy(source.ringBuffer.data() + static_cast<std::size_t>(offset) * channels,
            input, static_cast<std::size_t>(firstFrames) * channels * sizeof(float));
        const std::uint64_t secondFrames = framesWritten - firstFrames;
        if (secondFrames != 0)
            std::memcpy(source.ringBuffer.data(),
                input + static_cast<std::size_t>(firstFrames) * channels,
                static_cast<std::size_t>(secondFrames) * channels * sizeof(float));

        // Publish PCM only after both wrapped copies are complete. The callback's
        // acquire load of ringWriteFrame makes these sample writes visible.
        source.ringWriteFrame.store(writeFrame + framesWritten, std::memory_order_release);
        source.framesWritten.fetch_add(framesWritten, std::memory_order_relaxed);
        const std::uint64_t newOccupancy = occupied + framesWritten;
        const auto peak = source.peakOccupancyFrames.load(std::memory_order_relaxed);
        if (newOccupancy > peak)
            source.peakOccupancyFrames.store(newOccupancy, std::memory_order_relaxed);
    }
    if (framesWritten < frameCount) {
        source.overflowEvents.fetch_add(1, std::memory_order_relaxed);
        source.overflowFrames.fetch_add(frameCount - framesWritten, std::memory_order_relaxed);
        source.stutterDiagnostics.RecordOverrun(frameCount - framesWritten);
    }
    return framesWritten == frameCount;
}
AudioPcmBufferStats AudioEngine::GetTimelinePcmBufferStats() const noexcept
{
    AudioPcmBufferStats stats;
    if (!m_state) return stats;
    std::scoped_lock lock(m_state->mutex);
    const auto& source = m_state->timelineSourceNode;
    stats.framesWritten = source.framesWritten.load(std::memory_order_relaxed);
    stats.framesConsumed = source.framesConsumed.load(std::memory_order_relaxed);
    stats.producerContentionEvents = source.producerContentionEvents.load(std::memory_order_relaxed);
    stats.underflowEvents = source.underflowEvents.load(std::memory_order_relaxed);
    stats.underflowFrames = source.underflowFrames.load(std::memory_order_relaxed);
    stats.overflowEvents = source.overflowEvents.load(std::memory_order_relaxed);
    stats.overflowFrames = source.overflowFrames.load(std::memory_order_relaxed);
    stats.peakOccupancyFrames = source.peakOccupancyFrames.load(std::memory_order_relaxed);
    stats.capacityFrames = source.ringCapacityFrames;
    const std::uint64_t readFrame = source.ringReadFrame.load(std::memory_order_acquire);
    const std::uint64_t writeFrame = source.ringWriteFrame.load(std::memory_order_acquire);
    stats.currentOccupancyFrames = writeFrame >= readFrame
        ? (std::min<std::uint64_t>)(writeFrame - readFrame, stats.capacityFrames) : 0;
    return stats;
}
bool AudioEngine::ClearTimelinePcmBuffer() noexcept
{
    if (!m_state) return false;
    std::scoped_lock lock(m_state->mutex);
    if (!m_state->initialized || !m_state->timelineSourceNode.initialized) return false;
    auto& source = m_state->timelineSourceNode;
    // The audio callback owns the read cursor; request a flush at its next block boundary.
    source.clearRequested.store(true, std::memory_order_release);
    return true;
}
std::uint64_t AudioEngine::GetTimelineMixFramePosition() const noexcept
{
    return m_state ? m_state->timelineSourceNode.mixClock.GetPositionOrExhausted() : 0;
}
bool AudioEngine::TryGetTimelineMixFramePosition(std::uint64_t& framePosition) const noexcept
{
    framePosition = 0;
    return m_state && m_state->timelineSourceNode.mixClock.TryGetPosition(framePosition);
}
std::uint64_t AudioEngine::GetTimelineDeviceFramePosition() const noexcept
{
    return GetTimelineMixFramePosition();
}
bool AudioEngine::IsInitialized() const noexcept {
    if (!m_state) return false; std::scoped_lock lock(m_state->mutex); return m_state->initialized;
}
std::uint32_t AudioEngine::GetSampleRate() const noexcept {
    if (!m_state) return 0;
    std::scoped_lock lock(m_state->mutex);
    return m_state->initialized ? ma_engine_get_sample_rate(&m_state->engine) : 0;
}
std::uint32_t AudioEngine::GetChannels() const noexcept {
    if (!m_state) return 0;
    std::scoped_lock lock(m_state->mutex);
    return m_state->initialized ? ma_engine_get_channels(&m_state->engine) : 0;
}
AudioFormatInfo AudioEngine::GetOutputFormat() const noexcept {
    if (!m_state) return {};
    std::scoped_lock lock(m_state->mutex);
    if (!m_state->initialized) return {};
    return { AudioSampleFormat::Float32, ma_engine_get_sample_rate(&m_state->engine),
        ma_engine_get_channels(&m_state->engine) };
}
std::uint64_t AudioEngine::GetTimeInPcmFrames() const noexcept {
    if (!m_state) return 0;
    std::scoped_lock lock(m_state->mutex);
    return m_state->initialized ? ma_engine_get_time_in_pcm_frames(&m_state->engine) : 0;
}
AudioEngineClockSnapshot AudioEngine::GetClockSnapshot() const noexcept {
    AudioEngineClockSnapshot snapshot{};
    if (!m_state) return snapshot;
    std::scoped_lock lock(m_state->mutex);
    if (!m_state->initialized) return snapshot;
    const auto mixRate = ma_engine_get_sample_rate(&m_state->engine);
    snapshot.engineMix = {AudioClockDomain::EngineMix, ma_engine_get_time_in_pcm_frames(&m_state->engine), mixRate, mixRate != 0};
    const bool deviceStarted = !m_state->noDevice && m_state->outputDeviceInitialized && ma_device_get_state(&m_state->outputDevice) == ma_device_state_started;
    snapshot.deviceOutputActive = deviceStarted && m_state->outputDeviceSampleRate != 0;
    snapshot.deviceOutput = {AudioClockDomain::DeviceOutput, m_state->deviceOutputFrames.load(std::memory_order_acquire), m_state->outputDeviceSampleRate, snapshot.deviceOutputActive};
    snapshot.deviceCallbackCount = m_state->deviceOutputCallbacks.load(std::memory_order_relaxed);
    snapshot.observedMonotonicNanoseconds = m_state->deviceOutputLastCallbackNanoseconds.load(std::memory_order_acquire);
    snapshot.deviceOutputGeneration = m_state->deviceOutputGeneration.load(std::memory_order_acquire);
    return snapshot;
}
AudioVoice AudioEngine::PlayFile(const std::filesystem::path& path, const AudioPlaybackOptions& options) {
    if (!m_state || path.empty() || !std::isfinite(options.volume) || options.volume < 0.0f ||
        !std::isfinite(options.pitch) || options.pitch <= 0.0f || !std::isfinite(options.minDistance) ||
        !std::isfinite(options.maxDistance) || options.minDistance < 0.0f ||
        options.maxDistance <= options.minDistance || !std::isfinite(options.dopplerFactor) ||
        options.dopplerFactor < 0.0f || options.dopplerFactor > 10.0f ||
        !std::isfinite(options.priority) || options.priority < 0.0f || options.priority > 1.0f ||
        !std::isfinite(options.spatialBlend) || options.spatialBlend < -1.0f || options.spatialBlend > 1.0f ||
        !IsFiniteVector(options.position) || !IsFiniteVector(options.direction) ||
        !IsFiniteVector(options.velocity) ||
        (options.direction[0]*options.direction[0] + options.direction[1]*options.direction[1] +
            options.direction[2]*options.direction[2]) <= 1.0e-12f) {
        if (m_state) { std::scoped_lock lock(m_state->mutex); m_state->lastError = "Invalid audio playback request or non-finite playback parameters."; m_state->lastErrorInfo = {AudioPlaybackErrorCode::InvalidRequest, MA_INVALID_ARGS, m_state->lastError, path.string()}; }
        return {};
    }
    std::error_code fileError;
    if (!std::filesystem::is_regular_file(path, fileError) || fileError) {
        std::scoped_lock lock(m_state->mutex); m_state->lastError = "Audio file does not exist or cannot be accessed."; m_state->lastErrorInfo = {AudioPlaybackErrorCode::FileNotFound, static_cast<std::int32_t>(fileError.value()), m_state->lastError, path.string()}; return {};
    }
    const auto encodedPath = path.u8string();
    const std::string utf8Path(reinterpret_cast<const char*>(encodedPath.data()), encodedPath.size());
    std::scoped_lock lock(m_state->mutex);
    if (!m_state->initialized) { m_state->lastError = "Audio engine is not initialized."; m_state->lastErrorInfo = {AudioPlaybackErrorCode::EngineUnavailable, 0, m_state->lastError, utf8Path}; return {}; }
    struct AllocationRequestGuard {
        AudioVoiceAllocationStats& stats;
        bool granted = false;
        explicit AllocationRequestGuard(AudioVoiceAllocationStats& value) : stats(value) { ++stats.allocationRequests; }
        ~AllocationRequestGuard() { if (!granted) ++stats.allocationsRejected; }
    } allocationRequest(m_state->voiceAllocationStats);
    std::shared_ptr<Detail::AudioVoiceState> voice;
    bool reusedVoiceSlot = false;
    bool voiceStatePooled = false;
    for (const auto& slot : m_state->voicePool) {
        if (slot.use_count() == 1 && !slot->initialized.load(std::memory_order_acquire) &&
            !slot->lifecycleRegistered) {
            voice = slot;
            reusedVoiceSlot = true;
            voiceStatePooled = true;
            break;
        }
    }
    if (!voice) {
        try {
            voice = std::make_shared<Detail::AudioVoiceState>();
            if (m_state->voicePool.size() < m_state->maxPooledVoices) {
                m_state->voicePool.emplace_back(voice);
                voiceStatePooled = true;
                ++m_state->voicePoolStats.newlyAllocatedVoices;
                m_state->voicePoolStats.pooledSlots = m_state->voicePool.size();
                m_state->voicePoolStats.peakPooledSlots = (std::max)(
                    m_state->voicePoolStats.peakPooledSlots, m_state->voicePoolStats.pooledSlots);
            } else {
                ++m_state->voicePoolStats.poolMisses;
            }
        } catch (...) {
            m_state->lastError = "Voice pool could not allocate a state slot.";
            m_state->lastErrorInfo = {AudioPlaybackErrorCode::EngineUnavailable, 0, m_state->lastError, utf8Path};
            return {};
        }
    }
    voice->ResetForReuseLocked(m_state);
    if (voice->identity == 0) {
        m_state->lastError = "Voice identity space is exhausted.";
        m_state->lastErrorInfo = {AudioPlaybackErrorCode::EngineUnavailable, 0, m_state->lastError, utf8Path};
        return {};
    }
    voice->sourcePath = utf8Path;
    voice->metadata = options.metadata;
    std::string selectedBus = options.bus;
    const AudioVoiceRoutingRule* selectedRule = nullptr;
    for (const auto& rule : m_state->voiceRoutingRules) {
        const bool matches = (rule.genre.empty() || rule.genre == options.metadata.genre) &&
            (rule.category.empty() || rule.category == options.concurrencyCategory) &&
            (rule.source.empty() || rule.source == options.concurrencySource);
        if (matches && (selectedRule == nullptr || rule.priority > selectedRule->priority))
            selectedRule = &rule;
    }
    ++m_state->voiceRoutingStats.voicesEvaluated;
    if (selectedRule) {
        selectedBus = selectedRule->targetBus;
        ++m_state->voiceRoutingStats.voicesRouted;
    } else {
        ++m_state->voiceRoutingStats.unmatchedVoices;
    }
    voice->busName = selectedBus;
    voice->baseBusName = selectedBus;
    voice->requestedBusName = options.bus;
    voice->streamSource = options.stream;
    voice->looping = options.looping;
    voice->minDistance = options.minDistance;
    voice->dopplerFactor = options.dopplerFactor;
    const ma_uint64 currentEngineFrame = ma_engine_get_time_in_pcm_frames(&m_state->engine);
    if (options.startAtEngineFrame && *options.startAtEngineFrame < currentEngineFrame) {
        m_state->lastError = "Scheduled playback frame is earlier than the current engine clock.";
        return {};
    }
    std::shared_ptr<Detail::AudioVoiceState> lowestPriorityVoice;
    Detail::AudioVoiceStealCandidate lowestVictimRank{};
    float lowestVictimAudibility = 1.0f;
    float lowestVictimDistance = 0.0f;
    bool selectedByAudibility = false;
    bool selectedByAge = false;
    std::size_t activeVoiceCount = 0;
    for (auto it = m_state->voices.begin(); it != m_state->voices.end();)
    {
        auto existing = it->lock();
        if (!existing || !existing->initialized.load(std::memory_order_acquire))
        {
            it = m_state->voices.erase(it);
            continue;
        }
        // Reclaim completed one-shots even if callers retain their handles.
        if (existing->playbackState == AudioPlaybackState::Playing && ma_sound_at_end(&existing->sound)) {
            (void)TransitionVoiceStateLocked(*m_state, *existing, AudioPlaybackState::Finished);
            RecordPlaybackHistoryLocked(*m_state, *existing);
            PublishPlaybackEventLocked(*m_state, *existing, AudioPlaybackEventType::Finished);
        }
        if (existing->playbackState == AudioPlaybackState::Finished)
        {
            existing->DestroyLocked();
            it = m_state->voices.erase(it);
            continue;
        }
        if (existing->playbackState != AudioPlaybackState::Virtualized)
            ++activeVoiceCount;
        if (!existing->stealable)
        {
            ++m_state->voiceStealingStats.protectedVoicesSkipped;
        }
        else if (existing->playbackState != AudioPlaybackState::Playing)
        {
            // Paused and future-scheduled voices are reservations, not victims.
            ++m_state->voiceStealingStats.pausedOrScheduledVoicesSkipped;
        }
        else
        {
            auto& stealing = m_state->voiceStealingStats;
            ++stealing.candidateEvaluations;
            const float dx = existing->position[0] - m_state->listenerPosition[0];
            const float dy = existing->position[1] - m_state->listenerPosition[1];
            const float dz = existing->position[2] - m_state->listenerPosition[2];
            const float distance = std::sqrt(dx * dx + dy * dy + dz * dz);
            const float estimatedAudibility = EstimateVoiceAudibility(*m_state, *existing);
            ++stealing.eligibleVictims;
            const Detail::AudioVoiceStealCandidate candidateRank{
                existing->priority, estimatedAudibility,
                existing->startEngineFrame, existing->identity};
            const bool lowerPriority = !lowestPriorityVoice ||
                Detail::IsBetterVoiceStealVictim(candidateRank, lowestVictimRank);
            const bool samePriorityQuieter = lowestPriorityVoice &&
                candidateRank.priority == lowestVictimRank.priority &&
                candidateRank.audibility < lowestVictimRank.audibility;
            const bool deterministicTieBreak = lowestPriorityVoice &&
                candidateRank.priority == lowestVictimRank.priority &&
                candidateRank.audibility == lowestVictimRank.audibility &&
                (candidateRank.startEngineFrame < lowestVictimRank.startEngineFrame ||
                    (candidateRank.startEngineFrame == lowestVictimRank.startEngineFrame &&
                        candidateRank.voiceIdentity < lowestVictimRank.voiceIdentity));
            if (lowerPriority) {
                selectedByAudibility = samePriorityQuieter;
                selectedByAge = deterministicTieBreak;
                lowestPriorityVoice = existing;
                lowestVictimRank = candidateRank;
                lowestVictimAudibility = estimatedAudibility;
                lowestVictimDistance = distance;
            }
        }
        ++it;
    }
    std::shared_ptr<Detail::AudioVoiceState> concurrencyVictim;
    auto scopeKey = [](AudioConcurrencyScope scope, const std::string& key) {
        return std::to_string(static_cast<unsigned int>(scope)) + ":" + key;
    };
    const std::array<std::pair<AudioConcurrencyScope, const std::string*>, 3> identities{{
        {AudioConcurrencyScope::Source, &options.concurrencySource},
        {AudioConcurrencyScope::Category, &options.concurrencyCategory},
        {AudioConcurrencyScope::Group, &options.concurrencyGroup}
    }};
    for (const auto& identity : identities) {
        if (identity.second->empty()) continue;
        const auto ruleIt = m_state->concurrencyRules.find(scopeKey(identity.first, *identity.second));
        if (ruleIt == m_state->concurrencyRules.end()) continue;
        ++m_state->concurrencyStats.activeRuleChecks;
        const auto& rule = ruleIt->second;
        std::vector<std::shared_ptr<Detail::AudioVoiceState>> members;
        for (const auto& weak : m_state->voices) {
            auto existing = weak.lock();
            if (!existing || !existing->initialized.load(std::memory_order_acquire) ||
                existing->playbackState == AudioPlaybackState::Finished ||
                existing->playbackState == AudioPlaybackState::Stopped ||
                existing->playbackState == AudioPlaybackState::Failed ||
                existing->playbackState == AudioPlaybackState::Invalidated) continue;
            const std::string* existingKey = identity.first == AudioConcurrencyScope::Source
                ? &existing->concurrencySource
                : identity.first == AudioConcurrencyScope::Category
                    ? &existing->concurrencyCategory : &existing->concurrencyGroup;
            if (*existingKey == *identity.second) members.push_back(std::move(existing));
        }
        if (members.size() < rule.maxInstances) continue;
        if (options.startAtEngineFrame || rule.policy == AudioConcurrencyPolicy::RejectNew) {
            ++m_state->concurrencyStats.ruleRejections;
            m_state->lastError = "Audio concurrency rule rejected the requested instance.";
            return {};
        }
        std::shared_ptr<Detail::AudioVoiceState> candidate;
        for (const auto& member : members) {
            if (!member->stealable || member->playbackState != AudioPlaybackState::Playing) continue;
            bool betterCandidate = !candidate;
            if (candidate && rule.policy == AudioConcurrencyPolicy::ReplaceOldest) {
                betterCandidate = member->startEngineFrame < candidate->startEngineFrame ||
                    (member->startEngineFrame == candidate->startEngineFrame &&
                        member->identity < candidate->identity);
            } else if (candidate && rule.policy == AudioConcurrencyPolicy::ReplaceLowestPriority) {
                const Detail::AudioVoiceStealCandidate memberRank{
                    member->priority, EstimateVoiceAudibility(*m_state, *member),
                    member->startEngineFrame, member->identity};
                const Detail::AudioVoiceStealCandidate currentRank{
                    candidate->priority, EstimateVoiceAudibility(*m_state, *candidate),
                    candidate->startEngineFrame, candidate->identity};
                betterCandidate = Detail::IsBetterVoiceStealVictim(memberRank, currentRank);
            }
            if (betterCandidate) candidate = member;
        }
        if (!candidate || (rule.policy == AudioConcurrencyPolicy::ReplaceLowestPriority &&
            options.priority <= candidate->priority) || (concurrencyVictim && concurrencyVictim != candidate)) {
            ++m_state->concurrencyStats.ruleRejections;
            m_state->lastError = "Concurrency limit reached; no single eligible victim satisfies all active rules.";
            return {};
        }
        concurrencyVictim = std::move(candidate);
    }
    if (activeVoiceCount >= m_state->maxVoices && !concurrencyVictim)
    {
        ++m_state->voiceStealingStats.stealAttempts;
        // A future start cannot evict a live voice before its scheduled frame.
        if (options.startAtEngineFrame || !lowestPriorityVoice ||
            !Detail::CanStealForIncomingPriority(options.priority, lowestPriorityVoice->priority))
        {
            ++m_state->voiceStealingStats.rejectedAtCapacity;
            ++m_state->voiceStealingStats.noEligibleVictimRejections;
            ++m_state->voiceAllocationStats.voiceLimitRejections;
            m_state->lastError = "Audio voice budget is full; no eligible lower-priority voice can be stolen.";
            m_state->lastErrorInfo = {AudioPlaybackErrorCode::VoiceLimitReached, 0, m_state->lastError, utf8Path};
            return {};
        }
    }
    voice->priority = options.priority;
    voice->stealable = options.stealable;
    voice->virtualizable = options.virtualizable;
    voice->concurrencySource = options.concurrencySource;
    voice->concurrencyCategory = options.concurrencyCategory;
    voice->concurrencyGroup = options.concurrencyGroup;
    if (!voice->concurrencyGroup.empty()) {
        // Materialize the group on first membership so live queries work even
        // before any explicit group control has been issued.
        const auto& group = m_state->voiceGroups[voice->concurrencyGroup];
        voice->groupGain = group.volume;
        voice->groupMuted = group.muted;
    }
    voice->position = options.position;
    const float sourceDirectionLength = std::sqrt(options.direction[0]*options.direction[0] +
        options.direction[1]*options.direction[1] + options.direction[2]*options.direction[2]);
    voice->direction = {options.direction[0]/sourceDirectionLength,
        options.direction[1]/sourceDirectionLength, options.direction[2]/sourceDirectionLength};
    voice->velocity = options.velocity;
    voice->maxDistance = options.maxDistance;
    voice->pitch = options.pitch;
    voice->startEngineFrame = options.startAtEngineFrame.value_or(currentEngineFrame);
    const ma_uint32 flags = options.stream ? MA_SOUND_FLAG_STREAM : 0;
    const auto busIt = m_state->buses.find(selectedBus);
    if (busIt == m_state->buses.end() || !busIt->second->initialized) { m_state->lastError = "Resolved voice routing bus does not exist."; m_state->lastErrorInfo = {AudioPlaybackErrorCode::BusUnavailable, 0, m_state->lastError, utf8Path}; return {}; }
    const std::uint64_t perDecoderReservationBytes = options.stream
        ? m_state->streamVoiceReservationBytes : m_state->decodedVoiceReservationBytes;
    // PlayFile creates a spatial and a NO_SPATIALIZATION native sound for the
    // same logical voice. Both own decoder/resource-manager state.
    if (perDecoderReservationBytes > (std::numeric_limits<std::uint64_t>::max)() / 2u) {
        m_state->lastError = "Audio decoder reservation calculation overflowed.";
        m_state->lastErrorInfo = {AudioPlaybackErrorCode::MemoryBudgetExceeded, 0, m_state->lastError, utf8Path};
        return {};
    }
    const std::uint64_t decoderReservationBytes = perDecoderReservationBytes * 2u;
    // Pooled objects and their shared_ptr index storage are pre-reserved in
    // engineOwnedBytes. Only an overflow voice outside that bounded pool needs
    // a per-admission state charge.
    const std::uint64_t voiceStateReservationBytes = voiceStatePooled
        ? 0 : static_cast<std::uint64_t>(sizeof(Detail::AudioVoiceState));
    const std::uint64_t spatialStateReservationBytes =
        (!voiceStatePooled && (options.spatialized || options.spatialBlend > 0.0f))
        ? static_cast<std::uint64_t>(sizeof(AudioVoiceSpatialState)) : 0;
    if (decoderReservationBytes > (std::numeric_limits<std::uint64_t>::max)() -
        voiceStateReservationBytes) {
        m_state->lastError = "Audio voice memory reservation calculation overflowed.";
        m_state->lastErrorInfo = {AudioPlaybackErrorCode::MemoryBudgetExceeded, 0, m_state->lastError, utf8Path};
        return {};
    }
    const std::uint64_t reservationBytes = decoderReservationBytes + voiceStateReservationBytes;
    auto& memoryBudget = m_state->memoryBudgetStats;
    if (reservationBytes > memoryBudget.budgetBytes ||
        memoryBudget.committedBytes > memoryBudget.budgetBytes - reservationBytes) {
        ++memoryBudget.rejectedVoiceRequests;
        ++m_state->voiceAllocationStats.memoryBudgetRejections;
        memoryBudget.withinBudget = false;
        m_state->lastError = "Audio memory budget exhausted; playback voice reservation was rejected.";
        m_state->lastErrorInfo = {AudioPlaybackErrorCode::MemoryBudgetExceeded, 0, m_state->lastError, utf8Path};
        return {};
    }
    voice->memoryReservationBytes = reservationBytes;
    voice->memoryDecoderReservationBytes = decoderReservationBytes;
    voice->memoryStateReservationBytes = voiceStateReservationBytes;
    voice->memorySpatialReservationBytes = spatialStateReservationBytes;
    voice->memoryReservationActive = true;
    memoryBudget.committedBytes += reservationBytes;
    memoryBudget.reservedVoiceBytes += reservationBytes;
    memoryBudget.decoderReservationBytes += decoderReservationBytes;
    memoryBudget.voiceStateReservationBytes += voiceStateReservationBytes;
    memoryBudget.spatialStateReservationBytes += spatialStateReservationBytes;
    ++memoryBudget.currentVoiceReservations;
    if (options.stream) {
        ++memoryBudget.streamVoiceReservations;
        memoryBudget.streamingBufferReservationBytes += decoderReservationBytes;
    } else {
        ++memoryBudget.decodedVoiceReservations;
        memoryBudget.decodedBufferReservationBytes += decoderReservationBytes;
    }
    memoryBudget.peakCommittedBytes = (std::max)(memoryBudget.peakCommittedBytes, memoryBudget.committedBytes);
    memoryBudget.withinBudget = true;
    ma_result result = ma_sound_init_from_file(&m_state->engine, utf8Path.c_str(), flags,
        &busIt->second->group, nullptr, &voice->sound);
    if (result != MA_SUCCESS) { m_state->lastError = std::string("Decoder rejected source file: ") + ma_result_description(result); m_state->lastErrorInfo = {AudioPlaybackErrorCode::SourceFileRejected, static_cast<std::int32_t>(result), m_state->lastError, utf8Path}; return {}; }
    voice->initialized.store(true, std::memory_order_release);
    ++m_state->resourceOwnershipStats.nativeSoundsAcquired;
    ++m_state->resourceOwnershipStats.activeNativeSounds;
    m_state->resourceOwnershipStats.peakActiveNativeSounds =
        (std::max)(m_state->resourceOwnershipStats.peakActiveNativeSounds,
            m_state->resourceOwnershipStats.activeNativeSounds);
    ma_format nativeSourceFormat = ma_format_unknown;
    ma_uint32 nativeSourceChannels = 0;
    ma_uint32 nativeSourceSampleRate = 0;
    if (ma_sound_get_data_format(&voice->sound, &nativeSourceFormat,
            &nativeSourceChannels, &nativeSourceSampleRate, nullptr, 0) != MA_SUCCESS) {
        voice->DestroyLocked();
        m_state->lastError = "The decoder did not expose the original source PCM format.";
        m_state->lastErrorInfo = {AudioPlaybackErrorCode::DecoderInitializationFailed,
            MA_ERROR, m_state->lastError, utf8Path};
        return {};
    }
    AudioSampleFormat mappedSourceFormat = AudioSampleFormat::Unknown;
    switch (nativeSourceFormat) {
    case ma_format_u8: mappedSourceFormat = AudioSampleFormat::Unsigned8; break;
    case ma_format_s16: mappedSourceFormat = AudioSampleFormat::Signed16; break;
    case ma_format_s24: mappedSourceFormat = AudioSampleFormat::Signed24; break;
    case ma_format_s32: mappedSourceFormat = AudioSampleFormat::Signed32; break;
    case ma_format_f32: mappedSourceFormat = AudioSampleFormat::Float32; break;
    default: break;
    }
    voice->sourceFormat = {mappedSourceFormat, nativeSourceSampleRate, nativeSourceChannels};
    if (!voice->sourceFormat.IsValid()) {
        voice->DestroyLocked();
        voice->sourceFormat = {};
        m_state->lastError = "The decoder returned an unsupported or invalid original source PCM format.";
        m_state->lastErrorInfo = {AudioPlaybackErrorCode::DecoderInitializationFailed,
            MA_INVALID_DATA, m_state->lastError, utf8Path};
        return {};
    }
    result = ma_sound_init_from_file(&m_state->engine, utf8Path.c_str(),
        flags | MA_SOUND_FLAG_NO_SPATIALIZATION, &busIt->second->group, nullptr, &voice->nonSpatialSound);
    if (result != MA_SUCCESS) { voice->DestroyLocked(); m_state->lastError = std::string("Non-spatial decoder initialization failed: ") + ma_result_description(result); m_state->lastErrorInfo = {AudioPlaybackErrorCode::DecoderInitializationFailed, static_cast<std::int32_t>(result), m_state->lastError, utf8Path}; return {}; }
    voice->nonSpatialInitialized = true;
    ++m_state->resourceOwnershipStats.nativeSoundsAcquired;
    ++m_state->resourceOwnershipStats.activeNativeSounds;
    m_state->resourceOwnershipStats.peakActiveNativeSounds =
        (std::max)(m_state->resourceOwnershipStats.peakActiveNativeSounds,
            m_state->resourceOwnershipStats.activeNativeSounds);
    voice->volume = options.volume;
    voice->spatialBlend = options.spatialBlend < 0.0f ? (options.spatialized ? 1.0f : 0.0f) : options.spatialBlend;
    voice->priority = options.priority;
    ma_sound_set_pitch(&voice->sound, options.pitch);
    ma_sound_set_pitch(&voice->nonSpatialSound, options.pitch);
    ma_sound_set_looping(&voice->sound, options.looping ? MA_TRUE : MA_FALSE);
    ma_sound_set_looping(&voice->nonSpatialSound, options.looping ? MA_TRUE : MA_FALSE);
    ma_sound_set_position(&voice->sound, options.position[0], options.position[1], options.position[2]);
    ma_sound_set_direction(&voice->sound, voice->direction[0], voice->direction[1], voice->direction[2]);
    ma_sound_set_velocity(&voice->sound, options.velocity[0], options.velocity[1], options.velocity[2]);
    ma_sound_set_min_distance(&voice->sound, options.minDistance);
    ma_sound_set_max_distance(&voice->sound, options.maxDistance);
    ma_sound_set_doppler_factor(&voice->sound, options.dopplerFactor);
    ApplySpatialBlendGains(*voice);
    if (options.startAtEngineFrame) {
        if (*options.startAtEngineFrame < ma_engine_get_time_in_pcm_frames(&m_state->engine)) {
            voice->DestroyLocked();
            m_state->lastError = "Scheduled playback frame elapsed while the source was being initialized.";
            return {};
        }
        ma_sound_set_start_time_in_pcm_frames(&voice->sound, *options.startAtEngineFrame);
        ma_sound_set_start_time_in_pcm_frames(&voice->nonSpatialSound, *options.startAtEngineFrame);
    }
    result = ma_sound_start(&voice->sound);
    if (result == MA_SUCCESS) result = ma_sound_start(&voice->nonSpatialSound);
    if (result != MA_SUCCESS) { voice->DestroyLocked(); m_state->lastError = std::string("Playback start failed: ") + ma_result_description(result); m_state->lastErrorInfo = {AudioPlaybackErrorCode::PlaybackStartFailed, static_cast<std::int32_t>(result), m_state->lastError, utf8Path}; return {}; }
    (void)TransitionVoiceStateLocked(*m_state, *voice,
        options.startAtEngineFrame ? AudioPlaybackState::Scheduled : AudioPlaybackState::Playing);
    voice->scheduledStartFrame = options.startAtEngineFrame.value_or(0);
    try {
        const bool alreadyTracked = std::any_of(m_state->voices.begin(), m_state->voices.end(),
            [&](const auto& weak) { return weak.lock() == voice; });
        if (!alreadyTracked) m_state->voices.emplace_back(voice);
    } catch (...) { voice->DestroyLocked(); throw; }
    voice->lifecycleRegistered = true;
    PublishPlaybackEventLocked(*m_state, *voice, AudioPlaybackEventType::Created);
    PublishPlaybackEventLocked(*m_state, *voice, options.startAtEngineFrame
        ? AudioPlaybackEventType::Scheduled : AudioPlaybackEventType::Started);
    if (reusedVoiceSlot) ++m_state->voicePoolStats.reusedVoices;
    ++m_state->voiceLifecycleStats.voicesCreated;
    ++m_state->voiceLifecycleStats.activeVoices;
    m_state->voiceLifecycleStats.peakActiveVoices = std::max(
        m_state->voiceLifecycleStats.peakActiveVoices, m_state->voiceLifecycleStats.activeVoices);
    // Commit concurrency and global voice-budget replacements only after the
    // new voice is fully initialized, started, and registered.
    if (concurrencyVictim) {
        concurrencyVictim->DestroyLocked();
        ++m_state->concurrencyStats.replacements;
    }
    if (activeVoiceCount >= m_state->maxVoices && !concurrencyVictim && lowestPriorityVoice)
    {
        m_state->voiceStealingStats.lastSelectedPriority = lowestPriorityVoice->priority;
        m_state->voiceStealingStats.lastSelectedAudibility = lowestVictimAudibility;
        m_state->voiceStealingStats.lastSelectedDistance = lowestVictimDistance;
        if (selectedByAudibility) ++m_state->voiceStealingStats.selectedByLowerAudibility;
        if (selectedByAge) ++m_state->voiceStealingStats.selectedByAgeTieBreak;
        lowestPriorityVoice->DestroyLocked();
        ++m_state->voiceStealingStats.voicesStolen;
        ++m_state->voiceAllocationStats.voicesStolenForCapacity;
    }
    const auto liveVoiceCount = activeVoiceCount + 1 - (concurrencyVictim ? 1u : 0u)
        - ((activeVoiceCount >= m_state->maxVoices && !concurrencyVictim && lowestPriorityVoice) ? 1u : 0u);
    m_state->voiceStealingStats.peakActiveVoices =
        (std::max)(m_state->voiceStealingStats.peakActiveVoices,
            static_cast<std::uint64_t>(liveVoiceCount));
    const auto historyEntry = std::find_if(m_state->playbackHistory.begin(), m_state->playbackHistory.end(),
        [&](const AudioPlaybackHistoryEntry& item) { return item.sourcePath == utf8Path; });
    if (historyEntry != m_state->playbackHistory.end()) {
        ++historyEntry->playCount;
        historyEntry->completed = false;
        historyEntry->positionFrames = 0;
    }
    m_state->lastError.clear();
    m_state->lastErrorInfo = {};
    allocationRequest.granted = true;
    ++m_state->voiceAllocationStats.allocationsGranted;
    m_state->voiceAllocationStats.activeVoiceSlots = liveVoiceCount;
    m_state->voiceAllocationStats.peakActiveVoiceSlots = (std::max)(
        m_state->voiceAllocationStats.peakActiveVoiceSlots,
        m_state->voiceAllocationStats.activeVoiceSlots);
    return AudioVoice(std::move(voice));
}

std::uint64_t AudioEngine::GetId() const noexcept {
    return m_state ? m_state->identity : 0;
}
bool AudioEngine::OwnsVoice(const AudioVoice& voice) const noexcept {
    if (!m_state || !voice.m_state) return false;
    std::scoped_lock lock(m_state->mutex);
    auto& stats = m_state->ownershipStats;
    ++stats.ownershipChecks;
    const auto voiceOwner = voice.m_state->owner.lock();
    const bool owned = m_state->initialized && voiceOwner == m_state &&
        voice.m_state->ownerEngineIdentity == m_state->identity &&
        voice.m_state->lifecycleRegistered &&
        voice.m_state->playbackState != AudioPlaybackState::Invalidated;
    if (owned) ++stats.acceptedOwnershipChecks;
    else if (voiceOwner != m_state || voice.m_state->ownerEngineIdentity != m_state->identity)
        ++stats.rejectedForeignOwnership;
    return owned;
}
AudioVoiceOwnershipStats AudioEngine::GetVoiceOwnershipStats() const noexcept {
    if (!m_state) return {};
    std::scoped_lock lock(m_state->mutex);
    auto stats = m_state->ownershipStats;
    stats.ownerEngineId = m_state->identity;
    stats.activeOwnedVoices = 0;
    for (const auto& weak : m_state->voices) {
        const auto voice = weak.lock();
        if (voice && voice->ownerEngineIdentity == m_state->identity &&
            voice->lifecycleRegistered && voice->playbackState != AudioPlaybackState::Invalidated)
            ++stats.activeOwnedVoices;
    }
    return stats;
}
std::uint64_t AudioVoice::GetOwnerEngineId() const noexcept {
    if (!m_state) return 0;
    const auto owner = m_state->owner.lock();
    if (!owner) return 0;
    std::scoped_lock lock(owner->mutex);
    return m_state->lifecycleRegistered && m_state->playbackState != AudioPlaybackState::Invalidated
        ? m_state->ownerEngineIdentity : 0;
}

AudioVoice AudioEngine::FindVoiceById(std::uint64_t voiceId) const noexcept {
    if (!m_state || voiceId == 0) return {};
    std::scoped_lock lock(m_state->mutex);
    if (!m_state->initialized) return {};
    for (const auto& weak : m_state->voices) {
        const auto voice = weak.lock();
        if (voice && voice->identity == voiceId && voice->lifecycleRegistered &&
            voice->initialized.load(std::memory_order_acquire) &&
            voice->playbackState != AudioPlaybackState::Invalidated)
            return AudioVoice(voice);
    }
    return {};
}

std::uint64_t AudioEngine::QueueVoicePlayback(const std::filesystem::path& path,
    const AudioPlaybackOptions& options) {
    if (!m_state || path.empty() || !std::isfinite(options.priority) ||
        options.priority < 0.0f || options.priority > 1.0f) return 0;
    std::error_code ec;
    if (!std::filesystem::is_regular_file(path, ec) || ec) return 0;
    std::scoped_lock lock(m_state->mutex);
    if (!m_state->initialized) return 0;
    auto& stats = m_state->voicePrioritySchedulerStats;
    if (m_state->pendingVoiceRequests.size() >= m_state->maxQueuedVoiceRequests) {
        ++stats.requestsRejected;
        ++stats.queueFullRejections;
        return 0;
    }
    const std::uint64_t id = Detail::AllocateMonotonicAudioIdentity(m_state->nextVoiceRequestId);
    const std::uint64_t sequence = Detail::AllocateMonotonicAudioIdentity(m_state->nextVoiceRequestSequence);
    if (id == 0 || sequence == 0) {
        ++stats.requestsRejected;
        return 0;
    }
    try {
        m_state->pendingVoiceRequests.push_back({id, sequence, path, options});
    } catch (...) {
        ++stats.requestsRejected;
        return 0;
    }
    ++stats.requestsQueued;
    stats.pendingRequests = m_state->pendingVoiceRequests.size();
    stats.peakQueued = (std::max)(stats.peakQueued, static_cast<std::uint64_t>(stats.pendingRequests));
    return id;
}

std::vector<AudioVoicePriorityDispatch> AudioEngine::ProcessVoicePriorityQueue(std::size_t maxDispatches) {
    std::vector<AudioVoicePriorityDispatch> dispatched;
    if (!m_state || maxDispatches == 0) return dispatched;
    for (std::size_t attempt = 0; attempt < maxDispatches; ++attempt) {
        Detail::AudioEngineState::PendingVoiceRequest request;
        bool found = false;
        {
            std::scoped_lock lock(m_state->mutex);
            if (!m_state->initialized || m_state->pendingVoiceRequests.empty()) break;
            const std::uint64_t now = ma_engine_get_time_in_pcm_frames(&m_state->engine);
            auto best = m_state->pendingVoiceRequests.end();
            for (auto it = m_state->pendingVoiceRequests.begin(); it != m_state->pendingVoiceRequests.end(); ++it) {
                if (it->options.startAtEngineFrame && *it->options.startAtEngineFrame > now) continue;
                if (best == m_state->pendingVoiceRequests.end() ||
                    it->options.priority > best->options.priority ||
                    (it->options.priority == best->options.priority && it->sequence < best->sequence))
                    best = it;
            }
            if (best == m_state->pendingVoiceRequests.end()) break;
            request = std::move(*best);
            m_state->pendingVoiceRequests.erase(best);
            m_state->voicePrioritySchedulerStats.pendingRequests = m_state->pendingVoiceRequests.size();
            found = true;
        }
        if (!found) break;
        AudioVoice voice = PlayFile(request.path, request.options);
        if (voice) {
            AudioVoicePriorityDispatch item;
            item.requestId = request.id;
            item.voice = std::move(voice);
            dispatched.push_back(std::move(item));
            std::scoped_lock lock(m_state->mutex);
            auto& stats = m_state->voicePrioritySchedulerStats;
            ++stats.requestsDispatched;
            stats.lastDispatchedRequestId = request.id;
            stats.lastDispatchedPriority = request.options.priority;
            continue;
        }
        const auto error = GetLastErrorInfo();
        std::scoped_lock lock(m_state->mutex);
        auto& stats = m_state->voicePrioritySchedulerStats;
        if (m_state->initialized && error.code == AudioPlaybackErrorCode::VoiceLimitReached &&
            m_state->pendingVoiceRequests.size() < m_state->maxQueuedVoiceRequests) {
            m_state->pendingVoiceRequests.push_back(std::move(request));
            stats.pendingRequests = m_state->pendingVoiceRequests.size();
            ++stats.requestsDeferred;
        } else {
            ++stats.requestsRejected;
        }
        break;
    }
    return dispatched;
}

bool AudioEngine::CancelVoicePlaybackRequest(std::uint64_t requestId) noexcept {
    if (!m_state || requestId == 0) return false;
    std::scoped_lock lock(m_state->mutex);
    const auto it = std::find_if(m_state->pendingVoiceRequests.begin(), m_state->pendingVoiceRequests.end(),
        [&](const auto& request) { return request.id == requestId; });
    if (it == m_state->pendingVoiceRequests.end()) return false;
    m_state->pendingVoiceRequests.erase(it);
    ++m_state->voicePrioritySchedulerStats.requestsCancelled;
    m_state->voicePrioritySchedulerStats.pendingRequests = m_state->pendingVoiceRequests.size();
    return true;
}

AudioVoicePrioritySchedulerStats AudioEngine::GetVoicePrioritySchedulerStats() const noexcept {
    if (!m_state) return {};
    std::scoped_lock lock(m_state->mutex);
    auto stats = m_state->voicePrioritySchedulerStats;
    stats.pendingRequests = m_state->pendingVoiceRequests.size();
    return stats;
}

AudioVoice AudioEngine::QueueGaplessNext(const AudioVoice& current, const std::filesystem::path& nextPath,
    const AudioPlaybackOptions& options) {
    if (!m_state || !current.m_state || current.m_state->owner.lock() != m_state ||
        current.m_state->ownerEngineIdentity != m_state->identity || !current.m_state->lifecycleRegistered ||
        options.startAtEngineFrame.has_value() || options.looping) {
        if (m_state) { std::scoped_lock lock(m_state->mutex); m_state->lastError = "Gapless queue requires a voice from this engine, a non-looping next source, and no explicit start frame."; }
        return {};
    }

    std::uint64_t nextStartFrame = 0;
    {
        std::scoped_lock lock(m_state->mutex);
        const auto& source = *current.m_state;
        if (!m_state->initialized || !source.initialized.load(std::memory_order_acquire) ||
            !source.nonSpatialInitialized || source.playbackState == AudioPlaybackState::Finished ||
            source.playbackState == AudioPlaybackState::Failed ||
            source.playbackState == AudioPlaybackState::Stopped ||
            source.playbackState == AudioPlaybackState::Paused ||
            source.playbackState == AudioPlaybackState::Invalidated ||
            ma_sound_is_looping(&source.sound) == MA_TRUE ||
            source.scheduledStopFrame != 0 || !std::isfinite(source.pitch) || source.pitch <= 0.0f) {
            m_state->lastError = "The current voice cannot provide a finite gapless boundary.";
            return {};
        }

        ma_uint64 lengthFrames = 0;
        ma_uint64 cursorFrames = 0;
        ma_format format = ma_format_unknown;
        ma_uint32 sourceChannels = 0;
        ma_uint32 sourceSampleRate = 0;
        ma_channel channelMap[MA_MAX_CHANNELS]{};
        if (ma_sound_get_length_in_pcm_frames(&source.sound, &lengthFrames) != MA_SUCCESS ||
            ma_sound_get_cursor_in_pcm_frames(&source.sound, &cursorFrames) != MA_SUCCESS ||
            ma_sound_get_data_format(&source.sound, &format, &sourceChannels, &sourceSampleRate,
                channelMap, MA_MAX_CHANNELS) != MA_SUCCESS ||
            sourceSampleRate == 0 || lengthFrames == 0 || cursorFrames > lengthFrames) {
            m_state->lastError = "The current source does not expose a finite PCM duration and format.";
            return {};
        }

        const ma_uint64 engineNow = ma_engine_get_time_in_pcm_frames(&m_state->engine);
        const bool isScheduled = source.playbackState == AudioPlaybackState::Scheduled;
        const ma_uint64 baseFrame = isScheduled ? source.startEngineFrame : engineNow;
        const ma_uint64 remainingSourceFrames = isScheduled ? lengthFrames : (lengthFrames - cursorFrames);
        const long double engineFramesExact =
            (static_cast<long double>(remainingSourceFrames) *
             static_cast<long double>(ma_engine_get_sample_rate(&m_state->engine))) /
            (static_cast<long double>(sourceSampleRate) * static_cast<long double>(source.pitch));
        if (!std::isfinite(static_cast<double>(engineFramesExact)) || engineFramesExact < 1.0L ||
            engineFramesExact > static_cast<long double>((std::numeric_limits<ma_uint64>::max)() - baseFrame)) {
            m_state->lastError = "The current source duration cannot be represented on the engine PCM clock.";
            return {};
        }
        const ma_uint64 durationFrames = static_cast<ma_uint64>(std::ceil(engineFramesExact));
        nextStartFrame = baseFrame + durationFrames;
        if (nextStartFrame <= engineNow) {
            m_state->lastError = "The current source ended before the next source could be scheduled.";
            return {};
        }
    }

    AudioPlaybackOptions nextOptions = options;
    nextOptions.startAtEngineFrame = nextStartFrame;
    AudioVoice next = PlayFile(nextPath, nextOptions);
    if (!next && m_state) {
        std::scoped_lock lock(m_state->mutex);
        if (m_state->lastError.empty()) m_state->lastError = "The next source could not be preloaded for gapless playback.";
    }
    return next;
}

std::vector<std::string> AudioEngine::GetBusNames() const {
    std::vector<std::string> names;
    if (!m_state) return names;
    std::scoped_lock lock(m_state->mutex);
    if (!m_state->initialized) return names;
    names.reserve(m_state->buses.size());
    for (const auto& entry : m_state->buses) names.push_back(entry.first);
    std::sort(names.begin(), names.end());
    return names;
}
bool AudioEngine::GetBusDspEffectConfig(const std::string& name, std::size_t index,
    AudioDspChain::EffectConfig& config) const noexcept {
    if (!m_state) return false;
    std::scoped_lock lock(m_state->mutex);
    const auto it = m_state->buses.find(name);
    return m_state->initialized && it != m_state->buses.end() &&
        it->second->dspChain && it->second->dspChain->GetEffectConfig(index, config);
}

namespace { void RefreshBusMix(Detail::AudioEngineState& state) noexcept; }

AudioBusId AudioEngine::CreateBus(const AudioBusConfig& config) {
    if (!m_state || config.name.empty() || config.name == "Master" || !std::isfinite(config.volume) || config.volume < 0.0f) return 0;
    std::scoped_lock lock(m_state->mutex); if (!m_state->initialized || m_state->buses.contains(config.name)) return 0;
    const auto parent = m_state->buses.find(config.parent); if (parent == m_state->buses.end() || m_state->nextBusId == 0) return 0;
    auto bus = std::make_unique<Detail::AudioBusState>(ma_engine_get_sample_rate(&m_state->engine),
        ma_engine_get_channels(&m_state->engine));
    bus->name = config.name; bus->parentName = config.parent; bus->id = m_state->nextBusId++; bus->baseVolume = config.volume;
    if (m_state->nextCommandSlot >= m_state->maxBusSlots ||
        m_state->nextCommandSlot >= FixedMemoryPool::MaxBlocks) return 0;
    bus->dspNode.commandSlot = m_state->nextCommandSlot;
    bus->dspNode.commandGeneration = m_state->commandGeneration;
    bus->scratchBuffer = static_cast<float*>(m_state->audioScratchPool.TryAcquire());
    if (bus->scratchBuffer == nullptr) {
        m_state->lastError = "Fixed audio scratch pool is exhausted; increase AudioEngineConfig::maxBuses.";
        return 0;
    }
    ma_result result = ma_sound_group_init(&m_state->engine, 0, nullptr, &bus->group);
    if (result == MA_SUCCESS) {
        bus->initialized = true;
        result = Detail::InitializeBusDspNode(&m_state->engine, bus->dspNode, *bus->dspChain,
            bus->scratchBuffer, reinterpret_cast<ma_node*>(&parent->second->group));
    }
    if (result == MA_SUCCESS) {
        result = ma_node_attach_output_bus(reinterpret_cast<ma_node*>(&bus->group), 0,
            reinterpret_cast<ma_node*>(&bus->dspNode), 0);
    }
    if (result != MA_SUCCESS) {
        if (bus->dspNode.commandSlot < m_state->commandBusNodes.size())
            m_state->commandBusNodes[bus->dspNode.commandSlot].store(nullptr, std::memory_order_release);
        if (bus->dspNode.initialized) {
            ma_node_uninit(reinterpret_cast<ma_node*>(&bus->dspNode), nullptr);
            while (bus->dspNode.activeReaders.load(std::memory_order_seq_cst) != 0) std::this_thread::yield();
        }
        if (bus->initialized) ma_sound_group_uninit(&bus->group);
        (void)m_state->audioScratchPool.Release(bus->scratchBuffer);
        bus->scratchBuffer = nullptr;
        m_state->lastError = ma_result_description(result); return 0;
    }
    ma_sound_group_set_volume(&bus->group, config.volume);
    const auto id = bus->id;
    const std::string& busName = bus->name;
    try {
        auto inserted = m_state->buses.try_emplace(busName);
        if (!inserted.second) {
            const auto slot = bus->dspNode.commandSlot;
            m_state->commandBusNodes[slot].store(nullptr, std::memory_order_release);
            ma_node_uninit(reinterpret_cast<ma_node*>(&bus->dspNode), nullptr);
            bus->dspNode.initialized = false;
            while (bus->dspNode.activeReaders.load(std::memory_order_seq_cst) != 0) std::this_thread::yield();
            ma_sound_group_uninit(&bus->group);
            (void)m_state->audioScratchPool.Release(bus->scratchBuffer);
            bus->scratchBuffer = nullptr;
            return 0;
        }
        inserted.first->second = std::move(bus);
        auto* registeredBus = inserted.first->second.get();
        const auto slot = registeredBus->dspNode.commandSlot;
        m_state->commandBusIds[slot].store(registeredBus->id, std::memory_order_relaxed);
        m_state->commandBusGenerations[slot].store(m_state->commandGeneration, std::memory_order_relaxed);
        m_state->commandBusNodes[slot].store(&registeredBus->dspNode, std::memory_order_release);
    } catch (...) {
        const auto slot = bus->dspNode.commandSlot;
        m_state->commandBusNodes[slot].store(nullptr, std::memory_order_release);
        if (bus->dspNode.initialized) {
            ma_node_uninit(reinterpret_cast<ma_node*>(&bus->dspNode), nullptr);
            bus->dspNode.initialized = false;
            while (bus->dspNode.activeReaders.load(std::memory_order_seq_cst) != 0) std::this_thread::yield();
        }
        if (bus->initialized) ma_sound_group_uninit(&bus->group);
        (void)m_state->audioScratchPool.Release(bus->scratchBuffer);
        bus->scratchBuffer = nullptr;
        return 0;
    }
    ++m_state->nextCommandSlot;
    RefreshBusMix(*m_state);
    m_state->lastError.clear();
    return id;
}
bool AudioEngine::SetBusAcousticEnvironment(const std::string& name,
    const AudioAcousticEnvironment& environment) {
    if (!m_state || name.empty() || !std::isfinite(environment.wet) ||
        !std::isfinite(environment.dry) || !std::isfinite(environment.decaySeconds) ||
        !std::isfinite(environment.roomWidth) || !std::isfinite(environment.highFrequencyDampingHz) ||
        environment.wet < 0.0f || environment.wet > 1.0f || environment.dry < 0.0f ||
        environment.dry > 2.0f || environment.decaySeconds < 0.05f ||
        environment.decaySeconds > 10.0f || environment.roomWidth < 0.0f ||
        environment.roomWidth > 1.0f || environment.highFrequencyDampingHz < 20.0f)
        return false;
    std::scoped_lock lock(m_state->mutex);
    if (!m_state->initialized) return false;
    const auto found = m_state->buses.find(name);
    if (found == m_state->buses.end()) return false;
    auto& bus = *found->second;
    const float nyquist = static_cast<float>(bus.sampleRate) * 0.49f;
    if (environment.highFrequencyDampingHz >= nyquist) return false;
    AudioDspChain::EffectConfig reverb{};
    reverb.type = AudioDspChain::EffectType::RoomReverb;
    reverb.enabled = environment.enabled;
    reverb.wet = environment.wet;
    reverb.dry = environment.dry;
    reverb.decaySeconds = environment.decaySeconds;
    reverb.roomWidth = environment.roomWidth;
    AudioDspChain::EffectConfig damping{};
    damping.type = AudioDspChain::EffectType::LowPass;
    damping.enabled = environment.enabled;
    damping.frequencyHz = environment.highFrequencyDampingHz;
    damping.q = 0.707f;
    try {
        const bool replaced = Detail::ReplaceBusDspChain(bus, [&](AudioDspChain& chain) {
            if (bus.acousticEnvironmentConfigured) {
                return chain.SetEffect(bus.acousticReverbIndex, reverb) &&
                    chain.SetEffect(bus.acousticDampingIndex, damping);
            }
            std::size_t reverbIndex = 0, dampingIndex = 0;
            if (!chain.AddEffect(reverb, reverbIndex)) return false;
            if (!chain.AddEffect(damping, dampingIndex)) {
                (void)chain.RemoveEffect(reverbIndex);
                return false;
            }
            bus.acousticReverbIndex = reverbIndex;
            bus.acousticDampingIndex = dampingIndex;
            return true;
        });
        if (!replaced) return false;
        bus.acousticEnvironment = environment;
        bus.acousticEnvironmentConfigured = true;
        return true;
    } catch (...) {
        return false;
    }
}

bool AudioEngine::GetBusAcousticEnvironment(const std::string& name,
    AudioAcousticEnvironment& environment) const noexcept {
    if (!m_state) return false;
    std::scoped_lock lock(m_state->mutex);
    if (!m_state->initialized) return false;
    const auto found = m_state->buses.find(name);
    if (found == m_state->buses.end() || !found->second->acousticEnvironmentConfigured) return false;
    environment = found->second->acousticEnvironment;
    return true;
}

bool AudioEngine::ResetBusAcousticEnvironment(const std::string& name) {
    if (!m_state) return false;
    std::scoped_lock lock(m_state->mutex);
    if (!m_state->initialized) return false;
    const auto found = m_state->buses.find(name);
    if (found == m_state->buses.end() || !found->second->acousticEnvironmentConfigured) return false;
    auto& bus = *found->second;
    try {
        const std::size_t highIndex = (std::max)(bus.acousticReverbIndex, bus.acousticDampingIndex);
        const std::size_t lowIndex = (std::min)(bus.acousticReverbIndex, bus.acousticDampingIndex);
        const bool replaced = Detail::ReplaceBusDspChain(bus, [&](AudioDspChain& chain) {
            return chain.RemoveEffect(highIndex) && chain.RemoveEffect(lowIndex);
        });
        if (!replaced) return false;
        bus.acousticEnvironmentConfigured = false;
        bus.acousticReverbIndex = 0;
        bus.acousticDampingIndex = 0;
        bus.acousticEnvironment = {};
        return true;
    } catch (...) {
        return false;
    }
}

bool AudioEngine::SetAcousticGeometry(std::vector<AudioAcousticTriangle> triangles) {
    if (triangles.capacity() >
        (std::numeric_limits<std::uint64_t>::max)() / sizeof(AudioAcousticTriangle)) return false;
    const std::uint64_t newGeometryBytes =
        static_cast<std::uint64_t>(triangles.capacity()) * sizeof(AudioAcousticTriangle);
    for (const auto& t : triangles) {
        if (!IsFiniteVector(t.a) || !IsFiniteVector(t.b) || !IsFiniteVector(t.c) ||
            !std::isfinite(t.absorption) || t.absorption < 0.0f || t.absorption > 1.0f) return false;
        const float ux=t.b[0]-t.a[0], uy=t.b[1]-t.a[1], uz=t.b[2]-t.a[2];
        const float vx=t.c[0]-t.a[0], vy=t.c[1]-t.a[1], vz=t.c[2]-t.a[2];
        const float x=uy*vz-uz*vy, y=uz*vx-ux*vz, z=ux*vy-uy*vx;
        if (x*x+y*y+z*z <= 1.0e-12f) return false;
    }
    if (!m_state) return false;
    std::scoped_lock lock(m_state->mutex);
    if (!m_state->initialized) return false;
    const auto oldGeometryBytes = m_state->memoryBudgetStats.spatialGeometryBytes;
    const auto committedBeforeReplacement = m_state->memoryBudgetStats.committedBytes;
    const auto committedWithoutOld = committedBeforeReplacement >= oldGeometryBytes
        ? committedBeforeReplacement - oldGeometryBytes
        : m_state->memoryBudgetStats.engineOwnedBytes;
    // The incoming vector already exists while the previous scene is still live.
    // Require headroom for both before replacing the owned allocation.
    if (committedBeforeReplacement > m_state->memoryBudgetStats.budgetBytes ||
        newGeometryBytes > m_state->memoryBudgetStats.budgetBytes - committedBeforeReplacement) {
        m_state->lastError = "Spatial acoustic geometry exceeds the remaining audio memory budget.";
        return false;
    }
    m_state->memoryBudgetStats.spatialGeometryBytes = newGeometryBytes;
    m_state->memoryBudgetStats.spatialSceneStateBytes =
        newGeometryBytes + m_state->memoryBudgetStats.spatialZoneStateBytes;
    m_state->memoryBudgetStats.engineOwnedBytes =
        m_state->memoryBudgetStats.engineOwnedBytes - oldGeometryBytes + newGeometryBytes;
    m_state->memoryBudgetStats.committedBytes = committedWithoutOld + newGeometryBytes;
    m_state->memoryBudgetStats.peakCommittedBytes = (std::max)(
        m_state->memoryBudgetStats.peakCommittedBytes, m_state->memoryBudgetStats.committedBytes);
    m_state->acousticGeometry=std::move(triangles);
    return true;
}
bool AudioEngine::SetAcousticZones(std::vector<AudioAcousticZone> zones) {
    if (!m_state) return false;
    std::unordered_set<std::string> unique;
    std::unordered_set<std::string> uniqueBuses;
    for (const auto& z : zones) {
        if (z.name.empty() || z.busName.empty() || z.busName == "Master" ||
            !unique.insert(z.name).second || !uniqueBuses.insert(z.busName).second ||
            !IsFiniteVector(z.center) || !std::isfinite(z.radius) || z.radius<=0.0f ||
            !std::isfinite(z.environment.wet) || !std::isfinite(z.environment.dry) ||
            !std::isfinite(z.environment.decaySeconds) || !std::isfinite(z.environment.roomWidth) ||
            !std::isfinite(z.environment.highFrequencyDampingHz) || z.environment.wet<0.0f ||
            z.environment.wet>1.0f || z.environment.dry<0.0f || z.environment.dry>2.0f ||
            z.environment.decaySeconds<0.05f || z.environment.decaySeconds>10.0f ||
            z.environment.roomWidth<0.0f || z.environment.roomWidth>1.0f ||
            z.environment.highFrequencyDampingHz<20.0f) return false;
    }
    auto buses=GetBusNames();
    for (const auto& z : zones) {
        if (std::find(buses.begin(),buses.end(),z.busName)==buses.end()) {
            if (!CreateBus(AudioBusConfig{z.busName,"Master",1.0f})) return false;
            buses.push_back(z.busName);
        }
        if (!SetBusAcousticEnvironment(z.busName,z.environment)) return false;
    }
    if (zones.capacity() >
        (std::numeric_limits<std::uint64_t>::max)() / sizeof(AudioAcousticZone)) return false;
    std::uint64_t newZoneBytes =
        static_cast<std::uint64_t>(zones.capacity()) * sizeof(AudioAcousticZone);
    for (const auto& zone : zones) {
        const std::uint64_t stringBytes =
            static_cast<std::uint64_t>(zone.name.capacity() + 1u) +
            static_cast<std::uint64_t>(zone.busName.capacity() + 1u);
        if (newZoneBytes > (std::numeric_limits<std::uint64_t>::max)() - stringBytes)
            return false;
        newZoneBytes += stringBytes;
    }
    std::scoped_lock lock(m_state->mutex);
    if (!m_state->initialized) return false;
    const auto oldZoneBytes = m_state->memoryBudgetStats.spatialZoneStateBytes;
    const auto committedBeforeReplacement = m_state->memoryBudgetStats.committedBytes;
    const auto committedWithoutOld = committedBeforeReplacement >= oldZoneBytes
        ? committedBeforeReplacement - oldZoneBytes
        : m_state->memoryBudgetStats.engineOwnedBytes;
    if (committedBeforeReplacement > m_state->memoryBudgetStats.budgetBytes ||
        newZoneBytes > m_state->memoryBudgetStats.budgetBytes - committedBeforeReplacement) {
        m_state->lastError = "Acoustic zone state exceeds the remaining audio memory budget.";
        return false;
    }
    m_state->memoryBudgetStats.spatialZoneStateBytes = newZoneBytes;
    m_state->memoryBudgetStats.spatialSceneStateBytes =
        m_state->memoryBudgetStats.spatialGeometryBytes + newZoneBytes;
    m_state->memoryBudgetStats.engineOwnedBytes =
        m_state->memoryBudgetStats.engineOwnedBytes - oldZoneBytes + newZoneBytes;
    m_state->memoryBudgetStats.committedBytes = committedWithoutOld + newZoneBytes;
    m_state->memoryBudgetStats.peakCommittedBytes = (std::max)(
        m_state->memoryBudgetStats.peakCommittedBytes, m_state->memoryBudgetStats.committedBytes);
    for (auto& weak : m_state->voices) if (auto v=weak.lock()) {
        if (!v->initialized.load(std::memory_order_acquire)) continue;
        const auto base=m_state->buses.find(v->baseBusName);
        if (base==m_state->buses.end()) continue;
        if (v->busName!=v->baseBusName) {
            (void)ma_node_detach_output_bus(reinterpret_cast<ma_node*>(&v->sound),0);
            (void)ma_node_attach_output_bus(reinterpret_cast<ma_node*>(&v->sound),0,reinterpret_cast<ma_node*>(&base->second->group),0);
            if (v->nonSpatialInitialized) {
                (void)ma_node_detach_output_bus(reinterpret_cast<ma_node*>(&v->nonSpatialSound),0);
                (void)ma_node_attach_output_bus(reinterpret_cast<ma_node*>(&v->nonSpatialSound),0,reinterpret_cast<ma_node*>(&base->second->group),0);
            }
            v->busName=v->baseBusName;
            v->acousticZoneName.clear();
        }
    }
    m_state->acousticZones=std::move(zones);
    return true;
}
AudioAcousticStats AudioEngine::UpdateVoiceAcoustics(float deltaSeconds) noexcept {
    AudioAcousticStats stats{};
    if (!m_state || !std::isfinite(deltaSeconds) || deltaSeconds <= 0.0f) return stats;
    deltaSeconds = std::clamp(deltaSeconds, 1.0e-4f, 0.25f);
    std::scoped_lock lock(m_state->mutex);
    if (!m_state->initialized) return stats;
    stats.updatePasses=m_state->acousticStats.updatePasses+1;
    for (auto it=m_state->voices.begin();it!=m_state->voices.end();) {
        auto v=it->lock();
        if (!v) { it=m_state->voices.erase(it); continue; }
        ++it;
        if (!v->initialized.load(std::memory_order_acquire) ||
            v->playbackState==AudioPlaybackState::Failed || v->playbackState==AudioPlaybackState::Stopped ||
            v->playbackState==AudioPlaybackState::Finished) continue;
        ++stats.voicesEvaluated;
        std::uint32_t listenerIndex = v->pinnedListenerIndex;
        if (listenerIndex == AudioClosestListenerIndex || listenerIndex >= m_state->listenerCount) {
            listenerIndex = 0;
            float nearestDistanceSquared = std::numeric_limits<float>::max();
            for (std::uint32_t candidate = 0; candidate < m_state->listenerCount; ++candidate) {
                const auto& listener = m_state->listeners[candidate];
                const float x = v->position[0] - listener.position[0];
                const float y = v->position[1] - listener.position[1];
                const float z = v->position[2] - listener.position[2];
                const float d2 = x*x + y*y + z*z;
                if (d2 < nearestDistanceSquared) { nearestDistanceSquared = d2; listenerIndex = candidate; }
            }
        }
        const auto& listener = m_state->listeners[listenerIndex];
        const float dx=v->position[0]-listener.position[0],dy=v->position[1]-listener.position[1],dz=v->position[2]-listener.position[2];
        const float dist2=dx*dx+dy*dy+dz*dz;
        float transmission=1.0f;
        std::uint32_t voiceGeometryHits = 0;
        if (dist2>1.0e-8f) {
            const float distance=std::sqrt(dist2), invDistance=1.0f/distance;
            const std::array<float,3> d{dx*invDistance,dy*invDistance,dz*invDistance};
            for (const auto& t:m_state->acousticGeometry) {
                const float e1x=t.b[0]-t.a[0],e1y=t.b[1]-t.a[1],e1z=t.b[2]-t.a[2];
                const float e2x=t.c[0]-t.a[0],e2y=t.c[1]-t.a[1],e2z=t.c[2]-t.a[2];
                const float px=d[1]*e2z-d[2]*e2y,py=d[2]*e2x-d[0]*e2z,pz=d[0]*e2y-d[1]*e2x;
                const float det=e1x*px+e1y*py+e1z*pz;
                if (std::abs(det)<1.0e-7f) continue;
                const float inv=1.0f/det,tx=listener.position[0]-t.a[0],ty=listener.position[1]-t.a[1],tz=listener.position[2]-t.a[2];
                const float u=(tx*px+ty*py+tz*pz)*inv;
                if (u<0.0f||u>1.0f) continue;
                const float qx=ty*e1z-tz*e1y,qy=tz*e1x-tx*e1z,qz=tx*e1y-ty*e1x;
                const float w=(d[0]*qx+d[1]*qy+d[2]*qz)*inv;
                if (w<0.0f||u+w>1.0f) continue;
                const float hit=(e2x*qx+e2y*qy+e2z*qz)*inv;
                if (hit>0.02f&&hit<distance-0.02f) { ++stats.geometryHits; ++voiceGeometryHits; transmission*=1.0f-t.absorption; }
            }
        }
        const float targetTransmission=std::clamp(transmission,0.02f,1.0f);
        const bool wasOccluded = v->occlusionState.occluded;
        const bool isOccluded = targetTransmission < 0.999f;
        if (isOccluded) ++stats.occludedVoices;
        if (wasOccluded != isOccluded) ++stats.occlusionStateTransitions;
        // Fast attack when a blocker enters the path; slower release avoids audible pumping
        // when geometry or transforms fluctuate around a triangle edge.
        constexpr float attackSeconds = 0.035f;
        constexpr float releaseSeconds = 0.18f;
        const float timeConstant = targetTransmission < v->acousticOcclusionGain
            ? attackSeconds : releaseSeconds;
        const float smoothing = 1.0f - std::exp(-deltaSeconds / timeConstant);
        const float smoothedTransmission = std::clamp(
            v->acousticOcclusionGain + (targetTransmission - v->acousticOcclusionGain) * smoothing,
            0.02f, 1.0f);
        v->occlusionState.targetTransmission = targetTransmission;
        v->occlusionState.currentTransmission = smoothedTransmission;
        v->occlusionState.geometryHitCount = voiceGeometryHits;
        v->occlusionState.listenerIndex = listenerIndex;
        v->occlusionState.occluded = isOccluded;
        if (wasOccluded != isOccluded ||
            std::abs(smoothedTransmission - v->acousticOcclusionGain) > 1.0e-5f ||
            v->occlusionState.revision == 0) ++v->occlusionState.revision;
        if (std::abs(smoothedTransmission - v->acousticOcclusionGain) > 1.0e-5f) {
            v->acousticOcclusionGain = smoothedTransmission;
            ApplySpatialBlendGains(*v);
            ++stats.smoothedGainUpdates;
        }
        const AudioAcousticZone* selected=nullptr;
        float bestRadius=std::numeric_limits<float>::max();
        for (const auto& z:m_state->acousticZones) {
            const float x=v->position[0]-z.center[0],y=v->position[1]-z.center[1],q=v->position[2]-z.center[2];
            if (x*x+y*y+q*q<=z.radius*z.radius&&z.radius<bestRadius) { selected=&z;bestRadius=z.radius; }
        }
        const std::string target=selected?selected->busName:v->baseBusName;
        const std::string zone=selected?selected->name:std::string{};
        if (target!=v->busName) {
            const auto next=m_state->buses.find(target),old=m_state->buses.find(v->busName);
            if (next==m_state->buses.end()||old==m_state->buses.end()) continue;
            auto route=[&](ma_sound& sound) {
                if (ma_node_detach_output_bus(reinterpret_cast<ma_node*>(&sound),0)!=MA_SUCCESS) return false;
                if (ma_node_attach_output_bus(reinterpret_cast<ma_node*>(&sound),0,reinterpret_cast<ma_node*>(&next->second->group),0)==MA_SUCCESS) return true;
                (void)ma_node_attach_output_bus(reinterpret_cast<ma_node*>(&sound),0,reinterpret_cast<ma_node*>(&old->second->group),0);
                return false;
            };
            if (!route(v->sound)) continue;
            if (v->nonSpatialInitialized&&!route(v->nonSpatialSound)) {
                (void)ma_node_detach_output_bus(reinterpret_cast<ma_node*>(&v->sound),0);
                (void)ma_node_attach_output_bus(reinterpret_cast<ma_node*>(&v->sound),0,reinterpret_cast<ma_node*>(&old->second->group),0);
                continue;
            }
            v->busName=target;
            ++stats.zoneTransitions;
        }
        if (v->acousticZoneName != zone) { v->acousticZoneName=zone; ++v->spatialRevision; }
    }
    m_state->acousticStats=stats;
    return stats;
}
AudioAcousticStats AudioEngine::GetAcousticStats() const noexcept {
    if (!m_state) return {};
    std::scoped_lock lock(m_state->mutex);
    return m_state->acousticStats;
}
bool AudioEngine::AddBusDspEffect(const std::string& name, const AudioDspChain::EffectConfig& config, std::size_t& index) {
    if (!m_state) return false;
    std::scoped_lock lock(m_state->mutex);
    const auto it = m_state->buses.find(name);
    if (!m_state->initialized || it == m_state->buses.end()) return false;
    try { return Detail::ReplaceBusDspChain(*it->second, [&](AudioDspChain& chain) {
        return chain.EffectCount() < m_state->maxEffectsPerBus && chain.AddEffect(config, index);
    }); }
    catch (...) { return false; }
}
bool AudioEngine::SetBusDspEffect(const std::string& name, std::size_t index, const AudioDspChain::EffectConfig& config) {
    if (!m_state) return false;
    std::scoped_lock lock(m_state->mutex);
    const auto it = m_state->buses.find(name);
    if (!m_state->initialized || it == m_state->buses.end()) return false;
    auto& bus = *it->second;
    if (bus.acousticEnvironmentConfigured &&
        (index == bus.acousticReverbIndex || index == bus.acousticDampingIndex)) {
        AudioDspChain::EffectConfig current{};
        if (!bus.dspChain->GetEffectConfig(index, current) || current.type != config.type) return false;
    }
    try { return Detail::ReplaceBusDspChain(bus, [&](AudioDspChain& chain) { return chain.SetEffect(index, config); }); }
    catch (...) { return false; }
}
bool AudioEngine::SetBusDspEffectEnabled(const std::string& name, std::size_t index, bool enabled) {
    if (!m_state) return false;
    std::scoped_lock lock(m_state->mutex);
    const auto it = m_state->buses.find(name);
    if (!m_state->initialized || it == m_state->buses.end()) return false;
    try { return Detail::ReplaceBusDspChain(*it->second, [&](AudioDspChain& chain) { return chain.SetEnabled(index, enabled); }); }
    catch (...) { return false; }
}
bool AudioEngine::RemoveBusDspEffect(const std::string& name, std::size_t index) {
    if (!m_state) return false;
    std::scoped_lock lock(m_state->mutex);
    const auto it = m_state->buses.find(name);
    if (!m_state->initialized || it == m_state->buses.end()) return false;
    auto& bus = *it->second;
    if (bus.acousticEnvironmentConfigured &&
        (index == bus.acousticReverbIndex || index == bus.acousticDampingIndex)) return false;
    try { return Detail::ReplaceBusDspChain(bus, [&](AudioDspChain& chain) { return chain.RemoveEffect(index); }); }
    catch (...) { return false; }
}
bool AudioEngine::MoveBusDspEffect(const std::string& name, std::size_t from, std::size_t to) {
    if (!m_state) return false;
    std::scoped_lock lock(m_state->mutex);
    const auto it = m_state->buses.find(name);
    if (!m_state->initialized || it == m_state->buses.end()) return false;
    auto& bus = *it->second;
    if (bus.acousticEnvironmentConfigured &&
        (from == bus.acousticReverbIndex || from == bus.acousticDampingIndex ||
         to == bus.acousticReverbIndex || to == bus.acousticDampingIndex)) return false;
    try { return Detail::ReplaceBusDspChain(bus, [&](AudioDspChain& chain) { return chain.MoveEffect(from, to); }); }
    catch (...) { return false; }
}
std::size_t AudioEngine::GetBusDspEffectCount(const std::string& name) const noexcept {
    if (!m_state) return 0;
    std::scoped_lock lock(m_state->mutex);
    const auto it = m_state->buses.find(name);
    return !m_state->initialized || it == m_state->buses.end() || !it->second->dspChain ? 0 : it->second->dspChain->EffectCount();
}
AudioDspChain::ProcessingStats AudioEngine::GetBusDspProcessingStats(const std::string& name) const noexcept {
    if (!m_state) return {};
    std::scoped_lock lock(m_state->mutex);
    const auto it = m_state->buses.find(name);
    return !m_state->initialized || it == m_state->buses.end() || !it->second->dspChain
        ? AudioDspChain::ProcessingStats{} : it->second->dspChain->GetProcessingStats();
}
AudioDspRuntimeStats AudioEngine::GetBusDspRuntimeStats(const std::string& name) const noexcept {
    AudioDspRuntimeStats result{};
    if (!m_state) return result;
    std::scoped_lock lock(m_state->mutex);
    const auto it = m_state->buses.find(name);
    if (!m_state->initialized || it == m_state->buses.end()) return result;
    const auto& node = it->second->dspNode;
    result.callbackCount = node.callbackCount.load(std::memory_order_relaxed);
    result.callbackFrames = node.callbackFrames.load(std::memory_order_relaxed);
    result.callbackNanoseconds = node.callbackNanoseconds.load(std::memory_order_relaxed);
    result.maxCallbackNanoseconds = node.maxCallbackNanoseconds.load(std::memory_order_relaxed);
    result.dspProcessingNanoseconds = node.dspProcessingNanoseconds.load(std::memory_order_relaxed);
    result.maxDspProcessingNanoseconds = node.maxDspProcessingNanoseconds.load(std::memory_order_relaxed);
    result.chainPublications = node.chainPublications.load(std::memory_order_relaxed);
    result.chainsRetired = node.chainsRetired.load(std::memory_order_relaxed);
    result.chainsReclaimed = node.chainsReclaimed.load(std::memory_order_relaxed);
    result.retirementBackpressure = node.retirementBackpressure.load(std::memory_order_relaxed);
    result.crossfadeFrames = node.crossfadeFrames.load(std::memory_order_relaxed);
    result.gainRampFrames = node.gainRampFramesProcessed.load(std::memory_order_relaxed);
    result.activeReaders = node.activeReaders.load(std::memory_order_relaxed);
    result.maxActiveReaders = node.maxActiveReaders.load(std::memory_order_relaxed);
    result.retiredChainsPending = static_cast<std::uint32_t>(it->second->retiredChainCount);
    result.transitionActive = node.transition.load(std::memory_order_seq_cst) != nullptr;
    const auto lifetime = AudioDspChain::GetLifetimeStats();
    result.chainsCreated = lifetime.chainsCreated;
    result.chainsDestroyed = lifetime.chainsDestroyed;
    result.effectSlotsCreated = lifetime.effectsCreated;
    result.effectSlotsDestroyed = lifetime.effectsDestroyed;
    result.averageCallbackNanoseconds = result.callbackCount == 0 ? 0.0 :
        static_cast<double>(result.callbackNanoseconds) / static_cast<double>(result.callbackCount);
    result.averageDspProcessingNanoseconds = result.callbackCount == 0 ? 0.0 :
        static_cast<double>(result.dspProcessingNanoseconds) / static_cast<double>(result.callbackCount);
    const double audioSeconds = node.sampleRate == 0 ? 0.0 :
        static_cast<double>(result.callbackFrames) / static_cast<double>(node.sampleRate);
    const double measuredSeconds = static_cast<double>(result.callbackNanoseconds) / 1.0e9;
    result.estimatedCpuLoad = audioSeconds > 0.0 ? measuredSeconds / audioSeconds : 0.0;
    const double measuredDspSeconds = static_cast<double>(result.dspProcessingNanoseconds) / 1.0e9;
    result.estimatedDspCpuLoad = audioSeconds > 0.0 ? measuredDspSeconds / audioSeconds : 0.0;
    const auto qualityStats = node.qualityDiagnostics.GetStats();
    result.peakLevel = qualityStats.peakLevel;
    result.rmsLevel = qualityStats.rmsLevel;
    return result;
}
AudioStutterStats AudioEngine::GetTimelineStutterStats() const noexcept {
    if (!m_state) return {};
    return m_state->timelineSourceNode.stutterDiagnostics.GetStutterStats();
}
AudioStutterStats AudioEngine::GetBusStutterStats(const std::string& name) const noexcept {
    if (!m_state) return {};
    std::scoped_lock lock(m_state->mutex);
    const auto it = m_state->buses.find(name);
    if (!m_state->initialized || it == m_state->buses.end()) return {};
    return it->second->dspNode.qualityDiagnostics.GetStutterStats();
}
AudioQualityDiagnosticsStats AudioEngine::GetBusQualityDiagnosticsStats(const std::string& name) const noexcept {
    if (!m_state) return {};
    std::scoped_lock lock(m_state->mutex);
    const auto it = m_state->buses.find(name);
    if (!m_state->initialized || it == m_state->buses.end()) return {};
    return it->second->dspNode.qualityDiagnostics.GetStats();
}

bool AudioEngine::SetBusDspGain(const std::string& name, float gain) noexcept {
    if (!m_state || !std::isfinite(gain) || gain < 0.0f || gain > 8.0f) return false;
    std::scoped_lock lock(m_state->mutex);
    const auto it = m_state->buses.find(name);
    if (!m_state->initialized || it == m_state->buses.end() || !it->second->dspNode.initialized) return false;
    it->second->dspNode.gainTarget.store(gain, std::memory_order_release);
    return true;
}
AudioBusCommandHandle AudioEngine::GetBusCommandHandle(const std::string& name) const noexcept {
    if (!m_state) return {};
    std::scoped_lock lock(m_state->mutex);
    const auto it = m_state->buses.find(name);
    if (!m_state->initialized || it == m_state->buses.end()) return {};
    return {it->second->id, it->second->dspNode.commandGeneration};
}

AudioCommandSubmissionResult AudioEngine::SubmitBusDspGainCommand(AudioBusCommandHandle bus, float gain) noexcept {
    if (!m_state || !bus || !std::isfinite(gain) || gain < 0.0f || gain > 8.0f) {
        if (m_state) m_state->commandsRejected.fetch_add(1, std::memory_order_relaxed);
        return AudioCommandSubmissionResult::InvalidCommand;
    }
    if (!m_state->acceptingCommands.load(std::memory_order_seq_cst)) {
        m_state->commandsRejected.fetch_add(1, std::memory_order_relaxed);
        return AudioCommandSubmissionResult::EngineNotInitialized;
    }
    m_state->activeCommandProducers.fetch_add(1, std::memory_order_seq_cst);
    struct ProducerGuard {
        std::atomic<std::uint32_t>& active;
        ~ProducerGuard() { active.fetch_sub(1, std::memory_order_seq_cst); }
    } producerGuard{m_state->activeCommandProducers};
    if (!m_state->acceptingCommands.load(std::memory_order_seq_cst)) {
        m_state->commandsRejected.fetch_add(1, std::memory_order_relaxed);
        return AudioCommandSubmissionResult::EngineNotInitialized;
    }
    for (std::size_t slot = 0; slot < m_state->maxBusSlots; ++slot) {
        if (m_state->commandBusNodes[slot].load(std::memory_order_acquire) == nullptr) continue;
        if (m_state->commandBusIds[slot].load(std::memory_order_relaxed) != bus.id) continue;
        const auto generation = m_state->commandBusGenerations[slot].load(std::memory_order_relaxed);
        if (generation != bus.generation) {
            m_state->commandsRejected.fetch_add(1, std::memory_order_relaxed);
            m_state->commandInvalidTarget.fetch_add(1, std::memory_order_relaxed);
            return AudioCommandSubmissionResult::InvalidTarget;
        }
        Detail::AudioCommand command{Detail::AudioCommandType::SetBusDspGain,
            static_cast<std::uint32_t>(slot), bus.id, generation, gain};
        const auto result = m_state->commandQueue.TryPush(command);
        if (result == Detail::BoundedMpscQueue<Detail::AudioCommand, 1024>::PushResult::Accepted) {
            m_state->commandsSubmitted.fetch_add(1, std::memory_order_relaxed);
            Detail::UpdateCommandHighWater(*m_state);
            return AudioCommandSubmissionResult::Accepted;
        }
        m_state->commandsRejected.fetch_add(1, std::memory_order_relaxed);
        if (result == Detail::BoundedMpscQueue<Detail::AudioCommand, 1024>::PushResult::Full) {
            m_state->commandQueueFull.fetch_add(1, std::memory_order_relaxed);
            return AudioCommandSubmissionResult::QueueFull;
        }
        if (result == Detail::BoundedMpscQueue<Detail::AudioCommand, 1024>::PushResult::Contended) {
            m_state->commandProducerContention.fetch_add(1, std::memory_order_relaxed);
            return AudioCommandSubmissionResult::QueueContended;
        }
        return AudioCommandSubmissionResult::EngineNotInitialized;
    }
    m_state->commandsRejected.fetch_add(1, std::memory_order_relaxed);
    m_state->commandInvalidTarget.fetch_add(1, std::memory_order_relaxed);
    return AudioCommandSubmissionResult::InvalidTarget;
}

AudioCommandSubmissionResult AudioEngine::SubmitBusDspEnabledCommand(AudioBusCommandHandle bus, bool enabled) noexcept {
    if (!m_state || !bus) {
        if (m_state) m_state->commandsRejected.fetch_add(1, std::memory_order_relaxed);
        return AudioCommandSubmissionResult::InvalidCommand;
    }
    if (!m_state->acceptingCommands.load(std::memory_order_seq_cst)) {
        m_state->commandsRejected.fetch_add(1, std::memory_order_relaxed);
        return AudioCommandSubmissionResult::EngineNotInitialized;
    }
    m_state->activeCommandProducers.fetch_add(1, std::memory_order_seq_cst);
    struct ProducerGuard {
        std::atomic<std::uint32_t>& active;
        ~ProducerGuard() { active.fetch_sub(1, std::memory_order_seq_cst); }
    } producerGuard{m_state->activeCommandProducers};
    if (!m_state->acceptingCommands.load(std::memory_order_seq_cst)) {
        m_state->commandsRejected.fetch_add(1, std::memory_order_relaxed);
        return AudioCommandSubmissionResult::EngineNotInitialized;
    }
    for (std::size_t slot = 0; slot < m_state->maxBusSlots; ++slot) {
        if (m_state->commandBusNodes[slot].load(std::memory_order_acquire) == nullptr) continue;
        if (m_state->commandBusIds[slot].load(std::memory_order_relaxed) != bus.id) continue;
        const auto generation = m_state->commandBusGenerations[slot].load(std::memory_order_relaxed);
        if (generation != bus.generation) {
            m_state->commandsRejected.fetch_add(1, std::memory_order_relaxed);
            m_state->commandInvalidTarget.fetch_add(1, std::memory_order_relaxed);
            return AudioCommandSubmissionResult::InvalidTarget;
        }
        Detail::AudioCommand command{Detail::AudioCommandType::SetBusDspEnabled,
            static_cast<std::uint32_t>(slot), bus.id, generation, enabled ? 1.0f : 0.0f};
        const auto result = m_state->commandQueue.TryPush(command);
        if (result == Detail::BoundedMpscQueue<Detail::AudioCommand, 1024>::PushResult::Accepted) {
            m_state->commandsSubmitted.fetch_add(1, std::memory_order_relaxed);
            Detail::UpdateCommandHighWater(*m_state);
            return AudioCommandSubmissionResult::Accepted;
        }
        m_state->commandsRejected.fetch_add(1, std::memory_order_relaxed);
        if (result == Detail::BoundedMpscQueue<Detail::AudioCommand, 1024>::PushResult::Full) {
            m_state->commandQueueFull.fetch_add(1, std::memory_order_relaxed);
            return AudioCommandSubmissionResult::QueueFull;
        }
        if (result == Detail::BoundedMpscQueue<Detail::AudioCommand, 1024>::PushResult::Contended) {
            m_state->commandProducerContention.fetch_add(1, std::memory_order_relaxed);
            return AudioCommandSubmissionResult::QueueContended;
        }
        return AudioCommandSubmissionResult::EngineNotInitialized;
    }
    m_state->commandsRejected.fetch_add(1, std::memory_order_relaxed);
    m_state->commandInvalidTarget.fetch_add(1, std::memory_order_relaxed);
    return AudioCommandSubmissionResult::InvalidTarget;
}

AudioVoiceStealingStats AudioEngine::GetVoiceStealingStats() const noexcept {
    if (!m_state) return {};
    std::scoped_lock lock(m_state->mutex);
    return m_state->voiceStealingStats;
}
bool AudioEngine::SetConcurrencyRule(const AudioConcurrencyRule& rule) {
    if (!m_state || rule.key.empty() || rule.maxInstances == 0 ||
        static_cast<unsigned int>(rule.scope) > static_cast<unsigned int>(AudioConcurrencyScope::Group) ||
        static_cast<unsigned int>(rule.policy) > static_cast<unsigned int>(AudioConcurrencyPolicy::ReplaceLowestPriority))
        return false;
    std::scoped_lock lock(m_state->mutex);
    if (!m_state->initialized) return false;
    const std::string mapKey = std::to_string(static_cast<unsigned int>(rule.scope)) + ":" + rule.key;
    m_state->concurrencyRules[mapKey] = rule;
    return true;
}

bool AudioEngine::RemoveConcurrencyRule(AudioConcurrencyScope scope, const std::string& key) {
    if (!m_state || key.empty() ||
        static_cast<unsigned int>(scope) > static_cast<unsigned int>(AudioConcurrencyScope::Group)) return false;
    std::scoped_lock lock(m_state->mutex);
    if (!m_state->initialized) return false;
    const std::string mapKey = std::to_string(static_cast<unsigned int>(scope)) + ":" + key;
    return m_state->concurrencyRules.erase(mapKey) != 0;
}

AudioConcurrencyStats AudioEngine::GetConcurrencyStats() const noexcept {
    if (!m_state) return {};
    std::scoped_lock lock(m_state->mutex);
    return m_state->concurrencyStats;
}

bool AudioEngine::GetVoiceGroupStats(const std::string& name, AudioVoiceGroupStats& stats) const {
    stats = {};
    if (!m_state || name.empty()) return false;
    std::scoped_lock lock(m_state->mutex);
    if (!m_state->initialized) return false;
    const auto control = m_state->voiceGroups.find(name);
    if (control == m_state->voiceGroups.end()) return false;
    stats.name = name;
    stats.volume = control->second.volume;
    stats.muted = control->second.muted;
    for (const auto& weak : m_state->voices) {
        const auto voice = weak.lock();
        if (!voice || !voice->initialized.load(std::memory_order_acquire) ||
            voice->concurrencyGroup != name ||
            voice->playbackState == AudioPlaybackState::Finished ||
            voice->playbackState == AudioPlaybackState::Stopped ||
            voice->playbackState == AudioPlaybackState::Failed ||
            voice->playbackState == AudioPlaybackState::Invalidated) continue;
        ++stats.totalVoices;
        switch (voice->playbackState) {
        case AudioPlaybackState::Playing: ++stats.playingVoices; break;
        case AudioPlaybackState::Paused: ++stats.pausedVoices; break;
        case AudioPlaybackState::Scheduled: ++stats.scheduledVoices; break;
        case AudioPlaybackState::Virtualized: ++stats.virtualizedVoices; break;
        default: break;
        }
    }
    return true;
}

bool AudioEngine::SetVoiceGroupVolume(const std::string& name, float volume) {
    if (!m_state || name.empty() || !std::isfinite(volume) || volume < 0.0f || volume > 4.0f) return false;
    std::scoped_lock lock(m_state->mutex);
    if (!m_state->initialized) return false;
    auto& control = m_state->voiceGroups[name];
    control.volume = volume;
    for (const auto& weak : m_state->voices) {
        const auto voice = weak.lock();
        if (!voice || !voice->initialized.load(std::memory_order_acquire) ||
            voice->concurrencyGroup != name) continue;
        voice->groupGain = volume;
        ApplySpatialBlendGains(*voice);
    }
    return true;
}

bool AudioEngine::SetVoiceRoutingRules(std::vector<AudioVoiceRoutingRule> rules) {
    if (!m_state) return false;
    std::vector<std::pair<AudioVoice, std::string>> routes;
    {
        std::scoped_lock lock(m_state->mutex);
        if (!m_state->initialized) return false;
        for (std::size_t i = 0; i < rules.size(); ++i) {
            const auto& rule = rules[i];
            if ((rule.genre.empty() && rule.category.empty() && rule.source.empty()) ||
                rule.targetBus.empty() || !m_state->buses.contains(rule.targetBus)) return false;
            for (std::size_t j = 0; j < i; ++j) {
                const auto& prior = rules[j];
                if (prior.priority == rule.priority && prior.genre == rule.genre &&
                    prior.category == rule.category && prior.source == rule.source) return false;
            }
        }
        m_state->voiceRoutingRules = std::move(rules);
        ++m_state->voiceRoutingStats.rulesInstalled;
        routes.reserve(m_state->voices.size());
        for (const auto& weak : m_state->voices) {
            auto voice = weak.lock();
            if (!voice || !voice->initialized.load(std::memory_order_acquire) ||
                voice->playbackState == AudioPlaybackState::Invalidated) continue;
            const AudioVoiceRoutingRule* selected = nullptr;
            for (const auto& rule : m_state->voiceRoutingRules) {
                const bool matches = (rule.genre.empty() || rule.genre == voice->metadata.genre) &&
                    (rule.category.empty() || rule.category == voice->concurrencyCategory) &&
                    (rule.source.empty() || rule.source == voice->concurrencySource);
                if (matches && (selected == nullptr || rule.priority > selected->priority)) selected = &rule;
            }
            routes.emplace_back(AudioVoice(voice), selected ? selected->targetBus : voice->requestedBusName);
        }
    }
    for (auto& route : routes) {
        std::string requestedBus;
        {
            std::scoped_lock lock(m_state->mutex);
            if (route.first.m_state) requestedBus = route.first.m_state->requestedBusName;
        }
        if (route.first.GetBus() == route.second) {
            std::scoped_lock lock(m_state->mutex);
            ++m_state->voiceRoutingStats.voicesUnchanged;
        } else if (route.first.SetBus(route.second)) {
            std::scoped_lock lock(m_state->mutex);
            if (route.first.m_state) route.first.m_state->requestedBusName = requestedBus;
            ++m_state->voiceRoutingStats.voicesRouted;
        } else {
            std::scoped_lock lock(m_state->mutex);
            ++m_state->voiceRoutingStats.routingFailures;
        }
    }
    return true;
}
AudioVoiceRoutingStats AudioEngine::GetVoiceRoutingStats() const noexcept {
    if (!m_state) return {};
    std::scoped_lock lock(m_state->mutex);
    return m_state->voiceRoutingStats;
}

bool AudioEngine::SetVoiceGroupMuted(const std::string& name, bool muted) {
    if (!m_state || name.empty()) return false;
    std::scoped_lock lock(m_state->mutex);
    if (!m_state->initialized) return false;
    auto& control = m_state->voiceGroups[name];
    control.muted = muted;
    for (const auto& weak : m_state->voices) {
        const auto voice = weak.lock();
        if (!voice || !voice->initialized.load(std::memory_order_acquire) ||
            voice->concurrencyGroup != name) continue;
        voice->groupMuted = muted;
        ApplySpatialBlendGains(*voice);
    }
    return true;
}

std::size_t AudioEngine::StopVoiceGroup(const std::string& name) noexcept {
    if (!m_state || name.empty()) return 0;
    std::scoped_lock lock(m_state->mutex);
    if (!m_state->initialized) return 0;
    std::size_t stopped = 0;
    for (auto it = m_state->voices.begin(); it != m_state->voices.end();) {
        auto voice = it->lock();
        if (!voice) { it = m_state->voices.erase(it); continue; }
        ++it;
        if (!voice->initialized.load(std::memory_order_acquire) || voice->concurrencyGroup != name ||
            voice->playbackState == AudioPlaybackState::Finished ||
            voice->playbackState == AudioPlaybackState::Stopped ||
            voice->playbackState == AudioPlaybackState::Failed ||
            voice->playbackState == AudioPlaybackState::Invalidated) continue;
        voice->DestroyLocked();
        ++stopped;
    }
    return stopped;
}

AudioVoiceVirtualizationStats AudioEngine::GetVoiceVirtualizationStats() const noexcept {
    if (!m_state) return {};
    std::scoped_lock lock(m_state->mutex);
    return m_state->voiceVirtualizationStats;
}

AudioVoiceSpatialManagerStats AudioEngine::UpdateVoiceSpatialStates() {
    AudioVoiceSpatialManagerStats result;
    if (!m_state) return result;
    std::scoped_lock lock(m_state->mutex);
    if (!m_state->initialized) return result;
    auto& stats = m_state->spatialManagerStats;
    ++stats.updatePasses;
    stats.spatialVoices = 0;
    stats.nonSpatialVoices = 0;
    stats.pinnedListenerVoices = 0;
    stats.closestListenerVoices = 0;
    stats.listenerCount = m_state->listenerCount;
    for (auto it = m_state->voices.begin(); it != m_state->voices.end();) {
        auto voice = it->lock();
        if (!voice || !voice->initialized.load(std::memory_order_acquire)) {
            it = m_state->voices.erase(it);
            continue;
        }
        ++it;
        ++stats.voicesEvaluated;
        if (voice->spatialBlend > 0.0f) ++stats.spatialVoices;
        else ++stats.nonSpatialVoices;
        std::uint32_t selectedListener = voice->pinnedListenerIndex;
        if (selectedListener == AudioClosestListenerIndex) ++stats.closestListenerVoices;
        else ++stats.pinnedListenerVoices;
        if (selectedListener >= m_state->listenerCount) {
            float closestDistanceSquared = (std::numeric_limits<float>::max)();
            selectedListener = 0;
            for (std::uint32_t index = 0; index < m_state->listenerCount; ++index) {
                const auto& candidate = m_state->listeners[index];
                const float dx = voice->position[0]-candidate.position[0];
                const float dy = voice->position[1]-candidate.position[1];
                const float dz = voice->position[2]-candidate.position[2];
                const float distanceSquared = dx*dx+dy*dy+dz*dz;
                if (distanceSquared < closestDistanceSquared) {
                    closestDistanceSquared = distanceSquared;
                    selectedListener = index;
                }
            }
        }
        const auto& listener = m_state->listeners[selectedListener];
        const auto listenerPosition = listener.position;
        const auto listenerVelocity = listener.velocity;
        const auto forward = listener.direction;
        const auto up = listener.worldUp;
        const std::array<float, 3> right{
            forward[1]*up[2]-forward[2]*up[1],
            forward[2]*up[0]-forward[0]*up[2],
            forward[0]*up[1]-forward[1]*up[0]};
        if (voice->cachedSpatialRevision == voice->spatialRevision &&
            voice->cachedListenerRevision == listener.revision) {
            ++stats.unchangedStates;
            continue;
        }
        AudioVoiceSpatialState snapshot{};
        snapshot.voiceId = voice->identity;
        snapshot.listenerIndex = selectedListener;
        snapshot.revision = voice->spatialRevision;
        snapshot.state = voice->playbackState;
        snapshot.position = voice->position;
        snapshot.direction = voice->direction;
        snapshot.velocity = voice->velocity;
        snapshot.spatialBlend = voice->spatialBlend;
        snapshot.spatialized = voice->spatialBlend > 0.0f;
        snapshot.virtualized = voice->isVirtualized;
        snapshot.acousticZone = voice->acousticZoneName;
        const std::array<float, 3> delta{
            voice->position[0]-listenerPosition[0],
            voice->position[1]-listenerPosition[1],
            voice->position[2]-listenerPosition[2]};
        const float distanceSquared = delta[0]*delta[0]+delta[1]*delta[1]+delta[2]*delta[2];
        snapshot.distanceToListener = std::sqrt((std::max)(0.0f, distanceSquared));
        if (snapshot.distanceToListener > 1.0e-6f) {
            const float inv = 1.0f / snapshot.distanceToListener;
            snapshot.directionToListener = {-delta[0]*inv,-delta[1]*inv,-delta[2]*inv};
            const float towardVoiceForward = (delta[0]*forward[0]+delta[1]*forward[1]+delta[2]*forward[2])*inv;
            const float towardVoiceRight = (delta[0]*right[0]+delta[1]*right[1]+delta[2]*right[2])*inv;
            snapshot.azimuthRadians = std::atan2(towardVoiceRight, towardVoiceForward);
            snapshot.elevationRadians = std::asin((std::clamp)(delta[1]*inv, -1.0f, 1.0f));
        }
        snapshot.relativeVelocity = {voice->velocity[0]-listenerVelocity[0],
            voice->velocity[1]-listenerVelocity[1], voice->velocity[2]-listenerVelocity[2]};
        snapshot.radialVelocity = snapshot.relativeVelocity[0]*(-snapshot.directionToListener[0]) +
            snapshot.relativeVelocity[1]*(-snapshot.directionToListener[1]) +
            snapshot.relativeVelocity[2]*(-snapshot.directionToListener[2]);
        voice->cachedSpatialState = std::move(snapshot);
        voice->cachedSpatialRevision = voice->spatialRevision;
        voice->cachedListenerRevision = listener.revision;
        ++stats.changedStates;
    }
    stats.lastListenerRevision = 0;
    for (std::uint32_t index = 0; index < m_state->listenerCount; ++index)
        stats.lastListenerRevision = (std::max)(stats.lastListenerRevision,
            m_state->listeners[index].revision);
    return stats;
}
AudioVoiceSpatialManagerStats AudioEngine::GetVoiceSpatialManagerStats() const noexcept {
    if (!m_state) return {};
    std::scoped_lock lock(m_state->mutex);
    return m_state->spatialManagerStats;
}
std::vector<AudioVoiceSpatialState> AudioEngine::GetVoiceSpatialStates() const {
    std::vector<AudioVoiceSpatialState> result;
    if (!m_state) return result;
    std::scoped_lock lock(m_state->mutex);
    result.reserve(m_state->voices.size());
    for (const auto& weak : m_state->voices) {
        const auto voice = weak.lock();
        if (voice && voice->initialized.load(std::memory_order_acquire))
            result.push_back(voice->cachedSpatialState);
    }
    return result;
}
AudioVoiceVirtualizationStats AudioEngine::UpdateVoiceVirtualization() noexcept {
    AudioVoiceVirtualizationStats result;
    if (!m_state) return result;
    std::scoped_lock lock(m_state->mutex);
    if (!m_state->initialized) return result;
    auto& stats = m_state->voiceVirtualizationStats;
    ++stats.updatePasses;
    stats.currentlyVirtualized = 0;
    std::size_t activeVoiceCount = 0;
    for (const auto& weakActive : m_state->voices) {
        if (auto active = weakActive.lock(); active &&
            active->initialized.load(std::memory_order_acquire) &&
            active->playbackState == AudioPlaybackState::Playing)
            ++activeVoiceCount;
    }
    for (auto it = m_state->voices.begin(); it != m_state->voices.end();) {
        auto voice = it->lock();
        if (!voice || !voice->initialized.load(std::memory_order_acquire)) {
            it = m_state->voices.erase(it);
            continue;
        }
        ++it;
        if (!voice->virtualizable || voice->spatialBlend <= 0.0f ||
            voice->playbackState == AudioPlaybackState::Finished ||
            voice->playbackState == AudioPlaybackState::Failed ||
            voice->playbackState == AudioPlaybackState::Invalidated ||
            voice->playbackState == AudioPlaybackState::Stopped ||
            voice->playbackState == AudioPlaybackState::Ready ||
            voice->playbackState == AudioPlaybackState::Scheduled ||
            voice->playbackState == AudioPlaybackState::Paused) {
            if (voice->isVirtualized) ++stats.currentlyVirtualized;
            continue;
        }
        const float dx = voice->position[0] - m_state->listenerPosition[0];
        const float dy = voice->position[1] - m_state->listenerPosition[1];
        const float dz = voice->position[2] - m_state->listenerPosition[2];
        const float distanceSquared = dx * dx + dy * dy + dz * dz;
        const float farLimit = voice->maxDistance * 1.05f;
        const float nearLimit = voice->maxDistance * 0.95f;
        const bool shouldVirtualize = distanceSquared > farLimit * farLimit;
        const bool shouldReactivate = distanceSquared < nearLimit * nearLimit;
        if (!voice->isVirtualized && voice->playbackState == AudioPlaybackState::Playing &&
            shouldVirtualize) {
            ma_uint64 cursor = 0;
            if (ma_sound_get_cursor_in_pcm_frames(&voice->sound, &cursor) == MA_SUCCESS) {
                const ma_result primaryStop = ma_sound_stop(&voice->sound);
                const ma_result secondaryStop = primaryStop == MA_SUCCESS
                    ? ma_sound_stop(&voice->nonSpatialSound) : MA_ERROR;
                if (primaryStop == MA_SUCCESS && secondaryStop == MA_SUCCESS) {
                    ma_sound_reset_stop_time_and_fade(&voice->sound);
                    ma_sound_reset_stop_time_and_fade(&voice->nonSpatialSound);
                    voice->pausedFrame = cursor;
                    (void)TransitionVoiceStateLocked(*m_state, *voice, AudioPlaybackState::Virtualized);
                    voice->isVirtualized = true;
                    PublishPlaybackEventLocked(*m_state, *voice, AudioPlaybackEventType::Virtualized);
                    if (activeVoiceCount > 0) --activeVoiceCount;
                    ++stats.virtualized;
                } else {
                    // Keep the logical voice active if the two native playback paths
                    // could not be suspended as one operation. Roll back whichever
                    // path was stopped so spatial and non-spatial playback stay paired.
                    const ma_uint64 rollbackFrame = ma_engine_get_time_in_pcm_frames(&m_state->engine);
                    bool rollbackSucceeded = true;
                    if (primaryStop == MA_SUCCESS) {
                        rollbackSucceeded = ma_sound_seek_to_pcm_frame(&voice->sound, cursor) == MA_SUCCESS;
                        ma_sound_set_start_time_in_pcm_frames(&voice->sound, rollbackFrame);
                        rollbackSucceeded = ma_sound_start(&voice->sound) == MA_SUCCESS && rollbackSucceeded;
                    }
                    if (secondaryStop == MA_SUCCESS) {
                        const bool seekSucceeded =
                            ma_sound_seek_to_pcm_frame(&voice->nonSpatialSound, cursor) == MA_SUCCESS;
                        ma_sound_set_start_time_in_pcm_frames(&voice->nonSpatialSound, rollbackFrame);
                        rollbackSucceeded = ma_sound_start(&voice->nonSpatialSound) == MA_SUCCESS &&
                            seekSucceeded && rollbackSucceeded;
                    }
                    if (!rollbackSucceeded) {
                        (void)TransitionVoiceStateLocked(*m_state, *voice, AudioPlaybackState::Failed);
                        voice->lastError = {AudioPlaybackErrorCode::RuntimePlaybackFailure, 0,
                            "Virtualization could not suspend or roll back both native playback paths.",
                            voice->sourcePath};
                        PublishPlaybackEventLocked(*m_state, *voice, AudioPlaybackEventType::Failed);
                    }
                }
            }
        } else if (voice->isVirtualized && shouldReactivate) {
            if (activeVoiceCount >= m_state->maxVoices) {
                ++stats.reactivationDeferredByVoiceBudget;
                ++stats.currentlyVirtualized;
                continue;
            }
            const ma_uint64 cursor = voice->pausedFrame;
            const ma_uint64 startFrame = ma_engine_get_time_in_pcm_frames(&m_state->engine);
            if (ma_sound_seek_to_pcm_frame(&voice->sound, cursor) == MA_SUCCESS &&
                ma_sound_seek_to_pcm_frame(&voice->nonSpatialSound, cursor) == MA_SUCCESS) {
                ma_sound_set_start_time_in_pcm_frames(&voice->sound, startFrame);
                ma_sound_set_start_time_in_pcm_frames(&voice->nonSpatialSound, startFrame);
                const bool primaryStarted = ma_sound_start(&voice->sound) == MA_SUCCESS;
                const bool secondaryStarted = primaryStarted &&
                    ma_sound_start(&voice->nonSpatialSound) == MA_SUCCESS;
                if (primaryStarted && secondaryStarted) {
                    voice->startEngineFrame = startFrame;
                    (void)TransitionVoiceStateLocked(*m_state, *voice, AudioPlaybackState::Playing);
                    voice->isVirtualized = false;
                    PublishPlaybackEventLocked(*m_state, *voice, AudioPlaybackEventType::Reactivated);
                    ++activeVoiceCount;
                    ++stats.reactivated;
                } else {
                    (void)ma_sound_stop(&voice->sound);
                    (void)ma_sound_stop(&voice->nonSpatialSound);
                    (void)ma_sound_seek_to_pcm_frame(&voice->sound, cursor);
                    (void)ma_sound_seek_to_pcm_frame(&voice->nonSpatialSound, cursor);
                }
            }
        }
        if (voice->isVirtualized) ++stats.currentlyVirtualized;
    }
    return stats;
}

AudioCommandSubmissionResult AudioEngine::SubmitVoiceCommand(const AudioVoiceCommand& command) noexcept {
    if (!m_state || command.voiceId == 0 ||
        static_cast<std::uint8_t>(command.type) > static_cast<std::uint8_t>(AudioVoiceCommandType::SetPosition) ||
        ((command.type == AudioVoiceCommandType::SetVolume || command.type == AudioVoiceCommandType::SetPitch) &&
            !std::isfinite(command.value)) ||
        (command.type == AudioVoiceCommandType::SetPosition &&
            (!std::isfinite(command.position[0]) || !std::isfinite(command.position[1]) ||
             !std::isfinite(command.position[2])))) {
        if (m_state) m_state->voiceCommandsRejected.fetch_add(1, std::memory_order_relaxed);
        return AudioCommandSubmissionResult::InvalidCommand;
    }
    auto& state = *m_state;
    if (!state.acceptingVoiceCommands.load(std::memory_order_seq_cst))
        return AudioCommandSubmissionResult::EngineNotInitialized;
    state.activeVoiceCommandProducers.fetch_add(1, std::memory_order_seq_cst);
    struct ProducerGuard {
        Detail::AudioEngineState& state;
        ~ProducerGuard() { state.activeVoiceCommandProducers.fetch_sub(1, std::memory_order_seq_cst); }
    } guard{state};
    if (!state.acceptingVoiceCommands.load(std::memory_order_seq_cst))
        return AudioCommandSubmissionResult::EngineNotInitialized;
    auto& destination = command.type == AudioVoiceCommandType::Stop
        ? state.criticalVoiceCommandQueue : state.voiceCommandQueue;
    const auto result = destination.TryPushWith([&command, &state](Detail::QueuedAudioVoiceCommand& queued) noexcept {
        queued.command = command;
        queued.sequence = state.nextVoiceCommandSequence.fetch_add(1, std::memory_order_relaxed);
        if (queued.sequence == 0)
            queued.sequence = state.nextVoiceCommandSequence.fetch_add(1, std::memory_order_relaxed);
    });
    if (result == Detail::BoundedMpscQueue<Detail::QueuedAudioVoiceCommand, 1024>::PushResult::Accepted) {
        state.voiceCommandsSubmitted.fetch_add(1, std::memory_order_relaxed);
        if (command.type == AudioVoiceCommandType::Stop)
            state.criticalVoiceCommandsSubmitted.fetch_add(1, std::memory_order_relaxed);
        const auto depth = static_cast<std::uint64_t>(
            state.voiceCommandQueue.ApproximateSize() + state.criticalVoiceCommandQueue.ApproximateSize());
        auto observed = state.voiceCommandMaxOccupancy.load(std::memory_order_relaxed);
        for (unsigned int attempt = 0; attempt < 8 && depth > observed; ++attempt)
            if (state.voiceCommandMaxOccupancy.compare_exchange_weak(observed, depth,
                std::memory_order_relaxed, std::memory_order_relaxed)) break;
        return AudioCommandSubmissionResult::Accepted;
    }
    state.voiceCommandsRejected.fetch_add(1, std::memory_order_relaxed);
    if (result == Detail::BoundedMpscQueue<Detail::QueuedAudioVoiceCommand, 1024>::PushResult::Full) {
        state.voiceCommandQueueFull.fetch_add(1, std::memory_order_relaxed);
        if (command.type == AudioVoiceCommandType::Stop)
            state.criticalVoiceCommandQueueFull.fetch_add(1, std::memory_order_relaxed);
        return AudioCommandSubmissionResult::QueueFull;
    }
    if (result == Detail::BoundedMpscQueue<Detail::QueuedAudioVoiceCommand, 1024>::PushResult::Contended) {
        state.voiceCommandProducerContention.fetch_add(1, std::memory_order_relaxed);
        return AudioCommandSubmissionResult::QueueContended;
    }
    return AudioCommandSubmissionResult::EngineNotInitialized;
}
std::size_t AudioEngine::ProcessVoiceCommandQueue(std::size_t maxCommands) {
    if (!m_state || maxCommands == 0 ||
        !m_state->acceptingVoiceCommands.load(std::memory_order_seq_cst)) return 0;
    auto& state = *m_state;
    bool expectedInactive = false;
    if (!state.voiceCommandConsumerActive.compare_exchange_strong(expectedInactive, true,
        std::memory_order_acq_rel, std::memory_order_relaxed)) return 0;
    state.activeVoiceCommandConsumers.fetch_add(1, std::memory_order_seq_cst);
    struct ConsumerGuard {
        Detail::AudioEngineState& state;
        ~ConsumerGuard() {
            state.activeVoiceCommandConsumers.fetch_sub(1, std::memory_order_seq_cst);
            state.voiceCommandConsumerActive.store(false, std::memory_order_release);
        }
    } consumerGuard{state};
    if (!state.acceptingVoiceCommands.load(std::memory_order_seq_cst)) return 0;
    const std::size_t pendingAtBoundary =
        state.criticalVoiceCommandQueue.ApproximateSize() + state.voiceCommandQueue.ApproximateSize();
    const std::size_t limit = (std::min)(maxCommands, pendingAtBoundary);
    std::size_t processed = 0;
    AudioVoiceCommand command{};
    while (processed < limit) {
        Detail::QueuedAudioVoiceCommand criticalHead{}, normalHead{}, queued{};
        const bool hasCritical = state.criticalVoiceCommandQueue.TryPeek(criticalHead);
        const bool hasNormal = state.voiceCommandQueue.TryPeek(normalHead);
        if (!hasCritical && !hasNormal) break;
        const bool takeCritical = hasCritical &&
            (!hasNormal || criticalHead.sequence < normalHead.sequence);
        const std::uint64_t nextSequence = takeCritical ? criticalHead.sequence : normalHead.sequence;
        // A producer may have reserved an earlier slot but not published it yet.
        // Never execute a later command from the other lane across that gap.
        if (nextSequence != state.nextVoiceCommandToExecute) break;
        const bool popped = takeCritical
            ? state.criticalVoiceCommandQueue.TryPop(queued)
            : state.voiceCommandQueue.TryPop(queued);
        if (!popped) break;
        ++processed;
        command = queued.command;
        ++state.nextVoiceCommandToExecute;
        if (state.nextVoiceCommandToExecute == 0) ++state.nextVoiceCommandToExecute;
        AudioVoice voice = FindVoiceById(command.voiceId);
        bool succeeded = false;
        if (voice) {
            switch (command.type) {
            case AudioVoiceCommandType::Play: succeeded = voice.Play(); break;
            case AudioVoiceCommandType::Pause: succeeded = voice.Pause(); break;
            case AudioVoiceCommandType::Stop: succeeded = voice.Stop(); break;
            case AudioVoiceCommandType::SetVolume: succeeded = voice.SetVolume(command.value); break;
            case AudioVoiceCommandType::SetPitch: succeeded = voice.SetPitch(command.value); break;
            case AudioVoiceCommandType::SetPosition: succeeded = voice.SetPosition(command.position); break;
            }
        } else state.voiceCommandInvalidVoice.fetch_add(1, std::memory_order_relaxed);
        if (succeeded) state.voiceCommandsExecuted.fetch_add(1, std::memory_order_relaxed);
        else state.voiceCommandsRejected.fetch_add(1, std::memory_order_relaxed);
    }
    if (pendingAtBoundary > processed)
        state.voiceCommandDeferredBatches.fetch_add(1, std::memory_order_relaxed);
    return processed;
}
AudioVoiceCommandQueueStats AudioEngine::GetVoiceCommandQueueStats() const noexcept {
    AudioVoiceCommandQueueStats stats{};
    if (!m_state) return stats;
    stats.submitted = m_state->voiceCommandsSubmitted.load(std::memory_order_relaxed);
    stats.executed = m_state->voiceCommandsExecuted.load(std::memory_order_relaxed);
    stats.rejected = m_state->voiceCommandsRejected.load(std::memory_order_relaxed);
    stats.queueFull = m_state->voiceCommandQueueFull.load(std::memory_order_relaxed);
    stats.criticalSubmitted = m_state->criticalVoiceCommandsSubmitted.load(std::memory_order_relaxed);
    stats.criticalQueueFull = m_state->criticalVoiceCommandQueueFull.load(std::memory_order_relaxed);
    stats.criticalDepth = m_state->criticalVoiceCommandQueue.ApproximateSize();
    stats.criticalCapacity = m_state->criticalVoiceCommandQueue.Capacity();
    stats.producerContention = m_state->voiceCommandProducerContention.load(std::memory_order_relaxed);
    stats.invalidVoice = m_state->voiceCommandInvalidVoice.load(std::memory_order_relaxed);
    stats.cancelledOnShutdown = m_state->voiceCommandsCancelledOnShutdown.load(std::memory_order_relaxed);
    stats.deferredBatches = m_state->voiceCommandDeferredBatches.load(std::memory_order_relaxed);
    stats.maxObservedOccupancy = m_state->voiceCommandMaxOccupancy.load(std::memory_order_relaxed);
    stats.approximateDepth = m_state->voiceCommandQueue.ApproximateSize() +
        m_state->criticalVoiceCommandQueue.ApproximateSize();
    stats.capacity = m_state->voiceCommandQueue.Capacity();
    return stats;
}

AudioCommandQueueStats AudioEngine::GetCommandQueueStats() const noexcept {
    AudioCommandQueueStats stats;
    if (!m_state) return stats;
    stats.submitted = m_state->commandsSubmitted.load(std::memory_order_relaxed);
    stats.executed = m_state->commandsExecuted.load(std::memory_order_relaxed);
    stats.rejected = m_state->commandsRejected.load(std::memory_order_relaxed);
    stats.queueFull = m_state->commandQueueFull.load(std::memory_order_relaxed);
    stats.producerContention = m_state->commandProducerContention.load(std::memory_order_relaxed);
    stats.invalidTarget = m_state->commandInvalidTarget.load(std::memory_order_relaxed);
    stats.deferredCallbacks = m_state->commandDeferredCallbacks.load(std::memory_order_relaxed);
    stats.cancelledOnShutdown = m_state->commandCancelledOnShutdown.load(std::memory_order_relaxed);
    stats.maxObservedOccupancy = m_state->commandMaxOccupancy.load(std::memory_order_relaxed);
    stats.approximateDepth = m_state->commandQueue.ApproximateSize();
    stats.capacity = m_state->commandQueue.Capacity();
    return stats;
}

bool AudioEngine::SetPlaybackAutomationTracks(std::vector<AudioAutomationTrack> tracks) {
    if (!m_state || tracks.size() > 4096) return false;
    std::scoped_lock lock(m_state->mutex);
    if (!m_state->initialized) return false;
    const float nyquistLimit = static_cast<float>(ma_engine_get_sample_rate(&m_state->engine)) * 0.49f;
    const float maxDelay = static_cast<float>(AudioDspChain::ReverbBufferFrames - 1) /
        static_cast<float>(ma_engine_get_sample_rate(&m_state->engine));
    for (const auto& track : tracks) {
        if (!track.IsValid()) return false;
        const auto& binding = track.binding;
        if (binding.targetKind == AudioAutomationTargetKind::Bus &&
            !m_state->buses.contains(binding.targetId)) return false;
        if (binding.targetKind == AudioAutomationTargetKind::DspEffect) {
            const auto bus = m_state->buses.find(binding.targetId);
            if (bus == m_state->buses.end() || !bus->second->dspChain ||
                binding.effectIndex >= bus->second->dspChain->EffectCount()) return false;
            AudioDspChain::EffectConfig effect{};
            if (!bus->second->dspChain->GetEffectConfig(binding.effectIndex, effect)) return false;
            using Effect = AudioDspChain::EffectType;
            const bool isEq = effect.type == Effect::ParametricEq || effect.type == Effect::LowPass ||
                effect.type == Effect::HighPass || effect.type == Effect::LowShelf || effect.type == Effect::HighShelf;
            const bool wetDry = effect.type == Effect::Reverb || effect.type == Effect::Delay ||
                effect.type == Effect::Saturation || effect.type == Effect::RoomReverb;
            bool compatible = false;
            switch (binding.parameter) {
            case AudioAutomationParameter::FrequencyHz:
            case AudioAutomationParameter::GainDb: compatible = isEq; break;
            case AudioAutomationParameter::Wet:
            case AudioAutomationParameter::Dry: compatible = wetDry; break;
            case AudioAutomationParameter::ThresholdDb:
            case AudioAutomationParameter::Ratio: compatible = effect.type == Effect::Compressor; break;
            case AudioAutomationParameter::CeilingDb: compatible = effect.type == Effect::Limiter; break;
            case AudioAutomationParameter::DelaySeconds:
            case AudioAutomationParameter::Feedback: compatible = effect.type == Effect::Delay; break;
            case AudioAutomationParameter::Drive: compatible = effect.type == Effect::Saturation; break;
            case AudioAutomationParameter::Pan: compatible = effect.type == Effect::StereoPan; break;
            case AudioAutomationParameter::ModulationRateHz:
            case AudioAutomationParameter::ModulationDepth: compatible = effect.type == Effect::Tremolo; break;
            case AudioAutomationParameter::BitDepth: compatible = effect.type == Effect::BitCrusher; break;
            default: break;
            }
            if (!compatible) return false;
        }
        float minimum = 0.0f, maximum = 4.0f;
        switch (binding.parameter) {
        case AudioAutomationParameter::Volume: minimum = 0.0f; maximum = 4.0f; break;
        case AudioAutomationParameter::Pitch: minimum = 0.05f; maximum = 8.0f; break;
        case AudioAutomationParameter::SpatialBlend: minimum = 0.0f; maximum = 1.0f; break;
        case AudioAutomationParameter::Priority: minimum = 0.0f; maximum = 1.0f; break;
        case AudioAutomationParameter::DopplerFactor: minimum = 0.0f; maximum = 10.0f; break;
        case AudioAutomationParameter::FrequencyHz: minimum = 20.0f; maximum = std::min(20000.0f, nyquistLimit); break;
        case AudioAutomationParameter::GainDb: minimum = -24.0f; maximum = 24.0f; break;
        case AudioAutomationParameter::Wet: minimum = 0.0f; maximum = 1.0f; break;
        case AudioAutomationParameter::Dry: minimum = 0.0f; maximum = 2.0f; break;
        case AudioAutomationParameter::ThresholdDb: minimum = -60.0f; maximum = 0.0f; break;
        case AudioAutomationParameter::Ratio: minimum = 1.0f; maximum = 40.0f; break;
        case AudioAutomationParameter::CeilingDb: minimum = -24.0f; maximum = 0.0f; break;
        case AudioAutomationParameter::DelaySeconds: minimum = 0.001f; maximum = maxDelay; break;
        case AudioAutomationParameter::Feedback: minimum = 0.0f; maximum = 0.95f; break;
        case AudioAutomationParameter::Drive: minimum = 1.0f; maximum = 20.0f; break;
        case AudioAutomationParameter::Pan: minimum = -1.0f; maximum = 1.0f; break;
        case AudioAutomationParameter::ModulationRateHz: minimum = 0.1f; maximum = 20.0f; break;
        case AudioAutomationParameter::ModulationDepth: minimum = 0.0f; maximum = 1.0f; break;
        case AudioAutomationParameter::BitDepth: minimum = 2.0f; maximum = 16.0f; break;
        default: return false;
        }
        for (const auto& key : track.lane.Keys())
            if (!std::isfinite(key.value) || key.value < minimum || key.value > maximum) return false;
    }
    for (const auto& track : tracks) {
        if (track.binding.targetKind != AudioAutomationTargetKind::AudioVoice) continue;
        bool found = false;
        for (const auto& weak : m_state->voices) {
            const auto voice = weak.lock();
            if (voice && voice->identity != 0 &&
                std::to_string(voice->identity) == track.binding.targetId &&
                voice->initialized.load(std::memory_order_acquire) &&
                voice->lifecycleRegistered) { found = true; break; }
        }
        if (!found) return false;
    }
    m_state->automationTracks = std::move(tracks);
    m_state->automationStats.trackCount = m_state->automationTracks.size();
    m_state->automationStats.voiceTrackCount = static_cast<std::size_t>(std::count_if(
        m_state->automationTracks.begin(), m_state->automationTracks.end(),
        [](const AudioAutomationTrack& track) {
            return track.binding.targetKind == AudioAutomationTargetKind::AudioVoice;
        }));
    return true;
}

void AudioEngine::ClearPlaybackAutomationTracks() noexcept {
    if (!m_state) return;
    std::scoped_lock lock(m_state->mutex);
    m_state->automationTracks.clear();
    m_state->automationStats.trackCount = 0;
    m_state->automationStats.voiceTrackCount = 0;
}

AudioVoiceEnvelopeStats AudioEngine::UpdateVoiceEnvelopes(float deltaSeconds) noexcept {
    AudioVoiceEnvelopeStats result{};
    if (!m_state || !std::isfinite(deltaSeconds) || deltaSeconds <= 0.0f) return result;
    deltaSeconds = std::clamp(deltaSeconds, 1.0e-5f, 0.25f);
    std::scoped_lock lock(m_state->mutex);
    if (!m_state->initialized) return result;
    result = m_state->envelopeStats;
    ++result.updatePasses;
    result.voicesEvaluated = 0;
    for (auto it = m_state->voices.begin(); it != m_state->voices.end();) {
        auto voice = it->lock();
        if (!voice) { it = m_state->voices.erase(it); continue; }
        ++it;
        if (!voice->initialized.load(std::memory_order_acquire) || !voice->lifecycleRegistered ||
            !voice->envelopeState.active || voice->playbackState != AudioPlaybackState::Playing) continue;
        ++result.voicesEvaluated;
        float remaining = deltaSeconds;
        bool changed = false;
        for (int transitionGuard = 0; transitionGuard < 4 && remaining > 0.0f &&
            voice->envelopeState.active; ++transitionGuard) {
            auto& envelope = voice->envelopeState;
            float duration = 0.0f;
            switch (envelope.stage) {
            case AudioVoiceEnvelopeStage::Attack: duration = voice->envelopeConfig.attackSeconds; break;
            case AudioVoiceEnvelopeStage::Decay: duration = voice->envelopeConfig.decaySeconds; break;
            case AudioVoiceEnvelopeStage::Release: duration = voice->envelopeConfig.releaseSeconds; break;
            default: remaining = 0.0f; continue;
            }
            if (duration <= 0.0f) {
                envelope.elapsedSeconds = 0.0f;
            } else {
                const float step = std::min(remaining, duration - envelope.elapsedSeconds);
                envelope.elapsedSeconds += step;
                remaining -= step;
            }
            const float phase = duration <= 0.0f ? 1.0f :
                std::clamp(envelope.elapsedSeconds / duration, 0.0f, 1.0f);
            if (envelope.stage == AudioVoiceEnvelopeStage::Attack) {
                envelope.gain = phase;
                if (phase >= 1.0f) {
                    envelope.gain = 1.0f;
                    envelope.stage = voice->envelopeConfig.decaySeconds > 0.0f
                        ? AudioVoiceEnvelopeStage::Decay : AudioVoiceEnvelopeStage::Sustain;
                    envelope.elapsedSeconds = 0.0f;
                    ++result.stageTransitions; ++envelope.revision; changed = true;
                }
            } else if (envelope.stage == AudioVoiceEnvelopeStage::Decay) {
                envelope.gain = 1.0f + (voice->envelopeConfig.sustainLevel - 1.0f) * phase;
                if (phase >= 1.0f) {
                    envelope.gain = voice->envelopeConfig.sustainLevel;
                    envelope.stage = AudioVoiceEnvelopeStage::Sustain;
                    envelope.elapsedSeconds = 0.0f;
                    ++result.stageTransitions; ++envelope.revision; changed = true;
                }
            } else if (envelope.stage == AudioVoiceEnvelopeStage::Release) {
                envelope.gain = voice->envelopeReleaseStartGain * (1.0f - phase);
                if (phase >= 1.0f) {
                    envelope.gain = 0.0f;
                    envelope.active = false;
                    envelope.stage = AudioVoiceEnvelopeStage::Finished;
                    envelope.elapsedSeconds = 0.0f;
                    ++result.stageTransitions; ++result.completedReleases; ++envelope.revision;
                    changed = true;
                    if (voice->envelopeConfig.stopOnReleaseComplete) {
                        const ma_result a = ma_sound_stop(&voice->sound);
                        const ma_result b = voice->nonSpatialInitialized
                            ? ma_sound_stop(&voice->nonSpatialSound) : MA_SUCCESS;
                        if (a == MA_SUCCESS && b == MA_SUCCESS &&
                            TransitionVoiceStateLocked(*m_state, *voice, AudioPlaybackState::Stopped))
                            ++result.stoppedVoices;
                    }
                }
            }
            changed = true;
        }
        if (changed) {
            ApplySpatialBlendGains(*voice);
            ++result.gainUpdates;
        }
    }
    m_state->envelopeStats = result;
    return result;
}
AudioVoiceEnvelopeStats AudioEngine::GetVoiceEnvelopeStats() const noexcept {
    if (!m_state) return {};
    std::scoped_lock lock(m_state->mutex);
    return m_state->envelopeStats;
}

bool AudioEngine::EvaluatePlaybackAutomation(std::uint64_t playbackFrame) noexcept {
    if (!m_state) return false;
    try {
    std::vector<AudioAutomationTrack> tracks;
    {
        std::scoped_lock lock(m_state->mutex);
        if (!m_state->initialized) return false;
        try { tracks = m_state->automationTracks; }
        catch (...) { ++m_state->automationStats.failedApplications; return false; }
        ++m_state->automationStats.evaluationPasses;
        m_state->automationStats.lastEvaluatedFrame = playbackFrame;
    }
    struct EffectUpdate {
        std::string bus;
        std::size_t index = 0;
        AudioDspChain::EffectConfig config{};
    };
    std::vector<EffectUpdate> effects;
    std::uint64_t applied = 0, failed = 0;
    for (const auto& track : tracks) {
        const auto& binding = track.binding;
        const float value = track.lane.Evaluate(playbackFrame);
        bool succeeded = false;
        if (binding.targetKind == AudioAutomationTargetKind::Bus) {
            succeeded = SetBusVolume(binding.targetId, value);
        } else if (binding.targetKind == AudioAutomationTargetKind::AudioSource ||
                   binding.targetKind == AudioAutomationTargetKind::AudioVoice) {
            std::vector<AudioVoice> targets;
            {
                std::scoped_lock lock(m_state->mutex);
                if (!m_state->initialized) return false;
                try {
                    for (auto it = m_state->voices.begin(); it != m_state->voices.end();) {
                        auto voice = it->lock();
                        if (!voice) { it = m_state->voices.erase(it); continue; }
                        ++it;
                        const bool matches = binding.targetKind == AudioAutomationTargetKind::AudioVoice
                            ? std::to_string(voice->identity) == binding.targetId
                            : voice->sourcePath == binding.targetId;
                        if (matches && voice->initialized.load(std::memory_order_acquire) &&
                            voice->lifecycleRegistered)
                            targets.push_back(AudioVoice(std::move(voice)));
                    }
                } catch (...) { ++failed; continue; }
            }
            if (targets.empty()) { ++failed; continue; }
            for (const auto& voice : targets) {
                bool changed = false;
                switch (binding.parameter) {
                case AudioAutomationParameter::Volume: changed = voice.SetVolume(value); break;
                case AudioAutomationParameter::Pitch: changed = voice.SetPitch(value); break;
                case AudioAutomationParameter::SpatialBlend: changed = voice.SetSpatialBlend(value); break;
                case AudioAutomationParameter::Priority: changed = voice.SetPriority(value); break;
                case AudioAutomationParameter::DopplerFactor: changed = voice.SetDopplerFactor(value); break;
                default: break;
                }
                if (changed) {
                    ++applied;
                    if (binding.targetKind == AudioAutomationTargetKind::AudioVoice) {
                        std::scoped_lock statsLock(m_state->mutex);
                        ++m_state->automationStats.voiceValuesApplied;
                    }
                    succeeded = true;
                } else ++failed;
            }
        } else if (binding.targetKind == AudioAutomationTargetKind::DspEffect) {
            auto update = std::find_if(effects.begin(), effects.end(), [&](const EffectUpdate& item) {
                return item.bus == binding.targetId && item.index == binding.effectIndex;
            });
            if (update == effects.end()) {
                EffectUpdate item;
                item.bus = binding.targetId;
                item.index = binding.effectIndex;
                if (!GetBusDspEffectConfig(item.bus, item.index, item.config)) {
                    ++failed;
                    continue;
                }
                effects.push_back(std::move(item));
                update = std::prev(effects.end());
            }
            switch (binding.parameter) {
            case AudioAutomationParameter::FrequencyHz: update->config.frequencyHz = value; break;
            case AudioAutomationParameter::GainDb: update->config.gainDb = value; break;
            case AudioAutomationParameter::Wet: update->config.wet = value; break;
            case AudioAutomationParameter::Dry: update->config.dry = value; break;
            case AudioAutomationParameter::ThresholdDb: update->config.thresholdDb = value; break;
            case AudioAutomationParameter::Ratio: update->config.ratio = value; break;
            case AudioAutomationParameter::CeilingDb: update->config.ceilingDb = value; break;
            case AudioAutomationParameter::DelaySeconds: update->config.delaySeconds = value; break;
            case AudioAutomationParameter::Feedback: update->config.feedback = value; break;
            case AudioAutomationParameter::Drive: update->config.drive = value; break;
            case AudioAutomationParameter::Pan: update->config.pan = value; break;
            case AudioAutomationParameter::ModulationRateHz: update->config.modulationRateHz = value; break;
            case AudioAutomationParameter::ModulationDepth: update->config.modulationDepth = value; break;
            case AudioAutomationParameter::BitDepth: update->config.bitDepth = value; break;
            default: ++failed; break;
            }
            succeeded = true;
        }
        if (binding.targetKind == AudioAutomationTargetKind::Bus) {
            if (succeeded) ++applied;
            else ++failed;
        }
    }
    for (const auto& update : effects) {
        if (SetBusDspEffect(update.bus, update.index, update.config)) ++applied;
        else ++failed;
    }
    {
        std::scoped_lock lock(m_state->mutex);
        m_state->automationStats.valuesApplied += applied;
        m_state->automationStats.failedApplications += failed;
    }
    return failed == 0;
    } catch (...) {
        std::scoped_lock lock(m_state->mutex);
        ++m_state->automationStats.failedApplications;
        return false;
    }
}

AudioAutomationStats AudioEngine::GetPlaybackAutomationStats() const noexcept {
    if (!m_state) return {};
    std::scoped_lock lock(m_state->mutex);
    return m_state->automationStats;
}

bool AudioEngine::ReadPcmFrames(float* output, std::uint64_t frameCount, std::uint64_t& framesRead) noexcept {
    framesRead = 0;
    if (!m_state || output == nullptr || frameCount == 0) return false;
    std::scoped_lock lock(m_state->mutex);
    if (!m_state->initialized || !m_state->noDevice) return false;
    return ma_engine_read_pcm_frames(&m_state->engine, output, frameCount, &framesRead) == MA_SUCCESS;
}
namespace { void RefreshBusMix(Detail::AudioEngineState& state) noexcept; }

bool AudioEngine::SetBusVolume(const std::string& name, float volume) noexcept {
    if (!m_state || !std::isfinite(volume) || volume < 0.0f) return false;
    std::scoped_lock lock(m_state->mutex); const auto it = m_state->buses.find(name);
    if (!m_state->initialized || it == m_state->buses.end()) return false;
    it->second->baseVolume = volume;
    RefreshBusMix(*m_state);
    return true;
}
namespace {
void RefreshBusMix(Detail::AudioEngineState& state) noexcept {
    bool hasSolo = false;
    for (const auto& entry : state.buses) hasSolo = hasSolo || entry.second->solo;
    auto isAncestor = [&](const std::string& ancestor, const std::string& child) {
        std::string current = child;
        for (std::size_t depth = 0; depth < state.buses.size() && !current.empty(); ++depth) {
            if (current == ancestor) return true;
            const auto found = state.buses.find(current);
            if (found == state.buses.end()) break;
            current = found->second->parentName;
        }
        return false;
    };
    for (auto& entry : state.buses) {
        auto& bus = *entry.second;
        bool audible = !hasSolo;
        if (hasSolo) for (const auto& candidate : state.buses) {
            if (candidate.second->solo &&
                (isAncestor(bus.name, candidate.first) || isAncestor(candidate.first, bus.name))) {
                audible = true; break;
            }
        }
        float duckGain = 1.0f;
        for (const auto& rule : state.duckingRules)
            if (rule.second.targetBus == bus.name) duckGain *= rule.second.gain;
        ma_sound_group_set_volume(&bus.group, (!bus.muted && audible) ? bus.baseVolume * duckGain : 0.0f);
    }
}
}
bool AudioEngine::SetBusMuted(const std::string& name, bool muted) noexcept {
    if (!m_state) return false;
    std::scoped_lock lock(m_state->mutex);
    const auto it = m_state->buses.find(name);
    if (!m_state->initialized || it == m_state->buses.end()) return false;
    it->second->muted = muted; RefreshBusMix(*m_state); return true;
}
bool AudioEngine::SetBusSolo(const std::string& name, bool solo) noexcept {
    if (!m_state) return false;
    std::scoped_lock lock(m_state->mutex);
    const auto it = m_state->buses.find(name);
    if (!m_state->initialized || it == m_state->buses.end()) return false;
    it->second->solo = solo; RefreshBusMix(*m_state); return true;
}
bool AudioEngine::IsBusMuted(const std::string& name) const noexcept {
    if (!m_state) return false;
    std::scoped_lock lock(m_state->mutex); const auto it = m_state->buses.find(name);
    return m_state->initialized && it != m_state->buses.end() && it->second->muted;
}
bool AudioEngine::IsBusSolo(const std::string& name) const noexcept {
    if (!m_state) return false;
    std::scoped_lock lock(m_state->mutex); const auto it = m_state->buses.find(name);
    return m_state->initialized && it != m_state->buses.end() && it->second->solo;
}
bool AudioEngine::SetBusParent(const std::string& name, const std::string& parent) noexcept {
    if (!m_state || name.empty() || parent.empty() || name == "Master" || name == parent) return false;
    std::scoped_lock lock(m_state->mutex);
    if (!m_state->initialized) return false;
    const auto busIt = m_state->buses.find(name), parentIt = m_state->buses.find(parent);
    if (busIt == m_state->buses.end() || parentIt == m_state->buses.end()) return false;
    std::string current = parent;
    for (std::size_t depth = 0; depth <= m_state->buses.size(); ++depth) {
        if (current == name) return false;
        const auto it = m_state->buses.find(current);
        if (it == m_state->buses.end() || it->second->parentName.empty()) break;
        current = it->second->parentName;
    }
    auto& bus = *busIt->second;
    if (bus.parentName == parent) return true;
    const std::string oldParentName = bus.parentName;
    if (ma_node_detach_output_bus(reinterpret_cast<ma_node*>(&bus.dspNode), 0) != MA_SUCCESS) return false;
    const ma_result result = ma_node_attach_output_bus(reinterpret_cast<ma_node*>(&bus.dspNode), 0,
        reinterpret_cast<ma_node*>(&parentIt->second->group), 0);
    if (result != MA_SUCCESS) {
        const auto oldParent = m_state->buses.find(oldParentName);
        if (oldParent != m_state->buses.end())
            (void)ma_node_attach_output_bus(reinterpret_cast<ma_node*>(&bus.dspNode), 0,
                reinterpret_cast<ma_node*>(&oldParent->second->group), 0);
        return false;
    }
    bus.parentName = parent; RefreshBusMix(*m_state); return true;
}
std::string AudioEngine::GetBusParent(const std::string& name) const {
    if (!m_state) return {};
    std::scoped_lock lock(m_state->mutex); const auto it = m_state->buses.find(name);
    return !m_state->initialized || it == m_state->buses.end() ? std::string{} : it->second->parentName;
}

float AudioEngine::GetBusVolume(const std::string& name) const noexcept {
    if (!m_state) return -1.0f; std::scoped_lock lock(m_state->mutex); const auto it = m_state->buses.find(name);
    return !m_state->initialized || it == m_state->buses.end() ? -1.0f : it->second->baseVolume;
}
bool AudioEngine::AddDuckingRule(const AudioDuckingConfig& config, std::uint32_t& ruleId) {
    if (!m_state || config.sourceBus.empty() || config.targetBus.empty() || config.sourceBus == config.targetBus ||
        !std::isfinite(config.thresholdDb) || !std::isfinite(config.attenuationDb) || config.attenuationDb > 0.0f ||
        !std::isfinite(config.attackSeconds) || !std::isfinite(config.releaseSeconds) || config.attackSeconds <= 0.0f || config.releaseSeconds <= 0.0f) return false;
    std::scoped_lock lock(m_state->mutex);
    if (!m_state->initialized || !m_state->buses.contains(config.sourceBus) || !m_state->buses.contains(config.targetBus)) return false;
    Detail::AudioDuckingState rule; rule.id = m_state->nextDuckingId++; rule.sourceBus = config.sourceBus; rule.targetBus = config.targetBus;
    rule.thresholdDb = config.thresholdDb; rule.attenuationDb = config.attenuationDb; rule.attackSeconds = config.attackSeconds; rule.releaseSeconds = config.releaseSeconds;
    ruleId = rule.id; m_state->duckingRules.emplace(rule.id, std::move(rule)); return true;
}
bool AudioEngine::UpdateDucking(std::uint32_t ruleId, float sourceLevelDb, float deltaSeconds) noexcept {
    if (!m_state || !std::isfinite(sourceLevelDb) || !std::isfinite(deltaSeconds) || deltaSeconds <= 0.0f) return false;
    std::scoped_lock lock(m_state->mutex); if (!m_state->initialized) return false;
    auto ruleIt = m_state->duckingRules.find(ruleId); if (ruleIt == m_state->duckingRules.end()) return false;
    auto& rule = ruleIt->second; const float target = sourceLevelDb >= rule.thresholdDb ? std::pow(10.0f, rule.attenuationDb / 20.0f) : 1.0f;
    const float tau = target < rule.gain ? rule.attackSeconds : rule.releaseSeconds;
    rule.gain += (target - rule.gain) * (1.0f - std::exp(-deltaSeconds / tau));
    auto busIt = m_state->buses.find(rule.targetBus); if (busIt == m_state->buses.end()) return false;
    RefreshBusMix(*m_state);
    return true;
}
void AudioEngine::StopAll() noexcept {
    if (!m_state) return; std::scoped_lock lock(m_state->mutex);
    for (auto it = m_state->voices.begin(); it != m_state->voices.end();) {
        if (auto voice = it->lock()) {
            if (voice->initialized.load(std::memory_order_acquire)) {
                RecordPlaybackHistoryLocked(*m_state, *voice);
                const ma_result primaryStop = ma_sound_stop(&voice->sound);
                const ma_result secondaryStop = voice->nonSpatialInitialized
                    ? ma_sound_stop(&voice->nonSpatialSound) : MA_SUCCESS;
                (void)TransitionVoiceStateLocked(*m_state, *voice, primaryStop == MA_SUCCESS && secondaryStop == MA_SUCCESS
                    ? AudioPlaybackState::Stopped : AudioPlaybackState::Failed);
                voice->pausedFrame = 0;
            } else {
                (void)TransitionVoiceStateLocked(*m_state, *voice, AudioPlaybackState::Invalidated);
            }
            ++it;
        } else it = m_state->voices.erase(it);
    }
}
bool AudioEngine::SetMasterVolume(float volume) noexcept {
    if (!m_state || !std::isfinite(volume) || volume < 0.0f) return false;
    std::scoped_lock lock(m_state->mutex); if (!m_state->initialized) return false;
    ma_engine_set_volume(&m_state->engine, volume); return true;
}
bool AudioEngine::SetListener(const std::array<float, 3>& p, const std::array<float, 3>& d,
    const std::array<float, 3>& up) noexcept {
    return SetListener(p, d, up, {0.0f, 0.0f, 0.0f});
}
bool AudioEngine::SetListener(const std::array<float, 3>& p, const std::array<float, 3>& d,
    const std::array<float, 3>& up, const std::array<float, 3>& velocity) noexcept {
    return SetListener(0, p, d, up, velocity);
}
bool AudioEngine::SetListener(std::uint32_t listenerIndex, const std::array<float, 3>& p,
    const std::array<float, 3>& d, const std::array<float, 3>& up,
    const std::array<float, 3>& velocity) noexcept {
    if (!m_state || !IsFiniteVector(p) || !IsFiniteVector(d) || !IsFiniteVector(up) ||
        !IsFiniteVector(velocity)) return false;
    const float directionLength = d[0]*d[0] + d[1]*d[1] + d[2]*d[2];
    const float upLength = up[0]*up[0] + up[1]*up[1] + up[2]*up[2];
    const std::array<float, 3> cross{
        d[1]*up[2] - d[2]*up[1], d[2]*up[0] - d[0]*up[2], d[0]*up[1] - d[1]*up[0]};
    const float crossLength = cross[0]*cross[0] + cross[1]*cross[1] + cross[2]*cross[2];
    if (directionLength <= 1.0e-12f || upLength <= 1.0e-12f || crossLength <= 1.0e-12f) return false;
    const float directionInverse = 1.0f / std::sqrt(directionLength);
    const float upInverse = 1.0f / std::sqrt(upLength);
    const std::array<float, 3> normalizedDirection{d[0]*directionInverse, d[1]*directionInverse, d[2]*directionInverse};
    const std::array<float, 3> normalizedUp{up[0]*upInverse, up[1]*upInverse, up[2]*upInverse};
    std::scoped_lock lock(m_state->mutex);
    if (!m_state->initialized || listenerIndex >= m_state->listenerCount) return false;
    auto& listener = m_state->listeners[listenerIndex];
    listener.position = p; listener.direction = normalizedDirection;
    listener.worldUp = normalizedUp; listener.velocity = velocity; ++listener.revision;
    if (listenerIndex == 0) {
    m_state->listenerPosition = p;
    m_state->listenerDirection = normalizedDirection;
    m_state->listenerWorldUp = normalizedUp;
    m_state->listenerVelocity = velocity;
    ++m_state->listenerSpatialRevision;
    }
    ma_engine_listener_set_position(&m_state->engine, listenerIndex, p[0], p[1], p[2]);
    ma_engine_listener_set_direction(&m_state->engine, listenerIndex, normalizedDirection[0], normalizedDirection[1], normalizedDirection[2]);
    ma_engine_listener_set_world_up(&m_state->engine, listenerIndex, normalizedUp[0], normalizedUp[1], normalizedUp[2]);
    ma_engine_listener_set_velocity(&m_state->engine, listenerIndex, velocity[0], velocity[1], velocity[2]);
    return true;
}
std::uint32_t AudioEngine::GetListenerCount() const noexcept {
    if (!m_state) return 0;
    std::scoped_lock lock(m_state->mutex);
    return m_state->initialized ? m_state->listenerCount : 0;
}

std::string AudioEngine::GetLastError() const {
    if (!m_state) return "Audio engine state is unavailable.";
    std::scoped_lock lock(m_state->mutex); return m_state->lastError;
}
AudioPlaybackError AudioEngine::GetLastErrorInfo() const {
    if (!m_state) return {AudioPlaybackErrorCode::EngineUnavailable, 0, "Audio engine state is unavailable.", {}};
    std::scoped_lock lock(m_state->mutex);
    return m_state->lastErrorInfo;
}
AudioVoiceLifecycleStats AudioEngine::GetVoiceLifecycleStats() const noexcept {
    if (!m_state) return {};
    std::scoped_lock lock(m_state->mutex);
    auto stats = m_state->voiceLifecycleStats;
    stats.readyVoices = stats.scheduledVoices = stats.playingVoices = stats.pausedVoices = 0;
    stats.virtualizedVoices = stats.stoppedVoices = stats.finishedVoices = stats.failedVoices = 0;
    for (const auto& weak : m_state->voices) {
        const auto voice = weak.lock();
        if (!voice || !voice->lifecycleRegistered ||
            !voice->initialized.load(std::memory_order_acquire)) continue;
        switch (voice->playbackState) {
        case AudioPlaybackState::Ready: ++stats.readyVoices; break;
        case AudioPlaybackState::Scheduled: ++stats.scheduledVoices; break;
        case AudioPlaybackState::Playing: ++stats.playingVoices; break;
        case AudioPlaybackState::Paused: ++stats.pausedVoices; break;
        case AudioPlaybackState::Virtualized: ++stats.virtualizedVoices; break;
        case AudioPlaybackState::Stopped: ++stats.stoppedVoices; break;
        case AudioPlaybackState::Finished: ++stats.finishedVoices; break;
        case AudioPlaybackState::Failed: ++stats.failedVoices; break;
        case AudioPlaybackState::Invalidated: break;
        }
    }
    return stats;
}
AudioVoiceStateMachineStats AudioEngine::GetVoiceStateMachineStats() const noexcept {
    if (!m_state) return {};
    std::scoped_lock lock(m_state->mutex);
    return m_state->voiceStateMachineStats;
}
AudioVoiceAllocationStats AudioEngine::GetVoiceAllocationStats() const noexcept {
    if (!m_state) return {};
    std::scoped_lock lock(m_state->mutex);
    auto stats = m_state->voiceAllocationStats;
    stats.maxVoiceSlots = m_state->maxVoices;
    stats.activeVoiceSlots = 0;
    for (const auto& weak : m_state->voices) {
        const auto voice = weak.lock();
        if (!voice || !voice->initialized.load(std::memory_order_acquire)) continue;
        if (voice->playbackState != AudioPlaybackState::Virtualized &&
            voice->playbackState != AudioPlaybackState::Finished &&
            voice->playbackState != AudioPlaybackState::Stopped &&
            voice->playbackState != AudioPlaybackState::Failed &&
            voice->playbackState != AudioPlaybackState::Invalidated)
            ++stats.activeVoiceSlots;
    }
    stats.availableVoiceSlots = stats.activeVoiceSlots >= stats.maxVoiceSlots
        ? 0 : stats.maxVoiceSlots - stats.activeVoiceSlots;
    const auto& budget = m_state->memoryBudgetStats;
    stats.availableMemoryBytes = budget.committedBytes >= budget.budgetBytes
        ? 0 : budget.budgetBytes - budget.committedBytes;
    return stats;
}
AudioVoicePoolStats AudioEngine::GetVoicePoolStats() const noexcept {
    if (!m_state) return {};
    std::scoped_lock lock(m_state->mutex);
    auto stats = m_state->voicePoolStats;
    stats.pooledSlots = m_state->voicePool.size();
    stats.availableSlots = 0;
    for (const auto& slot : m_state->voicePool)
        if (slot.use_count() == 1 && !slot->initialized.load(std::memory_order_acquire) &&
            !slot->lifecycleRegistered) ++stats.availableSlots;
    return stats;
}
AudioResourceOwnershipStats AudioEngine::GetResourceOwnershipStats() const noexcept {
    if (!m_state) return {};
    std::scoped_lock lock(m_state->mutex);
    return m_state->resourceOwnershipStats;
}
AudioMemoryBudgetStats AudioEngine::GetMemoryBudgetStats() const noexcept {
    if (!m_state) return {};
    std::scoped_lock lock(m_state->mutex);
    return m_state->memoryBudgetStats;
}
AudioPlaybackPerformanceProfile AudioEngine::GetPlaybackPerformanceProfile() const noexcept {
    AudioPlaybackPerformanceProfile profile{};
    if (!m_state) return profile;

    const AudioDspRuntimeStats dsp = GetBusDspRuntimeStats("Master");
    const AudioMemoryBudgetStats memory = GetMemoryBudgetStats();
    const AudioResourceOwnershipStats resources = GetResourceOwnershipStats();
    profile.estimatedAudioCpuLoad = dsp.estimatedCpuLoad;
    profile.estimatedDspCpuLoad = dsp.estimatedDspCpuLoad;
    profile.callbackCount = dsp.callbackCount;
    profile.averageCallbackNanoseconds = static_cast<std::uint64_t>(dsp.averageCallbackNanoseconds);
    profile.maxCallbackNanoseconds = dsp.maxCallbackNanoseconds;
    profile.engineManagedMemoryBytes = memory.engineOwnedBytes;
    profile.reservedVoiceMemoryBytes = memory.reservedVoiceBytes;
    profile.memoryBudgetBytes = memory.budgetBytes;
    profile.nativeSoundResources = resources.activeNativeSounds;

    std::scoped_lock lock(m_state->mutex);
    profile.initialized = m_state->initialized;
    if (!m_state->initialized) return profile;
    for (const auto& weakVoice : m_state->voices) {
        const auto voice = weakVoice.lock();
        if (!voice || !voice->initialized.load(std::memory_order_acquire)) continue;
        switch (voice->playbackState) {
        case AudioPlaybackState::Playing:
            ++profile.activeVoices;
            ++profile.playingVoices;
            break;
        case AudioPlaybackState::Paused:
            ++profile.activeVoices;
            ++profile.pausedVoices;
            break;
        case AudioPlaybackState::Scheduled:
            ++profile.activeVoices;
            ++profile.scheduledVoices;
            break;
        case AudioPlaybackState::Virtualized:
            ++profile.activeVoices;
            ++profile.virtualizedVoices;
            break;
        case AudioPlaybackState::Failed:
            ++profile.failedVoices;
            break;
        default:
            break;
        }
    }
    return profile;
}
std::vector<AudioPlaybackEvent> AudioEngine::DrainPlaybackEvents(std::size_t maxEvents) {
    std::vector<AudioPlaybackEvent> drained;
    if (!m_state || maxEvents == 0) return drained;
    std::scoped_lock lock(m_state->mutex);
    const std::size_t count = (std::min)(maxEvents, m_state->playbackEvents.size());
    drained.reserve(count);
    drained.insert(drained.end(),
        std::make_move_iterator(m_state->playbackEvents.begin()),
        std::make_move_iterator(m_state->playbackEvents.begin() + count));
    m_state->playbackEvents.erase(m_state->playbackEvents.begin(),
        m_state->playbackEvents.begin() + count);
    m_state->playbackEventStats.drained += count;
    m_state->playbackEventStats.queued = m_state->playbackEvents.size();
    return drained;
}
AudioPlaybackEventStats AudioEngine::GetPlaybackEventStats() const noexcept {
    if (!m_state) return {};
    std::scoped_lock lock(m_state->mutex);
    return m_state->playbackEventStats;
}
AudioPlaybackCallbackHandle AudioEngine::RegisterPlaybackCallback(AudioPlaybackCallback callback) {
    if (!m_state || !callback) return 0;
    std::scoped_lock lock(m_state->callbackMutex);
    AudioPlaybackCallbackHandle handle = m_state->nextPlaybackCallbackHandle++;
    if (handle == 0) handle = m_state->nextPlaybackCallbackHandle++;
    if (handle == 0) return 0;
    m_state->playbackCallbacks.emplace(handle, std::move(callback));
    ++m_state->voiceCallbackStats.registrations;
    m_state->voiceCallbackStats.activeCallbacks = m_state->playbackCallbacks.size();
    return handle;
}
bool AudioEngine::UnregisterPlaybackCallback(AudioPlaybackCallbackHandle handle) noexcept {
    if (!m_state || handle == 0) return false;
    std::scoped_lock lock(m_state->callbackMutex);
    const auto erased = m_state->playbackCallbacks.erase(handle);
    if (erased == 0) return false;
    ++m_state->voiceCallbackStats.unregistrations;
    m_state->voiceCallbackStats.activeCallbacks = m_state->playbackCallbacks.size();
    return true;
}
std::size_t AudioEngine::DispatchPlaybackCallbacks(std::size_t maxEvents) {
    const auto state = m_state;
    if (!state || maxEvents == 0) return 0;
    auto events = DrainPlaybackEvents(maxEvents);
    if (events.empty()) return 0;
    std::vector<AudioPlaybackCallback> callbacks;
    {
        std::scoped_lock lock(state->callbackMutex);
        ++state->voiceCallbackStats.dispatchPasses;
        callbacks.reserve(state->playbackCallbacks.size());
        for (const auto& entry : state->playbackCallbacks) callbacks.push_back(entry.second);
    }
    std::uint64_t invocations = 0, failures = 0;
    for (const auto& event : events) {
        for (const auto& callback : callbacks) {
            try {
                callback(event);
                ++invocations;
            } catch (...) {
                ++failures;
            }
        }
    }
    {
        std::scoped_lock lock(state->callbackMutex);
        state->voiceCallbackStats.eventsDispatched += events.size();
        state->voiceCallbackStats.callbackInvocations += invocations;
        state->voiceCallbackStats.callbackFailures += failures;
    }
    return events.size();
}
AudioVoiceCallbackStats AudioEngine::GetVoiceCallbackStats() const noexcept {
    if (!m_state) return {};
    std::scoped_lock lock(m_state->callbackMutex);
    auto stats = m_state->voiceCallbackStats;
    stats.activeCallbacks = m_state->playbackCallbacks.size();
    return stats;
}

bool AudioEngine::RecordPlaybackHistory(const AudioVoice& voice) {
    if (!m_state || !voice.m_state) return false;
    std::scoped_lock lock(m_state->mutex);
    auto& ownership = m_state->ownershipStats;
    ++ownership.ownershipChecks;
    if (voice.m_state->owner.lock() != m_state ||
        voice.m_state->ownerEngineIdentity != m_state->identity || !voice.m_state->lifecycleRegistered) {
        ++ownership.rejectedForeignOwnership;
        m_state->lastError = "Playback history rejected a voice owned by another engine or an invalidated handle.";
        return false;
    }
    ++ownership.acceptedOwnershipChecks;
    if (!m_state->initialized || !voice.m_state->initialized.load(std::memory_order_acquire)) return false;
    auto& state = *voice.m_state;
    ma_uint64 cursor = 0, length = 0;
    if (state.playbackState == AudioPlaybackState::Paused) cursor = state.pausedFrame;
    else if (ma_sound_get_cursor_in_pcm_frames(&state.sound, &cursor) != MA_SUCCESS) return false;
    if (ma_sound_get_length_in_pcm_frames(&state.sound, &length) != MA_SUCCESS) length = 0;
    const auto rate = ma_engine_get_sample_rate(&m_state->engine);
    auto it = std::find_if(m_state->playbackHistory.begin(), m_state->playbackHistory.end(),
        [&](const AudioPlaybackHistoryEntry& item) { return item.sourcePath == state.sourcePath; });
    if (it == m_state->playbackHistory.end()) {
        AudioPlaybackHistoryEntry entry{};
        entry.sourcePath = state.sourcePath;
        entry.metadata = state.metadata;
        entry.positionFrames = cursor;
        entry.durationFrames = length;
        entry.sampleRate = rate;
        entry.playCount = 1;
        entry.completed = state.playbackState == AudioPlaybackState::Finished;
        m_state->playbackHistory.push_back(std::move(entry));
    } else {
        it->metadata = state.metadata;
        it->positionFrames = cursor;
        it->durationFrames = length;
        it->sampleRate = rate;
        it->completed = state.playbackState == AudioPlaybackState::Finished;
    }
    return true;
}
std::vector<AudioPlaybackHistoryEntry> AudioEngine::GetPlaybackHistory() const {
    if (!m_state) return {};
    std::scoped_lock lock(m_state->mutex);
    return m_state->playbackHistory;
}
bool AudioEngine::SavePlaybackHistory(const std::filesystem::path& file) const {
    if (!m_state || file.empty()) return false;
    std::vector<AudioPlaybackHistoryEntry> snapshot;
    { std::scoped_lock lock(m_state->mutex); snapshot = m_state->playbackHistory; }
    try {
        const auto temporary = std::filesystem::path(file.string() + ".tmp");
        std::ofstream out(temporary, std::ios::binary | std::ios::trunc);
        if (!out) return false;
        out << "GPLATFORM_PLAYBACK_HISTORY 1 " << snapshot.size() << '\n';
        for (const auto& e : snapshot) {
            out << std::quoted(e.sourcePath) << ' ' << e.positionFrames << ' ' << e.durationFrames
                << ' ' << e.sampleRate << ' ' << e.playCount << ' ' << e.completed << '\n'
                << std::quoted(e.metadata.title) << ' ' << std::quoted(e.metadata.artist) << ' '
                << std::quoted(e.metadata.album) << ' ' << std::quoted(e.metadata.albumArtist) << ' '
                << std::quoted(e.metadata.genre) << ' ' << std::quoted(e.metadata.comment) << ' '
                << std::quoted(e.metadata.artworkUri) << ' ' << e.metadata.year << ' '
                << e.metadata.trackNumber << ' ' << e.metadata.trackCount << ' '
                << e.metadata.discNumber << ' ' << e.metadata.discCount << ' '
                << e.metadata.durationMilliseconds << '\n';
        }
        out.flush();
        if (!out.good()) { out.close(); std::error_code ec; std::filesystem::remove(temporary, ec); return false; }
        out.close();
        std::error_code ec;
        std::filesystem::rename(temporary, file, ec);
        if (ec) {
            std::filesystem::remove(file, ec);
            ec.clear();
            std::filesystem::rename(temporary, file, ec);
        }
        if (ec) { std::filesystem::remove(temporary, ec); return false; }
        return true;
    } catch (...) { return false; }
}
bool AudioEngine::LoadPlaybackHistory(const std::filesystem::path& file) {
    if (!m_state || file.empty()) return false;
    try {
        std::ifstream in(file, std::ios::binary);
        if (!in) return false;
        std::string magic;
        unsigned version = 0;
        std::size_t count = 0;
        if (!(in >> magic >> version >> count) || magic != "GPLATFORM_PLAYBACK_HISTORY" ||
            version != 1 || count > 100000) return false;
        std::vector<AudioPlaybackHistoryEntry> loaded;
        loaded.reserve(count);
        for (std::size_t i = 0; i < count; ++i) {
            AudioPlaybackHistoryEntry e{};
            if (!(in >> std::quoted(e.sourcePath) >> e.positionFrames >> e.durationFrames >>
                e.sampleRate >> e.playCount >> e.completed)) return false;
            if (!(in >> std::quoted(e.metadata.title) >> std::quoted(e.metadata.artist) >>
                std::quoted(e.metadata.album) >> std::quoted(e.metadata.albumArtist) >>
                std::quoted(e.metadata.genre) >> std::quoted(e.metadata.comment) >>
                std::quoted(e.metadata.artworkUri) >> e.metadata.year >>
                e.metadata.trackNumber >> e.metadata.trackCount >> e.metadata.discNumber >>
                e.metadata.discCount >> e.metadata.durationMilliseconds)) return false;
            if (e.sourcePath.empty() || e.sampleRate == 0 ||
                (e.durationFrames != 0 && e.positionFrames > e.durationFrames) ||
                e.metadata.title.size() > 16384 || e.metadata.artist.size() > 16384 ||
                e.metadata.album.size() > 16384 || e.metadata.albumArtist.size() > 16384 ||
                e.metadata.genre.size() > 16384 || e.metadata.comment.size() > 16384 ||
                e.metadata.artworkUri.size() > 16384 || e.metadata.year > 9999 ||
                (e.metadata.trackCount && e.metadata.trackNumber > e.metadata.trackCount) ||
                (e.metadata.discCount && e.metadata.discNumber > e.metadata.discCount)) return false;
            loaded.push_back(std::move(e));
        }
        std::scoped_lock lock(m_state->mutex);
        if (!m_state->initialized) return false;
        m_state->playbackHistory = std::move(loaded);
        return true;
    } catch (...) { return false; }
}
AudioVoice AudioEngine::ResumeFromHistory(const std::filesystem::path& path,
    const AudioPlaybackOptions& options) {
    if (!m_state || path.empty()) return {};
    const auto encoded = path.u8string();
    const std::string utf8(reinterpret_cast<const char*>(encoded.data()), encoded.size());
    AudioPlaybackHistoryEntry entry{};
    bool found = false;
    {
        std::scoped_lock lock(m_state->mutex);
        const auto it = std::find_if(m_state->playbackHistory.begin(), m_state->playbackHistory.end(),
            [&](const AudioPlaybackHistoryEntry& item) { return item.sourcePath == utf8; });
        if (it != m_state->playbackHistory.end()) { entry = *it; found = true; }
    }
    AudioPlaybackOptions resumed = options;
    if (found && (resumed.metadata.title.empty() && resumed.metadata.artist.empty() &&
        resumed.metadata.album.empty())) resumed.metadata = entry.metadata;
    AudioVoice voice = PlayFile(path, resumed);
    if (!voice) return {};
    if (found && !entry.completed && entry.positionFrames != 0 &&
        !voice.SeekToPcmFrame(entry.positionFrames)) {
        (void)voice.Stop();
        return {};
    }
    return voice;
}

bool AudioEngine::SavePlaybackState(const std::filesystem::path& file) const {
    if (!m_state || file.empty()) return false;
    std::vector<AudioPlaybackStateSnapshot> snapshots;
    {
        std::scoped_lock lock(m_state->mutex);
        if (!m_state->initialized) return false;
        try {
            for (const auto& weak : m_state->voices) {
                auto voice = weak.lock();
                if (!voice || !voice->initialized.load(std::memory_order_acquire)) continue;
                AudioPlaybackStateSnapshot item{};
                item.sourcePath = voice->sourcePath;
                item.metadata = voice->metadata;
                item.state = voice->playbackState;
                item.options.stream = voice->streamSource;
                item.options.looping = voice->looping;
                item.options.spatialized = voice->spatialBlend > 0.0f;
                item.options.bus = voice->requestedBusName.empty() ? voice->baseBusName : voice->requestedBusName;
                item.options.volume = voice->volume;
                item.options.pitch = voice->pitch;
                item.options.position = voice->position;
                item.options.direction = voice->direction;
                item.options.velocity = voice->velocity;
                item.options.minDistance = voice->minDistance;
                item.options.maxDistance = voice->maxDistance;
                item.options.dopplerFactor = voice->dopplerFactor;
                item.options.priority = voice->priority;
                item.options.spatialBlend = voice->spatialBlend;
                item.options.stealable = voice->stealable;
                item.options.virtualizable = voice->virtualizable;
                item.options.concurrencySource = voice->concurrencySource;
                item.options.concurrencyCategory = voice->concurrencyCategory;
                item.options.concurrencyGroup = voice->concurrencyGroup;
                item.options.metadata = voice->metadata;
                item.listenerIndex = voice->pinnedListenerIndex;
                item.envelopeConfig = voice->envelopeConfig;
                item.envelopeState = voice->envelopeState;
                item.envelopeReleaseStartGain = voice->envelopeReleaseStartGain;
                if (item.state == AudioPlaybackState::Paused || item.state == AudioPlaybackState::Virtualized)
                    item.positionFrames = voice->pausedFrame;
                else if (ma_sound_get_cursor_in_pcm_frames(&voice->sound, &item.positionFrames) != MA_SUCCESS) continue;
                if (item.state == AudioPlaybackState::Finished || item.state == AudioPlaybackState::Stopped ||
                    item.state == AudioPlaybackState::Failed || item.state == AudioPlaybackState::Invalidated) continue;
                if (version == 2) {
                auto& o = item.options;
                auto& e = item.envelopeConfig;
                auto& es = item.envelopeState;
                unsigned envelopeStage = 0;
                if (!(in >> o.stream >> o.looping >> o.spatialized >> std::quoted(o.bus) >>
                    o.volume >> o.pitch >>
                    o.position[0] >> o.position[1] >> o.position[2] >>
                    o.direction[0] >> o.direction[1] >> o.direction[2] >>
                    o.velocity[0] >> o.velocity[1] >> o.velocity[2] >>
                    o.minDistance >> o.maxDistance >> o.dopplerFactor >> o.priority >>
                    o.spatialBlend >> o.stealable >> o.virtualizable >>
                    std::quoted(o.concurrencySource) >> std::quoted(o.concurrencyCategory) >>
                    std::quoted(o.concurrencyGroup) >> item.listenerIndex >>
                    e.attackSeconds >> e.decaySeconds >> e.sustainLevel >> e.releaseSeconds >>
                    e.stopOnReleaseComplete >> envelopeStage >> es.gain >> es.elapsedSeconds >>
                    es.active >> es.revision >> item.envelopeReleaseStartGain)) return {};
                if (o.bus.empty() || !std::isfinite(o.volume) || o.volume < 0.0f ||
                    !std::isfinite(o.pitch) || o.pitch <= 0.0f ||
                    !std::isfinite(o.minDistance) || !std::isfinite(o.maxDistance) ||
                    o.minDistance < 0.0f || o.maxDistance <= o.minDistance ||
                    !std::isfinite(o.dopplerFactor) || o.dopplerFactor < 0.0f || o.dopplerFactor > 10.0f ||
                    !std::isfinite(o.priority) || o.priority < 0.0f || o.priority > 1.0f ||
                    !std::isfinite(o.spatialBlend) || o.spatialBlend < 0.0f || o.spatialBlend > 1.0f ||
                    !IsFiniteVector(o.position) || !IsFiniteVector(o.direction) || !IsFiniteVector(o.velocity) ||
                    (o.direction[0]*o.direction[0] + o.direction[1]*o.direction[1] + o.direction[2]*o.direction[2]) <= 1.0e-12f ||
                    !std::isfinite(e.attackSeconds) || !std::isfinite(e.decaySeconds) ||
                    !std::isfinite(e.sustainLevel) || !std::isfinite(e.releaseSeconds) ||
                    e.attackSeconds < 0.0f || e.decaySeconds < 0.0f || e.releaseSeconds < 0.0f ||
                    e.sustainLevel < 0.0f || e.sustainLevel > 1.0f ||
                    envelopeStage > static_cast<unsigned>(AudioVoiceEnvelopeStage::Finished) ||
                    !std::isfinite(es.gain) || es.gain < 0.0f || es.gain > 1.0f ||
                    !std::isfinite(es.elapsedSeconds) || es.elapsedSeconds < 0.0f ||
                    !std::isfinite(item.envelopeReleaseStartGain) ||
                    item.envelopeReleaseStartGain < 0.0f || item.envelopeReleaseStartGain > 1.0f ||
                    o.concurrencySource.size() > 4096 || o.concurrencyCategory.size() > 4096 ||
                    o.concurrencyGroup.size() > 4096) return {};
                es.stage = static_cast<AudioVoiceEnvelopeStage>(envelopeStage);
                o.metadata = item.metadata;
            } else {
                item.options.metadata = item.metadata;
            }
            snapshots.push_back(std::move(item));
            }
        } catch (...) { return false; }
    }
    try {
        const auto temporary = std::filesystem::path(file.string() + ".tmp");
        std::ofstream out(temporary, std::ios::binary | std::ios::trunc);
        if (!out) return false;
        out << std::setprecision(std::numeric_limits<float>::max_digits10);
        out << "GPLATFORM_PLAYBACK_STATE 2 " << snapshots.size() << '\n';
        for (const auto& item : snapshots) {
            const auto& o = item.options;
            const auto& e = item.envelopeConfig;
            const auto& es = item.envelopeState;
            out << std::quoted(item.sourcePath) << ' ' << static_cast<unsigned>(item.state)
                << ' ' << item.positionFrames << '\n'
                << std::quoted(item.metadata.title) << ' ' << std::quoted(item.metadata.artist) << ' '
                << std::quoted(item.metadata.album) << ' ' << std::quoted(item.metadata.albumArtist) << ' '
                << std::quoted(item.metadata.genre) << ' ' << std::quoted(item.metadata.comment) << ' '
                << std::quoted(item.metadata.artworkUri) << ' ' << item.metadata.year << ' '
                << item.metadata.trackNumber << ' ' << item.metadata.trackCount << ' '
                << item.metadata.discNumber << ' ' << item.metadata.discCount << ' '
                << item.metadata.durationMilliseconds << '\n'
                << o.stream << ' ' << o.looping << ' ' << o.spatialized << ' ' << std::quoted(o.bus) << ' '
                << o.volume << ' ' << o.pitch << ' '
                << o.position[0] << ' ' << o.position[1] << ' ' << o.position[2] << ' '
                << o.direction[0] << ' ' << o.direction[1] << ' ' << o.direction[2] << ' '
                << o.velocity[0] << ' ' << o.velocity[1] << ' ' << o.velocity[2] << ' '
                << o.minDistance << ' ' << o.maxDistance << ' ' << o.dopplerFactor << ' '
                << o.priority << ' ' << o.spatialBlend << ' ' << o.stealable << ' ' << o.virtualizable << ' '
                << std::quoted(o.concurrencySource) << ' ' << std::quoted(o.concurrencyCategory) << ' '
                << std::quoted(o.concurrencyGroup) << ' ' << item.listenerIndex << '\n'
                << e.attackSeconds << ' ' << e.decaySeconds << ' ' << e.sustainLevel << ' '
                << e.releaseSeconds << ' ' << e.stopOnReleaseComplete << ' '
                << static_cast<unsigned>(es.stage) << ' ' << es.gain << ' ' << es.elapsedSeconds << ' '
                << es.active << ' ' << es.revision << ' ' << item.envelopeReleaseStartGain << '\n';
        }
        out.flush();
        if (!out.good()) { out.close(); std::error_code ec; std::filesystem::remove(temporary, ec); return false; }
        out.close();
        std::error_code ec;
        std::filesystem::rename(temporary, file, ec);
        if (ec) { std::filesystem::remove(file, ec); ec.clear(); std::filesystem::rename(temporary, file, ec); }
        if (ec) { std::filesystem::remove(temporary, ec); return false; }
        return true;
    } catch (...) { return false; }
}
std::vector<AudioVoice> AudioEngine::RestorePlaybackState(const std::filesystem::path& file,
    AudioPlaybackRestorePolicy policy) {
    std::vector<AudioVoice> restored;
    if (!m_state || file.empty() ||
        (policy != AudioPlaybackRestorePolicy::ResumePreviouslyPlaying &&
         policy != AudioPlaybackRestorePolicy::RestoreAllPaused)) return restored;

    std::vector<AudioPlaybackStateSnapshot> snapshots;
    try {
        std::ifstream in(file, std::ios::binary);
        if (!in) return restored;
        std::string magic;
        unsigned version = 0;
        std::size_t count = 0;
        if (!(in >> magic >> version >> count) || magic != "GPLATFORM_PLAYBACK_STATE" ||
            (version != 1 && version != 2) || count > 4096) return restored;
        snapshots.reserve(count);
        for (std::size_t i = 0; i < count; ++i) {
            AudioPlaybackStateSnapshot item{};
            unsigned stateValue = 0;
            if (!(in >> std::quoted(item.sourcePath) >> stateValue >> item.positionFrames) ||
                item.sourcePath.empty() || item.sourcePath.size() > 32768 ||
                stateValue > static_cast<unsigned>(AudioPlaybackState::Invalidated) ||
                stateValue == static_cast<unsigned>(AudioPlaybackState::Finished) ||
                stateValue == static_cast<unsigned>(AudioPlaybackState::Stopped) ||
                stateValue == static_cast<unsigned>(AudioPlaybackState::Failed) ||
                stateValue == static_cast<unsigned>(AudioPlaybackState::Invalidated)) return {};
            item.state = static_cast<AudioPlaybackState>(stateValue);
            if (!(in >> std::quoted(item.metadata.title) >> std::quoted(item.metadata.artist) >>
                std::quoted(item.metadata.album) >> std::quoted(item.metadata.albumArtist) >>
                std::quoted(item.metadata.genre) >> std::quoted(item.metadata.comment) >>
                std::quoted(item.metadata.artworkUri) >> item.metadata.year >>
                item.metadata.trackNumber >> item.metadata.trackCount >> item.metadata.discNumber >>
                item.metadata.discCount >> item.metadata.durationMilliseconds)) return {};
            if (item.metadata.title.size() > 16384 || item.metadata.artist.size() > 16384 ||
                item.metadata.album.size() > 16384 || item.metadata.albumArtist.size() > 16384 ||
                item.metadata.genre.size() > 16384 || item.metadata.comment.size() > 16384 ||
                item.metadata.artworkUri.size() > 16384 || item.metadata.year > 9999 ||
                (item.metadata.trackCount && item.metadata.trackNumber > item.metadata.trackCount) ||
                (item.metadata.discCount && item.metadata.discNumber > item.metadata.discCount)) return {};

            if (version == 2) {
                auto& o = item.options;
                auto& e = item.envelopeConfig;
                auto& es = item.envelopeState;
                unsigned envelopeStage = 0;
                if (!(in >> o.stream >> o.looping >> o.spatialized >> std::quoted(o.bus) >>
                    o.volume >> o.pitch >>
                    o.position[0] >> o.position[1] >> o.position[2] >>
                    o.direction[0] >> o.direction[1] >> o.direction[2] >>
                    o.velocity[0] >> o.velocity[1] >> o.velocity[2] >>
                    o.minDistance >> o.maxDistance >> o.dopplerFactor >> o.priority >>
                    o.spatialBlend >> o.stealable >> o.virtualizable >>
                    std::quoted(o.concurrencySource) >> std::quoted(o.concurrencyCategory) >>
                    std::quoted(o.concurrencyGroup) >> item.listenerIndex >>
                    e.attackSeconds >> e.decaySeconds >> e.sustainLevel >> e.releaseSeconds >>
                    e.stopOnReleaseComplete >> envelopeStage >> es.gain >> es.elapsedSeconds >>
                    es.active >> es.revision >> item.envelopeReleaseStartGain)) return {};
                if (o.bus.empty() || o.bus.size() > 4096 ||
                    !std::isfinite(o.volume) || o.volume < 0.0f ||
                    !std::isfinite(o.pitch) || o.pitch <= 0.0f ||
                    !std::isfinite(o.minDistance) || !std::isfinite(o.maxDistance) ||
                    o.minDistance < 0.0f || o.maxDistance <= o.minDistance ||
                    !std::isfinite(o.dopplerFactor) || o.dopplerFactor < 0.0f || o.dopplerFactor > 10.0f ||
                    !std::isfinite(o.priority) || o.priority < 0.0f || o.priority > 1.0f ||
                    !std::isfinite(o.spatialBlend) || o.spatialBlend < 0.0f || o.spatialBlend > 1.0f ||
                    !IsFiniteVector(o.position) || !IsFiniteVector(o.direction) || !IsFiniteVector(o.velocity) ||
                    (o.direction[0]*o.direction[0] + o.direction[1]*o.direction[1] + o.direction[2]*o.direction[2]) <= 1.0e-12f ||
                    !std::isfinite(e.attackSeconds) || !std::isfinite(e.decaySeconds) ||
                    !std::isfinite(e.sustainLevel) || !std::isfinite(e.releaseSeconds) ||
                    e.attackSeconds < 0.0f || e.decaySeconds < 0.0f || e.releaseSeconds < 0.0f ||
                    e.sustainLevel < 0.0f || e.sustainLevel > 1.0f ||
                    envelopeStage > static_cast<unsigned>(AudioVoiceEnvelopeStage::Finished) ||
                    !std::isfinite(es.gain) || es.gain < 0.0f || es.gain > 1.0f ||
                    !std::isfinite(es.elapsedSeconds) || es.elapsedSeconds < 0.0f ||
                    !std::isfinite(item.envelopeReleaseStartGain) ||
                    item.envelopeReleaseStartGain < 0.0f || item.envelopeReleaseStartGain > 1.0f ||
                    o.concurrencySource.size() > 4096 || o.concurrencyCategory.size() > 4096 ||
                    o.concurrencyGroup.size() > 4096) return {};
                es.stage = static_cast<AudioVoiceEnvelopeStage>(envelopeStage);
            }
            item.options.metadata = item.metadata;
            snapshots.push_back(std::move(item));
        }
        std::string trailing;
        if (in >> trailing) return {};
    } catch (...) { return {}; }

    for (const auto& item : snapshots) {
        AudioPlaybackOptions options = item.options;
        options.metadata = item.metadata;
        AudioVoice voice = PlayFile(std::filesystem::u8path(item.sourcePath), options);
        if (!voice) continue;
        if (item.positionFrames && !voice.SeekToPcmFrame(item.positionFrames)) {
            (void)voice.Stop();
            continue;
        }
        if (item.listenerIndex != AudioClosestListenerIndex &&
            !voice.SetListenerIndex(item.listenerIndex)) {
            (void)voice.Stop();
            continue;
        }
        if (item.envelopeState.active || item.envelopeState.stage == AudioVoiceEnvelopeStage::Finished) {
            bool envelopeRestored = false;
            {
                std::scoped_lock lock(m_state->mutex);
                if (voice.m_state && voice.m_state->initialized.load(std::memory_order_acquire)) {
                    voice.m_state->envelopeConfig = item.envelopeConfig;
                    voice.m_state->envelopeState = item.envelopeState;
                    voice.m_state->envelopeReleaseStartGain = item.envelopeReleaseStartGain;
                    ApplySpatialBlendGains(*voice.m_state);
                    envelopeRestored = true;
                }
            }
            if (!envelopeRestored) {
                (void)voice.Stop();
                continue;
            }
        }
        const bool shouldPause = policy == AudioPlaybackRestorePolicy::RestoreAllPaused ||
            item.state != AudioPlaybackState::Playing;
        if (shouldPause && !voice.Pause()) {
            (void)voice.Stop();
            continue;
        }
        restored.push_back(std::move(voice));
    }
    return restored;
}
AudioPlaybackError AudioVoice::GetLastErrorInfo() const {
    if (!m_state) return {AudioPlaybackErrorCode::InvalidRequest, 0, "Audio voice handle is invalid.", {}};
    const auto owner = m_state->owner.lock();
    if (!owner) return {AudioPlaybackErrorCode::EngineUnavailable, 0, "Audio engine no longer exists.", m_state->sourcePath};
    std::scoped_lock lock(owner->mutex);
    return m_state->lastError;
}
std::uint64_t AudioVoice::GetId() const noexcept {
    if (!m_state) return 0;
    const auto owner = m_state->owner.lock();
    if (!owner) return 0;
    std::scoped_lock lock(owner->mutex);
    return m_state->lifecycleRegistered && m_state->playbackState != AudioPlaybackState::Invalidated
        ? m_state->identity : 0;
}
AudioVoice::operator bool() const noexcept {
    if (!m_state) return false; const auto owner = m_state->owner.lock(); if (!owner) return false;
    std::scoped_lock lock(owner->mutex); return owner->initialized && m_state->initialized.load(std::memory_order_acquire);
}
bool AudioVoice::Release() noexcept {
    if (!m_state) return false;
    const auto state = m_state;
    const auto owner = state->owner.lock();
    if (!owner) return false;
    std::scoped_lock lock(owner->mutex);
    if (!state->lifecycleRegistered || !owner->initialized ||
        !state->initialized.load(std::memory_order_acquire)) return false;
    RecordPlaybackHistoryLocked(*owner, *state);
    PublishPlaybackEventLocked(*owner, *state, AudioPlaybackEventType::Released);
    state->DestroyLocked();
    return true;
}
bool AudioVoice::IsPlaying() const noexcept {
    return GetPlaybackState() == AudioPlaybackState::Playing;
}
bool AudioVoice::IsPaused() const noexcept {
    return GetPlaybackState() == AudioPlaybackState::Paused;
}
bool AudioVoice::RecoverDecoder() noexcept {
    if (!m_state) return false;
    const auto owner = m_state->owner.lock();
    if (!owner) return false;
    std::scoped_lock lock(owner->mutex);
    const AudioPlaybackState previousState = m_state->playbackState;
    // Released and completed handles are terminal. In particular, do not let a
    // stale AudioVoice copy recreate native decoder resources after Release().
    // Failed-but-registered voices remain eligible for explicit decoder recovery.
    if (!owner->initialized || !m_state->lifecycleRegistered ||
        m_state->sourcePath.empty() ||
        previousState == AudioPlaybackState::Finished ||
        previousState == AudioPlaybackState::Invalidated) return false;

    ma_uint64 resumeFrame = 0;
    if (previousState == AudioPlaybackState::Paused) {
        resumeFrame = m_state->pausedFrame;
    } else if (m_state->initialized.load(std::memory_order_acquire) &&
        ma_sound_get_cursor_in_pcm_frames(&m_state->sound, &resumeFrame) != MA_SUCCESS) {
        owner->lastError = "Decoder recovery could not read the current PCM cursor.";
        m_state->lastError = {AudioPlaybackErrorCode::RecoveryFailed, 0, owner->lastError, m_state->sourcePath};
        return false;
    }
    const auto busIt = owner->buses.find(m_state->busName);
    if (busIt == owner->buses.end() || !busIt->second || !busIt->second->initialized) {
        owner->lastError = "Decoder recovery failed: the original audio bus is no longer available.";
        m_state->lastError = {AudioPlaybackErrorCode::RecoveryFailed, 0, owner->lastError, m_state->sourcePath};
        return false;
    }

    if (m_state->initialized.exchange(false, std::memory_order_acq_rel))
        ma_sound_uninit(&m_state->sound);
    if (m_state->nonSpatialInitialized) {
        ma_sound_uninit(&m_state->nonSpatialSound);
        m_state->nonSpatialInitialized = false;
    }

    const ma_uint32 flags = m_state->streamSource ? MA_SOUND_FLAG_STREAM : 0;
    ma_result result = ma_sound_init_from_file(&owner->engine, m_state->sourcePath.c_str(), flags,
        &busIt->second->group, nullptr, &m_state->sound);
    if (result != MA_SUCCESS) {
        (void)TransitionVoiceStateLocked(*owner, *m_state, AudioPlaybackState::Failed);
        owner->lastError = std::string("Decoder recovery failed while reopening the spatial source: ") +
            ma_result_description(result);
        m_state->lastError = {AudioPlaybackErrorCode::RecoveryFailed, static_cast<std::int32_t>(result), owner->lastError, m_state->sourcePath};
        PublishPlaybackEventLocked(*owner, *m_state, AudioPlaybackEventType::Failed);
        return false;
    }
    m_state->initialized.store(true, std::memory_order_release);
    if (m_state->pinnedListenerIndex < owner->listenerCount)
        ma_sound_set_pinned_listener_index(&m_state->sound, m_state->pinnedListenerIndex);
    result = ma_sound_init_from_file(&owner->engine, m_state->sourcePath.c_str(),
        flags | MA_SOUND_FLAG_NO_SPATIALIZATION, &busIt->second->group, nullptr, &m_state->nonSpatialSound);
    if (result != MA_SUCCESS) {
        ma_sound_uninit(&m_state->sound);
        m_state->initialized.store(false, std::memory_order_release);
        (void)TransitionVoiceStateLocked(*owner, *m_state, AudioPlaybackState::Failed);
        owner->lastError = std::string("Decoder recovery failed while reopening the non-spatial source: ") +
            ma_result_description(result);
        m_state->lastError = {AudioPlaybackErrorCode::RecoveryFailed, static_cast<std::int32_t>(result), owner->lastError, m_state->sourcePath};
        PublishPlaybackEventLocked(*owner, *m_state, AudioPlaybackEventType::Failed);
        return false;
    }
    m_state->nonSpatialInitialized = true;

    ma_sound_set_pitch(&m_state->sound, m_state->pitch);
    ma_sound_set_pitch(&m_state->nonSpatialSound, m_state->pitch);
    ma_sound_set_looping(&m_state->sound, m_state->looping ? MA_TRUE : MA_FALSE);
    ma_sound_set_looping(&m_state->nonSpatialSound, m_state->looping ? MA_TRUE : MA_FALSE);
    ma_sound_set_position(&m_state->sound, m_state->position[0], m_state->position[1], m_state->position[2]);
    ma_sound_set_direction(&m_state->sound, m_state->direction[0], m_state->direction[1], m_state->direction[2]);
    ma_sound_set_velocity(&m_state->sound, m_state->velocity[0], m_state->velocity[1], m_state->velocity[2]);
    ma_sound_set_min_distance(&m_state->sound, m_state->minDistance);
    ma_sound_set_max_distance(&m_state->sound, m_state->maxDistance);
    ma_sound_set_doppler_factor(&m_state->sound, m_state->dopplerFactor);
    if (resumeFrame != 0) {
        result = ma_sound_seek_to_pcm_frame(&m_state->sound, resumeFrame);
        if (result == MA_SUCCESS)
            result = ma_sound_seek_to_pcm_frame(&m_state->nonSpatialSound, resumeFrame);
    }
    if (result == MA_SUCCESS && previousState == AudioPlaybackState::Playing) {
        result = ma_sound_start(&m_state->sound);
        if (result == MA_SUCCESS) result = ma_sound_start(&m_state->nonSpatialSound);
    }
    if (result != MA_SUCCESS) {
        (void)TransitionVoiceStateLocked(*owner, *m_state, AudioPlaybackState::Failed);
        owner->lastError = std::string("Decoder recovery failed while restoring PCM position or playback: ") +
            ma_result_description(result);
        m_state->lastError = {AudioPlaybackErrorCode::RecoveryFailed, static_cast<std::int32_t>(result), owner->lastError, m_state->sourcePath};
        PublishPlaybackEventLocked(*owner, *m_state, AudioPlaybackEventType::Failed);
        return false;
    }
    if (previousState == AudioPlaybackState::Paused) {
        m_state->pausedFrame = resumeFrame;
        (void)TransitionVoiceStateLocked(*owner, *m_state, AudioPlaybackState::Paused);
    } else {
        (void)TransitionVoiceStateLocked(*owner, *m_state,
            previousState == AudioPlaybackState::Playing
                ? AudioPlaybackState::Playing : AudioPlaybackState::Stopped);
    }
    ApplySpatialBlendGains(*m_state);
    owner->lastError.clear();
    return true;
}
bool AudioVoice::GetSourceFormat(AudioFormatInfo& format) const noexcept {
    format = {};
    if (!m_state) return false;
    const auto owner = m_state->owner.lock();
    if (!owner) return false;
    std::scoped_lock lock(owner->mutex);
    if (!m_state->sourceFormat.IsValid()) return false;
    format = m_state->sourceFormat;
    return true;
}
bool AudioVoice::GetFormatSnapshot(AudioVoiceFormatSnapshot& snapshot) const noexcept {
    snapshot = {};
    if (!m_state) return false;
    const auto owner = m_state->owner.lock();
    if (!owner) return false;
    std::scoped_lock lock(owner->mutex);
    if (!owner->initialized || !m_state->sourceFormat.IsValid()) return false;
    snapshot.sourceFormat = m_state->sourceFormat;
    snapshot.mixFormat = {
        AudioSampleFormat::Float32,
        ma_engine_get_sample_rate(&owner->engine),
        ma_engine_get_channels(&owner->engine)
    };
    return snapshot.IsValid();
}
AudioPlaybackMetadata AudioVoice::GetMetadata() const {
    if (!m_state) return {};
    const auto owner = m_state->owner.lock();
    if (!owner) return {};
    std::scoped_lock lock(owner->mutex);
    return m_state->metadata;
}
bool AudioVoice::SetMetadata(const AudioPlaybackMetadata& metadata) {
    constexpr std::size_t maxFieldBytes = 16384;
    if (metadata.title.size() > maxFieldBytes || metadata.artist.size() > maxFieldBytes ||
        metadata.album.size() > maxFieldBytes || metadata.albumArtist.size() > maxFieldBytes ||
        metadata.genre.size() > maxFieldBytes || metadata.comment.size() > maxFieldBytes ||
        metadata.artworkUri.size() > maxFieldBytes || metadata.year > 9999 ||
        (metadata.trackCount != 0 && metadata.trackNumber > metadata.trackCount) ||
        (metadata.discCount != 0 && metadata.discNumber > metadata.discCount))
        return false;
    if (!m_state) return false;
    const auto owner = m_state->owner.lock();
    if (!owner) return false;
    try {
        std::scoped_lock lock(owner->mutex);
        if (!owner->initialized || !m_state->initialized.load(std::memory_order_acquire)) return false;
        m_state->metadata = metadata;
        return true;
    } catch (...) {
        return false;
    }
}
AudioPlaybackState AudioVoice::GetPlaybackState() const noexcept {
    if (!m_state) return AudioPlaybackState::Invalidated;
    const auto owner = m_state->owner.lock();
    if (!owner) return AudioPlaybackState::Invalidated;
    std::scoped_lock lock(owner->mutex);
    if (!owner->initialized) return AudioPlaybackState::Invalidated;
    if (!m_state->initialized.load(std::memory_order_acquire)) {
        if (m_state->playbackState == AudioPlaybackState::Finished) return AudioPlaybackState::Finished;
        if (m_state->playbackState == AudioPlaybackState::Failed) return AudioPlaybackState::Failed;
        return AudioPlaybackState::Invalidated;
    }
    const ma_uint64 engineFrame = ma_engine_get_time_in_pcm_frames(&owner->engine);
    const bool primaryPlaying = ma_sound_is_playing(&m_state->sound) == MA_TRUE;
    const bool secondaryPlaying = ma_sound_is_playing(&m_state->nonSpatialSound) == MA_TRUE;
    if (m_state->playbackState == AudioPlaybackState::Scheduled) {
        if (primaryPlaying && secondaryPlaying) {
            (void)TransitionVoiceStateLocked(*owner, *m_state, AudioPlaybackState::Playing);
            m_state->scheduledStartFrame = 0;
            PublishPlaybackEventLocked(*owner, *m_state, AudioPlaybackEventType::Started);
        } else if (primaryPlaying != secondaryPlaying || engineFrame > m_state->scheduledStartFrame) {
            (void)TransitionVoiceStateLocked(*owner, *m_state, AudioPlaybackState::Failed);
            m_state->lastError = {AudioPlaybackErrorCode::RuntimePlaybackFailure, 0, "Scheduled playback paths did not enter playback together.", m_state->sourcePath};
            PublishPlaybackEventLocked(*owner, *m_state, AudioPlaybackEventType::Failed);
        }
    } else if (m_state->playbackState == AudioPlaybackState::Playing) {
        if (ma_sound_at_end(&m_state->sound)) {
            (void)TransitionVoiceStateLocked(*owner, *m_state, AudioPlaybackState::Finished);
            RecordPlaybackHistoryLocked(*owner, *m_state);
            PublishPlaybackEventLocked(*owner, *m_state, AudioPlaybackEventType::Finished);
        } else if (m_state->scheduledStopFrame != 0 && engineFrame >= m_state->scheduledStopFrame &&
            !primaryPlaying && !secondaryPlaying) {
            (void)TransitionVoiceStateLocked(*owner, *m_state, AudioPlaybackState::Stopped);
            PublishPlaybackEventLocked(*owner, *m_state, AudioPlaybackEventType::Stopped);
            m_state->scheduledStopFrame = 0;
            m_state->pausedFrame = 0;
        } else if (primaryPlaying != secondaryPlaying || (!primaryPlaying && !secondaryPlaying)) {
            // A native playback path stopped unexpectedly. Do not report the
            // logical voice as playing while its spatial pair is desynchronized.
            (void)TransitionVoiceStateLocked(*owner, *m_state, AudioPlaybackState::Failed);
            m_state->lastError = {AudioPlaybackErrorCode::RuntimePlaybackFailure, 0, "A playback path stopped unexpectedly or the spatial playback pair became desynchronized.", m_state->sourcePath};
            PublishPlaybackEventLocked(*owner, *m_state, AudioPlaybackEventType::Failed);
        }
    }
    return m_state->playbackState;
}
bool AudioVoice::Play() noexcept {
    if (!m_state) return false;
    const auto owner = m_state->owner.lock(); if (!owner) return false;
    std::scoped_lock lock(owner->mutex);
    if (!owner->initialized || !m_state->initialized.load(std::memory_order_acquire) ||
        !m_state->nonSpatialInitialized || m_state->playbackState == AudioPlaybackState::Scheduled ||
        m_state->playbackState == AudioPlaybackState::Failed ||
        m_state->playbackState == AudioPlaybackState::Invalidated) return false;
    if (m_state->playbackState == AudioPlaybackState::Playing) return true;
    const bool resuming = m_state->playbackState == AudioPlaybackState::Paused ||
        m_state->playbackState == AudioPlaybackState::Virtualized;
    const ma_uint64 targetFrame = resuming ? m_state->pausedFrame : 0;
    if (ma_sound_seek_to_pcm_frame(&m_state->sound, targetFrame) != MA_SUCCESS ||
        ma_sound_seek_to_pcm_frame(&m_state->nonSpatialSound, targetFrame) != MA_SUCCESS) {
        (void)ma_sound_stop(&m_state->sound);
        (void)ma_sound_stop(&m_state->nonSpatialSound);
        if (resuming) {
            (void)ma_sound_seek_to_pcm_frame(&m_state->sound, m_state->pausedFrame);
            (void)ma_sound_seek_to_pcm_frame(&m_state->nonSpatialSound, m_state->pausedFrame);
        }
        return false;
    }
    const ma_uint64 immediateStartFrame = ma_engine_get_time_in_pcm_frames(&owner->engine);
    ma_sound_set_start_time_in_pcm_frames(&m_state->sound, immediateStartFrame);
    ma_sound_set_start_time_in_pcm_frames(&m_state->nonSpatialSound, immediateStartFrame);
    m_state->startEngineFrame = immediateStartFrame;
    if (ma_sound_start(&m_state->sound) != MA_SUCCESS) return false;
    if (ma_sound_start(&m_state->nonSpatialSound) != MA_SUCCESS) {
        (void)ma_sound_stop(&m_state->sound);
        (void)ma_sound_stop(&m_state->nonSpatialSound);
        (void)ma_sound_seek_to_pcm_frame(&m_state->sound, targetFrame);
        (void)ma_sound_seek_to_pcm_frame(&m_state->nonSpatialSound, targetFrame);
        return false;
    }
    (void)TransitionVoiceStateLocked(*owner, *m_state, AudioPlaybackState::Playing);
    m_state->isVirtualized = false;
    PublishPlaybackEventLocked(*owner, *m_state, resuming ? AudioPlaybackEventType::Resumed : AudioPlaybackEventType::Started);
    return true;
}
bool AudioVoice::Pause() noexcept {
    if (!m_state) return false;
    const auto owner = m_state->owner.lock(); if (!owner) return false;
    std::scoped_lock lock(owner->mutex);
    if (!owner->initialized || !m_state->initialized.load(std::memory_order_acquire) ||
        !m_state->nonSpatialInitialized || m_state->playbackState != AudioPlaybackState::Playing ||
        ma_sound_is_playing(&m_state->sound) != MA_TRUE) return false;
    ma_uint64 cursor = 0;
    if (ma_sound_get_cursor_in_pcm_frames(&m_state->sound, &cursor) != MA_SUCCESS) return false;
    if (ma_sound_stop(&m_state->sound) != MA_SUCCESS) return false;
    if (ma_sound_stop(&m_state->nonSpatialSound) != MA_SUCCESS) {
        if (ma_sound_start(&m_state->sound) != MA_SUCCESS) {
            (void)TransitionVoiceStateLocked(*owner, *m_state, AudioPlaybackState::Failed);
            m_state->lastError = {AudioPlaybackErrorCode::RuntimePlaybackFailure, 0,
                "Failed to pause both native playback paths consistently.", m_state->sourcePath};
            PublishPlaybackEventLocked(*owner, *m_state, AudioPlaybackEventType::Failed);
        }
        return false;
    }
    ma_sound_reset_stop_time_and_fade(&m_state->sound);
    ma_sound_reset_stop_time_and_fade(&m_state->nonSpatialSound);
    m_state->scheduledStopFrame = 0;
    m_state->pausedFrame = cursor;
    (void)TransitionVoiceStateLocked(*owner, *m_state, AudioPlaybackState::Paused);
    PublishPlaybackEventLocked(*owner, *m_state, AudioPlaybackEventType::Paused);
    return true;
}
bool AudioVoice::Stop() noexcept {
    if (!m_state) return false;
    const auto owner = m_state->owner.lock(); if (!owner) return false;
    std::scoped_lock lock(owner->mutex);
    if (!owner->initialized || !m_state->initialized.load(std::memory_order_acquire) ||
        !m_state->nonSpatialInitialized) return false;
    RecordPlaybackHistoryLocked(*owner, *m_state);
    const ma_result primaryStop = ma_sound_stop(&m_state->sound);
    const ma_result secondaryStop = ma_sound_stop(&m_state->nonSpatialSound);
    if (primaryStop != MA_SUCCESS || secondaryStop != MA_SUCCESS) {
        (void)TransitionVoiceStateLocked(*owner, *m_state, AudioPlaybackState::Failed);
        if (owner) PublishPlaybackEventLocked(*owner, *m_state, AudioPlaybackEventType::Failed);
        return false;
    }
    const ma_result primarySeek = ma_sound_seek_to_pcm_frame(&m_state->sound, 0);
    const ma_result secondarySeek = ma_sound_seek_to_pcm_frame(&m_state->nonSpatialSound, 0);
    if (primarySeek != MA_SUCCESS || secondarySeek != MA_SUCCESS) {
        (void)TransitionVoiceStateLocked(*owner, *m_state, AudioPlaybackState::Failed);
        if (owner) PublishPlaybackEventLocked(*owner, *m_state, AudioPlaybackEventType::Failed);
        return false;
    }
    ma_sound_reset_stop_time_and_fade(&m_state->sound);
    ma_sound_reset_stop_time_and_fade(&m_state->nonSpatialSound);
    const ma_uint64 stoppedAtFrame = ma_engine_get_time_in_pcm_frames(&owner->engine);
    ma_sound_set_start_time_in_pcm_frames(&m_state->sound, stoppedAtFrame);
    ma_sound_set_start_time_in_pcm_frames(&m_state->nonSpatialSound, stoppedAtFrame);
    m_state->pausedFrame = 0;
    m_state->scheduledStartFrame = 0;
    m_state->scheduledStopFrame = 0;
    m_state->startEngineFrame = stoppedAtFrame;
    (void)TransitionVoiceStateLocked(*owner, *m_state, AudioPlaybackState::Stopped);
    PublishPlaybackEventLocked(*owner, *m_state, AudioPlaybackEventType::Stopped);
    return true;
}
bool AudioVoice::ScheduleStartAtEngineFrame(std::uint64_t engineFrame) noexcept {
    if (!m_state) return false;
    const auto owner = m_state->owner.lock(); if (!owner) return false;
    std::scoped_lock lock(owner->mutex);
    if (!owner->initialized || !m_state->initialized.load(std::memory_order_acquire) ||
        !m_state->nonSpatialInitialized || m_state->playbackState == AudioPlaybackState::Playing ||
        m_state->playbackState == AudioPlaybackState::Scheduled ||
        m_state->playbackState == AudioPlaybackState::Failed ||
        m_state->playbackState == AudioPlaybackState::Invalidated ||
        m_state->playbackState == AudioPlaybackState::Finished) return false;
    const ma_uint64 now = ma_engine_get_time_in_pcm_frames(&owner->engine);
    if (engineFrame < now) return false;
    const ma_uint64 sourceFrame = m_state->playbackState == AudioPlaybackState::Paused ? m_state->pausedFrame : 0;
    if (ma_sound_stop(&m_state->sound) != MA_SUCCESS || ma_sound_stop(&m_state->nonSpatialSound) != MA_SUCCESS ||
        ma_sound_seek_to_pcm_frame(&m_state->sound, sourceFrame) != MA_SUCCESS ||
        ma_sound_seek_to_pcm_frame(&m_state->nonSpatialSound, sourceFrame) != MA_SUCCESS) {
        (void)TransitionVoiceStateLocked(*owner, *m_state, AudioPlaybackState::Failed);
        if (owner) PublishPlaybackEventLocked(*owner, *m_state, AudioPlaybackEventType::Failed);
        return false;
    }
    ma_sound_reset_stop_time_and_fade(&m_state->sound);
    ma_sound_reset_stop_time_and_fade(&m_state->nonSpatialSound);
    if (engineFrame < ma_engine_get_time_in_pcm_frames(&owner->engine)) return false;
    ma_sound_set_start_time_in_pcm_frames(&m_state->sound, engineFrame);
    ma_sound_set_start_time_in_pcm_frames(&m_state->nonSpatialSound, engineFrame);
    if (ma_sound_start(&m_state->sound) != MA_SUCCESS || ma_sound_start(&m_state->nonSpatialSound) != MA_SUCCESS) {
        (void)ma_sound_stop(&m_state->sound);
        (void)ma_sound_stop(&m_state->nonSpatialSound);
        (void)TransitionVoiceStateLocked(*owner, *m_state, AudioPlaybackState::Failed);
        if (owner) PublishPlaybackEventLocked(*owner, *m_state, AudioPlaybackEventType::Failed);
        return false;
    }
    m_state->pausedFrame = sourceFrame;
    m_state->scheduledStartFrame = engineFrame;
    m_state->startEngineFrame = engineFrame;
    m_state->scheduledStopFrame = 0;
    (void)TransitionVoiceStateLocked(*owner, *m_state, AudioPlaybackState::Scheduled);
    PublishPlaybackEventLocked(*owner, *m_state, AudioPlaybackEventType::Scheduled);
    return true;
}
bool AudioVoice::ScheduleStopAtEngineFrame(std::uint64_t engineFrame) noexcept {
    if (!m_state) return false;
    const auto owner = m_state->owner.lock(); if (!owner) return false;
    std::scoped_lock lock(owner->mutex);
    if (!owner->initialized || !m_state->initialized.load(std::memory_order_acquire) ||
        !m_state->nonSpatialInitialized || m_state->playbackState != AudioPlaybackState::Playing) return false;
    const ma_uint64 now = ma_engine_get_time_in_pcm_frames(&owner->engine);
    if (engineFrame <= now || (m_state->scheduledStopFrame != 0 && engineFrame >= m_state->scheduledStopFrame))
        return false;
    ma_sound_set_stop_time_in_pcm_frames(&m_state->sound, engineFrame);
    ma_sound_set_stop_time_in_pcm_frames(&m_state->nonSpatialSound, engineFrame);
    m_state->scheduledStopFrame = engineFrame;
    return true;
}
bool AudioVoice::SeekToPcmFrame(std::uint64_t frame) noexcept {
    if (!m_state) return false;
    const auto owner = m_state->owner.lock(); if (!owner) return false;
    std::scoped_lock lock(owner->mutex);
    if (!owner->initialized || !m_state->initialized.load(std::memory_order_acquire) ||
        !m_state->nonSpatialInitialized || m_state->playbackState == AudioPlaybackState::Failed ||
        m_state->playbackState == AudioPlaybackState::Invalidated) return false;
    ma_uint64 length = 0;
    if (ma_sound_get_length_in_pcm_frames(&m_state->sound, &length) == MA_SUCCESS && frame > length) return false;
    if (m_state->playbackState == AudioPlaybackState::Paused ||
        m_state->playbackState == AudioPlaybackState::Virtualized) {
        // A virtual voice has no advancing native cursor. Its authoritative source
        // position is the retained frame, which reactivation will seek on both paths.
        m_state->pausedFrame = frame;
        return true;
    }
    ma_uint64 previousFrame = 0;
    if (ma_sound_get_cursor_in_pcm_frames(&m_state->sound, &previousFrame) != MA_SUCCESS) return false;
    if (ma_sound_seek_to_pcm_frame(&m_state->sound, frame) != MA_SUCCESS) return false;
    if (ma_sound_seek_to_pcm_frame(&m_state->nonSpatialSound, frame) != MA_SUCCESS) {
        (void)ma_sound_seek_to_pcm_frame(&m_state->sound, previousFrame);
        (void)ma_sound_seek_to_pcm_frame(&m_state->nonSpatialSound, previousFrame);
        return false;
    }
    return true;
}
bool AudioVoice::GetCursorInPcmFrames(std::uint64_t& frame) const noexcept {
    frame = 0;
    if (!m_state) return false;
    const auto owner = m_state->owner.lock(); if (!owner) return false;
    std::scoped_lock lock(owner->mutex);
    if (!owner->initialized || !m_state->initialized.load(std::memory_order_acquire)) return false;
    if (m_state->playbackState == AudioPlaybackState::Paused ||
        m_state->playbackState == AudioPlaybackState::Virtualized) {
        frame = m_state->pausedFrame;
        return true;
    }
    ma_uint64 cursor = 0;
    if (ma_sound_get_cursor_in_pcm_frames(&m_state->sound, &cursor) != MA_SUCCESS) return false;
    frame = cursor;
    return true;
}
bool AudioVoice::GetSourceClockSnapshot(AudioSourceClockSnapshot& snapshot) const noexcept {
    snapshot = {};
    if (!m_state) return false;
    const auto owner = m_state->owner.lock(); if (!owner) return false;
    std::scoped_lock lock(owner->mutex);
    if (!owner->initialized || !m_state->initialized.load(std::memory_order_acquire)) return false;
    ma_uint64 sourceFrame = 0;
    if (m_state->playbackState == AudioPlaybackState::Paused ||
        m_state->playbackState == AudioPlaybackState::Virtualized)
        sourceFrame = m_state->pausedFrame;
    else if (ma_sound_get_cursor_in_pcm_frames(&m_state->sound, &sourceFrame) != MA_SUCCESS) return false;
    ma_format sourceFormat = ma_format_unknown; ma_uint32 sourceChannels = 0, sourceSampleRate = 0;
    if (ma_sound_get_data_format(&m_state->sound, &sourceFormat, &sourceChannels, &sourceSampleRate, nullptr, 0) != MA_SUCCESS || sourceSampleRate == 0) return false;
    const auto mixRate = ma_engine_get_sample_rate(&owner->engine);
    snapshot.source = {AudioClockDomain::AudioSource, static_cast<std::uint64_t>(sourceFrame), sourceSampleRate, true};
    snapshot.engineMixFrame = ma_engine_get_time_in_pcm_frames(&owner->engine);
    snapshot.engineMixSampleRate = mixRate;
    return mixRate != 0;
}
bool AudioVoice::GetLengthInPcmFrames(std::uint64_t& frames) const noexcept {
    frames = 0;
    if (!m_state) return false;
    const auto owner = m_state->owner.lock(); if (!owner) return false;
    std::scoped_lock lock(owner->mutex);
    if (!owner->initialized || !m_state->initialized.load(std::memory_order_acquire)) return false;
    ma_uint64 length = 0;
    if (ma_sound_get_length_in_pcm_frames(&m_state->sound, &length) != MA_SUCCESS) return false;
    frames = length;
    return true;
}
bool AudioVoice::SetVolume(float volume) noexcept {
    if (!m_state || !std::isfinite(volume) || volume < 0.0f) return false;
    const auto owner = m_state->owner.lock(); if (!owner) return false;
    std::scoped_lock lock(owner->mutex); if (!owner->initialized || !m_state->initialized.load(std::memory_order_acquire)) return false;
    m_state->volume = volume; ApplySpatialBlendGains(*m_state); return true;
}
bool AudioVoice::SetBus(const std::string& busName) {
    if (!m_state || busName.empty()) return false;
    const auto owner = m_state->owner.lock();
    if (!owner) return false;
    std::scoped_lock lock(owner->mutex);
    if (!owner->initialized || !m_state->initialized.load(std::memory_order_acquire) ||
        !m_state->nonSpatialInitialized) return false;
    const auto destination = owner->buses.find(busName);
    if (destination == owner->buses.end() || !destination->second->initialized) return false;
    if (m_state->busName == busName) return true;

    const std::string previousBus = m_state->busName;
    const auto previous = owner->buses.find(previousBus);
    if (previous == owner->buses.end() || !previous->second->initialized) return false;
    ma_node* spatialNode = reinterpret_cast<ma_node*>(&m_state->sound);
    ma_node* nonSpatialNode = reinterpret_cast<ma_node*>(&m_state->nonSpatialSound);
    ma_node* oldGroup = reinterpret_cast<ma_node*>(&previous->second->group);
    ma_node* newGroup = reinterpret_cast<ma_node*>(&destination->second->group);

    if (ma_node_detach_output_bus(spatialNode, 0) != MA_SUCCESS) return false;
    if (ma_node_attach_output_bus(spatialNode, 0, newGroup, 0) != MA_SUCCESS) {
        (void)ma_node_attach_output_bus(spatialNode, 0, oldGroup, 0);
        return false;
    }
    if (ma_node_detach_output_bus(nonSpatialNode, 0) != MA_SUCCESS) {
        (void)ma_node_detach_output_bus(spatialNode, 0);
        (void)ma_node_attach_output_bus(spatialNode, 0, oldGroup, 0);
        return false;
    }
    if (ma_node_attach_output_bus(nonSpatialNode, 0, newGroup, 0) != MA_SUCCESS) {
        (void)ma_node_attach_output_bus(nonSpatialNode, 0, oldGroup, 0);
        (void)ma_node_detach_output_bus(spatialNode, 0);
        (void)ma_node_attach_output_bus(spatialNode, 0, oldGroup, 0);
        return false;
    }

    m_state->busName = busName;
    m_state->baseBusName = busName;
    m_state->requestedBusName = busName;
    m_state->acousticZoneName.clear();
    ++m_state->spatialRevision;
    return true;
}
std::string AudioVoice::GetBus() const {
    if (!m_state) return {};
    const auto owner = m_state->owner.lock();
    if (!owner) return {};
    std::scoped_lock lock(owner->mutex);
    if (!owner->initialized || !m_state->initialized.load(std::memory_order_acquire)) return {};
    return m_state->busName;
}
bool AudioVoice::SetPitch(float pitch) noexcept {
    if (!m_state || !std::isfinite(pitch) || pitch <= 0.0f) return false;
    const auto owner = m_state->owner.lock(); if (!owner) return false;
    std::scoped_lock lock(owner->mutex); if (!owner->initialized || !m_state->initialized.load(std::memory_order_acquire)) return false;
    ma_sound_set_pitch(&m_state->sound, pitch); ma_sound_set_pitch(&m_state->nonSpatialSound, pitch); m_state->pitch = pitch; return true;
}
bool AudioVoice::SetSpatialBlend(float blend) noexcept {
    if (!m_state || !std::isfinite(blend) || blend < 0.0f || blend > 1.0f) return false;
    const auto owner = m_state->owner.lock(); if (!owner) return false;
    std::scoped_lock lock(owner->mutex); if (!owner->initialized || !m_state->initialized) return false;
    m_state->spatialBlend = blend; ++m_state->spatialRevision; ApplySpatialBlendGains(*m_state); return true;
}
bool AudioVoice::SetDopplerFactor(float factor) noexcept {
    if (!m_state || !std::isfinite(factor) || factor < 0.0f || factor > 10.0f) return false;
    const auto owner = m_state->owner.lock(); if (!owner) return false;
    std::scoped_lock lock(owner->mutex); if (!owner->initialized || !m_state->initialized) return false;
    ma_sound_set_doppler_factor(&m_state->sound, factor); return true;
}
bool AudioVoice::SetPriority(float priority) noexcept {
    if (!m_state || !std::isfinite(priority) || priority < 0.0f || priority > 1.0f) return false;
    const auto owner = m_state->owner.lock(); if (!owner) return false;
    std::scoped_lock lock(owner->mutex); if (!owner->initialized || !m_state->initialized) return false;
    m_state->priority = priority; return true;
}
bool AudioVoice::SetStealable(bool stealable) noexcept {
    if (!m_state) return false;
    const auto owner = m_state->owner.lock(); if (!owner) return false;
    std::scoped_lock lock(owner->mutex);
    if (!owner->initialized || !m_state->initialized.load(std::memory_order_acquire)) return false;
    m_state->stealable = stealable;
    return true;
}
bool AudioVoice::SetLooping(bool looping) noexcept {
    if (!m_state) return false; const auto owner = m_state->owner.lock(); if (!owner) return false;
    std::scoped_lock lock(owner->mutex); if (!owner->initialized || !m_state->initialized) return false;
    ma_sound_set_looping(&m_state->sound, looping ? MA_TRUE : MA_FALSE);
    ma_sound_set_looping(&m_state->nonSpatialSound, looping ? MA_TRUE : MA_FALSE);
    m_state->looping = looping;
    return true;
}
bool AudioVoice::GetLooping() const noexcept {
    if (!m_state) return false;
    const auto owner = m_state->owner.lock();
    if (!owner) return false;
    std::scoped_lock lock(owner->mutex);
    return owner->initialized && m_state->initialized.load(std::memory_order_acquire) && m_state->looping;
}
bool AudioVoice::SetLoopRegionInPcmFrames(std::uint64_t beginFrame, std::uint64_t endFrame) noexcept {
    if (!m_state || beginFrame >= endFrame) return false;
    const auto owner = m_state->owner.lock(); if (!owner) return false;
    std::scoped_lock lock(owner->mutex);
    if (!owner->initialized || !m_state->initialized.load(std::memory_order_acquire) ||
        !m_state->nonSpatialInitialized) return false;
    ma_uint64 length = 0;
    if (ma_sound_get_length_in_pcm_frames(&m_state->sound, &length) != MA_SUCCESS ||
        endFrame > length) return false;
    auto* primarySource = ma_sound_get_data_source(&m_state->sound);
    auto* secondarySource = ma_sound_get_data_source(&m_state->nonSpatialSound);
    if (primarySource == nullptr || secondarySource == nullptr) return false;
    ma_uint64 oldPrimaryBegin = 0, oldPrimaryEnd = 0;
    ma_uint64 oldSecondaryBegin = 0, oldSecondaryEnd = 0;
    ma_data_source_get_loop_point_in_pcm_frames(primarySource, &oldPrimaryBegin, &oldPrimaryEnd);
    ma_data_source_get_loop_point_in_pcm_frames(secondarySource, &oldSecondaryBegin, &oldSecondaryEnd);
    if (ma_data_source_set_loop_point_in_pcm_frames(primarySource, beginFrame, endFrame) != MA_SUCCESS)
        return false;
    if (ma_data_source_set_loop_point_in_pcm_frames(secondarySource, beginFrame, endFrame) != MA_SUCCESS) {
        (void)ma_data_source_set_loop_point_in_pcm_frames(primarySource, oldPrimaryBegin, oldPrimaryEnd);
        return false;
    }
    ma_sound_set_looping(&m_state->sound, MA_TRUE);
    ma_sound_set_looping(&m_state->nonSpatialSound, MA_TRUE);
    m_state->looping = true;
    return true;
}
bool AudioVoice::GetLoopRegionInPcmFrames(std::uint64_t& beginFrame, std::uint64_t& endFrame) const noexcept {
    beginFrame = endFrame = 0;
    if (!m_state) return false;
    const auto owner = m_state->owner.lock(); if (!owner) return false;
    std::scoped_lock lock(owner->mutex);
    if (!owner->initialized || !m_state->initialized.load(std::memory_order_acquire) ||
        !m_state->nonSpatialInitialized) return false;
    auto* primarySource = ma_sound_get_data_source(&m_state->sound);
    auto* secondarySource = ma_sound_get_data_source(&m_state->nonSpatialSound);
    if (primarySource == nullptr || secondarySource == nullptr) return false;
    ma_uint64 secondaryBegin = 0, secondaryEnd = 0;
    ma_data_source_get_loop_point_in_pcm_frames(primarySource, &beginFrame, &endFrame);
    ma_data_source_get_loop_point_in_pcm_frames(secondarySource, &secondaryBegin, &secondaryEnd);
    return beginFrame == secondaryBegin && endFrame == secondaryEnd;
}
bool AudioVoice::ClearLoopRegion() noexcept {
    if (!m_state) return false;
    const auto owner = m_state->owner.lock(); if (!owner) return false;
    std::scoped_lock lock(owner->mutex);
    if (!owner->initialized || !m_state->initialized.load(std::memory_order_acquire) ||
        !m_state->nonSpatialInitialized) return false;
    ma_uint64 length = 0;
    if (ma_sound_get_length_in_pcm_frames(&m_state->sound, &length) != MA_SUCCESS || length == 0)
        return false;
    auto* primarySource = ma_sound_get_data_source(&m_state->sound);
    auto* secondarySource = ma_sound_get_data_source(&m_state->nonSpatialSound);
    if (primarySource == nullptr || secondarySource == nullptr) return false;
    ma_uint64 oldPrimaryBegin = 0, oldPrimaryEnd = 0;
    ma_uint64 oldSecondaryBegin = 0, oldSecondaryEnd = 0;
    ma_data_source_get_loop_point_in_pcm_frames(primarySource, &oldPrimaryBegin, &oldPrimaryEnd);
    ma_data_source_get_loop_point_in_pcm_frames(secondarySource, &oldSecondaryBegin, &oldSecondaryEnd);
    if (ma_data_source_set_loop_point_in_pcm_frames(primarySource, 0, length) != MA_SUCCESS)
        return false;
    if (ma_data_source_set_loop_point_in_pcm_frames(secondarySource, 0, length) != MA_SUCCESS) {
        (void)ma_data_source_set_loop_point_in_pcm_frames(primarySource, oldPrimaryBegin, oldPrimaryEnd);
        return false;
    }
    return true;
}
float AudioVoice::GetVolume() const noexcept {
    if (!m_state) return 0.0f;
    const auto owner = m_state->owner.lock();
    if (!owner) return 0.0f;
    std::scoped_lock lock(owner->mutex);
    return owner->initialized && m_state->initialized.load(std::memory_order_acquire)
        ? m_state->volume : 0.0f;
}
float AudioVoice::GetPitch() const noexcept {
    if (!m_state) return 0.0f;
    const auto owner = m_state->owner.lock();
    if (!owner) return 0.0f;
    std::scoped_lock lock(owner->mutex);
    return owner->initialized && m_state->initialized.load(std::memory_order_acquire)
        ? m_state->pitch : 0.0f;
}
bool AudioVoice::StartEnvelope(const AudioVoiceEnvelopeConfig& config) noexcept {
    if (!m_state || !std::isfinite(config.attackSeconds) || !std::isfinite(config.decaySeconds) ||
        !std::isfinite(config.sustainLevel) || !std::isfinite(config.releaseSeconds) ||
        config.attackSeconds < 0.0f || config.decaySeconds < 0.0f ||
        config.releaseSeconds < 0.0f || config.attackSeconds > 3600.0f ||
        config.decaySeconds > 3600.0f || config.releaseSeconds > 3600.0f ||
        config.sustainLevel < 0.0f || config.sustainLevel > 1.0f) return false;
    const auto owner = m_state->owner.lock();
    if (!owner) return false;
    std::scoped_lock lock(owner->mutex);
    if (!owner->initialized || !m_state->initialized.load(std::memory_order_acquire) ||
        !m_state->lifecycleRegistered) return false;
    m_state->envelopeConfig = config;
    m_state->envelopeState = {};
    m_state->envelopeState.gain = 0.0f;
    m_state->envelopeState.active = true;
    m_state->envelopeState.stage = config.attackSeconds > 0.0f
        ? AudioVoiceEnvelopeStage::Attack
        : (config.decaySeconds > 0.0f ? AudioVoiceEnvelopeStage::Decay : AudioVoiceEnvelopeStage::Sustain);
    if (config.attackSeconds == 0.0f) {
        m_state->envelopeState.gain = 1.0f;
        if (config.decaySeconds == 0.0f) m_state->envelopeState.gain = config.sustainLevel;
    }
    m_state->envelopeState.revision = 1;
    ApplySpatialBlendGains(*m_state);
    return true;
}
bool AudioVoice::ReleaseEnvelope() noexcept {
    if (!m_state) return false;
    const auto owner = m_state->owner.lock();
    if (!owner) return false;
    std::scoped_lock lock(owner->mutex);
    if (!owner->initialized || !m_state->initialized.load(std::memory_order_acquire) ||
        !m_state->lifecycleRegistered || !m_state->envelopeState.active ||
        m_state->envelopeState.stage == AudioVoiceEnvelopeStage::Release) return false;
    m_state->envelopeReleaseStartGain = m_state->envelopeState.gain;
    m_state->envelopeState.elapsedSeconds = 0.0f;
    m_state->envelopeState.stage = m_state->envelopeConfig.releaseSeconds > 0.0f
        ? AudioVoiceEnvelopeStage::Release : AudioVoiceEnvelopeStage::Finished;
    if (m_state->envelopeConfig.releaseSeconds == 0.0f) {
        m_state->envelopeState.gain = 0.0f;
        m_state->envelopeState.active = false;
        if (m_state->envelopeConfig.stopOnReleaseComplete) {
            const ma_result a = ma_sound_stop(&m_state->sound);
            const ma_result b = m_state->nonSpatialInitialized
                ? ma_sound_stop(&m_state->nonSpatialSound) : MA_SUCCESS;
            if (a == MA_SUCCESS && b == MA_SUCCESS &&
                TransitionVoiceStateLocked(*owner, *m_state, AudioPlaybackState::Stopped)) {
                ++owner->envelopeStats.completedReleases;
                ++owner->envelopeStats.stoppedVoices;
            }
        }
    }
    ++m_state->envelopeState.revision;
    ApplySpatialBlendGains(*m_state);
    return true;
}
bool AudioVoice::GetEnvelopeState(AudioVoiceEnvelopeState& state) const noexcept {
    state = {};
    if (!m_state) return false;
    const auto owner = m_state->owner.lock();
    if (!owner) return false;
    std::scoped_lock lock(owner->mutex);
    if (!owner->initialized || !m_state->initialized.load(std::memory_order_acquire)) return false;
    state = m_state->envelopeState;
    return true;
}

float AudioVoice::GetAcousticOcclusionGain() const noexcept {
    if (!m_state) return 1.0f;
    const auto owner=m_state->owner.lock(); if (!owner) return 1.0f;
    std::scoped_lock lock(owner->mutex);
    return m_state->initialized.load(std::memory_order_acquire)?m_state->acousticOcclusionGain:1.0f;
}
bool AudioVoice::GetAcousticOcclusionState(AudioVoiceOcclusionState& state) const noexcept {
    if (!m_state) return false;
    const auto owner = m_state->owner.lock();
    if (!owner) return false;
    std::scoped_lock lock(owner->mutex);
    if (!m_state->initialized.load(std::memory_order_acquire)) return false;
    state = m_state->occlusionState;
    return true;
}
std::string AudioVoice::GetAcousticZone() const {
    if (!m_state) return {};
    const auto owner=m_state->owner.lock(); if (!owner) return {};
    std::scoped_lock lock(owner->mutex);
    return m_state->initialized.load(std::memory_order_acquire)?m_state->acousticZoneName:std::string{};
}
bool AudioVoice::GetSpatialState(AudioVoiceSpatialState& state) const {
    if (!m_state) return false;
    const auto owner = m_state->owner.lock();
    if (!owner) return false;
    std::scoped_lock lock(owner->mutex);
    if (!owner->initialized || !m_state->initialized.load(std::memory_order_acquire)) return false;
    state = m_state->cachedSpatialState;
    return state.voiceId == m_state->identity;
}
bool AudioVoice::SetListenerIndex(std::uint32_t listenerIndex) noexcept {
    if (!m_state) return false;
    const auto owner = m_state->owner.lock(); if (!owner) return false;
    std::scoped_lock lock(owner->mutex);
    if (!owner->initialized || !m_state->initialized.load(std::memory_order_acquire) ||
        (listenerIndex != AudioClosestListenerIndex && listenerIndex >= owner->listenerCount)) return false;
    ma_sound_set_pinned_listener_index(&m_state->sound,
        listenerIndex == AudioClosestListenerIndex ? MA_LISTENER_INDEX_CLOSEST : listenerIndex);
    m_state->pinnedListenerIndex = listenerIndex;
    ++m_state->spatialRevision;
    return true;
}
std::uint32_t AudioVoice::GetListenerIndex() const noexcept {
    if (!m_state) return (std::numeric_limits<std::uint32_t>::max)();
    const auto owner = m_state->owner.lock(); if (!owner) return (std::numeric_limits<std::uint32_t>::max)();
    std::scoped_lock lock(owner->mutex);
    if (!owner->initialized || !m_state->initialized.load(std::memory_order_acquire))
        return (std::numeric_limits<std::uint32_t>::max)();
    return m_state->pinnedListenerIndex;
}
bool AudioVoice::SetPosition(const std::array<float, 3>& p) noexcept {
    if (!m_state || !IsFiniteVector(p)) return false;
    const auto owner = m_state->owner.lock(); if (!owner) return false;
    std::scoped_lock lock(owner->mutex); if (!owner->initialized || !m_state->initialized) return false;
    ma_sound_set_position(&m_state->sound, p[0], p[1], p[2]);
    if (m_state->nonSpatialInitialized)
        ma_sound_set_position(&m_state->nonSpatialSound, p[0], p[1], p[2]);
    m_state->position = p;
    ++m_state->spatialRevision;
    return true;
}
bool AudioVoice::SetDirection(const std::array<float, 3>& direction) noexcept {
    if (!m_state || !IsFiniteVector(direction)) return false;
    const float lengthSquared = direction[0] * direction[0] +
        direction[1] * direction[1] + direction[2] * direction[2];
    if (!std::isfinite(lengthSquared) || lengthSquared <= 1.0e-12f) return false;
    const float inverseLength = 1.0f / std::sqrt(lengthSquared);
    const auto owner = m_state->owner.lock(); if (!owner) return false;
    std::scoped_lock lock(owner->mutex); if (!owner->initialized || !m_state->initialized) return false;
    const std::array<float, 3> normalized{
        direction[0] * inverseLength, direction[1] * inverseLength, direction[2] * inverseLength};
    ma_sound_set_direction(&m_state->sound, normalized[0], normalized[1], normalized[2]);
    if (m_state->nonSpatialInitialized)
        ma_sound_set_direction(&m_state->nonSpatialSound, normalized[0], normalized[1], normalized[2]);
    m_state->direction = normalized;
    ++m_state->spatialRevision;
    return true;
}
bool AudioVoice::SetVelocity(const std::array<float, 3>& velocity) noexcept {
    if (!m_state || !IsFiniteVector(velocity)) return false;
    const auto owner = m_state->owner.lock(); if (!owner) return false;
    std::scoped_lock lock(owner->mutex); if (!owner->initialized || !m_state->initialized) return false;
    ma_sound_set_velocity(&m_state->sound, velocity[0], velocity[1], velocity[2]);
    if (m_state->nonSpatialInitialized)
        ma_sound_set_velocity(&m_state->nonSpatialSound, velocity[0], velocity[1], velocity[2]);
    m_state->velocity = velocity;
    ++m_state->spatialRevision;
    return true;
}
}
