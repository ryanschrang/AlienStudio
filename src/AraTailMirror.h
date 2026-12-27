// PARITY-38: keeps the second plug-in instance, which renders the outgoing tails of crossfades, on the same settings
// as the insert the user sees. A parameter that moves on the insert moves on the tail instance at once; a change that
// is not a parameter (a program, a setting the plug-in keeps to itself) marks the state stale, and the owner copies
// the whole state when it next can.
#pragma once

#include <juce_audio_processors/juce_audio_processors.h>

#include <atomic>

namespace alien::ara {

class TailMirror final : private juce::AudioProcessorParameter::Listener, private juce::AudioProcessorListener {
public:
    TailMirror() = default;
    ~TailMirror() override { detach(); }
    TailMirror(const TailMirror&) = delete;
    TailMirror& operator=(const TailMirror&) = delete;

    // Both must outlive the mirror, or detach() must come first.
    void attach(juce::AudioProcessor& insert, juce::AudioProcessor& tailInstance) {
        detach();
        from = &insert;
        to = &tailInstance;
        for (auto* parameter : from->getParameters()) parameter->addListener(this);
        from->addListener(this);
    }
    void detach() {
        if (from != nullptr) {
            from->removeListener(this);
            for (auto* parameter : from->getParameters()) parameter->removeListener(this);
        }
        from = to = nullptr;
        stale.store(false);
    }
    bool attached() const noexcept { return from != nullptr; }
    // True once after the insert said something other than a parameter changed.
    bool takeStale() noexcept { return stale.exchange(false); }

private:
    void parameterValueChanged(int index, float value) override {
        if (to == nullptr) return;
        const auto& parameters = to->getParameters();
        if (index >= 0 && index < parameters.size()) parameters[index]->setValue(value);
    }
    void parameterGestureChanged(int, bool) override {}
    void audioProcessorParameterChanged(juce::AudioProcessor*, int, float) override {}
    void audioProcessorChanged(juce::AudioProcessor*, const ChangeDetails& details) override {
        if (details.nonParameterStateChanged || details.programChanged || details.parameterInfoChanged) stale.store(true);
    }

    juce::AudioProcessor* from{};
    juce::AudioProcessor* to{};
    std::atomic<bool> stale{false};
};

}  // namespace alien::ara
