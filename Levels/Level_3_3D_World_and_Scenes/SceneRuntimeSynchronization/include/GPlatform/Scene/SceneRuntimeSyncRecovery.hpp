#pragma once

#include "GPlatform/Scene/SceneRuntimeSyncTypes.hpp"

#include <limits>

namespace GPlatform::Scene
{
    struct SceneRuntimeSyncRecoveryPlan
    {
        bool fullResynchronization = false;
        SceneRuntimeSyncRecoveryReason reason = SceneRuntimeSyncRecoveryReason::None;
        WorldChangeBatch changes;
    };

    // Keeps gap detection and full-resync cursor selection out of the dispatch
    // loop. A full sync always targets the World cursor observed for this frame.
    class SceneRuntimeSyncRecovery final
    {
    public:
        [[nodiscard]] static SceneRuntimeSyncRecoveryPlan Prepare(
            const World& world, std::uint64_t consumerCursor, bool initialized,
            std::uint64_t consumerGeneration, std::uint64_t sceneGeneration,
            std::uint64_t consumerWorldId,
            std::size_t maxRecords = (std::numeric_limits<std::size_t>::max)())
        {
            SceneRuntimeSyncRecoveryPlan plan;
            if (!initialized)
            {
                plan.fullResynchronization = true;
                plan.reason = SceneRuntimeSyncRecoveryReason::InitialRegistration;
            }
            else if (consumerGeneration != sceneGeneration)
            {
                plan.fullResynchronization = true;
                plan.reason = SceneRuntimeSyncRecoveryReason::SceneGenerationChanged;
            }
            else if (consumerWorldId != world.GetWorldId())
            {
                plan.fullResynchronization = true;
                plan.reason = SceneRuntimeSyncRecoveryReason::WorldIdentityChanged;
            }
            else
            {
                plan.changes = world.ReadChangesSince(consumerCursor, maxRecords);
                if (!plan.changes.complete)
                {
                    plan.fullResynchronization = true;
                    plan.reason = SceneRuntimeSyncRecoveryReason::JournalGap;
                }
            }

            if (plan.fullResynchronization)
            {
                plan.changes.changes.clear();
                plan.changes.complete = true;
                plan.changes.nextCursor = world.GetChangeCursor();
            }
            return plan;
        }
    };
}
