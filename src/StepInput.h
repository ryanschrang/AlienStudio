#pragma once
// Step recording: which keys make up the chord being played, and the notes a MIDI input passes to it.
#include <algorithm>
#include <array>
#include <atomic>
#include <cstddef>
#include <mutex>
#include <utility>
#include <vector>

namespace alien::step {

struct Note { int pitch{}; float velocity{}; };   // velocity 0 releases the key

// Collects the keys held together; the chord is complete when the last of them is released.
class Chord {
public:
    void press(int pitch, float velocity) {
        if (pitch < 0 || pitch > 127 || velocity <= 0.0f) return;
        held[static_cast<std::size_t>(pitch)] = true;
        const auto same = std::find_if(notes.begin(), notes.end(), [pitch](const Note& n) { return n.pitch == pitch; });
        if (same == notes.end()) notes.push_back({pitch, velocity});
    }
    // The finished chord when this release leaves no key held, else nothing.
    std::vector<Note> release(int pitch) {
        if (pitch < 0 || pitch > 127 || !held[static_cast<std::size_t>(pitch)]) return {};
        held[static_cast<std::size_t>(pitch)] = false;
        if (std::find(held.begin(), held.end(), true) != held.end()) return {};
        return std::exchange(notes, {});
    }
    void clear() { held.fill(false); notes.clear(); }

private:
    std::array<bool, 128> held{};
    std::vector<Note> notes;
};

// MIDI input threads offer notes, the message thread takes them. Nothing is kept unless armed.
class Queue {
public:
    static constexpr std::size_t capacity = 256;
    void setArmed(bool shouldArm) {
        const std::lock_guard lock(mutex);
        armed.store(shouldArm);
        waiting.clear();
    }
    void offer(int pitch, float velocity) {
        if (!armed.load()) return;
        const std::lock_guard lock(mutex);
        if (waiting.size() < capacity) waiting.push_back({pitch, velocity});
    }
    std::vector<Note> take() {
        const std::lock_guard lock(mutex);
        return std::exchange(waiting, {});
    }

private:
    std::atomic<bool> armed{false};
    std::mutex mutex;
    std::vector<Note> waiting;
};

} // namespace alien::step
