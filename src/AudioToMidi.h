#pragma once
// Audio to MIDI, melody (CONV-01 part 1): follows the pitch of a monophonic recording (a voice, a bass line, a lead)
// and writes it as MIDI notes. The audio is mixed to mono and reduced to about 12 kHz; every 10 ms its loudness is
// measured and, where it is not quiet, its pitch is found with the same YIN search resynthesis uses (Resynthesis.h).
// Runs of frames on one semitone (after a small median filter, so a wobble does not split a note) become notes; very
// short ones are dropped. Off the audio thread; allocates as it likes.
#include "PianoRollSequence.h"
#include "Resynthesis.h"
#include "SessionAudioClip.h"
#include "StockDsp.h"
#include <array>
#include <algorithm>
#include <cmath>
#include <vector>

namespace alien::audio_to_midi {

inline constexpr double hopSeconds = 0.01, minNoteSeconds = 0.06, quietDb = -45.0;
inline constexpr int lowestPitch = 28, highestPitch = 96;   // E1 to C7

struct Note {
    double start{}, length{};   // seconds
    int pitch{};
    float velocity{};
    bool operator==(const Note&) const = default;
};

// The melody of `clip`, earliest first.
inline std::vector<Note> detect(const SessionAudioClip& clip) {
    std::vector<Note> notes;
    if (clip.streamed() || clip.frames < 1024 || !(clip.sampleRate > 0.0)) return notes;
    // Mono, reduced to about 12 kHz by averaging (enough for pitches up to C7 and fast to search).
    const int factor = std::max(1, static_cast<int>(std::lround(clip.sampleRate / 12000.0)));
    const double rate = clip.sampleRate / factor;
    std::vector<float> mono(clip.frames / static_cast<std::size_t>(factor));
    for (std::size_t i = 0; i < mono.size(); ++i) {
        float sum = 0.0f;
        for (int k = 0; k < factor; ++k) {
            const auto at = i * static_cast<std::size_t>(factor) + static_cast<std::size_t>(k);
            sum += clip.channels == 2 ? 0.5f * (clip.sampleAt(0, at) + clip.sampleAt(1, at)) : clip.sampleAt(0, at);
        }
        mono[i] = sum / static_cast<float>(factor);
    }
    const int minLag = std::max(2, static_cast<int>(std::floor(rate / (440.0 * std::exp2((highestPitch - 69) / 12.0)))));
    const int maxLag = static_cast<int>(std::ceil(rate / (440.0 * std::exp2((lowestPitch - 69) / 12.0))));
    const int span = maxLag;
    const auto hop = std::max<std::size_t>(1, static_cast<std::size_t>(rate * hopSeconds));
    const auto window = static_cast<std::size_t>(span + maxLag) + 2;
    if (mono.size() < window) return notes;
    // A pitch per frame (-1: quiet or no clear pitch), and its loudness.
    std::vector<int> pitch;
    std::vector<float> level;
    for (std::size_t start = 0; start + window <= mono.size(); start += hop) {
        double energy = 0.0;
        for (std::size_t i = 0; i < static_cast<std::size_t>(span); ++i) energy += static_cast<double>(mono[start + i]) * mono[start + i];
        const double rms = std::sqrt(energy / span);
        level.push_back(static_cast<float>(rms));
        if (20.0 * std::log10(std::max(rms, 1e-9)) < quietDb) { pitch.push_back(-1); continue; }
        const double period = resynthesis::findPeriod(mono.data(), mono.size(), start, minLag, maxLag, span);
        if (!(period > 0.0)) { pitch.push_back(-1); continue; }
        const int midi = static_cast<int>(std::lround(69.0 + 12.0 * std::log2(rate / period / 440.0)));
        pitch.push_back(midi >= lowestPitch && midi <= highestPitch ? midi : -1);
    }
    // A median of five frames: a one- or two-frame wobble does not split a note.
    std::vector<int> smooth(pitch.size(), -1);
    for (std::size_t i = 0; i < pitch.size(); ++i) {
        int around[5]; int n = 0;
        for (int d = -2; d <= 2; ++d) {
            const auto j = static_cast<std::ptrdiff_t>(i) + d;
            if (j >= 0 && j < static_cast<std::ptrdiff_t>(pitch.size())) around[n++] = pitch[static_cast<std::size_t>(j)];
        }
        std::sort(around, around + n);
        smooth[i] = around[n / 2];
    }
    // Runs of one pitch become notes, from the frame where the run begins.
    const double offset = 0.0;
    float loudest = 0.0f;
    for (const float l : level) loudest = std::max(loudest, l);
    for (std::size_t i = 0; i < smooth.size();) {
        if (smooth[i] < 0) { ++i; continue; }
        std::size_t j = i;
        float peak = 0.0f;
        while (j < smooth.size() && smooth[j] == smooth[i]) { peak = std::max(peak, level[j]); ++j; }
        const double start = static_cast<double>(i * hop) / rate + offset, length = static_cast<double>((j - i) * hop) / rate;
        if (length >= minNoteSeconds) {
            const float velocity = loudest > 0.0f ? std::clamp(0.35f + 0.6f * peak / loudest, 0.1f, 1.0f) : 0.8f;
            notes.push_back({start, length, smooth[i], velocity});
        }
        i = j;
    }
    return notes;
}

// The notes as a Piano Roll clip at `bpm` (16 steps a bar), its loop the whole bars they need (at most 16 bars;
// notes past that are left out and `truncated` says so).
inline PianoRollPattern toPattern(const std::vector<Note>& notes, double bpm, bool& truncated) {
    truncated = false;
    PianoRollPattern pattern;
    const double stepsPerSecond = std::max(1.0, bpm) / 60.0 * 4.0;
    double end = 0.0;
    for (const auto& n : notes) end = std::max(end, (n.start + n.length) * stepsPerSecond);
    pattern.loopSteps = std::clamp(static_cast<int>(std::ceil(std::max(end, 1.0) / 16.0)) * 16, 16, PianoRollPattern::maxLoopSteps);
    for (const auto& n : notes) {
        const double start = n.start * stepsPerSecond;
        if (start >= pattern.loopSteps) { truncated = true; continue; }
        const double length = std::min(n.length * stepsPerSecond, pattern.loopSteps - start);
        if (length < PianoRollPattern::minLength) continue;
        if (pattern.add(n.pitch, start, length, n.velocity) == 0) { truncated = true; break; }
    }
    return pattern;
}

// ---- Drums (CONV-01 part 2) -----------------------------------------------------------------------------------
// The hits of a drum recording as General MIDI drum notes: kick (36) from the low band (below about 120 Hz), snare (38)
// from the middle band (around 1.8 kHz) and closed hi-hat (42) from the top band (above about 7 kHz). Each band's level
// is measured every 5 ms; a hit is a level that jumps well above the band's recent level and stands out against the
// band's loudest hit. A middle-band jump with a kick is a snare only if it is at least half as strong as the loudest
// snare (otherwise it is the kick's click and a hi-hat's edge); a top-band hit with a snare is the snare's noise.
inline constexpr int kickNote = 36, snareNote = 38, hatNote = 42;
inline constexpr double drumHopSeconds = 0.005, drumGapSeconds = 0.05, drumTogetherSeconds = 0.03;

inline std::vector<Note> detectDrums(const SessionAudioClip& clip) {
    std::vector<Note> hits;
    if (clip.streamed() || clip.frames < 1024 || !(clip.sampleRate > 0.0)) return hits;
    const double rate = clip.sampleRate;
    using dsp::FilterMode;
    const auto lowPass = dsp::designFilter(FilterMode::lowPass, 120.0, 0.7071, rate);
    const auto midPass = dsp::designFilter(FilterMode::bandPass, 1800.0, 0.7, rate);
    const auto highPass = dsp::designFilter(FilterMode::highPass, 7000.0, 0.7071, rate);
    std::array<dsp::BiquadState, 2> low{}, high{};
    dsp::BiquadState mid{};
    const auto hop = std::max<std::size_t>(1, static_cast<std::size_t>(rate * drumHopSeconds));
    std::array<std::vector<double>, 3> energy;   // low, middle, top: mean square per hop
    std::array<double, 3> sum{};
    for (std::size_t i = 0; i < clip.frames; ++i) {
        const double x = clip.channels == 2 ? 0.5 * (clip.sampleAt(0, i) + clip.sampleAt(1, i)) : clip.sampleAt(0, i);
        const double l = low[1].process(lowPass, low[0].process(lowPass, x));
        const double m = mid.process(midPass, x);
        const double h = high[1].process(highPass, high[0].process(highPass, x));
        sum[0] += l * l; sum[1] += m * m; sum[2] += h * h;
        if ((i + 1) % hop == 0) { for (int b = 0; b < 3; ++b) { energy[static_cast<std::size_t>(b)].push_back(sum[static_cast<std::size_t>(b)] / hop); sum[static_cast<std::size_t>(b)] = 0.0; } }
    }
    // Each band's onsets: a hop at least six times the mean of the four before, and at least a thirtieth of the band's
    // loudest hop, no closer than 50 ms to the last. Its strength is the loudest hop in the next 30 ms.
    struct Onset { std::size_t at; double strength; };
    std::array<std::vector<Onset>, 3> onsets;
    const auto gap = static_cast<std::size_t>(drumGapSeconds / drumHopSeconds);
    const auto ahead = static_cast<std::size_t>(drumTogetherSeconds / drumHopSeconds);
    for (std::size_t b = 0; b < 3; ++b) {
        const auto& e = energy[b];
        double loudest = 0.0;
        for (const double v : e) loudest = std::max(loudest, v);
        if (!(loudest > 1e-10)) continue;
        std::size_t last = 0; bool any = false;
        for (std::size_t n = 0; n < e.size(); ++n) {   // a hit on the very first hop counts too (nothing before it)
            double before = 0.0; int count = 0;
            for (std::size_t k = n >= 4 ? n - 4 : 0; k < n; ++k) { before += e[k]; ++count; }
            before /= std::max(1, count);
            if (e[n] < loudest / 30.0 || e[n] < 6.0 * before + 1e-12 || (any && n - last < gap)) continue;
            double strength = 0.0;
            for (std::size_t k = n; k < std::min(e.size(), n + ahead); ++k) strength = std::max(strength, e[k]);
            onsets[b].push_back({n, strength / loudest});
            last = n; any = true;
        }
    }
    const auto coincident = [&](const std::vector<Onset>& list, std::size_t at) {
        for (const auto& o : list) if ((o.at > at ? o.at - at : at - o.at) <= ahead) return &o;
        return static_cast<const Onset*>(nullptr);
    };
    const auto velocity = [](double strength) { return static_cast<float>(std::clamp(0.35 + 0.65 * std::sqrt(strength), 0.1, 1.0)); };
    for (const auto& o : onsets[0]) hits.push_back({static_cast<double>(o.at * hop) / rate, 0.1, kickNote, velocity(o.strength)});
    std::vector<Onset> snares;
    for (const auto& o : onsets[1]) {
        // With a kick, a middle-band jump is the kick's click (and a hi-hat's edge) unless it is at least half as
        // strong as the loudest snare.
        if (o.strength < (coincident(onsets[0], o.at) != nullptr ? 0.5 : 0.2)) continue;
        snares.push_back(o);
        hits.push_back({static_cast<double>(o.at * hop) / rate, 0.1, snareNote, velocity(o.strength)});
    }
    for (const auto& o : onsets[2]) {
        if (coincident(snares, o.at) != nullptr) continue;   // the snare's noise
        hits.push_back({static_cast<double>(o.at * hop) / rate, 0.1, hatNote, velocity(o.strength)});
    }
    std::sort(hits.begin(), hits.end(), [](const Note& a, const Note& b) { return a.start < b.start || (a.start == b.start && a.pitch < b.pitch); });
    return hits;
}

} // namespace alien::audio_to_midi
