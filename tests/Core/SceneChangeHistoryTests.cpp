#include "GPlatform/Scene/SceneChangeHistory.hpp"

#include <cassert>
#include <string>
#include <vector>

using namespace GPlatform::Scene;

int main()
{
    SceneChangeHistory history(8);
    int position = 0;
    auto makeChange = [&](int before, int after, std::string label)
    {
        return SceneChangeCommand{
            "Transform", "entity-1", "position.x", std::move(label),
            [&position, after] { position = after; return true; },
            [&position, before] { position = before; return true; }
        };
    };

    assert(history.Apply(makeChange(0, 10, "Move to 10")) == SceneChangeStatus::Applied);
    assert(position == 10 && history.CanUndo() && !history.CanRedo());
    history.MarkSaved();
    assert(!history.IsModified());

    assert(history.Apply(makeChange(10, 20, "Move to 20")) == SceneChangeStatus::Applied);
    assert(position == 20 && history.IsModified());
    assert(history.Undo() == SceneChangeStatus::Undone);
    assert(position == 10 && history.CanRedo() && !history.IsModified());
    assert(history.Redo() == SceneChangeStatus::Redone);
    assert(position == 20 && history.IsModified());

    assert(history.Undo() == SceneChangeStatus::Undone);
    assert(position == 10);
    assert(history.Apply(makeChange(10, 30, "New branch")) == SceneChangeStatus::Applied);
    assert(position == 30 && !history.CanRedo());

    // A multi-operation transaction is one undo step and rolls back if a
    // later operation refuses to apply.
    std::vector<SceneChangeCommand> batch;
    batch.push_back(makeChange(30, 40, "First"));
    batch.push_back(makeChange(40, 50, "Second"));
    assert(history.ApplyBatch(std::move(batch), "Move twice") == SceneChangeStatus::Applied);
    assert(position == 50 && history.UndoCount() == 3);
    assert(history.Undo() == SceneChangeStatus::Undone && position == 30);
    assert(history.Redo() == SceneChangeStatus::Redone && position == 50);

    std::vector<SceneChangeCommand> failing;
    failing.push_back(makeChange(50, 60, "Temporary"));
    failing.push_back(SceneChangeCommand{
        "Transform", "entity-1", "position.x", "Reject",
        [] { return false; }, [] { return true; }
    });
    const auto previousCount = history.UndoCount();
    assert(history.ApplyBatch(std::move(failing)) == SceneChangeStatus::Failed);
    assert(position == 50 && history.UndoCount() == previousCount);

    assert(history.Records().back().operationCount == 2);
    history.Clear();
    assert(!history.CanUndo() && !history.CanRedo() && !history.IsModified());
    return 0;
}
