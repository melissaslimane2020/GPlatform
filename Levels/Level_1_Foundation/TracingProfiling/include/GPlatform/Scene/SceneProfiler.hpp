#pragma once

#include "GPlatform/Scene/Scene.hpp"
#include <algorithm>
#include <chrono>
#include <cstddef>
#include <cmath>
#include <cstdint>
#include <deque>
#include <map>
#include <mutex>
#include <numeric>
#include <string>
#include <typeindex>
#include <vector>

namespace GPlatform::Scene
{
    struct SceneProfileSample
    {
        std::string sceneId;
        std::uint64_t frameIndex = 0;
        double frameMilliseconds = 0.0;
        double averageFrameMilliseconds = 0.0;
        double p95FrameMilliseconds = 0.0;
        double framesPerSecond = 0.0;
        std::size_t entityCount = 0;
        std::size_t archetypeCount = 0;
        std::size_t componentTypeCount = 0;
        std::size_t modelReferenceCount = 0;
        std::size_t materialReferenceCount = 0;
        std::size_t textureReferenceCount = 0;
        std::size_t audioSourceCount = 0;
        std::uint64_t estimatedSceneOwnedCpuBytes = 0;
        std::uint64_t estimatedCpuBytes = 0; // compatibility alias for older scene tooling
        bool overBudget = false;
    };

    struct SceneProfileAlert
    {
        std::string sceneId;
        std::uint64_t frameIndex = 0;
        double measuredMilliseconds = 0.0;
        double budgetMilliseconds = 0.0;
    };

    struct SceneProfileSnapshot
    {
        SceneProfileSample latest{};
        std::vector<SceneProfileSample> history;
        std::vector<SceneProfileAlert> alerts;
        std::map<std::string, double> phaseLastMilliseconds;
        std::map<std::string, double> phaseAverageMilliseconds;
    };

    // Per-scene runtime profiler. It records measured frame/phase durations and
    // derives scene-owned ECS/resource estimates from the live World. GPU memory
    // is intentionally not guessed; renderer integrations must report it separately.
    class SceneProfiler final
    {
    public:
        explicit SceneProfiler(std::size_t historyCapacity = 240,
            double frameBudgetMilliseconds = 16.666667)
            : m_capacity((std::min)((std::max)(std::size_t{1}, historyCapacity), std::size_t{4096})),
              m_frameBudget((std::max)(0.1, frameBudgetMilliseconds)) { m_durationScratch.reserve(m_capacity); }

        void SetFrameBudget(double milliseconds) noexcept
        {
            if (!std::isfinite(milliseconds) || milliseconds <= 0.0) return;
            std::scoped_lock lock(m_mutex);
            m_frameBudget = milliseconds;
        }

        void RecordPhase(const std::string& sceneId, const std::string& phase,
            double milliseconds)
        {
            if (sceneId.empty() || phase.empty() || !std::isfinite(milliseconds) || milliseconds < 0.0) return;
            std::scoped_lock lock(m_mutex);
            auto& metric = m_phases[sceneId][phase];
            metric.first = milliseconds;
            ++metric.second.first;
            metric.second.second += milliseconds;
        }

        void RecordFrame(const Scene& scene, double frameMilliseconds)
        {
            if (scene.id.empty() || !std::isfinite(frameMilliseconds) || frameMilliseconds < 0.0) return;
            SceneProfileSample sample;
            sample.sceneId = scene.id;
            sample.frameMilliseconds = frameMilliseconds;
            sample.entityCount = scene.world.EntityCount();
            sample.archetypeCount = scene.world.ArchetypeCount();
            sample.componentTypeCount = scene.world.RegisteredComponentTypes().size();
            sample.estimatedCpuBytes = static_cast<std::uint64_t>(
                sample.entityCount * sizeof(Entity));

            for (const auto& entity : scene.world.GetEntities())
            {
                sample.estimatedCpuBytes += static_cast<std::uint64_t>(entity.name.capacity() + 1);
                if (const auto* model = scene.world.GetComponent<ModelComponent>(entity.id))
                    sample.estimatedCpuBytes += static_cast<std::uint64_t>(model->assetGuid.capacity() + 1);
                if (const auto* material = scene.world.GetComponent<MaterialComponent>(entity.id))
                    sample.estimatedCpuBytes += static_cast<std::uint64_t>(material->assetGuid.capacity() + 1);
                if (const auto* texture = scene.world.GetComponent<TextureComponent>(entity.id))
                    sample.estimatedCpuBytes += static_cast<std::uint64_t>(texture->assetGuid.capacity() + 1);
            }

            sample.modelReferenceCount = scene.world.ComponentCount<ModelComponent>();
            sample.materialReferenceCount = scene.world.ComponentCount<MaterialComponent>();
            sample.textureReferenceCount = scene.world.ComponentCount<TextureComponent>();
            for (const Entity& entity : scene.world.GetEntities())
            {
                const auto* audio = scene.world.GetComponent<AudioSourceComponent>(entity.id);
                if (!audio) continue;
                sample.audioSourceCount += audio->sources.size();
                sample.estimatedCpuBytes += sizeof(AudioSourceComponent) +
                    static_cast<std::uint64_t>(audio->sources.capacity() * sizeof(AudioSourceSettings));
                for (const auto& source : audio->sources)
                    sample.estimatedCpuBytes += static_cast<std::uint64_t>(
                        source.sourceId.capacity() + source.displayName.capacity() +
                        source.assetGuid.capacity() + source.bus.capacity() + 4);
            }
            sample.estimatedCpuBytes += static_cast<std::uint64_t>(
                (sample.modelReferenceCount * sizeof(ModelComponent)) +
                (sample.materialReferenceCount * sizeof(MaterialComponent)) +
                (sample.textureReferenceCount * sizeof(TextureComponent)));

            std::scoped_lock lock(m_mutex);
            sample.estimatedSceneOwnedCpuBytes = sample.estimatedCpuBytes;
            auto& history = m_history[scene.id];
            sample.frameIndex = history.empty() ? 1 : history.back().frameIndex + 1;
            sample.overBudget = frameMilliseconds > m_frameBudget;
            history.push_back(sample);
            while (history.size() > m_capacity) history.pop_front();

            m_durationScratch.clear();
            double durationMean = 0.0;
            std::size_t durationCount = 0;
            for (const auto& item : history)
            {
                m_durationScratch.push_back(item.frameMilliseconds);
                ++durationCount;
                durationMean += (item.frameMilliseconds - durationMean) / static_cast<double>(durationCount);
            }
            sample.averageFrameMilliseconds = durationMean;
            const auto p95 = static_cast<std::size_t>(std::ceil(0.95 * m_durationScratch.size())) - 1;
            auto percentile = m_durationScratch.begin() + static_cast<std::ptrdiff_t>(
                (std::min)(p95, m_durationScratch.size() - 1));
            std::nth_element(m_durationScratch.begin(), percentile, m_durationScratch.end());
            sample.p95FrameMilliseconds = *percentile;
            sample.framesPerSecond = frameMilliseconds > 0.0 ? 1000.0 / frameMilliseconds : 0.0;
            history.back() = sample;

            if (sample.overBudget)
            {
                m_alerts.push_back({scene.id, sample.frameIndex, frameMilliseconds, m_frameBudget});
                while (m_alerts.size() > m_capacity * 4) m_alerts.pop_front();
            }
        }

        [[nodiscard]] SceneProfileSnapshot Snapshot(const std::string& sceneId) const
        {
            std::scoped_lock lock(m_mutex);
            SceneProfileSnapshot result;
            const auto history = m_history.find(sceneId);
            if (history != m_history.end() && !history->second.empty())
            {
                result.latest = history->second.back();
                result.history.assign(history->second.begin(), history->second.end());
            }
            const auto phases = m_phases.find(sceneId);
            if (phases != m_phases.end())
                for (const auto& [name, metric] : phases->second)
                {
                    result.phaseLastMilliseconds[name] = metric.first;
                    result.phaseAverageMilliseconds[name] = metric.second.first
                        ? metric.second.second / static_cast<double>(metric.second.first) : 0.0;
                }
            for (const auto& alert : m_alerts)
                if (alert.sceneId == sceneId) result.alerts.push_back(alert);
            return result;
        }

        [[nodiscard]] std::vector<std::string> TrackedScenes() const
        {
            std::scoped_lock lock(m_mutex);
            std::vector<std::string> result;
            result.reserve(m_history.size());
            for (const auto& [id, history] : m_history)
                if (!history.empty()) result.push_back(id);
            return result;
        }

        void ForgetScene(const std::string& sceneId)
        {
            std::scoped_lock lock(m_mutex);
            m_history.erase(sceneId);
            m_phases.erase(sceneId);
            m_alerts.erase(std::remove_if(m_alerts.begin(), m_alerts.end(),
                [&](const SceneProfileAlert& alert) { return alert.sceneId == sceneId; }), m_alerts.end());
        }

    private:
        const std::size_t m_capacity;
        mutable std::mutex m_mutex;
        double m_frameBudget;
        std::map<std::string, std::deque<SceneProfileSample>> m_history;
        std::vector<double> m_durationScratch;
        struct PhaseMetric
        {
            double first = 0.0;
            std::pair<std::uint64_t, double> second{0, 0.0};
        };
        std::map<std::string, std::map<std::string, PhaseMetric>> m_phases;
        std::deque<SceneProfileAlert> m_alerts;
    };
}
