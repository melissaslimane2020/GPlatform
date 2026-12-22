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
    assert(compiled.passes[0].barriersBefore.size() == 2); // Undefined -> first-use states.
    assert(compiled.passes[1].pass == lighting);
    assert(!compiled.passes[1].barriersBefore.empty());
    std::size_t appliedBarriers = 0;
    assert(graph.Execute(compiled, [&](const RenderBarrier&) {
        ++appliedBarriers;
        return true;
    }));
    assert(appliedBarriers == 4);
    assert((executed == std::vector<int>{1, 2, 3}));

    // Pass observers bracket the actual pass callback body and preserve compiled order.
    std::vector<std::string> observed;
    RenderGraph::ExecutionCallbacks observers;
    observers.onPassBegin = [&](std::string_view name, RenderPassHandle) {
        observed.push_back("begin:" + std::string(name));
    };
    observers.onPassEnd = [&](std::string_view name, RenderPassHandle) {
        observed.push_back("end:" + std::string(name));
    };
    assert(graph.Execute(compiled, {}, observers));
    assert((observed == std::vector<std::string>{
        "begin:Geometry", "end:Geometry",
        "begin:Lighting", "end:Lighting",
        "begin:Present", "end:Present"}));

    RenderGraph invalidImported;
    assert(!invalidImported.CreateResource({"InvalidExternal", true}));
    const auto external = invalidImported.CreateResource(
        {"External", true, RenderResourceState::Present});
    const auto externalReader = invalidImported.AddPass("ExternalReader");
    assert(external && externalReader);
    assert(invalidImported.Read(externalReader, external));
    assert(invalidImported.Compile(&compiled, &error));

    // A later writer must wait for every earlier reader (WAR dependency).
    RenderGraph writeAfterRead;
    const auto shared = writeAfterRead.CreateResource(
        {"Shared", true, RenderResourceState::ShaderRead});
    const auto readPass = writeAfterRead.AddPass("Read");
    const auto writePass = writeAfterRead.AddPass("Write");
    assert(writeAfterRead.Read(readPass, shared));
    assert(writeAfterRead.Write(writePass, shared, RenderResourceState::RenderTarget));
    assert(writeAfterRead.Compile(&compiled, &error));
    assert(compiled.passes[0].pass == readPass);
    assert(compiled.passes[1].pass == writePass);
    assert(!compiled.passes[1].barriersBefore.empty());

    RenderGraph uavHazard;
    const auto uavResource = uavHazard.CreateResource({"UAV", false});
    const auto uavWriter = uavHazard.AddPass("UAVWriter");
    const auto uavReader = uavHazard.AddPass("UAVReader");
    assert(uavHazard.Write(uavWriter, uavResource, RenderResourceState::UnorderedAccess));
    assert(uavHazard.Read(uavReader, uavResource, RenderResourceState::UnorderedAccess));
    assert(uavHazard.Compile(&compiled, &error));
    assert(compiled.passes.size() == 2);
    assert(compiled.passes[1].barriersBefore.size() == 1);
    assert(compiled.passes[1].barriersBefore[0].kind == RenderBarrierKind::UnorderedAccess);

    // Explicit dependencies allow a consumer to be registered before its producer.
    RenderGraph reverseRegistration;
    const auto produced = reverseRegistration.CreateResource({"Produced", false});
    const auto consumerFirst = reverseRegistration.AddPass("ConsumerFirst");
    const auto producerSecond = reverseRegistration.AddPass("ProducerSecond");
    assert(reverseRegistration.Read(consumerFirst, produced));
    assert(reverseRegistration.Write(producerSecond, produced, RenderResourceState::RenderTarget));
    assert(reverseRegistration.DependsOn(consumerFirst, producerSecond));
    assert(reverseRegistration.Compile(&compiled, &error));
    assert(compiled.passes[0].pass == producerSecond);
    assert(compiled.passes[1].pass == consumerFirst);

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
