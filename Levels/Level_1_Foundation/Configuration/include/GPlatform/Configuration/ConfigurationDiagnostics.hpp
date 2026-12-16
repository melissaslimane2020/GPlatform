#pragma once
#include <cstddef>
#include <string>
namespace GPlatform::Configuration { struct ConfigurationDiagnostics { std::size_t key_count{}; std::size_t serialized_bytes{}; std::size_t rejected_updates{}; std::string last_error; }; }

