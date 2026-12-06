#pragma once
// SetRackChannelDrum (INST-06 part 3): a drum-synth channel's drum settings, as one Undo step, saved in format 57.
// RackEngineTests plays them; ChannelRackViewTests has the menu.
static void rackDrumCommandChecks() {
    auto engine = std::make_unique<ToneEngine>();
    alien::ProjectController c(*engine);
    cmd::CommandEngine commands(c);
    c.pushDocumentToEngine();
    const auto& rack = c.document().channelRack;
    constexpr int kick = 22, snare = 23, organ = 9;
    require(commands.execute(cmd::AddRackSynthChannel{kick}).changed, "a drum-synth channel");
    const int channel = rack.channelCount - 1;
    require(commands.execute(cmd::AddRackSynthChannel{organ}).changed, "a synth channel that is not a drum");
    const int organChannel = rack.channelCount - 1;
    require(commands.execute(cmd::AddRackChannel{"kick"}).changed, "a sample channel");
    const int sampleChannel = rack.channelCount - 1;
    c.markAsNewBaseline();
    const auto before = c.document();
    const auto drum = [&] { return rack.channels[static_cast<std::size_t>(channel)].drum; };

    const cmd::SetRackChannelDrum edit{channel, -5, 0.5, 1.5, 0, 1};
    const auto preview = commands.preview(cmd::Command{edit});
    require(preview.ok && preview.changed && alien::sameContent(before, c.document()), "Preview changes nothing");
    const auto result = commands.execute(edit);
    require(result.ok && result.changed && alien::sameContent(preview.after, c.document()) && c.undoLabel() == "Set drum settings",
            "SetRackChannelDrum does what Preview said, as one Undo step");
    require(drum().tune == -5.0f && drum().decay == 0.5f && drum().punch == 1.5f && drum().noise == 0.0f && drum().tone == 1.0f,
            "the channel holds the settings");
    require(!commands.execute(edit).changed, "the same settings again change nothing");

    // Applied to the preset: relative, and only to drums.
    {
        const auto& preset = alien::presets[kick];
        const auto p = drum().applied(preset);
        require(std::abs(p.drumTune - preset.drumTune * std::exp2(-5.0 / 12.0)) < 1e-9 && p.drumDecay == preset.drumDecay * 0.5
                && p.drumNoiseDecay == preset.drumNoiseDecay * 0.5 && p.drumPunch == preset.drumPunch * 1.5 && p.drumNoise == 0.0
                && p.drumColor == preset.drumColor * 2.0, "the settings scale the preset's own values");
        const auto organPatch = drum().applied(alien::presets[organ]);
        require(organPatch.drumTune == alien::presets[organ].drumTune && organPatch.cutoff == alien::presets[organ].cutoff, "presets that are not drums ignore them");
        alien::rack::Drum loud; loud.noise = 2.0f;
        require(loud.applied(alien::presets[snare]).drumNoise == 1.0, "the noise level stays within its range");
    }

    // Saved and read back (format 57); a channel at the defaults writes nothing.
    {
        const auto saved = alien::rack::rackToVar(rack);
        alien::rack::Project read; juce::String error;
        require(alien::rack::rackFromVar(saved, read, error) && read.channels[static_cast<std::size_t>(channel)].drum == drum(), "drum settings are saved");
        const auto json = juce::JSON::toString(saved);
        require(json.contains("\"punch\"") && json.indexOf("\"drum\"") == json.lastIndexOf("\"drum\""), "only the changed channel writes them");
        auto bad = juce::JSON::parse(json);
        for (auto& entry : *bad.getProperty("channels", {}).getArray())
            if (auto* o = entry.getDynamicObject(); o != nullptr && o->hasProperty("drum")) o->getProperty("drum").getDynamicObject()->setProperty("decay", 10.0);
        alien::rack::Project rejected;
        require(!alien::rack::rackFromVar(bad, rejected, error) && error.contains("drum"), "out-of-range drum settings are refused on load");
    }

    require(c.undo() && alien::sameContent(before, c.document()) && c.redo() && drum().tune == -5.0f, "Undo and Redo");
    // Another drum keeps the settings, since they are relative to whichever drum plays.
    require(commands.execute(cmd::SetRackChannelSynth{channel, snare}).changed && drum().decay == 0.5f, "a channel changed to another drum keeps its settings");
    require(commands.execute(cmd::SetRackChannelDrum{channel}).changed && drum().isDefault() && cmd::describe(c.document(), cmd::Command{cmd::SetRackChannelDrum{channel}}).contains("as its preset sounds"),
            "the defaults reset them");

    const auto says = [&](const cmd::Command& bad, const char* why) {
        const auto refused = commands.execute(bad);
        require(!refused.ok && refused.error.contains(why), why);
    };
    says(cmd::SetRackChannelDrum{organChannel, 2}, "does not play one");
    says(cmd::SetRackChannelDrum{sampleChannel, 2}, "does not play one");
    says(cmd::SetRackChannelDrum{channel, 30}, "24 semitones");
    says(cmd::SetRackChannelDrum{channel, 0, 0.1}, "0.25 to 4");
    says(cmd::SetRackChannelDrum{channel, 0, 1, 3}, "punch is 0 to 2");
    says(cmd::SetRackChannelDrum{channel, 0, 1, 1, -1}, "noise is 0 to 2");
    says(cmd::SetRackChannelDrum{channel, 0, 1, 1, 1, 3}, "2 octaves");
    says(cmd::SetRackChannelDrum{99, 1}, "no rack channel");

    juce::String error;
    const auto parsed = cmd::parse(cmd::name(cmd::Command{edit}), juce::JSON::parse(juce::JSON::toString(cmd::arguments(cmd::Command{edit}))), error);
    require(parsed && std::get<cmd::SetRackChannelDrum>(*parsed).tune == -5 && std::get<cmd::SetRackChannelDrum>(*parsed).decay == 0.5
            && std::get<cmd::SetRackChannelDrum>(*parsed).tone == 1, "SetRackChannelDrum round-trips through its script form");
    const auto partial = cmd::parse("SetRackChannelDrum", juce::JSON::parse("{\"channel\": 0, \"tune\": 3}"), error);
    require(partial && std::get<cmd::SetRackChannelDrum>(*partial).tune == 3 && std::get<cmd::SetRackChannelDrum>(*partial).decay == 1
            && std::get<cmd::SetRackChannelDrum>(*partial).noise == 1, "settings left out of a script keep the preset's own");
    require(cmd::describe(c.document(), cmd::Command{edit}).contains("tune -5.0 semitones"), "it describes itself");
    std::cout << "PASS: Channel Rack drum settings" << std::endl;
}
