#pragma once
// Instrument racks part 2 (T2-02): a track's instrument layers in the plugin runtime. Each layer hears only the notes
// in its key range, is mixed in at its level with the track's instrument, and waits with it for the slowest of them,
// so they stay in time. A layer that fails goes silent on its own. No allocation in the callback.
// Uses TestProcessor (PluginRuntimeTests.cpp): an instrument plays 0.2 * gain while a note is held.
// An instrument that records the note numbers it is given, to check what a layer passes on.
class NoteRecorder final : public juce::AudioProcessor {
public:
    NoteRecorder() : juce::AudioProcessor(BusesProperties().withOutput("Out", juce::AudioChannelSet::stereo(), true)) {}
    void prepareToPlay(double, int) override {}
    void releaseResources() override {}
    void processBlock(juce::AudioBuffer<float>& b, juce::MidiBuffer& midi) override {
        b.clear();
        for (const auto m : midi) {
            const auto message = m.getMessage();
            if (message.isNoteOn()) ons.push_back(message.getNoteNumber());
            else if (message.isNoteOff()) offs.push_back(message.getNoteNumber());
        }
    }
    const juce::String getName() const override { return "Note recorder"; }
    bool acceptsMidi() const override { return true; } bool producesMidi() const override { return false; }
    double getTailLengthSeconds() const override { return 0; }
    int getNumPrograms() override { return 1; } int getCurrentProgram() override { return 0; } void setCurrentProgram(int) override {}
    const juce::String getProgramName(int) override { return {}; } void changeProgramName(int, const juce::String&) override {}
    bool hasEditor() const override { return false; } juce::AudioProcessorEditor* createEditor() override { return nullptr; }
    void getStateInformation(juce::MemoryBlock&) override {} void setStateInformation(const void*, int) override {}
    std::vector<int> ons, offs;
};

static void instrumentLayerRuntimeChecks() {
    using R = alien::PluginRuntime;
    const auto block = [](R& rt, int samples) { rt.begin(samples, 120, true, 0); };
    const auto at = [](R& rt, int i) { return rt.tracks[0].getSample(0, i); };

    // An instrument and one layer on keys 60 to 72 at half level.
    {
        auto rt = std::make_unique<R>();
        auto& rack = rt->racks[0];
        rack.instrumentAssigned = true;
        rack.instrument.processor = std::make_unique<TestProcessor>(true);
        rack.layerCount = 1;
        rack.layers[0].processor = std::make_unique<TestProcessor>(true);
        rack.layerSettings[0] = {60, 72, 0.5f};
        auto* layer = dynamic_cast<TestProcessor*>(rack.layers[0].processor.get());
        rt->prepare(48000);
        require(rt->hasInstrument(0) && rt->reportedLatency(0) == 0, "a layered track plays through its plugins, with no latency");

        block(*rt, 16); rt->note(0, 48, 0.8f, true);
        auto before = allocations; rt->instruments(16);
        require(allocations == before, "layers allocate nothing in the callback");
        require(std::abs(at(*rt, 8) - 0.2f) < 1e-6f && !layer->active, "a note below the layer's range plays only the instrument");

        block(*rt, 16); rt->note(0, 64, 0.8f, true);
        before = allocations; rt->instruments(16);
        require(allocations == before, "a note in range allocates nothing either");
        require(std::abs(at(*rt, 8) - 0.3f) < 1e-6f && layer->active, "a note in range plays the layer too, at its level");

        block(*rt, 16); rt->note(0, 64, 0.0f, false); rt->instruments(16);
        require(!layer->active, "the note-off in range reaches the layer, so no note is left held");

        // A panic (all notes off) reaches every layer, whatever its range.
        block(*rt, 16); rt->note(0, 66, 0.8f, true); rt->instruments(16);
        require(layer->active, "fixture: a held layer note");
        block(*rt, 16); rt->silence(0); rt->instruments(16);
        require(!layer->active, "all notes off reaches the layer");
    }

    // Velocity ranges (format 45): a layer for hard notes only. A soft note skips it; a hard one plays it.
    {
        auto rt = std::make_unique<R>();
        auto& rack = rt->racks[0];
        rack.layerCount = 1;
        rack.layers[0].processor = std::make_unique<TestProcessor>(true);
        rack.layerSettings[0] = {0, 127, 1.0f, 64, 127};
        auto* hard = dynamic_cast<TestProcessor*>(rack.layers[0].processor.get());
        rt->prepare(48000);
        block(*rt, 16); rt->note(0, 60, 0.3f, true);
        const auto before = allocations; rt->instruments(16);
        require(allocations == before && !hard->active && at(*rt, 8) == 0.0f, "a soft note does not play a layer for hard notes");
        block(*rt, 16); rt->note(0, 60, 0.0f, false); rt->instruments(16);
        require(!hard->active, "its note-off reaches the layer harmlessly");
        block(*rt, 16); rt->note(0, 62, 0.9f, true); rt->instruments(16);
        require(hard->active && std::abs(at(*rt, 8) - 0.2f) < 1e-6f, "a hard note plays it");
        block(*rt, 16); rt->note(0, 62, 0.0f, false); rt->instruments(16);
        require(!hard->active, "and its note-off ends it, whatever the release velocity");
    }

    // Transpose (format 45): an octave up. The key range is the key played; on and off move together; a note shifted
    // past 127 is skipped both times.
    {
        auto rt = std::make_unique<R>();
        auto& rack = rt->racks[0];
        rack.layerCount = 1;
        auto recorder = std::make_unique<NoteRecorder>(); auto* heard = recorder.get();
        rack.layers[0].processor = std::move(recorder);
        rack.layerSettings[0] = {0, 120, 1.0f, 1, 127, 12};
        rt->prepare(48000);
        heard->ons.reserve(8); heard->offs.reserve(8);
        block(*rt, 16); rt->note(0, 60, 0.8f, true); rt->note(0, 118, 0.8f, true); rt->note(0, 125, 0.8f, true);
        const auto before = allocations; rt->instruments(16);
        require(allocations == before, "transposing allocates nothing");
        block(*rt, 16); rt->note(0, 60, 0.0f, false); rt->note(0, 118, 0.0f, false); rt->note(0, 125, 0.0f, false); rt->instruments(16);
        require(heard->ons == std::vector<int>{72} && heard->offs == std::vector<int>{72},
                "60 plays as 72 and its note-off ends 72; 118 would pass 127 and 125 is outside the keys, so neither reaches the layer");
    }

    // A layer with no instrument: the built-in sound gives way to it, as it does to an instrument.
    {
        auto rt = std::make_unique<R>();
        auto& rack = rt->racks[0];
        rack.layerCount = 1;
        rack.layers[0].processor = std::make_unique<TestProcessor>(true);
        rack.layerSettings[0] = {0, 127, 1.0f};
        rt->prepare(48000);
        require(rt->hasInstrument(0), "a track with only layers plays its notes through them");
        block(*rt, 16);
        for (int i = 0; i < 16; ++i) { rt->tracks[0].setSample(0, i, 1.0f); rt->tracks[0].setSample(1, i, 1.0f); }   // the built-in sound
        rt->note(0, 60, 0.8f, true); rt->instruments(16);
        require(std::abs(at(*rt, 8) - 0.2f) < 1e-6f, "the layer replaces the built-in sound");
    }

    // Latency: a layer that is 4 samples late; the instrument waits for it, so both arrive at sample 4.
    {
        auto rt = std::make_unique<R>();
        auto& rack = rt->racks[0];
        rack.instrumentAssigned = true;
        rack.instrument.processor = std::make_unique<TestProcessor>(true);
        rack.layerCount = 1;
        rack.layers[0].processor = std::make_unique<TestProcessor>(true, 1.0f, 4);
        rack.layerSettings[0] = {0, 127, 1.0f};
        rt->prepare(48000);
        require(rt->reportedLatency(0) == 4 && rt->latencySamples() == 4, "the instrument stage is as late as its slowest layer");
        require(rt->alignmentCapacity(R::layerAlignment) == R::alignmentGranule, "the layer stage holds one granule for a 4-sample layer");
        block(*rt, 16); rt->note(0, 60, 0.8f, true);
        const auto before = allocations; rt->instruments(16);
        require(allocations == before, "aligning layers allocates nothing");
        require(at(*rt, 3) == 0.0f && std::abs(at(*rt, 4) - 0.4f) < 1e-6f, "the instrument waits for the layer, so they start together");
        require(rt->alignmentShortfalls() == 0, "the layer line was long enough");
    }

    // A layer that produces invalid audio is switched off and reported as that layer; the instrument plays on.
    {
        auto rt = std::make_unique<R>();
        auto& rack = rt->racks[0];
        rack.instrumentAssigned = true;
        rack.instrument.processor = std::make_unique<TestProcessor>(true);
        rack.layerCount = 1;
        rack.layers[0].processor = std::make_unique<TestProcessor>(true, std::numeric_limits<float>::quiet_NaN());
        rack.layerSettings[0] = {0, 127, 1.0f};
        rt->prepare(48000);
        block(*rt, 16); rt->note(0, 60, 0.8f, true); rt->instruments(16);
        alien::PluginFault fault; bool reported = false;
        while (rt->faults.pop(fault)) reported = reported || (fault.rack == 0 && fault.slot == R::layerSlotBase && fault.nonFiniteOutput);
        require(reported && rack.layers[0].faulted.get(), "the failing layer is reported as layer 1 of track 1");
        require(std::abs(at(*rt, 8) - 0.2f) < 1e-6f, "the failed layer is silent, and the instrument still plays");
        block(*rt, 16); rt->instruments(16);
        require(std::abs(at(*rt, 8) - 0.2f) < 1e-6f, "and it stays off");
    }
    // Part 3: a layer's own FX run on it alone, and the instrument waits for the layer and its FX together.
    {
        auto rt = std::make_unique<R>();
        auto& rack = rt->racks[0];
        rack.instrumentAssigned = true;
        rack.instrument.processor = std::make_unique<TestProcessor>(true);
        rack.layerCount = 1;
        rack.layers[0].processor = std::make_unique<TestProcessor>(true);
        rack.layerSettings[0] = {0, 127, 1.0f};
        rack.layerEffectCount[0] = 2;
        rack.layerEffects[0][0].processor = std::make_unique<TestProcessor>(false, 2.0f);      // doubles the layer
        rack.layerEffects[0][1].processor = std::make_unique<TestProcessor>(false, 1.0f, 4);   // and is 4 samples late
        rt->prepare(48000);
        require(rt->reportedLatency(0) == 4, "a layer's path is as late as its instrument and its own FX together");
        block(*rt, 16); rt->note(0, 60, 0.8f, true);
        const auto before = allocations; rt->instruments(16);
        require(allocations == before, "a layer's FX allocate nothing in the callback");
        require(at(*rt, 3) == 0.0f && std::abs(at(*rt, 4) - 0.6f) < 1e-6f, "the layer's FX double it alone, and the instrument waits for them");
        // A layer FX that fails hands its input back, like any effect, and is reported as that layer's FX.
        rack.layerEffects[0][0].processor = std::make_unique<TestProcessor>(false, std::numeric_limits<float>::quiet_NaN());
        rt->prepareSlot(rack.layerEffects[0][0], 0, R::layerEffectSlot(0, 0));
        block(*rt, 16); rt->instruments(16);
        alien::PluginFault fault; bool reported = false;
        while (rt->faults.pop(fault)) reported = reported || (fault.slot == R::layerEffectSlot(0, 0) && fault.nonFiniteOutput);
        require(reported && rack.layerEffects[0][0].faulted.get(), "a failing layer FX is reported as that layer's FX");
        block(*rt, 16); rt->instruments(16);
        require(std::abs(at(*rt, 8) - 0.4f) < 1e-6f, "a failed layer FX is bypassed: the layer is heard undoubled");
    }
    std::cout << "PASS: instrument layers play their key ranges in time, at their levels, without allocating" << std::endl;
}
