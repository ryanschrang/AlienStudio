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

    // The next CC or note-on that arrives is learned instead of played; the message thread takes it and binds it.
    void beginLearn() noexcept { learnedCode.store(-1, std::memory_order_release); learning.store(true, std::memory_order_release); }
    void cancelLearn() noexcept { learning.store(false, std::memory_order_release); }
    bool isLearning() const noexcept { return learning.load(std::memory_order_acquire); }
    // The learned control's code (controller_map::Mapping::code: a CC's or a note's), once, or -1.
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

    // Audio thread: what to do with a note-on or note-off from the input pipe. `consumed` means the note is taken and
    // must not play. `code` is the control to deliver (a press of 127 on a note-on, 0 on its note-off) or -1 for none
    // (learning). A note-off is taken exactly when its note-on was, so no note is left held or cut short, even if the
    // mapping changed in between.
    // `releaseCode` is a control whose press is still held (its note was hit again after its mapping went): release it first.
    struct NoteOutcome { bool consumed{}; int code{-1}; int releaseCode{-1}; };
    NoteOutcome processNote(int channel, int note, bool on) noexcept {
        if (channel < 0 || channel > 15 || note < 0 || note > 127) return {};
        const auto index = static_cast<std::size_t>(channel * 128 + note);
        const int code = controller_map::noteCodeBase + channel * 128 + note;
        if (!on) {
            const auto taken = heldNotes[index];
            heldNotes[index] = 0;
            return taken == deliver ? NoteOutcome{true, code} : taken == silent ? NoteOutcome{true, -1} : NoteOutcome{};
        }
        bool expected = true;
        if (learning.load(std::memory_order_acquire)
            && learning.compare_exchange_strong(expected, false, std::memory_order_acq_rel, std::memory_order_relaxed)) {
            learnedCode.store(code, std::memory_order_release);
            heldNotes[index] = silent;
            return {true, -1};
        }
        if (mapped[static_cast<std::size_t>(code)].load(std::memory_order_acquire)) {
            heldNotes[index] = deliver;
            return {true, code};
        }
        const bool owed = heldNotes[index] == deliver;
        heldNotes[index] = 0;
        return owed ? NoteOutcome{false, -1, code} : NoteOutcome{};
    }
    // Audio thread: the input was reset (device change, panic): the synth lets go of every note, so forget taken ones.
    void releaseHeldNotes() noexcept { heldNotes.fill(0); }

private:
    static constexpr std::uint8_t deliver = 1, silent = 2;   // a taken note-on: with its control delivered, or only taken (learn)
    std::array<std::uint8_t, 16 * 128> heldNotes{};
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
