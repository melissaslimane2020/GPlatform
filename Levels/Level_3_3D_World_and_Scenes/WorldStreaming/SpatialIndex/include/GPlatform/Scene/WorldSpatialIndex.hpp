#pragma once

#include "GPlatform/Scene/WorldRegionKey.hpp"

#include <array>
#include <cstddef>
#include <cstdint>
#include <map>
#include <mutex>
#include <set>
#include <string>
#include <vector>

namespace GPlatform::Scene
{
    // World-space AABB. The index partitions X/Z into cells and tests Y exactly,
    // matching the world's region-streaming model without sacrificing 3D bounds.
    struct WorldSpatialBounds
    {
        std::array<double, 3> minimum{0.0, 0.0, 0.0};
        std::array<double, 3> maximum{0.0, 0.0, 0.0};

        [[nodiscard]] bool IsValid() const noexcept;
        [[nodiscard]] bool Intersects(const WorldSpatialBounds& other) const noexcept;
    };

    struct WorldSpatialCell
    {
        std::int32_t x = 0;
        std::int32_t z = 0;

        friend bool operator==(const WorldSpatialCell&, const WorldSpatialCell&) = default;
        friend bool operator<(const WorldSpatialCell& a, const WorldSpatialCell& b) noexcept
        {
            return a.x < b.x || (a.x == b.x && a.z < b.z);
        }
    };

    struct WorldSpatialEntry
    {
        std::uint64_t id = 0;
        WorldRegionKey region{};
        WorldSpatialBounds bounds{};
    };

    struct WorldSpatialIndexConfig
    {
        double cellSize = 128.0;
        std::size_t maxCellsPerEntry = 4096;
        std::size_t maxCellsPerQuery = 65536;
    };

    struct WorldSpatialIndexStats
    {
        std::size_t entries = 0;
        std::size_t occupiedCells = 0;
        std::size_t cellReferences = 0;
        std::uint64_t insertions = 0;
        std::uint64_t updates = 0;
        std::uint64_t removals = 0;
        std::uint64_t queries = 0;
        std::uint64_t rejectedQueries = 0;
    };

    // CPU-only broad-phase index shared by Level 3 streaming and Level 5 visibility.
    // IDs are stable caller-owned keys; region identifies the streaming owner.
    class WorldSpatialIndex final
    {
    public:
        explicit WorldSpatialIndex(WorldSpatialIndexConfig config = {});

        WorldSpatialIndex(const WorldSpatialIndex&) = delete;
        WorldSpatialIndex& operator=(const WorldSpatialIndex&) = delete;

        [[nodiscard]] bool Upsert(std::uint64_t id, WorldRegionKey region,
            const WorldSpatialBounds& bounds, std::string* error = nullptr);
        [[nodiscard]] bool Remove(std::uint64_t id) noexcept;
        void Clear() noexcept;

        // Returns exact AABB intersections after cell-based broad-phase lookup.
        [[nodiscard]] std::vector<WorldSpatialEntry> Query(
            const WorldSpatialBounds& bounds) const;
        [[nodiscard]] std::vector<WorldSpatialEntry> QueryCell(WorldSpatialCell cell) const;

        [[nodiscard]] bool ToCell(double x, double z, WorldSpatialCell& cell) const noexcept;
        [[nodiscard]] WorldSpatialIndexStats Stats() const noexcept;
        [[nodiscard]] bool Validate(std::string* error = nullptr) const;
        [[nodiscard]] const WorldSpatialIndexConfig& Config() const noexcept { return m_config; }

    private:
        WorldSpatialIndexConfig m_config;
        mutable std::mutex m_mutex;
        std::map<std::uint64_t, WorldSpatialEntry> m_entries;
        std::map<WorldSpatialCell, std::set<std::uint64_t>> m_cells;
        std::map<std::uint64_t, std::vector<WorldSpatialCell>> m_entryCells;
        mutable WorldSpatialIndexStats m_stats;

        [[nodiscard]] bool BuildCells(const WorldSpatialBounds& bounds,
            std::vector<WorldSpatialCell>& cells, std::size_t maxCells) const;
        void RemoveFromCells(std::uint64_t id) noexcept;
        [[nodiscard]] bool Fail(std::string* error, const char* message) const;
    };
}
