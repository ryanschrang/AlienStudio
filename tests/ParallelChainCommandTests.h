#pragma once
// Parallel effect chains (ROADMAP 6.3) as named commands: turning the chains on and off, setting a chain's level, pan and
// mute, and moving an FX slot between chains. Each is one Undo step, refused whole when invalid, and goes through the
// plugin capture/rebuild path. A rack with chains saves and loads (format 81).
static void parallelChainCommandChecks() {
    using alien::RackStage;
    auto engine = std::make_unique<ToneEngine>();
    alien::ProjectController c(*engine);
    cmd::CommandEngine commands(c);
    c.pushDocumentToEngine();
    const auto& d = c.document();
    int captured = 0, rebuilt = 0;
    const auto capture = [&] { ++captured; };
    const auto rebuild = [&] { ++rebuilt; };
    const auto fx = [] { return deviceEffect(); };
    require(commands.execute(cmd::InsertDevice{RackStage::track, 0, 0, fx()}).changed && commands.execute(cmd::InsertDevice{RackStage::track, 0, 1, fx()}).changed,
            "fixture: two FX on track 1");
    const auto& rack = d.tracks[0].plugins;
    require(!rack.parallel.active() && rack.effects[0].chain == 0 && rack.effects[1].chain == 0, "a rack starts serial");

    // Split into two chains: everything stays in chain 1, chain 2 is the dry path. One step.
    const auto split = commands.executeWithPlugins(cmd::SetParallelRack{RackStage::track, 0, 2}, capture, rebuild);
    require(split.ok && split.changed && captured == 1 && rebuilt == 1 && rack.parallel.chains == 2 && rack.effects[0].chain == 0 && rack.effects[1].chain == 0,
            "two parallel chains: the FX stay in chain 1 and chain 2 is dry");
    require(c.undoLabel() == "Set parallel chains", "it is one named Undo step");
    // Move the second FX to chain 2 and set chain levels.
    require(commands.executeWithPlugins(cmd::SetEffectChain{RackStage::track, 0, 1, 1}, capture, rebuild).changed && rack.effects[1].chain == 1, "an FX moves to another chain");
    require(commands.executeWithPlugins(cmd::SetParallelChain{RackStage::track, 0, 1, 0.5, -0.25, true}, capture, rebuild).changed
            && rack.parallel.mix[1].gain == 0.5f && rack.parallel.mix[1].pan == -0.25f && rack.parallel.mix[1].mute && !rack.parallel.mix[0].mute, "a chain's level, pan and mute are set");
    require(commands.execute(cmd::SetParallelChain{RackStage::track, 0, 1, 0.5, -0.25, true}).changed == false, "setting a chain to what it is changes nothing");
    // The FX keep their chain when they move in the rack.
    const auto moving = rack.effects[1].instanceId;
    require(commands.executeWithPlugins(cmd::MoveDevice{RackStage::track, 0, 1, 0}, capture, rebuild).changed && rack.effects[0].instanceId == moving && rack.effects[0].chain == 1,
            "moving an FX in the rack carries its chain");
    require(c.undo() && rack.effects[1].instanceId == moving && rack.effects[1].chain == 1, "Undo puts it back");

    // Preview predicts it.
    const auto preview = commands.preview(std::vector<cmd::Command>{cmd::SetParallelRack{RackStage::track, 0, 3, true, 0.5}});
    require(preview.ok && preview.changed && preview.after.tracks[0].plugins.parallel.chains == 3 && preview.after.tracks[0].plugins.parallel.selectorOn
            && preview.after.tracks[0].plugins.parallel.selector == 0.5f && rack.parallel.chains == 2, "Preview shows three chains and the selector without changing the project");
    // Fewer chains fold the FX of the chains that go into the last one; none puts everything back in series.
    require(commands.executeWithPlugins(cmd::SetParallelRack{RackStage::track, 0, 3}, capture, rebuild).changed
            && commands.executeWithPlugins(cmd::SetEffectChain{RackStage::track, 0, 0, 2}, capture, rebuild).changed && rack.effects[0].chain == 2, "fixture: an FX in chain 3");
    require(commands.executeWithPlugins(cmd::SetParallelRack{RackStage::track, 0, 2}, capture, rebuild).changed && rack.effects[0].chain == 1 && rack.parallel.mix[1].mute,
            "going to two chains folds chain 3's FX into chain 2 and keeps chain 2's mix");
    require(commands.executeWithPlugins(cmd::SetParallelRack{RackStage::track, 0, 0}, capture, rebuild).changed && !rack.parallel.active() && rack.parallel.isDefault()
            && rack.effects[0].chain == 0 && rack.effects[1].chain == 0, "turning chains off returns to a serial rack");

    // PARITY-37: a mid/side split is two chains; any other chain count turns it off.
    require(commands.executeWithPlugins(cmd::SetParallelRack{RackStage::track, 0, 2, false, 0.0, true}, capture, rebuild).changed && rack.parallel.midSide && rack.parallel.chains == 2 && rack.valid(), "a mid/side split is on");
    require(commands.executeWithPlugins(cmd::SetParallelRack{RackStage::track, 0, 3}, capture, rebuild).changed && !rack.parallel.midSide, "three chains turn the mid/side split off");
    // PARITY-37: a frequency split of three bands with crossovers.
    require(commands.executeWithPlugins(cmd::SetParallelRack{RackStage::track, 0, 3, false, 0.0, false, true}, capture, rebuild).changed && rack.parallel.freqSplit && rack.valid(), "a frequency split is on");
    require(commands.executeWithPlugins(cmd::SetParallelChain{RackStage::track, 0, 0, 1, 0, false, 300.0}, capture, rebuild).changed && rack.parallel.mix[0].crossover == 300.0f && rack.valid(), "a crossover is set");
    {
        const auto tooLow = commands.execute(cmd::SetParallelChain{RackStage::track, 0, 1, 1, 0, false, 250.0});
        require(!tooLow.ok && tooLow.error.contains("above the one before"), "a crossover below the one before is refused");
        const auto last = commands.execute(cmd::SetParallelChain{RackStage::track, 0, 2, 1, 0, false, 5000.0});
        require(!last.ok && last.error.contains("last band"), "the last band has no crossover");
        const auto range = commands.execute(cmd::SetParallelChain{RackStage::track, 0, 1, 1, 0, false, 30000.0});
        require(!range.ok && range.error.contains("20 Hz to 20 kHz"), "a crossover outside 20 Hz to 20 kHz is refused");
    }
    require(commands.executeWithPlugins(cmd::SetParallelRack{RackStage::track, 0, 2, false, 0.0, false, true}, capture, rebuild).changed && rack.parallel.freqSplit && rack.parallel.chains == 2 && rack.parallel.mix[1].crossover == 0.0f && rack.valid(), "two bands keep the first crossover and clear the last");
    require(commands.executeWithPlugins(cmd::SetParallelRack{RackStage::track, 0, 2}, capture, rebuild).changed && !rack.parallel.freqSplit && rack.parallel.mix[0].crossover == 0.0f, "plain chains clear the crossovers");
    {
        const auto plain = commands.execute(cmd::SetParallelChain{RackStage::track, 0, 0, 1, 0, false, 300.0});
        require(!plain.ok && plain.error.contains("Only a frequency split"), "a crossover needs a frequency split");
    }
    require(commands.executeWithPlugins(cmd::SetParallelRack{RackStage::track, 0, 0}, capture, rebuild).changed || rack.parallel.isDefault(), "fixture: serial again");

    // PARITY-37: the Patcher.
    {
        using alien::patcher::inputNode; using alien::patcher::outputNode;
        require(commands.executeWithPlugins(cmd::SetPatcher{RackStage::track, 0, 1}, capture, rebuild).changed && rack.parallel.patch.on && rack.parallel.patch.count == 3 && rack.valid(), "the Patcher turns on wired in series");
        require(!commands.executeWithPlugins(cmd::SetPatcher{RackStage::track, 0, 1}, capture, rebuild).changed, "turning it on again changes nothing");
        require(commands.executeWithPlugins(cmd::SetPatcher{RackStage::track, 0, 2, inputNode, 1, 0.5}, capture, rebuild).changed && rack.parallel.patch.find(inputNode, 1) >= 0 && rack.valid(), "a connection is added");
        require(commands.executeWithPlugins(cmd::SetPatcher{RackStage::track, 0, 2, inputNode, 1, 0.25}, capture, rebuild).changed && rack.parallel.patch.edges[static_cast<std::size_t>(rack.parallel.patch.find(inputNode, 1))].gain == 0.25f, "connecting again sets its level");
        const auto loop = commands.execute(cmd::SetPatcher{RackStage::track, 0, 2, 1, 0, 1.0});
        require(!loop.ok && loop.error.contains("loop"), "a connection that makes a loop is refused");
        const auto level = commands.execute(cmd::SetPatcher{RackStage::track, 0, 2, 0, 1, 9.0});
        require(!level.ok && level.error.contains("level"), "a level past +12 dB is refused");
        const auto missing = commands.execute(cmd::SetPatcher{RackStage::track, 0, 3, 1, 0});
        require(!missing.ok && missing.error.contains("not connected"), "disconnecting two nodes that are not connected is refused");
        const auto chainsOn = commands.execute(cmd::SetParallelRack{RackStage::track, 0, 2});
        require(!chainsOn.ok && chainsOn.error.contains("Turn off the Patcher"), "parallel chains need the Patcher off");
        require(commands.executeWithPlugins(cmd::SetPatcher{RackStage::track, 0, 3, inputNode, 1}, capture, rebuild).changed && rack.parallel.patch.find(inputNode, 1) < 0, "a connection is removed");
        require(commands.executeWithPlugins(cmd::SetPatcher{RackStage::track, 0, 0}, capture, rebuild).changed && !rack.parallel.patch.on && rack.parallel.isDefault(), "the Patcher turns off and clears");
        const auto off = commands.execute(cmd::SetPatcher{RackStage::track, 0, 2, inputNode, 0, 1.0});
        require(!off.ok && off.error.contains("Turn on the Patcher"), "connections need the Patcher on");
        require(commands.executeWithPlugins(cmd::SetParallelRack{RackStage::track, 0, 2}, capture, rebuild).changed, "fixture: chains on");
        const auto chained = commands.execute(cmd::SetPatcher{RackStage::track, 0, 1});
        require(!chained.ok && chained.error.contains("parallel chains first"), "the Patcher needs the parallel chains off");
        require(commands.executeWithPlugins(cmd::SetParallelRack{RackStage::track, 0, 0}, capture, rebuild).changed, "fixture: chains off again");
    }
    // Refusals change nothing.
    require(commands.executeWithPlugins(cmd::SetParallelRack{RackStage::track, 0, 2}, capture, rebuild).changed, "fixture: chains on again");
    auto before = d;
    auto history = historyOf(c);
    const auto refusedWith = [&](const cmd::Command& command, const char* text, const char* what) {
        const auto result = commands.execute(command);
        require(!result.ok && result.error.contains(text) && alien::sameContent(before, d) && historyOf(c) == history, what);
    };
    refusedWith(cmd::SetParallelRack{RackStage::track, 0, 1}, "0 (no parallel chains) or 2 to 4", "one chain is not parallel");
    refusedWith(cmd::SetParallelRack{RackStage::track, 0, 5}, "2 to 4", "five chains is too many");
    refusedWith(cmd::SetParallelRack{RackStage::track, 0, 2, true, 1.5}, "selector", "a selector past 1 is refused");
    refusedWith(cmd::SetParallelRack{RackStage::track, 0, 0, true}, "needs parallel chains", "a selector with no chains is refused");
    refusedWith(cmd::SetParallelRack{RackStage::track, 0, 3, false, 0.0, true}, "exactly two chains", "a mid/side split of three chains is refused");
    refusedWith(cmd::SetParallelRack{RackStage::track, 9, 2}, "no plugin rack", "a rack that does not exist is refused");
    refusedWith(cmd::SetParallelChain{RackStage::track, 0, 2, 1, 0, false}, "no chain 3", "a chain that does not exist is refused");
    refusedWith(cmd::SetParallelChain{RackStage::track, 0, 0, 5.0, 0, false}, "level", "a level past +12 dB is refused");
    refusedWith(cmd::SetParallelChain{RackStage::track, 0, 0, 1, 2.0, false}, "pan", "a pan past 1 is refused");
    refusedWith(cmd::SetEffectChain{RackStage::track, 0, 5, 0}, "no effect in FX slot 6", "a slot with no FX is refused");
    refusedWith(cmd::SetEffectChain{RackStage::track, 0, 0, 3}, "no chain 4", "a chain that does not exist is refused for an FX too");
    require(commands.executeWithPlugins(cmd::SetParallelRack{RackStage::track, 0, 0}, capture, rebuild).changed, "chains off");
    before = d; history = historyOf(c);
    refusedWith(cmd::SetEffectChain{RackStage::track, 0, 0, 1}, "Turn on parallel chains", "an FX cannot go to a chain in a serial rack");
    refusedWith(cmd::SetParallelChain{RackStage::track, 0, 0, 1, 0, false}, "Turn on parallel chains", "a chain mix needs parallel chains");
    {
        auto frozen = d; frozen.tracks[0].settings.freezeScene = 0;
        alien::device_edit::Edit e{alien::device_edit::Kind::setChains, RackStage::track, 0}; e.chains = 2;
        require(alien::device_edit::refusal(frozen, e).contains("Unfreeze"), "a frozen track refuses chain edits");
    }
    // It works on the master, a return and a bus too: they are racks like a track's.
    require(commands.execute(cmd::InsertDevice{RackStage::master, 0, 0, fx()}).changed && commands.execute(cmd::SetParallelRack{RackStage::master, 0, 2}).changed
            && d.masterPlugins.parallel.chains == 2, "the master can have parallel chains");

    // Arguments round-trip; a malformed one refuses.
    juce::String error;
    const auto parsedRack = cmd::parse("SetParallelRack", cmd::arguments(cmd::SetParallelRack{RackStage::bus, 1, 3, true, 0.75}), error);
    const auto* pr = parsedRack ? std::get_if<cmd::SetParallelRack>(&*parsedRack) : nullptr;
    require(pr && pr->stage == RackStage::bus && pr->rack == 1 && pr->chains == 3 && pr->selectorOn && pr->selector == 0.75, "SetParallelRack arguments round-trip");
    const auto parsedMs = cmd::parse("SetParallelRack", cmd::arguments(cmd::SetParallelRack{RackStage::track, 0, 2, false, 0.0, true}), error);
    const auto parsedFs = cmd::parse("SetParallelChain", cmd::arguments(cmd::SetParallelChain{RackStage::track, 0, 0, 1, 0, false, 440.0}), error);
    const auto* pfs = parsedFs ? std::get_if<cmd::SetParallelChain>(&*parsedFs) : nullptr;
    require(pfs && pfs->crossover == 440.0, "a crossover round-trips");
    const auto parsedPatch = cmd::parse("SetPatcher", cmd::arguments(cmd::SetPatcher{RackStage::master, 0, 2, -1, 3, 0.5}), error);
    const auto* pp = parsedPatch ? std::get_if<cmd::SetPatcher>(&*parsedPatch) : nullptr;
    require(pp && pp->stage == RackStage::master && pp->op == 2 && pp->from == -1 && pp->to == 3 && pp->gain == 0.5, "SetPatcher arguments round-trip");
    const auto* pm = parsedMs ? std::get_if<cmd::SetParallelRack>(&*parsedMs) : nullptr;
    require(pm && pm->chains == 2 && pm->midSide, "a mid/side SetParallelRack round-trips");
    const auto parsedChain = cmd::parse("SetParallelChain", cmd::arguments(cmd::SetParallelChain{RackStage::track, 2, 1, 1.5, -0.5, true}), error);
    const auto* pc = parsedChain ? std::get_if<cmd::SetParallelChain>(&*parsedChain) : nullptr;
    require(pc && pc->rack == 2 && pc->chain == 1 && pc->gain == 1.5 && pc->pan == -0.5 && pc->mute, "SetParallelChain arguments round-trip");
    const auto parsedFx = cmd::parse("SetEffectChain", cmd::arguments(cmd::SetEffectChain{RackStage::returnTrack, 0, 3, 2}), error);
    const auto* pf = parsedFx ? std::get_if<cmd::SetEffectChain>(&*parsedFx) : nullptr;
    require(pf && pf->stage == RackStage::returnTrack && pf->slot == 3 && pf->chain == 2, "SetEffectChain arguments round-trip");
    require(!cmd::parse("SetParallelRack", juce::JSON::parse("{\"stage\":\"track\",\"rack\":0}"), error).has_value(), "a missing argument is refused");

    // The saved rack keeps its chains (format 81); a serial rack writes nothing new.
    {
        alien::PluginRackState saved;
        saved.effects.push_back(fx()); saved.effects.push_back(fx()); saved.effects[1].chain = 1;
        const auto serial = alien::rackToVar(saved);
        require(!serial.getDynamicObject()->hasProperty("parallel") && !serial.getDynamicObject()->getProperty("effects")[0].getDynamicObject()->hasProperty("chain"),
                "a serial rack writes no chain fields");
        saved.effects[1].chain = 0;
        saved.parallel.chains = 2; saved.effects[1].chain = 1; saved.parallel.mix[1] = {0.5f, 0.25f, true}; saved.parallel.selectorOn = true; saved.parallel.selector = 0.4f;
        require(saved.valid(), "fixture: a valid parallel rack");
        alien::PluginRackState loaded;
        require(alien::rackFromVar(alien::rackToVar(saved), loaded) && loaded == saved && loaded.effects[1].chain == 1 && loaded.parallel.mix[1].mute, "a rack with chains round-trips");
        auto ms = saved; ms.parallel.selectorOn = false; ms.parallel.selector = 0.0f; ms.parallel.midSide = true;
        alien::PluginRackState msLoaded;
        require(ms.valid() && alien::rackFromVar(alien::rackToVar(ms), msLoaded) && msLoaded == ms && msLoaded.parallel.midSide, "a mid/side rack round-trips");
        auto pt = saved; pt.parallel = {}; pt.effects[1].chain = 0; pt.parallel.patch = alien::patcher::Graph::serial(2); pt.parallel.patch.connect(alien::patcher::inputNode, 1, 0.5f, 2);
        alien::PluginRackState ptLoaded;
        require(pt.valid() && alien::rackFromVar(alien::rackToVar(pt), ptLoaded) && ptLoaded == pt && ptLoaded.parallel.patch.on && ptLoaded.parallel.patch.count == 4, "a Patcher rack round-trips");
        auto ptBad = pt; ptBad.parallel.patch.edges[0].to = 7;
        require(!ptBad.valid(), "a Patcher edge to an FX the rack does not have is invalid");
        ptBad = pt; ptBad.postFader = 1;
        require(!ptBad.valid(), "a Patcher rack has no post-fader FX");
        ptBad = pt; ptBad.parallel.chains = 2;
        require(!ptBad.valid(), "a Patcher rack has no parallel chains");
        auto fs = saved; fs.parallel.selectorOn = false; fs.parallel.selector = 0.0f; fs.parallel.freqSplit = true; fs.parallel.mix[0].crossover = 700.0f;
        alien::PluginRackState fsLoaded;
        require(fs.valid() && alien::rackFromVar(alien::rackToVar(fs), fsLoaded) && fsLoaded == fs && fsLoaded.parallel.freqSplit && fsLoaded.parallel.mix[0].crossover == 700.0f, "a frequency-split rack round-trips");
        auto fsBad = fs; fsBad.parallel.mix[1].crossover = 900.0f;
        require(!fsBad.valid(), "the last band has no crossover");
        fsBad = fs; fsBad.parallel.freqSplit = false;
        require(!fsBad.valid(), "a crossover without a frequency split is invalid");
        auto msBad = ms; msBad.parallel.selectorOn = true; msBad.parallel.selector = 0.5f;
        require(!msBad.valid(), "a mid/side rack has no selector");
        msBad = ms; msBad.parallel.chains = 3;
        require(!msBad.valid(), "a mid/side rack has exactly two chains");
        auto bad = saved; bad.effects[0].chain = 2;
        require(!bad.valid(), "an FX in a chain the rack does not have is invalid");
        bad = saved; bad.parallel.mix[3].gain = 2.0f;
        require(!bad.valid(), "a mix for a chain the rack does not have is invalid");
        bad = saved; bad.parallel.chains = 0; bad.effects[1].chain = 0;
        require(!bad.valid(), "a mix and selector with no chains is invalid");
        bad = saved; bad.instrument.chain = 1;
        require(!bad.valid(), "the instrument is not in a chain");
        auto json = juce::JSON::parse(juce::JSON::toString(alien::rackToVar(saved)));
        json.getDynamicObject()->getProperty("parallel").getDynamicObject()->setProperty("chains", 7);
        alien::PluginRackState rejected;
        require(!alien::rackFromVar(json, rejected), "a saved rack with seven chains is refused on load");
    }
    // Rack presets keep their effects in series: parallel chains stay with the rack they were set up on.
    {
        alien::PluginRackState parallel;
        parallel.effects.push_back(fx()); parallel.effects.push_back(fx());
        parallel.parallel.chains = 2; parallel.effects[1].chain = 1; parallel.parallel.mix[1].mute = true;
        const auto fxPreset = alien::rack_preset::capture(parallel);
        juce::String presetError;
        const auto loadedFx = alien::rack_preset::fromJson(alien::rack_preset::toJson(fxPreset), presetError);
        require(fxPreset.valid() && fxPreset.effects[1].chain == 0 && !fxPreset.parallel.active() && loadedFx && loadedFx->effects.size() == 2 && loadedFx->valid(),
                "an FX rack preset of a parallel rack saves and loads as a plain series of effects");
        const auto wholePreset = alien::instrument_preset::capture(parallel);
        require(wholePreset.valid() && !wholePreset.parallel.active() && wholePreset.effects[1].chain == 0, "a whole-rack preset keeps its effects in series too");
    }
    std::puts("PASS: parallel effect chains as commands and in the saved project");
}
