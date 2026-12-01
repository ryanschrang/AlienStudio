#pragma once
// Instrument racks part 2 (T2-02): a track's instrument layers as named commands. Adding, removing and changing a
// layer are each one Undo step, refused whole when invalid, and go through the plugin capture/rebuild path like
// every device edit. A rack with layers saves and loads (format 44).
static alien::PluginState layerSynth(const juce::String& name) {
    return alien::PluginState("<PLUGIN name=\"" + name + "\" isInstrument=\"1\"/>", {});
}

static void instrumentLayerCommandChecks() {
    using alien::RackStage;
    auto engine = std::make_unique<ToneEngine>();
    alien::ProjectController c(*engine);
    cmd::CommandEngine commands(c);
    c.pushDocumentToEngine();
    const auto& d = c.document();
    const auto baseline = d;
    int captured = 0, rebuilt = 0;
    const auto capture = [&] { ++captured; };
    const auto rebuild = [&] { ++rebuilt; };

    // Add a pad on keys 48-72 at half level and a bass below it, as one step.
    const auto pad = layerSynth("Pad"), bass = layerSynth("Bass");
    const std::vector<cmd::Command> both{cmd::AddInstrumentLayer{0, pad, 48, 72, 0.5}, cmd::AddInstrumentLayer{0, bass, 0, 47, 1.0}};
    const auto preview = commands.preview(both);
    require(preview.ok && preview.changed && alien::sameContent(d, baseline) && captured == 0, "Preview of two layers touches nothing");
    const auto added = commands.batchWithPlugins(both, "Layer pad and bass", capture, rebuild);
    require(added.ok && added.changed && alien::sameContent(preview.after, d) && captured == 1 && rebuilt == 1,
            "adding layers captures live plugins once and rebuilds once");
    const auto& layers = d.tracks[0].plugins.layers;
    require(layers.size() == 2 && layers[0].instrument.instanceId == pad.instanceId && layers[0].lowKey == 48 && layers[0].highKey == 72
            && layers[0].gain == 0.5f && layers[1].instrument.instanceId == bass.instanceId && layers[1].highKey == 47,
            "both layers are on track 1 with their keys and levels, in order");
    require(c.undoLabel() == "Layer pad and bass", "two layers are one named Undo step");

    // Change the pad's keys and level, then remove the bass.
    require(commands.executeWithPlugins(cmd::SetInstrumentLayer{0, 0, 52, 76, 0.75}, capture, rebuild).changed
            && layers[0].lowKey == 52 && layers[0].highKey == 76 && layers[0].gain == 0.75f && layers[0].instrument.instanceId == pad.instanceId,
            "a layer's keys and level change, keeping its plugin");
    require(commands.executeWithPlugins(cmd::RemoveInstrumentLayer{0, 1}, capture, rebuild).changed && layers.size() == 1
            && layers[0].instrument.instanceId == pad.instanceId, "removing a layer keeps the others");
    require(c.undo() && layers.size() == 2 && layers[1].instrument.instanceId == bass.instanceId, "Undo brings the removed layer back with its identity");
    require(c.undo() && layers[0].lowKey == 48 && layers[0].gain == 0.5f, "Undo restores the layer's keys and level");
    require(c.redo() && c.redo() && layers.size() == 1 && layers[0].lowKey == 52, "Redo repeats both");
    const auto noop = commands.execute(cmd::SetInstrumentLayer{0, 0, 52, 76, 0.75});
    require(noop.ok && !noop.changed, "setting a layer to what it is changes nothing");

    // Refusals change nothing.
    const auto history = historyOf(c);
    const auto before = d;
    const auto refusedWith = [&](const cmd::Command& command, const char* text, const char* what) {
        const auto result = commands.execute(command);
        require(!result.ok && result.error.contains(text) && alien::sameContent(before, d) && historyOf(c) == history, what);
    };
    refusedWith(cmd::AddInstrumentLayer{0, deviceEffect(), 0, 127, 1.0}, "A layer is an instrument", "an effect is not a layer");
    refusedWith(cmd::AddInstrumentLayer{0, layerSynth("Bad keys"), 70, 60, 1.0}, "key range", "a backwards key range is refused");
    refusedWith(cmd::AddInstrumentLayer{0, layerSynth("Loud"), 0, 127, 5.0}, "level", "a level past +12 dB is refused");
    refusedWith(cmd::AddInstrumentLayer{0, pad, 0, 127, 1.0}, "already in the project", "a device already in the project is refused");
    refusedWith(cmd::AddInstrumentLayer{9, layerSynth("Nowhere"), 0, 127, 1.0}, "no plugin rack", "a track that does not exist is refused");
    refusedWith(cmd::RemoveInstrumentLayer{0, 3}, "no layer 4", "a layer that does not exist is refused");
    refusedWith(cmd::SetInstrumentLayer{0, 0, -1, 60, 1.0}, "key range", "a key below 0 is refused");
    require(commands.execute(cmd::AddInstrumentLayer{0, layerSynth("Two"), 0, 127, 1.0}).changed
            && commands.execute(cmd::AddInstrumentLayer{0, layerSynth("Three"), 0, 127, 1.0}).changed, "fixture: three layers");
    const auto full = commands.execute(cmd::AddInstrumentLayer{0, layerSynth("Four"), 0, 127, 1.0});
    require(!full.ok && full.error.contains("at most 3") && layers.size() == 3, "a fourth layer is refused");
    {
        auto frozen = d; frozen.tracks[0].settings.freezeScene = 0;
        alien::device_edit::Edit e{alien::device_edit::Kind::addLayer, RackStage::track, 0, -1, -1, false, layerSynth("Frozen")};
        require(alien::device_edit::refusal(frozen, e).contains("Unfreeze"), "a frozen track refuses layer edits");
        e.stage = RackStage::master; e.rack = 0;
        require(alien::device_edit::refusal(d, e).contains("Only a track"), "the master has no layers");
    }
    engine->recording.phase.store(alien::RecordControls::countIn);
    captured = 0;
    const auto counting = commands.executeWithPlugins(cmd::RemoveInstrumentLayer{0, 0}, capture, rebuild);
    engine->recording.phase.store(alien::RecordControls::idle);
    require(!counting.ok && captured == 0 && layers.size() == 3, "a count-in refuses layer edits before capturing");

    // Arguments round-trip; a malformed one refuses.
    juce::String error;
    const auto parsedAdd = cmd::parse("AddInstrumentLayer", cmd::arguments(cmd::AddInstrumentLayer{2, pad, 10, 20, 0.25}), error);
    const auto* add = parsedAdd ? std::get_if<cmd::AddInstrumentLayer>(&*parsedAdd) : nullptr;
    require(add && add->track == 2 && add->low == 10 && add->high == 20 && add->gain == 0.25 && add->device.descriptionXml == pad.descriptionXml,
            "AddInstrumentLayer arguments round-trip");
    const auto parsedSet = cmd::parse("SetInstrumentLayer", cmd::arguments(cmd::SetInstrumentLayer{1, 2, 30, 40, 2.0}), error);
    const auto* set = parsedSet ? std::get_if<cmd::SetInstrumentLayer>(&*parsedSet) : nullptr;
    require(set && set->track == 1 && set->layer == 2 && set->low == 30 && set->high == 40 && set->gain == 2.0, "SetInstrumentLayer arguments round-trip");
    const auto parsedRemove = cmd::parse("RemoveInstrumentLayer", cmd::arguments(cmd::RemoveInstrumentLayer{3, 1}), error);
    require(parsedRemove && std::get_if<cmd::RemoveInstrumentLayer>(&*parsedRemove)->layer == 1, "RemoveInstrumentLayer arguments round-trip");
    require(!cmd::parse("RemoveInstrumentLayer", juce::JSON::parse("{\"track\":0}"), error), "a missing layer number refuses");

    // Velocity ranges (format 45).
    {
        auto& first = d.tracks[0].plugins.layers[0];
        const auto keep = first;
        require(commands.execute(cmd::SetInstrumentLayer{0, 0, keep.lowKey, keep.highKey, keep.gain, 64, 127}).changed
                && first.lowVelocity == 64 && first.highVelocity == 127 && first.lowKey == keep.lowKey, "a layer's velocities change with its keys and level");
        require(c.undo() && first.lowVelocity == 1, "Undo restores every velocity");
        const auto backwards = commands.execute(cmd::SetInstrumentLayer{0, 0, 0, 127, 1.0, 100, 40});
        require(!backwards.ok && backwards.error.contains("velocities"), "backwards velocities are refused");
        const auto zero = commands.execute(cmd::SetInstrumentLayer{0, 0, 0, 127, 1.0, 0, 127});
        require(!zero.ok, "velocity 0 is a note-off, not a velocity a layer plays");
        const auto parsed = cmd::parse("SetInstrumentLayer", cmd::arguments(cmd::SetInstrumentLayer{1, 2, 3, 4, 1.0, 20, 90, -12}), error);
        const auto* set = parsed ? std::get_if<cmd::SetInstrumentLayer>(&*parsed) : nullptr;
        require(set && set->velocityLow == 20 && set->velocityHigh == 90 && set->transpose == -12, "velocities and transpose round-trip as arguments");
        require(commands.execute(cmd::SetInstrumentLayer{0, 0, keep.lowKey, keep.highKey, keep.gain, 1, 127, 12}).changed && first.transpose == 12,
                "a layer is transposed an octave up");
        const auto tooFar = commands.execute(cmd::SetInstrumentLayer{0, 0, 0, 127, 1.0, 1, 127, 25});
        require(!tooFar.ok && tooFar.error.contains("semitones") && first.transpose == 12, "more than two octaves is refused");
        require(c.undo() && first.transpose == 0, "Undo restores the transpose");
        const auto plain = cmd::parse("SetInstrumentLayer", juce::JSON::parse("{\"track\":0,\"layer\":0,\"low\":0,\"high\":127,\"gain\":1}"), error);
        require(plain && std::get_if<cmd::SetInstrumentLayer>(&*plain)->velocityLow == 1 && std::get_if<cmd::SetInstrumentLayer>(&*plain)->velocityHigh == 127,
                "without velocities a layer plays them all");
        alien::PluginRackState velocityRack = d.tracks[0].plugins, loaded;
        velocityRack.layers[0].lowVelocity = 30; velocityRack.layers[0].highVelocity = 100; velocityRack.layers[0].transpose = -7;
        require(alien::rackFromVar(alien::rackToVar(velocityRack), loaded) && loaded.layers[0].lowVelocity == 30 && loaded.layers[0].highVelocity == 100
                && loaded.layers[0].transpose == -7, "a layer's velocities and transpose save and load");
        require(!alien::rackToVar(d.tracks[0].plugins).getDynamicObject()->getProperty("layers").getArray()->getReference(0).getDynamicObject()->hasProperty("velocityLow"),
                "a layer that plays every velocity writes none");
    }

    // Part 3: a layer's own FX.
    {
        const auto echo = deviceEffect("Echo"), drive = deviceEffect("Drive");
        auto& fx = d.tracks[0].plugins.layers[0].effects;
        captured = rebuilt = 0;
        require(commands.batchWithPlugins({cmd::AddLayerEffect{0, 0, echo}, cmd::AddLayerEffect{0, 0, drive}}, "Layer FX", capture, rebuild).changed
                && captured == 1 && rebuilt == 1 && fx.size() == 2 && fx[0].instanceId == echo.instanceId && fx[1].instanceId == drive.instanceId,
                "two FX go on the layer in order, as one step through the plugin path");
        require(commands.executeWithPlugins(cmd::RemoveLayerEffect{0, 0, 0}, capture, rebuild).changed && fx.size() == 1 && fx[0].instanceId == drive.instanceId,
                "removing a layer FX keeps the others");
        require(c.undo() && fx.size() == 2 && fx[0].instanceId == echo.instanceId, "Undo brings it back with its identity");
        const auto fxHistory = historyOf(c);
        const auto fxBefore = d;
        const auto fxRefused = [&](const cmd::Command& command, const char* text, const char* what) {
            const auto result = commands.execute(command);
            require(!result.ok && result.error.contains(text) && alien::sameContent(fxBefore, d) && historyOf(c) == fxHistory, what);
        };
        fxRefused(cmd::AddLayerEffect{0, 0, layerSynth("Synth FX")}, "are effects", "an instrument is not a layer FX");
        fxRefused(cmd::AddLayerEffect{0, 5, deviceEffect("Lost")}, "no layer 6", "a layer that does not exist takes no FX");
        fxRefused(cmd::AddLayerEffect{0, 0, echo}, "already in the project", "a device already in the project is refused");
        fxRefused(cmd::RemoveLayerEffect{0, 0, 4}, "has no FX 5", "a layer FX that does not exist is refused");
        require(commands.execute(cmd::AddLayerEffect{0, 0, deviceEffect("Three")}).changed && commands.execute(cmd::AddLayerEffect{0, 0, deviceEffect("Four")}).changed,
                "fixture: four layer FX");
        const auto full = commands.execute(cmd::AddLayerEffect{0, 0, deviceEffect("Five")});
        require(!full.ok && full.error.contains("at most 4") && fx.size() == 4, "a fifth layer FX is refused");
        const auto parsed = cmd::parse("AddLayerEffect", cmd::arguments(cmd::AddLayerEffect{1, 2, echo}), error);
        const auto* add = parsed ? std::get_if<cmd::AddLayerEffect>(&*parsed) : nullptr;
        require(add && add->track == 1 && add->layer == 2 && add->device.descriptionXml == echo.descriptionXml, "AddLayerEffect arguments round-trip");
        const auto removed = cmd::parse("RemoveLayerEffect", cmd::arguments(cmd::RemoveLayerEffect{1, 2, 3}), error);
        require(removed && std::get_if<cmd::RemoveLayerEffect>(&*removed)->effect == 3, "RemoveLayerEffect arguments round-trip");
    }

    // A rack with layers saves and loads; a damaged layer refuses the rack.
    {
        const auto& rack = d.tracks[0].plugins;
        alien::PluginRackState loaded;
        require(alien::rackFromVar(alien::rackToVar(rack), loaded) && loaded == rack, "a rack with layers saves and loads exactly");
        alien::PluginRackState plain;
        require(alien::rackFromVar(alien::rackToVar(baseline.tracks[0].plugins), plain) && plain.layers.empty()
                && !alien::rackToVar(baseline.tracks[0].plugins).getDynamicObject()->hasProperty("layers"), "a rack without layers writes none");
        auto damaged = alien::rackToVar(rack);
        damaged.getDynamicObject()->getProperty("layers").getArray()->getReference(0).getDynamicObject()->setProperty("high", 200);
        alien::PluginRackState refused;
        require(!alien::rackFromVar(damaged, refused), "a layer key past 127 refuses the rack");
        require(rack.layers[0].effects.size() == 4 && loaded.layers[0].effects == rack.layers[0].effects, "a layer's FX save and load with it");
        auto keyed = alien::rackToVar(rack);
        keyed.getDynamicObject()->getProperty("layers").getArray()->getReference(0).getDynamicObject()->getProperty("effects").getArray()
            ->getReference(0).getDynamicObject()->setProperty("sidechain", 1);
        alien::PluginRackState sidechained;
        require(!alien::rackFromVar(keyed, sidechained), "a layer FX with a sidechain key refuses the rack");
    }
    std::cout << "PASS: instrument layers are named, undoable device commands that save and load" << std::endl;
}
