#pragma once
// Record a Session performance to the Song (T2-05, LIVE-05). While recording, what each Session track plays is
// watched (the scene of the clip it plays, or none); each change is put on the launch boundary it happened on, since
// a launch always starts on one. When recording stops, every stretch a track played one scene becomes a Song clip of
// that Session cell (PlaceSongClip), after what the Song already holds, as one Undo step. Message thread only.
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <vector>

namespace alien::performance {

inline constexpr double beatsPerBar = 4.0;   // the Session plays in 4/4

// A track playing one scene from `start` to `end` (Session beats).
struct Take {
    int track{}, scene{};
    double start{}, end{};
    bool operator==(const Take&) const = default;
};

class Recorder {
public:
    bool active() const noexcept { return recording; }
    // Starts recording; the first beat seen (rounded down to its bar) is where the performance begins.
    void begin() { recording = true; started = false; open.clear(); takes.clear(); }

    // What each track plays now (`playing[t]`: a scene, or -1), at Session beat `beat`, with launches on every
    // `quantizationSteps` sixteenths. A change is put on the boundary just passed.
    void observe(const std::vector<int>& playing, double beat, int quantizationSteps) {
        if (!recording || !std::isfinite(beat) || beat < 0.0) return;
        if (!started) {
            started = true;
            origin = std::floor(beat / beatsPerBar + 1e-9) * beatsPerBar;
            last = origin;
            open.assign(playing.size(), Open{});
            for (std::size_t t = 0; t < playing.size(); ++t) if (playing[t] >= 0) open[t] = {playing[t], origin};
            return;
        }
        if (open.size() < playing.size()) open.resize(playing.size());
        const double quantum = quantizationSteps > 0 ? quantizationSteps / 4.0 : beatsPerBar;
        const double boundary = std::max(last, std::floor(beat / quantum + 1e-9) * quantum);
        for (std::size_t t = 0; t < playing.size(); ++t) {
            auto& o = open[t];
            if (o.scene == playing[t]) continue;
            close(static_cast<int>(t), boundary);
            if (playing[t] >= 0) o = {playing[t], boundary};
        }
        last = std::max(last, beat);
    }

    // Stops recording at `beat` (or the last beat seen, if later), closing what still plays. The takes, earliest first,
    // with their times counted from where the performance began.
    std::vector<Take> finish(double beat) {
        if (!recording) return {};
        recording = false;
        if (!started) return {};
        const double end = std::max(last, std::isfinite(beat) ? beat : last);
        for (std::size_t t = 0; t < open.size(); ++t) close(static_cast<int>(t), end);
        std::vector<Take> result = takes;
        for (auto& take : result) { take.start -= origin; take.end -= origin; }
        std::stable_sort(result.begin(), result.end(), [](const Take& a, const Take& b) { return a.start < b.start || (a.start == b.start && a.track < b.track); });
        takes.clear(); open.clear();
        return result;
    }

private:
    struct Open { int scene{-1}; double start{}; };
    void close(int track, double at) {
        auto& o = open[static_cast<std::size_t>(track)];
        if (o.scene >= 0 && at > o.start) takes.push_back({track, o.scene, o.start, at});
        o = {};
    }
    bool recording{}, started{};
    double origin{}, last{};
    std::vector<Open> open;
    std::vector<Take> takes;
};

} // namespace alien::performance
