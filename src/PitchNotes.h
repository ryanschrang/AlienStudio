#pragma once
// PITCH-01 (part 2): note-level pitch editing of a Session audio clip, in the manner of Logic's Flex Pitch and FL's
// Newtone. detect() finds the notes of a monophonic voice or instrument; render() moves chosen notes by semitones and
// scales their vibrato, and returns a new decoded clip of the same rate, channels and length, lined up with the original.
//
// - Detection: the mid signal is averaged down to about 12 kHz and its pitch found every 64 of those samples (about 5 ms)
//   between 70 Hz and 1 kHz with the cumulative mean normalised difference of YIN, as the Pitch Correct effect does. A
//   note is a run of frames within half a semitone of its running middle pitch, bridged over gaps of up to three
//   unpitched frames, and at least ten frames long. A swing outside that half semitone which comes back within about a
//   tenth of a second (a little longer near a note's start, where its middle is not yet settled) stays in the note: a
//   vibrato of up to about 80 cents either way, and so a shorter ornament too. Each note keeps its pitch curve.
// - Edges: pitch is read over a window, so it places a note's ends a few milliseconds late. Where silence lies within
//   40 ms of an end, the end moves to where the sound starts or stops (and 2 ms beyond, for the fades).
// - Rendering (PARITY-39): pitch-synchronous overlap-add. Grains two periods long are cut at the clip's own pitch periods
//   and laid down closer together or farther apart, never resampled, so the spectral envelope (the formants) stays where
//   it was. Frames outside the edited notes are copied as they are; an edited note is cross-faded in at its ends.
// - Formants (PARITY-39): a note's formants can be moved by up to 12 semitones on their own. Each grain is then read
//   faster or slower, which moves its spectral envelope, while the spacing of the grains still sets the pitch.
// - Vibrato depth: how far a note's pitch curve swings around its middle pitch, from 0% (flat) to 200%.
// - Timing (PARITY-39): a note found by detect() can be moved earlier or later by up to a second, and made from half to
//   twice as long (the same grains, repeated or skipped, so the pitch stays). It is laid into its new place with a 2 ms
//   fade at each end, and the place it left falls silent. The clip keeps its length. renderTiming() is that edit.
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

inline constexpr double maxSeconds = 60.0, maxSemitones = 12.0, maxVibrato = 2.0, maxFormant = 12.0;
inline constexpr std::size_t maxNotes = 256;
inline constexpr double maxSwingSemitones = 2.0;   // the most of a pitch curve's swing that vibrato depth scales

// Clip frames, end exclusive; fractional MIDI pitch. `curve` is the pitch through the note, one value per tracking hop.
struct Note { std::size_t start{}, end{}; double midi{}; std::vector<float> curve{}; };
// A frame range moved by semitones, its pitch swing scaled by `vibrato` (1 leaves it as it was) and its formants moved
// by `formant` semitones.
struct Edit { std::size_t start{}, end{}; double semitones{}; double vibrato{1.0}; double formant{}; };

inline bool validEdits(const std::vector<Edit>& edits, std::size_t frames) noexcept {
    std::size_t previousEnd = 0;
    for (const auto& e : edits) {
        if (e.start < previousEnd || e.end <= e.start || e.end > frames) return false;
        if (!std::isfinite(e.semitones) || std::abs(e.semitones) > maxSemitones) return false;
        if (!(e.vibrato >= 0.0 && e.vibrato <= maxVibrato)) return false;
        if (!(std::abs(e.formant) <= maxFormant)) return false;
        previousEnd = e.end;
    }
    return true;
}

// A note's frames moved by `shift` frames (negative is earlier) and made `grow` frames longer (negative is shorter).
// `start` and `end` are the note's place in the clip now.
struct TimingEdit { std::size_t start{}, end{}; std::int64_t shift{}; std::int64_t grow{}; };
inline constexpr double maxShiftSeconds = 1.0;

// Edits in clip order, each note inside the clip and from half to twice its length, and the places the notes move to
// inside the clip and in the same order without overlapping one another.
inline bool validTimingEdits(const std::vector<TimingEdit>& edits, std::size_t frames, double sampleRate) noexcept {
    if (!(sampleRate > 0.0)) return false;
    const auto limit = static_cast<std::int64_t>(maxShiftSeconds * sampleRate);
    std::size_t previousEnd = 0;
    std::int64_t previousMovedEnd = 0;
    for (const auto& e : edits) {
        if (e.start < previousEnd || e.end <= e.start || e.end > frames) return false;
        if (e.shift > limit || e.shift < -limit) return false;
        const auto length = static_cast<std::int64_t>(e.end - e.start);
        if (e.grow > length || e.grow < -(length / 2)) return false;
        const auto movedStart = static_cast<std::int64_t>(e.start) + e.shift, movedEnd = movedStart + length + e.grow;
        if (movedStart < previousMovedEnd || movedEnd > static_cast<std::int64_t>(frames)) return false;
        previousEnd = e.end; previousMovedEnd = movedEnd;
    }
    return true;
}

namespace detail {

// The pitch (fractional MIDI, or NaN) every `step` clip frames. `noteAt` places a value as detect() bounds its notes;
// `centre` is the middle of the samples the value was read from, which rendering needs to follow a vibrato.
struct Track {
    std::vector<double> pitch, centre;
    std::size_t first{}, step{};
    std::size_t noteAt(std::size_t f) const noexcept { return first + f * step; }
};

inline bool readable(const SessionAudioClip& clip) noexcept {
    return !clip.streamed() && !clip.keyZones && clip.frames != 0 && clip.sampleRate > 0.0
        && static_cast<double>(clip.frames) / clip.sampleRate <= maxSeconds;
}

inline Track track(const SessionAudioClip& clip) {
    Track out;
    const int factor = std::max(1, static_cast<int>(std::lround(clip.sampleRate / 12000.0)));
    const double reducedRate = clip.sampleRate / factor;
    const int minLag = std::max(2, static_cast<int>(std::floor(reducedRate / dsp::PitchCorrector::highestHz)));
    const int maxLag = static_cast<int>(std::ceil(reducedRate / dsp::PitchCorrector::lowestHz));
    const int span = maxLag, hop = dsp::PitchCorrector::hop, reach = span + maxLag + 2;
    out.first = static_cast<std::size_t>(span) * static_cast<std::size_t>(factor);
    out.step = static_cast<std::size_t>(hop) * static_cast<std::size_t>(factor);
    std::vector<float> reduced(clip.frames / static_cast<std::size_t>(factor));
    for (std::size_t i = 0; i < reduced.size(); ++i) {
        double sum = 0.0;
        for (int j = 0; j < factor; ++j) {
            const auto frame = i * static_cast<std::size_t>(factor) + static_cast<std::size_t>(j);
            sum += 0.5 * (clip.sampleAt(0, frame) + clip.sampleAt(1, frame));
        }
        reduced[i] = static_cast<float>(sum / factor);
    }
    if (reduced.size() < static_cast<std::size_t>(reach)) return out;

    const auto frameCount = (reduced.size() - static_cast<std::size_t>(reach)) / static_cast<std::size_t>(hop) + 1;
    out.pitch.assign(frameCount, std::numeric_limits<double>::quiet_NaN());
    out.centre.assign(frameCount, 0.0);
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
        out.pitch[f] = 69.0 + 12.0 * std::log2(reducedRate / period / 440.0);
        out.centre[f] = (static_cast<double>(f) * hop + 0.5 * (span + period)) * factor;
    }
    return out;
}

// The voiced values of a track, for reading the pitch at any clip frame.
struct Contour {
    std::vector<double> at, midi;
    double reach{};   // how far from a voiced value the clip still counts as pitched
    explicit Contour(const Track& t) : reach(3.0 * static_cast<double>(t.step)) {
        for (std::size_t f = 0; f < t.pitch.size(); ++f)
            if (!std::isnan(t.pitch[f])) { at.push_back(t.centre[f]); midi.push_back(t.pitch[f]); }
    }
    double midiAt(double frame) const noexcept {   // NaN where unpitched
        const auto next = static_cast<std::size_t>(std::lower_bound(at.begin(), at.end(), frame) - at.begin());
        const bool after = next < at.size() && at[next] - frame <= reach, before = next > 0 && frame - at[next - 1] <= reach;
        if (after && before) return midi[next - 1] + (midi[next] - midi[next - 1]) * (frame - at[next - 1]) / std::max(1.0, at[next] - at[next - 1]);
        if (after) return midi[next];
        if (before) return midi[next - 1];
        return std::numeric_limits<double>::quiet_NaN();
    }
    double middle(std::size_t from, std::size_t to) const {
        std::vector<double> inside;
        for (std::size_t i = 0; i < at.size(); ++i)
            if (at[i] >= static_cast<double>(from) && at[i] < static_cast<double>(to)) inside.push_back(midi[i]);
        if (inside.empty()) return std::numeric_limits<double>::quiet_NaN();
        std::nth_element(inside.begin(), inside.begin() + static_cast<std::ptrdiff_t>(inside.size() / 2), inside.end());
        return inside[inside.size() / 2];
    }
    // One pitch period in clip frames; 10 ms where unpitched.
    double periodAt(double frame, double rate) const noexcept {
        const double m = midiAt(frame);
        return std::isnan(m) ? 0.01 * rate : rate / (440.0 * std::exp2((m - 69.0) / 12.0));
    }
};

// The frames [from, to) laid into `outLength` frames, their pitch multiplied by `ratioAt(source frame)`: two-period
// grains cut at the clip's own periods and overlapped. They are resampled only to move the formants by `formant` (a
// frequency ratio): each then keeps its two source periods but lasts 1 / formant as long.
struct Grains { std::vector<float> left, right; };
template <class RatioAt>
Grains overlapAdd(const SessionAudioClip& clip, const Contour& contour, std::size_t from, std::size_t to, std::size_t outLength, const RatioAt& ratioAt, double formant = 1.0) {
    const bool moveFormants = formant != 1.0;
    const auto mono = [&](std::int64_t i) {
        return i >= 0 && i < static_cast<std::int64_t>(clip.frames) ? 0.5 * (clip.sampleAt(0, static_cast<std::size_t>(i)) + clip.sampleAt(1, static_cast<std::size_t>(i))) : 0.0;
    };
    // Marks a period apart, each placed where the wave best matches the one around the mark before it.
    std::vector<std::int64_t> marks{static_cast<std::int64_t>(from)};
    if (moveFormants) {
        // A resampled grain lines up with its neighbours only around its own middle, so the middles go where each
        // period has its energy: its loudest eighth.
        const auto p = std::max<std::int64_t>(2, std::llround(contour.periodAt(static_cast<double>(from), clip.sampleRate))), wide = p / 16;
        double most = -1.0;
        for (std::int64_t c = 0; c < p; ++c) {
            double energy = 0.0;
            for (std::int64_t i = -wide; i <= wide; ++i) { const double x = mono(static_cast<std::int64_t>(from) + c + i); energy += x * x; }
            if (energy > most) { most = energy; marks[0] = static_cast<std::int64_t>(from) + c; }
        }
        marks[0] = std::min(marks[0], static_cast<std::int64_t>(to) - 1);
    }
    while (marks.back() < static_cast<std::int64_t>(to)) {
        const auto m = marks.back();
        const double period = contour.periodAt(static_cast<double>(m), clip.sampleRate);
        const auto p = std::max<std::int64_t>(2, std::llround(period)), slack = p * 3 / 20;
        std::int64_t best = 0;
        double bestScore = 0.0;
        for (std::int64_t d = -slack; d <= slack; ++d) {
            double dot = 0.0, energy = 0.0;
            for (std::int64_t i = -p / 2; i < p / 2; ++i) {
                const double b = mono(m + p + d + i);
                dot += mono(m + i) * b; energy += b * b;
            }
            const double score = energy > 0.0 ? dot / std::sqrt(energy) : 0.0;
            if (score > bestScore) { bestScore = score; best = d; }
        }
        marks.push_back(m + p + best);
    }

    Grains out;
    out.left.assign(outLength, 0.0f); out.right.assign(outLength, 0.0f);
    std::vector<float> weight(outLength, 0.0f);
    const double scale = static_cast<double>(to - from) / static_cast<double>(outLength);
    const auto read = [&](int channel, double at) {
        const double base = std::floor(at);
        const auto i = static_cast<std::int64_t>(base);
        if (i < 0 || i + 1 >= static_cast<std::int64_t>(clip.frames)) return 0.0;
        const double a = clip.sampleAt(channel, static_cast<std::size_t>(i)), b = clip.sampleAt(channel, static_cast<std::size_t>(i + 1));
        return a + (b - a) * (at - base);
    };
    // Formants moved up squeeze the wave, so what would pass the top of the band is taken out of the source first.
    std::array<std::vector<float>, 2> smooth;
    const auto margin = static_cast<std::int64_t>(0.05 * clip.sampleRate);
    const auto smoothFrom = std::max<std::int64_t>(0, static_cast<std::int64_t>(from) - margin), smoothTo = std::min(static_cast<std::int64_t>(clip.frames), static_cast<std::int64_t>(to) + margin);
    if (formant > 1.0) {
        constexpr int reach = 24;
        std::array<double, 2 * reach + 1> taps{};
        double total = 0.0;
        for (int k = -reach; k <= reach; ++k) {
            const double x = 3.141592653589793 * k * 0.95 / formant;
            total += taps[static_cast<std::size_t>(k + reach)] = (k == 0 ? 1.0 : std::sin(x) / x) * (0.5 + 0.5 * std::cos(3.141592653589793 * k / (reach + 1)));
        }
        for (int channel = 0; channel < clip.channels; ++channel) {
            auto& wave = smooth[static_cast<std::size_t>(channel)];
            wave.resize(static_cast<std::size_t>(smoothTo - smoothFrom));
            for (auto i = smoothFrom; i < smoothTo; ++i) {
                double sum = 0.0;
                for (int k = -reach; k <= reach; ++k)
                    if (i + k >= 0 && i + k < static_cast<std::int64_t>(clip.frames)) sum += taps[static_cast<std::size_t>(k + reach)] * clip.sampleAt(channel, static_cast<std::size_t>(i + k));
                wave[static_cast<std::size_t>(i - smoothFrom)] = static_cast<float>(sum / total);
            }
        }
    }
    const auto readMoved = [&](int channel, double place) {
        if (formant < 1.0) return read(channel, place);
        const double base = std::floor(place);
        const auto i = static_cast<std::int64_t>(base);
        if (i < smoothFrom || i + 1 >= smoothTo) return 0.0;
        const auto& wave = smooth[channel < clip.channels ? static_cast<std::size_t>(channel) : 0];
        const double a = wave[static_cast<std::size_t>(i - smoothFrom)], b = wave[static_cast<std::size_t>(i + 1 - smoothFrom)];
        return a + (b - a) * (place - base);
    };
    double at = moveFormants ? -static_cast<double>(marks[1] - marks[0]) / formant : 0.0, half = 0.0;
    do {
        const double source = static_cast<double>(from) + std::min(at, static_cast<double>(outLength)) * scale;
        auto next = static_cast<std::size_t>(std::lower_bound(marks.begin(), marks.end(), static_cast<std::int64_t>(source)) - marks.begin());
        next = std::min(next, marks.size() - 1);
        if (next > 0 && source - static_cast<double>(marks[next - 1]) < static_cast<double>(marks[next]) - source) --next;
        half = static_cast<double>(next + 1 < marks.size() ? marks[next + 1] - marks[next] : marks[next] - marks[next - 1]);
        if (moveFormants) {
            const double ratio = std::clamp(ratioAt(source), 0.25, 4.0), wide = half / formant, gain = formant / std::max(1.0, ratio);
            const auto first = std::max<std::int64_t>(0, static_cast<std::int64_t>(std::ceil(at - wide)));
            const auto last = std::min<std::int64_t>(static_cast<std::int64_t>(outLength) - 1, static_cast<std::int64_t>(std::floor(at + wide)));
            for (auto n = first; n <= last; ++n) {
                const double u = (static_cast<double>(n) - at) * formant, window = gain * (0.5 + 0.5 * std::cos(3.141592653589793 * u / half));
                const auto i = static_cast<std::size_t>(n);
                out.left[i] += static_cast<float>(window * readMoved(0, static_cast<double>(marks[next]) + u));
                out.right[i] += static_cast<float>(window * readMoved(1, static_cast<double>(marks[next]) + u));
            }
            at += half / ratio;
            continue;
        }
        const auto low = std::max<std::int64_t>(0, static_cast<std::int64_t>(std::ceil(at - half)));
        const auto high = std::min<std::int64_t>(static_cast<std::int64_t>(outLength) - 1, static_cast<std::int64_t>(std::floor(at + half)));
        for (auto n = low; n <= high; ++n) {
            const double u = static_cast<double>(n) - at, window = 0.5 + 0.5 * std::cos(3.141592653589793 * u / half);
            const auto i = static_cast<std::size_t>(n);
            out.left[i] += static_cast<float>(window * read(0, static_cast<double>(marks[next]) + u));
            out.right[i] += static_cast<float>(window * read(1, static_cast<double>(marks[next]) + u));
            weight[i] += static_cast<float>(window);
        }
        at += half / std::clamp(ratioAt(source), 0.25, 4.0);
    } while (at < static_cast<double>(outLength) + half / std::min(1.0, formant));
    for (std::size_t i = 0; i < outLength; ++i)
        if (weight[i] > 1.0f) { out.left[i] /= weight[i]; out.right[i] /= weight[i]; }
    return out;
}

// A note edge moved to the silence next to the sound: `direction` is -1 to seek a start backwards, +1 an end forwards.
// Unchanged when no 5 ms of silence (below `floor`) is found within 40 ms or before `limit`.
inline std::size_t soundEdge(const SessionAudioClip& clip, std::size_t edge, std::size_t limit, int direction, float floor) noexcept {
    const auto reach = static_cast<std::size_t>(0.04 * clip.sampleRate), quietRun = static_cast<std::size_t>(0.005 * clip.sampleRate),
               margin = static_cast<std::size_t>(0.002 * clip.sampleRate);
    const auto room = direction < 0 ? edge - std::min(edge, limit) : std::max(edge, limit) - edge;
    std::size_t quiet = 0;
    for (std::size_t step = 0; step <= std::min(reach, room); ++step) {
        const auto at = direction < 0 ? edge - step : edge + step;   // the sample just outside a note that ends there
        const auto frame = direction < 0 ? (at > 0 ? at - 1 : 0) : at;
        const bool silent = frame >= clip.frames || std::max(std::abs(clip.sampleAt(0, frame)), std::abs(clip.sampleAt(1, frame))) < floor;
        quiet = silent ? quiet + 1 : 0;
        if (quiet >= quietRun || (silent && (direction < 0 ? at == 0 : at >= clip.frames))) {
            const auto sound = direction < 0 ? at + quiet - 1 : at - std::min(at, quiet - 1);
            const auto wide = direction < 0 ? sound - std::min(sound, margin) : sound + margin;
            return direction < 0 ? std::max(wide, limit) : std::min(wide, limit);
        }
    }
    return edge;
}

} // namespace detail

inline std::vector<Note> detect(const SessionAudioClip& clip) try {
    std::vector<Note> notes;
    if (!detail::readable(clip)) return notes;
    const auto t = detail::track(clip);
    const auto& pitch = t.pitch;
    // Frames of one note run from its first to its last voiced frame; each covers one step centred on noteAt().
    // Until a note is about a quarter second old its middle leans to one side of a vibrato, so it may stay away longer.
    constexpr std::size_t minFrames = 10, maxGap = 3, maxAway = 18, maxAwayYoung = 26, youngFrames = 48;
    constexpr double maxSwing = 1.6;                                  // semitones; farther than this is another note at once
    std::vector<double> run;
    std::vector<std::size_t> away;   // frames outside half a semitone that may yet come back
    std::size_t first = 0, last = 0, gap = 0;
    const auto middle = [&] { auto copy = run; std::nth_element(copy.begin(), copy.begin() + static_cast<std::ptrdiff_t>(copy.size() / 2), copy.end()); return copy[copy.size() / 2]; };
    const auto close = [&] {
        if (run.size() >= minFrames && notes.size() < maxNotes) {
            const auto half = t.step / 2;
            const auto from = std::min(t.noteAt(first) - half, clip.frames);
            const auto to = std::min(t.noteAt(last) + half, clip.frames);
            if (to > from + t.step) {
                Note note{from, to, middle(), {}};
                double held = pitch[first];
                for (std::size_t f = first, next = first; f <= last; ++f) {
                    if (std::isnan(pitch[f])) {   // a gap is bridged in a straight line
                        while (next < f || std::isnan(pitch[next])) ++next;
                        held += (pitch[next] - held) / static_cast<double>(next - f + 1);
                    } else held = pitch[f];
                    note.curve.push_back(static_cast<float>(held));
                }
                notes.push_back(std::move(note));
            }
        }
        run.clear(); gap = 0;
    };
    for (std::size_t f = 0; f < pitch.size() || !away.empty(); ++f) {
        const bool ended = f >= pitch.size();
        bool split = ended, broken = ended;
        if (!split) {
            if (std::isnan(pitch[f])) {
                if (run.empty() || ++gap <= maxGap) continue;
                split = broken = true;
            } else if (!run.empty()) {
                const double off = std::abs(pitch[f] - middle());
                if (off > 0.5) {
                    away.push_back(f); gap = 0;
                    if (off <= maxSwing && away.size() <= (run.size() < youngFrames ? maxAwayYoung : maxAway)) continue;
                    split = true;
                }
            }
        }
        if (split) {
            if (broken && !away.empty()) {   // a swing cut off by silence or the clip's end belongs to the note it left
                for (const auto held : away) run.push_back(pitch[held]);
                last = away.back(); away.clear();
            }
            close();
            if (away.empty()) continue;
            f = away.front() - 1;   // the next note starts where the pitch first left this one
            away.clear();
            continue;
        }
        if (run.empty()) first = f;
        for (const auto held : away) run.push_back(pitch[held]);
        away.clear();
        run.push_back(pitch[f]); last = f; gap = 0;
    }
    close();
    // Neighbouring notes meet exactly where the later one starts.
    for (std::size_t i = 1; i < notes.size(); ++i) if (notes[i - 1].end > notes[i].start) notes[i - 1].end = notes[i].start;
    // The ends take in all of the sound, so that an edit leaves no sliver of it behind.
    for (std::size_t i = 0; i < notes.size(); ++i) {
        auto& note = notes[i];
        float peak = 0.0f;
        for (auto f = note.start; f < note.end; ++f) peak = std::max(peak, std::max(std::abs(clip.sampleAt(0, f)), std::abs(clip.sampleAt(1, f))));
        const float floor = 0.02f * peak;
        note.start = detail::soundEdge(clip, note.start, i > 0 ? notes[i - 1].end : 0, -1, floor);
        note.end = detail::soundEdge(clip, note.end, i + 1 < notes.size() ? notes[i + 1].start : clip.frames, 1, floor);
    }
    return notes;
} catch (const std::bad_alloc&) { return {}; }

// How far a note's pitch swings either way, in cents, leaving out its first and last 50 ms.
inline int swingCents(const Note& note) noexcept {
    if (note.curve.size() < 30) return 0;
    const auto range = std::minmax_element(note.curve.begin() + 10, note.curve.end() - 10);
    return static_cast<int>(std::lround(50.0 * (*range.second - *range.first)));
}

// The clip with each edit's note moved by its semitones, its vibrato scaled and its formants moved; null when the clip or an edit cannot
// be rendered.
inline std::shared_ptr<SessionAudioClip> render(const SessionAudioClip& input, const std::vector<Edit>& edits, float fadeMs = 6.0f) try {
    if (!detail::readable(input) || !validEdits(edits, input.frames)) return {};
    auto out = std::make_shared<SessionAudioClip>();
    out->sampleRate = input.sampleRate; out->channels = input.channels; out->frames = input.frames;
    out->left.assign(input.left.begin(), input.left.end());
    if (input.channels == 2) out->right.assign(input.right.begin(), input.right.end());
    if (out->left.size() != input.frames || (input.channels == 2 && out->right.size() != input.frames)) return {};
    const detail::Contour contour(detail::track(input));
    for (const auto& e : edits) {
        if (e.semitones == 0.0 && e.vibrato == 1.0 && e.formant == 0.0) continue;
        const double middle = contour.middle(e.start, e.end);
        const auto ratioAt = [&](double frame) {
            const double pitch = contour.midiAt(frame);
            const double swing = std::isnan(pitch) || std::isnan(middle) ? 0.0 : std::clamp(pitch - middle, -maxSwingSemitones, maxSwingSemitones);
            return std::exp2((e.semitones + (e.vibrato - 1.0) * swing) / 12.0);
        };
        const auto length = e.end - e.start;
        const auto grains = detail::overlapAdd(input, contour, e.start, e.end, length, ratioAt, e.formant == 0.0 ? 1.0 : std::exp2(e.formant / 12.0));
        const auto edge = std::min(static_cast<std::size_t>(fadeMs * 0.001 * input.sampleRate), length / 2);
        for (std::size_t i = 0; i < length; ++i) {
            const float gain = i < edge ? static_cast<float>(i) / static_cast<float>(edge)
                             : length - 1 - i < edge ? static_cast<float>(length - 1 - i) / static_cast<float>(edge) : 1.0f;
            auto& l = out->left[e.start + i];
            l += gain * (grains.left[i] - l);
            if (input.channels == 2) { auto& r = out->right[e.start + i]; r += gain * (grains.right[i] - r); }
        }
    }
    out->buildWaveform();
    return out;
} catch (const std::bad_alloc&) { return {}; }

// The clip with each edit's note moved by its shift and made longer or shorter; null when the clip or an edit cannot be rendered.
inline std::shared_ptr<SessionAudioClip> renderTiming(const SessionAudioClip& input, const std::vector<TimingEdit>& edits) try {
    if (input.streamed() || input.keyZones || input.frames == 0 || !(input.sampleRate > 0.0)
        || static_cast<double>(input.frames) / input.sampleRate > maxSeconds || !validTimingEdits(edits, input.frames, input.sampleRate)) return {};
    auto out = std::make_shared<SessionAudioClip>();
    out->sampleRate = input.sampleRate; out->channels = input.channels; out->frames = input.frames;
    out->left.assign(input.left.begin(), input.left.end());
    if (input.channels == 2) out->right.assign(input.right.begin(), input.right.end());
    if (out->left.size() != input.frames || (input.channels == 2 && out->right.size() != input.frames)) return {};
    const auto fade = static_cast<std::size_t>(0.002 * input.sampleRate);
    std::unique_ptr<detail::Contour> contour;   // only a change of length needs the pitch
    for (const auto& e : edits) {   // the places the notes leave fall silent first, so a note may move into another's old place
        if (e.shift == 0 && e.grow == 0) continue;
        std::fill(out->left.begin() + static_cast<std::ptrdiff_t>(e.start), out->left.begin() + static_cast<std::ptrdiff_t>(e.end), 0.0f);
        if (input.channels == 2) std::fill(out->right.begin() + static_cast<std::ptrdiff_t>(e.start), out->right.begin() + static_cast<std::ptrdiff_t>(e.end), 0.0f);
    }
    for (const auto& e : edits) {
        if (e.shift == 0 && e.grow == 0) continue;
        const auto length = static_cast<std::size_t>(static_cast<std::int64_t>(e.end - e.start) + e.grow), edge = std::min(fade, length / 2);
        detail::Grains stretched;
        if (e.grow != 0) {
            if (!contour) contour = std::make_unique<detail::Contour>(detail::track(input));
            stretched = detail::overlapAdd(input, *contour, e.start, e.end, length, [](double) { return 1.0; });
        }
        for (std::size_t i = 0; i < length; ++i) {
            const float gain = i < edge ? static_cast<float>(i) / static_cast<float>(edge)
                             : length - 1 - i < edge ? static_cast<float>(length - 1 - i) / static_cast<float>(edge) : 1.0f;
            const auto target = static_cast<std::size_t>(static_cast<std::int64_t>(e.start + i) + e.shift);
            out->left[target] += gain * (e.grow != 0 ? stretched.left[i] : input.sampleAt(0, e.start + i));
            if (input.channels == 2) out->right[target] += gain * (e.grow != 0 ? stretched.right[i] : input.sampleAt(1, e.start + i));
        }
    }
    out->buildWaveform();
    return out;
} catch (const std::bad_alloc&) { return {}; }

} // namespace alien::pitch_notes
