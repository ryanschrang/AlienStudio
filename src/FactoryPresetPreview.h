#pragma once
#include "SynthEngine.h"
#include <atomic>
#include <algorithm>
#include <cmath>

namespace alien {
// The GUI publishes to a triple buffer. The callback owns the synth and consumes
// the latest patch or stop command without allocation, locks or file I/O.
class FactoryPresetPreview {
public:
    bool request(int preset) noexcept {
        if (preset < 0 || preset >= presetCount) return false;
        publish({Action::factory, presets[static_cast<std::size_t>(preset)]});
        return true;
    }
    void requestPatch(Patch patch, bool retrigger) noexcept { publish({retrigger ? Action::start : Action::update, patch}); }
    void stop() noexcept { publish({Action::stop, {}}); }
    void prepare(double rate) noexcept { sampleRate = std::isfinite(rate) && rate > 0 ? std::clamp(rate, 1.0, 1000000.0) : 44100.0; synth.prepare(sampleRate); reset(); }
    void reset() noexcept { consume(); silence(); }
    void beginBlock(bool panic = false) noexcept {
        const auto* request = consume();
        if (panic || (request && request->action == Action::stop)) { silence(); return; }
        if (!request) return;
        if (request->action == Action::update && hold > 0) {
            synth.updateAuditionPatch(request->patch);
        } else {
            silence();
            synth.setPatch(request->patch);
            synth.noteOn(60, .65f);
            const double release = request->action == Action::factory ? 1.5 : auditionTime(request->patch.release, 1.5);
            tail = static_cast<int>(sampleRate * release);
        }
        const double attack = request->action == Action::factory ? 0.8 : auditionTime(request->patch.attack + 0.35, 0.8);
        hold = static_cast<int>(sampleRate * attack);
    }
    float nextSample() noexcept {
        if (hold > 0) { const auto value = synth.nextSample(); if (--hold == 0) synth.noteOff(60); return value * .6f; }
        if (tail > 0) { const auto value = synth.nextSample(); if (--tail == 0) silence(); return value * .6f; }
        return 0;
    }
private:
    void silence() noexcept { synth.allSoundOff(); hold = tail = 0; }
    static double auditionTime(double value, double minimum) noexcept {
        return std::isfinite(value) ? std::clamp(value, minimum, 10.35) : minimum;
    }
    enum class Action { stop, factory, start, update };
    struct Request { Action action{}; Patch patch{}; };
    static constexpr unsigned dirty = 4, indexMask = 3;
    static_assert(std::atomic<unsigned>::is_always_lock_free);
    void publish(Request request) noexcept {
        buffers[back] = request;
        back = middle.exchange(back | dirty, std::memory_order_acq_rel) & indexMask;
    }
    const Request* consume() noexcept {
        if ((middle.load(std::memory_order_acquire) & dirty) == 0) return nullptr;
        front = middle.exchange(front, std::memory_order_acq_rel) & indexMask;
        return &buffers[front];
    }
    std::array<Request, 3> buffers{};
    std::atomic<unsigned> middle{1};
    unsigned front{}, back{2};
    SynthEngine synth;
    double sampleRate{44100};
    int hold{}, tail{};
};
} // namespace alien
