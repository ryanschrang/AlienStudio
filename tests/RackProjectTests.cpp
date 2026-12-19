#include "PlaceSongClipFixture.h"
// The Channel Rack inside the project: file format version 7, undo and redo,
// track deletes and moves, saving (plain and portable), reopening, missing
// samples and relinking. No audio device or window is needed.
#include "ProjectController.h"
#include "CommandEngine.h"

namespace rack_cmd = alien::command;
#include "AudioFileWrite.h"
#include "WavExport.h"
#include <cmath>
#include <cstdlib>
#include <iostream>


static void require(bool condition, const char* message) {
    if (!condition) { std::cerr << "FAILED: " << message << '\n'; std::exit(1); }
}
static void pump(int ms = 50) { juce::MessageManager::getInstance()->runDispatchLoopUntil(ms); }
static void waitIdle(alien::ProjectController& c) {
    for (int i = 0; i < 600 && c.isBusy(); ++i) pump(10);
    require(!c.isBusy(), "controller finishes");
}

using namespace alien::rack;

// A project whose rack uses every feature the format stores.
static Project busyRack() {
    Project p = Project::createDefault();
    p.addChannel(std::string("T\xc3\xa4m \xe2\x80\x9c" "Tom\xe2\x80\x9d"), "builtin:tom");
    p.addChannel("My sample", "C:/Samples/Kicks/boom.wav");
    Channel c = p.channels[0]; c.volume = 0.65f; c.pan = -0.25f; c.output = 2; c.chokeGroup = 3;
    p.setChannel(0, c);
    c = p.channels[2]; c.mute = true; p.setChannel(2, c);
    c = p.channels[3]; c.solo = true; c.volume = 1.0f; p.setChannel(3, c);
    p.setSwing(0.375f);
    for (int s : {0, 4, 8, 12}) p.setStepOn(0, 0, s, true);
    p.setStepField(0, 0, 4, StepField::velocity, 33);
    p.setStepField(0, 0, 8, StepField::pan, -40);
    p.setStepField(0, 0, 12, StepField::pitch, 7);
    p.setStepField(0, 0, 12, StepField::probability, 25);
    p.setStepField(0, 1, 5, StepField::velocity, 77);        // drawn, but the step is off: kept
    p.setStepField(0, 0, 4, StepField::gate, 35);
    p.setStepField(0, 0, 8, StepField::nudge, 60);
    p.setStepField(0, 0, 12, StepField::ratchet, 3);
    p.setStepField(0, 1, 6, StepField::ratchet, 4);           // also kept on a step that is off
    p.setStepOn(0, 2, 15, true);
    p.addPattern(0);                                          // a copy, selected
    p.setPatternLength(1, 32);
    p.setStepOn(1, 3, 31, true);
    p.renamePattern(1, "Fill \xe2\x80\x93 B");
    p.addPattern();
    p.setPatternLength(2, 64);
    p.setStepOn(2, 4, 63, true);
    p.addPattern();
    p.setPatternLength(3, 128);
    p.setStepOn(3, 1, 127, true);
    p.selectPattern(1);
    p.setNameColumnWidth(201);
    return p;
}

static void roundTripAndValidation() {
    alien::SessionProjectData data;
    data.channelRack = busyRack();
    require(data.valid(), "the busy rack is a valid project");
    const auto json = alien::serializeSessionProject(data);
    require(json.isNotEmpty(), "it serializes");
    alien::SessionProjectData back;
    juce::String error;
    require(alien::parseSessionProject(json, back, error), "and parses");
    require(back.channelRack == data.channelRack, "every channel, pattern, step value and the swing round-trip exactly");
    require(back.channelRack.pattern(0).steps[1][5].velocity == 77 && !back.channelRack.pattern(0).steps[1][5].on,
            "values drawn on a step that is off are kept");
    require(back.channelRack.patternNames[1] == "Fill \xe2\x80\x93 B" && back.channelRack.info[4].name == "T\xc3\xa4m \xe2\x80\x9c" "Tom\xe2\x80\x9d",
            "non-ASCII names survive");

    require(back.channelRack.nameColumnWidth == 201, "the name column's width round-trips");
    {
        const auto& steps = back.channelRack.pattern(0).steps;
        require(steps[0][4].gate == 35 && steps[0][8].nudge == 60 && steps[0][12].ratchet == 3 && steps[1][6].ratchet == 4 && !steps[1][6].on,
                "gate, nudge and ratchet round-trip, also on a step that is off");
        require(back.channelRack.pattern(3).length == 128 && back.channelRack.pattern(3).steps[1][127].on, "a 128-step pattern round-trips");
        require(static_cast<int>(juce::JSON::parse(json).getProperty("version", 0)) >= 12, "projects are written as version 12 or later (gate, nudge and ratchet need 12)");
    }
    {   // Steps saved before version 12 have seven values: gate, nudge and ratchet take their defaults.
        auto copy = juce::JSON::parse(json);
        copy.getDynamicObject()->setProperty("version", 11);
        for (auto& pattern : *copy.getDynamicObject()->getProperty("channelRack").getDynamicObject()->getProperty("patterns").getArray())
            for (auto& cell : *pattern.getDynamicObject()->getProperty("steps").getArray()) cell.getArray()->removeRange(7, 3);
        alien::SessionProjectData older;
        require(alien::parseSessionProject(juce::JSON::toString(copy), older, error), "a version 11 rack with seven-value steps opens");
        auto expected = data.channelRack;
        for (int pat = 0; pat < expected.patternCount; ++pat)
            for (int c = 0; c < expected.channelCount; ++c)
                for (int st = 0; st < maxSteps; ++st) {
                    expected.setStepField(pat, c, st, StepField::gate, fullGate);
                    expected.setStepField(pat, c, st, StepField::nudge, 0);
                    expected.setStepField(pat, c, st, StepField::ratchet, 1);
                }
        require(older.channelRack == expected, "and its steps play the whole sample, on the grid, once");
    }
    {   // A full rack of 64 channels round-trips.
        alien::SessionProjectData full;
        while (full.channelRack.channelCount < maxChannels) full.channelRack.addChannel("Extra", "builtin:hat");
        full.channelRack.setStepOn(0, maxChannels - 1, maxSteps - 1, true);
        full.channelRack.setPatternLength(0, 128);
        alien::SessionProjectData again;
        require(alien::parseSessionProject(alien::serializeSessionProject(full), again, error) && again.channelRack == full.channelRack
                && again.channelRack.channelCount == 64 && again.channelRack.pattern(0).steps[63][127].on, "64 channels and step 128 round-trip");
    }
    {   // Projects saved before the name column could be resized open with the default width.
        auto copy = juce::JSON::parse(json);
        copy.getDynamicObject()->getProperty("channelRack").getDynamicObject()->removeProperty("nameColumnWidth");
        alien::SessionProjectData older;
        require(alien::parseSessionProject(juce::JSON::toString(copy), older, error) && older.channelRack.nameColumnWidth == defaultNameColumn,
                "a rack without a name column width opens with the default one");
    }

    {   // A Rack user patch round-trips, and older formats refuse it.
        alien::SessionProjectData custom;
        auto patch = alien::presets[9]; patch.attack = 0.5;
        require(custom.channelRack.setInstrumentPatch(0, 9, patch), "custom rack patch fixture");
        alien::SessionProjectData loaded;
        const auto customJson = alien::serializeSessionProject(custom);
        require(alien::parseSessionProject(customJson, loaded, error)
            && loaded.channelRack == custom.channelRack && loaded.channelRack.channels[0].synthPatch().attack == 0.5,
            "custom rack patch round-trips by content");
        auto oldPatch = juce::JSON::parse(customJson);
        oldPatch.getDynamicObject()->setProperty("version", 126);
        require(!alien::parseSessionProject(juce::JSON::toString(oldPatch), loaded, error), "format 126 refuses a rack custom patch");
    }

    // The default rack is what a project without one (any older file) opens with.
    auto old = juce::JSON::parse(json);   // (a var holds its object by reference: parse afresh for every variant)
    old.getDynamicObject()->removeProperty("channelRack");
    old.getDynamicObject()->setProperty("version", 6);
    alien::SessionProjectData legacy;
    require(alien::parseSessionProject(juce::JSON::toString(old), legacy, error), "a version 6 project (no rack) still opens");
    require(legacy.channelRack == Project::createDefault(), "and gets the starting rack");
    auto missing = juce::JSON::parse(json);
    missing.getDynamicObject()->removeProperty("channelRack");
    require(!alien::parseSessionProject(juce::JSON::toString(missing), legacy, error) && error.isNotEmpty(),
            "a project of the current version must carry its rack");
    auto future = juce::JSON::parse(json);
    future.getDynamicObject()->setProperty("version", alien::sessionProjectFormatVersion + 1);
    require(!alien::parseSessionProject(juce::JSON::toString(future), legacy, error), "newer versions are still refused");

    // Damaged racks are refused rather than opened as something else.
    auto damage = [&](const char* what, auto&& mutate) {
        auto copy = juce::JSON::parse(json);
        auto* rack = copy.getDynamicObject()->getProperty("channelRack").getDynamicObject();
        mutate(rack);
        alien::SessionProjectData out;
        juce::String message;
        if (alien::parseSessionProject(juce::JSON::toString(copy), out, message)) { std::cerr << "accepted: " << what << '\n'; require(false, "damaged rack must be refused"); }
        require(message.isNotEmpty(), "and a reason is given");
    };
    auto firstChannel = [](juce::DynamicObject* rack) { return rack->getProperty("channels").getArray()->getReference(0).getDynamicObject(); };
    auto firstPattern = [](juce::DynamicObject* rack) { return rack->getProperty("patterns").getArray()->getReference(0).getDynamicObject(); };
    damage("volume above 1", [&](auto* r) { firstChannel(r)->setProperty("volume", 1.5); });
    damage("pan below -1", [&](auto* r) { firstChannel(r)->setProperty("pan", -2.0); });
    damage("output beyond tracks", [&](auto* r) { firstChannel(r)->setProperty("output", 16); });
    damage("choke group 9", [&](auto* r) { firstChannel(r)->setProperty("chokeGroup", 9); });
    damage("text volume", [&](auto* r) { firstChannel(r)->setProperty("volume", "loud"); });
    damage("swing above 1", [&](auto* r) { r->setProperty("swing", 7.0); });
    damage("selected pattern beyond count", [&](auto* r) { r->setProperty("selectedPattern", 9); });
    damage("name column too narrow", [&](auto* r) { r->setProperty("nameColumnWidth", minNameColumn - 1); });
    damage("name column too wide", [&](auto* r) { r->setProperty("nameColumnWidth", maxNameColumn + 1); });
    damage("text name column width", [&](auto* r) { r->setProperty("nameColumnWidth", "wide"); });
    damage("pattern length 17", [&](auto* r) { firstPattern(r)->setProperty("length", 17); });
    damage("no patterns", [&](auto* r) { r->getProperty("patterns").getArray()->clear(); });
    damage("65 channels", [&](auto* r) { auto* a = r->getProperty("channels").getArray(); const auto first = a->getReference(0); while (a->size() < 65) a->add(first); });
    damage("pattern length 256", [&](auto* r) { firstPattern(r)->setProperty("length", 256); });
    damage("65 patterns", [&](auto* r) { auto* a = r->getProperty("patterns").getArray(); const auto first = a->getReference(0); while (a->size() < 65) a->add(first); });
    damage("step on a missing channel", [&](auto* r) {
        auto* steps = firstPattern(r)->getProperty("steps").getArray(); steps->getReference(0).getArray()->set(0, 12); });
    damage("step 129", [&](auto* r) {
        auto* steps = firstPattern(r)->getProperty("steps").getArray(); steps->getReference(0).getArray()->set(1, maxSteps); });
    auto damageCell = [&](const char* what, int index, juce::var value) {
        damage(what, [&](auto* r) { firstPattern(r)->getProperty("steps").getArray()->getReference(0).getArray()->set(index, value); });
    };
    damageCell("gate 0", 7, 0);
    damageCell("gate 101", 7, 101);
    damageCell("nudge 101", 8, 101);
    damageCell("negative nudge", 8, -1);
    damageCell("ratchet 0", 9, 0);
    damageCell("ratchet 5", 9, 5);
    damageCell("text ratchet", 9, "twice");
    damage("eight-value step record", [&](auto* r) {
        firstPattern(r)->getProperty("steps").getArray()->getReference(0).getArray()->removeRange(8, 2); });
    damage("velocity 0", [&](auto* r) {
        auto* steps = firstPattern(r)->getProperty("steps").getArray(); steps->getReference(0).getArray()->set(3, 0); });
    damage("probability 101", [&](auto* r) {
        auto* steps = firstPattern(r)->getProperty("steps").getArray(); steps->getReference(0).getArray()->set(6, 101); });
    damage("pitch 25", [&](auto* r) {
        auto* steps = firstPattern(r)->getProperty("steps").getArray(); steps->getReference(0).getArray()->set(5, 25); });
    damage("short step record", [&](auto* r) {
        auto* steps = firstPattern(r)->getProperty("steps").getArray(); steps->getReference(0).getArray()->remove(6); });
    damage("sample path too long", [&](auto* r) { firstChannel(r)->setProperty("sample", juce::String::repeatedString("x", 1025)); });
    damage("step 'on' flag of 5", [&](auto* r) {
        auto* steps = firstPattern(r)->getProperty("steps").getArray(); steps->getReference(0).getArray()->set(2, 5); });
    damage("step record with an extra value", [&](auto* r) {
        auto* steps = firstPattern(r)->getProperty("steps").getArray(); steps->getReference(0).getArray()->add(juce::var(0)); });
    damage("numeric mute", [&](auto* r) { firstChannel(r)->setProperty("mute", 1); });
    damage("text solo", [&](auto* r) { firstChannel(r)->setProperty("solo", "yes"); });

    {   // A pattern with no usable name is called "Pattern N" rather than shown blank.
        auto copy = juce::JSON::parse(json);
        auto* patterns = copy.getDynamicObject()->getProperty("channelRack").getDynamicObject()->getProperty("patterns").getArray();
        patterns->getReference(0).getDynamicObject()->setProperty("name", "");
        patterns->getReference(2).getDynamicObject()->setProperty("name", "   ");
        alien::SessionProjectData named;
        juce::String why;
        require(alien::parseSessionProject(juce::JSON::toString(copy), named, why), "blank pattern names do not make a project unreadable");
        require(named.channelRack.patternNames[0] == "Pattern 1" && named.channelRack.patternNames[2] == "Pattern 3"
                && named.channelRack.patternNames[1] == "Fill \xe2\x80\x93 B", "blank names become 'Pattern N' and real names are kept");
    }

    // An invalid rack is never written.
    alien::SessionProjectData bad;
    bad.channelRack.channels[0].volume = 3.0f;
    require(alien::serializeSessionProject(bad).isEmpty(), "an invalid rack is not serialized");
    std::cout << "PASS: rack project format round-trips, upgrades older files and refuses damage\n";
}

static double peakOf(ToneEngine& engine, int samples) {
    std::array<float, 256> left{}, right{};
    double peak = 0;
    for (int offset = 0; offset < samples; offset += 256) {
        float* outputs[]{left.data(), right.data()};
        engine.audioDeviceIOCallbackWithContext(nullptr, 0, outputs, 2, 256, {});
        for (std::size_t i = 0; i < 256; ++i) peak = std::max(peak, static_cast<double>(std::abs(left[i])));
    }
    return peak;
}
static void startRackPlayback(ToneEngine& engine) {
    engine.patternMode.store(3); engine.bpm.store(120); engine.playing.store(true);
}
static void stopRackPlayback(ToneEngine& engine) {
    engine.playing.store(false); peakOf(engine, 4096);
}

static void controllerEditsAndUndo() {
    ToneEngine engine; engine.prepare(48000);
    alien::ProjectController c(engine);
    c.pushDocumentToEngine();
    int restored = 0;
    c.onDocumentRestored = [&] { ++restored; };

    require(c.channelRack() == Project::createDefault() && !c.canUndo(), "a new project has the starting rack and no history");
    require(rack_cmd::CommandEngine(c).batch({rack_cmd::SetRackStep{0, 0, 0, true}}, "Turn step on").changed, "an edit is applied");
    require(c.canUndo() && c.undoLabel() == "Turn step on" && c.isDirty(), "and is one undoable, unsaved step");
    startRackPlayback(engine);
    require(peakOf(engine, 3000) > 0.05, "the engine plays the edit with no further action");
    stopRackPlayback(engine);

    require(!rack_cmd::CommandEngine(c).batch({rack_cmd::SetRackStep{0, 0, 0, true}}, "Nothing").changed, "a change that changes nothing is not an edit");
    require(!rack_cmd::CommandEngine(c).batch({rack_cmd::SetRackChannelVolume{0, 9.0}}, "Invalid").changed && c.channelRack().channels[0].volume != 9.0f,
            "an edit that makes the rack invalid is refused");
    require(!rack_cmd::CommandEngine(c).batch({rack_cmd::SetRackStep{0, -1, 0, true}}, "Declined").changed, "an invalid channel is refused");
    require(c.undoLabel() == "Turn step on", "none of those touched the history");

    // Choosing a pattern is a view setting: never an undo step.
    require(rack_cmd::CommandEngine(c).batch({rack_cmd::CreateRackPattern{}}, "Add pattern").changed && c.channelRack().selectedPattern == 1, "adding a pattern selects it");
    require(c.undoLabel() == "Add pattern", "adding a pattern is undoable");
    require(c.selectRackPattern(0) && c.channelRack().selectedPattern == 0 && c.undoLabel() == "Add pattern", "selecting a pattern is not an edit");
    require(!c.selectRackPattern(0) && !c.selectRackPattern(7), "selecting the same or a missing pattern does nothing");
    startRackPlayback(engine);
    require(peakOf(engine, 3000) > 0.05, "the engine plays the selected pattern (the one with a step)");
    stopRackPlayback(engine);
    c.selectRackPattern(1);
    startRackPlayback(engine);
    require(peakOf(engine, 3000) == 0.0, "and the empty one is silent once it is selected");
    stopRackPlayback(engine);

    // Undo goes back through the history without changing which pattern the user is looking at.
    c.selectRackPattern(1);
    require(c.undo() && c.channelRack().patternCount == 1 && c.channelRack().selectedPattern == 0, "undo removes the pattern; selection stays on a pattern that exists");
    require(c.redo() && c.channelRack().patternCount == 2, "redo brings it back");
    c.selectRackPattern(0);
    require(c.undo() && c.channelRack().patternCount == 1 && c.undo() && !c.channelRack().pattern(0).steps[0][0].on && !c.canUndo(),
            "undoing everything returns to the start");
    require(!c.isDirty(), "which is the saved state");
    startRackPlayback(engine);
    require(peakOf(engine, 3000) == 0.0, "and the engine follows the undo");
    stopRackPlayback(engine);
    require(restored >= 4, "views are told about every undo and redo");

    // Resizing the name column is a view setting too: clamped, never an undo step, and kept through undo and redo.
    require(rack_cmd::CommandEngine(c).batch({rack_cmd::SetRackStep{0, 0, 0, true}}, "Turn step on").changed, "an edit to undo later");
    require(c.setRackNameColumnWidth(180) && c.channelRack().nameColumnWidth == 180 && c.undoLabel() == "Turn step on",
            "resizing the name column is not an edit");
    require(!c.setRackNameColumnWidth(180), "the same width again changes nothing");
    require(c.setRackNameColumnWidth(5) && c.channelRack().nameColumnWidth == minNameColumn
            && c.setRackNameColumnWidth(5000) && c.channelRack().nameColumnWidth == maxNameColumn, "the width is held to its range");
    c.setRackNameColumnWidth(180);
    require(c.undo() && !c.channelRack().pattern(0).steps[0][0].on && c.channelRack().nameColumnWidth == 180, "undo keeps the width");
    require(c.redo() && c.channelRack().nameColumnWidth == 180, "and so does redo");
    require(c.undo() && !c.canUndo(), "back to the start");

    // A drag of the volume fader is one step.
    for (int i = 1; i <= 8; ++i)
        rack_cmd::CommandEngine(c).batch({rack_cmd::SetRackChannelVolume{1, 0.8f - 0.05f * static_cast<float>(i)}}, "Change channel", "rack-channel-1").changed;
    require(c.undo() && c.channelRack().channels[1].volume == Channel{}.volume && !c.canUndo(), "coalesced edits undo together");

    // Clear history for the following checks.
    c.newProject();
    require(c.channelRack() == Project::createDefault() && !c.canUndo(), "a new project resets the rack and history");
    std::cout << "PASS: rack edits reach the engine and undo/redo correctly\n";
}

static void busyRackEditRefusal() {
    auto engine = std::make_unique<ToneEngine>();
    alien::ProjectController c(*engine); alien::command::CommandEngine commands(c);
    c.pushDocumentToEngine();
    require(commands.execute(alien::command::SetRackStep{0,0,0,true}).changed, "busy rack fixture step");
    require(commands.execute(alien::command::SetRackChannelVolume{0,.2}).changed && c.undo(), "prepare rack redo entry");
    const auto before=c.document(); const auto undo=c.undoLabel(), redo=c.redoLabel(); const auto dirty=c.isDirty();
    int history=0, hosts=0;
    c.onHistoryChanged=[&] { ++history; };
    c.onRackPluginsChanged=[&] { ++hosts; };
    require(engine->rackMailbox.consume() != nullptr, "consume rack fixture publication");
    const auto invalid = commands.batch({rack_cmd::SetRackStep{0,0,1,true}, rack_cmd::SetRackChannelVolume{-1,.5}}, "Refused rack batch");
    require(!invalid.ok && alien::sameContent(before,c.document()) && c.canRedo()
        && c.undoLabel()==undo && c.redoLabel()==redo && history==0 && hosts==0
        && engine->rackMailbox.consume()==nullptr, "late rack refusal preserves redo and publishes nothing");
    c.setExternalBusy(true);
    const bool accepted=commands.batch({rack_cmd::SetRackStep{0,0,1,true},
            rack_cmd::SetRackChannelMute{0,true}}, "Busy rack edit").ok;
    require(!accepted, "busy rack command batch is refused before mutation");
    require(alien::sameContent(before,c.document()) && c.canRedo() && c.undoLabel()==undo && c.redoLabel()==redo
        && c.isDirty()==dirty && history==0 && hosts==0 && engine->rackMailbox.consume()==nullptr,
        "busy rack edit preserves document, redo, dirty state and history/host notifications");
    c.setExternalBusy(false);
    require(commands.execute(alien::command::SetRackStep{0,0,1,true}).changed && c.channelRack().pattern(0).steps[0][1].on,
        "named rack command works again after busy clears");
    require(c.undo() && alien::sameContent(before,c.document()), "accepted command still undoes in one step");
}

static void trackStructureFollowsRoutes() {
    ToneEngine engine; engine.prepare(48000);
    alien::ProjectController c(engine);
    c.pushDocumentToEngine();
    require(rack_cmd::CommandEngine(c).batch({rack_cmd::SetRackChannelOutput{0, 2},
            rack_cmd::SetRackChannelOutput{1, 3},
            rack_cmd::SetRackChannelOutput{2, 0},
            rack_cmd::SetRackStep{0, 0, 0, true}}, "Setup").changed, "route channels to tracks");
    require(c.deleteTrack(0), "delete the first track");
    require(c.channelRack().channels[0].output == 1 && c.channelRack().channels[1].output == 2 && c.channelRack().channels[2].output == masterOutput,
            "routes shift down, and a channel whose track was deleted goes to the master");
    require(c.moveTrack(1, 1), "swap tracks 2 and 3");
    require(c.channelRack().channels[0].output == 2 && c.channelRack().channels[1].output == 1, "routes follow the tracks they point at");
    c.commit("Structure");
    require(c.undo() && c.document().trackCount() == 4 && c.channelRack().channels[0].output == 2 && c.channelRack().channels[1].output == 3
            && c.channelRack().channels[2].output == 0, "undo restores the routes together with the tracks");

    // End to end: a channel routed to a muted track is silent until that track is deleted.
    ToneEngine engine2; engine2.prepare(48000);
    alien::ProjectController d(engine2);
    d.pushDocumentToEngine();
    rack_cmd::CommandEngine(d).batch({rack_cmd::SetRackChannelOutput{0, 2},
            rack_cmd::SetRackStep{0, 0, 0, true}}, "Setup").changed;
    engine2.tracks[2].mute.store(true); d.trackSettingsEdited(2); d.commit("Mute track 3");
    startRackPlayback(engine2);
    peakOf(engine2, 4096);    // let the mute settle
    stopRackPlayback(engine2);
    startRackPlayback(engine2);
    require(peakOf(engine2, 3000) == 0.0, "a channel routed to a muted track is silent");
    stopRackPlayback(engine2);
    require(d.deleteTrack(2), "delete that track");
    startRackPlayback(engine2);
    require(peakOf(engine2, 3000) > 0.05, "the channel now plays through the master");
    stopRackPlayback(engine2);
    std::cout << "PASS: deleting and moving tracks keeps channel routes correct\n";
}

static std::shared_ptr<alien::SessionAudioClip> toneClip(float level, int frames = 6000) {
    auto clip = std::make_shared<alien::SessionAudioClip>();
    clip->sampleRate = 8000; clip->channels = 1; clip->frames = static_cast<std::size_t>(frames);
    clip->left.assign(static_cast<std::size_t>(frames), level); clip->buildWaveform();
    return clip;
}

static void previewsAndPublishing() {
    ToneEngine engine; engine.prepare(48000);
    alien::ProjectController c(engine);
    c.pushDocumentToEngine();
    NoteQueue::Event event{};
    // Clicking a channel's name queues one preview; nothing is queued for a channel that does not exist.
    c.previewRackChannel(2, 0.5f);
    require(engine.rackAuditions.pop(event) && event.note == 2 && event.velocity == 0.5f, "a preview of channel 3 is queued at the given velocity");
    require(!engine.rackAuditions.pop(event), "and only one");
    c.previewRackChannel(-1);
    c.previewRackChannel(c.channelRack().channelCount);
    c.previewRackChannel(500);
    require(!engine.rackAuditions.pop(event) && !engine.rackAuditions.panic.load(), "previews of channels that do not exist are dropped");

    // The engine is handed a new snapshot only when the rack or its sounds changed.
    require(engine.rackMailbox.consume() != nullptr, "the first push publishes the rack");
    c.pushDocumentToEngine();
    require(engine.rackMailbox.consume() == nullptr, "pushing an unchanged project does not rebuild the snapshot");
    rack_cmd::CommandEngine(c).batch({rack_cmd::SetRackStep{0, 0, 0, true}}, "Turn step on").changed;
    require(engine.rackMailbox.consume() != nullptr, "an edit to the rack publishes a new snapshot");
    require(engine.rackMailbox.consume() == nullptr, "...once");
    c.selectRackPattern(0);
    c.renameTrack(0, "Renamed");
    c.pushDocumentToEngine();
    require(engine.rackMailbox.consume() == nullptr, "an edit elsewhere in the project (a track name) leaves the rack's snapshot alone");
    rack_cmd::CommandEngine(c).batch({rack_cmd::CreateRackPattern{}}, "Add pattern").changed;
    engine.rackMailbox.consume();
    require(c.selectRackPattern(0) && engine.rackMailbox.consume() != nullptr, "choosing another pattern publishes too, since the engine plays the chosen one");
    std::cout << "PASS: rack previews and snapshots are only sent when they should be\n";
}

static void reloadAndRelinkEdgeCases() {
    const auto root = juce::File::getSpecialLocation(juce::File::tempDirectory).getNonexistentChildFile("AlienStudioRackReload", "", false);
    require(root.createDirectory().wasOk(), "temp directory");
    alien::ProjectController::recoveryDirectoryOverride() = root.getChildFile("Recovery");
    std::atomic<bool> cancel{false}; juce::String error;
    const auto file = root.getChildFile("loud.wav");
    require(alien::writeClipWav(file, *toneClip(0.5f), cancel, error), "write the sample");

    {   // Loading the same file again picks up what is in it now.
        ToneEngine engine; engine.prepare(48000);
        alien::ProjectController c(engine);
        c.pushDocumentToEngine();
        alien::command::loadRackSample(c, file, 0); waitIdle(c);
        rack_cmd::CommandEngine(c).batch({rack_cmd::SetRackStep{0, 0, 0, true}}, "Step").changed;
        startRackPlayback(engine);
        const double before = peakOf(engine, 3000);
        stopRackPlayback(engine);
        const auto* oldClip = engine.rackSamples[0].load();
        require(before > 0.1 && oldClip != nullptr, "the first decode plays");
        require(file.deleteFile() && alien::writeClipWav(file, *toneClip(0.2f), cancel, error), "rewrite the file with quieter audio");
        const auto history = c.undoLabel();
        alien::command::loadRackSample(c, file, 0); waitIdle(c);
        require(engine.rackSamples[0].load() != oldClip && c.undoLabel() == history, "loading the same path again swaps the sound without making another undo step");
        startRackPlayback(engine);
        const double after = peakOf(engine, 3000);
        stopRackPlayback(engine);
        require(after > 0.02 && after < 0.6 * before, "and the engine plays the new audio, not the old decode");
        c.discardRecovery();
    }

    {   // One missing file used by several channels is relinked in every one of them.
        const auto gone = root.getChildFile("gone"), found = root.getChildFile("found");
        require(found.createDirectory().wasOk(), "folder to search");
        const auto shared = found.getChildFile("shared.wav");
        require(alien::writeClipWav(shared, *toneClip(0.3f), cancel, error), "write the shared sample");
        const auto sharedOld = gone.getChildFile("shared.wav").getFullPathName().toStdString();
        const auto otherOld = gone.getChildFile("other.wav").getFullPathName().toStdString();
        ToneEngine engine; engine.prepare(48000);
        alien::ProjectController c(engine);
        c.pushDocumentToEngine();
        require([&] {
            // Explicit offline-file snapshot, separate from user edit commands.
            auto snapshot = (c).document();
            auto fixtureRack = snapshot.channelRack;
            if (!fixtureRack.addChannel("A", sharedOld) || !fixtureRack.addChannel("B", sharedOld) || !fixtureRack.addChannel("C", otherOld)) return false;
            if (!snapshot.setRack(std::move(fixtureRack))) return false;
            (c).revertTo(snapshot);
            return true;
        }(), "prepare explicit offline rack snapshot");
        require(c.missingMedia().size() == 2, "two files are missing");
        alien::command::relinkMissingAudio(c, found); waitIdle(c);
        const auto newPath = shared.getFullPathName().toStdString();
        require(c.channelRack().info[4].sample == newPath && c.channelRack().info[5].sample == newPath, "both channels that used the file now point at the found copy");
        require(c.channelRack().info[6].sample == otherOld && c.rackChannelOffline(6) && !c.rackChannelOffline(4) && !c.rackChannelOffline(5),
                "and the channel whose file was not found keeps its reference and stays offline");
        require(c.missingMedia().size() == 1 && c.missingMedia()[0].fileName() == "other.wav", "only the unfound file is still listed");
        c.discardRecovery();
    }

    {   // A stale relink result cannot overwrite a deliberately replaced fixture snapshot.
        const auto gone = root.getChildFile("gone2"), found = root.getChildFile("found2");
        require(found.createDirectory().wasOk(), "folder to search");
        require(alien::writeClipWav(found.getChildFile("late.wav"), *toneClip(0.3f), cancel, error), "write the sample");
        const auto oldPath = gone.getChildFile("late.wav").getFullPathName().toStdString();
        ToneEngine engine; engine.prepare(48000);
        alien::ProjectController c(engine);
        c.pushDocumentToEngine();
        juce::String lastStatus;
        c.onProjectStatus = [&](const juce::String& text, const juce::String&) { lastStatus = text; };
        require([&] {
            // Explicit offline-file snapshot, separate from user edit commands.
            auto snapshot = (c).document();
            auto fixtureRack = snapshot.channelRack;
            if (!fixtureRack.setSample(0, oldPath)) return false;
            if (!snapshot.setRack(std::move(fixtureRack))) return false;
            (c).revertTo(snapshot);
            return true;
        }(), "prepare explicit offline rack snapshot");
        require(c.rackChannelOffline(0), "the channel is offline");
        alien::command::relinkMissingAudio(c, found);
        require(!rack_cmd::CommandEngine(c).batch({rack_cmd::SetRackChannelSound{0, "snare"}}, "Back to a built-in").changed,
            "normal rack edits refuse while relink is busy");
        // Deliberately change the captured source under the worker to retain
        // content-fence coverage. This is fixture restoration, not a UI edit.
        auto replacement=c.document(); auto rack=replacement.channelRack;
        require(rack.setSample(0,"builtin:snare") && replacement.setRack(std::move(rack)), "prepare replacement rack snapshot");
        c.revertTo(replacement);
        const auto labelBeforeCompletion=c.undoLabel();
        waitIdle(c);
        require(c.channelRack().info[0].sample == "builtin:snare" && c.undoLabel() == labelBeforeCompletion,
            "stale relink does not overwrite restored content or add an undo step");
        require(lastStatus.contains("Relinked 0 of 1"), "and nothing is reported as relinked");
        c.discardRecovery();
    }
    alien::ProjectController::recoveryDirectoryOverride() = juce::File{};
    root.deleteRecursively();
    std::cout << "PASS: reloading a sample and relinking handle shared files and edits made mid-search\n";
}

static void saveOpenAndRelink() {
    const auto root = juce::File::getSpecialLocation(juce::File::tempDirectory).getNonexistentChildFile("AlienStudioRackProject", "", false);
    require(root.createDirectory().wasOk(), "temp directory");
    alien::ProjectController::recoveryDirectoryOverride() = root.getChildFile("Recovery");
    std::atomic<bool> cancel{false}; juce::String error;
    const auto boom = root.getChildFile("samples/sub/boom.wav"), snap = root.getChildFile("samples/snap.wav");
    require(boom.getParentDirectory().createDirectory().wasOk(), "sample folders");
    require(alien::writeClipWav(boom, *toneClip(0.5f), cancel, error) && alien::writeClipWav(snap, *toneClip(0.4f), cancel, error), "write samples");
    const auto song = root.getChildFile("Song.alienstudio");
    const auto portable = root.getChildFile("Portable.alienstudio");

    Project saved;
    {
        ToneEngine engine; engine.prepare(48000);
        alien::ProjectController c(engine);
        c.pushDocumentToEngine();
        alien::command::loadRackSample(c, boom, 0); waitIdle(c);
        require(c.channelRack().info[0].sample == boom.getFullPathName().toStdString() && c.channelRack().info[0].name == "boom",
                "loading a sample sets the channel's file and names the channel after it");
        require(!c.rackChannelOffline(0) && c.missingMedia().empty(), "a loaded file is not offline");
        require(c.undoLabel() == "Load channel sample", "loading is one undoable step");
        require([&] {
            // Explicit offline-file snapshot, separate from user edit commands.
            auto snapshot = (c).document();
            auto fixtureRack = snapshot.channelRack;
            if (!fixtureRack.addChannel("Snap", snap.getFullPathName().toStdString())) return false;
            if (!snapshot.setRack(std::move(fixtureRack))) return false;
            (c).revertTo(snapshot);
            return true;
        }(), "prepare explicit offline rack snapshot");
        // The file was never loaded, only named: it is offline right away.
        require(c.rackChannelOffline(4) && c.missingMedia().size() == 1 && c.missingMedia()[0].rackChannel, "a file the rack names but never loaded is offline");
        alien::command::loadRackSample(c, snap, 4); waitIdle(c);
        require(!c.rackChannelOffline(4) && c.missingMedia().empty(), "loading it brings it online");
        rack_cmd::CommandEngine(c).batch({rack_cmd::SetRackStep{0, 0, 0, true},
                rack_cmd::SetRackStep{0, 4, 4, true},
                rack_cmd::SetRackSwing{.25}}, "Steps").changed;
        saved = c.channelRack();
        startRackPlayback(engine);
        require(peakOf(engine, 3000) > 0.05, "the loaded sample plays");
        stopRackPlayback(engine);
        bool done = false, ok = false;
        c.writeProject(song, false, [&](bool r) { ok = r; done = true; });
        for (int i = 0; i < 300 && !done; ++i) pump(10);
        require(done && ok, "plain save");
        done = false; ok = false;
        c.writeProject(portable, true, [&](bool r) { ok = r; done = true; });
        for (int i = 0; i < 300 && !done; ++i) pump(10);
        require(done && ok, "portable save");
    }
    {   // The files are plain JSON with the rack in it, and the portable one points at collected copies.
        alien::SessionProjectData plain, collected;
        require(alien::parseSessionProject(song.loadFileAsString(), plain, error) && alien::parseSessionProject(portable.loadFileAsString(), collected, error), "both files parse");
        require(plain.channelRack.info[0].sample.find("boom.wav") != std::string::npos && plain.channelRack.info[0].sample.find("_media_") == std::string::npos,
                "a plain save references the sample where it is");
        require(collected.channelRack.info[0].sample.find("_media_") != std::string::npos && collected.channelRack.info[0].sample.find("boom.wav") != std::string::npos
                && !juce::File::isAbsolutePath(juce::String(collected.channelRack.info[0].sample)),
                "a portable save collects it next to the project with a relative path");
        require(collected.channelRack.info[0].sample != collected.channelRack.info[4].sample, "different samples get different copies");
        require(collected.channelRack.info[1].sample == "builtin:clap", "built-in sounds are saved by name, not as files");
    }

    // Reopen the plain save: nothing is lost, and it plays.
    {
        ToneEngine engine; engine.prepare(48000);
        alien::ProjectController c(engine);
        c.pushDocumentToEngine();
        c.openProject(song); waitIdle(c);
        require(c.channelRack() == saved, "reopening restores the identical rack");
        require(c.missingMedia().empty() && !c.rackChannelOffline(0), "its samples are online");
        require(!c.canUndo() && !c.isDirty(), "a freshly opened project is clean");
        startRackPlayback(engine);
        require(peakOf(engine, 3000) > 0.05, "and it plays");
        stopRackPlayback(engine);
    }
    // The portable copy keeps working when its folder moves somewhere else entirely.
    {
        const auto relocated = root.getChildFile("elsewhere");
        require(relocated.createDirectory().wasOk(), "new home");
        for (const auto& entry : juce::RangedDirectoryIterator(root, false, "*", juce::File::findFilesAndDirectories))
            if (entry.getFile().getFileName().startsWith("Portable")) {
                const auto from = entry.getFile(), to = relocated.getChildFile(from.getFileName());
                require(from.isDirectory() ? from.copyDirectoryTo(to) : from.copyFileTo(to), "copy portable files");
            }
        ToneEngine engine; engine.prepare(48000);
        alien::ProjectController c(engine);
        c.pushDocumentToEngine();
        c.openProject(relocated.getChildFile("Portable.alienstudio")); waitIdle(c);
        require(c.missingMedia().empty() && c.channelRack().pattern(0).steps[4][4].on, "a portable project opens complete after being moved");
    }

    // Move the samples away: the project still opens, with the channel offline.
    const auto moved = root.getChildFile("moved");
    require(root.getChildFile("samples").moveFileTo(moved), "move samples away");
    const auto empty = root.getChildFile("empty");
    require(empty.createDirectory().wasOk(), "empty folder");
    ToneEngine engine; engine.prepare(48000);
    alien::ProjectController c(engine);
    c.pushDocumentToEngine();
    juce::String lastStatus, lastTip;
    c.onProjectStatus = [&](const juce::String& text, const juce::String& tip) { lastStatus = text; lastTip = tip; };
    c.openProject(song); waitIdle(c);
    require(c.channelRack().sameContent(saved) && c.channelRack().info[0].sample == saved.info[0].sample, "the rack opens intact even though its samples are gone");
    require(c.rackChannelOffline(0) && c.rackChannelOffline(4) && !c.rackChannelOffline(1), "the two file channels are offline; built-ins are not");
    const auto missing = c.missingMedia();
    require(missing.size() == 2 && missing[0].rackChannel && missing[0].track == 0 && missing[0].fileName() == "boom.wav"
            && missing[1].rackChannel && missing[1].track == 4 && missing[1].fileName() == "snap.wav", "both are listed with their channel");
    require(lastStatus.contains("offline") && lastTip.contains("Channel Rack, channel 1") && lastTip.contains("boom.wav"), "the user is told which channels");
    startRackPlayback(engine);
    require(peakOf(engine, 3000) == 0.0, "offline channels are silent and nothing breaks");
    stopRackPlayback(engine);
    // Saving keeps the references; a portable save says what is missing.
    bool done = false, ok = false;
    const auto resaved = root.getChildFile("Resaved.alienstudio");
    c.writeProject(resaved, false, [&](bool r) { ok = r; done = true; });
    for (int i = 0; i < 300 && !done; ++i) pump(10);
    alien::SessionProjectData reread;
    require(done && ok && alien::parseSessionProject(resaved.loadFileAsString(), reread, error) && reread.channelRack.info[0].sample.find("boom.wav") != std::string::npos,
            "saving with offline samples keeps the references");
    done = false;
    c.writeProject(root.getChildFile("Portable2.alienstudio"), true, [&](bool r) { ok = r; done = true; });
    for (int i = 0; i < 300 && !done; ++i) pump(10);
    require(done && !ok && lastStatus.contains("Missing audio"), "a portable save reports the missing sample");

    alien::command::relinkMissingAudio(c, empty); waitIdle(c);
    require(c.missingMedia().size() == 2 && lastStatus.contains("Relinked 0 of 2"), "the wrong folder relinks nothing");
    const auto marker = c.undoLabel();
    alien::command::relinkMissingAudio(c, moved); waitIdle(c);
    require(c.missingMedia().empty() && lastStatus.contains("Relinked 2 of 2"), "searching the right folder finds both");
    require(c.channelRack().info[0].sample == moved.getChildFile("sub/boom.wav").getFullPathName().toStdString()
            && c.channelRack().info[4].sample == moved.getChildFile("snap.wav").getFullPathName().toStdString(), "channels point at the found files");
    require(c.undoLabel() == "Relink audio" && c.isDirty(), "relinking is one undoable, unsaved step");
    startRackPlayback(engine);
    require(peakOf(engine, 3000) > 0.05, "and the relinked sample plays");
    stopRackPlayback(engine);
    require(c.undo() && c.missingMedia().size() == 2 && c.undoLabel() == marker, "undo returns both to offline");
    require(c.redo() && c.missingMedia().empty(), "redo relinks again");

    // A sample used by two channels is one missing file and one relink.
    ToneEngine engine2; engine2.prepare(48000);
    alien::ProjectController d(engine2);
    d.pushDocumentToEngine();
    require([&] {
        // Explicit offline-file snapshot, separate from user edit commands.
        auto snapshot = (d).document();
        auto fixtureRack = snapshot.channelRack;
        if (!fixtureRack.addChannel("A", "C:/nowhere/shared.wav") || !fixtureRack.addChannel("B", "C:/nowhere/shared.wav") || !fixtureRack.addChannel("C", "C:/nowhere/other.wav")) return false;
        if (!snapshot.setRack(std::move(fixtureRack))) return false;
        (d).revertTo(snapshot);
        return true;
    }(), "prepare explicit offline rack snapshot");
    require(d.missingMedia().size() == 2, "two channels with one missing file are listed once");

    c.discardRecovery();
    alien::ProjectController::recoveryDirectoryOverride() = juce::File{};
    root.deleteRecursively();
    std::cout << "PASS: rack samples save, collect, reopen offline, and relink\n";
}

// What an arrangement export is handed: the sound for each channel, kept alive while it renders.
static void exportHandOff() {
    const auto root = juce::File::getSpecialLocation(juce::File::tempDirectory).getNonexistentChildFile("AlienStudioRackExport", "", false);
    require(root.createDirectory().wasOk(), "temp directory");
    alien::ProjectController::recoveryDirectoryOverride() = root.getChildFile("Recovery");
    ToneEngine engine; engine.prepare(48000);
    alien::ProjectController c(engine);
    c.pushDocumentToEngine();
    const int count = c.channelRack().channelCount;
    require(count == 4, "the default rack has four channels");

    std::vector<std::shared_ptr<const alien::SessionAudioClip>> keep;
    auto clips = c.rackClipsForExport(keep);
    for (int i = 0; i < count; ++i)
        require(clips[static_cast<std::size_t>(i)] != nullptr && clips[static_cast<std::size_t>(i)] == engine.rackSamples[static_cast<std::size_t>(i)].load(),
                "an export plays each built-in channel's sound, the very one the engine plays");
    for (int i = count; i < maxChannels; ++i) require(clips[static_cast<std::size_t>(i)] == nullptr, "channels the rack does not have are silent");
    require(keep.empty(), "built-in sounds live for the whole program and need no keep-alive");

    // A loaded file replaces the built-in sound of its channel, and is held for the length of the render.
    std::atomic<bool> cancel{false}; juce::String error;
    const auto file = root.getChildFile("export-tone.wav");
    require(alien::writeClipWav(file, *toneClip(0.5f), cancel, error), "write a sample");
    alien::command::loadRackSample(c, file, 1); waitIdle(c);
    keep.clear();
    clips = c.rackClipsForExport(keep);
    require(clips[1] != nullptr && clips[1] == engine.rackSamples[1].load() && clips[1]->frames == 6000, "a loaded file is what channel 2 exports");
    require(keep.size() == 1 && keep[0].get() == clips[1], "and the export keeps that audio alive");
    require(clips[0] == engine.rackSamples[0].load() && clips[2] == engine.rackSamples[2].load() && clips[3] == engine.rackSamples[3].load(), "the other channels are unchanged");

    // A channel whose file is not loaded (missing) exports silence, and keeps nothing alive.
    require([&] {
        // Explicit offline-file snapshot, separate from user edit commands.
        auto snapshot = (c).document();
        auto fixtureRack = snapshot.channelRack;
        if (!fixtureRack.addChannel("Ghost", "C:/Nowhere/ghost.wav")) return false;
        if (!snapshot.setRack(std::move(fixtureRack))) return false;
        (c).revertTo(snapshot);
        return true;
    }(), "add a channel whose file does not exist");
    keep.clear();
    clips = c.rackClipsForExport(keep);
    require(c.channelRack().channelCount == 5 && clips[4] == nullptr && keep.size() == 1, "a missing sample exports silence and is not kept");
    require(clips[1] != nullptr, "a missing file elsewhere does not disturb the loaded one");
    c.discardRecovery();
    root.deleteRecursively();
    std::cout << "PASS: the export is handed the same sounds the engine plays\n";
}

static void melodicPersistence() {
    alien::SessionProjectData data;
    alien::PianoRollPattern notes; notes.loopSteps = 16;
    notes.add(0, 0.25, 12.5, 0.6f, 0.25f); notes.add(127, 0.25, 4.75);
    notes.notes.front().performance = {11, 23, true};
    data.channelRack.setChannelNotes(0, 0, notes);
    alien::SessionProjectData loaded; juce::String error;
    require(alien::parseSessionProject(alien::serializeSessionProject(data), loaded, error), "melodic project parses");
    require(loaded.channelRack == data.channelRack, "note IDs, chords, timing, full pitch range and note performance round-trip");
    auto damaged = rackToVar(data.channelRack);
    auto* rows = damaged.getDynamicObject()->getProperty("patterns").getArray()->getReference(0).getDynamicObject()->getProperty("noteRows").getArray();
    auto* events = rows->getReference(0).getDynamicObject()->getProperty("notes").getArray();
    events->getReference(1).getArray()->getReference(0) = events->getReference(0).getArray()->getReference(0);
    Project output = loaded.channelRack;
    require(!rackFromVar(damaged, output, error) && output == loaded.channelRack, "duplicate note IDs reject whole rack transactionally");
    auto legacy = rackToVar(Project::createDefault());
    legacy.getDynamicObject()->getProperty("patterns").getArray()->getReference(0).getDynamicObject()->removeProperty("noteRows");
    require(rackFromVar(legacy, output, error) && !output.isNoteChannel(0, 0), "older racks without noteRows retain step mode");
}

static void synthPersistence() {
    alien::SessionProjectData data;
    data.channelRack.setInstrumentPreset(0, 9);
    alien::PianoRollPattern notes; notes.loopSteps = 16; notes.add(60, 0.25, 12);
    data.channelRack.setChannelNotes(0, 0, notes);
    alien::SessionProjectData loaded; juce::String error;
    require(alien::parseSessionProject(alien::serializeSessionProject(data), loaded, error)
            && loaded.channelRack == data.channelRack, "synth preset and its long notes survive project serialization");
    auto malformed = rackToVar(data.channelRack);
    auto* channel = malformed.getDynamicObject()->getProperty("channels").getArray()->getReference(0).getDynamicObject();
    channel->setProperty("instrumentPreset", alien::presetCount);
    Project output = loaded.channelRack;
    require(!rackFromVar(malformed, output, error) && output == loaded.channelRack, "unknown synth preset rejects the rack atomically");
    channel->setProperty("instrumentPreset", 9); channel->setProperty("sample", "missing.wav");
    require(!rackFromVar(malformed, output, error), "ambiguous sample plus synth source is rejected");
    auto legacy = rackToVar(Project::createDefault());
    for (auto& value : *legacy.getDynamicObject()->getProperty("channels").getArray()) value.getDynamicObject()->removeProperty("instrumentPreset");
    require(rackFromVar(legacy, output, error) && !output.channels[0].isSynth(), "older channels default to sample mode");
    ToneEngine engine; engine.prepare(48000); alien::ProjectController controller(engine); controller.pushDocumentToEngine();
    require(alien::command::CommandEngine(controller).execute(alien::command::SetRackChannelSynth{0, 9}).changed && !controller.rackChannelOffline(0),
        "the synth command publishes without reporting missing media");
    require(controller.undo() && !controller.channelRack().channels[0].isSynth() && controller.redo()
            && controller.channelRack().channels[0].instrumentPreset == 9, "instrument selection is one undoable edit");
}

static void synthExport() {
    auto project = std::make_unique<alien::SessionProjectData>();
    project->channelRack.setInstrumentPreset(0, 9);
    alien::PianoRollPattern notes; notes.loopSteps = 16;
    for (int pitch : {60, 64, 67}) notes.add(pitch, 0.25, 8);
    project->channelRack.setChannelNotes(0, 0, notes);
    auto song = std::make_unique<alien::ArrangementPlayback>(); song->timeline.setLengthBars(1);
    alien::timeline::Region region; region.row = alien::timeline::rackRowBase; region.source = 0; region.start = 0; region.length = alien::timeline::ticksPerBar;
    require(song->timeline.place(region), "place a synth chord for export");
    region.id = 0; region.row += 1; region.length = 4 * alien::timeline::ticksPerStep;
    require(song->timeline.place(region), "overlap the same synth source on another lane with an earlier end");
    project->timeline = song->timeline;
    const auto root = juce::File::getSpecialLocation(juce::File::tempDirectory).getNonexistentChildFile("AlienRackSynthExport", "", false);
    require(root.createDirectory().wasOk(), "create synth export fixture directory");
    const auto first = root.getChildFile("chord-512.wav"), second = root.getChildFile("chord-257.wav");
    alien::DrumSamplePointers drums{}; std::atomic<bool> cancelled{false}; juce::String error;
    alien::WavExportOptions options;
    require(alien::exportArrangementWav(first, *project, *song, drums, cancelled, error, nullptr, options), "export synth chord without sample pointers");
    options.blockFrames = 257;
    require(alien::exportArrangementWav(second, *project, *song, drums, cancelled, error, nullptr, options), "export synth chord with an awkward block size");
    juce::MemoryBlock a, b; first.loadFileAsData(a); second.loadFileAsData(b);
    require(a.getSize() > 1000 && a == b, "synth WAV export is bit-identical across callback sizes");
    juce::WavAudioFormat format;
    std::unique_ptr<juce::AudioFormatReader> reader(format.createReaderFor(first.createInputStream().release(), true));
    require(reader && reader->lengthInSamples == 96000 && reader->numChannels == 2, "synth export has the requested song duration and stereo channels");
    juce::AudioBuffer<float> audio(2, 96000); reader->read(&audio, 0, 96000, 0, true, true);
    require(audio.getMagnitude(0, 0, 1500) == 0 && audio.getMagnitude(0, 3000, 40000) > 0.001f
            && audio.getMagnitude(0, 60000, 36000) == 0, "export retains fractional onset, sustained chord and note release");
    // Compare the decoded 24-bit WAV with live DSP, using a third callback size.
    auto live = std::make_unique<ToneEngine>(); live->prepare(48000);
    live->bpm.store(project->bpm); live->masterControls.gain.store(project->masterGain);
    live->setActiveTracks(project->trackCount());
    for (int t = 0; t < project->trackCount(); ++t) live->tracks[static_cast<std::size_t>(t)].set(project->trackSettings[static_cast<std::size_t>(t)]);
    live->rackMailbox.publish(project->channelRack.snapshot()); live->arrangementMailbox.publish(*song);
    live->patternMode.store(2); live->playing.store(true);
    std::array<float, 113> left{}, right{};
    for (int done = 0; done < 96000;) {
        const int count = std::min(113, 96000 - done); float* out[]{left.data(), right.data()};
        live->audioDeviceIOCallbackWithContext(nullptr, 0, out, 2, count, {});
        for (int i = 0; i < count; ++i)
            require(std::abs(left[static_cast<std::size_t>(i)] - audio.getSample(0, done + i)) < 2.0e-6f,
                "overlapping same-pitch Song instances match live playback and WAV export");
        done += count;
    }
    reader.reset(); first.deleteFile(); second.deleteFile(); root.deleteFile();
}

static void savedBindingPlayback() {
    const auto root = juce::File::getSpecialLocation(juce::File::tempDirectory).getNonexistentChildFile("AlienRackBindings", "", false);
    require(root.createDirectory().wasOk(), "binding test folder");
    const auto file = root.getChildFile("Bindings.alienstudio");
    {
        auto engine = std::make_unique<ToneEngine>(); alien::ProjectController c(*engine);
        require(rack_cmd::CommandEngine(c).batch({rack_cmd::SetRackStep{0, 0, 0, true},
                rack_cmd::SetRackStep{0, 0, 1, true},
                rack_cmd::CloneRackPattern{0},
                rack_cmd::SetRackStepValue{1, 0, 0, "velocity", 40}}, "Notes").changed, "two audible independent rack sources");
        require(alien::command::CommandEngine(c).execute(alien::command::AssignRackClip{0, 0, c.channelRack().clips[0]}).changed && alien::command::CommandEngine(c).execute(alien::command::AssignRackClip{1, 0, c.channelRack().clips[1]}).changed
            && alien::test::placeSongClip(c,0, 0, 0) && alien::test::placeSongClip(c,alien::timeline::rackRowBase + 1, 1, 0),
            "save overlapping distinct Session and Song references");
        const auto json = alien::serializeSessionProject(alien::toProjectData(c.document()));
        auto legacy = juce::JSON::parse(json); legacy.getDynamicObject()->setProperty("version", 27);
        alien::SessionProjectData refused; juce::String failure;
        require(!alien::parseSessionProject(juce::JSON::toString(legacy), refused, failure),
            "multiple rack sources cannot be disguised as an older file format");
        auto sameSource = juce::JSON::parse(json); sameSource.getDynamicObject()->setProperty("version", 27);
        auto scenes = sameSource.getProperty("scenes", {});
        scenes[0][1].getDynamicObject()->setProperty("rackClip", scenes[0][0].getProperty("rackClip", {}));
        require(alien::parseSessionProject(juce::JSON::toString(sameSource), refused, failure) && refused.legacyRackSceneLaunch,
            "older scenes with duplicate source assignments retain one-occurrence launch semantics");
        const auto migrated = alien::serializeSessionProject(refused);
        alien::SessionProjectData again;
        require(alien::parseSessionProject(migrated, again, failure) && again.legacyRackSceneLaunch,
            "legacy launch policy survives a format 28 save and reopen");
        auto oldEngine = std::make_unique<ToneEngine>(); alien::ProjectController oldController(*oldEngine);
        oldController.revertTo(alien::fromProjectData(again)); oldEngine->patternMode.store(1); oldController.launchScene(0);
        require(oldEngine->sceneTrackRackClip[0].load() != 0 && oldEngine->sceneTrackRackClip[1].load() == 0,
            "imported duplicate assignments do not double the original scene's sound");
        auto invalidPolicy = juce::JSON::parse(json); invalidPolicy.getDynamicObject()->setProperty("legacyRackSceneLaunch", "true");
        require(!alien::parseSessionProject(juce::JSON::toString(invalidPolicy), refused, failure),
            "rack launch policy must be a boolean");
        bool done = false, ok = false;
        c.writeProject(file, false, [&](bool result) { ok = result; done = true; });
        for (int i = 0; i < 400 && !done; ++i) pump(10);
        require(done && ok, "save bound sources to disk");
    }
    const auto render = [&](bool song) {
        auto engine = std::make_unique<ToneEngine>(); engine->prepare(48000);
        alien::ProjectController c(*engine); c.openProject(file); waitIdle(c);
        require(c.document().clip(0, 0).rackClip != 0 && c.document().timeline.regions[0].rackClip == c.document().clip(0, 0).rackClip,
                "opening a file keeps Session and Song on the same source");
        if (song) { engine->patternMode.store(2); engine->playing.store(true); }
        else { engine->patternMode.store(1); c.launchScene(0); }
        std::vector<float> result;
        std::array<float, 256> l{}, r{};
        for (int i = 0; i < 64; ++i) {
            float* out[]{l.data(), r.data()};
            engine->audioDeviceIOCallbackWithContext(nullptr, 0, out, 2, 256, {});
            result.insert(result.end(), l.begin(), l.end());
        }
        return result;
    };
    const auto session = render(false), song = render(true);
    float peak = 0;
    for (std::size_t i = 0; i < session.size(); ++i) {
        require(std::abs(session[i] - song[i]) < 1.0e-6f, "reopened Session and Song rack playback match sample for sample");
        peak = std::max(peak, std::abs(session[i]));
    }
    require(peak > 0.01f, "the reopened source sounds rather than silently losing its binding");
    require(file.deleteFile() && root.deleteFile(), "remove binding test files");
}

// PROD-04: row lengths are saved with their pattern (format 51); an older format cannot hold them.
static void rowLengthPersistence() {
    alien::SessionProjectData data;
    data.channelRack.setStepOn(0, 0, 0, true);
    require(data.channelRack.setRowLength(0, 0, 3) && data.channelRack.setRowLength(0, 2, 7), "row length fixture");
    const auto json = alien::serializeSessionProject(data);
    alien::SessionProjectData back;
    juce::String error;
    require(alien::parseSessionProject(json, back, error) && back.channelRack == data.channelRack
            && back.channelRack.rowLength(0, 0) == 3 && back.channelRack.rowLength(0, 2) == 7 && back.channelRack.rowLength(0, 1) == 16,
            "row lengths round-trip");
    auto old = juce::JSON::parse(json);
    old.getDynamicObject()->setProperty("version", 50);   // row lengths arrived in 51
    alien::SessionProjectData older;
    require(!alien::parseSessionProject(juce::JSON::toString(old), older, error) && error.contains("format 51"), "a format 50 file cannot hold row lengths");
    alien::SessionProjectData plain;
    require(!alien::serializeSessionProject(plain).contains("rowLengths"), "rows that follow the pattern write nothing");
    auto bad = juce::JSON::parse(json);
    auto* pattern = bad.getDynamicObject()->getProperty("channelRack").getDynamicObject()->getProperty("patterns")[0].getDynamicObject();
    juce::Array<juce::var> pair; pair.add(0); pair.add(16);
    juce::Array<juce::var> lengths; lengths.add(juce::var(pair));
    pattern->setProperty("rowLengths", juce::var(lengths));
    require(!alien::parseSessionProject(juce::JSON::toString(bad), older, error), "a row as long as its pattern is not a saved row length");
    std::cout << "PASS: row lengths are saved" << std::endl;
}

// PROD-04: row rates are saved with their pattern (format 52).
static void rowRatePersistence() {
    alien::SessionProjectData data;
    require(data.channelRack.setRowRate(0, 1, 2) && data.channelRack.setRowRate(0, 3, 3), "row rate fixture");
    const auto json = alien::serializeSessionProject(data);
    alien::SessionProjectData back;
    juce::String error;
    require(alien::parseSessionProject(json, back, error) && back.channelRack == data.channelRack && back.channelRack.rowRate(0, 1) == 2
            && back.channelRack.rowRate(0, 3) == 3 && back.channelRack.rowRate(0, 0) == 0, "row rates round-trip");
    auto old = juce::JSON::parse(json);
    old.getDynamicObject()->setProperty("version", 51);   // row rates arrived in 52
    alien::SessionProjectData older;
    require(!alien::parseSessionProject(juce::JSON::toString(old), older, error) && error.contains("format 52"), "a format 51 file cannot hold row rates");
    require(!alien::serializeSessionProject(alien::SessionProjectData{}).contains("rowRates"), "rows at the pattern's rate write nothing");
    std::cout << "PASS: row rates are saved" << std::endl;
}

// PROD-04: trigger conditions are saved with their steps (format 53).
static void triggerConditionPersistence() {
    alien::SessionProjectData data;
    auto& rack = data.channelRack;
    require(rack.setStepOn(0, 0, 4, true), "condition fixture");
    rack.setStepField(0, 0, 4, StepField::condition, 7);
    rack.setStepField(0, 1, 9, StepField::condition, 11);   // drawn on a step that is off: kept
    const auto json = alien::serializeSessionProject(data);
    alien::SessionProjectData back;
    juce::String error;
    require(alien::parseSessionProject(json, back, error) && back.channelRack == rack && back.channelRack.pattern(0).steps[0][4].condition == 7
            && back.channelRack.pattern(0).steps[1][9].condition == 11, "trigger conditions round-trip");
    auto old = juce::JSON::parse(json);
    old.getDynamicObject()->setProperty("version", 52);
    alien::SessionProjectData older;
    require(!alien::parseSessionProject(juce::JSON::toString(old), older, error) && error.contains("format 53"), "a format 52 file cannot hold trigger conditions");
    alien::SessionProjectData plain; require(plain.channelRack.setStepOn(0, 0, 0, true), "plain fixture");
    require(alien::parseSessionProject(alien::serializeSessionProject(plain), back, error) && back.channelRack == plain.channelRack, "steps without one still save ten values");
    std::cout << "PASS: trigger conditions are saved" << std::endl;
}

int main() {
    juce::ScopedJuceInitialiser_GUI juce;
    triggerConditionPersistence();
    rowRatePersistence();
    rowLengthPersistence();
    synthExport();
    synthPersistence();
    melodicPersistence();
    roundTripAndValidation();
    controllerEditsAndUndo();
    busyRackEditRefusal();
    previewsAndPublishing();
    trackStructureFollowsRoutes();
    saveOpenAndRelink();
    reloadAndRelinkEdgeCases();
    exportHandOff();
    savedBindingPlayback();
    return 0;
}
