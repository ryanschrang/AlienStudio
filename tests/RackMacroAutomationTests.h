#pragma once
// RACK-01 part 2 (T2-02): a rack macro's Song lane, through the automation commands. The lane names its rack by
// universal track identity, so it follows a moved track and a deleted track's lane moves nothing; it is saved
// (format 41); what the audio thread plays is the lane with the parameters the macro moves, resolved when the Song
// is published. PluginAutomationPlaybackTests checks the playback and the automation editor.
static void rackMacroAutomationChecks() {
    using alien::RackStage;
    namespace au = alien::automation;
    namespace ae = alien::automation_edit;
    const auto bar = alien::timeline::ticksPerBar;
    auto engine = std::make_unique<ToneEngine>(); alien::ProjectController c(*engine); cmd::CommandEngine commands(c);
    c.pushDocumentToEngine();
    require(c.document().trackCount() >= 2, "two tracks for the macro lanes");
    require(commands.execute(cmd::InsertDevice{RackStage::track, 1, 0, deviceEffect("Filter")}).changed
            && commands.execute(cmd::InsertDevice{RackStage::master, 0, 0, deviceEffect("Glue")}).changed, "macro lane fixture devices");
    const auto filter = c.document().tracks[1].plugins.effects[0].instanceId, glue = c.document().masterPlugins.effects[0].instanceId;
    require(commands.execute(cmd::MapRackMacro{RackStage::track, 1, 2, filter, "cutoff", 0.2, 0.6}).changed
            && commands.execute(cmd::MapRackMacro{RackStage::master, 0, 0, glue, "threshold", 1, 0}).changed, "map the macros");
    c.markAsNewBaseline();
    const auto& song = c.timeline();
    const auto trackOne = c.document().trackId(alien::TrackRole::session, 1).value;
    const auto macro = ae::macroLaneRef(RackStage::track, 1, 2);
    const auto masterMacro = ae::macroLaneRef(RackStage::master, 0, 0);

    // The lane: the same model as a plugin parameter's (0 to 1), with its own rules.
    {
        au::MacroLane lane{trackOne, 2, true, {}};
        require(lane.put({0, 0.0f, au::Curve::linear}) && lane.put({bar, 1.0f, au::Curve::linear}) && lane.valid(bar)
                && std::abs(lane.valueAt(bar / 4.0, 0.5f) - 0.25f) < 1e-6f, "a macro lane ramps between its points");
        lane.enabled = false;
        require(lane.valueAt(bar / 4.0, 0.5f) == 0.5f, "a lane that does not play leaves the value it is given");
        require(!au::MacroLane{0, 2, true, {}}.valid(bar) && !au::MacroLane{trackOne, 8, true, {}}.valid(bar) && !au::MacroLane{trackOne, -1, true, {}}.valid(bar),
                "a macro lane needs a rack identity and a macro from 0 to 7");
        auto twice = c.timeline();
        twice.macroLanes = {{trackOne, 2, true, {}}, {trackOne, 2, false, {}}};
        require(!twice.valid(), "a song has one lane per rack and macro");
    }

    // Commands: Preview, execute, one Undo step each.
    {
        const auto before = c.document();
        const cmd::Command add = cmd::AddAutomationPoint{macro, bar, 0.5f, au::Curve::linear};
        const auto preview = commands.preview(add);
        require(preview.ok && preview.changed && alien::sameContent(before, c.document()), "a macro point's Preview changes no live state");
        require(commands.execute(add).changed && alien::sameContent(preview.after, c.document()) && c.undoLabel() == "Add automation point"
                && song.macroLanes.size() == 1 && song.macroLanes[0].track == trackOne && song.macroLanes[0].macro == 2
                && song.macroLanes[0].points == std::vector<au::Point>{{bar, 0.5f, au::Curve::linear}} && song.parameterLanes.empty() && song.automationLanes.empty(),
                "AddAutomationPoint on a macro makes the macro's lane, named by the rack's track identity");
        require(commands.execute(cmd::MoveAutomationPoint{macro, bar, 2 * bar, 0.75f, au::Curve::hold}).changed
                && song.macroLanes[0].points == std::vector<au::Point>{{2 * bar, 0.75f, au::Curve::hold}}, "MoveAutomationPoint moves a macro point");
        require(commands.execute(cmd::SetAutomationRead{macro, false}).changed && !song.macroLanes[0].enabled
                && !commands.execute(cmd::SetAutomationRead{macro, false}).changed, "Read switches a macro lane off, once");
        require(commands.execute(cmd::AddAutomationPoint{masterMacro, 0, 0.25f, au::Curve::linear}).changed && song.macroLanes.size() == 2
                && song.macroLanes[1].track == c.document().trackId(alien::TrackRole::master).value, "the master's macros have lanes too");
        require(c.undo() && c.undo() && c.undo() && song.macroLanes.size() == 1 && song.macroLanes[0].enabled
                && song.macroLanes[0].points[0].tick == bar && c.undo() && alien::sameContent(before, c.document()), "each edit undoes in one step");
        require(c.redo() && c.redo() && c.redo() && c.redo() && song.macroLanes.size() == 2, "and redoes");
    }

    // Refusals change nothing and say why.
    {
        const auto before = c.document();
        const auto says = [&](const cmd::Command& edit, const char* why) {
            const auto result = commands.execute(edit);
            require(!result.ok && !result.changed && result.error.contains(why), why);
        };
        says(cmd::AddAutomationPoint{ae::macroLaneRef(RackStage::track, 99, 0), 0, 0.5f, au::Curve::linear}, "no plugin rack 99");
        says(cmd::AddAutomationPoint{ae::macroLaneRef(RackStage::bus, 5, 0), 0, 0.5f, au::Curve::linear}, "no plugin rack 5");
        says(cmd::AddAutomationPoint{ae::macroLaneRef(RackStage::track, 0, 8), 0, 0.5f, au::Curve::linear}, "numbered 0 to 7");
        says(cmd::AddAutomationPoint{macro, 0, 1.5f, au::Curve::linear}, "macro automation value must be from 0 to 1");
        says(cmd::SetAutomationRead{ae::macroLaneRef(RackStage::track, 0, 4), true}, "no automation yet");
        auto both = macro; both.plugin = {filter, "cutoff"};
        says(cmd::AddAutomationPoint{both, 0, 0.5f, au::Curve::linear}, "not both");
        require(alien::sameContent(before, c.document()), "refusals change nothing");
    }

    // What the audio thread plays: the lane with the macro's targets now, so a new mapping republishes the Song.
    {
        auto playback = ae::macroPlayback(c.document());
        require(playback.size() == 2 && playback[0].lane == song.macroLanes[0]
                && playback[0].targets == std::vector<au::MacroPlayback::Target>{{{filter, "cutoff"}, 0.2f, 0.6f}}
                && playback[1].targets == std::vector<au::MacroPlayback::Target>{{{glue, "threshold"}, 1.0f, 0.0f}},
                "each lane plays with the parameters its macro moves, across their ranges");
        require(std::abs(playback[1].targets[0].valueAt(0.25f) - 0.75f) < 1e-6f, "a reversed range runs backwards");
        require(commands.execute(cmd::MapRackMacro{RackStage::track, 1, 2, filter, "mix", 0, 1}).changed
                && ae::macroPlayback(c.document())[0].targets.size() == 2, "a new mapping is played with the lane");
        require(c.undo(), "undo the mapping");
        auto quiet = c.document();
        require(cmd::applyTo(quiet, cmd::UnmapRackMacro{RackStage::master, 0, 0, glue, "threshold"}).isEmpty()
                && ae::macroPlayback(quiet).size() == 1, "a macro that moves nothing plays nothing");
    }

    // The lane follows its track when it moves; a deleted track's lane stays and moves nothing.
    {
        auto moved = c.document();
        require(cmd::applyTo(moved, cmd::MoveTrack{1, 0}).isEmpty(), "move the track");
        const auto* points = ae::pointsOf(moved, ae::macroLaneRef(RackStage::track, 0, 2));
        require(points != nullptr && points->size() == 1 && ae::pointsOf(moved, macro) == nullptr, "the lane moved with its track");
        require(ae::macroPlayback(moved).size() == 2 && ae::macroPlayback(moved)[0].targets[0].parameter.instance == filter, "and plays its own rack's devices");
        auto removed = c.document();
        require(cmd::applyTo(removed, cmd::DeleteTrack{1}).isEmpty() && removed.timeline.macroLanes.size() == 2 && ae::macroPlayback(removed).size() == 1,
                "a deleted track's lane is kept, playing nothing");
        require(ae::pointsOf(removed, ae::macroLaneRef(RackStage::track, 1, 2)) == nullptr, "and the track now at that place does not take it over");
    }

    // Saved with the project (format 41); a project without macro lanes writes none.
    {
        const auto json = alien::serializeSessionProject(alien::toProjectData(c.document()));
        alien::SessionProjectData parsed; juce::String error;
        require(json.contains("\"macroAutomation\"") && alien::parseSessionProject(json, parsed, error) && parsed.timeline.macroLanes == song.macroLanes,
                "macro lanes reopen with the project");
        auto plain = alien::toProjectData(c.document()); plain.timeline.macroLanes.clear();
        require(!alien::serializeSessionProject(plain).contains("macroAutomation"), "a song without macro lanes writes none");
        auto broken = juce::JSON::parse(json);
        broken.getProperty("timeline", {}).getProperty("macroAutomation", {})[0].getDynamicObject()->setProperty("macro", 9);
        require(!alien::parseSessionProject(juce::JSON::toString(broken), parsed, error), "a lane for macro 9 does not open");
        broken = juce::JSON::parse(json);
        broken.getProperty("timeline", {}).getProperty("macroAutomation", {})[0].getDynamicObject()->setProperty("track", 5);
        require(!alien::parseSessionProject(juce::JSON::toString(broken), parsed, error) && error.contains("macro automation"), "nor one without a track identity");
    }

    // Script form.
    {
        juce::String error;
        const std::vector<cmd::Command> scripted{cmd::SetAutomationRead{macro, true}, cmd::AddAutomationPoint{masterMacro, 960, 0.5f, au::Curve::hold},
                                                 cmd::MoveAutomationPoint{macro, 0, 960, 0.25f, au::Curve::linear}, cmd::RemoveAutomationPoint{ae::macroLaneRef(RackStage::bus, 0, 7), 480}};
        for (const auto& command : scripted) {
            error.clear();
            const auto parsed = cmd::parse(cmd::name(command), juce::JSON::parse(juce::JSON::toString(cmd::arguments(command))), error);
            require(parsed && juce::JSON::toString(cmd::arguments(*parsed)) == juce::JSON::toString(cmd::arguments(command)), "macro lane commands round-trip through JSON");
        }
        const auto parsed = cmd::parse("AddAutomationPoint", juce::JSON::parse(R"({"stage": "return", "rack": 2, "macro": 5, "tick": 0, "value": 1, "curve": 0})"), error);
        require(parsed && std::get<cmd::AddAutomationPoint>(*parsed).lane == ae::macroLaneRef(RackStage::returnTrack, 2, 5), "a macro lane parses by stage, rack and macro");
        const auto refuses = [&](const char* json, const char* why) {
            error.clear();
            require(!cmd::parse("SetAutomationRead", juce::JSON::parse(json), error) && error.contains(why), why);
        };
        refuses(R"({"stage": "track", "rack": 0, "macro": 1, "track": 0, "enabled": true})", "not a track or plugin lane as well");
        refuses(R"({"stage": "side", "rack": 0, "macro": 1, "enabled": true})", "\"stage\" of track");
        refuses(R"({"stage": "track", "rack": 0, "macro": -1, "enabled": true})", "0 to 7");
        refuses(R"({"stage": "track", "rack": 0, "enabled": true})", "\"macro\"");
        require(cmd::describe(c.document(), cmd::SetAutomationRead{macro, false}).contains("macro 3 of"), "a macro lane is described by its macro and rack");
    }
}
