#pragma once
#include <cstddef>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace GPlatform::Events::Distributed {
class SecurityProvider {
public:
    virtual ~SecurityProvider() = default;
    // Verifies an inbound proof against the identity of the remote sender.
    virtual bool Authenticate(std::string_view peer, std::span<const std::byte> proof) = 0;
    // Legacy providers retain historical behavior; distinct source/destination
    // providers override this to validate an outbound proof envelope.
    virtual bool AuthenticateOutbound(std::string_view peer, std::span<const std::byte> proof) {
        return Authenticate(peer, proof);
    }
    virtual bool Authorize(std::string_view peer, std::string_view topic) = 0;
    // True when UnprotectFrame verifies a proof carried inside the protected frame.
    virtual bool ProvidesEmbeddedAuthentication() const noexcept { return false; }
    virtual bool ProtectFrame(std::string_view, std::string_view,
        std::span<const std::byte>, std::span<const std::byte>,
        std::vector<std::byte>&, std::string& error) {
        error = "Frame protection is not implemented";
        return false;
    }
    virtual bool VerifyFrame(std::string_view, std::string_view,
        std::span<const std::byte>, std::span<const std::byte>, std::string& error) {
        error = "Frame authentication is not implemented";
        return false;
    }
    // Compatibility default for providers that authenticate without changing
    // bytes. Encryption providers must override this method to decrypt.
    virtual bool UnprotectFrame(std::string_view peer, std::string_view topic,
        std::span<const std::byte> proof, std::span<const std::byte> protectedFrame,
        std::vector<std::byte>& frame, std::string& error) {
        if (!VerifyFrame(peer, topic, proof, protectedFrame, error)) return false;
        frame.assign(protectedFrame.begin(), protectedFrame.end());
        return true;
    }
};
} // namespace GPlatform::Events::Distributed
