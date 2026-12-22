#pragma once
#include <GPlatform/Audio/AudioMixingGraph.hpp>
#include <array>
#include <atomic>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <span>
#include <utility>
namespace GPlatform::Audio {
struct AudioMixingSidechainBinding final {
    std::uint32_t target = AudioMixingGraph::InvalidBus;
    AudioMixingGraph::Sidechain settings{};
};
class PreparedAudioMixingGraph final {
public:
    [[nodiscard]] static std::unique_ptr<PreparedAudioMixingGraph> Create(
        std::span<const AudioMixingGraph::Bus> buses,
        std::span<const AudioMixingGraph::Send> sends,
        std::span<const AudioMixingSidechainBinding> sidechains = {}) noexcept {
        if (buses.empty() || buses.size() > AudioMixingGraph::MaxBuses ||
            sends.size() > AudioMixingGraph::MaxSends ||
            sidechains.size() > AudioMixingGraph::MaxBuses) return nullptr;
        try {
            auto graph = std::make_unique<AudioMixingGraph>();
            for (const auto& bus : buses) if (!graph->AddBus(bus)) return nullptr;
            for (const auto& send : sends) if (!graph->AddSend(send)) return nullptr;
            for (const auto& binding : sidechains)
                if (!graph->SetSidechain(binding.target, binding.settings)) return nullptr;
            if (!graph->Compile()) return nullptr;
            return std::unique_ptr<PreparedAudioMixingGraph>(
                new PreparedAudioMixingGraph(std::move(graph)));
        } catch (...) { return nullptr; }
    }
    PreparedAudioMixingGraph(const PreparedAudioMixingGraph&) = delete;
    PreparedAudioMixingGraph& operator=(const PreparedAudioMixingGraph&) = delete;
    PreparedAudioMixingGraph(PreparedAudioMixingGraph&&) = delete;
    PreparedAudioMixingGraph& operator=(PreparedAudioMixingGraph&&) = delete;
    [[nodiscard]] bool ProcessBlock(float* const* buffers, std::size_t count,
        std::size_t frames, std::uint32_t channels, std::uint32_t sampleRate,
        AudioPcmChannelLayout layout = AudioPcmChannelLayout::Stereo) noexcept {
        return m_graph->ProcessBlock(buffers, count, frames, channels, sampleRate, layout);
    }
    [[nodiscard]] bool GetMeter(std::uint32_t busId,
                                AudioMixingGraph::Meter& meter) const noexcept {
        return m_graph->GetMeter(busId, meter);
    }
private:
    friend class AudioMixingGraphExchange;
    explicit PreparedAudioMixingGraph(std::unique_ptr<AudioMixingGraph> graph) noexcept
        : m_graph(std::move(graph)) {}
    std::unique_ptr<AudioMixingGraph> m_graph;
};
static_assert(std::atomic<PreparedAudioMixingGraph*>::is_always_lock_free,
    "Audio mixing graph publication requires lock-free pointer atomics");
class AudioMixingGraphExchange final {
public:
    static constexpr std::size_t RetiredCapacity = 8;
    AudioMixingGraphExchange() noexcept = default;
    AudioMixingGraphExchange(const AudioMixingGraphExchange&) = delete;
    AudioMixingGraphExchange& operator=(const AudioMixingGraphExchange&) = delete;
    [[nodiscard]] bool Publish(std::unique_ptr<PreparedAudioMixingGraph>& graph) noexcept {
        if (!graph) return false;
        PreparedAudioMixingGraph* expected = nullptr;
        if (!m_pending.compare_exchange_strong(expected, graph.get(),
                std::memory_order_release, std::memory_order_relaxed)) return false;
        (void)graph.release();
        return true;
    }
    [[nodiscard]] bool ProcessBlock(float* const* buffers, std::size_t count,
        std::size_t frames, std::uint32_t channels, std::uint32_t sampleRate,
        AudioPcmChannelLayout layout = AudioPcmChannelLayout::Stereo) noexcept {
        TryAdoptAtBlockBoundary();
        return m_current != nullptr && m_current->ProcessBlock(
            buffers, count, frames, channels, sampleRate, layout);
    }
    [[nodiscard]] std::size_t CollectRetired() noexcept {
        std::size_t collected = 0;
        auto read = m_retiredRead.load(std::memory_order_relaxed);
        const auto write = m_retiredWrite.load(std::memory_order_acquire);
        while (read != write) {
            auto& slot = m_retired[static_cast<std::size_t>(read % RetiredCapacity)];
            delete slot;
            slot = nullptr;
            ++read;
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
    // Stop and quiesce the audio callback before destroying this exchange.
    ~AudioMixingGraphExchange() noexcept {
        delete m_pending.exchange(nullptr, std::memory_order_acq_rel);
        delete m_current;
        m_current = nullptr;
        (void)CollectRetired();
    }
private:
    [[nodiscard]] bool HasRetireCapacity() const noexcept {
        const auto write = m_retiredWrite.load(std::memory_order_relaxed);
        const auto read = m_retiredRead.load(std::memory_order_acquire);
        return write - read < RetiredCapacity;
    }
    void RetireFromCallback(PreparedAudioMixingGraph* graph) noexcept {
        const auto write = m_retiredWrite.load(std::memory_order_relaxed);
        m_retired[static_cast<std::size_t>(write % RetiredCapacity)] = graph;
        m_retiredWrite.store(write + 1, std::memory_order_release);
    }
    void TryAdoptAtBlockBoundary() noexcept {
        if (!HasRetireCapacity()) return;
        auto* incoming = m_pending.exchange(nullptr, std::memory_order_acq_rel);
        if (incoming == nullptr) return;
        if (m_current != nullptr) RetireFromCallback(m_current);
        m_current = incoming;
    }
    std::atomic<PreparedAudioMixingGraph*> m_pending{nullptr};
    PreparedAudioMixingGraph* m_current = nullptr; // callback-thread-owned
    std::array<PreparedAudioMixingGraph*, RetiredCapacity> m_retired{};
    alignas(64) std::atomic<std::uint64_t> m_retiredWrite{0};
    alignas(64) std::atomic<std::uint64_t> m_retiredRead{0};
};
} // namespace GPlatform::Audio
