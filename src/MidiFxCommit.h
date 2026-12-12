#pragma once
// PARITY-09: "commit" a track's MIDI FX chain into a clip. The clip's notes are run through the chain offline, one
// tick (1/960 of a beat) at a time, and the notes it sounds become the clip's new notes, so the result plays the same
// without the chain. The same Chain code that runs in real time does the work, so the committed notes are what a
// playthrough of one loop pass sounds like. Runs on the message thread (it allocates).
//
// What it is not: a recording of live playing (live notes and clip notes cannot be told apart once they share a
// chain), and not a second loop pass: a note the chain would still be sounding when the loop ends is cut there, and an
// Arpeggiator or Note Echo that would carry past the end does not wrap round to the start.
#include "MidiFx.h"
#include "PianoRollSequence.h"
#include <algorithm>
#include <array>
#include <memory>
#include <vector>

namespace alien::midifx {

struct CommitResult {
    bool ok{};                // false: the chain or the clip is not valid
    bool changed{};           // false: no device is on, so the notes are as they were
    bool truncated{};         // true: the chain made more notes than a clip holds, and the later ones are left out
    PianoRollPattern pattern; // the clip with its new notes (loop length and controllers are kept)
};

inline CommitResult commitPattern(const ChainSettings& settings, const PianoRollPattern& source) {
    CommitResult result;
    result.pattern = source;
    if (!settings.valid() || !source.valid()) return result;
    result.ok = true;

    auto chain = std::make_unique<Chain>();
    struct Out { int tick; int pitch; float velocity; bool on; };
    std::vector<Out> out;
    int now = 0;
    const auto emit = [&](int pitch, float velocity, bool on) { out.push_back({now, pitch, velocity, on}); };
    chain->adopt(settings, emit);
    if (!chain->active()) return result;
    result.changed = true;

    constexpr int ticksPerBeat = 960;
    const int loopTicks = source.loopSteps * PianoRollPattern::ticksPerStep;
    struct In { int tick; int pitch; float velocity; bool on; };
    std::vector<In> in;
    in.reserve(source.notes.size() * 2);
    for (const auto& n : source.notes) {
        const int start = PianoRollPattern::toTicks(n.startStep);
        in.push_back({start, n.pitch, n.velocity, true});
        in.push_back({start + PianoRollPattern::toTicks(n.lengthSteps), n.pitch, 0.0f, false});
    }
    // At one tick a note-off goes before a note-on, so a note that ends where the same pitch starts does not swallow it.
    std::stable_sort(in.begin(), in.end(), [](const In& a, const In& b) { return a.tick != b.tick ? a.tick < b.tick : (!a.on && b.on); });

    std::size_t next = 0;
    for (int t = 0; t < loopTicks; ++t) {
        now = t;
        for (; next < in.size() && in[next].tick <= t; ++next) chain->note(in[next].pitch, in[next].velocity, in[next].on, emit);
        now = t + 1;   // what the devices strike over this tick lands at its end
        chain->advance(static_cast<double>(t) / ticksPerBeat, static_cast<double>(t + 1) / ticksPerBeat, emit);
    }
    now = loopTicks;
    chain->flush(emit);   // whatever still sounds ends with the loop

    struct Made { int pitch; int start; int end; float velocity; };
    std::vector<Made> made;
    std::array<int, 128> open;
    open.fill(-1);
    for (const auto& e : out) {
        if (e.pitch < 0 || e.pitch > 127) continue;
        auto& slot = open[static_cast<std::size_t>(e.pitch)];
        if (e.on) {
            if (slot >= 0) made[static_cast<std::size_t>(slot)].end = e.tick;   // the same pitch struck again ends the earlier one
            if (e.tick >= loopTicks) { slot = -1; continue; }
            slot = static_cast<int>(made.size());
            made.push_back({e.pitch, e.tick, loopTicks, std::clamp(e.velocity, 1.0f / 127.0f, 1.0f)});
        } else if (slot >= 0) {
            made[static_cast<std::size_t>(slot)].end = e.tick;
            slot = -1;
        }
    }
    std::stable_sort(made.begin(), made.end(), [](const Made& a, const Made& b) { return a.start != b.start ? a.start < b.start : a.pitch < b.pitch; });

    result.pattern.notes.clear();
    std::uint32_t id = 0;
    for (const auto& m : made) {
        if (result.pattern.notes.size() >= PianoRollPattern::maxNotes) { result.truncated = true; break; }
        const int end = std::clamp(m.end, m.start + 1, loopTicks);
        PianoRollNote note;
        note.id = ++id;
        note.pitch = m.pitch;
        note.startStep = PianoRollPattern::fromTicks(m.start);
        note.lengthSteps = PianoRollPattern::fromTicks(end - m.start);
        note.velocity = m.velocity;
        result.pattern.notes.push_back(note);
    }
    return result;
}

} // namespace alien::midifx
