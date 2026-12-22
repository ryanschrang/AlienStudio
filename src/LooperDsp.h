#pragma once
// The live looper's kernel: four lanes on one clock. No JUCE, no allocation or locks in process().
//
// The first take sets the base cycle; every lane's length is a whole number of cycles. Lane audio is kept in
// 1024-frame chunks with two copies of each: an overdub copies a chunk before first writing it, so undo is a
// matter of switching which copy each touched chunk reads. Chunks a take never wrote read as silence, so
// nothing has to be zeroed in bulk, and untouched memory is never committed.
//
// A lane's guard keeps the audio thread's writes and another thread's read() apart: a press that would start a
// write or rearrange a lane being read waits for a later block. A lane being overdubbed can still be read: read()
// takes the chunks' untouched copies, so it sees the loop as it was before this overdub.
#include <algorithm>
#include <array>
#include <atomic>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <memory>
#include <vector>

namespace alien::dsp {

class Looper {
public:
    static constexpr int lanes = 4;
    static constexpr double maxSeconds = 30.0;
    enum class State { empty, recording, playing, overdubbing };
    // Buttons are levels; each acts on its rising edge.
    struct LaneControls { bool record{}, mute{}, undo{}, clear{}; float level{1.0f}; };
    struct Settings {
        LaneControls lane[lanes];
        bool stop{}, snapToBar{true};
        float feedback{1.0f}, dry{1.0f};
        double bpm{120.0}, beatsPerBar{4.0};
    };
    // `offset` is where the lane's frame 0 falls on the shared clock, modulo its length.
    struct Loop { std::vector<float> left, right; bool muted{}; int offset{}; };

    // Allocates for `sampleRate` and forgets every loop. Not to be called while process() or read() runs.
    void prepare(double sampleRate) {
        rate = std::isfinite(sampleRate) && sampleRate > 0.0 ? std::min(sampleRate, 768000.0) : 44100.0;
        maxFrames = static_cast<int>(std::lround(rate * maxSeconds));
        fadeFrames = std::max(1, static_cast<int>(std::lround(rate * 0.003)));
        const auto chunks = static_cast<std::size_t>((maxFrames + chunkFrames - 1) / chunkFrames);
        for (auto& lane : lane_) {
            for (auto& side : lane.data)
                for (auto& channel : side) channel.reset(new float[static_cast<std::size_t>(maxFrames)]);
            lane.side.assign(chunks, 0); lane.written.assign(chunks, 0); lane.touched.assign(chunks, 0);
            lane.shownOffset = 0;
            forget(lane);
            lane.generation = 1; lane.pass = 1; lane.revision = 0;
            lane.guard = free_; lane.levelNow = 1.0f; lane.held = {}; lane.pending = {};
        }
        base_ = 0; clock = 0; tail = 0; isStopped = false; stopHeld = false;
    }

    void process(float* left, float* right, int count, const Settings& s) noexcept {
        if (maxFrames == 0) return;
        presses(s);
        const float step = 1.0f / static_cast<float>(fadeFrames);
        const float feedback = unit(s.feedback), dry = unit(s.dry);
        std::array<float, lanes> level{};
        for (int l = 0; l < lanes; ++l) level[static_cast<std::size_t>(l)] = std::clamp(finiteOr(s.lane[l].level, 1.0f), 0.0f, 2.0f);
        for (int i = 0; i < count; ++i) {
            const float inL = left[i], inR = right[i];
            float outL = inL * dry, outR = inR * dry;
            for (std::size_t l = 0; l < lane_.size(); ++l) {
                auto& lane = lane_[l];
                lane.levelNow = approach(lane.levelNow, level[l], step);
                const State state = lane.state;
                if (state == State::empty) continue;
                if (state == State::recording) {
                    lane.inGain = approach(lane.inGain, 1.0f, step);
                    if (base_ == 0) {
                        write(lane, lane.taken, inL, inR, lane.inGain, 1.0f, false);
                        if (++lane.taken >= (lane.target > 0 ? lane.target : maxFrames)) finishFirst(lane, lane.taken);
                    } else {
                        const auto index = clock - lane.origin;
                        if (index >= 0 && index < maxFrames) write(lane, static_cast<int>(index), inL, inR, lane.inGain, 1.0f, false);
                        if (index + 1 >= static_cast<std::int64_t>(maxFrames / base_) * base_) finishLater(lane, index + 1);
                    }
                    continue;
                }
                const int length = lane.length;
                const int p = positionOf(lane);
                const float target = lane.muted || isStopped ? 0.0f : 1.0f;
                lane.outGain = approach(lane.outGain, target, step);
                const float edge = std::min(1.0f, static_cast<float>(std::min(p, length - p)) * step);
                const float gain = lane.outGain * lane.levelNow * edge;
                outL += at(lane, 0, p) * gain;
                outR += at(lane, 1, p) * gain;
                lane.inGain = approach(lane.inGain, state == State::overdubbing ? 1.0f : 0.0f, step);
                if (lane.inGain > 0.0f) write(lane, p, inL, inR, lane.inGain, feedback, true);
            }
            left[i] = outL; right[i] = outR;
            // After Stop all the clock runs on through the fades, so they never pile up on one frame.
            if (base_ > 0) {
                if (!isStopped) ++clock;
                else if (tail > 0) { --tail; ++clock; }
            }
        }
        for (auto& lane : lane_) {
            // A lane that has finished writing is readable again, and counts as changed.
            if (lane.state != State::recording && lane.state != State::overdubbing && lane.inGain <= 0.0f) {
                int expected = writing;
                if (lane.guard.compare_exchange_strong(expected, free_)) { ++lane.revision; ++edits_; }
            }
            publish(lane);
        }
    }

    State state(int l) const noexcept { return lane_[static_cast<std::size_t>(l)].shownState.load(); }
    int length(int l) const noexcept { return lane_[static_cast<std::size_t>(l)].shownLength.load(); }
    int position(int l) const noexcept { return lane_[static_cast<std::size_t>(l)].shownPosition.load(); }
    bool muted(int l) const noexcept { return lane_[static_cast<std::size_t>(l)].muted.load(); }
    bool stopped() const noexcept { return isStopped.load(); }
    int offset(int l) const noexcept { return lane_[static_cast<std::size_t>(l)].shownOffset.load(); }
    int base() const noexcept { return base_.load(); }
    double sampleRate() const noexcept { return rate; }
    // For loading: not to be called while process() runs.
    void setStopped(bool stop) noexcept {
        isStopped = stop; tail = 0;
        if (stop) for (auto& lane : lane_) lane.outGain = 0.0f;
    }
    std::uint32_t revision(int l) const noexcept { return lane_[static_cast<std::size_t>(l)].revision.load(); }
    // Counts every change to what read() and muted() would report.
    std::uint32_t edits() const noexcept { return edits_.load(); }

    // Any thread but the audio thread: a copy of a lane that is playing, or of one being overdubbed as it was
    // before that overdub. False while it is empty, being recorded or changing hands.
    bool read(int l, Loop& out) {
        auto& lane = lane_[static_cast<std::size_t>(l)];
        int expected = free_;
        const bool idle = lane.guard.compare_exchange_strong(expected, reading);
        if (!idle) {
            expected = writing;
            if (!lane.guard.compare_exchange_strong(expected, peeked)) return false;
        }
        const bool ok = lane.shownState.load() == (idle ? State::playing : State::overdubbing) && lane.shownLength.load() > 0;
        if (ok) {
            const int length = lane.shownLength.load();
            out.left.resize(static_cast<std::size_t>(length)); out.right.resize(static_cast<std::size_t>(length));
            out.muted = lane.muted; out.offset = lane.shownOffset.load();
            for (int begin = 0; begin < length; begin += chunkFrames) copyChunk(lane, begin, std::min(chunkFrames, length - begin), !idle, out);
        }
        lane.guard.store(idle ? free_ : writing);
        return ok;
    }

    // Puts a saved loop in a lane, resampled if it was recorded at another rate. `cycle` is the base cycle in
    // the loop's own frames. Not to be called while process() runs.
    void load(int l, const Loop& loop, int cycle, double loopRate) {
        const auto frames = static_cast<std::int64_t>(std::min(loop.left.size(), loop.right.size()));
        if (maxFrames == 0 || frames <= 0 || cycle <= 0 || !(loopRate > 0.0)) return;
        const double ratio = rate / loopRate;
        const auto newBase = base_.load() > 0 ? static_cast<std::int64_t>(base_.load()) : std::llround(cycle * ratio);
        if (newBase <= 0 || newBase > maxFrames) return;
        const auto cycles = std::clamp<std::int64_t>(std::llround(static_cast<double>(frames) / cycle), 1, maxFrames / newBase);
        const int length = static_cast<int>(cycles * newBase);
        auto& lane = lane_[static_cast<std::size_t>(l)];
        forget(lane);
        ++lane.generation; ++lane.pass;
        const std::array<const std::vector<float>*, 2> source{&loop.left, &loop.right};
        for (std::size_t c = 0; c < 2; ++c) {
            float* target = lane.data[0][c].get();
            const float* from = source[c]->data();
            if (ratio == 1.0) {
                const auto copied = std::min<std::int64_t>(frames, length);
                std::memcpy(target, from, sizeof(float) * static_cast<std::size_t>(copied));
                std::fill(target + copied, target + length, 0.0f);
            } else {
                for (int p = 0; p < length; ++p) {
                    const double x = p / ratio;
                    const auto i = static_cast<std::int64_t>(x);
                    const float t = static_cast<float>(x - static_cast<double>(i));
                    const float a = i < frames ? from[i] : 0.0f, b = i + 1 < frames ? from[i + 1] : a;
                    target[p] = a + (b - a) * t;
                }
            }
        }
        for (int chunk = 0; chunk * chunkFrames < length; ++chunk) {
            const auto i = static_cast<std::size_t>(chunk);
            // A chunk the length ends inside reads silence past it, should a later overdub look there.
            const int end = std::min((chunk + 1) * chunkFrames, maxFrames);
            for (auto& channel : lane.data[0]) if (end > length) std::fill(channel.get() + std::max(length, chunk * chunkFrames), channel.get() + end, 0.0f);
            lane.side[i] = 0; lane.written[i] = lane.generation;
        }
        base_ = static_cast<int>(newBase);
        clock = 0;
        lane.state = State::playing; lane.length = length;
        lane.origin = std::llround(loop.offset * ratio) % length;
        lane.muted = loop.muted; lane.outGain = loop.muted ? 0.0f : 1.0f;
        ++lane.revision; ++edits_;
        publish(lane);
    }

private:
    static constexpr int chunkFrames = 1024;
    // free: anyone's. writing: the audio thread's. reading: another thread's. peeked: written, and being read too.
    // mutating: the audio thread is rearranging the lane.
    static constexpr int free_ = 0, writing = 1, reading = 2, peeked = 3, mutating = 4;
    struct Buttons { bool record{}, mute{}, undo{}, clear{}; };
    struct Lane {
        std::unique_ptr<float[]> data[2][2];   // [copy][channel]
        std::vector<std::uint8_t> side;        // which copy each chunk reads
        std::vector<std::uint32_t> written;    // == generation: the chunk holds this take
        std::vector<std::uint32_t> touched;    // == pass: the last overdub changed it
        std::uint32_t generation{1}, pass{1};
        State state{State::empty};
        int length{}, taken{}, target{};
        std::int64_t origin{};                 // the clock at the lane's frame 0
        float inGain{}, outGain{}, levelNow{1.0f};
        Buttons held, pending;
        std::atomic<bool> muted{false};
        std::atomic<int> guard{free_};
        std::atomic<std::uint32_t> revision{0};
        std::atomic<State> shownState{State::empty};
        std::atomic<int> shownLength{0}, shownPosition{0}, shownOffset{0};
    };

    static float finiteOr(float v, float fallback) noexcept { return std::isfinite(v) ? v : fallback; }
    static float unit(float v) noexcept { return std::clamp(finiteOr(v, 1.0f), 0.0f, 1.0f); }
    static float approach(float now, float target, float step) noexcept {
        if (std::abs(target - now) <= step * 1.001f) return target;
        return now < target ? now + step : now - step;
    }
    int positionOf(const Lane& lane) const noexcept {
        const auto p = (clock - lane.origin) % lane.length;
        return static_cast<int>(p < 0 ? p + lane.length : p);
    }
    float at(const Lane& lane, int channel, int p) const noexcept {
        const auto chunk = static_cast<std::size_t>(p / chunkFrames);
        return lane.written[chunk] == lane.generation ? lane.data[lane.side[chunk]][channel][static_cast<std::size_t>(p)] : 0.0f;
    }
    // The pre-overdub copy of a chunk the running overdub has touched is stable. An untouched chunk is read
    // where it is, then checked again in case the overdub reached it meanwhile.
    void copyChunk(Lane& lane, int begin, int size, bool overdubbing, Loop& out) const noexcept {
        const auto i = static_cast<std::size_t>(begin / chunkFrames);
        const auto take = [&](int side) {
            for (int c = 0; c < 2; ++c) {
                float* to = (c == 0 ? out.left : out.right).data() + begin;
                if (lane.written[i] != lane.generation) std::fill_n(to, size, 0.0f);
                else std::memcpy(to, lane.data[side][c].get() + begin, sizeof(float) * static_cast<std::size_t>(size));
            }
        };
        const std::atomic_ref<std::uint32_t> touched(lane.touched[i]);
        const int side = lane.side[i];
        if (overdubbing && touched.load(std::memory_order_acquire) == lane.pass) { take(side ^ 1); return; }
        take(side);
        std::atomic_thread_fence(std::memory_order_acquire);
        if (overdubbing && touched.load(std::memory_order_acquire) == lane.pass) take(side ^ 1);
    }
    void write(Lane& lane, int p, float inL, float inR, float gain, float feedback, bool overdub) noexcept {
        const int chunk = p / chunkFrames;
        const auto i = static_cast<std::size_t>(chunk);
        const int begin = chunk * chunkFrames, size = std::min(chunkFrames, maxFrames - begin);
        const int side = lane.side[i];
        if (lane.written[i] != lane.generation) {
            for (auto& channel : lane.data[side]) std::fill_n(channel.get() + begin, size, 0.0f);
            lane.written[i] = lane.generation;
        }
        if (overdub && lane.touched[i] != lane.pass) {
            for (int c = 0; c < 2; ++c)
                std::memcpy(lane.data[side ^ 1][c].get() + begin, lane.data[side][c].get() + begin, sizeof(float) * static_cast<std::size_t>(size));
            std::atomic_ref<std::uint32_t>(lane.touched[i]).store(lane.pass, std::memory_order_release);
            std::atomic_thread_fence(std::memory_order_release);
        }
        const float keep = overdub ? 1.0f - (1.0f - feedback) * gain : 0.0f;
        const float in[2]{inL, inR};
        for (int c = 0; c < 2; ++c) {
            float& v = lane.data[side][c][static_cast<std::size_t>(p)];
            v = v * keep + in[c] * gain;
        }
    }
    void forget(Lane& lane) noexcept {
        lane.state = State::empty;
        lane.length = lane.taken = lane.target = 0;
        lane.origin = 0;
        lane.inGain = lane.outGain = 0.0f;
        lane.muted = false;
        publish(lane);
    }
    void publish(Lane& lane) noexcept {
        lane.shownState = lane.state;
        lane.shownLength = lane.length;
        lane.shownPosition = lane.state == State::recording ? lane.taken : lane.length > 0 ? positionOf(lane) : 0;
        lane.shownOffset = lane.length > 0 ? static_cast<int>(((lane.origin % lane.length) + lane.length) % lane.length) : 0;
    }
    void startPlaying(Lane& lane, int length) noexcept {
        lane.state = State::playing;
        lane.length = length;
        lane.inGain = 0.0f;
        lane.outGain = lane.muted || isStopped ? 0.0f : 1.0f;
    }
    // `taken` frames are recorded; the loop is `length` of them, and playback carries on in phase.
    void finishFirst(Lane& lane, int taken, int length = 0) noexcept {
        if (length <= 0) length = lane.target > 0 ? std::min(lane.target, taken) : taken;
        base_ = length;
        lane.origin = 0;
        clock = taken > length ? (taken - length) % length : 0;
        startPlaying(lane, length);
    }
    void closeFirst(Lane& lane, const Settings& s) noexcept {
        const int taken = lane.taken;
        if (taken <= 0) { forget(lane); return; }
        const double bar = s.bpm > 0.0 && s.beatsPerBar > 0.0 ? s.beatsPerBar * 60.0 / s.bpm * rate : 0.0;
        if (s.snapToBar && bar >= 1.0 && bar <= maxFrames) {
            auto bars = std::max(1ll, std::llround(taken / bar));
            while (bars > 1 && std::llround(static_cast<double>(bars) * bar) > maxFrames) --bars;
            const int length = static_cast<int>(std::min<long long>(maxFrames, std::llround(static_cast<double>(bars) * bar)));
            if (length > taken) lane.target = length;   // keep recording to the bar line
            else finishFirst(lane, taken, length);
        } else {
            finishFirst(lane, taken, taken);
        }
    }
    // A press this close to a cycle boundary counts as on it.
    std::int64_t grace() const noexcept { return std::min<std::int64_t>(base_ / 8, std::llround(rate * 0.25)); }
    void finishLater(Lane& lane, std::int64_t elapsed) noexcept {
        if (elapsed <= 0) { forget(lane); return; }
        const std::int64_t cycle = base_;
        const auto cycles = std::clamp<std::int64_t>((elapsed - grace() + cycle - 1) / cycle, 1, maxFrames / cycle);
        startPlaying(lane, static_cast<int>(cycles * cycle));
    }
    void closeRecording(Lane& lane, const Settings& s) noexcept {
        if (base_ == 0) { if (lane.target == 0) closeFirst(lane, s); }
        else finishLater(lane, clock - lane.origin);
    }
    void restart() noexcept {
        isStopped = false;
        clock = 0; tail = 0;
        for (auto& lane : lane_) lane.origin = 0;
    }
    // Held only while the presses are applied; false while another thread is reading the lane.
    static bool claim(Lane& lane) noexcept {
        int expected = free_;
        if (lane.guard.compare_exchange_strong(expected, mutating)) return true;
        expected = writing;
        return lane.guard.compare_exchange_strong(expected, mutating);
    }

    void presses(const Settings& s) noexcept {
        bool anyLane = false;
        for (const auto& lane : lane_) anyLane |= lane.state != State::empty;
        if (s.stop && !stopHeld && anyLane) {
            if (isStopped) restart();
            else {
                for (auto& lane : lane_) {
                    if (lane.state == State::recording) {
                        if (base_ == 0) { if (lane.taken > 0) finishFirst(lane, lane.taken, lane.taken); else forget(lane); }
                        else finishLater(lane, clock - lane.origin);
                    } else if (lane.state == State::overdubbing) lane.state = State::playing;
                }
                isStopped = true;
                tail = fadeFrames + 1;
            }
            ++edits_;
        }
        stopHeld = s.stop;
        for (std::size_t l = 0; l < lane_.size(); ++l) {
            auto& lane = lane_[l];
            const auto& now = s.lane[l];
            lane.pending.record |= now.record && !lane.held.record;
            lane.pending.undo |= now.undo && !lane.held.undo;
            lane.pending.clear |= now.clear && !lane.held.clear;
            if (now.mute && !lane.held.mute && lane.state != State::empty) { lane.muted = !lane.muted; ++edits_; }
            lane.held = {now.record, now.mute, now.undo, now.clear};
            // There is nothing to clear or take back in an empty lane, so nothing changes.
            if (lane.state == State::empty) {
                lane.pending.clear = lane.pending.undo = false;
                // Until the first take closes there is no cycle for another lane to record against.
                if (base_ == 0 && anyRecording()) lane.pending.record = false;
            }
            if ((lane.pending.record || lane.pending.undo || lane.pending.clear) && claim(lane)) {
                if (lane.pending.clear) clear(lane);
                else {
                    if (lane.pending.undo) undo(lane);
                    if (lane.pending.record) record(lane, s);
                }
                lane.pending = {};
                lane.guard.store(writing);
            }
        }
    }
    bool anyRecording() const noexcept {
        for (const auto& lane : lane_) if (lane.state == State::recording) return true;
        return false;
    }
    void record(Lane& lane, const Settings& s) noexcept {
        if (isStopped) restart();
        switch (lane.state) {
        case State::empty:
            if (base_ == 0) {
                lane.origin = 0;
            } else {
                const std::int64_t cycle = base_, phase = clock % cycle;
                lane.origin = clock - phase + (phase > cycle - grace() ? cycle : 0);
            }
            ++lane.generation; ++lane.pass;
            lane.taken = lane.target = 0;
            lane.inGain = 0.0f;
            lane.muted = false;
            lane.state = State::recording;
            break;
        case State::recording: closeRecording(lane, s); break;
        case State::playing:
            ++lane.pass;
            lane.muted = false;
            lane.state = State::overdubbing;
            break;
        case State::overdubbing: lane.state = State::playing; break;
        }
    }
    void undo(Lane& lane) noexcept {
        if (lane.state != State::playing && lane.state != State::overdubbing) return;
        lane.state = State::playing;
        lane.inGain = 0.0f;
        for (std::size_t i = 0; i < lane.side.size(); ++i)
            if (lane.touched[i] == lane.pass) lane.side[i] ^= 1;
    }
    void clear(Lane& lane) noexcept {
        forget(lane);
        ++lane.generation; ++lane.pass;
        for (const auto& other : lane_) if (other.state != State::empty) return;
        base_ = 0; clock = 0; isStopped = false;
    }

    std::array<Lane, lanes> lane_;
    double rate{44100.0};
    int maxFrames{}, fadeFrames{1}, tail{};
    std::int64_t clock{};
    std::atomic<int> base_{0};
    std::atomic<bool> isStopped{false};
    std::atomic<std::uint32_t> edits_{0};
    bool stopHeld{false};
};

}  // namespace alien::dsp
