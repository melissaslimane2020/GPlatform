#include "Engine/Configuration/ConfigStore.hpp"
#include "Engine/Serialization/BinaryArchive.hpp"
#include "Engine/Plugins/PluginABI.hpp"

#include <cstddef>
#include <cstdint>
#include <cstring>
#include <span>
#include <string_view>

extern "C" int LLVMFuzzerTestOneInput(const std::uint8_t* data, std::size_t size) {
    constexpr std::size_t kMaximumInput = 1024u * 1024u;
    if (size > kMaximumInput || (data == nullptr && size != 0)) return 0;
    static constexpr std::uint8_t kEmptyInput = 0;
    if (data == nullptr) data = &kEmptyInput;

    const auto* bytes = reinterpret_cast<const std::byte*>(data);
    const std::string_view text(reinterpret_cast<const char*>(data), size);
    auto parsed = Engine::ConfigStore::parse(text);
    if (parsed) {
        const auto serialized = parsed.value().serialize();
        auto round_trip = Engine::ConfigStore::parse(serialized);
        if (round_trip) (void)round_trip.value().size();
    }

    if (size >= sizeof(Engine::PluginAbiDescriptor)) {
        Engine::PluginAbiDescriptor descriptor{};
        std::memcpy(&descriptor, bytes, sizeof(descriptor));
        (void)Engine::is_plugin_abi_compatible(descriptor);
    }

    Engine::BinaryReader reader(std::span<const std::byte>(bytes, size));
    (void)reader.read_string(kMaximumInput);
    (void)reader.read<std::uint8_t>();
    (void)reader.read<std::uint32_t>();
    return 0;
}
