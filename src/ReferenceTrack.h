#pragma once
// A reference track for mastering (T2-03): a finished song to compare the mix with. It is loaded and measured off the
// audio thread, handed to the engine as an immutable snapshot, and heard in place of the Master output while the
// transport plays, from the Song position, so switching between the mix and the reference compares the same moment.
// Its level can be matched to a loudness target, so the louder one does not simply sound better. The project saves its
// path and how its level is matched (MasteringSettings.h); the audio itself is not copied into the project.
#include "IntegratedLoudness48k.h"
#include "SpectralBalance48k.h"
#include "SessionAudioClip.h"
#include <algorithm>
#include <array>
#include <cmath>
#include <memory>
#include <optional>

namespace alien::reference {
// What the engine plays: the decoded reference and the gain it is heard at.
struct Audio {
    std::shared_ptr<const SessionAudioClip> clip;
    float gain{1.0f};
};

inline constexpr double minMatchDb = -24.0, maxMatchDb = 12.0;
inline constexpr double resyncSeconds = 0.05;   // drift from the Song position past which the reference jumps to it

// Integrated loudness (ITU-R BS.1770, gated) of a decoded clip, or nothing for silence. The meter's filters are for
// 48 kHz, so another rate is linearly resampled to 48 kHz for the measurement; the clip itself is untouched.
inline std::optional<double> loudness(const SessionAudioClip& clip) {
    if (!clip.valid() || clip.left.empty() || clip.sampleRate <= 0.0) return std::nullopt;
    IntegratedLoudness48k meter;
    const auto frames = clip.left.size();
    const bool stereo = clip.channels == 2 && clip.right.size() == frames;
    const double step = clip.sampleRate / 48000.0;
    for (double at = 0.0; at < static_cast<double>(frames - 1); at += step) {
        const auto i = static_cast<std::size_t>(at);
        const double f = at - static_cast<double>(i);
        const double l = clip.left[i] + (clip.left[i + 1] - clip.left[i]) * f;
        const double r = stereo ? clip.right[i] + (clip.right[i + 1] - clip.right[i]) * f : l;
        meter.push(l, r);
    }
    return meter.lufs();
}

// The four-band tonal balance (SpectralBalance48k, relative to 500 Hz to 4 kHz) of a decoded clip, resampled to
// 48 kHz like the loudness, or nothing for silence. The mastering assistant can lean the mix toward it.
inline std::optional<std::array<double, SpectralBalance48k::count>> balance(const SessionAudioClip& clip) {
    if (!clip.valid() || clip.left.size() < 2 || clip.sampleRate <= 0.0) return std::nullopt;
    auto meter = std::make_unique<SpectralBalance48k>();
    const auto frames = clip.left.size();
    const bool stereo = clip.channels == 2 && clip.right.size() == frames;
    const double step = clip.sampleRate / 48000.0;
    for (double at = 0.0; at < static_cast<double>(frames - 1); at += step) {
        const auto i = static_cast<std::size_t>(at);
        const double f = at - static_cast<double>(i);
        const double l = clip.left[i] + (clip.left[i + 1] - clip.left[i]) * f;
        const double r = stereo ? clip.right[i] + (clip.right[i + 1] - clip.right[i]) * f : l;
        meter->push(l, r);
    }
    return meter->levels();
}

// The gain that brings a reference measured at `referenceLufs` to `targetLufs`, kept between -24 and +12 dB.
inline float matchGain(double referenceLufs, double targetLufs) noexcept {
    if (!std::isfinite(referenceLufs) || !std::isfinite(targetLufs)) return 1.0f;
    const double db = std::clamp(targetLufs - referenceLufs, minMatchDb, maxMatchDb);
    return static_cast<float>(std::pow(10.0, db / 20.0));
}

// What the reference's level is matched to: the mix's integrated loudness as the Master meter measured it, the
// mastering target, or nothing (played as it was mastered).
enum class Match { mix, target, asIs };
struct Matched {
    float gain{1.0f};
    double toLufs{};       // the loudness it is matched to (unused for asIs)
    Match basis{Match::asIs};   // what was used: mix falls back to target until the mix has been measured
};
inline Matched chooseMatch(Match wanted, std::optional<double> referenceLufs, float mixIntegratedLufs, double targetLufs) noexcept {
    if (wanted == Match::asIs || !referenceLufs) return {};
    if (wanted == Match::mix && std::isfinite(mixIntegratedLufs))
        return {matchGain(*referenceLufs, mixIntegratedLufs), static_cast<double>(mixIntegratedLufs), Match::mix};
    return {matchGain(*referenceLufs, targetLufs), targetLufs, Match::target};
}

// Audio thread. Plays the reference while the transport plays: from the Song position in Song mode (jumping to it
// after a seek or a loop), from its start otherwise. Silent when stopped, past its end, or with no reference.
// No allocation, no lock.
class Player {
public:
    // Once per block, before next(). `songSeconds` is the Song position at the start of the block, or negative
    // outside Song mode.
    void begin(const Audio* audio, bool playing, double songSeconds, double outputRate) noexcept {
        current = audio != nullptr && audio->clip != nullptr && audio->clip->valid() && !audio->clip->left.empty() ? audio : nullptr;
        active = playing && current != nullptr && outputRate > 0.0;
        if (!active) { wasPlaying = playing; return; }
        const double rate = current->clip->sampleRate;
        step = rate / outputRate;
        if (!wasPlaying) position = songSeconds >= 0.0 ? songSeconds * rate : 0.0;
        else if (songSeconds >= 0.0 && std::abs(position / rate - songSeconds) > resyncSeconds) position = songSeconds * rate;
        wasPlaying = playing;
    }
    std::array<float, 2> next() noexcept {
        if (!active) return {0.0f, 0.0f};
        const auto& clip = *current->clip;
        const auto frames = clip.left.size();
        const auto i = static_cast<std::size_t>(position);
        position += step;
        if (i + 1 >= frames) return {0.0f, 0.0f};
        const float f = static_cast<float>(position - step - static_cast<double>(i));
        const float l = clip.left[i] + (clip.left[i + 1] - clip.left[i]) * f;
        const bool stereo = clip.channels == 2 && clip.right.size() == frames;
        const float r = stereo ? clip.right[i] + (clip.right[i + 1] - clip.right[i]) * f : l;
        return {l * current->gain, r * current->gain};
    }
    double seconds() const noexcept { return current != nullptr ? position / current->clip->sampleRate : 0.0; }
private:
    const Audio* current{};
    double position{}, step{1.0};
    bool active{}, wasPlaying{};
};
} // namespace alien::reference
