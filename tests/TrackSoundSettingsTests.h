#pragma once
// SetTrackDrum and SetTrackStrings (INST-06, INST-05): a Session track's drum and string settings, as one Undo step
// each, heard by the engine at once and saved in format 59. ToneEngineTests plays them; SessionViewTests has the menu.
static void trackSoundSettingsChecks() {
    auto engine = std::make_unique<ToneEngine>();
    alien::ProjectController c(*engine);
    cmd::CommandEngine commands(c);
    c.pushDocumentToEngine();
    constexpr int kick = 22, nylon = 32, cello = 35, organ = 9;
    require(commands.execute(cmd::SetTrackSound{0, kick, false}).ok && commands.execute(cmd::SetTrackSound{1, nylon, false}).ok
            && commands.execute(cmd::SetTrackSound{2, organ, false}).ok && commands.execute(cmd::SetTrackSound{3, cello, true}).ok,
            "a drum track, a string track, an organ track and a drum-kit track");
    c.markAsNewBaseline();
    const auto before = c.document();
    const auto& drumTrack = c.document().tracks[0].settings;
    const auto& stringTrack = c.document().tracks[1].settings;
    const auto& live0 = engine->tracks[0];
    const auto& live1 = engine->tracks[1];

    const cmd::SetTrackDrum drum{0, 7, 0.5, 1.5, 0, -1};
    const auto preview = commands.preview(cmd::Command{drum});
    require(preview.ok && preview.changed && alien::sameContent(before, c.document()) && live0.snapshot().drum.isDefault(), "Preview changes nothing, live or saved");
    const auto result = commands.execute(drum);
    require(result.ok && result.changed && alien::sameContent(preview.after, c.document()) && c.undoLabel() == "Set track drum settings",
            "SetTrackDrum does what Preview said, as one Undo step");
    require(drumTrack.drum.tune == 7.0f && drumTrack.drum.decay == 0.5f && drumTrack.drum.noise == 0.0f && drumTrack.drum.tone == -1.0f
            && live0.snapshot().drum == drumTrack.drum, "the track holds the drum settings and the engine plays them");
    require(!commands.execute(drum).changed, "the same settings again change nothing");

    const cmd::SetTrackStrings strings{1, 0.5, 0.3, 4.0, 0.003, 0, 0};
    require(commands.execute(strings).changed && stringTrack.strings.position == 0.5f && stringTrack.strings.ring == 4.0f
            && stringTrack.strings.stiffness == 0.003f && live1.snapshot().strings == stringTrack.strings && c.undoLabel() == "Set track string settings",
            "SetTrackStrings sets the string track's settings, live too");

    // Saved and read back (format 59); a track at the defaults writes nothing.
    {
        const auto json = alien::serializeSessionProject(alien::toProjectData(c.document()));
        require(json.contains("\"tune\"") && json.contains("\"stiffness\"") && json.indexOf("\"drum\"") == json.lastIndexOf("\"drum\""),
                "only the changed tracks write their settings");
        alien::SessionProjectData read; juce::String error;
        require(alien::parseSessionProject(json, read, error) && read.trackSettings[0].drum == drumTrack.drum
                && read.trackSettings[1].strings == stringTrack.strings && read.trackSettings[2].drum.isDefault(), "track sound settings are saved");
        auto bad = juce::JSON::parse(json);
        bad.getProperty("trackSettings", {}).getArray()->getReference(0).getDynamicObject()->getProperty("drum").getDynamicObject()->setProperty("decay", 10.0);
        alien::SessionProjectData rejected;
        require(!alien::parseSessionProject(juce::JSON::toString(bad), rejected, error) && error.contains("drum"), "out-of-range track settings are refused on load");
    }

    require(c.undo() && stringTrack.strings.isDefault() && live1.snapshot().strings.isDefault() && c.undo() && alien::sameContent(before, c.document())
            && live0.snapshot().drum.isDefault() && c.redo() && live0.snapshot().drum.tune == 7.0f, "Undo and Redo, live too");
    require(commands.execute(cmd::SetTrackSound{0, kick + 1, false}).changed && drumTrack.drum.tune == 7.0f, "another drum keeps the settings");
    require(commands.execute(cmd::SetTrackDrum{0}).changed && drumTrack.drum.isDefault()
            && cmd::describe(c.document(), cmd::Command{cmd::SetTrackDrum{0}}).contains("as its preset sounds"), "the defaults reset them");

    const auto says = [&](const cmd::Command& bad, const char* why) {
        const auto refused = commands.execute(bad);
        require(!refused.ok && !refused.changed && refused.error.contains(why), why);
    };
    says(cmd::SetTrackDrum{2, 3}, "does not play one");       // organ
    says(cmd::SetTrackDrum{3, 3}, "does not play one");       // the drum kit
    says(cmd::SetTrackDrum{1, 3}, "does not play one");       // a string
    says(cmd::SetTrackStrings{0, 0.5}, "does not play one");  // a drum
    says(cmd::SetTrackDrum{0, 30}, "24 semitones");
    says(cmd::SetTrackDrum{0, 0, 9}, "0.25 to 4");
    says(cmd::SetTrackStrings{1, 3}, "0.25 to 2");
    says(cmd::SetTrackStrings{1, 1, 0, 1, 0, 0.9}, "pressure and speed");
    says(cmd::SetTrackDrum{99, 1}, "There is no track");
    require(commands.execute(cmd::SetTrackDrum{2}).ok, "defaults are allowed on any track");

    juce::String error;
    const auto parsed = cmd::parse(cmd::name(cmd::Command{strings}), juce::JSON::parse(juce::JSON::toString(cmd::arguments(cmd::Command{strings}))), error);
    require(parsed && std::get<cmd::SetTrackStrings>(*parsed).ring == 4.0 && std::get<cmd::SetTrackStrings>(*parsed).stiffness == 0.003,
            "SetTrackStrings round-trips through its script form");
    const auto partial = cmd::parse("SetTrackDrum", juce::JSON::parse("{\"track\": 0, \"decay\": 2}"), error);
    require(partial && std::get<cmd::SetTrackDrum>(*partial).decay == 2 && std::get<cmd::SetTrackDrum>(*partial).tune == 0
            && std::get<cmd::SetTrackDrum>(*partial).punch == 1, "settings left out of a script keep the preset's own");
    require(cmd::describe(c.document(), cmd::Command{drum}).contains("tune 7.0 semitones"), "it describes itself");
    std::cout << "PASS: Session track drum and string settings" << std::endl;
}

// SetLiveDrum and SetLiveStrings: the live synth's settings, as one Undo step each, heard at once and saved in format 60.
static void liveSoundSettingsChecks() {
    auto engine = std::make_unique<ToneEngine>();
    alien::ProjectController c(*engine);
    cmd::CommandEngine commands(c);
    c.pushDocumentToEngine();
    constexpr int kick = 22, cello = 35, organ = 9;
    require(commands.execute(cmd::SetLivePreset{kick}).ok, "the live synth plays a drum");
    c.markAsNewBaseline();
    const auto before = c.document();
    const auto& d = c.document();
    const cmd::SetLiveDrum drum{-5, 2, 1, 0.5, 1};
    const auto preview = commands.preview(cmd::Command{drum});
    require(preview.ok && preview.changed && alien::sameContent(before, d) && engine->liveSound.drum().isDefault(), "Preview changes nothing, live or saved");
    require(commands.execute(drum).changed && d.liveDrum.tune == -5.0f && d.liveDrum.decay == 2.0f && engine->liveSound.drum() == d.liveDrum
            && c.undoLabel() == "Set live drum settings", "SetLiveDrum sets the live synth's drum, and the engine plays it");
    {   // The engine applies them to the preset it plays.
        const auto& preset = alien::presets[kick];
        const auto patch = engine->liveSound.applied(preset);
        require(std::abs(patch.drumTune - preset.drumTune * std::exp2(-5.0 / 12.0)) < 1e-9 && patch.drumDecay == preset.drumDecay * 2.0,
                "the live synth's preset is played with them");
    }
    {
        const auto json = alien::serializeSessionProject(alien::toProjectData(d));
        alien::SessionProjectData read; juce::String error;
        require(json.contains("\"synthDrum\"") && !json.contains("\"synthStrings\"") && alien::parseSessionProject(json, read, error)
                && read.synthDrum == d.liveDrum && read.synthStrings.isDefault(), "the live synth's settings are saved");
        auto bad = juce::JSON::parse(json);
        bad.getDynamicObject()->getProperty("synthDrum").getDynamicObject()->setProperty("tune", 99.0);
        alien::SessionProjectData rejected;
        require(!alien::parseSessionProject(juce::JSON::toString(bad), rejected, error) && error.contains("live synth"), "out-of-range live settings are refused on load");
        const auto reopened = alien::fromProjectData(read);
        require(reopened.liveDrum == d.liveDrum, "and come back with the project");
    }
    require(c.undo() && alien::sameContent(before, d) && engine->liveSound.drum().isDefault() && c.redo() && engine->liveSound.drum().tune == -5.0f, "Undo and Redo, live too");
    const auto refused = commands.execute(cmd::SetLiveStrings{0.5});
    require(!refused.ok && refused.error.contains("does not play one"), "string settings are refused while the live synth plays a drum");
    require(commands.execute(cmd::SetLivePreset{cello}).ok && commands.execute(cmd::SetLiveStrings{1, 0, 1, 0, 0.3, -0.2}).changed
            && d.liveStrings.pressure == 0.3f && engine->liveSound.strings() == d.liveStrings && d.liveDrum.tune == -5.0f,
            "a string preset takes string settings, and the drum settings are kept");
    require(commands.execute(cmd::SetLivePreset{organ}).ok && !commands.execute(cmd::SetLiveDrum{3}).ok && commands.execute(cmd::SetLiveDrum{}).ok,
            "an organ takes no settings, but they can be reset");
    require(!commands.execute(cmd::SetLiveStrings{1, 0, 1, 0, 0, 0.9}).ok, "out-of-range settings are refused");
    juce::String error;
    const auto parsed = cmd::parse(cmd::name(cmd::Command{drum}), juce::JSON::parse(juce::JSON::toString(cmd::arguments(cmd::Command{drum}))), error);
    require(parsed && std::get<cmd::SetLiveDrum>(*parsed).tune == -5 && std::get<cmd::SetLiveDrum>(*parsed).noise == 0.5, "SetLiveDrum round-trips through its script form");
    const auto partial = cmd::parse("SetLiveStrings", juce::JSON::parse("{\"ring\": 2}"), error);
    require(partial && std::get<cmd::SetLiveStrings>(*partial).ring == 2 && std::get<cmd::SetLiveStrings>(*partial).position == 1, "settings left out keep the preset's own");
    require(cmd::describe(d, cmd::Command{drum}).contains("live synth"), "it describes itself");
    std::cout << "PASS: live synth drum and string settings" << std::endl;
}
