# Integration guide
Add the Events subdirectory before targets that link it, then link GPlatform::Events. Include Levels/Level_1_Foundation/EventBus/Events.hpp for the public umbrella or the narrow header required. The target is C++20 and exports its include directory.

World and ResourceManager should publish domain-owned event structs through an injected Events::EventBus reference. Do not let those systems own a second global bus. Runtime should create one bus, inject it into systems, stop producers before shutting down the bus, and drain or discard queued events according to an explicit shutdown policy. Existing Core/Engine consumers still require migration and compatibility review.
