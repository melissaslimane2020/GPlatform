#include "GPlatform/Scene/WorldResourceOwnership.hpp"
#include "GPlatform/Scene/WorldRuntimeIsolation.hpp"

#include <cstdlib>
#include <functional>
#include <iostream>
#include <memory>
#include <stdexcept>
#include <string>

namespace
{
    using namespace GPlatform::Scene;

    struct TextureResource
    {
        explicit TextureResource(int* destroyedCount) : destroyed(destroyedCount) {}
        ~TextureResource() { if (destroyed) ++*destroyed; }
        int* destroyed = nullptr;
        int payload = 42;
    };

    void Require(bool condition, const char* message)
    {
        if (!condition) throw std::runtime_error(message);
    }

    void TestExplicitOwnershipAndTypedLeases()
    {
        World owner;
        World borrower;
        World duplicateClaimant;
        WorldResourceOwnership ownership;
        int destroyed = 0;
        auto texture = std::make_shared<TextureResource>(&destroyed);

        Require(ownership.RegisterOwner(owner, "textures/hero/albedo", texture),
            "World could not adopt a resource.");
        Require(!ownership.Acquire<TextureResource>(borrower, "textures/hero/albedo"),
            "An unregistered borrower world was allowed to acquire a resource.");
        Require(!ownership.RegisterOwner(duplicateClaimant, "textures/hero/albedo", texture),
            "A second world adopted an existing resource key.");
        Require(!ownership.Acquire<TextureResource>(duplicateClaimant, "textures/hero/albedo"),
            "A failed duplicate owner registration authorized the claimant as a borrower.");
        Require(ownership.RegisterWorld(borrower), "Borrower world identity could not be registered.");
        Require(!ownership.RegisterOwner(owner, "textures/hero/albedo", texture),
            "Duplicate resource identity was accepted.");
        Require(ownership.IsOwnedBy("textures/hero/albedo", owner.GetWorldId()),
            "Ownership record does not identify the owning world.");
        Require(!ownership.Acquire<int>(borrower, "textures/hero/albedo"),
            "A mismatched resource type was accepted.");

        auto lease = ownership.Acquire<TextureResource>(borrower, "textures/hero/albedo");
        Require(lease && lease->payload == 42, "Borrower could not acquire a typed resource lease.");
        Require(ownership.Stats().activeLeases == 1, "Lease accounting is incorrect.");

        ownership.ReleaseWorld(owner.GetWorldId());
        Require(!ownership.IsOwnedBy("textures/hero/albedo", owner.GetWorldId()),
            "Released world still owns the resource.");
        Require(ownership.ResourceCount() == 1 &&
            ownership.Stats().pendingReleaseResources == 1,
            "Resource was reclaimed while another world still held a lease.");
        Require(destroyed == 0 && lease->payload == 42,
            "Borrowed resource became invalid during deferred release.");

        lease.Reset();
        Require(ownership.ResourceCount() == 0 && ownership.Stats().activeLeases == 0,
            "Final lease release did not reclaim the resource.");
        texture.reset();
        Require(destroyed == 1, "Resource destructor did not run exactly once.");
        ownership.UnregisterWorld(borrower);
        Require(!ownership.IsRegisteredWorld(borrower) &&
            !ownership.Acquire<TextureResource>(borrower, "textures/hero/albedo"),
            "An unregistered borrower identity remained authorized.");
    }

    void TestLifecycleBoundReleaseAndWorldIsolation()
    {
        WorldLifecycleManager ownerLifecycle;
        WorldLifecycleManager otherLifecycle;
        WorldResourceOwnership ownership;
        int ownerDestroyed = 0;
        int otherDestroyed = 0;

        Require(ownerLifecycle.Create() && otherLifecycle.Create(),
            "Lifecycle worlds could not be created.");
        Require(ownership.BindToLifecycle(ownerLifecycle),
            "Resource ownership could not bind to world lifecycle.");
        Require(ownership.BindToLifecycle(otherLifecycle),
            "Second world lifecycle binding failed.");

        Require(ownerLifecycle.AddInitializer([&](World& world, std::string&)
        {
            return ownership.RegisterOwner(world, "world-a/mesh",
                std::make_shared<TextureResource>(&ownerDestroyed));
        }), "Owner resource initializer could not be registered.");
        Require(otherLifecycle.AddInitializer([&](World& world, std::string&)
        {
            return ownership.RegisterOwner(world, "world-b/mesh",
                std::make_shared<TextureResource>(&otherDestroyed));
        }), "Second resource initializer could not be registered.");

        Require(ownerLifecycle.Initialize() && otherLifecycle.Initialize(),
            "World resource initialization failed.");
        const auto ownerId = ownerLifecycle.GetWorld()->GetWorldId();
        const auto otherId = otherLifecycle.GetWorld()->GetWorldId();
        Require(ownership.IsOwnedBy("world-a/mesh", ownerId) &&
            ownership.IsOwnedBy("world-b/mesh", otherId),
            "Independent worlds do not retain separate resource ownership.");

        Require(ownerLifecycle.Stop(), "Owner world could not stop.");
        Require(ownerDestroyed == 1 && otherDestroyed == 0,
            "Stopping one world did not release only its own resources.");
        Require(ownership.ResourceCount() == 1,
            "World cleanup removed another world's resource.");
        Require(otherLifecycle.Shutdown(), "Other world shutdown failed.");
        Require(otherDestroyed == 1 && ownership.ResourceCount() == 0,
            "Final world shutdown did not release its owned resources.");
    }

    struct ReentrantResource
    {
        explicit ReentrantResource(std::function<void()> callback)
            : onDestroy(std::move(callback)) {}
        ~ReentrantResource() { if (onDestroy) onDestroy(); }
        std::function<void()> onDestroy;
    };

    void TestResourceDestructorsRunOutsideOwnershipLock()
    {
        World owner;
        World borrower;
        WorldResourceOwnership ownership;
        int destructorCalls = 0;

        auto immediate = std::make_shared<ReentrantResource>([&]
        {
            ++destructorCalls;
            (void)ownership.ResourceCount();
        });
        auto deferred = std::make_shared<ReentrantResource>([&]
        {
            ++destructorCalls;
            (void)ownership.ResourceCount();
        });

        Require(ownership.RegisterOwner(owner, "reentrant/immediate", immediate),
            "Immediate reentrant resource registration failed.");
        Require(ownership.RegisterOwner(owner, "reentrant/deferred", deferred),
            "Deferred reentrant resource registration failed.");
        Require(ownership.RegisterWorld(borrower), "Reentrant borrower identity registration failed.");
        auto lease = ownership.Acquire<ReentrantResource>(borrower, "reentrant/deferred");
        Require(static_cast<bool>(lease), "Could not acquire reentrant resource lease.");
        immediate.reset();
        deferred.reset();

        ownership.ReleaseWorld(owner.GetWorldId());
        Require(destructorCalls == 1 && ownership.ResourceCount() == 1,
            "World release did not reclaim unleased resources outside the ownership lock.");
        lease.Reset();
        Require(destructorCalls == 2 && ownership.ResourceCount() == 0,
            "Final lease release did not reclaim deferred resources outside the ownership lock.");
    }

    void TestRuntimeTickIsBoundToItsWorldPartition()
    {
        WorldLifecycleManager first;
        WorldLifecycleManager second;
        WorldRuntimeIsolation isolation;
        std::uint64_t firstObserved = 0;
        std::uint64_t secondObserved = 0;
        std::uint64_t firstInitializerWorld = 0;
        bool firstResourceAcquiredInTick = false;
        int isolatedResourceDestroyed = 0;

        Require(first.Create() && second.Create(), "Runtime isolation worlds could not be created.");
        Require(isolation.RegisterWorld(first) && isolation.RegisterWorld(second),
            "Runtime isolation partitions could not be registered.");
        Require(first.AddInitializer([&](World& world, std::string&)
        {
            firstInitializerWorld = WorldRuntimeIsolation::CurrentWorldId();
            return isolation.RegisterResource(world.GetWorldId(), world, "private/mesh",
                std::make_shared<TextureResource>(&isolatedResourceDestroyed));
        }), "First world resource initializer could not be registered.");
        Require(first.RegisterSystem("observe-first", 0, [&](World& world, float)
        {
            firstObserved = WorldRuntimeIsolation::CurrentWorldId();
            auto lease = isolation.AcquireResource<TextureResource>(
                world.GetWorldId(), world, "private/mesh");
            firstResourceAcquiredInTick = static_cast<bool>(lease);
        }), "First world observer system could not be registered.");
        Require(second.RegisterSystem("observe-second", 0, [&](World&, float)
        {
            secondObserved = WorldRuntimeIsolation::CurrentWorldId();
        }), "Second world observer system could not be registered.");
        Require(isolation.Initialize(first) && isolation.Initialize(second),
            "Runtime isolation worlds could not be initialized.");
        const auto firstId = first.GetWorld()->GetWorldId();
        const auto secondId = second.GetWorld()->GetWorldId();
        Require(firstInitializerWorld == firstId,
            "World initialization callbacks did not run inside their sandbox.");
        Require(!isolation.AcquireResource<TextureResource>(
            firstId, *first.GetWorld(), "private/mesh"),
            "Resource borrowing was allowed outside the owning world scope.");
        Require(first.Start() && second.Start(), "Runtime isolation worlds could not start.");

        Require(isolation.Tick(first, 1.0f), "First isolated world tick failed.");
        Require(firstResourceAcquiredInTick,
            "A world could not acquire its own resource inside its runtime scope.");
        Require(firstObserved == firstId && WorldRuntimeIsolation::CurrentWorldId() == 0,
            "First world execution escaped its isolation scope.");
        Require(isolation.Tick(second, 1.0f), "Second isolated world tick failed.");
        Require(secondObserved == secondId && WorldRuntimeIsolation::CurrentWorldId() == 0,
            "Second world execution escaped its isolation scope.");

        bool rejectedCrossWorldNesting = false;
        {
            auto firstScope = isolation.Enter(firstId);
            try { auto invalid = isolation.Enter(secondId); (void)invalid; }
            catch (const std::logic_error&) { rejectedCrossWorldNesting = true; }
        }
        Require(rejectedCrossWorldNesting,
            "Nested execution was allowed to cross world boundaries.");
        Require(isolation.Shutdown(first) && isolation.Shutdown(second),
            "Runtime isolation lifecycle cleanup failed.");
        Require(isolatedResourceDestroyed == 1,
            "World shutdown did not release the resource owned by its sandbox.");
        Require(isolation.PartitionCount() == 2,
            "World shutdown unexpectedly destroyed the isolation manager's partition records.");
        isolation.UnregisterWorld(firstId);
        isolation.UnregisterWorld(secondId);
        Require(isolation.PartitionCount() == 0,
            "Explicit world unregistration did not release all partitions.");
    }

}

int main()
{
    try
    {
        TestExplicitOwnershipAndTypedLeases();
        std::cout << "PASS explicit world ownership, typed borrowing, deferred reclamation\n";
        TestLifecycleBoundReleaseAndWorldIsolation();
        std::cout << "PASS lifecycle-bound cleanup and multi-world ownership isolation\n";
        TestResourceDestructorsRunOutsideOwnershipLock();
        std::cout << "PASS resource destructors execute outside ownership locks\n";
        TestRuntimeTickIsBoundToItsWorldPartition();
        std::cout << "PASS runtime ticks execute inside isolated world scopes\n";
        return EXIT_SUCCESS;
    }
    catch (const std::exception& error)
    {
        std::cerr << "FAIL world resource ownership: " << error.what() << '\n';
        return EXIT_FAILURE;
    }
}
