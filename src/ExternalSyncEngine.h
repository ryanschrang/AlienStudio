#pragma once

#include <array>
#include <atomic>
#include <cmath>
#include <cstddef>
#include <cstdint>

namespace alien {

enum class SyncSource : std::uint8_t {
    internal, midiClock, abletonLink, mtc, osc
};

enum class SyncAction : std::uint8_t {
    start, stop, continuePlayback, setTempo, setPosition, setBeatPhase, setTimecode
};

inline constexpr std::uint32_t timecodeRolling = 1u;

struct SyncCommand {
    std::uint64_t generation{};
    SyncSource source{SyncSource::internal};
    SyncAction action{SyncAction::stop};
    double position{};
    double tempo{};
    std::uint32_t flags{};
    double timestamp{};
};

// One sync-service producer and one audio-callback consumer. The payload is
// fixed-size, and publishing/consuming never allocates or waits. Changing the
// source generation invalidates queued commands from the previous source.
template <std::size_t Capacity = 256>
class ExternalSyncMailbox {
    static_assert(Capacity >= 2);
public:
    std::uint64_t advanceGeneration() noexcept {
        return generation_.fetch_add(1, std::memory_order_acq_rel) + 1;
    }

    std::uint64_t generation() const noexcept {
        return generation_.load(std::memory_order_acquire);
    }

    bool publish(const SyncCommand& command) noexcept {
        if (command.generation == 0 || command.generation != generation()
            || !validSource(command.source) || !validAction(command.action)
            || !std::isfinite(command.position) || !std::isfinite(command.tempo)
            || !std::isfinite(command.timestamp) || command.position < 0.0
            || command.tempo < 0.0)
            return false;

        const auto write = write_.load(std::memory_order_relaxed);
        const auto next = (write + 1) % Capacity;
        if (next == read_.load(std::memory_order_acquire)) {
            overflows_.fetch_add(1, std::memory_order_relaxed);
            return false;
        }
        commands_[write] = command;
        write_.store(next, std::memory_order_release);
        return true;
    }

    bool consume(SyncCommand& command) noexcept {
        for (;;) {
            const auto read = read_.load(std::memory_order_relaxed);
            if (read == write_.load(std::memory_order_acquire))
                return false;
            const auto candidate = commands_[read];
            read_.store((read + 1) % Capacity, std::memory_order_release);
            if (candidate.generation == generation()) {
                command = candidate;
                return true;
            }
        }
    }

    std::uint64_t overflowCount() const noexcept {
        return overflows_.load(std::memory_order_relaxed);
    }

private:
    static constexpr bool validSource(SyncSource source) noexcept {
        return source >= SyncSource::internal && source <= SyncSource::osc;
    }

    static constexpr bool validAction(SyncAction action) noexcept {
        return action >= SyncAction::start && action <= SyncAction::setTimecode;
    }

    std::array<SyncCommand, Capacity> commands_{};
    std::atomic<std::size_t> read_{}, write_{};
    std::atomic<std::uint64_t> generation_{1}, overflows_{};
};

static_assert(std::atomic<std::size_t>::is_always_lock_free);
static_assert(std::atomic<std::uint64_t>::is_always_lock_free);

} // namespace alien
