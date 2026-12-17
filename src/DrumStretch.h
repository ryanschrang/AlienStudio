// REQ-11: a drum pad whose pitch and length are set apart. A copy of the sample is re-pitched at its own length
// (renderRegionWarp, never on the audio thread) and then played at the rate that puts the pitch where it belongs,
// which changes only its length. The sampler is unchanged: it gets a clip and a tune like any other pad's.
#pragma once

#include "ArrangementWarp.h"
#include "DrumSampler.h"
#include <atomic>
#include <map>
#include <memory>

namespace alien::drum_stretch {
// The pitch the copy is rendered at, in semitones; 0 means no copy is needed.
inline double renderedSemitones(const DrumPadSettings& s) noexcept {
    return (s.keepLength ? static_cast<double>(s.tune) : 0.0) + 12.0 * std::log2(static_cast<double>(s.stretch));
}
// What the sampler plays that copy with.
inline DrumPadSettings playback(DrumPadSettings s) noexcept {
    s.tune = static_cast<float>((s.keepLength ? 0.0 : static_cast<double>(s.tune)) - 12.0 * std::log2(static_cast<double>(s.stretch)));
    return s;
}
inline bool processed(const DrumPadSettings& s) noexcept { return s.stretch != 1.0f || (s.keepLength && s.tune != 0.0f); }

// Null when the sample cannot be copied (it streams from disk, or the warp refuses it); the pad then plays it plainly.
inline std::shared_ptr<const SessionAudioClip> render(const SessionAudioClip& input, const DrumPadSettings& s) {
    if (input.streamed()) return {};
    const int cents = static_cast<int>(std::lround(renderedSemitones(s) * 100.0));
    const std::atomic<bool> cancel{false};
    juce::String error;
    const auto rendered = renderSessionClipPitch(input, cents / 100, cents % 100, cancel, error);
    if (rendered == nullptr || !rendered->streamed()) return rendered;
    // The renderer writes to a disk cache; the sampler plays from memory, so read it all back.
    const auto reader = rendered->streamSource->open();
    if (!reader) return {};
    auto copy = std::make_shared<SessionAudioClip>();
    copy->sampleRate = rendered->sampleRate; copy->channels = rendered->channels; copy->frames = rendered->frames;
    copy->left.resize(copy->frames);
    if (copy->channels == 2) copy->right.resize(copy->frames);
    for (std::size_t at = 0; at < copy->frames; at += 16384) {
        const auto count = std::min<std::size_t>(16384, copy->frames - at);
        if (!reader->read(static_cast<std::int64_t>(at), copy->left.data() + at, copy->channels == 2 ? copy->right.data() + at : nullptr, static_cast<int>(count))) return {};
    }
    copy->buildWaveform();
    return copy;
}

// Copies already made, so publishing a project again renders nothing. It owns none of them: whoever publishes keeps
// what it was given alive.
class Cache {
public:
    std::shared_ptr<const SessionAudioClip> find(const std::shared_ptr<const SessionAudioClip>& input, const DrumPadSettings& s) const {
        const auto at = copies.find({input.get(), static_cast<int>(std::lround(renderedSemitones(s) * 100.0))});
        if (at == copies.end() || at->second.first.lock() != input) return {};
        return at->second.second.lock();
    }
    void add(const std::shared_ptr<const SessionAudioClip>& input, const DrumPadSettings& s, const std::shared_ptr<const SessionAudioClip>& copy) {
        copies[{input.get(), static_cast<int>(std::lround(renderedSemitones(s) * 100.0))}] = {input, copy};
    }
private:
    std::map<std::pair<const SessionAudioClip*, int>, std::pair<std::weak_ptr<const SessionAudioClip>, std::weak_ptr<const SessionAudioClip>>> copies;
};
}
