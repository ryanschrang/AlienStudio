// Channel Rack playback: step clock, swing, voices, pitch, pan, probability,
// gate, nudge, ratchets, choke, mute/solo, routing, and real-time safety. No JUCE.
#include "Sf2TestFont.h"
#include "RackEngine.h"
#include "DrumSampler.h"
#include "RackModel.h"
#include "Resynthesis.h"
#include <cstdio>
#include <cstdlib>
#include <functional>
#include <map>
#include <random>
#include <set>
#include <string>
#include <vector>

// Count heap allocations made on the calling thread, to prove the audio path never allocates.
static thread_local std::size_t allocations{};
void* operator new(std::size_t n) { ++allocations; if (auto* p = std::malloc(n ? n : 1)) return p; throw std::bad_alloc(); }
void* operator new[](std::size_t n) { return ::operator new(n); }
void operator delete(void* p) noexcept { std::free(p); }
void operator delete[](void* p) noexcept { std::free(p); }
void operator delete(void* p, std::size_t) noexcept { std::free(p); }
void operator delete[](void* p, std::size_t) noexcept { std::free(p); }

using namespace alien;
using namespace alien::rack;

static int failures = 0;
static void check(bool ok, const std::string& message) {
    if (!ok) { ++failures; std::fprintf(stderr, "FAIL: %s\n", message.c_str()); }
}
static void near(double actual, double expected, double tolerance, const std::string& message) {
    if (!(std::abs(actual - expected) <= tolerance)) {
        ++failures;
        std::fprintf(stderr, "FAIL: %s (got %.6f, expected %.6f +/- %.6f)\n", message.c_str(), actual, expected, tolerance);
    }
}

constexpr double kCenter = 0.70710678118654752440;  // constant-power pan, centre

// ---- helpers ----------------------------------------------------------------
static std::shared_ptr<SessionAudioClip> makeClip(std::size_t frames, double rate, const std::function<float(std::size_t)>& left,
                                                  const std::function<float(std::size_t)>& right = {}) {
    auto clip = std::make_shared<SessionAudioClip>();
    clip->sampleRate = rate; clip->channels = right ? 2 : 1; clip->frames = frames;
    clip->left.resize(frames);
    for (std::size_t i = 0; i < frames; ++i) clip->left[i] = left(i);
    if (right) { clip->right.resize(frames); for (std::size_t i = 0; i < frames; ++i) clip->right[i] = right(i); }
    clip->buildWaveform();
    return clip;
}
static std::shared_ptr<SessionAudioClip> dc(std::size_t frames, double rate = 48000.0, float value = 1.0f) {
    return makeClip(frames, rate, [value](std::size_t) { return value; });
}

struct Rig {
    Project project = Project::createDefault();
    std::shared_ptr<const Snapshot> snap;
    RackPlayer::SampleTable clips{};
    RackPlayer player;
    double rate{48000.0};
    explicit Rig(int reservedChannels, double sampleRate = 48000.0) : player(reservedChannels), rate(sampleRate) { player.prepare(rate); }
    std::vector<std::shared_ptr<SessionAudioClip>> keep;
    std::array<std::vector<float>, RackPlayer::busCount> left, right;

    explicit Rig(double sampleRate = 48000.0) : rate(sampleRate) { player.prepare(rate); }
    void setClip(int channel, std::shared_ptr<SessionAudioClip> clip) { keep.push_back(clip); clips[static_cast<std::size_t>(channel)].store(clip.get()); }
    void publish() { snap = project.snapshot(); }
    void on(int channel, int step, int velocity = 127) {
        project.setStepOn(project.selectedPattern, channel, step, true);
        project.setStepField(project.selectedPattern, channel, step, StepField::velocity, velocity);
    }
    void run(int samples, bool running, double bpm = 120.0, int activeTracks = 4, int block = 512) {
        if (!snap) publish();
        std::array<std::vector<float>, RackPlayer::busCount> bl, br;
        std::array<float*, RackPlayer::busCount> pl{}, pr{};
        for (int done = 0; done < samples;) {
            const int n = std::min(block, samples - done);
            for (std::size_t b = 0; b < bl.size(); ++b) { bl[b].assign(static_cast<std::size_t>(n), 0.0f); br[b].assign(static_cast<std::size_t>(n), 0.0f); pl[b] = bl[b].data(); pr[b] = br[b].data(); }
            player.process(*snap, clips, running, bpm, activeTracks, n, pl.data(), pr.data());
            for (std::size_t b = 0; b < bl.size(); ++b) { left[b].insert(left[b].end(), bl[b].begin(), bl[b].end()); right[b].insert(right[b].end(), br[b].begin(), br[b].end()); }
            done += n;
        }
    }
    const std::vector<float>& master() const { return left[RackPlayer::masterBus]; }
    std::size_t length() const { return master().size(); }
};

// Sample indices where the signal rises through the threshold.
static std::vector<std::size_t> onsets(const std::vector<float>& x, float threshold = 0.1f) {
    std::vector<std::size_t> result;
    for (std::size_t i = 0; i < x.size(); ++i) if (std::abs(x[i]) >= threshold && (i == 0 || std::abs(x[i - 1]) < threshold)) result.push_back(i);
    return result;
}
static double peakOf(const std::vector<float>& x, std::size_t from, std::size_t to) {
    double p = 0; for (std::size_t i = from; i < std::min(to, x.size()); ++i) p = std::max(p, static_cast<double>(std::abs(x[i]))); return p;
}

// ---- clock ----------------------------------------------------------------------
static void clockTests() {
    {   // 120 BPM at 48 kHz: a sixteenth every 6000 samples, exactly.
        RackClock clock; std::vector<std::int64_t> fired;
        for (int i = 0; i < 6000 * 40; ++i) { const auto g = clock.next(48000.0, 120.0, 0.0); if (g >= 0) { fired.push_back(i); check(g == static_cast<std::int64_t>(fired.size()) - 1, "grid indices count up from 0"); } }
        check(fired.size() == 40, "forty steps in forty intervals");
        bool exact = true; for (std::size_t k = 0; k < fired.size(); ++k) exact = exact && fired[k] == static_cast<std::int64_t>(k) * 6000;
        check(exact, "steps fall on exact multiples of 6000 samples");
    }
    {   // A fractional interval stays exact over a long time (no drift).
        const double rate = 44100.0, bpm = 133.0, interval = rate * 60.0 / (bpm * 4.0);
        RackClock clock; std::int64_t count = 0; bool exact = true;
        const std::int64_t total = static_cast<std::int64_t>(interval * 20000);
        for (std::int64_t i = 0; i < total; ++i) {
            const auto g = clock.next(rate, bpm, 0.0);
            if (g >= 0) { exact = exact && std::abs(static_cast<double>(i) - std::ceil(static_cast<double>(count) * interval - 1e-6)) <= 1.0; ++count; }
        }
        check(exact, "a fractional interval never drifts by more than a sample");
        check(count == 20000 || count == 20001, "twenty thousand steps took twenty thousand intervals (" + std::to_string(count) + ")");
    }
    {   // Swing delays every odd step by swing x half an interval; even steps never move.
        for (double swing : {0.0, 0.25, 0.5, 1.0}) {
            RackClock clock; std::map<std::int64_t, std::int64_t> when;
            for (int i = 0; i < 6000 * 12; ++i) { const auto g = clock.next(48000.0, 120.0, swing); if (g >= 0) when[g] = i; }
            bool ok = when.size() >= 11;
            for (std::int64_t g = 0; g < 11; ++g) {
                const std::int64_t expected = g * 6000 + ((g & 1) ? static_cast<std::int64_t>(std::llround(swing * 3000.0)) : 0);
                ok = ok && when.count(g) && when[g] == expected;
            }
            check(ok, "swing " + std::to_string(swing) + " puts odd steps " + std::to_string(std::llround(swing * 3000.0)) + " samples late");
        }
    }
    {   // Hostile swing values are clamped.
        for (double swing : {-5.0, 7.0, std::nan(""), HUGE_VAL}) {
            RackClock clock; std::map<std::int64_t, std::int64_t> when;
            for (int i = 0; i < 6000 * 4; ++i) { const auto g = clock.next(48000.0, 120.0, swing); if (g >= 0) when[g] = i; }
            const auto late = when.count(1) ? when[1] - 6000 : -1;
            check(late >= 0 && late <= 3000 && when.size() >= 3, "swing " + std::to_string(swing) + " stays inside 0..100%");
        }
    }
    {   // Reset restarts at step 0 on the very next sample.
        RackClock clock; for (int i = 0; i < 10000; ++i) clock.next(48000.0, 120.0, 0.5);
        clock.reset(); check(clock.next(48000.0, 120.0, 0.5) == 0, "after reset the next sample starts step 0");
    }
    {   // A tempo change takes effect at the next step line.
        RackClock clock; std::vector<int> fired; int i = 0;
        for (; i < 6000 * 2; ++i) { if (clock.next(48000.0, 120.0, 0.0) >= 0) fired.push_back(i); }
        for (; i < 6000 * 2 + 3000 * 4; ++i) { if (clock.next(48000.0, 240.0, 0.0) >= 0) fired.push_back(i); }
        check(fired.size() >= 5 && fired[0] == 0 && fired[1] == 6000 && fired[2] == 12000 && fired[3] == 15000 && fired[4] == 18000, "doubling the tempo halves the spacing from the next step");
    }
    {   // Extreme tempi and rates: always increasing, never stuck, and held to 1..1000 BPM.
        // A tempo that is not a number plays at 120 BPM.
        struct Case { double given, effective; };
        const Case cases[] = {{1.0, 1.0}, {20.0, 20.0}, {999.0, 999.0}, {5000.0, 1000.0}, {-3.0, 1.0}, {0.0, 1.0}, {0.5, 1.0},
                              {std::nan(""), 120.0}, {HUGE_VAL, 120.0}, {-HUGE_VAL, 120.0}};
        for (double rate : {8000.0, 44100.0, 192000.0}) for (const auto& tempo : cases) {
            RackClock clock; std::int64_t last = -1; bool ok = true; std::int64_t count = 0;
            const int total = 300000;
            for (int i = 0; i < total; ++i) { const auto g = clock.next(rate, tempo.given, 0.7); if (g >= 0) { ok = ok && g == last + 1; last = g; ++count; } }
            const double interval = rate * 60.0 / (tempo.effective * 4.0);
            // Swing delays the odd lines, so the last one may still be pending: allow one step either way.
            const auto expected = static_cast<std::int64_t>(std::ceil(total / interval));
            check(ok && count >= expected - 1 && count <= expected,
                  "clock runs at " + std::to_string(tempo.effective) + " BPM when given " + std::to_string(tempo.given) + " at "
                      + std::to_string(rate) + " Hz (" + std::to_string(count) + " steps, expected about " + std::to_string(expected) + ")");
        }
        // The same holds for the player: it keeps time however the host reports its tempo.
        for (const auto& [bpm, hits] : std::vector<std::pair<double, std::size_t>>{{std::nan(""), 4}, {HUGE_VAL, 4}, {0.0, 1}, {-50.0, 1}}) {
            Rig rig; rig.setClip(0, dc(10)); rig.on(0, 0); rig.on(0, 1); rig.on(0, 2); rig.on(0, 3);
            rig.run(48000 * 2, true, bpm);     // 120 BPM gives all four steps in two seconds; 1 BPM only the first
            check(onsets(rig.master()).size() == hits, "the player keeps time when the tempo is " + std::to_string(bpm)
                                                         + " (" + std::to_string(onsets(rig.master()).size()) + " hits, expected " + std::to_string(hits) + ")");
        }
    }
    {   // Reset throws away a step that was waiting out its swing delay.
        RackClock clock;
        int i = 0;
        for (; i < 6000 + 1000; ++i) clock.next(48000.0, 120.0, 1.0);   // step 2 (index 1) is now pending, 2000 samples to go
        clock.reset();
        std::vector<std::pair<int, std::int64_t>> fired;
        for (int n = 0; n < 6000 * 4; ++n) { const auto g = clock.next(48000.0, 120.0, 1.0); if (g >= 0) fired.push_back({n, g}); }
        const std::vector<std::pair<int, std::int64_t>> expected{{0, 0}, {6000 + 3000, 1}, {12000, 2}, {18000 + 3000, 3}};
        check(fired == expected, "after a reset the old swung step is gone and the grid starts clean (" + std::to_string(fired.size()) + " steps)");
    }
}

// ---- player -------------------------------------------------------------------
static void timingTests() {
    {   // 120 BPM: step 0 and step 4 of a 16-step pattern, every 96000 samples.
        Rig rig; rig.setClip(0, dc(10)); rig.on(0, 0); rig.on(0, 4);
        rig.run(48000 * 3, true);
        const auto hits = onsets(rig.master());
        check(hits.size() == 4 && hits[0] == 0 && hits[1] == 24000 && hits[2] == 96000 && hits[3] == 120000, "kick on steps 1 and 5 loops every bar (got " + std::to_string(hits.size()) + " hits)");
    }
    {   // 133 BPM at 44.1 kHz: the bar length follows the tempo to the sample.
        Rig rig(44100.0); rig.setClip(0, dc(10, 44100.0)); rig.on(0, 0);
        rig.run(static_cast<int>(44100 * 14), true, 133.0);
        const double bar = 44100.0 * 60.0 / (133.0 * 4.0) * 16.0;
        const auto hits = onsets(rig.master());
        bool ok = hits.size() >= 6;
        for (std::size_t k = 0; k < hits.size(); ++k) ok = ok && std::abs(static_cast<double>(hits[k]) - std::ceil(static_cast<double>(k) * bar - 1e-6)) <= 1.0;
        check(ok, "bars land where the tempo says they should");
    }
    {   // Not running: silence, and no step reported.
        Rig rig; rig.setClip(0, dc(10)); rig.on(0, 0);
        rig.run(48000, false);
        check(onsets(rig.master()).empty() && rig.player.currentStep() == -1, "a stopped rack is silent");
    }
    {   // Stopping and starting again restarts from step 0.
        Rig rig; rig.setClip(0, dc(10)); rig.on(0, 0);
        rig.run(20000, true); rig.run(5000, false); rig.run(1000, true);
        const auto hits = onsets(rig.master());
        check(hits.size() == 2 && hits[0] == 0 && hits[1] == 25000, "play restarts the pattern from the top");
    }
    {   // Swing through the player.
        for (double swing : {0.0, 0.5, 1.0}) {
            Rig rig; rig.project.setSwing(static_cast<float>(swing)); rig.setClip(0, dc(10)); rig.on(0, 0); rig.on(0, 1);
            rig.run(48000, true);
            const auto hits = onsets(rig.master());
            check(hits.size() >= 2 && hits[0] == 0 && hits[1] == static_cast<std::size_t>(6000 + std::llround(swing * 3000.0)),
                  "swing " + std::to_string(swing) + " delays step 2 (at " + std::to_string(hits.size() > 1 ? hits[1] : 0) + ")");
        }
    }
    {   // Pattern lengths.
        Rig rig; rig.project.setPatternLength(0, 32); rig.setClip(0, dc(10)); rig.on(0, 17);
        rig.run(6000 * 90, true);
        const auto hits = onsets(rig.master());
        check(hits.size() == 3 && hits[0] == 6000u * 17 && hits[1] == 6000u * (17 + 32) && hits[2] == 6000u * (17 + 64), "a 32-step pattern loops every 32 steps");
        Rig rig64; rig64.project.setPatternLength(0, 64); rig64.setClip(0, dc(10)); rig64.on(0, 63);
        rig64.run(6000 * 130, true);
        const auto h64 = onsets(rig64.master());
        check(h64.size() == 2 && h64[0] == 6000u * 63 && h64[1] == 6000u * (63 + 64), "a 64-step pattern loops every 64 steps");
        Rig beyond; beyond.setClip(0, dc(10)); beyond.on(0, 20);
        beyond.run(48000 * 4, true);
        check(onsets(beyond.master()).empty(), "steps past the pattern length do not play");
        Rig shrink; shrink.project.setPatternLength(0, 64); shrink.setClip(0, dc(10)); shrink.on(0, 40);
        shrink.project.setPatternLength(0, 16); shrink.project.setPatternLength(0, 64);
        shrink.run(6000 * 41, true);
        check(onsets(shrink.master()).size() == 1, "steps survive shortening and lengthening the pattern");
    }
    {   // The step display follows the pattern.
        Rig rig; rig.project.setPatternLength(0, 32); rig.setClip(0, dc(10)); rig.on(0, 0);
        rig.run(6000 * 20 + 10, true);
        check(rig.player.currentStep() == 20, "the playhead is on step 21 after 20 steps");
        rig.run(6000 * 15, true);
        check(rig.player.currentStep() == 3, "...and wraps at the pattern length");
    }
    {   // Switching to another pattern while playing takes effect at the next step.
        Rig rig; rig.project.addPattern(); rig.project.selectPattern(0);
        rig.setClip(0, dc(10)); rig.setClip(1, makeClip(10, 48000.0, [](std::size_t) { return 0.5f; }));
        rig.project.setStepOn(0, 0, 0, true); rig.project.setStepOn(0, 0, 4, true); rig.project.setStepOn(1, 1, 4, true);
        rig.publish(); rig.run(6000 * 2, true);
        rig.project.selectPattern(1); rig.publish(); rig.run(6000 * 4, true);
        const auto hits = onsets(rig.master(), 0.05f);
        check(hits.size() == 2 && hits[0] == 0 && hits[1] == 24000, "pattern 1 played step 1, then pattern 2's snare came in on step 5 (" + std::to_string(hits.size()) + " hits)");
        near(peakOf(rig.master(), 24000, 24010), 0.5 * (100.0 / 127.0) * kCenter, 1e-4, "...at the other channel's level");
    }
}

static void voiceTests() {
    {   // Level: velocity scales linearly, centre pan is -3 dB, channel volume 0.8 is unity.
        Rig rig; rig.setClip(0, dc(100)); rig.on(0, 0, 127);
        rig.run(200, true);
        near(rig.master()[5], kCenter, 1e-5, "full velocity at the centre sounds 0.7071 in each ear");
        near(rig.right[RackPlayer::masterBus][5], kCenter, 1e-5, "...in both channels");
        Rig half; half.setClip(0, dc(100)); half.on(0, 0, 64);
        half.run(200, true);
        near(half.master()[5], kCenter * 64.0 / 127.0, 1e-5, "velocity 64 is about half level");
    }
    {   // Channel pan and step pan.
        Rig rig; rig.setClip(0, dc(100)); rig.on(0, 0);
        auto c = rig.project.channels[0]; c.pan = -1.0f; rig.project.setChannel(0, c);
        rig.publish();
        for (int i = 0; i < 20000; ++i) { /* let the pan glide settle before the first hit */ }
        rig.run(48000, false);   // settle (control smoothing runs while stopped)
        rig.left[RackPlayer::masterBus].clear(); rig.right[RackPlayer::masterBus].clear();
        rig.run(200, true);
        near(rig.master()[5], 1.0, 1e-3, "hard left: the left side gets full level");
        near(rig.right[RackPlayer::masterBus][5], 0.0, 1e-3, "...and the right side nothing");
        Rig step; step.setClip(0, dc(100)); step.on(0, 0);
        step.project.setStepField(0, 0, 0, StepField::pan, 63);
        step.run(200, true);
        near(step.master()[5], 0.0, 1e-3, "step pan +63: nothing on the left");
        near(step.right[RackPlayer::masterBus][5], 1.0, 1e-3, "...everything on the right");
        Rig both; both.setClip(0, dc(100)); both.on(0, 0);
        auto bc = both.project.channels[0]; bc.pan = 0.5f; both.project.setChannel(0, bc); both.publish();
        both.run(48000, false);
        both.left[RackPlayer::masterBus].clear(); both.right[RackPlayer::masterBus].clear();
        both.project.setStepField(0, 0, 0, StepField::pan, 63); both.publish();   // +1 on top of +0.5 clamps at hard right
        both.run(200, true);
        near(both.right[RackPlayer::masterBus][5], 1.0, 1e-3, "channel pan and step pan add, clamped at the edge");
    }
    {   // Channel volume: unity at 0.8, and the fader glides.
        Rig rig; rig.project.setPatternLength(0, 64); rig.setClip(0, dc(48000 * 4)); rig.on(0, 0);
        rig.run(48000, true);   // one second at unity gain
        near(rig.master()[40000], kCenter, 1e-4, "volume 0.8 is unity gain");
        auto c = rig.project.channels[0]; c.volume = 0.4f; rig.project.setChannel(0, c); rig.publish();
        const std::size_t changeAt = rig.length();
        rig.run(48000, true);
        near(rig.master()[changeAt + 40000], kCenter * 0.5, 1e-3, "volume 0.4 is half gain once settled");
        double largestStep = 0; for (std::size_t i = changeAt; i < changeAt + 20000; ++i) largestStep = std::max(largestStep, static_cast<double>(std::abs(rig.master()[i] - rig.master()[i - 1])));
        check(largestStep < 0.01, "the fader glides rather than jumping (largest step " + std::to_string(largestStep) + ")");
        auto d = rig.project.channels[0]; d.volume = 1.0f; rig.project.setChannel(0, d); rig.publish();
        const std::size_t topAt = rig.length();
        rig.run(48000, true);
        near(rig.master()[topAt + 40000], kCenter * 1.25, 2e-3, "volume 1.0 is +1.9 dB");
    }
    {   // Pitch: a ramp read at twice, half and 1.5 octaves' speed.
        auto ramp = [](double rate) { return makeClip(4000, rate, [](std::size_t i) { return static_cast<float>(i + 4) * 0.01f; }); };
        for (auto [semitones, speed] : std::vector<std::pair<int, double>>{{12, 2.0}, {-12, 0.5}, {0, 1.0}, {-24, 0.25}, {24, 4.0}}) {
            Rig rig; rig.setClip(0, ramp(48000.0)); rig.on(0, 0);
            rig.project.setStepField(0, 0, 0, StepField::pitch, semitones);
            rig.run(400, true);
            bool ok = true;
            for (int n = 20; n < 300; ++n) ok = ok && std::abs(rig.master()[static_cast<std::size_t>(n)] - kCenter * (n * speed + 4) * 0.01) < 2e-3;
            check(ok, std::to_string(semitones) + " semitones reads the sample at " + std::to_string(speed) + "x speed");
        }
        // A sample recorded at another rate plays at the right speed.
        Rig slow; slow.setClip(0, ramp(24000.0)); slow.on(0, 0); slow.run(400, true);
        bool ok = true; for (int n = 20; n < 300; ++n) ok = ok && std::abs(slow.master()[static_cast<std::size_t>(n)] - kCenter * (n * 0.5 + 4) * 0.01) < 2e-3;
        check(ok, "a 24 kHz sample on a 48 kHz engine plays at half speed (no pitch change)");
        Rig fast(96000.0); fast.setClip(0, ramp(48000.0)); fast.on(0, 0); fast.run(400, true);
        ok = true; for (int n = 20; n < 300; ++n) ok = ok && std::abs(fast.master()[static_cast<std::size_t>(n)] - kCenter * (n * 0.5 + 4) * 0.01) < 2e-3;
        check(ok, "the same sample on a 96 kHz engine");
        Rig exact; std::mt19937 gen(5); std::uniform_real_distribution<float> d(-1, 1);
        std::vector<float> noise(500); for (auto& v : noise) v = d(gen);
        exact.setClip(0, makeClip(500, 48000.0, [&](std::size_t i) { return noise[i]; })); exact.on(0, 0); exact.run(520, true);
        double worst = 0; for (std::size_t i = 0; i < 500; ++i) worst = std::max(worst, std::abs(exact.master()[i] - kCenter * noise[i]));
        check(worst < 1e-6, "at the sample's own rate and no pitch shift, playback is exact (worst error " + std::to_string(worst) + ")");
    }
    {   // Stereo samples keep their sides.
        Rig rig; rig.setClip(0, makeClip(100, 48000.0, [](std::size_t) { return 0.8f; }, [](std::size_t) { return -0.3f; })); rig.on(0, 0);
        rig.run(120, true);
        near(rig.master()[10], 0.8 * kCenter, 1e-5, "the left side of a stereo sample"); near(rig.right[RackPlayer::masterBus][10], -0.3 * kCenter, 1e-5, "the right side");
    }
    {   // A short sample frees its voice.
        Rig rig; rig.setClip(0, dc(100)); rig.on(0, 0);
        rig.run(50, true); check(rig.player.activeVoices() == 1, "a playing sample holds a voice");
        rig.run(200, true); check(rig.player.activeVoices() == 0, "...and gives it back when it ends");
    }
    {   // A channel with no sample is silent and harmless.
        Rig rig; rig.on(0, 0); rig.on(1, 0); rig.setClip(1, dc(10));
        rig.run(6000, true);
        check(onsets(rig.master()).size() == 1, "only the channel that has a sample sounds");
    }
    {   // Many hits at once never exceed the voice pool.
        Rig rig;
        while (rig.project.channelCount < maxChannels) rig.project.addChannel("x", "");
        for (int c = 0; c < maxChannels; ++c) { rig.setClip(c, dc(300000)); for (int s = 0; s < 16; ++s) rig.on(c, s, 100); }
        rig.run(720 * 20, true, 1000.0);
        check(rig.player.activeVoices() <= RackPlayer::voiceCount && rig.player.activeVoices() > 0, "the voice pool is bounded (" + std::to_string(rig.player.activeVoices()) + " active)");
        bool finite = true; for (float v : rig.master()) finite = finite && std::isfinite(v);
        check(finite, "output stays finite while voices are stolen");
    }
}

// ---- voice stealing and live controls ---------------------------------------------
static void stealingTests() {
    // With every voice busy, each new sound takes the one that has been playing longest.
    Rig rig; rig.publish();
    auto sound = [&](double value) {
        auto clip = dc(5000, 48000.0, static_cast<float>(value));
        rig.keep.push_back(clip);
        rig.player.audition(*rig.snap, 0, 1.0f, clip.get());
    };
    auto heard = [&]() { rig.run(1, false); return static_cast<double>(rig.master().back()); };
    std::vector<double> slot;                                  // the level each voice slot plays
    for (int k = 0; k < RackPlayer::voiceCount; ++k) { slot.push_back(0.01 * (k + 1)); sound(slot.back()); }
    auto total = [&]() { double sum = 0; for (double v : slot) sum += v; return sum * kCenter; };
    check(rig.player.activeVoices() == RackPlayer::voiceCount, "every voice is busy");
    near(heard(), total(), 1e-4, "all thirty-two sounds are heard together");
    for (int steal = 0; steal < 6; ++steal) {
        const double level = 0.5 + 0.1 * steal;
        slot[static_cast<std::size_t>(steal)] = level;         // the oldest voice is the next one in start order
        sound(level);
        near(heard(), total(), 1e-4, "steal " + std::to_string(steal + 1) + " replaces the voice that started longest ago");
        check(rig.player.activeVoices() == RackPlayer::voiceCount, "the pool stays full and bounded");
    }
}

static void liveControlTests() {
    const double quarterTurn = 0.78539816339744830962;
    {   // The pan law holds for as long as a sample rings, not only when it starts:
        // channel pan and step pan add (clamped), and the left and right gains follow.
        for (const double channelPan : {-1.0, -0.5, 0.0, 0.5, 1.0}) for (const int stepPan : {-63, -20, 0, 31, 63}) {
            Rig rig; rig.setClip(0, dc(3000)); rig.on(0, 0);
            auto c = rig.project.channels[0]; c.pan = static_cast<float>(channelPan); rig.project.setChannel(0, c);
            rig.project.setStepField(0, 0, 0, StepField::pan, stepPan);
            rig.publish();
            rig.run(2000, false);                               // settle the pan while nothing plays
            const std::size_t at = rig.length();
            rig.run(400, true);
            const double position = std::clamp(channelPan + stepPan / 63.0, -1.0, 1.0);
            const std::string what = "channel pan " + std::to_string(channelPan) + " with step pan " + std::to_string(stepPan);
            near(rig.master()[at + 300], std::cos((position + 1.0) * quarterTurn), 2e-3, what + ": left level after the first control updates");
            near(rig.right[RackPlayer::masterBus][at + 300], std::sin((position + 1.0) * quarterTurn), 2e-3, what + ": right level");
        }
    }
    {   // Moving the channel pan while a long sample rings glides it across, on both sides.
        Rig rig; rig.setClip(0, dc(48000 * 2)); rig.on(0, 0);
        rig.run(6000, true);
        near(rig.master()[5000], kCenter, 1e-4, "centred before the move");
        auto c = rig.project.channels[0]; c.pan = 1.0f; rig.project.setChannel(0, c); rig.publish();
        const std::size_t at = rig.length();
        rig.run(12000, true);
        near(rig.master()[at + 11000], 0.0, 2e-3, "after a move to hard right the left side is empty");
        near(rig.right[RackPlayer::masterBus][at + 11000], 1.0, 2e-3, "...and the right side is at full level");
        double largest = 0;
        for (std::size_t i = at + 1; i < at + 6000; ++i)
            largest = std::max({largest, static_cast<double>(std::abs(rig.master()[i] - rig.master()[i - 1])),
                                static_cast<double>(std::abs(rig.right[RackPlayer::masterBus][i] - rig.right[RackPlayer::masterBus][i - 1]))});
        check(largest < 0.02, "the pan glides rather than jumping (largest step " + std::to_string(largest) + ")");
        // A hit that starts after the move is already where the pan is.
        Rig later; later.setClip(0, dc(3000)); later.on(0, 8);
        later.run(6000, true);
        auto d = later.project.channels[0]; d.pan = -1.0f; later.project.setChannel(0, d); later.publish();
        later.run(6000 * 8, true);                                       // the hit on step 9 starts at sample 48000
        near(later.master()[6000 * 8 + 100], 1.0, 2e-3, "a hit after the pan moved starts at the new pan (left)");
        near(later.right[RackPlayer::masterBus][6000 * 8 + 100], 0.0, 2e-3, "...(right)");
    }
    {   // A new hit starts at the channel fader's level, from its very first sample.
        Rig rig; rig.setClip(0, dc(1000)); rig.on(0, 0);
        auto c = rig.project.channels[0]; c.volume = 0.4f; rig.project.setChannel(0, c); rig.publish();
        rig.run(2000, false);
        const std::size_t at = rig.length();
        rig.run(100, true);
        for (const std::size_t i : {0u, 1u, 5u, 15u, 16u, 40u}) {
            near(rig.master()[at + i], kCenter * 0.5, 1e-4, "left level of sample " + std::to_string(i) + " of a hit on a half-level fader");
            near(rig.right[RackPlayer::masterBus][at + i], kCenter * 0.5, 1e-4, "right level of sample " + std::to_string(i));
        }
    }
}

static void probabilityTests() {
    auto fill = [](Rig& rig, int probability) {
        rig.setClip(0, dc(10));
        for (int s = 0; s < 16; ++s) { rig.on(0, s); rig.project.setStepField(0, 0, s, StepField::probability, probability); }
    };
    const int bars = 400, samples = 720 * 16 * bars;
    {   Rig rig; fill(rig, 0); rig.run(samples, true, 1000.0); check(onsets(rig.master()).empty(), "probability 0 never plays"); }
    {   Rig rig; fill(rig, 100); rig.run(samples, true, 1000.0); check(onsets(rig.master()).size() == 16u * bars, "probability 100 always plays"); }
    {   Rig rig; fill(rig, 50); rig.run(samples, true, 1000.0);
        const double hits = static_cast<double>(onsets(rig.master()).size());
        check(hits > 0.45 * 16 * bars && hits < 0.55 * 16 * bars, "probability 50 plays about half the time (" + std::to_string(hits) + " of " + std::to_string(16 * bars) + ")"); }
    {   // Same seed, same result, however the audio is chopped into blocks.
        Rig a, b; fill(a, 35); fill(b, 35);
        a.run(samples / 4, true, 1000.0, 4, 512); b.run(samples / 4, true, 1000.0, 4, 77);
        check(a.master() == b.master() && !onsets(a.master()).empty(), "probability is deterministic and independent of the block size");
        Rig again; fill(again, 35); again.run(samples / 4, true, 1000.0);
        check(again.master() == a.master(), "every play of the same pattern gives the same random hits");
    }
    {   // Stopping and playing again repeats exactly the same random hits.
        Rig rig; fill(rig, 35);
        const int part = samples / 8;
        rig.run(part, true, 1000.0);
        rig.run(3000, false, 1000.0);               // stop: every short hit has ended
        rig.run(part, true, 1000.0);
        const std::vector<float> first(rig.master().begin(), rig.master().begin() + part);
        const std::vector<float> second(rig.master().begin() + part + 3000, rig.master().end());
        check(first == second && !onsets(first).empty(), "each play of a pattern gets the same random hits as the one before");
    }
    {   // Steps that always play do not disturb the random choices of the others.
        Rig alone; alone.setClip(0, dc(10)); for (int s = 0; s < 16; ++s) { alone.on(0, s); alone.project.setStepField(0, 0, s, StepField::probability, 50); }
        Rig mixed; mixed.setClip(0, dc(10)); mixed.setClip(1, dc(10));
        for (int s = 0; s < 16; ++s) { mixed.on(0, s); mixed.project.setStepField(0, 0, s, StepField::probability, 50); mixed.on(1, s); }
        auto c0 = alone.project.channels[0]; c0.output = 0; alone.project.setChannel(0, c0);
        auto m0 = mixed.project.channels[0]; m0.output = 0; mixed.project.setChannel(0, m0);
        auto m1 = mixed.project.channels[1]; m1.output = 1; mixed.project.setChannel(1, m1);
        alone.run(720 * 16 * 50, true, 1000.0); mixed.run(720 * 16 * 50, true, 1000.0);
        check(alone.left[0] == mixed.left[0] && !onsets(alone.left[0]).empty(), "certain steps on other channels do not change which uncertain steps play");
    }
}

static void mixerTests() {
    {   // Mute and solo.
        Rig rig; rig.setClip(0, dc(10)); rig.setClip(1, dc(10)); rig.on(0, 0); rig.on(1, 0);
        auto a = rig.project.channels[0]; a.mute = true; rig.project.setChannel(0, a);
        rig.run(1000, true);
        near(rig.master()[0], kCenter, 1e-5, "a muted channel does not play (only the other one is heard)");
        Rig solo; solo.setClip(0, dc(10)); solo.setClip(1, dc(10)); solo.setClip(2, dc(10)); solo.on(0, 0); solo.on(1, 0); solo.on(2, 0);
        auto s = solo.project.channels[2]; s.solo = true; solo.project.setChannel(2, s);
        solo.run(1000, true);
        near(solo.master()[0], kCenter, 1e-5, "solo plays only the soloed channel");
        Rig both; both.setClip(0, dc(10)); both.setClip(1, dc(10)); both.on(0, 0); both.on(1, 0);
        auto m = both.project.channels[0]; m.solo = true; m.mute = true; both.project.setChannel(0, m);
        auto n = both.project.channels[1]; n.solo = true; both.project.setChannel(1, n);
        both.run(1000, true);
        near(both.master()[0], kCenter, 1e-5, "mute beats solo");
    }
    {   // Muting while a long sound rings fades it out quickly, without a click.
        Rig rig; rig.setClip(0, dc(48000 * 3)); rig.on(0, 0);
        rig.run(6000, true);
        auto c = rig.project.channels[0]; c.mute = true; rig.project.setChannel(0, c); rig.publish();
        const std::size_t at = rig.length();
        rig.run(6000, true);
        check(peakOf(rig.master(), at + 2500, at + 6000) < 1e-3, "a muted channel stops ringing within a few milliseconds");
        double largestStep = 0; for (std::size_t i = at; i < at + 3000; ++i) largestStep = std::max(largestStep, static_cast<double>(std::abs(rig.master()[i] - rig.master()[i - 1])));
        check(largestStep < 0.02, "...gently (largest step " + std::to_string(largestStep) + ")");
    }
    {   // Output routing.
        Rig rig; for (int c = 0; c < 3; ++c) rig.setClip(c, dc(10));
        rig.project.addChannel("x", ""); rig.setClip(3, dc(10));
        for (int c = 0; c < 4; ++c) rig.on(c, 0);
        const int outputs[4] = {2, masterOutput, 5, 0};
        for (int c = 0; c < 4; ++c) { auto ch = rig.project.channels[static_cast<std::size_t>(c)]; ch.output = static_cast<std::int16_t>(outputs[c]); rig.project.setChannel(c, ch); }
        rig.run(100, true, 120.0, 4);
        near(rig.left[2][0], kCenter, 1e-5, "channel routed to track 3 lands on bus 2");
        near(rig.left[0][0], kCenter, 1e-5, "channel routed to track 1 lands on bus 0");
        near(rig.master()[0], 2 * kCenter, 1e-5, "the master-routed channel and the one routed to a track that does not exist (track 6 of 4) both land on the master");
        Rig more; for (int c = 0; c < 3; ++c) more.setClip(c, dc(10));
        more.on(2, 0); auto ch = more.project.channels[2]; ch.output = 5; more.project.setChannel(2, ch);
        more.run(100, true, 120.0, 8);
        near(more.left[5][0], kCenter, 1e-5, "with eight tracks, track 6 exists and gets the sound");
        check(RackPlayer::busFor(-1, 4) == RackPlayer::masterBus && RackPlayer::busFor(3, 4) == 3 && RackPlayer::busFor(4, 4) == RackPlayer::masterBus
              && RackPlayer::busFor(15, 16) == 15 && RackPlayer::busFor(99, 16) == RackPlayer::masterBus, "bus mapping");
    }
    {   // Choke groups: a closed hat cuts the open hat.
        for (int group : {0, 1}) {
            Rig rig; rig.setClip(0, dc(40000, 48000.0, 1.0f)); rig.setClip(1, dc(40000, 48000.0, 0.25f));
            rig.on(0, 0); rig.on(1, 2);
            auto a = rig.project.channels[0]; a.chokeGroup = static_cast<std::uint8_t>(group); rig.project.setChannel(0, a);
            auto b = rig.project.channels[1]; b.chokeGroup = static_cast<std::uint8_t>(group); rig.project.setChannel(1, b);
            rig.run(12000 + 4000, true);
            const double late = rig.master()[12000 + 3500];
            if (group == 0) near(late, kCenter * 1.25, 1e-3, "without a choke group the open hat keeps ringing under the closed hat");
            else near(late, kCenter * 0.25, 2e-3, "with a choke group the closed hat cuts the open hat off");
        }
        Rig other; other.setClip(0, dc(40000)); other.setClip(1, dc(40000, 48000.0, 0.25f)); other.on(0, 0); other.on(1, 2);
        auto a = other.project.channels[0]; a.chokeGroup = 1; other.project.setChannel(0, a);
        auto b = other.project.channels[1]; b.chokeGroup = 2; other.project.setChannel(1, b);
        other.run(12000 + 4000, true);
        near(other.master()[12000 + 3500], kCenter * 1.25, 1e-3, "different choke groups do not cut each other");
    }
}

static void auditionTests() {
    Rig rig; rig.setClip(0, dc(100)); rig.publish();
    rig.player.audition(*rig.snap, 0, 1.0f, rig.clips[0].load());
    rig.run(200, false);
    near(rig.master()[3], kCenter, 1e-5, "an audition sounds while the transport is stopped");
    Rig muted; muted.setClip(0, dc(100));
    auto c = muted.project.channels[0]; c.mute = true; muted.project.setChannel(0, c); muted.publish();
    muted.player.audition(*muted.snap, 0, 0.5f, muted.clips[0].load());
    muted.run(200, false);
    near(muted.master()[3], 0.5 * kCenter, 1e-5, "...even on a muted channel, at the velocity given");
    Rig bad; bad.setClip(0, dc(100)); bad.publish();
    bad.player.audition(*bad.snap, 0, std::nanf(""), bad.clips[0].load());
    bad.player.audition(*bad.snap, 0, 0.0f, bad.clips[0].load());
    bad.player.audition(*bad.snap, 9, 1.0f, bad.clips[0].load());
    bad.player.audition(*bad.snap, -1, 1.0f, bad.clips[0].load());
    bad.player.audition(*bad.snap, 0, 1.0f, nullptr);
    check(bad.player.activeVoices() == 0, "nonsense auditions do not even take a voice");
    bad.player.audition(*bad.snap, 0, -0.5f, bad.clips[0].load());
    bad.player.audition(*bad.snap, 0, HUGE_VALF, bad.clips[0].load());
    bad.player.audition(*bad.snap, 0, -HUGE_VALF, bad.clips[0].load());
    bad.run(200, false);
    bool clean = true; for (float v : bad.master()) clean = clean && v == 0.0f;
    // (an infinite velocity is not a number the player can use, so it is refused like NaN)
    check(clean, "nonsense auditions are silent: no NaN, no infinity, nothing");
    Rig over; over.setClip(0, dc(100)); over.publish();
    over.player.audition(*over.snap, 0, 7.0f, over.clips[0].load());
    over.run(50, false);
    near(over.master()[3], kCenter, 1e-5, "a velocity above 1 plays at full level, not louder");
}

static void stopTests() {
    {   // The transport going quiet (process called with running = false) releases every sound too.
        Rig rig; rig.setClip(0, dc(48000 * 2)); rig.on(0, 0);
        rig.run(6000, true);
        check(rig.player.activeVoices() == 1, "a long sample is ringing");
        const std::size_t at = rig.length();
        rig.run(4800, false);
        check(peakOf(rig.master(), at + 2400, at + 4800) < 1e-3 && rig.player.activeVoices() == 0,
              "stopping the transport fades a ringing sample out within about 50 ms");
        double largestStep = 0; for (std::size_t i = at; i < at + 2400; ++i) largestStep = std::max(largestStep, static_cast<double>(std::abs(rig.master()[i] - rig.master()[i - 1])));
        check(largestStep < 0.02, "...without a click (largest step " + std::to_string(largestStep) + ")");
        check(rig.player.currentStep() == -1, "...and the playhead clears");
    }
    Rig rig; rig.setClip(0, dc(48000 * 2)); rig.on(0, 0);
    rig.run(6000, true);
    rig.player.stop();
    const std::size_t at = rig.length();
    rig.run(4800, false);
    check(peakOf(rig.master(), at + 2400, at + 4800) < 1e-3 && rig.player.activeVoices() == 0, "stop fades a ringing sample out within about 50 ms");
    double largestStep = 0; for (std::size_t i = at; i < at + 2400; ++i) largestStep = std::max(largestStep, static_cast<double>(std::abs(rig.master()[i] - rig.master()[i - 1])));
    check(largestStep < 0.02, "...without a click (largest step " + std::to_string(largestStep) + ")");
    check(rig.player.currentStep() == -1, "stop clears the playhead");
}

static void independenceTests() {
    // A busy rack gives bit-identical audio whatever the block size.
    auto build = [](Rig& rig) {
        rig.project.setPatternLength(0, 32); rig.project.setSwing(0.37f);
        std::mt19937 gen(11);
        std::vector<float> noise(3000); std::uniform_real_distribution<float> d(-1, 1); for (auto& v : noise) v = d(gen);
        while (rig.project.channelCount < 6) rig.project.addChannel("x", "");
        for (int c = 0; c < 6; ++c) {
            rig.setClip(c, makeClip(1500 + 300 * static_cast<std::size_t>(c), 44100.0 + 1000.0 * c, [&noise, c](std::size_t i) { return noise[(i + static_cast<std::size_t>(c) * 97) % noise.size()]; }));
            auto ch = rig.project.channels[static_cast<std::size_t>(c)]; ch.pan = (c - 2.5f) / 3.0f; ch.volume = 0.5f + 0.08f * c; ch.output = static_cast<std::int16_t>(c % 3 - 1); ch.chokeGroup = static_cast<std::uint8_t>(c % 2 ? 1 : 0);
            rig.project.setChannel(c, ch);
            for (int s = 0; s < 32; ++s) if ((s * 7 + c * 3) % 5 < 2) {
                rig.on(c, s, 20 + (s * 13 + c) % 100);
                rig.project.setStepField(0, c, s, StepField::pan, (s * 5) % 127 - 63);
                rig.project.setStepField(0, c, s, StepField::pitch, (s * 3 + c) % 49 - 24);
                rig.project.setStepField(0, c, s, StepField::probability, 40 + (s * 11) % 61);
                if ((s + c) % 3 == 0) {
                    rig.project.setStepField(0, c, s, StepField::gate, (s * 17) % 100 + 1);
                    rig.project.setStepField(0, c, s, StepField::nudge, (s * 29 + c) % 101);
                    rig.project.setStepField(0, c, s, StepField::ratchet, 1 + (s + c) % 4);
                }
            }
        }
    };
    Rig reference; build(reference); reference.run(48000 * 2, true, 140.0, 4, 512);
    check(!onsets(reference.master(), 0.01f).empty(), "the busy rack makes sound");
    for (int block : {1, 7, 64, 333, 4096}) {
        Rig other; build(other); other.run(48000 * 2, true, 140.0, 4, block);
        bool same = true; for (std::size_t b = 0; b < reference.left.size(); ++b) same = same && reference.left[b] == other.left[b] && reference.right[b] == other.right[b];
        check(same, "blocks of " + std::to_string(block) + " give exactly the same audio as blocks of 512");
    }
}

// Gate, nudge and ratchets. At 120 BPM and 48 kHz a step is 6000 samples.
static void stepTimingTests() {
    auto set = [](Rig& rig, int c, int s, StepField f, int v) { rig.project.setStepField(0, c, s, f, v); };
    {   // Nudge delays a step by a percent of a step, up to a whole step.
        Rig rig; rig.setClip(0, dc(10)); rig.on(0, 0); rig.on(0, 4);
        set(rig, 0, 0, StepField::nudge, 50); set(rig, 0, 4, StepField::nudge, 100);
        rig.run(48000, true);
        const auto hits = onsets(rig.master());
        check(hits == std::vector<std::size_t>{3000, 30000}, "nudge 50% plays half a step late and 100% a whole step late");
    }
    {   // Ratchets split the step evenly; a nudge moves every hit.
        Rig rig; rig.setClip(0, dc(10)); rig.on(0, 0); rig.on(0, 8);
        set(rig, 0, 0, StepField::ratchet, 3);
        set(rig, 0, 8, StepField::ratchet, 4); set(rig, 0, 8, StepField::nudge, 25);
        rig.run(60000, true);
        const auto hits = onsets(rig.master());
        check(hits == std::vector<std::size_t>{0, 2000, 4000, 49500, 51000, 52500, 54000}, "three and four ratchet hits land evenly inside their steps");
    }
    {   // Gate: full plays the sample to its end, 50% releases it half a step in.
        Rig full; full.setClip(0, dc(48000)); full.on(0, 0); full.run(6000, true);
        check(full.master()[5990] > 0.6f, "a full gate keeps the sample playing");
        Rig half; half.setClip(0, dc(48000)); half.on(0, 0); set(half, 0, 0, StepField::gate, 50); half.run(6000, true);
        check(half.master()[2990] > 0.6f && std::abs(half.master()[4500]) < 0.001f, "a 50% gate releases the hit half a step in");
    }
    {   // With ratchets the gate is a share of the time between hits.
        Rig rig; rig.setClip(0, dc(48000)); rig.on(0, 0);
        set(rig, 0, 0, StepField::ratchet, 2); set(rig, 0, 0, StepField::gate, 50); rig.run(6000, true);
        check(rig.master()[1400] > 0.6f && std::abs(rig.master()[2950]) < 0.01f && rig.master()[3010] > 0.6f,
              "each of two ratchet hits is released a quarter of a step after it starts");
    }
    {   // One chance roll decides the whole step: all four hits or none.
        Rig rig; rig.setClip(0, dc(10)); rig.on(0, 0); rig.on(0, 8);
        for (int s : {0, 8}) { set(rig, 0, s, StepField::ratchet, 4); set(rig, 0, s, StepField::probability, 50); }
        const double step = 48000.0 * 60.0 / (1000.0 * 4.0);   // 720 samples at 1000 BPM
        rig.run(static_cast<int>(step * 16 * 20), true, 1000.0);
        std::map<long long, int> perStep;
        for (const auto at : onsets(rig.master())) ++perStep[static_cast<long long>(static_cast<double>(at) / step)];
        bool whole = !perStep.empty() && perStep.size() < 40;
        for (const auto& [index, count] : perStep) whole = whole && count == 4;
        check(whole, "ratchets of a step that may miss play all together or not at all (" + std::to_string(perStep.size()) + " of 40 steps played)");
    }
    {   // Muting a channel drops its hits still waiting for their nudge.
        Rig rig; rig.setClip(0, dc(10)); rig.on(0, 0); set(rig, 0, 0, StepField::nudge, 50);
        rig.run(1000, true);
        auto ch = rig.project.channels[0]; ch.mute = true; rig.project.setChannel(0, ch); rig.publish();
        rig.run(5000, true);
        check(onsets(rig.master()).empty() && rig.player.pendingHits() == 0, "a hit muted before its nudge time is not played");
    }
    {   // Stopping drops waiting hits, so nothing plays after the transport stops.
        Rig rig; rig.setClip(0, dc(10)); rig.on(0, 0); set(rig, 0, 0, StepField::nudge, 80);
        rig.run(1000, true);
        rig.run(10000, false);
        check(onsets(rig.master()).empty() && rig.player.pendingHits() == 0, "stop drops hits waiting for their nudge time");
        Rig other; other.setClip(0, dc(10)); other.on(0, 0); set(other, 0, 0, StepField::ratchet, 4);
        other.run(1000, true); other.player.stop(); other.run(10000, false);
        check(onsets(other.master()).size() == 1 && other.player.pendingHits() == 0, "stop() drops the rest of a ratchet");
    }
    {   // The Song's timeline path: a hit due on sample 100 with half a step of nudge plays on sample 3100.
        Rig rig; rig.setClip(0, dc(10)); rig.on(0, 0); set(rig, 0, 0, StepField::nudge, 50); set(rig, 0, 0, StepField::ratchet, 2); rig.publish();
        std::array<std::vector<float>, RackPlayer::busCount> bl, br; std::array<float*, RackPlayer::busCount> pl{}, pr{};
        for (std::size_t b = 0; b < bl.size(); ++b) { bl[b].assign(8000, 0.0f); br[b].assign(8000, 0.0f); pl[b] = bl[b].data(); pr[b] = br[b].data(); }
        const RackPlayer::TimelineHit hit{100, 0, 0};
        rig.player.processTimeline(*rig.snap, rig.clips, true, &hit, 1, 120.0, 4, 8000, pl.data(), pr.data());
        check(onsets(bl[RackPlayer::masterBus]) == std::vector<std::size_t>{3100, 6100}, "timeline hits are nudged and ratcheted at the song's tempo");
    }
    {   // A full rack of nudged four-hit ratchets stays inside the fixed queue and voice pool.
        Rig rig; rig.project.setPatternLength(0, 16);
        while (rig.project.channelCount < maxChannels) rig.project.addChannel("x", "");
        for (int c = 0; c < maxChannels; ++c) {
            rig.setClip(c, dc(200));
            for (int s = 0; s < 16; ++s) { rig.on(c, s); set(rig, c, s, StepField::ratchet, 4); set(rig, c, s, StepField::nudge, 100); }
        }
        int most = 0;
        rig.publish();
        for (int block = 0; block < 60; ++block) { rig.run(256, true, 1000.0); most = std::max(most, rig.player.pendingHits()); }
        check(most > 0 && most <= RackPlayer::maxPending && rig.player.activeVoices() <= RackPlayer::voiceCount
                  && rig.player.droppedHits() == 0,
              "the hit queue is bounded (" + std::to_string(most) + " waiting at most) and keeps every hit");
    }
}

// A sliced channel (T2-01) plays a view of its file: from the slice's first frame, and only as long as the slice.
static void sliceTests() {
    const auto source = makeClip(1000, 48000.0, [](std::size_t i) { return static_cast<float>(i) / 1000.0f; },
                                 [](std::size_t i) { return -static_cast<float>(i) / 1000.0f; });
    const auto view = drumSliceView(source, {200, 300});
    check(view != nullptr && view->frames == 100 && view->sliceSource == source && view->left.empty(), "a slice is a view of its source's PCM");
    Rig rig; rig.keep.push_back(source);
    rig.clips[0].store(view.get());
    rig.on(0, 0);
    rig.run(400, true);
    near(rig.master()[0], 0.200 * kCenter, 1e-5, "a slice starts at its own first frame");
    near(rig.master()[50], 0.250 * kCenter, 1e-5, "and plays on through its source");
    near(rig.right[RackPlayer::masterBus][50], -0.250 * kCenter, 1e-5, "both channels come from the slice");
    near(peakOf(rig.master(), 101, 400), 0.0, 1e-6, "and it stops at the slice's end, not the source's");
    // Pitched up, the interpolation stays inside the slice: the source is loud past the slice, so a read there would show.
    const auto walled = makeClip(1000, 48000.0, [](std::size_t i) { return i < 300 ? static_cast<float>(i) / 1000.0f : 10.0f; });
    const auto inner = drumSliceView(walled, {200, 300});
    Rig pitched; pitched.keep.push_back(walled);
    pitched.clips[0].store(inner.get());
    pitched.on(0, 0);
    pitched.project.setStepField(0, 0, 0, StepField::pitch, 7);
    pitched.run(400, true);
    double highest = 0;
    for (std::size_t i = 0; i < 400; ++i) highest = std::max(highest, static_cast<double>(pitched.master()[i]));
    check(highest < 0.5, "a pitched slice never reads past its end");
}

// A key map (T2-01): each note plays the zone that holds it, pitched from the zone's root; other notes are silent.
static void keyZoneTests() {
    const auto source = makeClip(1000, 48000.0, [](std::size_t i) { return static_cast<float>(i) / 1000.0f; });
    auto map = std::make_shared<SessionAudioClip>();
    map->sampleRate = 48000.0; map->channels = 1; map->frames = 1000;
    auto zones = std::make_shared<std::vector<SampleKeyZone>>();
    zones->push_back({60, 60, 60, drumSliceView(source, {200, 300})});
    zones->push_back({61, 61, 61, drumSliceView(source, {500, 600})});
    zones->push_back({62, 72, 62, drumSliceView(source, {700, 800})});
    map->keyZones = zones;
    Rig rig; rig.keep.push_back(source); rig.keep.push_back(map);
    rig.clips[0].store(map.get());
    const auto at = [&](int step, int pitch) { rig.on(0, step); rig.project.setStepField(0, 0, step, StepField::pitch, pitch); };
    at(0, 0); at(4, 1); at(8, 14); at(12, 3);   // 120 BPM at 48 kHz: a step every 6000 samples
    rig.run(80000, true);
    near(rig.master()[0], 0.200 * kCenter, 1e-5, "the base key plays its zone from the zone's first frame");
    near(rig.master()[24050], 0.550 * kCenter, 1e-5, "the next key plays the next zone, at its own pitch");
    near(peakOf(rig.master(), 24101, 48000), 0.0, 1e-6, "a zone stops at its own end");
    near(peakOf(rig.master(), 48000, 72000), 0.0, 1e-6, "a note on no zone is silent");
    near(rig.master()[72010], (700.0 + 10.0 * std::exp2(1.0 / 12.0)) / 1000.0 * kCenter, 1e-4, "a wider zone is pitched from its root");

    Rig preview; preview.keep.push_back(source); preview.keep.push_back(map);
    preview.publish();
    preview.player.audition(*preview.snap, 0, 1.0f, map.get(), 30);
    preview.run(200, false);
    near(peakOf(preview.master(), 0, 200), 0.0, 1e-6, "auditioning a key with no zone is silent");
    preview.player.audition(*preview.snap, 0, 1.0f, map.get(), 1);
    preview.run(200, false);
    near(preview.master()[200], 0.500 * kCenter, 1e-5, "auditioning a key plays its zone");
}

// SoundFont (T2-02): a channel whose clip carries an SF2 plays the preset's zones for the note, the step's velocity
// scales it once (and picks zones), the gate releases it, and the voice frees itself after the preset's own release.
static void soundFontTests() {
    const auto bytes = sf2_test::makeFont();
    const auto parsed = alien::sf2::parse(bytes);
    check(parsed.has_value(), "the test SoundFont parses");
    if (!parsed) return;
    auto clip = std::make_shared<SessionAudioClip>();
    clip->sampleRate = 48000.0; clip->channels = 1;
    clip->soundFont = std::make_shared<const alien::sf2::File>(*parsed);
    clip->soundFontPreset = 0;

    Rig rig; rig.keep.push_back(clip);
    rig.clips[0].store(clip.get());
    rig.on(0, 0, 127);                                         // note 60, full velocity: zone A
    rig.on(0, 4, 40);                                          // the same note, quieter
    rig.run(90000, true);                                      // a step every 6000 samples; the pattern repeats at 96000
    const double loud = peakOf(rig.master(), 100, 5000), soft = peakOf(rig.master(), 24100, 29000);
    check(loud > 0.05, "a SoundFont note sounds (peak " + std::to_string(loud) + ")");
    check(soft > 0.0 && loud > 2.0 * soft, "a quieter step is quieter, scaled once");
    near(peakOf(rig.master(), 70000, 90000), 0.0, 1e-4, "the notes have ended and nothing is left sounding");
    check(rig.player.activeVoices() == 0, "every SoundFont voice freed itself after its release");

    // Key 90 at velocity 40 is outside zone B's velocity range (64 and up); at velocity 100 it sounds.
    Rig quiet; quiet.keep.push_back(clip); quiet.clips[0].store(clip.get());
    quiet.on(0, 0, 40); quiet.project.setStepField(0, 0, 0, StepField::pitch, 30);
    quiet.run(20000, true);
    near(peakOf(quiet.master(), 0, 20000), 0.0, 1e-6, "a key outside the velocity range of its zone is silent");
    Rig firm; firm.keep.push_back(clip); firm.clips[0].store(clip.get());
    firm.on(0, 0, 100); firm.project.setStepField(0, 0, 0, StepField::pitch, 30);
    firm.run(20000, true);
    check(peakOf(firm.master(), 100, 5000) > 0.05, "the same key at velocity 100 sounds zone B");

    // Auditioning a held key sounds until released.
    Rig preview; preview.keep.push_back(clip);
    preview.publish();
    preview.player.audition(*preview.snap, 0, 1.0f, clip.get(), 9, true);   // note 69 = sample A's own pitch
    preview.run(4000, false);
    check(peakOf(preview.master(), 2000, 4000) > 0.05, "an audition sounds");
    preview.player.audition(*preview.snap, 0, 0.0f, clip.get(), 9);
    preview.run(96000, false);
    check(preview.player.activeVoices() == 0, "releasing the audition frees the voice");
}

// Granular (T2-01): while a note is held, windowed grains are read from around the position, at the note's pitch, so
// a short sample sounds for as long as the note does; nothing is allocated on the way.
static void granularTests() {
    const auto ramp = makeClip(1000, 48000.0, [](std::size_t i) { return static_cast<float>(i) / 1000.0f; });
    const auto play = [&](const Granular& g, int samples) {
        auto rig = std::make_unique<Rig>();
        rig->setClip(0, ramp);
        auto channel = rig->project.channels[0]; channel.granular = g;
        check(rig->project.setChannel(0, channel) || !g.on, "the channel takes the granular settings");
        rig->on(0, 0);
        rig->run(samples, true);
        return rig;
    };
    {
        Granular g; g.on = true; g.position = 0.5f; g.grainMs = 10.0f; g.density = 100.0f; g.spray = 0.0f;
        const auto rig = play(g, 30000);
        // The first grain starts at frame 499.5 (half of the last frame) and reaches the top of its window after 240 samples.
        near(rig->master()[240], 0.7395 * kCenter, 1e-3, "a grain reads from the position, at full level mid-window");
        near(rig->master()[0], 0.0, 1e-6, "a grain fades in from silence");
        check(peakOf(rig->master(), 3000, 5000) > 0.2, "grains keep a 1000-frame sample sounding while the note is held");
        near(peakOf(rig->master(), 20000, 30000), 0.0, 1e-3, "the note's end releases the grains");
    }
    {
        Granular end; end.on = true; end.position = 1.0f; end.grainMs = 10.0f; end.spray = 0.0f;
        const auto rig = play(end, 1000);
        near(rig->master()[240], 0.760 * kCenter, 1e-3, "the end position uses the last full grain window");
        end.grainMs = 80.0f;
        const auto shortSample = play(end, 1000);
        near(shortSample->master()[500], 0.500 * kCenter, 1e-3, "a grain longer than the source uses a shorter window");
    }
    {
        Granular off; off.on = false;
        const auto rig = play(off, 3000);
        near(peakOf(rig->master(), 1100, 3000), 0.0, 1e-6, "off, the sample plays once and stops at its end");
    }
    {   // Dense, long, sprayed grains through many blocks allocate nothing.
        Granular g; g.on = true; g.position = 0.3f; g.grainMs = 500.0f; g.density = 100.0f; g.spray = 1.0f;
        Rig rig; rig.setClip(0, ramp);
        auto channel = rig.project.channels[0]; channel.granular = g; rig.project.setChannel(0, channel);
        for (int s = 0; s < 16; ++s) rig.on(0, s);
        rig.publish();
        std::array<std::vector<float>, RackPlayer::busCount> bl, br; std::array<float*, RackPlayer::busCount> pl{}, pr{};
        for (std::size_t b = 0; b < bl.size(); ++b) { bl[b].assign(512, 0.0f); br[b].assign(512, 0.0f); pl[b] = bl[b].data(); pr[b] = br[b].data(); }
        const auto before = allocations;
        double peak = 0;
        for (int block = 0; block < 200; ++block) {
            for (auto& bus : bl) std::fill(bus.begin(), bus.end(), 0.0f);
            for (auto& bus : br) std::fill(bus.begin(), bus.end(), 0.0f);
            const auto was = allocations;
            rig.player.process(*rig.snap, rig.clips, true, 120.0, 4, 512, pl.data(), pr.data());
            if (allocations != was) std::printf("granular block %d allocated %zu\n", block, allocations - was);
            for (int i = 0; i < 512; ++i) peak = std::max(peak, static_cast<double>(std::abs(bl[RackPlayer::masterBus][static_cast<std::size_t>(i)])));
        }
        const auto made = allocations - before;   // read before check() builds its message
        check(made == 0, "granular playback makes no heap allocations");
        check(std::isfinite(peak) && peak > 0.05 && peak < 4.0, "overlapping grains stay near one grain's level");
    }
}

// Sample shape (PARITY-28): the sample's start, reverse, fine tune, AHDSR envelope and one-pole filter, all set up when the
// note starts and followed by the render loop, with no allocation. The default shape plays the sample exactly as before.
static void sampleShapeTests() {
    const auto ramp = makeClip(1000, 48000.0, [](std::size_t i) { return static_cast<float>(i) / 1000.0f; });
    const auto flat = makeClip(48000, 48000.0, [](std::size_t) { return 1.0f; });
    const auto play = [&](const std::shared_ptr<SessionAudioClip>& clip, const SampleShape& shape, int samples) {
        auto rig = std::make_unique<Rig>();
        rig->setClip(0, clip);
        auto channel = rig->project.channels[0]; channel.shape = shape;
        check(rig->project.setChannel(0, channel) || shape.isDefault(), "the channel takes the sample shape");
        rig->on(0, 0);
        rig->run(samples, true);
        return rig;
    };
    {
        const auto plain = play(ramp, SampleShape{}, 1200);
        near(plain->master()[100], 0.100 * kCenter, 1e-4, "the default shape plays the sample as it always did");
        near(plain->master()[999], 0.999 * kCenter, 1e-4, "... to its last frame");
        near(peakOf(plain->master(), 1010, 1200), 0.0, 1e-6, "... and stops");
    }
    {   // Start: half the sample is skipped.
        SampleShape shape; shape.start = 0.5f;
        const auto rig = play(ramp, shape, 1200);
        near(rig->master()[0], 0.500 * kCenter, 1e-4, "a start of 50% begins halfway into the sample");
        near(rig->master()[100], 0.600 * kCenter, 1e-4, "... and plays on from there");
        near(peakOf(rig->master(), 510, 1200), 0.0, 1e-6, "... to the sample's end");
    }
    {   // Reverse: from the last frame back to the first.
        SampleShape shape; shape.reverse = true;
        const auto rig = play(ramp, shape, 1200);
        near(rig->master()[0], 0.999 * kCenter, 1e-4, "reverse begins at the sample's last frame");
        near(rig->master()[100], 0.899 * kCenter, 1e-4, "... and plays backwards");
        near(peakOf(rig->master(), 1010, 1200), 0.0, 1e-6, "... until the first frame");
        shape.start = 0.5f;
        const auto trimmed = play(ramp, shape, 1200);
        near(trimmed->master()[0], 0.999 * kCenter, 1e-4, "reverse with a start still begins at the end");
        near(peakOf(trimmed->master(), 505, 1200), 0.0, 1e-6, "... and stops where the start is");
    }
    {   // Fine tune: 100 cents up plays one semitone faster.
        SampleShape shape; shape.fineCents = 100.0f;
        const auto rig = play(ramp, shape, 600);
        near(rig->master()[100], 0.1059463 * kCenter, 2e-4, "100 cents up reads one semitone faster");
    }
    {   // Loop points: held, the sample repeats between 25% and 75% of its length (frames 250 to 750 of the ramp).
        SampleShape shape; shape.loop = true; shape.loopStart = 0.25f; shape.loopEnd = 0.75f;
        const auto rig = play(ramp, shape, 12000);
        near(rig->master()[100], 0.100 * kCenter, 1e-4, "a loop plays the sample from the start");
        near(rig->master()[800], 0.300 * kCenter, 1e-4, "... wraps to the loop start at the loop end");
        near(rig->master()[1250], 0.250 * kCenter, 1e-4, "... and again each time round");
        near(rig->master()[4000], 0.500 * kCenter, 1e-4, "... for as long as the note is held");
        near(peakOf(rig->master(), 9000, 12000), 0.0, 1e-3, "... and ends with the note's release");
        shape.pingPong = true;
        const auto bounce = play(ramp, shape, 4000);
        near(bounce->master()[800], 0.700 * kCenter, 1e-4, "back and forth: past the loop end the sample plays backwards");
        near(bounce->master()[1300], 0.300 * kCenter, 1e-4, "... and forwards again at the loop start");
        shape.pingPong = false; shape.crossfadeMs = 10.0f;
        const auto seam = play(ramp, shape, 1000);
        near(seam->master()[749], 0.250 * kCenter, 3e-3, "a seam crossfade blends the loop's start into its end");
        shape.crossfadeMs = 0.0f;
        const auto hard = play(ramp, shape, 1000);
        near(hard->master()[749], 0.749 * kCenter, 1e-4, "without it the seam is hard");
        SampleShape backwards; backwards.loop = true; backwards.reverse = true;
        check(!backwards.valid(), "a reversed loop is not a valid shape");
        SampleShape inverted; inverted.loop = true; inverted.loopStart = 0.6f; inverted.loopEnd = 0.5f;
        check(!inverted.valid(), "a loop ends after it starts");
    }
    {   // Envelope: a 10 ms attack ramps the level up over 480 samples.
        SampleShape shape; shape.envelope = true; shape.attackMs = 10.0f;
        const auto rig = play(flat, shape, 4000);
        near(rig->master()[239], 0.5 * kCenter, 4e-3, "an attack of 10 ms is half way after 5 ms");
        near(rig->master()[2000], 1.0 * kCenter, 1e-3, "... and full after it");
    }
    {   // Decay to a sustain level, held while the note plays.
        SampleShape shape; shape.envelope = true; shape.decayMs = 10.0f; shape.sustain = 0.5f;
        const auto rig = play(flat, shape, 4000);
        near(rig->master()[240], 0.75 * kCenter, 4e-3, "a decay to 50% is three quarters of the way down after half its time");
        near(rig->master()[3000], 0.5 * kCenter, 1e-3, "... and holds the sustain level");
    }
    {   // Release: after the gate the level falls over the release time instead of the default fade.
        SampleShape shape; shape.envelope = true; shape.releaseMs = 100.0f;
        Rig rig; rig.setClip(0, flat);
        auto channel = rig.project.channels[0]; channel.shape = shape; rig.project.setChannel(0, channel);
        rig.on(0, 0);
        rig.project.setStepField(rig.project.selectedPattern, 0, 0, StepField::gate, 50);
        rig.run(24000, true);
        const auto gateEnd = 3000;   // half of a sixteenth (6000 samples at 120 bpm)
        near(rig.master()[100], 1.0 * kCenter, 1e-3, "the envelope holds full level while the gate is open");
        check(rig.master()[gateEnd + 1000] < 0.9 * kCenter && rig.master()[gateEnd + 1000] > 0.1 * kCenter, "a 100 ms release is still falling a few ms after the gate");
        near(rig.master()[23000], 0.0, 2e-3, "... and gone after the release time");
    }
    {   // Filter: a low-pass at 100 Hz removes the top of a Nyquist-rate wave; a high-pass removes a constant level.
        const auto alternating = makeClip(48000, 48000.0, [](std::size_t i) { return i % 2 == 0 ? 1.0f : -1.0f; });
        SampleShape low; low.filter = SampleShape::filterLowPass; low.cutoff = 100.0f;
        check(peakOf(play(alternating, low, 4000)->master(), 100, 4000) < 0.02, "a 100 Hz low-pass removes a wave at half the sample rate");
        SampleShape high; high.filter = SampleShape::filterHighPass; high.cutoff = 1000.0f;
        check(peakOf(play(flat, high, 12000)->master(), 6000, 12000) < 0.001, "a high-pass removes a constant level once it settles");
        SampleShape open; open.filter = SampleShape::filterLowPass; open.cutoff = 20000.0f;
        near(play(flat, open, 4000)->master()[3000], 1.0 * kCenter, 1e-3, "a low-pass at 20 kHz passes a constant level");
    }
    {   // A shaped note, with the envelope and filter running through many blocks, allocates nothing.
        SampleShape shape; shape.reverse = true; shape.start = 0.1f; shape.fineCents = 30.0f; shape.envelope = true; shape.attackMs = 5.0f;
        shape.decayMs = 50.0f; shape.sustain = 0.6f; shape.filter = SampleShape::filterLowPass; shape.cutoff = 2000.0f;
        Rig rig; rig.setClip(0, flat);
        auto channel = rig.project.channels[0]; channel.shape = shape; rig.project.setChannel(0, channel);
        for (int s = 0; s < 16; ++s) rig.on(0, s);
        rig.publish();
        std::array<std::vector<float>, RackPlayer::busCount> bl, br; std::array<float*, RackPlayer::busCount> pl{}, pr{};
        for (std::size_t b = 0; b < bl.size(); ++b) { bl[b].assign(512, 0.0f); br[b].assign(512, 0.0f); pl[b] = bl[b].data(); pr[b] = br[b].data(); }
        const auto before = allocations;
        double peak = 0;
        for (int block = 0; block < 200; ++block) {
            for (auto& bus : bl) std::fill(bus.begin(), bus.end(), 0.0f);
            for (auto& bus : br) std::fill(bus.begin(), bus.end(), 0.0f);
            rig.player.process(*rig.snap, rig.clips, true, 120.0, 4, 512, pl.data(), pr.data());
            for (int i = 0; i < 512; ++i) peak = std::max(peak, static_cast<double>(std::abs(bl[RackPlayer::masterBus][static_cast<std::size_t>(i)])));
        }
        const auto made = allocations - before;
        check(made == 0, "shaped playback makes no heap allocations");
        check(std::isfinite(peak) && peak > 0.05 && peak < 4.0, "shaped notes stay near the sample's level");
    }
}

// Resynthesis (T2-01): the analysis finds a sample's pitch and harmonic levels; the player sums sines at the note's
// pitch while it is held, from any key, without allocating.
static void resynthesisTests() {
    constexpr double twoPi = 6.283185307179586;
    const auto tone = makeClip(48000, 48000.0, [&](std::size_t i) {
        const double t = static_cast<double>(i) / 48000.0;
        return static_cast<float>(0.5 * std::sin(twoPi * 220.0 * t) + 0.25 * std::sin(twoPi * 440.0 * t + 1.0) + 0.1 * std::sin(twoPi * 660.0 * t + 2.0));
    });
    {
        const auto found = alien::resynthesis::analyse(*tone, 0.5);
        check(found.found() && std::abs(found.fundamental - 220.0) < 0.5, "the analysis finds a 220 Hz pitch");
        near(found.partials[0], 0.5, 0.01, "the first harmonic's level");
        near(found.partials[1], 0.25, 0.01, "the second harmonic's level");
        near(found.partials[2], 0.1, 0.01, "the third harmonic's level");
        near(found.partials[3], 0.0, 0.01, "an absent harmonic is near silent");
        const auto stereo = makeClip(48000, 48000.0, [](std::size_t i) { return static_cast<float>(0.4 * std::sin(twoPi * 110.0 * static_cast<double>(i) / 48000.0)); },
                                     [](std::size_t i) { return static_cast<float>(0.4 * std::sin(twoPi * 110.0 * static_cast<double>(i) / 48000.0)); });
        const auto low = alien::resynthesis::analyse(*stereo, 0.2);
        check(low.found() && std::abs(low.fundamental - 110.0) < 0.3 && std::abs(low.partials[0] - 0.4f) < 0.01f, "a stereo sample is measured from both sides");
        check(!alien::resynthesis::analyse(*dc(48000, 48000.0, 0.0f), 0.5).found(), "silence has no pitch");
        std::mt19937 noise(7); std::uniform_real_distribution<float> spread(-0.5f, 0.5f);
        const auto hiss = makeClip(48000, 48000.0, [&](std::size_t) { return spread(noise); });
        check(!alien::resynthesis::analyse(*hiss, 0.5).found(), "noise has no clear pitch");
        check(!alien::resynthesis::analyse(*dc(500, 48000.0, 0.5f), 0.5).found(), "a sample too short to measure finds nothing");
    }
    const auto play = [&](const Resynthesis& r, int pitch, int samples) {
        auto rig = std::make_unique<Rig>();
        rig->setClip(0, tone);
        auto channel = rig->project.channels[0]; channel.resynthesis = r;
        check(rig->project.setChannel(0, channel), "the channel takes the resynthesis");
        rig->on(0, 0);
        rig->project.setStepField(rig->project.selectedPattern, 0, 0, StepField::pitch, pitch);
        rig->run(samples, true);
        return rig;
    };
    // Crossings upward through zero in [from, to): a pure tone's frequency.
    const auto rises = [](const std::vector<float>& x, std::size_t from, std::size_t to) {
        int n = 0; for (std::size_t i = from + 1; i < to; ++i) if (x[i - 1] < 0.0f && x[i] >= 0.0f) ++n; return n;
    };
    const auto measured = [](float fundamental, float first, float rest) {
        Resynthesis::Measurement m; m.position = 0.5f; m.fundamental = fundamental; m.partials.fill(rest); m.partials[0] = first;
        return Resynthesis::of(true, m);
    };
    const Resynthesis sine = measured(480.0f, 0.5f, 0.0f);
    {
        const auto rig = play(sine, 0, 24000);
        near(peakOf(rig->master(), 1000, 5000), 0.5 * kCenter, 0.01, "one partial plays at its measured level");
        check(rises(rig->master(), 1000, 5800) == 48, "at the measured pitch on the base key (480 Hz: 48 cycles in 0.1 s)");
        near(rig->master()[0], 0.0, 1e-3, "it starts from silence");
        check(peakOf(rig->master(), 1, 24) < 0.5 * kCenter * 0.3, "and fades in over 2 ms, so it does not click");
        near(peakOf(rig->master(), 12000, 24000), 0.0, 1e-3, "the note's end releases it");
    }
    {
        const auto rig = play(sine, 12, 6000);
        const int cycles = rises(rig->master(), 1000, 5800);
        check(cycles >= 95 && cycles <= 97, "an octave up plays twice the pitch (960 Hz: 96 cycles in 0.1 s)");
    }
    {
        const Resynthesis high = measured(5000.0f, 0.02f, 0.02f);
        const auto rig = play(high, 0, 6000);
        const double peak = peakOf(rig->master(), 0, 6000);
        check(std::isfinite(peak) && peak > 0.0 && peak <= 4 * 0.02 * kCenter + 1e-3, "harmonics past 0.45 of the rate are left out (4 of 32 play)");
    }
    {
        Resynthesis off = sine; off.on = false;
        const auto rig = play(off, 0, 6000);
        check(peakOf(rig->master(), 1000, 5000) > 0.3 * kCenter && rises(rig->master(), 1000, 5800) < 30, "off, the channel plays its 220 Hz sample as before");
    }
    {   // Every step, full partials, through many blocks: nothing is allocated.
        const Resynthesis full = measured(100.0f, 0.02f, 0.02f);
        Rig rig; rig.setClip(0, tone);
        auto channel = rig.project.channels[0]; channel.resynthesis = full; rig.project.setChannel(0, channel);
        for (int s = 0; s < 16; ++s) rig.on(0, s);
        rig.publish();
        std::array<std::vector<float>, RackPlayer::busCount> bl, br; std::array<float*, RackPlayer::busCount> pl{}, pr{};
        for (std::size_t b = 0; b < bl.size(); ++b) { bl[b].assign(512, 0.0f); br[b].assign(512, 0.0f); pl[b] = bl[b].data(); pr[b] = br[b].data(); }
        const auto before = allocations;
        double peak = 0;
        for (int block = 0; block < 400; ++block) {
            rig.player.process(*rig.snap, rig.clips, true, 120.0, 4, 512, pl.data(), pr.data());
            for (int i = 0; i < 512; ++i) peak = std::max(peak, static_cast<double>(std::abs(bl[RackPlayer::masterBus][static_cast<std::size_t>(i)])));
            for (std::size_t b = 0; b < bl.size(); ++b) { std::fill(bl[b].begin(), bl[b].end(), 0.0f); std::fill(br[b].begin(), br[b].end(), 0.0f); }   // the player adds
        }
        const auto made = allocations - before;
        check(made == 0, "resynthesis playback makes no heap allocations");
        check(std::isfinite(peak) && peak < 32 * 0.02 * 2 + 0.01, "200 000 samples later the partials have kept their level");
    }
    {   // A granular channel cannot also resynthesize.
        Project project = Project::createDefault();
        auto channel = project.channels[0]; channel.resynthesis = sine; channel.granular.on = true;
        check(!project.setChannel(0, channel), "granular and resynthesis together are refused");
    }
}

// A layer channel (T2-02) plays its member channels, each with its own sound and level, and makes no sound itself.
static void layerTests() {
    Rig rig;
    rig.setClip(0, dc(48000, 48000.0, 0.9f));   // the layer's own sample is not played
    rig.setClip(1, dc(48000, 48000.0, 0.2f));
    rig.setClip(2, dc(48000, 48000.0, 0.3f));
    while (rig.project.channelCount < 3) rig.project.addChannel("extra", "");
    check(rig.project.setLayers(0, {1, 2}), "channel 1 becomes a layer of channels 2 and 3");
    rig.on(0, 0);
    rig.run(1000, true);
    near(rig.master()[100], 0.5 * kCenter, 1e-4, "a layer's step plays both members together, not its own sample");
    Rig audition;
    audition.setClip(1, dc(48000, 48000.0, 0.2f));
    while (audition.project.channelCount < 3) audition.project.addChannel("extra", "");
    audition.project.setLayers(0, {1});
    audition.publish();
    check(audition.snap->layerRows[0] == 2u && audition.snap->layerRows[1] == 0u, "the snapshot names the rows a layer plays");
}

static void realTimeSafetyTests() {
    Rig rig; rig.setClip(0, dc(48000)); rig.setClip(1, makeClip(2000, 44100.0, [](std::size_t i) { return std::sin(0.1f * static_cast<float>(i)); }));
    for (int s = 0; s < 16; ++s) { rig.on(0, s); rig.on(1, s); rig.project.setStepField(0, 1, s, StepField::pitch, s - 8); rig.project.setStepField(0, 1, s, StepField::probability, 60);
                              rig.project.setStepField(0, 1, s, StepField::ratchet, 1 + s % 4); rig.project.setStepField(0, 1, s, StepField::nudge, (s * 13) % 101);
                              rig.project.setStepField(0, 0, s, StepField::gate, 10 + s * 5); }
    rig.project.setSwing(0.4f); rig.publish();
    std::array<std::vector<float>, RackPlayer::busCount> bl, br; std::array<float*, RackPlayer::busCount> pl{}, pr{};
    for (std::size_t b = 0; b < bl.size(); ++b) { bl[b].assign(512, 0.0f); br[b].assign(512, 0.0f); pl[b] = bl[b].data(); pr[b] = br[b].data(); }
    const auto before = allocations;
    for (int block = 0; block < 400; ++block) {
        rig.player.process(*rig.snap, rig.clips, block < 300, 150.0, 4, 512, pl.data(), pr.data());
        if (block == 100) rig.player.audition(*rig.snap, 0, 0.9f, rig.clips[0].load());
        if (block == 350) rig.player.stop();
    }
    const auto made = allocations - before;
    check(made == 0, "the audio path made no heap allocations (" + std::to_string(made) + ")");
}

static void melodicPlayback() {
    PianoRollPattern notes; notes.loopSteps = 16;
    notes.add(60, 0.25, 4, 1); notes.add(64, 0.25, 2, 1); notes.add(67, 1.5, 3, 1);
    auto setup = [&](Rig& rig) {
        rig.on(0, 0); // Dormant steps must not also trigger.
        rig.project.setChannelNotes(0, 0, notes); rig.setClip(0, dc(48000 * 4)); rig.publish();
    };
    Rig a; setup(a); a.run(40000, true, 120, 4, 257);
    near(peakOf(a.master(), 0, 1500), 0, 0, "fractional notes do not fire at their enclosing step");
    near(a.master()[1500], 2 * kCenter, 0.0001, "both chord notes start at sample 1500");
    near(a.master()[9000], 3 * kCenter, 0.0001, "later note overlaps the chord");
    near(a.master()[13499], 3 * kCenter, 0.0001, "short chord note holds its full length");
    check(a.master()[13500] < a.master()[13499], "short chord note releases independently after its exact duration");
    check(peakOf(a.master(), 29000, 40000) < 0.001, "long notes release without waiting for sample end");
    Rig b; setup(b); b.run(40000, true, 120, 4, 1);
    check(a.master() == b.master(), "melodic playback is independent of callback size");
    Rig cancel; setup(cancel); cancel.run(100, true);
    PianoRollPattern empty; empty.loopSteps = 16;
    cancel.project.setChannelNotes(0, 0, empty); cancel.publish(); cancel.run(10000, true);
    near(peakOf(cancel.master(), 0, cancel.length()), 0, 0, "replaced notes cancel pending fractional hits");
    Rig stopped; setup(stopped); stopped.run(100, true); stopped.run(10000, false);
    near(peakOf(stopped.master(), 0, stopped.length()), 0, 0, "stop cancels queued melodic notes");
    Rig muted; setup(muted); muted.run(2000, true);
    auto channel = muted.project.channels[0]; channel.mute = true; muted.project.setChannel(0, channel); muted.publish(); muted.run(8000, true);
    check(peakOf(muted.master(), 5000, 10000) < 0.001, "muting releases active melodic voices");
    Rig timeline; setup(timeline);
    std::array<std::vector<float>, RackPlayer::busCount> left, right;
    std::array<float*, RackPlayer::busCount> pl{}, pr{};
    for (std::size_t bus = 0; bus < pl.size(); ++bus) { left[bus].resize(12000); right[bus].resize(12000); pl[bus] = left[bus].data(); pr[bus] = right[bus].data(); }
    RackPlayer::TimelineHit hit {0, 0, 0, 6000};
    const auto before = allocations;
    timeline.player.processTimeline(*timeline.snap, timeline.clips, true, &hit, 1, 120, 4, 12000, pl.data(), pr.data());
    const auto after = allocations;
    check(before == after, "melodic timeline scheduling and rendering allocate nothing");
    near(left[RackPlayer::masterBus][1500], 2 * kCenter, 0.0001, "Song path plays fractional chords");
    check(peakOf(left[RackPlayer::masterBus], 8500, 12000) < 0.001, "trimmed Song region limits note lengths");
    for (std::size_t bus = 0; bus < pl.size(); ++bus) { std::fill(left[bus].begin(), left[bus].end(), 0); std::fill(right[bus].begin(), right[bus].end(), 0); }
    timeline.player.prepare(48000);
    hit = {0, 0, 0, 5000, 1000};
    timeline.player.processTimeline(*timeline.snap, timeline.clips, true, &hit, 1, 120, 4, 12000, pl.data(), pr.data());
    near(peakOf(left[RackPlayer::masterBus], 0, 500), 0, 0, "trim into a partial step waits for the note onset");
    near(left[RackPlayer::masterBus][500], 2 * kCenter, 0.0001, "fractional chord ahead of a trim point still plays");
}

static void customSynthPatches() {
    Rig custom;
    auto patch = alien::presets[9];
    patch.attack = 0.5;
    check(custom.project.setInstrumentPatch(0, 9, patch), "a custom synth patch replaces a sample channel");
    check(custom.project.valid() && custom.project.channels[0].synthPatch().attack == 0.5, "channel keeps the custom attack");
    check(!custom.project.setInstrumentPatch(0, 9, patch), "unchanged custom patch is a no-op");
    patch.attack = -1.0;
    check(!custom.project.setInstrumentPatch(0, 9, patch), "invalid custom patch is refused");
    custom.on(0, 0);
    custom.run(1000, true);

    Rig factory;
    factory.project.setInstrumentPreset(0, 9);
    factory.on(0, 0);
    factory.run(1000, true);
    check(peakOf(custom.master(), 0, 1000) < peakOf(factory.master(), 0, 1000), "custom synth attack reaches the rack playback");
    check(custom.project.setInstrumentPreset(0, 9), "selecting the same factory preset clears the custom patch");
    check(!custom.project.channels[0].customPatch.value, "factory patch selection removes custom state");
}

// REQ-28: a slide note over a chord glides one voice; the others hold their pitch.
static void polyphonicSlide() {
    Rig rig;
    rig.project.setInstrumentPreset(0, 9); // Organ: sustaining, so the chord still sounds after the glide.
    PianoRollPattern notes; notes.loopSteps = 16;
    const auto low = notes.add(57, 0, 12, 1), high = notes.add(69, 0, 12, 1), slide = notes.add(71, 4, 2, 1);
    notes.find(low)->performance = {1, 0, false}; notes.find(high)->performance = {1, 0, false};
    notes.find(slide)->performance = {1, 0, true};
    check(rig.project.setChannelNotes(0, 0, notes), "a chord and a slide in one colour group are accepted");
    rig.publish(); rig.run(48000, true);
    const auto level = [&](double hz) {
        double real = 0, imaginary = 0;
        for (int i = 38000; i < 46000; ++i) {
            const double phase = 2.0 * 3.14159265358979323846 * hz * i / 48000.0;
            real += rig.master()[static_cast<std::size_t>(i)] * std::cos(phase);
            imaginary += rig.master()[static_cast<std::size_t>(i)] * std::sin(phase);
        }
        return std::hypot(real, imaginary) / 8000.0;
    };
    check(level(220.0) > 10.0 * level(350.0), "the lower chord note holds its pitch under a slide");
    check(level(493.88) > 10.0 * level(350.0), "the nearest chord note glides to the slide pitch");
}

static void synthChannels() {
    const auto setup = [](Rig& rig) {
        rig.project.setInstrumentPreset(0, 9); // Organ: sustaining, with a 60 ms release.
        PianoRollPattern notes; notes.loopSteps = 16;
        notes.add(60, 0, 8, 1); notes.add(60, 1, 2, 1);
        rig.project.setChannelNotes(0, 0, notes); rig.publish();
    };
    Rig a; setup(a); a.run(24000, true, 120, 4, 257);
    check(peakOf(a.master(), 1000, 5000) > 0.01 && a.player.activeVoices() == 1,
          "same-pitch overlaps release independently and the longer synth note sustains");
    a.run(32000, true);
    check(a.player.activeVoices() == 0 && peakOf(a.master(), 54000, 56000) == 0, "note ends include the preset release, then exact silence");
    Rig b; setup(b); b.run(24000, true, 120, 4, 1);
    check(std::equal(b.master().begin(), b.master().end(), a.master().begin()), "synth output is callback-size independent");
    Rig preview; preview.project.setInstrumentPreset(0, 9); preview.publish();
    preview.player.audition(*preview.snap, 0, 1, nullptr, 0, true); preview.run(30000, false);
    check(preview.player.activeVoices() == 1, "held piano-roll audition sustains beyond the timed preview");
    preview.player.audition(*preview.snap, 0, 0, nullptr, 0, true); preview.run(4000, false);
    check(!preview.player.busy(), "preview note-off releases its synth voice");
    for (int preset = 0; preset < alien::presetCount; ++preset) {
        Rig rig; rig.project.setInstrumentPreset(0, preset); rig.publish();
        rig.player.audition(*rig.snap, 0, 1, nullptr); rig.run(96000, false);
        check(peakOf(rig.master(), 0, 24000) > 0.001 && !rig.player.busy(), "every synth preset sounds without a sample and timed preview ends");
    }
    Rig stop; setup(stop); stop.run(5000, true); stop.run(4000, false);
    check(!stop.player.busy(), "transport stop releases synths without a stuck sustain");
    Rig mute; setup(mute); mute.run(5000, true);
    auto settings = mute.project.channels[0]; settings.mute = true; mute.project.setChannel(0, settings); mute.publish(); mute.run(4000, true);
    check(!mute.player.busy(), "mute releases synth voices");
    Rig change; change.project.setInstrumentPreset(0, 9); change.publish();
    change.player.audition(*change.snap, 0, 1, nullptr, 0, true); change.run(5000, false);
    change.project.setSample(0, ""); change.publish(); change.run(4000, false);
    check(!change.player.busy(), "switching a held synth to sample/silent releases the old instrument");
    Rig steps; steps.project.setInstrumentPreset(0, 9); steps.on(0, 0); steps.publish(); steps.run(12000, true);
    check(!steps.player.busy() && peakOf(steps.master(), 500, 5000) > 0.01, "synth step hits get finite one-step gates");
    Rig route; setup(route); settings = route.project.channels[0]; settings.output = 2; settings.pan = 1;
    route.project.setChannel(0, settings); route.publish(); route.run(512, false); route.run(12000, true);
    check(peakOf(route.right[2], 512, 12000) > 0.01 && peakOf(route.left[2], 512, 12000) < 0.000001
          && peakOf(route.master(), 512, 12000) == 0, "synths use the channel pan and selected mixer bus");
    std::array<std::array<float, 512>, RackPlayer::busCount> left{}, right{};
    std::array<float*, RackPlayer::busCount> pl{}, pr{};
    for (std::size_t bus = 0; bus < pl.size(); ++bus) { pl[bus] = left[bus].data(); pr[bus] = right[bus].data(); }
    Rig rt; setup(rt);
    auto patch = alien::presets[9]; patch.cutoff = 1000.0;
    rt.project.setInstrumentPatch(0, 9, patch); rt.publish();
    const auto before = allocations;
    for (int block = 0; block < 150; ++block) {
        rt.player.process(*rt.snap, rt.clips, block < 130, 120, 4, 512, pl.data(), pr.data());
        if (block == 10) rt.player.audition(*rt.snap, 0, 1, nullptr, 12, true);
        if (block == 20) rt.player.audition(*rt.snap, 0, 0, nullptr, 12, true);
    }
    const auto after = allocations;
    check(before == after, "custom synth start, render, note-off and transport stop allocate no memory on the audio thread");
}

// INST-06 part 3: a drum-synth channel plays its preset with the channel's drum settings. The cowbell's body is two
// steady square waves (540 and about 800 Hz at note 60), so its pitch and ring are easy to measure.
// INST-05 part 6: a string channel plays its preset with the channel's string settings.
static void stringSettingsPlayback() {
    constexpr int nylon = 32;
    const auto pluck = [](const alien::rack::Strings& strings) {
        Rig rig; rig.project.setInstrumentPreset(0, nylon);
        auto settings = rig.project.channels[0]; settings.strings = strings; rig.project.setChannel(0, settings); rig.publish();
        rig.player.audition(*rig.snap, 0, 1, nullptr); rig.run(48000, false);
        return rig.master();
    };
    const auto plain = pluck({});
    check(peakOf(plain, 0, 4800) > 0.01, "the string channel sounds");
    alien::rack::Strings shorter; shorter.ring = 0.25f;
    const auto quick = pluck(shorter);
    check(peakOf(quick, 0, 2400) > 0.5 * peakOf(plain, 0, 2400) && peakOf(quick, 14400, 19200) < 0.75 * peakOf(plain, 14400, 19200),
          "a quarter of the ring starts as loud and dies away sooner");
    alien::rack::Strings moved; moved.position = 0.5f;
    check(pluck(moved) != plain, "moving the pluck changes the sound");
    alien::rack::Strings unchanged; unchanged.brightness = 0.0f;
    check(pluck(unchanged) == plain, "default string settings play the preset as it is");

    // Playing with string settings, without allocating on the audio thread.
    Rig rt; rt.project.setInstrumentPreset(0, nylon);
    auto settings = rt.project.channels[0]; settings.strings.stiffness = 0.003f; settings.strings.brightness = 0.3f;
    rt.project.setChannel(0, settings); rt.on(0, 0); rt.publish();
    std::array<std::array<float, 512>, RackPlayer::busCount> left{}, right{};
    std::array<float*, RackPlayer::busCount> pl{}, pr{};
    for (std::size_t bus = 0; bus < pl.size(); ++bus) { pl[bus] = left[bus].data(); pr[bus] = right[bus].data(); }
    const auto before = allocations;
    for (int block = 0; block < 100; ++block) rt.player.process(*rt.snap, rt.clips, true, 120, 4, 512, pl.data(), pr.data());
    const auto after = allocations;   // read before check() builds its message
    check(after == before, "string settings allocate nothing on the audio thread");
}

static void drumSettingsPlayback() {
    constexpr int cowbell = 47;
    const auto hit = [](const alien::rack::Drum& drum) {
        Rig rig; rig.project.setInstrumentPreset(0, cowbell);
        auto settings = rig.project.channels[0]; settings.drum = drum; rig.project.setChannel(0, settings); rig.publish();
        rig.player.audition(*rig.snap, 0, 1, nullptr); rig.run(48000, false);
        return rig.master();
    };
    const auto power = [](const std::vector<float>& x, std::size_t from, std::size_t to, double hz) {
        double c = 0, s = 0;
        for (std::size_t i = from; i < to && i < x.size(); ++i) {
            const double phase = 2.0 * 3.14159265358979323846 * hz * static_cast<double>(i) / 48000.0;
            c += x[i] * std::cos(phase); s += x[i] * std::sin(phase);
        }
        return (c * c + s * s) / static_cast<double>(to - from);
    };
    const auto plain = hit({});
    check(peakOf(plain, 0, 4800) > 0.01, "the cowbell channel sounds");
    alien::rack::Drum up; up.tune = 12.0f;
    const auto octave = hit(up);
    check(power(octave, 0, 4800, 1080.0) > 10.0 * power(octave, 0, 4800, 540.0) && power(plain, 0, 4800, 540.0) > 10.0 * power(plain, 0, 4800, 1080.0),
          "tune +12 moves the drum up an octave");
    alien::rack::Drum shorter; shorter.decay = 0.25f;
    const auto quick = hit(shorter);
    check(peakOf(quick, 0, 2400) > 0.5 * peakOf(plain, 0, 2400) && peakOf(quick, 9600, 14400) < 0.25 * peakOf(plain, 9600, 14400),
          "a quarter of the decay starts as loud and dies away sooner");
    alien::rack::Drum unchanged; unchanged.tone = 0.0f;
    check(hit(unchanged) == plain, "default drum settings play the preset as it is");

    // Changing a setting while the drum rings and hitting again, without allocating on the audio thread.
    Rig rt; rt.project.setInstrumentPreset(0, cowbell);
    auto settings = rt.project.channels[0]; settings.drum.tune = 7.0f; settings.drum.noise = 2.0f; settings.drum.tone = 1.0f;
    rt.project.setChannel(0, settings); rt.on(0, 0); rt.publish();
    std::array<std::array<float, 512>, RackPlayer::busCount> left{}, right{};
    std::array<float*, RackPlayer::busCount> pl{}, pr{};
    for (std::size_t bus = 0; bus < pl.size(); ++bus) { pl[bus] = left[bus].data(); pr[bus] = right[bus].data(); }
    const auto before = allocations;
    for (int block = 0; block < 100; ++block) rt.player.process(*rt.snap, rt.clips, true, 120, 4, 512, pl.data(), pr.data());
    const auto after = allocations;   // read before check() builds its message
    check(after == before, "drum settings allocate nothing on the audio thread");
}

// T1-04 D8: the pending-hit queue is reserved a channel at a time. Two plugin channels with 3,072 notes
// each (three quarters of the piano roll's capacity) inside one step (on its 240-tick grid, 25 samples a
// tick here) put 6,144 hits in the queue at once, more than one channel's room, so the heap spans two chunks; every note must still
// start on its own sample, in order.
static void pendingQueueTests() {
    // Three quarters of a channel's note capacity: two channels together exceed one channel's pending room.
    constexpr int perChannel = static_cast<int>(PianoRollPattern::maxNotes * 3 / 4);
    PianoRollPattern notes; notes.loopSteps = 16;
    const auto tickOf = [](int n) { return 1 + n % 239; };   // ticks 1-239 of step 0, up to three pitches on each
    for (int n = 0; n < perChannel; ++n)
        notes.add(40 + n / 239, PianoRollPattern::fromTicks(tickOf(n)), PianoRollPattern::minLength, 1.0f);
    const auto setup = [&](Rig& rig) {
        for (int c = 0; c < 2; ++c) {
            check(rig.project.setPlugin(c, "test instrument", static_cast<std::uint64_t>(c + 1)), "plugin channel");
            check(rig.project.setChannelNotes(0, c, notes), "channel notes");
        }
        rig.publish();
    };
    // Note-on samples in the order the player emitted them, and the most hits waiting at once.
    const auto play = [](Rig& rig, int blocks) {
        std::array<std::vector<float>, RackPlayer::busCount> bl, br;
        std::array<float*, RackPlayer::busCount> pl{}, pr{};
        for (std::size_t b = 0; b < bl.size(); ++b) { bl[b].assign(512, 0.0f); br[b].assign(512, 0.0f); pl[b] = bl[b].data(); pr[b] = br[b].data(); }
        std::vector<long long> ons; int most = 0;
        long long at = 0;
        for (int block = 0; block < blocks; ++block) {
            const int n = block == 0 ? 1 : 256;   // the step starts at sample 0; its first hit is due at 25. Short blocks: a block lists at most 1,024 MIDI events
            rig.player.process(*rig.snap, rig.clips, true, 120.0, 4, n, pl.data(), pr.data());
            most = std::max(most, rig.player.pendingHits());
            for (int i = 0; i < rig.player.midiNoteCount(); ++i)
                if (rig.player.midiNotes()[i].velocity > 0.0f) ons.push_back(at + rig.player.midiNotes()[i].sample);
            rig.player.clearMidiNotes();
            at += n;
        }
        return std::pair{ons, most};
    };
    std::vector<long long> expected;   // 120 BPM at 48 kHz: 6,000 samples a step
    for (int c = 0; c < 2; ++c)
        for (int n = 0; n < perChannel; ++n) expected.push_back(25LL * tickOf(n));
    std::sort(expected.begin(), expected.end());
    {
        Rig rig; setup(rig);
        const auto [ons, most] = play(rig, 28);
        check(most == 2 * perChannel && most > RackPlayer::pendingPerChannel, "the queue holds two channels' hits, past one channel's room");
        check(ons == expected, 
"every queued note starts on its own sample, in order, across the chunks");
        check(rig.player.droppedHits() == 0 && rig.player.reservedChannels() == maxChannels, "a player made without a count reserves every channel");
    }
    {
        Rig rig(1); setup(rig);
        check(rig.player.reservedChannels() == 1, "a player reserves only the channels asked for");
        const auto [ons, most] = play(rig, 28);
        check(most == RackPlayer::pendingPerChannel && ons.size() == static_cast<std::size_t>(RackPlayer::pendingPerChannel)
                  && rig.player.droppedHits() == static_cast<std::uint64_t>(2 * perChannel - RackPlayer::pendingPerChannel),
              "hits past the reserved room are counted, not kept (" + std::to_string(rig.player.droppedHits()) + ")");
        check(rig.player.reserveChannels(2) && rig.player.reservedChannels() == 2, "reserving more channels later");
        rig.player.stop();
        const auto [again, all] = play(rig, 28);
        check(all == 2 * perChannel && again == expected
                  && rig.player.droppedHits() == static_cast<std::uint64_t>(2 * perChannel - RackPlayer::pendingPerChannel),
              "after reserving, the next block has room for every hit");
        check(rig.player.reserveChannels(1) && rig.player.reservedChannels() == 2, "reserving fewer keeps what exists");
    }
}

// T1-04 D9: a block's plugin-note list never loses a note-off. A thousand plugin notes on one tick need a
// note-on each and, past the 64 voices, a note-off for each stolen voice: more than the list holds. Hits that
// would leave no room for a note-off are not played and are counted; every note that starts ends.
static void pluginNoteRoomTests() {
    constexpr int hits = 1000;
    Rig rig;
    PianoRollPattern notes; notes.loopSteps = 16;
    for (int n = 0; n < hits; ++n) notes.add(n % 128, 0.0, 1.0 / PianoRollPattern::ticksPerStep, 1.0f);
    check(rig.project.setPlugin(0, "test instrument", 1) && rig.project.setChannelNotes(0, 0, notes), "a plugin channel with 1,000 notes on one tick");
    rig.publish();
    std::array<std::vector<float>, RackPlayer::busCount> bl, br;
    std::array<float*, RackPlayer::busCount> pl{}, pr{};
    for (std::size_t b = 0; b < bl.size(); ++b) { bl[b].assign(512, 0.0f); br[b].assign(512, 0.0f); pl[b] = bl[b].data(); pr[b] = br[b].data(); }
    std::array<int, 128> sounding{};   // per pitch, as an instrument would count it: a note-off for a silent pitch does nothing
    int ons = 0, offs = 0, most = 0;
    const auto block = [&](bool running) {
        rig.player.process(*rig.snap, rig.clips, running, 120.0, 4, 512, pl.data(), pr.data());
        most = std::max(most, rig.player.midiNoteCount());
        for (int i = 0; i < rig.player.midiNoteCount(); ++i) {
            const auto& e = rig.player.midiNotes()[i];
            auto& s = sounding[static_cast<std::size_t>(e.note)];
            if (e.velocity > 0.0f) { ++ons; ++s; } else { ++offs; s = std::max(0, s - 1); }
        }
        rig.player.clearMidiNotes();
    };
    block(true);
    constexpr int played = RackPlayer::maxMidiNotes / 2;   // each played hit takes a note-on and keeps room for a note-off
    check(ons == played && rig.player.droppedHits() == static_cast<std::uint64_t>(hits - played) && most <= RackPlayer::maxMidiNotes,
          "the block plays " + std::to_string(ons) + " notes and counts " + std::to_string(rig.player.droppedHits()) + " it had no room for");
    for (int b = 0; b < 4; ++b) block(true);   // past the one-tick gates
    check(ons == offs && std::all_of(sounding.begin(), sounding.end(), [](int s) { return s == 0; }) && rig.player.activeVoices() == 0,
          "every note that started has ended (" + std::to_string(ons) + " on, " + std::to_string(offs) + " off)");
    // Stopping while the voices play: every one's note-off fits, even in a block whose list is nearly full.
    rig.player.stop(); rig.player.prepare(48000.0); ons = offs = 0; sounding = {};
    block(true);
    rig.player.stop();
    block(false);
    check(ons == offs && ons == played && std::all_of(sounding.begin(), sounding.end(), [](int s) { return s == 0; }),
          "stopping ends every plugin note that was playing");
}

// PROD-04: a row of 3 steps in a 16-step pattern plays steps 0, 3, 6, 9, 12, 15, then starts again with the pattern;
// a step past its length is kept but not played.
static void rowLengthPlayback() {
    Rig rig; rig.setClip(0, dc(10)); rig.on(0, 0); rig.on(0, 5);
    check(rig.project.setRowLength(0, 0, 3), "row length fixture");
    rig.run(720 * 32, true, 1000.0);
    const auto hits = onsets(rig.master());
    std::vector<std::size_t> expected;
    for (int bar = 0; bar < 2; ++bar) for (int s = 0; s < 16; s += 3) expected.push_back(static_cast<std::size_t>((bar * 16 + s) * 720));
    bool same = hits.size() == expected.size();
    for (std::size_t i = 0; same && i < hits.size(); ++i) same = hits[i] - hits[0] == expected[i];
    check(same, "a three-step row repeats every three steps and restarts with the pattern (" + std::to_string(hits.size()) + " hits)");
    Rig whole; whole.setClip(0, dc(10)); whole.on(0, 0); whole.on(0, 5);
    whole.run(720 * 32, true, 1000.0);
    check(onsets(whole.master()).size() == 4u, "without a row length the same steps play twice a bar");
}

// PROD-04: at 2x a row plays two of its steps in each pattern step; at 1/2x one step every two pattern steps.
static void rowRatePlayback() {
    auto hitsAt = [](int rate) {
        Rig rig; rig.setClip(0, dc(10)); rig.on(0, 0); rig.on(0, 1);
        check(rig.project.setRowRate(0, 0, rate), "row rate fixture");
        rig.run(720 * 16, true, 1000.0);
        auto hits = onsets(rig.master());
        for (auto& h : hits) h -= hits.empty() ? 0 : hits.front();
        return hits;
    };
    const auto twice = hitsAt(2);
    check(twice == std::vector<std::size_t>{0, 360, 8 * 720, 8 * 720 + 360}, "at 2x steps 1 and 2 land half a step apart, twice a bar ("
          + std::to_string(twice.size()) + " hits)");
    const auto half = hitsAt(1);
    check(half == std::vector<std::size_t>{0, 2 * 720}, "at 1/2x steps 1 and 2 land two steps apart, once a bar (" + std::to_string(half.size()) + " hits)");
    const auto quarter = hitsAt(3);
    check(quarter == std::vector<std::size_t>{0, 4 * 720}, "at 1/4x they land four steps apart");
    const auto fast = hitsAt(4);
    check(fast.size() == 8u && fast[1] == 180, "at 4x the 16-step row plays four times a bar, a quarter step apart");
}

// PROD-04: a step with a trigger condition plays only on the passes it names; a certain step never draws.
static void triggerConditionPlayback() {
    constexpr std::size_t bar = 16 * 720;
    auto hitsAt = [](int condition) {
        Rig rig; rig.setClip(0, dc(10)); rig.on(0, 0);
        rig.project.setStepField(0, 0, 0, StepField::condition, condition);
        rig.run(static_cast<int>(bar) * 4, true, 1000.0);
        return onsets(rig.master());
    };
    const auto every = hitsAt(0);
    check(every.size() == 4u && every[1] - every[0] == bar, "a plain step plays every bar (" + std::to_string(every.size()) + " hits)");
    const auto first = every.front();
    check(hitsAt(1) == std::vector<std::size_t>{first, first + 2 * bar}, "1:2 plays on bars 1 and 3");
    check(hitsAt(2) == std::vector<std::size_t>{first + bar, first + 3 * bar}, "2:2 plays on bars 2 and 4");
    check(hitsAt(9) == std::vector<std::size_t>{first + 3 * bar}, "4:4 plays on bar 4 only");
    check(hitsAt(10) == std::vector<std::size_t>{first}, "1st plays once");
    check(hitsAt(11) == std::vector<std::size_t>{first + bar, first + 2 * bar, first + 3 * bar}, "not 1st skips the first bar");
    // The timeline names the pass itself.
    Rig rig; rig.setClip(0, dc(10)); rig.on(0, 0); rig.project.setStepField(0, 0, 0, StepField::condition, 2); rig.publish();
    std::array<std::vector<float>, RackPlayer::busCount> bl, br; std::array<float*, RackPlayer::busCount> pl{}, pr{};
    auto render = [&](std::int64_t pass) {
        for (std::size_t b = 0; b < bl.size(); ++b) { bl[b].assign(4000, 0.0f); br[b].assign(4000, 0.0f); pl[b] = bl[b].data(); pr[b] = br[b].data(); }
        RackPlayer::TimelineHit hit{100, 0, 0}; hit.pass = pass;
        rig.player.processTimeline(*rig.snap, rig.clips, true, &hit, 1, 120.0, 4, 4000, pl.data(), pr.data());
        return onsets(bl[RackPlayer::masterBus]);
    };
    check(render(4).empty(), "2:2 is silent on the fifth pass of a Song region");
    check(render(5) == std::vector<std::size_t>{100}, "and plays on the sixth");
}

// MIDI-09 part 2: a sampled channel moves by the project tuning's interval from its root key.
static void sampleTuning() {
    alien::TuningTable table;
    table.set(alien::tuning::equalDivisions(19, "19"));
    RackPlayer player;
    check(std::abs(player.pitchRatio(60, 12) - 2.0) < 1e-12, "with no tuning 12 semitones is an octave");
    player.setTuning(&table);
    check(player.pitchRatio(48, 0) == 1.0 && player.pitchRatio(72, 0) == 1.0, "a sample's root key never changes (slices, zone roots)");
    check(std::abs(player.pitchRatio(60, 19) - 2.0) < 1e-12 && std::abs(player.pitchRatio(48, 19) - 2.0) < 1e-12, "19 keys is an octave from any root");
    check(std::abs(player.pitchRatio(60, 1) - std::exp2(1.0 / 19)) < 1e-12 && std::abs(player.pitchRatio(60, -1) - std::exp2(-1.0 / 19)) < 1e-12,
          "one key is one 19th of an octave, up or down");
    check(std::abs(player.pitchRatio(120, 12) - std::exp2(1.0)) < 1e-12, "keys past the MIDI range fall back to semitones");
    // A 4800-frame sample sounds for 4800 / ratio samples.
    auto length = [](const alien::TuningTable* tuning, int pitch) {
        Rig rig; rig.setClip(0, dc(4800)); rig.on(0, 0);
        if (pitch != 0) rig.project.setStepField(0, 0, 0, StepField::pitch, pitch);
        rig.player.setTuning(tuning);
        rig.run(11000, true, 1000.0);
        std::size_t sounding = 0;
        for (const float x : rig.master()) if (std::abs(x) > 0.01f) ++sounding;
        return static_cast<long>(sounding);
    };
    check(std::abs(length(nullptr, 12) - 2400) <= 3, "standard: up an octave plays twice as fast (" + std::to_string(length(nullptr, 12)) + ")");
    check(std::abs(length(&table, 0) - 4800) <= 3, "tuned: an unpitched step plays as recorded");
    const long expected = std::lround(4800.0 / std::exp2(12.0 / 19.0));
    check(std::abs(length(&table, 12) - expected) <= 3, "tuned: 12 keys up in 19-tone equal plays " + std::to_string(expected) + " samples ("
          + std::to_string(length(&table, 12)) + ")");
    // MIDI-09 part 3: a key the keyboard mapping leaves silent plays nothing; a mapped key plays at its degree.
    auto white = alien::tuning::fromRatios({{9, 8}, {5, 4}, {4, 3}, {3, 2}, {5, 3}, {15, 8}, {2, 1}}, "Just major");
    white.mapping = {"white keys", 12, 0, 127, 60, 60, alien::ProjectTuning::rootHz, 7, {0, -1, 1, -1, 2, 3, -1, 4, -1, 5, -1, 6}};
    alien::TuningTable mapped; mapped.set(white);
    RackPlayer mappedPlayer; mappedPlayer.setTuning(&mapped);
    check(mappedPlayer.pitchRatio(60, 1) == 0.0 && std::abs(mappedPlayer.pitchRatio(60, 2) - 9.0 / 8.0) < 1e-12, "a silent key's ratio is 0; D is a 9/8 up");
    check(length(&mapped, 1) == 0, "a sample on a silent key does not sound (" + std::to_string(length(&mapped, 1)) + ")");
    check(std::abs(length(&mapped, 2) - std::lround(4800.0 * 8.0 / 9.0)) <= 3, "on a mapped key it plays at its degree (" + std::to_string(length(&mapped, 2)) + ")");
}

// MIDI-08 part 6: a built-in synth channel plays its notes' MPE expression (drawn or recorded in the piano roll).
static void expressionPlayback() {
    const auto presetNamed = [](const char* name) {
        for (int i = 0; i < alien::presetCount; ++i) if (std::string(alien::presetNames[static_cast<std::size_t>(i)]) == name) return i;
        return -1;
    };
    const auto crossings = [](const std::vector<float>& x, std::size_t from, std::size_t to) {
        int count = 0;
        for (std::size_t i = from + 1; i < std::min(to, x.size()); ++i) if (x[i - 1] < 0.0f && x[i] >= 0.0f) ++count;
        return count;
    };
    // `start` 0.5 puts the note in the pending queue; 0 plays it at once.
    const auto played = [](int preset, double start, const NoteExpression* expression, int block = 512) {
        auto rig = std::make_unique<Rig>();
        rig->project.setInstrumentPreset(0, preset);
        PianoRollPattern notes; notes.loopSteps = 16;
        const auto id = notes.add(48, start, 8, 1);
        if (expression != nullptr) notes.setExpression(id, *expression);
        rig->project.setChannelNotes(0, 0, notes); rig->publish(); rig->run(48000, true, 120, 4, block);
        return rig;
    };
    const int sub = presetNamed("Sub Bass"), breath = presetNamed("MPE Breath Pad");
    check(sub >= 0 && breath >= 0, "the expression test presets exist");
    NoteExpression octave; octave.present = true; octave.pressure.fill(127); octave.bendCents.fill(1200);
    NoteExpression rising = octave; for (int k = 0; k < NoteExpression::points; ++k) rising.bendCents[static_cast<std::size_t>(k)] = static_cast<std::int16_t>(k * 1200 / 7);
    {   // Bend: an octave up throughout doubles the pitch; a rising bend starts at the note and ends an octave up.
        const auto plain = played(sub, 0.0, nullptr), up = played(sub, 0.0, &octave), glide = played(sub, 0.0, &rising);
        const int base = crossings(plain->master(), 12000, 36000);   // 130.8 Hz over half a second: about 65
        near(base, 65, 2, "a plain note plays its own pitch");
        near(crossings(up->master(), 12000, 36000), 2 * base, 3, "a note bent an octave up plays an octave up");
        check(crossings(glide->master(), 0, 6000) < crossings(glide->master(), 40000, 46000) * 0.7,
              "a rising bend glides up over the note's length");
        const auto late = played(sub, 0.5, &octave);
        near(crossings(late->master(), 15000, 39000), 2 * base, 3, "a note that waits in the pending queue keeps its expression");
        const auto small = played(sub, 0.0, &rising, 1);
        check(small->master() == glide->master(), "expression playback is independent of callback size");
    }
    {   // Pressure: on an MPE patch, no pressure is the patch's quiet floor; full pressure its full level.
        NoteExpression none = octave; none.bendCents.fill(0); none.pressure.fill(0);
        NoteExpression full = none; full.pressure.fill(127);
        const auto soft = played(breath, 0.0, &none), loud = played(breath, 0.0, &full);
        check(peakOf(soft->master(), 12000, 36000) < 0.5 * peakOf(loud->master(), 12000, 36000), "no pressure plays the patch's quiet floor");
    }
    {   // Allocation-free, and the note still ends.
        auto rig = std::make_unique<Rig>();
        rig->project.setInstrumentPreset(0, sub);
        PianoRollPattern notes; notes.loopSteps = 16;
        notes.setExpression(notes.add(48, 0.5, 2, 1), rising);
        rig->project.setChannelNotes(0, 0, notes); rig->publish();
        std::array<std::array<float, 512>, RackPlayer::busCount> left{}, right{};
        std::array<float*, RackPlayer::busCount> pl{}, pr{};
        for (std::size_t bus = 0; bus < pl.size(); ++bus) { pl[bus] = left[bus].data(); pr[bus] = right[bus].data(); }
        const auto before = allocations;
        double loudest = 0.0;
        for (int block = 0; block < 40; ++block) {
            rig->player.process(*rig->snap, rig->clips, true, 120, 4, 512, pl.data(), pr.data());
            for (const float v : left[RackPlayer::masterBus]) loudest = std::max(loudest, static_cast<double>(std::abs(v)));
        }
        const auto after = allocations;   // read before check() builds its message string
        check(after == before, "expressive notes play without allocating");
        check(loudest > 0.01, "the expressive note sounds");
        rig->run(20000, false);
        check(!rig->player.busy(), "an expressive note ends at transport stop");
    }
}

// MIDI-08 part 8: a note with expression on a sampled channel bends its playback rate, takes its level from its
// pressure (0.3 at none, full at full) and closes a low-pass as its slide goes below the middle. The test tones last
// four seconds, so a note bent up does not run out of sample inside the one second measured.
static void sampleExpressionPlayback() {
    const auto sine = [](double hz) {
        return makeClip(4 * 48000, 48000.0, [hz](std::size_t i) { return static_cast<float>(0.4 * std::sin(6.283185307179586 * hz * static_cast<double>(i) / 48000.0)); });
    };
    const auto crossings = [](const std::vector<float>& x, std::size_t from, std::size_t to) {
        int count = 0;
        for (std::size_t i = from + 1; i < std::min(to, x.size()); ++i) if (x[i - 1] < 0.0f && x[i] >= 0.0f) ++count;
        return count;
    };
    // `start` 0.5 puts the note in the pending queue; 0 plays it at once. `resynthesis` replaces the sample's playback.
    const auto played = [](const std::shared_ptr<SessionAudioClip>& clip, double start, const NoteExpression* expression,
                           int block = 512, const Resynthesis* resynthesis = nullptr) {
        auto rig = std::make_unique<Rig>();
        rig->setClip(0, clip);
        if (resynthesis != nullptr) { auto channel = rig->project.channels[0]; channel.resynthesis = *resynthesis; rig->project.setChannel(0, channel); }
        PianoRollPattern notes; notes.loopSteps = 16;
        const auto id = notes.add(stepPitchBaseNote, start, 8, 1);
        if (expression != nullptr) notes.setExpression(id, *expression);
        rig->project.setChannelNotes(0, 0, notes); rig->publish(); rig->run(48000, true, 120, 4, block);
        return rig;
    };
    const auto tone = sine(480.0);
    NoteExpression neutral; neutral.present = true; neutral.pressure.fill(127);
    NoteExpression octave = neutral; octave.bendCents.fill(1200);
    NoteExpression rising = neutral; for (int k = 0; k < NoteExpression::points; ++k) rising.bendCents[static_cast<std::size_t>(k)] = static_cast<std::int16_t>(k * 1200 / 7);
    const auto plain = played(tone, 0.0, nullptr);
    const int base = crossings(plain->master(), 12000, 36000);   // 480 Hz over half a second
    near(base, 240, 2, "a plain sampled note plays at its own rate");
    check(played(tone, 0.0, &neutral)->master() == plain->master(), "a neutral curve plays exactly as a plain note");
    {   // Bend
        near(crossings(played(tone, 0.0, &octave)->master(), 12000, 36000), 2 * base, 3, "a sampled note bent an octave up plays an octave up");
        NoteExpression down = neutral; down.bendCents.fill(-1200);
        near(crossings(played(tone, 0.0, &down)->master(), 12000, 36000), base / 2, 2, "and bent an octave down, an octave down");
        const auto glide = played(tone, 0.0, &rising);
        check(crossings(glide->master(), 0, 6000) < crossings(glide->master(), 40000, 46000) * 0.7, "a rising bend glides up over the note's length");
        near(crossings(played(tone, 0.5, &octave)->master(), 15000, 39000), 2 * base, 3, "a note that waits in the pending queue keeps its expression");
        check(played(tone, 0.0, &rising, 1)->master() == glide->master(), "sampled expression is independent of callback size");
    }
    {   // Pressure
        NoteExpression none = neutral; none.pressure.fill(0);
        NoteExpression half = neutral; half.pressure.fill(64);
        const double full = peakOf(plain->master(), 12000, 36000);
        near(peakOf(played(tone, 0.0, &none)->master(), 12000, 36000), 0.3 * full, 0.01, "no pressure plays the note at 0.3 of its level");
        const double middle = peakOf(played(tone, 0.0, &half)->master(), 12000, 36000);
        check(middle > 0.6 * full && middle < 0.7 * full, "half pressure plays it in between");
    }
    {   // Slide
        const auto bright = sine(6000.0);
        const double open = peakOf(played(bright, 0.0, nullptr)->master(), 12000, 36000);
        NoteExpression closed = neutral; closed.slide.fill(0);
        NoteExpression up = neutral; up.slide.fill(127);
        NoteExpression part = neutral; part.slide.fill(40);
        const double shut = peakOf(played(bright, 0.0, &closed)->master(), 12000, 36000);
        const double partly = peakOf(played(bright, 0.0, &part)->master(), 12000, 36000);
        check(shut < 0.1 * open, "slide all the way down takes the top off a 6 kHz tone");
        check(partly > shut && partly < open, "slide part way down takes off less");
        check(played(bright, 0.0, &up)->master() == played(bright, 0.0, nullptr)->master(), "slide above the middle leaves the sample open");
        const auto low = played(tone, 0.0, &part);
        check(peakOf(low->master(), 12000, 36000) > 0.9 * peakOf(plain->master(), 12000, 36000), "a low tone passes the part-closed filter");
    }
    {   // Resynthesis follows the bend; partials a bend pushes too high are left out and come back below.
        Resynthesis::Measurement m; m.position = 0.5f; m.fundamental = 480.0f; m.partials.fill(0.0f); m.partials[0] = 0.5f;
        const Resynthesis single = Resynthesis::of(true, m);
        const auto plainSines = played(tone, 0.0, nullptr, 512, &single);
        near(crossings(played(tone, 0.0, &octave, 512, &single)->master(), 12000, 36000),
             2 * crossings(plainSines->master(), 12000, 36000), 3, "a resynthesized note bent an octave up plays an octave up");
        check(played(tone, 0.0, &neutral, 512, &single)->master() == plainSines->master(), "a neutral curve leaves resynthesis as it was");
        m.partials.fill(0.02f);
        const Resynthesis full = Resynthesis::of(true, m);
        NoteExpression far = neutral; far.bendCents.fill(4800);
        const auto high = played(tone, 0.0, &far, 512, &full);
        const double peak = peakOf(high->master(), 0, 48000);
        check(std::isfinite(peak) && peak > 0.0 && peak <= 2 * 0.02 * kCenter + 1e-3, "four octaves up only the partials below 0.45 of the rate play");
        NoteExpression dive = neutral; for (int k = 0; k < NoteExpression::points; ++k) dive.bendCents[static_cast<std::size_t>(k)] = static_cast<std::int16_t>(4800 - k * 4800 / 7);
        const auto back = played(tone, 0.0, &dive, 512, &full);
        check(peakOf(back->master(), 40000, 46000) > peakOf(back->master(), 1000, 6000), "partials come back as the bend comes down");
    }
    {   // Allocation-free, and the note still ends.
        auto rig = std::make_unique<Rig>();
        rig->setClip(0, tone);
        PianoRollPattern notes; notes.loopSteps = 16;
        NoteExpression all = rising; all.slide.fill(20); all.pressure.fill(70);
        notes.setExpression(notes.add(stepPitchBaseNote, 0.5, 2, 1), all);
        rig->project.setChannelNotes(0, 0, notes); rig->publish();
        std::array<std::array<float, 512>, RackPlayer::busCount> left{}, right{};
        std::array<float*, RackPlayer::busCount> pl{}, pr{};
        for (std::size_t bus = 0; bus < pl.size(); ++bus) { pl[bus] = left[bus].data(); pr[bus] = right[bus].data(); }
        const auto before = allocations;
        double loudest = 0.0;
        for (int block = 0; block < 40; ++block) {
            rig->player.process(*rig->snap, rig->clips, true, 120, 4, 512, pl.data(), pr.data());
            for (const float v : left[RackPlayer::masterBus]) loudest = std::max(loudest, static_cast<double>(std::abs(v)));
        }
        const auto after = allocations;   // read before check() builds its message string
        check(after == before, "expressive sampled notes play without allocating");
        check(loudest > 0.01, "the expressive sampled note sounds");
        rig->run(20000, false);
        check(!rig->player.busy(), "an expressive sampled note ends at transport stop");
    }
}

// MIDI-08 part 7: on a plug-in channel, each note with expression gets a MIDI channel of its own (2..16) and its curve
// follows as change entries (note -1); plain notes stay on channel 1; a note's off goes to its own channel.
static void pluginExpressionNotes() {
    Rig rig;
    PianoRollPattern notes; notes.loopSteps = 16;
    NoteExpression rise; rise.present = true; rise.pressure.fill(90);
    for (int k = 0; k < NoteExpression::points; ++k) rise.bendCents[static_cast<std::size_t>(k)] = static_cast<std::int16_t>(k * 600 / 7);
    for (int n = 0; n < 17; ++n) notes.setExpression(notes.add(40 + n, 0.0, 2, 1.0f), rise);   // more than 15 channels
    notes.add(70, 0.0, 2, 1.0f);
    check(rig.project.setPlugin(0, "test instrument", 1) && rig.project.setChannelNotes(0, 0, notes), "a plugin channel with expressive notes");
    rig.publish();
    std::array<std::vector<float>, RackPlayer::busCount> bl, br;
    std::array<float*, RackPlayer::busCount> pl{}, pr{};
    for (std::size_t b = 0; b < bl.size(); ++b) { bl[b].assign(512, 0.0f); br[b].assign(512, 0.0f); pl[b] = bl[b].data(); pr[b] = br[b].data(); }
    std::map<int, int> onChannel, offChannel;   // note -> MIDI channel
    std::array<int, 17> lastBend{}; lastBend.fill(-1);
    int changes = 0, startPressure = -1;
    for (int block = 0; block < 30; ++block) {
        rig.player.process(*rig.snap, rig.clips, true, 120.0, 4, 512, pl.data(), pr.data());
        for (int i = 0; i < rig.player.midiNoteCount(); ++i) {
            const auto& e = rig.player.midiNotes()[i];
            if (e.note < 0) { ++changes; check(e.midiChannel > 1 && e.pressure == -1, "a change entry carries only what changed"); }
            else if (e.velocity > 0.0f) { onChannel[e.note] = e.midiChannel; if (e.note == 40) startPressure = e.pressure; }
            else offChannel[e.note] = e.midiChannel;
            if (e.bend >= 0) lastBend[static_cast<std::size_t>(e.midiChannel)] = e.bend;
        }
        rig.player.clearMidiNotes();
    }
    std::set<int> used;
    for (int n = 40; n < 55; ++n) used.insert(onChannel[n]);
    check(used.size() == 15 && *used.begin() == 2 && *used.rbegin() == 16, "fifteen expressive notes take channels 2 to 16");
    check(onChannel[55] == 1 && onChannel[56] == 1 && onChannel[70] == 1, "past fifteen, and plain notes, play on channel 1");
    check(startPressure == 90 && changes > 0, "the note-on carries the curve's start; changes follow");
    check(lastBend[2] >= 8192 + 8192 / 8 - 30 && lastBend[2] <= 8192 + 8192 / 8, "the bend reaches half an octave by the note's end");
    bool sameOff = true;
    for (const auto& [note, channel] : onChannel) sameOff = sameOff && offChannel.count(note) && offChannel[note] == channel;
    check(sameOff && rig.player.activeVoices() == 0, "each note ends on the channel it started on");
}

int main() {
    polyphonicSlide();
    sampleTuning();
    triggerConditionPlayback();
    rowRatePlayback();
    rowLengthPlayback();
    pluginNoteRoomTests();
    pendingQueueTests();
    synthChannels();
    customSynthPatches();
    drumSettingsPlayback();
    stringSettingsPlayback();
    expressionPlayback();
    pluginExpressionNotes();
    sampleExpressionPlayback();
    clockTests();
    melodicPlayback();
    timingTests();
    voiceTests();
    stealingTests();
    liveControlTests();
    probabilityTests();
    mixerTests();
    auditionTests();
    stopTests();
    independenceTests();
    stepTimingTests();
    realTimeSafetyTests();
    sliceTests();
    keyZoneTests();
    soundFontTests();
    granularTests();
    sampleShapeTests();
    resynthesisTests();
    layerTests();
    if (failures) { std::fprintf(stderr, "%d check(s) failed\n", failures); return 1; }
    std::puts("PASS: channel rack engine (clock, swing, voices, pitch, pan, probability, gate, nudge, ratchets, choke, routing)");
    return 0;
}
