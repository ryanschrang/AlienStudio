#pragma once
// SetRackChannelGranular (T2-01): a sample channel's granular playback, as one Undo step, saved in format 42.
// RackEngineTests plays the grains; ChannelRackViewTests has the menu.
static void rackGranularCommandChecks() {
    auto engine = std::make_unique<ToneEngine>();
    alien::ProjectController c(*engine);
    cmd::CommandEngine commands(c);
    c.pushDocumentToEngine();
    const auto& rack = c.document().channelRack;
    require(commands.execute(cmd::AddRackChannel{"kick"}).changed, "a sample channel");
    const int channel = rack.channelCount - 1;
    require(commands.execute(cmd::AddRackSynthChannel{0}).changed, "a synth channel");
    const int synth = rack.channelCount - 1;
    c.markAsNewBaseline();
    const auto before = c.document();
    const auto granular = [&] { return rack.channels[static_cast<std::size_t>(channel)].granular; };

    const cmd::SetRackChannelGranular edit{channel, true, 0.25, 120, 30, 0.05};
    const auto preview = commands.preview(cmd::Command{edit});
    require(preview.ok && preview.changed && alien::sameContent(before, c.document()), "Preview changes nothing");
    const auto result = commands.execute(edit);
    require(result.ok && result.changed && alien::sameContent(preview.after, c.document()) && c.undoLabel() == "Change granular",
            "SetRackChannelGranular does what Preview said, as one Undo step");
    require(granular().on && granular().position == 0.25f && granular().grainMs == 120.0f && granular().density == 30.0f && granular().spray == 0.05f,
            "the channel holds the settings");
    require(!commands.execute(edit).changed, "the same settings again change nothing");

    // Saved and read back (format 42); a channel at the defaults writes nothing.
    {
        const auto saved = alien::rack::rackToVar(rack);
        alien::rack::Project read; juce::String error;
        require(alien::rack::rackFromVar(saved, read, error) && read.channels[static_cast<std::size_t>(channel)].granular == granular(), "granular settings are saved");
        const auto json = juce::JSON::toString(saved);
        require(json.contains("\"grainMs\"") && json.indexOf("\"granular\"") == json.lastIndexOf("\"granular\""), "only the changed channel writes them");
        auto bad = juce::JSON::parse(json);
        for (auto& entry : *bad.getProperty("channels", {}).getArray())
            if (auto* o = entry.getDynamicObject(); o != nullptr && o->hasProperty("granular")) o->getProperty("granular").getDynamicObject()->setProperty("grainMs", 9000.0);
        alien::rack::Project rejected;
        require(!alien::rack::rackFromVar(bad, rejected, error) && error.contains("granular"), "out-of-range granular settings are refused on load");
    }

    require(c.undo() && alien::sameContent(before, c.document()) && c.redo() && granular().on, "Undo and Redo");
    // Becoming a synth turns granular off, since there is no sample to read grains from.
    require(commands.execute(cmd::SetRackChannelSynth{channel, 1}).changed && !granular().on, "a channel that becomes a synth stops playing grains");
    require(c.undo() && granular().on, "and Undo brings them back");

    const auto says = [&](const cmd::Command& bad, const char* why) {
        const auto refused = commands.execute(bad);
        require(!refused.ok && refused.error.contains(why), why);
    };
    says(cmd::SetRackChannelGranular{synth, true, 0.5, 80, 20, 0.1}, "plays an instrument");
    says(cmd::SetRackChannelGranular{channel, true, 1.5, 80, 20, 0.1}, "position runs from 0");
    says(cmd::SetRackChannelGranular{channel, true, 0.5, 5, 20, 0.1}, "10 to 500 ms");
    says(cmd::SetRackChannelGranular{channel, true, 0.5, 80, 200, 0.1}, "1 to 100 times");
    says(cmd::SetRackChannelGranular{channel, true, 0.5, 80, 20, -0.1}, "Spray runs");
    says(cmd::SetRackChannelGranular{99, true, 0.5, 80, 20, 0.1}, "no rack channel");

    juce::String error;
    const auto parsed = cmd::parse(cmd::name(cmd::Command{edit}), juce::JSON::parse(juce::JSON::toString(cmd::arguments(cmd::Command{edit}))), error);
    require(parsed && std::get<cmd::SetRackChannelGranular>(*parsed).grainMs == 120 && std::get<cmd::SetRackChannelGranular>(*parsed).on
            && std::get<cmd::SetRackChannelGranular>(*parsed).spray == 0.05, "SetRackChannelGranular round-trips through its script form");
    require(cmd::describe(c.document(), cmd::Command{edit}).contains("grains of 120 ms"), "it describes itself");
    std::cout << "PASS: Channel Rack granular settings" << std::endl;
}
