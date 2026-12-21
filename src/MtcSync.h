#pragma once

#include "ExternalSyncEngine.h"
#include <array>
#include <cmath>
#include <optional>
#include <span>

namespace alien {

// MIDI 1.0 detailed specification, MIDI Time Code (Doc 4.2).
class MtcSync {
public:
    static constexpr double timeoutMs = 250.0;
    void reset() noexcept { *this = {}; }

    template<class Emit>
    void poll(double now, std::uint64_t generation, Emit&& emit) {
        if (owner == 0 || now - lastPosition < timeoutMs) return;
        if (rolling) emit(SyncCommand{generation, SyncSource::mtc, SyncAction::stop, 0, 0, 0, now});
        reset();
    }

    template<class Emit>
    void process(std::span<const std::uint8_t> bytes, double timestamp, std::uint64_t token,
                 std::uint64_t generation, Emit&& emit) {
        if (token == 0 || !std::isfinite(timestamp) || (owner != 0 && timestamp < lastPosition)) return;
        const bool quarter = bytes.size() == 2 && bytes[0] == 0xf1 && bytes[1] <= 127;
        const auto full = fullFrame(bytes);
        if (!quarter && !full) return;
        poll(timestamp, generation, emit);
        if (owner != 0 && owner != token) return;

        if (full) {
            nextPart = -1;
            owner = token;
            publish(*full, 0, timestamp, generation, emit);
            return;
        }

        const int part = bytes[1] >> 4;
        if (part != nextPart) {
            nextPart = -1;
            if (part != 0 && part != 7) return;
            direction = part == 0 ? 1 : -1;
        }
        if (owner == 0) {
            owner = token;
            lastPosition = timestamp;
        }
        pieces[static_cast<std::size_t>(part)] = bytes[1] & 15;
        const bool complete = part == (direction > 0 ? 7 : 0);
        nextPart = complete ? -1 : part + direction;
        if (!complete) return;

        const auto pair = [this](int low) {
            return pieces[static_cast<std::size_t>(low)] | (pieces[static_cast<std::size_t>(low + 1)] << 4);
        };
        if (const auto time = decode(pair(6), pair(4), pair(2), pair(0)))
            publish(*time, direction, timestamp, generation, emit);
    }

private:
    struct FrameTime { int frames{}, dayFrames{}; double secondsPerFrame{}; };
    static std::optional<FrameTime> decode(int hourAndRate, int minute, int second, int frame) noexcept {
        const int hour = hourAndRate & 31;
        const int rate = hourAndRate >> 5;
        constexpr std::array nominalFps{24, 25, 30, 30};
        if (rate > 3 || hour >= 24 || minute >= 60 || second >= 60 || frame >= nominalFps[static_cast<std::size_t>(rate)])
            return {};
        const bool drop = rate == 2;
        // Drop-frame numbers skip labels 00 and 01 at the start of every minute except each tenth.
        if (drop && minute % 10 != 0 && second == 0 && frame < 2) return {};
        const int fps = nominalFps[static_cast<std::size_t>(rate)];
        const int minutes = hour * 60 + minute;
        const int omitted = drop ? 2 * (minutes - minutes / 10) : 0;
        return FrameTime{(minutes * 60 + second) * fps + frame - omitted, 24 * 3600 * fps - (drop ? 2592 : 0),
                         drop ? 1001.0 / 30000.0 : 1.0 / fps};
    }

    static std::optional<FrameTime> fullFrame(std::span<const std::uint8_t> bytes) noexcept {
        if (bytes.size() != 10 || bytes[0] != 0xf0 || bytes[1] != 0x7f || bytes[2] > 127
            || bytes[3] != 1 || bytes[4] != 1 || bytes[9] != 0xf7) return {};
        return decode(bytes[5], bytes[6], bytes[7], bytes[8]);
    }

    template<class Emit>
    void publish(FrameTime time, int movement, double timestamp, std::uint64_t generation, Emit& emit) {
        lastPosition = timestamp;
        rolling = movement > 0;
        // The eight quarter-frame parts describe a time two frames behind a forward
        // stream, or two ahead of a reverse stream. Full Frames are immediate locates.
        const int current = (time.frames + 2 * movement + time.dayFrames) % time.dayFrames;
        emit(SyncCommand{generation, SyncSource::mtc, SyncAction::setTimecode, current * time.secondsPerFrame,
                         0, rolling ? timecodeRolling : 0u, timestamp});
    }

    std::array<std::uint8_t, 8> pieces{};
    std::uint64_t owner{};
    double lastPosition{};
    int nextPart{-1}, direction{};
    bool rolling{};
};

// PARITY-19: MIDI Time Code output at 30 frames a second (non-drop). Give it the transport's position in seconds
// for every sample while it plays: a Full Frame on starting and after a jump, then quarter frames. Bounded and
// allocation-free, so it runs on the audio thread.
class MtcOutputScheduler {
public:
    static constexpr int framesPerSecond = 30, quartersPerSecond = framesPerSecond * 4;

    void stop() noexcept { running = false; }

    // One Full Frame: where the transport now stands, without running.
    template<class Send>
    void locate(double seconds, Send&& send) noexcept {
        if (!std::isfinite(seconds) || seconds < 0.0) return;
        const auto t = fields(static_cast<std::int64_t>(std::floor(seconds * framesPerSecond + 1.0e-6)));
        const std::array<std::uint8_t, 10> full{0xf0, 0x7f, 0x7f, 1, 1, t[3], t[2], t[1], t[0], 0xf7};
        send(full.data(), full.size());
    }

    // send(bytes, size): a 2-byte quarter frame or a 10-byte Full Frame.
    template<class Send>
    void process(double seconds, Send&& send) noexcept {
        if (!std::isfinite(seconds) || seconds < 0.0) return;
        const double quarter = seconds * quartersPerSecond;
        if (!running || seconds < last || seconds - last > 0.05) {
            running = true;
            locate(seconds, send);
            next = (static_cast<std::int64_t>(std::ceil(quarter - 1.0e-6)) + 7) / 8 * 8;   // part 0 starts a cycle
        }
        last = seconds;
        for (int sent = 0; sent < 4 && quarter + 1.0e-6 >= static_cast<double>(next); ++sent, ++next) {
            const int part = static_cast<int>(next % 8);
            const auto t = fields((next - part) / 4);   // all eight parts carry the frame the cycle started on
            const int value = (t[static_cast<std::size_t>(part / 2)] >> (part % 2 * 4)) & 15;
            const std::array<std::uint8_t, 2> bytes{0xf1, static_cast<std::uint8_t>((part << 4) | value)};
            send(bytes.data(), bytes.size());
        }
    }

private:
    // frames, seconds, minutes, hours with the rate code for 30 non-drop.
    static std::array<std::uint8_t, 4> fields(std::int64_t frame) noexcept {
        const auto day = frame % (std::int64_t{24} * 3600 * framesPerSecond);
        const auto second = day / framesPerSecond;
        return {static_cast<std::uint8_t>(day % framesPerSecond), static_cast<std::uint8_t>(second % 60),
                static_cast<std::uint8_t>(second / 60 % 60), static_cast<std::uint8_t>(second / 3600 | (3 << 5))};
    }

    std::int64_t next{};
    double last{};
    bool running{};
};

} // namespace alien
