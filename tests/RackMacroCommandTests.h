#pragma once
// A plugin rack's eight macros (RACK-01, T2-02) as named commands: move, rename, map and unmap, with Preview, Undo,
// saving (format 40), what a removed device does to its targets, refusals and script forms. PluginAutomationPlaybackTests
// checks that the host sets the mapped parameters of loaded plugins; PluginPanelTests the knobs.
static void rackMacroCommandChecks() {
    using alien::RackStage;
    // The model: each target maps the macro onto its own range, which may run backwards.
    {
        alien::MacroTarget up{7, "cutoff", 0.2f, 0.6f}, down{7, "mix", 1, 0};
        require(std::abs(up.valueAt(0.5f) - 0.4f) < 1e-6f && down.valueAt(0.25f) == 0.75f && up.valueAt(2) == 0.6f && up.valueAt(-1) == 0.2f,
                "a target maps the macro across its range, clamped to 0 to 1");
        require(up.valid() && !alien::MacroTarget{0, "cutoff"}.valid() && !alien::MacroTarget{7, ""}.valid() && !alien::MacroTarget{7, "x", -0.1f, 1}.valid()
                && !alien::MacroTarget{7, "x", 0, 1.5f}.valid() && !alien::MacroTarget{7, "x", 0, std::numeric_limits<float>::quiet_NaN()}.valid(),
                "a target needs a device, a parameter and a range inside 0 to 1");
        alien::PluginRackState rack;
        rack.effects = {deviceEffect("A")};
        const auto a = rack.effects[0].instanceId;
        rack.macros[0].targets = {{a, "cutoff"}, {a, "cutoff", 0, 0.5f}};
        require(!rack.valid(), "one macro names a parameter once");
        rack.macros[0].targets = {{a, "cutoff"}};
        rack.macros[1].targets = {{a, "cutoff"}};
        require(!rack.valid(), "one parameter follows one macro at most");
        rack.macros[1].targets = {{a, "mix"}, {99, "mix"}};
        rack.macros[2].value = 1.5f;
        require(!rack.valid(), "a macro's value is 0 to 1");
        rack.macros[2].value = 1;
        require(rack.valid() && rack.dropStaleMacroTargets() && rack.macros[1].targets.size() == 1 && !rack.dropStaleMacroTargets(),
                "targets on a device that is not in the rack can be dropped");
        require(rack.devicesOnly().macros == alien::RackMacros{} && rack.devicesOnly().effects == rack.effects, "the devices without the macros");
        // A rack keeps its macros off itself until one is touched, and a copy never shares an edit.
        require(sizeof(alien::RackMacroSet) <= 2 * sizeof(void*), "the macros cost a rack a pointer until used");
        auto copy = rack;
        copy.macros[1].value = 0.5f;
        require(rack.macros[1].value == 0 && copy.macros[1].value == 0.5f && copy != rack, "editing a copy's macros leaves the original alone");
        const alien::PluginRackState untouched;
        require(!untouched.macros.touched() && untouched.macros[7].isDefault(), "an untouched rack reads default macros");
        require(alien::macroDisplayName(rack.macros[3], 3) == "Macro 4", "an unnamed macro is called by its number");
    }

    auto engine = std::make_unique<ToneEngine>(); alien::ProjectController c(*engine); cmd::CommandEngine commands(c);
    c.pushDocumentToEngine();
    require(commands.execute(cmd::InsertDevice{RackStage::track, 0, 0, deviceEffect("Filter")}).changed
            && commands.execute(cmd::InsertDevice{RackStage::track, 0, 1, deviceEffect("Drive")}).changed
            && commands.execute(cmd::InsertDevice{RackStage::master, 0, 0, deviceEffect("Glue")}).changed, "macro fixture devices");
    const auto rack = [&]() -> const alien::PluginRackState& { return c.document().tracks[0].plugins; };
    const auto filter = rack().effects[0].instanceId, drive = rack().effects[1].instanceId, glue = c.document().masterPlugins.effects[0].instanceId;
    c.markAsNewBaseline();
    const auto before = c.document();

    // Map: Preview changes nothing, execute does what it said, one Undo step each.
    {
        const cmd::Command map = cmd::MapRackMacro{RackStage::track, 0, 2, filter, "cutoff", 0.1, 0.9};
        const auto preview = commands.preview(map);
        require(preview.ok && preview.changed && alien::sameContent(before, c.document()) && !c.canUndo() && preview.changes[0].contains("Macro 3"),
                "MapRackMacro Preview changes no live state");
        require(commands.execute(map).changed && alien::sameContent(preview.after, c.document()) && c.undoLabel() == "Map macro"
                && rack().macros[2].targets == std::vector<alien::MacroTarget>{{filter, "cutoff", 0.1f, 0.9f}}, "MapRackMacro does what Preview said");
        require(commands.execute(cmd::MapRackMacro{RackStage::track, 0, 2, drive, "drive", 1, 0}).changed && rack().macros[2].targets.size() == 2,
                "a macro moves several parameters, of several devices");
        require(commands.execute(cmd::MapRackMacro{RackStage::track, 0, 2, filter, "cutoff", 0.9, 0.1}).changed && rack().macros[2].targets.size() == 2
                && rack().macros[2].targets[0].from == 0.9f, "mapping a parameter again changes its range in place");
        require(commands.execute(cmd::SetRackMacro{RackStage::track, 0, 2, 0.5}).changed && rack().macros[2].value == 0.5f && c.undoLabel() == "Move macro",
                "SetRackMacro moves the knob");
        require(commands.execute(cmd::RenameRackMacro{RackStage::track, 0, 2, "  Brightness "}).changed && rack().macros[2].name == "Brightness"
                && c.undoLabel() == "Rename macro", "RenameRackMacro names it, trimmed");
        require(cmd::describe(c.document(), cmd::SetRackMacro{RackStage::track, 0, 2, 0.25}).contains("Brightness")
                && cmd::describe(c.document(), cmd::MapRackMacro{RackStage::track, 0, 2, drive, "drive", 0, 1}).contains("Drive"), "the commands describe the macro and device");
        require(alien::toProjectData(c.document()).valid(), "the project stays valid");
        require(commands.execute(cmd::UnmapRackMacro{RackStage::track, 0, 2, drive, "drive"}).changed && rack().macros[2].targets.size() == 1, "UnmapRackMacro lets a parameter go");
        require(commands.execute(cmd::MapRackMacro{RackStage::master, 0, 0, glue, "ratio", 0, 1}).changed && c.document().masterPlugins.macros[0].targets.size() == 1,
                "the master's rack has its own macros");
        for (int undo = 0; undo < 7; ++undo) require(c.undo(), "undo each macro step");
        require(alien::sameContent(before, c.document()), "every step undoes on its own, back to no macros");
        for (int redo = 0; redo < 7; ++redo) require(c.redo(), "redo each macro step");
    }

    // A drag is one Undo step.
    {
        const auto history = c.undoLabel();
        for (const double v : {0.6, 0.7, 0.8}) require(commands.execute(cmd::SetRackMacro{RackStage::track, 0, 2, v}, "macro-drag-test", true).ok, "drag the macro");
        require(rack().macros[2].value == 0.8f && c.undo() && rack().macros[2].value == 0.5f && c.redo(), "a drag of the knob undoes as one step");
    }

    // Saved and opened again.
    {
        const auto saved = alien::rackToVar(rack());
        alien::PluginRackState opened;
        require(alien::rackFromVar(saved, opened) && opened == rack(), "a rack's macros are saved");
        require(!alien::rackToVar(alien::PluginRackState{}).hasProperty("macros"), "an untouched rack writes no macros");
        auto broken = juce::JSON::parse(juce::JSON::toString(saved));
        broken.getProperty("macros", {}).getArray()->getReference(2).getDynamicObject()->setProperty("value", 2.0);
        alien::PluginRackState rejected;
        require(!alien::rackFromVar(broken, rejected), "a macro value past 1 is refused when opened");
        broken = juce::JSON::parse(juce::JSON::toString(saved));
        broken.getProperty("macros", {}).getArray()->remove(7);
        require(!alien::rackFromVar(broken, rejected), "a rack saves all eight macros or none");
        const auto json = alien::serializeSessionProject(alien::toProjectData(c.document()));
        alien::SessionProjectData parsed; juce::String error;
        require(alien::parseSessionProject(json, parsed, error) && parsed.plugins[0].macros == rack().macros
                && parsed.masterPlugins.macros[0].targets.size() == 1, "the macros reopen with the project");
    }

    // Removing a device takes its targets with it; replacing an instrument does the same.
    {
        require(commands.execute(cmd::MapRackMacro{RackStage::track, 0, 4, drive, "drive", 0, 1}).changed, "map the second device");
        require(commands.execute(cmd::RemoveDevice{RackStage::track, 0, 1}).changed && rack().macros[4].targets.empty() && rack().macros[2].targets.size() == 1,
                "removing a device drops its macro targets, and only its");
        require(c.undo() && rack().macros[4].targets.size() == 1, "Undo gives them back with the device");
    }

    // Refusals change nothing and say why.
    {
        const auto now = c.document();
        const auto says = [&](const cmd::Command& command, const char* why) {
            const auto result = commands.execute(command);
            require(!result.ok && result.error.contains(why) && !result.changed, why);
        };
        says(cmd::SetRackMacro{RackStage::track, 0, 8, 0.5}, "numbered 0 to 7");
        says(cmd::SetRackMacro{RackStage::track, 0, -1, 0.5}, "numbered 0 to 7");
        says(cmd::SetRackMacro{RackStage::track, 0, 0, 1.5}, "0 to 1");
        says(cmd::SetRackMacro{RackStage::track, 0, 0, std::numeric_limits<double>::quiet_NaN()}, "0 to 1");
        says(cmd::SetRackMacro{RackStage::track, 99, 0, 0.5}, "no plugin rack");
        says(cmd::MapRackMacro{RackStage::track, 0, 0, glue, "ratio", 0, 1}, "not in this rack");
        says(cmd::MapRackMacro{RackStage::track, 0, 0, filter, "cutoff", 0, 1}, "already follows Brightness");
        says(cmd::MapRackMacro{RackStage::track, 0, 0, filter, "", 0, 1}, "parameter ID");
        says(cmd::MapRackMacro{RackStage::track, 0, 0, filter, "q", 0, 2}, "range from 0 to 1");
        says(cmd::UnmapRackMacro{RackStage::track, 0, 0, filter, "q"}, "does not move");
        says(cmd::RenameRackMacro{RackStage::track, 0, 0, juce::String::repeatedString("x", 40)}, "at most 32");
        for (int k = 0; k < alien::maxMacroTargets; ++k)
            require(commands.execute(cmd::MapRackMacro{RackStage::track, 0, 6, filter, "p" + juce::String(k), 0, 1}).changed, "fill a macro");
        says(cmd::MapRackMacro{RackStage::track, 0, 6, filter, "one more", 0, 1}, "at most 16");
        for (int k = 0; k < alien::maxMacroTargets; ++k) require(c.undo(), "unfill it");
        require(alien::sameContent(now, c.document()), "refusals change nothing");
    }

    // Script forms.
    for (const cmd::Command command : {cmd::Command{cmd::SetRackMacro{RackStage::bus, 1, 3, 0.25}}, cmd::Command{cmd::RenameRackMacro{RackStage::returnTrack, 2, 1, "Space"}},
                                       cmd::Command{cmd::MapRackMacro{RackStage::master, 0, 7, 0x0123456789abcdefull, "gain", 0.75, 0.25}},
                                       cmd::Command{cmd::UnmapRackMacro{RackStage::track, 3, 0, 42, "mix"}}}) {
        juce::String error;
        const auto parsed = cmd::parse(cmd::name(command), juce::JSON::parse(juce::JSON::toString(cmd::arguments(command))), error);
        require(parsed
                && juce::JSON::toString(cmd::arguments(*parsed)) == juce::JSON::toString(cmd::arguments(command)), "a macro command round-trips through JSON");
    }
    juce::String error;
    require(!cmd::parse("MapRackMacro", juce::JSON::parse(R"({"stage": "track", "rack": 0, "macro": 0, "instance": "12", "parameter": "x", "from": 0, "to": 1})"), error)
            && error.contains("16 hex"), "an instance is 16 hex digits");
    std::puts("PASS: rack macro commands: map, move, rename, unmap, Undo, saving and refusals");
}

// PARITY-34 part 1: an LFO on a rack macro. The shapes and their timing, the command (Preview, Undo, refusals, the
// script form), and what the engine is given to play. PluginRuntimeTests checks what the audio thread does with it.
static void macroLfoChecks() {
    using alien::RackStage;
    using alien::LfoShape;
    // The shapes: each stays in -1 to +1, repeats every cycle, and starts where its name says.
    {
        for (int s = 0; s < alien::lfoShapeCount; ++s)
            for (int i = -40; i <= 400; ++i) {
                const double p = i * 0.0137;
                const float v = alien::lfoShape(s, p);
                require(v >= -1.0f && v <= 1.0f && std::isfinite(v), "an LFO shape stays in -1 to +1");
                if (s != static_cast<int>(LfoShape::random)) require(std::abs(v - alien::lfoShape(s, p + 3.0)) < 1e-5f, "an LFO shape repeats every cycle");
            }
        require(std::abs(alien::lfoShape(0, 0.0)) < 1e-6f && std::abs(alien::lfoShape(0, 0.25) - 1.0f) < 1e-6f && std::abs(alien::lfoShape(0, 0.75) + 1.0f) < 1e-6f, "a sine starts at 0 and peaks a quarter in");
        require(alien::lfoShape(1, 0.0) == -1.0f && alien::lfoShape(1, 0.5) == 1.0f && alien::lfoShape(2, 0.0) == -1.0f && alien::lfoShape(2, 0.5) == 0.0f, "triangle and saw start low");
        require(alien::lfoShape(3, 0.25) == 1.0f && alien::lfoShape(3, 0.75) == -1.0f, "a square is high for the first half of a cycle");
        require(alien::lfoShape(4, 2.1) == alien::lfoShape(4, 2.9) && alien::lfoShape(4, 2.5) == alien::lfoShape(4, 2.5), "a random LFO holds one value for a cycle, the same every time");
        bool differs = false;
        for (int c = 1; c < 20; ++c) differs = differs || alien::lfoShape(4, c) != alien::lfoShape(4, 0.0);
        require(differs, "a random LFO changes from cycle to cycle");
    }
    // Timing: free runs in Hz, synced in beats; phase moves the start; the value stays in 0 to 1.
    {
        alien::MacroLfo lfo; lfo.on = true; lfo.shape = static_cast<int>(LfoShape::saw); lfo.sync = false; lfo.rate = 2.0f; lfo.depth = 0.5f;
        require(std::abs(lfo.position(0.25, 99.0) - 0.5) < 1e-9, "a free LFO at 2 Hz is half a cycle in after a quarter second, whatever the tempo");
        lfo.sync = true; lfo.division = 4;   // one bar
        require(std::abs(lfo.position(99.0, 2.0) - 0.5) < 1e-9, "a synced LFO of one bar is half a cycle in after two beats, whatever the time");
        lfo.phase = 0.25f;
        require(std::abs(lfo.position(0.0, 0.0) - 0.25) < 1e-9, "phase moves where the LFO starts");
        lfo.shape = static_cast<int>(LfoShape::square); lfo.phase = 0; lfo.depth = 1.0f;
        require(lfo.apply(0.5f, 0, 0.0) == 1.0f && lfo.apply(0.5f, 0, 3.0) == 0.0f && lfo.apply(0.25f, 0, 0.0) == 1.0f, "the LFO moves the knob's value, kept in 0 to 1");
        lfo.depth = 0.0f;
        require(lfo.apply(0.4f, 0, 1.3) == 0.4f, "an LFO with no depth leaves the knob alone");
        require(lfo.valid() && !alien::MacroLfo{true, 5}.valid() && !alien::MacroLfo{true, 0, true, 1, 8}.valid() && !alien::MacroLfo{true, 0, false, 99.0f}.valid()
                && !alien::MacroLfo{true, 0, true, 1, 2, 1.5f}.valid() && !alien::MacroLfo{true, 0, true, 1, 2, 0.5f, -0.1f}.valid(), "an LFO's settings must be in range");
        require(alien::MacroLfo{true, 0, false, 500.0f, 2, 0.5f, 0.0f, true}.valid() && !alien::MacroLfo{true, 0, false, 500.0f}.valid()
                && !alien::MacroLfo{true, 0, true, 500.0f, 2, 0.5f, 0.0f, true}.valid() && !alien::MacroLfo{true, 0, false, 2000.0f, 2, 0.5f, 0.0f, true}.valid(),
                "up to 1000 Hz only at audio rate and free-running");
    }
    auto engine = std::make_unique<ToneEngine>(); alien::ProjectController c(*engine); cmd::CommandEngine commands(c);
    c.pushDocumentToEngine();
    require(commands.execute(cmd::InsertDevice{RackStage::track, 0, 0, deviceEffect("Filter")}).changed, "LFO fixture device");
    const auto filter = c.document().tracks[0].plugins.effects[0].instanceId;
    c.markAsNewBaseline();
    const auto before = c.document();
    const auto lfoOf = [&]() { return c.document().tracks[0].plugins.macros[1].lfo; };
    const cmd::Command on = cmd::SetMacroLfo{RackStage::track, 0, 1, true, 1, true, 1.0, 4, 0.75, 0.25};
    const auto preview = commands.preview(on);
    require(preview.ok && preview.changed && alien::sameContent(before, c.document()) && !c.canUndo(), "SetMacroLfo Preview changes no live state");
    require(commands.execute(on).changed && alien::sameContent(preview.after, c.document()) && c.undoLabel() == "Set macro LFO", "SetMacroLfo does what Preview said");
    require(lfoOf().on && lfoOf().shape == 1 && lfoOf().sync && lfoOf().division == 4 && lfoOf().depth == 0.75f && lfoOf().phase == 0.25f, "the LFO's settings are kept");
    require(cmd::describe(c.document(), on).contains("LFO") && alien::toProjectData(c.document()).valid(), "the command describes itself and the project stays valid");
    // Nothing is played until the macro moves something.
    require(alien::automation_edit::macroLfoPlayback(c.document()).empty(), "an LFO on a macro that moves nothing plays nothing");
    require(commands.execute(cmd::MapRackMacro{RackStage::track, 0, 1, filter, "cutoff", 0.2, 0.8}).changed
            && commands.execute(cmd::SetRackMacro{RackStage::track, 0, 1, 0.5}).changed, "map the macro and set the knob");
    {
        const auto played = alien::automation_edit::macroLfoPlayback(c.document());
        require(played.size() == 1 && played[0].macro == 1 && played[0].base == 0.5f && played[0].lfo == lfoOf() && played[0].targets.size() == 1
                && played[0].track == c.document().trackId(alien::TrackRole::session, 0).value, "an LFO on a macro that moves something is played, with the knob's value");
        require(commands.execute(cmd::SetMacroLfo{RackStage::track, 0, 1, false, 1, true, 1.0, 4, 0.75, 0.25}).changed && alien::automation_edit::macroLfoPlayback(c.document()).empty(),
                "turning the LFO off plays nothing");
        require(c.undo() && alien::automation_edit::macroLfoPlayback(c.document()).size() == 1, "Undo turns it back on");
    }
    {   // PARITY-34 part 6: the LFO retargeted to one chosen parameter, as one batch and one Undo step
        const auto baseline = c.document();
        const auto edits = alien::macro_modulate::lfoOnParameter(RackStage::track, 0, 1, c.document().tracks[0].plugins.macros[1].targets, lfoOf(), filter, "mix", 0.4f);
        const auto result = commands.batch(edits, "Move a parameter with the LFO");
        const auto& macro = c.document().tracks[0].plugins.macros[1];
        require(result.ok && macro.targets == std::vector<alien::MacroTarget>{{filter, "mix", 0.0f, 1.0f}} && macro.lfo.on && macro.value == 0.4f,
                "the LFO moves only the chosen parameter, across its whole range, around where it was");
        require(alien::automation_edit::macroLfoPlayback(c.document()).size() == 1 && alien::automation_edit::macroLfoPlayback(c.document())[0].targets.size() == 1,
                "the audio thread plays it");
        const auto again = alien::macro_modulate::lfoOnParameter(RackStage::track, 0, 1, macro.targets, macro.lfo, filter, "mix", 0.9f);
        require(again.size() == 1 && std::holds_alternative<cmd::SetMacroLfo>(again[0]), "choosing the same parameter again only turns the LFO on");
        require(c.undo() && alien::sameContent(baseline, c.document()), "one Undo puts the old mapping and knob back");
    }
    // Refusals say why and change nothing; the same settings again change nothing.
    for (const cmd::Command& bad : {cmd::Command{cmd::SetMacroLfo{RackStage::track, 0, 1, true, 9, true, 1, 2, 0.5, 0}}, cmd::Command{cmd::SetMacroLfo{RackStage::track, 0, 1, true, 0, true, 1, 8, 0.5, 0}},
                                    cmd::Command{cmd::SetMacroLfo{RackStage::track, 0, 1, true, 0, false, 50, 2, 0.5, 0}}, cmd::Command{cmd::SetMacroLfo{RackStage::track, 0, 1, true, 0, true, 1, 2, 2, 0}},
                                    cmd::Command{cmd::SetMacroLfo{RackStage::track, 0, 1, true, 0, true, 1, 2, 0.5, std::numeric_limits<double>::quiet_NaN()}},
                                    cmd::Command{cmd::SetMacroLfo{RackStage::track, 0, 8, true, 0, true, 1, 2, 0.5, 0}}, cmd::Command{cmd::SetMacroLfo{RackStage::track, 9, 1, true, 0, true, 1, 2, 0.5, 0}}}) {
        const auto result = commands.preview(bad);
        require(!result.ok && result.error.isNotEmpty(), "an LFO setting that is out of range, or a macro that is not there, is refused");
    }
    require(!commands.execute(on).changed, "setting the LFO it already has changes nothing");
    // The script form.
    {
        juce::String error;
        const auto parsed = cmd::parse(cmd::name(on), juce::JSON::parse(juce::JSON::toString(cmd::arguments(on))), error);
        require(parsed && std::get_if<cmd::SetMacroLfo>(&*parsed) != nullptr && std::get<cmd::SetMacroLfo>(*parsed).division == 4 && std::get<cmd::SetMacroLfo>(*parsed).depth == 0.75, "SetMacroLfo round-trips through its script form");
        require(!cmd::parse("SetMacroLfo", juce::JSON::parse(R"({"stage": "track", "rack": 0, "macro": 1, "on": true})"), error), "a script that leaves out the LFO's settings is refused");
    }
    // A saved project keeps it, and the other racks keep theirs.
    {
        auto data = std::make_unique<alien::SessionProjectData>(alien::toProjectData(c.document()));
        auto restored = std::make_unique<alien::SessionProjectData>();
        juce::String error;
        require(alien::parseSessionProject(alien::serializeSessionProject(*data), *restored, error) && restored->plugins[0].macros[1].lfo == lfoOf(), "the LFO is saved with the project");
    }
    // REQ-29: audio rate is a setting of the LFO, in the command, its script form and the saved project.
    {
        const cmd::Command quick = cmd::SetMacroLfo{RackStage::track, 0, 1, true, 1, false, 500.0, 4, 0.75, 0.25, true};
        require(commands.execute(quick).changed && lfoOf().fast && lfoOf().rate == 500.0f, "an LFO runs at audio rate");
        juce::String error;
        const auto parsed = cmd::parse(cmd::name(quick), juce::JSON::parse(juce::JSON::toString(cmd::arguments(quick))), error);
        require(parsed && std::get<cmd::SetMacroLfo>(*parsed).fast, "audio rate round-trips through the script form");
        auto data = std::make_unique<alien::SessionProjectData>(alien::toProjectData(c.document()));
        auto restored = std::make_unique<alien::SessionProjectData>();
        const auto text = alien::serializeSessionProject(*data);
        require(alien::parseSessionProject(text, *restored, error) && restored->plugins[0].macros[1].lfo == lfoOf(), "audio rate is saved with the project");
        c.undo();
    }
}

// REQ-29: a Channel Rack plugin channel has macros of its own, driven by the same commands.
static void channelMacroChecks() {
    using alien::RackStage;
    auto engine = std::make_unique<ToneEngine>(); alien::ProjectController c(*engine); cmd::CommandEngine commands(c);
    c.pushDocumentToEngine();
    require(commands.execute(cmd::SetRackChannelPlugin{1, "<PLUGIN name=\"Test\"/>", "Test"}).changed, "channel plugin fixture");
    const auto instance = c.document().channelRack.info[1].pluginInstance();
    const auto lane = c.document().channelRack.lanes[1];
    c.markAsNewBaseline();
    const auto before = c.document();
    const auto macro = [&]() { return c.document().channelRacks.at(lane).macros.view()[0]; };
    require(commands.execute(cmd::MapRackMacro{RackStage::channel, 1, 0, instance, "cutoff", 0, 1}).changed, "a channel macro maps to its instrument");
    require(commands.execute(cmd::SetRackMacro{RackStage::channel, 1, 0, 0.75}).changed && macro().value == 0.75f && macro().targets.size() == 1, "and keeps a value");
    require(commands.execute(cmd::SetMacroLfo{RackStage::channel, 1, 0, true, 0, true, 1, 2, 0.5, 0}).changed, "and an LFO");
    const auto played = alien::automation_edit::macroLfoPlayback(c.document());
    require(played.size() == 1 && played[0].track == c.document().trackId(alien::TrackRole::rack, 1).value && played[0].targets[0].parameter.instance == instance,
            "which the engine is given to play");
    require(!commands.execute(cmd::SetRackMacro{RackStage::channel, 0, 0, 0.5}).ok, "a channel with no plugin has no macros");
    require(!commands.execute(cmd::InsertDevice{RackStage::channel, 1, 0, deviceEffect("Filter")}).ok, "a channel takes no effects");
    {
        auto data = std::make_unique<alien::SessionProjectData>(alien::toProjectData(c.document()));
        auto restored = std::make_unique<alien::SessionProjectData>();
        juce::String error;
        const auto text = alien::serializeSessionProject(*data);
        require(alien::parseSessionProject(text, *restored, error) && restored->channelRacks.at(lane).macros == c.document().channelRacks.at(lane).macros, "channel macros are saved");
        auto old = juce::JSON::parse(text); old.getDynamicObject()->setProperty("version", 138);
        require(!alien::parseSessionProject(juce::JSON::toString(old), *restored, error) && error.contains("139"), "an older format cannot hold them");
    }
    require(commands.execute(cmd::DuplicateRackChannel{1}).changed, "copy the channel");
    {
        const auto copyInstance = c.document().channelRack.info[2].pluginInstance();
        const auto& copy = c.document().channelRacks.at(c.document().channelRack.lanes[2]).macros.view()[0];
        require(copyInstance != instance && copy.value == 0.75f && copy.targets.size() == 1 && copy.targets[0].instance == copyInstance,
                "the copy has the macros, pointed at its own plugin");
    }
    require(commands.execute(cmd::SetRackChannelPlugin{1, "<PLUGIN name=\"Other\"/>", "Other"}).changed && macro().targets.empty() && macro().value == 0.0f,
            "another plugin starts with fresh macros");
    while (c.canUndo()) c.undo();
    require(alien::sameContent(before, c.document()), "Undo takes it all back");
    std::puts("PASS: Channel Rack plugin channels have their own macros");
}

// REQ-29: the note envelope as a command (Preview, Undo, refusals, format) and what the engine is given to play.
static void macroEnvelopeChecks() {
    using alien::RackStage;
    auto engine = std::make_unique<ToneEngine>(); alien::ProjectController c(*engine); cmd::CommandEngine commands(c);
    c.pushDocumentToEngine();
    require(commands.execute(cmd::InsertDevice{RackStage::track, 0, 0, deviceEffect("Filter")}).changed, "envelope fixture device");
    const auto filter = c.document().tracks[0].plugins.effects[0].instanceId;
    require(commands.execute(cmd::MapRackMacro{RackStage::track, 0, 2, filter, "cutoff", 0, 1}).changed, "map the macro");
    c.markAsNewBaseline();
    const auto before = c.document();
    const auto envelopeOf = [&]() { return c.document().tracks[0].plugins.macros[2].envelope; };
    const cmd::Command on = cmd::SetMacroEnvelope{RackStage::track, 0, 2, true, 1, 5.0, 100.0, 0.25, 300.0, -0.5};
    const auto preview = commands.preview(on);
    require(preview.ok && preview.changed && alien::sameContent(before, c.document()) && !c.canUndo(), "SetMacroEnvelope Preview changes no live state");
    require(commands.execute(on).changed && alien::sameContent(preview.after, c.document()) && c.undoLabel() == "Set macro envelope", "SetMacroEnvelope does what Preview said");
    require(envelopeOf().on && envelopeOf().source == c.document().trackId(alien::TrackRole::session, 1).value && envelopeOf().attackMs == 5.0f
            && envelopeOf().decayMs == 100.0f && envelopeOf().sustain == 0.25f && envelopeOf().releaseMs == 300.0f && envelopeOf().depth == -0.5f, "the envelope's settings are kept");
    const auto played = alien::automation_edit::macroLfoPlayback(c.document());
    require(played.size() == 1 && played[0].envelope == envelopeOf() && played[0].envelopeSource == 1, "it is played, with the track whose notes start it");
    require(!commands.execute(cmd::SetMacroEnvelope{RackStage::track, 0, 2, true, 99, 5.0, 100.0, 0.25, 300.0, 0.5}).ok
            && !commands.execute(cmd::SetMacroEnvelope{RackStage::track, 0, 2, true, 1, 5.0, 100.0, 1.5, 300.0, 0.5}).ok, "a missing track and a sustain over 1 are refused");
    {
        auto data = std::make_unique<alien::SessionProjectData>(alien::toProjectData(c.document()));
        auto restored = std::make_unique<alien::SessionProjectData>();
        juce::String error;
        const auto text = alien::serializeSessionProject(*data);
        require(alien::parseSessionProject(text, *restored, error) && restored->plugins[0].macros[2].envelope == envelopeOf(), "the envelope is saved with the project");
        auto old = juce::JSON::parse(text); old.getDynamicObject()->setProperty("version", 137);
        require(!alien::parseSessionProject(juce::JSON::toString(old), *restored, error) && error.contains("138"), "an older format cannot hold one");
    }
    c.undo();
    require(alien::sameContent(before, c.document()), "one Undo takes it off");
    std::puts("PASS: macro note envelopes are commands, saved with the project");
}

// PARITY-34 part 2: an envelope follower on a rack macro: its smoothing, the command (Preview, Undo, refusals, script
// form), and what the engine is given to play. PluginAutomationPlaybackTests checks what the audio thread does with it.
static void macroFollowerChecks() {
    using alien::RackStage;
    {
        alien::MacroFollower f; f.on = true; f.source = 1; f.attackMs = 1.0f; f.releaseMs = 1000.0f; f.gain = 1.0f;
        float env = 0.0f;
        for (int i = 0; i < 5; ++i) env = f.follow(env, 1.0f, 0.01);   // 50 ms of a loud signal, 1 ms attack
        require(env > 0.99f && env <= 1.0f, "a fast attack reaches the level within a few blocks");
        const float held = f.follow(env, 0.0f, 0.01);
        require(held < env && held > 0.98f, "a slow release lets go gradually");
        float slow = 0.0f;
        f.attackMs = 1000.0f;
        slow = f.follow(slow, 1.0f, 0.01);
        require(slow > 0.0f && slow < 0.02f, "a slow attack rises gradually");
        f.gain = 2.0f; f.attackMs = 1.0f;
        require(f.follow(0.0f, 0.4f, 1.0) > 0.79f && f.follow(0.0f, 0.4f, 1.0) <= 0.8001f, "the sensitivity scales the track's peak");
        require(f.follow(0.5f, 9.0f, 1.0) <= 1.0f && f.follow(0.5f, -1.0f, 1.0) >= 0.0f, "the level stays in 0 to 1");
        require(f.valid() && !alien::MacroFollower{true, 0}.valid() && alien::MacroFollower{}.valid() && !alien::MacroFollower{true, 1, 0.0f}.valid()
                && !alien::MacroFollower{true, 1, 10, 6000}.valid() && !alien::MacroFollower{true, 1, 10, 200, 1.5f}.valid() && !alien::MacroFollower{true, 1, 10, 200, 0.5f, 0.0f}.valid(),
                "a follower needs a track and settings in range");
    }
    {   // PARITY-34 part 3: the response curve and threshold
        alien::MacroFollower f;
        require(f.shape(0.0f) == 0.0f && f.shape(1.0f) == 1.0f && f.shape(0.3f) == 0.3f && f.shape(-2.0f) == 0.0f && f.shape(5.0f) == 1.0f, "a straight follower passes the level through, kept in 0 to 1");
        f.curve = 1.0f;
        require(std::abs(f.shape(0.25f) - 0.5f) < 1e-5f && f.shape(0.0f) == 0.0f && f.shape(1.0f) == 1.0f, "a curve of 1 is a square root: quiet levels count for more");
        f.curve = -1.0f;
        require(std::abs(f.shape(0.5f) - 0.25f) < 1e-5f && f.shape(1.0f) == 1.0f, "a curve of -1 is a square: quiet levels count for less");
        float last = -1.0f; bool rising = true;
        for (float c : {-1.0f, -0.4f, 0.4f, 1.0f}) { f.curve = c; f.threshold = 0.2f; last = -1.0f; for (int i = 0; i <= 100; ++i) { const float v = f.shape(static_cast<float>(i) / 100.0f); rising = rising && v >= last; last = v; } }
        require(rising, "every curve is steady: a louder level never counts for less");
        f.curve = 0.0f; f.threshold = 0.5f;
        require(f.shape(0.4f) == 0.0f && f.shape(0.5f) == 0.0f && std::abs(f.shape(0.75f) - 0.5f) < 1e-6f && f.shape(1.0f) == 1.0f, "the threshold ignores low levels and stretches the rest");
        alien::MacroFollower ok; ok.curve = 1.0f; ok.threshold = 0.9f;
        alien::MacroFollower badCurve; badCurve.curve = 1.5f; alien::MacroFollower badThreshold; badThreshold.threshold = 0.95f; alien::MacroFollower nan; nan.curve = std::numeric_limits<float>::quiet_NaN();
        require(ok.valid() && !badCurve.valid() && !badThreshold.valid() && !nan.valid(), "a curve is -1 to 1 and a threshold 0 to 0.9");
        // PARITY-34 part 4: the menu's choices are valid values, in order, with Straight and Off among them.
        bool menuValid = true, menuOrdered = true;
        for (std::size_t i = 0; i < std::size(alien::followerCurves); ++i) {
            alien::MacroFollower m; m.curve = alien::followerCurves[i]; m.threshold = alien::followerThresholds[i];
            menuValid = menuValid && m.valid() && alien::followerCurveNames[i] != nullptr && alien::followerThresholdNames[i] != nullptr;
            if (i > 0) menuOrdered = menuOrdered && alien::followerCurves[i] > alien::followerCurves[i - 1] && alien::followerThresholds[i] > alien::followerThresholds[i - 1];
        }
        require(menuValid && menuOrdered && std::size(alien::followerCurves) == std::size(alien::followerCurveNames)
                && std::size(alien::followerThresholds) == std::size(alien::followerThresholdNames) && alien::followerCurves[2] == 0.0f && alien::followerThresholds[0] == 0.0f,
                "the follower menu offers valid, ordered curve and threshold choices, including straight and off");
    }
    auto engine = std::make_unique<ToneEngine>(); alien::ProjectController c(*engine); cmd::CommandEngine commands(c);
    c.pushDocumentToEngine();
    require(commands.execute(cmd::InsertDevice{RackStage::track, 0, 0, deviceEffect("Filter")}).changed, "follower fixture device");
    const auto filter = c.document().tracks[0].plugins.effects[0].instanceId;
    c.markAsNewBaseline();
    const auto before = c.document();
    const auto followerOf = [&]() { return c.document().tracks[0].plugins.macros[2].follower; };
    const cmd::Command on = cmd::SetMacroFollower{RackStage::track, 0, 2, true, 1, 5.0, 150.0, -0.5, 2.0};
    const auto preview = commands.preview(on);
    require(preview.ok && preview.changed && alien::sameContent(before, c.document()) && !c.canUndo(), "SetMacroFollower Preview changes no live state");
    require(commands.execute(on).changed && alien::sameContent(preview.after, c.document()) && c.undoLabel() == "Set macro follower", "SetMacroFollower does what Preview said");
    require(followerOf().on && followerOf().source == c.document().trackId(alien::TrackRole::session, 1).value && followerOf().attackMs == 5.0f
            && followerOf().releaseMs == 150.0f && followerOf().depth == -0.5f && followerOf().gain == 2.0f, "the follower's settings are kept, with the track by its identity");
    require(cmd::describe(c.document(), on).contains("track 2") && alien::toProjectData(c.document()).valid(), "the command describes itself and the project stays valid");
    require(alien::automation_edit::macroLfoPlayback(c.document()).empty(), "a follower on a macro that moves nothing plays nothing");
    require(commands.execute(cmd::MapRackMacro{RackStage::track, 0, 2, filter, "cutoff", 0, 1}).changed, "map the macro");
    {
        const auto played = alien::automation_edit::macroLfoPlayback(c.document());
        require(played.size() == 1 && played[0].macro == 2 && played[0].source == 1 && played[0].follower == followerOf() && !played[0].lfo.on,
                "a follower on a macro that moves something is played, with the track it listens to");
        require(commands.execute(cmd::SetMacroFollower{RackStage::track, 0, 2, true, -1, 5.0, 150.0, 1.0, 2.0}).changed && followerOf().depth == 1.0f
                && followerOf().source == c.document().trackId(alien::TrackRole::session, 1).value, "-1 keeps the track it follows");
        require(commands.execute(cmd::SetMacroLfo{RackStage::track, 0, 2, true, 0, true, 1, 2, 0.5, 0}).changed
                && alien::automation_edit::macroLfoPlayback(c.document()).size() == 1, "an LFO and a follower on one macro are one entry");
        require(commands.execute(cmd::SetMacroLfo{RackStage::track, 0, 2, false, 0, true, 1, 2, 0.5, 0}).changed
                && commands.execute(cmd::SetMacroFollower{RackStage::track, 0, 2, false, -1, 5.0, 150.0, 1.0, 2.0}).changed
                && alien::automation_edit::macroLfoPlayback(c.document()).empty(), "turning both off plays nothing");
    }
    {   // PARITY-34 part 5: a follower can listen to a return or the master as well as a Session track.
        const auto followed = [&]() { return alien::automation_edit::macroLfoPlayback(c.document()); };
        require(commands.execute(cmd::SetMacroFollower{RackStage::track, 0, 2, true, alien::returnFollowBase + 2, 5.0, 150.0, 0.5, 1.0}).changed
                && followerOf().source == c.document().trackId(alien::TrackRole::returnTrack, 2).value
                && followed().size() == 1 && followed()[0].source == alien::maxSessionTracks + 2, "a follower can listen to a return, which plays after the Session tracks' slots");
        require(commands.execute(cmd::SetMacroFollower{RackStage::track, 0, 2, true, alien::masterFollow, 5.0, 150.0, 0.5, 1.0}).changed
                && followerOf().source == c.document().trackId(alien::TrackRole::master, 0).value
                && followed().size() == 1 && followed()[0].source == alien::maxSessionTracks + alien::maxReturns, "or the master, which plays last");
        require(commands.execute(cmd::SetMacroFollower{RackStage::track, 0, 2, true, -1, 9.0, 150.0, 0.5, 1.0}).changed
                && followerOf().source == c.document().trackId(alien::TrackRole::master, 0).value, "-1 keeps a master that is being followed");
        require(commands.execute(cmd::SetMacroFollower{RackStage::track, 0, 2, true, 1, 5.0, 150.0, 0.5, 1.0}).changed && followed()[0].source == 1, "and it can go back to a Session track");
        for (const int bad : {alien::returnFollowBase + alien::maxReturns, alien::returnFollowBase - 1, alien::masterFollow + 1})
            require(!commands.preview(cmd::SetMacroFollower{RackStage::track, 0, 2, true, bad, 5.0, 150.0, 0.5, 1.0}).ok, "a return that is not there, or a number that names nothing, is refused");
    }
    {   // REQ-29: a follower retargeted to one chosen parameter, as one batch and one Undo step
        // Macro 2 already moves the cutoff.
        const auto baseline = c.document();
        const auto macroNow = [&]() -> const alien::RackMacro& { return c.document().tracks[0].plugins.macros[2]; };
        const auto edits = alien::macro_modulate::followerOnParameter(RackStage::track, 0, 2, macroNow().targets, macroNow().follower, 0, filter, "mix", 0.4f);
        require(commands.batch(edits, "Move a parameter with a follower").ok, "the follower batch applies");
        require(macroNow().targets == std::vector<alien::MacroTarget>{{filter, "mix", 0.0f, 1.0f}} && macroNow().follower.on && macroNow().value == 0.4f
                && macroNow().follower.source == c.document().trackId(alien::TrackRole::session, 0).value,
                "the follower moves only the chosen parameter, from where it was, listening to the chosen track");
        const auto again = alien::macro_modulate::followerOnParameter(RackStage::track, 0, 2, macroNow().targets, macroNow().follower, -1, filter, "mix", 0.9f);
        require(again.size() == 1 && std::holds_alternative<cmd::SetMacroFollower>(again[0]), "choosing the same parameter again only turns the follower on");
        require(c.undo() && alien::sameContent(baseline, c.document()), "one Undo puts the old mapping and knob back");
    }
    {   // REQ-29: picking the macro that will modulate a parameter never disturbs what the other macros move
        using alien::macro_modulate::macroFor;
        std::array<alien::RackMacro, alien::rackMacroCount> macros{};
        macros[0].targets = {{filter, "cutoff", 0, 1}};
        macros[1].targets = {{filter, "mix", 0, 1}, {filter, "resonance", 0, 1}};
        macros[2].lfo.on = true;
        const auto sole = macroFor(RackStage::track, 0, macros, filter, "cutoff");
        require(sole.macro == 0 && sole.release.empty(), "a macro that moves only this parameter is reused");
        const auto shared = macroFor(RackStage::track, 0, macros, filter, "mix");
        require(shared.macro == 3 && shared.release.size() == 1 && std::get<cmd::UnmapRackMacro>(shared.release[0]).macro == 1,
                "a shared macro keeps its other targets: the parameter moves to a free macro");
        const auto fresh = macroFor(RackStage::track, 0, macros, filter, "drive");
        require(fresh.macro == 3 && fresh.release.empty(), "an unmapped parameter takes the first free macro, not one with a modulator on");
        for (auto& m : macros) m.lfo.on = true;
        require(macroFor(RackStage::track, 0, macros, filter, "drive").macro == -1 && macroFor(RackStage::track, 0, macros, filter, "mix").release.empty(),
                "with no free macro nothing is picked and nothing is unmapped");
    }
    for (const cmd::Command& bad : {cmd::Command{cmd::SetMacroFollower{RackStage::track, 0, 2, true, 99, 5, 150, 0.5, 1}}, cmd::Command{cmd::SetMacroFollower{RackStage::track, 0, 2, true, 1, 0, 150, 0.5, 1}},
                                    cmd::Command{cmd::SetMacroFollower{RackStage::track, 0, 2, true, 1, 5, 9000, 0.5, 1}}, cmd::Command{cmd::SetMacroFollower{RackStage::track, 0, 2, true, 1, 5, 150, 2, 1}},
                                    cmd::Command{cmd::SetMacroFollower{RackStage::track, 0, 2, true, 1, 5, 150, 0.5, 0}}, cmd::Command{cmd::SetMacroFollower{RackStage::track, 0, 2, true, 1, 5, 150, std::numeric_limits<double>::quiet_NaN(), 1}},
                                    cmd::Command{cmd::SetMacroFollower{RackStage::track, 0, 9, true, 1, 5, 150, 0.5, 1}}, cmd::Command{cmd::SetMacroFollower{RackStage::track, 0, 5, true, -1, 5, 150, 0.5, 1}}}) {
        const auto result = commands.preview(bad);
        require(!result.ok && result.error.isNotEmpty(), "a follower setting that is out of range, a track that is not there, or a follower with no track is refused");
    }
    {
        juce::String error;
        const auto parsed = cmd::parse(cmd::name(on), juce::JSON::parse(juce::JSON::toString(cmd::arguments(on))), error);
        require(parsed && std::get_if<cmd::SetMacroFollower>(&*parsed) != nullptr && std::get<cmd::SetMacroFollower>(*parsed).track == 1 && std::get<cmd::SetMacroFollower>(*parsed).depth == -0.5, "SetMacroFollower round-trips through its script form");
        require(!cmd::parse("SetMacroFollower", juce::JSON::parse(R"({"stage": "track", "rack": 0, "macro": 2, "on": true})"), error), "a script that leaves out the follower's settings is refused");
    }
    {   // PARITY-34 part 3: the curve and threshold go through the command, Undo, and the script form
        const cmd::Command shaped = cmd::SetMacroFollower{RackStage::track, 0, 2, true, 1, 5.0, 150.0, -0.5, 2.0, 0.5, 0.25};
        const auto shapedPreview = commands.preview(shaped);
        require(shapedPreview.ok && commands.execute(shaped).changed && alien::sameContent(shapedPreview.after, c.document()) && followerOf().curve == 0.5f && followerOf().threshold == 0.25f,
                "SetMacroFollower keeps a curve and threshold, as Preview said");
        require(c.undo() && followerOf().curve == 0.0f && followerOf().threshold == 0.0f, "Undo takes the curve and threshold back");
        for (const cmd::Command& bad : {cmd::Command{cmd::SetMacroFollower{RackStage::track, 0, 2, true, 1, 5, 150, 0.5, 1, 1.5, 0}}, cmd::Command{cmd::SetMacroFollower{RackStage::track, 0, 2, true, 1, 5, 150, 0.5, 1, 0, 0.95}},
                                        cmd::Command{cmd::SetMacroFollower{RackStage::track, 0, 2, true, 1, 5, 150, 0.5, 1, std::numeric_limits<double>::quiet_NaN(), 0}}})
            require(!commands.preview(bad).ok, "a curve or threshold out of range is refused");
        juce::String error;
        const auto parsed = cmd::parse(cmd::name(shaped), juce::JSON::parse(juce::JSON::toString(cmd::arguments(shaped))), error);
        require(parsed && std::get<cmd::SetMacroFollower>(*parsed).curve == 0.5 && std::get<cmd::SetMacroFollower>(*parsed).threshold == 0.25, "the curve and threshold round-trip through the script form");
        const auto older = cmd::parse("SetMacroFollower", juce::JSON::parse(R"({"stage": "track", "rack": 0, "macro": 2, "on": true, "track": 1, "attackMs": 5, "releaseMs": 150, "depth": 0.5, "gain": 1})"), error);
        require(older && std::get<cmd::SetMacroFollower>(*older).curve == 0.0 && std::get<cmd::SetMacroFollower>(*older).threshold == 0.0, "a script from before the curve still parses, with a straight response");
        // PARITY-34 part 4: every curve and threshold the macro menu offers is taken by the command, as one Undo step each.
        for (std::size_t i = 0; i < std::size(alien::followerCurves); ++i) {
            const auto chosen = cmd::SetMacroFollower{RackStage::track, 0, 2, true, 1, 5.0, 150.0, -0.5, 2.0, alien::followerCurves[i], alien::followerThresholds[i]};
            const auto result = commands.execute(chosen);
            require(result.ok && followerOf().curve == alien::followerCurves[i] && followerOf().threshold == alien::followerThresholds[i], "a menu curve and threshold are set by the command");
            if (result.changed) require(c.undo(), "each menu choice is one Undo step");
        }
    }
    require(commands.execute(on).changed, "turn the follower on again to save it");
    {
        auto data = std::make_unique<alien::SessionProjectData>(alien::toProjectData(c.document()));
        auto restored = std::make_unique<alien::SessionProjectData>();
        juce::String error;
        require(alien::parseSessionProject(alien::serializeSessionProject(*data), *restored, error) && restored->plugins[0].macros[2].follower == followerOf(), "the follower is saved with the project");
    }
}

// PARITY-34 (format 153): the formula remapper and the Shaper on a rack macro: the maths, the commands (Preview, Undo,
// refusals), what is saved, and what the engine is given to play.
static void macroShaperFormulaChecks() {
    using alien::MacroFormula;
    using alien::RackStage;
    const auto run = [](const char* text, float x, double t = 0.0, double s = 0.0) {
        const auto program = MacroFormula::compile(text);
        require(program.ok, text);
        return MacroFormula::run(program, x, t, s);
    };
    require(std::abs(run("x*x", 0.5f) - 0.25f) < 1e-6f && std::abs(run("1-x", 0.25f) - 0.75f) < 1e-6f, "a formula bends the value");
    require(std::abs(run("1+2*3-4/2", 0.0f) - 1.0f) < 1e-6f && std::abs(run("2^3^2/512", 0.0f) - 1.0f) < 1e-6f && std::abs(run("-x+1", 0.25f) - 0.75f) < 1e-6f,
            "operators keep their usual order; ^ binds right to left; minus negates");
    require(std::abs(run("abs(x*2-1)", 0.25f) - 0.5f) < 1e-6f && std::abs(run("clamp(x*2,0.2,0.6)", 0.5f) - 0.6f) < 1e-6f
            && std::abs(run("max(x,min(0.9,t))", 0.1f, 0.5) - 0.5f) < 1e-6f && std::abs(run("fract(t)", 0.0f, 2.25) - 0.25f) < 1e-6f
            && std::abs(run("floor(x*4)/4", 0.6f) - 0.5f) < 1e-6f && std::abs(run("s/10", 0.0f, 0.0, 5.0) - 0.5f) < 1e-6f, "functions and the beat and seconds clocks work");
    require(run("x*5", 0.5f) == 1.0f && run("x-5", 0.5f) == 0.0f && run("1/0", 0.7f) == 0.7f && run("sqrt(x-1)", 0.7f) == 0.7f, "the result stays in 0 to 1, and a result that is not a number leaves the value");
    for (const char* bad : {"", "x+", "(x", "x)", "foo(x)", "sin(x,1)", "min(x)", "y", "x $ 1", "1..2", "x x"})
        require(!MacroFormula::compile(bad).ok, "a broken formula is not compiled");
    require(!MacroFormula::compile(std::string(121, 'x')).ok && !MacroFormula::compile("((((((((((((((((((((x))))))))))))))))))))").ok == false, "length is limited; brackets alone do not use the stack");
    {
        std::string deep = "x";
        for (int i = 0; i < alien::maxFormulaStack + 2; ++i) deep = "x+(" + deep + ")";
        require(!MacroFormula::compile(deep).ok, "a formula that would nest past the stack is refused");
    }
    {
        alien::MacroShaper sh; sh.on = true; sh.count = 4; sh.steps = {-1.0f, 0.0f, 0.5f, 1.0f}; sh.division = 4; sh.depth = 1.0f;   // 4 beats a pass
        require(sh.valid() && sh.level(0.0) == -1.0f && sh.level(1.0) == 0.0f && sh.level(2.5) == 0.5f && sh.level(3.9) == 1.0f && sh.level(4.0) == -1.0f && sh.level(-0.5) == 1.0f,
                "each step holds for its share of a pass, and the pass repeats (also before the start)");
        sh.smooth = 1.0f;
        require(std::abs(sh.level(0.5) - -0.5f) < 1e-5f && std::abs(sh.level(3.5) - 0.0f) < 1e-5f, "smoothing glides to the next step, round to the first at the end");
        sh.smooth = 0.0f; sh.phase = 0.25f;
        require(sh.level(0.0) == 0.0f, "the phase shifts where the pass starts");
        sh.depth = 0.5f; sh.phase = 0.0f;
        require(std::abs(sh.apply(0.5f, 3.9) - 1.0f) < 1e-6f && sh.apply(0.5f, 0.0) == 0.0f, "it adds to the knob, kept in 0 to 1");
        sh.count = 1;
        require(!sh.valid(), "one step is not a shape");
        sh.count = 4; sh.steps[2] = 2.0f;
        require(!sh.valid(), "a step over 1 is not valid");
    }

    auto engine = std::make_unique<ToneEngine>(); alien::ProjectController c(*engine); cmd::CommandEngine commands(c);
    c.pushDocumentToEngine();
    require(commands.execute(cmd::InsertDevice{RackStage::track, 0, 0, deviceEffect("Filter")}).changed, "shaper fixture device");
    const auto filter = c.document().tracks[0].plugins.effects[0].instanceId;
    require(commands.execute(cmd::MapRackMacro{RackStage::track, 0, 4, filter, "cutoff", 0, 1}).changed, "map the macro");
    c.markAsNewBaseline();
    const auto before = c.document();
    const auto& macro = [&]() -> const alien::RackMacro& { return c.document().tracks[0].plugins.macros[4]; };
    const cmd::Command shaper = cmd::SetMacroShaper{RackStage::track, 0, 4, true, "1,-1,0.5,-0.5", 3, 0.75, 0.5, 0.25};
    const auto preview = commands.preview(shaper);
    require(preview.ok && preview.changed && alien::sameContent(before, c.document()) && !c.canUndo(), "SetMacroShaper Preview changes no live state");
    require(commands.execute(shaper).changed && alien::sameContent(preview.after, c.document()) && c.undoLabel() == "Set macro Shaper", "SetMacroShaper does what Preview said");
    require(macro().shaper.on && macro().shaper.count == 4 && macro().shaper.steps[0] == 1.0f && macro().shaper.steps[3] == -0.5f && macro().shaper.division == 3
            && macro().shaper.depth == 0.75f && macro().shaper.smooth == 0.5f && macro().shaper.phase == 0.25f, "the Shaper's settings are kept");
    require(!commands.execute(cmd::SetMacroShaper{RackStage::track, 0, 4, true, "1", 3, 0.5, 0, 0}).ok && !commands.execute(cmd::SetMacroShaper{RackStage::track, 0, 4, true, "1,x", 3, 0.5, 0, 0}).ok
            && !commands.execute(cmd::SetMacroShaper{RackStage::track, 0, 4, true, "1,2", 3, 0.5, 0, 0}).ok && !commands.execute(cmd::SetMacroShaper{RackStage::track, 0, 4, true, "1,0", 9, 0.5, 0, 0}).ok
            && !commands.execute(cmd::SetMacroShaper{RackStage::track, 0, 4, true, "0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0", 3, 0.5, 0, 0}).ok, "one step, a word, a step over 1, a division past 7 and 17 steps are refused");
    const cmd::Command formula = cmd::SetMacroFormula{RackStage::track, 0, 4, true, "1-x"};
    require(commands.execute(formula).changed && c.undoLabel() == "Set macro formula" && macro().formula.on && macro().formula.text == "1-x", "SetMacroFormula keeps the text");
    require(!commands.execute(cmd::SetMacroFormula{RackStage::track, 0, 4, true, "x+"}).ok && !commands.execute(cmd::SetMacroFormula{RackStage::track, 0, 4, true, ""}).ok, "a broken formula is refused");
    const auto played = alien::automation_edit::macroLfoPlayback(c.document());
    require(played.size() == 1 && played[0].shaper == macro().shaper && played[0].formula == macro().formula && played[0].formulaProgram.ok, "both are played, the formula already compiled");
    {
        auto data = std::make_unique<alien::SessionProjectData>(alien::toProjectData(c.document()));
        auto restored = std::make_unique<alien::SessionProjectData>();
        juce::String error;
        const auto text = alien::serializeSessionProject(*data);
        require(alien::parseSessionProject(text, *restored, error) && restored->plugins[0].macros[4].shaper == macro().shaper && restored->plugins[0].macros[4].formula == macro().formula,
                "the Shaper and formula are saved with the project");
        auto old = juce::JSON::parse(text); old.getDynamicObject()->setProperty("version", 153);
        require(!alien::parseSessionProject(juce::JSON::toString(old), *restored, error) && error.contains("155"), "an older format cannot hold them");
    }
    c.undo();
    require(!macro().formula.on && macro().shaper.on, "Undo takes the formula off first");
    c.undo();
    require(alien::sameContent(before, c.document()), "and the Shaper off");
    std::puts("PASS: macro Shaper and formula remapper are commands, saved with the project");
}
