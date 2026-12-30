#include "SynthEngine.h"
#include "FactoryPresetPreview.h"
#include "NoteQueue.h"
#include "StepClock.h"
#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <string>
#include <iostream>
#include <limits>
#include <new>
#include <vector>

static std::size_t allocations = 0;
void* operator new(std::size_t size) {
    ++allocations;
    if (void* p = std::malloc(size ? size : 1)) return p;
    throw std::bad_alloc{};
}
void operator delete(void* p) noexcept { std::free(p); }
void operator delete(void* p, std::size_t) noexcept { std::free(p); }

static void require(bool ok, const char* message) {
    if (!ok) { std::cerr << message << '\n'; std::exit(1); }
}
static double energy(alien::SynthEngine& synth, int count) {
    double result = 0;
    for (int i = 0; i < count; ++i) {
        const auto sample = synth.nextSample();
        require(std::isfinite(sample) && std::abs(sample) <= 1.00001, "invalid output");
        result += sample * sample;
    }
    return result;
}
// The level of `hz` in `x` (a Goertzel filter), relative to a full-scale sine.
static double levelAt(const std::vector<float>& x, double hz, double rate) {
    const double w = 2.0 * 3.141592653589793 * hz / rate, k = 2.0 * std::cos(w);
    double s1 = 0, s2 = 0;
    for (const float v : x) { const double s = v + k * s1 - s2; s2 = s1; s1 = s; }
    return 2.0 * std::sqrt(std::max(0.0, s1 * s1 + s2 * s2 - k * s1 * s2)) / static_cast<double>(x.size());
}
static std::vector<float> render(alien::SynthEngine& synth, int count) {
    std::vector<float> out(static_cast<std::size_t>(count));
    for (auto& v : out) { v = synth.nextSample(); require(std::isfinite(v) && std::abs(v) <= 1.00001, "FM output is finite and bounded"); }
    return out;
}
// INST-04: two-operator FM. With no depth it is the sine carrier; depth adds harmonics, and they fade as it decays.
static void fmTests() {
    using namespace alien;
    require(presetCount >= 15 && std::string(presetNames[12]) == "FM Electric Piano" && std::string(presetNames[14]) == "FM Bass",
            "the FM presets come after the first twelve, which keep their places");
    require(presets[2].waveform == Waveform::sine && presets[11].waveform == Waveform::sine && presets[0].fmIndex == 0.0,
            "the original presets are unchanged");
    const double rate = 48000.0, a = 220.0;   // note 57
    auto patch = [](double index, double decay) { Patch p{Waveform::fm, 0.001, 0.01, 1.0, 0.05, 20000.0}; p.fmRatio = 1.0; p.fmIndex = index; p.fmDecay = decay; return p; };
    SynthEngine plain, fm;
    plain.prepare(rate); fm.prepare(rate);
    Patch sine{Waveform::sine, 0.001, 0.01, 1.0, 0.05, 20000.0};
    plain.setPatch(sine); fm.setPatch(patch(0.0, 1.0));
    plain.noteOn(57, 1.0f); fm.noteOn(57, 1.0f);
    const auto p = render(plain, 9600), f = render(fm, 9600);
    double difference = 0; for (std::size_t i = 0; i < p.size(); ++i) difference = std::max(difference, static_cast<double>(std::abs(p[i] - f[i])));
    require(difference < 1e-6, "FM with no depth is exactly the sine");
    SynthEngine bright; bright.prepare(rate); bright.setPatch(patch(3.0, 0.25)); bright.noteOn(57, 1.0f);
    render(bright, 960);
    const auto early = render(bright, 4800);
    render(bright, 48000);
    const auto late = render(bright, 4800);
    const double earlySecond = levelAt(early, 2 * a, rate), earlyThird = levelAt(early, 3 * a, rate);
    require(earlySecond > 0.01 && earlyThird > 0.01, "FM depth adds harmonics at 2x and 3x the note");
    require(levelAt(late, 2 * a, rate) < earlySecond * 0.1, "and they fade as the depth decays, leaving the fundamental");
    require(levelAt(late, a, rate) > 0.01, "the fundamental keeps sounding");
    SynthEngine soft, loud; soft.prepare(rate); loud.prepare(rate);
    soft.setPatch(patch(3.0, 10.0)); loud.setPatch(patch(3.0, 10.0));
    soft.noteOn(57, 0.2f); loud.noteOn(57, 1.0f);
    render(soft, 960); render(loud, 960);
    const auto softPart = render(soft, 4800), loudPart = render(loud, 4800);
    // The output is scaled by velocity, so compare the 4th harmonic per unit of velocity: deeper FM puts more there.
    require(levelAt(loudPart, 4 * a, rate) / 1.0 > 2.0 * levelAt(softPart, 4 * a, rate) / 0.2, "a harder note is brighter");
    // Every FM preset plays without allocating.
    for (int preset = 12; preset < 15; ++preset) {
        SynthEngine synth; synth.prepare(rate); synth.setPatch(presets[static_cast<std::size_t>(preset)]);
        const auto before = allocations;
        synth.noteOn(48, 0.8f); synth.noteOn(55, 0.8f); synth.noteOn(64, 0.8f);
        const double e = energy(synth, 24000);
        require(allocations == before && e > 1.0, "the FM presets sound without allocating");
    }
    std::cout << "PASS: FM synth" << std::endl;
}

// INST-03: the wavetable morphs sine -> triangle -> saw -> square -> pulse, reads a copy that cannot alias, and sweeps.
static void wavetableTests() {
    using namespace alien;
    require(presetCount >= 18 && std::string(presetNames[15]) == "WT Sweep Pad" && std::string(presetNames[17]) == "WT Growl Bass"
            && presets[15].waveform == Waveform::wavetable && presets[14].waveform == Waveform::fm,
            "the wavetable presets come after the FM ones, which keep their places");
    const double rate = 48000.0, a = 440.0;   // note 69
    auto patch = [](double position, double sweep, double time) {
        Patch p{Waveform::wavetable, 0.001, 0.01, 1.0, 0.05, 20000.0}; p.wtPosition = position; p.wtSweep = sweep; p.wtTime = time; return p;
    };
    SynthEngine plain, table; plain.prepare(rate); table.prepare(rate);
    plain.setPatch(Patch{Waveform::sine, 0.001, 0.01, 1.0, 0.05, 20000.0}); table.setPatch(patch(0.0, 0.0, 1.0));
    plain.noteOn(57, 1.0f); table.noteOn(57, 1.0f);
    const auto p = render(plain, 9600), w = render(table, 9600);
    double difference = 0; for (std::size_t i = 0; i < p.size(); ++i) difference = std::max(difference, static_cast<double>(std::abs(p[i] - w[i])));
    require(difference < 1e-4, "position 0 is the sine");
    auto ratio = [&](double position, int harmonic) {
        SynthEngine synth; synth.prepare(rate); synth.setPatch(patch(position, 0.0, 1.0)); synth.noteOn(69, 1.0f);
        render(synth, 960);
        const auto x = render(synth, 9600);
        return levelAt(x, harmonic * a, rate) / levelAt(x, a, rate);
    };
    require(std::abs(ratio(0.25, 3) - 1.0 / 9.0) < 0.02 && ratio(0.25, 2) < 0.01, "position 0.25 is the triangle (odd harmonics at 1/n^2)");
    require(std::abs(ratio(0.5, 2) - 0.5) < 0.05 && std::abs(ratio(0.5, 3) - 1.0 / 3.0) < 0.05, "position 0.5 is the saw (every harmonic at 1/n)");
    require(ratio(0.75, 2) < 0.01 && std::abs(ratio(0.75, 3) - 1.0 / 3.0) < 0.05, "position 0.75 is the square (odd harmonics at 1/n)");
    require(ratio(1.0, 2) > 0.5 && ratio(1.0, 4) < 0.01, "position 1 is the 25% pulse (no 4th harmonic)");
    require(ratio(0.625, 2) > 0.1 && ratio(0.625, 2) < 0.4, "between two frames the voice blends them");
    // A high note reads a copy without harmonics above Nyquist: the square's 7th harmonic of note 108 (29.3 kHz) would
    // fold back to 18.7 kHz at 48 kHz.
    {
        const double f = 440.0 * std::exp2((108 - 69) / 12.0);
        SynthEngine synth; synth.prepare(rate); synth.setPatch(patch(0.75, 0.0, 1.0)); synth.noteOn(108, 1.0f);
        render(synth, 960);
        const auto x = render(synth, 9600);
        require(levelAt(x, rate - 7 * f, rate) < 0.001 * levelAt(x, f, rate) && levelAt(x, 3 * f, rate) > 0.1 * levelAt(x, f, rate),
                "a high note keeps the harmonics under Nyquist and folds none back");
    }
    // A sweep moves the position over the note: from the sine to the pulse here.
    {
        SynthEngine synth; synth.prepare(rate); synth.setPatch(patch(0.0, 1.0, 0.2)); synth.noteOn(69, 1.0f);
        const auto early = render(synth, 960);
        render(synth, 48000);
        const auto late = render(synth, 9600);
        require(levelAt(early, 2 * a, rate) < 0.1 * levelAt(early, a, rate) && levelAt(late, 2 * a, rate) > 0.5 * levelAt(late, a, rate),
                "the sweep glides from the sine towards the pulse");
    }
    SynthEngine clamp; clamp.prepare(rate);
    Patch wild = patch(std::numeric_limits<double>::quiet_NaN(), 5.0, -1.0);
    clamp.setPatch(wild); clamp.noteOn(60, 1.0f); render(clamp, 4800);
    for (int preset = 15; preset < 18; ++preset) {
        SynthEngine synth; synth.prepare(rate); synth.setPatch(presets[static_cast<std::size_t>(preset)]);
        const auto before = allocations;
        synth.noteOn(36, 0.8f); synth.noteOn(55, 0.8f); synth.noteOn(64, 0.8f); synth.noteOn(127, 0.8f);
        synth.setPitchWheel(0, 16383);
        const double e = energy(synth, 24000);
        require(allocations == before && e > 1.0, "the wavetable presets sound, bent up, without allocating");
    }
    std::cout << "PASS: wavetable synth" << std::endl;
}

// INST-03 part 2: user wavetables are added once (identical lists share a slot), play their own frames, morph between them,
// keep their harmonics under Nyquist and never allocate when played.
static void userWavetableTests() {
    using namespace alien;
    auto& registry = wavetable::userTables();
    auto frame = [](std::initializer_list<std::pair<int, float>> levels) {
        wavetable::Harmonics h{};
        for (const auto& [harmonic, level] : levels) h[static_cast<std::size_t>(harmonic - 1)] = level;
        return h;
    };
    wavetable::Harmonics two = frame({{1, 1.0f}});   // frame 0: a sine
    for (int h = 0; h < wavetable::userHarmonics; ++h) two[static_cast<std::size_t>(wavetable::userHarmonics + h)] = h == 2 ? 1.0f : 0.0f;   // frame 1: 3rd harmonic only
    const int slot = registry.add(two, 2);
    require(slot >= 1 && slot <= wavetable::userSlots && registry.get(slot) != nullptr && registry.get(slot)->frames == 2, "a user table is added");
    require(registry.add(two, 2) == slot, "an identical list shares the slot");
    require(registry.add(two, 3) != slot, "a different frame count is a different table");
    wavetable::Harmonics bad = two; bad[5] = 1.5f;
    require(registry.add(bad, 2) == 0 && registry.add(two, 0) == 0 && registry.add(two, wavetable::userMaxFrames + 1) == 0, "bad lists are refused");
    require(registry.get(0) == nullptr && registry.get(-1) == nullptr && registry.get(wavetable::userSlots + 1) == nullptr, "slot 0 and out of range have no table");
    const double rate = 48000.0, a = 440.0;
    auto played = [&](int tableSlot, double position, int note) {
        Patch p{Waveform::wavetable, 0.001, 0.01, 1.0, 0.05, 20000.0}; p.wtPosition = position; p.wtUser = tableSlot;
        SynthEngine synth; synth.prepare(rate); synth.setPatch(p); synth.noteOn(note, 1.0f);
        render(synth, 960);
        return render(synth, 9600);
    };
    {
        const auto first = played(slot, 0.0, 69), last = played(slot, 1.0, 69), middle = played(slot, 0.5, 69);
        require(levelAt(first, a, rate) > 0.01 && levelAt(first, 3 * a, rate) < 0.01 * levelAt(first, a, rate), "position 0 is the table's first frame");
        require(levelAt(last, 3 * a, rate) > 0.01 && levelAt(last, a, rate) < 0.01 * levelAt(last, 3 * a, rate), "position 1 is the table's last frame");
        require(levelAt(middle, a, rate) > 0.2 * levelAt(first, a, rate) && levelAt(middle, 3 * a, rate) > 0.2 * levelAt(last, 3 * a, rate), "between two frames the voice blends them");
    }
    {   // a one-frame table sounds the same everywhere along the position
        const int one = registry.add(frame({{2, 1.0f}}), 1);
        require(one != 0, "a single-frame table is added");
        const auto early = played(one, 0.0, 69), late = played(one, 1.0, 69);
        require(levelAt(early, 2 * a, rate) > 0.01 && levelAt(late, 2 * a, rate) > 0.01 && levelAt(early, a, rate) < 0.01 * levelAt(early, 2 * a, rate)
                && std::abs(levelAt(early, 2 * a, rate) - levelAt(late, 2 * a, rate)) < 0.01 * levelAt(early, 2 * a, rate), "a one-frame table does not move");
    }
    {   // harmonics past Nyquist are left out: 64 harmonics of a note 108 (4.2 kHz) fold back unless the table is band-limited
        wavetable::Harmonics bright{};
        for (int h = 0; h < wavetable::userHarmonics; ++h) bright[static_cast<std::size_t>(h)] = 1.0f / static_cast<float>(h + 1);
        const int slotBright = registry.add(bright, 1);
        const double f = 440.0 * std::exp2((108 - 69) / 12.0);
        const auto x = played(slotBright, 0.0, 108);
        require(levelAt(x, rate - 7 * f, rate) < 0.001 * levelAt(x, f, rate) && levelAt(x, 3 * f, rate) > 0.1 * levelAt(x, f, rate),
                "a high note of a user table keeps the harmonics under Nyquist and folds none back");
    }
    {   // an all-zero table is silent, an unknown slot falls back to the built-in table
        const int silent = registry.add(wavetable::Harmonics{}, 1);
        const auto x = played(silent, 0.0, 69);
        double peak = 0; for (const auto v : x) peak = std::max(peak, static_cast<double>(std::abs(v)));
        require(peak == 0.0, "a table with no harmonics is silent");
        const auto unknown = played(wavetable::userSlots, 0.0, 69);   // never added: the built-in table, whose first frame is a sine
        require(registry.get(wavetable::userSlots) == nullptr && levelAt(unknown, a, rate) > 0.01 && levelAt(unknown, 2 * a, rate) < 0.01 * levelAt(unknown, a, rate),
                "a slot that was never added plays the built-in table");
    }
    {
        Patch p{Waveform::wavetable, 0.001, 0.01, 1.0, 0.05, 20000.0}; p.wtUser = slot;
        SynthEngine synth; synth.prepare(rate); synth.setPatch(p);
        const auto before = allocations;
        synth.noteOn(36, 0.8f); synth.noteOn(55, 0.8f); synth.noteOn(127, 0.8f);
        synth.setPitchWheel(0, 16383);
        require(energy(synth, 24000) > 0.1 && allocations == before, "a user table plays, bent up, without allocating");
    }
    std::cout << "PASS: user wavetables" << std::endl;
}

// INST-05: struck modal models ring at their bodies' mode ratios, decay by themselves, and brighten with a harder strike.
static void modalTests() {
    using namespace alien;
    require(presetCount >= 22 && std::string(presetNames[18]) == "Marimba" && std::string(presetNames[21]) == "Hand Drum"
            && presets[18].waveform == Waveform::modal && presets[17].waveform == Waveform::wavetable,
            "the struck presets come after the wavetable ones, which keep their places");
    const double rate = 48000.0, a = 220.0;   // note 57
    auto patch = [](int material, double hardness, double ring) {
        Patch p{Waveform::modal, 0.001, 0.01, 1.0, 0.05, 20000.0}; p.material = material; p.hardness = hardness; p.ring = ring; return p;
    };
    auto struck = [&](const Patch& p, float velocity, int skip, int count) {
        SynthEngine synth; synth.prepare(rate); synth.setPatch(p); synth.noteOn(57, velocity);
        render(synth, skip); return render(synth, count);
    };
    // A wooden bar rings at 1, 3.99 and 10.65 times the note, and not at the harmonics in between.
    const auto wood = struck(patch(0, 1.0, 2.0), 1.0f, 240, 9600);
    require(levelAt(wood, a, rate) > 0.01 && levelAt(wood, 3.99 * a, rate) > 0.1 * levelAt(wood, a, rate)
            && levelAt(wood, 2 * a, rate) < 0.05 * levelAt(wood, a, rate), "the wooden bar rings at its own mode ratios");
    // A membrane's second mode is 1.59 times the first.
    const auto skin = struck(patch(3, 1.0, 2.0), 1.0f, 240, 9600);
    require(levelAt(skin, 1.59 * a, rate) > 0.2 * levelAt(skin, a, rate), "the membrane rings at 1.59x");
    // The ring time is how long the fundamental takes to fall to 1/e, with the note still held.
    const auto start = struck(patch(1, 0.5, 0.5), 1.0f, 2400, 4800), later = struck(patch(1, 0.5, 0.5), 1.0f, 2400 + 24000, 4800);
    const double fall = levelAt(later, a, rate) / levelAt(start, a, rate);
    require(fall > 0.30 && fall < 0.42, "the fundamental falls to 1/e over the ring time while held");
    // A hard hit reaches the higher modes more than a soft one.
    const auto soft = struck(patch(2, 0.0, 2.0), 0.2f, 240, 4800), hard = struck(patch(2, 1.0, 2.0), 1.0f, 240, 4800);
    const auto brightness = [&](const std::vector<float>& x) { return levelAt(x, 8.93 * a, rate) / levelAt(x, a, rate); };
    require(brightness(hard) > 3.0 * brightness(soft), "a harder strike is brighter");
    // A mode at or past 0.45 of the rate is left out instead of folding back.
    {
        SynthEngine synth; synth.prepare(rate); synth.setPatch(patch(0, 1.0, 2.0)); synth.noteOn(105, 1.0f);   // 3520 Hz
        render(synth, 240);
        const auto x = render(synth, 9600);
        const double f = 440.0 * std::exp2(36 / 12.0);
        require(levelAt(x, rate - 10.65 * f, rate) < 0.001 * levelAt(x, f, rate), "modes past Nyquist are silent");
    }
    // Bending follows: a held note bent up two semitones rings at the new pitch.
    {
        SynthEngine synth; synth.prepare(rate); synth.setPatch(patch(1, 0.5, 3.0)); synth.noteOn(57, 1.0f);
        render(synth, 240); synth.setPitchWheel(0, 16383); render(synth, 480);
        const auto x = render(synth, 9600);
        const double bent = a * std::exp2(2.0 * 8191.0 / 8192.0 / 12.0);
        require(levelAt(x, bent, rate) > 5.0 * levelAt(x, a, rate), "a bend retunes the ringing modes");
    }
    SynthEngine clamp; clamp.prepare(rate);
    Patch wild = patch(99, std::numeric_limits<double>::quiet_NaN(), -4.0);
    clamp.setPatch(wild); clamp.noteOn(60, 1.0f); render(clamp, 4800);
    for (int preset = 18; preset < 22; ++preset) {
        SynthEngine synth; synth.prepare(rate); synth.setPatch(presets[static_cast<std::size_t>(preset)]);
        const auto before = allocations;
        synth.noteOn(36, 0.8f); synth.noteOn(55, 0.8f); synth.noteOn(64, 1.0f); synth.noteOn(127, 1.0f);
        synth.setModulation(0, 127);
        const double e = energy(synth, 24000);
        require(allocations == before && e > 0.1, "the struck presets sound, with vibrato, without allocating");
    }
    std::cout << "PASS: struck modal synth" << std::endl;
}

// MIDI-08 MPE: with MPE on, a channel's bend spans 48 semitones and its pressure and slide shape that channel's notes
// only; with MPE off, bend spans 2 semitones and pressure and slide change nothing.
static void mpeTests() {
    using namespace alien;
    const double rate = 48000.0, a = 220.0;   // note 57
    const Patch plain{Waveform::sine, 0.001, 0.01, 1.0, 0.05, 20000.0};
    const auto rms = [](const std::vector<float>& x) { double e = 0; for (const float v : x) e += v * v; return std::sqrt(e / static_cast<double>(x.size())); };
    const auto played = [&](bool mpe, const Patch& p, auto&& shape) {
        SynthEngine synth; synth.prepare(rate); synth.setPatch(p); synth.setMpe(mpe);
        synth.noteOn(57, 1.0f, 2); shape(synth); render(synth, 4800); return render(synth, 9600);
    };
    // Bend: full up is 48 semitones (four octaves) with MPE on, 2 with it off.
    const auto wide = played(true, plain, [](SynthEngine& s) { s.setPitchWheel(2, 16383); });
    const auto narrow = played(false, plain, [](SynthEngine& s) { s.setPitchWheel(2, 16383); });
    const double up48 = a * std::exp2(48.0 * 8191.0 / 8192.0 / 12.0), up2 = a * std::exp2(2.0 * 8191.0 / 8192.0 / 12.0);
    require(levelAt(wide, up48, rate) > 20.0 * levelAt(wide, up2, rate) && levelAt(narrow, up2, rate) > 20.0 * levelAt(narrow, up48, rate),
            "MPE bends 48 semitones; without it, 2");
    // Pressure: none plays at 0.3 of full pressure with MPE on, and changes nothing with it off.
    const auto none = played(true, plain, [](SynthEngine& s) { s.setPressure(2, 0); });
    const auto full = played(true, plain, [](SynthEngine& s) { s.setPressure(2, 127); });
    require(std::abs(rms(none) / rms(full) - 0.3) < 0.02, "MPE pressure sets the note's level");
    const auto ignored = played(false, plain, [](SynthEngine& s) { s.setPressure(2, 0); });
    const auto reference = played(false, plain, [](SynthEngine&) {});
    require(ignored == reference, "pressure changes nothing with MPE off");
    // Pressure belongs to its own channel: another channel's pressure leaves this note alone.
    const auto other = played(true, plain, [](SynthEngine& s) { s.setPressure(2, 127); s.setPressure(3, 0); });
    require(std::abs(rms(other) / rms(full) - 1.0) < 0.01, "another channel's pressure does not touch this note");
    // Slide: CC 74 up opens the filter (a brighter saw), down closes it; off, it changes nothing.
    const Patch saw{Waveform::saw, 0.001, 0.01, 1.0, 0.05, 1000.0};
    const auto bright = played(true, saw, [](SynthEngine& s) { s.setSlide(2, 127); });
    const auto centre = played(true, saw, [](SynthEngine& s) { s.setSlide(2, 64); });
    const auto dark = played(true, saw, [](SynthEngine& s) { s.setSlide(2, 0); });
    const auto upper = [&](const std::vector<float>& x) { return levelAt(x, 10 * a, rate) / levelAt(x, a, rate); };
    require(upper(bright) > 2.0 * upper(centre) && upper(dark) < 0.5 * upper(centre), "MPE slide moves the filter");
    require(played(false, saw, [](SynthEngine& s) { s.setSlide(2, 127); }) == played(false, saw, [](SynthEngine&) {}),
            "slide changes nothing with MPE off");
    // The default (MPE off, no pressure or slide) is the plain synth exactly, and panic clears pressure and slide.
    {
        SynthEngine synth; synth.prepare(rate); synth.setPatch(plain); synth.setMpe(true);
        synth.setPressure(2, 127); synth.allSoundOff(); synth.noteOn(57, 1.0f, 2); render(synth, 4800);
        require(std::abs(rms(render(synth, 9600)) / rms(none) - 1.0) < 0.02, "panic clears pressure");
        const auto before = allocations;
        synth.setPressure(2, 64); synth.setSlide(2, 100); synth.setPitchWheel(2, 12000); energy(synth, 4800);
        require(allocations == before, "MPE expression does not allocate");
    }
    std::cout << "PASS: MPE expression" << std::endl;
}

// INST-06: one-shot drums. The kick's pitch falls to its tune and follows the note; bodies fade by themselves; hats are
// bright, the clap comes in three bursts, a hit repeats exactly, and a finished hit frees its voice while still held.
static void drumTests() {
    using namespace alien;
    require(presetCount >= 28 && std::string(presetNames[22]) == "Drum Kick" && std::string(presetNames[27]) == "Drum Tom"
            && presets[22].waveform == Waveform::drum && presets[21].waveform == Waveform::modal,
            "the drum presets come after the struck ones, which keep their places");
    const double rate = 48000.0;
    const auto hit = [&](int preset, int note, float velocity, double from, double to) {
        SynthEngine synth; synth.prepare(rate); synth.setPatch(presets[static_cast<std::size_t>(preset)]); synth.noteOn(note, velocity);
        const int skip = static_cast<int>(from * rate);
        render(synth, skip); return render(synth, static_cast<int>((to - from) * rate));
    };
    // Sign changes per second / 2: a frequency estimate for one strong tone.
    const auto crossings = [&](const std::vector<float>& x) {
        int n = 0; for (std::size_t i = 1; i < x.size(); ++i) if ((x[i - 1] < 0) != (x[i] < 0)) ++n;
        return n * rate / (2.0 * static_cast<double>(x.size()));
    };
    const auto rms = [](const std::vector<float>& x) { double e = 0; for (const float v : x) e += v * v; return std::sqrt(e / static_cast<double>(x.size())); };
    constexpr int kick = 22, snare = 23, closedHat = 24, clap = 26;
    const double settled = crossings(hit(kick, 60, 1.0f, 0.15, 0.25));
    require(settled > 45 && settled < 58, "the kick settles at its 50 Hz tune at note 60");
    require(crossings(hit(kick, 60, 1.0f, 0.0, 0.01)) > 2.5 * settled, "the kick starts well above its tune and falls");
    const double octave = crossings(hit(kick, 72, 1.0f, 0.15, 0.25));
    require(octave > 90 && octave < 118, "an octave up plays the kick an octave higher");
    require(crossings(hit(kick, 60, 1.0f, 0.0, 0.01)) > 1.3 * crossings(hit(kick, 60, 0.2f, 0.0, 0.01)), "a harder hit starts higher");
    const double fall = rms(hit(kick, 60, 1.0f, 0.50, 0.55)) / rms(hit(kick, 60, 1.0f, 0.15, 0.20));
    require(fall > 0.30 && fall < 0.44, "the kick's body falls to 1/e over its decay while held");
    require(crossings(hit(closedHat, 60, 1.0f, 0.0, 0.03)) > 3000 && crossings(hit(kick, 60, 1.0f, 0.1, 0.2)) < 200, "hats are bright, kicks are not");
    const auto clapped = hit(clap, 60, 1.0f, 0.0, 0.03);
    const auto window = [&](double from, double to) {
        return rms(std::vector<float>(clapped.begin() + static_cast<long>(from * rate), clapped.begin() + static_cast<long>(to * rate)));
    };
    require(window(0.010, 0.012) > 3.0 * window(0.0075, 0.0095) && window(0.020, 0.022) > 3.0 * window(0.0175, 0.0195),
            "the clap comes in bursts 10 ms apart");
    require(hit(snare, 62, 0.8f, 0.0, 0.1) == hit(snare, 62, 0.8f, 0.0, 0.1), "a hit sounds the same every time");
    {
        SynthEngine synth; synth.prepare(rate); synth.setPatch(presets[closedHat]); synth.noteOn(60, 1.0f);
        render(synth, static_cast<int>(0.6 * rate));
        require(synth.activeVoices() == 0 && synth.silent(), "a finished hit frees its voice while the note is held");
    }
    SynthEngine clamp; clamp.prepare(rate);
    Patch wild{Waveform::drum, 0.001, 0.01, 1.0, 0.05, 20000.0};
    wild.drumKind = 42; wild.drumTune = std::numeric_limits<double>::quiet_NaN(); wild.drumDecay = -1; wild.drumPunch = 99; wild.drumColor = 1e9;
    clamp.setPatch(wild); clamp.noteOn(60, 1.0f); render(clamp, 4800);
    // INST-06 part 2: rim and cowbell, added after every earlier preset, which keep their places.
    constexpr int rim = 46, cowbell = 47;
    require(presetCount >= 48 && std::string(presetNames[rim]) == "Drum Rim" && std::string(presetNames[cowbell]) == "Drum Cowbell"
            && presets[rim].drumKind == drum::rim && presets[cowbell].drumKind == drum::cowbell && std::string(presetNames[45]) == "Stiff Wire",
            "the rim and cowbell presets come last");
    require(rms(hit(rim, 60, 1.0f, 0.06, 0.1)) < 0.02 * rms(hit(rim, 60, 1.0f, 0.0, 0.01)), "a rim shot is over in a few tens of milliseconds");
    require(crossings(hit(rim, 60, 1.0f, 0.004, 0.02)) > 500, "a rim shot is brighter than its 455 Hz tune (its second sine and click)");
    // Energy at one frequency (Goertzel): pitch for bodies whose zero crossings are not a clean pitch.
    const auto power = [&](const std::vector<float>& x, double hz) {
        const double w = 2.0 * std::cos(6.283185307179586 * hz / rate);
        double a = 0.0, b = 0.0;
        for (const float v : x) { const double c = v + w * a - b; b = a; a = c; }
        return a * a + b * b - w * a * b;
    };
    {   // The click is noise at a fixed colour; the body under it (455 and about 1667 Hz at note 60) follows the note.
        Patch body = presets[rim]; body.drumNoise = 0.0; body.drumPunch = 0.0;
        const auto bodyHit = [&](int note) { SynthEngine synth; synth.prepare(rate); synth.setPatch(body); synth.noteOn(note, 1.0f); return render(synth, 960); };
        const auto low = bodyHit(60), high = bodyHit(72);
        require(power(low, 455.0) > 4.0 * power(low, 910.0) && power(high, 910.0) > 4.0 * power(high, 455.0), "the rim's body follows the note");
    }
    {
        const double first = rms(hit(cowbell, 60, 1.0f, 0.0, 0.005)), later = rms(hit(cowbell, 60, 1.0f, 0.05, 0.055));
        const double tail = rms(hit(cowbell, 60, 1.0f, 0.3, 0.305));
        require(first > 1.8 * later, "a cowbell is loud for a moment");
        require(tail > 0.25 * later && tail < 0.5 * later, "and then rings on, falling over its decay");
        const auto low = hit(cowbell, 60, 1.0f, 0.05, 0.25), high = hit(cowbell, 72, 1.0f, 0.05, 0.25);   // 540 and 800 Hz at note 60
        require(power(low, 540.0) > 4.0 * power(low, 1080.0) && power(high, 1080.0) > 4.0 * power(high, 540.0), "the cowbell follows the note");
        require(hit(cowbell, 64, 0.7f, 0.0, 0.1) == hit(cowbell, 64, 0.7f, 0.0, 0.1) && hit(rim, 64, 0.7f, 0.0, 0.05) == hit(rim, 64, 0.7f, 0.0, 0.05),
                "rim and cowbell hits sound the same every time");
        for (const int preset : {rim, cowbell}) {
            SynthEngine synth; synth.prepare(rate); synth.setPatch(presets[static_cast<std::size_t>(preset)]); synth.noteOn(60, 1.0f);
            render(synth, static_cast<int>(3.5 * rate));
            require(synth.activeVoices() == 0, "a finished rim or cowbell hit frees its voice while the note is held");
        }
    }
    constexpr std::array<int, 8> drumPresets{{22, 23, 24, 25, 26, 27, rim, cowbell}};
    for (const int preset : drumPresets) {
        SynthEngine synth; synth.prepare(rate); synth.setPatch(presets[static_cast<std::size_t>(preset)]);
        const auto before = allocations;
        synth.noteOn(36, 0.8f); synth.noteOn(60, 1.0f); synth.noteOn(84, 1.0f); synth.noteOn(127, 1.0f);
        synth.setPitchWheel(0, 12000); synth.setModulation(0, 127);
        const double e = energy(synth, 24000);
        require(allocations == before && e > 0.01, "the drum presets sound, bent and with vibrato, without allocating");
    }
    std::cout << "PASS: drum synth" << std::endl;
}

// INST-04 additive: eight harmonics at their own levels, darker when soft, upper ones fading, none past Nyquist.
static void additiveTests() {
    using namespace alien;
    require(presetCount >= 32 && std::string(presetNames[28]) == "Additive Organ" && std::string(presetNames[31]) == "Additive Hollow Lead"
            && presets[28].waveform == Waveform::additive && presets[27].waveform == Waveform::drum,
            "the additive presets come after the drums, which keep their places");
    const double rate = 48000.0, a = 220.0;   // note 57
    auto patch = [](std::array<float, 8> levels, double fade) {
        Patch p{Waveform::additive, 0.001, 0.01, 1.0, 0.05, 20000.0}; p.addLevels = levels; p.addFade = fade; return p;
    };
    auto played = [&](const Patch& p, int note, float velocity, int skip, int count) {
        SynthEngine synth; synth.prepare(rate); synth.setPatch(p); synth.noteOn(note, velocity);
        render(synth, skip); return render(synth, count);
    };
    const auto ramp = played(patch({{1.0f, 0.5f, 0.25f, 0, 0, 0, 0, 0}}, 0.0), 57, 1.0f, 480, 9600);
    const double second = levelAt(ramp, 2 * a, rate) / levelAt(ramp, a, rate), third = levelAt(ramp, 3 * a, rate) / levelAt(ramp, a, rate);
    require(second > 0.45 && second < 0.55 && third > 0.21 && third < 0.29 && levelAt(ramp, 4 * a, rate) < 0.01 * levelAt(ramp, a, rate),
            "each harmonic sounds at its own level, and silent ones are silent");
    const auto odd = played(patch({{1.0f, 0, 0.33f, 0, 0.2f, 0, 0.14f, 0}}, 0.0), 57, 1.0f, 480, 9600);
    require(levelAt(odd, 2 * a, rate) < 0.01 * levelAt(odd, a, rate) && levelAt(odd, 3 * a, rate) > 0.25 * levelAt(odd, a, rate),
            "odd harmonics only make a hollow tone");
    const auto soft = played(patch({{1.0f, 0.5f, 0.25f, 0, 0, 0, 0, 0}}, 0.0), 57, 0.3f, 480, 9600);
    require(levelAt(soft, 2 * a, rate) / levelAt(soft, a, rate) < 0.7 * second, "a softer note starts darker");
    const auto fading = patch({{1.0f, 0, 1.0f, 0, 0, 0, 0, 0}}, 0.5);
    const auto early = played(fading, 57, 1.0f, 480, 4800), later = played(fading, 57, 1.0f, 480 + 24000, 4800);
    const double fall = (levelAt(later, 3 * a, rate) / levelAt(later, a, rate)) / (levelAt(early, 3 * a, rate) / levelAt(early, a, rate));
    require(fall > 0.10 && fall < 0.17, "the third harmonic fades by e^-2 against the fundamental every Fade seconds");
    {
        const auto high = played(patch({{1, 1, 1, 1, 1, 1, 1, 1}}, 0.0), 105, 1.0f, 480, 9600);   // 3520 Hz: 7x is past 0.45
        const double f = 440.0 * std::exp2(36 / 12.0);
        require(levelAt(high, 6 * f, rate) > 0.05 * levelAt(high, f, rate) && levelAt(high, rate - 7 * f, rate) < 0.001 * levelAt(high, f, rate)
                && levelAt(high, rate - 8 * f, rate) < 0.001 * levelAt(high, f, rate), "harmonics past Nyquist are left out instead of folding back");
    }
    {
        SynthEngine synth; synth.prepare(rate); synth.setPatch(patch({{1.0f, 0.5f, 0, 0, 0, 0, 0, 0}}, 0.0)); synth.noteOn(57, 1.0f);
        render(synth, 240); synth.setPitchWheel(0, 16383); render(synth, 480);
        const auto x = render(synth, 9600);
        const double bent = a * std::exp2(2.0 * 8191.0 / 8192.0 / 12.0);
        require(levelAt(x, 2 * bent, rate) > 5.0 * levelAt(x, 2 * a, rate), "a bend moves every harmonic");
    }
    SynthEngine clamp; clamp.prepare(rate);
    Patch wild = patch({{std::numeric_limits<float>::quiet_NaN(), 9.0f, -1.0f, 0, 0, 0, 0, 0}}, -3.0);
    clamp.setPatch(wild); clamp.noteOn(60, 1.0f); require(energy(clamp, 4800) > 0, "out-of-range levels are clamped");
    for (int preset = 28; preset < 32; ++preset) {
        SynthEngine synth; synth.prepare(rate); synth.setPatch(presets[static_cast<std::size_t>(preset)]);
        const auto before = allocations;
        synth.noteOn(36, 0.8f); synth.noteOn(60, 1.0f); synth.noteOn(84, 1.0f); synth.noteOn(127, 1.0f);
        synth.setPitchWheel(0, 12000); synth.setModulation(0, 127);
        const double e = energy(synth, 48000);
        require(allocations == before && e > 0.01, "the additive presets sound, bent and with vibrato, without allocating");
    }
    std::cout << "PASS: additive synth" << std::endl;
}

// INST-05 strings: an ideal string's harmonics, weighted by where it is plucked or bowed; plucked ones ring down, the
// higher ones faster; bowed ones hold.
static void stringTests() {
    using namespace alien;
    require(presetCount >= 36 && std::string(presetNames[32]) == "Nylon Guitar" && std::string(presetNames[35]) == "Bowed Cello"
            && presets[32].waveform == Waveform::string && presets[35].stringBow == 1 && presets[31].waveform == Waveform::additive,
            "the string presets come after the additive ones, which keep their places");
    const double rate = 48000.0, a = 220.0;   // note 57
    auto patch = [](int bow, double position, double hardness, double ring) {
        Patch p{Waveform::string, 0.001, 0.01, 1.0, 0.05, 20000.0}; p.stringBow = bow; p.stringPosition = position;
        p.hardness = hardness; p.ring = ring; return p;
    };
    auto played = [&](const Patch& p, int note, float velocity, int skip, int count) {
        SynthEngine synth; synth.prepare(rate); synth.setPatch(p); synth.noteOn(note, velocity);
        render(synth, skip); return render(synth, count);
    };
    const auto middle = played(patch(0, 0.5, 1.0, 2.0), 57, 1.0f, 480, 9600);
    require(levelAt(middle, 2 * a, rate) < 0.01 * levelAt(middle, a, rate) && levelAt(middle, 4 * a, rate) < 0.01 * levelAt(middle, a, rate)
            && levelAt(middle, 3 * a, rate) > 0.05 * levelAt(middle, a, rate), "a string plucked at its middle has no even harmonics");
    const auto fifth = played(patch(0, 0.2, 1.0, 2.0), 57, 1.0f, 480, 9600);
    require(levelAt(fifth, 5 * a, rate) < 0.01 * levelAt(fifth, a, rate) && levelAt(fifth, 4 * a, rate) > 0.03 * levelAt(fifth, a, rate),
            "plucked a fifth of the way along, the fifth harmonic is missing and the fourth is not");
    const auto sharp = played(patch(0, 0.3, 1.0, 2.0), 57, 1.0f, 480, 9600), soft = played(patch(0, 0.3, 0.0, 2.0), 57, 0.2f, 480, 9600);
    require(levelAt(soft, 3 * a, rate) / levelAt(soft, a, rate) < 0.6 * (levelAt(sharp, 3 * a, rate) / levelAt(sharp, a, rate)),
            "a soft pluck is darker than a sharp one");
    {
        const auto ringing = patch(0, 0.3, 1.0, 0.5);
        const auto early = played(ringing, 57, 1.0f, 480, 4800), later = played(ringing, 57, 1.0f, 480 + 24000, 4800);
        const double fundamental = levelAt(later, a, rate) / levelAt(early, a, rate);
        require(fundamental > 0.31 && fundamental < 0.43, "the fundamental falls to 1/e in Ring seconds");
        const double eighth = (levelAt(later, 8 * a, rate) / levelAt(later, a, rate)) / (levelAt(early, 8 * a, rate) / levelAt(early, a, rate));
        require(eighth > 0.20 && eighth < 0.36, "the eighth harmonic dies e^-1.26 faster over the same time: higher ones lose more");
    }
    {
        SynthEngine synth; synth.prepare(rate); synth.setPatch(patch(0, 0.2, 0.5, 0.05)); synth.noteOn(57, 1.0f);
        render(synth, 48000);
        require(synth.silent(), "a held pluck stops on its own once the string is still");
    }
    {
        SynthEngine synth; synth.prepare(rate); synth.setPatch(patch(1, 0.11, 1.0, 0.05)); synth.noteOn(57, 1.0f);
        const auto first = render(synth, 9600); render(synth, 38400); const auto held = render(synth, 9600);
        require(levelAt(held, a, rate) > 0.9 * levelAt(first, a, rate) && levelAt(held, 3 * a, rate) > 0.9 * levelAt(first, 3 * a, rate),
                "a bowed string holds its harmonics while the note is held, whatever its ring");
        synth.noteOff(57); render(synth, 9600);
        require(synth.silent(), "a bowed note ends after its release");
    }
    {
        const auto high = played(patch(0, 0.5, 1.0, 2.0), 105, 1.0f, 480, 9600);   // 3520 Hz: 7x is past 0.45
        const double f = 440.0 * std::exp2(36 / 12.0);
        require(levelAt(high, 5 * f, rate) > 0.001 * levelAt(high, f, rate) && levelAt(high, rate - 7 * f, rate) < 0.0005 * levelAt(high, f, rate),
                "harmonics past Nyquist are left out instead of folding back");
    }
    {
        SynthEngine synth; synth.prepare(rate); synth.setPatch(patch(1, 0.2, 1.0, 1.0)); synth.noteOn(57, 1.0f);
        render(synth, 240); synth.setPitchWheel(0, 16383); render(synth, 480);
        const auto x = render(synth, 9600);
        const double bent = a * std::exp2(2.0 * 8191.0 / 8192.0 / 12.0);
        require(levelAt(x, bent, rate) > 5.0 * levelAt(x, a, rate), "a bend moves the string");
    }
    SynthEngine clamp; clamp.prepare(rate);
    Patch wild = patch(7, std::numeric_limits<double>::quiet_NaN(), 9.0, -1.0);
    clamp.setPatch(wild); clamp.noteOn(60, 1.0f); require(energy(clamp, 4800) > 0, "out-of-range string settings are clamped");
    for (int preset = 32; preset < 36; ++preset) {
        SynthEngine synth; synth.prepare(rate); synth.setPatch(presets[static_cast<std::size_t>(preset)]);
        const auto before = allocations;
        synth.noteOn(36, 0.8f); synth.noteOn(60, 1.0f); synth.noteOn(84, 1.0f); synth.noteOn(127, 1.0f);
        synth.setPitchWheel(0, 12000); synth.setModulation(0, 127);
        const double e = energy(synth, 48000);
        require(allocations == before && e > 0.01, "the string presets sound, bent and with vibrato, without allocating");
    }
    std::cout << "PASS: plucked and bowed strings" << std::endl;
}

// INST-09 MPE instrument: a patch chooses how a note answers its pressure while MPE is on: its level from a floor, a
// filter that opens, and the sound itself (wavetable position, FM index). With MPE off, nothing changes.
static void mpeInstrumentTests() {
    using namespace alien;
    require(presetCount >= 40 && std::string(presetNames[36]) == "MPE Breath Pad" && std::string(presetNames[39]) == "MPE Press Lead"
            && presets[35].waveform == Waveform::string && presets[36].mpeFloor == 0.0 && presets[37].mpeTimbre > 0.0,
            "the MPE presets come after the strings, which keep their places");
    const double rate = 48000.0, a = 220.0;   // note 57
    const auto rms = [](const std::vector<float>& x) { double e = 0; for (const float v : x) e += v * v; return std::sqrt(e / static_cast<double>(x.size())); };
    const auto played = [&](bool mpe, const Patch& p, int pressure) {
        SynthEngine synth; synth.prepare(rate); synth.setPatch(p); synth.setMpe(mpe);
        if (pressure >= 0) synth.setPressure(2, pressure);
        synth.noteOn(57, 1.0f, 2); render(synth, 9600); return render(synth, 9600);
    };
    const auto patch = [](Waveform w, double cutoff, double floor, double bright, double timbre) {
        Patch p{w, 0.001, 0.01, 1.0, 0.05, cutoff}; p.mpeFloor = floor; p.mpeBrightness = bright; p.mpeTimbre = timbre; return p;
    };
    {
        const auto swell = patch(Waveform::sine, 20000.0, 0.0, 0.0, 0.0);
        const auto none = played(true, swell, 0), half = played(true, swell, 64), full = played(true, swell, 127);
        require(rms(none) < 1e-4 * rms(full) && std::abs(rms(half) / rms(full) - 64.0 / 127.0) < 0.02,
                "a floor of 0 starts silent and pressure swells the note in proportion");
        const auto steady = patch(Waveform::sine, 20000.0, 1.0, 0.0, 0.0);
        require(std::abs(rms(played(true, steady, 0)) / rms(played(true, steady, 127)) - 1.0) < 0.01, "a floor of 1 ignores pressure");
    }
    const auto upper = [&](const std::vector<float>& x, int k) { return levelAt(x, k * a, rate) / levelAt(x, a, rate); };
    {
        const auto press = patch(Waveform::saw, 500.0, 1.0, 4.0, 0.0);
        const auto soft = played(true, press, 0), hard = played(true, press, 127);
        require(upper(hard, 10) > 3.0 * upper(soft, 10), "pressure opens the filter by the patch's brightness (a one-pole filter: about 4x at the 10th harmonic)");
        require(upper(played(true, patch(Waveform::saw, 500.0, 1.0, 0.0, 0.0), 127), 10) < 1.2 * upper(soft, 10),
                "with no brightness, pressure leaves the filter alone");
    }
    {
        Patch table = patch(Waveform::wavetable, 20000.0, 1.0, 0.0, 1.0); table.wtPosition = 0.0;
        const auto pure = played(true, table, 0), morphed = played(true, table, 127);
        require(upper(pure, 3) < 0.01 && upper(morphed, 3) > 0.1, "pressure moves the wavetable from the sine towards the pulse");
    }
    {
        Patch fm = patch(Waveform::fm, 20000.0, 1.0, 0.0, 1.0); fm.fmRatio = 1.0; fm.fmIndex = 0.5; fm.fmDecay = 10.0;
        const auto gentle = played(true, fm, 0), deep = played(true, fm, 127);
        require(upper(deep, 3) > 4.0 * upper(gentle, 3), "pressure deepens the FM, adding upper sidebands");
    }
    for (int preset = 36; preset < presetCount; ++preset) {
        const auto& p = presets[static_cast<std::size_t>(preset)];
        require(played(false, p, 0) == played(false, p, -1), "with MPE off, pressure changes nothing on an MPE preset");
        SynthEngine synth; synth.prepare(rate); synth.setPatch(p); synth.setMpe(true);
        const auto before = allocations;
        for (int ch = 1; ch <= 4; ++ch) { synth.setPressure(ch, 30 * ch); synth.setSlide(ch, 20 * ch); synth.noteOn(36 + 12 * ch, 1.0f, ch); }
        double e = 0.0;
        for (int step = 0; step <= 127; step += 8) { synth.setPressure(2, step); synth.setPitchWheel(3, 8192 + step * 32); e += energy(synth, 480); }
        require(allocations == before && e > 0.01, "the MPE presets sound under moving pressure, slide and bend without allocating");
    }
    {
        Patch wild = patch(Waveform::saw, 1000.0, std::numeric_limits<double>::quiet_NaN(), 99.0, -5.0);
        SynthEngine synth; synth.prepare(rate); synth.setPatch(wild); synth.setMpe(true); synth.setPressure(0, 127); synth.noteOn(60, 1.0f);
        require(energy(synth, 4800) > 0, "out-of-range MPE settings are clamped");
    }
    std::cout << "PASS: MPE instrument" << std::endl;
}

// MIDI-08 part 2: recorded expression plays on channels of its own and applies whether or not live MPE is on.
// PARITY-41: key pressure lifts the level of its own key's notes, by up to half again.
static void keyPressureTests() {
    using namespace alien;
    const Patch plain{Waveform::sine, 0.001, 0.01, 1.0, 0.05, 20000.0};
    const auto rms = [](const std::vector<float>& x) { double e = 0; for (const float v : x) e += v * v; return std::sqrt(e / static_cast<double>(x.size())); };
    const auto played = [&](auto before, auto after) {
        SynthEngine synth; synth.prepare(48000.0); synth.setPatch(plain);
        before(synth);
        synth.noteOn(57, 0.5f, 2); after(synth); render(synth, 4800); return rms(render(synth, 9600));
    };
    const auto nothing = [](SynthEngine&) {};
    const double base = played(nothing, nothing);
    require(std::abs(played(nothing, [](SynthEngine& s) { s.setKeyPressure(2, 57, 127); }) / base - 1.5) < 0.03, "full key pressure on a held note");
    require(std::abs(played([](SynthEngine& s) { s.setKeyPressure(2, 57, 127); }, nothing) / base - 1.5) < 0.03, "pressure set before the note counts");
    require(std::abs(played(nothing, [](SynthEngine& s) { s.setKeyPressure(2, 58, 127); s.setKeyPressure(3, 57, 127); }) / base - 1.0) < 0.01, "another key or channel is not touched");
    require(std::abs(played([](SynthEngine& s) { s.setKeyPressure(2, 57, 127); s.allSoundOff(); }, nothing) / base - 1.0) < 0.01, "all sound off clears it");
    SynthEngine checked; checked.prepare(48000.0);
    checked.setKeyPressure(-1, 57, 1); checked.setKeyPressure(500, 57, 1); checked.setKeyPressure(2, -1, 1); checked.setKeyPressure(2, 500, 1);
    std::puts("PASS: key pressure lifts its own key");
}

static void recordedExpressionTests() {
    using namespace alien;
    const double rate = 48000.0, a = 220.0;   // note 57
    const Patch plain{Waveform::sine, 0.001, 0.01, 1.0, 0.05, 20000.0};
    const auto rms = [](const std::vector<float>& x) { double e = 0; for (const float v : x) e += v * v; return std::sqrt(e / static_cast<double>(x.size())); };
    const int channel = SynthEngine::expressionChannel + 3;
    require(SynthEngine::expressive(channel) && !SynthEngine::expressive(SynthEngine::expressionChannel - 1)
            && !SynthEngine::expressive(SynthEngine::expressionChannel + SynthEngine::expressionChannels), "the expression channels");
    const auto played = [&](int ch, double bend, double pressure, double slide) {
        SynthEngine synth; synth.prepare(rate); synth.setPatch(plain); synth.setMpe(false);
        synth.setExpression(ch, bend, pressure, slide);
        synth.noteOn(57, 1.0f, ch); render(synth, 4800); return render(synth, 9600);
    };
    const auto up = played(channel, 12.0, 1.0, 0.0);
    require(levelAt(up, 2 * a, rate) > 20.0 * levelAt(up, a, rate), "a recorded bend of 12 semitones plays an octave up with MPE off");
    const auto quiet = played(channel, 0.0, 0.0, 0.0), loud = played(channel, 0.0, 1.0, 0.0);
    require(std::abs(rms(quiet) / rms(loud) - 0.3) < 0.02, "recorded pressure sets the level with MPE off");
    const auto ordinary = played(2, 0.0, 0.0, 0.0);
    require(std::abs(rms(ordinary) / rms(loud) - 1.0) < 0.02, "an ordinary channel still ignores pressure with MPE off");
    SynthEngine checked; checked.prepare(rate); checked.setPatch(plain);
    checked.setExpression(channel, std::numeric_limits<double>::quiet_NaN(), 5.0, -9.0);
    checked.setExpression(-1, 1.0, 1.0, 1.0); checked.setExpression(500, 1.0, 1.0, 1.0);
    checked.noteOn(57, 1.0f, channel);
    const auto safe = render(checked, 4800);
    require(std::all_of(safe.begin(), safe.end(), [](float v) { return std::isfinite(v); }), "out-of-range expression values are made safe");
}

// INST-09 part 2: each patch chooses what MPE slide moves (filter, tone or level) and how far.
static void slideTargetTests() {
    using namespace alien;
    require(presetCount >= 42 && std::string(presetNames[40]) == "MPE Morph Pad" && std::string(presetNames[41]) == "MPE Slide Keys"
            && presets[40].mpeSlideTarget == mpeslide::tone && presets[41].mpeSlideTarget == mpeslide::level
            && presets[39].mpeSlideTarget == mpeslide::filter && presets[39].mpeSlideDepth == 2.0,
            "the slide presets come last; earlier presets keep slide on the filter, two octaves");
    const double rate = 48000.0, a = 220.0;   // note 57
    const auto rms = [](const std::vector<float>& x) { double e = 0; for (const float v : x) e += v * v; return std::sqrt(e / static_cast<double>(x.size())); };
    const auto upper = [&](const std::vector<float>& x, int k) { return levelAt(x, k * a, rate) / levelAt(x, a, rate); };
    const auto played = [&](const Patch& p, int slideValue) {
        SynthEngine synth; synth.prepare(rate); synth.setPatch(p); synth.setMpe(true);
        synth.setPressure(2, 127); synth.setSlide(2, slideValue);
        synth.noteOn(57, 1.0f, 2); render(synth, 9600); return render(synth, 9600);
    };
    const auto patch = [](Waveform w, double cutoff, int target, double depth) {
        Patch p{w, 0.001, 0.01, 1.0, 0.05, cutoff}; p.mpeFloor = 1.0; p.mpeSlideTarget = target; p.mpeSlideDepth = depth; return p;
    };
    {   // Filter: the depth sets how far; depth 0 leaves the filter alone.
        const auto twoOctaves = played(patch(Waveform::saw, 500.0, mpeslide::filter, 2.0), 127);
        const auto fourOctaves = played(patch(Waveform::saw, 500.0, mpeslide::filter, 4.0), 127);
        const auto centre = played(patch(Waveform::saw, 500.0, mpeslide::filter, 4.0), 64);
        const auto still = played(patch(Waveform::saw, 500.0, mpeslide::filter, 0.0), 127);
        require(upper(fourOctaves, 10) > 1.25 * upper(twoOctaves, 10) && upper(twoOctaves, 10) > 1.5 * upper(centre, 10),
                "slide opens the filter further with more depth");
        require(std::abs(upper(still, 10) / upper(centre, 10) - 1.0) < 0.05, "depth 0 leaves the filter alone");
    }
    {   // Tone: slide moves the wavetable from the sine; the filter stays where it is.
        Patch table = patch(Waveform::wavetable, 20000.0, mpeslide::tone, 4.0); table.wtPosition = 0.0;
        require(upper(played(table, 64), 3) < 0.01 && upper(played(table, 127), 3) > 0.1, "slide moves the wavetable");
        require(upper(played(table, 0), 3) < 0.01, "slide down cannot move the table below its start");
        const auto toneSaw = played(patch(Waveform::saw, 500.0, mpeslide::tone, 4.0), 127);
        const auto centreSaw = played(patch(Waveform::saw, 500.0, mpeslide::tone, 4.0), 64);
        require(std::abs(upper(toneSaw, 10) / upper(centreSaw, 10) - 1.0) < 0.05, "with slide on tone, the filter stays put");
        Patch fm = patch(Waveform::fm, 20000.0, mpeslide::tone, 4.0); fm.fmRatio = 1.0; fm.fmIndex = 0.5; fm.fmDecay = 10.0;
        const auto low = played(fm, 0), high = played(fm, 127);
        require(upper(high, 3) > 4.0 * upper(low, 3), "slide deepens the FM");
        require(std::all_of(low.begin(), low.end(), [](float v) { return std::isfinite(v); }), "slide down to the bottom stays finite");
    }
    {   // Level: unchanged at or above the middle, quieter towards the bottom (silent at depth 4).
        const auto sine = patch(Waveform::sine, 20000.0, mpeslide::level, 4.0);
        const double top = rms(played(sine, 127)), middle = rms(played(sine, 64)), bottom = rms(played(sine, 0));
        auto halfDepth = sine; halfDepth.mpeSlideDepth = 2.0;
        const double half = rms(played(halfDepth, 0));
        require(std::abs(top / middle - 1.0) < 0.01 && bottom < 0.02 * middle, "slide down fades the note away at depth 4");
        require(std::abs(half / middle - 0.5) < 0.03, "depth 2 halves it at the bottom");
    }
    {   // Out-of-range settings are clamped; with MPE off slide does nothing whatever the target.
        Patch wild = patch(Waveform::saw, 1000.0, 99, std::numeric_limits<double>::infinity());
        SynthEngine synth; synth.prepare(rate); synth.setPatch(wild); synth.setMpe(true); synth.setSlide(2, 0); synth.noteOn(60, 1.0f, 2);
        require(energy(synth, 4800) > 0, "an unknown target and infinite depth are clamped");
        for (int target = 0; target < mpeslide::targetCount; ++target) {
            const auto p = patch(Waveform::saw, 500.0, target, 4.0);
            SynthEngine on; on.prepare(rate); on.setPatch(p); on.setMpe(false); on.setSlide(2, 0); on.noteOn(57, 1.0f, 2);
            SynthEngine off; off.prepare(rate); off.setPatch(p); off.setMpe(false); off.noteOn(57, 1.0f, 2);
            require(render(on, 4800) == render(off, 4800), "with MPE off, slide changes nothing whatever it is routed to");
        }
    }
    std::cout << "PASS: MPE slide targets" << std::endl;
}

// INST-09 part 3: a second sound in every voice, with MPE pressure crossfading between the two.
static void layerTests() {
    using namespace alien;
    require(presetCount >= 44 && std::string(presetNames[42]) == "MPE Dual Lead" && std::string(presetNames[43]) == "Layer Wide Saw"
            && presets[42].layerWave == layerwave::square && presets[43].layerWave == layerwave::saw,
            "the layered presets come last");
    for (int i = 0; i < 42; ++i) require(presets[static_cast<std::size_t>(i)].layerWave == layerwave::off, "earlier presets have no layer");
    const double rate = 48000.0, a = 220.0;   // note 57
    const auto played = [&](const Patch& p, bool mpe, int pressure) {
        SynthEngine synth; synth.prepare(rate); synth.setPatch(p); synth.setMpe(mpe);
        if (pressure >= 0) synth.setPressure(2, pressure);
        synth.noteOn(57, 1.0f, 2); render(synth, 4800); return render(synth, 9600);
    };
    const auto patch = [](int wave, double semis, double detune, double mix, double pressure) {
        Patch p{Waveform::sine, 0.001, 0.01, 1.0, 0.05, 20000.0}; p.mpeFloor = 1.0;
        p.layerWave = wave; p.layerSemitones = semis; p.layerDetune = detune; p.layerMix = mix; p.layerPressure = pressure; return p;
    };
    // Off is exactly the patch's own sound, whatever the other layer settings say.
    require(played(patch(layerwave::off, 12.0, 30.0, 1.0, 1.0), true, 127) == played(patch(layerwave::off, 0, 0, 0, 0), true, 127),
            "with the layer off the voice is unchanged");
    {
        const auto all = played(patch(layerwave::sine, 12.0, 0.0, 1.0, 0.0), false, -1);
        require(levelAt(all, 2 * a, rate) > 50.0 * levelAt(all, a, rate), "a full mix plays only the layer, an octave up");
        const auto half = played(patch(layerwave::sine, 12.0, 0.0, 0.5, 0.0), false, -1);
        require(std::abs(levelAt(half, 2 * a, rate) / levelAt(half, a, rate) - 1.0) < 0.1, "half and half plays both equally");
        const auto detuned = played(patch(layerwave::sine, 0.0, 100.0, 1.0, 0.0), false, -1);
        const double up = a * std::exp2(1.0 / 12.0);
        require(levelAt(detuned, up, rate) > 5.0 * levelAt(detuned, a, rate), "100 cents of detune is a semitone up");
        const auto square = played(patch(layerwave::square, 0.0, 0.0, 1.0, 0.0), false, -1);
        const auto saw = played(patch(layerwave::saw, 0.0, 0.0, 1.0, 0.0), false, -1);
        require(levelAt(square, 3 * a, rate) > 0.2 * levelAt(square, a, rate) && levelAt(square, 2 * a, rate) < 0.05 * levelAt(square, a, rate),
                "a square layer has odd harmonics");
        require(levelAt(saw, 2 * a, rate) > 0.3 * levelAt(saw, a, rate), "a saw layer has every harmonic");
    }
    {   // Pressure crossfades from the patch's sound to the layer; with MPE off it does nothing.
        const auto toLayer = patch(layerwave::sine, 12.0, 0.0, 0.0, 1.0);
        const auto none = played(toLayer, true, 0), full = played(toLayer, true, 127);
        require(levelAt(none, a, rate) > 50.0 * levelAt(none, 2 * a, rate) && levelAt(full, 2 * a, rate) > 50.0 * levelAt(full, a, rate),
                "no pressure plays the patch's sound, full pressure the layer");
        require(played(toLayer, false, 127) == played(toLayer, false, -1), "with MPE off, pressure leaves the mix alone");
        const auto back = played(patch(layerwave::sine, 12.0, 0.0, 1.0, -1.0), true, 127);
        require(levelAt(back, a, rate) > 50.0 * levelAt(back, 2 * a, rate), "negative pressure amount moves back to the patch's sound");
    }
    {   // Wild settings are clamped; the layered presets sound under moving expression without allocating.
        Patch wild = patch(99, 1e9, -1e9, std::numeric_limits<double>::quiet_NaN(), 50.0);
        SynthEngine synth; synth.prepare(rate); synth.setPatch(wild); synth.setMpe(true); synth.noteOn(127, 1.0f, 2);
        const auto out = render(synth, 4800);
        require(std::all_of(out.begin(), out.end(), [](float v) { return std::isfinite(v) && std::abs(v) <= 1.0f; }), "wild layer settings stay finite");
        for (int preset = 42; preset < presetCount; ++preset) {
            SynthEngine s; s.prepare(rate); s.setPatch(presets[static_cast<std::size_t>(preset)]); s.setMpe(true);
            const auto before = allocations;
            for (int ch = 1; ch <= 4; ++ch) s.noteOn(36 + 12 * ch, 1.0f, ch);
            double e = 0.0;
            for (int step = 0; step <= 127; step += 8) { s.setPressure(2, step); s.setPitchWheel(3, 8192 + step * 32); e += energy(s, 480); }
            require(allocations == before && e > 0.01, "the layered presets sound without allocating");
        }
    }
    {   // The EDM and pop presets sit after the earlier ones and each sounds.
        require(presetCount >= 70 && std::string(presetNames[56]) == "EDM Supersaw Lead" && std::string(presetNames[69]) == "Trap Hat",
                "the EDM and pop presets come after Unison Pad");
        for (int preset = 56; preset < 70; ++preset) {
            SynthEngine s; s.prepare(rate); s.setPatch(presets[static_cast<std::size_t>(preset)]);
            s.noteOn(48, 1.0f);
            require(energy(s, 4800) > 0.01, "an EDM or pop preset sounds");
        }
    }
    std::cout << "PASS: synth layers" << std::endl;
}

// PARITY-15: the voice filter's resonance and envelope.
static void filterTests() {
    using namespace alien;
    const double rate = 48000.0, a = 220.0;   // note 57
    const auto patch = [](double cutoff, double resonance, double amount) {
        Patch p{Waveform::saw, 0.001, 0.01, 1.0, 0.2, cutoff};
        p.resonance = resonance; p.filterEnv = amount; p.filterDecay = 0.1; p.filterSustain = 0.0;
        return p;
    };
    const auto played = [&](const Patch& p) {
        SynthEngine synth; synth.prepare(rate); synth.setPatch(p); synth.noteOn(57, 1.0f);
        render(synth, 480); return render(synth, 4800);
    };
    {   // Times without a depth change nothing.
        auto idle = patch(2000.0, 0.0, 0.0); idle.filterAttack = 1.0; idle.filterRelease = 2.0;
        require(played(idle) == played(patch(2000.0, 0.0, 0.0)), "a filter envelope with no depth leaves the sound as it was");
    }
    const auto flat = played(patch(4 * a, 0.0, 0.0)), peaked = played(patch(4 * a, 1.0, 0.0));
    require(levelAt(peaked, 4 * a, rate) > 3.0 * levelAt(flat, 4 * a, rate), "resonance peaks the harmonic at the cutoff");
    require(levelAt(peaked, 16 * a, rate) < levelAt(flat, 16 * a, rate), "and falls away faster above it");
    {   // The envelope opens the cutoff and lets it fall back over its decay.
        SynthEngine synth; synth.prepare(rate); synth.setPatch(patch(300.0, 0.0, 4.0)); synth.noteOn(57, 1.0f);
        const auto early = render(synth, 1200);
        render(synth, 24000);
        const auto late = render(synth, 1200);
        require(levelAt(early, 8 * a, rate) > 4.0 * levelAt(late, 8 * a, rate), "the filter starts open and closes");
        const auto closed = played(patch(300.0, 0.0, 0.0));
        require(std::abs(levelAt(late, 8 * a, rate) - levelAt(closed, 8 * a, rate)) < 0.002, "and settles on the patch's cutoff");
    }
    {   // A negative depth closes it instead.
        const auto down = played([&] { auto p = patch(3000.0, 0.0, -4.0); p.filterSustain = 1.0; return p; }());
        require(levelAt(down, 8 * a, rate) < 0.5 * levelAt(played(patch(3000.0, 0.0, 0.0)), 8 * a, rate), "a negative depth darkens");
    }
    {   // Extremes stay finite, release ends the voice, and nothing allocates.
        SynthEngine synth; synth.prepare(rate);
        auto wild = patch(20000.0, 5.0, 40.0); wild.filterSustain = 1.0; wild.filterRelease = 0.05;
        synth.setPatch(wild);
        const auto before = allocations;
        synth.noteOn(127, 1.0f);
        for (int i = 0; i < 4800; ++i) require(std::isfinite(synth.nextSample()), "finite at the top");
        wild.cutoff = 20.0; wild.filterEnv = -4.0; synth.updateAuditionPatch(wild);
        for (int i = 0; i < 4800; ++i) require(std::isfinite(synth.nextSample()), "finite at the bottom");
        synth.noteOff(127);
        for (int i = 0; i < 24000; ++i) synth.nextSample();
        require(synth.silent() && allocations == before, "the filtered voice ends and never allocates");
    }
    std::cout << "PASS: filter" << std::endl;
}

// PARITY-15: two LFOs and the modulation matrix.
static void modulationTests() {
    using namespace alien;
    const double rate = 48000.0, a = 220.0;   // note 57
    const auto patch = [](int source, int target, double amount) {
        Patch p{Waveform::sine, 0.001, 0.01, 1.0, 0.05, 20000.0};
        p.modSource1 = source; p.modTarget1 = target; p.modAmount1 = amount;
        return p;
    };
    const auto played = [&](const Patch& p, float velocity = 1.0f) {
        SynthEngine synth; synth.prepare(rate); synth.setPatch(p); synth.noteOn(57, velocity);
        render(synth, 480); return render(synth, 24000);
    };
    const auto plain = played(patch(modsource::off, modtarget::off, 0.0));
    require(played(patch(modsource::lfo1, modtarget::off, 1.0)) == plain && played(patch(modsource::off, modtarget::pitch, 1.0)) == plain
            && played(patch(modsource::lfo1, modtarget::pitch, 0.0)) == plain, "a slot missing a source, target or amount does nothing");
    const auto up = played(patch(modsource::velocity, modtarget::pitch, 1.0));
    require(levelAt(up, 2 * a, rate) > 10.0 * levelAt(up, a, rate), "full velocity to pitch raises the note an octave");
    {   // A square LFO on level: tremolo from twice the level to silence.
        auto p = patch(modsource::lfo1, modtarget::level, 1.0); p.lfo1Shape = lfoshape::square; p.lfo1Rate = 2.0;
        SynthEngine synth; synth.prepare(rate); synth.setPatch(p); synth.noteOn(57, 1.0f);
        render(synth, 480); const auto loud = render(synth, 4800);
        render(synth, 12000 - 5280 + 480); const auto quiet = render(synth, 4800);
        require(levelAt(loud, a, rate) > 0.05 && levelAt(quiet, a, rate) < 0.001, "a square LFO gates the level");
    }
    {   // LFO to cutoff moves the brightness; the second LFO and every shape stay finite, and nothing allocates.
        Patch p{Waveform::saw, 0.001, 0.01, 1.0, 0.05, 500.0};
        p.modSource1 = modsource::lfo2; p.modTarget1 = modtarget::cutoff; p.modAmount1 = 1.0; p.lfo2Shape = lfoshape::square; p.lfo2Rate = 1.0;
        SynthEngine synth; synth.prepare(rate); synth.setPatch(p); synth.noteOn(57, 1.0f);
        render(synth, 2400); const auto open = render(synth, 4800);
        render(synth, 24000 - 7200 + 2400); const auto shut = render(synth, 4800);
        require(levelAt(open, 16 * a, rate) > 8.0 * levelAt(shut, 16 * a, rate), "an LFO sweeps the cutoff");
        const auto before = allocations;
        for (int shape = 0; shape < lfoshape::count; ++shape) {
            auto wild = p; wild.lfo1Shape = shape; wild.lfo1Rate = 20.0;
            wild.modSource2 = modsource::lfo1; wild.modTarget2 = modtarget::resonance; wild.modAmount2 = 1.0;
            wild.modSource3 = modsource::filterEnv; wild.modTarget3 = modtarget::pitch; wild.modAmount3 = -1.0;
            wild.modSource4 = modsource::wheel; wild.modTarget4 = modtarget::timbre; wild.modAmount4 = 9.0;
            synth.updateAuditionPatch(wild);
            for (int i = 0; i < 4800; ++i) require(std::isfinite(synth.nextSample()), "a full matrix stays finite");
        }
        require(allocations == before, "modulation never allocates");
    }
    std::cout << "PASS: modulation" << std::endl;
}

// PARITY-15: the synth's own drive, bit crush and chorus.
static void effectsTests() {
    using namespace alien;
    const double rate = 48000.0, a = 220.0;   // note 57
    const auto patch = [](double drive, double crush, double chorusMix) {
        Patch p{Waveform::sine, 0.001, 0.01, 1.0, 0.005, 20000.0}; p.fxDrive = drive; p.fxCrush = crush; p.fxChorus = chorusMix; return p;
    };
    const auto played = [&](const Patch& p) {
        SynthEngine synth; synth.prepare(rate); synth.setPatch(p); synth.noteOn(57, 1.0f);
        render(synth, 480); return render(synth, 24000);
    };
    auto rated = patch(0, 0, 0); rated.fxChorusRate = 5.0;
    const auto dry = played(patch(0, 0, 0));
    require(played(rated) == dry, "with every effect at 0 the sound is as before");
    require(levelAt(played(patch(1, 0, 0)), 3 * a, rate) > 0.01 && levelAt(dry, 3 * a, rate) < 0.001, "drive adds odd harmonics");
    const auto crushed = played(patch(0, 1, 0));
    require(levelAt(crushed, 3000.0 - a, rate) > 5.0 * levelAt(dry, 3000.0 - a, rate), "crush adds the held rate's images");
    require(played(patch(0, 0, 1)) != dry, "chorus changes the sound");
    {   // The chorus rings out briefly after the voice ends, then the engine is silent; nothing allocates.
        SynthEngine synth; synth.prepare(rate); synth.setPatch(patch(1, 1, 1));
        const auto before = allocations;
        synth.noteOn(57, 1.0f);
        for (int i = 0; i < 4800; ++i) { const auto s = synth.nextSample(); require(std::isfinite(s) && std::abs(s) <= 1.0f, "effects stay bounded"); }
        synth.noteOff(57);
        int rang = 0;
        while (!synth.silent() && rang < 48000) { synth.nextSample(); ++rang; }
        require(synth.silent() && rang > 240 && rang < 4800 && allocations == before, "the chorus tail ends");
    }
    std::cout << "PASS: synth effects" << std::endl;
}

// INST-05 part 3: a stiff string's harmonics run sharp (k sqrt(1 + B k^2) times the note), as a piano's do.
static void stiffStringTests() {
    using namespace alien;
    require(presetCount >= 46 && std::string(presetNames[44]) == "String Piano" && std::string(presetNames[45]) == "Stiff Wire"
            && presets[44].stringStiffness > 0.0 && presets[45].stringStiffness > presets[44].stringStiffness,
            "the stiff-string presets come last");
    for (int i = 0; i < 44; ++i) require(presets[static_cast<std::size_t>(i)].stringStiffness == 0.0, "earlier presets keep ideal strings");
    const double rate = 48000.0, a = 220.0;   // note 57
    const auto patch = [](double stiffness, int bow) {
        Patch p{Waveform::string, 0.001, 0.01, 1.0, 0.05, 20000.0}; p.stringPosition = 0.3; p.hardness = 1.0; p.ring = 2.0;
        p.stringBow = bow; p.stringStiffness = stiffness; return p;
    };
    const auto played = [&](const Patch& p, int note) {
        SynthEngine synth; synth.prepare(rate); synth.setPatch(p); synth.noteOn(note, 1.0f);
        render(synth, 480); return render(synth, 9600);
    };
    const double b = 0.001, eighth = 8.0 * a * std::sqrt(1.0 + b * 64.0), third = 3.0 * a * std::sqrt(1.0 + b * 9.0);
    const auto ideal = played(patch(0.0, 0), 57), stiff = played(patch(b, 0), 57);
    require(levelAt(ideal, 8 * a, rate) > 5.0 * levelAt(ideal, eighth, rate), "an ideal string's eighth harmonic is exactly 8x");
    require(levelAt(stiff, eighth, rate) > 5.0 * levelAt(stiff, 8 * a, rate), "a stiff string's eighth harmonic runs sharp by sqrt(1 + 64B)");
    require(levelAt(stiff, third, rate) > 0.5 * levelAt(ideal, 3 * a, rate), "the third harmonic, stretched a little, keeps its level");
    require(std::abs(levelAt(stiff, a, rate) / levelAt(ideal, a, rate) - 1.0) < 0.05, "the fundamental barely moves");
    {   // A plucked stiff string still dies away and stops; a bowed one holds and bends.
        Patch shortRing = patch(0.004, 0); shortRing.ring = 0.05;
        SynthEngine synth; synth.prepare(rate); synth.setPatch(shortRing); synth.noteOn(57, 1.0f); render(synth, 48000);
        require(synth.silent(), "a plucked stiff string stops on its own once still");
        SynthEngine bowed; bowed.prepare(rate); bowed.setPatch(patch(0.004, 1)); bowed.noteOn(57, 1.0f);
        render(bowed, 240); bowed.setPitchWheel(0, 16383); render(bowed, 480);
        const auto x = render(bowed, 9600);
        const double bent = a * std::exp2(2.0 * 8191.0 / 8192.0 / 12.0) * std::sqrt(1.0 + 0.004);
        require(levelAt(x, bent, rate) > 5.0 * levelAt(x, a, rate), "a bend moves a stiff string");
    }
    {   // Harmonics stretched past 0.45 of the rate are left out instead of folding back.
        const double f = 440.0 * std::exp2(24 / 12.0) * std::sqrt(1.0 + 0.02), stretch = 6.0 * std::sqrt(1.0 + 0.02 * 36.0);   // the stretched fundamental of 1760 Hz; k = 6 near 0.29 of the rate
        const auto high = played(patch(0.02, 0), 93);
        const double eleventh = 11.0 * std::sqrt(1.0 + 0.02 * 121.0) * f / std::sqrt(1.0 + 0.02);   // past Nyquist
        require(levelAt(high, stretch * f / std::sqrt(1.0 + 0.02), rate) > 0.0005 * levelAt(high, f, rate)
                && levelAt(high, std::abs(rate - eleventh), rate) < 0.0005 * levelAt(high, f, rate), "stretched harmonics past Nyquist are left out");
    }
    {   // Wild stiffness is clamped; the presets sound across the keyboard without allocating.
        SynthEngine synth; synth.prepare(rate); synth.setPatch(patch(1e9, 0)); synth.noteOn(127, 1.0f);
        require(energy(synth, 4800) > 0, "wild stiffness is clamped and stays finite");
        Patch nan = patch(std::numeric_limits<double>::quiet_NaN(), 0);
        require(played(nan, 57) == ideal, "NaN stiffness falls back to the ideal string");
        for (const int preset : {44, 45, 48}) {
            SynthEngine s; s.prepare(rate); s.setPatch(presets[static_cast<std::size_t>(preset)]);
            const auto before = allocations;
            s.noteOn(21, 0.6f); s.noteOn(60, 1.0f); s.noteOn(96, 1.0f); s.noteOn(127, 1.0f);
            s.setPitchWheel(0, 12000); s.setModulation(0, 127);
            const double e = energy(s, 48000);
            require(allocations == before && e > 0.01, "the stiff-string presets sound, bent and with vibrato, without allocating");
        }
    }
    std::cout << "PASS: stiff strings" << std::endl;
}

// INST-05 part 4: stiffness that rises with pitch, as a piano's does: B 2^(track (note - 60) / 12), up to 0.02.
static void stiffnessTrackTests() {
    using namespace alien;
    require(presetCount >= 49 && std::string(presetNames[48]) == "Concert Piano" && presets[48].waveform == Waveform::string
            && presets[48].stringStiffness > 0.0 && presets[48].stringStiffnessTrack > 0.0, "Concert Piano comes after every earlier preset");
    for (int i = 0; i < 48; ++i) require(presets[static_cast<std::size_t>(i)].stringStiffnessTrack == 0.0, "earlier presets keep one stiffness on every note");
    const double rate = 48000.0;
    const auto patch = [](double stiffness, double track) {
        Patch p{Waveform::string, 0.001, 0.01, 1.0, 0.05, 20000.0}; p.stringPosition = 0.3; p.hardness = 1.0; p.ring = 2.0;
        p.stringStiffness = stiffness; p.stringStiffnessTrack = track; return p;
    };
    const auto played = [&](const Patch& p, int note) {
        SynthEngine synth; synth.prepare(rate); synth.setPatch(p); synth.noteOn(note, 1.0f);
        render(synth, 480); return render(synth, 9600);
    };
    const auto hz = [](int note) { return 440.0 * std::exp2((note - 69) / 12.0); };
    // Where a note's eighth harmonic sounds with stiffness b (the fundamental is stretched by sqrt(1 + b) too).
    const auto eighth = [&](int note, double b) { return 8.0 * hz(note) * std::sqrt(1.0 + 64.0 * b); };
    const double b = 0.001;
    require(played(patch(b, 1.0), 60) == played(patch(b, 0.0), 60),
            "at middle C tracking changes nothing");
    {
        const auto high = played(patch(b, 1.0), 72);   // an octave up: B doubles
        require(levelAt(high, eighth(72, 2 * b), rate) > 5.0 * levelAt(high, eighth(72, b), rate), "an octave above middle C the stiffness doubles");
        const auto flat = played(patch(b, 0.0), 72);
        require(levelAt(flat, eighth(72, b), rate) > 5.0 * levelAt(flat, eighth(72, 2 * b), rate), "without tracking it stays the same");
        const auto low = played(patch(b, 1.0), 48);    // an octave down: B halves
        require(levelAt(low, eighth(48, b / 2), rate) > 5.0 * levelAt(low, eighth(48, b), rate), "an octave below it halves");
        const auto steep = played(patch(b, 2.0), 72);  // track 2: four times an octave up
        require(levelAt(steep, eighth(72, 4 * b), rate) > 5.0 * levelAt(steep, eighth(72, 2 * b), rate), "a steeper track rises faster");
    }
    {   // The stiffness tops out at 0.02, and wild or NaN tracks are kept in range.
        const auto capped = played(patch(0.01, 3.0), 84);
        require(capped == played(patch(0.02, 0.0), 84), "rising stiffness stops at 0.02");
        require(played(patch(b, std::numeric_limits<double>::quiet_NaN()), 72) == played(patch(b, 0.0), 72), "a NaN track falls back to none");
        require(played(patch(b, 1e9), 72) == played(patch(b, 3.0), 72), "a wild track is clamped to 3");
    }
    std::cout << "PASS: stiffness rising with pitch" << std::endl;
}

// INST-05 part 5: a bow that answers its pressure and speed. Speed sets the level; pressure over speed tilts the
// harmonics and, outside the playable octave either side, adds noise. With MPE, pressure presses the bow and slide moves it.
static void bowTests() {
    using namespace alien;
    require(presetCount >= 50 && std::string(presetNames[49]) == "MPE Bowed Violin" && presets[49].waveform == Waveform::string
            && presets[49].stringBow == 1 && presets[49].stringBowLive == 1, "MPE Bowed Violin comes after every earlier preset");
    for (int i = 0; i < 49; ++i) {
        const auto& p = presets[static_cast<std::size_t>(i)];
        require(p.stringBowPressure == 0.5 && p.stringBowSpeed == 0.5 && p.stringBowLive == 0, "earlier presets keep the bow as it was");
    }
    const double rate = 48000.0, a = 220.0;   // note 57
    const auto patch = [](double pressure, double speed, int live = 0) {
        Patch p{Waveform::string, 0.001, 0.01, 1.0, 0.05, 20000.0}; p.stringPosition = 0.3; p.hardness = 1.0; p.ring = 2.0;
        p.stringBow = 1; p.stringBowPressure = pressure; p.stringBowSpeed = speed; p.stringBowLive = live; p.mpeSlideDepth = 0.0; return p;
    };
    const auto played = [&](const Patch& p, bool mpe = false, int pressure = 0, int slide = 64) {
        SynthEngine synth; synth.prepare(rate); synth.setPatch(p); synth.setMpe(mpe);
        synth.setPressure(2, pressure); synth.setSlide(2, slide); synth.noteOn(57, 1.0f, 2);
        render(synth, 4800); return render(synth, 9600);
    };
    // How bright a note is (its eighth harmonic over its fundamental), and how much noise lies between its harmonics.
    const auto brightness = [&](const std::vector<float>& x) { return levelAt(x, 8 * a, rate) / levelAt(x, a, rate); };
    const auto between = [&](const std::vector<float>& x) { double n = 0; for (int k = 1; k <= 6; ++k) n += levelAt(x, 110.0 + 220.0 * k, rate); return n; };
    const auto balanced = played(patch(0.5, 0.5));
    Patch untouched{Waveform::string, 0.001, 0.01, 1.0, 0.05, 20000.0}; untouched.stringPosition = 0.3; untouched.hardness = 1.0; untouched.ring = 2.0; untouched.stringBow = 1;
    require(played(untouched) == balanced, "a bow left at its defaults sounds as before");
    {   // Speed: a faster bow at the same balance is louder and keeps its tone.
        const auto fast = played(patch(1.0, 1.0)), slow = played(patch(0.25, 0.25));
        require(levelAt(fast, a, rate) > 1.8 * levelAt(slow, a, rate), "a faster bow is louder");
        require(std::abs(brightness(fast) / brightness(slow) - 1.0) < 0.1, "and keeps its tone");
    }
    {   // Pressure over speed: heavier is brighter, lighter darker.
        const auto heavy = played(patch(1.0, 0.25)), light = played(patch(0.25, 1.0));
        require(brightness(heavy) > 1.8 * brightness(balanced), "a heavier bow sounds brighter");
        require(brightness(light) < 0.6 * brightness(balanced), "a lighter bow sounds darker");
    }
    {   // Past the playable range: a crushed or airy note is noisy, relative to its level.
        const auto crushed = played(patch(1.0, 0.125)), airy = played(patch(0.125, 1.0));
        const auto noisy = [&](const std::vector<float>& x) { return between(x) / levelAt(x, a, rate); };
        require(noisy(crushed) > 3.0 * noisy(balanced), "a bow pressed far too hard scratches");
        require(noisy(airy) > 3.0 * noisy(balanced), "a bow far too light is airy");
        const auto none = played(patch(0.0, 0.5));
        double e = 0; for (const float v : none) e += v * v;
        require(e < 1e-12, "a bow not pressed at all is silent");
    }
    {   // Wild and NaN settings are kept in range.
        require(played(patch(std::numeric_limits<double>::quiet_NaN(), std::numeric_limits<double>::quiet_NaN())) == balanced, "NaN bow settings fall back to the balance");
        require(played(patch(9.0, -3.0)) == played(patch(1.0, 0.0)), "wild bow settings are clamped");
    }
    {   // Live: with MPE, pressure presses the bow and slide moves it; without MPE the patch's bow plays.
        require(played(patch(0.5, 0.5, 1)) == balanced, "without MPE a live bow plays the patch's pressure and speed");
        const auto hard = played(patch(0.5, 0.5, 1), true, 127), soft = played(patch(0.5, 0.5, 1), true, 40);
        require(brightness(hard) > 1.3 * brightness(soft), "MPE pressure presses the bow harder");
        const auto up = played(patch(0.5, 0.5, 1), true, 50, 127), down = played(patch(0.5, 0.5, 1), true, 50, 20);
        require(levelAt(up, a, rate) > 1.5 * levelAt(down, a, rate), "MPE slide moves the bow faster");
        require(played(patch(0.5, 0.5, 0), true, 127, 127) == played(patch(0.5, 0.5, 0), true, 127, 0), "a bow that is not live ignores slide");
        require(std::abs(brightness(played(patch(0.5, 0.5, 0), true, 127)) / brightness(played(patch(0.5, 0.5, 0), true, 40)) - 1.0) < 0.05,
                "and pressure does not press it");
    }
    {   // The violin sounds, pressed, slid and bent, without allocating.
        SynthEngine s; s.prepare(rate); s.setPatch(presets[49]); s.setMpe(true);
        const auto before = allocations;
        s.setPressure(1, 100); s.setSlide(1, 90); s.noteOn(55, 0.8f, 1); s.noteOn(76, 1.0f, 2); s.noteOn(103, 1.0f, 3);
        double e = energy(s, 4800);
        s.setPressure(1, 10); s.setSlide(1, 10); s.setPitchWheel(1, 12000); s.setPressure(2, 127); s.setSlide(2, 127);
        e += energy(s, 24000);
        const auto after = allocations;
        require(after == before && e > 0.01, "the MPE violin sounds, pressed, slid and bent, without allocating");
    }
    std::cout << "PASS: bow pressure and speed" << std::endl;
}

// INST-11: PWM pulse and unison supersaw (FX-03 batch).
static void pwmUnisonTests() {
    using namespace alien;
    require(presetCount >= 56 && std::string(presetNames[50]) == "PWM Lead" && std::string(presetNames[55]) == "Unison Pad"
            && presets[50].waveform == Waveform::pulse && presets[53].waveform == Waveform::unison
            && presets[49].waveform == Waveform::string,
            "PWM and unison presets append after earlier ones");
    require(presets[50].pulseWidth == 0.25 && presets[51].pwmDepth > 0.0 && presets[53].unisonDetune == 18.0,
            "PWM and unison presets expose their shaping controls");
    {
        SynthEngine narrow, wide;
        Patch n{Waveform::pulse, 0.001, 0.01, 1.0, 0.05, 20000.0}; n.pulseWidth = 0.1; n.pwmDepth = 0;
        Patch w{Waveform::pulse, 0.001, 0.01, 1.0, 0.05, 20000.0}; w.pulseWidth = 0.5; w.pwmDepth = 0;
        for (auto* s : {&narrow, &wide}) { s->prepare(48000); }
        narrow.setPatch(n); wide.setPatch(w);
        narrow.noteOn(69, 1); wide.noteOn(69, 1);
        const auto a = render(narrow, 48000), b = render(wide, 48000);
        const double narrowFund = levelAt(a, 440, 48000), wideFund = levelAt(b, 440, 48000);
        require(narrowFund > 0.04 && wideFund > 0.1, "pulse presets keep a clear fundamental");
        require(levelAt(a, 440 * 3, 48000) / narrowFund > 1.5 * levelAt(b, 440 * 3, 48000) / wideFund,
                "a thinner pulse is brighter than a square relative to its fundamental");
    }
    {
        SynthEngine plain, swept;
        Patch p{Waveform::pulse, 0.001, 0.01, 1.0, 0.05, 20000.0}; p.pulseWidth = 0.35; p.pwmDepth = 0; p.pwmRate = 4;
        Patch s{Waveform::pulse, 0.001, 0.01, 1.0, 0.05, 20000.0}; s.pulseWidth = 0.35; s.pwmDepth = 0.8; s.pwmRate = 4;
        plain.prepare(48000); swept.prepare(48000); plain.setPatch(p); swept.setPatch(s);
        plain.noteOn(69, 1); swept.noteOn(69, 1);
        // Half a PWM cycle apart (4 Hz at 48 kHz => 6000 samples), the modulated pulse's spectrum moves while a fixed pulse stays put.
        auto window = [](SynthEngine& eng, int skip, int count) {
            for (int i = 0; i < skip; ++i) eng.nextSample();
            std::vector<float> out(static_cast<std::size_t>(count));
            for (auto& v : out) v = eng.nextSample();
            return out;
        };
        const auto plainA = window(plain, 2000, 4000), plainB = window(plain, 2000, 4000);
        const auto sweptA = window(swept, 2000, 4000), sweptB = window(swept, 2000, 4000);
        const double plainShift = std::abs(levelAt(plainA, 440 * 3, 48000) - levelAt(plainB, 440 * 3, 48000));
        const double sweptShift = std::abs(levelAt(sweptA, 440 * 3, 48000) - levelAt(sweptB, 440 * 3, 48000));
        require(sweptShift > plainShift + 0.002, "PWM depth modulates the pulse over time");
    }
    {
        SynthEngine mono, fat;
        Patch m{Waveform::unison, 0.001, 0.01, 1.0, 0.05, 20000.0}; m.unisonDetune = 0;
        Patch f{Waveform::unison, 0.001, 0.01, 1.0, 0.05, 20000.0}; f.unisonDetune = 35;
        mono.prepare(48000); fat.prepare(48000); mono.setPatch(m); fat.setPatch(f);
        mono.noteOn(69, 1); fat.noteOn(69, 1);
        const auto a = render(mono, 48000), b = render(fat, 48000);
        require(levelAt(a, 440, 48000) > 0.05 && levelAt(b, 440, 48000) > 0.005,
                "unison keeps energy near the note");
        require(levelAt(b, 440 * 1.02, 48000) > 2.0 * levelAt(a, 440 * 1.02, 48000),
                "detuned unison spreads energy off the centre pitch");
    }
    for (int preset = 50; preset < presetCount; ++preset) {
        SynthEngine s; s.prepare(48000); s.setPatch(presets[static_cast<std::size_t>(preset)]);
        const auto before = allocations;
        s.noteOn(60, 1); s.setPitchWheel(0, 8192 + 2048); energy(s, 2048); s.noteOff(60); energy(s, 8192);
        require(allocations == before, "PWM and unison presets play bent without allocating");
    }
}

// PARITY-06: CC 7 (volume), CC 11 (expression) and CC 64 (sustain pedal) on the built-in synth.
// PARITY-06: a CC 7 or CC 11 change on a sounding note is ramped over a few milliseconds, not stepped.
static void controllerSmoothingTests() {
    using namespace alien;
    const Patch patch{Waveform::sine, 0.001, 0.01, 1.0, 0.02, 20000.0};
    for (const bool expression : {false, true}) {
        SynthEngine changed, reference;
        for (auto* synth : {&changed, &reference}) {
            synth->prepare(48000); synth->setPatch(patch); synth->noteOn(57, 1.0f, 2);
            (void)energy(*synth, 4800);
        }
        const auto set = [&](int value) {
            if (expression) changed.setExpressionLevel(2, value); else changed.setVolume(2, value);
        };
        double gain = 1.0, largestStep = 0.0;
        const auto run = [&](int samples) {
            for (int i = 0; i < samples; ++i) {
                const float a = changed.nextSample(), b = reference.nextSample();
                if (std::abs(b) < 0.02f) continue;   // near a zero crossing the ratio says nothing
                largestStep = std::max(largestStep, std::abs(a / b - gain));
                gain = a / b;
            }
        };
        set(0); run(4800);
        require(largestStep < 0.05 && gain < 0.001, "a drop to 0 ramps down");
        largestStep = 0.0;
        set(64); run(4800);
        require(largestStep < 0.05 && std::abs(gain - 64.0 / 127.0) < 0.001, "a rise ramps up and settles on the value");
    }
    std::cout << "Built-in synth CC 7 and CC 11 smoothing passed\n";
}

static void channelControllerTests() {
    using namespace alien;
    const Patch patch{Waveform::sine, 0.001, 0.01, 1.0, 0.02, 20000.0};
    const auto played = [&](int volume, int expression, int channel) {
        SynthEngine synth; synth.prepare(48000); synth.setPatch(patch);
        if (volume >= 0) synth.setVolume(2, volume);
        if (expression >= 0) synth.setExpressionLevel(2, expression);
        synth.noteOn(57, 1.0f, channel);
        (void)energy(synth, 4800);
        return energy(synth, 4800);
    };
    const double full = played(-1, -1, 2);
    require(full > 0.0, "a note plays at full level before any CC 7 or CC 11");
    require(std::abs(played(127, 127, 2) / full - 1.0) < 1e-9, "volume and expression at 127 leave the level alone");
    const double half = played(64, -1, 2) / full;
    require(std::abs(half - std::pow(64.0 / 127.0, 2.0)) < 0.01, "CC 7 scales the level by value / 127");
    require(std::abs(played(-1, 64, 2) / full - half) < 1e-9, "CC 11 scales the level the same way");
    require(std::abs(played(64, 64, 2) / full - std::pow(64.0 / 127.0, 4.0)) < 0.01, "volume and expression multiply");
    require(played(0, -1, 2) == 0.0, "CC 7 at 0 is silent");
    require(std::abs(played(0, -1, 3) / full - 1.0) < 1e-9 || played(0, -1, 3) > 0.0, "another channel keeps its own level");
    {
        SynthEngine synth; synth.prepare(48000); synth.setPatch(patch);
        synth.setVolume(2, 0); synth.allSoundOff();
        synth.noteOn(57, 1.0f, 2); (void)energy(synth, 480);
        require(energy(synth, 480) > 0.0, "all sound off puts volume back to full");
    }
    {   // The sustain pedal holds a released note until it lifts.
        SynthEngine synth; synth.prepare(48000); synth.setPatch(patch);
        synth.setSustain(2, 127);
        synth.noteOn(57, 1.0f, 2); (void)energy(synth, 480);
        synth.noteOff(57, 2);
        require(energy(synth, 9600) > 0.0 && synth.activeVoices() == 1, "a note released under the pedal keeps sounding");
        synth.setSustain(2, 0);
        (void)energy(synth, 4800);
        require(synth.activeVoices() == 0, "lifting the pedal lets the held note release");
    }
    {   // Without the pedal, or below its threshold, a note-off releases as before.
        SynthEngine synth; synth.prepare(48000); synth.setPatch(patch);
        synth.setSustain(2, 63);
        synth.noteOn(57, 1.0f, 2); (void)energy(synth, 480);
        synth.noteOff(57, 2); (void)energy(synth, 4800);
        require(synth.activeVoices() == 0, "a pedal value under 64 does not hold a note");
    }
    {   // The pedal belongs to its channel, and a note held down when the pedal lifts is not cut.
        SynthEngine synth; synth.prepare(48000); synth.setPatch(patch);
        synth.setSustain(2, 127);
        synth.noteOn(57, 1.0f, 3); (void)energy(synth, 480);
        synth.noteOff(57, 3); (void)energy(synth, 4800);
        require(synth.activeVoices() == 0, "the pedal on one channel does not hold another channel's note");
        synth.noteOn(60, 1.0f, 2); (void)energy(synth, 480);
        synth.setSustain(2, 0); (void)energy(synth, 4800);
        require(synth.activeVoices() == 1, "lifting the pedal leaves a key still held down sounding");
        synth.allSoundOff();
        require(synth.activeVoices() == 0, "all sound off clears the voices");
    }
    std::cout << "Built-in synth volume, expression and sustain pedal passed\n";
}

namespace {
using namespace alien;
// INST-04: operator FM. Every routing, against its own table written here ("2>1" is operator 2 modulating operator 1;
// the list after ';' is what is heard).
static std::vector<float> operatorRender(const Patch& patch, int samples, int releaseAt = -1) {
    SynthEngine synth; synth.prepare(48000.0); synth.setPatch(patch); synth.noteOn(57, 1.0f);
    std::vector<float> out;
    for (int i = 0; i < samples; ++i) { if (i == releaseAt) synth.noteOff(57); out.push_back(synth.nextSample()); }
    return out;
}
static Patch operatorPatch(int algorithm) {
    Patch p{Waveform::operators, 0.001, 0.01, 1.0, 0.05, 20000.0};
    p.fmAlgorithm = algorithm;
    for (auto& op : p.fmOps) op = {1.0, 0.0, 0.0, 0.001, 0.01, 1.0, 0.05};
    return p;
}
static double difference(const std::vector<float>& a, const std::vector<float>& b) {
    double sum = 0;
    for (std::size_t i = 0; i < a.size(); ++i) sum += std::abs(static_cast<double>(a[i] - b[i]));
    return sum;
}
static void operatorFmTests() {
    static constexpr const char* expected[]{
        "2>1 3>2 4>3;1", "2>1 3>2 4>2;1", "2>1 3>2 4>1;1", "2>1 3>1 4>3;1", "2>1 4>3;13", "4>1 4>2 4>3;123", "4>3;123", ";1234",
        "2>1 3>2 4>3 5>4 6>5;1", "2>1 3>2 5>4 6>5;14", "2>1 4>3 6>5;135", "2>1 4>3 5>4 6>5;13", "6>1 6>2 6>3 6>4 6>5;12345",
        "2>1 3>1 4>1 5>1 6>1;1", "2>1;13456", ";123456"};
    require(fm::algorithmCount == 16, "sixteen routings");
    for (int a = 0; a < fm::algorithmCount; ++a) {
        const std::string spec = expected[a];
        const auto semicolon = spec.find(';');
        const std::string heard = spec.substr(semicolon + 1), edges = spec.substr(0, semicolon);
        const int count = a < 8 ? 4 : 6;
        require(fm::algorithms[static_cast<std::size_t>(a)].operators == count, "4- then 6-operator routings");
        for (int c = 0; c < count; ++c) {
            auto alone = operatorPatch(a); alone.fmOps[static_cast<std::size_t>(c)].level = 1.0;
            const bool carrier = heard.find(static_cast<char>('1' + c)) != std::string::npos;
            const auto base = operatorRender(alone, 2000);
            require((difference(base, std::vector<float>(2000, 0.0f)) > 0.5) == carrier, "exactly the carriers are heard");
            for (int m = 0; m < count && carrier; ++m) {
                if (m == c) continue;
                auto both = alone; both.fmOps[static_cast<std::size_t>(m)] = {2.0, 0.0, 0.5, 0.001, 0.01, 1.0, 0.05};
                const std::string edge{static_cast<char>('1' + m), '>', static_cast<char>('1' + c)};
                const bool changes = edges.find(edge) != std::string::npos || heard.find(static_cast<char>('1' + m)) != std::string::npos;
                require((difference(base, operatorRender(both, 2000)) > 0.01) == changes, "operator routing");
            }
        }
    }
    // Operators 5 and 6 do not exist in a 4-operator routing.
    auto four = operatorPatch(7); four.fmOps[4].level = 1.0; four.fmOps[5].level = 1.0;
    require(difference(operatorRender(four, 500), std::vector<float>(500, 0.0f)) == 0.0, "four operators only");

    // One carrier alone is a plain sine.
    auto one = operatorPatch(8); one.fmOps[0].level = 1.0; one.fmOps[0].attack = 0.0;
    Patch sine{Waveform::sine, 0.001, 0.01, 1.0, 0.05, 20000.0};
    require(difference(operatorRender(one, 4000), operatorRender(sine, 4000)) < 0.05, "a lone operator is a sine");

    // Feedback works on the last operator of the routing.
    auto loop = operatorPatch(15); loop.fmOps[5].level = 1.0;
    auto fed = loop; fed.fmFeedback = 0.8;
    require(difference(operatorRender(loop, 2000), operatorRender(fed, 2000)) > 1.0, "feedback");

    // A modulator with its own envelope dies away: a stack that has decayed is the carrier alone.
    auto plucked = operatorPatch(8); plucked.fmOps[0].level = 1.0;
    auto bright = plucked; bright.fmOps[1] = {2.0, 0.0, 0.7, 0.001, 0.02, 0.0, 0.05};
    const auto with = operatorRender(bright, 24000), without = operatorRender(plucked, 24000);
    require(difference({with.begin(), with.begin() + 960}, {without.begin(), without.begin() + 960}) > 1.0, "bright attack");
    require(difference({with.begin() + 12000, with.end()}, {without.begin() + 12000, without.end()}) < 0.01, "then plain");

    // Releasing the note releases the operators: a held modulator fades once the key lifts.
    auto held = bright; held.release = 2.0; held.fmOps[0].release = 2.0; held.fmOps[1] = {2.0, 0.0, 0.7, 0.001, 0.01, 1.0, 0.01};
    auto heldPlain = held; heldPlain.fmOps[1].level = 0.0;
    const auto released = operatorRender(held, 9600, 2400), releasedPlain = operatorRender(heldPlain, 9600, 2400);
    require(difference({released.begin() + 4800, released.end()}, {releasedPlain.begin() + 4800, releasedPlain.end()}) < 0.01,
            "operator release");

    // Values out of range are held in range, and playing allocates nothing.
    auto wild = operatorPatch(999); wild.fmFeedback = 1.0e9;
    for (auto& op : wild.fmOps) op = {1.0e9, 1.0e9, 9.0, -1.0, -1.0, 5.0, -1.0};
    for (const float v : operatorRender(wild, 4000)) require(std::isfinite(v) && std::abs(v) <= 1.0f, "bounded");
    SynthEngine synth; synth.prepare(48000.0);
    int operatorPresets = 0;
    for (int i = 0; i < presetCount; ++i) {
        if (presets[static_cast<std::size_t>(i)].waveform != Waveform::operators) continue;
        ++operatorPresets;
        const auto before = allocations;
        synth.allSoundOff(); synth.setPatch(presets[static_cast<std::size_t>(i)]);
        for (int n = 0; n < 16; ++n) synth.noteOn(40 + n * 3, 0.9f);
        double e = 0; for (int s = 0; s < 4800; ++s) e += std::abs(synth.nextSample());
        synth.noteOff(40);
        require(allocations == before && e > 1.0, "the operator presets sound without allocating");
    }
    require(operatorPresets >= 5, "operator presets");
}
} // namespace

// T1-04 D41: the Channel Rack reuses a voice's synth with allSoundOff() alone, so nothing an earlier note left
// behind (voices, chorus memory, key pressure, controllers) may be heard in the next one.
static void reusedSynthSoundsLikeANewOne() {
    using namespace alien;
    auto patch = presets[0];
    patch.fxChorus = 0.8; patch.fxChorusRate = 1.5;
    const auto render = [&](SynthEngine& synth, int channel) {
        synth.setPatch(patch);
        synth.noteOn(60, 1.0f, channel);
        std::vector<float> out(4096);
        for (auto& v : out) v = synth.nextSample();
        return out;
    };
    for (const int channel : {0, SynthEngine::expressionChannel}) {
        SynthEngine fresh; fresh.prepare(48000);
        SynthEngine used; used.prepare(48000);
        used.setPatch(patch);
        for (int note = 40; note < 60; ++note) used.noteOn(note, 1.0f, channel);   // more notes than voices
        used.setKeyPressure(channel, 60, 127); used.setPitchWheel(channel, 12000); used.setVolume(channel, 30);
        used.setSustain(channel, 127); used.noteOff(59, channel);
        for (int i = 0; i < 5000; ++i) used.nextSample();
        used.allSoundOff();
        require(used.activeVoices() == 0 && used.silent(), "a reset synth is silent");
        require(render(used, channel) == render(fresh, channel), "a reused synth plays a note exactly as a new one does");
        // And again: the second reset has only the second note to undo.
        used.allSoundOff(); fresh.prepare(48000);
        require(render(used, channel) == render(fresh, channel), "and so does the reuse after that");
    }
}

int main() {
    reusedSynthSoundsLikeANewOne();
    operatorFmTests();
    using namespace alien;
    controllerSmoothingTests();
    mpeInstrumentTests();
    slideTargetTests();
    channelControllerTests();
    layerTests();
    keyPressureTests();
    recordedExpressionTests();
    stringTests();
    filterTests();
    modulationTests();
    effectsTests();
    stiffStringTests();
    stiffnessTrackTests();
    bowTests();
    mpeTests();
    additiveTests();
    fmTests();
    wavetableTests();
    userWavetableTests();
    modalTests();
    drumTests();
    pwmUnisonTests();
    StepClock clock;
    int stepCount = 0;
    for (int sample = 0; sample < 480000; ++sample) {
        const auto tick = clock.next(48000, 137);
        if (tick.step >= 0) {
            const double ideal = stepCount * 48000.0 * 60 / (137 * 4);
            require(sample >= ideal - 1e-6 && sample < ideal + 1.000001, "sample accurate step timing");
            require(tick.step == stepCount % 16 && tick.noteOff, "step order and retrigger off");
            ++stepCount;
        }
    }
    require(stepCount == 92, "fractional tempo has no drift");
    clock.reset();
    require(clock.next(48000, 120).step == 0, "transport reset starts step zero");
    for (int i = 1; i < 3000; ++i) require(!clock.next(48000, 120).noteOff, "gate not early");
    require(clock.next(48000, 120).noteOff, "half-step gate note-off");
    NoteQueue queue;
    NoteQueue::Event event{};
    require(!queue.pop(event), "empty queue");
    for (int round = 0; round < 3; ++round) {
        for (int i = 0; i < 255; ++i) queue.push(i, .5f);
        queue.push(42, 0);
        require(queue.panic.exchange(false), "queue overflow requests panic");
        for (int i = 0; i < 255; ++i) {
            require(queue.pop(event) && event.note == i && event.velocity == .5f, "queue ordering/wrap");
        }
        require(!queue.pop(event), "queue drained");
    }
    // Exact ADSR boundaries at a deliberately low sample rate.
    Envelope env;
    const Patch p{Waveform::sine, .01, .02, .5, .01, 100};
    env.start(p, 1000);
    for (int i = 0; i < 10; ++i) env.next();
    require(std::abs(env.next() - .975) < 1e-9, "attack/decay boundary");
    for (int i = 0; i < 20; ++i) env.next();
    require(env.state() == Envelope::Stage::sustain, "sustain stage");
    require(std::abs(env.next() - .5) < 1e-9, "sustain level");
    env.stop();
    require(std::abs(env.next() - .45) < 1e-9, "release starts at current level");
    for (int i = 0; i < 11; ++i) env.next();
    require(env.state() == Envelope::Stage::idle, "release finishes");
    env.start(p, 1000); env.next(); env.stop();
    require(env.next() < .1, "early note-off releases attack");
    for (int i = 0; i < 20; ++i) env.next();
    require(env.state() == Envelope::Stage::idle, "early note-off finishes");

    SynthEngine synth;
    synth.prepare(48000); synth.setPatch(presets[0]);
    require(energy(synth, 512) == 0, "initial silence");
    synth.noteOn(-1, 1); synth.noteOn(128, 1);
    synth.noteOn(60, std::numeric_limits<float>::quiet_NaN());
    require(synth.activeVoices() == 0, "invalid input ignored");
    for (int note = 48; note < 64; ++note) synth.noteOn(note, 1);
    require(synth.activeVoices() == 16, "polyphony");
    require(energy(synth, 2000) > 0, "chord renders");
    synth.noteOn(80, 1);
    require(!synth.isNoteActive(48) && synth.isNoteActive(80), "oldest held voice stolen");
    synth.noteOff(55); synth.noteOn(81, 1);
    require(!synth.isNoteActive(55) && synth.isNoteActive(49), "released voice stolen first");
    synth.noteOff(48); // A late note-off for a stolen note must not stop its replacement.
    require(synth.isNoteActive(80), "late stolen note-off");
    synth.allSoundOff();
    require(synth.activeVoices() == 0 && energy(synth, 512) == 0, "panic silence");
    for (const auto& patch : presets) {
        synth.setPatch(patch); synth.noteOn(69, .5f);
        const double quiet = energy(synth, 4096);
        synth.allSoundOff(); synth.noteOn(69, 1);
        const double loud = energy(synth, 4096);
        // FM (INST-04, two-operator and operator FM) and struck (INST-05) presets also get brighter with velocity, so only their loudness is checked.
        // Drums (INST-06) also start higher with velocity, additive notes (INST-04) darker when soft, and plucked and
        // bowed strings (INST-05) brighter when harder.
        if (patch.waveform == Waveform::fm || patch.waveform == Waveform::modal || patch.waveform == Waveform::drum
            || patch.waveform == Waveform::additive || patch.waveform == Waveform::string || patch.waveform == Waveform::operators)
            require(quiet > 0 && loud > 2 * quiet, "velocity makes FM, struck and drum notes louder");
        else require(quiet > 0 && std::abs(loud / quiet - 4) < 1e-5, "velocity scales amplitude");
        // Wait out this preset's release time (plus margin) before checking silence.
        synth.noteOn(69, 0); energy(synth, static_cast<int>(std::ceil((patch.release + 0.1) * 48000.0)));
        require(synth.activeVoices() == 0 && energy(synth, 256) == 0, "zero velocity note-off");
    }
    synth.setPatch(presets[2]); synth.noteOn(60, 1); energy(synth, 24000);
    require(synth.activeVoices() == 0, "pluck decays without note-off");
    synth.setPatch(presets[0]); synth.noteOn(60, 1); synth.noteOn(60, .5f);
    synth.noteOff(60); energy(synth, 48000);
    require(synth.activeVoices() == 0, "repeated notes release together");
    synth.setPatch(presets[0]);
    synth.noteOn(60, 1, 0); synth.noteOn(60, 1, 1);
    synth.noteOff(60, 1); energy(synth, 48000);
    require(synth.activeVoices() == 1, "sequencer note-off leaves keyboard voice held");
    synth.allSoundOff();
    // The sine preset should render A4 at 440 Hz at both common device rates.
    for (const double rate : {44100.0, 48000.0, 96000.0}) {
        synth.prepare(rate);
        synth.setPatch({Waveform::sine, 0, 0, 1, .01, 20000});
        synth.noteOn(69, 1);
        energy(synth, 1000);
        int crossings = 0;
        float previous = synth.nextSample();
        for (int i = 0; i < static_cast<int>(rate); ++i) {
            const float value = synth.nextSample();
            if (previous <= 0 && value > 0) ++crossings;
            previous = value;
        }
        require(std::abs(crossings - 440) <= 1, "oscillator pitch/sample-rate handling");
    }
    synth.prepare(48000); synth.setPatch({Waveform::sine,0,0,1,.01,20000});
    synth.noteOn(69,1,9); synth.setPitchWheel(9,16383);
    energy(synth,1000);
    int bentCrossings=0; float bentPrevious=synth.nextSample();
    for(int i=0;i<48000;++i) {
        const float value=synth.nextSample();
        if(bentPrevious<=0&&value>0) ++bentCrossings;
        bentPrevious=value;
    }
    require(std::abs(bentCrossings-494)<=2,"14-bit pitch wheel bends the active voice by two semitones");
    synth.setModulation(9,127);
    require(energy(synth,4800)>0,"modulation keeps the active voice finite and audible");
    synth.allSoundOff();
    {
        // T1-04 D25: a voice skips the bend and vibrato maths while its channel's wheel is centred and
        // modulation is zero. Centring the wheel explicitly must sound exactly like never touching it,
        // modulation alone must still move the pitch, and a wheel returned to centre plays in tune.
        const auto render = [](SynthEngine& s, int n) { std::vector<float> out(static_cast<std::size_t>(n));
            for (auto& x : out) x = s.nextSample(); return out; };
        const auto crossings = [](const std::vector<float>& v) { int n = 0;
            for (std::size_t i = 1; i < v.size(); ++i) if (v[i - 1] <= 0 && v[i] > 0) ++n; return n; };
        const Patch tone{Waveform::sine, 0, 0, 1, .01, 20000};
        SynthEngine plain, centred, modulated;
        for (auto* s : {&plain, &centred, &modulated}) { s->prepare(48000); s->setPatch(tone); s->noteOn(69, 1, 3); }
        centred.setPitchWheel(3, 8192); centred.setModulation(3, 0);
        modulated.setModulation(3, 127);
        const auto a = render(plain, 48000), b = render(centred, 48000), c = render(modulated, 48000);
        require(a == b, "a centred wheel and zero modulation sound exactly like untouched controls");
        require(a != c, "modulation alone still moves the pitch");
        SynthEngine returned; returned.prepare(48000); returned.setPatch(tone); returned.noteOn(69, 1, 3);
        returned.setPitchWheel(3, 0); render(returned, 4800); returned.setPitchWheel(3, 8192);
        require(std::abs(crossings(render(returned, 48000)) - 440) <= 1, "a wheel returned to centre plays in tune");
    }
    {
        // T1-04 D26: the synth only visits voices up to the last one a note can be sounding in. A note held above
        // finished ones keeps sounding and is still counted; a new note reuses the freed slot below it; a reset
        // starts from nothing; and the rack's one-note synths end their note exactly as before.
        const Patch quick{Waveform::sine, 0, 0, 1, .001, 20000};
        SynthEngine s; s.prepare(48000); s.setPatch(quick);
        s.noteOn(60, 1); s.noteOn(64, 1); s.noteOn(67, 1);
        s.noteOff(60); s.noteOff(64); energy(s, 480);
        require(s.activeVoices() == 1 && s.isNoteActive(67) && !s.isNoteActive(60), "a note held above finished ones is counted");
        require(energy(s, 480) > 0, "a note held above finished ones keeps sounding");
        s.noteOn(72, 1);
        require(s.activeVoices() == 2 && s.isNoteActive(72) && s.isNoteActive(67), "a new note takes a freed slot below");
        s.noteOff(67); s.noteOff(72); energy(s, 480);
        require(s.activeVoices() == 0 && energy(s, 64) == 0, "every finished note leaves silence");
        for (int n = 0; n < 16; ++n) s.noteOn(40 + n, 1);
        s.allSoundOff(); s.noteOn(50, 1);
        require(s.activeVoices() == 1 && energy(s, 64) > 0, "after a reset the first note sounds alone");
        s.allSoundOff(5); s.allSoundOff(0);
        require(s.activeVoices() == 0 && energy(s, 64) == 0, "a per-channel reset silences its voices");
    }
    {
        // T1-04 D30: a track whose synth has nothing sounding skips nextSample() and only moves its vibrato
        // clock on. A note played after that must sound exactly as if every silent sample had been rendered.
        const Patch quick{Waveform::sine, 0, 0, 1, .001, 20000};
        SynthEngine rendered, skipped;
        for (auto* s : {&rendered, &skipped}) { s->prepare(48000); s->setPatch(quick); s->setModulation(0, 127); }
        require(rendered.silent() && skipped.silent(), "a synth with no note is silent");
        rendered.noteOn(60, 1); skipped.noteOn(60, 1); rendered.noteOff(60); skipped.noteOff(60);
        for (int n = 0; n < 480; ++n) { rendered.nextSample(); skipped.nextSample(); }
        require(rendered.silent() && skipped.silent(), "a finished note leaves the synth silent");
        for (int n = 0; n < 3001; ++n) { require(rendered.nextSample() == 0.0f, "a silent synth renders zeros"); skipped.skipSilentSample(); }
        rendered.noteOn(64, 1); skipped.noteOn(64, 1);
        require(!rendered.silent() && !skipped.silent(), "a new note ends the silence");
        bool same = true; double sum = 0;
        for (int n = 0; n < 4800; ++n) { const float a = rendered.nextSample(), b = skipped.nextSample(); same = same && a == b; sum += a * a; }
        require(same && sum > 0, "a note after skipped silent samples hears the same vibrato as after rendered ones");
    }
    synth.noteOn(60, 1); synth.prepare(96000);
    require(synth.activeVoices() == 0, "device restart clears notes");
    const auto before = allocations;
    for (int n = 0; n < 100; ++n) {
        synth.setPatch(presets[n % 3]); synth.noteOn(n % 128, .7f);
        energy(synth, 512); synth.noteOff(n % 128);
    }
    synth.allSoundOff();
    require(allocations == before, "DSP allocated memory");
    for (const int rate : {24000, 48000}) {
        SynthEngine gliding, reference;
        const Patch sine{Waveform::sine, 0, 0, 1, 0.001, 10000};
        for (auto* engine : {&gliding, &reference}) { engine->prepare(rate); engine->setPatch(sine); }
        gliding.noteOn(57, 1, -1);
        reference.noteOn(69, 1, -1);
        gliding.slideTo(69, -2, 1, rate / 20);
        gliding.slideTo(69, -1, 1, rate / 20);
        for (int sample = 0; sample < rate / 20; ++sample) gliding.nextSample();
        auto crossings = [rate](SynthEngine& engine) {
            int rising = 0;
            float previous = engine.nextSample();
            for (int i = 0; i < rate / 10; ++i) {
                const auto sample = engine.nextSample();
                if (previous <= 0 && sample > 0) ++rising;
                previous = sample;
            }
            return rising;
        };
        require(std::abs(crossings(gliding) - crossings(reference)) <= 1,
                "portamento reaches the target frequency after the sample-counted ramp");
        gliding.noteOff(57, -1);
        (void)energy(gliding, 256);
        require(gliding.activeVoices() == 0, "slide retains the original key for note-off");
    }
    {   // REQ-28: over a chord each slide note moves one voice, the nearest not already taken by a slide at that instant.
        constexpr int rate = 48000;
        const Patch sine{Waveform::sine, 0, 0, 1, 0.001, 10000};
        const auto crossings = [](SynthEngine& engine) {
            int rising = 0;
            float previous = engine.nextSample();
            for (int i = 0; i < rate / 2; ++i) {
                const auto sample = engine.nextSample();
                if (previous <= 0 && sample > 0) ++rising;
                previous = sample;
            }
            return rising;
        };
        const auto left = [&](std::initializer_list<int> slides, int released) {
            SynthEngine engine; engine.prepare(rate); engine.setPatch(sine);
            engine.noteOn(57, 1, -1); engine.noteOn(69, 1, -1);
            for (const int target : slides) engine.slideTo(target, -1, 1, rate / 20);
            for (int i = 0; i < rate / 20; ++i) engine.nextSample();
            engine.noteOff(released, -1);
            (void)energy(engine, rate / 10);
            require(engine.activeVoices() == 1, "one chord voice is left after releasing the other");
            return crossings(engine);
        };
        const auto pitch = [&](int note) {
            SynthEngine engine; engine.prepare(rate); engine.setPatch(sine); engine.noteOn(note, 1, -1);
            (void)energy(engine, rate / 10);
            return crossings(engine);
        };
        require(std::abs(left({71}, 69) - pitch(57)) <= 1, "one slide leaves the further chord voice where it was");
        require(std::abs(left({71}, 57) - pitch(71)) <= 1, "one slide moves the nearest chord voice");
        require(std::abs(left({71, 59}, 57) - pitch(71)) <= 1, "a second slide at the same instant does not steal the first's voice");
        require(std::abs(left({71, 59}, 69) - pitch(59)) <= 1, "a second slide takes the other chord voice");
    }
    {
        FactoryPresetPreview preview, reference;
        preview.prepare(48000); reference.prepare(48000);
        preview.request(0); reference.request(0);
        preview.beginBlock(); reference.beginBlock();
        for (int n = 0; n < 4000; ++n)
            require(preview.nextSample() == reference.nextSample(), "factory audition remains deterministic");
        auto edited = presets[0];
        edited.cutoff = 25.0;
        const auto beforeEdit = allocations;
        preview.requestPatch(edited, false);
        preview.beginBlock();
        double adjustedEnergy = 0, factoryEnergy = 0;
        for (int n = 0; n < 2048; ++n) {
            adjustedEnergy += std::abs(preview.nextSample());
            factoryEnergy += std::abs(reference.nextSample());
        }
        require(adjustedEnergy > 0 && adjustedEnergy < factoryEnergy * 0.4,
                "editing cutoff affects the already-held audition note");
        preview.stop(); preview.beginBlock();
        require(preview.nextSample() == 0 && allocations == beforeEdit,
                "custom audition stop and patch delivery remain allocation-free");
    }
    std::cout << "Synth lifecycle, ADSR, allocation, presets and rendered DSP passed\n";
}
