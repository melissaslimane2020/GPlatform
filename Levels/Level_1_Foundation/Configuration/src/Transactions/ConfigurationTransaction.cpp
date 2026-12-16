#include "GPlatform/Configuration/ConfigurationTransaction.hpp"
// Transaction mutation is value-semantic and implemented inline; this translation unit anchors the module.
namespace GPlatform::Configuration { static_assert(sizeof(ConfigurationTransaction)>0); }

