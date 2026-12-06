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
