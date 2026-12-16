#pragma once
// PROTOTYPE: an optional second time-stretch engine, Signalsmith Stretch (MIT, third_party/), beside the
// original WSOLA in StreamingTempoWarp.h. It is off unless asked for:
//   - set the environment variable ALIEN_WARP_ENGINE=signalsmith before starting Alien Studio, or
//   - call alien::setWarpEngine(alien::WarpEngine::signalsmith) (tests do).
// Both engines sit behind the same two functions (streamTempoWarp / streamMappedTempoWarp), so every caller
// (Song warp, Session clips, sample preview, tempo-warped file export) switches together. Worker threads only:
// this allocates and must never run in the audio callback.
#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <vector>

#if defined(_MSC_VER)
 #pragma warning(push)
 #pragma warning(disable : 4244 4267 4305 4100 4189 4456 4458 4701 4702 4996)
#endif
#include "../third_party/signalsmith-stretch/signalsmith-stretch.h"
#if defined(_MSC_VER)
 #pragma warning(pop)
#endif

namespace alien {

enum class WarpEngine { wsola = 0, signalsmith = 1 };

namespace warp_engine_detail {
inline std::atomic<int>& slot() {
    static std::atomic<int> value{[] {
        const char* name = std::getenv("ALIEN_WARP_ENGINE");
        return name != nullptr && std::strcmp(name, "signalsmith") == 0 ? 1 : 0;
    }()};
    return value;
}
}

inline WarpEngine warpEngine() { return static_cast<WarpEngine>(warp_engine_detail::slot().load()); }
inline void setWarpEngine(WarpEngine engine) { warp_engine_detail::slot().store(static_cast<int>(engine)); }

// Output frame `pos` plays source position sourceAt(pos) (non-decreasing; steeper means faster through the
// source). Mirrors streamMappedTempoWarp's contract: the same arguments, the same read/write callbacks, `total`
// output frames, source frames outside [0, length) read as silence, false on cancel or a failed callback.
template<class Position, class Read, class Write>
bool streamMappedWarpSignalsmith(std::int64_t length, double rate, int channels, std::int64_t total, Position&& sourceAt,
                                 const std::atomic<bool>& cancel, Read&& read, Write&& write) {
    if (length <= 0 || !std::isfinite(rate) || rate < 8000 || rate > 192000 || channels < 1 || channels > 2
        || total <= 0 || total > INT64_MAX - 8192 || cancel.load()) return false;
    constexpr int block = 4096;   // output frames per call
    signalsmith::stretch::SignalsmithStretch<float> stretch;
    stretch.presetDefault(channels, static_cast<float>(rate));

    // Source frames [start, start + count) into `into`, silence outside the file, non-finite samples zeroed.
    std::vector<std::vector<float>> input(static_cast<std::size_t>(channels));
    auto fetch = [&](std::int64_t start, int count) {
        for (auto& channel : input) channel.assign(static_cast<std::size_t>(std::max(count, 1)), 0.0f);
        const int skip = static_cast<int>(std::min<std::int64_t>(count, std::max<std::int64_t>(0, -start)));
        const auto first = std::max<std::int64_t>(0, start);
        const int valid = static_cast<int>(std::min<std::int64_t>(count - skip, std::max<std::int64_t>(0, length - first)));
        if (valid > 0) {
            float* data[]{input[0].data() + skip, channels == 2 ? input[1].data() + skip : nullptr};
            if (!read(data, channels, first, valid)) return false;
            for (int c = 0; c < channels; ++c)
                for (int n = skip; n < skip + valid; ++n)
                    if (!std::isfinite(input[static_cast<std::size_t>(c)][static_cast<std::size_t>(n)])) input[static_cast<std::size_t>(c)][static_cast<std::size_t>(n)] = 0.0f;
        }
        return true;
    };
    auto sourceRound = [&](std::int64_t outputFrame, bool& ok) {
        const double position = sourceAt(outputFrame);
        if (!std::isfinite(position) || std::abs(position) > static_cast<double>(INT64_MAX / 4)) { ok = false; return std::int64_t{0}; }
        return static_cast<std::int64_t>(std::llround(position));
    };

    bool ok = true;
    const std::int64_t startSource = sourceRound(0, ok);
    const std::int64_t probe = std::min<std::int64_t>(total, block);
    const std::int64_t probeSource = sourceRound(probe, ok);
    if (!ok) return false;
    const double playbackRate = std::clamp(static_cast<double>(probeSource - startSource) / static_cast<double>(probe), 0.125, 8.0);

    // Prime the stretcher so its first output frame lines up with the first source frame (the library's own
    // "exact" start), then keep the input `lead` frames ahead of the output position.
    const int lead = stretch.outputSeekLength(static_cast<float>(playbackRate));
    if (!fetch(startSource, lead)) return false;
    {
        std::vector<float*> pointers;
        for (auto& channel : input) pointers.push_back(channel.data());
        stretch.outputSeek(pointers, lead);
    }
    std::int64_t cursor = startSource + lead;
    std::vector<std::vector<float>> output(static_cast<std::size_t>(channels), std::vector<float>(block));
    for (std::int64_t pos = 0; pos < total; pos += block) {
        if (cancel.load()) return false;
        const int count = static_cast<int>(std::min<std::int64_t>(block, total - pos));
        const std::int64_t target = std::max(cursor, sourceRound(pos + count, ok) + lead);
        if (!ok) return false;
        const auto inputCount = target - cursor;
        if (inputCount > INT32_MAX / 2) return false;
        if (!fetch(cursor, static_cast<int>(inputCount))) return false;
        std::vector<float*> in, out;
        for (auto& channel : input) in.push_back(channel.data());
        for (auto& channel : output) out.push_back(channel.data());
        stretch.process(in, static_cast<int>(inputCount), out, count);
        for (auto& channel : output)
            for (int n = 0; n < count; ++n) if (!std::isfinite(channel[static_cast<std::size_t>(n)])) channel[static_cast<std::size_t>(n)] = 0.0f;
        const float* written[]{output[0].data(), channels == 2 ? output[1].data() : nullptr};
        if (!write(written, channels, count)) return false;
        cursor = target;
    }
    return !cancel.load();
}

}
