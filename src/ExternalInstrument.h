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
    void processBlock(juce::AudioBuffer<float>& buffer, juce::MidiBuffer&) override { buffer.clear(); }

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
