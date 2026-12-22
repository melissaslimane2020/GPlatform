#pragma once

#include <algorithm>
#include <cstdint>
#include <functional>
#include <limits>
#include <queue>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace GPlatform::Renderer {

enum class RenderResourceState : std::uint8_t {
    Undefined, ShaderRead, UnorderedAccess, RenderTarget, DepthWrite,
    CopySource, CopyDestination, Present
};

enum class RenderBarrierKind : std::uint8_t { Transition, UnorderedAccess };

struct RenderResourceHandle {
    std::uint32_t index = std::numeric_limits<std::uint32_t>::max();
    [[nodiscard]] explicit operator bool() const noexcept {
        return index != std::numeric_limits<std::uint32_t>::max();
    }
    friend bool operator==(RenderResourceHandle, RenderResourceHandle) = default;
};

struct RenderPassHandle {
    std::uint32_t index = std::numeric_limits<std::uint32_t>::max();
    [[nodiscard]] explicit operator bool() const noexcept {
        return index != std::numeric_limits<std::uint32_t>::max();
    }
    friend bool operator==(RenderPassHandle, RenderPassHandle) = default;
};

struct RenderResourceDesc {
    std::string name;
    bool imported = false;
    RenderResourceState initialState = RenderResourceState::Undefined;
};

struct RenderBarrier {
    RenderResourceHandle resource;
    RenderResourceState before = RenderResourceState::Undefined;
    RenderResourceState after = RenderResourceState::Undefined;
    RenderBarrierKind kind = RenderBarrierKind::Transition;
};

struct CompiledRenderPass {
    RenderPassHandle pass;
    std::vector<RenderBarrier> barriersBefore;
};

struct CompiledRenderGraph {
    std::vector<CompiledRenderPass> passes;
};

class RenderGraph final {
public:
    using ExecuteCallback = std::function<void()>;
    using BarrierCallback = std::function<bool(const RenderBarrier&)>;
    struct ExecutionCallbacks {
        std::function<void(std::string_view, RenderPassHandle)> onPassBegin;
        std::function<void(std::string_view, RenderPassHandle)> onPassEnd;
    };

    [[nodiscard]] RenderResourceHandle CreateResource(RenderResourceDesc desc) {
        if (desc.name.empty() || (desc.imported && desc.initialState == RenderResourceState::Undefined)) return {};
        for (const auto& resource : m_resources)
            if (resource.desc.name == desc.name) return {};
        const auto index = static_cast<std::uint32_t>(m_resources.size());
        m_resources.push_back({std::move(desc)});
        return {index};
    }

    [[nodiscard]] RenderPassHandle AddPass(std::string name, ExecuteCallback callback = {}) {
        if (name.empty()) return {};
        for (const auto& pass : m_passes)
            if (pass.name == name) return {};
        const auto index = static_cast<std::uint32_t>(m_passes.size());
        m_passes.push_back({std::move(name), std::move(callback), {}, {}});
        return {index};
    }

    [[nodiscard]] bool Read(RenderPassHandle pass, RenderResourceHandle resource,
                            RenderResourceState state = RenderResourceState::ShaderRead) {
        return AddAccess(pass, resource, state, false);
    }

    [[nodiscard]] bool Write(RenderPassHandle pass, RenderResourceHandle resource,
                             RenderResourceState state = RenderResourceState::RenderTarget) {
        return AddAccess(pass, resource, state, true);
    }

    // prerequisite must execute before pass. Explicit edges are also cycle-checked.
    [[nodiscard]] bool DependsOn(RenderPassHandle pass, RenderPassHandle prerequisite) {
        if (!Valid(pass) || !Valid(prerequisite) || pass == prerequisite) return false;
        auto& dependencies = m_passes[pass.index].dependencies;
        if (std::find(dependencies.begin(), dependencies.end(), prerequisite.index) != dependencies.end())
            return false;
        dependencies.push_back(prerequisite.index);
        return true;
    }

    [[nodiscard]] bool Compile(CompiledRenderGraph* output, std::string* error = nullptr) const {
        if (!output) return Fail(error, "Output graph pointer is null.");
        output->passes.clear();

        const std::size_t count = m_passes.size();
        std::vector<std::vector<std::uint32_t>> edges(count);
        auto addEdge = [&](std::uint32_t from, std::uint32_t to) {
            auto& list = edges[from];
            if (std::find(list.begin(), list.end(), to) == list.end())
                list.push_back(to);
        };

        // Resolve explicit constraints first. This lets callers register a consumer
        // before its producer while still declaring the intended execution order.
        for (std::uint32_t pass = 0; pass < count; ++pass)
            for (const auto prerequisite : m_passes[pass].dependencies)
                addEdge(prerequisite, pass);

        auto sortPasses = [&](std::vector<std::uint32_t>& order) {
            std::vector<std::uint32_t> indegree(count, 0);
            for (const auto& outgoing : edges)
                for (const auto next : outgoing) ++indegree[next];

            std::priority_queue<std::uint32_t, std::vector<std::uint32_t>,
                                 std::greater<>> ready;
            for (std::uint32_t pass = 0; pass < count; ++pass)
                if (indegree[pass] == 0) ready.push(pass);

            order.clear();
            order.reserve(count);
            while (!ready.empty()) {
                const auto current = ready.top();
                ready.pop();
                order.push_back(current);
                for (const auto next : edges[current])
                    if (--indegree[next] == 0) ready.push(next);
            }
            return order.size() == count;
        };

        std::vector<std::uint32_t> order;
        if (!sortPasses(order))
            return Fail(error, "Render graph contains an explicit dependency cycle.");

        struct History {
            bool initialized;
            std::uint32_t writer;
            std::vector<std::uint32_t> readers;
        };
        std::vector<History> history;
        history.reserve(m_resources.size());
        for (const auto& resource : m_resources)
            history.push_back({resource.desc.imported, InvalidIndex, {}});

        // Derive RAW, WAR and WAW dependencies in the order already constrained
        // by explicit dependencies. Registration order breaks otherwise-free ties.
        for (const auto passIndex : order) {
            for (const auto& access : m_passes[passIndex].accesses) {
                if (access.resource >= m_resources.size())
                    return Fail(error, "Pass references an invalid resource.");

                auto& resource = history[access.resource];
                if (access.write) {
                    if (resource.writer != InvalidIndex) addEdge(resource.writer, passIndex);
                    for (const auto reader : resource.readers) addEdge(reader, passIndex);
                    resource.readers.clear();
                    resource.writer = passIndex;
                    resource.initialized = true;
                } else {
                    if (!resource.initialized)
                        return Fail(error, "Resource '" + m_resources[access.resource].desc.name +
                                           "' is read before its first write.");
                    if (resource.writer != InvalidIndex) addEdge(resource.writer, passIndex);
                    resource.readers.push_back(passIndex);
                }
            }
        }

        if (!sortPasses(order))
            return Fail(error, "Render graph contains a resource dependency cycle.");

        struct StateHistory {
            RenderResourceState state;
            bool wasWrite;
            bool seen;
        };
        std::vector<StateHistory> states;
        states.reserve(m_resources.size());
        for (const auto& resource : m_resources)
            states.push_back({resource.desc.initialState, false, resource.desc.imported});

        output->passes.reserve(count);
        for (const auto passIndex : order) {
            CompiledRenderPass compiled{{passIndex}, {}};
            for (const auto& access : m_passes[passIndex].accesses) {
                auto& previous = states[access.resource];
                const auto nextState = access.state;
                if (!previous.seen && previous.state != nextState) {
                    compiled.barriersBefore.push_back({{access.resource}, previous.state, nextState,
                                                       RenderBarrierKind::Transition});
                } else if (previous.seen && previous.state != nextState) {
                    compiled.barriersBefore.push_back({{access.resource}, previous.state, nextState,
                                                       RenderBarrierKind::Transition});
                } else if (previous.seen && previous.wasWrite &&
                           previous.state == RenderResourceState::UnorderedAccess &&
                           nextState == RenderResourceState::UnorderedAccess) {
                    compiled.barriersBefore.push_back({{access.resource}, nextState, nextState,
                                                       RenderBarrierKind::UnorderedAccess});
                }
                previous.state = nextState;
                previous.wasWrite = access.write;
                previous.seen = true;
            }
            output->passes.push_back(std::move(compiled));
        }

        if (error) error->clear();
        return true;
    }

    [[nodiscard]] bool Execute(const CompiledRenderGraph& graph,
                                const BarrierCallback& applyBarrier = {},
                                const ExecutionCallbacks& callbacks = {}) const {
        for (const auto& compiled : graph.passes) {
            if (!Valid(compiled.pass)) return false;
            if (applyBarrier) {
                for (const auto& barrier : compiled.barriersBefore)
                    if (!applyBarrier(barrier)) return false;
            }
            const auto& pass = m_passes[compiled.pass.index];
            if (callbacks.onPassBegin) callbacks.onPassBegin(pass.name, compiled.pass);
            struct PassEnd final {
                const std::function<void(std::string_view, RenderPassHandle)>* callback;
                std::string_view name;
                RenderPassHandle handle;
                ~PassEnd() noexcept {
                    if (callback && *callback) {
                        try { (*callback)(name, handle); } catch (...) {}
                    }
                }
            } passEnd{&callbacks.onPassEnd, pass.name, compiled.pass};
            if (pass.callback) pass.callback();
        }
        return true;
    }

    [[nodiscard]] std::size_t ResourceCount() const noexcept { return m_resources.size(); }
    [[nodiscard]] std::size_t PassCount() const noexcept { return m_passes.size(); }

private:
    static constexpr std::uint32_t InvalidIndex = std::numeric_limits<std::uint32_t>::max();
    struct Access { std::uint32_t resource; RenderResourceState state; bool write; };
    struct Resource { RenderResourceDesc desc; };
    struct Pass {
        std::string name;
        ExecuteCallback callback;
        std::vector<Access> accesses;
        std::vector<std::uint32_t> dependencies;
    };

    [[nodiscard]] bool Valid(RenderPassHandle pass) const noexcept { return pass.index < m_passes.size(); }
    [[nodiscard]] bool Valid(RenderResourceHandle resource) const noexcept {
        return resource.index < m_resources.size();
    }
    [[nodiscard]] bool AddAccess(RenderPassHandle pass, RenderResourceHandle resource,
                                 RenderResourceState state, bool write) {
        if (!Valid(pass) || !Valid(resource) || state == RenderResourceState::Undefined) return false;
        auto& accesses = m_passes[pass.index].accesses;
        for (const auto& existing : accesses)
            if (existing.resource == resource.index) return false; // No implicit read/write aliasing.
        accesses.push_back({resource.index, state, write});
        return true;
    }
    static bool Fail(std::string* error, std::string message) {
        if (error) *error = std::move(message);
        return false;
    }

    std::vector<Resource> m_resources;
    std::vector<Pass> m_passes;
};

} // namespace GPlatform::Renderer
