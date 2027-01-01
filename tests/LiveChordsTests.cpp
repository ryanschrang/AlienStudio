// REQ-33, REQ-35 and REQ-40: one key or pad playing a whole chord of the key, voiced, strummed and released.
#include "LiveChords.h"
#include <algorithm>
#include <cstdlib>
#include <iostream>
#include <memory>
#include <new>
#include <set>
#include <vector>

// The chord player runs on the audio thread, so count every allocation.
static std::size_t allocations = 0;
void* operator new(std::size_t size) {
    ++allocations;
    if (auto* p = std::malloc(size == 0 ? 1 : size)) return p;
    throw std::bad_alloc();
}
void operator delete(void* p) noexcept { std::free(p); }
void operator delete(void* p, std::size_t) noexcept { std::free(p); }

using namespace alien;
using namespace alien::music;

static void require(bool ok, const char* message) {
    if (!ok) { std::cerr << message << '\n'; std::exit(1); }
}

struct Rig {
    std::unique_ptr<LiveChords> chords = std::make_unique<LiveChords>();
    ProjectMusicalScale scale{true, 0, ScaleType::major};
    LiveChordSettings settings{false, false, 0, 0};
    std::set<int> held;
    int ons{}, offs{};
    float lastVelocity{};
    auto emit() {
        return [this](int pitch, float velocity, int, int) noexcept {
            if (velocity > 0.0f) { if (held.insert(pitch).second) ++ons; else require(false, "a note struck while sounding"); lastVelocity = velocity; }
            else { require(held.erase(pitch) == 1, "a note-off for a silent note"); ++offs; }
        };
    }
    void press(int key, float velocity = 0.8f) { chords->press(key, 0, 0, velocity, scale, settings, 1000.0, emit()); }
    bool release(int key) { return chords->release(key, 0, 0, emit()); }
    std::vector<int> notes() const { return {held.begin(), held.end()}; }
};

int main() {
    const ProjectMusicalScale cMajor{true, 0, ScaleType::major}, aMinor{true, 9, ScaleType::naturalMinor};

    {   // REQ-44: a named chord, whatever the key, including one with more than four notes.
        Rig r;
        const FixedChord ninth{10, ChordType::dominant9};
        r.chords->press(0, 0, 1, 0.8f, r.scale, r.settings, 1000.0, r.emit(), &ninth);
        require(r.held.size() == 5, "all five notes of a ninth chord sound");
        std::set<int> classes;
        for (const int n : r.held) classes.insert(n % 12);
        require((classes == std::set<int>{10, 2, 5, 8, 0}), "and they are that chord's notes");
        require(r.chords->release(0, 0, 1, r.emit()) && r.held.empty(), "lifting the pad ends them all");
    }
    require(diatonicChordType(cMajor, 0, false) == ChordType::major && diatonicChordType(cMajor, 2, false) == ChordType::minor
            && diatonicChordType(cMajor, 11, false) == ChordType::diminished, "triads follow the scale degree");
    require(diatonicChordType(cMajor, 0, true) == ChordType::major7 && diatonicChordType(cMajor, 7, true) == ChordType::dominant7
            && diatonicChordType(cMajor, 9, true) == ChordType::minor7 && diatonicChordType(cMajor, 11, true) == ChordType::halfDiminished7,
            "sevenths follow the scale degree");
    require(diatonicChordType(aMinor, 9, false) == ChordType::minor && diatonicChordType(aMinor, 0, false) == ChordType::major, "a minor key");
    require(chordScale({true, 9, ScaleType::blues}).type == ScaleType::naturalMinor
            && chordScale({true, 2, ScaleType::majorPentatonic}).type == ScaleType::major && chordScale({}).defined,
            "scales without seven notes borrow their parent, and no scale is C major");
    require(padNote(cMajor, 0) == 60 && padNote(cMajor, 4) == 67 && padNote(aMinor, 2) == 72, "pads rise from the root");
    require(romanNumeral(0, ChordType::major) == "I" && romanNumeral(1, ChordType::minor7) == "ii7"
            && romanNumeral(6, ChordType::diminished) == "vii\xc2\xb0" && romanNumeral(4, ChordType::dominant7) == "V7", "Roman numerals");

    {   // One key plays its chord, and its release ends exactly that.
        Rig rig;
        const auto before = allocations;
        rig.press(62);
        require(rig.chords && !rig.held.empty(), "a key sounds");
        require(allocations == before + 3, "only the test's own set allocates");
        require(rig.notes() == std::vector<int>({62, 65, 69}), "D in C major is D minor");
        require(rig.release(62) && rig.held.empty(), "released");
        require(!rig.release(62), "a key holding nothing is not taken");
        rig.press(61);
        require(rig.notes() == std::vector<int>({60, 64, 67}), "a note outside the key plays the nearest chord of the key");
        rig.release(61);
        rig.press(74);
        require(rig.notes() == std::vector<int>({74, 77, 81}), "the chord follows the key's octave");
        rig.release(74);
    }
    {   // Two chords sharing notes: a shared note sounds until both keys are up.
        Rig rig;
        rig.press(60); rig.press(64);   // C E G, then E G B
        require(rig.held.count(64) == 1 && rig.held.count(71) == 1, "both chords");
        rig.release(60);
        require(rig.notes() == std::vector<int>({64, 67, 71}), "the shared notes stay");
        rig.release(64);
        require(rig.held.empty(), "nothing left");
    }
    {   // Smooth voicing moves by small steps and keeps the key's octave.
        Rig rig;
        rig.settings.smooth = true;
        rig.press(60);
        const auto first = rig.notes();
        rig.release(60);
        rig.press(65);
        const auto second = rig.notes();
        rig.release(65);
        for (const int pitch : second) {
            int nearest = 127;
            for (const int before : first) nearest = std::min(nearest, std::abs(pitch - before));
            require(nearest <= 2, "F follows C by steps");
        }
        rig.press(72);
        require(std::all_of(rig.held.begin(), rig.held.end(), [](int p) { return p >= 62 && p <= 86; }), "an octave up plays an octave up");
        rig.release(72);
    }
    {   // Strum: the notes come one after another, lowest first; a release before the end strikes no more.
        Rig rig;
        rig.settings.strumMs = 10;   // 10 samples at 1 kHz
        rig.press(60);
        require(rig.notes() == std::vector<int>({60}), "the lowest note at once");
        rig.chords->advance(10, rig.emit());
        require(rig.notes() == std::vector<int>({60, 64}), "then the next");
        rig.release(60);
        rig.chords->advance(100, rig.emit());
        require(rig.held.empty() && rig.ons == 2 && rig.offs == 2, "the third never starts");
    }
    {   // Humanize keeps velocities in range and every note still sounds.
        Rig rig;
        rig.settings.humanize = 100;
        for (int i = 0; i < 50; ++i) {
            rig.press(60, 1.0f);
            rig.chords->advance(64, rig.emit());
            require(rig.held.size() == 3 && rig.lastVelocity > 0.5f && rig.lastVelocity <= 1.0f, "humanized chord");
            rig.release(60);
        }
        rig.press(60);
        rig.chords->releaseRoute(0, rig.emit());
        require(rig.held.empty() && rig.chords->idle(), "a route's silence ends its chords");
    }
    std::cout << "PASS: live chords\n";
    return 0;
}
