#pragma once
#include <vector>
#include <algorithm>
#include <array>
#include <cmath>
#include <atomic>
#include <cstdint>
#include <memory>
#include <mutex>
#include "Tuning.h"

namespace alien {
enum class Waveform { sine, saw, square, fm, wavetable, modal, drum, additive, string, pulse, unison, operators };

// INST-05: struck physical models (modal synthesis). A mallet's short raised-cosine push excites a few damped resonators,
// one per vibration mode of the struck body, at that body's frequency ratios. Higher modes die away faster (by
// ratio^damping), and a harder mallet (a shorter push) reaches more of them. Ratios are textbook values for each shape.
namespace modal {
inline constexpr int modes = 6;
struct Material { const char* name; std::array<double, modes> ratio, amplitude; double damping; };
inline constexpr std::array<Material, 4> materials{{
    {"Wooden bar", {1.0, 3.99, 10.65, 0, 0, 0},           {1.0, 0.35, 0.12, 0, 0, 0},           1.6},
    {"Metal bar",  {1.0, 4.0, 10.0, 0, 0, 0},             {1.0, 0.30, 0.10, 0, 0, 0},           0.5},
    {"Glass",      {1.0, 2.76, 5.40, 8.93, 13.34, 0},     {1.0, 0.50, 0.30, 0.20, 0.10, 0},     0.7},
    {"Membrane",   {1.0, 1.59, 2.14, 2.30, 2.65, 2.92},   {1.0, 0.60, 0.45, 0.35, 0.30, 0.25},  1.0}
}};
inline constexpr int materialCount = static_cast<int>(materials.size());
}

// INST-05 part 2: plucked and bowed strings (Waveform::string), by modal synthesis of an ideal string: the string's
// vibration is the sum of its harmonics, each started at the level the pluck or bow position gives it
// (sin(k pi position) / k^(2 - brightness): a sharp pluck is 1/k^2, a bow's Helmholtz motion 1/k), so a pluck at the
// middle has no even harmonics. A plucked string's harmonic k rings down (1/e) in ring / (1 + loss (k^2 - 1))
// seconds, since higher harmonics lose energy faster; a bowed string holds its harmonics while the note is held, with
// a little filtered bow noise. Harmonics at or past 0.45 of the rate are left out.
namespace strings {
inline constexpr int harmonics = 16;
inline constexpr double loss = 0.02;        // how much faster each higher harmonic dies: k = 16 dies ~6x faster
inline constexpr double bowNoise = 0.04;    // the bow's rosin noise, relative to the string's level
// INST-05 part 5: how far each octave of bow pressure over bow speed tilts the harmonics (harmonic k is scaled by
// 2^(bowTilt r (k - 1)), r = log2(pressure / speed), clamped to +-3), so a heavier bow sounds brighter and a lighter
// one darker, keeping the same peak level.
inline constexpr double bowTilt = 0.08;
// A bow's pressure, relative to its speed, outside the octave either side of the balance (a real player's playable
// range) adds noise: per octave past it, `bowCrush` times the rosin noise for a bow pressed too hard (a crushed,
// scratchy note) and `bowAir` times for one too light (a thin, airy note).
inline constexpr double bowCrush = 4.0, bowAir = 3.0;
}

// INST-06: the drum synth (Waveform::drum). Each voice is a one-shot drum: a body (a sine whose pitch falls from
// `punch` octaves above its tune, or for hats six detuned square waves) and filtered white noise, each fading on its
// own. The kind picks the pitch sweep's speed, the noise filter (band-pass or high-pass) and, for the clap, three
// quick bursts before the tail. The noise is seeded from the note, so a hit sounds the same every time.
// INST-06 part 2: a rim's body is two sines (the classic rim resonators' spread) that fall very fast under a noise
// click; a cowbell's is two square waves through the band-pass, loud for a moment and then ringing on.
namespace drum {
enum Kind { kick, snare, hat, clap, tom, rim, cowbell, kindCount };   // new kinds go last: presets keep their kinds
struct Shape { double sweepSeconds; bool highPass; };
inline constexpr std::array<Shape, kindCount> shapes{{
    {0.040, false},   // kick: a fast fall to the tune; a little band-passed click
    {0.020, true},    // snare: a short body drop under bright noise
    {0.020, true},    // hat: metal and noise above the filter
    {0.020, false},   // clap: band-passed noise bursts
    {0.060, false},   // tom: a slower fall
    {0.003, true},    // rim: an almost instant fall under a high-passed click
    {0.015, false}    // cowbell: sweepSeconds is how fast its first loud moment drops to the ringing tail
}};
inline constexpr double rimRatio = 3.664;       // the rim's second sine to its tune (about 1667 Hz over 455 Hz)
inline constexpr double cowbellRatio = 1.4815;  // the cowbell's second square to its tune (about 800 Hz over 540 Hz)
inline constexpr double cowbellTail = 0.4;      // the cowbell's ringing level after its first loud moment
// Ratios of the six hat oscillators to the tune (a classic analogue cymbal's spread of square waves).
inline constexpr std::array<double, 6> metal{{1.0, 1.4826, 1.8003, 2.5460, 2.6302, 3.8967}};
inline constexpr double burstSeconds = 0.010;   // the clap's three bursts start 10 ms apart
inline constexpr int bursts = 3;
}


// INST-03: the built-in wavetable. Five single-cycle frames (sine, triangle, saw, square and a bright 25% pulse) that a
// voice morphs between by position (0 = sine, 1 = pulse). Each frame is built from its harmonics (additive synthesis),
// once per octave with only the harmonics that fit under Nyquist an octave up, so a voice reads the copy that cannot
// alias at its pitch. Built once, before audio (SynthEngine's constructor touches it); the audio thread only reads.
namespace wavetable {
inline constexpr int frames = 5, levels = 11, size = 2048;   // level L holds harmonics 1..(1024 >> L)
inline constexpr std::array<const char*, frames> frameNames{{"Sine", "Triangle", "Saw", "Square", "Pulse"}};
struct Tables {
    // size + 1 samples per table: the last repeats the first, so interpolation never wraps.
    std::array<float, static_cast<std::size_t>(frames * levels * (size + 1))> data{};
    Tables() noexcept {
        constexpr double pi = 3.141592653589793;
        std::array<double, size> sine{};
        for (int i = 0; i < size; ++i) sine[static_cast<std::size_t>(i)] = std::sin(2.0 * pi * i / size);
        auto amplitude = [&](int frame, int h) {
            switch (frame) {
            case 0: return h == 1 ? 1.0 : 0.0;
            case 1: return h % 2 == 0 ? 0.0 : (((h - 1) / 2) % 2 == 0 ? 1.0 : -1.0) * 8.0 / (pi * pi * h * h);
            case 2: return 2.0 / (pi * h);
            case 3: return h % 2 == 0 ? 0.0 : 4.0 / (pi * h);
            default: return 2.0 * std::sin(pi * h * 0.25) / (pi * h) * 2.0;
            }
        };
        // Built from the fewest harmonics up: each level adds its new harmonics to the one above it, so every harmonic
        // is summed once per frame. Every level of a frame is then scaled by its full-band peak (same gain throughout).
        std::array<double, size> cycle{};
        for (int frame = 0; frame < frames; ++frame) {
            cycle.fill(0.0);
            int built = 0;
            for (int level = levels - 1; level >= 0; --level) {
                for (int h = built + 1; h <= (1024 >> level); ++h) {
                    const double a = amplitude(frame, h);
                    if (a == 0.0) continue;
                    double* c = cycle.data(); const double* w = sine.data();
                    for (int i = 0, j = 0; i < size; ++i, j = (j + h) & (size - 1)) c[i] += a * w[j];
                }
                built = 1024 >> level;
                float* out = table(frame, level);
                for (int i = 0; i < size; ++i) out[i] = static_cast<float>(cycle[static_cast<std::size_t>(i)]);
                out[size] = out[0];
            }
            double peak = 0.0;
            for (int i = 0; i < size; ++i) peak = std::max(peak, std::abs(static_cast<double>(table(frame, 0)[i])));
            for (int level = 0; level < levels; ++level)
                for (int i = 0; i <= size; ++i) table(frame, level)[i] = static_cast<float>(table(frame, level)[i] / peak);
        }
    }
    float* table(int frame, int level) noexcept { return data.data() + static_cast<std::size_t>((frame * levels + level) * (size + 1)); }
    const float* table(int frame, int level) const noexcept { return data.data() + static_cast<std::size_t>((frame * levels + level) * (size + 1)); }
};
inline const Tables& tables() noexcept { static const Tables built; return built; }
// The copy with the most harmonics that stay under Nyquist at `increment` (cycles per sample, at most 0.45).
inline int levelFor(double increment) noexcept {
    int level = 0;
    while (level < levels - 1 && static_cast<double>(1024 >> level) * increment >= 0.5) ++level;
    return level;
}
// One sample at `phase` (0-1) and `position` (0-1 across the frames), linearly interpolated in time and between frames.
// `data` is laid out like Tables::data with `frameCount` frames (the factory table, or a user table below).
inline double readFrames(const float* data, int frameCount, double phase, double position, int level) noexcept {
    const double x = phase * size;
    const int i = std::clamp(static_cast<int>(x), 0, size - 1);
    const double fraction = x - i;
    const double where = std::clamp(position, 0.0, 1.0) * (frameCount - 1);
    const int frame = std::max(0, std::min(static_cast<int>(where), frameCount - 2));
    const double blend = frameCount > 1 ? where - frame : 0.0;
    const float* a = data + static_cast<std::size_t>((frame * levels + level) * (size + 1));
    const float* b = frameCount > 1 ? a + static_cast<std::size_t>(levels * (size + 1)) : a;
    const double first = a[i] + fraction * (a[i + 1] - a[i]), second = b[i] + fraction * (b[i + 1] - b[i]);
    return first + blend * (second - first);
}
inline double read(const Tables& t, double phase, double position, int level) noexcept {
    return readFrames(t.data.data(), frames, phase, position, level);
}

// INST-03 part 2: user wavetables. A user table is one to eight frames, each the levels (0 to 1) of its first 64
// harmonics (sine phase), so a table imported from a WAV file, drawn in the editor or saved in a patch or project is
// the same small list of numbers. The copies that cannot alias at each octave are built here, off the audio thread, from
// that list. A table is added once and kept for the rest of the process (identical lists share a slot), so a patch holds
// only a slot number and a playing voice can never lose the table it reads.
inline constexpr int userSlots = 64, userMaxFrames = 8, userHarmonics = 64;
using Harmonics = std::array<float, static_cast<std::size_t>(userMaxFrames * userHarmonics)>;
struct UserTable {
    int frames{0};
    Harmonics harmonics{};   // frame f, harmonic h (1 to 64) at f * userHarmonics + h - 1; unused frames are 0
    std::unique_ptr<float[]> data;   // frames * levels * (size + 1) samples, laid out like Tables::data
    bool silent{false};
};
inline std::unique_ptr<UserTable> buildUser(const Harmonics& harmonics, int frameCount) {
    constexpr double pi = 3.141592653589793;
    auto built = std::make_unique<UserTable>();
    built->frames = frameCount;
    built->harmonics = harmonics;
    built->data = std::make_unique<float[]>(static_cast<std::size_t>(frameCount * levels * (size + 1)));
    std::array<double, size> sine{};
    for (int i = 0; i < size; ++i) sine[static_cast<std::size_t>(i)] = std::sin(2.0 * pi * i / size);
    std::array<double, size> cycle{};
    bool any = false;
    for (int frame = 0; frame < frameCount; ++frame) {
        cycle.fill(0.0);
        int added = 0;
        auto at = [&](int level) { return built->data.get() + static_cast<std::size_t>((frame * levels + level) * (size + 1)); };
        for (int level = levels - 1; level >= 0; --level) {   // the fewest harmonics first, as the factory table does
            const int top = std::min(userHarmonics, 1024 >> level);
            for (int h = added + 1; h <= top; ++h) {
                const double a = harmonics[static_cast<std::size_t>(frame * userHarmonics + h - 1)];
                if (a == 0.0) continue;
                for (int i = 0, j = 0; i < size; ++i, j = (j + h) & (size - 1)) cycle[static_cast<std::size_t>(i)] += a * sine[static_cast<std::size_t>(j)];
            }
            added = std::max(added, top);
            float* out = at(level);
            for (int i = 0; i < size; ++i) out[i] = static_cast<float>(cycle[static_cast<std::size_t>(i)]);
            out[size] = out[0];
        }
        double peak = 0.0;
        for (int i = 0; i < size; ++i) peak = std::max(peak, std::abs(static_cast<double>(at(0)[i])));
        if (peak <= 0.0) continue;   // an empty frame stays silent
        any = true;
        for (int level = 0; level < levels; ++level)
            for (int i = 0; i <= size; ++i) at(level)[i] = static_cast<float>(at(level)[i] / peak);
    }
    built->silent = !any;
    return built;
}
class UserRegistry {
public:
    // Message thread only. Returns the table's slot (1 to userSlots), the existing one for an identical list, or 0 when
    // the list is not usable (not 1-8 frames, a level outside 0..1) or all slots are taken.
    int add(Harmonics harmonics, int frameCount) {
        if (frameCount < 1 || frameCount > userMaxFrames) return 0;
        for (std::size_t i = 0; i < harmonics.size(); ++i) {
            if (!std::isfinite(harmonics[i]) || harmonics[i] < 0.0f || harmonics[i] > 1.0f) return 0;
            if (i >= static_cast<std::size_t>(frameCount * userHarmonics)) harmonics[i] = 0.0f;
        }
        std::lock_guard<std::mutex> lock(mutex);
        for (int i = 0; i < used; ++i)
            if (owned[static_cast<std::size_t>(i)]->frames == frameCount && owned[static_cast<std::size_t>(i)]->harmonics == harmonics) return i + 1;
        if (used == userSlots) return 0;
        owned[static_cast<std::size_t>(used)] = buildUser(harmonics, frameCount);
        published[static_cast<std::size_t>(used)].store(owned[static_cast<std::size_t>(used)].get(), std::memory_order_release);
        return ++used;
    }
    // Any thread, lock-free. Null for slot 0 or a slot never added.
    const UserTable* get(int slot) const noexcept {
        return slot < 1 || slot > userSlots ? nullptr : published[static_cast<std::size_t>(slot - 1)].load(std::memory_order_acquire);
    }
private:
    std::mutex mutex;
    int used{0};
    std::array<std::unique_ptr<UserTable>, userSlots> owned;
    std::array<std::atomic<const UserTable*>, userSlots> published{};
};
inline UserRegistry& userTables() { static UserRegistry registry; return registry; }
}

// INST-04: operator FM (Waveform::operators). Up to six sine operators, each with a frequency ratio, detune, level and
// envelope of its own. A routing says which operators modulate which; the rest are heard. An operator is only ever
// modulated by higher-numbered ones, and the highest can also feed back into itself.
namespace fm {
inline constexpr int operators = 6;
struct Operator {
    double ratio{1.0}, detune{0.0}, level{0.0};   // ratio to the note, detune in cents, level 0..1
    double attack{0.001}, decay{0.5}, sustain{1.0}, release{0.3};
    bool operator==(const Operator&) const = default;
};
// modulators[i]: bit j set means operator j+1 modulates operator i+1. carriers: the operators that are heard.
struct Algorithm { const char* name; int operators; std::array<std::uint8_t, 6> modulators; std::uint8_t carriers; };
inline constexpr std::array<Algorithm, 16> algorithms{{
    {"4 op: 4>3>2>1",             4, {0b000010, 0b000100, 0b001000}, 0b000001},
    {"4 op: (3+4)>2>1",           4, {0b000010, 0b001100},           0b000001},
    {"4 op: 3>2>1, 4>1",          4, {0b001010, 0b000100},           0b000001},
    {"4 op: 4>3>1, 2>1",          4, {0b000110, 0, 0b001000},        0b000001},
    {"4 op: 2>1, 4>3",            4, {0b000010, 0, 0b001000},        0b000101},
    {"4 op: 4>1, 4>2, 4>3",       4, {0b001000, 0b001000, 0b001000}, 0b000111},
    {"4 op: 4>3, 1, 2",           4, {0, 0, 0b001000},               0b000111},
    {"4 op: all heard",           4, {},                             0b001111},
    {"6 op: 6>5>4>3>2>1",         6, {0b000010, 0b000100, 0b001000, 0b010000, 0b100000}, 0b000001},
    {"6 op: 3>2>1, 6>5>4",        6, {0b000010, 0b000100, 0, 0b010000, 0b100000},        0b001001},
    {"6 op: 2>1, 4>3, 6>5",       6, {0b000010, 0, 0b001000, 0, 0b100000},               0b010101},
    {"6 op: 2>1, 6>5>4>3",        6, {0b000010, 0, 0b001000, 0b010000, 0b100000},        0b000101},
    {"6 op: 6 into all",          6, {0b100000, 0b100000, 0b100000, 0b100000, 0b100000}, 0b011111},
    {"6 op: 2 to 6 into 1",       6, {0b111110},                                         0b000001},
    {"6 op: 2>1, 3 to 6 heard",   6, {0b000010},                                         0b111101},
    {"6 op: all heard",           6, {},                                                 0b111111}
}};
inline constexpr int algorithmCount = static_cast<int>(algorithms.size());
inline constexpr double depth = 4.0 * 3.141592653589793;   // the phase swing, in radians, of a modulator at full level
}

struct Patch {
    Waveform waveform;
    double attack, decay, sustain, release, cutoff;
    // INST-04 two-operator FM (Waveform::fm): a sine modulator at `fmRatio` times the note's frequency bends the sine
    // carrier's phase by up to `fmIndex` radians, scaled by velocity. The depth falls to a third over `fmDecay` seconds,
    // so a note starts bright and mellows. Unused by the other waveforms.
    double fmRatio{1.0}, fmIndex{0.0}, fmDecay{1.0};
    // INST-03 wavetable (Waveform::wavetable): a note starts at `wtPosition` (0 = sine ... 1 = pulse) and glides by
    // `wtSweep` (-1 to 1) towards the end of the table, two thirds of the way in `wtTime` seconds. Unused elsewhere.
    double wtPosition{0.0}, wtSweep{0.0}, wtTime{1.0};
    // INST-05 modal (Waveform::modal): the struck body (modal::materials), how hard the mallet is (0 soft - 1 hard,
    // raised further by velocity) and how long the fundamental rings (falls to 1/e) in seconds. Unused elsewhere.
    int material{0}; double hardness{0.5}, ring{1.0};
    // INST-06 drum (Waveform::drum): the kind (drum::Kind); the body's pitch in Hz at note 60 (other notes move it by
    // semitones), how long it takes to fall to 1/e in seconds, how many octaves above the tune it starts (raised by
    // velocity) and its level; the noise's level, fall time (1/e) and filter frequency in Hz. Unused elsewhere.
    int drumKind{0}; double drumTune{55.0}, drumDecay{0.3}, drumPunch{0.0}, drumBody{1.0}, drumNoise{0.0},
        drumNoiseDecay{0.05}, drumColor{2000.0};
    // INST-04 additive (Waveform::additive): the levels of the first eight harmonics, and how fast the upper ones fade:
    // harmonic k falls by e^-(k-1) every `addFade` seconds (0 keeps them steady), so a note starts bright and mellows.
    // Softer notes start darker. Harmonics at or past 0.45 of the rate are left out. Unused elsewhere.
    std::array<float, 8> addLevels{{1.0f, 0, 0, 0, 0, 0, 0, 0}}; double addFade{0.0};
    // INST-05 strings (Waveform::string): plucked (0) or bowed (1), and where along the string (0.02 - 0.5 of its
    // length from the end) it is plucked or bowed. `hardness` is the pluck's or bow's brightness (raised by velocity)
    // and `ring` how long a plucked string's fundamental rings (1/e) in seconds. Unused elsewhere.
    int stringBow{0}; double stringPosition{0.2};
    // INST-09 MPE instrument: how a note answers its MPE pressure while MPE is on (MIDI-08). `mpeFloor` is its level
    // at no pressure (0 starts silent and swells; 1 ignores pressure), `mpeBrightness` how many octaves full pressure
    // opens the filter, and `mpeTimbre` how far full pressure moves the sound itself: the wavetable position (up to the
    // whole table) or the FM index (up to four times). With MPE off they change nothing. The defaults are MIDI-08's.
    double mpeFloor{0.3}, mpeBrightness{0.0}, mpeTimbre{0.0};
    // INST-09 part 2: what MPE slide (CC 74) moves, and how far at the top or bottom of its travel. `filter` (the
    // default) moves the filter by `mpeSlideDepth` octaves either way (2 is MIDI-08's); `tone` moves the sound itself
    // like pressure's timbre (the wavetable position or FM index), by mpeSlideDepth / 4 of the way either way; `level`
    // leaves the note as it is with slide at or above the middle and quietens it towards the bottom, by mpeSlideDepth
    // / 4 at the very bottom. Depth 0..4.
    int mpeSlideTarget{0}; double mpeSlideDepth{2.0};
    // INST-09 part 3: a second sound in every voice, mixed with the patch's own before the filter. `layerWave` is
    // off (0, the default: the patch sounds exactly as before), sine, saw or square; it plays `layerSemitones`
    // (-24..24) plus `layerDetune` cents (-100..100) from the note, following its bends. `layerMix` (0..1) is how much
    // of the voice is the layer, and `layerPressure` (-1..1) how far full MPE pressure moves that towards the layer
    // (or, below 0, back towards the patch's own sound), so pressure crossfades between the two.
    int layerWave{0}; double layerSemitones{0.0}, layerDetune{0.0}, layerMix{0.0}, layerPressure{0.0};
    // INST-05 part 3: a string's stiffness B (0..0.02). A stiff string's harmonic k plays at k sqrt(1 + B k^2) times
    // the note instead of exactly k times, so the upper ones run sharp, as on a piano (B is about 0.0001 - 0.001 there;
    // larger is wire or bell-like). 0, the default, is the ideal string and sounds exactly as before. Strings only.
    double stringStiffness{0.0};
    // INST-05 part 4: how fast stiffness rises with pitch, as on a real piano, whose short treble strings are much
    // stiffer than its long bass ones. A note plays with stiffness B 2^(track (note - 60) / 12), up to 0.02: at 1 it
    // doubles every octave above middle C and halves every octave below; 0, the default, keeps B on every note. 0..3.
    double stringStiffnessTrack{0.0};
    // INST-05 part 5: a bowed string's bow pressure and bow speed (0..1). Speed sets the level (0.5 + speed times; a
    // bow barely pressed, under 0.25, also fades the note out); pressure over speed tilts the harmonics, brighter for
    // a heavier bow, and adds noise once it is more than double or under half (see strings::bowTilt). With
    // `stringBowLive` on and MPE expression on the note, its pressure is the bow pressure and its slide the bow speed
    // (the middle of the slide is 0.5). 0.5 and 0.5, the defaults, sound exactly as before. Bowed strings only.
    double stringBowPressure{0.5}, stringBowSpeed{0.5}; int stringBowLive{0};
    // INST-11 / FX-03: PWM pulse (Waveform::pulse). `pulseWidth` is the duty cycle (0.05..0.5); `pwmDepth` how far an
    // LFO moves it (0..1 of the remaining room toward a thin pulse); `pwmRate` the LFO rate in Hz. Unused elsewhere.
    double pulseWidth{0.5}, pwmDepth{0.0}, pwmRate{4.0};
    // INST-11 / FX-03: unison supersaw (Waveform::unison). Seven detuned saws; `unisonDetune` is the outer voices'
    // offset in cents (0..50). Unused elsewhere.
    double unisonDetune{12.0};
    // INST-03 part 2: a user wavetable (wavetable::userTables slot, 1 up) in place of the five built-in frames, whose
    // position then runs across the table's own frames. 0, the default, is the built-in table. Wavetable only.
    int wtUser{0};
    // PARITY-15: the voice filter. `resonance` (0..1) peaks it at the cutoff: any amount above 0 blends in a two-pole
    // resonant low-pass (fully by 0.25). `filterEnv` (-4..4 octaves) is how far its own envelope moves the cutoff at
    // that envelope's peak; the four times and level below shape it. With resonance and filterEnv at 0, the defaults,
    // the filter is the plain one-pole and the patch sounds exactly as before.
    double resonance{0.0}, filterEnv{0.0}, filterAttack{0.0}, filterDecay{0.3}, filterSustain{1.0}, filterRelease{0.3};
    // PARITY-15: two LFOs, restarted by each note (rates in Hz, shapes lfoshape::), and a modulation matrix of four
    // slots. A slot adds its source (modsource::) times its amount (-1..1) to its target (modtarget::); full amount
    // is 12 semitones of pitch, 4 octaves of cutoff, the whole level, wavetable or FM timbre, resonance or pulse
    // width. LFOs run -1 to 1; the filter envelope, velocity and mod wheel 0 to 1. A slot with no source, no target
    // or no amount does nothing, and that is the default.
    double lfo1Rate{4.0}, lfo2Rate{0.5};
    int lfo1Shape{0}, lfo2Shape{0};
    int modSource1{0}, modSource2{0}, modSource3{0}, modSource4{0};
    int modTarget1{0}, modTarget2{0}, modTarget3{0}, modTarget4{0};
    double modAmount1{0.0}, modAmount2{0.0}, modAmount3{0.0}, modAmount4{0.0};
    // PARITY-15: the synth's own effects, on the sum of its voices in this order. `fxDrive` (0..1) is a soft
    // saturation, `fxCrush` (0..1) lowers the word length to about 4 bits and holds each sample up to 16, and
    // `fxChorus` (0..1) mixes in a copy delayed 7 to 12 ms that sways at `fxChorusRate` Hz. All 0 by default,
    // where the synth sounds exactly as before. Longer echoes and reverb are the track's insert effects.
    double fxDrive{0.0}, fxCrush{0.0}, fxChorus{0.0}, fxChorusRate{0.8};
    // INST-04: operator FM (Waveform::operators). `fmAlgorithm` picks the routing (fm::algorithms), `fmFeedback`
    // (0..1) feeds the highest operator of the routing back into itself, `fmOps` are operators 1 to 6.
    int fmAlgorithm{8};
    double fmFeedback{0.0};
    std::array<fm::Operator, fm::operators> fmOps{};
};
namespace lfoshape { inline constexpr int sine = 0, triangle = 1, saw = 2, square = 3, count = 4; }
namespace modsource { inline constexpr int off = 0, lfo1 = 1, lfo2 = 2, filterEnv = 3, velocity = 4, wheel = 5, count = 6; }
namespace modtarget { inline constexpr int off = 0, pitch = 1, cutoff = 2, level = 3, timbre = 4, resonance = 5, pulseWidth = 6, count = 7; }
struct ModSlot { int source, target; double amount; };
inline std::array<ModSlot, 4> modSlots(const Patch& p) noexcept {
    return {{{p.modSource1, p.modTarget1, p.modAmount1}, {p.modSource2, p.modTarget2, p.modAmount2},
             {p.modSource3, p.modTarget3, p.modAmount3}, {p.modSource4, p.modTarget4, p.modAmount4}}};
}
namespace unison {
inline constexpr int voices = 7;
// Fractions of the detune span for the seven saws (centre at 0, outer at +-1).
inline constexpr std::array<double, voices> spread{{-1.0, -2.0 / 3.0, -1.0 / 3.0, 0.0, 1.0 / 3.0, 2.0 / 3.0, 1.0}};
}
namespace mpeslide { inline constexpr int filter = 0, tone = 1, level = 2, targetCount = 3; }
namespace layerwave { inline constexpr int off = 0, sine = 1, saw = 2, square = 3, count = 4; }
// EDM and pop sounds: the basics positionally, anything else set by name.
constexpr Patch voiced(Waveform wave, double attack, double decay, double sustain, double release, double cutoff) {
    return Patch{wave, attack, decay, sustain, release, cutoff};
}
constexpr Patch superSaw(double attack, double decay, double sustain, double release, double cutoff, double detune,
                         int layer = layerwave::off, double semitones = 0.0, double mix = 0.0) {
    auto p = voiced(Waveform::unison, attack, decay, sustain, release, cutoff);
    p.unisonDetune = detune; p.layerWave = layer; p.layerSemitones = semitones; p.layerMix = mix;
    return p;
}
constexpr Patch fmVoice(double attack, double decay, double sustain, double release, double cutoff, double ratio, double index, double fall) {
    auto p = voiced(Waveform::fm, attack, decay, sustain, release, cutoff);
    p.fmRatio = ratio; p.fmIndex = index; p.fmDecay = fall;
    return p;
}
constexpr Patch operatorVoice(double attack, double decay, double sustain, double release, double cutoff, int algorithm,
                              double feedback, std::array<fm::Operator, fm::operators> ops) {
    auto p = voiced(Waveform::operators, attack, decay, sustain, release, cutoff);
    p.fmAlgorithm = algorithm; p.fmFeedback = feedback; p.fmOps = ops;
    return p;
}
constexpr Patch drumVoice(int kind, double release, double tune, double decay, double punch, double body, double noise,
                          double noiseDecay, double colour) {
    auto p = voiced(Waveform::drum, 0.001, 0.01, 1.0, release, 16000.0);
    p.drumKind = kind; p.drumTune = tune; p.drumDecay = decay; p.drumPunch = punch; p.drumBody = body;
    p.drumNoise = noise; p.drumNoiseDecay = noiseDecay; p.drumColor = colour;
    return p;
}
// Factory sounds. Indices 0-2 are stored in existing projects and must keep
// their sound; add new presets only at the end.
inline constexpr std::array<Patch, 75> presets{{
    // waveform          attack  decay  sustain release cutoff
    {Waveform::saw,      0.01,   0.12,  0.7,    0.18,   8000.0}, // Lead (saw)
    {Waveform::square,   0.005,  0.12,  0.6,    0.08,   900.0},  // Bass (square)
    {Waveform::sine,     0.002,  0.18,  0.0,    0.12,   6000.0}, // Pluck (sine)
    {Waveform::sine,     0.004,  0.30,  0.85,   0.10,   400.0},  // Sub Bass
    {Waveform::saw,      0.002,  0.16,  0.15,   0.08,   700.0},  // Acid Bass
    {Waveform::saw,      0.45,   0.80,  0.75,   1.20,   2200.0}, // Soft Pad
    {Waveform::saw,      0.30,   0.40,  0.85,   0.70,   5200.0}, // Strings
    {Waveform::saw,      0.06,   0.25,  0.70,   0.25,   3200.0}, // Brass
    {Waveform::square,   0.01,   0.10,  0.65,   0.15,   4200.0}, // Square Lead
    {Waveform::square,   0.005,  0.05,  1.00,   0.06,   2600.0}, // Organ
    {Waveform::sine,     0.003,  0.90,  0.25,   0.60,   7000.0}, // Electric Keys
    {Waveform::sine,     0.001,  1.40,  0.00,   1.20,   9000.0}, // Bell
    // INST-04 FM          attack  decay  sustain release cutoff   ratio index decay
    {Waveform::fm,       0.002,  1.20,  0.30,   0.50,   9000.0,  1.0,  3.5,  0.8},  // FM Electric Piano
    {Waveform::fm,       0.001,  2.50,  0.00,   1.20,   12000.0, 3.5,  6.0,  2.0},  // FM Bell
    {Waveform::fm,       0.002,  0.30,  0.60,   0.10,   3000.0,  1.0,  4.0,  0.15}, // FM Bass
    // INST-03 wavetable   attack  decay  sustain release cutoff   (FM unused)    position sweep time
    {Waveform::wavetable, 0.60,  1.00,  0.80,   1.20,   6000.0,  1.0,  0.0,  1.0,  0.00,  0.75,  3.0},  // WT Sweep Pad
    {Waveform::wavetable, 0.005, 0.20,  0.75,   0.20,   9000.0,  1.0,  0.0,  1.0,  0.70,  0.30,  0.4},  // WT Digital Lead
    {Waveform::wavetable, 0.003, 0.25,  0.70,   0.10,   2500.0,  1.0,  0.0,  1.0,  0.90, -0.65,  0.2},  // WT Growl Bass
    // INST-05 modal       attack  decay  sustain release cutoff   (FM and wavetable unused)          material hard ring
    {Waveform::modal,    0.001,  0.01,  1.00,   0.15,   16000.0, 1.0, 0.0, 1.0, 0.0, 0.0, 1.0,  0, 0.40, 0.60},  // Marimba
    {Waveform::modal,    0.001,  0.01,  1.00,   0.80,   16000.0, 1.0, 0.0, 1.0, 0.0, 0.0, 1.0,  1, 0.50, 3.00},  // Vibraphone
    {Waveform::modal,    0.001,  0.01,  1.00,   1.00,   16000.0, 1.0, 0.0, 1.0, 0.0, 0.0, 1.0,  2, 0.80, 2.00},  // Struck Glass
    {Waveform::modal,    0.001,  0.01,  1.00,   0.10,   16000.0, 1.0, 0.0, 1.0, 0.0, 0.0, 1.0,  3, 0.60, 0.35},  // Hand Drum
    // INST-06 drum        attack  decay  sustain release cutoff   (FM, wavetable and modal unused)              kind        tune   decay punch body noise nDecay color
    {Waveform::drum,     0.001,  0.01,  1.00,   0.30,   16000.0, 1.0, 0.0, 1.0, 0.0, 0.0, 1.0, 0, 0.5, 1.0, drum::kick,  50.0,  0.35, 2.5, 1.0, 0.15, 0.010, 3000.0},  // Drum Kick
    {Waveform::drum,     0.001,  0.01,  1.00,   0.20,   16000.0, 1.0, 0.0, 1.0, 0.0, 0.0, 1.0, 0, 0.5, 1.0, drum::snare, 185.0, 0.12, 0.6, 0.6, 0.80, 0.180, 1800.0},  // Drum Snare
    {Waveform::drum,     0.001,  0.01,  1.00,   0.06,   16000.0, 1.0, 0.0, 1.0, 0.0, 0.0, 1.0, 0, 0.5, 1.0, drum::hat,   400.0, 0.04, 0.0, 0.5, 0.70, 0.050, 7000.0},  // Drum Closed Hat
    {Waveform::drum,     0.001,  0.01,  1.00,   0.50,   16000.0, 1.0, 0.0, 1.0, 0.0, 0.0, 1.0, 0, 0.5, 1.0, drum::hat,   400.0, 0.30, 0.0, 0.5, 0.70, 0.400, 7000.0},  // Drum Open Hat
    {Waveform::drum,     0.001,  0.01,  1.00,   0.25,   16000.0, 1.0, 0.0, 1.0, 0.0, 0.0, 1.0, 0, 0.5, 1.0, drum::clap,  100.0, 0.01, 0.0, 0.0, 1.00, 0.200, 1200.0},  // Drum Clap
    {Waveform::drum,     0.001,  0.01,  1.00,   0.40,   16000.0, 1.0, 0.0, 1.0, 0.0, 0.0, 1.0, 0, 0.5, 1.0, drum::tom,   110.0, 0.40, 0.8, 1.0, 0.10, 0.020, 2500.0},  // Drum Tom
    // INST-04 additive    attack  decay  sustain release cutoff   (FM, wavetable, modal and drum unused)                                               harmonic levels 1-8                          fade
    {Waveform::additive, 0.005,  0.05,  1.00,   0.06,   16000.0, 1.0, 0.0, 1.0, 0.0, 0.0, 1.0, 0, 0.5, 1.0, 0, 55.0, 0.3, 0.0, 1.0, 0.0, 0.05, 2000.0, {{1.0f, 0.8f, 0.6f, 0.0f, 0.5f, 0.0f, 0.3f, 0.2f}}, 0.0},  // Additive Organ
    {Waveform::additive, 0.80,   1.00,  0.80,   1.50,   16000.0, 1.0, 0.0, 1.0, 0.0, 0.0, 1.0, 0, 0.5, 1.0, 0, 55.0, 0.3, 0.0, 1.0, 0.0, 0.05, 2000.0, {{1.0f, 0.0f, 0.5f, 0.0f, 0.3f, 0.0f, 0.2f, 0.0f}}, 4.0},  // Additive Glass Pad
    {Waveform::additive, 0.002,  1.50,  0.20,   0.40,   16000.0, 1.0, 0.0, 1.0, 0.0, 0.0, 1.0, 0, 0.5, 1.0, 0, 55.0, 0.3, 0.0, 1.0, 0.0, 0.05, 2000.0, {{1.0f, 0.7f, 0.5f, 0.4f, 0.3f, 0.25f, 0.2f, 0.15f}}, 0.6},  // Additive Bright Keys
    {Waveform::additive, 0.01,   0.20,  0.80,   0.15,   16000.0, 1.0, 0.0, 1.0, 0.0, 0.0, 1.0, 0, 0.5, 1.0, 0, 55.0, 0.3, 0.0, 1.0, 0.0, 0.05, 2000.0, {{1.0f, 0.0f, 0.33f, 0.0f, 0.2f, 0.0f, 0.14f, 0.0f}}, 0.0},  // Additive Hollow Lead
    // INST-05 strings     attack  decay  sustain release cutoff   (FM, wavetable unused)        hard ring  (drum, additive unused)                                          bow position
    {Waveform::string,   0.001,  0.01,  1.00,   0.30,   16000.0, 1.0, 0.0, 1.0, 0.0, 0.0, 1.0, 0, 0.35, 2.0, 0, 55.0, 0.3, 0.0, 1.0, 0.0, 0.05, 2000.0, {{1.0f, 0, 0, 0, 0, 0, 0, 0}}, 0.0, 0, 0.18},  // Nylon Guitar
    {Waveform::string,   0.001,  0.01,  1.00,   1.00,   16000.0, 1.0, 0.0, 1.0, 0.0, 0.0, 1.0, 0, 0.15, 3.5, 0, 55.0, 0.3, 0.0, 1.0, 0.0, 0.05, 2000.0, {{1.0f, 0, 0, 0, 0, 0, 0, 0}}, 0.0, 0, 0.30},  // Harp
    {Waveform::string,   0.001,  0.01,  1.00,   0.12,   16000.0, 1.0, 0.0, 1.0, 0.0, 0.0, 1.0, 0, 0.55, 1.2, 0, 55.0, 0.3, 0.0, 1.0, 0.0, 0.05, 2000.0, {{1.0f, 0, 0, 0, 0, 0, 0, 0}}, 0.0, 0, 0.12},  // Plucked Bass
    {Waveform::string,   0.15,   0.10,  1.00,   0.35,   16000.0, 1.0, 0.0, 1.0, 0.0, 0.0, 1.0, 0, 0.90, 1.0, 0, 55.0, 0.3, 0.0, 1.0, 0.0, 0.05, 2000.0, {{1.0f, 0, 0, 0, 0, 0, 0, 0}}, 0.0, 1, 0.11},  // Bowed Cello
    // INST-09 MPE         attack  decay  sustain release cutoff   ratio index decay  pos  sweep time  (modal)        (drum)                                     (additive)                       (string)  floor bright timbre
    {Waveform::wavetable, 0.05,  0.30,  1.00,   0.80,   1200.0,  1.0, 0.0, 1.0,  0.10, 0.0, 1.0, 0, 0.5, 1.0, 0, 55.0, 0.3, 0.0, 1.0, 0.0, 0.05, 2000.0, {{1.0f, 0, 0, 0, 0, 0, 0, 0}}, 0.0, 0, 0.2, 0.0, 3.0, 0.8},  // MPE Breath Pad
    {Waveform::fm,       0.02,   0.30,  1.00,   0.40,   6000.0,  2.0, 1.5, 10.0, 0.0,  0.0, 1.0, 0, 0.5, 1.0, 0, 55.0, 0.3, 0.0, 1.0, 0.0, 0.05, 2000.0, {{1.0f, 0, 0, 0, 0, 0, 0, 0}}, 0.0, 0, 0.2, 0.1, 1.0, 1.0},  // MPE FM Voice
    {Waveform::string,   0.05,   0.10,  1.00,   0.40,   1500.0,  1.0, 0.0, 1.0,  0.0,  0.0, 1.0, 0, 0.8, 1.0, 0, 55.0, 0.3, 0.0, 1.0, 0.0, 0.05, 2000.0, {{1.0f, 0, 0, 0, 0, 0, 0, 0}}, 0.0, 1, 0.12, 0.0, 3.0, 0.0},  // MPE Bowed Swell
    {Waveform::saw,      0.005,  0.40,  0.60,   0.50,   800.0,   1.0, 0.0, 1.0,  0.0,  0.0, 1.0, 0, 0.5, 1.0, 0, 55.0, 0.3, 0.0, 1.0, 0.0, 0.05, 2000.0, {{1.0f, 0, 0, 0, 0, 0, 0, 0}}, 0.0, 0, 0.2, 0.4, 4.0, 0.0},  // MPE Press Lead
    // INST-09 part 2: slide moves the wavetable (Morph Pad) or fades the note (Slide Swell Keys)     floor bright timbre  slide target, depth
    {Waveform::wavetable, 0.03,  0.30,  1.00,   0.60,   3000.0,  1.0, 0.0, 1.0,  0.40, 0.0, 1.0, 0, 0.5, 1.0, 0, 55.0, 0.3, 0.0, 1.0, 0.0, 0.05, 2000.0, {{1.0f, 0, 0, 0, 0, 0, 0, 0}}, 0.0, 0, 0.2, 0.3, 1.0, 0.0, 1, 4.0},  // MPE Morph Pad
    {Waveform::additive, 0.005,  0.80,  0.70,   0.50,   12000.0, 1.0, 0.0, 1.0,  0.0,  0.0, 1.0, 0, 0.5, 1.0, 0, 55.0, 0.3, 0.0, 1.0, 0.0, 0.05, 2000.0, {{1.0f, 0.5f, 0.3f, 0.15f, 0.08f, 0, 0, 0}}, 1.5, 0, 0.2, 0.6, 0.0, 0.0, 2, 4.0},  // MPE Slide Keys
    // INST-09 part 3: two sounds in one voice                                                                                        slide  layer: wave semis detune mix pressure
    {Waveform::saw,      0.005,  0.30,  0.80,   0.40,   3000.0,  1.0, 0.0, 1.0,  0.0,  0.0, 1.0, 0, 0.5, 1.0, 0, 55.0, 0.3, 0.0, 1.0, 0.0, 0.05, 2000.0, {{1.0f, 0, 0, 0, 0, 0, 0, 0}}, 0.0, 0, 0.2, 0.3, 0.5, 0.0, 0, 2.0, 3, 12.0, 0.0, 0.0, 1.0},  // MPE Dual Lead
    {Waveform::saw,      0.01,   0.40,  0.80,   0.50,   5000.0,  1.0, 0.0, 1.0,  0.0,  0.0, 1.0, 0, 0.5, 1.0, 0, 55.0, 0.3, 0.0, 1.0, 0.0, 0.05, 2000.0, {{1.0f, 0, 0, 0, 0, 0, 0, 0}}, 0.0, 0, 0.2, 0.3, 0.0, 0.0, 0, 2.0, 2, 0.0, 14.0, 0.5, 0.0},  // Layer Wide Saw
    // INST-05 part 3: stiff strings  attack decay sustain release cutoff  (FM .. additive unused)                                                        hard  ring                                                                       bow position (MPE, slide, layer defaults)           stiffness
    {Waveform::string,   0.001,  0.01,  1.00,   0.25,   16000.0, 1.0, 0.0, 1.0, 0.0, 0.0, 1.0, 0, 0.55, 3.5, 0, 55.0, 0.3, 0.0, 1.0, 0.0, 0.05, 2000.0, {{1.0f, 0, 0, 0, 0, 0, 0, 0}}, 0.0, 0, 0.12, 0.3, 0.0, 0.0, 0, 2.0, 0, 0.0, 0.0, 0.0, 0.0, 0.0004},  // String Piano
    {Waveform::string,   0.001,  0.01,  1.00,   0.60,   16000.0, 1.0, 0.0, 1.0, 0.0, 0.0, 1.0, 0, 0.80, 2.5, 0, 55.0, 0.3, 0.0, 1.0, 0.0, 0.05, 2000.0, {{1.0f, 0, 0, 0, 0, 0, 0, 0}}, 0.0, 0, 0.23, 0.3, 0.0, 0.0, 0, 2.0, 0, 0.0, 0.0, 0.0, 0.0, 0.006},  // Stiff Wire
    // INST-06 part 2 drum attack  decay  sustain release cutoff   (FM, wavetable and modal unused)              kind          tune   decay  punch body noise nDecay color
    {Waveform::drum,     0.001,  0.01,  1.00,   0.05,   16000.0, 1.0, 0.0, 1.0, 0.0, 0.0, 1.0, 0, 0.5, 1.0, drum::rim,     455.0, 0.012, 0.3, 1.0, 0.40, 0.008, 5000.0},  // Drum Rim
    {Waveform::drum,     0.001,  0.01,  1.00,   0.30,   16000.0, 1.0, 0.0, 1.0, 0.0, 0.0, 1.0, 0, 0.5, 1.0, drum::cowbell, 540.0, 0.300, 0.0, 1.0, 0.00, 0.010, 1400.0},  // Drum Cowbell
    // INST-05 part 4: a piano whose stiffness rises with pitch                                                                                                                                                                                       stiffness track
    {Waveform::string,   0.001,  0.01,  1.00,   0.30,   16000.0, 1.0, 0.0, 1.0, 0.0, 0.0, 1.0, 0, 0.60, 3.0, 0, 55.0, 0.3, 0.0, 1.0, 0.0, 0.05, 2000.0, {{1.0f, 0, 0, 0, 0, 0, 0, 0}}, 0.0, 0, 0.12, 0.3, 0.0, 0.0, 0, 2.0, 0, 0.0, 0.0, 0.0, 0.0, 0.0004, 1.5},  // Concert Piano
    // INST-05 part 5: an MPE violin; pressure is the bow pressure and slide the bow speed (slide moves no filter)                                                                  floor                     (slide, layer, stiffness)            bow pressure, speed, live
    {Waveform::string,   0.08,   0.10,  1.00,   0.30,   9000.0,  1.0, 0.0, 1.0, 0.0, 0.0, 1.0, 0, 0.80, 1.0, 0, 55.0, 0.3, 0.0, 1.0, 0.0, 0.05, 2000.0, {{1.0f, 0, 0, 0, 0, 0, 0, 0}}, 0.0, 1, 0.10, 1.0, 0.0, 0.0, 0, 0.0, 0, 0.0, 0.0, 0.0, 0.0, 0.0, 0.0, 0.5, 0.5, 1},  // MPE Bowed Violin
    // INST-11 PWM / unison (defaults fill earlier fields; pulseWidth/pwmDepth/pwmRate/unisonDetune at the end)
    {Waveform::pulse,    0.005,  0.12,  0.70,   0.15,   5000.0,  1.0, 0.0, 1.0, 0.0, 0.0, 1.0, 0, 0.5, 1.0, 0, 55.0, 0.3, 0.0, 1.0, 0.0, 0.05, 2000.0, {{1.0f, 0, 0, 0, 0, 0, 0, 0}}, 0.0, 0, 0.2, 0.3, 0.0, 0.0, 0, 2.0, 0, 0.0, 0.0, 0.0, 0.0, 0.0, 0.0, 0.5, 0.5, 0, 0.25, 0.0, 4.0, 12.0},  // PWM Lead
    {Waveform::pulse,    0.002,  0.18,  0.55,   0.10,   1800.0,  1.0, 0.0, 1.0, 0.0, 0.0, 1.0, 0, 0.5, 1.0, 0, 55.0, 0.3, 0.0, 1.0, 0.0, 0.05, 2000.0, {{1.0f, 0, 0, 0, 0, 0, 0, 0}}, 0.0, 0, 0.2, 0.3, 0.0, 0.0, 0, 2.0, 0, 0.0, 0.0, 0.0, 0.0, 0.0, 0.0, 0.5, 0.5, 0, 0.18, 0.55, 0.35, 12.0}, // PWM Bass
    {Waveform::pulse,    0.40,   0.80,  0.85,   1.20,   3500.0,  1.0, 0.0, 1.0, 0.0, 0.0, 1.0, 0, 0.5, 1.0, 0, 55.0, 0.3, 0.0, 1.0, 0.0, 0.05, 2000.0, {{1.0f, 0, 0, 0, 0, 0, 0, 0}}, 0.0, 0, 0.2, 0.3, 0.0, 0.0, 0, 2.0, 0, 0.0, 0.0, 0.0, 0.0, 0.0, 0.0, 0.5, 0.5, 0, 0.35, 0.70, 0.20, 12.0}, // PWM Pad
    {Waveform::unison,   0.01,   0.20,  0.75,   0.25,   7000.0,  1.0, 0.0, 1.0, 0.0, 0.0, 1.0, 0, 0.5, 1.0, 0, 55.0, 0.3, 0.0, 1.0, 0.0, 0.05, 2000.0, {{1.0f, 0, 0, 0, 0, 0, 0, 0}}, 0.0, 0, 0.2, 0.3, 0.0, 0.0, 0, 2.0, 0, 0.0, 0.0, 0.0, 0.0, 0.0, 0.0, 0.5, 0.5, 0, 0.5, 0.0, 4.0, 18.0}, // Unison Lead
    {Waveform::unison,   0.003,  0.15,  0.70,   0.12,   2200.0,  1.0, 0.0, 1.0, 0.0, 0.0, 1.0, 0, 0.5, 1.0, 0, 55.0, 0.3, 0.0, 1.0, 0.0, 0.05, 2000.0, {{1.0f, 0, 0, 0, 0, 0, 0, 0}}, 0.0, 0, 0.2, 0.3, 0.0, 0.0, 0, 2.0, 0, 0.0, 0.0, 0.0, 0.0, 0.0, 0.0, 0.5, 0.5, 0, 0.5, 0.0, 4.0, 10.0}, // Unison Bass
    {Waveform::unison,   0.50,   1.00,  0.85,   1.50,   4500.0,  1.0, 0.0, 1.0, 0.0, 0.0, 1.0, 0, 0.5, 1.0, 0, 55.0, 0.3, 0.0, 1.0, 0.0, 0.05, 2000.0, {{1.0f, 0, 0, 0, 0, 0, 0, 0}}, 0.0, 0, 0.2, 0.3, 0.0, 0.0, 0, 2.0, 0, 0.0, 0.0, 0.0, 0.0, 0.0, 0.0, 0.5, 0.5, 0, 0.5, 0.0, 4.0, 28.0}, // Unison Pad
    // EDM and pop
    superSaw(0.005,  0.25,  0.80,   0.30,   11000.0, 24.0, layerwave::square, -12.0, 0.2),  // EDM Supersaw Lead
    superSaw(0.001,  0.18,  0.00,   0.16,   5000.0, 16.0),  // EDM Pluck
    superSaw(0.03,   0.50,  0.70,   0.45,   6500.0, 32.0, layerwave::saw, 12.0, 0.25),  // Future Bass Chords
    superSaw(0.25,   0.80,  0.80,   0.90,   5500.0, 22.0, layerwave::saw, -12.0, 0.3),  // Trance Gate Pad
    superSaw(0.008,  0.30,  0.85,   0.15,   650.0, 26.0, layerwave::sine, -12.0, 0.45),  // Reese Bass
    voiced(Waveform::sine, 0.002, 1.60,  0.00,   0.20,   1200.0),  // 808 Bass
    fmVoice(0.003,   0.28,  0.35,   0.10,   900.0, 1.0, 1.8, 0.12),  // Deep House Bass
    fmVoice(0.001,   0.22,  0.00,   0.10,   5000.0, 2.0, 3.0, 0.05),  // Donk Bass
    fmVoice(0.002,   1.10,  0.20,   0.35,   6500.0, 1.0, 1.4, 0.45),  // Pop Keys
    superSaw(0.04,   0.30,  0.65,   0.20,   3400.0, 9.0),  // Pop Synth Brass
    drumVoice(drum::kick,  0.30, 48.0, 0.45, 3.0, 1.0, 0.20, 0.012, 3500.0),  // Big Room Kick
    drumVoice(drum::kick,  0.80, 41.0, 1.20, 1.6, 1.0, 0.05, 0.008, 2500.0),  // Trap 808 Kick
    drumVoice(drum::clap,  0.30, 100.0, 0.01, 0.0, 0.0, 1.00, 0.260, 1700.0),  // EDM Clap
    drumVoice(drum::hat,   0.04, 520.0, 0.025, 0.0, 0.4, 0.80, 0.025, 9000.0),  // Trap Hat
    // INST-04 operator FM: ratio, detune (cents), level, then each operator's attack, decay, sustain, release
    operatorVoice(0.002, 1.60, 0.20, 0.45, 12000.0, 10, 0.20, {{   // FM6 Tine Piano
        {1.0, 0.0, 1.00, 0.001, 1.80, 0.20, 0.40}, {1.0, 0.0, 0.45, 0.001, 0.70, 0.10, 0.30},
        {1.0, 4.0, 0.60, 0.001, 1.50, 0.15, 0.40}, {14.0, 0.0, 0.25, 0.001, 0.08, 0.00, 0.10},
        {1.0, -4.0, 0.80, 0.001, 1.60, 0.20, 0.40}, {1.0, 0.0, 0.35, 0.001, 0.90, 0.10, 0.30}}}),
    operatorVoice(0.001, 3.50, 0.00, 1.20, 14000.0, 10, 0.00, {{   // FM6 Tower Bell
        {1.0, 0.0, 1.00, 0.001, 3.50, 0.00, 1.20}, {3.5, 0.0, 0.55, 0.001, 2.50, 0.00, 1.20},
        {2.0, 3.0, 0.50, 0.001, 2.00, 0.00, 1.20}, {7.0, 0.0, 0.35, 0.001, 1.20, 0.00, 0.80},
        {0.5, 0.0, 0.40, 0.001, 3.00, 0.00, 1.20}, {1.41, 0.0, 0.40, 0.001, 1.60, 0.00, 1.00}}}),
    operatorVoice(0.002, 0.35, 0.60, 0.10, 4000.0, 8, 0.35, {{     // FM6 Slap Bass
        {1.0, 0.0, 1.00, 0.001, 0.40, 0.70, 0.10}, {1.0, 0.0, 0.55, 0.001, 0.20, 0.25, 0.10},
        {2.0, 0.0, 0.35, 0.001, 0.12, 0.10, 0.08}, {1.0, 0.0, 0.30, 0.001, 0.10, 0.10, 0.08},
        {3.0, 0.0, 0.25, 0.001, 0.06, 0.00, 0.05}, {1.0, 0.0, 0.40, 0.001, 0.15, 0.20, 0.08}}}),
    operatorVoice(0.010, 0.10, 1.00, 0.12, 16000.0, 15, 0.15, {{   // FM6 Drawbar Organ
        {0.5, 0.0, 0.90, 0.005, 0.10, 1.00, 0.10}, {1.0, 2.0, 1.00, 0.005, 0.10, 1.00, 0.10},
        {1.5, 0.0, 0.50, 0.005, 0.10, 1.00, 0.10}, {2.0, -2.0, 0.70, 0.005, 0.10, 1.00, 0.10},
        {4.0, 0.0, 0.40, 0.005, 0.10, 1.00, 0.10}, {6.0, 0.0, 0.25, 0.005, 0.10, 1.00, 0.10}}}),
    operatorVoice(0.060, 0.30, 0.85, 0.20, 9000.0, 4, 0.40, {{     // FM4 Brass
        {1.0, -3.0, 1.00, 0.050, 0.30, 0.90, 0.20}, {1.0, 0.0, 0.50, 0.090, 0.40, 0.70, 0.20},
        {1.0, 3.0, 1.00, 0.070, 0.30, 0.90, 0.20}, {1.0, 0.0, 0.45, 0.110, 0.50, 0.65, 0.20}}})
}};
// Display names, index-aligned with presets.
inline constexpr std::array<const char*, presets.size()> presetNames{{
    "Lead (saw)", "Bass (square)", "Pluck (sine)", "Sub Bass", "Acid Bass", "Soft Pad",
    "Strings", "Brass", "Square Lead", "Organ", "Electric Keys", "Bell",
    "FM Electric Piano", "FM Bell", "FM Bass", "WT Sweep Pad", "WT Digital Lead", "WT Growl Bass",
    "Marimba", "Vibraphone", "Struck Glass", "Hand Drum",
    "Drum Kick", "Drum Snare", "Drum Closed Hat", "Drum Open Hat", "Drum Clap", "Drum Tom",
    "Additive Organ", "Additive Glass Pad", "Additive Bright Keys", "Additive Hollow Lead",
    "Nylon Guitar", "Harp", "Plucked Bass", "Bowed Cello",
    "MPE Breath Pad", "MPE FM Voice", "MPE Bowed Swell", "MPE Press Lead",
    "MPE Morph Pad", "MPE Slide Keys", "MPE Dual Lead", "Layer Wide Saw",
    "String Piano", "Stiff Wire",
    "Drum Rim", "Drum Cowbell", "Concert Piano", "MPE Bowed Violin",
    "PWM Lead", "PWM Bass", "PWM Pad", "Unison Lead", "Unison Bass", "Unison Pad",
    "EDM Supersaw Lead", "EDM Pluck", "Future Bass Chords", "Trance Gate Pad", "Reese Bass",
    "808 Bass", "Deep House Bass", "Donk Bass", "Pop Keys", "Pop Synth Brass",
    "Big Room Kick", "Trap 808 Kick", "EDM Clap", "Trap Hat",
    "FM6 Tine Piano", "FM6 Tower Bell", "FM6 Slap Bass", "FM6 Drawbar Organ", "FM4 Brass"
}};
inline constexpr int presetCount = static_cast<int>(presets.size());

class Envelope {
public:
    enum class Stage { idle, attack, decay, sustain, release };
    void start(const Patch& p, double rate) noexcept { start(p.attack, p.decay, p.sustain, p.release, rate); }
    void start(double a, double d, double s, double r, double rate) noexcept {
        attack = a; decay = d; sustain = s; release = r;
        sampleRate = rate; level = 0; remaining = samples(attack); stage = Stage::attack;
    }
    void stop() noexcept {
        if (stage != Stage::idle && stage != Stage::release) {
            stage = Stage::release;
            remaining = samples(release);
            releaseStep = level / static_cast<double>(remaining);
        }
    }
    double next() noexcept {
        switch (stage) {
        case Stage::attack:
            level += 1.0 / static_cast<double>(samples(attack));
            if (--remaining == 0) { level = 1.0; remaining = samples(decay); stage = Stage::decay; }
            break;
        case Stage::decay:
            level -= (1.0 - sustain) / static_cast<double>(samples(decay));
            if (--remaining == 0) {
                level = sustain;
                stage = level == 0.0 ? Stage::idle : Stage::sustain;
            }
            break;
        case Stage::release:
            level -= releaseStep;
            if (--remaining == 0) { level = 0; stage = Stage::idle; }
            break;
        default: break;
        }
        return level;
    }
    Stage state() const noexcept { return stage; }
    // INST-06: a drum whose sound has died ends at once, freeing its voice even while the note is still held.
    void finish() noexcept { stage = Stage::idle; level = 0; }
private:
    std::uint64_t samples(double seconds) const noexcept {
        return static_cast<std::uint64_t>(std::max(1.0, std::ceil(seconds * sampleRate)));
    }
    std::uint64_t remaining{};
    double attack{}, decay{}, sustain{}, release{};
    double sampleRate{44100}, level{}, releaseStep{};
    Stage stage{Stage::idle};
};

// Audio-thread owned. All storage is fixed; note and render operations never allocate.
class SynthEngine {
public:
    static constexpr std::size_t maxVoices = 16;
    // Each voice is scaled by this before summing. It used to be 1/maxVoices (-24 dB for
    // a single note), which left the built-in synth far quieter than any plugin or WAV;
    // 1/8 keeps a few simultaneous notes under full scale and the master stage handles the rest.
    static constexpr double voiceMixScale = 1.0 / 8.0;
    // Builds the INST-03 wavetables (once per process) here, off the audio thread, so a voice only ever reads them.
    SynthEngine() noexcept { wavetable::tables(); }
    void prepare(double rate) noexcept {
        sampleRate = rate > 0 && std::isfinite(rate) ? rate : 44100;
        gainSmoothing = gainCoefficient(sampleRate);
        allSoundOff();
    }
    void setPatch(Patch p) noexcept {
        auto seconds = [](double x) { return std::isfinite(x) ? std::clamp(x, 0.0, 10.0) : 0.0; };
        p.attack = seconds(p.attack); p.decay = seconds(p.decay); p.release = seconds(p.release);
        p.sustain = std::isfinite(p.sustain) ? std::clamp(p.sustain, 0.0, 1.0) : 0.0;
        p.cutoff = std::isfinite(p.cutoff) ? std::clamp(p.cutoff, 20.0, sampleRate * 0.45) : 1000;
        p.fmRatio = std::isfinite(p.fmRatio) ? std::clamp(p.fmRatio, 0.25, 16.0) : 1.0;
        p.fmIndex = std::isfinite(p.fmIndex) ? std::clamp(p.fmIndex, 0.0, 20.0) : 0.0;
        p.fmDecay = std::isfinite(p.fmDecay) ? std::clamp(p.fmDecay, 0.01, 10.0) : 1.0;
        p.wtPosition = std::isfinite(p.wtPosition) ? std::clamp(p.wtPosition, 0.0, 1.0) : 0.0;
        p.wtSweep = std::isfinite(p.wtSweep) ? std::clamp(p.wtSweep, -1.0, 1.0) : 0.0;
        p.wtTime = std::isfinite(p.wtTime) ? std::clamp(p.wtTime, 0.01, 10.0) : 1.0;
        p.material = std::clamp(p.material, 0, modal::materialCount - 1);
        p.hardness = std::isfinite(p.hardness) ? std::clamp(p.hardness, 0.0, 1.0) : 0.5;
        p.ring = std::isfinite(p.ring) ? std::clamp(p.ring, 0.01, 10.0) : 1.0;
        auto within = [](double x, double low, double high, double fallback) { return std::isfinite(x) ? std::clamp(x, low, high) : fallback; };
        p.drumKind = std::clamp(p.drumKind, 0, drum::kindCount - 1);
        p.drumTune = within(p.drumTune, 20.0, 2000.0, 55.0);
        p.drumDecay = within(p.drumDecay, 0.005, 4.0, 0.3);
        p.drumPunch = within(p.drumPunch, 0.0, 4.0, 0.0);
        p.drumBody = within(p.drumBody, 0.0, 1.0, 1.0);
        p.drumNoise = within(p.drumNoise, 0.0, 1.0, 0.0);
        p.drumNoiseDecay = within(p.drumNoiseDecay, 0.005, 4.0, 0.05);
        p.drumColor = within(p.drumColor, 100.0, 16000.0, 2000.0);
        for (auto& level : p.addLevels) level = std::isfinite(level) ? std::clamp(level, 0.0f, 1.0f) : 0.0f;
        p.addFade = within(p.addFade, 0.0, 10.0, 0.0);
        p.stringBow = std::clamp(p.stringBow, 0, 1);
        p.stringPosition = within(p.stringPosition, 0.02, 0.5, 0.2);
        p.mpeFloor = within(p.mpeFloor, 0.0, 1.0, 0.3);
        p.mpeBrightness = within(p.mpeBrightness, 0.0, 4.0, 0.0);
        p.mpeTimbre = within(p.mpeTimbre, 0.0, 1.0, 0.0);
        p.mpeSlideTarget = std::clamp(p.mpeSlideTarget, 0, mpeslide::targetCount - 1);
        p.mpeSlideDepth = within(p.mpeSlideDepth, 0.0, 4.0, 2.0);
        p.layerWave = std::clamp(p.layerWave, 0, layerwave::count - 1);
        p.layerSemitones = within(p.layerSemitones, -24.0, 24.0, 0.0);
        p.layerDetune = within(p.layerDetune, -100.0, 100.0, 0.0);
        p.layerMix = within(p.layerMix, 0.0, 1.0, 0.0);
        p.layerPressure = within(p.layerPressure, -1.0, 1.0, 0.0);
        p.stringStiffness = within(p.stringStiffness, 0.0, 0.02, 0.0);
        p.stringStiffnessTrack = within(p.stringStiffnessTrack, 0.0, 3.0, 0.0);
        p.stringBowPressure = within(p.stringBowPressure, 0.0, 1.0, 0.5);
        p.stringBowSpeed = within(p.stringBowSpeed, 0.0, 1.0, 0.5);
        p.stringBowLive = std::clamp(p.stringBowLive, 0, 1);
        p.pulseWidth = within(p.pulseWidth, 0.05, 0.5, 0.5);
        p.pwmDepth = within(p.pwmDepth, 0.0, 1.0, 0.0);
        p.pwmRate = within(p.pwmRate, 0.05, 20.0, 4.0);
        p.unisonDetune = within(p.unisonDetune, 0.0, 50.0, 12.0);
        if (wavetable::userTables().get(p.wtUser) == nullptr) p.wtUser = 0;
        p.resonance = within(p.resonance, 0.0, 1.0, 0.0);
        p.filterEnv = within(p.filterEnv, -4.0, 4.0, 0.0);
        p.filterAttack = seconds(p.filterAttack); p.filterDecay = seconds(p.filterDecay); p.filterRelease = seconds(p.filterRelease);
        p.filterSustain = within(p.filterSustain, 0.0, 1.0, 1.0);
        p.lfo1Rate = within(p.lfo1Rate, 0.05, 20.0, 4.0); p.lfo2Rate = within(p.lfo2Rate, 0.05, 20.0, 0.5);
        p.lfo1Shape = std::clamp(p.lfo1Shape, 0, lfoshape::count - 1); p.lfo2Shape = std::clamp(p.lfo2Shape, 0, lfoshape::count - 1);
        for (int* source : {&p.modSource1, &p.modSource2, &p.modSource3, &p.modSource4}) *source = std::clamp(*source, 0, modsource::count - 1);
        for (int* target : {&p.modTarget1, &p.modTarget2, &p.modTarget3, &p.modTarget4}) *target = std::clamp(*target, 0, modtarget::count - 1);
        for (double* amount : {&p.modAmount1, &p.modAmount2, &p.modAmount3, &p.modAmount4}) *amount = within(*amount, -1.0, 1.0, 0.0);
        p.fxDrive = within(p.fxDrive, 0.0, 1.0, 0.0); p.fxCrush = within(p.fxCrush, 0.0, 1.0, 0.0);
        p.fxChorus = within(p.fxChorus, 0.0, 1.0, 0.0); p.fxChorusRate = within(p.fxChorusRate, 0.05, 5.0, 0.8);
        p.fmAlgorithm = std::clamp(p.fmAlgorithm, 0, fm::algorithmCount - 1);   // INST-04
        p.fmFeedback = within(p.fmFeedback, 0.0, 1.0, 0.0);
        for (auto& op : p.fmOps) {
            op.ratio = within(op.ratio, 0.25, 32.0, 1.0); op.detune = within(op.detune, -100.0, 100.0, 0.0);
            op.level = within(op.level, 0.0, 1.0, 0.0); op.sustain = within(op.sustain, 0.0, 1.0, 1.0);
            op.attack = seconds(op.attack); op.decay = seconds(op.decay); op.release = seconds(op.release);
        }
        if (p.fxChorus > 0.0 && patch.fxChorus <= 0.0) chorus.fill(0.0f);
        patch = p;
        modulating = false; envelopeModulates = false;
        for (const auto& slot : modSlots(patch))
            if (slot.source != modsource::off && slot.target != modtarget::off && slot.amount != 0.0) {
                modulating = true;
                if (slot.source == modsource::filterEnv) envelopeModulates = true;
            }
    }
    // Only the audition engine calls this, on its audio thread. Existing
    // voices retain envelope timing and update the controls that shape live audio.
    void updateAuditionPatch(Patch p) noexcept {
        const auto previous = patch;
        setPatch(p);
        for (std::size_t slot = 0; slot < span; ++slot) {
            auto& voice = voices[slot];
            if (!voice.active()) continue;
            voice.cutoff = patch.cutoff;
            voice.resonance = voice.baseResonance = patch.resonance;
            voice.modOctaves = 0.0;
            voice.filterAmount = patch.filterEnv;
            tuneFilter(voice);
            if (voice.waveform == Waveform::fm) {
                voice.fmRatio = patch.fmRatio;
                if (previous.fmIndex > 0.0) voice.fmDepth = (voice.fmDepth / previous.fmIndex) * patch.fmIndex;
                else voice.fmDepth = patch.fmIndex * (0.4 + 0.6 * voice.velocity);
            }
            if (voice.waveform == Waveform::wavetable) {
                voice.wtPosition = std::clamp(voice.wtPosition + patch.wtPosition - previous.wtPosition, 0.0, 1.0);
                voice.wtTarget = std::clamp(patch.wtPosition + patch.wtSweep, 0.0, 1.0);
            }
        }
    }
    // MIDI-09: the table new notes take their pitch from; null plays the standard 12-tone equal tuning. The table
    // must outlive this engine (the ToneEngine owns both).
    void setTuning(const TuningTable* table) noexcept { tuning = table; }
    void noteOn(int note, float velocity, int channel = 0) noexcept {
        if (note < 0 || note > 127 || !std::isfinite(velocity)) return;
        if (velocity <= 0) { noteOff(note, channel); return; }
        const double hz = tuning != nullptr ? tuning->frequency(note) : 440.0 * std::exp2((note - 69) / 12.0);
        if (!(hz > 0.0)) return;   // MIDI-09 part 3: a key the keyboard mapping leaves silent
        Voice* chosen = nullptr;
        for (auto& v : voices) if (!v.active()) { chosen = &v; break; }
        // Prefer the oldest released voice, then the oldest held voice.
        if (!chosen) for (auto& v : voices)
            if (v.envelope.state() == Envelope::Stage::release && (!chosen || v.age < chosen->age)) chosen = &v;
        if (!chosen) for (auto& v : voices) if (!chosen || v.age < chosen->age) chosen = &v;
        *chosen = Voice{};
        span = std::max(span, static_cast<std::size_t>(chosen - voices.data()) + 1);
        used = std::max(used, span);
        chosen->note = note; chosen->channel = channel; chosen->age = ++age;
        chosen->ccGain = noteGain(channel, note);   // a new note starts at the level; only later changes ramp
        chosen->velocity = std::clamp(velocity, 0.0f, 1.0f);
        chosen->increment = std::min(0.45, hz / sampleRate);
        chosen->waveform = patch.waveform;
        if (patch.waveform == Waveform::fm) {   // INST-04
            chosen->fmRatio = patch.fmRatio;
            chosen->fmDepth = patch.fmIndex * (0.4 + 0.6 * static_cast<double>(chosen->velocity));
            chosen->fmFade = std::exp(-1.0 / (patch.fmDecay * sampleRate));   // e^-1 after fmDecay seconds
        }
        if (patch.waveform == Waveform::operators) {   // INST-04
            chosen->fmAlgorithm = patch.fmAlgorithm;
            chosen->opFeedback = patch.fmFeedback * 3.141592653589793;
            const double soft = 0.4 + 0.6 * static_cast<double>(chosen->velocity);   // a softer note is modulated less
            const auto carriers = fm::algorithms[static_cast<std::size_t>(patch.fmAlgorithm)].carriers;
            for (std::size_t k = 0; k < chosen->opRatio.size(); ++k) {
                const auto& op = patch.fmOps[k];
                chosen->opRatio[k] = op.ratio * std::exp2(op.detune / 1200.0);
                chosen->opLevel[k] = op.level;
                chosen->opDepth[k] = op.level * op.level * fm::depth * soft;
                chosen->opEnvelope[k].start(op.attack, op.decay, op.sustain, op.release, sampleRate);
            }
            int heard = 0;
            for (int k = 0; k < fm::operators; ++k) if ((carriers >> k) & 1) ++heard;
            chosen->opMix = 1.0 / std::max(1, heard);
        }
        if (patch.waveform == Waveform::wavetable) {   // INST-03
            chosen->wtPosition = patch.wtPosition;
            chosen->wtTarget = std::clamp(patch.wtPosition + patch.wtSweep, 0.0, 1.0);
            chosen->wtGlide = 1.0 - std::exp(-1.0 / (patch.wtTime * sampleRate));
            const auto* user = wavetable::userTables().get(patch.wtUser);   // INST-03 part 2
            chosen->wtData = user != nullptr ? user->data.get() : wavetable::tables().data.data();
            chosen->wtFrames = user != nullptr ? user->frames : wavetable::frames;
        }
        if (patch.waveform == Waveform::modal) {   // INST-05: decays are fixed in seconds; tuning follows the pitch
            chosen->material = patch.material;
            const auto& m = modal::materials[static_cast<std::size_t>(patch.material)];
            for (int k = 0; k < modal::modes; ++k) {
                const auto i = static_cast<std::size_t>(k);
                const double seconds = m.ratio[i] > 0 ? patch.ring / std::pow(m.ratio[i], m.damping) : 1.0;
                const double r = std::exp(-1.0 / (std::max(seconds, 0.001) * sampleRate));
                chosen->modeR[i] = static_cast<float>(r); chosen->modeC2[i] = static_cast<float>(r * r);
            }
            tuneModes(*chosen, chosen->increment);
            // A harder mallet, or a harder hit, is a shorter push: 4 ms (soft) down to 0.3 ms (hard).
            const double hard = std::clamp(patch.hardness * (0.6 + 0.4 * static_cast<double>(chosen->velocity))
                                           + 0.25 * static_cast<double>(chosen->velocity), 0.0, 1.0);
            chosen->strikeLength = std::max(1, static_cast<int>(std::lround(sampleRate * (0.004 - 0.0037 * hard))));
            chosen->strikeLeft = chosen->strikeLength;
        }
        if (patch.waveform == Waveform::drum) {   // INST-06: a one-shot hit tuned from note 60
            const double mapped = tuning != nullptr ? tuning->frequency(60) : 0.0;
            const double middle = mapped > 0.0 ? mapped : 261.6255653005986;   // a mapping may leave middle C silent
            chosen->drumKind = patch.drumKind;
            chosen->drumScale = patch.drumTune / middle;   // body cycles per note cycle, so bends and tuning follow
            chosen->drumBody = patch.drumBody; chosen->drumNoise = patch.drumNoise;
            chosen->drumBodyAmp = 1.0; chosen->drumNoiseAmp = 1.0; chosen->drumStrike = 1.0;
            chosen->drumBodyFade = std::exp(-1.0 / (patch.drumDecay * sampleRate));
            chosen->drumNoiseFade = std::exp(-1.0 / (patch.drumNoiseDecay * sampleRate));
            chosen->drumSweep = patch.drumPunch * (0.6 + 0.4 * static_cast<double>(chosen->velocity));
            chosen->drumSweepFade = std::exp(-1.0 / (drum::shapes[static_cast<std::size_t>(patch.drumKind)].sweepSeconds * sampleRate));
            // Chamberlin state-variable filter: stable while its frequency stays under a sixth of the rate.
            chosen->drumFilterF = 2.0 * std::sin(3.141592653589793 * std::min(patch.drumColor, sampleRate / 6.0) / sampleRate);
            chosen->drumNoiseState = 0x9E3779B9u ^ (static_cast<std::uint32_t>(note + 1) * 2654435761u);
            chosen->drumBurstLength = std::max(1, static_cast<int>(std::lround(drum::burstSeconds * sampleRate)));
        }
        if (patch.waveform == Waveform::additive) {   // INST-04 additive
            // Softer notes start darker: harmonic k is scaled by (0.4 + 0.6 velocity)^(k-1).
            const double dark = 0.4 + 0.6 * static_cast<double>(chosen->velocity);
            double scale = 1.0, total = 0.0;
            for (std::size_t k = 0; k < chosen->addAmp.size(); ++k) {
                chosen->addAmp[k] = patch.addLevels[k] * scale; total += patch.addLevels[k]; scale *= dark;
            }
            const double normal = total > 0 ? 1.0 / total : 0.0;   // all harmonics in phase peak at the sum of levels
            for (auto& a : chosen->addAmp) a *= normal;
            chosen->addFade = patch.addFade > 0 ? std::exp(-1.0 / (patch.addFade * sampleRate)) : 1.0;
        }
        if (patch.waveform == Waveform::pulse) {   // INST-11 PWM
            chosen->pulseWidth = patch.pulseWidth;
            chosen->pwmDepth = patch.pwmDepth;
            chosen->pwmPhase = 0.0;
            chosen->pwmIncrement = patch.pwmRate / sampleRate;
        }
        if (patch.waveform == Waveform::unison) {   // INST-11 supersaw
            chosen->unisonDetune = patch.unisonDetune;
            // Start together so zero detune stays a single saw; spread comes only from detune rates.
            chosen->unisonPhase.fill(0.0);
        }
        if (patch.waveform == Waveform::string) {   // INST-05 strings: each harmonic's starting level and fade
            const double bright = std::clamp(patch.hardness * (0.6 + 0.4 * static_cast<double>(chosen->velocity))
                                             + 0.25 * static_cast<double>(chosen->velocity), 0.0, 1.0);
            double total = 0.0;
            // Part 4: this note's stiffness, rising with pitch when the patch tracks it.
            const double stiffness = std::min(0.02, patch.stringStiffness * std::exp2(patch.stringStiffnessTrack * (note - 60) / 12.0));
            for (int k = 1; k <= strings::harmonics; ++k) {
                const auto i = static_cast<std::size_t>(k - 1);
                const double a = std::sin(3.141592653589793 * k * patch.stringPosition) / std::pow(k, 2.0 - bright);
                chosen->strAmp[i] = static_cast<float>(a); total += std::abs(a);
                const double seconds = patch.ring / (1.0 + strings::loss * (k * k - 1));
                chosen->strFade[i] = patch.stringBow != 0 ? 1.0f : static_cast<float>(std::exp(-1.0 / (seconds * sampleRate)));
                chosen->strStretch[i] = static_cast<float>(k * std::sqrt(1.0 + stiffness * k * k));   // part 3: stiffness
                chosen->strPhase[i] = 0.0f;
            }
            const double normal = total > 0 ? 1.0 / total : 0.0;   // every harmonic in phase peaks at the sum of levels
            for (auto& a : chosen->strAmp) a = static_cast<float>(a * normal);
            chosen->strBow = patch.stringBow != 0;
            chosen->strStiff = stiffness > 0.0;
            chosen->drumNoiseState = 0x9E3779B9u ^ (static_cast<std::uint32_t>(note + 1) * 2654435761u);   // the bow's noise
        }
        chosen->cutoff = patch.cutoff;   // MIDI-08: slide moves the filter from here
        chosen->resonance = chosen->baseResonance = patch.resonance; chosen->filterAmount = patch.filterEnv;   // PARITY-15
        chosen->lfoPhase = {}; chosen->modOctaves = 0.0;
        chosen->filterLevel = 0.0; chosen->ic1 = 0.0; chosen->ic2 = 0.0; chosen->filterClock = 0;
        chosen->filterEnvelope.start(patch.filterAttack, patch.filterDecay, patch.filterSustain, patch.filterRelease, sampleRate);
        chosen->slideApplied = 0.0;
        chosen->pressureApplied = 0.0;
        tuneFilter(*chosen);
        chosen->mpeFloor = patch.mpeFloor; chosen->mpeBrightness = patch.mpeBrightness; chosen->mpeTimbre = patch.mpeTimbre;   // INST-09
        chosen->slideTarget = patch.mpeSlideTarget; chosen->slideDepth = patch.mpeSlideDepth; chosen->slideLevel = 1.0;   // INST-09 part 2
        chosen->layerWave = patch.layerWave; chosen->layerMix = patch.layerMix; chosen->layerPressure = patch.layerPressure;   // part 3
        chosen->layerRatio = std::exp2((patch.layerSemitones + patch.layerDetune / 100.0) / 12.0);
        if (channel >= 0 && channel < static_cast<int>(pressure.size())) {
            const bool m = mpe || expressive(channel);
            chosen->pressureNow = m ? pressure[static_cast<std::size_t>(channel)] : 0.0;
            chosen->pressureGain = m ? patch.mpeFloor + (1.0 - patch.mpeFloor) * chosen->pressureNow : 1.0;
        }
        chosen->pressureApplied = -1.0;   // the filter takes this note's pressure on its first sample
        if (patch.waveform == Waveform::string) {   // INST-05 part 5: the bow's starting pressure and speed
            chosen->bowLive = patch.stringBow != 0 && patch.stringBowLive != 0;
            chosen->bowBasePressure = patch.stringBowPressure; chosen->bowBaseSpeed = patch.stringBowSpeed;
            const bool live = chosen->bowLive && channel >= 0 && channel < static_cast<int>(slide.size()) && (mpe || expressive(channel));
            chosen->bowSpeedNow = live ? 0.5 + 0.5 * slide[static_cast<std::size_t>(channel)] : patch.stringBowSpeed;
            shapeBow(*chosen, live ? chosen->pressureNow : patch.stringBowPressure, chosen->bowSpeedNow);
        }
        chosen->envelope.start(patch, sampleRate);
    }
    void slideTo(int note, int channel, float velocity, int samples) noexcept {
        const double hz = tuning != nullptr ? tuning->frequency(note) : 440.0 * std::exp2((note - 69) / 12.0);
        if (!(hz > 0.0) || samples < 1) return;
        const double target = std::min(0.45, hz / sampleRate);
        // REQ-28: one slide moves one voice, the nearest in pitch that no other slide took at this instant.
        Voice* nearest = nullptr;
        double distance = 0;
        for (auto& v : voices) {
            if (!v.active() || v.slideClaimed || v.channel != channel || v.envelope.state() == Envelope::Stage::release) continue;
            const double from = std::abs(std::log(target / (v.portamentoSamples > 0 ? v.portamentoTarget : v.increment)));
            if (nearest == nullptr || from < distance) { nearest = &v; distance = from; }
        }
        if (nearest == nullptr) return;
        auto& v = *nearest;
        v.slideClaimed = true;
        v.portamentoSamples = samples;
        v.portamentoTarget = target;
        v.portamentoMultiplier = std::pow(target / v.increment, 1.0 / samples);
        v.portamentoVelocity = std::clamp(velocity, 0.0f, 1.0f);
        v.portamentoVelocityStep = (v.portamentoVelocity - v.velocity) / samples;
    }
    // PARITY-06: with the channel's sustain pedal down (CC 64 at 64 or more) a note-off only marks the voice; it sounds
    // on until the pedal lifts. A voice already releasing is left alone.
    void noteOff(int note, int channel = 0) noexcept {
        const bool pedal = channel >= 0 && channel < static_cast<int>(sustainDown.size()) && sustainDown[static_cast<std::size_t>(channel)];
        for (auto& v : voices) {
            if (v.note != note || v.channel != channel) continue;
            if (pedal && v.envelope.state() != Envelope::Stage::release) v.sustained = true;
            else v.envelope.stop();
        }
    }
    // CC 7 (volume) and CC 11 (expression) scale the level of every note on a channel, 0 to 1 of full; a channel
    // that never receives them plays at full level, as before. Their product is what a voice reads.
    void setVolume(int channel, int value) noexcept { setLevel(volume, channel, value); }
    void setExpressionLevel(int channel, int value) noexcept { setLevel(expressionCc, channel, value); }
    // PARITY-41: key pressure (polyphonic aftertouch) lifts the notes of one key on one channel, by up to half again.
    void setKeyPressure(int channel, int note, int value) noexcept {
        if (channel >= 0 && channel < static_cast<int>(keyPressure.size()) && note >= 0 && note < 128)
        {
            keyPressure[static_cast<std::size_t>(channel)][static_cast<std::size_t>(note)] = static_cast<std::uint8_t>(std::clamp(value, 0, 127));
            keysPressed = true;
        }
    }
    // What the per-channel state PARITY-06 adds costs each SynthEngine, in bytes (the memory test counts it).
    static constexpr std::size_t controllerStateBytes = 2 * 128 * sizeof(float) + 128 * sizeof(bool)
        + maxVoices * sizeof(double) + sizeof(double) + 128 * 128 * sizeof(std::uint8_t);   // PARITY-41: key pressure   // each voice's ramped level (with padding) and the ramp rate
    // CC 64: lifting the pedal releases the notes it was holding.
    void setSustain(int channel, int value) noexcept {
        if (channel < 0 || channel >= static_cast<int>(sustainDown.size())) return;
        const bool down = value >= 64;
        auto& state = sustainDown[static_cast<std::size_t>(channel)];
        if (state && !down)
            for (auto& v : voices) if (v.channel == channel && v.sustained) { v.sustained = false; v.envelope.stop(); }
        state = down;
    }
    void setPitchWheel(int channel, int value) noexcept {
        if (channel >= 0 && channel < static_cast<int>(pitchSemitones.size()))
            pitchSemitones[static_cast<std::size_t>(channel)] =
                2.0 * std::clamp(value - 8192, -8192, 8191) / 8192.0;
    }
    void setModulation(int channel, int value) noexcept {
        if (channel >= 0 && channel < static_cast<int>(modulation.size()))
            modulation[static_cast<std::size_t>(channel)] = std::clamp(value, 0, 127) / 127.0;
    }
    // MIDI-08 MPE: an MPE controller plays each note on a channel of its own, so the channel's pitch bend, pressure
    // and slide (CC 74) belong to that note. While on, the bend range is 48 semitones instead of 2, pressure sets the
    // note's level (from 0.3 at no pressure to its full velocity at full pressure) and slide moves its filter up to
    // two octaves either way. While off, pressure and slide are ignored. Set before each block; cheap to repeat.
    void setMpe(bool on) noexcept { mpe = on; }
    bool mpeEnabled() const noexcept { return mpe; }
    // MIDI-08 part 2: channels expressionChannel .. +expressionChannels-1 play notes recorded with MPE expression. They
    // follow their bend (48-semitone range), pressure and slide whether or not live MPE is on.
    static constexpr int expressionChannel = 96, expressionChannels = 16;
    static constexpr bool expressive(int channel) noexcept {
        return channel >= expressionChannel && channel < expressionChannel + expressionChannels;
    }
    // Sets a channel's bend (semitones, up to 48 either way), pressure (0..1) and slide (-1..1) at once.
    void setExpression(int channel, double bendSemitones, double pressureValue, double slideValue) noexcept {
        if (channel < 0 || channel >= static_cast<int>(pressure.size())) return;
        const auto i = static_cast<std::size_t>(channel);
        auto finite = [](double x) { return std::isfinite(x) ? x : 0.0; };
        pitchSemitones[i] = std::clamp(finite(bendSemitones), -48.0, 48.0) / 24.0;   // read back times 24 (MPE range)
        pressure[i] = std::clamp(finite(pressureValue), 0.0, 1.0);
        slide[i] = std::clamp(finite(slideValue), -1.0, 1.0);
    }
    void setPressure(int channel, int value) noexcept {
        if (channel >= 0 && channel < static_cast<int>(pressure.size()))
            pressure[static_cast<std::size_t>(channel)] = std::clamp(value, 0, 127) / 127.0;
    }
    void setSlide(int channel, int value) noexcept {
        if (channel >= 0 && channel < static_cast<int>(slide.size()))
            slide[static_cast<std::size_t>(channel)] = std::clamp((std::clamp(value, 0, 127) - 64) / 63.0, -1.0, 1.0);
    }
    void allSoundOff() noexcept {
        // T1-04 D41: the Channel Rack calls this on every note-on, so the large state is cleared only where it has been
        // written since the last time: the voices a note took, the key pressures once one was set, the chorus memory
        // once something went into it.
        for (std::size_t i = 0; i < used; ++i) voices[i] = {};
        used = 0; span = 0; age = 0; pitchSemitones.fill(0.0); modulation.fill(0.0); modulationPhase=0.0;
        pressure.fill(0.0); slide.fill(0.0);   // MIDI-08
        volume.fill(1.0f); expressionCc.fill(1.0f); sustainDown.fill(false);   // PARITY-06
        if (keysPressed) { std::fill(keyPressure.begin(), keyPressure.end(), std::array<std::uint8_t, 128>{}); keysPressed = false; }
        if (chorusWrite != 0) chorus.fill(0.0f);
        chorusTail = 0; chorusPhase = 0.0; chorusWrite = 0; crushHeld = 0.0; crushLeft = 0;
    }
    void allSoundOff(int channel) noexcept {
        for (auto& v : voices) if (v.channel == channel) v = {};
        if(channel>=0&&channel<static_cast<int>(pitchSemitones.size())) {
            pitchSemitones[static_cast<std::size_t>(channel)]=0.0;
            modulation[static_cast<std::size_t>(channel)]=0.0;
            pressure[static_cast<std::size_t>(channel)]=0.0; slide[static_cast<std::size_t>(channel)]=0.0;   // MIDI-08
            const auto i = static_cast<std::size_t>(channel);                                                  // PARITY-06
            volume[i] = 1.0f; expressionCc[i] = 1.0f; sustainDown[i] = false; keyPressure[i] = {};
        }
    }
    std::size_t activeVoices() const noexcept {
        std::size_t n = 0; for (std::size_t i = 0; i < span; ++i) if (voices[i].active()) ++n; return n;
    }
    bool isNoteActive(int note) const noexcept {
        for (std::size_t i = 0; i < span; ++i) if (voices[i].active() && voices[i].note == note) return true;
        return false;
    }
    float nextSample() noexcept {
        double sum = 0;
        // T1-04 D26: only the first `span` voices can be sounding, so the loop stops there (same order, same sum).
        for (std::size_t slot = 0; slot < span; ++slot) {
            auto& v = voices[slot];
            if (!v.active()) continue;
            v.slideClaimed = false;
            const auto index=static_cast<std::size_t>(std::clamp(v.channel,0,
                static_cast<int>(pitchSemitones.size())-1));
            // T1-04 D25: with the wheel centred and no modulation the factor below is exactly 1, so the
            // voice keeps its own increment (already at most 0.45) without an exp2 and a sin per sample.
            if (v.portamentoSamples > 0) {
                if (--v.portamentoSamples == 0) {
                    v.increment = v.portamentoTarget;
                    v.velocity = v.portamentoVelocity;
                } else {
                    v.increment *= v.portamentoMultiplier;
                    v.velocity += v.portamentoVelocityStep;
                }
            }
            double increment = v.increment;
            const bool voiceMpe = mpe || expressive(v.channel);   // MIDI-08 part 2: recorded expression always applies
            if (pitchSemitones[index] != 0.0 || modulation[index] != 0.0) {
                const double vibrato=modulation[index]*0.25*std::sin(6.283185307179586*modulationPhase);
                const double bend = voiceMpe ? pitchSemitones[index] * 24.0 : pitchSemitones[index];   // MIDI-08: 48 instead of 2
                increment=std::min(0.45,v.increment*std::exp2((bend+vibrato)/12.0));
            }
            // MIDI-08: this note's pressure and slide while MPE is on; plain level and filter while it is off. INST-09:
            // pressure (smoothed) also lifts the level from the patch's floor and opens the filter by its brightness.
            if (voiceMpe) {
                v.pressureNow += 0.005 * (pressure[index] - v.pressureNow);
                v.pressureGain = v.mpeFloor + (1.0 - v.mpeFloor) * v.pressureNow;
            } else {
                v.pressureGain += 0.005 * (1.0 - v.pressureGain);
            }
            const double slideNow = voiceMpe ? slide[index] : 0.0;
            // INST-09 part 2: slide goes where the patch sends it (the filter unless it chose tone or level).
            const double filterSlide = v.slideTarget == mpeslide::filter ? slideNow * v.slideDepth : 0.0;
            const double opened = voiceMpe && v.mpeBrightness > 0.0 ? v.pressureNow : 0.0;
            bool retune = filterSlide != v.slideApplied || std::abs(opened - v.pressureApplied) > 0.002;
            if (retune) { v.slideApplied = filterSlide; v.pressureApplied = opened; }
            const bool tick = v.filterClock++ % 16 == 0;
            if (v.filterAmount != 0.0 || envelopeModulates) {   // PARITY-15: the filter envelope releases with the note
                if (v.envelope.state() == Envelope::Stage::release && v.filterEnvelope.state() != Envelope::Stage::release)
                    v.filterEnvelope.stop();
                v.filterLevel = v.filterEnvelope.next();
                if (tick) retune = true;
            }
            Modulation mod;
            if (modulating) {
                mod = modulate(v, voiceMpe ? 0.0 : static_cast<double>(modulation[index]));
                if (mod.semitones != 0.0) increment = std::min(0.45, increment * std::exp2(mod.semitones / 12.0));
                if (tick) {
                    v.modOctaves = mod.octaves;
                    v.resonance = std::clamp(v.baseResonance + mod.resonance, 0.0, 1.0);
                    retune = true;
                }
            } else if (v.modOctaves != 0.0 || v.resonance != v.baseResonance) {   // the matrix was just cleared
                v.modOctaves = 0.0; v.resonance = v.baseResonance; retune = true;
            }
            if (retune) tuneFilter(v);
            const double toneSlide = v.slideTarget == mpeslide::tone ? slideNow * v.slideDepth / 4.0 : 0.0;
            const double timbre = (voiceMpe ? v.mpeTimbre * v.pressureNow + toneSlide : 0.0) + mod.timbre;   // INST-09, PARITY-15
            if (v.slideTarget == mpeslide::level)
                v.slideLevel += 0.005 * (std::max(0.0, 1.0 + std::min(0.0, slideNow) * v.slideDepth / 4.0) - v.slideLevel);
            double value = std::sin(6.283185307179586 * v.phase);
            if (v.waveform == Waveform::fm) {   // INST-04: the modulator follows the note's pitch, bends included
                value = std::sin(6.283185307179586 * v.phase + v.fmDepth * std::max(0.0, 1.0 + 3.0 * timbre) * std::sin(6.283185307179586 * v.modulatorPhase));
                v.modulatorPhase += increment * v.fmRatio; v.modulatorPhase -= std::floor(v.modulatorPhase);
                v.fmDepth *= v.fmFade;
            }
            if (v.waveform == Waveform::operators) value = operatorSample(v, increment, std::max(0.0, 1.0 + 3.0 * timbre));   // INST-04
            if (v.waveform == Waveform::wavetable) {   // INST-03: the copy that cannot alias at the bent pitch
                value = wavetable::readFrames(v.wtData, v.wtFrames, v.phase, std::clamp(v.wtPosition + timbre, 0.0, 1.0), wavetable::levelFor(increment));
                v.wtPosition += v.wtGlide * (v.wtTarget - v.wtPosition);
            }
            if (v.waveform == Waveform::modal) value = modalSample(v, increment);   // INST-05
            if (v.waveform == Waveform::additive) value = additiveSample(v, increment);   // INST-04
            if (v.waveform == Waveform::string) {   // INST-05 strings
                if (v.bowLive) {   // part 5: MPE pressure presses the bow and slide (smoothed) moves it
                    const double target = voiceMpe ? 0.5 + 0.5 * slideNow : v.bowBaseSpeed;
                    v.bowSpeedNow += 0.005 * (target - v.bowSpeedNow);
                    const double pressed = voiceMpe ? v.pressureNow : v.bowBasePressure;
                    if (std::abs(pressed - v.bowPressureApplied) > 0.002 || std::abs(v.bowSpeedNow - v.bowSpeedApplied) > 0.002)
                        shapeBow(v, pressed, v.bowSpeedNow);
                }
                double level = 0.0;
                value = stringSample(v, increment, level);
                if (!v.strBow && level < 1e-4) { v.envelope.finish(); continue; }   // the pluck has died away
            }
            if (v.waveform == Waveform::drum) {   // INST-06
                value = drumSample(v, increment);
                if (v.drumBodyAmp < 1e-4 && v.drumNoiseAmp < 1e-4) { v.envelope.finish(); continue; }   // the hit has died
            }
            if (v.waveform == Waveform::saw) value = 2 * v.phase - 1 - blep(v.phase, increment);
            if (v.waveform == Waveform::square) {
                value = (v.phase < 0.5 ? 1.0 : -1.0) + blep(v.phase, increment)
                    - blep(std::fmod(v.phase + 0.5, 1.0), increment);
            }
            if (v.waveform == Waveform::pulse) {   // INST-11: variable-width pulse with optional PWM LFO
                const double lfo = std::sin(6.283185307179586 * v.pwmPhase);
                const double width = std::clamp(v.pulseWidth - v.pwmDepth * (v.pulseWidth - 0.05) * (0.5 + 0.5 * lfo) + 0.45 * mod.width, 0.05, 0.5);
                const double fall = v.phase - width; const double wrapped = fall - std::floor(fall);
                value = (v.phase < width ? 1.0 : -1.0) + blep(v.phase, increment) - blep(wrapped, increment);
                v.pwmPhase += v.pwmIncrement; if (v.pwmPhase >= 1.0) v.pwmPhase -= std::floor(v.pwmPhase);
            }
            if (v.waveform == Waveform::unison) {   // INST-11: seven detuned band-limited saws
                value = 0.0;
                for (std::size_t i = 0; i < v.unisonPhase.size(); ++i) {
                    const double detune = unison::spread[i] * v.unisonDetune / 1200.0;
                    const double step = std::min(0.45, increment * std::exp2(detune));
                    value += 2 * v.unisonPhase[i] - 1 - blep(v.unisonPhase[i], step);
                    v.unisonPhase[i] += step; if (v.unisonPhase[i] >= 1.0) v.unisonPhase[i] -= 1.0;
                }
                value /= static_cast<double>(unison::voices);
            }
            if (v.layerWave != layerwave::off) {   // INST-09 part 3: the second sound, crossfaded in before the filter
                const double li = std::min(0.45, increment * v.layerRatio);
                double layer = std::sin(6.283185307179586 * v.layerPhase);
                if (v.layerWave == layerwave::saw) layer = 2 * v.layerPhase - 1 - blep(v.layerPhase, li);
                if (v.layerWave == layerwave::square)
                    layer = (v.layerPhase < 0.5 ? 1.0 : -1.0) + blep(v.layerPhase, li) - blep(std::fmod(v.layerPhase + 0.5, 1.0), li);
                v.layerPhase += li; if (v.layerPhase >= 1) v.layerPhase -= 1;
                const double balance = std::clamp(v.layerMix + (voiceMpe ? v.layerPressure * v.pressureNow : 0.0), 0.0, 1.0);
                value += balance * (layer - value);
            }
            v.phase += increment; if (v.phase >= 1) v.phase -= 1;
            v.filtered += v.filterCoefficient * (value - v.filtered);
            // Avoid denormal tails without changing global floating point state.
            if (std::abs(v.filtered) < 1e-20) v.filtered = 0;
            double shaped = v.filtered;
            if (v.resonance > 0.0) {   // PARITY-15: a two-pole state-variable low-pass, stable while its cutoff moves
                const double v3 = value - v.ic2, band = v.a1 * v.ic1 + v.a2 * v3, low = v.ic2 + v.a2 * v.ic1 + v.a3 * v3;
                v.ic1 = 2.0 * band - v.ic1; v.ic2 = 2.0 * low - v.ic2;
                if (std::abs(v.ic1) < 1e-20) v.ic1 = 0;
                if (std::abs(v.ic2) < 1e-20) v.ic2 = 0;
                shaped += std::min(1.0, v.resonance * 4.0) * (low - shaped);
            }
            // PARITY-06: CC 7 and CC 11 changes ramp (about 5 ms), so a controller lane makes no steps in the sound.
            if (const float target = noteGain(v.channel, v.note); v.ccGain != target) {
                v.ccGain += gainSmoothing * (target - v.ccGain);
                if (std::abs(target - v.ccGain) < 1e-4f) v.ccGain = target;
            }
            sum += shaped * mod.gain * v.envelope.next() * v.velocity * v.pressureGain * v.slideLevel * static_cast<double>(v.ccGain);
        }
        while (span > 0 && !voices[span - 1].active()) --span;
        advanceModulation();
        return static_cast<float>(effects(sum * voiceMixScale));
    }
    // True when no voice can be sounding: nextSample() would return 0 (T1-04 D30).
    bool silent() const noexcept { return span == 0 && chorusTail == 0; }
    // What nextSample() does when silent(): only the vibrato clock moves on, so a note played later
    // hears the same vibrato as if every silent sample had been rendered (T1-04 D30).
    void skipSilentSample() noexcept { advanceModulation(); }
private:
    // Sets the voice's filter from its cutoff as MPE slide, pressure and the filter envelope have moved it.
    template <typename V> void tuneFilter(V& v) const noexcept {
        const double octaves = v.slideApplied + v.mpeBrightness * std::max(0.0, v.pressureApplied) + v.filterAmount * v.filterLevel
            + v.modOctaves;
        const double hz = std::clamp(v.cutoff * std::exp2(octaves), 20.0, sampleRate * 0.45);
        v.filterCoefficient = 1.0 - std::exp(-6.283185307179586 * hz / sampleRate);
        if (v.resonance <= 0.0) return;
        const double g = std::tan(3.141592653589793 * hz / sampleRate);
        const double k = 1.0 / (0.7071067811865476 * std::pow(12.0 / 0.7071067811865476, v.resonance));   // Q 0.71 to 12
        v.a1 = 1.0 / (1.0 + g * (g + k)); v.a2 = g * v.a1; v.a3 = g * v.a2;
    }
    // PARITY-15: what the matrix adds to a voice this sample; steps the voice's two LFOs.
    struct Modulation { double semitones{}, octaves{}, gain{1.0}, timbre{}, resonance{}, width{}; };
    static double lfoValue(int shape, double phase) noexcept {
        if (shape == lfoshape::triangle) return phase < 0.25 ? 4.0 * phase : phase < 0.75 ? 2.0 - 4.0 * phase : 4.0 * phase - 4.0;
        if (shape == lfoshape::saw) return 2.0 * phase - 1.0;
        if (shape == lfoshape::square) return phase < 0.5 ? 1.0 : -1.0;
        return std::sin(6.283185307179586 * phase);
    }
    template <typename V> Modulation modulate(V& v, double wheel) const noexcept {
        const std::array<double, modsource::count> sources{0.0, lfoValue(patch.lfo1Shape, v.lfoPhase[0]),
            lfoValue(patch.lfo2Shape, v.lfoPhase[1]), v.filterLevel, static_cast<double>(v.velocity), wheel};
        v.lfoPhase[0] += patch.lfo1Rate / sampleRate; v.lfoPhase[0] -= std::floor(v.lfoPhase[0]);
        v.lfoPhase[1] += patch.lfo2Rate / sampleRate; v.lfoPhase[1] -= std::floor(v.lfoPhase[1]);
        Modulation out;
        for (const auto& slot : modSlots(patch)) {
            const double value = slot.amount * sources[static_cast<std::size_t>(slot.source)];
            switch (slot.target) {
                case modtarget::pitch: out.semitones += 12.0 * value; break;
                case modtarget::cutoff: out.octaves += 4.0 * value; break;
                case modtarget::level: out.gain += value; break;
                case modtarget::timbre: out.timbre += value; break;
                case modtarget::resonance: out.resonance += value; break;
                case modtarget::pulseWidth: out.width += value; break;
                default: break;
            }
        }
        out.gain = std::clamp(out.gain, 0.0, 2.0);
        return out;
    }
    // PARITY-15: drive, crush and chorus on the summed voices.
    double effects(double x) noexcept {
        if (patch.fxDrive > 0.0) {
            const double gain = 1.0 + 30.0 * patch.fxDrive;
            x += std::min(1.0, 4.0 * patch.fxDrive) * (std::tanh(gain * x) / std::sqrt(gain) - x);
        }
        if (patch.fxCrush > 0.0) {
            if (crushLeft <= 0) {
                const double steps = std::exp2(15.0 - 12.0 * patch.fxCrush);
                crushHeld = std::round(x * steps) / steps;
                crushLeft = 1 + static_cast<int>(15.0 * patch.fxCrush);
            }
            --crushLeft; x = crushHeld;
        }
        if (patch.fxChorus > 0.0) {
            constexpr std::size_t mask = chorusSamples - 1;
            chorus[chorusWrite & mask] = static_cast<float>(x);
            const double sway = std::sin(6.283185307179586 * chorusPhase);
            const double delay = std::min(static_cast<double>(chorusSamples - 2), (0.0095 + 0.0025 * sway) * sampleRate);
            const auto whole = static_cast<std::size_t>(delay);
            const double part = delay - static_cast<double>(whole);
            const double late = (1.0 - part) * chorus[(chorusWrite - whole) & mask] + part * chorus[(chorusWrite - whole - 1) & mask];
            ++chorusWrite;
            chorusPhase += patch.fxChorusRate / sampleRate; chorusPhase -= std::floor(chorusPhase);
            x += 0.5 * patch.fxChorus * (late - x);
            if (span > 0) chorusTail = static_cast<int>(chorusSamples);
            else if (chorusTail > 0) --chorusTail;
        } else {
            chorusTail = 0;
        }
        return x;
    }
    void advanceModulation() noexcept {
        modulationPhase += 5.0/sampleRate;
        if(modulationPhase>=1.0) modulationPhase-=1.0;
    }
    // INST-05: points each mode's resonator at `increment` (cycles per sample) times its ratio. Modes at or past 0.45
    // are silenced rather than folded back. Each resonator's input is scaled by sin(w) so a unit push rings at its
    // amplitude whatever its pitch.
    static void tuneModes(auto& v, double increment) noexcept {
        const auto& m = modal::materials[static_cast<std::size_t>(v.material)];
        for (int k = 0; k < modal::modes; ++k) {
            const auto i = static_cast<std::size_t>(k);
            const double f = m.ratio[i] * increment;
            if (m.ratio[i] <= 0 || f >= 0.45) { v.modeC1[i] = 0; v.modeGain[i] = 0; continue; }
            const double w = 6.283185307179586 * f;
            v.modeC1[i] = static_cast<float>(2.0 * static_cast<double>(v.modeR[i]) * std::cos(w));
            v.modeGain[i] = static_cast<float>(m.amplitude[i] * std::sin(w));
        }
        v.modeIncrement = increment;
    }
    static double modalSample(auto& v, double increment) noexcept {
        if (increment != v.modeIncrement) tuneModes(v, increment);   // pitch bend or vibrato
        double push = 0.0;
        if (v.strikeLeft > 0) {
            const double n = static_cast<double>(v.strikeLength - v.strikeLeft) + 0.5, length = static_cast<double>(v.strikeLength);
            push = (1.0 - std::cos(6.283185307179586 * n / length)) / length;   // sums to 1 over the strike
            --v.strikeLeft;
        }
        double value = 0.0;
        for (std::size_t i = 0; i < static_cast<std::size_t>(modal::modes); ++i) {
            double y = static_cast<double>(v.modeGain[i]) * push * 2.0 + static_cast<double>(v.modeC1[i]) * v.modeY1[i]
                - static_cast<double>(v.modeC2[i]) * v.modeY2[i];
            if (std::abs(y) < 1e-20) y = 0.0;
            v.modeY2[i] = v.modeY1[i]; v.modeY1[i] = static_cast<float>(y);
            value += y;
        }
        return value * 0.5;
    }
    // INST-06: one sample of a drum hit. The body's frequency is the note's (bends and tuning included) times
    // drumScale, raised by 2^sweep while the sweep falls; the noise runs through a band-pass or high-pass filter.
    static double drumSample(auto& v, double increment) noexcept {
        const auto& shape = drum::shapes[static_cast<std::size_t>(v.drumKind)];
        const double bodyIncrement = std::min(0.45, increment * v.drumScale * std::exp2(v.drumSweep));
        double body = 0.0;
        const bool throughFilter = v.drumKind == drum::hat || v.drumKind == drum::cowbell;   // metal bodies are filtered
        if (v.drumKind == drum::rim || v.drumKind == drum::cowbell) {   // INST-06 part 2: two oscillators
            const bool rim = v.drumKind == drum::rim;
            const double first = v.drumPhase, second = v.drumMetal[0];
            body = rim ? 0.6 * std::sin(6.283185307179586 * first) + 0.4 * std::sin(6.283185307179586 * second)
                       : 0.5 * ((first < 0.5 ? 1.0 : -1.0) + (second < 0.5 ? 1.0 : -1.0))
                             * (drum::cowbellTail + (1.0 - drum::cowbellTail) * v.drumStrike);
            v.drumPhase += bodyIncrement; v.drumPhase -= std::floor(v.drumPhase);
            v.drumMetal[0] += std::min(0.45, bodyIncrement * (rim ? drum::rimRatio : drum::cowbellRatio));
            v.drumMetal[0] -= std::floor(v.drumMetal[0]);
            v.drumStrike *= v.drumSweepFade;
        } else if (v.drumKind == drum::hat) {
            for (std::size_t i = 0; i < drum::metal.size(); ++i) {
                body += v.drumMetal[i] < 0.5 ? 1.0 : -1.0;
                v.drumMetal[i] += std::min(0.45, bodyIncrement * drum::metal[i]); v.drumMetal[i] -= std::floor(v.drumMetal[i]);
            }
            body /= static_cast<double>(drum::metal.size());
        } else {
            body = std::sin(6.283185307179586 * v.drumPhase);
            v.drumPhase += bodyIncrement; v.drumPhase -= std::floor(v.drumPhase);
        }
        v.drumNoiseState ^= v.drumNoiseState << 13; v.drumNoiseState ^= v.drumNoiseState >> 17; v.drumNoiseState ^= v.drumNoiseState << 5;
        const double white = static_cast<double>(v.drumNoiseState) / 2147483648.0 - 1.0;
        double noiseLevel = v.drumNoiseAmp;
        if (v.drumKind == drum::clap && v.drumAge < drum::bursts * v.drumBurstLength)   // three quick bursts first
            noiseLevel = std::exp(-static_cast<double>(v.drumAge % v.drumBurstLength) / (0.3 * v.drumBurstLength));
        // The hat's and cowbell's metal goes through the filter with the noise; other bodies stay clean.
        const double input = white * noiseLevel * v.drumNoise + (throughFilter ? body * v.drumBodyAmp * v.drumBody : 0.0);
        v.drumLow += v.drumFilterF * v.drumBand;
        const double high = input - v.drumLow - v.drumBand;
        v.drumBand += v.drumFilterF * high;
        if (std::abs(v.drumBand) < 1e-20) v.drumBand = 0.0;
        if (std::abs(v.drumLow) < 1e-20) v.drumLow = 0.0;
        double value = shape.highPass ? high : v.drumBand * 2.0;
        if (!throughFilter) value += body * v.drumBodyAmp * v.drumBody;
        v.drumBodyAmp *= v.drumBodyFade; v.drumSweep *= v.drumSweepFade;
        if (v.drumKind != drum::clap || v.drumAge >= drum::bursts * v.drumBurstLength) v.drumNoiseAmp *= v.drumNoiseFade;
        ++v.drumAge;
        return value;
    }
    // INST-04 additive: the harmonics of the voice's phase by the sine recurrence sin((k+1)x) = 2 cos x sin(kx) -
    // sin((k-1)x), so one sine and one cosine serve all eight. Harmonic k (from 1) fades by addFade^(k-1) a sample.
    static double additiveSample(auto& v, double increment) noexcept {
        const double x = 6.283185307179586 * v.phase, twoCos = 2.0 * std::cos(x);
        double previous = 0.0, current = std::sin(x), value = 0.0, fade = 1.0;
        for (std::size_t k = 0; k < v.addAmp.size(); ++k) {
            if (static_cast<double>(k + 1) * increment < 0.45) value += v.addAmp[k] * current;   // higher ones would alias
            const double next = twoCos * current - previous; previous = current; current = next;
            v.addAmp[k] *= fade; fade *= v.addFade;
            if (std::abs(v.addAmp[k]) < 1e-20) v.addAmp[k] = 0.0;
        }
        return value;
    }
    // INST-05 strings: the sum of the string's harmonics by the same sine recurrence as additiveSample. `level` is the
    // sum of the harmonics' levels, so a plucked voice can stop once its string is still. A bowed string adds its noise,
    // a one-pole low-passed white noise at the string's level.
    // INST-05 part 5: a bowed string's harmonics are tilted by the bow (bowTilt per harmonic, 1 leaves them as they
    // are) and rescaled to the same peak, its noise is `bowNoiseLevel` and the whole is scaled by `bowLevel`.
    static double stringSample(auto& v, double increment, double& level) noexcept {
        if (v.strStiff) return stiffStringSample(v, increment, level);
        const double x = 6.283185307179586 * v.phase, twoCos = 2.0 * std::cos(x);
        double previous = 0.0, current = std::sin(x), value = 0.0;
        const double tilt = v.strBow ? v.bowTilt : 1.0;
        double gain = 1.0, plain = 0.0, tilted = 0.0;
        level = 0.0;
        for (std::size_t k = 0; k < v.strAmp.size(); ++k) {
            const double a = static_cast<double>(v.strAmp[k]);
            if (static_cast<double>(k + 1) * increment < 0.45) value += a * gain * current;
            plain += std::abs(a); tilted += std::abs(a) * gain; gain *= tilt;
            const double next = twoCos * current - previous; previous = current; current = next;
            v.strAmp[k] *= v.strFade[k];
            if (std::abs(v.strAmp[k]) < 1e-20f) v.strAmp[k] = 0.0f;
            level += std::abs(static_cast<double>(v.strAmp[k]));
        }
        return bowed(v, value, tilt, plain, tilted);
    }
    // The bow's part of a string sample: the tilt's rescale, the rosin noise and the bow's level. A plucked string
    // passes through unchanged.
    static double bowed(auto& v, double value, double tilt, double plain, double tilted) noexcept {
        if (!v.strBow) return value;
        if (tilt != 1.0 && tilted > 0.0) value *= plain / tilted;
        v.drumNoiseState ^= v.drumNoiseState << 13; v.drumNoiseState ^= v.drumNoiseState >> 17; v.drumNoiseState ^= v.drumNoiseState << 5;
        const double white = static_cast<double>(v.drumNoiseState) / 2147483648.0 - 1.0;
        v.drumLow += 0.1 * (white - v.drumLow);
        value += v.bowNoiseLevel * v.drumLow;
        return value * v.bowLevel;
    }
    // INST-05 part 5: the bow's tilt, noise and level for a pressure and speed (0..1). 0.5 and 0.5 give a tilt of
    // exactly 1, the plain rosin noise and a level of exactly 1, so a bow left at its defaults sounds as before.
    static void shapeBow(auto& v, double pressure, double speed) noexcept {
        v.bowPressureApplied = pressure; v.bowSpeedApplied = speed;
        const double r = std::clamp(std::log2(std::max(pressure, 1e-3) / std::max(speed, 1e-3)), -3.0, 3.0);
        v.bowTilt = std::exp2(strings::bowTilt * r);
        v.bowNoiseLevel = strings::bowNoise * (1.0 + strings::bowCrush * std::max(0.0, r - 1.0) + strings::bowAir * std::max(0.0, -r - 1.0));
        v.bowLevel = (0.5 + speed) * std::min(1.0, 4.0 * pressure);
    }
    // INST-05 part 3: a stiff string's harmonics are not whole multiples of the note, so each keeps its own phase.
    // Each still fades as stringSample's do; those stretched to 0.45 of the rate or past are left out.
    static double stiffStringSample(auto& v, double increment, double& level) noexcept {
        double value = 0.0;
        const double tilt = v.strBow ? v.bowTilt : 1.0;
        double gain = 1.0, plain = 0.0, tilted = 0.0;
        level = 0.0;
        for (std::size_t k = 0; k < v.strAmp.size(); ++k) {
            const double a = static_cast<double>(v.strAmp[k]);
            const double step = increment * static_cast<double>(v.strStretch[k]);
            if (step < 0.45) value += a * gain * std::sin(6.283185307179586 * static_cast<double>(v.strPhase[k]));
            plain += std::abs(a); tilted += std::abs(a) * gain; gain *= tilt;
            const double next = static_cast<double>(v.strPhase[k]) + std::min(step, 0.45);
            v.strPhase[k] = static_cast<float>(next - std::floor(next));
            v.strAmp[k] *= v.strFade[k];
            if (std::abs(v.strAmp[k]) < 1e-20f) v.strAmp[k] = 0.0f;
            level += std::abs(static_cast<double>(v.strAmp[k]));
        }
        return bowed(v, value, tilt, plain, tilted);
    }
    // INST-04: the operators from the highest down, so each hears its modulators' output for this sample.
    template <typename V> static double operatorSample(V& v, double increment, double brightness) noexcept {
        const auto& algorithm = fm::algorithms[static_cast<std::size_t>(v.fmAlgorithm)];
        if (!v.opsReleased && v.envelope.state() == Envelope::Stage::release) {
            v.opsReleased = true;
            for (auto& e : v.opEnvelope) e.stop();
        }
        std::array<double, fm::operators> out{};   // sine times envelope, before level
        double heard = 0.0;
        for (int k = algorithm.operators - 1; k >= 0; --k) {
            const auto i = static_cast<std::size_t>(k);
            double shift = 0.0;
            for (int m = k + 1; m < algorithm.operators; ++m)
                if ((algorithm.modulators[i] >> m) & 1) shift += out[static_cast<std::size_t>(m)] * v.opDepth[static_cast<std::size_t>(m)];
            shift *= brightness;
            const bool loops = k == algorithm.operators - 1;
            if (loops) shift += v.opFeedback * 0.5 * (v.opLast[0] + v.opLast[1]);
            const double step = increment * v.opRatio[i];
            // An operator at or past half the rate would alias into the note: it is silent there.
            out[i] = step < 0.5 ? std::sin(6.283185307179586 * v.opPhase[i] + shift) * v.opEnvelope[i].next() : 0.0;
            if (loops) { v.opLast[1] = v.opLast[0]; v.opLast[0] = out[i]; }
            v.opPhase[i] += step; v.opPhase[i] -= std::floor(v.opPhase[i]);
            if ((algorithm.carriers >> k) & 1) heard += out[i] * v.opLevel[i];
        }
        return heard * v.opMix;
    }
    static double blep(double t, double dt) noexcept {
        if (t < dt) { t /= dt; return t + t - t * t - 1; }
        if (t > 1 - dt) { t = (t - 1) / dt; return t * t + t + t + 1; }
        return 0;
    }
    struct Voice {
        int note{-1}, channel{}; std::uint64_t age{};
        double phase{}, increment{}, filtered{}, filterCoefficient{};
        double portamentoTarget{}, portamentoMultiplier{1};
        int portamentoSamples{};
        bool slideClaimed{};
        float portamentoVelocity{}, portamentoVelocityStep{};
        double modulatorPhase{}, fmRatio{1.0}, fmDepth{}, fmFade{1.0};   // INST-04
        // INST-04 operator FM.
        int fmAlgorithm{}; bool opsReleased{}; double opFeedback{}, opMix{1.0}; std::array<double, 2> opLast{};
        std::array<double, fm::operators> opPhase{}, opRatio{}, opLevel{}, opDepth{};
        std::array<Envelope, fm::operators> opEnvelope{};
        double wtPosition{}, wtTarget{}, wtGlide{};                        // INST-03
        const float* wtData{nullptr}; int wtFrames{wavetable::frames};     // INST-03 part 2: the table this note reads
        // INST-05: one damped resonator per mode (floats keep the voice small), the strike's push, and the pitch the
        // resonators are tuned to.
        std::array<float, modal::modes> modeY1{}, modeY2{}, modeR{}, modeC1{}, modeC2{}, modeGain{};
        double modeIncrement{}; int material{}, strikeLeft{}, strikeLength{1};
        double cutoff{1000}, pressureGain{1.0}, slideApplied{};   // MIDI-08 MPE
        // PARITY-15: resonance, the filter envelope and its depth in octaves, and the two-pole filter's state and gains.
        double resonance{}, filterAmount{}, filterLevel{}, ic1{}, ic2{}, a1{}, a2{}, a3{};
        Envelope filterEnvelope; std::uint32_t filterClock{};
        double baseResonance{}, modOctaves{}; std::array<double, 2> lfoPhase{};
        double pressureNow{}, pressureApplied{-1.0}, mpeFloor{0.3}, mpeBrightness{}, mpeTimbre{};   // INST-09: smoothed pressure, patch response
        int slideTarget{}; double slideDepth{2.0}, slideLevel{1.0};
        int layerWave{}; double layerRatio{1.0}, layerPhase{}, layerMix{}, layerPressure{};   // INST-09 part 3   // INST-09 part 2: where slide goes, and its smoothed level
        // INST-06: the drum's body and noise levels and fades, the sweep, the filter, the hat's six phases and the age.
        double drumScale{1.0}, drumPhase{}, drumBody{}, drumNoise{}, drumBodyAmp{}, drumNoiseAmp{}, drumBodyFade{}, drumNoiseFade{},
            drumSweep{}, drumSweepFade{}, drumFilterF{}, drumLow{}, drumBand{};
        std::array<double, 6> drumMetal{};   // the hat's six phases; the rim's and cowbell's second oscillator uses [0]
        double drumStrike{};                  // INST-06 part 2: the cowbell's first loud moment, falling to its tail
        std::uint32_t drumNoiseState{1}; int drumKind{}, drumAge{}, drumBurstLength{1};
        std::array<double, 8> addAmp{}; double addFade{1.0};   // INST-04 additive: each harmonic's level now
        std::array<float, strings::harmonics> strAmp{}, strFade{}; bool strBow{};
        // INST-05 part 5: the bow (see shapeBow), whether MPE plays it, its patch pressure and speed, the smoothed
        // speed and the pressure and speed the tilt, noise and level were last worked out for.
        double bowTilt{1.0}, bowNoiseLevel{strings::bowNoise}, bowLevel{1.0}, bowBasePressure{0.5}, bowBaseSpeed{0.5},
            bowSpeedNow{0.5}, bowPressureApplied{0.5}, bowSpeedApplied{0.5};
        bool bowLive{};
        std::array<float, strings::harmonics> strStretch{}, strPhase{}; bool strStiff{};   // INST-05 part 3: stiff strings (floats keep the voice small)   // INST-05 strings (noise: drumNoiseState, drumLow)
        double pulseWidth{0.5}, pwmDepth{}, pwmPhase{}, pwmIncrement{};                   // INST-11 PWM
        double unisonDetune{12.0}; std::array<double, unison::voices> unisonPhase{};      // INST-11 unison
        float velocity{}; Waveform waveform{Waveform::sine}; Envelope envelope;
        bool sustained{};   // PARITY-06: its note-off came while the sustain pedal was down
        float ccGain{1.0f};   // PARITY-06: CC 7 x CC 11 as this voice hears it, moving toward the channel's value
        bool active() const noexcept { return envelope.state() != Envelope::Stage::idle; }
    };
    std::array<Voice, maxVoices> voices{};
    // T1-04 D26: every voice from index `span` on is idle. A note-on can only raise it, to just past the voice it
    // takes; a full reset clears it; a sample shrinks it past voices that have finished. The Channel Rack gives each
    // of its notes a synth of its own, so there `span` is 1 and a sample visits one voice instead of 16, twice.
    std::size_t span{};
    std::size_t used{};     // the voices a note has taken since the last full reset
    bool keysPressed{};     // whether any key pressure has been set since the last full reset
    std::array<double,128> pitchSemitones{},modulation{};
    std::array<double,128> pressure{}, slide{}; bool mpe{};   // MIDI-08
    // PARITY-06: per-channel CC 7 and CC 11 (each 0..1, full until set; a voice reads their product) and the sustain pedal.
    std::array<float,128> volume = filled(1.0f), expressionCc = filled(1.0f);
    std::array<bool,128> sustainDown{};
    static constexpr std::array<float,128> filled(float x) noexcept { std::array<float,128> a{}; for (auto& v : a) v = x; return a; }
    static void setLevel(std::array<float,128>& which, int channel, int value) noexcept {
        if (channel >= 0 && channel < static_cast<int>(which.size()))
            which[static_cast<std::size_t>(channel)] = static_cast<float>(std::clamp(value, 0, 127) / 127.0);
    }
    float channelGain(int channel) const noexcept {
        if (channel < 0 || channel >= static_cast<int>(volume.size())) return 1.0f;
        return volume[static_cast<std::size_t>(channel)] * expressionCc[static_cast<std::size_t>(channel)];
    }
    float noteGain(int channel, int note) const noexcept {
        if (channel < 0 || channel >= static_cast<int>(keyPressure.size()) || note < 0 || note >= 128) return channelGain(channel);
        return channelGain(channel) * (1.0f + keyPressure[static_cast<std::size_t>(channel)][static_cast<std::size_t>(note)] / 254.0f);
    }
    std::vector<std::array<std::uint8_t, 128>> keyPressure = std::vector<std::array<std::uint8_t, 128>>(128);   // on the heap: engines are made on the stack
    static float gainCoefficient(double rate) noexcept { return static_cast<float>(1.0 - std::exp(-1.0 / (0.005 * rate))); }
    float gainSmoothing{gainCoefficient(44100)};
    double sampleRate{44100},modulationPhase{}; std::uint64_t age{}; Patch patch{presets[0]};
    const TuningTable* tuning{};   // MIDI-09
    static constexpr std::size_t chorusSamples = 2048;   // PARITY-15: a power of two, over 12 ms at 96 kHz
    std::array<float, chorusSamples> chorus{};
    std::size_t chorusWrite{};
    double chorusPhase{}, crushHeld{};
    int chorusTail{}, crushLeft{};
    bool modulating{}, envelopeModulates{};   // PARITY-15: whether any matrix slot does anything
};
}
