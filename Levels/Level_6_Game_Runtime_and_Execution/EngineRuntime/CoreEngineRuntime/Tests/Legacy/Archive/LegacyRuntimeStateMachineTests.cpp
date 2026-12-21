#include "GPlatform/Core/StateMachine.hpp"

#include <cassert>
#include <string>
#include <utility>
#include <vector>

enum class State { Uninitialized, Initializing, Ready, SceneLoaded, Running, Stopping };

int main()
{
    using Machine = GPlatform::Core::StateMachine<State>;
    Machine machine(State::Uninitialized, {
        {State::Uninitialized, State::Initializing},
        {State::Initializing, State::Ready},
        {State::Initializing, State::Uninitialized},
        {State::Ready, State::SceneLoaded},
        {State::Ready, State::Running},
        {State::SceneLoaded, State::Running},
        {State::Running, State::SceneLoaded},
        {State::Running, State::Ready},
        {State::Ready, State::Stopping},
        {State::SceneLoaded, State::Stopping},
        {State::Stopping, State::Uninitialized}
    });

    std::string error;
    assert(machine.Current() == State::Uninitialized);
    assert(!machine.TryTransition(State::Running, &error));
    assert(!error.empty());
    assert(machine.Current() == State::Uninitialized);
    assert(machine.TransitionCount() == 0);
    assert(machine.History().empty());

    assert(machine.TryTransition(State::Initializing));
    assert(machine.TryTransition(State::Ready));
    assert(machine.TryTransition(State::SceneLoaded));
    assert(machine.TryTransition(State::Running));
    assert(!machine.TryTransition(State::Initializing, &error));
    assert(machine.Current() == State::Running);
    assert(machine.TransitionCount() == 3);

    assert(machine.TryTransition(State::SceneLoaded));
    assert(machine.TryTransition(State::Stopping));
    assert(machine.TryTransition(State::Uninitialized));
    assert(machine.History().size() == 6);
    for (std::size_t i = 0; i < machine.History().size(); ++i)
        assert(machine.History()[i].sequence == i + 1);

    machine.Reset(State::Uninitialized);
    assert(machine.Current() == State::Uninitialized);
    assert(machine.History().empty());
    assert(machine.TransitionCount() == 0);
    return 0;
}
