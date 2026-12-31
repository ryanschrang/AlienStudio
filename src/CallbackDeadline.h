#pragma once
// One wait for every plugin that runs in another process (PLUG-01). The engine starts the deadline at the top of
// each device callback; each sandboxed plugin then waits only for what is left of it, so any number of stalled
// workers together cost at most sharePercent of the callback.
#include <algorithm>
#include <chrono>
#include <cstdint>

namespace alien {

// Audio thread only.
struct CallbackDeadline {
    static constexpr std::int64_t sharePercent = 75;   // the rest is for the engine: 8 of the 10.7 ms of 512 frames at 48 kHz

    static std::int64_t nowMicros() noexcept {   // the clock HostPort::exchange waits by
        using namespace std::chrono;
        return duration_cast<microseconds>(steady_clock::now().time_since_epoch()).count();
    }
    static std::int64_t durationMicros(int samples, double rate) noexcept {
        return static_cast<std::int64_t>(std::max(samples, 0) * 1.0e6 / (rate > 0.0 ? rate : 44100.0));
    }
    void begin(int samples, double rate) noexcept { begin(samples, rate, nowMicros()); }
    void begin(int samples, double rate, std::int64_t now) noexcept {
        length = durationMicros(samples, rate);
        endsAt = now + length * sharePercent / 100;
        started = true; blamed = false;
    }
    bool running() const noexcept { return started; }   // false in a runtime no device callback drives
    std::int64_t period() const noexcept { return length; }
    std::int64_t remaining(std::int64_t now) const noexcept { return std::max<std::int64_t>(0, endsAt - now); }
    // Whoever is late first may have used up the time of those after it, so only the first is to blame.
    bool takeBlame() noexcept { const bool first = !blamed; blamed = true; return first; }

private:
    std::int64_t length{0}, endsAt{0};
    bool started{false}, blamed{false};
};

// When late blocks are too many: lateness adds up in audio time and four times as much punctual audio works it off,
// so an occasional miss never counts for much and being late more than a fifth of the time ends in a bypass.
struct LatenessMeter {
    static constexpr std::int64_t limitMicros = 500'000;

    bool late(std::int64_t micros) noexcept { owed += micros; return owed >= limitMicros; }
    void onTime(std::int64_t micros) noexcept { owed = std::max<std::int64_t>(0, owed - micros / 4); }
    void reset() noexcept { owed = 0; }

private:
    std::int64_t owed{0};
};

// A hosted processor that waits for another process on the audio thread.
struct CallbackDeadlineUser {
    virtual ~CallbackDeadlineUser() = default;
    virtual void bindCallbackDeadline(CallbackDeadline*) noexcept = 0;
};

}  // namespace alien
