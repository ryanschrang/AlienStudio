#pragma once
// Instrument rack presets (RACK-01, T2-02): a track's whole rack - instrument, layers with their ranges, transpose and
// own FX, effects and macros - saved to a file and loaded in place of another track's rack in one Undo step.
static void instrumentRackPresetChecks() {
    using alien::RackStage;
    namespace ip = alien::instrument_preset;
    auto engine = std::make_unique<ToneEngine>(); alien::ProjectController c(*engine); cmd::CommandEngine commands(c);
    c.pushDocumentToEngine();
    require(c.document().trackCount() >= 3, "three tracks for the instrument preset fixture");
    const auto run = [&](const cmd::Command& edit, const char* what) { require(commands.execute(edit).changed, what); };
    const auto synth = [](const char* name) { return alien::PluginState(juce::String("<PLUGIN name=\"") + name + "\" isInstrument=\"1\"/>", "c3RhdGU="); };

    // Track 0: a lead synth, a pad layer an octave up on the hard notes with its own chorus, a delay; Brightness moves
    // the lead and the layer's chorus, Space the delay. The delay is keyed by track 1.
    run(cmd::InsertDevice{RackStage::track, 0, -1, synth("Lead")}, "fixture: instrument");
    run(cmd::AddInstrumentLayer{0, synth("Pad"), 48, 96, 0.5, 64, 127, 12}, "fixture: layer");
    run(cmd::AddLayerEffect{0, 0, deviceEffect("Chorus")}, "fixture: layer FX");
    run(cmd::InsertDevice{RackStage::track, 0, 0, deviceEffect("Delay")}, "fixture: effect");
    const auto& source = c.document().tracks[0].plugins;
    const auto lead = source.instrument.instanceId, chorus = source.layers[0].effects[0].instanceId, delay = source.effects[0].instanceId;
    run(cmd::MapRackMacro{RackStage::track, 0, 0, lead, "cutoff", 0.2, 0.8}, "fixture: Brightness on the lead");
    run(cmd::MapRackMacro{RackStage::track, 0, 0, chorus, "mix", 0, 1}, "fixture: Brightness on the layer's chorus");
    run(cmd::RenameRackMacro{RackStage::track, 0, 0, "Brightness"}, "fixture: name it");
    run(cmd::SetRackMacro{RackStage::track, 0, 0, 0.6}, "fixture: set it");
    run(cmd::MapRackMacro{RackStage::track, 0, 3, delay, "feedback", 0, 1}, "fixture: Space on the delay");
    auto keyed = c.document().tracks[0].plugins;
    keyed.effects[0].sidechain = 1;

    // What a preset keeps: all of it, without the key.
    const auto captured = ip::capture(keyed);
    require(captured.instrument == source.instrument && captured.layers == source.layers && captured.effects.size() == 1
            && captured.effects[0].sidechain == -1 && captured.macros == source.macros, "a preset keeps the whole rack but the sidechain key");

    // The file round-trips with new identities, the targets following them; it is told apart from an FX preset.
    juce::String error;
    const auto json = ip::toJson(captured);
    require(ip::isInstrumentPreset(json) && !ip::isInstrumentPreset(alien::rack_preset::toJson(alien::rack_preset::capture(keyed))),
            "the loader can tell an instrument rack preset from an FX rack preset");
    const auto read = ip::fromJson(json, error);
    require(read.has_value() && error.isEmpty(), "a saved preset reads back");
    require(read->instrument.instanceId != lead && read->instrument.descriptionXml == source.instrument.descriptionXml
            && read->instrument.stateBase64 == "c3RhdGU=", "the instrument comes back as a new device with the same plugin and state");
    require(read->layers.size() == 1 && read->layers[0].lowKey == 48 && read->layers[0].highKey == 96 && read->layers[0].gain == 0.5f
            && read->layers[0].lowVelocity == 64 && read->layers[0].transpose == 12 && read->layers[0].instrument.instanceId != source.layers[0].instrument.instanceId
            && read->layers[0].effects.size() == 1 && read->layers[0].effects[0].instanceId != chorus, "the layer keeps its keys, velocities, level, transpose and FX");
    require(read->macros[0].name == "Brightness" && read->macros[0].value == 0.6f && read->macros[0].targets.size() == 2
            && read->macros[0].targets[0].instance == read->instrument.instanceId && read->macros[0].targets[1].instance == read->layers[0].effects[0].instanceId
            && read->macros[3].targets[0].instance == read->effects[0].instanceId, "each macro target follows its device");
    {
        const auto refuses = [&](const juce::String& text, const char* why) {
            juce::String e;
            require(!ip::fromJson(text, e).has_value() && e.contains(why), why);
        };
        refuses(alien::rack_preset::toJson(alien::rack_preset::capture(keyed)), "not an Alien Studio instrument rack preset");
        refuses(json.replace("\"version\": 1", "\"version\": 99"), "newer Alien Studio");
        auto effectsOnly = captured; effectsOnly.instrument = {}; effectsOnly.layers.clear(); effectsOnly.macros[0].targets.clear();
        refuses(ip::toJson(effectsOnly), "needs an instrument");
        auto swapped = captured; swapped.effects[0] = synth("Wrong"); swapped.macros[3].targets.clear();
        refuses(ip::toJson(swapped), "an effect where an instrument goes");
        auto stray = captured; stray.macros[2].targets.push_back({12345, "gain", 0, 1});
        refuses(ip::toJson(stray), "damaged");
    }

    // Loading into track 1, which has another synth with two layers, an effect and a macro: the whole rack becomes
    // the preset's in one Undo step.
    run(cmd::InsertDevice{RackStage::track, 1, -1, synth("Old")}, "fixture: track 1 instrument");
    run(cmd::AddInstrumentLayer{1, synth("Old layer A")}, "fixture: track 1 layer A");
    run(cmd::AddInstrumentLayer{1, synth("Old layer B")}, "fixture: track 1 layer B");
    run(cmd::InsertDevice{RackStage::track, 1, 0, deviceEffect("Old reverb")}, "fixture: track 1 effect");
    run(cmd::MapRackMacro{RackStage::track, 1, 6, c.document().tracks[1].plugins.instrument.instanceId, "pitch", 0, 1}, "fixture: track 1 macro");
    c.markAsNewBaseline();
    const auto before = c.document();
    int captures = 0, rebuilds = 0;
    const auto result = ip::load(c, 1, *read, [&] { ++captures; }, [&] { ++rebuilds; });
    const auto& loaded = c.document().tracks[1].plugins;
    require(result.ok && result.changed && captures == 1 && rebuilds == 1 && c.undoLabel() == ip::undoLabel, "a preset loads as one named step");
    require(loaded.instrument == read->instrument && loaded.layers == read->layers && loaded.effects == read->effects, "the track holds the preset's instrument, layers and effects");
    for (int m = 0; m < alien::rackMacroCount; ++m)
        require(loaded.macros[static_cast<std::size_t>(m)] == read->macros[static_cast<std::size_t>(m)], "every macro is the preset's (the old one is gone)");
    require(c.document().tracks[0].plugins == before.tracks[0].plugins, "the track it came from is untouched");
    require(c.undo() && alien::sameContent(before, c.document()), "one Undo puts the track's rack back");
    require(c.redo() && c.document().tracks[1].plugins.layers == read->layers, "and Redo loads it again");

    // A layers-only preset into a track with an instrument removes the instrument; it cannot load anywhere but a track.
    {
        auto layersOnly = captured; layersOnly.instrument = {}; layersOnly.macros[0].targets.erase(layersOnly.macros[0].targets.begin());
        const auto only = ip::fromJson(ip::toJson(layersOnly), error);
        require(only.has_value(), "a rack of layers alone is a preset");
        require(ip::load(c, 2, *only, [] {}, [] {}).changed && c.document().tracks[2].plugins.instrument.descriptionXml.isEmpty()
                && c.document().tracks[2].plugins.layers.size() == 1, "it loads as layers alone");
    }
    const auto again = ip::fromJson(json, error);
    require(again && again->instrument.instanceId != read->instrument.instanceId, "reading it again gives other identities, so it can load twice");
    require(!ip::load(c, 99, *again, [] {}, [] {}).ok, "a track that is not there is refused");
    std::cout << "PASS: instrument rack presets save a whole track rack and load it in place in one Undo step" << std::endl;
}
