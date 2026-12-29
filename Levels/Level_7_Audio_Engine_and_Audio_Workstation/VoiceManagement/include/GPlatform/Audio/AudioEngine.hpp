#pragma once
#include "GPlatform/Audio/AudioClock.hpp"
#include "GPlatform/AudioDSP/AudioPcmFormat.hpp"
#include "GPlatform/Audio/AudioDeviceRecovery.hpp"
#include "GPlatform/AudioDSP/AudioDspChain.hpp"
#include "GPlatform/Audio/AudioAutomation.hpp"
#include "GPlatform/Audio/AudioQualityDiagnostics.hpp"
#include <cstddef>
#include <array>
#include <filesystem>
#include <memory>
#include <optional>
#include <string>
#include <utility>
#include <cstdint>
#include <limits>
#include <functional>
#include <vector>
namespace GPlatform::Audio {
inline constexpr std::uint32_t AudioClosestListenerIndex = (std::numeric_limits<std::uint32_t>::max)();
namespace Detail { struct AudioEngineState; struct AudioVoiceState; }
using AudioBusId = std::uint32_t;
inline constexpr AudioBusId MasterAudioBus = 1;
struct AudioBusConfig { std::string name; std::string parent = "Master"; float volume = 1.0f; };
struct AudioDuckingConfig { std::string sourceBus; std::string targetBus; float thresholdDb = -24.0f; float attenuationDb = -12.0f; float attackSeconds = 0.02f; float releaseSeconds = 0.25f; };
struct AudioAcousticEnvironment {
    bool enabled = true;
    float wet = 0.25f;
    float dry = 1.0f;
    float decaySeconds = 1.5f;
    float roomWidth = 0.8f;
    float highFrequencyDampingHz = 8000.0f;
};
struct AudioAcousticTriangle { std::array<float,3> a{}, b{}, c{}; float absorption = 0.65f; };
struct AudioAcousticZone {
    std::string name, busName;
    std::array<float,3> center{};
    float radius = 10.0f;
    AudioAcousticEnvironment environment{};
};
struct AudioVoiceOcclusionState {
    float targetTransmission = 1.0f;
    float currentTransmission = 1.0f;
    std::uint32_t geometryHitCount = 0;
    std::uint32_t listenerIndex = AudioClosestListenerIndex;
    bool occluded = false;
    std::uint64_t revision = 0;
};
struct AudioAcousticStats {
    std::uint64_t updatePasses=0, voicesEvaluated=0, occludedVoices=0, zoneTransitions=0, geometryHits=0;
    std::uint64_t occlusionStateTransitions=0, smoothedGainUpdates=0;
};
struct AudioDspRuntimeStats {
    std::uint64_t callbackCount = 0;
    std::uint64_t callbackFrames = 0;
    std::uint64_t callbackNanoseconds = 0;
    std::uint64_t maxCallbackNanoseconds = 0;
    std::uint64_t dspProcessingNanoseconds = 0;
    std::uint64_t maxDspProcessingNanoseconds = 0;
    double averageDspProcessingNanoseconds = 0.0;
    std::uint64_t chainPublications = 0;
    std::uint64_t chainsRetired = 0;
    std::uint64_t chainsReclaimed = 0;
    std::uint64_t retirementBackpressure = 0;
    std::uint64_t crossfadeFrames = 0;
    std::uint64_t gainRampFrames = 0;
    std::uint32_t activeReaders = 0, maxActiveReaders = 0, retiredChainsPending = 0;
    bool transitionActive = false;
    std::uint64_t chainsCreated = 0, chainsDestroyed = 0;
    std::uint64_t effectSlotsCreated = 0, effectSlotsDestroyed = 0;
    double averageCallbackNanoseconds = 0.0;
    double estimatedCpuLoad = 0.0;
    double estimatedDspCpuLoad = 0.0;
    float peakLevel = 0.0f;
    float rmsLevel = 0.0f;
};
struct AudioEngineConfig {
    unsigned int sampleRate = 48000;
    unsigned int channels = 2;
    AudioPcmChannelLayout channelLayout = AudioPcmChannelLayout::Stereo;
    bool noDevice = false;
    unsigned int maxBuses = 64;
    unsigned int commandQueueCapacity = 256; // Power of two, range 2..1024.
    unsigned int maxCommandsPerCallback = 32;
    // Hard upper bound for frames rendered by one native device callback.
    unsigned int maxCallbackFrames = 1024;
    unsigned int maxVoices = 256;
    // Per-bus effect limit; cannot exceed AudioDspChain::MaxEffects (8).
    unsigned int maxEffectsPerBus = 8;
    // Native miniaudio listener count (1..4). Sounds may pin to one listener or use closest-listener mode.
    unsigned int maxListeners = 4;
    // Maximum number of inactive voice-state objects retained for reuse.
    unsigned int maxPooledVoices = 256;
    // Bounded control-thread queue for priority-ordered voice requests.
    unsigned int maxQueuedVoiceRequests = 256;
    // Interleaved timeline PCM ring capacity. Used when no direct timeline callback is installed.
    unsigned int timelineBufferFrames = 16384;
    // Total engine-managed memory budget. Admission includes timeline PCM,
    // DSP effect-state capacity, spatial/runtime voice state and decoder buffers.
    std::uint64_t memoryBudgetBytes = 512ull * 1024ull * 1024ull;
    // Reservation per native decoder instance. Each logical voice owns both
    // spatial and non-spatial ma_sound instances, so admission charges 2x.
    std::uint64_t streamVoiceReservationBytes = 512ull * 1024ull;
    std::uint64_t decodedVoiceReservationBytes = 1024ull * 1024ull;
};
struct AudioMemoryBudgetStats {
    std::uint64_t budgetBytes = 0;
    std::uint64_t committedBytes = 0;
    std::uint64_t peakCommittedBytes = 0;
    std::uint64_t engineOwnedBytes = 0;
    std::uint64_t engineControlStateBytes = 0;
    std::uint64_t spatialListenerStateBytes = 0;
    std::uint64_t timelineBufferBytes = 0;
    std::uint64_t dspScratchBytes = 0;
    std::uint64_t dspBusStateBytes = 0;
    std::uint64_t dspEffectCapacityBytes = 0;
    // Subset of dspEffectCapacityBytes occupied by each effect slot's reverb lines.
    std::uint64_t reverbStateCapacityBytes = 0;
    std::uint64_t voicePoolCapacityBytes = 0;
    std::uint64_t voiceRegistryCapacityBytes = 0;
    // Subset of voicePoolCapacityBytes occupied by embedded spatial state.
    std::uint64_t spatialStateCapacityBytes = 0;
    std::uint64_t spatialGeometryBytes = 0;
    std::uint64_t spatialZoneStateBytes = 0;
    std::uint64_t spatialSceneStateBytes = 0;
    std::uint64_t reservedVoiceBytes = 0;
    std::uint64_t decoderReservationBytes = 0;
    std::uint64_t streamingBufferReservationBytes = 0;
    std::uint64_t decodedBufferReservationBytes = 0;
    std::uint64_t voiceStateReservationBytes = 0;
    // Subset of voiceStateReservationBytes for spatial voices.
    std::uint64_t spatialStateReservationBytes = 0;
    std::uint64_t streamVoiceReservations = 0;
    std::uint64_t decodedVoiceReservations = 0;
    std::uint64_t currentVoiceReservations = 0;
    std::uint64_t rejectedVoiceRequests = 0;
    bool withinBudget = true;
};
struct AudioPlaybackPerformanceProfile {
    double estimatedAudioCpuLoad = 0.0;
    double estimatedDspCpuLoad = 0.0;
    std::uint64_t callbackCount = 0;
    std::uint64_t averageCallbackNanoseconds = 0;
    std::uint64_t maxCallbackNanoseconds = 0;
    std::uint64_t engineManagedMemoryBytes = 0;
    std::uint64_t reservedVoiceMemoryBytes = 0;
    std::uint64_t memoryBudgetBytes = 0;
    std::uint64_t activeVoices = 0;
    std::uint64_t playingVoices = 0;
    std::uint64_t pausedVoices = 0;
    std::uint64_t scheduledVoices = 0;
    std::uint64_t virtualizedVoices = 0;
    std::uint64_t failedVoices = 0;
    std::uint64_t nativeSoundResources = 0;
    bool initialized = false;
};
enum class AudioSampleFormat : std::uint8_t { Unknown, Unsigned8, Signed16, Signed24, Signed32, Float32 };
struct AudioFormatInfo {
    AudioSampleFormat sampleFormat = AudioSampleFormat::Unknown;
    std::uint32_t sampleRate = 0;
    std::uint32_t channels = 0;
    [[nodiscard]] bool IsValid() const noexcept { return sampleFormat != AudioSampleFormat::Unknown && sampleRate != 0 && channels != 0; }
};

// Source format is captured from the decoder when a voice is opened and remains
// stable for that voice's lifetime. Mix format is the engine's negotiated internal
// float-PCM graph format; it is not the native device endpoint format.
struct AudioVoiceFormatSnapshot {
    AudioFormatInfo sourceFormat{};
    AudioFormatInfo mixFormat{};
    [[nodiscard]] bool IsValid() const noexcept {
        return sourceFormat.IsValid() && mixFormat.IsValid();
    }
};
struct AudioPcmBufferStats {
    std::uint64_t framesWritten = 0;
    std::uint64_t framesConsumed = 0;
    std::uint64_t producerContentionEvents = 0;
    std::uint64_t underflowEvents = 0;
    std::uint64_t underflowFrames = 0;
    std::uint64_t overflowEvents = 0;
    std::uint64_t overflowFrames = 0;
    std::uint64_t peakOccupancyFrames = 0;
    std::uint64_t currentOccupancyFrames = 0;
    std::uint64_t capacityFrames = 0;
};

// Executed inside the real-time mixer callback. The context must remain valid
// until callback detachment has completed and readers have quiesced. Implementations
// must not allocate/free, lock, wait, perform I/O, log, throw, or run unbounded work.
using AudioPcmCallback = void(*)(void* context, float* output, std::uint32_t frames,
    std::uint32_t channels, std::uint32_t sampleRate, std::uint64_t engineMixFrameStart) noexcept;

struct AudioBusCommandHandle {
    AudioBusId id = 0;
    std::uint64_t generation = 0;
    [[nodiscard]] explicit operator bool() const noexcept { return id != 0 && generation != 0; }
};

enum class AudioCommandSubmissionResult : std::uint8_t {
    Accepted,
    QueueFull,
    QueueContended,
    InvalidCommand,
    EngineNotInitialized,
    InvalidTarget
};

struct AudioVoiceStealingStats {
    std::uint64_t stealAttempts = 0;
    std::uint64_t voicesStolen = 0;
    std::uint64_t rejectedAtCapacity = 0;
    std::uint64_t protectedVoicesSkipped = 0;
    std::uint64_t pausedOrScheduledVoicesSkipped = 0;
    std::uint64_t peakActiveVoices = 0;
    std::uint64_t candidateEvaluations = 0;
    std::uint64_t eligibleVictims = 0;
    std::uint64_t noEligibleVictimRejections = 0;
    std::uint64_t selectedByLowerAudibility = 0;
    std::uint64_t selectedByAgeTieBreak = 0;
    float lastSelectedPriority = 0.0f;
    float lastSelectedAudibility = 0.0f;
    float lastSelectedDistance = 0.0f;
};

// Independent admission-control identities. A voice may participate in any subset;
// all matching rules are enforced together. Empty identity strings opt out of a scope.
enum class AudioConcurrencyScope : std::uint8_t { Source, Category, Group };
// Policy changes affect subsequent admissions only; existing voices are never
// retroactively stopped or reclassified by SetConcurrencyRule/RemoveConcurrencyRule.
enum class AudioConcurrencyPolicy : std::uint8_t { RejectNew, ReplaceOldest, ReplaceLowestPriority };
struct AudioConcurrencyRule {
    AudioConcurrencyScope scope = AudioConcurrencyScope::Group;
    std::string key;
    std::uint32_t maxInstances = 1;
    AudioConcurrencyPolicy policy = AudioConcurrencyPolicy::RejectNew;
};
struct AudioConcurrencyStats {
    std::uint64_t ruleRejections = 0;
    std::uint64_t replacements = 0;
    std::uint64_t activeRuleChecks = 0;
};

// Live aggregate for a named voice group. Counts include scheduled and paused voices.
struct AudioVoiceGroupStats {
    std::string name;
    std::uint64_t totalVoices = 0;
    std::uint64_t playingVoices = 0;
    std::uint64_t pausedVoices = 0;
    std::uint64_t scheduledVoices = 0;
    std::uint64_t virtualizedVoices = 0;
    float volume = 1.0f;
    bool muted = false;
};

struct AudioVoiceVirtualizationStats {
    std::uint64_t virtualized = 0;
    std::uint64_t reactivated = 0;
    std::uint64_t currentlyVirtualized = 0;
    std::uint64_t updatePasses = 0;
    std::uint64_t reactivationDeferredByVoiceBudget = 0;
};

enum class AudioVoiceCommandType : std::uint8_t { Play, Pause, Stop, SetVolume, SetPitch, SetPosition };
struct AudioVoiceCommand {
    std::uint64_t voiceId = 0;
    AudioVoiceCommandType type = AudioVoiceCommandType::Play;
    float value = 0.0f;
    std::array<float, 3> position{};
};
struct AudioVoiceCommandQueueStats {
    std::uint64_t submitted = 0, executed = 0, rejected = 0;
    std::uint64_t queueFull = 0, producerContention = 0, invalidVoice = 0;
    std::uint64_t criticalSubmitted = 0, criticalQueueFull = 0;
    std::uint64_t cancelledOnShutdown = 0, deferredBatches = 0, maxObservedOccupancy = 0;
    std::size_t criticalDepth = 0, criticalCapacity = 0;
    std::size_t approximateDepth = 0, capacity = 0;
};
struct AudioCommandQueueStats {
    std::uint64_t submitted = 0;
    std::uint64_t executed = 0;
    std::uint64_t rejected = 0;
    std::uint64_t queueFull = 0;
    std::uint64_t producerContention = 0;
    std::uint64_t invalidTarget = 0;
    std::uint64_t deferredCallbacks = 0;
    std::uint64_t cancelledOnShutdown = 0;
    std::uint64_t maxObservedOccupancy = 0;
    std::size_t approximateDepth = 0;
    std::size_t capacity = 0;
};
enum class AudioPlaybackErrorCode : std::uint8_t {
    None, InvalidRequest, FileNotFound, SourceFileRejected, EngineUnavailable,
    BusUnavailable, VoiceLimitReached, DecoderInitializationFailed,
    PlaybackStartFailed, RuntimePlaybackFailure, RecoveryFailed, MemoryBudgetExceeded
};
struct AudioVoiceAllocationStats {
    std::uint64_t allocationRequests = 0;
    std::uint64_t allocationsGranted = 0;
    std::uint64_t allocationsRejected = 0;
    std::uint64_t voiceLimitRejections = 0;
    std::uint64_t memoryBudgetRejections = 0;
    std::uint64_t voicesStolenForCapacity = 0;
    std::uint64_t activeVoiceSlots = 0;
    std::uint64_t availableVoiceSlots = 0;
    std::uint64_t maxVoiceSlots = 0;
    std::uint64_t peakActiveVoiceSlots = 0;
    std::uint64_t availableMemoryBytes = 0;
};
struct AudioVoicePoolStats {
    std::uint64_t pooledSlots = 0;
    std::uint64_t availableSlots = 0;
    std::uint64_t reusedVoices = 0;
    std::uint64_t newlyAllocatedVoices = 0;
    std::uint64_t poolMisses = 0;
    std::uint64_t peakPooledSlots = 0;
};
struct AudioVoiceStateMachineStats {
    std::uint64_t acceptedTransitions = 0;
    std::uint64_t rejectedTransitions = 0;
    std::array<std::array<std::uint64_t, 9>, 9> transitions{};
};
struct AudioVoiceLifecycleStats {
    std::uint64_t voicesCreated = 0;
    std::uint64_t voicesReleased = 0;
    std::uint64_t activeVoices = 0;
    std::uint64_t peakActiveVoices = 0;
    std::uint64_t readyVoices = 0;
    std::uint64_t scheduledVoices = 0;
    std::uint64_t playingVoices = 0;
    std::uint64_t pausedVoices = 0;
    std::uint64_t virtualizedVoices = 0;
    std::uint64_t stoppedVoices = 0;
    std::uint64_t finishedVoices = 0;
    std::uint64_t failedVoices = 0;
};
struct AudioResourceOwnershipStats {
    std::uint64_t nativeSoundsAcquired = 0;
    std::uint64_t nativeSoundsReleased = 0;
    std::uint64_t activeNativeSounds = 0;
    std::uint64_t peakActiveNativeSounds = 0;
    std::uint64_t shutdownReleasedSounds = 0;
};

struct AudioPlaybackMetadata {
    std::string title;
    std::string artist;
    std::string album;
    std::string albumArtist;
    std::string genre;
    std::string comment;
    std::string artworkUri;
    std::uint32_t year = 0;
    std::uint32_t trackNumber = 0;
    std::uint32_t trackCount = 0;
    std::uint32_t discNumber = 0;
    std::uint32_t discCount = 0;
    std::uint64_t durationMilliseconds = 0;
};
struct AudioPlaybackHistoryEntry {
    std::string sourcePath;
    AudioPlaybackMetadata metadata{};
    std::uint64_t positionFrames = 0; // Native audio-source frames, not engine-mix frames.
    std::uint64_t durationFrames = 0; // Native audio-source frames.
    std::uint32_t sampleRate = 0; // Native source sample rate for the two frame counters.
    std::uint64_t playCount = 0;
    bool completed = false;
};
struct AudioPlaybackError {
    AudioPlaybackErrorCode code = AudioPlaybackErrorCode::None;
    std::int32_t nativeResult = 0;
    std::string message;
    std::string sourcePath;
    [[nodiscard]] bool HasError() const noexcept { return code != AudioPlaybackErrorCode::None; }
};

enum class AudioPlaybackState : std::uint8_t { Ready, Scheduled, Playing, Paused, Virtualized, Stopped, Finished, Failed, Invalidated };
enum class AudioPlaybackRestorePolicy : std::uint8_t {
    ResumePreviouslyPlaying,
    RestoreAllPaused
};
struct AudioPlaybackOptions {
    // Uses miniaudio's resource-manager streaming decoder (background decode and bounded PCM buffering)
    // instead of pre-decoding the complete file. Applies to both spatial and non-spatial render paths.
    bool stream = false; bool looping = false; bool spatialized = false;
    std::string bus = "Master";
    float volume = 1.0f; float pitch = 1.0f;
    std::array<float, 3> position{0.0f, 0.0f, 0.0f};
    std::array<float, 3> direction{0.0f, 0.0f, -1.0f};
    std::array<float, 3> velocity{0.0f, 0.0f, 0.0f};
    float minDistance = 1.0f; float maxDistance = 100.0f;
    float dopplerFactor = 1.0f;
    // Normalized [0, 1], higher is more important; stealing requires a strict increase.
    float priority = 1.0f;
    float spatialBlend = -1.0f;
    // Optional absolute engine-clock frame. When set, PlayFile creates a real
    // scheduled voice and does not emit samples before this frame.
    std::optional<std::uint64_t> startAtEngineFrame;
    // Protected voices are never selected as voice-stealing victims.
    bool stealable = true;
    // Spatial voices beyond maxDistance are suspended while preserving their PCM cursor.
    bool virtualizable = true;
    // Optional concurrency identities; empty values do not participate in that scope.
    std::string concurrencySource;
    std::string concurrencyCategory;
    std::string concurrencyGroup;
    // Metadata supplied by the media/library layer and attached to this playback instance.
    AudioPlaybackMetadata metadata{};
};
enum class AudioVoiceEnvelopeStage : std::uint8_t { Off, Attack, Decay, Sustain, Release, Finished };
struct AudioVoiceEnvelopeConfig {
    float attackSeconds = 0.01f;
    float decaySeconds = 0.08f;
    float sustainLevel = 0.75f;
    float releaseSeconds = 0.2f;
    bool stopOnReleaseComplete = true;
};
struct AudioVoiceEnvelopeState {
    AudioVoiceEnvelopeStage stage = AudioVoiceEnvelopeStage::Off;
    float gain = 1.0f;
    float elapsedSeconds = 0.0f;
    bool active = false;
    std::uint64_t revision = 0;
};
struct AudioPlaybackStateSnapshot {
    std::string sourcePath;
    AudioPlaybackMetadata metadata{};
    AudioPlaybackState state = AudioPlaybackState::Stopped;
    std::uint64_t positionFrames = 0; // Native audio-source frame position.
    AudioPlaybackOptions options{};
    std::uint32_t listenerIndex = AudioClosestListenerIndex;
    AudioVoiceEnvelopeConfig envelopeConfig{};
    AudioVoiceEnvelopeState envelopeState{};
    float envelopeReleaseStartGain = 1.0f;
};
enum class AudioPlaybackEventType : std::uint8_t { Created, Started, Paused, Resumed, Scheduled, Finished, Stopped, Failed, Virtualized, Reactivated, Released };
struct AudioPlaybackEvent {
    std::uint64_t sequence = 0;
    std::uint64_t voiceId = 0;
    AudioPlaybackEventType type = AudioPlaybackEventType::Started;
    AudioPlaybackState playbackState = AudioPlaybackState::Ready;
    std::string sourcePath;
    std::uint64_t engineFrame = 0; // Engine-mix clock domain.
    std::uint32_t engineSampleRate = 0;
    std::uint64_t sourceFrame = 0; // Native audio-source clock domain.
    std::uint32_t sourceSampleRate = 0;
    AudioPlaybackError error{};
    AudioPlaybackMetadata metadata{};
};
struct AudioPlaybackEventStats {
    std::uint64_t emitted = 0;
    std::uint64_t drained = 0;
    std::uint64_t dropped = 0;
    std::uint64_t queued = 0;
    std::uint64_t peakQueued = 0;
};
using AudioPlaybackCallback = std::function<void(const AudioPlaybackEvent&)>;
using AudioPlaybackCallbackHandle = std::uint64_t;
struct AudioVoiceCallbackStats {
    std::uint64_t registrations = 0;
    std::uint64_t unregistrations = 0;
    std::uint64_t dispatchPasses = 0;
    std::uint64_t eventsDispatched = 0;
    std::uint64_t callbackInvocations = 0;
    std::uint64_t callbackFailures = 0;
    std::uint64_t activeCallbacks = 0;
};
struct AudioAutomationStats {
    std::uint64_t evaluationPasses = 0;
    std::uint64_t valuesApplied = 0;
    std::uint64_t failedApplications = 0;
    std::uint64_t lastEvaluatedFrame = 0;
    std::size_t trackCount = 0;
    std::size_t voiceTrackCount = 0;
    std::uint64_t voiceValuesApplied = 0;
};

struct AudioVoiceRoutingRule {
    std::string genre;
    std::string category;
    std::string source;
    std::string targetBus;
    std::int32_t priority = 0;
};
struct AudioVoiceRoutingStats {
    std::uint64_t rulesInstalled = 0;
    std::uint64_t voicesEvaluated = 0;
    std::uint64_t voicesRouted = 0;
    std::uint64_t voicesUnchanged = 0;
    std::uint64_t routingFailures = 0;
    std::uint64_t unmatchedVoices = 0;
};
struct AudioVoiceEnvelopeStats {
    std::uint64_t updatePasses = 0;
    std::uint64_t voicesEvaluated = 0;
    std::uint64_t stageTransitions = 0;
    std::uint64_t completedReleases = 0;
    std::uint64_t gainUpdates = 0;
    std::uint64_t stoppedVoices = 0;
};
struct AudioVoiceSpatialState {
    std::uint64_t voiceId = 0;
    std::uint64_t revision = 0;
    std::uint32_t listenerIndex = AudioClosestListenerIndex;
    AudioPlaybackState state = AudioPlaybackState::Ready;
    std::array<float, 3> position{};
    std::array<float, 3> direction{0.0f, 0.0f, -1.0f};
    std::array<float, 3> velocity{};
    std::array<float, 3> directionToListener{};
    std::array<float, 3> relativeVelocity{};
    float distanceToListener = 0.0f;
    float radialVelocity = 0.0f;
    float azimuthRadians = 0.0f;
    float elevationRadians = 0.0f;
    float spatialBlend = 0.0f;
    bool spatialized = false;
    bool virtualized = false;
    std::string acousticZone;
};
struct AudioVoiceSpatialManagerStats {
    std::uint64_t updatePasses = 0;
    std::uint64_t voicesEvaluated = 0;
    std::uint64_t changedStates = 0;
    std::uint64_t unchangedStates = 0;
    std::uint64_t spatialVoices = 0;
    std::uint64_t nonSpatialVoices = 0;
    std::uint64_t lastListenerRevision = 0;
    std::uint64_t pinnedListenerVoices = 0;
    std::uint64_t closestListenerVoices = 0;
    std::uint32_t listenerCount = 0;
};
struct AudioVoiceOwnershipStats {
    std::uint64_t ownershipChecks = 0;
    std::uint64_t acceptedOwnershipChecks = 0;
    std::uint64_t rejectedForeignOwnership = 0;
    std::uint64_t activeOwnedVoices = 0;
    std::uint64_t ownerEngineId = 0;
};
// Copies of a voice handle may be used concurrently. Voice operations serialize through
// the owning engine's state mutex. As with ordinary C++ objects, do not concurrently
// assign, move, or destroy the same handle object while another thread is invoking it.
class AudioVoice final {
public:
    // Immutable identity of the engine that created this voice; zero after invalidation.
    [[nodiscard]] std::uint64_t GetOwnerEngineId() const noexcept;
    // Stable generation token within the loaded audio runtime. Tokens are never reused;
    // invalid identity or identity-space exhaustion.
    [[nodiscard]] std::uint64_t GetId() const noexcept;
    AudioVoice() = default;
    [[nodiscard]] explicit operator bool() const noexcept;
    [[nodiscard]] bool IsPlaying() const noexcept;
    [[nodiscard]] bool IsPaused() const noexcept;
    // Explicitly stops and destroys native resources, releases reservations, and invalidates this handle.
    // Idempotent after the first successful release. The handle retains its immutable
    // shared state reference; invalidation is published under the engine mutex so concurrent
    // operations on this same handle object cannot race with a shared_ptr reset.
    [[nodiscard]] bool Release() noexcept;
    // Original decoded source format, retained independently of the live decoder.
    [[nodiscard]] bool GetSourceFormat(AudioFormatInfo& format) const noexcept;
    // Atomically snapshots the retained source format and current engine mix format.
    [[nodiscard]] bool GetFormatSnapshot(AudioVoiceFormatSnapshot& snapshot) const noexcept;
    [[nodiscard]] AudioPlaybackMetadata GetMetadata() const;
    [[nodiscard]] bool SetMetadata(const AudioPlaybackMetadata& metadata);
    // Reopens both playback paths and resumes from the last readable source frame.
    [[nodiscard]] bool RecoverDecoder() noexcept;
    [[nodiscard]] AudioPlaybackError GetLastErrorInfo() const;
    [[nodiscard]] AudioPlaybackState GetPlaybackState() const noexcept;
    [[nodiscard]] bool Play() noexcept;
    [[nodiscard]] bool Pause() noexcept;
    [[nodiscard]] bool Stop() noexcept;
    // Absolute engine-clock PCM frame positions; scheduling is sample-accurate.
    [[nodiscard]] bool ScheduleStartAtEngineFrame(std::uint64_t engineFrame) noexcept;
    [[nodiscard]] bool ScheduleStopAtEngineFrame(std::uint64_t engineFrame) noexcept;
    [[nodiscard]] bool SeekToPcmFrame(std::uint64_t frame) noexcept;
    [[nodiscard]] bool GetCursorInPcmFrames(std::uint64_t& frame) const noexcept;
    [[nodiscard]] bool GetSourceClockSnapshot(AudioSourceClockSnapshot& snapshot) const noexcept;
    [[nodiscard]] bool GetLengthInPcmFrames(std::uint64_t& frames) const noexcept;
    [[nodiscard]] bool SetVolume(float volume) noexcept;
    [[nodiscard]] float GetVolume() const noexcept;
    // Starts a per-instance ADSR envelope from silence.
    [[nodiscard]] bool StartEnvelope(const AudioVoiceEnvelopeConfig& config) noexcept;
    // Enters the release stage from the current envelope gain.
    [[nodiscard]] bool ReleaseEnvelope() noexcept;
    [[nodiscard]] bool GetEnvelopeState(AudioVoiceEnvelopeState& state) const noexcept;
    // Re-route both native spatial/non-spatial playback nodes to an existing mixer bus.
    // The previous route is restored if either native connection fails.
    [[nodiscard]] bool SetBus(const std::string& busName);
    [[nodiscard]] std::string GetBus() const;
    [[nodiscard]] bool SetPitch(float pitch) noexcept;
    [[nodiscard]] float GetPitch() const noexcept;
    [[nodiscard]] bool SetDopplerFactor(float factor) noexcept;
    [[nodiscard]] bool SetSpatialBlend(float blend) noexcept;
    [[nodiscard]] bool SetPriority(float priority) noexcept;
    [[nodiscard]] bool SetStealable(bool stealable) noexcept;
    [[nodiscard]] bool SetLooping(bool looping) noexcept;
    [[nodiscard]] bool GetLooping() const noexcept;
    // Loop points are source PCM frames (end-exclusive) and are applied by the native data source.
    [[nodiscard]] bool SetLoopRegionInPcmFrames(std::uint64_t beginFrame, std::uint64_t endFrame) noexcept;
    [[nodiscard]] bool GetLoopRegionInPcmFrames(std::uint64_t& beginFrame, std::uint64_t& endFrame) const noexcept;
    [[nodiscard]] bool ClearLoopRegion() noexcept;
    [[nodiscard]] bool SetPosition(const std::array<float, 3>& position) noexcept;
    [[nodiscard]] bool SetListenerIndex(std::uint32_t listenerIndex) noexcept;
    [[nodiscard]] std::uint32_t GetListenerIndex() const noexcept;
    [[nodiscard]] bool GetSpatialState(AudioVoiceSpatialState& state) const;
    [[nodiscard]] bool SetDirection(const std::array<float, 3>& direction) noexcept;
    [[nodiscard]] bool SetVelocity(const std::array<float, 3>& velocity) noexcept;
    [[nodiscard]] float GetAcousticOcclusionGain() const noexcept;
    [[nodiscard]] bool GetAcousticOcclusionState(AudioVoiceOcclusionState& state) const noexcept;
    [[nodiscard]] std::string GetAcousticZone() const;
private:
    friend class AudioEngine;
    explicit AudioVoice(std::shared_ptr<Detail::AudioVoiceState> state) noexcept : m_state(std::move(state)) {}
    std::shared_ptr<Detail::AudioVoiceState> m_state;
};
struct AudioVoicePrioritySchedulerStats {
    std::uint64_t requestsQueued = 0;
    std::uint64_t requestsDispatched = 0;
    std::uint64_t requestsDeferred = 0;
    std::uint64_t requestsRejected = 0;
    std::uint64_t requestsCancelled = 0;
    std::uint64_t queueFullRejections = 0;
    std::uint64_t peakQueued = 0;
    std::size_t pendingRequests = 0;
    std::uint64_t lastDispatchedRequestId = 0;
    float lastDispatchedPriority = 0.0f;
};
struct AudioVoicePriorityDispatch {
    std::uint64_t requestId = 0;
    AudioVoice voice;
};
// Engine control methods and Shutdown are synchronized and may run concurrently
// while this AudioEngine object remains alive. The wrapper object's destruction must
// be externally synchronized with all member calls, as required by C++ object lifetime.
// AudioVoice handles retain their own state, may outlive this wrapper, and are invalidated
// by Shutdown/destruction; they never extend the engine's operational lifetime.
class AudioEngine final {
public:
    AudioEngine();
    ~AudioEngine();
    AudioEngine(const AudioEngine&) = delete;
    AudioEngine& operator=(const AudioEngine&) = delete;
    AudioEngine(AudioEngine&&) = delete;
    AudioEngine& operator=(AudioEngine&&) = delete;
    [[nodiscard]] bool Initialize(const AudioEngineConfig& config = {});
    void Shutdown() noexcept;
    [[nodiscard]] bool IsInitialized() const noexcept;
    [[nodiscard]] std::uint32_t GetSampleRate() const noexcept;
    [[nodiscard]] std::uint32_t GetChannels() const noexcept;
    // Engine mix/output format. The engine graph mixes float PCM at this rate/channel count.
    [[nodiscard]] AudioFormatInfo GetOutputFormat() const noexcept;
    // Stable identity for this engine instance, including across shutdown/reinitialize.
    [[nodiscard]] std::uint64_t GetId() const noexcept;
    // Ownership is exclusive and immutable; foreign-engine handles are never adopted.
    [[nodiscard]] bool OwnsVoice(const AudioVoice& voice) const noexcept;
    [[nodiscard]] AudioVoiceOwnershipStats GetVoiceOwnershipStats() const noexcept;
    [[nodiscard]] std::uint64_t GetTimeInPcmFrames() const noexcept;
    [[nodiscard]] AudioEngineClockSnapshot GetClockSnapshot() const noexcept;
    [[nodiscard]] AudioVoice PlayFile(const std::filesystem::path& path, const AudioPlaybackOptions& options = {});
    // Playback history is persisted by the caller to an application-owned file.
    [[nodiscard]] bool RecordPlaybackHistory(const AudioVoice& voice);
    [[nodiscard]] std::vector<AudioPlaybackHistoryEntry> GetPlaybackHistory() const;
    [[nodiscard]] bool SavePlaybackHistory(const std::filesystem::path& file) const;
    [[nodiscard]] bool LoadPlaybackHistory(const std::filesystem::path& file);
    // Opens a source and seeks to its last recorded position when a matching entry exists.
    [[nodiscard]] AudioVoice ResumeFromHistory(const std::filesystem::path& path,
        const AudioPlaybackOptions& options = {});
    // Captures all live voices atomically from the engine's perspective.
    [[nodiscard]] bool SavePlaybackState(const std::filesystem::path& file) const;
    // Recreates voices from a state snapshot. RestoreAllPaused is the safe default.
    [[nodiscard]] std::vector<AudioVoice> RestorePlaybackState(const std::filesystem::path& file,
        AudioPlaybackRestorePolicy policy = AudioPlaybackRestorePolicy::RestoreAllPaused);
    // Resolves only a currently live voice. Released, stale, and foreign IDs return an empty handle.
    [[nodiscard]] AudioVoice FindVoiceById(std::uint64_t voiceId) const noexcept;
    // Queues a request for control-thread dispatch in descending priority order.
    // startAtEngineFrame remains an absolute not-before frame; future requests wait.
    [[nodiscard]] std::uint64_t QueueVoicePlayback(const std::filesystem::path& path,
        const AudioPlaybackOptions& options = {});
    [[nodiscard]] std::vector<AudioVoicePriorityDispatch> ProcessVoicePriorityQueue(std::size_t maxDispatches = 16);
    [[nodiscard]] bool CancelVoicePlaybackRequest(std::uint64_t requestId) noexcept;
    [[nodiscard]] AudioVoicePrioritySchedulerStats GetVoicePrioritySchedulerStats() const noexcept;
    // Preloads the next source and schedules it at the current source's exact end frame.
    [[nodiscard]] AudioVoice QueueGaplessNext(const AudioVoice& current, const std::filesystem::path& nextPath,
        const AudioPlaybackOptions& options = {});
    void StopAll() noexcept;
    // Multiple independent interruption causes are reference-counted as reason bits.
    // Audio resumes only after every active cause has been cleared.
    [[nodiscard]] bool SetInterruptionActive(AudioInterruptionReason reason, bool active) noexcept;
    // Host permission bridge: denial suspends retries; a later grant schedules endpoint recovery.
    [[nodiscard]] bool SetDeviceAccessGranted(bool granted) noexcept;
    [[nodiscard]] AudioInterruptionStats GetInterruptionStats() const noexcept;
    // Background monitor recreates the native output endpoint after stop, invalidation, or reroute.
    [[nodiscard]] AudioDeviceRecoveryStats GetDeviceRecoveryStats() const noexcept;
    [[nodiscard]] AudioBusId CreateBus(const AudioBusConfig& config);
    [[nodiscard]] std::vector<std::string> GetBusNames() const;
    [[nodiscard]] bool GetBusDspEffectConfig(const std::string& name, std::size_t index,
        AudioDspChain::EffectConfig& config) const noexcept;
    [[nodiscard]] bool SetBusVolume(const std::string& name, float volume) noexcept;
    [[nodiscard]] bool SetBusMuted(const std::string& name, bool muted) noexcept;
    [[nodiscard]] bool SetBusSolo(const std::string& name, bool solo) noexcept;
    [[nodiscard]] bool IsBusMuted(const std::string& name) const noexcept;
    [[nodiscard]] bool IsBusSolo(const std::string& name) const noexcept;
    [[nodiscard]] bool SetBusParent(const std::string& name, const std::string& parent) noexcept;
    [[nodiscard]] std::string GetBusParent(const std::string& name) const;
    [[nodiscard]] bool SetBusDspGain(const std::string& name, float gain) noexcept;
    // Asynchronous commands are accepted on control threads and applied by the
    // single Master DSP callback. Accepted means queued, not yet executed.
    [[nodiscard]] AudioBusCommandHandle GetBusCommandHandle(const std::string& name) const noexcept;
    [[nodiscard]] AudioCommandSubmissionResult SubmitBusDspGainCommand(
        AudioBusCommandHandle bus, float gain) noexcept;
    [[nodiscard]] AudioCommandSubmissionResult SubmitBusDspEnabledCommand(
        AudioBusCommandHandle bus, bool enabled) noexcept;
    [[nodiscard]] AudioCommandQueueStats GetCommandQueueStats() const noexcept;
    // Bounded MPSC queue: producers only publish POD commands; one control thread drains them.
    [[nodiscard]] AudioCommandSubmissionResult SubmitVoiceCommand(const AudioVoiceCommand& command) noexcept;
    [[nodiscard]] std::size_t ProcessVoiceCommandQueue(std::size_t maxCommands = 64);
    [[nodiscard]] AudioVoiceCommandQueueStats GetVoiceCommandQueueStats() const noexcept;
    [[nodiscard]] AudioVoiceStealingStats GetVoiceStealingStats() const noexcept;
    // Call after listener/voice transforms are updated; performs distance-based suspend/reactivate.
    [[nodiscard]] AudioVoiceVirtualizationStats UpdateVoiceVirtualization() noexcept;
    [[nodiscard]] AudioVoiceVirtualizationStats GetVoiceVirtualizationStats() const noexcept;
    // Refreshes cached per-voice spatial state against the current listener transform.
    [[nodiscard]] AudioVoiceSpatialManagerStats UpdateVoiceSpatialStates();
    [[nodiscard]] AudioVoiceSpatialManagerStats GetVoiceSpatialManagerStats() const noexcept;
    [[nodiscard]] std::vector<AudioVoiceSpatialState> GetVoiceSpatialStates() const;
    // Atomically installs/replaces the complete (scope,key) admission rule. Active
    // voices remain untouched; the new rule governs subsequent PlayFile admissions.
    [[nodiscard]] bool SetConcurrencyRule(const AudioConcurrencyRule& rule);
    // Removes only the admission constraint; active voices retain their identities and state.
    [[nodiscard]] bool RemoveConcurrencyRule(AudioConcurrencyScope scope, const std::string& key);
    [[nodiscard]] AudioConcurrencyStats GetConcurrencyStats() const noexcept;
    // Named groups are live control domains independent of buses and concurrency limits.
    // Settings persist for future voices assigned to the same concurrencyGroup name.
    [[nodiscard]] bool GetVoiceGroupStats(const std::string& name, AudioVoiceGroupStats& stats) const;
    [[nodiscard]] bool SetVoiceGroupVolume(const std::string& name, float volume);
    [[nodiscard]] bool SetVoiceGroupMuted(const std::string& name, bool muted);
    [[nodiscard]] std::size_t StopVoiceGroup(const std::string& name) noexcept;
    [[nodiscard]] bool SetVoiceRoutingRules(std::vector<AudioVoiceRoutingRule> rules);
    [[nodiscard]] AudioVoiceRoutingStats GetVoiceRoutingStats() const noexcept;
    // Installs or updates a live room-reflection and high-frequency damping stage on a bus.
    [[nodiscard]] bool SetBusAcousticEnvironment(const std::string& name, const AudioAcousticEnvironment& environment);
    [[nodiscard]] bool GetBusAcousticEnvironment(const std::string& name, AudioAcousticEnvironment& environment) const noexcept;
    [[nodiscard]] bool ResetBusAcousticEnvironment(const std::string& name);
    [[nodiscard]] bool SetAcousticGeometry(std::vector<AudioAcousticTriangle> triangles);
    [[nodiscard]] bool SetAcousticZones(std::vector<AudioAcousticZone> zones);
    // Re-evaluates geometry and zones, then exponentially smooths occlusion transmission.
    // Call from the scene/audio update loop with elapsed seconds for frame-rate independent transitions.
    [[nodiscard]] AudioAcousticStats UpdateVoiceAcoustics(float deltaSeconds = 1.0f / 60.0f) noexcept;
    [[nodiscard]] AudioAcousticStats GetAcousticStats() const noexcept;
    [[nodiscard]] bool AddBusDspEffect(const std::string& name, const AudioDspChain::EffectConfig& config, std::size_t& index);
    [[nodiscard]] bool SetBusDspEffect(const std::string& name, std::size_t index, const AudioDspChain::EffectConfig& config);
    [[nodiscard]] bool SetBusDspEffectEnabled(const std::string& name, std::size_t index, bool enabled);
    [[nodiscard]] bool RemoveBusDspEffect(const std::string& name, std::size_t index);
    [[nodiscard]] bool MoveBusDspEffect(const std::string& name, std::size_t from, std::size_t to);
    [[nodiscard]] std::size_t GetBusDspEffectCount(const std::string& name) const noexcept;
    [[nodiscard]] AudioDspChain::ProcessingStats GetBusDspProcessingStats(const std::string& name) const noexcept;
    [[nodiscard]] AudioDspRuntimeStats GetBusDspRuntimeStats(const std::string& name) const noexcept;
    // Scans post-DSP PCM blocks for click-like jumps, clipping, invalid samples and silence.
    [[nodiscard]] AudioQualityDiagnosticsStats GetBusQualityDiagnosticsStats(const std::string& name) const noexcept;
    [[nodiscard]] AudioStutterStats GetBusStutterStats(const std::string& name) const noexcept;
    [[nodiscard]] AudioStutterStats GetTimelineStutterStats() const noexcept;
    [[nodiscard]] bool ReadPcmFrames(float* output, std::uint64_t frameCount, std::uint64_t& framesRead) noexcept;
    // External timeline PCM source. Replacing/clearing waits for in-flight callbacks on the control thread.
    [[nodiscard]] bool SetTimelinePcmCallback(AudioPcmCallback callback, void* context) noexcept;
    // Bounded SPSC interleaved float PCM ring: one producer call stream and one
    // audio-callback consumer. Concurrent producer calls are rejected without waiting.
    // Returns true only when every requested frame was accepted; framesWritten reports partial writes.
    [[nodiscard]] bool WriteTimelinePcmFrames(const float* input, std::uint64_t frameCount,
        std::uint64_t& framesWritten) noexcept;
    [[nodiscard]] AudioPcmBufferStats GetTimelinePcmBufferStats() const noexcept;
    [[nodiscard]] bool ClearTimelinePcmBuffer() noexcept;
    // Returns UINT64_MAX after terminal clock exhaustion; use TryGet... to
    // distinguish exhaustion from a valid frame position without a sentinel.
    [[nodiscard]] std::uint64_t GetTimelineMixFramePosition() const noexcept;
    [[nodiscard]] bool TryGetTimelineMixFramePosition(std::uint64_t& framePosition) const noexcept;
    [[deprecated("Use GetTimelineMixFramePosition; this is not a device clock")]]
    [[nodiscard]] std::uint64_t GetTimelineDeviceFramePosition() const noexcept;
    [[nodiscard]] float GetBusVolume(const std::string& name) const noexcept;
    [[nodiscard]] bool AddDuckingRule(const AudioDuckingConfig& config, std::uint32_t& ruleId);
    [[nodiscard]] bool UpdateDucking(std::uint32_t ruleId, float sourceLevelDb, float deltaSeconds) noexcept;
    [[nodiscard]] bool SetMasterVolume(float volume) noexcept;
    [[nodiscard]] bool SetListener(const std::array<float, 3>& position,
        const std::array<float, 3>& direction, const std::array<float, 3>& worldUp) noexcept;
    // Supplies listener linear velocity for physically meaningful relative-motion Doppler.
    [[nodiscard]] bool SetListener(const std::array<float, 3>& position,
        const std::array<float, 3>& direction, const std::array<float, 3>& worldUp,
        const std::array<float, 3>& velocity) noexcept;
    [[nodiscard]] bool SetListener(std::uint32_t listenerIndex,
        const std::array<float, 3>& position, const std::array<float, 3>& direction,
        const std::array<float, 3>& worldUp, const std::array<float, 3>& velocity) noexcept;
    [[nodiscard]] std::uint32_t GetListenerCount() const noexcept;
    [[nodiscard]] std::string GetLastError() const;
    [[nodiscard]] AudioResourceOwnershipStats GetResourceOwnershipStats() const noexcept;
    // Lifetime counters plus a live snapshot of every registered voice state.
    [[nodiscard]] AudioVoiceLifecycleStats GetVoiceLifecycleStats() const noexcept;
    [[nodiscard]] AudioVoiceStateMachineStats GetVoiceStateMachineStats() const noexcept;
    [[nodiscard]] AudioVoicePoolStats GetVoicePoolStats() const noexcept;
    [[nodiscard]] AudioVoiceAllocationStats GetVoiceAllocationStats() const noexcept;
    // Exact accounting for engine-owned buffers plus admission reservations for
    // decoder resources whose internal allocations are not exposed by miniaudio.
    [[nodiscard]] AudioMemoryBudgetStats GetMemoryBudgetStats() const noexcept;
    // Snapshot of callback CPU cost, engine memory accounting and live voice states.
    [[nodiscard]] AudioPlaybackPerformanceProfile GetPlaybackPerformanceProfile() const noexcept;
    // Drains up to maxEvents in FIFO order. Events are produced by actual voice state transitions.
    [[nodiscard]] std::vector<AudioPlaybackEvent> DrainPlaybackEvents(std::size_t maxEvents = 256);
    [[nodiscard]] AudioPlaybackEventStats GetPlaybackEventStats() const noexcept;
    // Callbacks run only when DispatchPlaybackCallbacks is called, never on the audio thread.
    // Invocation uses a snapshot: unregister prevents future snapshots; an already-snapshotted
    // callback may complete once. Callbacks may safely register/unregister or call engine APIs.
    [[nodiscard]] AudioPlaybackCallbackHandle RegisterPlaybackCallback(AudioPlaybackCallback callback);
    [[nodiscard]] bool UnregisterPlaybackCallback(AudioPlaybackCallbackHandle handle) noexcept;
    [[nodiscard]] std::size_t DispatchPlaybackCallbacks(std::size_t maxEvents = 256);
    [[nodiscard]] AudioVoiceCallbackStats GetVoiceCallbackStats() const noexcept;
    // Installs frame-domain automation. AudioVoice targetId is the decimal GetId() of one live voice;
    // AudioSource targetId is an exact source path and applies to every live instance of that source.
    // DspEffect targetId is a bus name and effectIndex identifies the live effect slot.
    [[nodiscard]] bool SetPlaybackAutomationTracks(std::vector<AudioAutomationTrack> tracks);
    void ClearPlaybackAutomationTracks() noexcept;
    // Evaluate on the control/update thread using the same absolute PCM-frame domain as playback.
    [[nodiscard]] bool EvaluatePlaybackAutomation(std::uint64_t playbackFrame) noexcept;
    [[nodiscard]] AudioAutomationStats GetPlaybackAutomationStats() const noexcept;
    // Advance active per-voice ADSR envelopes using elapsed wall-clock seconds.
    [[nodiscard]] AudioVoiceEnvelopeStats UpdateVoiceEnvelopes(float deltaSeconds) noexcept;
    [[nodiscard]] AudioVoiceEnvelopeStats GetVoiceEnvelopeStats() const noexcept;
    [[nodiscard]] AudioPlaybackError GetLastErrorInfo() const;
private:
    std::shared_ptr<Detail::AudioEngineState> m_state;
};
}
