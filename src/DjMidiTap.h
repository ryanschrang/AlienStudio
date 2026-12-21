#pragma once
// DJ-06: takes mapped pads and knobs out of the studio's MIDI stream while the DJ window is open. The audio
// thread asks before it handles an event; the DJ window reads what was taken. No allocation, lock or log.
#include "DjControlMap.h"
#include <array>
#include <atomic>
#include <cstdint>

namespace alien::dj {

class MidiTap {
public:
    struct Event {
        bool note{};
        int channel{}, number{}, value{};   // value 0 is a pad let go
        bool learned{}, reset{};
    };

    // Message thread.
    void publish(const controls::Map& map) noexcept {
        std::array<bool, codes> next{};
        for (const auto& b : map.all()) {
            if (b.source.number < 0 || b.source.number > 127) continue;
            for (int channel = 0; channel < 16; ++channel)
                if (b.source.channel < 0 || b.source.channel == channel)
                    next[code(b.source.note, channel, b.source.number)] = true;
        }
        for (std::size_t c = 0; c < codes; ++c) mapped[c].store(next[c], std::memory_order_release);
    }
    void setOpen(bool on) noexcept {
        if (on) { Event stale; while (pop(stale)) {} }
        else learning.store(false, std::memory_order_release);
        open.store(on, std::memory_order_release);
    }
    // Any thread: whether a pad hit would be taken. The studio's Pad Bank asks before it acts on one.
    bool wants(int channel, int note) const noexcept {
        return channel >= 0 && channel <= 15 && note >= 0 && note <= 127 && open.load(std::memory_order_acquire)
            && (learning.load(std::memory_order_acquire) || mapped[code(true, channel, note)].load(std::memory_order_acquire));
    }
    void beginLearn() noexcept { learning.store(true, std::memory_order_release); }
    void cancelLearn() noexcept { learning.store(false, std::memory_order_release); }
    bool pop(Event& event) noexcept {
        const auto r = read.load(std::memory_order_relaxed);
        if (r == write.load(std::memory_order_acquire)) return false;
        event = ring[r];
        read.store((r + 1) % ring.size(), std::memory_order_release);
        return true;
    }

    // Audio thread. True when the event is the DJ window's and the studio must ignore it.
    bool takeNote(int channel, int note, bool on) noexcept {
        if (channel < 0 || channel > 15 || note < 0 || note > 127) return false;
        auto& down = held[static_cast<std::size_t>(channel * 128 + note)];
        const bool isOpen = open.load(std::memory_order_acquire);
        if (!on) {
            if (!down) return false;
            down = false;
            if (isOpen) push({true, channel, note, 0});
            return true;
        }
        if (!isOpen) return false;
        const bool learned = learn(true, channel, note);
        if (!learned && !mapped[code(true, channel, note)].load(std::memory_order_acquire)) return false;
        down = true;
        push({true, channel, note, 127, learned});
        return true;
    }
    bool takeControl(int channel, int controller, int value) noexcept {
        if (channel < 0 || channel > 15 || controller < 0 || controller > 127 || !open.load(std::memory_order_acquire)) return false;
        const bool learned = learn(false, channel, controller);
        if (!learned && !mapped[code(false, channel, controller)].load(std::memory_order_acquire)) return false;
        push({false, channel, controller, value, learned});
        return true;
    }
    // The input was reset (panic or overflow): pads held now will not report a release.
    void reset() noexcept {
        held.fill(false);
        if (open.load(std::memory_order_acquire)) push({false, 0, 0, 0, false, true});
    }

private:
    static constexpr std::size_t codes = 2 * 16 * 128;
    static std::size_t code(bool note, int channel, int number) noexcept {
        return static_cast<std::size_t>((note ? 16 * 128 : 0) + channel * 128 + number);
    }
    bool learn(bool note, int channel, int number) noexcept {
        bool wanted = true;
        if (!learning.compare_exchange_strong(wanted, false)) return false;
        mapped[code(note, channel, number)].store(true, std::memory_order_release);   // taken from now on
        return true;
    }
    void push(const Event& event) noexcept {   // a full ring drops the event
        const auto w = write.load(std::memory_order_relaxed);
        const auto next = (w + 1) % ring.size();
        if (next == read.load(std::memory_order_acquire)) return;
        ring[w] = event;
        write.store(next, std::memory_order_release);
    }

    static_assert(std::atomic<bool>::is_always_lock_free && std::atomic<std::size_t>::is_always_lock_free);
    std::array<std::atomic<bool>, codes> mapped{};
    std::atomic<bool> open{false}, learning{false};
    std::array<bool, 16 * 128> held{};   // audio thread
    std::array<Event, 256> ring{};
    std::atomic<std::size_t> read{}, write{};
};

// One per input port (its MIDI thread): a release follows the route its press took.
struct PadClaim {
    bool claim(const MidiTap* tap, int channel, int note, bool on) noexcept {
        if (channel < 0 || channel > 15 || note < 0 || note > 127) return false;
        auto& held = down[static_cast<std::size_t>(channel * 128 + note)];
        if (on) held = tap != nullptr && tap->wants(channel, note);
        const bool mine = held;
        if (!on) held = false;
        return mine;
    }
    std::array<bool, 16 * 128> down{};
};

}  // namespace alien::dj
