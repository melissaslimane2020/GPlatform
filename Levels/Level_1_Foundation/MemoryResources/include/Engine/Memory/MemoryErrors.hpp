#pragma once
#include <stdexcept>
namespace Engine {
class MemoryError:public std::runtime_error { public: using std::runtime_error::runtime_error; };
class AllocationError final:public MemoryError { public: using MemoryError::MemoryError; };
class MemoryBudgetExceeded final:public MemoryError { public: using MemoryError::MemoryError; };
class InvalidResourceHandle final:public MemoryError { public: InvalidResourceHandle():MemoryError("stale, invalid, or wrong-type resource handle"){} };
}
