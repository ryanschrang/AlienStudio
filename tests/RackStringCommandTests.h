#pragma once
// SetRackChannelStrings (INST-05 part 6): a string-synth channel's string settings, as one Undo step, saved in format
// 58. RackEngineTests plays them; ChannelRackViewTests has the menu.
static void rackStringCommandChecks() {
    auto engine = std::make_unique<ToneEngine>();
    alien::ProjectController c(*engine);
    cmd::CommandEngine commands(c);
    c.pushDocumentToEngine();
    const auto& rack = c.document().channelRack;
    constexpr int cello = 35, nylon = 32, organ = 9;
    require(commands.execute(cmd::AddRackSynthChannel{cello}).changed, "a bowed string channel");
    const int channel = rack.channelCount - 1;
    require(commands.execute(cmd::AddRackSynthChannel{organ}).changed, "a synth channel that is not a string");
    const int organChannel = rack.channelCount - 1;
    require(commands.execute(cmd::AddRackChannel{"kick"}).changed, "a sample channel");
    const int sampleChannel = rack.channelCount - 1;
    c.markAsNewBaseline();
    const auto before = c.document();
    const auto strings = [&] { return rack.channels[static_cast<std::size_t>(channel)].strings; };

    const cmd::SetRackChannelStrings edit{channel, 0.5, 0.25, 2.0, 0.001, 0.3, -0.2};
    const auto preview = commands.preview(cmd::Command{edit});
    require(preview.ok && preview.changed && alien::sameContent(before, c.document()), "Preview changes nothing");
    const auto result = commands.execute(edit);
    require(result.ok && result.changed && alien::sameContent(preview.after, c.document()) && c.undoLabel() == "Set string settings",
            "SetRackChannelStrings does what Preview said, as one Undo step");
    require(strings().position == 0.5f && strings().brightness == 0.25f && strings().ring == 2.0f && strings().stiffness == 0.001f
            && strings().pressure == 0.3f && strings().speed == -0.2f, "the channel holds the settings");
    require(!commands.execute(edit).changed, "the same settings again change nothing");

    // Applied to the preset: relative, and only to strings.
    {
        const auto& preset = alien::presets[cello];
        const auto p = strings().applied(preset);
        require(p.stringPosition == preset.stringPosition * 0.5f && p.hardness == preset.hardness + 0.25f && p.ring == preset.ring * 2.0f
                && p.stringStiffness == preset.stringStiffness + 0.001f && p.stringBowPressure == preset.stringBowPressure + 0.3f
                && p.stringBowSpeed == preset.stringBowSpeed - 0.2f, "the settings move the preset's own values");
        const auto organPatch = strings().applied(alien::presets[organ]);
        require(organPatch.stringPosition == alien::presets[organ].stringPosition && organPatch.hardness == alien::presets[organ].hardness,
                "presets that are not strings ignore them");
        require(alien::rack::Strings{}.applied(preset).stringPosition == preset.stringPosition, "the defaults leave the preset as it is");
    }

    // Saved and read back (format 58); a channel at the defaults writes nothing.
    {
        const auto saved = alien::rack::rackToVar(rack);
        alien::rack::Project read; juce::String error;
        require(alien::rack::rackFromVar(saved, read, error) && read.channels[static_cast<std::size_t>(channel)].strings == strings(), "string settings are saved");
        const auto json = juce::JSON::toString(saved);
        require(json.contains("\"brightness\"") && json.indexOf("\"strings\"") == json.lastIndexOf("\"strings\""), "only the changed channel writes them");
        auto bad = juce::JSON::parse(json);
        for (auto& entry : *bad.getProperty("channels", {}).getArray())
            if (auto* o = entry.getDynamicObject(); o != nullptr && o->hasProperty("strings")) o->getProperty("strings").getDynamicObject()->setProperty("ring", 10.0);
        alien::rack::Project rejected;
        require(!alien::rack::rackFromVar(bad, rejected, error) && error.contains("string"), "out-of-range string settings are refused on load");
    }

    require(c.undo() && alien::sameContent(before, c.document()) && c.redo() && strings().position == 0.5f, "Undo and Redo");
    require(commands.execute(cmd::SetRackChannelSynth{channel, nylon}).changed && strings().ring == 2.0f, "a channel changed to another string keeps its settings");
    require(commands.execute(cmd::SetRackChannelStrings{channel}).changed && strings().isDefault()
            && cmd::describe(c.document(), cmd::Command{cmd::SetRackChannelStrings{channel}}).contains("as its preset sounds"), "the defaults reset them");

    const auto says = [&](const cmd::Command& bad, const char* why) {
        const auto refused = commands.execute(bad);
        require(!refused.ok && refused.error.contains(why), why);
    };
    says(cmd::SetRackChannelStrings{organChannel, 2}, "does not play one");
    says(cmd::SetRackChannelStrings{sampleChannel, 2}, "does not play one");
    says(cmd::SetRackChannelStrings{channel, 3}, "0.25 to 2");
    says(cmd::SetRackChannelStrings{channel, 1, 0.8}, "0.5 either way");
    says(cmd::SetRackChannelStrings{channel, 1, 0, 0.1}, "0.25 to 4");
    says(cmd::SetRackChannelStrings{channel, 1, 0, 1, -0.001}, "0 to 0.01");
    says(cmd::SetRackChannelStrings{channel, 1, 0, 1, 0, std::numeric_limits<double>::quiet_NaN()}, "pressure and speed");
    says(cmd::SetRackChannelStrings{channel, 1, 0, 1, 0, 0, 0.9}, "pressure and speed");
    says(cmd::SetRackChannelStrings{99, 1}, "no rack channel");

    juce::String error;
    const auto parsed = cmd::parse(cmd::name(cmd::Command{edit}), juce::JSON::parse(juce::JSON::toString(cmd::arguments(cmd::Command{edit}))), error);
    require(parsed && std::get<cmd::SetRackChannelStrings>(*parsed).position == 0.5 && std::get<cmd::SetRackChannelStrings>(*parsed).ring == 2.0
            && std::get<cmd::SetRackChannelStrings>(*parsed).speed == -0.2, "SetRackChannelStrings round-trips through its script form");
    const auto partial = cmd::parse("SetRackChannelStrings", juce::JSON::parse("{\"channel\": 0, \"stiffness\": 0.002}"), error);
    require(partial && std::get<cmd::SetRackChannelStrings>(*partial).stiffness == 0.002 && std::get<cmd::SetRackChannelStrings>(*partial).position == 1
            && std::get<cmd::SetRackChannelStrings>(*partial).ring == 1 && std::get<cmd::SetRackChannelStrings>(*partial).pressure == 0,
            "settings left out of a script keep the preset's own");
    require(cmd::describe(c.document(), cmd::Command{edit}).contains("position x0.50"), "it describes itself");
    std::cout << "PASS: Channel Rack string settings" << std::endl;
}
