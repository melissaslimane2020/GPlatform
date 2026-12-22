#include "GPlatform/Scene/WorldSpatialIndex.hpp"
#include "GPlatform/Scene/WorldStreamingSystem.hpp"

#include <cmath>
#include <cstdlib>
#include <iostream>
#include <limits>
#include <stdexcept>
#include <string>

using namespace GPlatform::Scene;

namespace
{
    void Require(bool condition, const char* message)
    {
        if (!condition) throw std::runtime_error(message);
    }

    WorldSpatialBounds Bounds(double minX, double minY, double minZ,
        double maxX, double maxY, double maxZ)
    {
        return {{minX, minY, minZ}, {maxX, maxY, maxZ}};
    }

    void TestCellCoverageAndExactThreeDimensionalQueries()
    {
        WorldSpatialIndex index({100.0, 128, 1024});
        std::string error;
        Require(index.Upsert(1, {0, 0}, Bounds(-10, 0, -10, 10, 20, 10), &error),
            "Could not insert negative-coordinate bounds.");
        Require(index.Upsert(2, {1, 0}, Bounds(100, 100, 0, 120, 120, 20), &error),
            "Could not insert adjacent region bounds.");

        const auto lowQuery = index.Query(Bounds(-5, 5, -5, 5, 15, 5));
        Require(lowQuery.size() == 1 && lowQuery.front().id == 1,
            "3D AABB query did not filter candidates on the Y axis.");
        const auto boundaryQuery = index.Query(Bounds(10, 20, 10, 100, 120, 20));
        Require(boundaryQuery.size() == 2,
            "Touching AABB boundaries were not treated consistently.");
        Require(index.Validate(&error), "Index invariants failed after insertion.");
    }

    void TestUpdateRemovalAndCellQueries()
    {
        WorldSpatialIndex index({64.0, 128, 1024});
        std::string error;
        Require(index.Upsert(7, {0, 0}, Bounds(1, 0, 1, 4, 5, 4), &error),
            "Initial insert failed.");
        WorldSpatialCell cell;
        Require(index.ToCell(2, 2, cell), "Valid world coordinate did not map to a cell.");
        Require(index.QueryCell(cell).size() == 1, "Cell query missed its entry.");
        Require(index.Upsert(7, {2, 3}, Bounds(130, 0, 194, 140, 5, 204), &error),
            "Entry update failed.");
        Require(index.Query(Bounds(0, 0, 0, 10, 10, 10)).empty(),
            "Updated entry remained in its previous cells.");
        Require(index.Query(Bounds(130, 0, 194, 140, 5, 204)).size() == 1,
            "Updated entry was not queryable at its new bounds.");
        Require(index.Remove(7) && !index.Remove(7), "Removal semantics are incorrect.");
        Require(index.Stats().entries == 0 && index.Validate(&error),
            "Removal left stale cell references.");
    }


    void TestStreamingPublishesAndRemovesResidentSpatialBounds()
    {
        WorldStreamingConfig config;
        config.regionSize = 100.0f;
        config.loadRadius = 0;
        config.unloadRadius = 0;
        WorldStreamingSystem streaming(
            [](WorldRegionKey key, World& payload, std::string&)
            {
                const EntityId id = payload.CreateEntity("indexed-region");
                TransformComponent transform;
                transform.position[0] = static_cast<float>(key.x * 100 + 1);
                transform.position[2] = static_cast<float>(key.z * 100 + 1);
                payload.AddComponent<TransformComponent>(id, transform);
                return true;
            },
            [](WorldRegionKey, const World&, std::string&) { return true; }, config);
        World world;
        const float origin[3]{0.0f, 0.0f, 0.0f};
        Require(streaming.Update(world, origin), "Streaming region request failed.");
        streaming.WaitForIo();
        Require(streaming.Update(world, origin), "Streaming region commit failed.");
        const auto visible = streaming.QueryResidentRegions(Bounds(10, -1, 10, 20, 1, 20));
        Require(visible.size() == 1 && visible.front() == WorldRegionKey{0, 0},
            "Resident region was not published to the shared spatial index.");
        std::string error;
        Require(streaming.SpatialIndex().Validate(&error),
            "Streaming spatial index invariants failed after load.");

        const float distant[3]{1000.0f, 0.0f, 1000.0f};
        Require(streaming.Update(world, distant), "Distant streaming update failed.");
        streaming.WaitForIo();
        Require(streaming.Update(world, distant), "Region save/unload completion failed.");
        Require(streaming.QueryResidentRegions(Bounds(10, -1, 10, 20, 1, 20)).empty(),
            "Unloaded region remained visible through the spatial index.");
        Require(streaming.SpatialIndex().Validate(&error),
            "Streaming spatial index retained stale cell membership after unload.");
    }

    void TestInvalidAndOversizedInputFailsClosed()
    {
        WorldSpatialIndex index({16.0, 4, 4});
        std::string error;
        Require(!index.Upsert(1, {}, Bounds(0, 0, 0, 100, 1, 100), &error),
            "Oversized entry was accepted.");
        Require(!index.Upsert(2, {}, Bounds(2, 0, 2, 1, 1, 1), &error),
            "Inverted bounds were accepted.");
        Require(index.Upsert(3, {}, Bounds(1, 0, 1, 2, 1, 2), &error),
            "Small fallback entry could not be inserted.");
        Require(index.Query(Bounds(0, 0, 0, 100, 1, 100)).size() == 1,
            "Oversized query did not use the exact linear fallback.");
        WorldSpatialBounds invalid;
        invalid.minimum[0] = std::numeric_limits<double>::quiet_NaN();
        Require(index.Query(invalid).size() == 1,
            "Invalid query did not fail open with all indexed candidates.");
        WorldSpatialCell cell;
        Require(!index.ToCell(std::numeric_limits<double>::infinity(), 0, cell),
            "Non-finite coordinates were accepted.");
        Require(index.Stats().rejectedQueries == 2 && index.Validate(&error),
            "Rejected query accounting or index invariants are incorrect.");
    }
}

int main()
{
    try
    {
        TestCellCoverageAndExactThreeDimensionalQueries();
        TestUpdateRemovalAndCellQueries();
        TestInvalidAndOversizedInputFailsClosed();
        TestStreamingPublishesAndRemovesResidentSpatialBounds();
        std::cout << "PASS world spatial index: cells, 3D bounds, updates, removals and limits\n";
        return EXIT_SUCCESS;
    }
    catch (const std::exception& error)
    {
        std::cerr << "FAIL world spatial index: " << error.what() << '\n';
        return EXIT_FAILURE;
    }
}
