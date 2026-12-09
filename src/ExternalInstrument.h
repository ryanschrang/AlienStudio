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
    void bindTrack(int t) noexcept override { track.store(t); }
    // Set by the application: what the track's MIDI Out panel shows for a track, as "name, channel n" (or empty).
    static inline std::function<juce::String(int)> midiLabel;
    // The line the window shows about the track's MIDI output, which the MIDI Out panel owns.
    juce::String midiOutLine() const {
        const auto described = midiLabel && track.load() >= 0 ? midiLabel(track.load()) : juce::String();
        return "MIDI out: " + (described.isNotEmpty() ? described : juce::String("none (set it in the MIDI Out panel)"));
    }
    // The MIDI output is the track's own; the device only says what is wrong with it.
    juce::String problem() const override {
        const auto* io = hardware.load();
        if (io != nullptr && io->midi.state != nullptr && track.load() >= 0) {
            switch (io->midi.state(io->midi.context, track.load())) {
            case HardwareIO::MidiPort::State::none: return "No MIDI output set on this track";
            case HardwareIO::MidiPort::State::missing: return "MIDI port not available";
            case HardwareIO::MidiPort::State::open: break;
            }
        }
        if (returnPort().first < 0) return "Choose a return input";
        return returnProblem();
    }
    // The hardware synth's audio is whatever arrives on the return; the notes themselves go out through the track's MIDI output.
    void processBlock(juce::AudioBuffer<float>& buffer, juce::MidiBuffer&) override {
        juce::ScopedNoDenormals noDenormals;
        buffer.clear();
        if (!prepared || buffer.getNumChannels() < 2) return;
        const int count = buffer.getNumSamples();
        const auto* io = hardware.load(std::memory_order_relaxed);
        beginPing(io);
        bool busy = pinging();
        // The song's own notes would be taken for the return: playback ends a ping.
        if (busy && transportRunning()) { endClick(io, 0); pingPhase = PingState::transportBusy; busy = false; }
        if (noteHeld && !busy) endClick(io, 0);   // a ping cut short by a restart
        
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
    static constexpr int pingNote = 60;       // C3
    static constexpr float pingVelocity = 100.0f / 127.0f;
    bool transportRunning() const noexcept {
        const auto* head = getPlayHead();
        if (head == nullptr) return false;
        const auto position = head->getPosition();
        return position.hasValue() && position->getIsPlaying();
    }
    PingState refusedState(const HardwareIO*) const noexcept override { return transportRunning() ? PingState::transportBusy : PingState::idle; }
    bool canPing(const HardwareIO* io) const noexcept override {
        return !transportRunning() && io != nullptr && io->midi.note != nullptr && io->midi.state != nullptr && track.load() >= 0
            && io->midi.state(io->midi.context, track.load()) == HardwareIO::MidiPort::State::open;
    }
    void sendClick(const HardwareIO* io, int sample) noexcept override {
        if (io == nullptr || io->midi.note == nullptr) return;
        io->midi.note(io->midi.context, track.load(), pingNote, pingVelocity, true, io->offset + sample);
        noteHeld = true;
    }
    void endClick(const HardwareIO* io, int sample) noexcept override {
        if (!noteHeld) return;
        noteHeld = false;
        if (io != nullptr && io->midi.note != nullptr) io->midi.note(io->midi.context, track.load(), pingNote, 0.0f, false, io->offset + sample);
    }
    std::atomic<int> track{-1};
    bool noteHeld{};   // audio thread
    static Layout layout() {
        Layout l;
        l.add(floatParameter(external::returnGain, "Return gain", {-24, 24, 0}, 0, dbFormat()));
        l.add(floatParameter(external::offset, "Offset", {-100, 100, 0}, 0, millisecondsFormat()));
        return l;
    }
};

}  // namespace alien::stock
