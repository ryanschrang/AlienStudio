#pragma once
#include <algorithm>
#include <chrono>
#include <cstdint>

namespace alien {

// How long one audio callback may wait for plugins that run in another process, shared by all of them.
struct CallbackDeadline {
    static std::int64_t nowMicros() noexcept { return 0; }
    static std::int64_t durationMicros(int, double) noexcept { return 0; }
    void begin(int, double) noexcept {}
    void begin(int, double, std::int64_t) noexcept {}
    bool running() const noexcept { return false; }
    std::int64_t period() const noexcept { return 0; }
    std::int64_t remaining(std::int64_t) const noexcept { return 0; }
    bool takeBlame() noexcept { return false; }
};
struct LatenessMeter {
    bool late(std::int64_t) noexcept { return false; }
    void onTime(std::int64_t) noexcept {}
    void reset() noexcept {}
};
struct CallbackDeadlineUser {
    virtual ~CallbackDeadlineUser() = default;
    virtual void bindCallbackDeadline(CallbackDeadline*) noexcept = 0;
};

}  // namespace alien
