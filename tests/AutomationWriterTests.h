#pragma once
// P0 WS-5 part 4: recorded automation. WriteAutomationLane replaces a lane's points over a range as one Undo step;
// AutomationWriter turns the mixer's moves while the Song plays into those edits, by each lane's write mode.
#include "AutomationWriter.h"

static void automationWriterChecks() {
    namespace au = alien::automation;
    auto engine = std::make_unique<ToneEngine>();
    alien::ProjectController c(*engine);
    cmd::CommandEngine commands(c);
    c.pushDocumentToEngine();
    if (!c.document().returns[0].used) require(commands.execute(cmd::CreateReturn{}).ok, "return A for a send lane");
    while (c.document().trackCount() < 2) require(commands.execute(cmd::CreateTrack{}).ok, "two tracks");
    require(commands.execute(cmd::SetTrackVolume{0, 1.0}).ok && commands.execute(cmd::SetTrackPan{1, 0.0}).ok, "a known mix");
    c.markAsNewBaseline();
    const auto lane = [](int track, au::Parameter p) { alien::automation_edit::LaneRef r; r.track = track; r.parameter = p; return r; };
    const auto points = [&](int track, au::Parameter p) {
        for (const auto& l : c.timeline().automationLanes) if (l.track == track && l.parameter == p) return l.points;
        return std::vector<au::Point>{};
    };
    const auto pts = [](std::vector<au::Point> v) { return std::make_shared<const std::vector<au::Point>>(std::move(v)); };
    const auto gain = [&](int t) { return static_cast<float>(c.document().tracks[static_cast<std::size_t>(t)].settings.gain); };
    const auto pan = [&](int t) { return static_cast<float>(c.document().tracks[static_cast<std::size_t>(t)].settings.pan); };

    // The command: a range of the lane becomes the written points; the rest of the lane stays.
    require(cmd::name(cmd::Command{cmd::WriteAutomationLane{}}) == "WriteAutomationLane", "WriteAutomationLane has a stable appended name");
    require(commands.execute(cmd::AddAutomationPoint{lane(0, au::Parameter::volume), 0, 0.2f}).ok
            && commands.execute(cmd::AddAutomationPoint{lane(0, au::Parameter::volume), 500, 0.4f}).ok
            && commands.execute(cmd::AddAutomationPoint{lane(0, au::Parameter::volume), 2000, 0.6f}).ok, "a drawn lane");
    {
        const cmd::Command write = cmd::WriteAutomationLane{lane(0, au::Parameter::volume), 100, 1000, pts({{100, 1.0f}, {900, 1.5f}})};
        const auto before = c.document();
        const auto preview = commands.preview(write);
        require(preview.ok && preview.changed && alien::sameContent(before, c.document()), "Preview changes nothing live");
        require(cmd::describe(c.document(), write).contains("Record 2 points from tick 100 to 1000"), "it says what it records");
        const auto result = commands.execute(write);
        require(result.ok && alien::sameContent(preview.after, c.document()) && c.undoLabel() == "Record automation", "execute matches Preview, one named step");
        const auto written = points(0, au::Parameter::volume);
        require(written.size() == 4 && written[0].tick == 0 && written[1] == au::Point{100, 1.0f} && written[2] == au::Point{900, 1.5f} && written[3].tick == 2000,
                "the point inside the range is replaced; those outside are kept");
        require(c.undo() && alien::sameContent(before, c.document()), "one Undo puts the drawn points back");
        const auto says = [&](const cmd::Command& edit, const char* why) {
            const auto r = commands.execute(edit);
            require(!r.ok && r.error.contains(why) && alien::sameContent(before, c.document()), why);
        };
        says(cmd::WriteAutomationLane{lane(0, au::Parameter::volume), 100, 50, pts({})}, "inside the song");
        says(cmd::WriteAutomationLane{lane(0, au::Parameter::volume), 100, 1000, pts({{1200, 1.0f}})}, "inside the recorded range");
        says(cmd::WriteAutomationLane{lane(0, au::Parameter::volume), 100, 1000, pts({{300, 1.0f}, {200, 1.0f}})}, "tick order");
        says(cmd::WriteAutomationLane{lane(0, au::Parameter::volume), 100, 1000, pts({{300, 3.0f}})}, "volume automation value");
        says(cmd::WriteAutomationLane{lane(0, au::Parameter::volume), 100, 1000, nullptr}, "needs its points");
        require(commands.preview(cmd::WriteAutomationLane{lane(1, au::Parameter::pan), 0, 10, pts({})}).ok
                && !commands.preview(cmd::WriteAutomationLane{lane(1, au::Parameter::pan), 0, 10, pts({})}).changed, "writing nothing where there is no lane changes nothing");
    }
    require(commands.execute(cmd::RemoveAutomationPoint{lane(0, au::Parameter::volume), 0}).ok
            && commands.execute(cmd::RemoveAutomationPoint{lane(0, au::Parameter::volume), 500}).ok
            && commands.execute(cmd::RemoveAutomationPoint{lane(0, au::Parameter::volume), 2000}).ok, "an empty volume lane");

    alien::AutomationWriter writer;
    const auto play = [&](std::int64_t tick, double ms) { return writer.update(c, {true, tick}, ms); };
    const auto stop = [&](double ms) { return writer.update(c, {false, -1}, ms); };
    const auto setMode = [&](alien::automation_edit::LaneRef r, au::WriteMode m) { require(commands.execute(cmd::SetAutomationMode{r, m}).ok, "arm a lane"); };

    // Write: from where the pass starts to stop; the fader goes back to where it was; one Undo step.
    setMode(lane(0, au::Parameter::volume), au::WriteMode::write);
    require(play(0, 0) == 0 && writer.writingMask(0) == 1u && writer.writingMask(1) == 0u, "write records from the first tick, and the engine plays the fader");
    require(commands.execute(cmd::SetTrackVolume{0, 0.5}).ok, "the fader moves");
    require(play(480, 50) == 0 && play(960, 100) == 0 && play(1440, 150) == 0, "writing commits nothing while it plays");
    require(stop(200) == 1 && writer.writingMask(0) == 0u && !writer.writing(), "stop commits the pass");
    {
        const auto written = points(0, au::Parameter::volume);
        require(written.size() == 3 && written[0] == au::Point{0, 1.0f} && written[1] == au::Point{480, 0.5f} && written[2] == au::Point{1440, 0.5f},
                "the curve as played; a held value keeps only its ends");
    }
    require(gain(0) == 1.0f && c.undoLabel() == "Record automation", "the fader is put back where the pass began, in the same step");
    require(c.undo() && points(0, au::Parameter::volume).empty() && gain(0) == 0.5f, "one Undo removes the pass and the put-back");
    require(c.redo() && points(0, au::Parameter::volume).size() == 3 && gain(0) == 1.0f, "Redo brings both back");
    setMode(lane(0, au::Parameter::volume), au::WriteMode::read);

    // Latch: nothing until the first move, then the last value is held until stop.
    setMode(lane(1, au::Parameter::pan), au::WriteMode::latch);
    require(play(0, 1000) == 0 && writer.writingMask(1) == 0u, "latch waits for a move");
    require(commands.execute(cmd::SetTrackPan{1, 0.5}).ok && play(480, 1050) == 0 && writer.writingMask(1) == 2u, "a move starts it");
    require(play(960, 3000) == 0 && writer.writingMask(1) == 2u, "it keeps writing after the control rests");
    require(stop(3050) == 1, "stop commits");
    {
        const auto written = points(1, au::Parameter::pan);
        require(written.size() == 3 && written[0] == au::Point{0, 0.0f} && written[1] == au::Point{480, 0.5f} && written[2] == au::Point{960, 0.5f},
                "the pass begins with the value before the move, at the tick before it");
    }
    require(pan(1) == 0.0f, "the pan knob is put back");
    setMode(lane(1, au::Parameter::pan), au::WriteMode::read);

    // Touch: only while the control moves, committed when it rests, over what the lane held.
    const auto vol = lane(0, au::Parameter::volume);
    require(commands.execute(cmd::WriteAutomationLane{vol, 0, 3840, pts({{0, 1.0f}, {3840, 1.0f}})}).ok, "a flat lane");
    setMode(vol, au::WriteMode::touch);
    require(play(0, 5000) == 0 && writer.writingMask(0) == 0u, "touch waits for a move");
    require(commands.execute(cmd::SetTrackVolume{0, 0.3}).ok && play(480, 5050) == 0 && writer.writingMask(0) == 1u, "a move starts it");
    require(play(960, 5100) == 0 && writer.writingMask(0) == 1u, "it writes while the control was just moved");
    require(play(1440, 5800) == 1 && writer.writingMask(0) == 0u && c.undoLabel() == "Record automation", "resting past the release time commits it while playing");
    {
        const auto written = points(0, au::Parameter::volume);
        require(written.size() == 4 && written[0] == au::Point{0, 1.0f} && written[1] == au::Point{480, 0.3f} && written[2] == au::Point{960, 0.3f}
                && written[3] == au::Point{3840, 1.0f}, "the touched range is replaced and the lane goes on after it");
    }
    require(gain(0) == 1.0f, "the fader returns to its value from before the touch");
    require(play(1920, 5850) == 0 && !writer.writing(), "putting the fader back is not a move");
    require(stop(5900) == 0, "nothing is left to commit at stop");

    // A loop wrap commits the pass so far and goes on writing; the fader is put back only when the pass ends.
    setMode(vol, au::WriteMode::write);
    require(play(0, 7000) == 0 && commands.execute(cmd::SetTrackVolume{0, 0.8}).ok && play(960, 7050) == 0, "a write pass");
    require(play(240, 7100) == 1 && writer.writing() && gain(0) == 0.8f, "the wrap commits and keeps writing, the fader where it is");
    require(stop(7150) == 1 && gain(0) == 1.0f, "stop commits the second pass and puts the fader back");
    setMode(vol, au::WriteMode::read);

    // A rack macro's lane records its knob like a fader, and the engine plays the knob while it is written.
    const auto macro = alien::automation_edit::macroLaneRef(alien::RackStage::track, 0, 2);
    const auto rackId = c.document().trackId(alien::TrackRole::session, 0).value;
    const auto macroValue = [&] { return c.document().tracks[0].plugins.macros[2].value; };
    const auto macroPoints = [&] {
        for (const auto& l : c.timeline().macroLanes) if (l.track == rackId && l.macro == 2) return l.points;
        return std::vector<au::Point>{};
    };
    require(commands.execute(cmd::SetRackMacro{alien::RackStage::track, 0, 2, 0.25}).ok, "a macro at a quarter");
    setMode(macro, au::WriteMode::write);
    require(play(0, 9000) == 0 && writer.macrosWriting().size() == 1 && writer.macrosWriting()[0] == std::pair<std::uint64_t, std::uint32_t>{rackId, 1u << 2}
            && writer.writingMask(0) == 0u, "a written macro lane is named by its rack's identity, apart from the track's mixer lanes");
    engine->setMacrosWriting(writer.macrosWriting());
    require(engine->macroLaneWriting(rackId, 2) && !engine->macroLaneWriting(rackId, 1) && !engine->macroLaneWriting(rackId + 1, 2),
            "the engine knows exactly which macro lane is written");
    require(commands.execute(cmd::SetRackMacro{alien::RackStage::track, 0, 2, 0.75}).ok && play(480, 9050) == 0 && play(960, 9100) == 0, "the knob moves");
    require(stop(9150) == 1 && c.undoLabel() == "Record automation" && writer.macrosWriting().empty(), "stop commits the macro pass");
    {
        const auto written = macroPoints();
        require(written.size() == 3 && written[0] == au::Point{0, 0.25f} && written[1] == au::Point{480, 0.75f} && written[2] == au::Point{960, 0.75f},
                "the macro's curve as played");
    }
    require(macroValue() == 0.25f, "the knob is put back where the pass began");
    engine->setMacrosWriting(writer.macrosWriting());
    require(!engine->macroLaneWriting(rackId, 2), "the engine plays the lane again");
    require(c.undo() && macroPoints().empty() && macroValue() == 0.75f, "one Undo removes the macro pass and the put-back");
    require(c.redo(), "Redo");
    setMode(macro, au::WriteMode::read);
    require(play(0, 9500) == 0 && writer.macrosWriting().empty() && stop(9550) == 0, "a lane set back to Off records nothing");
    std::cout << "Recorded automation (WriteAutomationLane; write, latch, touch, loop wrap, macro lanes) passed\n";
    // PARITY-15: a synth setting's lane records its knob, and the knob is put back.
    {
        const auto cutoff = lane(0, au::Parameter::synthCutoff);
        require(au::sendIndex(au::Parameter::synthCutoff) == -1, "a synth lane is no send");
        setMode(cutoff, au::WriteMode::write);
        const auto settings = [&] { return c.document().tracks[0].settings; };
        auto patch = *alien::user_synth::synthPatchOf(settings());
        const int base = settings().preset;
        patch.cutoff = 20.0f;
        require(commands.execute(cmd::SetTrackUserPatch{0, base, patch}).ok && play(0, 20000) == 0, "a write pass on the cutoff");
        require((writer.writingMask(0) & (1u << static_cast<unsigned>(au::Parameter::synthCutoff))) != 0, "the engine is told");
        patch.cutoff = 20000.0f;
        require(commands.execute(cmd::SetTrackUserPatch{0, base, patch}).ok && play(480, 20050) == 0 && stop(20100) == 1, "the knob moves and is recorded");
        const auto written = points(0, au::Parameter::synthCutoff);
        require(written.size() == 2 && written[0].value == 0.0f && written[1].value == 1.0f, "as knob positions");
        require(settings().customPatch.cutoff == 20.0f, "the cutoff is put back");
        setMode(cutoff, au::WriteMode::read);
    }

    // PARITY-33 part 6: the master's, a return's and a bus's faders record into their lanes, and are put back.
    {
        const auto mixLaneRef = [](au::MixStage stage, int index, au::Parameter p) {
            alien::automation_edit::LaneRef r; r.mixStage = static_cast<int>(stage); r.mixIndex = index; r.parameter = p; return r;
        };
        const auto mixPoints = [&](au::MixStage stage, int index, au::Parameter p) {
            for (const auto& l : c.timeline().mixLanes) if (l.stage == stage && l.index == index && l.parameter == p) return l.points;
            return std::vector<au::Point>{};
        };
        const auto master = mixLaneRef(au::MixStage::master, 0, au::Parameter::volume);
        const auto ret = mixLaneRef(au::MixStage::returnTrack, 0, au::Parameter::pan);
        require(commands.execute(cmd::SetMasterVolume{1.0}).ok && commands.execute(cmd::SetReturnPan{0, 0.0}).ok, "a known master and return");
        setMode(master, au::WriteMode::write);
        setMode(ret, au::WriteMode::write);
        require(play(0, 30000) == 0 && writer.mixWriting() == ((1ull << au::mixSlot(au::MixStage::master, 0, au::Parameter::volume))
                | (1ull << au::mixSlot(au::MixStage::returnTrack, 0, au::Parameter::pan))), "both lanes are being written, and the engine is told");
        engine->mixWriting.store(writer.mixWriting());
        require(commands.execute(cmd::SetMasterVolume{2.5}).ok && commands.execute(cmd::SetReturnPan{0, -0.5}).ok, "the faders move");
        require(play(480, 30050) == 0 && stop(30100) == 2 && writer.mixWriting() == 0, "stop commits both passes");
        const auto m = mixPoints(au::MixStage::master, 0, au::Parameter::volume);
        const auto r = mixPoints(au::MixStage::returnTrack, 0, au::Parameter::pan);
        require(m.size() == 2 && m.back().value == 2.5f && r.size() == 2 && r.back().value == -0.5f, "what moved is recorded in the lanes' own units");
        require(c.document().masterGain == 1.0f && c.document().returns[0].settings.pan == 0.0f, "the faders are put back");
        require(c.undo() && mixPoints(au::MixStage::master, 0, au::Parameter::volume).empty() && c.document().masterGain == 2.5f, "one Undo removes the passes and the put-back");
        require(c.redo(), "Redo");
        setMode(master, au::WriteMode::read);
        setMode(ret, au::WriteMode::read);
        engine->mixWriting.store(0);
        std::cout << "Recorded mixer automation (master, return) passed\n";
    }

    // PARITY-33: a Channel Rack channel's knob and a track's mute switch record too.
    {
        alien::automation_edit::LaneRef channel; channel.mixStage = 3; channel.mixIndex = 1; channel.parameter = au::Parameter::volume;
        alien::automation_edit::LaneRef mute; mute.track = 0; mute.parameter = au::Parameter::mute;
        require(commands.execute(cmd::SetRackChannelVolume{1, 0.5}).ok && commands.execute(cmd::SetTrackMute{0, false}).ok, "a known channel and track");
        setMode(channel, au::WriteMode::write);
        setMode(mute, au::WriteMode::write);
        require(play(0, 40000) == 0 && writer.channelsWriting()[0] == (1ull << 1), "the engine is told which channels are written");
        require((writer.writingMask(0) & (1u << static_cast<unsigned>(au::Parameter::mute))) != 0, "and the track's mute");
        require(commands.execute(cmd::SetRackChannelVolume{1, 1.0}).ok && commands.execute(cmd::SetTrackMute{0, true}).ok, "both move");
        require(play(480, 40050) == 0 && stop(40100) == 2, "stop commits both passes");
        const auto* volume = alien::automation_edit::pointsOf(c.document(), channel);
        const auto* muted = alien::automation_edit::pointsOf(c.document(), mute);
        require(volume != nullptr && volume->back().value == 1.0f && muted != nullptr && muted->back().value == 1.0f, "recorded");
        require(c.document().channelRack.channels[1].volume == 0.5f && !c.document().tracks[0].settings.mute, "and put back");
        setMode(channel, au::WriteMode::read);
        setMode(mute, au::WriteMode::read);
        std::cout << "Recorded channel and mute automation passed\n";
    }

}
