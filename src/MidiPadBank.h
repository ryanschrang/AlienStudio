#pragma once
#include <array>
#include <atomic>
#include <cstddef>

namespace alien {

// Message thread configures the bank. The input callback only reads or posts atomics.
class MidiPadBank {
public:
    static constexpr int size = 16;
    static constexpr int defaultCount = 8;
    static constexpr int unassigned = -1, unmapped = -2;
    static constexpr int synthNote(int pad) noexcept { return 60 + pad; }
    static constexpr bool validCount(int value) noexcept {
        return value == 4 || value == 8 || value == 12 || value == 16;
    }
    static constexpr int sceneBankStart(int bank, int count) noexcept { return bank * count; }
    static constexpr int noteCount = 16 * 128;
    enum class Mode { off, drums, clips, synth };
    enum Result { unused = -3, consume = -2, forward = -1 };
    enum class Layout { apcMiniMk2, mpd218, launchpad, mpkMini, flkey2Mini };
    static constexpr std::array<int, size> keys(Layout layout) noexcept {
        switch (layout) {
            case Layout::apcMiniMk2: return {56, 57, 58, 59, 48, 49, 50, 51, -1, -1, -1, -1, -1, -1, -1, -1};
            case Layout::flkey2Mini: {
                std::array<int, size> result{};
                for (int pad = 0; pad < size; ++pad) result[pad] = 9 * 128 + 84 + pad;
                return result;
            }
            case Layout::mpkMini:
            case Layout::mpd218: {
                std::array<int, size> result{};
                for (int pad = 0; pad < size; ++pad) result[pad] = 9 * 128 + 36 + pad;
                return result;
            }
            case Layout::launchpad: return {81, 82, 83, 84, 71, 72, 73, 74, -1, -1, -1, -1, -1, -1, -1, -1};
        }
        return {};
    }

    MidiPadBank() { for (auto& binding : bindings) binding.store(-1, std::memory_order_relaxed); }

    void setMode(Mode value) noexcept {
        mode.store(value, std::memory_order_release);
        clearPending();
    }
    Mode getMode() const noexcept { return mode.load(std::memory_order_acquire); }

    int count() const noexcept { return activePads.load(std::memory_order_acquire); }
    void setCount(int value) noexcept {
        if (!validCount(value)) return;
        activePads.store(value, std::memory_order_release);
        cancelLearn();
        clearPending();
    }
    void clearPending() noexcept {
        pendingClip.store(-1, std::memory_order_release);
        for (auto& velocity : pendingSynth) velocity.store(0, std::memory_order_relaxed);
    }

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
        if (pad < 0 || pad >= size || key < unmapped || key >= noteCount) return;
        if (key >= 0) {
            for (auto& value : bindings)
                if (value.load(std::memory_order_relaxed) == key) value.store(unmapped, std::memory_order_release);
        }
        bindings[static_cast<std::size_t>(pad)].store(key, std::memory_order_release);
    }

    // Call on note-on. Each connection remembers the result until note-off, even if the mapping changes.
    int press(int channel, int note, int velocity = 100, bool chromaticPerformancePort = false) noexcept {
        if (channel < 0 || channel >= 16 || note < 0 || note >= 128) return forward;
        const int key = channel * 128 + note;
        int state = learning.load(std::memory_order_acquire);
        if (state >= 0 && state < size
            && learning.compare_exchange_strong(state, size + state * noteCount + key)) return consume;
        const auto current = getMode();
        if (current == Mode::off) return forward;
        const int visible = count();
        int pad = 0;
        while (pad < visible && binding(pad) != key) ++pad;
        if (pad == visible) {
            // MPK and MPD chromatic pads use channel 10; keep channel 1 free for keys and knobs.
            if (!chromaticPerformancePort || channel != 9 || note < 36 || note >= 36 + visible
                || binding(note - 36) != unassigned) return forward;
            pad = note - 36;
        }
        hits.fetch_or(1u << pad, std::memory_order_relaxed);
        if (current == Mode::drums) return pad;
        if (current == Mode::synth) {
            pendingSynth[static_cast<std::size_t>(pad)].store(velocity, std::memory_order_release);
        } else {
            // One Session track can queue one clip. The most recent press wins.
            pendingClip.store(pad, std::memory_order_release);
        }
        return consume;
    }
    // One instance per input port. A release follows the route selected by its press.
    class HeldNotes {
    public:
        struct Route { int current; int releasePrevious; int pitch; int releasePitch; };
        Route route(MidiPadBank& bank, int channel, int note, bool on, int velocity = 100,
                    bool chromaticPerformancePort = false, int translatedNote = -1) noexcept {
            if (channel < 0 || channel >= 16 || note < 0 || note >= 128) return {forward, unused, -1, -1};
            if (translatedNote < 0 || translatedNote >= 128) translatedNote = note;
            const int key = channel * 128 + note;
            auto& stored = routes[key];
            auto& sent = pitches[key];
            const int previous = stored + unused;
            const int previousPitch = sent == 0 ? -1 : sent - 1;
            const int current = on ? bank.press(channel, note, velocity, chromaticPerformancePort) : previous;
            const int pitch = !on && previous != unused ? previousPitch
                : current >= 0 && bank.binding(current) != unassigned ? 36 + current
                : current == consume ? -1 : translatedNote;
            const bool changed = on && previous != unused && (current != previous || pitch != previousPitch);
            stored = on ? static_cast<unsigned char>(current - unused) : 0;
            sent = on && pitch >= 0 ? static_cast<unsigned char>(pitch + 1) : 0;
            return {current == unused ? forward : current, changed ? previous : unused, pitch, changed ? previousPitch : -1};
        }
        int pressurePitch(int channel, int note, int translatedNote) const noexcept {
            if (channel < 0 || channel >= 16 || note < 0 || note >= 128) return -1;
            const int key = channel * 128 + note;
            if (routes[key] == consume - unused) return -1;
            return pitches[key] == 0 ? translatedNote : pitches[key] - 1;
        }
    private:
        std::array<unsigned char, noteCount> routes{}, pitches{};
    };
    unsigned takeHits() noexcept { return hits.exchange(0, std::memory_order_relaxed); }
    int takeClip() noexcept { return pendingClip.exchange(-1, std::memory_order_acq_rel); }
    int takeSynth(int pad) noexcept { return pendingSynth[static_cast<std::size_t>(pad)].exchange(0, std::memory_order_acq_rel); }

private:
    static_assert(std::atomic<Mode>::is_always_lock_free && std::atomic<int>::is_always_lock_free
        && std::atomic<unsigned>::is_always_lock_free);
    std::array<std::atomic<int>, size> bindings;
    std::array<std::atomic<int>, size> pendingSynth{};
    std::atomic<int> learning{-1}, pendingClip{-1}, activePads{defaultCount};
    std::atomic<unsigned> hits{};
    std::atomic<Mode> mode{Mode::off};
};

} // namespace alien
