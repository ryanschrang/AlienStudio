// PARITY-37: the Patcher graph. Validity, cycles, order, and the edges following their FX when slots change.
#include "PatcherGraph.h"
#include <cstdio>

static int failures = 0;
static void require(bool ok, const char* what) { if (!ok) { std::printf("FAILED: %s\n", what); ++failures; } }
using namespace alien::patcher;

int main() {
    {
        const auto g = Graph::serial(3);
        require(g.on && g.count == 4 && g.valid(3) && g.find(inputNode, 0) == 0 && g.find(2, outputNode) == 3, "serial wiring runs input, FX 1, 2, 3, output");
        int order[maxFx]{};
        require(g.order(3, order) == 3 && order[0] == 0 && order[1] == 1 && order[2] == 2, "a serial graph runs the FX in slot order");
        require(Graph{}.valid(5) && Graph{}.isDefault(), "a graph that is off is valid and default");
    }
    {
        auto g = Graph::serial(2);
        require(g.connect(inputNode, 1, 0.5f, 2) && g.find(inputNode, 1) >= 0 && g.valid(2), "a parallel path is added");
        require(g.connect(inputNode, 1, 0.25f, 2) && g.edges[static_cast<std::size_t>(g.find(inputNode, 1))].gain == 0.25f, "connecting again sets the level");
        require(!g.connect(1, 0, 1.0f, 2) && g.valid(2), "an edge that makes a cycle is refused");
        require(!g.connect(0, 0, 1.0f, 2), "an FX cannot feed itself");
        require(!g.connect(outputNode, 0, 1.0f, 2) && !g.connect(0, inputNode, 1.0f, 2), "nothing feeds the input and the output feeds nothing");
        require(!g.connect(0, 5, 1.0f, 2) && !g.connect(0, 1, 9.0f, 2), "an unknown node and a level past +12 dB are refused");
        require(g.disconnect(inputNode, 1) && !g.disconnect(inputNode, 1), "an edge is removed once");
    }
    {
        Graph g; g.on = true;
        for (int i = 0; i < maxEdges; ++i) require(g.connect(inputNode, i % maxFx, 1.0f, maxFx) || i >= maxFx, "fixture: edges fill up");
        auto full = Graph::serial(maxFx);
        for (int n = 0; n < maxFx; ++n) full.connect(inputNode, n, 1.0f, maxFx);
        require(full.count <= maxEdges && full.valid(maxFx), "a graph never holds more than the maximum number of edges");
    }
    {
        auto g = Graph::serial(3);   // in -> 0 -> 1 -> 2 -> out
        g.fxInserted(1);             // a new FX 1: old 1 and 2 become 2 and 3
        require(g.find(0, 2) >= 0 && g.find(3, outputNode) >= 0 && g.valid(4), "an inserted FX moves the ones after it up");
        g.fxRemoved(1);
        require(g.find(inputNode, 0) >= 0 && g.find(0, 1) >= 0 && g.find(2, outputNode) >= 0 && g.valid(3), "removing the FX again restores the wiring");
        g.fxRemoved(0);
        require(g.find(inputNode, 0) < 0 && g.find(0, 1) >= 0 && g.find(1, outputNode) >= 0 && g.count == 2 && g.valid(2), "a removed FX takes its edges with it and the rest move down");
        auto m = Graph::serial(3);
        m.fxMoved(0, 2);             // FX 0 goes last: in -> 2 -> 0 -> 1 ... (old chain input->0->1->2 relabelled)
        require(m.find(inputNode, 2) >= 0 && m.find(2, 0) >= 0 && m.find(0, 1) >= 0 && m.find(1, outputNode) >= 0 && m.valid(3), "a moved FX keeps its connections");
    }
    {
        Graph g = Graph::serial(2);
        g.edges[0].gain = -1.0f;
        require(!g.valid(2), "a negative level is invalid");
        g = Graph::serial(2); g.edges[3] = {inputNode, 0, 1.0f};
        require(!g.valid(2), "edges past the count must be empty");
        g = Graph::serial(2); g.connect(inputNode, 1, 1.0f, 2); g.edges[static_cast<std::size_t>(g.count - 1)] = g.edges[0];
        require(!g.valid(2), "a duplicate edge is invalid");
    }
    if (failures == 0) std::puts("PASS: the Patcher graph");
    return failures == 0 ? 0 : 1;
}
