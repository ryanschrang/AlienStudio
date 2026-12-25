#pragma once
// INTEL-01: plays chords one after another for the chord assistant's previews. It keeps the time and the held notes, and
// the owner calls advance() from a timer. Every note it starts is released: when its chord ends, on stop() and when
// another preview starts. No JUCE and no audio code. Message thread only.
#include "PianoRollAudition.h"
#include "PianoRollChordStamp.h"
#include <utility>
#include <vector>

namespace alien {

class ChordAudition {
public:
    struct Step { ChordPitches notes; double ms{}; };
    static constexpr float velocity = 0.7f;

    // `send(track, note, velocity)` delivers a note-on, or a note-off with velocity 0. `now` is in milliseconds.
    template <typename Send>
    void start(int trackIndex, std::vector<Step> chords, double now, Send&& send) {
        stop(send);
        if (trackIndex < 0 || chords.empty()) return;
        track = trackIndex;
        steps = std::move(chords);
        begin(0, now, send);
    }
    template <typename Send>
    void advance(double now, Send&& send) {
        if (current < 0 || now < ends) return;
        const auto next = static_cast<std::size_t>(current) + 1;
        if (next >= steps.size()) { stop(send); return; }
        release(send);
        // Timed from when the last chord was due to end, so a late timer does not slow the row down; a long stall does not
        // make it race to catch up either.
        begin(next, now - ends > steps[next].ms ? now : ends, send);
    }
    template <typename Send>
    void stop(Send&& send) {
        release(send);
        steps.clear();
        current = -1;
    }
    // The chord sounding now, counting from 0, or -1.
    int step() const noexcept { return current; }

private:
    template <typename Send>
    void begin(std::size_t index, double from, Send&& send) {
        current = static_cast<int>(index);
        ends = from + steps[index].ms;
        const auto& notes = steps[index].notes;
        for (std::size_t i = 0; i < notes.count; ++i)
            router.play(notes.values[i], velocity, {false, track}, [&](PianoRollAuditionRouter::Target t, int note, float level) { send(t.index, note, level); });
    }
    template <typename Send>
    void release(Send&& send) {
        router.releaseAll([&](PianoRollAuditionRouter::Target t, int note, float level) { send(t.index, note, level); });
    }

    PianoRollAuditionRouter router;
    std::vector<Step> steps;
    int track{-1}, current{-1};
    double ends{};
};

} // namespace alien
