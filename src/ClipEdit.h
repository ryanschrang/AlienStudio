#pragma once
// PARITY-39: the edits of the audio clip editor (ClipEditorView.h), in the manner of Edison. Each edit works on a
// selection of frames (end exclusive) of the clip that the edits before it left, and apply() runs them all on a copy
// of the source, which it never changes.
//
// - cut removes the selection; the two sides fade to silence over 2 ms so the join cannot click.
// - fadeIn and fadeOut are straight lines from and to silence across the selection.
// - gain scales by `db` (up to 24 dB either way), ramped over 2 ms inside each end that is not an end of the clip.
// - reverse turns the selection round.
// - spectral lowers (`db` below zero) or removes (`db` at silentDb or less) the box from lowHz to highHz over the
//   selection (SpectralEdit.h).
// - normalise gives the gain (ramped the same way) that brings the selection's highest sample to `db` dBFS.
//
// Message thread or a worker: it allocates.
#include "SessionAudioClip.h"
#include "SpectralEdit.h"
#include <algorithm>
#include <cmath>
#include <memory>
#include <new>
#include <vector>

namespace alien::clip_edit {

enum class Kind { cut, fadeIn, fadeOut, gain, reverse, normalise, spectral };
// lowHz and highHz are the box of a spectral edit.
struct Edit { Kind kind{}; std::size_t start{}, end{}; double db{}, lowHz{}, highHz{}; };

inline constexpr double maxSeconds = 120.0, maxGainDb = 24.0, edgeSeconds = 0.002, silentDb = -100.0;
inline constexpr std::size_t maxEdits = 256;

inline bool readable(const SessionAudioClip& c) noexcept {
    return !c.streamed() && !c.keyZones && !c.soundFont && c.frames > 0 && c.sampleRate > 0.0 && c.channels >= 1 && c.channels <= 2
        && static_cast<double>(c.frames) / c.sampleRate <= maxSeconds;
}

namespace detail {
// Scales [start, end) by `gain`, easing in and out over `edge` frames at the ends that have audio beyond them.
inline void scale(std::vector<float>& x, std::size_t start, std::size_t end, float gain, std::size_t edge) noexcept {
    edge = std::min(edge, (end - start) / 2);
    for (auto i = start; i < end; ++i) {
        float mix = 1.0f;
        if (start > 0 && i - start < edge) mix = static_cast<float>(i - start) / static_cast<float>(edge);
        if (end < x.size() && end - 1 - i < edge) mix = static_cast<float>(end - 1 - i) / static_cast<float>(edge);
        x[i] *= 1.0f + mix * (gain - 1.0f);
    }
}

inline bool applyOne(std::vector<float>* channels, int count, double sampleRate, const Edit& e) {
    const auto frames = channels[0].size();
    if (e.start >= e.end || e.end > frames) return false;
    const auto length = e.end - e.start;
    const auto edge = static_cast<std::size_t>(edgeSeconds * sampleRate);
    float gain = 1.0f;
    if (e.kind == Kind::gain) {
        if (!(std::abs(e.db) <= maxGainDb)) return false;
        gain = static_cast<float>(std::pow(10.0, e.db / 20.0));
    } else if (e.kind == Kind::normalise) {
        if (!(e.db <= 0.0 && e.db >= -maxGainDb)) return false;
        float peak = 0.0f;
        for (int c = 0; c < count; ++c) for (auto i = e.start; i < e.end; ++i) peak = std::max(peak, std::abs(channels[c][i]));
        if (peak < 1.0e-6f) return false;
        gain = static_cast<float>(std::pow(10.0, e.db / 20.0)) / peak;
    } else if (e.kind == Kind::cut && length == frames) return false;
    for (int c = 0; c < count; ++c) {
        auto& x = channels[c];
        const auto from = x.begin() + static_cast<std::ptrdiff_t>(e.start), to = x.begin() + static_cast<std::ptrdiff_t>(e.end);
        switch (e.kind) {
            case Kind::cut: {
                const auto before = std::min(edge, e.start), after = std::min(edge, frames - e.end);
                if (before > 0 && after > 0) {
                    for (std::size_t i = 0; i < before; ++i) x[e.start - 1 - i] *= static_cast<float>(i) / static_cast<float>(before);
                    for (std::size_t i = 0; i < after; ++i) x[e.end + i] *= static_cast<float>(i) / static_cast<float>(after);
                }
                x.erase(from, to);
                break;
            }
            case Kind::fadeIn:
            case Kind::fadeOut:
                for (std::size_t i = 0; i < length; ++i) {
                    const float up = length > 1 ? static_cast<float>(i) / static_cast<float>(length - 1) : 0.0f;
                    x[e.start + i] *= e.kind == Kind::fadeIn ? up : 1.0f - up;
                }
                break;
            case Kind::gain:
            case Kind::normalise: scale(x, e.start, e.end, gain, edge); break;
            case Kind::reverse: std::reverse(from, to); break;
            case Kind::spectral:
                if (!spectral::apply(x, sampleRate, e.start, e.end, e.lowHz, e.highHz, e.db <= silentDb ? 0.0 : std::pow(10.0, e.db / 20.0))) return false;
                break;
        }
    }
    return true;
}
} // namespace detail

// The source with every edit applied in order; null when the source or an edit cannot be rendered.
inline std::shared_ptr<SessionAudioClip> apply(const SessionAudioClip& input, const std::vector<Edit>& edits) try {
    if (!readable(input) || edits.size() > maxEdits) return {};
    std::vector<float> channels[2];
    for (int c = 0; c < input.channels; ++c) {
        channels[c].resize(input.frames);
        for (std::size_t i = 0; i < input.frames; ++i) channels[c][i] = input.sampleAt(c, i);
    }
    for (const auto& e : edits) if (!detail::applyOne(channels, input.channels, input.sampleRate, e)) return {};
    auto out = std::make_shared<SessionAudioClip>();
    out->sampleRate = input.sampleRate; out->channels = input.channels; out->frames = channels[0].size();
    out->left = std::move(channels[0]);
    out->right = std::move(channels[1]);
    out->buildWaveform();
    return out;
} catch (const std::bad_alloc&) { return {}; }

} // namespace alien::clip_edit
