#pragma once
// MIDI-08 parts 2 and 3: a clip's recorded MPE expression played through the real audio callback, on the built-in
// synth and MPE-style to a plug-in instrument. Included by ToneEngineTests.cpp (OfflineEngine, require).

// A stand-in plug-in instrument that writes down every MIDI message it is given (no allocation while playing).
class MidiLogProcessor final : public juce::AudioProcessor {
public:
    enum Kind { noteOn, noteOff, controller, bend, pressure, other };
    struct Message { int channel{}, kind{}, a{}, b{}; };
    MidiLogProcessor() : juce::AudioProcessor(BusesProperties().withOutput("Out", juce::AudioChannelSet::stereo(), true)) {}
    void prepareToPlay(double, int) override {}
    void releaseResources() override {}
    void processBlock(juce::AudioBuffer<float>& buffer, juce::MidiBuffer& midi) override {
        buffer.clear();
        for (const auto metadata : midi) {
            const auto m = metadata.getMessage();
            Message logged{m.getChannel(), other, 0, 0};
            if (m.isNoteOn()) logged = {m.getChannel(), noteOn, m.getNoteNumber(), m.getVelocity()};
            else if (m.isNoteOff()) logged = {m.getChannel(), noteOff, m.getNoteNumber(), 0};
            else if (m.isController()) logged = {m.getChannel(), controller, m.getControllerNumber(), m.getControllerValue()};
            else if (m.isPitchWheel()) logged = {m.getChannel(), bend, m.getPitchWheelValue(), 0};
            else if (m.isChannelPressure()) logged = {m.getChannel(), pressure, m.getChannelPressureValue(), 0};
            if (count < log.size()) log[count++] = logged;
        }
    }
    const juce::String getName() const override { return "MIDI log"; }
    bool acceptsMidi() const override { return true; } bool producesMidi() const override { return false; }
    double getTailLengthSeconds() const override { return 0; }
    int getNumPrograms() override { return 1; } int getCurrentProgram() override { return 0; } void setCurrentProgram(int) override {}
    const juce::String getProgramName(int) override { return {}; } void changeProgramName(int, const juce::String&) override {}
    bool hasEditor() const override { return false; } juce::AudioProcessorEditor* createEditor() override { return nullptr; }
    void getStateInformation(juce::MemoryBlock&) override {} void setStateInformation(const void*, int) override {}
    std::array<Message, 8192> log{};
    std::size_t count{};
};

static alien::NoteExpression risingExpression(int pressureFrom, int pressureStep, int bendStep) {
    alien::NoteExpression e; e.present = true;
    for (int k = 0; k < alien::NoteExpression::points; ++k) {
        const auto i = static_cast<std::size_t>(k);
        e.pressure[i] = static_cast<std::uint8_t>(std::clamp(pressureFrom + k * pressureStep, 0, 127));
        e.bendCents[i] = static_cast<std::int16_t>(k * bendStep);
    }
    return e;
}

static void mpeClipPlaybackTests() {
    using alien::PianoRollPattern;
    {   // Built-in synth: a clip note follows its recorded pressure whether or not live MPE is on.
        const auto energyWith = [](int pressure) {
            auto offline = std::make_unique<OfflineEngine>(); auto& e = offline->engine;
            auto pattern = std::make_unique<PianoRollPattern>();
            pattern->setExpression(pattern->add(57, 0, 16, 1.0f), risingExpression(pressure, 0, 0));
            e.pianoRollNotes[0].publish(*pattern); e.patternMode.store(1); e.playing.store(true);
            offline->render(4800);
            const double energy = offline->render(9600);
            e.playing.store(false);
            require(offline->settledEnergy() == 0, "stopping ends an expressive clip note");
            return energy;
        };
        const double soft = energyWith(0), full = energyWith(127);
        require(soft > 0 && std::abs(std::sqrt(soft / full) - 0.3) < 0.03, "a clip note plays at its recorded pressure with live MPE off");
    }
    {   // A plug-in instrument gets the note MPE-style on a channel of its own; the plain note stays on channel 2.
        auto offline = std::make_unique<OfflineEngine>(); auto& e = offline->engine;
        auto& rack = e.plugins->racks[0]; rack.instrumentAssigned = true;
        auto instrument = std::make_unique<MidiLogProcessor>(); auto* log = instrument.get();
        rack.instrument.processor = std::move(instrument); e.plugins->prepareSlot(rack.instrument);
        auto pattern = std::make_unique<PianoRollPattern>();
        pattern->setExpression(pattern->add(60, 0, 8, 0.8f), risingExpression(0, 18, 100));   // pressure 0..126, bend 0..7 semitones
        pattern->add(64, 0, 8, 0.8f);
        e.pianoRollNotes[0].publish(*pattern); e.patternMode.store(1); e.playing.store(true);
        offline->render(1024);
        allocationCount = 0;
        offline->render(52000);   // past the end of both notes (8 sixteenths = 48000 samples at 120 bpm)
        require(allocationCount == 0, "sending expression to a plug-in does not allocate");
        e.playing.store(false); offline->render(512);
        using M = MidiLogProcessor;
        int expressiveOn = -1, expressiveOff = -1, plainOn = -1, rangeAt = -1, firstBend = -1, firstPressure = -1;
        int lastBend = -1, lastPressure = -1, bends = 0, pressures = 0, otherChannel = 0;
        bool rising = true;
        for (std::size_t i = 0; i < log->count; ++i) {
            const auto& m = log->log[i]; const int at = static_cast<int>(i);
            if (m.kind == M::noteOn && m.a == 64) { plainOn = at; require(m.channel == 2, "a plain clip note stays on channel 2"); }
            if (m.channel != 3) { otherChannel += rangeAt >= 0 && m.channel == 2 && (m.kind == M::bend || m.kind == M::pressure); continue; }
            if (m.kind == M::controller && m.a == 6 && m.b == 48 && rangeAt < 0) rangeAt = at;
            if (rangeAt < 0) continue;   // before the note: the engine's own controller reset at start-up
            if (m.kind == M::bend) { if (firstBend < 0) firstBend = at; rising = rising && m.a >= lastBend; lastBend = m.a; ++bends; }
            if (m.kind == M::pressure) { if (firstPressure < 0) firstPressure = at; rising = rising && m.a >= lastPressure; lastPressure = m.a; ++pressures; }
            if (m.kind == M::noteOn && m.a == 60) expressiveOn = at;
            if (m.kind == M::noteOff && m.a == 60 && expressiveOff < 0) { expressiveOff = at; break; }   // later: the stop's resets
        }
        require(expressiveOn >= 0 && plainOn >= 0 && expressiveOff > expressiveOn, "the expressive note starts and ends on channel 3");
        require(rangeAt >= 0 && rangeAt < firstBend && firstBend < expressiveOn && firstPressure < expressiveOn,
                "the bend range and the note's starting expression come before the note");
        require(log->log[static_cast<std::size_t>(firstBend)].a == 8192 && log->log[static_cast<std::size_t>(firstPressure)].a == 0,
                "the note starts at its shape's first point");
        require(rising && bends > 5 && pressures > 5, "bend and pressure follow the shape along the note");
        require(lastPressure > 110 && std::abs(lastBend - (8192 + 700 * 8192 / 4800)) < 120, "they reach the shape's end");
        require(otherChannel == 0, "no expression goes to the plain note's channel");
    }
}
