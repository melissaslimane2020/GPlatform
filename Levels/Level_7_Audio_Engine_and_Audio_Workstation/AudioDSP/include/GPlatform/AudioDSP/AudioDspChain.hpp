#pragma once
#include <algorithm>
#include <atomic>
#include <array>
#include <bit>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <limits>
#include <memory>

namespace GPlatform::Audio {

static_assert(sizeof(float) == sizeof(std::uint32_t) && std::numeric_limits<float>::is_iec559,
    "Audio PCM processing requires IEEE-754 binary32 float samples");

static_assert(std::atomic<std::uint64_t>::is_always_lock_free,
    "Audio DSP callback counters require lock-free 64-bit atomics");

// Fixed-capacity, allocation-free PCM effect chain. Samples are interleaved float PCM.
class AudioDspChain final {
public:
    static constexpr std::size_t MaxEffects = 8;
    static constexpr std::size_t MaxChannels = 8;
    static constexpr std::size_t ReverbBufferFrames = 8192;
    static constexpr std::size_t LimiterLookaheadFrames = 2048;
    static constexpr std::size_t TruePeakFilterTaps = 12;
    static constexpr std::uint32_t TruePeakFilterDelay = 6;

    enum class EffectType : std::uint8_t { ParametricEq, Reverb, Compressor, Limiter, LowPass, HighPass, LowShelf, HighShelf, Delay, Saturation, RoomReverb, GainRamp, StereoPan, Tremolo, BitCrusher };
    struct EffectConfig {
        EffectType type = EffectType::ParametricEq;
        bool enabled = true;
        float frequencyHz = 1000.0f; // EQ
        float gainDb = 0.0f;         // EQ
        float q = 0.707f;            // EQ
        float wet = 0.25f;           // Reverb
        float dry = 1.0f;            // Reverb
        float decaySeconds = 1.5f;   // Reverb
        float thresholdDb = -18.0f;  // Compressor
        float ratio = 4.0f;          // Compressor
        float kneeDb = 6.0f;
        float makeupGainDb = 0.0f;
        float attackSeconds = 0.01f; // Compressor
        float releaseSeconds = 0.1f; // Compressor
        float ceilingDb = -1.0f;     // Limiter
        float lookaheadSeconds = 0.005f; // Limiter
        float limiterReleaseSeconds = 0.05f;
        float delaySeconds = 0.1f;
        float feedback = 0.35f;
        float drive = 2.0f;
        float roomWidth = 0.8f;
        float gainStartDb = 0.0f;
        float gainEndDb = -12.0f;
        float rampSeconds = 0.01f;
        float pan = 0.0f;             // StereoPan: -1 left, +1 right
        float modulationRateHz = 5.0f; // Tremolo: 0.1..20 Hz
        float modulationDepth = 0.5f; // Tremolo: 0..1
        float bitDepth = 8.0f;        // BitCrusher: 2..16 bits
    };

    explicit AudioDspChain(std::uint32_t sampleRate = 48000, std::uint32_t channels = 2) noexcept
        : m_sampleRate(sampleRate), m_channels(channels) {
        s_chainsCreated.fetch_add(1, std::memory_order_relaxed);
    }
    ~AudioDspChain() noexcept {
        s_effectsDestroyed.fetch_add(m_count, std::memory_order_relaxed);
        s_chainsDestroyed.fetch_add(1, std::memory_order_relaxed);
    }

    [[nodiscard]] bool IsValid() const noexcept {
        return m_sampleRate >= 8000 && m_sampleRate <= 192000 && m_channels > 0 && m_channels <= MaxChannels;
    }
    struct LifetimeStats {
        std::uint64_t chainsCreated = 0, chainsDestroyed = 0;
        std::uint64_t effectsCreated = 0, effectsDestroyed = 0;
    };
    [[nodiscard]] static LifetimeStats GetLifetimeStats() noexcept {
        return {s_chainsCreated.load(std::memory_order_relaxed), s_chainsDestroyed.load(std::memory_order_relaxed),
            s_effectsCreated.load(std::memory_order_relaxed), s_effectsDestroyed.load(std::memory_order_relaxed)};
    }
    struct ProcessingStats {
        std::uint64_t processedFrames = 0, processedBuffers = 0;
        std::uint64_t nonFiniteSamplesDetected = 0, clippedSamplesDetected = 0;
        std::uint64_t truePeakOvershootsDetected = 0;
    };
    [[nodiscard]] ProcessingStats GetProcessingStats() const noexcept {
        return {m_processedFrames.load(std::memory_order_relaxed), m_processedBuffers.load(std::memory_order_relaxed),
            m_nonFiniteSamples.load(std::memory_order_relaxed), m_clippedSamples.load(std::memory_order_relaxed),
            m_truePeakOvershoots.load(std::memory_order_relaxed)};
    }
    [[nodiscard]] static float MeasureTruePeak(const float* interleavedSamples,
        std::size_t frameCount, std::size_t channels, std::size_t channel) noexcept {
        if (interleavedSamples == nullptr || channels == 0 || channel >= channels) return 0.0f;
        std::array<float, TruePeakFilterTaps> history{};
        std::size_t historyPosition = 0;
        float peak = 0.0f;
        for (std::size_t frame = 0; frame < frameCount; ++frame) {
            const float sample = interleavedSamples[frame * channels + channel];
            history[historyPosition] = std::isfinite(sample) ? sample : 0.0f;
            for (std::size_t phase = 0; phase < TruePeakCoefficients.size(); ++phase) {
                float interpolated = 0.0f;
                for (std::size_t tap = 0; tap < TruePeakFilterTaps; ++tap) {
                    const std::size_t index = (historyPosition + TruePeakFilterTaps - tap) % TruePeakFilterTaps;
                    interpolated += TruePeakCoefficients[phase][tap] * history[index];
                }
                peak = std::max(peak, std::abs(interpolated));
            }
            historyPosition = (historyPosition + 1) % TruePeakFilterTaps;
        }
        return peak;
    }
    [[nodiscard]] std::uint32_t ChannelCount() const noexcept { return m_channels; }
    [[nodiscard]] std::uint32_t SampleRate() const noexcept { return m_sampleRate; }
    [[nodiscard]] std::size_t EffectCount() const noexcept { return m_count; }
    [[nodiscard]] bool GetEffectConfig(std::size_t index, EffectConfig& config) const noexcept {
        if (index >= m_count || !m_slots[index]) return false;
        config = m_slots[index]->config;
        return true;
    }

    [[nodiscard]] bool AddEffect(const EffectConfig& config, std::size_t& index) noexcept {
        if (!IsValid() || m_count == MaxEffects || !Valid(config)) return false;
        try { auto slot = std::make_unique<Slot>(); slot->config = config; Reset(*slot);
            index = m_count; m_slots[m_count++] = std::move(slot);
            s_effectsCreated.fetch_add(1, std::memory_order_relaxed); return true;
        } catch (...) { return false; }
    }
    [[nodiscard]] bool SetEffect(std::size_t index, const EffectConfig& config) noexcept {
        if (index >= m_count || !Valid(config)) return false;
        m_slots[index]->config = config;
        Reset(*m_slots[index]);
        return true;
    }
    [[nodiscard]] bool SetEnabled(std::size_t index, bool enabled) noexcept {
        if (index >= m_count) return false;
        m_slots[index]->config.enabled = enabled; return true;
    }
    [[nodiscard]] bool RemoveEffect(std::size_t index) noexcept {
        if (index >= m_count) return false;
        for (std::size_t i = index + 1; i < m_count; ++i) m_slots[i - 1] = std::move(m_slots[i]);
        m_slots[--m_count].reset();
        s_effectsDestroyed.fetch_add(1, std::memory_order_relaxed); return true;
    }
    [[nodiscard]] bool MoveEffect(std::size_t from, std::size_t to) noexcept {
        if (from >= m_count || to >= m_count) return false;
        if (from == to) return true;
        auto moving = std::move(m_slots[from]);
        if (from < to) for (std::size_t i = from; i < to; ++i) m_slots[i] = std::move(m_slots[i + 1]);
        else for (std::size_t i = from; i > to; --i) m_slots[i] = std::move(m_slots[i - 1]);
        m_slots[to] = std::move(moving); return true;
    }

    // Standalone processing uses bounded stack scratch. Live bus nodes pass a
    // preassigned pool block so the callback never needs to acquire memory.
    void Process(float* samples, std::size_t frameCount) noexcept {
        Process(samples, frameCount, nullptr);
    }

    void ProcessFrame(float* frameSamples, float* scratch = nullptr) noexcept {
        if (!frameSamples || !IsValid()) return;

        // The no-effect path is a pure PCM boundary operation. Keep it entirely
        // in the integer domain so optimized floating-point code cannot quiet,
        // canonicalize, or otherwise alter NaN/Inf payloads before detection.
        // IEEE-754 binary32 exponent/magnitude checks also make clamping exact.
        if (m_count == 0) {
            std::uint64_t invalid = 0, clipped = 0;
            for (std::size_t ch = 0; ch < m_channels; ++ch) {
                std::uint32_t bits = 0;
                std::memcpy(&bits, frameSamples + ch, sizeof(bits));
                if ((bits & 0x7f800000u) == 0x7f800000u) {
                    bits = 0;
                    ++invalid;
                } else if ((bits & 0x7fffffffu) > 0x3f800000u) {
                    bits = (bits & 0x80000000u) | 0x3f800000u;
                    ++clipped;
                }
                // bits is now guaranteed to represent a finite value in
                // [-1, 1]. Commit the representation as bytes so optimized
                // floating-point code cannot rewrite the exact PCM bit pattern.
                std::memcpy(frameSamples + ch, &bits, sizeof(bits));
            }
            m_processedFrames.fetch_add(1, std::memory_order_relaxed);
            m_nonFiniteSamples.fetch_add(invalid, std::memory_order_relaxed);
            m_clippedSamples.fetch_add(clipped, std::memory_order_relaxed);
            return;
        }

        float localScratch[MaxChannels]{};
        float* work = scratch != nullptr ? scratch : localScratch;
        std::uint64_t invalid = 0, clipped = 0;

        // Treat PCM as an IEEE-754 bit pattern at the trust boundary. Do not
        // perform floating-point loads, comparisons, or arithmetic on NaN/Inf:
        // optimized builds may otherwise propagate exceptional values through
        // DSP code before they can be normalized.
        for (std::size_t ch = 0; ch < m_channels; ++ch) {
            std::uint32_t inputBits = 0;
            std::memcpy(&inputBits, frameSamples + ch, sizeof(inputBits));
            if ((inputBits & 0x7f800000u) == 0x7f800000u) {
                work[ch] = 0.0f;
                ++invalid;
            } else {
                work[ch] = std::bit_cast<float>(inputBits);
            }
        }

        for (std::size_t i = 0; i < m_count; ++i) {
            auto& slot = *m_slots[i];
            if (!slot.config.enabled) continue;
            switch (slot.config.type) {
            case EffectType::ParametricEq:
            case EffectType::LowPass:
            case EffectType::HighPass:
            case EffectType::LowShelf:
            case EffectType::HighShelf: ProcessEq(slot, work); break;
            case EffectType::Reverb: ProcessReverb(slot, work); break;
            case EffectType::Compressor: ProcessCompressor(slot, work); break;
            case EffectType::Limiter: ProcessLimiter(slot, work); break;
            case EffectType::Delay: ProcessDelay(slot, work); break;
            case EffectType::Saturation: ProcessSaturation(slot, work); break;
            case EffectType::RoomReverb: ProcessRoomReverb(slot, work); break;
            case EffectType::GainRamp: ProcessGainRamp(slot, work); break;
            case EffectType::StereoPan:
                if (m_channels >= 2) {
                    work[0] *= slot.panLeftGain;
                    work[1] *= slot.panRightGain;
                }
                break;
            case EffectType::Tremolo: {
                const float phase = 6.28318530718f * slot.config.modulationRateHz *
                    static_cast<float>(slot.modulationFrame++) / static_cast<float>(m_sampleRate);
                const float gain = 1.0f - slot.config.modulationDepth * 0.5f *
                    (1.0f - std::sin(phase));
                for (std::size_t ch = 0; ch < m_channels; ++ch) work[ch] *= gain;
                break;
            }
            case EffectType::BitCrusher: {
                const float levels = slot.bitCrusherLevels;
                for (std::size_t ch = 0; ch < m_channels; ++ch)
                    work[ch] = std::round(work[ch] * levels) / levels;
                break;
            }
            }

            // Effects can generate non-finite output even from finite input.
            // Inspect the representation before allowing it into the next stage.
            for (std::size_t ch = 0; ch < m_channels; ++ch) {
                const std::uint32_t outputBits = std::bit_cast<std::uint32_t>(work[ch]);
                if ((outputBits & 0x7f800000u) == 0x7f800000u) {
                    work[ch] = 0.0f;
                    ++invalid;
                }
            }
        }

        for (std::size_t ch = 0; ch < m_channels; ++ch) {
            const float bounded = std::clamp(work[ch], -1.0f, 1.0f);
            if (bounded != work[ch]) ++clipped;

            // Commit the final sample as bytes, keeping the PCM boundary
            // independent from floating-point aliasing or exceptional-value rules.
            const std::uint32_t outputBits = std::bit_cast<std::uint32_t>(bounded);
            std::memcpy(frameSamples + ch, &outputBits, sizeof(outputBits));
        }
        m_processedFrames.fetch_add(1, std::memory_order_relaxed);
        m_nonFiniteSamples.fetch_add(invalid, std::memory_order_relaxed);
        m_clippedSamples.fetch_add(clipped, std::memory_order_relaxed);
    }
    void Process(float* samples, std::size_t frameCount, float* scratch) noexcept {
        if (!samples || !IsValid()) return;
        for (std::size_t frame = 0; frame < frameCount; ++frame)
            ProcessFrame(samples + frame * m_channels, scratch);
        m_processedBuffers.fetch_add(1, std::memory_order_relaxed);
    }
    void RecordProcessedBuffer() noexcept { m_processedBuffers.fetch_add(1, std::memory_order_relaxed); }

private:
    struct Biquad { float b0=1, b1=0, b2=0, a1=0, a2=0, z1=0, z2=0; };
    struct Slot {
        EffectConfig config{};
        std::array<Biquad, MaxChannels> eq{};
        std::array<std::array<float, ReverbBufferFrames>, MaxChannels> reverb{};
        std::array<std::array<float, LimiterLookaheadFrames>, MaxChannels> limiter{};
        std::array<std::array<float, TruePeakFilterTaps>, MaxChannels> truePeakHistory{};
        std::size_t truePeakHistoryPos = 0;
        std::array<float, LimiterLookaheadFrames> limiterGains{};
        std::array<float, MaxChannels> envelope{};
        static constexpr std::size_t PeakQueueCapacity = LimiterLookaheadFrames + 1;
        std::array<float, PeakQueueCapacity> limiterPeaks{};
        std::array<std::uint64_t, PeakQueueCapacity> limiterPeakIndices{};
        std::uint64_t limiterPeakHead = 0, limiterPeakTail = 0, limiterFrameIndex = 0;
        float limiterGain = 1.0f, compressorAttack = 0.0f, compressorRelease = 0.0f;
        float reverbFeedback = 0.0f, limiterRelease = 0.0f;
        float limiterCeiling = 0.0f, saturationNormalization = 1.0f, compressorMakeupGain = 1.0f;
        std::size_t reverbDelay = 1, delayDelay = 1, limiterDelay = 0;
        float delayFeedback = 0.35f;
        float gainRampCurrent = 1.0f, gainRampTarget = 1.0f, gainRampStep = 0.0f;
        std::uint32_t gainRampRemaining = 0;
        std::array<std::array<std::size_t, 4>, MaxChannels> roomDelays{};
        std::size_t reverbPos = 0, limiterPos = 0;
        std::uint64_t modulationFrame = 0;
        float panLeftGain = 1.0f, panRightGain = 1.0f, bitCrusherLevels = 128.0f;
    };
public:
    // Each allocated effect owns a complete fixed-capacity state slot. This
    // includes its reverb delay lines, limiter look-ahead and peak-history rings.
    [[nodiscard]] static constexpr std::size_t EffectSlotMemoryBytes() noexcept {
        return sizeof(Slot);
    }
    [[nodiscard]] static constexpr std::size_t ReverbStateMemoryBytes() noexcept {
        return MaxChannels * ReverbBufferFrames * sizeof(float);
    }
private:
    static bool Finite(float x) noexcept { return std::isfinite(x); }
    bool Valid(const EffectConfig& c) const noexcept {
        if (!Finite(c.frequencyHz) || !Finite(c.gainDb) || !Finite(c.q) ||
            !Finite(c.wet) || !Finite(c.dry) || !Finite(c.decaySeconds) ||
            !Finite(c.thresholdDb) || !Finite(c.ratio) || !Finite(c.kneeDb) ||
            !Finite(c.makeupGainDb) || !Finite(c.attackSeconds) || !Finite(c.releaseSeconds) ||
            !Finite(c.ceilingDb) || !Finite(c.lookaheadSeconds) || !Finite(c.limiterReleaseSeconds) ||
            !Finite(c.delaySeconds) || !Finite(c.feedback) || !Finite(c.drive) || !Finite(c.roomWidth) ||
            !Finite(c.gainStartDb) || !Finite(c.gainEndDb) || !Finite(c.rampSeconds) ||
            !Finite(c.pan) || !Finite(c.modulationRateHz) || !Finite(c.modulationDepth) || !Finite(c.bitDepth)) return false;
        switch (c.type) {
        case EffectType::ParametricEq:
        case EffectType::LowPass:
        case EffectType::HighPass:
        case EffectType::LowShelf:
        case EffectType::HighShelf:
            return c.frequencyHz > 0 && c.frequencyHz < static_cast<float>(m_sampleRate)*0.49f &&
                c.q > 0.05f && c.q <= 20 && c.gainDb >= -24 && c.gainDb <= 24;
        case EffectType::Reverb:
            return c.wet >= 0 && c.wet <= 1 && c.dry >= 0 && c.dry <= 2 && c.decaySeconds >= 0.05f && c.decaySeconds <= 10;
        case EffectType::Compressor:
            return c.thresholdDb >= -60 && c.thresholdDb <= 0 && c.ratio >= 1 && c.ratio <= 40 &&
                c.kneeDb >= 0 && c.kneeDb <= 24 && c.makeupGainDb >= -24 && c.makeupGainDb <= 24 &&
                c.attackSeconds >= 0.0001f && c.attackSeconds <= 1 && c.releaseSeconds >= 0.001f && c.releaseSeconds <= 5;
        case EffectType::Delay:
            return c.delaySeconds >= 0.001f && c.delaySeconds <= static_cast<float>(ReverbBufferFrames-1)/static_cast<float>(m_sampleRate) &&
                c.feedback >= 0.0f && c.feedback <= 0.95f && c.wet >= 0.0f && c.wet <= 1.0f && c.dry >= 0.0f && c.dry <= 2.0f;
        case EffectType::Saturation:
            return c.drive >= 1.0f && c.drive <= 20.0f && c.wet >= 0.0f && c.wet <= 1.0f;
        case EffectType::RoomReverb:
            return c.wet >= 0.0f && c.wet <= 1.0f && c.dry >= 0.0f && c.dry <= 2.0f &&
                c.decaySeconds >= 0.05f && c.decaySeconds <= 10.0f && c.roomWidth >= 0.0f && c.roomWidth <= 1.0f;
        case EffectType::GainRamp:
            return c.gainStartDb >= -60.0f && c.gainStartDb <= 12.0f &&
                c.gainEndDb >= -60.0f && c.gainEndDb <= 12.0f &&
                c.rampSeconds >= 0.001f && c.rampSeconds <= 10.0f;
        case EffectType::StereoPan:
            return c.pan >= -1.0f && c.pan <= 1.0f;
        case EffectType::Tremolo:
            return c.modulationRateHz >= 0.1f && c.modulationRateHz <= 20.0f && c.modulationDepth >= 0.0f && c.modulationDepth <= 1.0f;
        case EffectType::BitCrusher:
            return c.bitDepth >= 2.0f && c.bitDepth <= 16.0f;
        case EffectType::Limiter:
            return c.ceilingDb <= 0 && c.ceilingDb >= -24 && c.lookaheadSeconds >= 0 &&
                c.lookaheadSeconds <= static_cast<float>(LimiterLookaheadFrames-1-TruePeakFilterDelay)/static_cast<float>(m_sampleRate) &&
                c.limiterReleaseSeconds >= 0.001f && c.limiterReleaseSeconds <= 5;
        }
        return false;
    }
    void Reset(Slot& s) noexcept {
        for (auto& b : s.eq) b = Biquad{};
        for (auto& e : s.envelope) e = 0.0f;
        for (auto& channel : s.reverb) channel.fill(0.0f);
        for (auto& channel : s.limiter) channel.fill(0.0f);
        for (auto& channel : s.truePeakHistory) channel.fill(0.0f);
        s.truePeakHistoryPos = 0;
        s.limiterGains.fill(1.0f);
        s.limiterPeaks.fill(0.0f);
        s.limiterPeakIndices.fill(0);
        s.limiterPeakHead = s.limiterPeakTail = s.limiterFrameIndex = 0;
        s.limiterGain = 1.0f;
        s.reverbPos = s.limiterPos = 0;
        s.modulationFrame = 0;
        const float panAngle=(s.config.pan+1.0f)*0.78539816339f;
        s.panLeftGain=std::cos(panAngle)*1.41421356237f;
        s.panRightGain=std::sin(panAngle)*1.41421356237f;
        s.bitCrusherLevels=std::pow(2.0f,s.config.bitDepth-1.0f);

        s.reverbDelay = 1;
        s.reverbFeedback = 0.0f;
        if (s.config.type == EffectType::Reverb) {
            s.reverbDelay = std::max<std::size_t>(1,
                std::min<std::size_t>(ReverbBufferFrames - 1,
                    static_cast<std::size_t>(m_sampleRate * 0.071f)));
            s.reverbFeedback = std::pow(0.001f,
                static_cast<float>(s.reverbDelay) /
                (s.config.decaySeconds * static_cast<float>(m_sampleRate)));
        }

        s.delayDelay = 1;
        s.delayFeedback = 0.0f;
        if (s.config.type == EffectType::Delay) {
            s.delayDelay = std::clamp<std::size_t>(
                static_cast<std::size_t>(s.config.delaySeconds * static_cast<float>(m_sampleRate)),
                1, ReverbBufferFrames - 1);
            s.delayFeedback = s.config.feedback;
        }

        s.saturationNormalization = 1.0f;
        if (s.config.type == EffectType::Saturation)
            s.saturationNormalization = std::tanh(s.config.drive);
        s.gainRampCurrent = s.gainRampTarget = 1.0f;
        s.gainRampStep = 0.0f;
        s.gainRampRemaining = 0;
        if (s.config.type == EffectType::GainRamp) {
            s.gainRampCurrent = std::pow(10.0f, s.config.gainStartDb / 20.0f);
            s.gainRampTarget = std::pow(10.0f, s.config.gainEndDb / 20.0f);
            s.gainRampRemaining = std::max<std::uint32_t>(1,
                static_cast<std::uint32_t>(s.config.rampSeconds * static_cast<float>(m_sampleRate)));
            s.gainRampStep = (s.gainRampTarget - s.gainRampCurrent) /
                static_cast<float>(s.gainRampRemaining);
        }

        s.limiterDelay = 0;
        s.limiterRelease = 0.0f;
        s.limiterCeiling = 0.0f;
        if (s.config.type == EffectType::Limiter) {
            s.limiterDelay = std::min<std::size_t>(LimiterLookaheadFrames - 1,
                static_cast<std::size_t>(s.config.lookaheadSeconds * static_cast<float>(m_sampleRate)) + TruePeakFilterDelay);
            s.limiterCeiling = std::pow(10.0f, s.config.ceilingDb / 20.0f);
            s.limiterRelease = std::exp(-1.0f /
                (s.config.limiterReleaseSeconds * static_cast<float>(m_sampleRate)));
        }

        s.compressorAttack = s.compressorRelease = 0.0f;
        s.compressorMakeupGain = 1.0f;
        if (s.config.type == EffectType::Compressor) {
            s.compressorAttack = std::exp(-1.0f /
                (s.config.attackSeconds * static_cast<float>(m_sampleRate)));
            s.compressorRelease = std::exp(-1.0f /
                (s.config.releaseSeconds * static_cast<float>(m_sampleRate)));
            s.compressorMakeupGain = std::pow(10.0f, s.config.makeupGainDb / 20.0f);
        }

        constexpr std::array<float, 4> roomDelaySeconds{0.019f, 0.023f, 0.029f, 0.037f};
        if (s.config.type == EffectType::RoomReverb) {
            float averageRoomDelay = 0.0f;
            for (std::size_t ch = 0; ch < m_channels; ++ch) {
                for (std::size_t tap = 0; tap < roomDelaySeconds.size(); ++tap) {
                    const float channelOffset = (ch & 1u) != 0 ? 0.0017f : 0.0f;
                    const float delay = (roomDelaySeconds[tap] + channelOffset) *
                        static_cast<float>(m_sampleRate);
                    s.roomDelays[ch][tap] = std::clamp<std::size_t>(
                        static_cast<std::size_t>(delay), 1, ReverbBufferFrames - 1);
                    averageRoomDelay += static_cast<float>(s.roomDelays[ch][tap]);
                }
            }
            averageRoomDelay /= static_cast<float>(m_channels * roomDelaySeconds.size());
            s.reverbFeedback = std::pow(0.001f,
                averageRoomDelay / (s.config.decaySeconds * static_cast<float>(m_sampleRate)));
        }

        const bool isEq = s.config.type == EffectType::ParametricEq ||
            s.config.type == EffectType::LowPass || s.config.type == EffectType::HighPass ||
            s.config.type == EffectType::LowShelf || s.config.type == EffectType::HighShelf;
        if (isEq) {
            const float w = 2.0f * 3.14159265358979323846f * s.config.frequencyHz /
                static_cast<float>(m_sampleRate);
            const float cs = std::cos(w), sn = std::sin(w);
            const float alpha = sn / (2.0f * s.config.q);
            const float A = std::pow(10.0f, s.config.gainDb / 40.0f);
            float b0 = 1.0f, b1 = 0.0f, b2 = 0.0f, a0 = 1.0f, a1 = 0.0f, a2 = 0.0f;
            switch (s.config.type) {
            case EffectType::ParametricEq:
                b0 = 1.0f + alpha * A; b1 = -2.0f * cs; b2 = 1.0f - alpha * A;
                a0 = 1.0f + alpha / A; a1 = -2.0f * cs; a2 = 1.0f - alpha / A;
                break;
            case EffectType::LowPass:
                b0 = (1.0f - cs) * 0.5f; b1 = 1.0f - cs; b2 = b0;
                a0 = 1.0f + alpha; a1 = -2.0f * cs; a2 = 1.0f - alpha;
                break;
            case EffectType::HighPass:
                b0 = (1.0f + cs) * 0.5f; b1 = -(1.0f + cs); b2 = b0;
                a0 = 1.0f + alpha; a1 = -2.0f * cs; a2 = 1.0f - alpha;
                break;
            case EffectType::LowShelf:
            case EffectType::HighShelf: {
                const float sa = sn * 0.5f * 1.41421356237f;
                const float beta = 2.0f * std::sqrt(A) * sa;
                if (s.config.type == EffectType::LowShelf) {
                    b0 = A * ((A + 1.0f) - (A - 1.0f) * cs + beta);
                    b1 = 2.0f * A * ((A - 1.0f) - (A + 1.0f) * cs);
                    b2 = A * ((A + 1.0f) - (A - 1.0f) * cs - beta);
                    a0 = (A + 1.0f) + (A - 1.0f) * cs + beta;
                    a1 = -2.0f * ((A - 1.0f) + (A + 1.0f) * cs);
                    a2 = (A + 1.0f) + (A - 1.0f) * cs - beta;
                } else {
                    b0 = A * ((A + 1.0f) + (A - 1.0f) * cs + beta);
                    b1 = -2.0f * A * ((A - 1.0f) + (A + 1.0f) * cs);
                    b2 = A * ((A + 1.0f) + (A - 1.0f) * cs - beta);
                    a0 = (A + 1.0f) - (A - 1.0f) * cs + beta;
                    a1 = 2.0f * ((A - 1.0f) - (A + 1.0f) * cs);
                    a2 = (A + 1.0f) - (A - 1.0f) * cs - beta;
                }
                break;
            }
            default: break;
            }
            for (auto& b : s.eq) {
                b.b0 = b0 / a0; b.b1 = b1 / a0; b.b2 = b2 / a0;
                b.a1 = a1 / a0; b.a2 = a2 / a0;
            }
        }
    }
    void ProcessEq(Slot& s, float* x) noexcept {
        for (std::size_t ch=0; ch<m_channels; ++ch) {
            auto& b=s.eq[ch];
            const float input=x[ch], y=b.b0*input+b.z1;
            const float nextZ1=b.b1*input-b.a1*y+b.z2;
            const float nextZ2=b.b2*input-b.a2*y;
            if(!std::isfinite(y) || !std::isfinite(nextZ1) || !std::isfinite(nextZ2)) {
                b.z1=0.0f; b.z2=0.0f; x[ch]=0.0f;
            } else {
                b.z1=std::abs(nextZ1)<1.0e-20f?0.0f:nextZ1;
                b.z2=std::abs(nextZ2)<1.0e-20f?0.0f:nextZ2;
                x[ch]=y;
            }
        }
    }
    void ProcessReverb(Slot& s, float* x) noexcept {
        for(std::size_t ch=0;ch<m_channels;++ch) {
            const float delayed=s.reverb[ch][s.reverbPos];
            float stored=x[ch]+delayed*s.reverbFeedback;
            float output=x[ch]*s.config.dry+delayed*s.config.wet;
            if(!std::isfinite(stored)) stored=0.0f;
            if(!std::isfinite(output)) output=0.0f;
            s.reverb[ch][s.reverbPos]=std::abs(stored)<1.0e-20f?0.0f:stored;
            x[ch]=output;
        }
        s.reverbPos=(s.reverbPos+1)%s.reverbDelay;
    }
    void ProcessDelay(Slot& s, float* x) noexcept {
        for (std::size_t ch = 0; ch < m_channels; ++ch) {
            const float delayed = s.reverb[ch][s.reverbPos];
            float stored = x[ch] + delayed * s.delayFeedback;
            float output = x[ch] * s.config.dry + delayed * s.config.wet;
            if (!std::isfinite(stored)) stored = 0.0f;
            if (!std::isfinite(output)) output = 0.0f;
            s.reverb[ch][s.reverbPos] = std::abs(stored) < 1.0e-20f ? 0.0f : stored;
            x[ch] = output;
        }
        s.reverbPos = (s.reverbPos + 1) % s.delayDelay;
    }
    void ProcessGainRamp(Slot& s, float* x) noexcept {
        const float gain = s.gainRampCurrent;
        for (std::size_t ch = 0; ch < m_channels; ++ch) x[ch] *= gain;
        if (s.gainRampRemaining != 0) {
            s.gainRampCurrent += s.gainRampStep;
            if (--s.gainRampRemaining == 0) s.gainRampCurrent = s.gainRampTarget;
        }
    }
    void ProcessRoomReverb(Slot& s, float* x) noexcept {
        std::array<float, MaxChannels> tapSums{};
        constexpr float tapWeight = 0.25f;
        for (std::size_t ch = 0; ch < m_channels; ++ch) {
            for (std::size_t tap = 0; tap < 4; ++tap) {
                const std::size_t delay = s.roomDelays[ch][tap];
                const std::size_t read = (s.reverbPos + ReverbBufferFrames - delay) % ReverbBufferFrames;
                tapSums[ch] += s.reverb[ch][read] * tapWeight;
            }
        }
        for (std::size_t ch = 0; ch < m_channels; ++ch) {
            const std::size_t pairedChannel = (ch ^ 1u) < m_channels ? (ch ^ 1u) : ch;
            const float cross = tapSums[pairedChannel];
            const float width = s.config.roomWidth * 0.25f;
            const float diffuse = tapSums[ch] * (1.0f - width) + cross * width;
            float stored = x[ch] + diffuse * s.reverbFeedback;
            float output = x[ch] * s.config.dry + diffuse * s.config.wet;
            if (!std::isfinite(stored)) stored = 0.0f;
            if (!std::isfinite(output)) output = 0.0f;
            s.reverb[ch][s.reverbPos] = std::abs(stored) < 1.0e-20f ? 0.0f : stored;
            x[ch] = output;
        }
        s.reverbPos = (s.reverbPos + 1) % ReverbBufferFrames;
    }
    void ProcessSaturation(Slot& s, float* x) noexcept {
        const float normalization = s.saturationNormalization;
        for (std::size_t ch = 0; ch < m_channels; ++ch) {
            const float shaped = std::tanh(x[ch] * s.config.drive) / normalization;
            x[ch] += (shaped - x[ch]) * s.config.wet;
        }
    }
    void ProcessCompressor(Slot& s, float* x) noexcept {
        float peak=0.0f; for(std::size_t ch=0;ch<m_channels;++ch) peak=std::max(peak,std::abs(x[ch]));
        float normalizedPower=0.0f;
        if(peak>0.0f) for(std::size_t ch=0;ch<m_channels;++ch) {
            const float normalized=x[ch]/peak; normalizedPower+=normalized*normalized;
        }
        const float level=peak*std::min(1.0f,std::sqrt(normalizedPower/static_cast<float>(m_channels)));
        const float coeff=level>s.envelope[0]?s.compressorAttack:s.compressorRelease;
        s.envelope[0]=coeff*s.envelope[0]+(1.0f-coeff)*level;
        if(!std::isfinite(s.envelope[0]) || std::abs(s.envelope[0])<1.0e-20f) s.envelope[0]=0.0f;
        const float detectorDb=20.0f*std::log10(std::max(s.envelope[0],1.0e-12f));
        const float over=detectorDb-s.config.thresholdDb, half=s.config.kneeDb*0.5f;
        float reductionDb=0.0f;
        if(s.config.kneeDb>0.0f && over>-half && over<half) {
            const float p=over+half; reductionDb=(1.0f/s.config.ratio-1.0f)*p*p/(2.0f*s.config.kneeDb);
        } else if(over>=half) reductionDb=(1.0f/s.config.ratio-1.0f)*over;
        float gain=std::pow(10.0f,reductionDb/20.0f)*s.compressorMakeupGain;
        if(!std::isfinite(gain)) gain=0.0f;
        for(std::size_t ch=0;ch<m_channels;++ch) x[ch]*=gain;
    }
    void ProcessLimiter(Slot& s, float* x) noexcept {
        const std::size_t delay = s.limiterDelay;
        const std::size_t ringSize = std::max<std::size_t>(1, delay);
        float delayed[MaxChannels]{};
        float peak = 0.0f;
        float samplePeak = 0.0f;
        for (std::size_t ch = 0; ch < m_channels; ++ch) {
            delayed[ch] = s.limiter[ch][s.limiterPos];
            s.limiter[ch][s.limiterPos] = x[ch];
            samplePeak = std::max(samplePeak, std::abs(x[ch]));
            s.truePeakHistory[ch][s.truePeakHistoryPos] = x[ch];
            for (std::size_t phase = 0; phase < TruePeakCoefficients.size(); ++phase) {
                float interpolated = 0.0f;
                for (std::size_t tap = 0; tap < TruePeakFilterTaps; ++tap) {
                    const std::size_t historyIndex =
                        (s.truePeakHistoryPos + TruePeakFilterTaps - tap) % TruePeakFilterTaps;
                    interpolated += TruePeakCoefficients[phase][tap] * s.truePeakHistory[ch][historyIndex];
                }
                peak = std::max(peak, std::abs(interpolated));
            }
        }
        if (peak > samplePeak + 1.0e-4f)
            m_truePeakOvershoots.fetch_add(1, std::memory_order_relaxed);
        s.truePeakHistoryPos = (s.truePeakHistoryPos + 1) % TruePeakFilterTaps;

        const std::uint64_t frame = s.limiterFrameIndex++;
        const std::uint64_t peakFrame = frame >= TruePeakFilterDelay ? frame - TruePeakFilterDelay : 0;
        const std::size_t cap = Slot::PeakQueueCapacity;
        // The monotonic peak deque is fixed-capacity. Bound both pruning
        // passes explicitly so malformed state can never create an unbounded
        // retry inside the real-time DSP callback.
        for (std::size_t attempt = 0; attempt < cap &&
            s.limiterPeakHead < s.limiterPeakTail &&
            s.limiterPeakIndices[s.limiterPeakHead % cap] + delay < frame; ++attempt) {
            ++s.limiterPeakHead;
        }
        for (std::size_t attempt = 0; attempt < cap &&
            s.limiterPeakHead < s.limiterPeakTail &&
            s.limiterPeaks[(s.limiterPeakTail - 1) % cap] <= peak; ++attempt) {
            --s.limiterPeakTail;
        }
        // Preserve the ring invariant even if stale/corrupt indices are ever
        // observed: discard one oldest peak rather than overwrite live storage.
        if (s.limiterPeakTail - s.limiterPeakHead >= cap) ++s.limiterPeakHead;
        s.limiterPeaks[s.limiterPeakTail % cap] = peak;
        s.limiterPeakIndices[s.limiterPeakTail % cap] = peakFrame;
        ++s.limiterPeakTail;
        const float maxPeak = s.limiterPeakHead < s.limiterPeakTail
            ? s.limiterPeaks[s.limiterPeakHead % cap] : 0.0f;
        const float ceiling = s.limiterCeiling;
        const float target = maxPeak > ceiling ? ceiling / maxPeak : 1.0f;
        if (target < s.limiterGain) s.limiterGain = target;
        else s.limiterGain = s.limiterRelease * s.limiterGain + (1.0f - s.limiterRelease) * target;
        for (std::size_t ch = 0; ch < m_channels; ++ch) x[ch] = delayed[ch] * s.limiterGain;
        s.limiterPos = (s.limiterPos + 1) % ringSize;
    }
    inline static constexpr std::array<std::array<float, TruePeakFilterTaps>, 4> TruePeakCoefficients{{
        {{ 0.001706276661f, 0.010968921389f, -0.019622181597f, 0.033150517977f, -0.059354052407f, 0.137111517367f, 0.970627666057f, -0.102132845826f, 0.047531992687f, -0.026569165143f, 0.014868982328f, -0.008287629494f }},
        {{ -0.029983690879f, 0.030109145653f, -0.053192823987f, 0.091581984695f, -0.171120311128f, 0.477982687241f, 0.801405093464f, -0.205871283402f, 0.104378371597f, -0.059841926985f, 0.033998243633f, -0.019445489901f }},
        {{ -0.019445489901f, 0.033998243633f, -0.059841926985f, 0.104378371597f, -0.205871283402f, 0.801405093464f, 0.477982687241f, -0.171120311128f, 0.091581984695f, -0.053192823987f, 0.030109145653f, -0.029983690879f }},
        {{ -0.008287629494f, 0.014868982328f, -0.026569165143f, 0.047531992687f, -0.102132845826f, 0.970627666057f, 0.137111517367f, -0.059354052407f, 0.033150517977f, -0.019622181597f, 0.010968921389f, 0.001706276661f }}
    }};
    inline static std::atomic<std::uint64_t> s_chainsCreated{0}, s_chainsDestroyed{0};
    inline static std::atomic<std::uint64_t> s_effectsCreated{0}, s_effectsDestroyed{0};
    std::uint32_t m_sampleRate=48000, m_channels=2;
    std::array<std::unique_ptr<Slot>, MaxEffects> m_slots{};
    std::size_t m_count=0;
    std::atomic<std::uint64_t> m_processedFrames{0}, m_processedBuffers{0};
    std::atomic<std::uint64_t> m_nonFiniteSamples{0}, m_clippedSamples{0}, m_truePeakOvershoots{0};
};

} // namespace GPlatform::Audio
