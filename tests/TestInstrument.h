#pragma once
// A small instrument that is in no catalogue, for testing the instrument groundwork: four sine voices with a short
// release. It remembers what each voice was last told.
#include "StockEffects.h"

namespace testing_instrument {
inline const alien::stock::Info synthInfo{"testsynth", "Test Synth", "Only in the tests"};
inline constexpr alien::stock::Control controls[] = {{"level", alien::locale::Id::remoteReturnGain}};
inline constexpr alien::stock::DeviceText text{alien::locale::Id::devResetTip, controls};

class TestSynth final : public alien::stock::Instrument {
public:
    static constexpr int count = 4;
    struct Told {
        alien::stock::Note note;
        bool sounding{}, releasing{}, stolen{};
        double envelope{}, phase{};
    };
    std::array<Told, count> told{};

    TestSynth() : Instrument(synthInfo, layout(), count) { level = source("level"); }
    const alien::stock::DeviceText* deviceText() const noexcept override { return &text; }
    double getTailLengthSeconds() const override { return 0.05; }
    // The voice playing a key, or -1.
    int voiceOf(int number) const {
        for (int v = 0; v < count; ++v)
            if (told[static_cast<std::size_t>(v)].sounding && told[static_cast<std::size_t>(v)].note.number == number) return v;
        return -1;
    }

private:
    void prepareVoices(double sampleRate, int) override { step = 1.0 / (0.05 * sampleRate); }
    void startVoice(int v, const alien::stock::Note& note, bool stolen) override {
        auto& voice = told[static_cast<std::size_t>(v)];
        voice = {note, true, false, stolen, 1.0, stolen ? voice.phase : 0.0};
    }
    void releaseVoice(int v) override { told[static_cast<std::size_t>(v)].releasing = true; }
    void stopVoice(int v) override { told[static_cast<std::size_t>(v)] = {}; }
    bool renderVoice(int v, const alien::stock::Note& note, float* left, float* right, int samples) override {
        auto& voice = told[static_cast<std::size_t>(v)];
        voice.note = note;
        const double advance = juce::MathConstants<double>::twoPi
            * juce::MidiMessage::getMidiNoteInHertz(69) * std::pow(2.0, (note.pitch() - 69.0) / 12.0) / currentSampleRate();
        const float gain = static_cast<float>(value(level)) * 0.1f * note.velocity;
        for (int i = 0; i < samples; ++i) {
            if (voice.releasing) voice.envelope = std::max(0.0, voice.envelope - step);
            const float out = gain * static_cast<float>(std::sin(voice.phase) * voice.envelope);
            left[i] += out;
            right[i] += out;
            voice.phase = std::fmod(voice.phase + advance, juce::MathConstants<double>::twoPi);
        }
        voice.sounding = voice.envelope > 0.0;
        return voice.sounding;
    }
    static alien::stock::Layout layout() {
        alien::stock::Layout l;
        l.add(alien::stock::floatParameter("level", "Level", {0, 1, 0}, 0.5f, alien::stock::percentFormat()));
        return l;
    }
    Source level;
    double step{};
};
} // namespace testing_instrument
