#pragma once
#include <cstring>
static void pluginPresetCommandChecks() {
    using alien::RackStage;
    auto engine = std::make_unique<ToneEngine>();
    alien::ProjectController c(*engine);
    cmd::CommandEngine commands(c);
    juce::PluginDescription description;
    description.name = "Preset test"; description.pluginFormatName = "VST3";
    description.fileOrIdentifier = "C:/test/Preset.vst3";
    const auto encoded = [](const char* value) { return juce::MemoryBlock(value, std::strlen(value)).toBase64Encoding(); };
    alien::PluginState plugin{description.createXml()->toString(), encoded("old")};
    require(commands.execute(cmd::InsertDevice{RackStage::track, 0, 0, plugin}).ok, "preset fixture device");
    c.markAsNewBaseline();
    const auto target = alien::preset_edit::capture(c.document(), RackStage::track, 0, 0);
    const cmd::SetPluginPreset edit{target, plugin, encoded("new")};
    const auto before = c.document();
    const auto history = historyOf(c);
    const auto preview = commands.preview(edit);
    require(preview.ok && preview.changed && alien::sameContent(before, c.document()) && historyOf(c) == history,
        "preset Preview never calls a plugin or changes history");
    int capture = 0, rebuild = 0;
    require(cmd::installPluginPreset(c, edit, [&] { ++capture; }, [&] { ++rebuild; }).changed
        && capture == 1 && rebuild == 1 && alien::sameContent(preview.after, c.document())
        && c.undoLabel() == "Load plugin preset", "preset adapter installs Preview in one named step");
    require(c.undo() && alien::sameContent(before, c.document()) && c.redo()
        && alien::sameContent(preview.after, c.document()), "preset Undo and Redo restore exact sounds");
    const cmd::SetPluginPreset unchanged{target, c.document().tracks[0].plugins.effects[0], encoded("new")};
    const auto currentHistory = historyOf(c);
    require(commands.execute(unchanged).ok && !commands.execute(unchanged).changed && historyOf(c) == currentHistory,
        "identical preset state has no history entry");
    require(c.undo(), "preset redo fixture");
    const auto redo = historyOf(c);
    require(!commands.batch({edit, cmd::SetTrackVolume{0, 3}}, "Refused").ok
        && historyOf(c) == redo && alien::sameContent(before, c.document()), "late refusal preserves preset state and redo");
    c.setExternalBusy(true);
    require(!cmd::installPluginPreset(c, edit, [&] { ++capture; }, [&] { ++rebuild; }).ok
        && capture == 1 && rebuild == 1 && historyOf(c) == redo, "busy preset refuses before host calls");
    c.setExternalBusy(false);
    engine->recording.phase.store(alien::RecordControls::countIn);
    require(!commands.execute(edit).ok && historyOf(c) == redo, "count-in refuses preset installation");
    engine->recording.phase.store(alien::RecordControls::idle);
    auto stale = edit; ++stale.target.scope;
    require(!cmd::installPluginPreset(c, stale, [&] { ++capture; }, [&] { ++rebuild; }).ok
        && capture == 1 && rebuild == 1 && historyOf(c) == redo, "another project refuses before capture");
    auto malformed = edit; malformed.state = "not-base64!";
    require(!cmd::installPluginPreset(c, malformed, [&] { ++capture; }, [&] { ++rebuild; }).ok
        && capture == 1 && rebuild == 1 && historyOf(c) == redo, "malformed preset refuses before host capture");
    require(!commands.preview(malformed).ok && !commands.execute(malformed).ok && historyOf(c) == redo, "invalid prepared state refuses");
    auto frozen = before; frozen.tracks[0].settings.freezeScene = 0;
    require(alien::preset_edit::apply(frozen, edit).contains("Unfreeze"), "frozen preset target refuses");
    const std::vector<cmd::Command> mixed{edit, cmd::SetTrackVolume{1, .6}};
    const auto mixedPreview = commands.preview(mixed);
    require(commands.batch(mixed, "Preset and mix").ok && alien::sameContent(mixedPreview.after, c.document())
        && engine->tracks[1].gain.load() == .6f && c.undo() && alien::sameContent(before, c.document()),
        "preset and mixer batch matches Preview and undoes together");
    require(commands.execute(cmd::MoveTrack{0, 2}).ok, "move preset target track");
    require(commands.execute(cmd::InsertDevice{RackStage::track, 2, 0,
        alien::PluginState{description.createXml()->toString(), {}}}).ok, "insert before preset target");
    require(commands.execute(edit).ok && c.document().tracks[2].plugins.effects[1].stateBase64 == encoded("new"),
        "preset follows track and effect identity across moves");
    require(!commands.execute(edit).ok, "outdated captured state refuses overwrite");
    require(commands.execute(cmd::RemoveDevice{RackStage::track, 2, 1}).ok && !commands.preview(edit).ok,
        "removed plugin refuses stale preset browser");
    for (const auto stage : {RackStage::master, RackStage::bus, RackStage::returnTrack}) {
        if (stage == RackStage::bus) require(commands.execute(cmd::CreateBus{}).ok, "bus preset fixture");
        require(commands.execute(cmd::InsertDevice{stage, 0, 0, alien::PluginState{description.createXml()->toString(), {}}}).ok,
            "nontrack preset fixture");
        const auto t = alien::preset_edit::capture(c.document(), stage, 0, 0);
        const auto* rack = alien::sidechain_edit::rackOf(c.document(), stage, 0);
        require(commands.execute(cmd::SetPluginPreset{t, rack->effects[0], encoded("stage")}).ok,
            "master bus and return preset targets supported");
    }
    description.isInstrument = true;
    alien::PluginState synth{description.createXml()->toString(), {}};
    require(commands.execute(cmd::InsertDevice{RackStage::track, 1, -1, synth}).ok, "instrument preset fixture");
    const auto instrumentTarget = alien::preset_edit::capture(c.document(), RackStage::track, 1, -1);
    require(commands.execute(cmd::SetPluginPreset{instrumentTarget, synth, encoded("instrument")}).ok,
        "instrument program state is undoable");
    const auto returnTarget = alien::preset_edit::capture(c.document(), RackStage::returnTrack, 0, 0);
    const auto returnSource = c.document().returns[0].plugins.effects[0];
    require(commands.execute(cmd::DeleteReturn{0}).ok && commands.execute(cmd::CreateReturn{}).ok
        && !commands.preview(cmd::SetPluginPreset{returnTarget, returnSource, encoded("stale return")}).ok,
        "recreated return refuses old browser request");
    const auto masterTarget = alien::preset_edit::capture(c.document(), RackStage::master, 0, 0);
    auto dirty = c.document().masterPlugins.effects[0]; dirty.stateBase64 = encoded("live knob edit");
    c.runtimePluginEdited();
    const cmd::SetPluginPreset dirtyEdit{masterTarget, dirty, encoded("chosen preset")};
    require(cmd::installPluginPreset(c, dirtyEdit, [&] {
        std::vector<alien::PluginRackState> racks;
        for (const auto& track : c.document().tracks) racks.push_back(track.plugins);
        auto master = c.document().masterPlugins; master.effects[0] = dirty;
        c.setPluginRacks(racks, master);
    }, [&] { ++rebuild; }).changed && c.undo()
        && c.document().masterPlugins.effects[0] == dirty,
        "preset Undo restores captured dirty live state rather than an older saved sound");
    juce::String error;
    require(!cmd::parse("SetPluginPreset", cmd::arguments(edit), error) && error.contains("prepared plugin state"),
        "preset state payload is not reconstructed from JSON");
}
