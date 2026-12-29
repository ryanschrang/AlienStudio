#pragma once
#include <array>
#include <atomic>

// Single GUI producer / audio consumer. Overflow requests a panic instead of losing note-offs.
static_assert(std::atomic<bool>::is_always_lock_free);
static_assert(std::atomic<int>::is_always_lock_free);
static_assert(std::atomic<std::size_t>::is_always_lock_free);
// Only the queues of live playing carry a time: the engine holds many of the others, and each slot would grow them.
struct PlainNoteEvent { int note; float velocity; };
struct TimedNoteEvent { int note; float velocity; double arrivalMs{}; };

template<class EventType>
class BasicNoteQueue {
public:
    using Event = EventType;
    // arrivalMs is when the key was struck, on juce::Time::getMillisecondCounterHiRes; 0 when not known. A queue
    // without times ignores it.
    void push(int note, float velocity, [[maybe_unused]] double arrivalMs = 0.0) noexcept {
        const auto w = write.load(std::memory_order_relaxed);
        const auto next = (w + 1) % events.size();
        if (next == read.load(std::memory_order_acquire)) { panic.store(true); return; }
        if constexpr (requires(Event e) { e.arrivalMs; }) events[w] = {note, velocity, arrivalMs};
        else events[w] = {note, velocity};
        write.store(next, std::memory_order_release);
    }
    bool pop(Event& event) noexcept {
        const auto r = read.load(std::memory_order_relaxed);
        if (r == write.load(std::memory_order_acquire)) return false;
        event = events[r]; read.store((r + 1) % events.size(), std::memory_order_release); return true;
    }
    std::atomic<bool> panic{false};
private:
    std::array<Event, 256> events{};
    std::atomic<std::size_t> read{0}, write{0};
};

using NoteQueue = BasicNoteQueue<PlainNoteEvent>;
using TimedNoteQueue = BasicNoteQueue<TimedNoteEvent>;
