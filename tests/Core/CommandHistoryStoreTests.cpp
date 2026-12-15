#include "GPlatform/Scene/CommandHistoryStore.hpp"

#include <cassert>
#include <filesystem>
#include <string>

using namespace GPlatform::Scene;

int main()
{
    const auto path = std::filesystem::temp_directory_path() / "GPlatformCommandHistoryTests.gph";
    std::error_code ignored;
    std::filesystem::remove(path, ignored);

    CommandHistoryStore store(path);
    CommandHistoryRecord first;
    first.command = "move x=1 y=0 z=2";
    first.targetId = "42";
    first.summary = "1 applied";
    first.outcome = CommandHistoryOutcome::Succeeded;
    first.parsedCommands = 1;
    first.appliedCommands = 1;
    first.diagnostics.push_back("line 1: no warnings");
    assert(store.Append(first));

    CommandHistoryRecord second;
    second.command = u8"أنشئ كائن name=جندي";
    second.targetId = "0";
    second.summary = "parse rejected";
    second.outcome = CommandHistoryOutcome::Rejected;
    second.rejectedCommands = 1;
    assert(store.Append(second));

    // A new store instance simulates editor restart and reloads persisted data.
    CommandHistoryStore reopened(path);
    std::string error;
    const auto records = reopened.ReadAll(&error);
    assert(error.empty() && records.size() == 2);
    assert(records[0].id == 1 && records[1].id == 2);
    assert(records[0].command == first.command);
    assert(records[0].diagnostics.size() == 1);
    assert(records[1].command == second.command);
    assert(records[1].outcome == CommandHistoryOutcome::Rejected);

    const auto matches = reopened.Search("MOVE", &error);
    assert(error.empty() && matches.size() == 1 && matches.front().id == 1);
    assert(reopened.Clear(&error));
    assert(error.empty() && reopened.ReadAll().empty());

    std::filesystem::remove(path, ignored);
    return 0;
}
