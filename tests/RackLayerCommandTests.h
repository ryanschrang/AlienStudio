#pragma once
// SetRackChannelLayers (T2-02): a layer channel plays its member channels together, as one Undo step, saved in format 43.
// Members are held by lane, so they follow moved channels; RackEngineTests plays a layer.
static void rackLayerCommandChecks() {
    auto engine = std::make_unique<ToneEngine>();
    alien::ProjectController c(*engine);
    cmd::CommandEngine commands(c);
    c.pushDocumentToEngine();
    const auto& rack = c.document().channelRack;
    for (const char* sound : {"kick", "snare", "hat"}) require(commands.execute(cmd::AddRackChannel{sound}).changed, "layer fixture channel");
    const int layer = rack.channelCount - 3, a = rack.channelCount - 2, b = rack.channelCount - 1;
    c.markAsNewBaseline();
    const auto before = c.document();

    const cmd::SetRackChannelLayers edit{layer, {a, b}};
    const auto preview = commands.preview(cmd::Command{edit});
    require(preview.ok && preview.changed && alien::sameContent(before, c.document()), "Preview changes nothing");
    require(commands.execute(edit).changed && alien::sameContent(preview.after, c.document()) && c.undoLabel() == "Change layer", "SetRackChannelLayers is one named step");
    const auto bit = [](int row) { return std::uint64_t{1} << row; };
    require(rack.layerRows(layer) == (bit(a) | bit(b)) && rack.snapshot()->layerRows[static_cast<std::size_t>(layer)] == (bit(a) | bit(b))
            && rack.inLayer(a) && !rack.inLayer(layer), "the layer plays both channels, and the engine is told so");
    require(!commands.execute(edit).changed, "the same members again change nothing");

    // Members follow a moved channel, and a removed one is skipped.
    require(commands.execute(cmd::MoveRackChannel{b, a}).changed && rack.layerRows(layer) == (bit(a) | bit(b)), "swapping two members keeps both");
    require(commands.execute(cmd::MoveRackChannel{layer, a}).changed && rack.layerRows(layer + 1) == (bit(layer) | bit(b)), "a moved layer keeps its members where they went");
    require(c.undo() && c.undo() && rack.layerRows(layer) == (bit(a) | bit(b)), "Undo the moves");

    // Saved as rows and read back, with or without lane identities.
    for (const bool identities : {false, true}) {
        alien::rack::Project read; juce::String error;
        require(alien::rack::rackFromVar(alien::rack::rackToVar(rack, identities), read, error, identities) && read.layerRows(layer) == (bit(a) | bit(b)),
                identities ? "a layer is saved with lanes" : "a layer is saved without lanes");
    }
    {
        auto bad = alien::rack::rackToVar(rack);
        (*bad.getProperty("channels", {}).getArray())[layer].getDynamicObject()->setProperty("layers", juce::Array<juce::var>{juce::var(60)});
        alien::rack::Project rejected; juce::String error;
        require(!alien::rack::rackFromVar(bad, rejected, error) && error.contains("layer"), "a layer naming a channel that is not there is refused on load");
    }

    const auto says = [&](const cmd::Command& wrong, const char* why) {
        const auto refused = commands.execute(wrong);
        require(!refused.ok && refused.error.contains(why), why);
    };
    says(cmd::SetRackChannelLayers{layer, {layer}}, "cannot play itself");
    says(cmd::SetRackChannelLayers{layer, {99}}, "no rack channel 100");
    says(cmd::SetRackChannelLayers{a, {b}}, "is in a layer");
    says(cmd::SetRackChannelLayers{0, {layer}}, "is a layer itself");
    says(cmd::SetRackChannelLayers{layer, {0, 1, 2, 3, 4, 5, 6, 7, 8}}, "at most 8");
    require(commands.execute(cmd::SetRackChannelLayers{layer, {}}).changed && !rack.info[static_cast<std::size_t>(layer)].isLayer(), "no members: an ordinary channel");
    require(c.undo() && c.undo() && alien::sameContent(before, c.document()), "each change is undone on its own");

    juce::String error;
    const auto parsed = cmd::parse(cmd::name(cmd::Command{edit}), juce::JSON::parse(juce::JSON::toString(cmd::arguments(cmd::Command{edit}))), error);
    require(parsed && std::get<cmd::SetRackChannelLayers>(*parsed).members == std::vector<int>{a, b}, "SetRackChannelLayers round-trips through its script form");
    require(cmd::describe(c.document(), cmd::Command{edit}).contains("a layer of channels " + juce::String(a + 1)), "it describes itself");
    std::cout << "PASS: Channel Rack layer channels" << std::endl;
}
