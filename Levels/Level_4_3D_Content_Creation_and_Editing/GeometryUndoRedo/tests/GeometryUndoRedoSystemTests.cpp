#include "GPlatform/Modeling/Geometry/UndoRedoStack.hpp"

#include <cstdlib>
#include <new>
#include <string>
#include <utility>

namespace
{
    bool g_failNextAllocation = false;
}

void* operator new(std::size_t size)
{
    if (size == 0)
        size = 1;
    if (g_failNextAllocation)
    {
        g_failNextAllocation = false;
        throw std::bad_alloc();
    }
    if (void* memory = std::malloc(size))
        return memory;
    throw std::bad_alloc();
}

void* operator new[](std::size_t size)
{
    return ::operator new(size);
}

void operator delete(void* memory) noexcept { std::free(memory); }
void operator delete[](void* memory) noexcept { ::operator delete(memory); }
void operator delete(void* memory, std::size_t) noexcept { std::free(memory); }
void operator delete[](void* memory, std::size_t) noexcept { ::operator delete(memory); }

namespace
{
    void Require(bool value)
    {
        if (!value)
            std::abort();
    }

    bool Same(const GPlatform::Modeling::Mesh& a, const GPlatform::Modeling::Mesh& b)
    {
        if (a.name != b.name || a.vertices.size() != b.vertices.size() || a.edges.size() != b.edges.size() ||
            a.faces.size() != b.faces.size() || a.indices != b.indices || a.selectedVertices != b.selectedVertices ||
            a.selectedEdges != b.selectedEdges || a.selectedFaces != b.selectedFaces ||
            a.selectionMode != b.selectionMode)
            return false;

        for (std::size_t i = 0; i < a.vertices.size(); ++i)
        {
            const auto& x = a.vertices[i];
            const auto& y = b.vertices[i];
            if (x.position.x != y.position.x || x.position.y != y.position.y || x.position.z != y.position.z ||
                x.normal.x != y.normal.x || x.normal.y != y.normal.y || x.normal.z != y.normal.z)
                return false;
        }
        for (std::size_t i = 0; i < a.faces.size(); ++i)
            if (a.faces[i].vertices != b.faces[i].vertices)
                return false;
        for (std::size_t i = 0; i < a.edges.size(); ++i)
            if (!(a.edges[i] == b.edges[i]))
                return false;
        return true;
    }

    void FailNextAllocation()
    {
        g_failNextAllocation = true;
    }
}

int main()
{
    using namespace GPlatform::Modeling;

    Mesh before = PrimitiveFactory::Cube(1.0f);
    before.name = "Before";
    before.SelectVertex(0);

    Mesh after = before;
    after.name = "After";
    after.vertices[0].position.x = 4.25f;
    after.RecalculateNormals();
    after.SelectFace(2);
    after.SetSelectionMode(SelectionMode::Face);

    UndoRedoStack history;
    Require(!history.Undo(after) && !history.Redo(after));
    history.Commit(before, after);
    Require(history.Size() == 1 && history.CanUndo() && !history.CanRedo());

    Mesh current = after;
    Require(history.Undo(current) && Same(current, before));
    Require(history.Redo(current) && Same(current, after));
    Require(history.Undo(current));

    // A failed commit must preserve the existing redo branch and live state.
    Mesh branch = current;
    branch.name = "Branch";
    branch.vertices[1].position.y = 7.0f;
    history.Commit(current, branch);
    Require(history.Size() == 1 && !history.CanRedo());
    Require(history.Undo(current) && Same(current, before));
    Require(history.Redo(current) && Same(current, branch));

    // Failure while reserving the command vector must leave an empty
    // history unchanged as well.
    UndoRedoStack reserveFailure;
    Mesh emptyBefore;
    Mesh emptyAfter;
    bool allocationFailed = false;
    FailNextAllocation();
    try
    {
        reserveFailure.Commit(emptyBefore, emptyAfter);
    }
    catch (const std::bad_alloc&)
    {
        allocationFailed = true;
    }
    Require(allocationFailed);
    Require(reserveFailure.Size() == 0 && !reserveFailure.CanUndo() && !reserveFailure.CanRedo());
    reserveFailure.Commit(emptyBefore, emptyAfter);
    Require(reserveFailure.Size() == 1 && reserveFailure.CanUndo());

    UndoRedoStack commitFailure;
    Mesh state1 = before;
    state1.name = "State 1";
    Mesh state2 = state1;
    state2.name = "State 2";
    commitFailure.Commit(before, state1);
    commitFailure.Commit(state1, state2);
    Mesh live = state1;
    Require(commitFailure.Undo(live) && Same(live, state1));
    const std::size_t originalSize = commitFailure.Size();

    Mesh replacement = state1;
    replacement.name = "Replacement";
    allocationFailed = false;
    FailNextAllocation();
    try
    {
        commitFailure.Commit(state1, replacement);
    }
    catch (const std::bad_alloc&)
    {
        allocationFailed = true;
    }
    Require(allocationFailed);
    Require(commitFailure.Size() == originalSize && commitFailure.CanRedo());
    Require(Same(live, state1));
    Require(commitFailure.Redo(live) && Same(live, state2));

    // Undo/Redo restoration failures must leave both cursor and target intact.
    UndoRedoStack restoreFailure;
    restoreFailure.Commit(before, after);
    Mesh target = after;
    allocationFailed = false;
    FailNextAllocation();
    try
    {
        (void)restoreFailure.Undo(target);
    }
    catch (const std::bad_alloc&)
    {
        allocationFailed = true;
    }
    Require(allocationFailed);
    Require(Same(target, after) && restoreFailure.CanUndo() && !restoreFailure.CanRedo());
    Require(restoreFailure.Undo(target) && Same(target, before));

    allocationFailed = false;
    FailNextAllocation();
    try
    {
        (void)restoreFailure.Redo(target);
    }
    catch (const std::bad_alloc&)
    {
        allocationFailed = true;
    }
    Require(allocationFailed);
    Require(Same(target, before) && !restoreFailure.CanUndo() && restoreFailure.CanRedo());
    Require(restoreFailure.Redo(target) && Same(target, after));

    // Capacity boundary: only the newest two entries remain undoable.
    UndoRedoStack bounded(2);
    Mesh s0 = PrimitiveFactory::Cube(), s1 = s0, s2 = s0, s3 = s0;
    s1.name = "1";
    s2.name = "2";
    s3.name = "3";
    bounded.Commit(s0, s1);
    bounded.Commit(s1, s2);
    bounded.Commit(s2, s3);
    Require(bounded.Size() == 2);
    current = s3;
    Require(bounded.Undo(current) && Same(current, s2));
    Require(bounded.Undo(current) && Same(current, s1));
    Require(!bounded.CanUndo());

    UndoRedoStack disabled(0);
    disabled.Commit(s0, s1);
    Require(disabled.Size() == 0 && !disabled.CanUndo() && !disabled.CanRedo());

    // Long operation sequence repeatedly crosses the eviction boundary.
    UndoRedoStack stress(32);
    Mesh stressState = PrimitiveFactory::Cube();
    for (int i = 0; i < 512; ++i)
    {
        Mesh next = stressState;
        next.name = std::to_string(i);
        stress.Commit(stressState, next);
        stressState = std::move(next);
        Require(stress.Size() <= stress.Capacity());
    }
    Require(stress.Size() == 32 && stress.CanUndo() && !stress.CanRedo());
    for (int i = 0; i < 32; ++i)
        Require(stress.Undo(stressState));
    Require(!stress.CanUndo() && stress.CanRedo());
    for (int i = 0; i < 32; ++i)
        Require(stress.Redo(stressState));
    Require(stress.CanUndo() && !stress.CanRedo());

    // Large retained snapshots exercise the configured history bound under
    // substantially higher allocation pressure than primitive-sized meshes.
    Mesh large = PrimitiveFactory::Cube(1.0f);
    const auto seedVertex = large.vertices.front();
    for (int i = 0; i < 8192; ++i)
        large.vertices.push_back(seedVertex);

    UndoRedoStack memoryBounded(2);
    for (int i = 0; i < 8; ++i)
    {
        Mesh next = large;
        next.name = std::to_string(i);
        memoryBounded.Commit(large, next);
        Require(memoryBounded.Size() <= memoryBounded.Capacity());
    }
    Require(memoryBounded.Size() == 2);
    memoryBounded.Clear();
    Require(memoryBounded.Size() == 0 && !memoryBounded.CanUndo() && !memoryBounded.CanRedo());

    history.Clear();
    Require(history.Size() == 0 && !history.CanUndo() && !history.CanRedo());
    return 0;
}
