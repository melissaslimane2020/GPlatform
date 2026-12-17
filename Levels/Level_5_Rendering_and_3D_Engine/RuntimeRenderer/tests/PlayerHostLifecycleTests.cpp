#include "GPlatform/Player/PlayerHost.hpp"

#include <cassert>
#include <cstdlib>

int main()
{
    using GPlatform::Player::PlayerHost;

    {
        PlayerHost host;
        assert(!host.IsInitialized());
        assert(!host.IsRunning());
        assert(host.Window() == nullptr);
        assert(host.Runtime().GetState() == GPlatform::Runtime::GameRuntimeState::Uninitialized);

        // Invalid startup inputs must fail before acquiring COM, runtime, window,
        // renderer or temporary package resources.
        assert(!host.Initialize(nullptr, SW_SHOW, std::filesystem::path{}));
        assert(!host.LastError().empty());
        assert(!host.IsInitialized());
        assert(!host.IsRunning());
        assert(host.Window() == nullptr);
        assert(host.Runtime().GetState() == GPlatform::Runtime::GameRuntimeState::Uninitialized);

        assert(!host.Start());
        assert(host.Run() == EXIT_FAILURE);
        assert(!host.PumpFrame(1.0 / 60.0));
        assert(!host.PumpFrame(-1.0));
        host.Stop();
        host.RequestStop();
        assert(!host.IsRunning());
        host.Shutdown();
        host.Shutdown(); // shutdown is idempotent
    }

    {
        PlayerHost host;
        assert(!host.IsInitialized());
        assert(!host.IsRunning());
        host.Shutdown();
    }

    return EXIT_SUCCESS;
}
