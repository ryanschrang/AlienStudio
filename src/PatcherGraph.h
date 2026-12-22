#pragma once
// PARITY-37: the Patcher, a signal graph inside one rack. The rack's input and each of its FX slots are nodes; an edge
// carries one node's output (with a level) to another node's input, and an input hears the sum of its edges. The graph has
// no cycles, so a rack's FX run in an order where every one has heard what feeds it. Std-only, fixed size.
#include <array>
#include <cmath>
#include <cstddef>

namespace alien::patcher {

inline constexpr int maxEdges = 24;
inline constexpr int maxFx = 16;          // FX slots a patched rack may hold
inline constexpr int inputNode = -1;      // the rack's input
inline constexpr int outputNode = -2;     // the rack's output
inline constexpr float maxGain = 4.0f;    // +12 dB

struct Edge {
    int from{inputNode}, to{outputNode};
    float gain{1.0f};
    bool operator==(const Edge&) const = default;
};

struct Graph {
    bool on{false};
    int count{0};
    std::array<Edge, maxEdges> edges{};
    bool operator==(const Graph&) const = default;
    bool isDefault() const noexcept { return *this == Graph{}; }

    static bool validNode(int node, int fx, bool asSource) noexcept {
        if (node == inputNode) return asSource;
        if (node == outputNode) return !asSource;
        return node >= 0 && node < fx;
    }
    int find(int from, int to) const noexcept {
        for (int i = 0; i < count; ++i) if (edges[static_cast<std::size_t>(i)].from == from && edges[static_cast<std::size_t>(i)].to == to) return i;
        return -1;
    }
    // Adds the edge, or sets the level of the one that is there. False when it would not be valid (see valid()).
    bool connect(int from, int to, float gain, int fx) noexcept {
        if (!validNode(from, fx, true) || !validNode(to, fx, false) || from == to || !std::isfinite(gain) || gain < 0.0f || gain > maxGain) return false;
        const int existing = find(from, to);
        if (existing >= 0) { edges[static_cast<std::size_t>(existing)].gain = gain; return true; }
        if (count >= maxEdges) return false;
        auto next = *this;
        next.edges[static_cast<std::size_t>(next.count++)] = {from, to, gain};
        if (!next.acyclic(fx)) return false;
        *this = next;
        return true;
    }
    bool disconnect(int from, int to) noexcept {
        const int at = find(from, to);
        if (at < 0) return false;
        for (int i = at; i + 1 < count; ++i) edges[static_cast<std::size_t>(i)] = edges[static_cast<std::size_t>(i + 1)];
        edges[static_cast<std::size_t>(--count)] = {};
        return true;
    }
    // No node reaches itself. Kahn's algorithm over the FX nodes.
    bool acyclic(int fx) const noexcept {
        int indegree[maxFx]{};
        for (int i = 0; i < count; ++i) { const auto& e = edges[static_cast<std::size_t>(i)]; if (e.to >= 0 && e.to < maxFx && e.from >= 0) ++indegree[e.to]; }
        int queue[maxFx]{}, head = 0, tail = 0, done = 0;
        for (int n = 0; n < fx && n < maxFx; ++n) if (indegree[n] == 0) queue[tail++] = n;
        while (head < tail) {
            const int n = queue[head++]; ++done;
            for (int i = 0; i < count; ++i) { const auto& e = edges[static_cast<std::size_t>(i)]; if (e.from == n && e.to >= 0 && e.to < maxFx && --indegree[e.to] == 0) queue[tail++] = e.to; }
        }
        return done == (fx < maxFx ? fx : maxFx);
    }
    // The FX in an order where each comes after everything that feeds it. Returns how many; `order` holds maxFx.
    int order(int fx, int* order) const noexcept {
        int indegree[maxFx]{}, n = 0;
        for (int i = 0; i < count; ++i) { const auto& e = edges[static_cast<std::size_t>(i)]; if (e.to >= 0 && e.to < maxFx && e.from >= 0) ++indegree[e.to]; }
        for (int k = 0; k < fx && k < maxFx; ++k) if (indegree[k] == 0) order[n++] = k;
        for (int head = 0; head < n; ++head)
            for (int i = 0; i < count; ++i) { const auto& e = edges[static_cast<std::size_t>(i)]; if (e.from == order[head] && e.to >= 0 && e.to < maxFx && --indegree[e.to] == 0) order[n++] = e.to; }
        return n;
    }
    bool valid(int fx) const noexcept {
        if (!on) return count == 0;
        if (fx > maxFx || count < 0 || count > maxEdges) return false;
        for (int i = 0; i < maxEdges; ++i) {
            const auto& e = edges[static_cast<std::size_t>(i)];
            if (i >= count) { if (!(e == Edge{})) return false; continue; }
            if (!validNode(e.from, fx, true) || !validNode(e.to, fx, false) || e.from == e.to) return false;
            if (!std::isfinite(e.gain) || e.gain < 0.0f || e.gain > maxGain) return false;
            if (find(e.from, e.to) != i) return false;
        }
        return acyclic(fx);
    }
    // The graph a rack starts with when the Patcher is turned on: the input into FX 1, 2, ... then the output, as before.
    static Graph serial(int fx) noexcept {
        Graph g; g.on = true;
        int previous = inputNode;
        for (int n = 0; n < fx && n < maxFx; ++n) { g.edges[static_cast<std::size_t>(g.count++)] = {previous, n, 1.0f}; previous = n; }
        g.edges[static_cast<std::size_t>(g.count++)] = {previous, outputNode, 1.0f};
        return g;
    }
    // The rack gained an FX at `slot`: the FX at and after it move up one.
    void fxInserted(int slot) noexcept { for (int i = 0; i < count; ++i) { auto& e = edges[static_cast<std::size_t>(i)]; if (e.from >= slot) ++e.from; if (e.to >= slot) ++e.to; } }
    // The rack lost the FX at `slot`: its edges go, and the FX after it move down one.
    void fxRemoved(int slot) noexcept {
        for (int i = 0; i < count;) { const auto& e = edges[static_cast<std::size_t>(i)]; if (e.from == slot || e.to == slot) disconnect(e.from, e.to); else ++i; }
        for (int i = 0; i < count; ++i) { auto& e = edges[static_cast<std::size_t>(i)]; if (e.from > slot) --e.from; if (e.to > slot) --e.to; }
    }
    // The FX at `from` moved to `to` (the others between them shift by one).
    void fxMoved(int from, int to) noexcept {
        const auto map = [from, to](int n) {
            if (n < 0) return n;
            if (n == from) return to;
            if (from < to && n > from && n <= to) return n - 1;
            if (from > to && n >= to && n < from) return n + 1;
            return n;
        };
        for (int i = 0; i < count; ++i) { auto& e = edges[static_cast<std::size_t>(i)]; e.from = map(e.from); e.to = map(e.to); }
    }
};

}  // namespace alien::patcher
