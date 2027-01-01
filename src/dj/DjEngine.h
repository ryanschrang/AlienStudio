#pragma once
// DJ-02: the two-deck engine inside the DJ module. No JUCE; the audio thread never allocates or locks.
//
// Message thread: prepare(), loadTrack(), post(), state(), overview(). One thread only: post() is a
// single-producer queue. Audio thread: render().
//
//   deck (direct copy | Hermite resample | LiveStretcher keylock) -> trim * channel fader * crossfader gain
//   -> main bus * master -> limiter;  deck (before its fader) -> cue bus * headphone level -> clamp
//
// A track is immutable once built. Loading hands the audio thread a pointer through the command queue and
// the replaced track comes back through a second queue, so it is freed on the message thread, never in render().
#include "../DjModuleAbi.h"
#include "../LiveStretch.h"
#include "DjMixer.h"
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

// The main output's peak limiter: one gain for both channels that drops at once when a sample would pass the
// ceiling and recovers over about 100 ms, so a hot mix is turned down instead of clipped. It adds no latency, and
// below the ceiling the signal passes bit for bit.
class MainLimiter {
public:
    static constexpr float ceiling = 0.966051f;   // -0.3 dBFS

    void prepare(double sampleRate) noexcept {
        recovery = 1.0 - std::exp(-1.0 / (0.1 * sampleRate));
        gain = 1.0;
    }
    void process(float& left, float& right) noexcept {
        if (!std::isfinite(left)) left = 0.0f;
        if (!std::isfinite(right)) right = 0.0f;
        if (gain < 1.0) {
            gain += (1.0 - gain) * recovery;
            if (gain > 0.9999) gain = 1.0;   // under 0.001 dB: a quiet signal is exactly itself again
        }
        const float peak = std::max(std::abs(left), std::abs(right));
        if (peak * gain > ceiling) gain = static_cast<double>(ceiling) / peak;
        left = std::clamp(static_cast<float>(left * gain), -ceiling, ceiling);
        right = std::clamp(static_cast<float>(right * gain), -ceiling, ceiling);
    }
private:
    double gain{1.0}, recovery{};   // double: in float the recovery stalls short of unity
};

class Deck {
public:
    void prepare(double rate) {
        rate_ = rate;
        stretch.prepare(rate);
        strip.prepare(rate);
        mode = Mode::none;
    }
    // Takes the new track; returns the one it replaced (for the message thread to free).
    Track* install(Track* next) noexcept {
        Track* old = track;
        track = next;
        pos = 0; cuePoint = 0; playing = false; mode = Mode::none;
        bpm = 0; firstBeat = 0; key = -1; synced = false; rateScale = 1.0; tempo = 0; phaseError = 0; phaseLocked = false;
        hotCue.fill(-1.0); loopIn = loopOut = -1.0; loopActive = false;
        keyShift = 0;
        bend = 0; releaseHolds(); braking = false; speed = 1.0;
        stretch.reset();
        return old;
    }
    Track* track{};
    bool playing{}, keylock{true}, cueSend{};
    int assign{};   // crossfader side: 0 A, 1 B, 2 through
    double range{0.16};
    int keyShift{};
    double pos{}, cuePoint{}, tempo{};
    // DJ-09: performance holds. `shadow` is where the track would be had nothing been held.
    double bend{}, shadow{}, speed{1.0};
    bool slip{}, shadowing{}, reversing{}, braking{}, cueHeld{}, rolling{};
    double savedLoopIn{-1.0}, savedLoopOut{-1.0};
    bool savedLoopActive{};

    // Forgets every hold without moving.
    void releaseHolds() noexcept {
        if (rolling) restoreLoop();
        rolling = reversing = cueHeld = shadowing = false;
    }
    void restoreLoop() noexcept { loopIn = savedLoopIn; loopOut = savedLoopOut; loopActive = savedLoopActive; }
    // Starts or ends the slip playhead to suit what is held.
    void settle() noexcept {
        const bool away = track && (rolling || (slip && playing && (loopActive || reversing || braking || cueHeld)));
        if (away && !shadowing) { shadow = pos; shadowing = true; }
        else if (!away && shadowing) { shadowing = false; jumpTo(shadow); }
    }
    void startRoll(double beats) noexcept {
        if (!track) return;
        const double length = std::round(beats * beatFrames());
        if (!rolling) {
            savedLoopIn = loopIn; savedLoopOut = loopOut; savedLoopActive = loopActive;
            rolling = true;
            settle();
            loopIn = std::round(pos);
        }
        loopOut = loopIn + length;
        loopActive = true;
        if (pos >= loopOut) jumpTo(loopIn + std::fmod(pos - loopIn, length));
    }
    void endRoll() noexcept { if (rolling) { rolling = false; restoreLoop(); settle(); } }
    void brake(bool held) noexcept {
        if (held) {
            if (!playing || braking) return;
            braking = true; speed = 1.0;
            settle();
        } else if (braking && slip) {   // without slip the brake runs to its stop
            braking = false; speed = 1.0; mode = Mode::none;
            settle();
        }
    }
    // Analysis, given by the app. bpm 0 means no grid.
    double bpm{}, firstBeat{}, rateScale{1.0}, phaseError{};
    int key{-1};
    bool synced{}, phaseLocked{};
    // DJ-04: hot cues and a loop, in source frames (-1 where not set), and the channel's tone controls.
    std::array<double, ALIEN_DJ_HOT_CUES> hotCue = [] { std::array<double, ALIEN_DJ_HOT_CUES> a{}; a.fill(-1.0); return a; }();
    double loopIn{-1.0}, loopOut{-1.0};
    bool loopActive{};
    ChannelStrip strip;

    // Frames in one beat; without a grid, half a second (120 BPM) so loops and jumps still mean something.
    double beatFrames() const noexcept { return hasGrid() ? framesPerBeat() : (rate_ > 0 ? rate_ * 0.5 : 24000.0); }
    void jumpTo(double frame) noexcept {
        if (!track) return;
        pos = std::clamp(frame, 0.0, static_cast<double>(track->frames));
        mode = Mode::none;
    }

    bool hasGrid() const noexcept { return track && bpm > 0.0; }
    double framesPerBeat() const noexcept { return track && bpm > 0.0 ? track->sampleRate * 60.0 / bpm : 0.0; }
    // Where the playhead is within its beat, 0 to 1 (0 on the beat); -1 without a grid.
    double beatPhase() const noexcept {
        if (!hasGrid()) return -1.0;
        const double fpb = framesPerBeat();
        double x = std::fmod((pos - firstBeat) / fpb, 1.0);
        if (x < 0.0) x += 1.0;
        return x;
    }
    // The tempo the listener hears, in BPM.
    double effectiveBpm() const noexcept { return bpm * (1.0 + tempo) * rateScale; }
    float trim{1.0f}, trimDb{}, fader{1.0f}, peak{};

    void setPlaying(bool on) noexcept {
        if (!track) { playing = false; return; }
        releaseHolds(); braking = false; speed = 1.0;
        if (on && pos >= static_cast<double>(track->frames)) pos = 0;
        playing = on;
        mode = Mode::none;
    }
    void pressCue() noexcept {
        if (!track) return;
        releaseHolds(); braking = false; speed = 1.0;
        if (playing) { playing = false; pos = cuePoint; mode = Mode::none; }
        else cuePoint = pos;
    }
    void seek(double fraction) noexcept {
        if (!track) return;
        pos = std::clamp(fraction, 0.0, 1.0) * static_cast<double>(track->frames);
        mode = Mode::none;
    }
    void setTempo(double value) noexcept { tempo = std::clamp(value, -range, range); }
    void setRange(double value) noexcept { range = std::clamp(value, 0.08, 0.5); setTempo(tempo); }
    void setKeyShift(int semitones) noexcept { keyShift = std::clamp(semitones, -6, 6); }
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
        const double base = (1.0 + tempo) * rateScale;   // what the slip playhead keeps to
        const double rate = (1.0 + tempo + bend) * rateScale * (reversing ? -1.0 : 1.0);
        const bool scrubbing = reversing || braking;     // pitch follows speed, as on a record
        const bool direct = !scrubbing && keyShift == 0 && std::abs(tempo) < 1e-9 && bend == 0.0 && rateScale == 1.0 && pos == std::floor(pos);
        // A shifted deck always goes through the stretcher; with keylock off the pitch still follows the tempo.
        const Mode wanted = direct ? Mode::direct : !scrubbing && (keylock || keyShift != 0) ? Mode::stretched : Mode::resampled;
        if (wanted == Mode::stretched)
            stretch.setSemitones(static_cast<float>(keyShift + (keylock || rate <= 0.0 ? 0.0 : 12.0 * std::log2(rate))));
        if (wanted != mode) {
            mode = wanted;
            anchorPos = pos; anchorTick = tick;
            lastRate = rate;
            stretch.reset();
        } else if (rate != lastRate) {
            // A new speed carries on from where the deck is, without restarting the stretcher.
            anchorPos = pos; anchorTick = tick;
            lastRate = rate;
        }
        for (int i = 0; i < n; ++i) {
            if (shadowing) shadow = std::min(shadow + base, static_cast<double>(frames));
            if (reversing && loopActive && pos < loopIn) pos += loopOut - loopIn;
            if (reversing && pos < 0.0) { pos = 0.0; l[i] = r[i] = 0.0f; continue; }   // waits at the start
            if (braking) {
                speed = std::max(0.0, speed - 1.0 / rate_);
                if (speed == 0.0) {
                    l[i] = r[i] = 0.0f;
                    if (slip) continue;          // held stopped until let go
                    braking = false; speed = 1.0; playing = false; mode = Mode::none;
                    std::fill(l + i, l + n, 0.0f); std::fill(r + i, r + n, 0.0f);
                    return;
                }
            }
            if (pos >= static_cast<double>(frames) || pos < 0.0) {
                playing = false;
                releaseHolds();
                pos = std::clamp(pos, 0.0, static_cast<double>(frames));
                std::fill(l + i, l + n, 0.0f);
                std::fill(r + i, r + n, 0.0f);
                return;
            }
            if (loopActive && pos >= loopOut) {
                pos -= loopOut - loopIn;
                if (pos < loopIn || pos >= loopOut) pos = loopIn;
                if (mode == Mode::stretched) { anchorPos = pos; anchorTick = tick; }   // a jump back: the stretcher restarts here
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
                if (braking) {   // the fade at the very end keeps a stopped record from holding a DC level
                    const float fade = static_cast<float>(std::min(1.0, speed * 8.0));
                    l[i] *= fade; r[i] *= fade;
                }
                pos += rate * speed;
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
    double tick{}, anchorPos{}, anchorTick{}, lastRate{1.0};
};

class Engine {
public:
    static constexpr double maxTrackSeconds = 15.0 * 60.0;

    Engine() { decks[1].assign = 1; }
    ~Engine() {
        for (auto& pad : pads) delete pad.sample;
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
        limiter.prepare(sampleRate);
        for (auto& s : scratch) s.assign(static_cast<std::size_t>(maxBlock), 0.0f);
        for (auto& d : decks) {
            d.prepare(sampleRate);
            if (d.track && d.track->sampleRate != sampleRate) { delete d.install(nullptr); overviews[static_cast<std::size_t>(&d - decks.data())].clear(); }
        }
        for (auto& pad : pads)
            if (pad.sample && pad.sample->sampleRate != sampleRate) { delete pad.sample; pad = Pad{}; }
        return true;
    }

    static constexpr double maxSampleSeconds = 60.0;

    // Message thread. A sampler pad's sound, copied; replaces what the pad held.
    bool loadSample(int pad, const float* left, const float* right, std::int64_t frames, double sampleRate, const char* name) {
        collect();
        if (pad < 0 || pad >= ALIEN_DJ_SAMPLE_PADS || !left || !right || frames <= 0 || rate_ <= 0.0 || sampleRate != rate_
            || static_cast<double>(frames) > maxSampleSeconds * rate_) return false;
        auto sample = std::make_unique<Track>();
        sample->left.assign(left, left + frames);
        sample->right.assign(right, right + frames);
        sample->frames = frames;
        sample->sampleRate = sampleRate;
        if (name) std::strncpy(sample->title, name, ALIEN_DJ_SAMPLE_NAME - 1);
        Cmd cmd{};
        cmd.index = pad;
        cmd.track = sample.get();
        cmd.install = cmd.sample = true;
        if (!commands.push(cmd)) return false;
        sample.release();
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
        if (command.type < ALIEN_DJ_CMD_PLAY || command.type > ALIEN_DJ_CMD_SAMPLER_LEVEL) return false;
        Cmd cmd{};
        cmd.type = command.type; cmd.deck = command.deck; cmd.value = command.value; cmd.index = command.index;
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

    // Message thread, with audio not running. The app's per-deck effects hook (see AlienDjInsertFn).
    void setInsert(AlienDjInsertFn fn, void* user) noexcept { insertFn = fn; insertUser = user; }

    // Frees tracks the audio thread has replaced. Message thread.
    void collect() noexcept {
        Track* old = nullptr;
        while (retired.pop(old)) delete old;
    }

private:
    struct Cmd { int type{}; int deck{}; double value{}; int index{}; Track* track{}; bool install{}, sample{}; };
    struct Pad { Track* sample{}; std::int64_t at{}; bool playing{}, loop{}; };

    void retire(Track* old) noexcept { if (old && !retired.push(old)) { /* queue full: leak rather than free on the audio thread */ } }
    void mixSampler(float* l, float* r, int n) noexcept {
        for (auto& pad : pads) {
            if (!pad.playing || !pad.sample) continue;
            for (int i = 0; i < n; ++i) {
                if (pad.at >= pad.sample->frames) {
                    pad.at = 0;
                    if (!pad.loop) { pad.playing = false; break; }
                }
                const auto at = static_cast<std::size_t>(pad.at++);
                l[i] += pad.sample->left[at] * samplerLevel;
                r[i] += pad.sample->right[at] * samplerLevel;
            }
            if (!pad.loop && pad.at >= pad.sample->frames) { pad.at = 0; pad.playing = false; }
        }
    }

    void applyCommands() noexcept {
        Cmd c;
        while (commands.pop(c)) {
            const bool deckOk = c.deck >= 0 && c.deck < ALIEN_DJ_DECKS;
            Deck* d = deckOk ? &decks[static_cast<std::size_t>(c.deck)] : nullptr;
            if (c.install && c.sample) {
                auto& pad = pads[static_cast<std::size_t>(c.index)];
                retire(pad.sample);
                pad.sample = c.track;
                pad.at = 0; pad.playing = false;
                continue;
            }
            if (c.install) {
                if (!d) { retired.push(c.track); continue; }
                Track* old = d->install(c.track);
                if (old && !retired.push(old)) { /* queue full: leak rather than free on the audio thread */ }
                continue;
            }
            switch (c.type) {
                case ALIEN_DJ_CMD_PLAY:
                    if (d) {
                        if (c.value >= 0.5 && !d->playing && quantize) alignToLeader(c.deck);
                        d->setPlaying(c.value >= 0.5);
                    }
                    break;
                case ALIEN_DJ_CMD_CUE: if (d) d->pressCue(); break;
                case ALIEN_DJ_CMD_SEEK: if (d) { d->releaseHolds(); d->seek(c.value); } break;
                case ALIEN_DJ_CMD_TEMPO:
                    if (d) { d->setTempo(c.value); d->synced = false; d->rateScale = 1.0; d->phaseLocked = false; }
                    break;
                case ALIEN_DJ_CMD_GRID_BPM:
                    if (d && d->track) { d->bpm = c.value >= 40.0 && c.value <= 250.0 ? c.value : 0.0; if (d->bpm == 0.0) d->synced = false; }
                    break;
                case ALIEN_DJ_CMD_GRID_FIRST_BEAT:
                    if (d && d->track) d->firstBeat = std::clamp(c.value, 0.0, static_cast<double>(d->track->frames));
                    break;
                case ALIEN_DJ_CMD_KEY:
                    if (d && d->track) d->key = c.value >= 0.0 && c.value < 24.0 ? static_cast<int>(c.value) : -1;
                    break;
                case ALIEN_DJ_CMD_SYNC:
                    if (d) {
                        d->synced = c.value >= 0.5 && d->hasGrid();
                        if (!d->synced) { d->rateScale = 1.0; d->phaseLocked = false; }
                    }
                    break;
                case ALIEN_DJ_CMD_QUANTIZE: quantize = c.value >= 0.5; break;
                case ALIEN_DJ_CMD_HOT_CUE:
                    if (d && d->track && c.index >= 0 && c.index < ALIEN_DJ_HOT_CUES) {
                        auto& cue = d->hotCue[static_cast<std::size_t>(c.index)];
                        if (cue < 0.0) cue = snapped(*d, d->pos);
                        else {
                            if (d->slip && d->playing) { d->cueHeld = true; d->settle(); }
                            d->jumpTo(cue);
                            if (c.value >= 0.5 && !d->playing) d->setPlaying(true);
                        }
                    }
                    break;
                case ALIEN_DJ_CMD_HOT_CUE_SET:
                    if (d && d->track && c.index >= 0 && c.index < ALIEN_DJ_HOT_CUES) d->hotCue[static_cast<std::size_t>(c.index)] = snapped(*d, d->pos);
                    break;
                case ALIEN_DJ_CMD_HOT_CUE_CLEAR:
                    if (d && c.index >= 0 && c.index < ALIEN_DJ_HOT_CUES) d->hotCue[static_cast<std::size_t>(c.index)] = -1.0;
                    break;
                case ALIEN_DJ_CMD_LOOP_BEATS:
                    if (d && d->track && c.value >= 0.25 && c.value <= 32.0) {
                        const double length = std::round(c.value * d->beatFrames());
                        if (d->loopActive && std::abs((d->loopOut - d->loopIn) - length) < 1.5) { d->loopActive = false; break; }
                        const double in = std::round(snapped(*d, d->pos));
                        setLoop(*d, in, in + length);
                    }
                    break;
                case ALIEN_DJ_CMD_LOOP_IN:
                    if (d && d->track) { d->loopIn = std::round(snapped(*d, d->pos)); d->loopOut = -1.0; d->loopActive = false; }
                    break;
                case ALIEN_DJ_CMD_LOOP_OUT:
                    if (d && d->track && d->loopIn >= 0.0) {
                        const double out = std::round(snapped(*d, d->pos));
                        if (out > d->loopIn + minLoopFrames) setLoop(*d, d->loopIn, out);
                    }
                    break;
                case ALIEN_DJ_CMD_LOOP_TOGGLE:
                    if (d && d->track) {
                        if (d->loopActive) d->loopActive = false;
                        else if (d->loopIn >= 0.0 && d->loopOut > d->loopIn) {
                            d->loopActive = true;
                            if (d->pos < d->loopIn || d->pos >= d->loopOut) d->jumpTo(d->loopIn);
                        }
                    }
                    break;
                case ALIEN_DJ_CMD_LOOP_RESIZE:
                    if (d && d->track && d->loopIn >= 0.0 && d->loopOut > d->loopIn) {
                        const double length = std::max(minLoopFrames, std::round((d->loopOut - d->loopIn) * (c.value < 1.0 ? 0.5 : 2.0)));
                        setLoop(*d, d->loopIn, d->loopIn + length, d->loopActive);
                    }
                    break;
                case ALIEN_DJ_CMD_BEAT_JUMP:
                    if (d && d->track && std::abs(c.value) <= 256.0) { d->releaseHolds(); d->jumpTo(std::round(d->pos + c.value * d->beatFrames())); }
                    break;
                case ALIEN_DJ_CMD_EQ_GAIN: if (d) d->strip.setBandDb(c.index, c.value); break;
                case ALIEN_DJ_CMD_EQ_KILL: if (d) d->strip.setKill(c.index, c.value >= 0.5); break;
                case ALIEN_DJ_CMD_FILTER: if (d) d->strip.setFilter(c.value); break;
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
                case ALIEN_DJ_CMD_HEADPHONE_MIX: headphoneMix = static_cast<float>(std::clamp(c.value, 0.0, 1.0)); break;
                case ALIEN_DJ_CMD_XF_ASSIGN: if (d && c.value >= 0.0 && c.value < 3.0) d->assign = static_cast<int>(c.value); break;
                case ALIEN_DJ_CMD_TEMPO_RANGE: if (d) d->setRange(c.value); break;
                case ALIEN_DJ_CMD_KEY_SHIFT: if (d && std::abs(c.value) <= 6.0) d->setKeyShift(static_cast<int>(std::lround(c.value))); break;
                case ALIEN_DJ_CMD_BEND: if (d) d->bend = c.value > 0.5 ? 0.04 : c.value < -0.5 ? -0.04 : 0.0; break;
                case ALIEN_DJ_CMD_SLIP:
                    if (d) { d->slip = c.value >= 0.5; if (!d->slip && !d->rolling) { d->shadowing = false; d->cueHeld = false; } }
                    break;
                case ALIEN_DJ_CMD_ROLL:
                    if (d && c.value >= 0.125 && c.value <= 2.0) d->startRoll(c.value);
                    else if (d && c.value == 0.0) d->endRoll();
                    break;
                case ALIEN_DJ_CMD_BRAKE: if (d) d->brake(c.value >= 0.5); break;
                case ALIEN_DJ_CMD_REVERSE: if (d && d->track) { d->reversing = c.value >= 0.5 && d->playing; } break;
                case ALIEN_DJ_CMD_HOT_CUE_RELEASE: if (d) d->cueHeld = false; break;
                case ALIEN_DJ_CMD_SAMPLE_TRIGGER:
                    if (c.index >= 0 && c.index < ALIEN_DJ_SAMPLE_PADS) {
                        auto& pad = pads[static_cast<std::size_t>(c.index)];
                        pad.playing = c.value >= 0.5 && pad.sample && !(pad.loop && pad.playing);
                        pad.at = 0;
                    }
                    break;
                case ALIEN_DJ_CMD_SAMPLE_LOOP:
                    if (c.index >= 0 && c.index < ALIEN_DJ_SAMPLE_PADS) pads[static_cast<std::size_t>(c.index)].loop = c.value >= 0.5;
                    break;
                case ALIEN_DJ_CMD_SAMPLE_CLEAR:
                    if (c.index >= 0 && c.index < ALIEN_DJ_SAMPLE_PADS) {
                        auto& pad = pads[static_cast<std::size_t>(c.index)];
                        retire(pad.sample);
                        pad = Pad{};
                    }
                    break;
                case ALIEN_DJ_CMD_SAMPLER_LEVEL: samplerLevel = static_cast<float>(std::clamp(c.value, 0.0, 1.5)); break;
                case ALIEN_DJ_CMD_UNLOAD:
                    if (d) { Track* old = d->install(nullptr); if (old) retired.push(old); }
                    break;
                default: break;
            }
            if (d) d->settle();
        }
    }

    static constexpr double minLoopFrames = 64.0;

    // A position moved to the nearest beat when Quantize is on and the deck has a grid.
    double snapped(const Deck& deck, double position) const noexcept {
        if (!quantize || !deck.hasGrid()) return position;
        const double fpb = deck.framesPerBeat();
        return std::max(0.0, deck.firstBeat + std::round((position - deck.firstBeat) / fpb) * fpb);
    }
    // Sets the loop; it runs at once unless `active` is false.
    static void setLoop(Deck& deck, double in, double out, bool active = true) noexcept {
        const double end = static_cast<double>(deck.track->frames);
        in = std::clamp(in, 0.0, end);
        out = std::clamp(out, 0.0, end);
        if (out < in + minLoopFrames) return;
        deck.loopIn = in; deck.loopOut = out; deck.loopActive = active;
    }

    // The fold that brings `ratio` nearest 1 (half, same or double time), so 70 BPM can follow 140.
    static double foldOctave(double ratio, bool& folded) noexcept {
        double best = ratio;
        folded = false;
        for (const double k : {0.5, 2.0})
            if (std::abs(std::log(ratio * k)) < std::abs(std::log(best))) { best = ratio * k; folded = true; }
        return best;
    }

    // Phase of the other deck minus this one, in beats from -0.5 to 0.5.
    static double wrapBeats(double x) noexcept { x = std::fmod(x + 0.5, 1.0); if (x < 0.0) x += 1.0; return x - 0.5; }

    // The deck sync follows: the other one, when it plays to a grid.
    const Deck* leaderOf(int d) const noexcept {
        const auto& other = decks[static_cast<std::size_t>(1 - d)];
        return other.hasGrid() && other.playing ? &other : nullptr;
    }

    // Starts a deck on the other deck's beat by moving it to the nearest matching beat position.
    void alignToLeader(int d) noexcept {
        auto& deck = decks[static_cast<std::size_t>(d)];
        const Deck* lead = leaderOf(d);
        if (!lead || !deck.hasGrid()) return;
        const double err = wrapBeats(lead->beatPhase() - deck.beatPhase());
        const double moved = deck.pos + err * deck.framesPerBeat();
        if (moved >= 0.0 && moved < static_cast<double>(deck.track->frames)) deck.pos = moved;
    }

    // Once per chunk: follow the leader's tempo, then nudge the speed until the beats line up.
    void applySync() noexcept {
        for (int d = 0; d < ALIEN_DJ_DECKS; ++d) {
            auto& deck = decks[static_cast<std::size_t>(d)];
            if (!deck.synced) continue;
            // A hand on the deck: the phase correction waits, so it does not fight the bend, roll or brake.
            if (deck.bend != 0.0 || deck.shadowing || deck.reversing || deck.braking) { deck.rateScale = 1.0; deck.phaseLocked = false; continue; }
            const Deck* lead = leaderOf(d);
            if (!deck.hasGrid() || !lead || !deck.playing) { deck.rateScale = 1.0; deck.phaseLocked = false; continue; }
            bool folded = false;
            const double ratio = foldOctave(lead->effectiveBpm() / deck.bpm, folded);
            deck.tempo = std::clamp(ratio - 1.0, -deck.range, deck.range);
            const bool reachable = std::abs(ratio - 1.0) <= deck.range;
            if (folded || !reachable) { deck.rateScale = 1.0; deck.phaseError = 0.0; deck.phaseLocked = false; continue; }
            const double err = wrapBeats(lead->beatPhase() - deck.beatPhase());
            deck.phaseError = err;
            deck.phaseLocked = std::abs(err) < 0.02;
            deck.rateScale = std::abs(err) < 0.001 ? 1.0 : 1.0 + std::clamp(0.25 * err, -0.03, 0.03);
        }
    }

    void renderChunk(int n, float* mainL, float* mainR, float* cueL, float* cueR) noexcept {
        applySync();
        float cfGain[ALIEN_DJ_DECKS];
        crossfaderGains(crossfader, curve, cfGain[0], cfGain[1]);
        std::fill(mainL, mainL + n, 0.0f); std::fill(mainR, mainR + n, 0.0f);
        if (cueL && cueR) { std::fill(cueL, cueL + n, 0.0f); std::fill(cueR, cueR + n, 0.0f); }
        for (int d = 0; d < ALIEN_DJ_DECKS; ++d) {
            auto& deck = decks[static_cast<std::size_t>(d)];
            float* l = scratch[0].data();
            float* r = scratch[1].data();
            deck.render(l, r, n);
            deck.strip.process(l, r, n);
            if (insertFn) insertFn(insertUser, d, l, r, n);   // the app's effects, in place
            float deckPeak = 0.0f;
            const float target = deck.fader * deck.trim * (deck.assign == 2 ? 1.0f : cfGain[deck.assign]);
            float& current = smoothed[static_cast<std::size_t>(d)];
            bool& valid = smoothValid[static_cast<std::size_t>(d)];
            if (!valid) current = target;   // a deck that starts plays at its level at once; only changes ramp
            const float step = (target - current) / static_cast<float>(n);
            for (int i = 0; i < n; ++i) {
                current += step;
                mainL[i] += l[i] * current;
                mainR[i] += r[i] * current;
                deckPeak = std::max({deckPeak, std::abs(l[i] * deck.trim), std::abs(r[i] * deck.trim)});
                if (deck.cueSend && cueL && cueR) { cueL[i] += l[i] * deck.trim; cueR[i] += r[i] * deck.trim; }
            }
            current = target;
            valid = deck.playing;
            deck.peak = deckPeak;
        }
        mixSampler(mainL, mainR, n);
        float pl = 0.0f, pr = 0.0f, pc = 0.0f;
        for (int i = 0; i < n; ++i) {
            if (cueL && cueR) {   // the headphone blend takes the mix before the master level
                cueL[i] += (mainL[i] - cueL[i]) * headphoneMix;
                cueR[i] += (mainR[i] - cueR[i]) * headphoneMix;
            }
            mainL[i] *= master;
            mainR[i] *= master;
            limiter.process(mainL[i], mainR[i]);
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
            out.synced = deck.synced; out.key = deck.key; out.hasGrid = deck.hasGrid(); out.phaseLocked = deck.phaseLocked;
            out.bpm = deck.hasGrid() ? deck.bpm : 0.0; out.firstBeatFrames = deck.firstBeat;
            out.beatPhase = deck.beatPhase(); out.phaseError = deck.phaseError;
            for (std::size_t k = 0; k < ALIEN_DJ_HOT_CUES; ++k) out.hotCueFrames[k] = deck.hotCue[k];
            out.loopInFrames = deck.loopIn; out.loopOutFrames = deck.loopOut; out.loopActive = deck.loopActive;
            out.killMask = (deck.strip.killed(0) ? 1 : 0) | (deck.strip.killed(1) ? 2 : 0) | (deck.strip.killed(2) ? 4 : 0);
            for (int k = 0; k < 3; ++k) out.eqDb[k] = deck.strip.bandDb(k);
            out.filter = deck.strip.filterAmount();
            out.peak = deck.peak; out.fader = deck.fader; out.trimDb = deck.trimDb; out.assign = deck.assign; out.keyShift = deck.keyShift; out.tempoRange = static_cast<float>(deck.range); out.slip = deck.slip;
            if (deck.track) std::memcpy(out.title, deck.track->title, sizeof(out.title));
        }
        s.crossfader = crossfader; s.master = master; s.cueLevel = cueLevel;
        s.mainPeakL = peakL; s.mainPeakR = peakR; s.cuePeak = peakCue; s.curve = curve; s.quantize = quantize; s.headphoneMix = headphoneMix;
        s.samplerLevel = samplerLevel;
        for (int k = 0; k < ALIEN_DJ_SAMPLE_PADS; ++k) {
            const auto& pad = pads[static_cast<std::size_t>(k)];
            if (!pad.sample) continue;
            s.sampleLoaded |= 1u << k;
            if (pad.playing) s.samplePlaying |= 1u << k;
            if (pad.loop) s.sampleLoop |= 1u << k;
            std::memcpy(s.sampleName[k], pad.sample->title, ALIEN_DJ_SAMPLE_NAME);
        }
        published.write(s);
    }

    MainLimiter limiter;
    std::array<Deck, ALIEN_DJ_DECKS> decks;
    std::array<std::vector<float>, 2> scratch;
    std::array<std::vector<float>, ALIEN_DJ_DECKS> overviews;
    std::array<Pad, ALIEN_DJ_SAMPLE_PADS> pads;
    float samplerLevel{1.0f};
    SpscQueue<Cmd, 256> commands;
    SpscQueue<Track*, 16> retired;
    Seqlock<AlienDjState> published;
    std::array<float, ALIEN_DJ_DECKS> smoothed{0.0f, 0.0f};
    std::array<bool, ALIEN_DJ_DECKS> smoothValid{false, false};
    float crossfader{0.5f}, master{1.0f}, cueLevel{1.0f}, headphoneMix{}, peakL{}, peakR{}, peakCue{};
    int curve{1};
    bool quantize{};
    AlienDjInsertFn insertFn{};
    void* insertUser{};
    double rate_{};
    int block_{};
};

}  // namespace alien::dj
