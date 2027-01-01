#pragma once

#include <algorithm>
#include <array>
#include <atomic>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <new>

namespace alien {

// Single audio-thread producer to single device-worker consumer. Device changes
// advance the session; transport panics and overflow advance the epoch. Neither
// operation makes the producer wait or touch a device handle.
class MidiOutputPipe {
public:
    static constexpr std::size_t capacity = 4096;
    static constexpr std::size_t maxMessageBytes = 16;
    using Token = std::uint64_t;

    struct Event {
        Token session{};
        std::uint64_t epoch{};
        std::uint64_t block{};
        double timestampMs{};
        std::array<std::uint8_t, maxMessageBytes> bytes{};
        std::uint8_t size{};
    };

    Token beginSession() noexcept {
        const auto token = session_.fetch_add(1, std::memory_order_acq_rel) + 1;
        reset();
        return token;
    }
    Token session() const noexcept { return session_.load(std::memory_order_acquire); }

    // Message thread only. The first enable reserves the queue (LIVE-04: 512 track slots must not each
    // hold one); the release in the exchange publishes it to the audio thread, which pushes only when enabled.
    void setEnabled(bool enabled) noexcept {
        if (enabled && events_ == nullptr) events_.reset(new (std::nothrow) Event[capacity]);
        if (enabled && events_ == nullptr) return;
        if (enabled_.exchange(enabled, std::memory_order_acq_rel) != enabled) beginSession();
    }
    bool enabled() const noexcept { return enabled_.load(std::memory_order_acquire); }

    void beginBlock(double sampleRate, double blockStartMs) noexcept {
        currentBlock_ = ++nextBlock_;
        currentRate_ = sampleRate;
        currentStartMs_ = blockStartMs;
        currentSession_ = session();
    }
    void endBlock() noexcept { completedBlock_.store(currentBlock_, std::memory_order_release); }

    bool push(std::uint8_t status, std::uint8_t data1, std::uint8_t data2,
              int sampleOffset = 0, double offsetMs = 0.0) noexcept {
        const auto kind = status & 0xf0;
        if (status < 0x80 || status > 0xef || data1 > 127 || data2 > 127
            || (kind != 0x80 && kind != 0x90 && kind != 0xa0 && kind != 0xb0
                && kind != 0xc0 && kind != 0xd0 && kind != 0xe0))
            return false;
        const std::array<std::uint8_t, 3> bytes{status, data1, data2};
        const auto size = static_cast<std::uint8_t>(kind == 0xc0 || kind == 0xd0 ? 2 : 3);
        return pushRaw(bytes.data(), size, sampleOffset, offsetMs);
    }

    bool pushRealtime(std::uint8_t status, int sampleOffset = 0, double offsetMs = 0.0) noexcept {
        if (status != 0xf8 && status != 0xfa && status != 0xfb && status != 0xfc) return false;
        return pushRaw(&status, 1, sampleOffset, offsetMs);
    }

    // Only MTC quarter-frame and full-frame locate System Exclusive are allowed
    // here. Other variable-length system messages need their own bounded policy.
    bool pushMtc(const std::uint8_t* bytes, std::size_t size, int sampleOffset = 0,
                 double offsetMs = 0.0) noexcept {
        if (bytes == nullptr) return false;
        if (size == 2) {
            if (bytes[0] != 0xf1 || bytes[1] > 0x7f) return false;
        } else if (size == 10) {
            if (bytes[0] != 0xf0 || bytes[1] != 0x7f || bytes[3] != 0x01
                || bytes[4] != 0x01 || bytes[9] != 0xf7
                || bytes[2] > 0x7f || bytes[5] > 0x7f || bytes[6] > 0x7f
                || bytes[7] > 0x7f || bytes[8] > 0x7f)
                return false;
        } else return false;
        return pushRaw(bytes, size, sampleOffset, offsetMs);
    }

    bool popCompleted(Event& event) noexcept {
        for (;;) {
            const auto r = read_.load(std::memory_order_relaxed);
            if (r == write_.load(std::memory_order_acquire)) return false;
            const auto candidate = events_[r];
            if (candidate.block > completedBlock_.load(std::memory_order_acquire)) return false;
            read_.store((r + 1) % capacity, std::memory_order_release);
            if (candidate.session == session() && candidate.epoch == epoch()) {
                event = candidate;
                return true;
            }
        }
    }

    void reset() noexcept { epoch_.fetch_add(1, std::memory_order_acq_rel); }
    std::uint64_t epoch() const noexcept { return epoch_.load(std::memory_order_acquire); }
    std::uint64_t overflowCount() const noexcept { return overflows_.load(std::memory_order_relaxed); }

private:
    bool pushRaw(const std::uint8_t* bytes, std::size_t size, int sampleOffset, double offsetMs) noexcept {
        if (!enabled() || currentSession_ == 0 || bytes == nullptr || size == 0 || size > maxMessageBytes
            || sampleOffset < 0 || !std::isfinite(currentRate_) || currentRate_ <= 0.0
            || !std::isfinite(currentStartMs_) || !std::isfinite(offsetMs)) return false;
        const auto timestamp = currentStartMs_ + (static_cast<double>(sampleOffset) * 1000.0 / currentRate_) + offsetMs;
        if (!std::isfinite(timestamp)) return false;
        const auto w = write_.load(std::memory_order_relaxed);
        const auto next = (w + 1) % capacity;
        if (next == read_.load(std::memory_order_acquire)) {
            overflows_.fetch_add(1, std::memory_order_relaxed);
            reset();
            return false;
        }
        // A panic may happen earlier in this same audio block (for example,
        // when transport starts). Tag each later event with the new epoch so
        // it can play, while events queued before that reset remain stale.
        Event event{currentSession_, epoch(), currentBlock_, timestamp, {}, static_cast<std::uint8_t>(size)};
        std::copy_n(bytes, size, event.bytes.begin());
        events_[w] = event;
        write_.store(next, std::memory_order_release);
        return true;
    }

    // Keep the sizeable fixed-capacity queue off the stack. Allocation happens
    // when a pipe is first enabled, never in the audio callback.
    std::unique_ptr<Event[]> events_;
    std::atomic<std::size_t> read_{}, write_{};
    std::atomic<Token> session_{};
    std::atomic<std::uint64_t> epoch_{1}, completedBlock_{}, overflows_{};
    std::atomic<bool> enabled_{};
    // Audio callback owned fields, including the block's session snapshot.
    Token currentSession_{};
    std::uint64_t currentBlock_{}, nextBlock_{};
    double currentStartMs_{}, currentRate_{};
};

static_assert(std::atomic<std::size_t>::is_always_lock_free);
static_assert(std::atomic<std::uint64_t>::is_always_lock_free);

} // namespace alien
