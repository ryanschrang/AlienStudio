#include "MidiControllerMappings.h"
#include <cstdlib>
#include <iostream>

using namespace alien;
namespace cm = alien::controller_map;

static void require(bool value, const char* message) {
    if (!value) { std::cerr << "FAILED: " << message << '\n'; std::exit(1); }
}

int main() {
    // P0 WS-3: the audio thread only knows which controls are mapped, learns one control, and passes moves on.
    MidiControllerMappings mappings;
    MidiControllerEventQueue events;
    require(!mappings.processCC(1, 24, 127), "nothing is mapped at first");

    mappings.beginLearn();
    require(mappings.isLearning() && !mappings.processCC(1, 24, 127), "learning takes the incoming CC without passing it on");
    require(!mappings.isLearning() && mappings.takeLearned() == 152 && mappings.takeLearned() == -1,
        "the learned control (channel and CC) is published once for the message thread");
    require(!mappings.processCC(1, 24, 127), "a learned control still does nothing until the project maps it");

    std::vector<cm::Mapping> table{{1, 24, {cm::Kind::scene, 0, 1}}, {0, 7, {cm::Kind::trackVolume, 5, -1}}};
    mappings.publish(table);
    require(mappings.isMapped(1, 24) && mappings.isMapped(0, 7) && !mappings.isMapped(0, 24), "publish marks exactly the mapped controls");
    require(mappings.processCC(1, 24, 127) && mappings.processCC(1, 24, 0) && mappings.processCC(0, 7, 90),
        "every move of a mapped control is passed on, presses and releases alike");
    require(!mappings.processCC(0, 24, 127), "the same CC on another channel is not passed on");
    require(!mappings.processCC(16, 24, 127) && !mappings.processCC(1, 128, 0) && !mappings.processCC(1, 24, 128),
        "out-of-range channels, controllers and values are ignored");

    mappings.beginLearn();
    require(!mappings.processCC(0, 7, 10) && mappings.takeLearned() == 7, "learning a mapped control takes it without moving its target");
    mappings.beginLearn();
    mappings.cancelLearn();
    require(mappings.processCC(0, 7, 10) && mappings.takeLearned() == -1, "a cancelled learn takes nothing");

    mappings.publish({});
    require(!mappings.isMapped(1, 24) && !mappings.processCC(1, 24, 127), "publishing an empty table unmaps everything");

    require(events.push({152, 127}) && events.push({}), "moves and resets enter the bounded queue");
    MidiControllerEvent delivered;
    require(events.pop(delivered) && delivered.code == 152 && delivered.value == 127 && events.pop(delivered) && delivered.code == -1
        && !events.pop(delivered), "the message thread drains moves in order");
    int queued = 0;
    for (; queued < 1000 && events.push({0, 0}); ++queued) {}
    require(queued == static_cast<int>(MidiControllerEventQueue::capacity) - 1, "the queue is bounded and reports full without blocking");

    // The value conversions the dispatcher uses.
    require(cm::volumeGain(100) == 1.0 && cm::volumeGain(0) == 0.0 && cm::volumeGain(127) > 1.6 && cm::volumeGain(127) <= 2.0, "volume: 100 is unity");
    require(cm::panValue(64) == 0.0 && cm::panValue(0) == -1.0 && cm::panValue(127) == 1.0, "pan centres at 64");
    require(cm::sendLevel(0) == 0.0 && cm::sendLevel(127) == 1.0, "a send is linear");
    require(cm::pressed(64) && !cm::pressed(63), "a press is 64 or more");

    cm::ControlOptions options{cm::ControlMode::absolute14, 0.2, 0.8, true};
    require(std::abs(cm::parameterValue(options, 0, 0.0f) - 0.8f) < 0.00001f
        && std::abs(cm::parameterValue(options, 16383, 0.0f) - 0.2f) < 0.00001f,
        "14-bit controls scale and invert the configured endpoints");
    require(cm::parameterValue(options, 8192, 0.0f) < cm::parameterValue(options, 8191, 0.0f),
        "an LSB step changes the parameter");
    options = {cm::ControlMode::relativeTwosComplement, 0.2, 0.8, false};
    require(cm::parameterValue(options, 1, 0.5f) > 0.5f
        && cm::parameterValue(options, 127, 0.5f) < 0.5f
        && cm::parameterValue(options, 0, 0.5f) == 0.5f,
        "relative encoders interpret positive, negative and neutral messages");
    options.inverted = true;
    require(cm::parameterValue(options, 1, 0.2f) == 0.2f
        && cm::parameterValue(options, 127, 0.5f) > 0.5f, "relative inversion and clamping");
    require(cm::relativeDelta(cm::ControlMode::relativeBinaryOffset, 64) == 0
        && cm::relativeDelta(cm::ControlMode::relativeBinaryOffset, 63) == -1
        && cm::relativeDelta(cm::ControlMode::relativeSignMagnitude, 65) == -1,
        "alternative relative encoder encodings");
    cm::HighResolutionCc pair;
    require(!pair.update(true, 6) && pair.update(false, 4) == 518 && pair.update(true, 7) == 519,
        "a paired control waits for both bytes and then follows either byte");
    cm::Mapping highResolution{2, 11, {cm::Kind::pluginParameter, 0, -1, 7, "id"}};
    highResolution.options.mode = cm::ControlMode::absolute14;
    require(cm::validTable({highResolution}, 4, 8)
        && !cm::validTable({highResolution, {2, 43, {cm::Kind::play}}}, 4, 8)
        && cm::validTable({highResolution, {3, 43, {cm::Kind::play}}}, 4, 8),
        "each 14-bit mapping reserves its LSB CC on the same channel");
    mappings.publish({highResolution});
    require(mappings.processCC(2, 11, 4) && mappings.processCC(2, 43, 7) && !mappings.processCC(3, 43, 7),
        "both halves reach the dispatcher");
    mappings.publish({});
    mappings.beginLearn(MidiControllerMappings::Learn::cc14);
    require(!mappings.processNote(2, 30, true).consumed && !mappings.processCC(2, 43, 7) && mappings.isLearning(),
        "14-bit Learn waits for an MSB without swallowing notes");
    require(!mappings.processCC(2, 11, 4) && mappings.takeLearned() == 267,
        "14-bit Learn captures the primary CC only");

    // The table's rules: one mapping per control and per target, bounded, targets checked.
    std::vector<cm::Mapping> bound;
    cm::bind(bound, {1, 24, {cm::Kind::scene, 0, 0}});
    cm::bind(bound, {1, 24, {cm::Kind::stopAll}});
    require(bound.size() == 1 && bound[0].target.kind == cm::Kind::stopAll, "binding a control again moves it to the new target");
    cm::bind(bound, {2, 30, {cm::Kind::stopAll}});
    require(bound.size() == 1 && bound[0].code() == 2 * 128 + 30, "binding a target to another control moves the target");
    require(cm::validTable(bound, 4, 8), "a bound table is valid");
    require(!cm::validTable({{0, 1, {cm::Kind::scene, 0, 0}}, {0, 1, {cm::Kind::play}}}, 4, 8), "two mappings on one control are invalid");
    require(!cm::validTable({{0, 1, {cm::Kind::scene, 0, 4}}}, 4, 8) && !cm::validTable({{0, 1, {cm::Kind::trackVolume, 0, -1}}}, 4, 8)
        && !cm::validTable({{0, 1, {cm::Kind::play, 3, -1}}}, 4, 8) && !cm::validTable({{0, 1, {cm::Kind::send, 3, 8}}}, 4, 8)
        && !cm::validTable({{16, 1, {cm::Kind::play}}}, 4, 8) && !cm::validTable({{0, 1, {static_cast<cm::Kind>(9)}}}, 4, 8),
        "out-of-range scenes, missing or extra tracks, bad sends, channels and kinds are invalid");
    // Note sources: a pad's note is its own control, in a code space beside the CCs.
    cm::Mapping pad{9, 36, {cm::Kind::clip, 5, 2}};
    pad.source = cm::Source::note;
    require(pad.code() == cm::noteCodeBase + 9 * 128 + 36 && cm::Mapping{9, 36, {cm::Kind::clip, 5, 2}}.code() == 9 * 128 + 36, "a note's code sits above every CC's");
    require(cm::codeCount == 2 * cm::noteCodeBase && pad.code() < cm::codeCount, "the code space holds both sources");
    cm::Mapping sameNumberCc{9, 36, {cm::Kind::stopAll}};
    require(cm::validTable({sameNumberCc, pad}, 4, 8), "CC 36 and note 36 on one channel are two controls");
    require(!(pad == cm::Mapping{9, 36, {cm::Kind::clip, 5, 2}}), "the source is part of a mapping's identity");
    cm::Mapping volumePad{9, 37, {cm::Kind::trackVolume, 5, -1}};
    volumePad.source = cm::Source::note;
    require(!cm::validTable({volumePad}, 4, 8), "a note cannot move a continuous target");
    for (const cm::Target& target : {cm::Target{cm::Kind::send, 5, 1}, cm::Target{cm::Kind::trackPan, 5, -1}, cm::Target{cm::Kind::macro, 5, 2},
                                      cm::Target{cm::Kind::pluginParameter, 0, -1, 7, "id"}}) {
        cm::Mapping continuous{9, 41, target};
        require(cm::validTable({continuous}, 4, 8), "that target is valid for a CC");
        continuous.source = cm::Source::note;
        require(!cm::validTable({continuous}, 4, 8), "and refused for a note");
    }
    cm::Mapping scenePad{9, 38, {cm::Kind::scene, 0, 1}}, stopPad{9, 39, {cm::Kind::stopAll}}, mutePad{9, 40, {cm::Kind::trackMute, 5, -1}};
    scenePad.source = stopPad.source = mutePad.source = cm::Source::note;
    require(cm::validTable({pad, scenePad, stopPad, mutePad}, 4, 8), "a note may press a clip, scene, Stop all or mute");
    std::vector<cm::Mapping> mixed{sameNumberCc};
    cm::bind(mixed, pad);
    require(mixed.size() == 2 && cm::mappingFor(mixed, 9 * 128 + 36)->target.kind == cm::Kind::stopAll && cm::mappingFor(mixed, pad.code())->target.kind == cm::Kind::clip,
            "binding a note keeps the CC of the same number");
    require(std::string(cm::sourceName(cm::Source::cc)) == "cc" && std::string(cm::sourceName(cm::Source::note)) == "note"
            && cm::sourceNamed(std::string("note")) == cm::Source::note && !cm::sourceNamed(std::string("knob")), "sources have names");
    // The audio thread's note tap: a mapped pad's notes are taken and delivered as a press and a release.
    {
        MidiControllerMappings notes;
        notes.publish({pad});
        require(!notes.processNote(9, 40, true).consumed && !notes.processNote(9, 40, false).consumed, "an unmapped note is left to play");
        const auto press = notes.processNote(9, 36, true);
        require(press.consumed && press.code == pad.code(), "a mapped note is taken and delivered by its code");
        const auto release = notes.processNote(9, 36, false);
        require(release.consumed && release.code == pad.code(), "and so is its release");
        require(!notes.processNote(9, 36, false).consumed, "a release with no taken press is left alone");
        require(!notes.processNote(8, 36, true).consumed && !notes.processNote(16, 36, true).consumed && !notes.processNote(9, 128, true).consumed
                && !notes.processNote(9, -1, true).consumed, "another channel and out-of-range notes are left alone");
        require(!notes.processCC(9, 36, 127), "the CC of the same number is a separate, unmapped control");

        // A mapping removed between a press and its release: the release is still taken and delivered.
        notes.processNote(9, 36, true);
        notes.publish({});
        const auto late = notes.processNote(9, 36, false);
        require(late.consumed && late.code == pad.code(), "a release whose mapping was removed is still taken, so nothing is left held");
        // A mapping added between a note-on that sounded and its note-off: the release must reach the synth.
        require(!notes.processNote(9, 36, true).consumed, "an unmapped press plays");
        notes.publish({pad});
        require(!notes.processNote(9, 36, false).consumed, "and its release is not taken, so the note ends");

        // A taken pad that is hit again after its mapping went: the owed release is reported, so the control is not left held.
        notes.publish({pad});
        notes.processNote(9, 36, true);
        notes.publish({});
        const auto again = notes.processNote(9, 36, true);
        require(!again.consumed && again.code == -1 && again.releaseCode == pad.code(), "an unmapped hit of a pad still held as pressed owes its control a release");
        require(!notes.processNote(9, 36, true).consumed && notes.processNote(9, 36, true).releaseCode == -1, "and only once");
        notes.publish({pad});
        notes.releaseHeldNotes();

        // Learn takes the next note-on, delivers nothing, and takes the release too.
        notes.beginLearn();
        const auto learned = notes.processNote(9, 41, true);
        require(learned.consumed && learned.code == -1 && !notes.isLearning() && notes.takeLearned() == cm::noteCodeBase + 9 * 128 + 41,
                "learning takes a pad's note-on as a note control, without playing or delivering it");
        const auto learnedOff = notes.processNote(9, 41, false);
        require(learnedOff.consumed && learnedOff.code == -1, "and takes its release");
        notes.beginLearn();
        require(!notes.processNote(9, 41, false).consumed && notes.isLearning(), "a note-off does not end learning");
        notes.cancelLearn();

        // A reset forgets held pads: the synth is reset with them.
        notes.processNote(9, 36, true);
        notes.releaseHeldNotes();
        require(!notes.processNote(9, 36, false).consumed, "after a reset a held pad's release is no longer taken");
    }
    std::cout << "MIDI controller mapping (learn, publish, queue, conversions, table rules) passed\n";
}
