#include "GPlatform/Scene/WorldResourceOwnership.hpp"

#include <cstdlib>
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
        WorldResourceOwnership ownership;
        int destroyed = 0;
        auto texture = std::make_shared<TextureResource>(&destroyed);

        Require(ownership.RegisterOwner(owner, "textures/hero/albedo", texture),
            "World could not adopt a resource.");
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
}

int main()
{
    try
    {
        TestExplicitOwnershipAndTypedLeases();
        std::cout << "PASS explicit world ownership, typed borrowing, deferred reclamation\n";
        TestLifecycleBoundReleaseAndWorldIsolation();
        std::cout << "PASS lifecycle-bound cleanup and multi-world ownership isolation\n";
        return EXIT_SUCCESS;
    }
    catch (const std::exception& error)
    {
        std::cerr << "FAIL world resource ownership: " << error.what() << '\n';
        return EXIT_FAILURE;
    }
}
