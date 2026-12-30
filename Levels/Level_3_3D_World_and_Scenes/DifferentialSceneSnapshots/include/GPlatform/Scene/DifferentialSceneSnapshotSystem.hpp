#pragma once

#include "GPlatform/Scene/IncrementalWorldSerializer.hpp"
#include "GPlatform/Scene/Scene.hpp"
#include "GPlatform/Core/EventBus.hpp"
#include "GPlatform/Scene/WorldHierarchyManager.hpp"

#include <algorithm>
#include <chrono>
#include <filesystem>
#include <fstream>
#include <limits>
#include <mutex>
#include <set>
#include <system_error>
#include <type_traits>
#include <iterator>
#include <cstdint>
#include <map>
#include <memory>
#include <sstream>
#include <string>
#include <utility>
#include <vector>

namespace GPlatform::Scene
{
    struct DifferentialSceneSnapshotInfo
    {
        std::string id;
        std::string sceneId;
        std::string parentSnapshotId;
        std::uint64_t sourceCursor = 0;
        std::uint64_t checksum = 0;
        std::size_t changedEntities = 0;
        std::size_t deletedEntities = 0;
        std::size_t payloadBytes = 0;
        bool baseline = false;
    };

    struct DifferentialSceneSnapshotResult
    {
        bool success = false;
        std::string error;
        DifferentialSceneSnapshotInfo snapshot;
        explicit operator bool() const noexcept { return success; }
    };

    // Entity-granular snapshot chains. The default mode is in-memory; OpenStorage
    // enables versioned durable files and recovery. The first capture is a
    // baseline delta from cursor zero; later captures contain journaled changes.
    // Restore always replays into a staging World before replacing the destination.
    class DifferentialSceneSnapshotSystem final
    {
    public:
        explicit DifferentialSceneSnapshotSystem(const WorldSerializer& serializer) noexcept
            : m_serializer(&serializer) {}

        [[nodiscard]] DifferentialSceneSnapshotResult Capture(
            const Scene& scene, std::string snapshotId)
        {
            if (!m_serializer) return Failure("Snapshot system has no world serializer.");
            if (scene.id.empty()) return Failure("Cannot snapshot a scene without a stable ID.");
            if (snapshotId.empty()) return Failure("Snapshot ID cannot be empty.");
            if (!m_storageDirectory.empty() &&
                (scene.id.size() > MaxStableIdBytes || snapshotId.size() > MaxStableIdBytes))
                return Failure("Scene and snapshot IDs are limited to 60 bytes for portable storage filenames.");

            std::scoped_lock lock(m_mutex);
            auto& history = m_histories[scene.id];
            if (history.byId.count(snapshotId))
                return Failure("Snapshot ID already exists in this scene history.");
            if (history.initialized && history.sourceWorldId != scene.world.GetWorldId())
                return Failure("The source World changed; begin a new snapshot history before capturing.");
            if (history.initialized && scene.world.GetChangeCursor() < history.cursor)
                return Failure("The source World change cursor moved backwards; begin a new snapshot history.");

            std::ostringstream output(std::ios::out | std::ios::binary);
            IncrementalSerializationStats stats;
            std::string error;
            if (!IncrementalWorldSerializer::SaveDelta(scene.world, *m_serializer,
                    history.initialized ? history.cursor : 0, output, &stats, &error))
                return Failure("Could not capture scene delta: " + error);

            StoredSnapshot stored;
            stored.info.id = std::move(snapshotId);
            stored.info.sceneId = scene.id;
            stored.info.parentSnapshotId = history.snapshots.empty()
                ? std::string{} : history.snapshots.back().info.id;
            stored.info.sourceCursor = stats.toCursor;
            const std::string payload = output.str();
            stored.info.checksum = Hash(payload);
            stored.info.changedEntities = stats.changedEntities;
            stored.info.deletedEntities = stats.deletedEntities;
            stored.info.payloadBytes = payload.size();
            stored.info.baseline = history.snapshots.empty();
            stored.delta = payload;
            if (stored.delta.size() > MaxSnapshotPayloadBytes)
                return Failure("Snapshot payload exceeds the 256 MiB resource limit.");

            std::string storageError;
            if (!m_storageDirectory.empty() && !WriteSnapshotFile(stored, storageError))
                return Failure("Could not durably publish snapshot: " + storageError);

            history.cursor = stats.toCursor;
            history.sourceWorldId = scene.world.GetWorldId();
            history.initialized = true;
            history.byId.emplace(stored.info.id, history.snapshots.size());
            history.snapshots.push_back(std::move(stored));
            return {true, {}, history.snapshots.back().info};
        }

        [[nodiscard]] bool Restore(Scene& destination, const std::string& snapshotId,
            std::string* error = nullptr) const
        {
            std::scoped_lock lock(m_mutex);
            try
            {
                if (!m_serializer) throw std::runtime_error("Snapshot system has no world serializer.");
                const auto historyIt = m_histories.find(destination.id);
                if (historyIt == m_histories.end())
                    throw std::runtime_error("No snapshot history exists for the destination scene.");
                const auto targetIt = historyIt->second.byId.find(snapshotId);
                if (targetIt == historyIt->second.byId.end())
                    throw std::runtime_error("Requested snapshot does not exist in this scene history.");

                const auto& snapshots = historyIt->second.snapshots;
                std::vector<const StoredSnapshot*> chain;
                const StoredSnapshot* current = &snapshots[targetIt->second];
                while (current)
                {
                    chain.push_back(current);
                    if (current->info.parentSnapshotId.empty()) break;
                    const auto parent = historyIt->second.byId.find(current->info.parentSnapshotId);
                    if (parent == historyIt->second.byId.end())
                        throw std::runtime_error("Snapshot chain is incomplete; a parent delta is missing.");
                    current = &snapshots[parent->second];
                    if (chain.size() > snapshots.size())
                        throw std::runtime_error("Snapshot chain contains a cycle.");
                }
                std::reverse(chain.begin(), chain.end());
                if (chain.empty() || !chain.front()->info.baseline ||
                    !chain.front()->info.parentSnapshotId.empty())
                    throw std::runtime_error("Snapshot chain has no valid baseline root.");

                std::uint64_t previousCursor = 0;
                for (std::size_t index = 0; index < chain.size(); ++index)
                {
                    const auto& info = chain[index]->info;
                    if (info.sceneId != destination.id || info.id.empty() ||
                        info.baseline != (index == 0) ||
                        (index == 0 ? !info.parentSnapshotId.empty()
                                    : info.parentSnapshotId != chain[index - 1]->info.id) ||
                        info.payloadBytes != chain[index]->delta.size() ||
                        (index != 0 && info.sourceCursor < previousCursor))
                        throw std::runtime_error("Snapshot chain metadata is inconsistent or skips a required delta.");
                    previousCursor = info.sourceCursor;
                }

                World candidate;
                std::uint64_t cursor = 0;
                for (const StoredSnapshot* snapshot : chain)
                {
                    if (Hash(snapshot->delta) != snapshot->info.checksum)
                        throw std::runtime_error("Snapshot delta checksum mismatch: " + snapshot->info.id);
                    std::istringstream input(snapshot->delta, std::ios::in | std::ios::binary);
                    std::string applyError;
                    if (!IncrementalWorldSerializer::ApplyDelta(candidate, *m_serializer,
                            cursor, input, &applyError))
                        throw std::runtime_error("Could not replay snapshot " + snapshot->info.id + ": " + applyError);
                    if (cursor != snapshot->info.sourceCursor)
                        throw std::runtime_error("Snapshot cursor does not match its recorded metadata.");
                }

                WorldHierarchyManager hierarchy(candidate);
                const auto validation = hierarchy.Validate();
                if (!validation.IsValid())
                    throw std::runtime_error("Reconstructed scene hierarchy is invalid: " + validation.errors.front());

                Core::EventBus* events = destination.world.GetEventBus();
                candidate.SetEventBus(events);
                destination.world = std::move(candidate);
                destination.dirty = true;
                if (error) error->clear();
                return true;
            }
            catch (const std::exception& exception)
            {
                if (error) *error = exception.what();
                return false;
            }
        }

        [[nodiscard]] std::vector<DifferentialSceneSnapshotInfo> List(
            const std::string& sceneId) const
        {
            std::scoped_lock lock(m_mutex);
            std::vector<DifferentialSceneSnapshotInfo> result;
            const auto found = m_histories.find(sceneId);
            if (found == m_histories.end()) return result;
            result.reserve(found->second.snapshots.size());
            for (const auto& snapshot : found->second.snapshots)
                result.push_back(snapshot.info);
            return result;
        }

        [[nodiscard]] bool RemoveLeaf(const std::string& sceneId,
            const std::string& snapshotId, std::string* error = nullptr)
        {
            std::scoped_lock lock(m_mutex);
            const auto found = m_histories.find(sceneId);
            if (found == m_histories.end() || found->second.snapshots.empty())
            {
                if (error) *error = "Scene snapshot history does not exist.";
                return false;
            }
            auto& history = found->second;
            if (history.snapshots.back().info.id != snapshotId)
            {
                if (error) *error = "Only the newest leaf snapshot can be removed without breaking descendants.";
                return false;
            }
            if (!m_storageDirectory.empty())
            {
                const auto original = m_storageDirectory / SnapshotPath(sceneId, snapshotId);
                std::error_code ec;
                if (std::filesystem::exists(original, ec) && !ec)
                {
                    const auto tombstone = std::filesystem::path(original.string() + ".delete.tmp");
                    std::filesystem::rename(original, tombstone, ec);
                    if (ec)
                    {
                        if (error) *error = "Could not stage durable leaf removal: " + ec.message();
                        return false;
                    }
                    std::error_code cleanupError;
                    std::filesystem::remove(tombstone, cleanupError);
                }
                else if (ec)
                {
                    if (error) *error = "Could not inspect durable leaf file: " + ec.message();
                    return false;
                }
            }
            history.byId.erase(snapshotId);
            history.snapshots.pop_back();
            if (history.snapshots.empty())
            {
                history.cursor = 0;
                history.sourceWorldId = 0;
                history.initialized = false;
                m_histories.erase(found);
            }
            else
            {
                history.cursor = history.snapshots.back().info.sourceCursor;
            }
            if (error) error->clear();
            return true;
        }

        [[nodiscard]] bool ClearHistory(const std::string& sceneId)
        {
            std::scoped_lock lock(m_mutex);
            const auto found = m_histories.find(sceneId);
            if (found == m_histories.end()) return false;
            if (!m_storageDirectory.empty())
            {
                std::vector<std::pair<std::filesystem::path, std::filesystem::path>> staged;
                std::error_code ec;
                for (const auto& snapshot : found->second.snapshots)
                {
                    const auto original = m_storageDirectory / SnapshotPath(snapshot.info.sceneId, snapshot.info.id);
                    if (!std::filesystem::exists(original, ec) || ec) continue;
                    const auto tombstone = std::filesystem::path(original.string() + ".delete.tmp");
                    std::filesystem::rename(original, tombstone, ec);
                    if (ec)
                    {
                        for (auto it = staged.rbegin(); it != staged.rend(); ++it)
                        {
                            std::error_code rollbackError;
                            std::filesystem::rename(it->second, it->first, rollbackError);
                        }
                        return false;
                    }
                    staged.emplace_back(original, tombstone);
                }
                // Once every record is hidden from recovery, the logical clear is
                // committed. Failed physical cleanup leaves only ignored tombstones.
                m_histories.erase(found);
                for (const auto& item : staged)
                {
                    std::error_code cleanupError;
                    std::filesystem::remove(item.second, cleanupError);
                }
                return true;
            }
            m_histories.erase(found);
            return true;
        }

        // Opens an existing durable store. Every committed .gssnap file is parsed
        // and verified before any in-memory history is replaced. Temporary files
        // are treated as uncommitted writes and removed during recovery.
        [[nodiscard]] bool OpenStorage(const std::filesystem::path& directory,
            std::string* error = nullptr)
        {
            std::scoped_lock lock(m_mutex);
            try
            {
                if (directory.empty()) throw std::runtime_error("Snapshot storage directory is empty.");
                if (!m_storageDirectory.empty())
                    throw std::runtime_error("Snapshot storage is already open on this facade.");
                for (const auto& entry : m_histories)
                    if (!entry.second.snapshots.empty())
                        throw std::runtime_error("OpenStorage must run before capture; refusing to discard in-memory history.");
                std::error_code ec;
                std::filesystem::create_directories(directory, ec);
                if (ec) throw std::runtime_error("Cannot create snapshot storage directory: " + ec.message());

                std::map<std::string, std::vector<StoredSnapshot>> recovered;
                for (std::filesystem::directory_iterator it(directory, ec), end; it != end && !ec; it.increment(ec))
                {
                    if (!it->is_regular_file(ec) || ec) continue;
                    const auto extension = it->path().extension().string();
                    if (extension == ".tmp")
                    {
                        std::filesystem::remove(it->path(), ec);
                        if (ec) throw std::runtime_error("Cannot remove abandoned snapshot temporary file: " + ec.message());
                        continue;
                    }
                    if (extension != ".gssnap") continue;
                    StoredSnapshot snapshot;
                    std::string readError;
                    if (!ReadSnapshotFile(it->path(), snapshot, readError))
                        throw std::runtime_error("Invalid snapshot file '" + it->path().filename().string() + "': " + readError);
                    if (it->path().filename() != SnapshotPath(snapshot.info.sceneId, snapshot.info.id).filename())
                        throw std::runtime_error("Snapshot filename does not match its scene and snapshot IDs.");
                    recovered[snapshot.info.sceneId].push_back(std::move(snapshot));
                }
                if (ec) throw std::runtime_error("Cannot enumerate snapshot storage: " + ec.message());

                std::map<std::string, History> rebuilt;
                for (auto& entry : recovered)
                {
                    auto& records = entry.second;
                    std::map<std::string, StoredSnapshot> byId;
                    for (auto& record : records)
                    {
                        const std::string stableId = record.info.id;
                        if (!byId.emplace(stableId, std::move(record)).second)
                            throw std::runtime_error("Duplicate snapshot ID in durable scene history.");
                    }
                    auto root = byId.end();
                    for (auto it = byId.begin(); it != byId.end(); ++it)
                    {
                        if (it->second.info.parentSnapshotId.empty())
                        {
                            if (root != byId.end()) throw std::runtime_error("Durable history contains multiple baseline roots.");
                            root = it;
                        }
                    }
                    if (root == byId.end() || !root->second.info.baseline)
                        throw std::runtime_error("Durable history has no baseline root.");

                    History history;
                    std::string parent;
                    std::uint64_t previousCursor = 0;
                    while (history.snapshots.size() < byId.size())
                    {
                        auto next = byId.end();
                        for (auto it = byId.begin(); it != byId.end(); ++it)
                        {
                            if (it->second.info.parentSnapshotId == parent &&
                                (parent.empty() ? it->second.info.baseline : !it->second.info.baseline))
                            {
                                if (next != byId.end()) throw std::runtime_error("Durable history branches are not supported by the linear-chain API.");
                                next = it;
                            }
                        }
                        if (next == byId.end()) throw std::runtime_error("Durable history has a missing parent or cycle.");
                        if (!history.snapshots.empty() && next->second.info.sourceCursor < previousCursor)
                            throw std::runtime_error("Durable snapshot cursor moved backwards.");
                        previousCursor = next->second.info.sourceCursor;
                        parent = next->second.info.id;
                        history.byId.emplace(parent, history.snapshots.size());
                        history.snapshots.push_back(std::move(next->second));
                        byId.erase(next);
                    }
                    // Structural linkage alone is insufficient: replay every record against
                    // the active component schema before publishing recovered history.
                    // This catches missing/corrupt deltas and incompatible schema versions
                    // while the facade is still unchanged.
                    World verification;
                    std::uint64_t verifiedCursor = 0;
                    for (std::size_t index = 0; index < history.snapshots.size(); ++index)
                    {
                        const auto& record = history.snapshots[index];
                        if (record.info.sceneId != entry.first || record.info.id.empty() ||
                            record.info.baseline != (index == 0) ||
                            (index == 0 ? !record.info.parentSnapshotId.empty()
                                        : record.info.parentSnapshotId != history.snapshots[index - 1].info.id) ||
                            record.info.payloadBytes != record.delta.size() ||
                            (index != 0 && record.info.sourceCursor < history.snapshots[index - 1].info.sourceCursor))
                            throw std::runtime_error("Recovered snapshot chain metadata is inconsistent.");

                        std::istringstream deltaInput(record.delta, std::ios::in | std::ios::binary);
                        std::string replayError;
                        if (!IncrementalWorldSerializer::ApplyDelta(
                                verification, *m_serializer, verifiedCursor, deltaInput, &replayError))
                            throw std::runtime_error("Recovered snapshot chain cannot be replayed at '" +
                                record.info.id + "': " + replayError);
                        if (verifiedCursor != record.info.sourceCursor)
                            throw std::runtime_error("Recovered snapshot cursor does not match its delta payload.");
                    }
                    WorldHierarchyManager verifiedHierarchy(verification);
                    const auto verifiedValidation = verifiedHierarchy.Validate();
                    if (!verifiedValidation.IsValid())
                        throw std::runtime_error("Recovered snapshot hierarchy is invalid: " +
                            verifiedValidation.errors.front());

                    history.cursor = previousCursor;
                    history.sourceWorldId = 0; // Reopened histories are restore-only until a new capture baseline is explicitly started.
                    history.initialized = true;
                    rebuilt.emplace(entry.first, std::move(history));
                }

                m_histories = std::move(rebuilt);
                m_storageDirectory = std::filesystem::absolute(directory);
                if (error) error->clear();
                return true;
            }
            catch (const std::exception& exception)
            {
                if (error) *error = exception.what();
                return false;
            }
        }

        [[nodiscard]] std::filesystem::path StorageDirectory() const
        {
            std::scoped_lock lock(m_mutex);
            return m_storageDirectory;
        }

    private:
        struct StoredSnapshot
        {
            DifferentialSceneSnapshotInfo info;
            std::string delta;
        };
        struct History
        {
            std::uint64_t sourceWorldId = 0;
            std::uint64_t cursor = 0;
            bool initialized = false;
            std::vector<StoredSnapshot> snapshots;
            std::map<std::string, std::size_t> byId;
        };

        const WorldSerializer* m_serializer = nullptr;
        mutable std::mutex m_mutex;
        std::filesystem::path m_storageDirectory;
        std::map<std::string, History> m_histories;

        static constexpr std::uint64_t MaxSnapshotPayloadBytes = 256ull * 1024ull * 1024ull;
        static constexpr std::uint32_t MaxMetadataStringBytes = 4096;
        static constexpr std::size_t MaxStableIdBytes = 60;
        static constexpr std::uint32_t FileFormatVersion = 1;

        [[nodiscard]] static std::filesystem::path SnapshotPath(
            const std::string& sceneId, const std::string& snapshotId)
        {
            static constexpr char digits[] = "0123456789abcdef";
            std::string name;
            const auto appendHex = [&](const std::string& value)
            {
                for (const unsigned char byte : value)
                {
                    name.push_back(digits[byte >> 4]);
                    name.push_back(digits[byte & 0x0f]);
                }
            };
            appendHex(sceneId);
            name.push_back('.');
            appendHex(snapshotId);
            name += ".gssnap";
            return name;
        }

        template<class T>
        [[nodiscard]] static bool WriteInteger(std::ostream& stream, T value)
        {
            static_assert(std::is_unsigned_v<T>);
            for (std::size_t i = 0; i < sizeof(T); ++i)
            {
                const char byte = static_cast<char>((value >> (i * 8)) & 0xffu);
                stream.put(byte);
            }
            return static_cast<bool>(stream);
        }

        template<class T>
        [[nodiscard]] static bool ReadInteger(std::istream& stream, T& value)
        {
            static_assert(std::is_unsigned_v<T>);
            value = 0;
            for (std::size_t i = 0; i < sizeof(T); ++i)
            {
                const int byte = stream.get();
                if (byte == std::char_traits<char>::eof()) return false;
                value |= static_cast<T>(static_cast<unsigned char>(byte)) << (i * 8);
            }
            return true;
        }

        [[nodiscard]] static bool WriteString(std::ostream& stream, const std::string& value)
        {
            if (value.size() > MaxMetadataStringBytes ||
                !WriteInteger(stream, static_cast<std::uint32_t>(value.size()))) return false;
            stream.write(value.data(), static_cast<std::streamsize>(value.size()));
            return static_cast<bool>(stream);
        }

        [[nodiscard]] static bool ReadString(std::istream& stream, std::string& value)
        {
            std::uint32_t size = 0;
            if (!ReadInteger(stream, size) || size > MaxMetadataStringBytes) return false;
            value.resize(size);
            stream.read(value.data(), static_cast<std::streamsize>(size));
            return static_cast<bool>(stream);
        }

        [[nodiscard]] bool WriteSnapshotFile(const StoredSnapshot& snapshot, std::string& error) const
        {
            if (snapshot.delta.size() > MaxSnapshotPayloadBytes)
            {
                error = "Snapshot payload exceeds the 256 MiB storage limit.";
                return false;
            }
            const auto finalPath = m_storageDirectory / SnapshotPath(snapshot.info.sceneId, snapshot.info.id);
            const auto tempPath = m_storageDirectory /
                ("gplatform-snapshot-" +
                 std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()) + ".tmp");
            {
                std::ofstream output(tempPath, std::ios::binary | std::ios::out | std::ios::trunc);
                if (!output) { error = "Cannot create temporary snapshot file."; return false; }
                static constexpr char magic[8] = {'G','P','S','S','N','A','P','1'};
                output.write(magic, sizeof(magic));
                const bool headerOk = WriteInteger(output, FileFormatVersion) &&
                    WriteString(output, snapshot.info.sceneId) &&
                    WriteString(output, snapshot.info.id) &&
                    WriteString(output, snapshot.info.parentSnapshotId) &&
                    WriteInteger(output, snapshot.info.sourceCursor) &&
                    WriteInteger(output, snapshot.info.checksum) &&
                    WriteInteger(output, static_cast<std::uint64_t>(snapshot.info.changedEntities)) &&
                    WriteInteger(output, static_cast<std::uint64_t>(snapshot.info.deletedEntities)) &&
                    WriteInteger(output, static_cast<std::uint64_t>(snapshot.delta.size())) &&
                    WriteInteger(output, static_cast<std::uint8_t>(snapshot.info.baseline ? 1 : 0));
                if (!headerOk) { error = "Could not write snapshot envelope."; output.close(); std::filesystem::remove(tempPath); return false; }
                output.write(snapshot.delta.data(), static_cast<std::streamsize>(snapshot.delta.size()));
                output.flush();
                if (!output) { error = "Snapshot payload write or flush failed."; output.close(); std::filesystem::remove(tempPath); return false; }
                output.close();
                if (!output) { error = "Snapshot file close failed."; std::filesystem::remove(tempPath); return false; }
            }
            std::error_code ec;
            const bool finalExists = std::filesystem::exists(finalPath, ec);
            if (ec)
            {
                std::filesystem::remove(tempPath);
                error = "Could not inspect destination snapshot path: " + ec.message();
                return false;
            }
            if (finalExists)
            {
                std::filesystem::remove(tempPath, ec);
                error = "Snapshot file already exists; refusing to overwrite immutable history.";
                return false;
            }
            std::filesystem::rename(tempPath, finalPath, ec);
            if (ec)
            {
                std::filesystem::remove(tempPath);
                error = "Atomic snapshot publication rename failed: " + ec.message();
                return false;
            }
            return true;
        }

        [[nodiscard]] static bool ReadSnapshotFile(const std::filesystem::path& path,
            StoredSnapshot& snapshot, std::string& error)
        {
            std::error_code ec;
            const auto fileSize = std::filesystem::file_size(path, ec);
            if (ec || fileSize > MaxSnapshotPayloadBytes + 32ull * MaxMetadataStringBytes + 128ull)
            { error = "File size is unavailable or exceeds the configured limit."; return false; }
            std::ifstream input(path, std::ios::binary);
            if (!input) { error = "Cannot open snapshot file."; return false; }
            char magic[8]{};
            input.read(magic, sizeof(magic));
            static constexpr char expected[8] = {'G','P','S','S','N','A','P','1'};
            if (!input || !std::equal(std::begin(magic), std::end(magic), std::begin(expected)))
            { error = "Invalid snapshot magic."; return false; }
            std::uint32_t version = 0;
            std::uint64_t changed = 0, deleted = 0, payloadSize = 0;
            std::uint8_t baseline = 0;
            if (!ReadInteger(input, version) || version != FileFormatVersion ||
                !ReadString(input, snapshot.info.sceneId) ||
                !ReadString(input, snapshot.info.id) ||
                !ReadString(input, snapshot.info.parentSnapshotId) ||
                !ReadInteger(input, snapshot.info.sourceCursor) ||
                !ReadInteger(input, snapshot.info.checksum) ||
                !ReadInteger(input, changed) || !ReadInteger(input, deleted) ||
                !ReadInteger(input, payloadSize) || !ReadInteger(input, baseline))
            { error = "Unsupported format version or malformed snapshot envelope."; return false; }
            const auto payloadOffset = static_cast<std::streamoff>(input.tellg());
            if (snapshot.info.sceneId.empty() || snapshot.info.id.empty() ||
                snapshot.info.sceneId.size() > MaxStableIdBytes ||
                snapshot.info.id.size() > MaxStableIdBytes ||
                snapshot.info.parentSnapshotId.size() > MaxStableIdBytes ||
                baseline > 1 || payloadSize > MaxSnapshotPayloadBytes ||
                changed > std::numeric_limits<std::size_t>::max() ||
                deleted > std::numeric_limits<std::size_t>::max() ||
                payloadOffset < 0 || static_cast<std::uint64_t>(payloadOffset) > fileSize ||
                payloadSize != fileSize - static_cast<std::uint64_t>(payloadOffset))
            { error = "Snapshot metadata or payload length is outside valid bounds."; return false; }
            snapshot.info.changedEntities = static_cast<std::size_t>(changed);
            snapshot.info.deletedEntities = static_cast<std::size_t>(deleted);
            snapshot.info.payloadBytes = static_cast<std::size_t>(payloadSize);
            snapshot.info.baseline = baseline != 0;
            snapshot.delta.resize(static_cast<std::size_t>(payloadSize));
            input.read(snapshot.delta.data(), static_cast<std::streamsize>(payloadSize));
            if (!input || Hash(snapshot.delta) != snapshot.info.checksum)
            { error = "Snapshot payload is truncated or its FNV-1a checksum does not match."; return false; }
            if (input.peek() != std::char_traits<char>::eof())
            { error = "Snapshot file contains trailing bytes."; return false; }
            return true;
        }

        [[nodiscard]] static std::uint64_t Hash(const std::string& bytes) noexcept
        {
            std::uint64_t hash = 14695981039346656037ull;
            for (const unsigned char byte : bytes)
            {
                hash ^= byte;
                hash *= 1099511628211ull;
            }
            return hash;
        }

        [[nodiscard]] static DifferentialSceneSnapshotResult Failure(std::string reason)
        {
            return {false, std::move(reason), {}};
        }
    };
}
