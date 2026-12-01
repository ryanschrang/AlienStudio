#pragma once
// SetRackChannelResynthesis (T2-01): a sample channel's measured pitch and harmonics, played as sine waves, as one Undo
// step, saved in format 46. RackEngineTests plays it and checks the analysis; ChannelRackViewTests has the menu.
static void rackResynthesisCommandChecks() {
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
    const auto resynthesis = [&] { return rack.channels[static_cast<std::size_t>(channel)].resynthesis; };

    alien::resynthesis::Analysis found;
    found.fundamental = 220.0; found.partials[0] = 0.5f; found.partials[1] = 0.25f; found.partials[2] = 0.1f;
    const auto edit = cmd::resynthesisOf(channel, 0.3, found);
    require(edit.on && edit.partials.size() == 32 && edit.partials[1] == 0.25, "a measurement becomes the command that turns it on");
    const auto preview = commands.preview(cmd::Command{edit});
    require(preview.ok && preview.changed && alien::sameContent(before, c.document()), "Preview changes nothing");
    const auto result = commands.execute(edit);
    require(result.ok && result.changed && alien::sameContent(preview.after, c.document()) && c.undoLabel() == "Change resynthesis",
            "SetRackChannelResynthesis does what Preview said, as one Undo step");
    require(resynthesis().on && resynthesis().fundamental() == 220.0f && resynthesis().position() == 0.3f && resynthesis().partial(2) == 0.1f,
            "the channel holds the measurement");
    require(!commands.execute(edit).changed, "the same measurement again changes nothing");

    // Saved and read back (format 46); a channel at the defaults writes nothing.
    {
        const auto saved = alien::rack::rackToVar(rack);
        alien::rack::Project read; juce::String error;
        require(alien::rack::rackFromVar(saved, read, error) && read.channels[static_cast<std::size_t>(channel)].resynthesis == resynthesis(),
                "the resynthesis is saved");
        const auto json = juce::JSON::toString(saved);
        require(json.contains("\"fundamental\"") && json.indexOf("\"resynthesis\"") == json.lastIndexOf("\"resynthesis\""), "only the changed channel writes it");
        auto bad = juce::JSON::parse(json);
        for (auto& entry : *bad.getProperty("channels", {}).getArray())
            if (auto* o = entry.getDynamicObject(); o != nullptr && o->hasProperty("resynthesis"))
                o->getProperty("resynthesis").getDynamicObject()->getProperty("partials").getArray()->set(0, 3.0);
        alien::rack::Project rejected;
        require(!alien::rack::rackFromVar(bad, rejected, error) && error.contains("resynthesis"), "a partial louder than full scale is refused on load");
        // A file older than format 46 cannot hold one.
        alien::SessionProjectData source, loaded; juce::String why;
        source.channelRack = rack;
        const auto current = alien::serializeSessionProject(source);
        require(current.isNotEmpty() && alien::parseSessionProject(current, loaded, why)
                && loaded.channelRack.channels[static_cast<std::size_t>(channel)].resynthesis == resynthesis(), "a project file keeps it (format 46)");
        auto file = juce::JSON::parse(current);
        file.getDynamicObject()->setProperty("version", 45);
        require(!alien::parseSessionProject(juce::JSON::toString(file), loaded, why) && why.contains("format 46"), "an older format with resynthesis is refused");
    }

    require(c.undo() && alien::sameContent(before, c.document()) && c.redo() && resynthesis().on, "Undo and Redo");
    // Granular and resynthesis are two ways to play the sample: one on turns the other off, in the same step.
    require(commands.execute(cmd::SetRackChannelGranular{channel, true, 0.5, 80, 20, 0.1}).changed && !resynthesis().on
            && rack.channels[static_cast<std::size_t>(channel)].granular.on, "granular on turns resynthesis off");
    require(commands.execute(edit).changed && resynthesis().on && !rack.channels[static_cast<std::size_t>(channel)].granular.on,
            "and resynthesis on turns granular off");
    require(c.undo() && rack.channels[static_cast<std::size_t>(channel)].granular.on && !resynthesis().on, "Undo restores both");
    require(c.redo(), "Redo");
    // Becoming a synth turns it off; a new sample forgets the measurement of the old one.
    require(commands.execute(cmd::SetRackChannelSynth{channel, 1}).changed && !resynthesis().on, "a channel that becomes a synth stops resynthesizing");
    require(c.undo() && resynthesis().on, "and Undo brings it back");
    require(commands.execute(cmd::SetRackChannelSound{channel, "snare"}).changed && resynthesis().isDefault(),
            "a new sample clears the old sample's measurement");
    require(c.undo() && resynthesis().on, "and Undo brings that back too");

    const auto says = [&](const cmd::Command& bad, const char* why) {
        const auto refused = commands.execute(bad);
        require(!refused.ok && refused.error.contains(why), why);
    };
    says(cmd::resynthesisOf(synth, 0.3, found), "plays an instrument");
    says(cmd::SetRackChannelResynthesis{channel, true, 0.5, 0.0, {}}, "Measure the sample");
    says(cmd::SetRackChannelResynthesis{channel, true, 1.5, 220.0, {0.5}}, "position runs from 0");
    says(cmd::SetRackChannelResynthesis{channel, true, 0.5, 9000.0, {0.5}}, "20 to 5000 Hz");
    says(cmd::SetRackChannelResynthesis{channel, true, 0.5, 220.0, {0.5, -0.1}}, "level runs from 0 to 1");
    says(cmd::SetRackChannelResynthesis{channel, true, 0.5, 220.0, std::vector<double>(33, 0.1)}, "at most 32 partials");
    says(cmd::resynthesisOf(99, 0.3, found), "no rack channel");
    require(commands.execute(cmd::SetRackChannelResynthesis{channel, false, 0.3, 220.0, edit.partials}).changed && !resynthesis().on
            && resynthesis().fundamental() == 220.0f, "turned off, the measurement is kept for turning it on again");

    juce::String error;
    const auto parsed = cmd::parse(cmd::name(cmd::Command{edit}), juce::JSON::parse(juce::JSON::toString(cmd::arguments(cmd::Command{edit}))), error);
    const auto* back = parsed ? std::get_if<cmd::SetRackChannelResynthesis>(&*parsed) : nullptr;
    const auto same = [&] {
        if (back == nullptr || back->partials.size() != edit.partials.size()) return false;
        for (std::size_t k = 0; k < edit.partials.size(); ++k) if (std::abs(back->partials[k] - edit.partials[k]) > 1e-9) return false;
        return true;
    };
    require(back && back->on && back->fundamental == 220.0 && same(), "SetRackChannelResynthesis round-trips through its script form");
    require(cmd::describe(c.document(), cmd::Command{edit}).contains("3 partials of 220.0 Hz"), "it describes itself");
    std::cout << "PASS: Channel Rack resynthesis" << std::endl;
}
