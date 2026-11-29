#pragma once
// FX rack presets (RACK-01, T2-02): a rack's effects and eight macros saved to a file and loaded in place of another
// rack's, as one Undo step built from the device and macro commands. PluginPanelTests checks the panel's button.
static void rackPresetChecks() {
    using alien::RackStage;
    namespace rp = alien::rack_preset;
    auto engine = std::make_unique<ToneEngine>(); alien::ProjectController c(*engine); cmd::CommandEngine commands(c);
    c.pushDocumentToEngine();
    require(c.document().trackCount() >= 2, "two tracks for the preset fixture");
    const auto run = [&](const cmd::Command& edit, const char* what) { require(commands.execute(edit).changed, what); };

    // Track 0: an instrument, a filter and a drive; Tone moves the filter's cutoff (reversed) and the synth's level,
    // Grit moves the drive. The drive is keyed by track 1.
    run(cmd::InsertDevice{RackStage::track, 0, -1, deviceInstrument()}, "fixture: instrument");
    run(cmd::InsertDevice{RackStage::track, 0, 0, deviceEffect("Filter")}, "fixture: filter");
    run(cmd::InsertDevice{RackStage::track, 0, 1, deviceEffect("Drive")}, "fixture: drive");
    const auto& source = c.document().tracks[0].plugins;
    const auto synth = source.instrument.instanceId, filter = source.effects[0].instanceId, drive = source.effects[1].instanceId;
    run(cmd::MapRackMacro{RackStage::track, 0, 0, filter, "cutoff", 0.9, 0.1}, "fixture: map Tone to the filter");
    run(cmd::MapRackMacro{RackStage::track, 0, 0, synth, "level", 0, 1}, "fixture: map Tone to the synth");
    run(cmd::RenameRackMacro{RackStage::track, 0, 0, "Tone"}, "fixture: name Tone");
    run(cmd::SetRackMacro{RackStage::track, 0, 0, 0.25}, "fixture: set Tone");
    run(cmd::MapRackMacro{RackStage::track, 0, 5, drive, "amount", 0, 1}, "fixture: map Grit");
    run(cmd::RenameRackMacro{RackStage::track, 0, 5, "Grit"}, "fixture: name Grit");
    auto keyed = c.document().tracks[0].plugins;
    keyed.effects[1].sidechain = 1;

    // What a preset keeps: the effects without their key, and only the macro targets on them.
    const auto captured = rp::capture(keyed);
    require(captured.instrument.descriptionXml.isEmpty() && captured.effects.size() == 2 && captured.effects[1].sidechain == -1
            && captured.effects[0] == source.effects[0], "a preset keeps the effects, not the instrument or a sidechain key");
    require(captured.macros[0].name == "Tone" && captured.macros[0].value == 0.25f && captured.macros[0].targets.size() == 1
            && captured.macros[0].targets[0].instance == filter && captured.macros[0].targets[0].from == 0.9f
            && captured.macros[5].name == "Grit" && captured.macros[5].targets.size() == 1 && captured.macros[1].isDefault(),
            "and the macros, with only their targets on those effects");

    // The file round-trips, with new identities for the effects and the targets following them.
    juce::String error;
    const auto json = rp::toJson(captured);
    const auto read = rp::fromJson(json, error);
    require(read.has_value() && error.isEmpty() && read->effects.size() == 2, "a saved preset reads back");
    require(read->effects[0].instanceId != filter && read->effects[1].instanceId != drive && read->effects[0].instanceId != read->effects[1].instanceId
            && read->effects[0].descriptionXml == source.effects[0].descriptionXml && read->effects[1].stateBase64 == source.effects[1].stateBase64,
            "the effects come back as new devices with the same plugins and state");
    require(read->macros[0].name == "Tone" && read->macros[0].value == 0.25f && read->macros[0].targets.size() == 1
            && read->macros[0].targets[0].instance == read->effects[0].instanceId && read->macros[0].targets[0].parameterId == "cutoff"
            && read->macros[0].targets[0].to == 0.1f && read->macros[5].targets[0].instance == read->effects[1].instanceId,
            "and each macro target follows its effect");
    const auto again = rp::fromJson(json, error);
    require(again && again->effects[0].instanceId != read->effects[0].instanceId, "reading it again gives other identities, so it can load twice");

    // Files it refuses.
    const auto refuses = [&](const juce::String& text, const char* why) {
        juce::String e;
        require(!rp::fromJson(text, e).has_value() && e.contains(why), why);
    };
    refuses("not json", "not an Alien Studio FX rack preset");
    refuses(R"({"kind": "something else", "version": 1})", "not an Alien Studio FX rack preset");
    refuses(json.replace("\"version\": 1", "\"version\": 99"), "newer Alien Studio");
    refuses(json.replace("\"effects\"", "\"fx\""), "damaged");
    {
        auto withInstrument = captured; withInstrument.instrument = deviceInstrument();
        refuses(rp::toJson(withInstrument), "effects only");
        auto instrumentEffect = captured; instrumentEffect.effects[0] = deviceInstrument();
        instrumentEffect.macros[0].targets.clear();
        refuses(rp::toJson(instrumentEffect), "effects only");
        auto stray = captured; stray.macros[2].targets.push_back({12345, "gain", 0, 1});
        refuses(rp::toJson(stray), "damaged");
    }

    // Loading into track 1, which has a synth with a macro target, an effect and a named macro: its effects and
    // macros become the preset's, the synth stays and loses its target, all in one Undo step.
    run(cmd::InsertDevice{RackStage::track, 1, -1, deviceInstrument()}, "fixture: track 1 instrument");
    run(cmd::InsertDevice{RackStage::track, 1, 0, deviceEffect("Old delay")}, "fixture: track 1 effect");
    const auto otherSynth = c.document().tracks[1].plugins.instrument.instanceId;
    run(cmd::MapRackMacro{RackStage::track, 1, 0, otherSynth, "pitch", 0, 1}, "fixture: track 1 macro on its synth");
    run(cmd::RenameRackMacro{RackStage::track, 1, 3, "Old"}, "fixture: track 1 named macro");
    c.markAsNewBaseline();
    const auto before = c.document();
    int captures = 0, rebuilds = 0;
    const auto result = rp::load(c, RackStage::track, 1, *read, [&] { ++captures; }, [&] { ++rebuilds; });
    const auto& loaded = c.document().tracks[1].plugins;
    require(result.ok && result.changed && captures == 1 && rebuilds == 1 && c.undoLabel() == rp::undoLabel, "a preset loads as one named step");
    require(loaded.effects == read->effects && loaded.instrument == before.tracks[1].plugins.instrument, "the rack holds the preset's effects and keeps its instrument");
    for (int m = 0; m < alien::rackMacroCount; ++m)
        require(loaded.macros[static_cast<std::size_t>(m)] == read->macros[static_cast<std::size_t>(m)], "every macro is the preset's");
    require(c.document().tracks[0].plugins == before.tracks[0].plugins, "the rack it came from is untouched");
    require(c.undo() && alien::sameContent(before, c.document()), "one Undo puts the rack back");
    require(c.redo() && c.document().tracks[1].plugins.effects == read->effects, "and Redo loads it again");
    // The same preset (read again) on the master; a second load of the same devices is refused, not duplicated.
    require(rp::load(c, RackStage::master, 0, *again, [] {}, [] {}).changed && c.document().masterPlugins.effects == again->effects
            && c.document().masterPlugins.macros[5].name == "Grit", "a preset loads on Master FX too");
    const auto duplicate = rp::load(c, RackStage::returnTrack, 0, *again, [] {}, [] {});
    require(!duplicate.ok && duplicate.error.contains("already in the project"), "the same devices cannot load twice");
    require(!rp::load(c, RackStage::bus, 99, *read, [] {}, [] {}).ok, "a rack that is not there is refused");
    std::cout << "PASS: FX rack presets save effects and macros and load them in place in one Undo step" << std::endl;
}
