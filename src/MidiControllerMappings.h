#pragma once

#include <array>
#include <atomic>
#include <cstddef>
#include <cstdint>
#include <vector>
#include "ControllerMapping.h"

namespace alien {

// The audio thread's view of the project's controller mappings (P0 WS-3): which channel/CC pairs are mapped, and
// MIDI learn. The message thread publishes the mapped set and starts learning; the audio thread only reads and
// flips atomics, and hands each move of a mapped control to the message thread through MidiControllerEventQueue.
// What a control is bound to lives in the document (controller_map), never here.
class MidiControllerMappings {
public:
    static_assert(std::atomic<bool>::is_always_lock_free && std::atomic<int>::is_always_lock_free,
        "MIDI learn state must remain lock-free on the audio thread");
    // The Session view's first targets, kept for its chooser: scenes 1 to 4 and Stop all.
    static constexpr int sceneCount = 4;

    // Message thread: the set of mapped controls, from the document's table.
    void publish(const std::vector<controller_map::Mapping>& table) noexcept {
        std::array<bool, controller_map::codeCount> next{};
        for (const auto& m : table) if (controller_map::validControl(m.channel, m.controller)) next[static_cast<std::size_t>(m.code())] = true;
        for (std::size_t c = 0; c < next.size(); ++c) mapped[c].store(next[c], std::memory_order_release);
    }
    bool isMapped(int channel, int controller) const noexcept {
        return controller_map::validControl(channel, controller) && mapped[static_cast<std::size_t>(channel * 128 + controller)].load(std::memory_order_acquire);
    }

    // The next CC that arrives is learned instead of played; the message thread takes it and binds it.
    void beginLearn() noexcept { learnedCode.store(-1, std::memory_order_release); learning.store(true, std::memory_order_release); }
    void cancelLearn() noexcept { learning.store(false, std::memory_order_release); }
    bool isLearning() const noexcept { return learning.load(std::memory_order_acquire); }
    // The learned control (channel * 128 + CC), once, or -1.
    int takeLearned() noexcept { return learnedCode.exchange(-1, std::memory_order_acq_rel); }

    // Audio thread. True when the move should reach the message thread: the control is mapped and is not being
    // learned. While learning, the first CC is taken as the learned control and goes nowhere.
    bool processCC(int channel, int controller, int value) noexcept {
        if (!controller_map::validControl(channel, controller) || value < 0 || value > 127) return false;
        bool expected = true;
        if (learning.load(std::memory_order_acquire)
            && learning.compare_exchange_strong(expected, false, std::memory_order_acq_rel, std::memory_order_relaxed)) {
            learnedCode.store(channel * 128 + controller, std::memory_order_release);
            return false;
        }
        return mapped[static_cast<std::size_t>(channel * 128 + controller)].load(std::memory_order_acquire);
    }

private:
    std::array<std::atomic<bool>, controller_map::codeCount> mapped{};
    std::atomic<bool> learning{false};
    std::atomic<int> learnedCode{-1};
};

// A mapped control's move, from the audio thread to the message thread. `code` -1 is a reset: the MIDI device went
// away or was reset, so every held button counts as released.
struct MidiControllerEvent { std::int16_t code{-1}; std::int16_t value{}; };

class MidiControllerEventQueue {
public:
    static constexpr std::size_t capacity = 512;
    static_assert(std::atomic<std::size_t>::is_always_lock_free,
        "MIDI controller queue indices must remain lock-free on the audio thread");

    // Audio thread. A full queue drops the move; the next one of a fader carries its value again.
    bool push(MidiControllerEvent event) noexcept {
        const auto w = write.load(std::memory_order_relaxed);
        const auto next = (w + 1) % entries.size();
        if (next == read.load(std::memory_order_acquire)) return false;
        entries[w] = event;
        write.store(next, std::memory_order_release);
        return true;
    }
    bool pop(MidiControllerEvent& event) noexcept {
        const auto r = read.load(std::memory_order_relaxed);
        if (r == write.load(std::memory_order_acquire)) return false;
        event = entries[r];
        read.store((r + 1) % entries.size(), std::memory_order_release);
        return true;
    }

private:
    // One slot stays empty to distinguish full from empty.
    std::array<MidiControllerEvent, capacity> entries{};
    std::atomic<std::size_t> read{}, write{};
};

} // namespace alien
