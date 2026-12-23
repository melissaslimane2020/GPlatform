#include <cassert>
#include <string>
#include <utility>
#include <vector>

#include "GPlatform/Subsystems/Subsystems.hpp"

using namespace GPlatform::Subsystems;

namespace {
SubsystemId id(const char* value) { return SubsystemId{value}; }

SubsystemDescriptor descriptor(
    const char* name,
    std::vector<SubsystemDependency> dependencies = {},
    SubsystemVersion version = {}) {
    SubsystemDescriptor result;
    result.id = id(name);
    result.version = version;
    result.dependencies = std::move(dependencies);
    result.lifecycle.initialize = [] { return Result<void>::Success(); };
    result.lifecycle.start = [] { return Result<void>::Success(); };
    result.lifecycle.stop = [] {};
    result.lifecycle.shutdown = [] {};
    return result;
}

void testGraphConstructionAndStableTopologicalOrder() {
    SubsystemDependencyGraph graph;
    assert(graph.AddNode(id("renderer")));
    assert(graph.AddNode(id("assets")));
    assert(graph.AddNode(id("foundation")));
    assert(graph.AddDependency(id("renderer"), id("assets")));
    assert(graph.AddDependency(id("assets"), id("foundation")));

    const auto plan = graph.BuildPlan();
    assert(plan);
    assert((plan.Value().startup_order == std::vector<SubsystemId>{
        id("foundation"), id("assets"), id("renderer")}));
    assert((plan.Value().shutdown_order == std::vector<SubsystemId>{
        id("renderer"), id("assets"), id("foundation")}));
    assert(plan.Value().stages.size() == 3);
    assert(plan.Value().ordering_reasons.at(id("renderer")).front() == id("assets"));
    assert(plan.Value().dependents.at(id("assets")).front() == id("renderer"));

    const auto duplicateNode = graph.AddNode(id("assets"));
    assert(!duplicateNode && duplicateNode.Error().code == ErrorCode::AlreadyExists);
    const auto duplicateEdge = graph.AddDependency(id("renderer"), id("assets"));
    assert(!duplicateEdge && duplicateEdge.Error().code == ErrorCode::AlreadyExists);
    const auto unknownEndpoint = graph.AddDependency(id("renderer"), id("missing"));
    assert(!unknownEndpoint && unknownEndpoint.Error().code == ErrorCode::NotFound);
    const auto selfEdge = graph.AddDependency(id("renderer"), id("renderer"));
    assert(!selfEdge && selfEdge.Error().code == ErrorCode::CycleDetected);
}

void testCycleRejectionIsTransactional() {
    SubsystemDependencyGraph graph;
    assert(graph.AddNode(id("alpha")));
    assert(graph.AddNode(id("beta")));
    assert(graph.AddNode(id("independent")));
    assert(graph.AddDependency(id("alpha"), id("beta")));

    const auto cycle = graph.AddDependency(id("beta"), id("alpha"));
    assert(!cycle && cycle.Error().code == ErrorCode::CycleDetected);
    assert(graph.Edges().at(id("beta")).empty());
    const auto sorted = TopologicalSorter::Sort(graph);
    assert(sorted && sorted.Value().size() == 3);
}

void testNodeRemovalAlsoRemovesIncidentEdges() {
    SubsystemDependencyGraph graph;
    assert(graph.AddNode(id("provider")));
    assert(graph.AddNode(id("consumer")));
    assert(graph.AddDependency(id("consumer"), id("provider")));
    assert(graph.RemoveNode(id("provider")));
    assert(graph.Edges().find(id("provider")) == graph.Edges().end());
    assert(graph.Edges().at(id("consumer")).empty());
    const auto missing = graph.RemoveNode(id("provider"));
    assert(!missing && missing.Error().code == ErrorCode::NotFound);
    assert(graph.BuildPlan());
}

void testDescriptorBuilderAndValidation() {
    const auto provider = descriptor("provider", {}, {2, 1, 0});
    const auto consumer = descriptor("consumer", {
        {id("provider"), DependencyKind::Required,
         SubsystemVersion{2, 0, 0}, SubsystemVersion{2, 9, 9}}});
    const std::vector<SubsystemDescriptor> descriptors{consumer, provider};
    assert(DependencyValidator::Validate(descriptors, "desktop", {}));

    const auto built = DependencyGraphBuilder::Build(descriptors);
    assert(built);
    const auto plan = built.Value().BuildPlan();
    assert(plan);
    assert(plan.Value().startup_order.front() == id("provider"));
    assert(plan.Value().startup_order.back() == id("consumer"));

    const std::vector<SubsystemDescriptor> missingRequired{
        descriptor("consumer", {{id("absent"), DependencyKind::Required, {}, {}}})};
    const auto missing = DependencyValidator::Validate(missingRequired, "desktop", {});
    assert(!missing && missing.Error().code == ErrorCode::MissingDependency);

    const std::vector<SubsystemDescriptor> missingOptional{
        descriptor("consumer", {{id("absent"), DependencyKind::Optional, {}, {}}})};
    assert(DependencyValidator::Validate(missingOptional, "desktop", {}));

    const std::vector<SubsystemDescriptor> incompatibleVersion{
        descriptor("provider", {}, {1, 9, 0}),
        descriptor("consumer", {{id("provider"), DependencyKind::Required,
                                 SubsystemVersion{2, 0, 0}, {}}})};
    const auto version = DependencyValidator::Validate(incompatibleVersion, "desktop", {});
    assert(!version && version.Error().code == ErrorCode::VersionMismatch);

    auto desktopOnly = descriptor("desktop-provider");
    desktopOnly.platform.allowed_platforms.insert("desktop");
    const std::vector<SubsystemDescriptor> unavailableRequired{
        desktopOnly,
        descriptor("mobile-client", {{id("desktop-provider"), DependencyKind::Required, {}, {}}})};
    const auto platform = DependencyValidator::Validate(unavailableRequired, "android", {});
    assert(!platform && platform.Error().code == ErrorCode::PlatformMismatch);
}

void testResolverProducesRevisionedPlanAndOptionalDiagnostics() {
    SubsystemRegistry registry;
    assert(registry.Register(descriptor(
        "renderer", {{id("assets"), DependencyKind::Required, {}, {}}})));
    assert(registry.Register(descriptor(
        "optional-consumer", {{id("optional-provider"), DependencyKind::Optional, {}, {}}})));
    assert(registry.Register(descriptor("assets")));

    const auto expectedRevision = registry.Revision();
    const auto resolved = DependencyResolver::Resolve(registry, "desktop");
    assert(resolved);
    assert(resolved.Value().registry_revision == expectedRevision);
    assert(resolved.Value().startup_order.front() == id("assets"));
    assert(resolved.Value().startup_order.back() == id("renderer"));
    assert(resolved.Value().diagnostics.size() == 1);
    assert(resolved.Value().diagnostics.front().find("optional-provider") != std::string::npos);
}
} // namespace

int main() {
    testGraphConstructionAndStableTopologicalOrder();
    testCycleRejectionIsTransactional();
    testNodeRemovalAlsoRemovesIncidentEdges();
    testDescriptorBuilderAndValidation();
    testResolverProducesRevisionedPlanAndOptionalDiagnostics();
    return 0;
}
