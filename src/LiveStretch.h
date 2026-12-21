#pragma once
// WARP-04 (live stretching): a real-time, pitch-preserving time stretcher for one clip lane, so a Song audio clip
// follows the tempo while it is being changed, with no cache to prepare first (Live Re-Pitch does the same by
// resampling, which moves the pitch).
//
// It wraps Signalsmith Stretch (MIT, third_party/). The caller asks for one output frame at a time with the song
// position (`tick`, any monotonic unit) and a map from a tick to the source frame that should be heard there; the map
// is how tempo changes and warp markers reach it. Every `chunk` frames the stretcher looks ahead one chunk through the
// map, feeds the library the source frames between where it has read to and that target (so the stretch ratio is the
// map's local slope, and any drift the look-ahead made is corrected on the next chunk), and plays what comes out. A
// jump in `tick` (a loop, a locate) or a map that moves faster than 8x or backwards restarts it at the new position,
// primed so its first output frame lines up with the source frame the map names.
//
// prepare() allocates and belongs on a non-audio thread. pull() and reset() allocate nothing and take no lock.
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <memory>
#include <vector>

#if defined(_MSC_VER)
 #pragma warning(push)
 #pragma warning(disable: 4244 4267 4100 4456 4458 4702)
#endif
#include "../third_party/signalsmith-stretch/signalsmith-stretch.h"
#if defined(_MSC_VER)
 #pragma warning(pop)
#endif

namespace alien {

class LiveStretcher {
public:
    static constexpr int chunk = 64;                 // output frames per library call
    static constexpr double fastest = 8.0, slowest = 0.125;

    // Message thread. Stereo at `sampleRate`; a mono source is fed to both sides by the caller's pointers.
    void prepare(double sampleRate) {
        ready = false;
        if (!(sampleRate >= 8000.0 && sampleRate <= 192000.0)) return;
        stretch = std::make_unique<signalsmith::stretch::SignalsmithStretch<float>>();
        // The library's default block and interval, with its work spread over the callbacks.
        stretch->configure(2, static_cast<int>(sampleRate * 0.12), static_cast<int>(sampleRate * 0.03), true);
        capacity = stretch->outputSeekLength(static_cast<float>(fastest)) + 4 * chunk * static_cast<int>(fastest) + 64;
        for (auto& side : input) side.assign(static_cast<std::size_t>(capacity), 0.0f);
        pointers = {input[0].data(), input[1].data()};
        outPointers = {output[0].data(), output[1].data()};
        // Warm every internal buffer to its working size now, so the audio thread never grows one.
        stretch->reset();
        stretch->outputSeek(pointers, stretch->outputSeekLength(1.0f));
        for (int i = 0; i < 4; ++i) stretch->process(pointers, chunk, outPointers, chunk);
        stretch->reset();
        shift = 0.0f;
        ready = true; reset();
    }
    void release() noexcept { ready = false; stretch.reset(); }
    bool prepared() const noexcept { return ready; }
    // Pitch shift in semitones, on top of the stretch (0 keeps the source pitch). Allocates nothing.
    void setSemitones(float semitones) noexcept {
        if (!ready || semitones == shift) return;
        shift = semitones;
        stretch->setTransposeSemitones(semitones);
    }
    // Forget the position: the next pull() restarts at its own tick. Call when a lane starts or its source changes.
    void reset() noexcept { active = false; fill = chunk; lastDelta = 0.0; }

    // One output frame at `tick`. `left` and `right` are the source (a mono source passes the same pointer twice);
    // `map(tick)` is the source frame to hear there, which may lie outside [0, frames) (silence).
    template<class Map>
    std::array<float, 2> pull(const float* left, const float* right, std::int64_t frames, double tick, Map&& map) noexcept {
        if (!ready || left == nullptr || right == nullptr || frames <= 0 || !std::isfinite(tick)) return {};
        if (active) {
            const bool moved = tick > lastTick;
            const double expected = lastDelta > 0.0 ? lastDelta : tick - lastTick;
            if (!moved || std::abs((tick - lastTick) - expected) > 0.5 * expected + 1e-12) active = false;
            else lastDelta = tick - lastTick;
        }
        lastTick = tick;
        if (!active) { fill = chunk; lastDelta = 0.0; }
        if (fill >= chunk && !refill(left, right, frames, tick, map)) return {};
        const std::array<float, 2> frame{output[0][static_cast<std::size_t>(fill)], output[1][static_cast<std::size_t>(fill)]};
        ++fill;
        return {std::isfinite(frame[0]) ? frame[0] : 0.0f, std::isfinite(frame[1]) ? frame[1] : 0.0f};
    }

private:
    // Source frames [start, start + count) into the input buffers, silence outside [0, frames).
    void fetch(const float* left, const float* right, std::int64_t frames, std::int64_t start, int count) noexcept {
        for (int n = 0; n < count; ++n) {
            const auto at = start + n;
            const bool inside = at >= 0 && at < frames;
            input[0][static_cast<std::size_t>(n)] = inside && std::isfinite(left[at]) ? left[at] : 0.0f;
            input[1][static_cast<std::size_t>(n)] = inside && std::isfinite(right[at]) ? right[at] : 0.0f;
        }
    }
    static std::int64_t round(double value) noexcept { return static_cast<std::int64_t>(std::llround(std::clamp(value, -4.0e15, 4.0e15))); }

    template<class Map>
    bool refill(const float* left, const float* right, std::int64_t frames, double tick, Map& map) noexcept {
        const double ahead = lastDelta > 0.0 ? lastDelta * chunk : 0.0;
        const double now = map(tick), end = ahead > 0.0 ? map(tick + ahead) : now + chunk;
        if (!std::isfinite(now) || !std::isfinite(end)) { active = false; return false; }
        const double slope = std::clamp((end - now) / chunk, slowest, fastest);
        for (int attempt = 0; attempt < 2; ++attempt) {
            if (!active) {
                const int lead = std::min(stretch->outputSeekLength(static_cast<float>(slope)), capacity);
                const auto start = round(now);
                stretch->reset();
                fetch(left, right, frames, start, lead);
                stretch->outputSeek(pointers, lead);
                cursor = start + lead;
                active = true;
                leadFrames = lead;
            }
            auto need = round(end) + leadFrames - cursor;
            if (need < -static_cast<std::int64_t>(2 * chunk * fastest) || need > capacity) { active = false; continue; }   // a jump the look-ahead cannot follow: restart here
            need = std::max<std::int64_t>(need, 0);
            fetch(left, right, frames, cursor, static_cast<int>(need));
            stretch->process(pointers, static_cast<int>(need), outPointers, chunk);
            cursor += need;
            fill = 0;
            return true;
        }
        return false;
    }

    std::unique_ptr<signalsmith::stretch::SignalsmithStretch<float>> stretch;
    std::array<std::vector<float>, 2> input;
    std::array<std::array<float, chunk>, 2> output{};
    std::array<float*, 2> pointers{}, outPointers{};
    std::int64_t cursor{};
    double lastTick{}, lastDelta{};
    int capacity{}, leadFrames{}, fill{chunk};
    float shift{};
    bool ready{}, active{};
};

} // namespace alien
