#pragma once
// SetRackChannelSampleShape (PARITY-28): a sample channel's start, reverse, fine tune, envelope and filter, as one Undo
// step, saved in format 80. RackEngineTests plays the shape; ChannelRackViewTests has the menu.
static void rackSampleShapeCommandChecks() {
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
    const auto shape = [&] { return rack.channels[static_cast<std::size_t>(channel)].shape; };

    const cmd::SetRackChannelSampleShape edit{channel, 0.25, true, -20.0, true, 5.0, 10.0, 120.0, 0.6, 80.0, 1, 1500.0};
    const auto preview = commands.preview(cmd::Command{edit});
    require(preview.ok && preview.changed && alien::sameContent(before, c.document()), "Preview changes nothing");
    const auto result = commands.execute(edit);
    require(result.ok && result.changed && alien::sameContent(preview.after, c.document()) && c.undoLabel() == "Change sample shape",
            "SetRackChannelSampleShape does what Preview said, as one Undo step");
    const auto s = shape();
    require(s.start == 0.25f && s.reverse && s.fineCents == -20.0f && s.envelope && s.attackMs == 5.0f && s.holdMs == 10.0f && s.decayMs == 120.0f
                && s.sustain == 0.6f && s.releaseMs == 80.0f && s.filter == alien::rack::SampleShape::filterLowPass && s.cutoff == 1500.0f,
            "the channel holds the shape");
    require(!commands.execute(edit).changed, "the same shape again changes nothing");

    // Saved and read back (format 80); a channel with the default shape writes nothing.
    {
        const auto saved = alien::rack::rackToVar(rack);
        alien::rack::Project read; juce::String error;
        require(alien::rack::rackFromVar(saved, read, error) && read.channels[static_cast<std::size_t>(channel)].shape == shape(), "the shape is saved");
        const auto json = juce::JSON::toString(saved);
        require(json.contains("\"fineCents\"") && json.indexOf("\"shape\"") == json.lastIndexOf("\"shape\""), "only the shaped channel writes it");
        auto bad = juce::JSON::parse(json);
        for (auto& entry : *bad.getProperty("channels", {}).getArray())
            if (auto* o = entry.getDynamicObject(); o != nullptr && o->hasProperty("shape")) o->getProperty("shape").getDynamicObject()->setProperty("cutoff", 5.0);
        alien::rack::Project rejected;
        require(!alien::rack::rackFromVar(bad, rejected, error) && error.contains("sample shape"), "an out-of-range shape is refused on load");
    }

    require(c.undo() && alien::sameContent(before, c.document()) && c.redo() && shape().reverse, "Undo and Redo");

    const auto says = [&](const cmd::Command& bad, const char* why) {
        const auto refused = commands.execute(bad);
        require(!refused.ok && refused.error.contains(why), why);
    };
    says(cmd::SetRackChannelSampleShape{synth, 0.1, false, 0, false, 0, 0, 200, 1, 30, 0, 20000}, "plays an instrument");
    says(cmd::SetRackChannelSampleShape{channel, 0.99, false, 0, false, 0, 0, 200, 1, 30, 0, 20000}, "0 to 95%");
    says(cmd::SetRackChannelSampleShape{channel, 0.1, false, 150, false, 0, 0, 200, 1, 30, 0, 20000}, "100 cents");
    says(cmd::SetRackChannelSampleShape{channel, 0.1, false, 0, true, -1, 0, 200, 1, 30, 0, 20000}, "stages 0 to 10 s");
    says(cmd::SetRackChannelSampleShape{channel, 0.1, false, 0, true, 0, 0, 200, 1.5, 30, 0, 20000}, "sustain 0 to 1");
    says(cmd::SetRackChannelSampleShape{channel, 0.1, false, 0, false, 0, 0, 200, 1, 30, 3, 20000}, "filter cutoff");
    says(cmd::SetRackChannelSampleShape{channel, 0.1, false, 0, false, 0, 0, 200, 1, 30, 1, 5}, "filter cutoff");
    says(cmd::SetRackChannelSampleShape{99, 0.1, false, 0, false, 0, 0, 200, 1, 30, 0, 20000}, "no rack channel");
    // A synth channel can be handed the default shape (it changes nothing), but not a real one.
    require(!commands.execute(cmd::SetRackChannelSampleShape{synth, 0, false, 0, false, 0, 0, 200, 1, 30, 0, 20000}).changed, "the default shape on a synth changes nothing");

    juce::String error;
    const auto parsed = cmd::parse(cmd::name(cmd::Command{edit}), juce::JSON::parse(juce::JSON::toString(cmd::arguments(cmd::Command{edit}))), error);
    require(parsed && std::get<cmd::SetRackChannelSampleShape>(*parsed).fineCents == -20.0 && std::get<cmd::SetRackChannelSampleShape>(*parsed).reverse
                && std::get<cmd::SetRackChannelSampleShape>(*parsed).filter == 1 && std::get<cmd::SetRackChannelSampleShape>(*parsed).cutoff == 1500.0,
            "SetRackChannelSampleShape round-trips through its script form");
    require(cmd::describe(c.document(), cmd::Command{edit}).contains("reversed"), "it describes itself");
    // Loop points (format 82): a loop with its points, ping-pong and seam crossfade; refused when it cannot play; saved and loaded.
    {
        cmd::SetRackChannelSampleShape looped{channel};
        looped.loop = true; looped.loopStart = 0.25; looped.loopEnd = 0.75; looped.crossfadeMs = 20.0;
        require(commands.execute(looped).changed && shape().loop && shape().loopStart == 0.25f && shape().loopEnd == 0.75f && shape().crossfadeMs == 20.0f && !shape().reverse,
                "a loop sets its points and crossfade");
        const auto savedChannel = c.document().channelRack.channels[static_cast<std::size_t>(channel)];
        const auto json = alien::rack::detail::shapeToVar(savedChannel.shape);
        alien::rack::SampleShape loaded;
        require(alien::rack::detail::shapeFromVar(json, loaded) && loaded == savedChannel.shape, "a loop saves and loads");
        alien::rack::SampleShape plain;
        require(!alien::rack::detail::shapeToVar(plain).getDynamicObject()->hasProperty("loop"), "a shape without a loop writes no loop fields");
        auto older = alien::rack::detail::shapeToVar(plain);
        alien::rack::SampleShape fresh;
        require(alien::rack::detail::shapeFromVar(older, fresh) && fresh.isDefault(), "a shape saved before format 82 loads without a loop");
        const auto before2 = c.document();
        const auto backwards = commands.execute(cmd::SetRackChannelSampleShape{channel, 0, true, 0, false, 0, 0, 200, 1, 30, 0, 20000, true, false, 0, 1, 0});
        require(!backwards.ok && alien::sameContent(before2, c.document()), "a reversed loop is refused");
        const auto inverted = commands.execute(cmd::SetRackChannelSampleShape{channel, 0, false, 0, false, 0, 0, 200, 1, 30, 0, 20000, true, false, 0.6, 0.5, 0});
        require(!inverted.ok && alien::sameContent(before2, c.document()), "a loop that ends before it starts is refused");
        const auto stray = commands.execute(cmd::SetRackChannelSampleShape{channel, 0, false, 0, false, 0, 0, 200, 1, 30, 0, 20000, false, true, 0, 1, 0});
        require(!stray.ok, "ping-pong without a loop is refused");
        juce::String error;
        const auto parsed = cmd::parse("SetRackChannelSampleShape", cmd::arguments(cmd::Command{looped}), error);
        const auto* back = parsed ? std::get_if<cmd::SetRackChannelSampleShape>(&*parsed) : nullptr;
        require(back && back->loop && back->loopStart == 0.25 && back->loopEnd == 0.75 && back->crossfadeMs == 20.0, "the loop arguments round-trip");
        const auto oldScript = cmd::parse("SetRackChannelSampleShape", juce::JSON::parse("{\"channel\":0,\"start\":0,\"reverse\":false,\"fineCents\":0,\"envelope\":false,\"attackMs\":0,\"holdMs\":0,\"decayMs\":200,\"sustain\":1,\"releaseMs\":30,\"filter\":0,\"cutoff\":20000}"), error);
        require(oldScript && !std::get_if<cmd::SetRackChannelSampleShape>(&*oldScript)->loop, "a script from before loops still works");
    }
    std::cout << "PASS: Channel Rack sample shape" << std::endl;
}

// SplitRackPatternByChannel (PARITY-28): one new pattern for each channel that plays, each holding only that channel.
static void rackSplitByChannelChecks() {
    auto engine = std::make_unique<ToneEngine>();
    alien::ProjectController c(*engine);
    cmd::CommandEngine commands(c);
    c.pushDocumentToEngine();
    const auto& rack = c.document().channelRack;
    const int pattern = rack.selectedPattern;
    const auto before = c.document();
    require(!commands.execute(cmd::SplitRackPatternByChannel{pattern}).ok, "an empty pattern has nothing to split");
    require(commands.execute(cmd::SetRackStep{pattern, 0, 0, true}).changed, "a kick step");
    const auto refusedOne = commands.execute(cmd::SplitRackPatternByChannel{pattern});
    require(!refusedOne.ok && refusedOne.error.contains("Only one channel"), "a pattern with one channel has nothing to split");
    require(commands.execute(cmd::SetRackStep{pattern, 0, 4, true}).changed && commands.execute(cmd::SetRackStep{pattern, 2, 2, true}).changed
                && commands.execute(cmd::SetRackStepValue{pattern, 2, 2, "velocity", 40}).changed
                && commands.execute(cmd::SetRackRowLength{pattern, 2, 8}).changed, "a kick on 1 and 5, a hat on 3 at velocity 40 looping every 8");
    c.markAsNewBaseline();
    const auto beforeSplit = c.document();
    const int count = rack.patternCount;

    const auto preview = commands.preview(cmd::Command{cmd::SplitRackPatternByChannel{pattern}});
    require(preview.ok && preview.changed && alien::sameContent(beforeSplit, c.document()), "Preview changes nothing");
    const auto result = commands.execute(cmd::SplitRackPatternByChannel{pattern});
    require(result.ok && result.changed && alien::sameContent(preview.after, c.document()) && c.undoLabel() == "Split pattern by channel",
            "Split by channel does what Preview said, as one Undo step");
    require(rack.patternCount == count + 2 && rack.selectedPattern == pattern, "two channels play, so two patterns are added and the selection stays");
    require(rack.pattern(pattern) == beforeSplit.channelRack.pattern(pattern), "the original pattern is untouched");
    const auto& kick = rack.pattern(count);
    const auto& hat = rack.pattern(count + 1);
    require(kick.steps[0][0].on && kick.steps[0][4].on && !kick.steps[2][2].on && kick.rowLengths[2] == 0, "the first holds only the kick");
    require(hat.steps[2][2].on && hat.steps[2][2].velocity == 40 && hat.rowLengths[2] == 8 && !hat.steps[0][0].on && !hat.steps[0][4].on,
            "the second holds only the hat, with its velocity and its row length");
    require(kick.length == rack.pattern(pattern).length && hat.length == kick.length, "each keeps the pattern's length");
    require(rack.patternNames[static_cast<std::size_t>(count)] == rack.patternNames[static_cast<std::size_t>(pattern)] + " - " + rack.info[0].name
                && rack.patternNames[static_cast<std::size_t>(count + 1)] == rack.patternNames[static_cast<std::size_t>(pattern)] + " - " + rack.info[2].name,
            "each is named for its channel");
    require(rack.clips[static_cast<std::size_t>(count)] != rack.clips[static_cast<std::size_t>(pattern)]
                && rack.clips[static_cast<std::size_t>(count)] != rack.clips[static_cast<std::size_t>(count + 1)], "each is an independent pattern");
    // Playing the parts together plays the original: the same steps, split.
    require(c.undo() && alien::sameContent(beforeSplit, c.document()) && c.redo() && rack.patternCount == count + 2, "Undo and Redo");

    // Piano-roll rows split too, and the new patterns need room: with the rack nearly full the split is refused whole.
    while (rack.patternCount < alien::rack::maxPatterns - 1) require(commands.execute(cmd::CloneRackPattern{count}).changed, "filling the rack");
    const auto full = c.document();
    const auto crowded = commands.execute(cmd::SplitRackPatternByChannel{pattern});
    require(!crowded.ok && crowded.error.contains("holds") && alien::sameContent(full, c.document()), "a split that does not fit changes nothing");
    require(!commands.execute(cmd::SplitRackPatternByChannel{99}).ok, "there is no pattern 100");

    juce::String error;
    const cmd::SplitRackPatternByChannel edit{pattern};
    const auto parsed = cmd::parse(cmd::name(cmd::Command{edit}), juce::JSON::parse(juce::JSON::toString(cmd::arguments(cmd::Command{edit}))), error);
    require(parsed && std::get<cmd::SplitRackPatternByChannel>(*parsed).pattern == pattern, "SplitRackPatternByChannel round-trips through its script form");
    require(cmd::describe(c.document(), cmd::Command{edit}).contains("one pattern for each channel"), "it describes itself");
    std::cout << "PASS: Channel Rack split by channel" << std::endl;
}

// "Split by channel and place on Song" (PARITY-28): the split and each new pattern on its own rack lane, as one Undo step.
static void rackSplitPlaceChecks() {
    auto engine = std::make_unique<ToneEngine>();
    alien::ProjectController c(*engine);
    cmd::CommandEngine commands(c);
    c.pushDocumentToEngine();
    const auto& d = c.document();
    const int pattern = d.channelRack.selectedPattern;
    require(!cmd::splitPatternToSong(d, pattern).error.isEmpty(), "an empty pattern has nothing to split or place");
    require(commands.execute(cmd::SetRackStep{pattern, 0, 0, true}).changed && commands.execute(cmd::SetRackStep{pattern, 2, 2, true}).changed
                && commands.execute(cmd::SetRackStep{pattern, 3, 4, true}).changed, "a kick, a hat and a snare");
    c.markAsNewBaseline();
    const auto before = d;
    const int count = d.channelRack.patternCount;
    const auto plan = cmd::splitPatternToSong(d, pattern);
    require(plan.error.isEmpty() && plan.commands.size() == 4, "three playing channels make a split and three placements");
    const auto result = commands.batch(plan.commands, "Split pattern onto the Song");
    require(result.ok && result.changed && c.undoLabel() == "Split pattern onto the Song", "the split and the placements run as one batch");
    require(d.channelRack.patternCount == count + 3 && d.timeline.regions.size() == 3, "three patterns, three Song clips");
    for (int k = 0; k < 3; ++k) {
        const auto& r = d.timeline.regions[static_cast<std::size_t>(k)];
        require(r.row == alien::timeline::rackRowBase + k && r.source == count + k && r.start == 0 && r.length == alien::timeline::ticksPerBar,
                "each pattern plays from the start on a lane of its own, for its own length");
    }
    require(c.undo() && alien::sameContent(before, c.document()), "one Undo takes back the split and the clips");
    require(c.redo(), "Redo");
    // A second split goes after what the Song holds, and cannot be placed when more channels play than there are lanes.
    const auto again = cmd::splitPatternToSong(d, count);   // the kick pattern alone: one channel
    require(!again.error.isEmpty(), "a pattern with one channel has nothing to split");
    for (int ch = 4; ch < 6; ++ch) {
        require(commands.execute(cmd::AddRackChannel{"kick"}).changed, "more channels");
    }
    for (int ch = 0; ch < 6; ++ch) require(commands.execute(cmd::SetRackStep{pattern, ch, ch, true}).changed || d.channelRack.pattern(pattern).steps[static_cast<std::size_t>(ch)][static_cast<std::size_t>(ch)].on, "every channel plays");
    const auto crowded = cmd::splitPatternToSong(d, pattern);
    require(!crowded.error.isEmpty() && crowded.error.contains("rack lanes") && crowded.commands.empty(), "more playing channels than lanes is not placed");
    std::cout << "PASS: Channel Rack split and place on the Song" << std::endl;
}
