#pragma once
// P0 WS-3 part 1: MIDI controls mapped to Session, transport and mixer targets. The mapping table is document state
// set by MapController and ClearControllerMapping; ControllerDispatcher turns a mapped control's moves into edits.
#include "ControllerDispatcher.h"

static void controlSurfaceChecks() {
    namespace cm = alien::controller_map;
    auto engine = std::make_unique<ToneEngine>();
    alien::ProjectController c(*engine);
    cmd::CommandEngine commands(c);
    c.pushDocumentToEngine();
    if (!c.document().returns[0].used) require(commands.execute(cmd::CreateReturn{}).ok && c.document().returns[0].used, "return A for a send target");
    while (c.document().trackCount() < 3) require(commands.execute(cmd::CreateTrack{}).ok, "three tracks");
    c.markAsNewBaseline();
    const auto& mappings = c.document().controllerMappings;

    require(cmd::name(cmd::Command{cmd::MapController{}}) == "MapController" && cmd::name(cmd::Command{cmd::ClearControllerMapping{}}) == "ClearControllerMapping",
            "the controller commands have stable appended names");

    // Every mapping edit: Preview changes nothing live, execute matches it, one named Undo step that Undo reverses.
    const auto step = [&](const cmd::Command& edit, const char* label, const std::function<bool()>& happened, const char* what) {
        const auto before = c.document();
        const auto history = historyOf(c);
        const auto preview = commands.preview(edit);
        require(preview.ok && preview.changed && historyOf(c) == history && alien::sameContent(before, c.document()), what);
        const auto result = commands.execute(edit);
        require(result.ok && result.changed && alien::sameContent(preview.after, c.document()) && c.undoLabel() == label && happened(), what);
        require(c.undo() && alien::sameContent(before, c.document()), what);
        require(c.redo() && happened(), what);
    };
    const auto track1 = c.document().trackId(alien::TrackRole::session, 1).value;
    step(cmd::MapController{cm::Kind::trackVolume, 1, -1, 0, 7}, "Map MIDI control",
         [&] { return mappings.size() == 1 && mappings[0] == cm::Mapping{0, 7, {cm::Kind::trackVolume, track1, -1}}; },
         "MapController binds a CC to a track's volume, by the track's identity");
    step(cmd::MapController{cm::Kind::trackMute, 1, -1, 0, 20}, "Map MIDI control", [&] { return mappings.size() == 2; }, "a button to a track's mute");
    step(cmd::MapController{cm::Kind::send, 2, 0, 0, 21}, "Map MIDI control", [&] { return mappings.size() == 3 && mappings.back().target.slot == 0; }, "a knob to a send");
    step(cmd::MapController{cm::Kind::scene, -1, 0, 1, 24}, "Map MIDI control", [&] { return mappings.size() == 4; }, "a pad to scene 1");
    step(cmd::MapController{cm::Kind::play, -1, -1, 1, 25}, "Map MIDI control", [&] { return mappings.size() == 5; }, "and one to Play");
    step(cmd::MapController{cm::Kind::stop, -1, -1, 1, 25}, "Map MIDI control",
         [&] { return mappings.size() == 5 && mappings.back().target.kind == cm::Kind::stop; }, "mapping a control again moves it to its new target");
    step(cmd::ClearControllerMapping{1, 25}, "Unmap MIDI control", [&] { return mappings.size() == 4; }, "ClearControllerMapping removes one");
    step(cmd::MapController{cm::Kind::macro, 1, 3, 0, 30}, "Map MIDI control",
         [&] { return mappings.size() == 5 && mappings.back().target == cm::Target{cm::Kind::macro, track1, 3}; }, "a knob to a track rack's macro 4");
    require(cmd::describe(c.document(), cmd::MapController{cm::Kind::macro, 1, 3, 0, 30}).contains("macro 4"), "it names the macro");
    const cmd::MapController plugin{cm::Kind::pluginParameter, -1, -1, 0, 31, 0x1234, "cutoff"};
    step(plugin, "Map MIDI control",
         [&] { return mappings.size() == 6 && mappings.back().target == cm::Target{cm::Kind::pluginParameter, 0, -1, 0x1234, "cutoff"}; },
         "a knob to a plugin parameter, by the plugin's identity and the parameter's ID");
    require(cmd::describe(c.document(), plugin).contains("cutoff"), "it names the parameter");
    const auto track2 = c.document().trackId(alien::TrackRole::session, 2).value;
    const cmd::MapController clipPad{cm::Kind::clip, 2, 1, 1, 26};
    step(clipPad, "Map MIDI control",
         [&] { return mappings.size() == 7 && mappings.back().target == cm::Target{cm::Kind::clip, track2, 1}; },
         "a pad to one clip, by its track's identity and its scene");
    require(cmd::describe(c.document(), clipPad).contains("launch clip") && cmd::describe(c.document(), clipPad).contains("scene 2"), "it names the clip");
    require(cmd::describe(c.document(), cmd::MapController{cm::Kind::trackPan, 1, -1, 2, 10}).contains("channel 3 CC 10"), "it names the control");
    {
        const auto says = [&](const cmd::Command& edit, const char* why) {
            const auto before = c.document();
            const auto preview = commands.preview(edit);
            const auto result = commands.execute(edit);
            require(!preview.ok && !result.ok && result.error.contains(why) && alien::sameContent(before, c.document()), why);
        };
        says(cmd::MapController{cm::Kind::play, -1, -1, 16, 1}, "channel from 0 to 15");
        says(cmd::MapController{cm::Kind::play, -1, -1, 0, 128}, "CC from 0 to 127");
        says(cmd::MapController{cm::Kind::trackVolume, 99, -1, 0, 1}, "no track 99");
        says(cmd::MapController{cm::Kind::send, 1, 5, 0, 1}, "return that exists");
        says(cmd::MapController{cm::Kind::play, 1, -1, 0, 1}, "takes a track");
        says(cmd::MapController{cm::Kind::trackMute, 1, 2, 0, 1}, "takes a slot");
        says(cmd::MapController{cm::Kind::macro, 1, 8, 0, 1}, "slot is the macro");
        says(cmd::MapController{cm::Kind::macro, -1, 0, 0, 1}, "no track -1");
        says(cmd::MapController{cm::Kind::pluginParameter, -1, -1, 0, 1}, "needs a plugin instance and a parameter ID");
        says(cmd::MapController{cm::Kind::pluginParameter, -1, -1, 0, 1, 0x1234, ""}, "needs a plugin instance and a parameter ID");
        says(cmd::MapController{cm::Kind::pluginParameter, 1, -1, 0, 1, 0x1234, "cutoff"}, "not a track or slot");
        says(cmd::MapController{cm::Kind::trackVolume, 1, -1, 0, 1, 0x1234, "cutoff"}, "Only a plugin parameter target");
        says(cmd::MapController{cm::Kind::scene, -1, 999, 0, 1}, "no scene 999");
        says(cmd::MapController{cm::Kind::clip, 1, 999, 0, 1}, "no scene 999");
        says(cmd::MapController{cm::Kind::clip, 1, -1, 0, 1}, "no scene -1");
        says(cmd::MapController{cm::Kind::clip, -1, 0, 0, 1}, "no track -1");
        says(cmd::MapController{cm::Kind::clip, 99, 0, 0, 1}, "no track 99");
        says(cmd::MapController{static_cast<cm::Kind>(12), -1, -1, 0, 1}, "target is scene");
        says(cmd::ClearControllerMapping{5, 5}, "No MIDI control is mapped");
    }

    // The dispatcher: the audio thread learns which controls are mapped, and their moves become edits.
    alien::MidiControllerMappings audio;
    alien::MidiControllerEventQueue queue;
    alien::ControllerDispatcher dispatcher;
    int launched = -1; bool playing = false;
    dispatcher.launchScene = [&](int scene) { launched = scene; };
    dispatcher.stopAll = [&] { launched = -2; };
    std::pair<int, int> launchedClip{-1, -1};
    dispatcher.launchClip = [&](int track, int scene) { launchedClip = {track, scene}; };
    dispatcher.isPlaying = [&] { return playing; };
    dispatcher.togglePlay = [&] { playing = !playing; };
    dispatcher.sync(c.document(), audio);
    require(audio.isMapped(0, 7) && audio.isMapped(0, 20) && audio.isMapped(1, 24) && !audio.isMapped(1, 25), "sync tells the audio thread what is mapped");
    const auto move = [&](int channel, int control, int value) {
        if (audio.processCC(channel, control, value)) queue.push({static_cast<std::int16_t>(channel * 128 + control), static_cast<std::int16_t>(value)});
    };
    const auto volumeOf = [&](int t) { return c.document().tracks[static_cast<std::size_t>(t)].settings.gain; };
    const float startGain = volumeOf(1);
    move(0, 7, 20); move(0, 7, 60); move(0, 7, 100);
    require(dispatcher.drain(queue, c) == 1 && std::abs(volumeOf(1) - 1.0f) < 1e-6f, "a fader's last value of a tick sets the volume (100 is unity)");
    move(0, 7, 50);
    require(dispatcher.drain(queue, c) == 1 && std::abs(volumeOf(1) - 0.25f) < 1e-6f, "and follows it");
    require(c.undoLabel() == "Set track volume" && c.undo() && volumeOf(1) == startGain && c.undoLabel() == "Map MIDI control" && c.redo(),
            "a fader sweep is one Undo step, which Undo reverses whole");
    const auto muted = [&] { return c.document().tracks[1].settings.mute; };
    const bool wasMuted = muted();
    move(0, 20, 127);
    require(dispatcher.drain(queue, c) == 1 && muted() != wasMuted, "a button press toggles mute");
    move(0, 20, 127); move(0, 20, 0);
    require(dispatcher.drain(queue, c) == 0 && muted() != wasMuted, "holding or releasing it does nothing more");
    move(0, 20, 100);
    require(dispatcher.drain(queue, c) == 1 && muted() == wasMuted, "the next press toggles it back");
    move(0, 20, 127); queue.push({});
    dispatcher.drain(queue, c);
    move(0, 20, 127);
    require(dispatcher.drain(queue, c) == 1, "a device reset counts held buttons as released");
    move(0, 21, 127);
    require(dispatcher.drain(queue, c) == 1 && c.document().tracks[2].settings.send[0] == 1.0f, "a knob sets a send");
    move(1, 24, 127);
    require(dispatcher.drain(queue, c) == 1 && launched == 0, "a pad launches its scene");
    move(1, 26, 127);
    require(dispatcher.drain(queue, c) == 1 && launchedClip == std::pair<int, int>{2, 1} && launched == 0, "a pad launches its clip, and only its clip");
    launchedClip = {-1, -1};
    move(1, 26, 127); move(1, 26, 0);
    require(dispatcher.drain(queue, c) == 0 && launchedClip.first == -1, "holding or releasing it launches nothing more");
    move(1, 26, 100);
    require(dispatcher.drain(queue, c) == 1 && launchedClip == std::pair<int, int>{2, 1}, "the next press launches it again");
    {
        int pushed = 0;
        dispatcher.macrosChanged = [&] { ++pushed; };
        const auto macroOf = [&] { return c.document().tracks[1].plugins.macros[3].value; };
        const float startMacro = macroOf();
        move(0, 30, 127);
        require(dispatcher.drain(queue, c) == 1 && macroOf() == 1.0f && pushed == 1, "a knob turns a rack macro and the host is told");
        move(0, 30, 0);
        require(dispatcher.drain(queue, c) == 1 && macroOf() == 0.0f && pushed == 2, "and follows it to 0");
        require(c.undoLabel() == "Move macro" && c.undo() && macroOf() == startMacro && c.redo() && macroOf() == 0.0f,
                "a macro sweep is one Undo step");
        // A plugin parameter is set in the plugin as its own window sets it: not an Undo step; a plugin not loaded moves nothing.
        alien::automation::ParameterTarget setTarget; float setValue = -1; bool loaded = true;
        dispatcher.setPluginParameter = [&](const alien::automation::ParameterTarget& t, float v) { setTarget = t; setValue = v; return loaded; };
        const auto history = historyOf(c);
        move(0, 31, 127);
        require(dispatcher.drain(queue, c) == 1 && setTarget == alien::automation::ParameterTarget{0x1234, "cutoff"} && setValue == 1.0f && historyOf(c) == history,
                "a knob sets its plugin parameter, outside the Undo history");
        move(0, 31, 0);
        require(dispatcher.drain(queue, c) == 1 && setValue == 0.0f, "and follows it");
        loaded = false; move(0, 31, 64);
        require(dispatcher.drain(queue, c) == 0, "a plugin that is not loaded moves nothing");
        require(cm::parameterValue(200) == 1.0f && cm::parameterValue(0) == 0.0f, "CC values map onto 0 to 1");
        require(cm::macroValue(-5) == 0.0 && cm::macroValue(127) == 1.0 && std::abs(cm::macroValue(64) - 64.0 / 127.0) < 1e-12, "CC values map 0 to 127 onto 0 to 1");
    }
    require(commands.execute(cmd::MapController{cm::Kind::play, -1, -1, 1, 25}).ok, "Play mapped again");
    dispatcher.sync(c.document(), audio);
    move(1, 25, 127);
    require(dispatcher.drain(queue, c) == 1 && playing, "Play starts the transport");
    move(1, 25, 0); move(1, 25, 127);
    require(dispatcher.drain(queue, c) == 0 && playing, "and does nothing while it plays");
    require(c.undo() && !c.document().controllerMappings.empty(), "Undo the Play mapping");
    dispatcher.sync(c.document(), audio);
    require(!audio.isMapped(1, 25), "sync follows Undo");
    // A deleted track's mapping stays in the table and moves nothing.
    require(commands.execute(cmd::DeleteTrack{1}).ok, "delete track 1");
    dispatcher.sync(c.document(), audio);
    move(0, 7, 127);
    require(dispatcher.drain(queue, c) == 0 && cm::mappingFor(c.document().controllerMappings, 7) != nullptr, "a stale track target is kept and ignored");
    launchedClip = {-1, -1};
    move(1, 26, 0); move(1, 26, 127);
    require(dispatcher.drain(queue, c) == 1 && launchedClip == std::pair<int, int>{1, 1}, "a clip pad follows its track when tracks above it are deleted");
    require(commands.execute(cmd::DeleteTrack{1}).ok, "delete the track the clip pad points at");
    dispatcher.sync(c.document(), audio);
    launchedClip = {-1, -1};
    move(1, 26, 0); move(1, 26, 127);
    require(dispatcher.drain(queue, c) == 0 && launchedClip.first == -1 && cm::mappingFor(c.document().controllerMappings, 1 * 128 + 26) != nullptr,
            "a clip pad whose track is gone is kept and launches nothing");

    // Scripts.
    juce::String error;
    for (const cmd::Command& command : {cmd::Command{cmd::MapController{cm::Kind::send, 2, 0, 3, 40}}, cmd::Command{cmd::MapController{cm::Kind::scene, -1, 2, 0, 1}},
                                        cmd::Command{cmd::MapController{cm::Kind::stopAll, -1, -1, 15, 127}}, cmd::Command{cmd::ClearControllerMapping{3, 40}},
                                        cmd::Command{cmd::MapController{cm::Kind::macro, 1, 5, 2, 50}}, cmd::Command{cmd::MapController{cm::Kind::clip, 1, 3, 5, 70}},
                                        cmd::Command{cmd::MapController{cm::Kind::pluginParameter, -1, -1, 4, 60, 0xabcdef0123456789ull, "Filter Cutoff"}}}) {
        error.clear();
        const auto parsed = cmd::parse(cmd::name(command), juce::JSON::parse(juce::JSON::toString(cmd::arguments(command))), error);
        require(parsed && parsed->index() == command.index() && juce::JSON::toString(cmd::arguments(*parsed)) == juce::JSON::toString(cmd::arguments(command)),
                "controller commands round-trip through JSON");
    }
    error.clear();
    require(!cmd::parse("MapController", juce::JSON::parse(R"({"target": "fader", "channel": 0, "controller": 1})"), error) && error.contains("needs \"target\""),
            "an unknown target name is refused by the script");
}
