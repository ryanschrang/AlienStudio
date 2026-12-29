#pragma once
// PARITY-29 residual: extract a repeating 16-sixteenth groove from audio onsets into the same
// Template the MIDI Groove Pool uses. Message thread or worker; allocates. Prefers refusal over
// guessing: one-shots, silence, noise, and audio without a steady pulse return an error.
#include "ClipTempo.h"
#include "PianoRollGroove.h"
#include "SampleTempoDetect.h"
#include "SessionAudioClip.h"
#include <atomic>
#include <cmath>
#include <optional>
#include <vector>

namespace alien::groove {

struct AudioExtract {
    Template groove;
    double bpm{};
    float confidence{};
};

struct AudioExtractResult {
    std::optional<AudioExtract> value;
    juce::String error;
};

namespace audio_groove_detail {

inline constexpr int ticksPerQuarter = ClipGroove::ticksPerStep * 4;   // 960
inline constexpr std::size_t minOccupiedCells = 2;

struct Peak { double seconds{}; float strength{}; };

inline std::vector<Peak> peakOnsets(const std::vector<float>& flux, double hopRate) {
    std::vector<Peak> peaks;
    if (flux.size() < 3 || !(hopRate > 0.0)) return peaks;
    const auto peak = *std::max_element(flux.begin(), flux.end());
    if (peak < .02f) return peaks;
    const auto gap = static_cast<std::size_t>(std::ceil(hopRate * .06));
    std::size_t last = 0;
    for (std::size_t i = 1; i + 1 < flux.size(); ++i) {
        if (flux[i] < peak * .25f || flux[i] < flux[i - 1] || flux[i] <= flux[i + 1]) continue;
        if (!peaks.empty() && i - last < gap) {
            if (flux[i] > peaks.back().strength) peaks.back() = {static_cast<double>(i) / hopRate, flux[i]};
            continue;
        }
        peaks.push_back({static_cast<double>(i) / hopRate, flux[i]});
        last = i;
    }
    return peaks;
}

inline AudioExtractResult refuse(const juce::String& why) {
    return {{}, why};
}

inline AudioExtractResult fromOnsets(std::vector<float> flux, double hopRate, double bpmHint,
                                      const std::atomic<bool>& cancel) {
    if (flux.empty()) return refuse("No steady pulse found in this audio.");
    auto tempo = tempodetect::estimateFromOnsets(flux, hopRate, cancel);
    if (cancel.load(std::memory_order_relaxed)) return refuse("Groove extraction stopped.");
    if (!tempo) return refuse("No steady pulse found. One-shots and audio without a clear beat cannot make a groove.");

    double bpm = bpmHint > 0.0 ? bpmHint : tempo->bpm;
    if (!(bpm >= tempodetect::minBpm && bpm <= tempodetect::maxBpm))
        return refuse("The tempo is outside the range a groove can use.");

    const auto peaks = peakOnsets(flux, hopRate);
    if (peaks.size() < tempodetect::minOnsets)
        return refuse("Not enough attacks to extract a groove.");

    struct Accumulator { int timing{}, count{}; double strength{}; };
    std::array<Accumulator, Template::cells> cells{};
    double totalStrength = 0.0;
    const double secondsPerTick = 60.0 / (bpm * static_cast<double>(ticksPerQuarter));
    for (const auto& peak : peaks) {
        if (!(peak.seconds >= 0.0) || !(peak.strength > 0.0)) continue;
        const int tick = static_cast<int>(std::lround(peak.seconds / secondsPerTick));
        const int step = nearestSixteenth(tick);
        auto& cell = cells[static_cast<std::size_t>(((step % Template::cells) + Template::cells) % Template::cells)];
        cell.timing += tick - step * ClipGroove::ticksPerStep;
        cell.strength += peak.strength;
        ++cell.count;
        totalStrength += peak.strength;
    }

    std::size_t occupied = 0, totalHits = 0;
    for (const auto& cell : cells) {
        if (cell.count == 0) continue;
        ++occupied;
        totalHits += static_cast<std::size_t>(cell.count);
    }
    if (occupied < minOccupiedCells || totalHits < tempodetect::minOnsets)
        return refuse("Not enough repeating attacks to fill a groove.");

    const double mean = totalStrength / static_cast<double>(totalHits);
    Template result;
    for (std::size_t i = 0; i < cells.size(); ++i) {
        const auto& cell = cells[i];
        if (cell.count == 0) continue;
        const int timing = static_cast<int>(std::lround(static_cast<double>(cell.timing) / cell.count));
        const double velocity = mean > 0.0 ? (cell.strength / cell.count - mean) / mean : 0.0;
        result.grid[i] = {std::clamp(timing, -ClipGroove::ticksPerStep / 2, ClipGroove::ticksPerStep / 2),
                          std::clamp(velocity, -1.0, 1.0)};
    }
    return {AudioExtract{result, bpm, tempo->confidence}, {}};
}

} // namespace audio_groove_detail

// Mono float samples (tests and in-memory audio). `bpmHint` 0 means use the detected tempo.
inline AudioExtractResult extractFromAudio(const float* mono, std::size_t frames, double sampleRate,
                                           double bpmHint = 0.0, const std::atomic<bool>* cancel = nullptr) {
    std::atomic<bool> never{false};
    const auto& flag = cancel != nullptr ? *cancel : never;
    if (mono == nullptr || frames == 0 || !std::isfinite(sampleRate) || sampleRate < 1000.0)
        return audio_groove_detail::refuse("Cannot read this audio.");
    if (static_cast<double>(frames) < tempodetect::minSeconds * sampleRate)
        return audio_groove_detail::refuse("This audio is too short to extract a groove.");
    try {
        tempodetect::OnsetEnvelope envelope(sampleRate);
        const auto limit = std::min(frames, static_cast<std::size_t>(tempodetect::maxSeconds * sampleRate));
        for (std::size_t done = 0; done < limit;) {
            if (flag.load(std::memory_order_relaxed)) return audio_groove_detail::refuse("Groove extraction stopped.");
            const int count = static_cast<int>(std::min<std::size_t>(limit - done, 65536));
            const float* const part[1]{mono + done};
            envelope.push(part, 1, count);
            done += static_cast<std::size_t>(count);
        }
        return audio_groove_detail::fromOnsets(envelope.onsets(), envelope.hopRate(), bpmHint, flag);
    } catch (const std::bad_alloc&) {
        return audio_groove_detail::refuse("Not enough memory to extract a groove.");
    }
}

// Session/Song clip, in memory or streamed from disk (its first minute is read here, so never on the audio thread).
// Key-mapped clips are refused. Uses the clip's heard tempo
// when present; otherwise estimates, then optionally fits whole bars like TEMPO-02.
inline AudioExtractResult extractFromClip(const SessionAudioClip& clip, double projectBpm = 0.0,
                                          const std::atomic<bool>* cancel = nullptr) {
    if (!clip.valid()) return audio_groove_detail::refuse("Cannot read this audio.");
    if (clip.keyZones) return audio_groove_detail::refuse("A key-mapped sample has no single groove.");
    if (clip.frames == 0 || !(clip.sampleRate >= 1000.0))
        return audio_groove_detail::refuse("Cannot read this audio.");
    if (static_cast<double>(clip.frames) / clip.sampleRate < tempodetect::minSeconds)
        return audio_groove_detail::refuse("This audio is too short to extract a groove.");

    double bpmHint = 0.0;
    if (const auto known = clip_tempo::known(clip)) bpmHint = known->bpm;
    else if (projectBpm > 0.0) bpmHint = projectBpm;

    try {
        const auto frames = std::min(clip.frames, static_cast<std::size_t>(tempodetect::maxSeconds * clip.sampleRate));
        std::vector<float> mono(frames);
        if (clip.streamed()) {
            const auto reader = clip.streamSource->open();
            constexpr std::size_t block = 65536;
            std::vector<float> left(std::min(frames, block)), right(left.size());
            for (std::size_t done = 0; done < frames;) {
                if (cancel != nullptr && cancel->load(std::memory_order_relaxed)) return audio_groove_detail::refuse("Groove extraction stopped.");
                const auto count = std::min(frames - done, block);
                if (!reader || !reader->read(static_cast<std::int64_t>(done), left.data(), clip.channels == 2 ? right.data() : nullptr, static_cast<int>(count)))
                    return audio_groove_detail::refuse("This audio's file could not be read.");
                for (std::size_t i = 0; i < count; ++i) mono[done + i] = clip.channels == 2 ? 0.5f * (left[i] + right[i]) : left[i];
                done += count;
            }
        } else for (std::size_t i = 0; i < frames; ++i)
            mono[i] = clip.channels == 2 ? 0.5f * (clip.sampleAt(0, i) + clip.sampleAt(1, i)) : clip.sampleAt(0, i);
        auto result = extractFromAudio(mono.data(), mono.size(), clip.sampleRate, bpmHint, cancel);
        if (!result.value) return result;
        // Prefer a whole-bar fit when the clip length says so (same rule as tempo-from-clip).
        const auto [fitted, bars] = clip_tempo::fitToBars(result.value->bpm, static_cast<double>(clip.frames) / clip.sampleRate);
        if (bars > 0 && std::abs(fitted - result.value->bpm) > 1e-6) {
            auto again = extractFromAudio(mono.data(), mono.size(), clip.sampleRate, fitted, cancel);
            if (again.value) return again;
        }
        return result;
    } catch (const std::bad_alloc&) {
        return audio_groove_detail::refuse("Not enough memory to extract a groove.");
    }
}

// Worker-only: first minute of a supported audio file.
inline AudioExtractResult extractFromFile(const juce::File& file, double bpmHint = 0.0,
                                          const std::atomic<bool>* cancel = nullptr) {
    std::atomic<bool> never{false};
    const auto& flag = cancel != nullptr ? *cancel : never;
    try {
        std::unique_ptr<tempodetect::OnsetEnvelope> envelope;
        const auto problem = readSampleForAnalysis(file, flag, tempodetect::minSeconds, "groove",
            [&](double rate) { envelope = std::make_unique<tempodetect::OnsetEnvelope>(rate); },
            [&](const float* const* channels, int numChannels, int count) { envelope->push(channels, numChannels, count); });
        if (problem.isNotEmpty()) {
            // Rephrase tempo-oriented messages for the groove path.
            if (problem.containsIgnoreCase("too short"))
                return audio_groove_detail::refuse("This audio is too short to extract a groove.");
            return audio_groove_detail::refuse(problem);
        }
        return audio_groove_detail::fromOnsets(envelope->onsets(), envelope->hopRate(), bpmHint, flag);
    } catch (const std::bad_alloc&) {
        return audio_groove_detail::refuse("Not enough memory to extract a groove.");
    }
}

} // namespace alien::groove
