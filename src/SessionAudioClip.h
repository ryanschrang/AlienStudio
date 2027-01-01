#pragma once

#include "Sf2.h"
#include "DiskAudioStream.h"
#include "PianoRollSequence.h"
#include <algorithm>
#include <array>
#include <atomic>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <type_traits>
#include <vector>

namespace alien {

struct AudioWaveformPeak {
    float leftMin{}, leftMax{}, rightMin{}, rightMax{};
};

// P0-04: the filter a clip is played through when its rate is not the output's: a Kaiser-windowed sinc, tabulated once at
// start-up (never on the audio thread). Its cut-off follows the lower of the two rates, so nothing folds back.
struct RateConversionFilter {
    static constexpr int zeros = 24, steps = 512;            // zero crossings a side, table points between two of them
    static constexpr double passband = 0.95;                 // of the lower Nyquist
    static constexpr double lowestCutoff = 0.25;             // beyond 4:1 the filter stops narrowing (bounds the cost)
    static constexpr int history = 128;                      // source frames kept before the read position
    static_assert(zeros / (lowestCutoff * passband) < history - 1);
    std::array<float, zeros * steps + 2> table{};
    RateConversionFilter() noexcept {
        const auto bessel = [](double x) {
            double sum = 1.0, term = 1.0;
            for (int k = 1; k < 32; ++k) { term *= x * x / (4.0 * k * k); sum += term; }
            return sum;
        };
        constexpr double beta = 8.0, pi = 3.14159265358979323846;
        for (int i = 0; i <= zeros * steps; ++i) {
            const double x = static_cast<double>(i) / steps, r = x / zeros;
            const double sinc = i == 0 ? 1.0 : std::sin(pi * x) / (pi * x);
            table[static_cast<std::size_t>(i)] = static_cast<float>(sinc * bessel(beta * std::sqrt(std::max(0.0, 1.0 - r * r))) / bessel(beta));
        }
    }
    // `x` is the distance in zero crossings, 0 or more.
    float at(double x) const noexcept {
        const double position = x * steps;
        if (position >= zeros * steps) return 0.0f;
        const auto index = static_cast<std::size_t>(position);
        return table[index] + (table[index + 1] - table[index]) * static_cast<float>(position - static_cast<double>(index));
    }
};
inline const RateConversionFilter rateConversionFilter;

struct SessionAudioClip;
// One key range of a key-mapped sample (T2-01): notes `low` to `high` play `clip`, at its own pitch on `root`.
struct SampleKeyZone {
    int low{}, high{}, root{};
    std::shared_ptr<const SessionAudioClip> clip;
};

// Immutable after publication. Short clips keep decoded samples; long Session
// clips retain file metadata and are read by DiskAudioStreamService.
struct SessionAudioClip {
    static constexpr std::size_t maxDecodedBytes = 128u * 1024u * 1024u;
    static constexpr std::size_t waveformPeakCount = 1024;

    double sampleRate{};
    int channels{};
    std::size_t frames{};
    std::vector<float> left, right;
    std::array<AudioWaveformPeak, waveformPeakCount> waveform{};
    std::size_t waveformCount{};
    std::shared_ptr<const DiskAudioFile> streamSource;
    // Decoded, non-nested view used by sampler pads. The original owns the PCM;
    // local frame zero and interpolation limits belong to this view.
    std::shared_ptr<const SessionAudioClip> sliceSource;
    std::size_t sliceOffset{};
    // A Channel Rack key map (T2-01): this clip has no PCM of its own, and the rack plays the zone holding the note.
    // Its rate, channels, frames and waveform describe the sample the zones were cut from.
    std::shared_ptr<const std::vector<SampleKeyZone>> keyZones;
    // A Channel Rack SoundFont (T2-02): this clip has no PCM of its own; the rack plays `soundFontPreset` of the file
    // (an index in sf2::File::presets). Immutable once published.
    std::shared_ptr<const sf2::File> soundFont;
    int soundFontPreset{};
    // TEMPO-02: the tempo heard when a Session clip was imported or loaded (clip_tempo::analyse, on the import worker).
    // 0 when it was not analysed or no steady tempo was found. Not saved: it is heard again on load.
    double detectedBpm{}, heardBpm{};
    float tempoConfidence{};
    int tempoBars{};
    // PARITY-03: ascending REX/REX2 slice starts from import (0 included when markers exist). Not saved.
    std::vector<std::int64_t> importSliceBounds;

    float sampleAt(int channel, std::size_t frame) const noexcept {
        const auto& source = sliceSource ? *sliceSource : *this;
        const auto index = frame + (sliceSource ? sliceOffset : 0);
        return channel == 1 && source.channels == 2 ? source.right[index] : source.left[index];
    }

    bool streamed() const noexcept { return streamSource != nullptr; }
    std::size_t decodedBytes() const noexcept {
        return (left.size() + right.size()) * sizeof(float) + (soundFont ? soundFont->samples.size() * sizeof(std::int16_t) : 0);
    }
    bool valid() const noexcept {
        if (soundFont)   // T2-02: no PCM of its own; the preset must exist
            return !soundFont->presets.empty() && soundFontPreset >= 0 && static_cast<std::size_t>(soundFontPreset) < soundFont->presets.size()
                && left.empty() && right.empty() && !sliceSource && !streamed() && !keyZones;
        if (!std::isfinite(sampleRate) || sampleRate < 8000.0 || sampleRate > 192000.0
            || channels < 1 || channels > 2 || frames == 0) return false;
        if (sliceSource)
            return !streamed() && !sliceSource->sliceSource && !sliceSource->streamed()
                && sliceSource->valid() && sampleRate == sliceSource->sampleRate && channels == sliceSource->channels
                && sliceOffset < sliceSource->frames && frames <= sliceSource->frames - sliceOffset
                && left.empty() && right.empty() && waveformCount > 0 && waveformCount <= waveform.size();
        if (streamed())
            return streamSource->valid() && streamSource->sampleRate == sampleRate
                && streamSource->channels == channels
                && streamSource->frames == static_cast<std::int64_t>(frames)
                && left.empty() && right.empty();
        if (frames > maxDecodedBytes / (static_cast<std::size_t>(channels) * sizeof(float))
            || left.size() != frames || (channels == 2 && right.size() != frames)
            || (channels == 1 && !right.empty()) || waveformCount == 0
            || waveformCount > waveform.size()) return false;
        for (std::size_t i = 0; i < frames; ++i)
            if (!std::isfinite(left[i]) || (channels == 2 && !std::isfinite(right[i]))) return false;
        return true;
    }

    void buildWaveform() noexcept {
        waveformCount = frames == 0 ? 0 : std::min(waveform.size(), frames);
        for (std::size_t bucket = 0; bucket < waveformCount; ++bucket) {
            const auto begin = bucket * frames / waveformCount;
            const auto end = std::max(begin + 1, (bucket + 1) * frames / waveformCount);
            AudioWaveformPeak peak{1.0f, -1.0f, 1.0f, -1.0f};
            for (std::size_t i = begin; i < end; ++i) {
                const float l = sampleAt(0, i);
                const float r = sampleAt(1, i);
                peak.leftMin = std::min(peak.leftMin, l);
                peak.leftMax = std::max(peak.leftMax, l);
                peak.rightMin = std::min(peak.rightMin, r);
                peak.rightMax = std::max(peak.rightMax, r);
            }
            waveform[bucket] = peak;
        }
    }
};

struct SessionClipLaunch {
    PianoRollPattern pattern{};
    const SessionAudioClip* audio{};
    int clipIndex{-1};
    bool loop{};   // the audio plays over and over (T2-05)
    // T2-05 overdub: this clip is already playing as the track's loop (the engine swapped it in while recording), so
    // the track carries on where it is instead of starting it again on the next launch boundary.
    bool keepPlaying{};
    // 7.4: where this launch waits for (sixteenths; -1 the project's own setting) and whether it carries on in phase.
    int quantization{-1};
    bool legato{};
    SessionClipLaunch() = default;
    SessionClipLaunch(const PianoRollPattern& midiPattern) : pattern(midiPattern), clipIndex(-2) {}
};

// Like PianoRollMailbox: publishing copies the launch (and its notes, which may
// allocate) on the message thread; the audio thread reads its own buffer in place.
class SessionClipMailbox {
public:
    bool publish(const SessionClipLaunch& clip) {
        if (!clip.pattern.valid() || clip.clipIndex < -2) return false;
        buffers[back] = clip;
        back = middle.exchange(back | dirty, std::memory_order_acq_rel) & indexMask;
        return true;
    }
    // Audio thread: the newest launch, or null. It stays readable until the next consume().
    const SessionClipLaunch* consume() noexcept {
        if ((middle.load(std::memory_order_acquire) & dirty) == 0) return nullptr;
        front = middle.exchange(front, std::memory_order_acq_rel) & indexMask;
        return &buffers[front];
    }
    // A copy, which allocates: for tests and the message thread.
    bool consume(SessionClipLaunch& destination) {
        const auto* fresh = consume();
        if (fresh == nullptr) return false;
        destination = *fresh;
        return true;
    }
private:
    static constexpr unsigned dirty = 4, indexMask = 3;
    std::array<SessionClipLaunch, 3> buffers{};
    std::atomic<unsigned> middle{1};
    unsigned front{}, back{2};
};

// Audio-thread-owned player with separate active and prebuffer voices. A late
// stream waits for the next quantized boundary while the current clip continues.
// A clip can start part-way in (a timeline region trimmed at the front), fade in
// when it does, and be released with a short fade when its region ends.
class SessionAudioPlayer {
public:
    void bind(DiskAudioStreamService::Voice* first, DiskAudioStreamService::Voice* second) noexcept {
        activeVoice = first; pendingVoice = second;
    }
    // `startFrame` (in the clip's own frames) is where playback will begin. A streamed clip
    // is asked for from there, so it can be prebuffered before the moment it is needed.
    bool queue(const SessionAudioClip* clip, int quantizationSteps, double startFrame = 0.0) noexcept {
        pendingClip = clip;
        failure.store(false, std::memory_order_relaxed);
        pendingQuantization = quantizationSteps >= 0 ? quantizationSteps : 16;
        pendingGeneration = 0;
        pendingStart = std::isfinite(startFrame) && startFrame > 0.0 ? startFrame : 0.0;
        if (clip && clip->streamed()) {
            if (!pendingVoice) { pendingClip = nullptr; return false; }
            // The rate filter also reads a little before the first frame played.
            auto from = static_cast<std::int64_t>(pendingStart);
            if (from < static_cast<std::int64_t>(clip->frames)) from = std::max<std::int64_t>(0, from - RateConversionFilter::history);
            pendingGeneration = pendingVoice->request(clip->streamSource.get(), from);
        }
        pending = true;
        return true;
    }
    // Drops a queued clip that has not started (a timeline region that ended before its audio was ready).
    void cancelPending() noexcept {
        if (pendingClip && pendingClip->streamed() && pendingVoice) pendingVoice->request(nullptr);
        pendingClip = nullptr; pending = false; pendingGeneration = 0; pendingStart = 0.0;
    }
    // Drops a queued clip without looking at it: the snapshot that owns it may already be gone.
    void forgetPending() noexcept {
        if (pending && pendingVoice) pendingVoice->request(nullptr);
        pendingClip = nullptr; pending = false; pendingGeneration = 0; pendingStart = 0.0;
    }
    bool hasPending() const noexcept { return pending; }
    bool pendingIsAudio() const noexcept { return pendingClip != nullptr; }
    int pendingQuantizationSteps() const noexcept { return pendingQuantization; }
    // Legato (7.4): the frame of the queued clip that lines up with where the playing clip is, so a switch carries on
    // in phase. 0 when nothing plays, or the queued clip streams from disk (it was asked for from its start).
    double legatoFrame() const noexcept {
        if (activeClip == nullptr || pendingClip == nullptr || pendingClip->streamed() || pendingClip->frames <= 0 || !(cursor > 0.0)) return 0.0;
        return std::fmod(cursor, static_cast<double>(pendingClip->frames));
    }
    // The frame the queued clip was asked to begin at.
    double pendingStartFrame() const noexcept { return pendingStart; }
    // True when `clip` is already queued to begin at (about) `startFrame`, so it need not be asked for again.
    // `window` is how far past its own start the song may have moved while a stream was buffering.
    bool pendingMatches(const SessionAudioClip* clip, double startFrame, double window = 64.0) const noexcept {
        return pending && clip != nullptr && pendingClip == clip && startFrame >= pendingStart - 0.5
            && startFrame - pendingStart < window;
    }
    bool pendingReady() const noexcept {
        return pending && (!pendingClip || !pendingClip->streamed()
            || (pendingVoice && pendingVoice->ready(pendingGeneration)));
    }
    bool pendingFailed() const noexcept {
        return pending && pendingClip && pendingClip->streamed()
            && (!pendingVoice || pendingVoice->failed(pendingGeneration));
    }

    // Starts the queued clip. A timeline region that begins part-way into its clip
    // starts at `startFrame` (never earlier than the frame it was queued for) and fades in over
    // `fadeInSamples` output samples, so joining the middle of a waveform does not click.
    // Starting at the very beginning never fades. A streamed clip that is not buffered yet
    // stays queued and false is returned; the caller tries again.
    bool launchPendingNow(double outputRate, double startFrame = 0.0, int fadeInSamples = 0,
                          bool reverse = false, bool looping = false, double loopBoundary = 0.0) noexcept {
        if (!pending) return false;
        if (pendingFailed()) { fail(); cancelPending(); return false; }
        if (!pendingReady()) return false;
        activeClip = pendingClip;
        pendingClip = nullptr;
        pending = false;
        cursor = std::max(std::isfinite(startFrame) && startFrame > 0.0 ? startFrame : 0.0, pendingStart);
        pendingStart = 0.0;
        outputSampleRate = std::isfinite(outputRate) && outputRate > 0 ? outputRate : 44100.0;
        fadeInTotal = cursor > 0.5 && fadeInSamples > 0 ? fadeInSamples : 0;
        fadeInDone = 0; releaseTotal = releaseLeft = 0;
        reversed = reverse; looped = looping; loopFrame = std::max(0.0, loopBoundary);
        if (activeClip && activeClip->streamed()) {
            std::swap(activeVoice, pendingVoice);
            activeGeneration = pendingGeneration;
        } else {
            activeGeneration = 0;
        }
        pendingGeneration = 0;
        if (activeClip != nullptr && (cursor >= static_cast<double>(activeClip->frames) || cursor < 0.0)) clearActive();
        return true;
    }

    std::array<float, 2> nextSample() noexcept {
        if (!activeClip) return {};
        if (cursor >= static_cast<double>(activeClip->frames) || cursor < 0.0) { clearActive(); return {}; }
        const auto first = static_cast<std::int64_t>(cursor);
        // Interpolation depends on the fractional source position, not travel direction.
        // Reverse playback still interpolates floor(cursor) toward ceil(cursor); only
        // cursor advancement runs backwards.
        const auto second = std::min(first + 1, static_cast<std::int64_t>(activeClip->frames - 1));
        const float fraction = static_cast<float>(cursor - static_cast<double>(first));
        float left{}, right{};
        const double advance = activeClip->sampleRate / outputSampleRate;
        const bool convert = advance != 1.0;   // the same rate plays as it always has, bit for bit
        if (activeClip->streamed()) {
            if (!activeVoice || !(convert ? streamedConverted(advance, left, right)
                    : activeVoice->sample(activeGeneration, first, second, fraction, left, right))) {
                // A stream that could not be read is a failure, counted once (T1-04 D12); one that is not
                // buffered yet is an underrun, counted per silent sample.
                if (activeVoice && activeVoice->failed(activeGeneration)) {
                    if (failedGeneration != activeGeneration) { failedGeneration = activeGeneration; fail(); }
                } else {
                    underruns.fetch_add(1, std::memory_order_relaxed);
                }
                return {};
            }
            if (!convert) activeVoice->releaseBefore(activeGeneration, first);
        } else if (convert) {
            decodedConverted(advance, left, right);
        } else {
            left = interpolate(activeClip->sampleAt(0, static_cast<std::size_t>(first)),
                activeClip->sampleAt(0, static_cast<std::size_t>(second)), fraction);
            right = activeClip->channels == 2
                ? interpolate(activeClip->sampleAt(1, static_cast<std::size_t>(first)),
                    activeClip->sampleAt(1, static_cast<std::size_t>(second)), fraction) : left;
        }
        float gain = 1.0f;
        if (fadeInDone < fadeInTotal) gain = static_cast<float>(++fadeInDone) / static_cast<float>(fadeInTotal);
        bool finished = false;
        if (releaseTotal > 0) {
            gain *= static_cast<float>(releaseLeft) / static_cast<float>(releaseTotal);
            finished = --releaseLeft <= 0;
        }
        cursor += reversed ? -advance : advance;
        if (!finished && looped) {
            if (!reversed && cursor >= static_cast<double>(activeClip->frames)) cursor = loopFrame;
            else if (reversed && cursor < loopFrame) cursor = static_cast<double>(activeClip->frames - 1);
        }
        if (finished || cursor >= static_cast<double>(activeClip->frames) || cursor < 0.0) clearActive();
        return {left * gain, right * gain};
    }

    // Lets the playing clip finish with a short fade instead of cutting it off
    // (a timeline region ending in the middle of a waveform).
    void release(int fadeSamples) noexcept {
        if (activeClip == nullptr) return;
        if (fadeSamples <= 0) { stop(); return; }
        if (releaseTotal == 0) releaseTotal = releaseLeft = fadeSamples;
    }

    // Moves the playing clip, and the stream it reads, to `other`, which is stopped first. The clip
    // then plays on there (a crossfade's outgoing side) while this player starts what it has queued.
    bool handOffActive(SessionAudioPlayer& other) noexcept {
        if (activeClip == nullptr || &other == this) return false;
        other.stop();
        std::swap(activeVoice, other.activeVoice);   // this player keeps the other's idle voice
        other.activeClip = activeClip; other.activeGeneration = activeGeneration; other.cursor = cursor;
        other.outputSampleRate = outputSampleRate; other.reversed = reversed; other.looped = looped; other.loopFrame = loopFrame;
        other.fadeInTotal = fadeInTotal; other.fadeInDone = fadeInDone; other.releaseTotal = releaseTotal; other.releaseLeft = releaseLeft;
        clearActive();
        return true;
    }

    void stop() noexcept {
        if (activeVoice) activeVoice->request(nullptr);
        if (pendingVoice) pendingVoice->request(nullptr);
        activeClip = pendingClip = nullptr;
        pending = false; cursor = 0.0; activeGeneration = pendingGeneration = 0; pendingStart = 0.0;
        fadeInTotal = fadeInDone = releaseTotal = releaseLeft = 0; reversed = looped = false; loopFrame = 0.0;
    }
    bool isPlaying() const noexcept { return activeClip != nullptr; }
    const SessionAudioClip* playingClip() const noexcept { return activeClip; }
    // The frame the next sample plays from.
    double position() const noexcept { return cursor; }
    // T2-05 overdub: plays `to` in place of the playing `from` from the same frame, without a fade or a gap. Only for a
    // decoded loop playing forwards from its start, and a clip of the same rate and length: true when it was swapped.
    bool replaceActive(const SessionAudioClip* from, const SessionAudioClip* to) noexcept {
        if (from == nullptr || to == nullptr || activeClip != from || !looped || reversed || loopFrame != 0.0 || releaseTotal > 0
            || from->streamed() || to->streamed() || from->sliceSource || to->sliceSource
            || to->frames != from->frames || to->sampleRate != from->sampleRate) return false;
        activeClip = to;
        return true;
    }
    std::uint64_t underrunCount() const noexcept { return underruns.load(std::memory_order_relaxed); }
    bool streamFailed() const noexcept { return failure.load(std::memory_order_relaxed); }
    // Any thread: streams that could not be read since the player was made, whether before they started or
    // while they played (T1-04 D12). Unlike streamFailed(), queueing another clip does not clear it.
    std::uint64_t failureCount() const noexcept { return failures.load(std::memory_order_relaxed); }

private:
    void clearActive() noexcept {
        activeClip = nullptr; cursor = 0.0; activeGeneration = 0;
        fadeInTotal = fadeInDone = releaseTotal = releaseLeft = 0;
    }
    static float interpolate(float a, float b, float amount) noexcept { return a + (b - a) * amount; }
    // The source frames the filter covers around the cursor, and each one's weight.
    struct Span {
        std::int64_t low{}, high{};
        double cursor{}, cutoff{};
        float weight(std::int64_t frame) const noexcept {
            return rateConversionFilter.at(std::abs(static_cast<double>(frame) - cursor) * cutoff);
        }
    };
    Span span(double advance) const noexcept {
        const double cutoff = std::clamp(1.0 / advance, RateConversionFilter::lowestCutoff, 1.0) * RateConversionFilter::passband;
        const double half = RateConversionFilter::zeros / cutoff;
        return {static_cast<std::int64_t>(std::ceil(cursor - half)), static_cast<std::int64_t>(std::floor(cursor + half)), cursor, cutoff};
    }
    // Frames outside the clip are silence; past the end of a loop they are the loop's start.
    void decodedConverted(double advance, float& left, float& right) const noexcept {
        const auto taps = span(advance);
        const auto frames = static_cast<std::int64_t>(activeClip->frames);
        const auto loopStart = std::min(static_cast<std::int64_t>(loopFrame), frames - 1);
        float l{}, r{}, total{};
        for (auto n = taps.low; n <= taps.high; ++n) {
            const float weight = taps.weight(n);
            total += weight;
            auto index = n;
            if (looped && index >= frames) index = loopStart + (index - frames) % (frames - loopStart);
            if (index < 0 || index >= frames) continue;
            l += weight * activeClip->sampleAt(0, static_cast<std::size_t>(index));
            r += weight * activeClip->sampleAt(1, static_cast<std::size_t>(index));   // a mono clip's left
        }
        left = l / total; right = r / total;
    }
    bool streamedConverted(double advance, float& left, float& right) noexcept {
        const auto taps = span(advance);
        float total{};
        for (auto n = taps.low; n <= taps.high; ++n) total += taps.weight(n);
        float l{}, r{};
        if (!activeVoice->read(activeGeneration, std::max<std::int64_t>(0, taps.low),
                std::min(taps.high, static_cast<std::int64_t>(activeClip->frames) - 1),
                [&](std::int64_t n, float a, float b) { const float weight = taps.weight(n); l += weight * a; r += weight * b; }))
            return false;
        left = l / total; right = r / total;
        return true;
    }
    void fail() noexcept {
        failure.store(true, std::memory_order_relaxed);
        failures.store(failures.load(std::memory_order_relaxed) + 1, std::memory_order_relaxed);   // one writer: the audio thread
    }
    const SessionAudioClip* activeClip{};
    const SessionAudioClip* pendingClip{};
    DiskAudioStreamService::Voice* activeVoice{};
    DiskAudioStreamService::Voice* pendingVoice{};
    std::uint64_t activeGeneration{}, pendingGeneration{}, failedGeneration{};
    std::atomic<std::uint64_t> underruns{}, failures{};
    std::atomic<bool> failure{};
    double cursor{}, outputSampleRate{44100.0}, pendingStart{}, loopFrame{};
    int pendingQuantization{16};
    int fadeInTotal{}, fadeInDone{}, releaseTotal{}, releaseLeft{};
    bool pending{}, reversed{}, looped{};
};

static_assert(std::atomic<unsigned>::is_always_lock_free);

} // namespace alien
