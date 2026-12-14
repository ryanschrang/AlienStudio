#include "TapTempo.h"
#include <cmath>
#include <cstdlib>
#include <iostream>

static void require(bool ok, const char* message) {
    if (!ok) { std::cerr << message << '\n'; std::exit(1); }
}
static bool near(double a, double b, double tol) { return std::abs(a - b) <= tol; }

int main() {
    using namespace alien::tap_tempo;
    {   // Four taps 500 ms apart are 120 BPM; a lone tap says nothing yet.
        Tracker t;
        require(t.tap(1000) == 0.0, "one tap gives no tempo");
        require(near(t.tap(1500), 120.0, 0.01), "two taps 500 ms apart are 120 BPM");
        t.tap(2000);
        require(near(t.tap(2500), 120.0, 0.01) && t.taps() == 4, "four steady taps are 120 BPM");
    }
    {   // Slow and fast tempos outside the old 60-200 range.
        Tracker slow; slow.tap(0);
        require(near(slow.tap(2000), 30.0, 0.01), "2000 ms between taps is 30 BPM");
        Tracker fast; fast.tap(0);
        require(near(fast.tap(100), 600.0, 0.01), "100 ms between taps is 600 BPM");
        Tracker tooFast; tooFast.tap(0);
        require(tooFast.tap(30) == maxBpm, "a tempo above 999 is clamped");
    }
    {   // A pause longer than the reset gap starts a new count.
        Tracker t; t.tap(0); t.tap(500); t.tap(1000);
        require(t.tap(10000) == 0.0 && t.taps() == 1, "a long pause restarts the count");
        require(near(t.tap(10400), 150.0, 0.01), "the new count uses only the new taps");
    }
    {   // A missed beat (one doubled gap) is ignored as an outlier.
        Tracker t; t.tap(0); t.tap(500); t.tap(1000); t.tap(2000); t.tap(2500); const double bpm = t.tap(3000);
        require(near(bpm, 120.0, 0.01), "one missed tap does not drag the tempo down");
    }
    {   // Only the last eight taps count, so the tempo can follow a drummer who speeds up.
        Tracker t; double now = 0; for (int i = 0; i < 12; ++i) { t.tap(now); now += 600; }
        double bpm = 0; for (int i = 0; i < 8; ++i) { now += 400; bpm = t.tap(now); }
        require(t.taps() == maxTaps && near(bpm, 150.0, 1.0), "old taps drop out of the window");
    }
    {   // Time going backwards or not finite never produces a tempo.
        Tracker t; t.tap(1000);
        require(t.tap(1000) == 0.0 && t.taps() == 1, "a repeated timestamp restarts");
        require(t.tap(std::nan("")) == 0.0, "a non-finite time is ignored");
    }
    {   // Nudge stays inside 20-999.
        require(nudged(120, 1) == 121 && nudged(120, -1) == 119, "nudge moves by the step");
        require(nudged(20, -5) == 20 && nudged(998, 5) == 999, "nudge stops at the ends of the range");
    }
    std::cout << "TapTempoTests passed\n";
}
