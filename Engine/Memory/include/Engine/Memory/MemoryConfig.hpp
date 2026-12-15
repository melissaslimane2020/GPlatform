#pragma once
#include <cstddef>
namespace Engine { struct MemoryConfig final { std::size_t global_budget{256u*1024u*1024u}; std::size_t default_arena_size{4u*1024u*1024u}; std::size_t max_resource_count{1u<<20}; bool collect_allocation_traces{}; bool validate_on_free{}; }; }
