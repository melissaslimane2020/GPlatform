#pragma once
#include <cstdint>
#include <memory>
#include <mutex>
#include <string>
#include <vector>

namespace GPlatform::Configuration {

enum class ConfigurationAuditResult { Allowed, Denied, Succeeded, Failed };

struct ConfigurationAuditEvent {
    std::uint64_t timestamp_unix_ms{0};
    std::string principal;
    std::string organization;
    std::string tenant;
    std::string action;
    std::string resource;
    ConfigurationAuditResult result{ConfigurationAuditResult::Denied};
    std::string reason;
    std::string correlation_id;
    std::uint64_t revision{0};
};

class ConfigurationAuditStore {
public:
    virtual ~ConfigurationAuditStore() = default;
    virtual bool IsDurable() const noexcept { return false; }
    virtual bool Append(const ConfigurationAuditEvent& event, std::string& error) = 0;
    virtual std::vector<ConfigurationAuditEvent> Query(std::uint64_t from_unix_ms,
        std::uint64_t to_unix_ms, std::size_t limit, std::string& error) const = 0;
    virtual bool PruneBefore(std::uint64_t cutoff_unix_ms, std::string& error) = 0;
    virtual bool Export(std::uint64_t from_unix_ms, std::uint64_t to_unix_ms,
        std::string& output, std::string& error) const = 0;
};

std::shared_ptr<ConfigurationAuditStore> CreateFileConfigurationAuditStore(std::string path);

} // namespace GPlatform::Configuration
