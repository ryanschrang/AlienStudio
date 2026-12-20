#pragma once
// DJ-02: the two-deck engine inside the DJ module. No JUCE; the audio thread never allocates or locks.
//
// Message thread: prepare(), loadTrack(), post(), state(), overview(). One thread only: post() is a
// single-producer queue. Audio thread: render().
//
//   deck (direct copy | Hermite resample | LiveStretcher keylock) -> trim * channel fader * crossfader gain
//   -> main bus * master -> clamp;  deck (before its fader) -> cue bus * headphone level -> clamp
//
// A track is immutable once built. Loading hands the audio thread a pointer through the command queue and
// the replaced track comes back through a second queue, so it is freed on the message thread, never in render().
#include "../DjModuleAbi.h"
#include "../LiveStretch.h"
#include <algorithm>
#include <array>
#include <atomic>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <memory>
#include <type_traits>
#include <vector>

namespace alien::dj {

template<class T, std::size_t N>
class SpscQueue {
    static_assert((N & (N - 1)) == 0, "N must be a power of two");
public:
    bool push(const T& value) noexcept {
        const auto t = tail.load(std::memory_order_relaxed);
        if (t - head.load(std::memory_order_acquire) == N) return false;
        items[t & (N - 1)] = value;
        tail.store(t + 1, std::memory_order_release);
        return true;
    }
    bool pop(T& out) noexcept {
        const auto h = head.load(std::memory_order_relaxed);
        if (h == tail.load(std::memory_order_acquire)) return false;
        out = items[h & (N - 1)];
        head.store(h + 1, std::memory_order_release);
        return true;
    }
private:
    std::array<T, N> items{};
    std::atomic<std::size_t> head{0}, tail{0};
};

// One writer (the audio thread), any reader. The reader retries while a write is in progress.
template<class T>
class Seqlock {
    static_assert(std::is_trivially_copyable_v<T> && sizeof(T) % 4 == 0);
public:
    void write(const T& value) noexcept {
        std::array<std::uint32_t, sizeof(T) / 4> copy;
        std::memcpy(copy.data(), &value, sizeof(T));
        const auto s = seq.load(std::memory_order_relaxed);
        seq.store(s + 1, std::memory_order_relaxed);
        std::atomic_thread_fence(std::memory_order_release);
        for (std::size_t i = 0; i < copy.size(); ++i) words[i].store(copy[i], std::memory_order_relaxed);
        seq.store(s + 2, std::memory_order_release);
    }
    T read() const noexcept {
        std::array<std::uint32_t, sizeof(T) / 4> copy{};
        for (int attempt = 0; attempt < 1000; ++attempt) {
            const auto s1 = seq.load(std::memory_order_acquire);
            if (s1 & 1) continue;
            for (std::size_t i = 0; i < copy.size(); ++i) copy[i] = words[i].load(std::memory_order_relaxed);
            std::atomic_thread_fence(std::memory_order_acquire);
            if (seq.load(std::memory_order_relaxed) == s1) break;
        }
        T out;
        std::memcpy(&out, copy.data(), sizeof(T));
        return out;
    }
private:
    std::atomic<std::uint32_t> seq{0};
    std::array<std::atomic<std::uint32_t>, sizeof(T) / 4> words{};
};

struct Track {
    std::vector<float> left, right;
    std::int64_t frames{};
    double sampleRate{};
    char title[96]{};
};

// Crossfader gains for position x (0 all A, 1 all B).
inline void crossfaderGains(double x, int curve, float& a, float& b) noexcept {
    x = std::clamp(x, 0.0, 1.0);
    if (curve == 0) {
        a = static_cast<float>(std::cos(x * 1.5707963267948966));
        b = static_cast<float>(std::sin(x * 1.5707963267948966));
    } else {
        a = static_cast<float>(std::clamp(2.0 * (1.0 - x), 0.0, 1.0));
        b = static_cast<float>(std::clamp(2.0 * x, 0.0, 1.0));
    }
}

inline float hermite(float y0, float y1, float y2, float y3, float t) noexcept {
    const float c1 = 0.5f * (y2 - y0), c2 = y0 - 2.5f * y1 + 2.0f * y2 - 0.5f * y3, c3 = 0.5f * (y3 - y0) + 1.5f * (y1 - y2);
    return ((c3 * t + c2) * t + c1) * t + y1;
}

class Deck {
public:
    void prepare(double rate) {
        rate_ = rate;
        stretch.prepare(rate);
        mode = Mode::none;
    }
    // Takes the new track; returns the one it replaced (for the message thread to free).
    Track* install(Track* next) noexcept {
        Track* old = track;
        track = next;
        pos = 0; cuePoint = 0; playing = false; mode = Mode::none;
        stretch.reset();
        return old;
    }
    Track* track{};
    bool playing{}, keylock{true}, cueSend{};
    double pos{}, cuePoint{}, tempo{};
    float trim{1.0f}, trimDb{}, fader{1.0f}, peak{};

    void setPlaying(bool on) noexcept {
        if (!track) { playing = false; return; }
        if (on && pos >= static_cast<double>(track->frames)) pos = 0;
        playing = on;
        mode = Mode::none;
    }
    void pressCue() noexcept {
        if (!track) return;
        if (playing) { playing = false; pos = cuePoint; mode = Mode::none; }
        else cuePoint = pos;
    }
    void seek(double fraction) noexcept {
        if (!track) return;
        pos = std::clamp(fraction, 0.0, 1.0) * static_cast<double>(track->frames);
        mode = Mode::none;
    }
    void setTempo(double value) noexcept {
        tempo = std::clamp(value, -0.16, 0.16);
        mode = Mode::none;
    }
    void setKeylock(bool on) noexcept { keylock = on; mode = Mode::none; }

    // Writes n frames of this deck, before any gain. Silence when stopped or empty.
    void render(float* l, float* r, int n) noexcept {
        if (!track || !playing) {
            std::fill(l, l + n, 0.0f);
            std::fill(r, r + n, 0.0f);
            return;
        }
        const float* sl = track->left.data();
        const float* sr = track->right.data();
        const auto frames = track->frames;
        const double rate = 1.0 + tempo;
        const bool direct = std::abs(tempo) < 1e-9 && pos == std::floor(pos);
        const Mode wanted = direct ? Mode::direct : keylock ? Mode::stretched : Mode::resampled;
        if (wanted != mode) {
            mode = wanted;
            anchorPos = pos; anchorTick = tick;
            stretch.reset();
        }
        for (int i = 0; i < n; ++i) {
            if (pos >= static_cast<double>(frames) || pos < 0.0) {
                playing = false;
                pos = std::clamp(pos, 0.0, static_cast<double>(frames));
                std::fill(l + i, l + n, 0.0f);
                std::fill(r + i, r + n, 0.0f);
                return;
            }
            if (mode == Mode::direct) {
                const auto at = static_cast<std::size_t>(pos);
                l[i] = sl[at]; r[i] = sr[at];
                pos += 1.0;
            } else if (mode == Mode::stretched) {
                const double a0 = anchorPos, t0 = anchorTick;
                const auto out = stretch.pull(sl, sr, frames, tick, [a0, t0, rate](double t) { return a0 + (t - t0) * rate; });
                l[i] = out[0]; r[i] = out[1];
                pos += rate;
            } else {
                const auto at = static_cast<std::int64_t>(pos);
                const float t = static_cast<float>(pos - static_cast<double>(at));
                l[i] = hermite(at_(sl, frames, at - 1), at_(sl, frames, at), at_(sl, frames, at + 1), at_(sl, frames, at + 2), t);
                r[i] = hermite(at_(sr, frames, at - 1), at_(sr, frames, at), at_(sr, frames, at + 1), at_(sr, frames, at + 2), t);
                pos += rate;
            }
            tick += 1.0;
        }
    }

private:
    enum class Mode { none, direct, stretched, resampled };
    static float at_(const float* p, std::int64_t frames, std::int64_t i) noexcept { return i < 0 || i >= frames ? 0.0f : p[i]; }
    double rate_{};
    alien::LiveStretcher stretch;
    Mode mode{Mode::none};
    double tick{}, anchorPos{}, anchorTick{};
};

class Engine {
public:
    static constexpr double maxTrackSeconds = 15.0 * 60.0;

    ~Engine() {
        for (auto& deck : decks) delete deck.track;
        Cmd pending;
        while (commands.pop(pending)) if (pending.install) delete pending.track;
        collect();
    }

    // Message thread, before audio runs and when the device changes. Tracks at another rate are dropped.
    bool prepare(double sampleRate, int maxBlock) {
        if (!(sampleRate >= 8000.0 && sampleRate <= 192000.0) || maxBlock < 1 || maxBlock > 65536) return false;
        rate_ = sampleRate;
        block_ = maxBlock;
        for (auto& s : scratch) s.assign(static_cast<std::size_t>(maxBlock), 0.0f);
        for (auto& d : decks) {
            d.prepare(sampleRate);
            if (d.track && d.track->sampleRate != sampleRate) { delete d.install(nullptr); overviews[static_cast<std::size_t>(&d - decks.data())].clear(); }
        }
        return true;
    }

    // Message thread. Copies the samples; the right side may be the same pointer as the left (mono).
    bool loadTrack(int deck, const float* left, const float* right, std::int64_t frames, double sampleRate, const char* title) {
        collect();
        if (deck < 0 || deck >= ALIEN_DJ_DECKS || !left || !right || frames <= 0 || rate_ <= 0.0 || sampleRate != rate_
            || static_cast<double>(frames) > maxTrackSeconds * rate_) return false;
        auto track = std::make_unique<Track>();
        track->left.assign(left, left + frames);
        track->right.assign(right, right + frames);
        track->frames = frames;
        track->sampleRate = sampleRate;
        if (title) std::strncpy(track->title, title, sizeof(track->title) - 1);
        auto& peaks = overviews[static_cast<std::size_t>(deck)];
        peaks.assign(ALIEN_DJ_OVERVIEW_BINS, 0.0f);
        for (int bin = 0; bin < ALIEN_DJ_OVERVIEW_BINS; ++bin) {
            const auto from = frames * bin / ALIEN_DJ_OVERVIEW_BINS, to = std::max(from + 1, frames * (bin + 1) / ALIEN_DJ_OVERVIEW_BINS);
            float peak = 0.0f;
            for (auto i = from; i < to && i < frames; ++i) peak = std::max({peak, std::abs(track->left[static_cast<std::size_t>(i)]), std::abs(track->right[static_cast<std::size_t>(i)])});
            peaks[static_cast<std::size_t>(bin)] = std::min(peak, 1.0f);
        }
        Cmd cmd{};
        cmd.type = ALIEN_DJ_CMD_UNLOAD;
        cmd.deck = deck;
        cmd.track = track.get();
        cmd.install = true;
        if (!commands.push(cmd)) return false;
        track.release();
        return true;
    }

    // Message thread only (single producer).
    bool post(const AlienDjCommand& command) noexcept {
        if (command.type < ALIEN_DJ_CMD_PLAY || command.type > ALIEN_DJ_CMD_UNLOAD) return false;
        Cmd cmd{};
        cmd.type = command.type; cmd.deck = command.deck; cmd.value = command.value;
        return commands.push(cmd);
    }

    AlienDjState state() const noexcept { return published.read(); }

    int overview(int deck, float* out, int bins) const noexcept {
        if (deck < 0 || deck >= ALIEN_DJ_DECKS || !out || bins < 1) return 0;
        const auto& peaks = overviews[static_cast<std::size_t>(deck)];
        if (peaks.empty()) return 0;
        const int count = std::min<int>(bins, static_cast<int>(peaks.size()));
        for (int i = 0; i < count; ++i) out[i] = peaks[peaks.size() * static_cast<std::size_t>(i) / static_cast<std::size_t>(count)];
        return count;
    }

    // Audio thread. Overwrites the four buffers; cue may be null.
    void render(int frames, float* mainL, float* mainR, float* cueL, float* cueR) noexcept {
        if (block_ <= 0) { // not prepared: silence
            std::fill(mainL, mainL + frames, 0.0f); std::fill(mainR, mainR + frames, 0.0f);
            if (cueL && cueR) { std::fill(cueL, cueL + frames, 0.0f); std::fill(cueR, cueR + frames, 0.0f); }
            return;
        }
        applyCommands();
        int done = 0;
        while (done < frames) {
            const int n = std::min(frames - done, block_);
            renderChunk(n, mainL + done, mainR + done, cueL ? cueL + done : nullptr, cueR ? cueR + done : nullptr);
            done += n;
        }
        publish();
    }

    // Frees tracks the audio thread has replaced. Message thread.
    void collect() noexcept {
        Track* old = nullptr;
        while (retired.pop(old)) delete old;
    }

private:
    struct Cmd { int type{}; int deck{}; double value{}; Track* track{}; bool install{}; };

    void applyCommands() noexcept {
        Cmd c;
        while (commands.pop(c)) {
            const bool deckOk = c.deck >= 0 && c.deck < ALIEN_DJ_DECKS;
            Deck* d = deckOk ? &decks[static_cast<std::size_t>(c.deck)] : nullptr;
            if (c.install) {
                if (!d) { retired.push(c.track); continue; }
                Track* old = d->install(c.track);
                if (old && !retired.push(old)) { /* queue full: leak rather than free on the audio thread */ }
                continue;
            }
            switch (c.type) {
                case ALIEN_DJ_CMD_PLAY: if (d) d->setPlaying(c.value >= 0.5); break;
                case ALIEN_DJ_CMD_CUE: if (d) d->pressCue(); break;
                case ALIEN_DJ_CMD_SEEK: if (d) d->seek(c.value); break;
                case ALIEN_DJ_CMD_TEMPO: if (d) d->setTempo(c.value); break;
                case ALIEN_DJ_CMD_KEYLOCK: if (d) d->setKeylock(c.value >= 0.5); break;
                case ALIEN_DJ_CMD_TRIM_DB:
                    if (d) { d->trimDb = static_cast<float>(std::clamp(c.value, -12.0, 12.0)); d->trim = std::pow(10.0f, d->trimDb / 20.0f); }
                    break;
                case ALIEN_DJ_CMD_FADER: if (d) d->fader = static_cast<float>(std::clamp(c.value, 0.0, 1.0)); break;
                case ALIEN_DJ_CMD_CUE_SEND: if (d) d->cueSend = c.value >= 0.5; break;
                case ALIEN_DJ_CMD_CROSSFADER: crossfader = static_cast<float>(std::clamp(c.value, 0.0, 1.0)); break;
                case ALIEN_DJ_CMD_CROSSFADER_CURVE: curve = c.value >= 0.5 ? 1 : 0; break;
                case ALIEN_DJ_CMD_MASTER: master = static_cast<float>(std::clamp(c.value, 0.0, 1.5)); break;
                case ALIEN_DJ_CMD_CUE_LEVEL: cueLevel = static_cast<float>(std::clamp(c.value, 0.0, 1.5)); break;
                case ALIEN_DJ_CMD_UNLOAD:
                    if (d) { Track* old = d->install(nullptr); if (old) retired.push(old); }
                    break;
                default: break;
            }
        }
    }

    void renderChunk(int n, float* mainL, float* mainR, float* cueL, float* cueR) noexcept {
        float cfGain[ALIEN_DJ_DECKS];
        crossfaderGains(crossfader, curve, cfGain[0], cfGain[1]);
        std::fill(mainL, mainL + n, 0.0f); std::fill(mainR, mainR + n, 0.0f);
        if (cueL && cueR) { std::fill(cueL, cueL + n, 0.0f); std::fill(cueR, cueR + n, 0.0f); }
        for (int d = 0; d < ALIEN_DJ_DECKS; ++d) {
            auto& deck = decks[static_cast<std::size_t>(d)];
            float* l = scratch[0].data();
            float* r = scratch[1].data();
            deck.render(l, r, n);
            float deckPeak = 0.0f;
            const float target = deck.fader * deck.trim * cfGain[d];
            float& current = smoothed[static_cast<std::size_t>(d)];
            bool& valid = smoothValid[static_cast<std::size_t>(d)];
            if (!valid) current = target;   // a deck that starts plays at its level at once; only changes ramp
            const float step = (target - current) / static_cast<float>(n);
            for (int i = 0; i < n; ++i) {
                current += step;
                mainL[i] += l[i] * current;
                mainR[i] += r[i] * current;
                deckPeak = std::max({deckPeak, std::abs(l[i]), std::abs(r[i])});
                if (deck.cueSend && cueL && cueR) { cueL[i] += l[i] * deck.trim; cueR[i] += r[i] * deck.trim; }
            }
            current = target;
            valid = deck.playing;
            deck.peak = deckPeak;
        }
        float pl = 0.0f, pr = 0.0f, pc = 0.0f;
        for (int i = 0; i < n; ++i) {
            mainL[i] = std::clamp(mainL[i] * master, -1.0f, 1.0f);
            mainR[i] = std::clamp(mainR[i] * master, -1.0f, 1.0f);
            pl = std::max(pl, std::abs(mainL[i])); pr = std::max(pr, std::abs(mainR[i]));
            if (cueL && cueR) {
                cueL[i] = std::clamp(cueL[i] * cueLevel, -1.0f, 1.0f);
                cueR[i] = std::clamp(cueR[i] * cueLevel, -1.0f, 1.0f);
                pc = std::max({pc, std::abs(cueL[i]), std::abs(cueR[i])});
            }
        }
        peakL = pl; peakR = pr; peakCue = pc;
    }

    void publish() noexcept {
        AlienDjState s{};
        s.structSize = sizeof(AlienDjState);
        for (int d = 0; d < ALIEN_DJ_DECKS; ++d) {
            const auto& deck = decks[static_cast<std::size_t>(d)];
            auto& out = s.deck[d];
            out.loaded = deck.track != nullptr;
            out.playing = deck.playing;
            out.keylock = deck.keylock;
            out.cueSend = deck.cueSend;
            out.positionFrames = deck.pos;
            out.lengthFrames = deck.track ? static_cast<double>(deck.track->frames) : 0.0;
            out.sampleRate = deck.track ? deck.track->sampleRate : 0.0;
            out.tempo = deck.tempo;
            out.cuePointFrames = deck.cuePoint;
            out.peak = deck.peak; out.fader = deck.fader; out.trimDb = deck.trimDb;
            if (deck.track) std::memcpy(out.title, deck.track->title, sizeof(out.title));
        }
        s.crossfader = crossfader; s.master = master; s.cueLevel = cueLevel;
        s.mainPeakL = peakL; s.mainPeakR = peakR; s.cuePeak = peakCue; s.curve = curve;
        published.write(s);
    }

    std::array<Deck, ALIEN_DJ_DECKS> decks;
    std::array<std::vector<float>, 2> scratch;
    std::array<std::vector<float>, ALIEN_DJ_DECKS> overviews;
    SpscQueue<Cmd, 256> commands;
    SpscQueue<Track*, 16> retired;
    Seqlock<AlienDjState> published;
    std::array<float, ALIEN_DJ_DECKS> smoothed{0.0f, 0.0f};
    std::array<bool, ALIEN_DJ_DECKS> smoothValid{false, false};
    float crossfader{0.5f}, master{1.0f}, cueLevel{1.0f}, peakL{}, peakR{}, peakCue{};
    int curve{1};
    double rate_{};
    int block_{};
};

}  // namespace alien::dj
