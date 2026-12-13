#pragma once
// Group bus to group bus routing (ROADMAP 7.2, slice 1). A bus's output is the master (-1) or another
// bus, so submixes can nest (Drum Sub -> All Music -> Master). Everything here is plain arithmetic on
// small fixed arrays: no allocation, so the audio thread can build a plan every block.
#include "SessionCapacity.h"
#include <algorithm>
#include <array>

namespace alien::bus_routing {
inline constexpr int toMaster = -1;
using Outputs = std::array<int, maxBuses>;   // each bus slot's destination: -1 (master) or another bus slot
using Flags = std::array<bool, maxBuses>;
using Counts = std::array<int, maxBuses>;

inline Outputs allToMaster() noexcept { Outputs o{}; o.fill(toMaster); return o; }
inline Flags allActive() noexcept { Flags f{}; f.fill(true); return f; }

// Whether sending `bus` into `destination` would make a loop: the destination is the bus itself, or the
// chain of destinations that starts there comes back to it. The master never loops. A chain that never
// ends (a loop elsewhere in `outputs`) is refused too.
inline bool wouldCycle(const Outputs& outputs, int bus, int destination) noexcept {
    if (destination < 0) return false;
    if (bus < 0 || bus >= maxBuses || destination >= maxBuses) return true;
    int at = destination;
    for (int hops = 0; hops <= maxBuses; ++hops) {
        if (at == bus) return true;
        if (at < 0) return false;
        at = outputs[static_cast<std::size_t>(at)];
        if (at >= maxBuses) return true;
    }
    return true;
}

// Why a bus cannot be sent to `destination`, or an empty string when it can. `used` says which slots exist.
inline const char* refusal(const Outputs& outputs, const Flags& used, int bus, int destination) noexcept {
    if (bus < 0 || bus >= maxBuses || !used[static_cast<std::size_t>(bus)]) return "That bus does not exist.";
    if (destination < -1 || destination >= maxBuses) return "That output is not the master or a bus slot.";
    if (destination >= 0 && !used[static_cast<std::size_t>(destination)]) return "The output bus does not exist.";
    if (destination == bus) return "A bus cannot output to itself.";
    if (wouldCycle(outputs, bus, destination)) return "That would loop: the output bus already feeds this bus.";
    return "";
}

// What one block does. `order` runs sources before the bus they feed. Latencies are in samples, counted
// from the moment the tracks reach the bus stage.
struct Plan {
    Outputs output = allToMaster();   // each bus's destination after repairs: -1 or a live bus that comes later in `order`
    std::array<int, maxBuses> order{};
    Counts inputLatency{};            // when a bus's inputs line up: the slowest bus feeding it, else 0 (the tracks)
    Counts outputLatency{};           // inputLatency plus the bus's own chain
    Counts trackDelay{};              // what the tracks routed to the bus wait, to meet the buses feeding it
    Counts outputDelay{};             // what the bus's output waits, to meet its destination
    int masterLatency{};              // when everything lines up at the master: the slowest chain from the tracks
    bool anySource[maxBuses]{};       // a bus feeds this one
};

// `wanted` is each bus's saved destination, `active` says which slots exist and `rackLatency` is each
// bus chain's reported delay. A destination that is missing, is itself, or would close a loop is
// replaced by the master, so a plan never contains a loop however the data got here.
inline Plan plan(const Outputs& wanted, const Flags& active, const Counts& rackLatency) noexcept {
    Plan p;
    for (int b = 0; b < maxBuses; ++b) {
        const auto i = static_cast<std::size_t>(b);
        const int to = wanted[i];
        p.output[i] = to >= 0 && to < maxBuses && to != b && active[static_cast<std::size_t>(to)] ? to : toMaster;
    }
    // Kahn's algorithm. Anything left after a pass is on, or behind, a loop: send it to the master and go again.
    for (int attempt = 0; attempt <= maxBuses; ++attempt) {
        Counts waiting{};
        for (int b = 0; b < maxBuses; ++b) if (const int to = p.output[static_cast<std::size_t>(b)]; to >= 0) ++waiting[static_cast<std::size_t>(to)];
        int placed = 0;
        std::array<bool, maxBuses> done{};
        bool progress = true;
        while (progress) {
            progress = false;
            for (int b = 0; b < maxBuses; ++b) {
                const auto i = static_cast<std::size_t>(b);
                if (done[i] || waiting[i] != 0) continue;
                done[i] = true; progress = true; p.order[static_cast<std::size_t>(placed++)] = b;
                if (p.output[i] >= 0) --waiting[static_cast<std::size_t>(p.output[i])];
            }
        }
        if (placed == maxBuses) break;
        for (int b = 0; b < maxBuses; ++b) if (!done[static_cast<std::size_t>(b)]) p.output[static_cast<std::size_t>(b)] = toMaster;
    }
    for (int k = 0; k < maxBuses; ++k) {
        const int b = p.order[static_cast<std::size_t>(k)];
        const auto i = static_cast<std::size_t>(b);
        p.outputLatency[i] = p.inputLatency[i] + std::max(0, rackLatency[i]);
        if (const int to = p.output[i]; to >= 0) {
            const auto t = static_cast<std::size_t>(to);
            p.anySource[t] = true;
            p.inputLatency[t] = std::max(p.inputLatency[t], p.outputLatency[i]);
        } else {
            p.masterLatency = std::max(p.masterLatency, p.outputLatency[i]);
        }
    }
    for (int b = 0; b < maxBuses; ++b) {
        const auto i = static_cast<std::size_t>(b);
        p.trackDelay[i] = p.inputLatency[i];
        const int target = p.output[i] >= 0 ? p.inputLatency[static_cast<std::size_t>(p.output[i])] : p.masterLatency;
        p.outputDelay[i] = target - p.outputLatency[i];
    }
    return p;
}

// The buses that are heard when `source` and everything downstream of it is followed to the master.
// Used by solo: soloing a track or bus keeps the buses it feeds, however deep, audible.
inline void markDownstream(const Outputs& outputs, Flags& marked) noexcept {
    for (int pass = 0; pass < maxBuses; ++pass)
        for (int b = 0; b < maxBuses; ++b) {
            const auto i = static_cast<std::size_t>(b);
            if (marked[i] && outputs[i] >= 0 && outputs[i] < maxBuses) marked[static_cast<std::size_t>(outputs[i])] = true;
        }
}
// ...and the buses that feed a marked bus, however deep.
inline void markUpstream(const Outputs& outputs, Flags& marked) noexcept {
    for (int pass = 0; pass < maxBuses; ++pass)
        for (int b = 0; b < maxBuses; ++b) {
            const auto i = static_cast<std::size_t>(b);
            if (outputs[i] >= 0 && outputs[i] < maxBuses && marked[static_cast<std::size_t>(outputs[i])]) marked[i] = true;
        }
}
} // namespace alien::bus_routing
