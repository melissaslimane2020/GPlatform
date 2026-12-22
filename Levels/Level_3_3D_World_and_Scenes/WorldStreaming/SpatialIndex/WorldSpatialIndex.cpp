#include "GPlatform/Scene/WorldSpatialIndex.hpp"

#include <algorithm>
#include <cmath>
#include <limits>
#include <stdexcept>

namespace GPlatform::Scene
{
    bool WorldSpatialBounds::IsValid() const noexcept
    {
        for (std::size_t axis = 0; axis < 3; ++axis)
            if (!std::isfinite(minimum[axis]) || !std::isfinite(maximum[axis]) ||
                minimum[axis] > maximum[axis]) return false;
        return true;
    }

    bool WorldSpatialBounds::Intersects(const WorldSpatialBounds& other) const noexcept
    {
        if (!IsValid() || !other.IsValid()) return false;
        for (std::size_t axis = 0; axis < 3; ++axis)
            if (maximum[axis] < other.minimum[axis] ||
                minimum[axis] > other.maximum[axis]) return false;
        return true;
    }

    WorldSpatialIndex::WorldSpatialIndex(WorldSpatialIndexConfig config)
        : m_config(config)
    {
        if (!std::isfinite(m_config.cellSize) || m_config.cellSize <= 0.0 ||
            m_config.maxCellsPerEntry == 0 || m_config.maxCellsPerQuery == 0)
            throw std::invalid_argument("World spatial index requires a finite positive cell size and non-zero cell limits.");
    }

    bool WorldSpatialIndex::ToCell(double x, double z, WorldSpatialCell& cell) const noexcept
    {
        if (!std::isfinite(x) || !std::isfinite(z)) return false;
        const double cx = std::floor(x / m_config.cellSize);
        const double cz = std::floor(z / m_config.cellSize);
        if (cx < static_cast<double>((std::numeric_limits<std::int32_t>::min)()) ||
            cx > static_cast<double>((std::numeric_limits<std::int32_t>::max)()) ||
            cz < static_cast<double>((std::numeric_limits<std::int32_t>::min)()) ||
            cz > static_cast<double>((std::numeric_limits<std::int32_t>::max)())) return false;
        cell = {static_cast<std::int32_t>(cx), static_cast<std::int32_t>(cz)};
        return true;
    }

    bool WorldSpatialIndex::BuildCells(const WorldSpatialBounds& bounds,
        std::vector<WorldSpatialCell>& cells, std::size_t maxCells) const
    {
        cells.clear();
        if (!bounds.IsValid()) return false;
        WorldSpatialCell minimum, maximum;
        const double expandedMaxX = std::nextafter(bounds.maximum[0],
            (std::numeric_limits<double>::infinity)());
        const double expandedMaxZ = std::nextafter(bounds.maximum[2],
            (std::numeric_limits<double>::infinity)());
        if (!ToCell(bounds.minimum[0], bounds.minimum[2], minimum) ||
            !ToCell(expandedMaxX, expandedMaxZ, maximum)) return false;
        const auto width = static_cast<std::uint64_t>(
            static_cast<std::int64_t>(maximum.x) - minimum.x + 1);
        const auto depth = static_cast<std::uint64_t>(
            static_cast<std::int64_t>(maximum.z) - minimum.z + 1);
        if (width == 0 || depth == 0 ||
            width > maxCells ||
            depth > maxCells ||
            width > maxCells / depth) return false;
        cells.reserve(static_cast<std::size_t>(width * depth));
        for (std::int64_t z = minimum.z; z <= maximum.z; ++z)
            for (std::int64_t x = minimum.x; x <= maximum.x; ++x)
                cells.push_back({static_cast<std::int32_t>(x), static_cast<std::int32_t>(z)});
        return true;
    }

    bool WorldSpatialIndex::Upsert(std::uint64_t id, WorldRegionKey region,
        const WorldSpatialBounds& bounds, std::string* error)
    {
        std::lock_guard<std::mutex> lock(m_mutex);
        std::vector<WorldSpatialCell> nextCells;
        if (!BuildCells(bounds, nextCells, m_config.maxCellsPerEntry))
            return Fail(error, "Spatial entry bounds are invalid, out of range, or exceed the cell-reference limit.");

        const bool existed = m_entries.find(id) != m_entries.end();
        RemoveFromCells(id);
        m_entries[id] = WorldSpatialEntry{id, region, bounds};
        m_entryCells[id] = nextCells;
        for (const WorldSpatialCell cell : nextCells) m_cells[cell].insert(id);
        if (existed) ++m_stats.updates;
        else ++m_stats.insertions;
        if (error) error->clear();
        return true;
    }

    void WorldSpatialIndex::RemoveFromCells(std::uint64_t id) noexcept
    {
        const auto found = m_entryCells.find(id);
        if (found == m_entryCells.end()) return;
        for (const WorldSpatialCell cell : found->second)
        {
            const auto bucket = m_cells.find(cell);
            if (bucket == m_cells.end()) continue;
            bucket->second.erase(id);
            if (bucket->second.empty()) m_cells.erase(bucket);
        }
        m_entryCells.erase(found);
    }

    bool WorldSpatialIndex::Remove(std::uint64_t id)
    {
        std::lock_guard<std::mutex> lock(m_mutex);
        const auto found = m_entries.find(id);
        if (found == m_entries.end()) return false;
        RemoveFromCells(id);
        m_entries.erase(found);
        ++m_stats.removals;
        return true;
    }

    void WorldSpatialIndex::Clear()
    {
        std::lock_guard<std::mutex> lock(m_mutex);
        m_entries.clear();
        m_cells.clear();
        m_entryCells.clear();
        m_stats = {};
    }

    std::vector<WorldSpatialEntry> WorldSpatialIndex::Query(
        const WorldSpatialBounds& bounds) const
    {
        std::lock_guard<std::mutex> lock(m_mutex);
        ++m_stats.queries;
        std::vector<WorldSpatialEntry> result;
        std::vector<WorldSpatialCell> cells;
        if (!bounds.IsValid())
        {
            // Invalid visibility bounds cannot safely exclude anything.
            ++m_stats.rejectedQueries;
            result.reserve(m_entries.size());
            for (const auto& [id, entry] : m_entries)
            {
                (void)id;
                result.push_back(entry);
            }
            return result;
        }
        if (!BuildCells(bounds, cells, m_config.maxCellsPerQuery))
        {
            // Huge/out-of-range queries use an exact linear fallback instead of
            // returning an empty candidate set and accidentally hiding the world.
            ++m_stats.rejectedQueries;
            for (const auto& [id, entry] : m_entries)
            {
                (void)id;
                if (entry.bounds.Intersects(bounds)) result.push_back(entry);
            }
            return result;
        }
        std::set<std::uint64_t> candidates;
        for (const WorldSpatialCell cell : cells)
        {
            const auto bucket = m_cells.find(cell);
            if (bucket != m_cells.end())
                candidates.insert(bucket->second.begin(), bucket->second.end());
        }
        result.reserve(candidates.size());
        for (const std::uint64_t id : candidates)
        {
            const auto found = m_entries.find(id);
            if (found != m_entries.end() && found->second.bounds.Intersects(bounds))
                result.push_back(found->second);
        }
        return result;
    }

    std::vector<WorldSpatialEntry> WorldSpatialIndex::QueryCell(WorldSpatialCell cell) const
    {
        std::lock_guard<std::mutex> lock(m_mutex);
        ++m_stats.queries;
        std::vector<WorldSpatialEntry> result;
        const auto bucket = m_cells.find(cell);
        if (bucket == m_cells.end()) return result;
        result.reserve(bucket->second.size());
        for (const std::uint64_t id : bucket->second)
        {
            const auto found = m_entries.find(id);
            if (found != m_entries.end()) result.push_back(found->second);
        }
        return result;
    }

    WorldSpatialIndexStats WorldSpatialIndex::Stats() const
    {
        std::lock_guard<std::mutex> lock(m_mutex);
        WorldSpatialIndexStats result = m_stats;
        result.entries = m_entries.size();
        result.occupiedCells = m_cells.size();
        for (const auto& [cell, ids] : m_cells)
        {
            (void)cell;
            result.cellReferences += ids.size();
        }
        return result;
    }

    bool WorldSpatialIndex::Validate(std::string* error) const
    {
        std::lock_guard<std::mutex> lock(m_mutex);
        if (m_entries.size() != m_entryCells.size())
            return Fail(error, "Spatial entry and cell-membership counts differ.");
        std::size_t references = 0;
        for (const auto& [id, entry] : m_entries)
        {
            if (entry.id != id || !entry.bounds.IsValid())
                return Fail(error, "Spatial entry identity or bounds invariant failed.");
            const auto cells = m_entryCells.find(id);
            if (cells == m_entryCells.end() || cells->second.empty())
                return Fail(error, "Spatial entry has no cell membership.");
            std::vector<WorldSpatialCell> expected;
            if (!BuildCells(entry.bounds, expected, m_config.maxCellsPerEntry) || expected != cells->second)
                return Fail(error, "Spatial entry cell coverage is stale.");
            for (const WorldSpatialCell cell : cells->second)
            {
                const auto bucket = m_cells.find(cell);
                if (bucket == m_cells.end() || bucket->second.count(id) == 0)
                    return Fail(error, "Spatial cell is missing an entry reference.");
                ++references;
            }
        }
        std::size_t indexedReferences = 0;
        for (const auto& [cell, ids] : m_cells)
        {
            (void)cell;
            for (const std::uint64_t id : ids)
            {
                ++indexedReferences;
                if (m_entries.find(id) == m_entries.end())
                    return Fail(error, "Spatial cell references an unknown entry.");
            }
        }
        if (references != indexedReferences)
            return Fail(error, "Spatial cell reference totals are inconsistent.");
        if (error) error->clear();
        return true;
    }

    bool WorldSpatialIndex::Fail(std::string* error, const char* message) const
    {
        if (error) *error = message;
        return false;
    }
}
