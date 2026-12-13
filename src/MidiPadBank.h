#pragma once
#include <array>
#include <atomic>
#include <cstddef>

namespace alien {

// Message thread configures the bank. The input callback only reads or posts atomics.
class MidiPadBank {
public:
    static constexpr int size = 8;
    static constexpr int noteCount = 16 * 128;
    enum class Mode { off, drums, clips };
    enum Result { unused = -3, consume = -2, forward = -1 };
    enum class Layout { apcMiniMk2, mpd218, launchpad };
    static constexpr std::array<int, size> keys(Layout layout) noexcept {
        switch (layout) {
            case Layout::apcMiniMk2: return {56, 57, 58, 59, 48, 49, 50, 51};
            case Layout::mpd218: {
                std::array<int, size> result{};
                for (int pad = 0; pad < size; ++pad) result[pad] = 9 * 128 + 36 + pad;
                return result;
            }
            case Layout::launchpad: return {81, 82, 83, 84, 71, 72, 73, 74};
        }
        return {};
    }

    MidiPadBank() { for (auto& binding : bindings) binding.store(-1, std::memory_order_relaxed); }

    void setMode(Mode value) noexcept {
        mode.store(value, std::memory_order_release);
        pendingClip.store(-1, std::memory_order_release);
    }
    Mode getMode() const noexcept { return mode.load(std::memory_order_acquire); }

    void applyLayout(Layout layout) noexcept {
        cancelLearn();
        const auto preset = keys(layout);
        for (int pad = 0; pad < size; ++pad) setBinding(pad, preset[pad]);
    }

    void learn(int pad) noexcept {
        if (pad >= 0 && pad < size) learning.store(pad, std::memory_order_release);
    }
    void cancelLearn() noexcept { learning.store(-1, std::memory_order_release); }
    bool takeLearned() noexcept {
        int state = learning.load(std::memory_order_acquire);
        if (state < size || !learning.compare_exchange_strong(state, -1)) return false;
        const int result = state - size;
        setBinding(result / noteCount, result % noteCount);
        return true;
    }
    int binding(int pad) const noexcept { return bindings[static_cast<std::size_t>(pad)].load(std::memory_order_acquire); }
    void setBinding(int pad, int key) noexcept {
        if (pad < 0 || pad >= size || key < -1 || key >= noteCount) return;
        if (key >= 0) {
            for (auto& value : bindings)
                if (value.load(std::memory_order_relaxed) == key) value.store(-1, std::memory_order_release);
        }
        bindings[static_cast<std::size_t>(pad)].store(key, std::memory_order_release);
    }

    // Call on note-on. Each connection remembers the result until note-off, even if the mapping changes.
    int press(int channel, int note) noexcept {
        if (channel < 0 || channel >= 16 || note < 0 || note >= 128) return forward;
        const int key = channel * 128 + note;
        int state = learning.load(std::memory_order_acquire);
        if (state >= 0 && state < size
            && learning.compare_exchange_strong(state, size + state * noteCount + key)) return consume;
        const auto current = getMode();
        if (current == Mode::off) return forward;
        for (int pad = 0; pad < size; ++pad) {
            if (binding(pad) != key) continue;
            hits.fetch_or(1u << pad, std::memory_order_relaxed);
            if (current == Mode::drums) return pad;
            // One Session track can queue one clip. The most recent press wins.
            pendingClip.store(pad, std::memory_order_release);
            return consume;
        }
        return forward;
    }
    // One instance per input port. A release follows the route selected by its press.
    class HeldNotes {
    public:
        struct Route { int current; int releasePrevious; };
        Route route(MidiPadBank& bank, int channel, int note, bool on) noexcept {
            if (channel < 0 || channel >= 16 || note < 0 || note >= 128) return {forward, unused};
            auto& stored = routes[channel * 128 + note];
            const int previous = stored + unused;
            const int current = on ? bank.press(channel, note) : previous;
            stored = on ? static_cast<unsigned char>(current - unused) : 0;
            return {current == unused ? forward : current, on && current != previous ? previous : unused};
        }
    private:
        std::array<unsigned char, noteCount> routes{};
    };
    unsigned takeHits() noexcept { return hits.exchange(0, std::memory_order_relaxed); }
    int takeClip() noexcept { return pendingClip.exchange(-1, std::memory_order_acq_rel); }

private:
    static_assert(std::atomic<Mode>::is_always_lock_free && std::atomic<int>::is_always_lock_free
        && std::atomic<unsigned>::is_always_lock_free);
    std::array<std::atomic<int>, size> bindings;
    std::atomic<int> learning{-1}, pendingClip{-1};
    std::atomic<unsigned> hits{};
    std::atomic<Mode> mode{Mode::off};
};

} // namespace alien
