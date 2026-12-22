#pragma once
// PITCH-01 (part 2): note-level pitch editing of a Session audio clip, in the manner of Logic's Flex Pitch and FL's
// Newtone. detect() finds the notes of a monophonic voice or instrument; render() moves chosen notes by semitones and
// returns a new decoded clip of the same rate, channels and length, lined up with the original.
//
// - Detection: the mid signal is averaged down to about 12 kHz and its pitch found every 64 of those samples (about 5 ms)
//   between 70 Hz and 1 kHz with the cumulative mean normalised difference of YIN, as the Pitch Correct effect does. A
//   note is a run of frames within half a semitone of its running middle pitch, bridged over gaps of up to three
//   unpitched frames, and at least ten frames long.
// - Rendering: the delay-line shifter of PitchCorrect.h with its ratio set by the note under it (forcedRatio), and a few
//   milliseconds of glide between one note's ratio and the next. Its reported delay is dropped.
// - Timing (PARITY-39): a note found by detect() can be moved earlier or later by up to a second. Its frames are copied to
//   the new place with a 2 ms fade at each end, and the place it left falls silent. Notes keep their pitch and length; the
//   clip keeps its length. renderTiming() is that move.
// Message thread or a worker: both allocate. At most one minute of audio.
#include "PitchCorrect.h"
#include "SessionAudioClip.h"
#include <algorithm>
#include <array>
#include <cmath>
#include <limits>
#include <memory>
#include <new>
#include <vector>

namespace alien::pitch_notes {

inline constexpr double maxSeconds = 60.0, maxSemitones = 12.0;
inline constexpr std::size_t maxNotes = 256;

struct Note { std::size_t start{}, end{}; double midi{}; };            // clip frames, end exclusive; fractional MIDI pitch
struct Edit { std::size_t start{}, end{}; double semitones{}; };       // a frame range moved by semitones

inline bool validEdits(const std::vector<Edit>& edits, std::size_t frames) noexcept {
    std::size_t previousEnd = 0;
    for (const auto& e : edits) {
        if (e.start < previousEnd || e.end <= e.start || e.end > frames) return false;
        if (!std::isfinite(e.semitones) || std::abs(e.semitones) > maxSemitones) return false;
        previousEnd = e.end;
    }
    return true;
}

// A note's frames moved by `shift` frames (negative is earlier). `start` and `end` are the note's place in the clip now.
struct TimingEdit { std::size_t start{}, end{}; std::int64_t shift{}; };
inline constexpr double maxShiftSeconds = 1.0;

// Edits in clip order, each note inside the clip, and the places the notes move to inside the clip and in the same order
// without overlapping one another.
inline bool validTimingEdits(const std::vector<TimingEdit>& edits, std::size_t frames, double sampleRate) noexcept {
    if (!(sampleRate > 0.0)) return false;
    const auto limit = static_cast<std::int64_t>(maxShiftSeconds * sampleRate);
    std::size_t previousEnd = 0;
    std::int64_t previousMovedEnd = 0;
    for (const auto& e : edits) {
        if (e.start < previousEnd || e.end <= e.start || e.end > frames) return false;
        if (e.shift > limit || e.shift < -limit) return false;
        const auto movedStart = static_cast<std::int64_t>(e.start) + e.shift, movedEnd = static_cast<std::int64_t>(e.end) + e.shift;
        if (movedStart < previousMovedEnd || movedEnd > static_cast<std::int64_t>(frames)) return false;
        previousEnd = e.end; previousMovedEnd = movedEnd;
    }
    return true;
}

inline std::vector<Note> detect(const SessionAudioClip& clip) try {
    std::vector<Note> notes;
    if (clip.streamed() || clip.keyZones || clip.frames == 0 || !(clip.sampleRate > 0.0)
        || static_cast<double>(clip.frames) / clip.sampleRate > maxSeconds) return notes;
    const int factor = std::max(1, static_cast<int>(std::lround(clip.sampleRate / 12000.0)));
    const double reducedRate = clip.sampleRate / factor;
    const int minLag = std::max(2, static_cast<int>(std::floor(reducedRate / dsp::PitchCorrector::highestHz)));
    const int maxLag = static_cast<int>(std::ceil(reducedRate / dsp::PitchCorrector::lowestHz));
    const int span = maxLag, hop = dsp::PitchCorrector::hop, reach = span + maxLag + 2;
    std::vector<float> reduced(clip.frames / static_cast<std::size_t>(factor));
    for (std::size_t i = 0; i < reduced.size(); ++i) {
        double sum = 0.0;
        for (int j = 0; j < factor; ++j) {
            const auto frame = i * static_cast<std::size_t>(factor) + static_cast<std::size_t>(j);
            sum += 0.5 * (clip.sampleAt(0, frame) + clip.sampleAt(1, frame));
        }
        reduced[i] = static_cast<float>(sum / factor);
    }
    if (reduced.size() < static_cast<std::size_t>(reach)) return notes;

    // One pitch (fractional MIDI, or NaN) per hop.
    const auto frameCount = (reduced.size() - static_cast<std::size_t>(reach)) / static_cast<std::size_t>(hop) + 1;
    std::vector<double> pitch(frameCount, std::numeric_limits<double>::quiet_NaN());
    std::vector<double> difference(static_cast<std::size_t>(maxLag + 2));
    for (std::size_t f = 0; f < frameCount; ++f) {
        const float* x = reduced.data() + f * static_cast<std::size_t>(hop);
        double energy = 0.0;
        for (int j = 0; j < span; ++j) energy += static_cast<double>(x[j]) * x[j];
        if (energy / span < 1e-5) continue;
        double running = 0.0;
        for (int tau = 1; tau <= maxLag + 1; ++tau) {
            double sum = 0.0;
            for (int j = 0; j < span; ++j) { const double e = static_cast<double>(x[j]) - x[j + tau]; sum += e * e; }
            running += sum;
            difference[static_cast<std::size_t>(tau)] = running > 0.0 ? sum * tau / running : 1.0;
        }
        int best = -1;
        for (int tau = minLag; tau <= maxLag; ++tau)
            if (difference[static_cast<std::size_t>(tau)] < 0.15) {
                while (tau + 1 <= maxLag && difference[static_cast<std::size_t>(tau + 1)] < difference[static_cast<std::size_t>(tau)]) ++tau;
                best = tau; break;
            }
        if (best < 0) continue;
        const double y0 = difference[static_cast<std::size_t>(best - 1)], y1 = difference[static_cast<std::size_t>(best)], y2 = difference[static_cast<std::size_t>(best + 1)];
        const double bend = y0 - 2.0 * y1 + y2;
        const double period = best + (bend > 0.0 ? std::clamp(0.5 * (y0 - y2) / bend, -0.5, 0.5) : 0.0);
        pitch[f] = 69.0 + 12.0 * std::log2(reducedRate / period / 440.0);
    }

    // Frames of one note run from its first to its last voiced frame; each covers hop reduced samples centred on its window.
    const auto frameStart = [&](std::size_t f) { return (f * static_cast<std::size_t>(hop) + static_cast<std::size_t>(span)) * static_cast<std::size_t>(factor); };
    constexpr std::size_t minFrames = 10, maxGap = 3;
    std::vector<double> run;
    std::size_t first = 0, last = 0, gap = 0;
    const auto middle = [&] { auto copy = run; std::nth_element(copy.begin(), copy.begin() + static_cast<std::ptrdiff_t>(copy.size() / 2), copy.end()); return copy[copy.size() / 2]; };
    const auto close = [&] {
        if (run.size() >= minFrames && notes.size() < maxNotes) {
            const auto half = static_cast<std::size_t>(hop / 2) * static_cast<std::size_t>(factor);
            const auto from = std::min(frameStart(first) - half, clip.frames);
            const auto to = std::min(frameStart(last) + half, clip.frames);
            if (to > from + static_cast<std::size_t>(hop) * static_cast<std::size_t>(factor)) notes.push_back({from, to, middle()});
        }
        run.clear(); gap = 0;
    };
    for (std::size_t f = 0; f < frameCount; ++f) {
        if (std::isnan(pitch[f])) { if (!run.empty() && ++gap > maxGap) close(); continue; }
        if (!run.empty() && std::abs(pitch[f] - middle()) > 0.5) close();
        if (run.empty()) first = f;
        run.push_back(pitch[f]); last = f; gap = 0;
    }
    close();
    // Neighbouring notes meet exactly where the later one starts.
    for (std::size_t i = 1; i < notes.size(); ++i) if (notes[i - 1].end > notes[i].start) notes[i - 1].end = notes[i].start;
    return notes;
} catch (const std::bad_alloc&) { return {}; }

// The clip with each edit's frames moved by its semitones; null when the clip or an edit cannot be rendered.
inline std::shared_ptr<SessionAudioClip> render(const SessionAudioClip& input, const std::vector<Edit>& edits, float glideMs = 6.0f) try {
    if (input.streamed() || input.keyZones || input.frames == 0 || !(input.sampleRate > 0.0)
        || static_cast<double>(input.frames) / input.sampleRate > maxSeconds || !validEdits(edits, input.frames)) return {};
    dsp::PitchCorrector shifter;
    shifter.prepare(input.sampleRate);
    const auto latency = static_cast<std::size_t>(shifter.latencySamples());
    auto out = std::make_shared<SessionAudioClip>();
    out->sampleRate = input.sampleRate; out->channels = input.channels; out->frames = input.frames;
    out->left.assign(input.frames, 0.0f);
    if (input.channels == 2) out->right.assign(input.frames, 0.0f);
    dsp::PitchCorrector::Settings settings;
    settings.speedMs = glideMs; settings.mix = 1.0f; settings.classes = 0x0fff;
    constexpr std::size_t block = 64;
    std::array<float, block> l{}, r{};
    const auto total = input.frames + latency;
    std::size_t edit = 0;
    for (std::size_t at = 0; at < total; at += block) {
        const auto count = std::min(block, total - at);
        // The output frames this block produces are `latency` earlier than the input frames it reads.
        const auto middleOut = at + count / 2 >= latency ? at + count / 2 - latency : 0;
        while (edit < edits.size() && edits[edit].end <= middleOut) ++edit;
        const bool inside = edit < edits.size() && middleOut >= edits[edit].start;
        settings.forcedRatio = inside ? std::exp2(edits[edit].semitones / 12.0) : 1.0;
        for (std::size_t i = 0; i < count; ++i) {
            const auto frame = at + i;
            l[i] = frame < input.frames ? input.sampleAt(0, frame) : 0.0f;
            r[i] = frame < input.frames ? input.sampleAt(1, frame) : 0.0f;
        }
        shifter.process(l.data(), r.data(), static_cast<int>(count), settings);
        for (std::size_t i = 0; i < count; ++i) {
            const auto frame = at + i;
            if (frame < latency) continue;
            const auto target = frame - latency;
            out->left[target] = l[i];
            if (input.channels == 2) out->right[target] = r[i];
        }
    }
    out->buildWaveform();
    return out;
} catch (const std::bad_alloc&) { return {}; }

// The clip with each edit's note moved by its shift; null when the clip or an edit cannot be rendered.
inline std::shared_ptr<SessionAudioClip> renderTiming(const SessionAudioClip& input, const std::vector<TimingEdit>& edits) try {
    if (input.streamed() || input.keyZones || input.frames == 0 || !(input.sampleRate > 0.0)
        || static_cast<double>(input.frames) / input.sampleRate > maxSeconds || !validTimingEdits(edits, input.frames, input.sampleRate)) return {};
    auto out = std::make_shared<SessionAudioClip>();
    out->sampleRate = input.sampleRate; out->channels = input.channels; out->frames = input.frames;
    out->left.assign(input.left.begin(), input.left.end());
    if (input.channels == 2) out->right.assign(input.right.begin(), input.right.end());
    if (out->left.size() != input.frames || (input.channels == 2 && out->right.size() != input.frames)) return {};
    const auto fade = static_cast<std::size_t>(0.002 * input.sampleRate);
    for (const auto& e : edits) {   // the places the notes leave fall silent first, so a note may move into another's old place
        if (e.shift == 0) continue;
        std::fill(out->left.begin() + static_cast<std::ptrdiff_t>(e.start), out->left.begin() + static_cast<std::ptrdiff_t>(e.end), 0.0f);
        if (input.channels == 2) std::fill(out->right.begin() + static_cast<std::ptrdiff_t>(e.start), out->right.begin() + static_cast<std::ptrdiff_t>(e.end), 0.0f);
    }
    for (const auto& e : edits) {
        if (e.shift == 0) continue;
        const auto length = e.end - e.start, edge = std::min(fade, length / 2);
        for (std::size_t i = 0; i < length; ++i) {
            const float gain = i < edge ? static_cast<float>(i) / static_cast<float>(edge)
                             : length - 1 - i < edge ? static_cast<float>(length - 1 - i) / static_cast<float>(edge) : 1.0f;
            const auto target = static_cast<std::size_t>(static_cast<std::int64_t>(e.start + i) + e.shift);
            out->left[target] += gain * input.sampleAt(0, e.start + i);
            if (input.channels == 2) out->right[target] += gain * input.sampleAt(1, e.start + i);
        }
    }
    out->buildWaveform();
    return out;
} catch (const std::bad_alloc&) { return {}; }

} // namespace alien::pitch_notes
