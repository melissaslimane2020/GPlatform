#pragma once

#include "GPlatform/AudioDSP/AudioDspChain.hpp"

#include <array>
#include <atomic>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <span>
#include <utility>

namespace GPlatform::Audio {

// A prepared graph owns its mutable DSP runtime state but exposes no graph
// mutation API. Build it completely on a control thread, then publish it.
class PreparedAudioDspGraph final {
public:
    [[nodiscard]] static std::unique_ptr<PreparedAudioDspGraph> Create(
        std::uint32_t sampleRate, std::uint32_t channels,
        std::span<const AudioDspChain::EffectConfig> effects) noexcept {
        if (effects.size() > AudioDspChain::MaxEffects) return nullptr;
        try {
            auto chain = std::make_unique<AudioDspChain>(sampleRate, channels);
            if (!chain->IsValid()) return nullptr;
            for (const auto& effect : effects) {
                std::size_t ignored = 0;
                if (!chain->AddEffect(effect, ignored)) return nullptr;
            }
            return std::unique_ptr<PreparedAudioDspGraph>(
                new PreparedAudioDspGraph(std::move(chain), sampleRate, channels));
        } catch (...) {
            return nullptr;
        }
    }

    PreparedAudioDspGraph(const PreparedAudioDspGraph&) = delete;
    PreparedAudioDspGraph& operator=(const PreparedAudioDspGraph&) = delete;
    PreparedAudioDspGraph(PreparedAudioDspGraph&&) = delete;
    PreparedAudioDspGraph& operator=(PreparedAudioDspGraph&&) = delete;

    [[nodiscard]] std::uint32_t SampleRate() const noexcept { return m_sampleRate; }
    [[nodiscard]] std::uint32_t Channels() const noexcept { return m_channels; }
    [[nodiscard]] std::size_t EffectCount() const noexcept { return m_chain->EffectCount(); }

private:
    friend class AudioDspGraphExchange;
    explicit PreparedAudioDspGraph(std::unique_ptr<AudioDspChain> chain,
                                    std::uint32_t sampleRate, std::uint32_t channels) noexcept
        : m_chain(std::move(chain)), m_sampleRate(sampleRate), m_channels(channels) {}

    void ProcessFrame(float* frame, float* scratch) noexcept {
        m_chain->ProcessFrame(frame, scratch);
    }
    void RecordProcessedBuffer() noexcept { m_chain->RecordProcessedBuffer(); }

    std::unique_ptr<AudioDspChain> m_chain;
    const std::uint32_t m_sampleRate;
    const std::uint32_t m_channels;
};

static_assert(std::atomic<PreparedAudioDspGraph*>::is_always_lock_free,
    "DSP graph publication requires lock-free pointer atomics");

// Single audio-callback consumer and single control-thread producer.
// Publish() never waits: one pending graph is the entire publication backlog.
// The callback never allocates, frees, locks, or decrements shared ownership.
class AudioDspGraphExchange final {
public:
    static constexpr std::size_t RetiredCapacity = 8;
    static constexpr std::size_t CrossfadeFrames = 128;
    static constexpr std::size_t MaxChannels = AudioDspChain::MaxChannels;

    explicit AudioDspGraphExchange(std::uint32_t sampleRate = 48000,
                                   std::uint32_t channels = 2) noexcept
        : m_sampleRate(sampleRate), m_channels(channels) {}

    AudioDspGraphExchange(const AudioDspGraphExchange&) = delete;
    AudioDspGraphExchange& operator=(const AudioDspGraphExchange&) = delete;

    // Ownership transfers only on success. A false result leaves graph intact
    // for the caller to retry after the pending slot or retire queue drains.
    [[nodiscard]] bool Publish(
        std::unique_ptr<PreparedAudioDspGraph>& graph) noexcept {
        if (!graph || graph->SampleRate() != m_sampleRate ||
            graph->Channels() != m_channels) return false;
        PreparedAudioDspGraph* expected = nullptr;
        if (!m_pending.compare_exchange_strong(expected, graph.get(),
                std::memory_order_release, std::memory_order_relaxed)) return false;
        (void)graph.release();
        return true;
    }

    // Call exactly once per device callback. 'scratch' is optional and must
    // provide MaxChannels floats when non-null. Crossfade uses bounded stack
    // storage and a linear, 128-frame ramp to avoid a gain bump.
    void Process(float* interleaved, std::size_t frames,
                 float* scratch = nullptr) noexcept {
        if (interleaved == nullptr || m_channels == 0 || m_channels > MaxChannels)
            return;

        TryBeginTransition();
        if (m_current == nullptr) return;

        float oldFrame[MaxChannels]{};
        float newFrame[MaxChannels]{};
        for (std::size_t frame = 0; frame < frames; ++frame) {
            float* pcm = interleaved + frame * m_channels;
            if (m_next == nullptr) {
                m_current->ProcessFrame(pcm, scratch);
                continue;
            }

            for (std::size_t ch = 0; ch < m_channels; ++ch)
                oldFrame[ch] = newFrame[ch] = pcm[ch];

            m_current->ProcessFrame(oldFrame, nullptr);
            m_next->ProcessFrame(newFrame, nullptr);
            const float blend = static_cast<float>(m_fadePosition + 1) /
                                static_cast<float>(CrossfadeFrames);
            for (std::size_t ch = 0; ch < m_channels; ++ch)
                pcm[ch] = oldFrame[ch] * (1.0f - blend) + newFrame[ch] * blend;

            if (++m_fadePosition == CrossfadeFrames) {
                // Record the outgoing graph before publishing its pointer to
                // the retire queue, where the maintenance thread may delete it.
                m_current->RecordProcessedBuffer();
                // A slot was reserved before the transition began. The
                // callback is the sole producer, so this push cannot overflow.
                RetireFromCallback(m_current);
                m_current = m_next;
                m_next = nullptr;
                m_fadePosition = 0;
            }
        }

        m_current->RecordProcessedBuffer();
        if (m_next != nullptr) m_next->RecordProcessedBuffer();
    }

    // Control/maintenance thread only. Destruction happens here, never in
    // Process(). Returns the number of retired graphs destroyed.
    [[nodiscard]] std::size_t CollectRetired() noexcept {
        std::size_t collected = 0;
        std::uint64_t read = m_retiredRead.load(std::memory_order_relaxed);
        const std::uint64_t write = m_retiredWrite.load(std::memory_order_acquire);
        while (read != write) {
            PreparedAudioDspGraph* graph =
                m_retired[static_cast<std::size_t>(read % RetiredCapacity)];
            m_retired[static_cast<std::size_t>(read % RetiredCapacity)] = nullptr;
            ++read;
            delete graph;
            ++collected;
        }
        m_retiredRead.store(read, std::memory_order_release);
        return collected;
    }

    [[nodiscard]] bool HasPendingGraph() const noexcept {
        return m_pending.load(std::memory_order_acquire) != nullptr;
    }
    [[nodiscard]] std::size_t RetiredCount() const noexcept {
        const auto write = m_retiredWrite.load(std::memory_order_acquire);
        const auto read = m_retiredRead.load(std::memory_order_acquire);
        return static_cast<std::size_t>(write - read);
    }

    // Stop the audio callback before destruction. This drains all ownership
    // retained by the exchange on the calling (non-real-time) thread.
    ~AudioDspGraphExchange() noexcept {
        delete m_pending.exchange(nullptr, std::memory_order_acq_rel);
        delete m_next;
        delete m_current;
        (void)CollectRetired();
    }

private:
    void TryBeginTransition() noexcept {
        if (m_next != nullptr || !HasRetireCapacity()) return;
        PreparedAudioDspGraph* incoming =
            m_pending.exchange(nullptr, std::memory_order_acq_rel);
        if (incoming == nullptr) return;
        if (m_current == nullptr) {
            m_current = incoming;
            return;
        }
        m_next = incoming;
        m_fadePosition = 0;
    }

    [[nodiscard]] bool HasRetireCapacity() const noexcept {
        const auto write = m_retiredWrite.load(std::memory_order_relaxed);
        const auto read = m_retiredRead.load(std::memory_order_acquire);
        return write - read < RetiredCapacity;
    }

    void RetireFromCallback(PreparedAudioDspGraph* graph) noexcept {
        const auto write = m_retiredWrite.load(std::memory_order_relaxed);
        m_retired[static_cast<std::size_t>(write % RetiredCapacity)] = graph;
        m_retiredWrite.store(write + 1, std::memory_order_release);
    }

    const std::uint32_t m_sampleRate;
    const std::uint32_t m_channels;
    std::atomic<PreparedAudioDspGraph*> m_pending{nullptr};
    // The following pointers and fade counter are callback-thread-owned.
    PreparedAudioDspGraph* m_current = nullptr;
    PreparedAudioDspGraph* m_next = nullptr;
    std::size_t m_fadePosition = 0;

    std::array<PreparedAudioDspGraph*, RetiredCapacity> m_retired{};
    alignas(64) std::atomic<std::uint64_t> m_retiredWrite{0};
    alignas(64) std::atomic<std::uint64_t> m_retiredRead{0};
};

} // namespace GPlatform::Audio
