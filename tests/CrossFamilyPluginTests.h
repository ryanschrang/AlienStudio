#pragma once
// Cross-family runtime acceptance (T1-02 audit, item 4): a batch that changes plugin racks together with the mixer, clips
// and macros is one transaction. CommandEngine::batchWithPlugins predicts the whole batch first; live plugin state is
// captured once, only for a batch that will be accepted and changes something, and the racks are rebuilt once, only
// after it did. A late refusal anywhere captures nothing, rebuilds nothing and keeps the document, history and Redo. A
// plugin that fails to load during the rebuild is reported by the host as status; the accepted edit stays undoable.
static void crossFamilyPluginTransactionChecks() {
    using alien::RackStage;
    auto engine = std::make_unique<ToneEngine>();
    alien::ProjectController c(*engine);
    cmd::CommandEngine commands(c);
    c.pushDocumentToEngine();
    require(commands.execute(cmd::CreateBus{}).changed, "fixture: a bus");
    c.markAsNewBaseline();
    const auto& d = c.document();
    const auto baseline = d;
    int captured = 0, rebuilt = 0;
    std::vector<juce::String> log;   // what happened, in order
    const auto capture = [&] { ++captured; log.push_back("capture"); };
    const auto rebuild = [&] { ++rebuilt; log.push_back("rebuild"); };

    // A device, the mixer, routing and a clip in one step.
    const auto fx = deviceEffect("Cross FX");
    const std::vector<cmd::Command> mixed{
        cmd::InsertDevice{RackStage::track, 0, 0, fx},
        cmd::SetTrackVolume{0, 0.5},
        cmd::SetTrackOutput{0, 0},
        cmd::CreateClip{0, 0},
        cmd::MapRackMacro{RackStage::track, 0, 1, fx.instanceId, "mix", 0, 1},
        cmd::SetRackMacro{RackStage::track, 0, 1, 0.25},
    };
    const auto preview = commands.preview(mixed);
    require(preview.ok && preview.changed && alien::sameContent(d, baseline) && captured == 0, "Preview of the mixed batch touches nothing");
    const auto result = commands.batchWithPlugins(mixed, "Set up track", capture, rebuild);
    require(result.ok && result.changed && alien::sameContent(preview.after, d), "the batch does what Preview said");
    require(log == std::vector<juce::String>{"capture", "rebuild"}, "live plugin state is captured once before the batch, and the racks rebuilt once after");
    require(d.tracks[0].plugins.effects.size() == 1 && d.tracks[0].plugins.effects[0].instanceId == fx.instanceId
            && std::abs(d.tracks[0].settings.gain - 0.5f) < 1e-6f && d.tracks[0].settings.output == 0 && d.cellClip(0, 0).value != 0
            && d.tracks[0].plugins.macros[1].targets.size() == 1 && d.tracks[0].plugins.macros[1].value == 0.25f
            && engine->tracks[0].output.load() == 0, "every family took its part, and the live routing follows");
    require(c.undoLabel() == "Set up track", "the whole batch is one named Undo step");
    require(commands.undo() && alien::sameContent(d, baseline) && engine->tracks[0].output.load() == -1, "one Undo removes every family's part");
    require(commands.redo() && alien::sameContent(d, preview.after), "and one Redo brings it all back");
    require(commands.undo() && c.canRedo(), "back to the baseline, with Redo kept");

    // A late refusal: the last command fails, so nothing is captured or rebuilt and Redo survives.
    const auto history = historyOf(c);
    auto broken = mixed;
    broken.emplace_back(cmd::SetTrackOutput{0, alien::maxBuses});
    log.clear();
    const auto refused = commands.batchWithPlugins(broken, "Broken", capture, rebuild);
    require(!refused.ok && !refused.changed && refused.failedCommand == static_cast<int>(mixed.size()) && log.empty(),
            "a late refusal captures nothing and rebuilds nothing");
    require(alien::sameContent(d, baseline) && historyOf(c) == history && c.canRedo() && engine->tracks[0].output.load() == -1,
            "and keeps the document, the history, Redo and the live routing");
    // A refusal at the start, from the device itself (a second instrument slot on the master), is the same.
    const auto first = commands.batchWithPlugins({cmd::InsertDevice{RackStage::master, 0, -1, deviceInstrument()}, cmd::SetTrackVolume{0, 0.5}},
                                                 "Wrong slot", capture, rebuild);
    require(!first.ok && first.failedCommand == 0 && log.empty() && historyOf(c) == history, "a device refused first changes nothing either");

    // A batch that changes nothing records nothing and touches no plugins.
    require(commands.redo() && alien::sameContent(d, preview.after), "fixture: the mixed batch again");
    const auto again = historyOf(c);
    log.clear();
    const auto same = commands.batchWithPlugins({cmd::SetDeviceBypass{RackStage::track, 0, 0, false}, cmd::SetTrackVolume{0, 0.5}}, "Nothing", capture, rebuild);
    require(same.ok && !same.changed && log.empty() && historyOf(c) == again, "a batch that changes nothing captures and rebuilds nothing");

    // Busy and recording refuse before any plugin work, with the reason.
    c.setExternalBusy(true);
    const auto busy = commands.batchWithPlugins({cmd::SetDeviceBypass{RackStage::track, 0, 0, true}, cmd::SetTrackVolume{0, 0.7}}, "Busy", capture, rebuild);
    c.setExternalBusy(false);
    require(!busy.ok && busy.error.contains("busy") && log.empty() && historyOf(c) == again, "a busy project refuses before capturing");
    engine->recording.phase.store(alien::RecordControls::countIn);
    const auto counting = commands.batchWithPlugins({cmd::SetDeviceBypass{RackStage::track, 0, 0, true}, cmd::SetTrackVolume{0, 0.7}}, "Count-in", capture, rebuild);
    engine->recording.phase.store(alien::RecordControls::idle);
    require(!counting.ok && counting.error.contains("Stop recording") && log.empty() && historyOf(c) == again, "a count-in refuses a plugin batch before capturing");

    // A plugin that fails to load while the racks are rebuilt: the host reports it, and the accepted edit stays.
    juce::String status;
    const auto failing = [&] { ++rebuilt; status = "Cross FX failed to load; it is kept in the project, bypassed in sound."; };
    log.clear();
    const auto loaded = commands.batchWithPlugins({cmd::SetDeviceBypass{RackStage::track, 0, 0, true}, cmd::SetTrackVolume{0, 0.7}}, "Bypass and lower",
                                                  capture, failing);
    require(loaded.ok && loaded.changed && log == std::vector<juce::String>{"capture"} && status.contains("failed to load")
            && d.tracks[0].plugins.effects[0].bypass && std::abs(d.tracks[0].settings.gain - 0.7f) < 1e-6f,
            "a load failure after an accepted batch is status; the document keeps the edit");
    require(commands.undo() && !d.tracks[0].plugins.effects[0].bypass && std::abs(d.tracks[0].settings.gain - 0.5f) < 1e-6f,
            "and one Undo still removes it");

    // The single-command form keeps the same contract.
    log.clear();
    const auto single = commands.executeWithPlugins(cmd::SetDeviceBypass{RackStage::track, 0, 9, true}, capture, rebuild);
    require(!single.ok && log.empty(), "executeWithPlugins refuses a missing slot before capturing");
    std::cout << "PASS: cross-family plugin transactions capture once, rebuild once and refuse whole" << std::endl;
}
