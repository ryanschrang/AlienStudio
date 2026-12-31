#pragma once
// I1 Alien Whistler (docs/NEW_DEVICES_PLAN.md): a one-voice gliding lead with a whistle of static that follows the
// note and a short built-in echo. The instrument base's voices are the held keys; one oscillator plays the newest.
#include "DeviceSupport.h"
#include <atomic>

namespace alien::stock {

namespace whistler {
inline constexpr int keys = 16;
inline constexpr double echoLeft = 0.21, echoRight = 0.29, echoSpaceSeconds = 3.0;
inline constexpr const char *glide = "glide", *fall = "fall", *rate = "vibratoRate", *depth = "vibratoDepth",
                            *noise = "static", *colour = "colour", *attack = "attack", *release = "release", *space = "space";

inline constexpr Control controls[] = {
    {glide, locale::Id::whistlerGlide},     {fall, locale::Id::whistlerFall},       {rate, locale::Id::whistlerVibratoRate},
    {depth, locale::Id::whistlerVibratoDepth}, {noise, locale::Id::whistlerStatic}, {colour, locale::Id::whistlerColour},
    {attack, locale::Id::whistlerAttack},   {release, locale::Id::whistlerRelease}, {space, locale::Id::whistlerSpace},
};
inline constexpr DeviceText text{locale::Id::whistlerTip, controls};

// The sums of the sound, also used by the window that draws them (ListeningPostSkin.h).
inline constexpr float echoFeedback = 0.45f;     // how much of a repeat goes round again, at full Space
inline constexpr double fallSeconds = 0.08;      // a falling note takes at least this long, however short Glide is
// How long a slide takes to cover all but a twentieth of its way; `milliseconds` is the Glide setting.
inline double glideSeconds(double milliseconds, bool falling) noexcept {
    return falling ? std::max(fallSeconds, milliseconds * 0.001) : milliseconds * 0.001;
}
// The share of the way to the note that the pitch covers in one sample.
inline double glideStep(double seconds, double sampleRate) noexcept {
    return seconds > 0.0 ? 1.0 - std::exp(-3.0 / (seconds * sampleRate)) : 1.0;
}
// The share of the way still to go after `elapsed` seconds of such steps.
inline double glideLeft(double seconds, double elapsed) noexcept { return seconds > 0.0 ? std::exp(-3.0 * elapsed / seconds) : 0.0; }
// One sample of the tone: a sine, folded over itself as Colour (0 to 1) rises.
inline float tone(float sine, float fold) noexcept {
    const float folded = std::sin(juce::MathConstants<float>::halfPi * (1.0f + 3.0f * fold) * sine);
    return sine + (folded - sine) * fold;
}
} // namespace whistler

class Whistler final : public Instrument {
public:
    Whistler() : Instrument(instrumentCatalog[1], layout(), whistler::keys) {
        glide = source(whistler::glide);   fall = source(whistler::fall);
        vibratoRate = source(whistler::rate); vibratoDepth = source(whistler::depth);
        noise = source(whistler::noise);   colour = source(whistler::colour);
        attack = source(whistler::attack); release = source(whistler::release);
        space = source(whistler::space);
    }
    const DeviceText* deviceText() const noexcept override { return &whistler::text; }
    double getTailLengthSeconds() const override {
        return value(release) * 0.001 + (value(space) > 0.0 ? whistler::echoSpaceSeconds : 0.0) + 0.05;
    }
    // The pitch being played, in MIDI notes, without vibrato. For tests.
    double soundingPitch() const noexcept { return pitch; }
    // What the window shows, as it was at the end of the last block. Safe to read from any thread.
    struct Heard {
        float pitch{69.0f};     // MIDI notes, without vibrato
        float vibrato{};        // semitones above or below it at that moment
        bool sounding{};
    };
    Heard heard() const noexcept {
        return {heardPitch.load(std::memory_order_relaxed), heardVibrato.load(std::memory_order_relaxed), heardSounding.load(std::memory_order_relaxed)};
    }

private:
    void prepareVoices(double sampleRate, int) override {
        for (std::size_t c = 0; c < 2; ++c) {
            const double seconds = c == 0 ? whistler::echoLeft : whistler::echoRight;
            echo[c].assign(static_cast<std::size_t>(sampleRate * seconds) + 1, 0.0f);
        }
        clock.prepare(sampleRate);
    }
    void resetDevice() override {
        for (auto& line : echo) std::fill(line.begin(), line.end(), 0.0f);
        echoAt = {};
        clock.reset();
        depthHeld = 0;
        envelope = 0.0f;
        phase = vibratoPhase = 0.0;
        low = band = 0.0f;
        wobbleNow = 0.0;
        publish();
    }
    void silenceTails() override {
        for (auto& line : echo) std::fill(line.begin(), line.end(), 0.0f);
    }
    void beginBlock(int count) override { now = clock.advance(getPlayHead(), count); }

    void startVoice(int v, const Note& note, bool) override {
        const bool slurred = depthHeld > 0;
        forget(v);
        held[static_cast<std::size_t>(depthHeld++)] = v;
        velocity = note.velocity;
        noiseSource.reseed(devices::seedFrom(static_cast<std::uint64_t>(note.number), devices::songTick(now.ppq)));
        if (slurred) return;
        const double offset = value(fall);
        if (offset > 0.0) pitch = note.pitch() + offset;
        else pitch = note.pitch();
        falling = offset > 0.0;
    }
    void releaseVoice(int v) override { forget(v); }
    void stopVoice(int v) override {
        forget(v);
        if (depthHeld == 0) envelope = 0.0f;
    }
    // Only the newest held key is heard; with none held, the one let go last rings out.
    bool renderVoice(int v, const Note& note, float* left, float* right, int count) override {
        const bool isHeld = position(v) >= 0;
        if (depthHeld > 0) {
            if (held[static_cast<std::size_t>(depthHeld - 1)] == v) play(note, true, left, right, count);
            return isHeld;
        }
        if (v != last) return false;
        play(note, false, left, right, count);
        return envelope > 0.0f;
    }

    void play(const Note& note, bool gate, float* left, float* right, int count) noexcept {
        const double sampleRate = currentSampleRate();
        const double glideStep = whistler::glideStep(whistler::glideSeconds(value(glide), falling), sampleRate);
        const float up = static_cast<float>(1.0 / std::max(1.0, value(attack) * 0.001 * sampleRate));
        const float down = static_cast<float>(1.0 / std::max(1.0, value(release) * 0.001 * sampleRate));
        const double wobble = value(vibratoRate) / sampleRate;
        const double wobbleDepth = value(vibratoDepth) + note.modWheel + 0.5 * note.pressure;
        const float fold = juce::jlimit(0.0f, 1.0f, static_cast<float>(value(colour)) + note.slide);
        const float hiss = static_cast<float>(value(noise));
        const float loud = 0.35f * (0.4f + 0.6f * velocity) * (1.0f + 0.3f * note.pressure);
        const double twoPi = juce::MathConstants<double>::twoPi;
        double vibrato = wobbleNow;

        for (int i = 0; i < count; ++i) {
            pitch += (note.pitch() - pitch) * glideStep;
            envelope = gate ? std::min(1.0f, envelope + up) : std::max(0.0f, envelope - down);
            vibrato = std::sin(vibratoPhase * twoPi) * wobbleDepth;
            vibratoPhase += wobble;
            vibratoPhase -= std::floor(vibratoPhase);
            const double hz = std::min(0.45 * sampleRate, 440.0 * std::exp2((pitch + vibrato - 69.0) / 12.0));
            phase += hz / sampleRate;
            phase -= std::floor(phase);
            const float sine = static_cast<float>(std::sin(phase * twoPi));
            float out = whistler::tone(sine, fold);
            if (hiss > 0.0f) {
                // A very narrow band-pass that tracks the note (topology-preserving state-variable filter).
                constexpr float damping = 1.0f / 40.0f;
                const float g = static_cast<float>(std::tan(juce::MathConstants<double>::pi * hz / sampleRate));
                const float a = 1.0f / (1.0f + g * (g + damping));
                const float input = noiseSource.bipolar();
                const float v1 = a * band + a * g * (input - low);
                const float v2 = low + g * v1;
                band = 2.0f * v1 - band;
                low = 2.0f * v2 - low;
                const float level = std::min(12.0f, 0.43f * std::sqrt(static_cast<float>(sampleRate / hz) / damping / 3.14159f));
                out += v1 * damping * level * hiss * 2.0f;
            }
            out *= envelope * loud;
            left[i] += out;
            right[i] += out;
        }
        if (std::abs(note.pitch() - pitch) < 0.01) falling = false;
        wobbleNow = vibrato;
    }

    void finishBlock(float* left, float* right, int count) override {
        const float amount = static_cast<float>(value(space));
        float* const sides[2]{left, right};
        for (std::size_t c = 0; c < 2; ++c) {
            auto& line = echo[c];
            auto at = echoAt[c];
            for (int i = 0; i < count; ++i) {
                const float back = line[at];
                const float dry = sides[c][i];
                line[at] = dry + back * whistler::echoFeedback * amount;
                if (std::abs(line[at]) < 1.0e-15f) line[at] = 0.0f;
                sides[c][i] = juce::jlimit(-1.5f, 1.5f, dry + back * amount);
                if (++at == line.size()) at = 0;
            }
            echoAt[c] = at;
        }
        publish();
    }
    void publish() noexcept {
        heardPitch.store(static_cast<float>(pitch), std::memory_order_relaxed);
        heardVibrato.store(static_cast<float>(wobbleNow), std::memory_order_relaxed);
        heardSounding.store(envelope > 0.0f, std::memory_order_relaxed);
    }

    int position(int v) const noexcept {
        for (int i = 0; i < depthHeld; ++i)
            if (held[static_cast<std::size_t>(i)] == v) return i;
        return -1;
    }
    void forget(int v) noexcept {
        const int at = position(v);
        if (at < 0) return;
        for (int i = at; i + 1 < depthHeld; ++i) held[static_cast<std::size_t>(i)] = held[static_cast<std::size_t>(i + 1)];
        if (--depthHeld == 0) last = v;
    }

    static Layout layout() {
        Layout l;
        l.add(floatParameter(whistler::glide, "Glide", {0, 2000, 200}, 90, millisecondsFormat()));
        l.add(floatParameter(whistler::fall, "Fall", {0, 24, 0}, 0, plainFormat(" st", 1)));
        l.add(floatParameter(whistler::rate, "Vibrato rate", {0.1f, 12, 4}, 5, plainFormat(" Hz")));
        l.add(floatParameter(whistler::depth, "Vibrato depth", {0, 2, 0}, 0.2f, plainFormat(" st")));
        l.add(floatParameter(whistler::noise, "Static", {0, 1, 0}, 0.15f, percentFormat()));
        l.add(floatParameter(whistler::colour, "Colour", {0, 1, 0}, 0.1f, percentFormat()));
        l.add(floatParameter(whistler::attack, "Attack", {1, 2000, 80}, 30, millisecondsFormat()));
        l.add(floatParameter(whistler::release, "Release", {5, 5000, 300}, 250, millisecondsFormat()));
        l.add(floatParameter(whistler::space, "Space", {0, 1, 0}, 0.25f, percentFormat()));
        return l;
    }

    Source glide, fall, vibratoRate, vibratoDepth, noise, colour, attack, release, space;
    devices::BeatClock clock;
    devices::SongTime now;
    devices::Random noiseSource;
    std::array<int, whistler::keys> held{};
    int depthHeld{}, last{};
    double pitch{69.0}, phase{}, vibratoPhase{}, wobbleNow{};
    std::atomic<float> heardPitch{69.0f}, heardVibrato{};
    std::atomic<bool> heardSounding{};
    float envelope{}, velocity{}, low{}, band{};
    bool falling{};
    std::array<std::vector<float>, 2> echo;
    std::array<std::size_t, 2> echoAt{};
};

} // namespace alien::stock
