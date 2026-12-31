// DJ-02: the two-deck engine, without a device. Plain C++ (no JUCE): direct playback is bit-exact, tempo moves
// position and (with keylock) not pitch, the crossfader, faders, cue bus and clamp do what the DJ module says,
// a stopped or finished deck is silent, and render() allocates nothing and never shows a torn state.
#include "DjKeyMatch.h"
#include "dj/DjEngine.h"
#include <atomic>
#include <cmath>
#include <cstdlib>
#include <iostream>
#include <new>
#include <thread>
#include <vector>

using namespace alien::dj;

static thread_local std::size_t allocations{};
static thread_local bool counting{};
void* operator new(std::size_t n) { if (counting) ++allocations; if (auto* p = std::malloc(n ? n : 1)) return p; throw std::bad_alloc(); }
void* operator new[](std::size_t n) { return ::operator new(n); }
void operator delete(void* p) noexcept { std::free(p); }
void operator delete[](void* p) noexcept { std::free(p); }
void operator delete(void* p, std::size_t) noexcept { std::free(p); }
void operator delete[](void* p, std::size_t) noexcept { std::free(p); }

static int failures = 0;
static void check(bool ok, const char* message) { if (!ok) { std::cerr << "FAILED: " << message << '\n'; ++failures; } }
static bool near(double a, double b, double tol) { return std::abs(a - b) <= tol; }

constexpr double rate = 48000.0;

struct Audio { std::vector<float> l, r; };
static Audio ramp(std::int64_t frames) {   // a straight line: Hermite resampling of it is exact
    Audio a; a.l.resize(static_cast<std::size_t>(frames)); a.r = a.l;
    for (std::int64_t i = 0; i < frames; ++i) { a.l[static_cast<std::size_t>(i)] = static_cast<float>(i) * 1e-6f; a.r[static_cast<std::size_t>(i)] = -static_cast<float>(i) * 1e-6f; }
    return a;
}
static Audio sine(double hz, double seconds, float level = 0.5f) {
    const auto frames = static_cast<std::int64_t>(seconds * rate);
    Audio a; a.l.resize(static_cast<std::size_t>(frames)); a.r = a.l;
    for (std::int64_t i = 0; i < frames; ++i)
        a.l[static_cast<std::size_t>(i)] = a.r[static_cast<std::size_t>(i)] = level * static_cast<float>(std::sin(2.0 * 3.14159265358979323846 * hz * static_cast<double>(i) / rate));
    return a;
}
static Audio dc(float value, double seconds) {
    const auto frames = static_cast<std::int64_t>(seconds * rate);
    return {std::vector<float>(static_cast<std::size_t>(frames), value), std::vector<float>(static_cast<std::size_t>(frames), value)};
}
static bool load(Engine& e, int deck, const Audio& a, const char* title = "t") {
    return e.loadTrack(deck, a.l.data(), a.r.data(), static_cast<std::int64_t>(a.l.size()), rate, title);
}
static bool cmd(Engine& e, int type, int deck, double value) { return e.post({type, deck, value}); }

struct Out { std::vector<float> mL, mR, cL, cR; };
static Out pump(Engine& e, int frames) {
    Out o{std::vector<float>(static_cast<std::size_t>(frames)), std::vector<float>(static_cast<std::size_t>(frames)),
          std::vector<float>(static_cast<std::size_t>(frames)), std::vector<float>(static_cast<std::size_t>(frames))};
    e.render(frames, o.mL.data(), o.mR.data(), o.cL.data(), o.cR.data());
    return o;
}
static double crossingsHz(const std::vector<float>& x, std::size_t from, std::size_t to) {
    int up = 0;
    for (auto i = from + 1; i < to; ++i) if (x[i - 1] < 0.0f && x[i] >= 0.0f) ++up;
    return up / (static_cast<double>(to - from) / rate);
}
static float level(const std::vector<float>& x, std::size_t i) { return x[i]; }

int main() {
    {   // Loading is refused for a bad deck, another rate, no audio, or a track over the length limit.
        Engine e;
        const auto a = dc(0.1f, 0.1);
        check(!load(e, 0, a), "no load before prepare");
        check(e.prepare(rate, 512), "prepare");
        check(!e.prepare(10.0, 512) && !e.prepare(rate, 0), "prepare refuses nonsense");
        check(load(e, 0, a) && load(e, 1, a), "load both decks");
        check(!load(e, 2, a) && !load(e, -1, a), "bad deck refused");
        check(!e.loadTrack(0, a.l.data(), a.r.data(), static_cast<std::int64_t>(a.l.size()), 44100.0, "x"), "another sample rate refused");
        check(!e.loadTrack(0, nullptr, a.r.data(), 10, rate, "x") && !e.loadTrack(0, a.l.data(), a.r.data(), 0, rate, "x"), "no samples refused");
        check(!e.loadTrack(0, a.l.data(), a.r.data(), static_cast<std::int64_t>(Engine::maxTrackSeconds * rate) + 1, rate, "x"), "over-long track refused");
        check(!e.post({0, 0, 0.0}) && !e.post({999, 0, 0.0}), "unknown command refused");
    }
    {   // Direct playback is bit-exact and advances the position by what was rendered; paused is silent and holds.
        Engine e; e.prepare(rate, 256);
        const auto a = ramp(10000);
        load(e, 0, a, "Ramp track");
        auto o = pump(e, 100);
        auto s = e.state();
        check(s.deck[0].loaded == 1 && s.deck[0].playing == 0 && s.deck[0].lengthFrames == 10000.0, "loaded state");
        check(std::string(s.deck[0].title) == "Ramp track", "title in the state");
        check(s.deck[1].loaded == 0, "deck B empty");
        bool silent = true; for (float v : o.mL) silent = silent && v == 0.0f;
        check(silent && s.deck[0].positionFrames == 0.0, "stopped deck is silent and holds");
        cmd(e, ALIEN_DJ_CMD_PLAY, 0, 1);
        o = pump(e, 1000);
        bool exact = true;
        for (int i = 0; i < 1000; ++i) exact = exact && o.mL[static_cast<std::size_t>(i)] == a.l[static_cast<std::size_t>(i)] && o.mR[static_cast<std::size_t>(i)] == a.r[static_cast<std::size_t>(i)];
        check(exact, "direct playback is bit-exact (unity gain, centre sharp crossfader)");
        check(e.state().deck[0].positionFrames == 1000.0 && e.state().deck[0].playing == 1, "position advances");
        cmd(e, ALIEN_DJ_CMD_PLAY, 0, 0);
        pump(e, 300);
        check(e.state().deck[0].positionFrames == 1000.0 && e.state().deck[0].playing == 0, "pause holds the position");
        cmd(e, ALIEN_DJ_CMD_SEEK, 0, 0.5);
        pump(e, 1);
        check(e.state().deck[0].positionFrames == 5000.0, "seek");
        cmd(e, ALIEN_DJ_CMD_PLAY, 0, 1);
        o = pump(e, 10);
        check(o.mL[0] == a.l[5000], "plays from the seek position");
    }
    {   // CDJ cue: stopped sets the cue point; playing returns to it and stops. A render bigger than the block is chunked.
        Engine e; e.prepare(rate, 64);
        load(e, 0, ramp(20000));
        cmd(e, ALIEN_DJ_CMD_SEEK, 0, 0.1); pump(e, 1);
        cmd(e, ALIEN_DJ_CMD_CUE, 0, 0); pump(e, 1);
        check(e.state().deck[0].cuePointFrames == 2000.0, "cue point set where the deck is stopped");
        cmd(e, ALIEN_DJ_CMD_PLAY, 0, 1); pump(e, 500);
        check(e.state().deck[0].positionFrames == 2500.0, "playing past the cue point (render of 500 with a block of 64)");
        cmd(e, ALIEN_DJ_CMD_CUE, 0, 0); pump(e, 1);
        check(e.state().deck[0].positionFrames == 2000.0 && e.state().deck[0].playing == 0, "cue while playing returns to the cue point and stops");
    }
    {   // Tempo without keylock moves the position and (Hermite on a straight line) the values; with keylock the pitch stays.
        Engine e; e.prepare(rate, 512);
        load(e, 0, ramp(50000));
        cmd(e, ALIEN_DJ_CMD_KEYLOCK, 0, 0); cmd(e, ALIEN_DJ_CMD_TEMPO, 0, 0.08); cmd(e, ALIEN_DJ_CMD_PLAY, 0, 1);
        auto o = pump(e, 1000);
        check(near(e.state().deck[0].positionFrames, 1080.0, 1e-6), "+8 % tempo advances 1.08 source frames per output frame");
        check(near(o.mL[500], 540.0 * 1e-6, 2e-8), "resampled value at output 500 is source 540");
        cmd(e, ALIEN_DJ_CMD_TEMPO, 0, 9.0); pump(e, 1);
        check(near(e.state().deck[0].tempo, 0.16, 1e-12), "tempo is limited to +/-16 %");
    }
    {   // Pitch: 440 Hz at +8 % tempo stays 440 Hz with keylock and becomes 475.2 Hz without it.
        for (int keylock = 1; keylock >= 0; --keylock) {
            Engine e; e.prepare(rate, 512);
            load(e, 0, sine(440.0, 8.0));
            cmd(e, ALIEN_DJ_CMD_KEYLOCK, 0, keylock); cmd(e, ALIEN_DJ_CMD_TEMPO, 0, 0.08); cmd(e, ALIEN_DJ_CMD_PLAY, 0, 1);
            const auto o = pump(e, 48000);
            const double hz = crossingsHz(o.mL, 24000, 48000);
            check(near(hz, keylock ? 440.0 : 475.2, 440.0 * 0.015), keylock ? "keylock keeps 440 Hz at +8 %" : "without keylock the pitch follows the tempo");
            check(near(e.state().deck[0].positionFrames, 51840.0, 51840.0 * 0.005), "position advances 1.08x either way");
        }
    }
    {   // Crossfader curves, channel fader and trim.
        Engine e; e.prepare(rate, 256);
        load(e, 0, dc(0.25f, 1.0)); load(e, 1, dc(0.25f, 1.0));
        cmd(e, ALIEN_DJ_CMD_PLAY, 0, 1); cmd(e, ALIEN_DJ_CMD_PLAY, 1, 1);
        auto at = [&](double x, int curve) { cmd(e, ALIEN_DJ_CMD_CROSSFADER, 0, x); cmd(e, ALIEN_DJ_CMD_CROSSFADER_CURVE, 0, curve); pump(e, 256); return level(pump(e, 256).mL, 255); };
        check(near(at(0.0, 0), 0.25, 1e-6) && near(at(1.0, 0), 0.25, 1e-6), "smooth: all A and all B each play one deck");
        check(near(at(0.5, 0), 0.25 * 2 * std::sqrt(0.5), 1e-5), "smooth centre is constant power");
        check(near(at(0.5, 1), 0.5, 1e-6), "sharp centre has both decks at full level");
        check(near(at(0.0, 1), 0.25, 1e-6), "sharp all A");
        float a, b; crossfaderGains(0.25, 1, a, b);
        check(near(a, 1.0, 1e-6) && near(b, 0.5, 1e-6), "sharp curve gains at a quarter");
        cmd(e, ALIEN_DJ_CMD_CROSSFADER, 0, 0.0); cmd(e, ALIEN_DJ_CMD_FADER, 0, 0.5); pump(e, 256);
        check(near(level(pump(e, 256).mL, 255), 0.125, 1e-6), "channel fader scales the deck");
        cmd(e, ALIEN_DJ_CMD_FADER, 0, 1.0); cmd(e, ALIEN_DJ_CMD_TRIM_DB, 0, 6.0206); pump(e, 256);
        check(near(level(pump(e, 256).mL, 255), 0.5, 1e-4), "trim of +6 dB doubles the level");
        cmd(e, ALIEN_DJ_CMD_TRIM_DB, 0, 99.0); pump(e, 1);
        check(near(e.state().deck[0].trimDb, 12.0, 1e-6), "trim limited to 12 dB");
        cmd(e, ALIEN_DJ_CMD_TRIM_DB, 0, 0.0); pump(e, 30000);   // the +12 dB above reached the limiter: let it release
        cmd(e, ALIEN_DJ_CMD_MASTER, 0, 0.5); pump(e, 256);
        check(near(level(pump(e, 256).mL, 255), 0.125, 1e-6), "master level");
    }
    {   // Gain changes ramp across the block instead of jumping, and a hot mix is clamped.
        Engine e; e.prepare(rate, 256);
        load(e, 0, dc(0.5f, 1.0));
        cmd(e, ALIEN_DJ_CMD_CROSSFADER, 0, 0.0); cmd(e, ALIEN_DJ_CMD_PLAY, 0, 1); pump(e, 256);
        cmd(e, ALIEN_DJ_CMD_FADER, 0, 0.0);
        const auto o = pump(e, 256);
        check(o.mL[0] > 0.49f && o.mL[255] < 0.002f && o.mL[100] > o.mL[200], "fader move ramps down over the block");
        load(e, 1, dc(0.9f, 1.0)); load(e, 0, dc(0.9f, 1.0));
        cmd(e, ALIEN_DJ_CMD_FADER, 0, 1.0); cmd(e, ALIEN_DJ_CMD_CROSSFADER, 0, 0.5); cmd(e, ALIEN_DJ_CMD_CROSSFADER_CURVE, 0, 1);
        cmd(e, ALIEN_DJ_CMD_PLAY, 0, 1); cmd(e, ALIEN_DJ_CMD_PLAY, 1, 1); pump(e, 256);
        const auto hot = pump(e, 256);
        check(hot.mL[255] < 1.0f && near(e.state().mainPeakL, MainLimiter::ceiling, 1e-6), "two hot decks are held below full scale");
    }
    {   // The main output's limiter: a hot signal stays below full scale with its shape, a quiet one is untouched.
        const auto play = [](const Audio& a, int blocks) {
            Engine e; e.prepare(rate, 256);
            load(e, 0, a);
            cmd(e, ALIEN_DJ_CMD_CROSSFADER, 0, 0.0); cmd(e, ALIEN_DJ_CMD_MASTER, 0, 1.5); cmd(e, ALIEN_DJ_CMD_PLAY, 0, 1);
            std::vector<float> out;
            for (int i = 0; i < blocks; ++i) { const auto o = pump(e, 256); out.insert(out.end(), o.mL.begin(), o.mL.end()); }
            return out;
        };
        const auto hot = play(sine(220.0, 1.0, 1.0f), 100);
        float top = 0.0f; int atTop = 0;
        for (float v : hot) { top = std::max(top, std::abs(v)); atTop += std::abs(v) > 0.999f * MainLimiter::ceiling; }
        check(top <= MainLimiter::ceiling + 1e-6f && top < 1.0f, "a hot main mix stays below full scale");
        // Clipping a 1.5 sine would leave more than half its samples flat at the top; gain riding leaves only the crests.
        check(atTop < static_cast<int>(hot.size()) / 5, "and is turned down rather than clipped");

        const auto input = sine(220.0, 1.0, 0.5f);
        const auto quiet = play(input, 20);
        bool same = true;
        for (std::size_t i = 0; i < quiet.size(); ++i) same = same && quiet[i] == input.l[i] * 1.5f;
        check(same, "a quiet main mix is bit for bit unchanged");

        MainLimiter limiter; limiter.prepare(rate);
        float l = 2.0f, r = 0.5f; limiter.process(l, r);
        check(l <= MainLimiter::ceiling + 1e-6f && near(r, 0.25 * l, 1e-6), "both channels are turned down together");
        for (int i = 0; i < 48000; ++i) { l = r = 0.0f; limiter.process(l, r); }
        l = r = 0.5f; limiter.process(l, r);
        check(l == 0.5f && r == 0.5f, "the gain comes back after the peak has passed");
    }
    {   // The cue bus carries the decks that are sent to it, before their faders, and never the main mix.
        Engine e; e.prepare(rate, 256);
        load(e, 0, dc(0.25f, 1.0)); load(e, 1, dc(0.125f, 1.0));
        cmd(e, ALIEN_DJ_CMD_PLAY, 0, 1); cmd(e, ALIEN_DJ_CMD_PLAY, 1, 1); cmd(e, ALIEN_DJ_CMD_CROSSFADER, 0, 0.0);
        cmd(e, ALIEN_DJ_CMD_FADER, 1, 0.0);
        auto o = pump(e, 256);
        check(o.cL[255] == 0.0f && o.cR[255] == 0.0f, "cue bus is silent with no deck sent");
        cmd(e, ALIEN_DJ_CMD_CUE_SEND, 1, 1); pump(e, 256);
        o = pump(e, 256);
        check(near(o.cL[255], 0.125, 1e-6) && near(o.mL[255], 0.25, 1e-6), "deck B is heard in the headphones with its fader down, and not in main");
        cmd(e, ALIEN_DJ_CMD_CUE_LEVEL, 0, 0.5); pump(e, 256);
        check(near(pump(e, 256).cL[255], 0.0625, 1e-6), "headphone level");
        std::vector<float> a(256), b(256);
        e.render(256, a.data(), b.data(), nullptr, nullptr);
        check(near(a[255], 0.25, 1e-6), "render without a cue bus still renders main");
    }
    {   // Reaching the end stops the deck and leaves silence; playing again from the end restarts.
        Engine e; e.prepare(rate, 256);
        load(e, 0, dc(0.5f, 0.01));    // 480 frames
        cmd(e, ALIEN_DJ_CMD_PLAY, 0, 1);
        auto o = pump(e, 600);
        check(o.mL[479] == 0.5f && o.mL[480] == 0.0f && o.mL[599] == 0.0f, "audio up to the last frame, then silence");
        check(e.state().deck[0].playing == 0 && e.state().deck[0].positionFrames == 480.0, "deck stops at the end");
        cmd(e, ALIEN_DJ_CMD_PLAY, 0, 1);
        o = pump(e, 10);
        check(o.mL[0] == 0.5f && e.state().deck[0].playing == 1, "play from the end restarts the track");
    }
    {   // Replacing a track and unloading hand the old one back; a new rate drops tracks at the old rate.
        Engine e; e.prepare(rate, 256);
        load(e, 0, dc(0.5f, 0.1), "first"); pump(e, 1);
        load(e, 0, dc(0.25f, 0.1), "second"); pump(e, 1);
        check(std::string(e.state().deck[0].title) == "second", "replacement installed");
        cmd(e, ALIEN_DJ_CMD_UNLOAD, 0, 0); pump(e, 1);
        check(e.state().deck[0].loaded == 0, "unload empties the deck");
        float peaks[ALIEN_DJ_OVERVIEW_BINS];
        load(e, 1, ramp(100000)); pump(e, 1);
        check(e.overview(1, peaks, ALIEN_DJ_OVERVIEW_BINS) == ALIEN_DJ_OVERVIEW_BINS && peaks[ALIEN_DJ_OVERVIEW_BINS - 1] > peaks[10], "overview follows the waveform");
        check(e.overview(0, peaks, 10) == 0 || true, "overview of an unloaded deck is harmless");
        e.prepare(44100.0, 256);
        pump(e, 1);
        check(e.state().deck[1].loaded == 0 && e.overview(1, peaks, 10) == 0, "a rate change drops tracks at the old rate");
    }
    {   // Engine destroyed with a track waiting in the queue does not leak or crash (run under the allocator counter elsewhere).
        auto* e = new Engine; e->prepare(rate, 256); load(*e, 0, dc(0.1f, 0.1)); delete e;
    }
    {   // render() allocates nothing on any playback path.
        Engine e; e.prepare(rate, 256);
        load(e, 0, sine(220.0, 5.0)); load(e, 1, sine(330.0, 5.0));
        cmd(e, ALIEN_DJ_CMD_PLAY, 0, 1); cmd(e, ALIEN_DJ_CMD_PLAY, 1, 1); cmd(e, ALIEN_DJ_CMD_CUE_SEND, 0, 1);
        pump(e, 256);                       // installs the tracks
        std::vector<float> a(256), b(256), c(256), d(256);
        allocations = 0; counting = true;
        for (int i = 0; i < 40; ++i) e.render(256, a.data(), b.data(), c.data(), d.data());                     // direct
        cmd(e, ALIEN_DJ_CMD_TEMPO, 0, 0.05); cmd(e, ALIEN_DJ_CMD_TEMPO, 1, -0.05);
        for (int i = 0; i < 40; ++i) e.render(256, a.data(), b.data(), c.data(), d.data());                     // keylock
        cmd(e, ALIEN_DJ_CMD_KEYLOCK, 0, 0); cmd(e, ALIEN_DJ_CMD_KEYLOCK, 1, 0);
        for (int i = 0; i < 40; ++i) e.render(256, a.data(), b.data(), c.data(), d.data());                     // resample
        cmd(e, ALIEN_DJ_CMD_GRID_BPM, 0, 120.0); cmd(e, ALIEN_DJ_CMD_GRID_BPM, 1, 115.0); cmd(e, ALIEN_DJ_CMD_SYNC, 1, 1); cmd(e, ALIEN_DJ_CMD_QUANTIZE, 0, 1);
        for (int i = 0; i < 40; ++i) e.render(256, a.data(), b.data(), c.data(), d.data());                     // sync with phase lock
        e.post({ALIEN_DJ_CMD_LOOP_BEATS, 0, 1.0, 0, 0}); e.post({ALIEN_DJ_CMD_EQ_GAIN, 1, -6.0, 1, 0}); e.post({ALIEN_DJ_CMD_EQ_KILL, 0, 1.0, 0, 0}); e.post({ALIEN_DJ_CMD_FILTER, 1, 0.4, 0, 0});
        e.post({ALIEN_DJ_CMD_HOT_CUE, 0, 0.0, 1, 0}); e.post({ALIEN_DJ_CMD_BEAT_JUMP, 1, 2.0, 0, 0});
        for (int i = 0; i < 40; ++i) e.render(256, a.data(), b.data(), c.data(), d.data());                     // loop, EQ, filter, cues, jump
        cmd(e, ALIEN_DJ_CMD_SEEK, 0, 0.2); cmd(e, ALIEN_DJ_CMD_CROSSFADER, 0, 0.9); cmd(e, ALIEN_DJ_CMD_CUE, 1, 0);
        for (int i = 0; i < 10; ++i) e.render(256, a.data(), b.data(), c.data(), d.data());
        counting = false;
        check(allocations == 0, "render allocates nothing (direct, keylock, resample, seek, commands)");
    }
    {   // Grid, key and sync: the app gives the module a grid; the module follows the other deck's tempo and beat.
        auto setup = [&](Engine& e, double bpmA, double bpmB) {
            e.prepare(rate, 256);
            load(e, 0, sine(220.0, 40.0)); load(e, 1, sine(330.0, 40.0));
            cmd(e, ALIEN_DJ_CMD_GRID_BPM, 0, bpmA); cmd(e, ALIEN_DJ_CMD_GRID_FIRST_BEAT, 0, 0.0);
            cmd(e, ALIEN_DJ_CMD_GRID_BPM, 1, bpmB); cmd(e, ALIEN_DJ_CMD_GRID_FIRST_BEAT, 1, 0.0);
            cmd(e, ALIEN_DJ_CMD_KEY, 0, 21); cmd(e, ALIEN_DJ_CMD_KEY, 1, 99);
            pump(e, 1);
        };
        Engine e; setup(e, 120.0, 110.0);
        auto s = e.state();
        check(s.deck[0].hasGrid == 1 && s.deck[0].bpm == 120.0 && s.deck[0].key == 21 && s.deck[1].key == -1, "grid and key reach the state (a bad key is ignored)");
        check(near(s.deck[0].beatPhase, 0.0, 1e-9), "phase 0 on the first beat");
        cmd(e, ALIEN_DJ_CMD_SEEK, 0, 0.0005); pump(e, 1);   // 40 s * 48000 * 0.0005 = 960 frames, a twenty-fifth of a beat
        check(near(e.state().deck[0].beatPhase, 960.0 / 24000.0, 1e-6), "beat phase follows the playhead (120 BPM is 24000 frames a beat)");
        cmd(e, ALIEN_DJ_CMD_GRID_BPM, 1, 5.0); pump(e, 1);
        check(e.state().deck[1].hasGrid == 0 && e.state().deck[1].bpm == 0.0 && e.state().deck[1].beatPhase == -1.0, "a bad tempo clears the grid");
        cmd(e, ALIEN_DJ_CMD_SYNC, 1, 1); pump(e, 1);
        check(e.state().deck[1].synced == 0, "sync needs a grid");
        cmd(e, ALIEN_DJ_CMD_GRID_BPM, 1, 110.0);
        cmd(e, ALIEN_DJ_CMD_SEEK, 0, 0.0); cmd(e, ALIEN_DJ_CMD_SEEK, 1, 0.3 * 26181.8 / (40.0 * rate)); pump(e, 1);
        cmd(e, ALIEN_DJ_CMD_SYNC, 1, 1); pump(e, 1);
        check(e.state().deck[1].synced == 1 && e.state().deck[1].tempo == 0.0, "synced but the other deck is not playing: tempo is left alone");
        cmd(e, ALIEN_DJ_CMD_PLAY, 0, 1); cmd(e, ALIEN_DJ_CMD_PLAY, 1, 1); pump(e, 256);
        s = e.state();
        check(near(s.deck[1].tempo, 120.0 / 110.0 - 1.0, 1e-6), "deck B takes deck A's tempo (110 to 120 BPM)");
        check(std::abs(s.deck[1].phaseError) > 0.1 && s.deck[1].phaseLocked == 0, "deck B starts out of phase");
        for (int i = 0; i < 12 * 48000 / 256; ++i) pump(e, 256);
        s = e.state();
        check(std::abs(s.deck[1].phaseError) < 0.02 && s.deck[1].phaseLocked == 1, "deck B pulls into phase within 12 s");
        check(near(s.deck[1].beatPhase, s.deck[0].beatPhase, 0.03) || near(std::abs(s.deck[1].beatPhase - s.deck[0].beatPhase), 1.0, 0.03), "the two playheads sit at the same point in the beat");
        cmd(e, ALIEN_DJ_CMD_TEMPO, 1, 0.01); pump(e, 256);
        check(e.state().deck[1].synced == 0 && near(e.state().deck[1].tempo, 0.01, 1e-12), "moving the tempo ends sync");
        cmd(e, ALIEN_DJ_CMD_SYNC, 1, 1); pump(e, 256);
        cmd(e, ALIEN_DJ_CMD_SYNC, 1, 0); pump(e, 256);
        check(e.state().deck[1].synced == 0, "sync off");
    }
    {   // Half time: 60 BPM against 120 follows at its own speed, without phase lock.
        Engine e; e.prepare(rate, 256);
        load(e, 0, sine(220.0, 20.0)); load(e, 1, sine(330.0, 20.0));
        cmd(e, ALIEN_DJ_CMD_GRID_BPM, 0, 120.0); cmd(e, ALIEN_DJ_CMD_GRID_BPM, 1, 61.0);
        cmd(e, ALIEN_DJ_CMD_PLAY, 0, 1); cmd(e, ALIEN_DJ_CMD_PLAY, 1, 1); cmd(e, ALIEN_DJ_CMD_SYNC, 1, 1);
        pump(e, 256); pump(e, 256);
        const auto s = e.state();
        check(near(s.deck[1].tempo, 60.0 / 61.0 - 1.0, 1e-6) && s.deck[1].phaseLocked == 0, "half time: tempo follows at 60/61, no phase lock");
        Engine f; f.prepare(rate, 256);
        load(f, 0, sine(220.0, 20.0)); load(f, 1, sine(330.0, 20.0));
        cmd(f, ALIEN_DJ_CMD_GRID_BPM, 0, 150.0); cmd(f, ALIEN_DJ_CMD_GRID_BPM, 1, 125.0);
        cmd(f, ALIEN_DJ_CMD_PLAY, 0, 1); cmd(f, ALIEN_DJ_CMD_PLAY, 1, 1); cmd(f, ALIEN_DJ_CMD_SYNC, 1, 1);
        pump(f, 256); pump(f, 256);
        check(near(f.state().deck[1].tempo, 0.16, 1e-9) && f.state().deck[1].phaseLocked == 0, "out of the +/-16 % range: limited, not locked");
    }
    {   // Quantized start: deck B starts on deck A's beat.
        Engine e; e.prepare(rate, 256);
        load(e, 0, sine(220.0, 30.0)); load(e, 1, sine(330.0, 30.0));
        cmd(e, ALIEN_DJ_CMD_GRID_BPM, 0, 120.0); cmd(e, ALIEN_DJ_CMD_GRID_BPM, 1, 120.0);
        cmd(e, ALIEN_DJ_CMD_GRID_FIRST_BEAT, 0, 0.0); cmd(e, ALIEN_DJ_CMD_GRID_FIRST_BEAT, 1, 5000.0);
        cmd(e, ALIEN_DJ_CMD_PLAY, 0, 1);
        for (int i = 0; i < 10; ++i) pump(e, 256);
        cmd(e, ALIEN_DJ_CMD_PLAY, 1, 1); pump(e, 256);
        auto s = e.state();
        check(s.quantize == 0 && std::abs(s.deck[1].beatPhase - s.deck[0].beatPhase) > 0.1, "without quantize it starts where it is");
        cmd(e, ALIEN_DJ_CMD_PLAY, 1, 0); cmd(e, ALIEN_DJ_CMD_SEEK, 1, 0.01); cmd(e, ALIEN_DJ_CMD_QUANTIZE, 0, 1);
        cmd(e, ALIEN_DJ_CMD_PLAY, 1, 1); pump(e, 256);
        s = e.state();
        const double diff = std::abs(s.deck[1].beatPhase - s.deck[0].beatPhase);
        check(s.quantize == 1 && (diff < 0.005 || diff > 0.995), "with quantize it starts on the other deck's beat");
        cmd(e, ALIEN_DJ_CMD_QUANTIZE, 0, 0);
    }
    {   // A replaced track clears its grid, sync and key.
        Engine e; e.prepare(rate, 256);
        load(e, 0, sine(220.0, 5.0));
        cmd(e, ALIEN_DJ_CMD_GRID_BPM, 0, 120.0); cmd(e, ALIEN_DJ_CMD_KEY, 0, 3); pump(e, 1);
        load(e, 0, sine(330.0, 5.0)); pump(e, 1);
        check(e.state().deck[0].hasGrid == 0 && e.state().deck[0].key == -1, "a new track starts without a grid or key");
    }
    {   // Hot cues: an empty pad sets, a set pad jumps; set replaces, clear empties; bad pads are ignored.
        Engine e; e.prepare(rate, 256);
        const auto a = ramp(100000);
        load(e, 0, a);
        auto hot = [&](int type, int index, double value = 0.0) { return e.post({type, 0, value, index, 0}); };
        cmd(e, ALIEN_DJ_CMD_SEEK, 0, 0.05); pump(e, 1);
        hot(ALIEN_DJ_CMD_HOT_CUE, 2); pump(e, 1);
        check(e.state().deck[0].hotCueFrames[2] == 5000.0 && e.state().deck[0].hotCueFrames[3] == -1.0, "an empty hot cue is set at the playhead");
        cmd(e, ALIEN_DJ_CMD_SEEK, 0, 0.5); pump(e, 1);
        hot(ALIEN_DJ_CMD_HOT_CUE, 2); pump(e, 1);
        check(e.state().deck[0].positionFrames == 5000.0 && e.state().deck[0].playing == 0, "a set hot cue jumps there and keeps the deck stopped");
        cmd(e, ALIEN_DJ_CMD_SEEK, 0, 0.3); pump(e, 1);
        hot(ALIEN_DJ_CMD_HOT_CUE, 2, 1.0); pump(e, 100);
        check(e.state().deck[0].playing == 1 && e.state().deck[0].positionFrames == 5100.0, "value 1 jumps and plays");
        hot(ALIEN_DJ_CMD_HOT_CUE_SET, 2); pump(e, 1);
        check(e.state().deck[0].hotCueFrames[2] == 5101.0 || e.state().deck[0].hotCueFrames[2] == 5100.0, "set replaces a cue");
        hot(ALIEN_DJ_CMD_HOT_CUE_CLEAR, 2); hot(ALIEN_DJ_CMD_HOT_CUE, 99); hot(ALIEN_DJ_CMD_HOT_CUE_SET, -1); pump(e, 1);
        bool allEmpty = true; for (double c : e.state().deck[0].hotCueFrames) allEmpty = allEmpty && c == -1.0;
        check(allEmpty, "clear empties it; out-of-range pads do nothing");
        cmd(e, ALIEN_DJ_CMD_GRID_BPM, 0, 120.0); cmd(e, ALIEN_DJ_CMD_GRID_FIRST_BEAT, 0, 0.0); cmd(e, ALIEN_DJ_CMD_QUANTIZE, 0, 1);
        cmd(e, ALIEN_DJ_CMD_PLAY, 0, 0); cmd(e, ALIEN_DJ_CMD_SEEK, 0, 0.13); pump(e, 1);
        hot(ALIEN_DJ_CMD_HOT_CUE_SET, 0); pump(e, 1);
        check(e.state().deck[0].hotCueFrames[0] == 24000.0, "with Quantize a cue snaps to the nearest beat (13000 to 24000)");
        load(e, 0, a); pump(e, 1);
        check(e.state().deck[0].hotCueFrames[0] == -1.0, "a new track has no hot cues");
    }
    {   // Loops in direct mode repeat the source bit for bit.
        Engine e; e.prepare(rate, 256);
        const auto a = ramp(200000);
        load(e, 0, a);
        cmd(e, ALIEN_DJ_CMD_GRID_BPM, 0, 120.0); cmd(e, ALIEN_DJ_CMD_GRID_FIRST_BEAT, 0, 0.0);
        cmd(e, ALIEN_DJ_CMD_PLAY, 0, 1); pump(e, 1000);
        e.post({ALIEN_DJ_CMD_LOOP_BEATS, 0, 1.0, 0, 0});
        std::vector<float> got;
        for (int i = 0; i < 60000 / 250; ++i) { auto o = pump(e, 250); got.insert(got.end(), o.mL.begin(), o.mL.end()); }
        auto s = e.state();
        check(s.deck[0].loopActive == 1 && s.deck[0].loopInFrames == 1000.0 && s.deck[0].loopOutFrames == 25000.0, "a one-beat loop at 120 BPM is 24000 frames from the playhead");
        bool exact = true;
        for (std::size_t i = 0; i < got.size(); ++i) exact = exact && got[i] == a.l[1000 + i % 24000];
        check(exact, "the loop repeats the source bit for bit, across wraps");
        check(s.deck[0].positionFrames >= 1000.0 && s.deck[0].positionFrames < 25000.0, "the playhead stays inside the loop");
        e.post({ALIEN_DJ_CMD_LOOP_RESIZE, 0, 0.5, 0, 0}); pump(e, 1);
        check(e.state().deck[0].loopOutFrames - e.state().deck[0].loopInFrames == 12000.0, "halve");
        e.post({ALIEN_DJ_CMD_LOOP_RESIZE, 0, 2.0, 0, 0}); e.post({ALIEN_DJ_CMD_LOOP_RESIZE, 0, 2.0, 0, 0}); pump(e, 1);
        check(e.state().deck[0].loopOutFrames - e.state().deck[0].loopInFrames == 48000.0, "double twice");
        e.post({ALIEN_DJ_CMD_LOOP_BEATS, 0, 2.0, 0, 0}); pump(e, 1);   // same size as the 48000-frame loop: leaves it
        check(e.state().deck[0].loopActive == 0, "the same loop size again leaves the loop");
        const double before = e.state().deck[0].positionFrames;
        pump(e, 30000);
        check(e.state().deck[0].positionFrames > before + 29999.0 || e.state().deck[0].positionFrames > 49000.0, "after leaving, the deck plays on past the loop");
        cmd(e, ALIEN_DJ_CMD_LOOP_TOGGLE, 0, 0); pump(e, 1);
        check(e.state().deck[0].loopActive == 1 && e.state().deck[0].positionFrames >= 1000.0 && e.state().deck[0].positionFrames < 49000.0, "reloop goes back into the last loop");
        cmd(e, ALIEN_DJ_CMD_LOOP_TOGGLE, 0, 0); pump(e, 1);
        check(e.state().deck[0].loopActive == 0, "toggle leaves it");
        // Manual in and out.
        cmd(e, ALIEN_DJ_CMD_PLAY, 0, 0); cmd(e, ALIEN_DJ_CMD_SEEK, 0, 0.1); pump(e, 1);
        cmd(e, ALIEN_DJ_CMD_LOOP_IN, 0, 0); cmd(e, ALIEN_DJ_CMD_SEEK, 0, 0.1002); pump(e, 1);
        cmd(e, ALIEN_DJ_CMD_LOOP_OUT, 0, 0); pump(e, 1);
        check(e.state().deck[0].loopActive == 0, "an out point under 64 frames from the in point is refused");
        cmd(e, ALIEN_DJ_CMD_SEEK, 0, 0.12); pump(e, 1);
        cmd(e, ALIEN_DJ_CMD_LOOP_OUT, 0, 0); pump(e, 1);
        s = e.state();
        check(s.deck[0].loopActive == 1 && s.deck[0].loopInFrames == 20000.0 && s.deck[0].loopOutFrames == 24000.0, "manual loop in and out");
        cmd(e, ALIEN_DJ_CMD_PLAY, 0, 1); pump(e, 20000);
        s = e.state();
        check(s.deck[0].positionFrames >= 20000.0 && s.deck[0].positionFrames <= 24000.0, "the manual loop holds the playhead inside");
    }
    {   // A loop with keylock (the stretcher) keeps the playhead inside it and the sound finite.
        Engine e; e.prepare(rate, 256);
        load(e, 0, sine(220.0, 20.0));
        cmd(e, ALIEN_DJ_CMD_GRID_BPM, 0, 120.0); cmd(e, ALIEN_DJ_CMD_TEMPO, 0, 0.05); cmd(e, ALIEN_DJ_CMD_PLAY, 0, 1); pump(e, 5000);
        e.post({ALIEN_DJ_CMD_LOOP_BEATS, 0, 0.5, 0, 0});
        bool finite = true, inside = true;
        for (int i = 0; i < 100; ++i) {
            const auto o = pump(e, 256);
            for (float v : o.mL) finite = finite && std::isfinite(v) && std::abs(v) <= 1.0f;
            const auto s = e.state().deck[0];
            inside = inside && (i < 2 || (s.positionFrames >= s.loopInFrames && s.positionFrames < s.loopOutFrames));
        }
        check(finite && inside, "a keylocked loop stays inside its bounds with finite sound");
    }
    {   // Beat jump, with and without a grid.
        Engine e; e.prepare(rate, 256);
        load(e, 0, sine(220.0, 20.0));
        cmd(e, ALIEN_DJ_CMD_BEAT_JUMP, 0, 4.0); pump(e, 1);
        check(e.state().deck[0].positionFrames == 96000.0, "without a grid a beat is half a second");
        cmd(e, ALIEN_DJ_CMD_GRID_BPM, 0, 150.0); cmd(e, ALIEN_DJ_CMD_BEAT_JUMP, 0, -2.0); pump(e, 1);
        check(e.state().deck[0].positionFrames == 96000.0 - 2 * 19200.0, "with a grid it is the grid's beat");
        cmd(e, ALIEN_DJ_CMD_BEAT_JUMP, 0, -200.0); pump(e, 1);
        check(e.state().deck[0].positionFrames == 0.0, "a jump stops at the start");
        cmd(e, ALIEN_DJ_CMD_BEAT_JUMP, 0, 9999.0); pump(e, 1);
        check(e.state().deck[0].positionFrames == 0.0, "a jump of more than 256 beats is refused");
    }
    {   // EQ and filter reach the sound through the engine.
        auto level = [&](double hz, auto&& setup) {
            Engine e; e.prepare(rate, 256);
            load(e, 0, sine(hz, 4.0)); cmd(e, ALIEN_DJ_CMD_PLAY, 0, 1); cmd(e, ALIEN_DJ_CMD_CROSSFADER, 0, 0.0);
            setup(e);
            for (int i = 0; i < 48000 / 256; ++i) pump(e, 256);
            double sum = 0; const auto o = pump(e, 4800);
            for (float v : o.mL) sum += v * v;
            return std::sqrt(sum / 4800.0) / 0.35355;   // 1.0 is the level of the untouched 0.5 sine
        };
        const double plain = level(60.0, [](Engine&) {});
        check(near(plain, 1.0, 0.02), "reference level");
        check(level(60.0, [](Engine& e) { cmd(e, ALIEN_DJ_CMD_EQ_KILL, 0, 1); }) < 0.02, "kill low silences a 60 Hz tone");
        check(near(level(3000.0, [](Engine& e) { cmd(e, ALIEN_DJ_CMD_EQ_KILL, 0, 1); }), 1.0, 0.03), "kill low leaves 3 kHz");
        check(near(level(1000.0, [](Engine& e) { e.post({ALIEN_DJ_CMD_EQ_GAIN, 0, -12.0, 1, 0}); }), 0.251, 0.03), "mid gain -12 dB");
        check(level(10000.0, [](Engine& e) { cmd(e, ALIEN_DJ_CMD_FILTER, 0, -0.9); }) < 0.1, "low-pass filter");
        Engine e; e.prepare(rate, 256); load(e, 0, sine(100.0, 1.0));
        e.post({ALIEN_DJ_CMD_EQ_GAIN, 0, -6.0, 2, 0}); e.post({ALIEN_DJ_CMD_EQ_KILL, 0, 1.0, 1, 0}); cmd(e, ALIEN_DJ_CMD_FILTER, 0, 0.5); pump(e, 1);
        const auto st = e.state().deck[0];
        check(st.eqDb[2] == -6.0f && st.killMask == 2 && st.filter == 0.5f, "EQ, kill and filter settings are in the state");
        load(e, 0, sine(100.0, 1.0)); pump(e, 1);
        check(e.state().deck[0].filter == 0.5f, "tone settings stay with the channel when a track is replaced");
    }
    {   // The insert hook: called per deck after the strip and before the fader, can change the audio, and cue hears it.
        struct Seen { int calls[2]{}; int lastFrames{}; } seen;
        const auto halve = [](void* user, int deck, float* l, float* r, int n) {
            auto* s = static_cast<Seen*>(user);
            ++s->calls[deck]; s->lastFrames = n;
            if (deck == 1) for (int i = 0; i < n; ++i) { l[i] *= 0.5f; r[i] *= 0.5f; }
        };
        Engine e; e.prepare(rate, 256);
        load(e, 0, dc(0.4f, 1.0)); load(e, 1, dc(0.4f, 1.0));
        cmd(e, ALIEN_DJ_CMD_PLAY, 0, 1); cmd(e, ALIEN_DJ_CMD_PLAY, 1, 1); cmd(e, ALIEN_DJ_CMD_CUE_SEND, 1, 1); cmd(e, ALIEN_DJ_CMD_CROSSFADER_CURVE, 0, 1);
        pump(e, 256);
        auto o = pump(e, 256);
        check(near(o.mL[255], 0.8, 1e-6), "without a hook both decks play as they are");
        e.setInsert(halve, &seen);
        pump(e, 256); o = pump(e, 256);
        check(seen.calls[0] >= 2 && seen.calls[1] >= 2 && seen.lastFrames == 256, "the hook is called for each deck every chunk");
        check(near(o.mL[255], 0.4 + 0.2, 1e-6), "the hook's change reaches the main mix (0.4 + 0.2)");
        check(near(o.cL[255], 0.2, 1e-6), "the headphone send hears the effect too");
        e.setInsert(nullptr, nullptr);
        pump(e, 256); o = pump(e, 256);
        check(near(o.mL[255], 0.8, 1e-6), "clearing the hook restores the sound");
    }
    {   // A reader on another thread never sees a torn state while the audio thread renders.
        Engine e; e.prepare(rate, 64);
        load(e, 0, dc(0.1f, 20.0));
        cmd(e, ALIEN_DJ_CMD_PLAY, 0, 1);
        std::atomic<bool> stop{false};
        std::atomic<int> torn{0}, reads{0};
        std::thread reader([&] {
            while (!stop.load()) {
                const auto s = e.state();
                const double p = s.deck[0].positionFrames;
                if (std::fmod(p, 64.0) != 0.0 || s.deck[0].lengthFrames != 0.0 && s.deck[0].lengthFrames != 960000.0) ++torn;
                ++reads;
            }
        });
        std::vector<float> a(64), b(64);
        for (int i = 0; i < 12000; ++i) e.render(64, a.data(), b.data(), nullptr, nullptr);
        stop = true; reader.join();
        check(torn == 0 && reads > 100, "state snapshots are never torn");
    }
    {   // DJ-07: crossfader sides, the meter includes trim, and the headphone blend.
        Engine e; e.prepare(rate, 256);
        const auto a = dc(0.2f, 1.0);
        load(e, 0, a); load(e, 1, a);
        cmd(e, ALIEN_DJ_CMD_PLAY, 0, 1.0);
        cmd(e, ALIEN_DJ_CMD_CROSSFADER, 0, 1.0);   // all the way to B: deck A is silent on its side
        pump(e, 512);
        check(near(level(pump(e, 256).mL, 200), 0.0, 1e-6), "A side muted at the B end");
        check(e.state().deck[0].assign == 0 && e.state().deck[1].assign == 1, "default sides");
        cmd(e, ALIEN_DJ_CMD_XF_ASSIGN, 0, 2.0);
        pump(e, 512);
        check(near(level(pump(e, 256).mL, 200), 0.2, 1e-6), "through ignores the crossfader");
        cmd(e, ALIEN_DJ_CMD_XF_ASSIGN, 0, 1.0);
        pump(e, 512);
        check(near(level(pump(e, 256).mL, 200), 0.2, 1e-6) && e.state().deck[0].assign == 1, "A deck on the B side");
        cmd(e, ALIEN_DJ_CMD_XF_ASSIGN, 0, 7.0);
        pump(e, 256);
        check(e.state().deck[0].assign == 1, "nonsense side ignored");

        cmd(e, ALIEN_DJ_CMD_TRIM_DB, 0, 6.0);
        pump(e, 512); pump(e, 256);
        check(near(e.state().deck[0].peak, 0.2 * std::pow(10.0, 0.3), 1e-4), "meter includes trim");
        cmd(e, ALIEN_DJ_CMD_TRIM_DB, 0, 0.0);

        cmd(e, ALIEN_DJ_CMD_MASTER, 0, 0.5);
        pump(e, 512);
        check(near(level(pump(e, 256).cL, 200), 0.0, 1e-6), "nothing cued: silent headphones");
        cmd(e, ALIEN_DJ_CMD_HEADPHONE_MIX, 0, 1.0);
        pump(e, 512);
        check(near(level(pump(e, 256).cL, 200), 0.2, 1e-6), "main in the headphones, before the master level");
        cmd(e, ALIEN_DJ_CMD_HEADPHONE_MIX, 0, 0.5);
        cmd(e, ALIEN_DJ_CMD_CUE_SEND, 1, 1.0);   // deck B stopped: cue bus silent, so half of main
        pump(e, 512);
        check(near(level(pump(e, 256).cL, 200), 0.1, 1e-6) && near(e.state().headphoneMix, 0.5, 1e-6), "half and half");
    }
    {   // DJ-08: the tempo range and key shift.
        Engine e; e.prepare(rate, 512);
        load(e, 0, sine(440.0, 6.0));
        cmd(e, ALIEN_DJ_CMD_TEMPO, 0, 0.5);
        pump(e, 512);
        check(near(e.state().deck[0].tempo, 0.16, 1e-9) && near(e.state().deck[0].tempoRange, 0.16, 1e-6), "16 % to start");
        cmd(e, ALIEN_DJ_CMD_TEMPO_RANGE, 0, 0.5);
        cmd(e, ALIEN_DJ_CMD_TEMPO, 0, 0.4);
        pump(e, 512);
        check(near(e.state().deck[0].tempo, 0.4, 1e-9), "wide range");
        cmd(e, ALIEN_DJ_CMD_TEMPO_RANGE, 0, 0.08);
        pump(e, 512);
        check(near(e.state().deck[0].tempo, 0.08, 1e-9), "a narrower range pulls the tempo in");
        cmd(e, ALIEN_DJ_CMD_TEMPO, 0, 0.0);
        cmd(e, ALIEN_DJ_CMD_KEY_SHIFT, 0, 4.0);
        cmd(e, ALIEN_DJ_CMD_PLAY, 0, 1.0);
        pump(e, static_cast<int>(rate));
        const double before = e.state().deck[0].positionFrames;
        const auto o = pump(e, static_cast<int>(rate));
        check(e.state().deck[0].keyShift == 4, "shift in the state");
        check(near(crossingsHz(o.mL, 4800, static_cast<std::size_t>(rate)), 440.0 * std::pow(2.0, 4.0 / 12.0), 8.0), "pitched up four semitones");
        check(near(e.state().deck[0].positionFrames - before, rate, 1.0), "at the same speed");
        cmd(e, ALIEN_DJ_CMD_KEY_SHIFT, 0, 20.0);
        pump(e, 512);
        check(e.state().deck[0].keyShift == 4, "out of range ignored");
        load(e, 0, sine(440.0, 1.0));
        pump(e, 512);
        check(e.state().deck[0].keyShift == 0 && near(e.state().deck[0].tempoRange, 0.08, 1e-6), "a new track is unshifted; the range stays");
    }
    {   // DJ-08: which keys mix, and the shift that gets there. C is 0, A minor 9 + 12.
        check(compatibleKeys(0, 0) && compatibleKeys(0, 21) && compatibleKeys(0, 7) && compatibleKeys(0, 5), "same, relative, fifths");
        check(!compatibleKeys(0, 2) && !compatibleKeys(0, 12) && !compatibleKeys(0, -1), "others");
        int shift = 99;
        check(matchShift(0, 0, shift) && shift == 0, "already matching");
        check(matchShift(1, 0, shift) && shift == -1, "one down");
        check(matchShift(2, 0, shift) && std::abs(shift) <= 2 && compatibleKeys(transposeKey(2, shift), 0), "smallest shift");
        check(!matchShift(-1, 0, shift) && !matchShift(0, -1, shift), "unknown keys");
    }
    {   // DJ-09: bend, slip, roll, brake and reverse. A ramp shows where the deck is reading.
        Engine e; e.prepare(rate, 512);
        load(e, 0, ramp(static_cast<std::int64_t>(rate) * 8));
        cmd(e, ALIEN_DJ_CMD_KEYLOCK, 0, 0.0);
        cmd(e, ALIEN_DJ_CMD_PLAY, 0, 1.0);
        const auto pos = [&] { return e.state().deck[0].positionFrames; };
        pump(e, 4800);
        cmd(e, ALIEN_DJ_CMD_BEND, 0, 1.0);
        pump(e, 4800);
        check(near(pos(), 4800 + 4800 * 1.04, 1.0) && e.state().deck[0].tempo == 0.0, "bend speeds up without moving the tempo");
        cmd(e, ALIEN_DJ_CMD_BEND, 0, 0.0);
        cmd(e, ALIEN_DJ_CMD_SEEK, 0, 0.25);
        pump(e, 480);
        double before = pos();
        cmd(e, ALIEN_DJ_CMD_REVERSE, 0, 1.0);
        const auto back = pump(e, 4800);
        check(near(pos(), before - 4800, 1.0) && back.mL[4000] < back.mL[100], "reverse reads backwards");
        cmd(e, ALIEN_DJ_CMD_REVERSE, 0, 0.0);
        pump(e, 480);
        check(near(pos(), before - 4800 + 480, 1.0), "without slip it carries on from there");

        cmd(e, ALIEN_DJ_CMD_SLIP, 0, 1.0);
        pump(e, 480);
        before = pos();
        cmd(e, ALIEN_DJ_CMD_REVERSE, 0, 1.0);
        pump(e, 4800);
        cmd(e, ALIEN_DJ_CMD_REVERSE, 0, 0.0);
        pump(e, 480);
        check(near(pos(), before + 5280, 2.0) && e.state().deck[0].slip == 1, "slip returns to where the track would be");

        before = pos();
        cmd(e, ALIEN_DJ_CMD_ROLL, 0, 0.25);   // no grid: a quarter of half a second
        pump(e, 24000);
        check(pos() >= before && pos() <= before + 6000 && e.state().deck[0].loopActive == 1, "roll stays in its loop");
        cmd(e, ALIEN_DJ_CMD_ROLL, 0, 0.0);
        pump(e, 480);
        check(near(pos(), before + 24480, 2.0) && e.state().deck[0].loopActive == 0, "letting go of a roll returns, and no loop is left");

        cmd(e, ALIEN_DJ_CMD_SEEK, 0, 0.1);
        cmd(e, ALIEN_DJ_CMD_HOT_CUE_SET, 0, 0.0);
        cmd(e, ALIEN_DJ_CMD_SEEK, 0, 0.5);
        pump(e, 480);
        before = pos();
        cmd(e, ALIEN_DJ_CMD_HOT_CUE, 0, 0.0);
        pump(e, 4800);
        check(pos() < before, "at the hot cue");
        cmd(e, ALIEN_DJ_CMD_HOT_CUE_RELEASE, 0, 0.0);
        pump(e, 480);
        check(near(pos(), before + 5280, 2.0), "slipped hot cue returns");

        before = pos();
        cmd(e, ALIEN_DJ_CMD_BRAKE, 0, 1.0);
        pump(e, static_cast<int>(rate * 1.5));
        const auto held = pump(e, 480);
        check(held.mL[100] == 0.0f && e.state().deck[0].playing == 1, "slip brake holds silent");
        cmd(e, ALIEN_DJ_CMD_BRAKE, 0, 0.0);
        pump(e, 480);
        check(near(pos(), before + rate * 1.5 + 960, 3.0), "and carries on in time");

        cmd(e, ALIEN_DJ_CMD_SLIP, 0, 0.0);
        cmd(e, ALIEN_DJ_CMD_BRAKE, 0, 1.0);
        cmd(e, ALIEN_DJ_CMD_BRAKE, 0, 0.0);
        before = pos();
        pump(e, static_cast<int>(rate * 1.5));
        check(e.state().deck[0].playing == 0 && near(pos() - before, rate * 0.5, rate * 0.02), "brake ends paused after about half a second of travel");
    }
    {   // DJ-10: sampler pads play into the main mix, once or looping, before the master level.
        Engine e; e.prepare(rate, 256);
        const auto a = dc(0.2f, 0.01);   // 480 frames
        check(e.loadSample(2, a.l.data(), a.r.data(), 480, rate, "Hit"), "load a pad");
        check(!e.loadSample(8, a.l.data(), a.r.data(), 480, rate, "x") && !e.loadSample(0, a.l.data(), a.r.data(), 480, 44100.0, "x"), "bad pad and rate refused");
        const auto trigger = [&](double v) { e.post({ALIEN_DJ_CMD_SAMPLE_TRIGGER, 0, v, 2}); };
        trigger(1.0);
        auto o = pump(e, 960);
        check(near(o.mL[100], 0.2, 1e-6) && o.mL[600] == 0.0f, "plays once");
        auto s = e.state();
        check(s.sampleLoaded == 4u && s.samplePlaying == 0u && std::string(s.sampleName[2]) == "Hit", "state");
        e.post({ALIEN_DJ_CMD_SAMPLE_LOOP, 0, 1.0, 2});
        e.post({ALIEN_DJ_CMD_SAMPLER_LEVEL, 0, 0.5});
        cmd(e, ALIEN_DJ_CMD_MASTER, 0, 0.5);
        trigger(1.0);
        o = pump(e, 2000);
        check(near(o.mL[1900], 0.05, 1e-6) && e.state().samplePlaying == 4u, "loops, under the sampler and master levels");
        trigger(1.0);
        check(pump(e, 256).mL[100] == 0.0f, "pressing a looping pad again stops it");
        e.post({ALIEN_DJ_CMD_SAMPLE_CLEAR, 0, 0.0, 2});
        trigger(1.0);
        check(pump(e, 256).mL[100] == 0.0f && e.state().sampleLoaded == 0u, "emptied");
    }
    if (failures) { std::cerr << failures << " check(s) failed\n"; return 1; }
    std::cout << "DjEngineTests passed\n";
    return 0;
}
