#pragma once
// The External Instrument: stands in for a track's instrument, plays through the track's MIDI output (the engine
// sends the notes) and brings the hardware synth's audio back from the audio device.
// StockEffects.h includes this once Effect is defined; include StockEffects.h, not this file.

#include "ExternalLink.h"

namespace alien::stock {

class ExternalInstrument final : public ExternalLink {
public:
    ExternalInstrument() : ExternalLink(instrumentCatalog[0], layout()) {}

    void prepareToPlay(double sampleRate, int) override {
        rate = sampleRate;
        endPingOnRestart();
        prepared = true;
        refreshLatency();
    }
    void reset() override {}
    // The hardware synth's audio is whatever arrives on the return; the notes themselves go out through the track's MIDI output.
    void processBlock(juce::AudioBuffer<float>& buffer, juce::MidiBuffer&) override {
        juce::ScopedNoDenormals noDenormals;
        buffer.clear();
        if (!prepared || buffer.getNumChannels() < 2) return;
        const int count = buffer.getNumSamples();
        const auto* io = hardware.load(std::memory_order_relaxed);
        beginPing(io);
        const bool busy = pinging();
        const float* in[2]{};
        returnChannels(io, in);
        const float gain = decibels(value(returnLevel));
        float* sides[2]{buffer.getWritePointer(0), buffer.getWritePointer(1)};
        for (int i = 0; i < count; ++i) {
            if (busy) pingSample(io, in, i);
            if (busy) continue;   // a ping plays nothing
            for (int c = 0; c < 2; ++c) {
                const float returned = in[c] != nullptr ? in[c][i] * gain : 0.0f;
                sides[c][i] = dsp::finite(returned) ? returned : 0.0f;
            }
        }
    }

private:
    void sendClick(const HardwareIO*, int) noexcept override {}
    void endClick(const HardwareIO*, int) noexcept override {}
    static Layout layout() {
        Layout l;
        l.add(floatParameter(external::returnGain, "Return gain", {-24, 24, 0}, 0, dbFormat()));
        l.add(floatParameter(external::offset, "Offset", {-100, 100, 0}, 0, millisecondsFormat()));
        return l;
    }
};

}  // namespace alien::stock
