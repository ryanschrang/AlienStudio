#pragma once
#include "PianoRollSequence.h"
#include <juce_core/juce_core.h>

namespace alien {
// A groove as project and script JSON: {grid: [[timingTicks, velocityDelta] x 16], timing, velocity, random, amount, seed}.
// A clip carries one (format 106) and, from MIDI-05 (format 131), so does a track.
inline juce::var clipGrooveToVar(const ClipGroove& groove) {
    auto value = juce::var(new juce::DynamicObject());
    auto* g = value.getDynamicObject();
    juce::Array<juce::var> cells;
    for (const auto& cell : groove.grid) cells.add(juce::Array<juce::var>{cell.timingTicks, cell.velocityDelta});
    g->setProperty("grid", cells);
    g->setProperty("timing", groove.timing); g->setProperty("velocity", groove.velocity);
    g->setProperty("random", groove.random); g->setProperty("amount", groove.amount);
    g->setProperty("seed", static_cast<juce::int64>(groove.seed));
    return value;
}

// False when `value` is not a well-formed groove (the cells, percentages and seed are all required).
inline bool clipGrooveFromVar(const juce::var& value, ClipGroove& out) {
    const auto* g = value.getDynamicObject();
    const auto cells = g != nullptr ? g->getProperty("grid") : juce::var();
    const auto* grid = cells.getArray();
    const auto integer = [g](const char* name) { return g->hasProperty(name) && g->getProperty(name).isInt() ? static_cast<int>(g->getProperty(name)) : -1; };
    if (g == nullptr || grid == nullptr || grid->size() != ClipGroove::cells || integer("timing") < 0 || integer("velocity") < 0
        || integer("random") < 0 || integer("amount") < 0 || !(g->getProperty("seed").isInt64() || g->getProperty("seed").isInt())) return false;
    ClipGroove built;
    for (int i = 0; i < ClipGroove::cells; ++i) {
        const auto* cell = (*grid)[i].getArray();
        if (cell == nullptr || cell->size() != 2 || !(*cell)[0].isInt() || !((*cell)[1].isDouble() || (*cell)[1].isInt())) return false;
        built.grid[static_cast<std::size_t>(i)] = {static_cast<int>((*cell)[0]), static_cast<double>((*cell)[1])};
    }
    built.timing = integer("timing"); built.velocity = integer("velocity");
    built.random = integer("random"); built.amount = integer("amount");
    built.seed = static_cast<std::uint32_t>(static_cast<juce::int64>(g->getProperty("seed")));
    if (!built.valid()) return false;
    out = built;
    return true;
}
} // namespace alien
