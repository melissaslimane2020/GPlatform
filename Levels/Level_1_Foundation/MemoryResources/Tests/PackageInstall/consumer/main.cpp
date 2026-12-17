#include <Engine/Memory/MemoryManager.hpp>
#include <Engine/Memory/Resources/ResourceManager.hpp>
#include <GPlatform/Audio/FixedMemoryPool.hpp>

int main() {
    Engine::MemoryManager memory(1024);
    if (!memory.create_arena("external-consumer", 128)) return 1;
    if (memory.resource_snapshot().global_used != 128) return 2;

    Engine::ResourceManager resources;
    const auto handle = resources.create<int>(42);
    const auto resource = resources.get(handle);
    if (!resource || *resource != 42) return 3;

    GPlatform::Audio::FixedMemoryPool pool;
    if (!pool.Initialize(16, 2, 16)) return 4;
    void* block = pool.TryAcquire();
    if (!block || !pool.Release(block) || !pool.Reset()) return 5;
    return 0;
}
