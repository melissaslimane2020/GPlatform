#include "GPlatform/Project/LODCooking/LODCooker.hpp"

#include <nlohmann/json.hpp>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <exception>
#include <limits>
#include <string>
#include <unordered_map>
#include <unordered_set>
#include <utility>

namespace GPlatform::Project::LODCooking
{
namespace
{
    using Json = nlohmann::json;

    void SetError(std::string* error, std::string message)
    {
        if (error) *error = std::move(message);
    }

    bool Finite(float value) { return std::isfinite(value); }

    bool Finite3(const std::array<float, 3>& value)
    {
        return Finite(value[0]) && Finite(value[1]) && Finite(value[2]);
    }

    std::array<float, 3> Normalize(const std::array<double, 3>& value,
                                   const std::array<float, 3>& fallback)
    {
        const double length = std::sqrt(value[0] * value[0] +
                                         value[1] * value[1] +
                                         value[2] * value[2]);
        if (!std::isfinite(length) || length <= 1.0e-20) return fallback;
        return {static_cast<float>(value[0] / length),
                static_cast<float>(value[1] / length),
                static_cast<float>(value[2] / length)};
    }

    std::array<float, 3> Position(const AssetImport::CIRVertex& vertex)
    {
        return {vertex.position.x, vertex.position.y, vertex.position.z};
    }

    std::array<float, 3> Normal(const AssetImport::CIRVertex& vertex)
    {
        return {vertex.normal.x, vertex.normal.y, vertex.normal.z};
    }

    std::array<float, 3> Tangent(const AssetImport::CIRVertex& vertex)
    {
        return {vertex.tangent.x, vertex.tangent.y, vertex.tangent.z};
    }

    double DistanceSquared(const std::array<float, 3>& a,
                           const std::array<float, 3>& b)
    {
        const double x = static_cast<double>(a[0]) - b[0];
        const double y = static_cast<double>(a[1]) - b[1];
        const double z = static_cast<double>(a[2]) - b[2];
        return x * x + y * y + z * z;
    }

    template <typename T>
    void AppendKey(std::string& key, const T& value)
    {
        key.append(reinterpret_cast<const char*>(&value), sizeof(T));
    }

    std::string MakeClusterKey(const AssetImport::CIRVertex& vertex,
                               double cellSize, double meshDiagonal)
    {
        const double coordinates[] = {vertex.position.x, vertex.position.y, vertex.position.z};
        std::int64_t cell[3]{};
        for (std::size_t axis = 0; axis < 3; ++axis)
        {
            const long double scaled = std::floor(
                static_cast<long double>(coordinates[axis]) / static_cast<long double>(cellSize));
            const long double bounded = std::clamp(scaled,
                static_cast<long double>(std::numeric_limits<std::int64_t>::min()) + 2.0L,
                static_cast<long double>(std::numeric_limits<std::int64_t>::max()) - 2.0L);
            cell[axis] = static_cast<std::int64_t>(bounded);
        }

        std::string key;
        key.reserve(3 * sizeof(std::int64_t) + 2 * sizeof(std::int64_t));
        for (const auto coordinate : cell) AppendKey(key, coordinate);
        // Quantize continuous UV variation at the same normalized scale as the
        // spatial cell. Large discontinuities (UV islands) remain separate.
        const double uvCell = std::max(cellSize / meshDiagonal, 1.0e-6);
        for (const auto uv : vertex.uv0)
        {
            const long double scaledUv = std::floor(
                static_cast<long double>(uv) / static_cast<long double>(uvCell));
            const auto uvCellIndex = static_cast<std::int64_t>(std::clamp(scaledUv,
                static_cast<long double>(std::numeric_limits<std::int64_t>::min()) + 2.0L,
                static_cast<long double>(std::numeric_limits<std::int64_t>::max()) - 2.0L));
            AppendKey(key, uvCellIndex);
        }
        return key;
    }

    bool ValidateSource(const AssetImport::CIRMesh& mesh, std::string* error)
    {
        if (mesh.name.empty() || mesh.name.find('\\0') != std::string::npos)
        {
            SetError(error, "LOD source mesh must have a non-empty, NUL-free name.");
            return false;
        }
        if (mesh.vertices.size() < 3 || mesh.indices.size() < 3 ||
            mesh.indices.size() % 3 != 0)
        {
            SetError(error, "LOD source mesh must contain vertices and a non-empty triangle index list.");
            return false;
        }
        if (mesh.vertices.size() > std::numeric_limits<std::uint32_t>::max() ||
            mesh.indices.size() > std::numeric_limits<std::uint32_t>::max())
        {
            SetError(error, "LOD source mesh exceeds the artifact's 32-bit index/count limits.");
            return false;
        }
        for (const auto index : mesh.indices)
        {
            if (index >= mesh.vertices.size())
            {
                SetError(error, "LOD source mesh contains an out-of-range vertex index.");
                return false;
            }
        }
        for (const auto& vertex : mesh.vertices)
        {
            if (!Finite3(Position(vertex)) || !Finite3(Normal(vertex)) ||
                !Finite3(Tangent(vertex)) || !Finite(vertex.uv0[0]) ||
                !Finite(vertex.uv0[1]))
            {
                SetError(error, "LOD source mesh contains a non-finite vertex attribute.");
                return false;
            }
            double weightSum = 0.0;
            for (std::size_t slot = 0; slot < 4; ++slot)
            {
                const float weight = vertex.weights[slot];
                if (!Finite(weight) || weight < 0.0f)
                {
                    SetError(error, "LOD source skin weights must be finite and non-negative.");
                    return false;
                }
                if (weight > 0.0f && vertex.joints[slot] >= mesh.bones.size())
                {
                    SetError(error, "LOD source skin weight references a missing bone.");
                    return false;
                }
                weightSum += weight;
            }
            if (weightSum > 0.0 && std::abs(weightSum - 1.0) > 1.0e-3)
            {
                SetError(error, "LOD source skin weights must sum to one within 1e-3.");
                return false;
            }
        }
        for (const auto& morph : mesh.morphTargets)
        {
            const auto validChannel = [&mesh](const auto& channel)
            {
                return channel.empty() || channel.size() == mesh.vertices.size();
            };
            if (!Finite(morph.initialWeight) ||
                !validChannel(morph.positionDeltas) ||
                !validChannel(morph.normalDeltas) ||
                !validChannel(morph.tangentDeltas))
            {
                SetError(error, "LOD source morph target has a non-finite weight or a channel with an invalid vertex count.");
                return false;
            }
            for (const auto* channel : {&morph.positionDeltas, &morph.normalDeltas, &morph.tangentDeltas})
                for (const auto& delta : *channel)
                    if (!Finite(delta.x) || !Finite(delta.y) || !Finite(delta.z))
                    {
                        SetError(error, "LOD source morph target contains a non-finite delta.");
                        return false;
                    }
        }
        return true;
    }

    void ComputeBounds(LODMeshLevel& level)
    {
        const auto& first = level.vertices.front().position;
        level.bounds.minimum = first;
        level.bounds.maximum = first;
        for (const auto& vertex : level.vertices)
            for (std::size_t axis = 0; axis < 3; ++axis)
            {
                level.bounds.minimum[axis] = std::min(level.bounds.minimum[axis], vertex.position[axis]);
                level.bounds.maximum[axis] = std::max(level.bounds.maximum[axis], vertex.position[axis]);
            }
    }

    LODMeshLevel MakeSourceLevel(const AssetImport::CIRMesh& mesh)
    {
        LODMeshLevel level;
        level.level = 0;
        level.screenCoverageThreshold = 1.0f;
        level.targetTriangleRatio = 1.0f;
        level.actualTriangleRatio = 1.0f;
        level.sourceVertexCount = static_cast<std::uint32_t>(mesh.vertices.size());
        level.sourceTriangleCount = static_cast<std::uint32_t>(mesh.indices.size() / 3);
        level.indices = mesh.indices;
        level.vertices.reserve(mesh.vertices.size());
        for (const auto& source : mesh.vertices)
        {
            LODVertex vertex;
            vertex.position = Position(source);
            vertex.normal = Normal(source);
            vertex.tangent = Tangent(source);
            vertex.uv0 = source.uv0;
            vertex.joints = source.joints;
            vertex.weights = source.weights;
            level.vertices.push_back(vertex);
        }
        for (const auto& source : mesh.morphTargets)
        {
            LODMorphTarget target;
            target.name = source.name;
            target.initialWeight = source.initialWeight;
            const auto copy = [](const auto& input, auto& output)
            {
                output.reserve(input.size());
                for (const auto& value : input) output.push_back({value.x, value.y, value.z});
            };
            copy(source.positionDeltas, target.positionDeltas);
            copy(source.normalDeltas, target.normalDeltas);
            copy(source.tangentDeltas, target.tangentDeltas);
            level.morphTargets.push_back(std::move(target));
        }
        ComputeBounds(level);
        return level;
    }

    bool Simplify(const AssetImport::CIRMesh& mesh, const LODCookTier& tier,
                  std::uint32_t levelIndex, std::uint32_t maxAttempts,
                  LODMeshLevel& output, std::string* error)
    {
        const auto sourceBounds = [&mesh]()
        {
            LODBounds bounds;
            const auto first = Position(mesh.vertices.front());
            bounds.minimum = first;
            bounds.maximum = first;
            for (const auto& v : mesh.vertices)
            {
                const auto p = Position(v);
                for (std::size_t axis = 0; axis < 3; ++axis)
                {
                    bounds.minimum[axis] = std::min(bounds.minimum[axis], p[axis]);
                    bounds.maximum[axis] = std::max(bounds.maximum[axis], p[axis]);
                }
            }
            return bounds;
        }();
        const double dx = static_cast<double>(sourceBounds.maximum[0]) - sourceBounds.minimum[0];
        const double dy = static_cast<double>(sourceBounds.maximum[1]) - sourceBounds.minimum[1];
        const double dz = static_cast<double>(sourceBounds.maximum[2]) - sourceBounds.minimum[2];
        const double diagonal = std::sqrt(dx * dx + dy * dy + dz * dz);
        if (!std::isfinite(diagonal) || diagonal <= 1.0e-20)
        {
            SetError(error, "LOD source mesh has zero or invalid spatial extent.");
            return false;
        }

        const std::size_t sourceTriangles = mesh.indices.size() / 3;
        const std::size_t targetTriangles = std::max<std::size_t>(1,
            static_cast<std::size_t>(std::floor(static_cast<double>(sourceTriangles) *
                                                tier.targetTriangleRatio)));
        double cellSize = diagonal * 1.0e-6;
        LODMeshLevel best;

        for (std::uint32_t attempt = 0; attempt < maxAttempts; ++attempt, cellSize *= 1.6)
        {
            std::unordered_map<std::string, std::uint32_t> clusterLookup;
            std::vector<std::uint32_t> remap(mesh.vertices.size());
            std::vector<std::array<double, 3>> positionSums;
            std::vector<std::array<double, 3>> normalSums;
            std::vector<std::array<double, 3>> tangentSums;
            std::vector<std::array<double, 2>> uvSums;
            std::vector<std::size_t> representativeIndices;
            std::vector<std::unordered_map<std::uint32_t, double>> influenceSums;
            std::vector<std::uint32_t> clusterCounts;
            std::vector<std::vector<std::array<double, 3>>> morphPositionSums(mesh.morphTargets.size());
            std::vector<std::vector<std::array<double, 3>>> morphNormalSums(mesh.morphTargets.size());
            std::vector<std::vector<std::array<double, 3>>> morphTangentSums(mesh.morphTargets.size());

            for (std::size_t i = 0; i < mesh.vertices.size(); ++i)
            {
                const auto key = MakeClusterKey(mesh.vertices[i], cellSize, diagonal);
                const auto found = clusterLookup.find(key);
                std::uint32_t cluster = 0;
                if (found == clusterLookup.end())
                {
                    cluster = static_cast<std::uint32_t>(positionSums.size());
                    clusterLookup.emplace(key, cluster);
                    positionSums.push_back({});
                    normalSums.push_back({});
                    tangentSums.push_back({});
                    uvSums.push_back({});
                    representativeIndices.push_back(i);
                    influenceSums.emplace_back();
                    clusterCounts.push_back(0);
                    for (std::size_t m = 0; m < mesh.morphTargets.size(); ++m)
                    {
                        morphPositionSums[m].push_back({});
                        morphNormalSums[m].push_back({});
                        morphTangentSums[m].push_back({});
                    }
                }
                else cluster = found->second;

                remap[i] = cluster;
                const auto p = Position(mesh.vertices[i]);
                const auto n = Normal(mesh.vertices[i]);
                const auto t = Tangent(mesh.vertices[i]);
                for (std::size_t axis = 0; axis < 3; ++axis)
                {
                    positionSums[cluster][axis] += p[axis];
                    normalSums[cluster][axis] += n[axis];
                    tangentSums[cluster][axis] += t[axis];
                }
                uvSums[cluster][0] += mesh.vertices[i].uv0[0];
                uvSums[cluster][1] += mesh.vertices[i].uv0[1];
                for (std::size_t slot = 0; slot < 4; ++slot)
                    if (mesh.vertices[i].weights[slot] > 0.0f)
                        influenceSums[cluster][mesh.vertices[i].joints[slot]] +=
                            mesh.vertices[i].weights[slot];
                ++clusterCounts[cluster];
                for (std::size_t m = 0; m < mesh.morphTargets.size(); ++m)
                {
                    const auto add = [i, cluster](const auto& input, auto& sums)
                    {
                        if (input.empty()) return;
                        const auto& d = input[i];
                        sums[cluster][0] += d.x;
                        sums[cluster][1] += d.y;
                        sums[cluster][2] += d.z;
                    };
                    add(mesh.morphTargets[m].positionDeltas, morphPositionSums[m]);
                    add(mesh.morphTargets[m].normalDeltas, morphNormalSums[m]);
                    add(mesh.morphTargets[m].tangentDeltas, morphTangentSums[m]);
                }
            }

            LODMeshLevel candidate;
            candidate.level = levelIndex;
            candidate.screenCoverageThreshold = tier.screenCoverageThreshold;
            candidate.targetTriangleRatio = tier.targetTriangleRatio;
            candidate.sourceVertexCount = static_cast<std::uint32_t>(mesh.vertices.size());
            candidate.sourceTriangleCount = static_cast<std::uint32_t>(sourceTriangles);
            candidate.clusterCellSize = static_cast<float>(cellSize);
            candidate.vertices.resize(positionSums.size());
            for (std::size_t c = 0; c < positionSums.size(); ++c)
            {
                const double count = clusterCounts[c];
                LODVertex vertex;
                for (std::size_t axis = 0; axis < 3; ++axis)
                    vertex.position[axis] = static_cast<float>(positionSums[c][axis] / count);
                const auto& representative = mesh.vertices[representativeIndices[c]];
                vertex.normal = Normalize(normalSums[c], Normal(representative));
                vertex.tangent = Normalize(tangentSums[c], Tangent(representative));
                vertex.uv0 = {static_cast<float>(uvSums[c][0] / count),
                              static_cast<float>(uvSums[c][1] / count)};
                std::vector<std::pair<std::uint32_t, double>> influences(
                    influenceSums[c].begin(), influenceSums[c].end());
                std::sort(influences.begin(), influences.end(),
                    [](const auto& left, const auto& right)
                    {
                        if (left.second != right.second) return left.second > right.second;
                        return left.first < right.first;
                    });
                const std::size_t influenceCount = std::min<std::size_t>(4, influences.size());
                double totalWeight = 0.0;
                for (std::size_t slot = 0; slot < influenceCount; ++slot)
                    totalWeight += influences[slot].second;
                for (std::size_t slot = 0; slot < influenceCount && totalWeight > 0.0; ++slot)
                {
                    vertex.joints[slot] = influences[slot].first;
                    vertex.weights[slot] = static_cast<float>(influences[slot].second / totalWeight);
                }
                candidate.vertices[c] = vertex;
            }

            for (std::size_t m = 0; m < mesh.morphTargets.size(); ++m)
            {
                LODMorphTarget target;
                target.name = mesh.morphTargets[m].name;
                target.initialWeight = mesh.morphTargets[m].initialWeight;
                const auto emit = [&clusterCounts](const auto& source, const auto& sums, auto& destination)
                {
                    if (source.empty()) return;
                    destination.reserve(sums.size());
                    for (std::size_t c = 0; c < sums.size(); ++c)
                    {
                        const double count = clusterCounts[c];
                        destination.push_back({static_cast<float>(sums[c][0] / count),
                                                static_cast<float>(sums[c][1] / count),
                                                static_cast<float>(sums[c][2] / count)});
                    }
                };
                emit(mesh.morphTargets[m].positionDeltas, morphPositionSums[m], target.positionDeltas);
                emit(mesh.morphTargets[m].normalDeltas, morphNormalSums[m], target.normalDeltas);
                emit(mesh.morphTargets[m].tangentDeltas, morphTangentSums[m], target.tangentDeltas);
                candidate.morphTargets.push_back(std::move(target));
            }

            std::unordered_set<std::string> seenTriangles;
            candidate.indices.reserve(mesh.indices.size());
            for (std::size_t triangle = 0; triangle < mesh.indices.size(); triangle += 3)
            {
                std::array<std::uint32_t, 3> tri{
                    remap[mesh.indices[triangle]],
                    remap[mesh.indices[triangle + 1]],
                    remap[mesh.indices[triangle + 2]]};
                if (tri[0] == tri[1] || tri[1] == tri[2] || tri[0] == tri[2]) continue;
                const auto& a = candidate.vertices[tri[0]].position;
                const auto& b = candidate.vertices[tri[1]].position;
                const auto& c = candidate.vertices[tri[2]].position;
                const double abx = static_cast<double>(b[0]) - a[0];
                const double aby = static_cast<double>(b[1]) - a[1];
                const double abz = static_cast<double>(b[2]) - a[2];
                const double acx = static_cast<double>(c[0]) - a[0];
                const double acy = static_cast<double>(c[1]) - a[1];
                const double acz = static_cast<double>(c[2]) - a[2];
                const double cx = aby * acz - abz * acy;
                const double cy = abz * acx - abx * acz;
                const double cz = abx * acy - aby * acx;
                if (cx * cx + cy * cy + cz * cz <= 1.0e-24) continue;

                auto canonical = tri;
                std::sort(canonical.begin(), canonical.end());
                std::string key;
                for (const auto index : canonical) AppendKey(key, index);
                if (!seenTriangles.insert(std::move(key)).second) continue;
                candidate.indices.insert(candidate.indices.end(), tri.begin(), tri.end());
            }

            if (candidate.indices.empty()) continue;
            candidate.actualTriangleRatio =
                static_cast<float>(static_cast<double>(candidate.indices.size() / 3) /
                                   static_cast<double>(sourceTriangles));
            double squaredErrorSum = 0.0;
            double maxErrorSquared = 0.0;
            for (std::size_t i = 0; i < mesh.vertices.size(); ++i)
            {
                const auto sourcePosition = Position(mesh.vertices[i]);
                const auto& cookedPosition = candidate.vertices[remap[i]].position;
                const double errorSquared = DistanceSquared(sourcePosition, cookedPosition);
                squaredErrorSum += errorSquared;
                maxErrorSquared = std::max(maxErrorSquared, errorSquared);
            }
            candidate.maxVertexDisplacement = static_cast<float>(std::sqrt(maxErrorSquared));
            candidate.rmsVertexDisplacement = static_cast<float>(
                std::sqrt(squaredErrorSum / static_cast<double>(mesh.vertices.size())));
            ComputeBounds(candidate);
            best = std::move(candidate);
            if (best.indices.size() / 3 <= targetTriangles) break;
        }

        if (best.indices.empty() || best.indices.size() / 3 >= sourceTriangles ||
            best.indices.size() / 3 > targetTriangles)
        {
            SetError(error, "LODCooker could not reach the requested triangle reduction within the configured spatial/UV clustering budget.");
            return false;
        }
        output = std::move(best);
        return true;
    }

    bool ValidateImpl(const LODArtifact& artifact, std::string* error)
    {
        if (artifact.schemaVersion != LODArtifact::CurrentSchemaVersion)
        {
            SetError(error, "Unsupported LOD artifact schema version.");
            return false;
        }
        if (artifact.meshName.empty() || artifact.meshName.find('\0') != std::string::npos ||
            artifact.levels.empty())
        {
            SetError(error, "LOD artifact requires a valid mesh name and at least one level.");
            return false;
        }
        float previousThreshold = std::numeric_limits<float>::infinity();
        float previousTargetRatio = std::numeric_limits<float>::infinity();
        for (std::size_t levelIndex = 0; levelIndex < artifact.levels.size(); ++levelIndex)
        {
            const auto& level = artifact.levels[levelIndex];
            if (level.level != levelIndex || !Finite(level.screenCoverageThreshold) ||
                level.screenCoverageThreshold <= 0.0f || level.screenCoverageThreshold > 1.0f ||
                level.screenCoverageThreshold >= previousThreshold ||
                !Finite(level.targetTriangleRatio) || level.targetTriangleRatio <= 0.0f ||
                level.targetTriangleRatio > 1.0f || level.targetTriangleRatio >= previousTargetRatio ||
                !Finite(level.actualTriangleRatio) || level.actualTriangleRatio <= 0.0f ||
                level.actualTriangleRatio > 1.0f || level.sourceVertexCount < 3 ||
                level.sourceTriangleCount == 0 || level.vertices.size() < 3 ||
                level.indices.empty() || level.indices.size() % 3 != 0 ||
                !Finite(level.maxVertexDisplacement) || level.maxVertexDisplacement < 0.0f ||
                !Finite(level.rmsVertexDisplacement) || level.rmsVertexDisplacement < 0.0f ||
                !Finite(level.clusterCellSize) || level.clusterCellSize < 0.0f)
            {
                SetError(error, "LOD level metadata is invalid or thresholds/ratios are not strictly descending.");
                return false;
            }
            previousThreshold = level.screenCoverageThreshold;
            previousTargetRatio = level.targetTriangleRatio;
            if (level.level == 0 && (level.screenCoverageThreshold != 1.0f ||
                level.targetTriangleRatio != 1.0f || level.actualTriangleRatio != 1.0f ||
                level.maxVertexDisplacement != 0.0f ||
                level.rmsVertexDisplacement != 0.0f || level.clusterCellSize != 0.0f))
            {
                SetError(error, "LOD level zero must be the unchanged source mesh.");
                return false;
            }
            for (const auto& vertex : level.vertices)
            {
                if (!Finite3(vertex.position) || !Finite3(vertex.normal) ||
                    !Finite3(vertex.tangent) || !Finite(vertex.uv0[0]) ||
                    !Finite(vertex.uv0[1]))
                {
                    SetError(error, "LOD vertex contains a non-finite attribute.");
                    return false;
                }
                double sum = 0.0;
                for (std::size_t slot = 0; slot < 4; ++slot)
                {
                    if (!Finite(vertex.weights[slot]) || vertex.weights[slot] < 0.0f)
                    {
                        SetError(error, "LOD vertex weights must be finite and non-negative.");
                        return false;
                    }
                    sum += vertex.weights[slot];
                }
                if (sum > 0.0 && std::abs(sum - 1.0) > 1.0e-3)
                {
                    SetError(error, "LOD vertex weights must sum to one within 1e-3.");
                    return false;
                }
            }
            const double measuredRatio =
                static_cast<double>(level.indices.size() / 3) /
                static_cast<double>(level.sourceTriangleCount);
            if (level.sourceVertexCount != artifact.levels.front().sourceVertexCount ||
                level.sourceTriangleCount != artifact.levels.front().sourceTriangleCount ||
                std::abs(measuredRatio - level.actualTriangleRatio) > 1.0e-5 ||
                (level.level > 0 && measuredRatio > level.targetTriangleRatio + 1.0e-5))
            {
                SetError(error, "LOD triangle counts do not match their source or recorded reduction metadata.");
                return false;
            }
            for (const auto index : level.indices)
                if (index >= level.vertices.size())
                {
                    SetError(error, "LOD index references a missing vertex.");
                    return false;
                }
            for (const auto& vertex : level.vertices)
                for (std::size_t axis = 0; axis < 3; ++axis)
                    if (vertex.position[axis] < level.bounds.minimum[axis] - 1.0e-5f ||
                        vertex.position[axis] > level.bounds.maximum[axis] + 1.0e-5f)
                    {
                        SetError(error, "LOD bounds do not enclose every cooked vertex.");
                        return false;
                    }
            for (const auto& morph : level.morphTargets)
            {
                const auto valid = [&level](const auto& channel)
                {
                    if (!channel.empty() && channel.size() != level.vertices.size()) return false;
                    for (const auto& delta : channel) if (!Finite3(delta)) return false;
                    return true;
                };
                if (!Finite(morph.initialWeight) || !valid(morph.positionDeltas) ||
                    !valid(morph.normalDeltas) || !valid(morph.tangentDeltas))
                {
                    SetError(error, "LOD morph target contains invalid metadata or channel lengths.");
                    return false;
                }
            }
            for (std::size_t axis = 0; axis < 3; ++axis)
                if (!Finite(level.bounds.minimum[axis]) || !Finite(level.bounds.maximum[axis]) ||
                    level.bounds.minimum[axis] > level.bounds.maximum[axis])
                {
                    SetError(error, "LOD bounds are invalid.");
                    return false;
                }
        }
        if (artifact.levels.front().level != 0 ||
            artifact.levels.front().vertices.size() != artifact.levels.front().sourceVertexCount ||
            artifact.levels.front().indices.size() / 3 != artifact.levels.front().sourceTriangleCount ||
            artifact.levels.front().vertices.empty() ||
            artifact.levels.front().indices.empty())
        {
            SetError(error, "LOD artifact must begin with the complete source level.");
            return false;
        }
        return true;
    }

    Json Vec3Json(const std::array<float, 3>& v) { return Json::array({v[0], v[1], v[2]}); }

    Json LevelJson(const LODMeshLevel& level)
    {
        Json vertices = Json::array();
        for (const auto& v : level.vertices)
            vertices.push_back({{"position", Vec3Json(v.position)},
                {"normal", Vec3Json(v.normal)}, {"tangent", Vec3Json(v.tangent)},
                {"uv0", v.uv0}, {"joints", v.joints}, {"weights", v.weights}});
        Json morphs = Json::array();
        for (const auto& m : level.morphTargets)
        {
            Json p = Json::array(), n = Json::array(), t = Json::array();
            for (const auto& v : m.positionDeltas) p.push_back(Vec3Json(v));
            for (const auto& v : m.normalDeltas) n.push_back(Vec3Json(v));
            for (const auto& v : m.tangentDeltas) t.push_back(Vec3Json(v));
            morphs.push_back({{"name", m.name}, {"initialWeight", m.initialWeight},
                {"positionDeltas", std::move(p)}, {"normalDeltas", std::move(n)},
                {"tangentDeltas", std::move(t)}});
        }
        return {{"level", level.level},
            {"screenCoverageThreshold", level.screenCoverageThreshold},
            {"targetTriangleRatio", level.targetTriangleRatio},
            {"actualTriangleRatio", level.actualTriangleRatio},
            {"sourceVertexCount", level.sourceVertexCount},
            {"sourceTriangleCount", level.sourceTriangleCount},
            {"vertices", std::move(vertices)}, {"indices", level.indices},
            {"morphTargets", std::move(morphs)},
            {"bounds", {{"minimum", Vec3Json(level.bounds.minimum)},
                        {"maximum", Vec3Json(level.bounds.maximum)}}},
            {"maxVertexDisplacement", level.maxVertexDisplacement},
            {"rmsVertexDisplacement", level.rmsVertexDisplacement},
            {"clusterCellSize", level.clusterCellSize}};
    }

    std::array<float, 3> ReadVec3(const Json& value)
    {
        return {value.at(0).get<float>(), value.at(1).get<float>(), value.at(2).get<float>()};
    }

    LODMeshLevel ReadLevel(const Json& value)
    {
        LODMeshLevel level;
        level.level = value.at("level").get<std::uint32_t>();
        level.screenCoverageThreshold = value.at("screenCoverageThreshold").get<float>();
        level.targetTriangleRatio = value.at("targetTriangleRatio").get<float>();
        level.actualTriangleRatio = value.at("actualTriangleRatio").get<float>();
        level.sourceVertexCount = value.at("sourceVertexCount").get<std::uint32_t>();
        level.sourceTriangleCount = value.at("sourceTriangleCount").get<std::uint32_t>();
        level.indices = value.at("indices").get<std::vector<std::uint32_t>>();
        for (const auto& item : value.at("vertices"))
        {
            LODVertex vertex;
            vertex.position = ReadVec3(item.at("position"));
            vertex.normal = ReadVec3(item.at("normal"));
            vertex.tangent = ReadVec3(item.at("tangent"));
            vertex.uv0 = item.at("uv0").get<std::array<float, 2>>();
            vertex.joints = item.at("joints").get<std::array<std::uint32_t, 4>>();
            vertex.weights = item.at("weights").get<std::array<float, 4>>();
            level.vertices.push_back(vertex);
        }
        for (const auto& item : value.at("morphTargets"))
        {
            LODMorphTarget morph;
            morph.name = item.at("name").get<std::string>();
            morph.initialWeight = item.at("initialWeight").get<float>();
            for (const auto& v : item.at("positionDeltas")) morph.positionDeltas.push_back(ReadVec3(v));
            for (const auto& v : item.at("normalDeltas")) morph.normalDeltas.push_back(ReadVec3(v));
            for (const auto& v : item.at("tangentDeltas")) morph.tangentDeltas.push_back(ReadVec3(v));
            level.morphTargets.push_back(std::move(morph));
        }
        level.bounds.minimum = ReadVec3(value.at("bounds").at("minimum"));
        level.bounds.maximum = ReadVec3(value.at("bounds").at("maximum"));
        level.maxVertexDisplacement = value.at("maxVertexDisplacement").get<float>();
        level.rmsVertexDisplacement = value.at("rmsVertexDisplacement").get<float>();
        level.clusterCellSize = value.at("clusterCellSize").get<float>();
        return level;
    }
}

bool LODCooker::Validate(const LODArtifact& artifact, std::string* error)
{
    return ValidateImpl(artifact, error);
}

std::optional<LODArtifact> LODCooker::Cook(
    const AssetImport::CIRDocument& source, std::uint32_t meshIndex,
    const LODCookOptions& options, std::string* error)
{
    if (meshIndex >= source.meshes.size())
    {
        SetError(error, "LOD mesh index is out of range.");
        return std::nullopt;
    }
    if (options.maxGridAttempts == 0 || options.maxGridAttempts > 128)
    {
        SetError(error, "LOD maxGridAttempts must be in [1, 128].");
        return std::nullopt;
    }
    float previousThreshold = 1.0f;
    float previousRatio = 1.0f;
    for (const auto& tier : options.tiers)
    {
        if (!Finite(tier.screenCoverageThreshold) || tier.screenCoverageThreshold <= 0.0f ||
            tier.screenCoverageThreshold >= previousThreshold ||
            !Finite(tier.targetTriangleRatio) || tier.targetTriangleRatio <= 0.0f ||
            tier.targetTriangleRatio >= previousRatio || tier.targetTriangleRatio >= 1.0f)
        {
            SetError(error, "LOD tiers require strictly descending screen thresholds and triangle ratios in (0, 1).");
            return std::nullopt;
        }
        previousThreshold = tier.screenCoverageThreshold;
        previousRatio = tier.targetTriangleRatio;
    }

    const auto& mesh = source.meshes[meshIndex];
    if (!ValidateSource(mesh, error)) return std::nullopt;
    LODArtifact artifact;
    artifact.meshName = mesh.name;
    artifact.materialIndex = mesh.materialIndex;
    artifact.levels.push_back(MakeSourceLevel(mesh));
    for (std::size_t i = 0; i < options.tiers.size(); ++i)
    {
        LODMeshLevel level;
        if (!Simplify(mesh, options.tiers[i], static_cast<std::uint32_t>(i + 1),
                      options.maxGridAttempts, level, error))
            return std::nullopt;
        artifact.levels.push_back(std::move(level));
    }
    if (!ValidateImpl(artifact, error)) return std::nullopt;
    return artifact;
}

std::optional<std::string> LODCooker::Serialize(
    const LODArtifact& artifact, std::string* error)
{
    if (!ValidateImpl(artifact, error)) return std::nullopt;
    try
    {
        Json levels = Json::array();
        for (const auto& level : artifact.levels) levels.push_back(LevelJson(level));
        return Json{{"format", "GPlatform.LODArtifact"},
                    {"schemaVersion", artifact.schemaVersion},
                    {"meshName", artifact.meshName},
                    {"materialIndex", artifact.materialIndex},
                    {"levels", std::move(levels)}}.dump(2) + "\n";
    }
    catch (const std::exception& exception)
    {
        SetError(error, std::string("LOD artifact serialization failed: ") + exception.what());
        return std::nullopt;
    }
}

std::optional<LODArtifact> LODCooker::Deserialize(
    std::string_view json, std::string* error)
{
    try
    {
        const Json root = Json::parse(json.begin(), json.end());
        if (root.at("format") != "GPlatform.LODArtifact")
        {
            SetError(error, "Input is not a GPlatform LOD artifact.");
            return std::nullopt;
        }
        LODArtifact artifact;
        artifact.schemaVersion = root.at("schemaVersion").get<std::uint32_t>();
        artifact.meshName = root.at("meshName").get<std::string>();
        artifact.materialIndex = root.at("materialIndex").get<std::uint32_t>();
        for (const auto& level : root.at("levels"))
            artifact.levels.push_back(ReadLevel(level));
        if (!ValidateImpl(artifact, error)) return std::nullopt;
        return artifact;
    }
    catch (const std::exception& exception)
    {
        SetError(error, std::string("LOD artifact parsing failed: ") + exception.what());
        return std::nullopt;
    }
}
}
