#include "GPlatform/Configuration/Configuration.hpp"

// Compatibility translation unit retained for downstream build manifests.
// The former GPlatform::Core configuration implementation duplicated parsing,
// validation, persistence, and secret handling. Those responsibilities now live
// exclusively in GPlatform::Configuration::ConfigurationService and its
// ConfigurationStore / ConfigurationDeserializer pipeline. Legacy on-disk
// formats are imported by the modern deserializer and rewritten atomically by
// the modern file store during ConfigurationService::Load().
