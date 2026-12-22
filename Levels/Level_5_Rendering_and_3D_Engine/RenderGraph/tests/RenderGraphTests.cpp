#include "GPlatform/Renderer/RenderGraph.hpp"

#include <cassert>
#include <string>
#include <vector>

using namespace GPlatform::Renderer;

int main() {
    RenderGraph graph;
    const auto color = graph.CreateResource({"Color", false});
    const auto depth = graph.CreateResource({"Depth", false});
    assert(color && depth);
    assert(!graph.CreateResource({"Color", false}));

    std::vector<int> executed;
    const auto geometry = graph.AddPass("Geometry", [&] { executed.push_back(1); });
    const auto lighting = graph.AddPass("Lighting", [&] { executed.push_back(2); });
    const auto present = graph.AddPass("Present", [&] { executed.push_back(3); });
    assert(geometry && lighting && present);
    assert(graph.Write(geometry, color, RenderResourceState::RenderTarget));
    assert(graph.Write(geometry, depth, RenderResourceState::DepthWrite));
    assert(graph.Read(lighting, color));
    assert(graph.Read(lighting, depth, RenderResourceState::ShaderRead));
    assert(graph.Write(lighting, color, RenderResourceState::UnorderedAccess) == false);
    assert(graph.Read(present, color, RenderResourceState::ShaderRead));
    assert(graph.DependsOn(present, lighting));

    CompiledRenderGraph compiled;
    std::string error;
    assert(graph.Compile(&compiled, &error));
    assert(error.empty());
    assert(compiled.passes.size() == 3);
    assert(compiled.passes[1].pass == lighting);
    assert(!compiled.passes[1].barriersBefore.empty());
    assert(graph.Execute(compiled));
    assert((executed == std::vector<int>{1, 2, 3}));

    RenderGraph invalidRead;
    const auto transient = invalidRead.CreateResource({"Transient", false});
    const auto consumer = invalidRead.AddPass("Consumer");
    assert(invalidRead.Read(consumer, transient));
    assert(!invalidRead.Compile(&compiled, &error));
    assert(error.find("read before") != std::string::npos);

    RenderGraph cycle;
    const auto a = cycle.AddPass("A");
    const auto b = cycle.AddPass("B");
    assert(cycle.DependsOn(a, b));
    assert(cycle.DependsOn(b, a));
    assert(!cycle.Compile(&compiled, &error));
    assert(error.find("cycle") != std::string::npos);

    RenderGraph invalidHandle;
    assert(!invalidHandle.Read({99}, {0}));
    assert(!invalidHandle.Compile(nullptr, &error));
    return 0;
}
