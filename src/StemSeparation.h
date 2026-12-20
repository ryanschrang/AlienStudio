#pragma once
// CONV-02: bounded, offline chunk/overlap-add orchestration for four-stem separation.
// A licensed local model plugs in through `infer`; the pipeline itself does not bundle model weights or run on the
// audio callback. Input, inference and output callbacks let a worker stream long files without retaining the song.
#include <algorithm>
#include <array>
#include <cstddef>
#include <functional>
#include <vector>

namespace alien::stem_separation {

// PARITY-35: the part of a source file to separate, in the file's own sample frames.
struct FrameRange { long long start{}, frames{}; };

enum class Stem : std::size_t { drums, bass, other, vocals };
inline constexpr std::size_t stemCount = 4;
using StereoBuffer = std::array<std::vector<float>, 2>;
using StemBuffer = std::array<StereoBuffer, stemCount>;

struct StereoView {
    const float* left{};
    const float* right{};
    std::size_t frames{};
};

enum class Status { complete, invalidInput, cancelled, readFailed, inferenceFailed, writeFailed };
struct Result {
    Status status{Status::invalidInput};
    std::size_t framesWritten{};
    explicit operator bool() const noexcept { return status == Status::complete; }
};

// The model chooses its own window/overlap. Window memory is capped so a bad model manifest cannot request an
// unbounded allocation. All callbacks are invoked on the calling worker thread.
inline constexpr std::size_t maxWindowFrames = 524'288;

using Read = std::function<bool(std::size_t startFrame, std::size_t validFrames, StereoBuffer& destination)>;
using Infer = std::function<bool(const StereoBuffer& input, StemBuffer& output)>;
using Write = std::function<bool(Stem stem, std::size_t startFrame, StereoView audio)>;
using Cancel = std::function<bool()>;

// Reads and separates one model-sized stereo window at a time, linearly crossfades the overlap, normalizes edge
// weights, and writes each stem in order. The writer should target temporary files and publish them only on success,
// since a cancellation or I/O error may occur after earlier frames have been written.
inline Result process(std::size_t totalFrames, std::size_t windowFrames, std::size_t overlapFrames,
                     const Read& read, const Infer& infer, const Write& write, const Cancel& cancelled = {}) {
    if (totalFrames == 0 || windowFrames < 2 || windowFrames > maxWindowFrames || overlapFrames == 0
        || overlapFrames >= windowFrames || !read || !infer || !write)
        return {Status::invalidInput, 0};

    const std::size_t stride = windowFrames - overlapFrames;
    StereoBuffer input;
    StemBuffer separated;
    for (auto& channel : input) channel.assign(windowFrames, 0.0f);
    for (auto& stem : separated) for (auto& channel : stem) channel.assign(windowFrames, 0.0f);

    StemBuffer accumulated;
    for (auto& stem : accumulated) for (auto& channel : stem) channel.assign(windowFrames, 0.0f);
    std::vector<float> weight(windowFrames, 0.0f);

    std::size_t base = 0;
    for (std::size_t start = 0; start < totalFrames; start += stride) {
        if (cancelled && cancelled()) return {Status::cancelled, base};
        const auto validInput = std::min(windowFrames, totalFrames - start);
        for (auto& channel : input) std::fill(channel.begin(), channel.end(), 0.0f);
        if (!read(start, validInput, input)) return {Status::readFailed, base};
        for (auto& stem : separated) for (auto& channel : stem) std::fill(channel.begin(), channel.end(), 0.0f);
        if (!infer(input, separated)) return {Status::inferenceFailed, base};

        const bool last = start + stride >= totalFrames;
        for (std::size_t frame = 0; frame < windowFrames; ++frame) {
            float w = 1.0f;
            if (start > 0 && frame < overlapFrames)
                w = static_cast<float>(frame + 1) / static_cast<float>(overlapFrames + 1);
            if (!last && frame >= stride)
                w = std::min(w, static_cast<float>(windowFrames - frame) / static_cast<float>(overlapFrames + 1));
            weight[frame] += w;
            for (std::size_t stem = 0; stem < stemCount; ++stem)
                for (std::size_t channel = 0; channel < 2; ++channel)
                    accumulated[stem][channel][frame] += separated[stem][channel][frame] * w;
        }

        const auto flushFrames = last ? totalFrames - start : std::min(stride, totalFrames - start);
        for (std::size_t stem = 0; stem < stemCount; ++stem) {
            for (std::size_t channel = 0; channel < 2; ++channel)
                for (std::size_t frame = 0; frame < flushFrames; ++frame)
                    accumulated[stem][channel][frame] = weight[frame] > 0.0f ? accumulated[stem][channel][frame] / weight[frame] : 0.0f;
            if (!write(static_cast<Stem>(stem), base,
                       {accumulated[stem][0].data(), accumulated[stem][1].data(), flushFrames}))
                return {Status::writeFailed, base};
        }
        base += flushFrames;
        if (last) break;

        for (std::size_t frame = 0; frame < windowFrames - stride; ++frame) {
            weight[frame] = weight[frame + stride];
            for (std::size_t stem = 0; stem < stemCount; ++stem)
                for (std::size_t channel = 0; channel < 2; ++channel)
                    accumulated[stem][channel][frame] = accumulated[stem][channel][frame + stride];
        }
        std::fill(weight.begin() + static_cast<std::ptrdiff_t>(windowFrames - stride), weight.end(), 0.0f);
        for (auto& stem : accumulated)
            for (auto& channel : stem)
                std::fill(channel.begin() + static_cast<std::ptrdiff_t>(windowFrames - stride), channel.end(), 0.0f);
    }
    return {Status::complete, base};
}

} // namespace alien::stem_separation
