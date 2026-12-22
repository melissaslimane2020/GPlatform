#include "GPlatform/Renderer/ResidencyManager.hpp"

#include <cassert>
#include <chrono>
#include <condition_variable>
#include <cstddef>
#include <mutex>
#include <thread>
#include <utility>

using namespace GPlatform::Renderer;
using namespace std::chrono_literals;

namespace
{
    class FakeBackend final : public IResidencyBackend
    {
    public:
        struct PendingUpload { ResourceUploadRequest request; Completion completion; };
        struct PendingEviction { GpuResourceId id; std::uint64_t generation; std::uint64_t fence; Completion completion; };

        bool UploadAsync(ResourceUploadRequest request, Completion completion) noexcept override
        {
            std::lock_guard lock(mutex);
            uploads.push_back({std::move(request), std::move(completion)});
            changed.notify_all();
            return true;
        }

        bool EvictAsync(GpuResourceId id, std::uint64_t generation, std::uint64_t fence,
            Completion completion) noexcept override
        {
            if (autoCompleteEvictions)
            {
                completion(true);
                return true;
            }
            std::lock_guard lock(mutex);
            evictions.push_back({id, generation, fence, std::move(completion)});
            changed.notify_all();
            return true;
        }

        bool WaitForUploads(std::size_t count)
        {
            std::unique_lock lock(mutex);
            return changed.wait_for(lock, 2s, [&] { return uploads.size() >= count; });
        }

        bool WaitForEvictions(std::size_t count)
        {
            std::unique_lock lock(mutex);
            return changed.wait_for(lock, 2s, [&] { return evictions.size() >= count; });
        }

        PendingUpload TakeUpload(std::size_t index)
        {
            std::lock_guard lock(mutex);
            assert(index < uploads.size());
            return std::move(uploads[index]);
        }

        PendingEviction TakeEviction(std::size_t index)
        {
            std::lock_guard lock(mutex);
            assert(index < evictions.size());
            return std::move(evictions[index]);
        }

        std::size_t EvictionCount() const { std::lock_guard lock(mutex); return evictions.size(); }

        bool autoCompleteEvictions{true};
        mutable std::mutex mutex;
        std::condition_variable changed;
        std::vector<PendingUpload> uploads;
        std::vector<PendingEviction> evictions;
    };

    ResidencyResourceDesc Resource(GpuResourceId id, ResourceClass kind, std::size_t bytes,
        std::int32_t priority = 0, bool pinned = false)
    {
        return {id, kind, bytes, priority, pinned, [] (std::vector<std::byte>& out)
        {
            out.assign(16, std::byte{0x2a});
            return true;
        }};
    }

    bool WaitForState(ResidencyManager& manager, GpuResourceId id, ResidencyState state)
    {
        const auto deadline = std::chrono::steady_clock::now() + 2s;
        do
        {
            if (manager.Snapshot(id).state == state) return true;
            std::this_thread::sleep_for(1ms);
        } while (std::chrono::steady_clock::now() < deadline);
        return manager.Snapshot(id).state == state;
    }

    void TestPerClassBudgetsAndAsyncUpload()
    {
        FakeBackend backend;
        ResidencyManager manager(backend);
        assert(manager.SetBudget(ResourceClass::Texture, 64));
        assert(manager.SetBudget(ResourceClass::Mesh, 64));
        assert(manager.Register(Resource(1, ResourceClass::Texture, 64)));
        assert(manager.Register(Resource(2, ResourceClass::Mesh, 64)));
        assert(manager.RequestResident(1));
        assert(backend.WaitForUploads(1));
        assert(manager.Snapshot(1).state == ResidencyState::Uploading);
        auto upload1 = backend.TakeUpload(0);
        assert(upload1.request.payload && upload1.request.payload->size() == 16);
        upload1.completion(true);
        assert(WaitForState(manager, 1, ResidencyState::Resident));
        assert(manager.RequestResident(2));
        assert(backend.WaitForUploads(2));
        auto upload2 = backend.TakeUpload(1);
        upload2.completion(true);
        assert(WaitForState(manager, 2, ResidencyState::Resident));
        assert(manager.ResidentBytes(ResourceClass::Texture) == 64);
        assert(manager.ResidentBytes(ResourceClass::Mesh) == 64);
        manager.Shutdown();
    }

    void TestPriorityLruEvictionHonorsLeaseAndFence()
    {
        FakeBackend backend;
        backend.autoCompleteEvictions = false;
        ResidencyManager manager(backend);
        assert(manager.SetBudget(ResourceClass::Texture, 80));
        assert(manager.Register(Resource(10, ResourceClass::Texture, 40, 8)));
        assert(manager.Register(Resource(11, ResourceClass::Texture, 40, 1, true)));
        assert(manager.Register(Resource(12, ResourceClass::Texture, 40, 3)));
        assert(manager.RequestResident(10));
        assert(backend.WaitForUploads(1)); backend.TakeUpload(0).completion(true);
        assert(WaitForState(manager, 10, ResidencyState::Resident));
        assert(manager.RequestResident(11));
        assert(backend.WaitForUploads(2)); backend.TakeUpload(1).completion(true);
        assert(WaitForState(manager, 11, ResidencyState::Resident));

        auto lease = manager.Acquire(10);
        assert(lease);
        assert(manager.MarkUsed(10, 9));
        assert(manager.RequestResident(12, 10));
        std::this_thread::sleep_for(40ms);
        assert(backend.EvictionCount() == 0);
        lease = {};
        std::this_thread::sleep_for(40ms);
        assert(backend.EvictionCount() == 0); // Fence is still outstanding.
        manager.UpdateCompletedFence(9);
        assert(backend.WaitForEvictions(1));
        auto eviction = backend.TakeEviction(0);
        assert(eviction.id == 10); // The only unpinned resource becomes eligible after its lease and fence retire.
        eviction.completion(true);
        assert(backend.WaitForUploads(3));
        backend.TakeUpload(2).completion(true);
        assert(WaitForState(manager, 12, ResidencyState::Resident));
        assert(manager.Snapshot(10).state == ResidencyState::Unloaded);
        assert(manager.Snapshot(11).state == ResidencyState::Resident);
        backend.autoCompleteEvictions = true;
        manager.Shutdown();
    }

    void TestPriorityEvictionPrecedesLruWithinClass()
    {
        FakeBackend backend;
        backend.autoCompleteEvictions = false;
        ResidencyManager manager(backend);
        assert(manager.SetBudget(ResourceClass::Texture, 80));
        assert(manager.Register(Resource(15, ResourceClass::Texture, 40, 1)));
        assert(manager.Register(Resource(16, ResourceClass::Texture, 40, 7)));
        assert(manager.Register(Resource(17, ResourceClass::Texture, 40, 3)));
        assert(manager.RequestResident(15));
        assert(backend.WaitForUploads(1)); backend.TakeUpload(0).completion(true);
        assert(WaitForState(manager, 15, ResidencyState::Resident));
        assert(manager.RequestResident(16));
        assert(backend.WaitForUploads(2)); backend.TakeUpload(1).completion(true);
        assert(WaitForState(manager, 16, ResidencyState::Resident));
        assert(manager.RequestResident(17));
        assert(backend.WaitForEvictions(1));
        auto eviction = backend.TakeEviction(0);
        assert(eviction.id == 15);
        eviction.completion(true);
        assert(backend.WaitForUploads(3)); backend.TakeUpload(2).completion(true);
        assert(WaitForState(manager, 17, ResidencyState::Resident));
        assert(manager.Snapshot(16).state == ResidencyState::Resident);
        backend.autoCompleteEvictions = true;
        manager.Shutdown();
    }

    void TestLruBreaksPriorityTies()
    {
        FakeBackend backend;
        backend.autoCompleteEvictions = false;
        ResidencyManager manager(backend);
        assert(manager.SetBudget(ResourceClass::GeometryBuffer, 80));
        assert(manager.Register(Resource(24, ResourceClass::GeometryBuffer, 40, 4)));
        assert(manager.Register(Resource(25, ResourceClass::GeometryBuffer, 40, 4)));
        assert(manager.Register(Resource(26, ResourceClass::GeometryBuffer, 40, 4)));
        assert(manager.RequestResident(24));
        assert(backend.WaitForUploads(1)); backend.TakeUpload(0).completion(true);
        assert(WaitForState(manager, 24, ResidencyState::Resident));
        assert(manager.RequestResident(25));
        assert(backend.WaitForUploads(2)); backend.TakeUpload(1).completion(true);
        assert(WaitForState(manager, 25, ResidencyState::Resident));
        assert(manager.RequestResident(24)); // Refresh 24 so 25 is the least-recently-used peer.
        assert(manager.RequestResident(26));
        assert(backend.WaitForEvictions(1));
        auto eviction = backend.TakeEviction(0);
        assert(eviction.id == 25);
        eviction.completion(true);
        assert(backend.WaitForUploads(3)); backend.TakeUpload(2).completion(true);
        assert(WaitForState(manager, 26, ResidencyState::Resident));
        backend.autoCompleteEvictions = true;
        manager.Shutdown();
    }

    void TestReloadWaitsForGpuFenceAndUsesNewGeneration()
    {
        FakeBackend backend;
        backend.autoCompleteEvictions = false;
        ResidencyManager manager(backend);
        assert(manager.SetBudget(ResourceClass::Mesh, 128));
        assert(manager.Register(Resource(20, ResourceClass::Mesh, 64)));
        assert(manager.RequestResident(20));
        assert(backend.WaitForUploads(1));
        const auto first = backend.TakeUpload(0);
        const auto firstGeneration = first.request.generation;
        first.completion(true);
        assert(WaitForState(manager, 20, ResidencyState::Resident));
        assert(manager.MarkUsed(20, 42));
        assert(manager.RequestReload(20));
        std::this_thread::sleep_for(40ms);
        assert(backend.EvictionCount() == 0);
        manager.UpdateCompletedFence(42);
        assert(backend.WaitForEvictions(1));
        auto eviction = backend.TakeEviction(0);
        assert(eviction.fence == 42);
        eviction.completion(true);
        assert(backend.WaitForUploads(2));
        auto second = backend.TakeUpload(1);
        assert(second.request.generation > firstGeneration);
        second.completion(true);
        assert(WaitForState(manager, 20, ResidencyState::Resident));
        assert(manager.Snapshot(20).generation == second.request.generation);
        backend.autoCompleteEvictions = true;
        manager.Shutdown();
    }

    void TestReloadDuringUploadNeverPublishesStaleGeneration()
    {
        FakeBackend backend;
        backend.autoCompleteEvictions = false;
        ResidencyManager manager(backend);
        assert(manager.SetBudget(ResourceClass::Texture, 128));
        assert(manager.Register(Resource(50, ResourceClass::Texture, 64)));
        assert(manager.RequestResident(50));
        assert(backend.WaitForUploads(1));
        auto first = backend.TakeUpload(0);
        const auto firstGeneration = first.request.generation;
        assert(manager.RequestReload(50));
        first.completion(true);
        first.completion(true); // Duplicate completion must not consume another operation's accounting.
        assert(WaitForState(manager, 50, ResidencyState::Resident));
        assert(!manager.Acquire(50));
        assert(!manager.MarkUsed(50, 77));
        assert(backend.WaitForEvictions(1));
        auto eviction = backend.TakeEviction(0);
        assert(eviction.id == 50);
        eviction.completion(true);
        assert(backend.WaitForUploads(2));
        auto second = backend.TakeUpload(1);
        assert(second.request.generation > firstGeneration);
        second.completion(true);
        assert(WaitForState(manager, 50, ResidencyState::Resident));
        backend.autoCompleteEvictions = true;
        manager.Shutdown();
    }

    void TestShutdownRetiresResidentAllocations()
    {
        FakeBackend backend;
        backend.autoCompleteEvictions = false;
        ResidencyManager manager(backend);
        assert(manager.SetBudget(ResourceClass::Shader, 64));
        assert(manager.Register(Resource(40, ResourceClass::Shader, 64)));
        assert(manager.RequestResident(40));
        assert(backend.WaitForUploads(1));
        backend.TakeUpload(0).completion(true);
        assert(WaitForState(manager, 40, ResidencyState::Resident));
        std::thread shutdown([&] { manager.Shutdown(); });
        assert(backend.WaitForEvictions(1));
        const auto retirement = backend.TakeEviction(0);
        assert(retirement.id == 40);
        retirement.completion(true);
        shutdown.join();
        assert(manager.Budget(ResourceClass::Shader) == 0);
    }

    void TestPinnedResourcesAreNotEvicted()
    {
        FakeBackend backend;
        ResidencyManager manager(backend);
        assert(manager.SetBudget(ResourceClass::RenderTarget, 32));
        assert(manager.Register(Resource(30, ResourceClass::RenderTarget, 32, -10, true)));
        assert(manager.Register(Resource(31, ResourceClass::RenderTarget, 32, 100)));
        assert(manager.RequestResident(30));
        assert(backend.WaitForUploads(1)); backend.TakeUpload(0).completion(true);
        assert(WaitForState(manager, 30, ResidencyState::Resident));
        assert(manager.RequestResident(31));
        std::this_thread::sleep_for(40ms);
        assert(backend.EvictionCount() == 0);
        assert(manager.Snapshot(31).state == ResidencyState::Queued);
        manager.Shutdown();
    }
}

int main()
{
    TestPerClassBudgetsAndAsyncUpload();
    TestPriorityLruEvictionHonorsLeaseAndFence();
    TestPriorityEvictionPrecedesLruWithinClass();
    TestLruBreaksPriorityTies();
    TestReloadWaitsForGpuFenceAndUsesNewGeneration();
    TestPinnedResourcesAreNotEvicted();
    TestShutdownRetiresResidentAllocations();
    TestReloadDuringUploadNeverPublishesStaleGeneration();
    return 0;
}
