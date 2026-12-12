#include "MidiFxCommit.h"
#include <cmath>
#include <cstdlib>
#include <iostream>

using namespace alien;
using namespace alien::midifx;

static void require(bool ok, const char* message) {
    if (!ok) { std::cerr << message << '\n'; std::exit(1); }
}

static ChainSettings one(Kind kind, std::initializer_list<float> params, bool enabled = true) {
    ChainSettings s;
    auto d = Device::make(kind);
    int i = 0;
    for (const float v : params) d.param[static_cast<std::size_t>(i++)] = v;
    d.enabled = enabled;
    require(s.add(d), "a valid device is accepted");
    return s;
}

static PianoRollPattern clip(int loopSteps) {
    PianoRollPattern p;
    p.setLoopSteps(loopSteps);
    return p;
}

static bool near(double a, double b) { return std::fabs(a - b) < 1e-9; }

int main() {
    // An empty chain, or one with every device off, leaves the notes alone.
    {
        auto p = clip(16);
        p.add(60, 0, 4, 0.8f);
        const auto none = commitPattern(ChainSettings{}, p);
        require(none.ok && !none.changed && none.pattern.notes.size() == 1 && none.pattern.notes[0].pitch == 60, "an empty chain changes nothing");
        const auto off = commitPattern(one(Kind::pitch, {7}, false), p);
        require(off.ok && !off.changed && off.pattern.notes[0].pitch == 60, "a chain with every device off changes nothing");
    }
    // A chain that is not valid is refused.
    {
        auto p = clip(16);
        p.add(60, 0, 4);
        ChainSettings bad; bad.count = 1;   // a device with no id
        require(!commitPattern(bad, p).ok, "an invalid chain is refused");
    }
    // Pitch +7: same times and velocities, new pitches, still a valid clip.
    {
        auto p = clip(16);
        p.add(60, 0, 4, 0.8f);
        p.add(64, 8, 2, 0.5f);
        const auto r = commitPattern(one(Kind::pitch, {7}), p);
        require(r.ok && r.changed && !r.truncated && r.pattern.valid(), "a transposed clip is valid");
        require(r.pattern.notes.size() == 2, "both notes come through");
        const auto& a = r.pattern.notes[0]; const auto& b = r.pattern.notes[1];
        require(a.pitch == 67 && near(a.startStep, 0) && near(a.lengthSteps, 4) && std::fabs(a.velocity - 0.8f) < 1e-3f, "first note moved up a fifth");
        require(b.pitch == 71 && near(b.startStep, 8) && near(b.lengthSteps, 2) && std::fabs(b.velocity - 0.5f) < 1e-3f, "second note moved up a fifth");
        require(p.notes[0].pitch == 60, "the source clip is not touched");
    }
    // Note Echo: the note, then two echoes half a beat (two steps) apart, an octave up each time, each a step long.
    {
        auto p = clip(16);
        p.add(60, 0, 1, 0.8f);
        const auto r = commitPattern(one(Kind::noteEcho, {2, 2, 0, 12}), p);
        require(r.ok && r.pattern.valid() && r.pattern.notes.size() == 3, "an echo adds notes");
        require(r.pattern.notes[0].pitch == 60 && near(r.pattern.notes[0].startStep, 0) && near(r.pattern.notes[0].lengthSteps, 1), "the played note");
        require(r.pattern.notes[1].pitch == 72 && near(r.pattern.notes[1].startStep, 2) && near(r.pattern.notes[1].lengthSteps, 1), "first echo");
        require(r.pattern.notes[2].pitch == 84 && near(r.pattern.notes[2].startStep, 4) && near(r.pattern.notes[2].lengthSteps, 1), "second echo");
    }
    // An echo that would land after the loop ends is not committed, and no note runs past the loop.
    {
        auto p = clip(4);
        p.add(60, 3, 1, 0.8f);
        const auto r = commitPattern(one(Kind::noteEcho, {3, 2, 0, 0}), p);
        require(r.ok && r.pattern.valid() && r.pattern.notes.size() == 1, "an echo past the end is left out");
    }
    // A note held to the loop's end is cut there, and a chord makes several notes at one time.
    {
        auto p = clip(8);
        p.add(60, 4, 4, 0.8f);
        const auto r = commitPattern(one(Kind::chord, {0, 0, 0, 0}), p);
        require(r.ok && r.pattern.valid(), "a chord clip is valid");
        for (const auto& n : r.pattern.notes) require(n.startStep + n.lengthSteps <= 8 + 1e-9, "no note runs past the loop");
        require(r.pattern.notes.size() >= 2, "a chord makes more than one note");
    }
    // Controllers and the loop length are kept; the committed clip never has two notes with one id.
    {
        auto p = clip(16);
        p.add(60, 0, 2); p.add(62, 2, 2);
        p.setControllerPoint({10, 1, 64});
        const auto r = commitPattern(one(Kind::pitch, {-12}), p);
        require(r.pattern.loopSteps == 16 && r.pattern.controllers.size() == 1 && r.pattern.valid(), "loop length and controllers stay");
    }
    std::cout << "PASS: MIDI FX commit renders a clip through its chain\n";
    return 0;
}
