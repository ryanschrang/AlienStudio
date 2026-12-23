#pragma once
#include "PianoRollGroove.h"
// SetLivePreset and SetLaunchQuantization: the live synth sound and the Session launch timing as commands. The
// Devices page and the Session header's Beat/Bar box run them.
static void projectSettingCommandChecks() {
    auto engine = std::make_unique<ToneEngine>();
    alien::ProjectController c(*engine);
    cmd::CommandEngine commands(c);
    c.pushDocumentToEngine();
    c.markAsNewBaseline();
    const auto& d = c.document();

    // The live sound.
    {
        const auto before = c.document();
        const auto history = historyOf(c);
        const int other = d.livePreset == 2 ? 3 : 2;
        const cmd::SetLivePreset set{other};
        const auto preview = commands.preview(cmd::Command{set});
        require(preview.ok && preview.changed && alien::sameContent(before, c.document()) && historyOf(c) == history && engine->preset.load() == before.livePreset,
                "SetLivePreset Preview changes no live state");
        const auto result = commands.execute(set);
        require(result.ok && result.changed && alien::sameContent(preview.after, c.document()) && d.livePreset == other && engine->preset.load() == other
                && c.undoLabel() == "Change live sound", "SetLivePreset does what Preview said, and the engine plays the sound");
        const auto same = commands.execute(set);
        require(same.ok && !same.changed && c.undoLabel() == "Change live sound" && c.undo() && alien::sameContent(before, c.document())
                && engine->preset.load() == before.livePreset, "the same sound again is no edit, and Undo brings the old one back");
        require(c.redo() && d.livePreset == other && engine->preset.load() == other && c.undo(), "Redo plays it again");
        for (const int bad : {-1, alien::presetCount}) {
            const auto refused = commands.execute(cmd::SetLivePreset{bad});
            require(!refused.ok && refused.error.contains("Synth presets are numbered") && !commands.preview(cmd::Command{cmd::SetLivePreset{bad}}).ok, "a preset that is not there is refused");
        }
        c.setExternalBusy(true);
        const auto busy = commands.execute(set);
        c.setExternalBusy(false);
        require(!busy.ok && busy.error.contains("busy") && alien::sameContent(before, c.document()), "a busy project refuses, and refusals change nothing");
    }

    // The Session launch timing: the next beat (4 steps) or the next bar (16).
    {
        const auto before = c.document();
        const int other = d.launchQuantizationSteps == 4 ? 16 : 4;
        const cmd::SetLaunchQuantization set{other};
        const auto preview = commands.preview(cmd::Command{set});
        require(preview.ok && preview.changed && alien::sameContent(before, c.document()) && engine->launchQuantizationSteps.load() == before.launchQuantizationSteps,
                "SetLaunchQuantization Preview changes no live state");
        const auto result = commands.execute(set);
        require(result.ok && result.changed && alien::sameContent(preview.after, c.document()) && d.launchQuantizationSteps == other
                && engine->launchQuantizationSteps.load() == other && c.undoLabel() == "Change launch timing", "SetLaunchQuantization does what Preview said");
        require(!commands.execute(set).changed && c.undo() && alien::sameContent(before, c.document())
                && engine->launchQuantizationSteps.load() == before.launchQuantizationSteps && c.redo() && c.undo(), "it is one Undo step");
        for (const int bad : {0, 8, 32}) {
            const auto refused = commands.execute(cmd::SetLaunchQuantization{bad});
            require(!refused.ok && refused.error.contains("4 steps") && !refused.changed, "only a beat or a bar is a launch timing");
        }
        require(alien::sameContent(before, c.document()), "refusals change nothing");
    }

    // Script form.
    juce::String error;
    for (const cmd::Command command : {cmd::Command{cmd::SetLivePreset{3}}, cmd::Command{cmd::SetLaunchQuantization{4}}}) {
        const auto parsed = cmd::parse(cmd::name(command), juce::JSON::parse(juce::JSON::toString(cmd::arguments(command))), error);
        require(parsed && juce::JSON::toString(cmd::arguments(*parsed)) == juce::JSON::toString(cmd::arguments(command)) && parsed->index() == command.index(), "the project setting commands round-trip through JSON");
    }
    require(!cmd::parse("SetLivePreset", juce::JSON::parse(R"({"preset": 1.5})"), error) && error.contains("whole-number"), "a preset is a whole number");
    require(cmd::describe(c.document(), cmd::SetLivePreset{0}).contains(alien::presetNames[0]), "SetLivePreset names the sound");
    require(cmd::describe(c.document(), cmd::SetLaunchQuantization{4}).contains("beat") && cmd::describe(c.document(), cmd::SetLaunchQuantization{16}).contains("bar"),
            "SetLaunchQuantization says beat or bar");

    // PARITY-15: a saved user patch on the live / step synth.
    {
        const auto before = c.document();
        alien::Patch patch = alien::presets[0];
        patch.cutoff = 1234;
        patch.attack = 0.42;
        const cmd::SetLiveUserPatch set{0, patch};
        const auto preview = commands.preview(cmd::Command{set});
        require(preview.ok && preview.changed && alien::sameContent(before, c.document()) && !engine->liveCustomPatch.consume(patch),
                "SetLiveUserPatch Preview changes no live state");
        const auto result = commands.execute(set);
        require(result.ok && result.changed && d.liveUsesCustom && d.livePreset == 0 && d.liveCustomPatch.cutoff == 1234
                && c.undoLabel() == "Change live sound", "SetLiveUserPatch stores the custom patch");
        alien::Patch heard{};
        require(engine->liveCustomPatch.consume(heard) && heard.cutoff == 1234 && heard.attack == 0.42,
                "the engine plays the custom live patch");
        const auto again = commands.execute(set);
        require(again.ok && !again.changed, "the same custom patch again is no edit");
        require(c.undo() && alien::sameContent(before, c.document()) && !engine->liveCustomPatch.consume(heard),
                "Undo restores the factory live sound");
        require(c.redo() && d.liveUsesCustom && engine->liveCustomPatch.consume(heard) && heard.cutoff == 1234 && c.undo(),
                "Redo restores the custom patch");
        require(commands.execute(cmd::SetLivePreset{2}).changed && !d.liveUsesCustom && !engine->liveCustomPatch.consume(heard)
                && d.livePreset == 2, "a factory preset clears the custom live patch");
        require(c.undo(), "undo factory after custom");
        juce::String error;
        const auto parsed = cmd::parse(cmd::name(cmd::Command{set}), juce::JSON::parse(juce::JSON::toString(cmd::arguments(cmd::Command{set}))), error);
        require(parsed && parsed->index() == cmd::Command{set}.index(), "SetLiveUserPatch round-trips through JSON");
        const auto bad = commands.execute(cmd::SetLiveUserPatch{-1, patch});
        require(!bad.ok && bad.error.contains("factory base"), "a bad base is refused");
        {   // INST-04: an additive patch's harmonic levels travel in the script form and are refused when malformed.
            auto organ = alien::presets[28]; organ.addLevels = {1.0f, 0.5f, 0.0f, 0.25f, 0.0f, 0.0f, 0.0f, 0.125f};
            const cmd::Command withLevels{cmd::SetLiveUserPatch{28, organ}};
            const auto text = juce::JSON::toString(cmd::arguments(withLevels));
            const auto again = cmd::parse(cmd::name(withLevels), juce::JSON::parse(text), error);
            require(again && juce::JSON::toString(cmd::arguments(*again)) == text && std::get<cmd::SetLiveUserPatch>(*again).patch.addLevels == organ.addLevels,
                    "SetLiveUserPatch keeps the harmonic levels through JSON");
            auto broken = juce::JSON::parse(text);
            broken.getDynamicObject()->setProperty("addLevels", juce::Array<juce::var>{0.5, 0.5});
            require(!cmd::parse(cmd::name(withLevels), broken, error) && error.contains("addLevels"), "two levels are refused");
        }

        {   // INST-05: a struck patch's material travels in the script form and is refused out of range.
            int modalBase = 0;
            while (alien::presets[static_cast<std::size_t>(modalBase)].waveform != alien::Waveform::modal) ++modalBase;
            auto bar = alien::presets[static_cast<std::size_t>(modalBase)]; bar.material = 3;
            const cmd::Command withMaterial{cmd::SetLiveUserPatch{modalBase, bar}};
            const auto text = juce::JSON::toString(cmd::arguments(withMaterial));
            const auto again = cmd::parse(cmd::name(withMaterial), juce::JSON::parse(text), error);
            require(again && juce::JSON::toString(cmd::arguments(*again)) == text && std::get<cmd::SetLiveUserPatch>(*again).patch.material == 3,
                    "SetLiveUserPatch keeps the material through JSON");
            auto broken = juce::JSON::parse(text);
            broken.getDynamicObject()->setProperty("material", 9);
            require(!cmd::parse(cmd::name(withMaterial), broken, error) && error.contains("material"), "a material out of range is refused");
        }

        {   // INST-09: the layer travels in the script form and is refused out of range.
            int layered = 0;
            while (alien::presets[static_cast<std::size_t>(layered)].layerWave == 0) ++layered;
            auto wide = alien::presets[static_cast<std::size_t>(layered)]; wide.layerWave = 2; wide.layerSemitones = -7.0; wide.layerMix = 0.75;
            const cmd::Command withLayer{cmd::SetLiveUserPatch{layered, wide}};
            const auto text = juce::JSON::toString(cmd::arguments(withLayer));
            const auto again = cmd::parse(cmd::name(withLayer), juce::JSON::parse(text), error);
            require(again && juce::JSON::toString(cmd::arguments(*again)) == text && std::get<cmd::SetLiveUserPatch>(*again).patch.layerWave == 2
                    && std::get<cmd::SetLiveUserPatch>(*again).patch.layerMix == 0.75, "SetLiveUserPatch keeps the layer through JSON");
            auto broken = juce::JSON::parse(text);
            broken.getDynamicObject()->setProperty("layerWave", 7);
            require(!cmd::parse(cmd::name(withLayer), broken, error) && error.contains("layerWave"), "a layer wave out of range is refused");
        }

        {   // PARITY-15: filter resonance and envelope travel in the script form and need project format 145.
            auto shaped = alien::presets[3]; shaped.resonance = 0.5; shaped.filterEnv = -2.0; shaped.filterDecay = 0.75; shaped.filterSustain = 0.25;
            const cmd::Command withFilter{cmd::SetLiveUserPatch{3, shaped}};
            const auto again = cmd::parse(cmd::name(withFilter), juce::JSON::parse(juce::JSON::toString(cmd::arguments(withFilter))), error);
            const auto* back = again ? std::get_if<cmd::SetLiveUserPatch>(&*again) : nullptr;
            require(back != nullptr && back->patch.resonance == 0.5 && back->patch.filterEnv == -2.0 && back->patch.filterDecay == 0.75
                    && back->patch.filterSustain == 0.25, "SetLiveUserPatch keeps the filter settings through JSON");
            require(commands.execute(withFilter).changed, "apply the filtered patch");
            const auto saved = alien::serializeSessionProject(alien::toProjectData(c.document()));
            alien::SessionProjectData parsed; juce::String why;
            require(alien::parseSessionProject(saved, parsed, why) && parsed.synthPatch.resonance == 0.5 && parsed.synthPatch.filterEnv == -2.0,
                    "the project keeps the filter settings");
            auto early = juce::JSON::parse(saved);
            early.getDynamicObject()->setProperty("version", 144);
            why.clear();
            require(!alien::parseSessionProject(juce::JSON::toString(early), parsed, why) && why.contains("145"),
                    "filter settings before format 145 are refused");
            require(c.undo(), "undo the filtered patch");
        }

        {   // PARITY-15: the LFOs and matrix travel in the script form and need project format 146.
            auto moving = alien::presets[3]; moving.modSource1 = 1; moving.modTarget1 = 2; moving.modAmount1 = -0.25; moving.lfo1Rate = 7.0;
            const cmd::Command withMatrix{cmd::SetLiveUserPatch{3, moving}};
            const auto again = cmd::parse(cmd::name(withMatrix), juce::JSON::parse(juce::JSON::toString(cmd::arguments(withMatrix))), error);
            const auto* back = again ? std::get_if<cmd::SetLiveUserPatch>(&*again) : nullptr;
            require(back != nullptr && back->patch.modSource1 == 1 && back->patch.modAmount1 == -0.25 && back->patch.lfo1Rate == 7.0,
                    "SetLiveUserPatch keeps the matrix through JSON");
            require(commands.execute(withMatrix).changed, "apply the modulated patch");
            const auto saved = alien::serializeSessionProject(alien::toProjectData(c.document()));
            alien::SessionProjectData parsed; juce::String why;
            require(alien::parseSessionProject(saved, parsed, why) && parsed.synthPatch.modTarget1 == 2, "the project keeps the matrix");
            auto early = juce::JSON::parse(saved);
            early.getDynamicObject()->setProperty("version", 145);
            why.clear();
            require(!alien::parseSessionProject(juce::JSON::toString(early), parsed, why) && why.contains("146"),
                    "a matrix before format 146 is refused");
            require(c.undo(), "undo the modulated patch");
        }

        {   // PARITY-15: the synth's effects travel with the patch and need project format 147.
            auto wet = alien::presets[3]; wet.fxDrive = 0.5; wet.fxChorus = 0.25;
            require(commands.execute(cmd::SetLiveUserPatch{3, wet}).changed, "apply the patch with effects");
            const auto saved = alien::serializeSessionProject(alien::toProjectData(c.document()));
            alien::SessionProjectData parsed; juce::String why;
            require(alien::parseSessionProject(saved, parsed, why) && parsed.synthPatch.fxDrive == 0.5 && parsed.synthPatch.fxChorus == 0.25,
                    "the project keeps the effects");
            auto early = juce::JSON::parse(saved);
            early.getDynamicObject()->setProperty("version", 146);
            why.clear();
            require(!alien::parseSessionProject(juce::JSON::toString(early), parsed, why) && why.contains("147"),
                    "effects before format 147 are refused");
            require(c.undo(), "undo the patch with effects");
        }

        {   // INST-04: an operator FM patch keeps its routing, feedback and operators, and needs project format 157.
            int base = 0;
            while (alien::presets[static_cast<std::size_t>(base)].waveform != alien::Waveform::operators) ++base;
            auto edited = alien::presets[static_cast<std::size_t>(base)];
            edited.fmAlgorithm = 13; edited.fmFeedback = 0.625; edited.fmOps[5] = {7.5, -12.0, 0.25, 0.5, 1.5, 0.75, 2.5};
            const cmd::Command withOperators = cmd::SetLiveUserPatch{base, edited};
            const auto again = cmd::parse(cmd::name(withOperators), juce::JSON::parse(juce::JSON::toString(cmd::arguments(withOperators))), error);
            const auto* back = again ? std::get_if<cmd::SetLiveUserPatch>(&*again) : nullptr;
            require(back != nullptr && back->patch.fmAlgorithm == 13 && back->patch.fmFeedback == 0.625 && back->patch.fmOps == edited.fmOps,
                    "SetLiveUserPatch keeps the operators through JSON");
            require(commands.execute(withOperators).changed, "apply the operator patch");
            const auto saved = alien::serializeSessionProject(alien::toProjectData(c.document()));
            alien::SessionProjectData parsed; juce::String why;
            require(alien::parseSessionProject(saved, parsed, why) && parsed.synthPatch.fmOps == edited.fmOps
                    && parsed.synthPatch.fmAlgorithm == 13 && parsed.synthPatch.fmFeedback == 0.625, "the project keeps the operators");
            auto early = juce::JSON::parse(saved);
            early.getDynamicObject()->setProperty("version", 156);
            why.clear();
            require(!alien::parseSessionProject(juce::JSON::toString(early), parsed, why) && why.contains("157"),
                    "operators before format 157 are refused");
            auto broken = juce::JSON::parse(saved);
            broken.getProperty("synthPatch", {}).getDynamicObject()->setProperty("fmOperators", juce::Array<juce::var>{1, 2});
            require(!alien::parseSessionProject(juce::JSON::toString(broken), parsed, why), "a damaged operator list is refused");
            require(c.undo(), "undo the operator patch");
        }

        // Project JSON keeps the custom patch (format 119).
        require(commands.execute(set).changed, "apply custom again for save");
        const auto json = alien::serializeSessionProject(alien::toProjectData(c.document()));
        require(static_cast<int>(juce::JSON::parse(json).getProperty("version", 0)) >= 119
                && juce::JSON::parse(json).hasProperty("synthPatch"), "custom live patch is written in format 119");
        alien::SessionProjectData roundTrip; juce::String loadError;
        const bool loaded = alien::parseSessionProject(json, roundTrip, loadError);
        require(loaded, loadError.isNotEmpty() ? loadError.toRawUTF8() : "custom live patch failed to parse");
        require(roundTrip.synthUsesCustom && roundTrip.synthPatch.cutoff == 1234 && roundTrip.synthPatch.attack == 0.42,
                "parsed project keeps the custom patch");
        const auto restored = alien::fromProjectData(roundTrip);
        require(restored.liveUsesCustom && restored.liveCustomPatch.cutoff == 1234, "document restore keeps the custom patch");
        auto older = juce::JSON::parse(json);
        older.getDynamicObject()->setProperty("version", 118);
        alien::SessionProjectData refused;
        loadError.clear();
        const bool acceptedLegacy = alien::parseSessionProject(juce::JSON::toString(older), refused, loadError);
        require(!acceptedLegacy && loadError.contains("119"), "synthPatch before format 119 is refused");
        require(c.undo() && alien::sameContent(before, c.document()), "leave the project setting suite on the baseline");
    }

    // PARITY-15: a saved user patch on a Session track's synth (format 125).
    {
        require(d.trackCount() >= 2, "the default project has tracks for the track patch checks");
        const auto before = c.document();
        alien::Patch patch = alien::presets[3];
        patch.cutoff = 2345;
        patch.release = 1.5;
        const cmd::SetTrackUserPatch set{1, 3, patch};
        alien::Patch heard{};
        const auto preview = commands.preview(cmd::Command{set});
        require(preview.ok && preview.changed && alien::sameContent(before, c.document()) && !engine->tracks[1].customPatch->consume(heard),
                "SetTrackUserPatch Preview changes no track");
        const auto result = commands.execute(set);
        const auto& track = d.tracks[1].settings;
        require(result.ok && result.changed && track.usesCustomPatch && track.preset == 3 && track.instrument == 0 && track.customPatch.cutoff == 2345
                && c.undoLabel() == "Change track sound", "SetTrackUserPatch stores the patch on the track");
        require(engine->tracks[1].customPatch->consume(heard) && heard.cutoff == 2345 && heard.release == 1.5 && engine->tracks[1].preset.load() == 3
                && !engine->tracks[0].customPatch->consume(heard), "the engine plays the patch on that track only");
        require(cmd::describe(c.document(), cmd::Command{set}).contains(alien::presetNames[3]), "SetTrackUserPatch names its base");
        require(commands.execute(set).ok && !commands.execute(set).changed, "the same patch again is no edit");
        require(c.undo() && alien::sameContent(before, c.document()) && !engine->tracks[1].customPatch->consume(heard),
                "Undo puts the factory sound back");
        require(c.redo() && d.tracks[1].settings.usesCustomPatch && engine->tracks[1].customPatch->consume(heard) && heard.cutoff == 2345,
                "Redo plays the patch again");
        require(commands.execute(cmd::SetTrackSound{1, 4, false}).changed && !d.tracks[1].settings.usesCustomPatch
                && !engine->tracks[1].customPatch->consume(heard), "a factory sound on the track clears its patch");
        require(c.undo() && d.tracks[1].settings.usesCustomPatch, "undo the factory sound");
        require(!commands.execute(cmd::SetTrackUserPatch{1, -1, patch}).ok && !commands.execute(cmd::SetTrackUserPatch{99, 3, patch}).ok,
                "a bad base or track is refused");
        auto wild = patch; wild.cutoff = 1.0e9;
        require(!commands.execute(cmd::SetTrackUserPatch{1, 3, wild}).ok, "an out-of-range value is refused");
        juce::String error;
        const auto parsed = cmd::parse(cmd::name(cmd::Command{set}), juce::JSON::parse(juce::JSON::toString(cmd::arguments(cmd::Command{set}))), error);
        const auto* back = parsed ? std::get_if<cmd::SetTrackUserPatch>(&*parsed) : nullptr;
        require(back != nullptr && back->track == 1 && back->base == 3 && back->patch.cutoff == 2345, "SetTrackUserPatch round-trips through JSON");

        const auto json = alien::serializeSessionProject(alien::toProjectData(c.document()));
        alien::SessionProjectData roundTrip; juce::String loadError;
        require(static_cast<int>(juce::JSON::parse(json).getProperty("version", 0)) >= 125, "a track patch is saved in format 125");
        require(alien::parseSessionProject(json, roundTrip, loadError), loadError.isNotEmpty() ? loadError.toRawUTF8() : "track patch failed to parse");
        require(roundTrip.trackSettings[1].usesCustomPatch && roundTrip.trackSettings[1].customPatch.cutoff == 2345 && !roundTrip.trackSettings[0].usesCustomPatch,
                "the parsed project keeps the track patch");
        const auto restored = alien::fromProjectData(roundTrip);
        require(restored.tracks[1].settings.usesCustomPatch && restored.tracks[1].settings.customPatch.release == 1.5, "the document keeps the track patch");
        auto older = juce::JSON::parse(json);
        older.getDynamicObject()->setProperty("version", 124);
        alien::SessionProjectData refused; loadError.clear();
        require(!alien::parseSessionProject(juce::JSON::toString(older), refused, loadError) && loadError.contains("125"),
                "a track patch before format 125 is refused");
        require(c.undo() && alien::sameContent(before, c.document()), "leave the suite on the baseline");
    }

    // MIDI-05: a groove every MIDI clip on a track plays (format 131).
    {
        const auto before = c.document();
        alien::groove::Template swing;
        swing.grid[1] = {60, -0.2}; swing.grid[3] = {60, -0.2};
        const auto shaper = alien::groove::toClipGroove(swing, {100, 100, 0, 100, 5});
        const cmd::SetTrackGroove set{1, shaper};
        (void)engine->trackGrooves[0].consume(); (void)engine->trackGrooves[1].consume();   // the mailboxes hold the project's load
        const auto preview = commands.preview(cmd::Command{set});
        require(preview.ok && preview.changed && alien::sameContent(before, c.document()) && engine->trackGrooves[1].consume() == nullptr,
                "SetTrackGroove Preview changes no track");
        const auto result = commands.execute(set);
        require(result.ok && result.changed && d.tracks[1].settings.grooveRef() == shaper && c.undoLabel() == "Set track groove", "SetTrackGroove stores the groove on the track");
        const auto* published = engine->trackGrooves[1].consume();
        require(published != nullptr && *published == shaper && engine->trackGrooves[0].consume() == nullptr, "the engine gets the groove for that track only");
        require(cmd::describe(c.document(), cmd::Command{set}).contains("groove") && !commands.execute(set).changed, "the same groove again is no edit");
        require(c.undo() && alien::sameContent(before, c.document()) && engine->trackGrooves[1].consume() != nullptr, "Undo takes the groove off");
        require(c.redo() && d.tracks[1].settings.grooveRef() == shaper, "Redo puts it back");
        auto wild = shaper; wild.amount = 400;
        require(!commands.execute(cmd::SetTrackGroove{1, wild}).ok && !commands.execute(cmd::SetTrackGroove{99, shaper}).ok, "a bad groove or track is refused");
        juce::String error;
        const auto parsed = cmd::parse(cmd::name(cmd::Command{set}), juce::JSON::parse(juce::JSON::toString(cmd::arguments(cmd::Command{set}))), error);
        const auto* back = parsed ? std::get_if<cmd::SetTrackGroove>(&*parsed) : nullptr;
        require(back != nullptr && back->track == 1 && back->groove == shaper, "SetTrackGroove round-trips through JSON");
        auto broken = juce::JSON::parse(juce::JSON::toString(cmd::arguments(cmd::Command{set})));
        broken.getDynamicObject()->setProperty("groove", 3);
        require(!cmd::parse(cmd::name(cmd::Command{set}), broken, error) && error.contains("groove"), "a script without a real groove is refused");

        const auto json = alien::serializeSessionProject(alien::toProjectData(c.document()));
        alien::SessionProjectData roundTrip; juce::String loadError;
        require(static_cast<int>(juce::JSON::parse(json).getProperty("version", 0)) >= 131, "a track groove is saved in format 131");
        require(alien::parseSessionProject(json, roundTrip, loadError), loadError.isNotEmpty() ? loadError.toRawUTF8() : "track groove failed to parse");
        require(roundTrip.trackSettings[1].grooveRef() == shaper && !roundTrip.trackSettings[0].grooveRef().on(), "the parsed project keeps the track groove");
        require(alien::fromProjectData(roundTrip).tracks[1].settings.grooveRef() == shaper, "the document keeps the track groove");
        auto older = juce::JSON::parse(json);
        older.getDynamicObject()->setProperty("version", 130);
        alien::SessionProjectData refused; loadError.clear();
        require(!alien::parseSessionProject(juce::JSON::toString(older), refused, loadError) && loadError.contains("131"), "a track groove before format 131 is refused");
        require(c.undo() && alien::sameContent(before, c.document()), "leave the suite on the baseline");
    }
}
