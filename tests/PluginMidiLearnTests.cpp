#include "PluginMidiLearn.h"
#include "MidiControllerMappings.h"
#include <cstdlib>
#include <iostream>
#include <thread>

using namespace alien;
namespace cm = alien::controller_map;
using Learn = PluginMidiLearn;

static void require(bool value, const char* message) {
    if (!value) { std::cerr << "FAILED: " << message << '\n'; std::exit(1); }
}

int main() {
    const automation::ParameterTarget cutoff{7, "cutoff"}, gain{7, "gain"}, other{9, "cutoff"};
    std::vector<cm::Mapping> table;

    // Arm, touch, capture: the control is bound to exactly the touched parameter.
    Learn learn;
    require(learn.state() == Learn::State::idle && !learn.armed(), "idle at first");
    require(!learn.controlLearned(5, table) && !learn.parameterTouched(cutoff, 0), "nothing happens while idle");
    learn.arm(1000, 7);
    require(learn.state() == Learn::State::awaitingParameter && !learn.wantsControl(), "armed: waits for a touch, not yet for a control");
    require(!learn.controlLearned(5, table), "a control before any parameter is ignored");
    require(!learn.parameterTouched(other, 1100) && learn.state() == Learn::State::awaitingParameter, "a touch in another plug-in is ignored");
    require(learn.parameterTouched(cutoff, 1200) && learn.wantsControl(), "touching a parameter of this plug-in waits for a control");
    const auto result = learn.controlLearned(2 * 128 + 21, table);
    require(result && result->mapping.channel == 2 && result->mapping.controller == 21 && result->mapping.source == cm::Source::cc
            && result->mapping.target == cm::Target{cm::Kind::pluginParameter, 0, -1, 7, "cutoff"}
            && !result->displacedByControl && !result->displacedByTarget, "the captured CC and channel drive the touched parameter");
    require(learn.state() == Learn::State::idle && learn.lastOutcome() == Learn::Outcome::mapped && !learn.parameterTouched(cutoff, 1300),
            "a capture disarms; a second control is not taken");
    table.push_back(result->mapping);
    require(cm::validTable(table, 4, 4), "the learned mapping is a valid table entry");

    // A note is not a continuous control: it stays armed and a knob still works.
    learn.armFor(0, gain);
    require(learn.wantsControl() && !learn.controlLearned(cm::noteCodeBase + 60, table) && learn.wantsControl(), "a pad hit does not end a parameter learn");

    // Conflicts: a control already mapped elsewhere, and a parameter already mapped to another control.
    auto taken = learn.controlLearned(2 * 128 + 21, table);
    require(taken && taken->displacedByControl && taken->displacedByControl->target.parameterId == "cutoff" && !taken->displacedByTarget,
            "learning a control used by another parameter reports what it displaces");
    cm::bind(table, taken->mapping);
    require(table.size() == 1 && table[0].target.parameterId == "gain", "binding replaces, leaving one mapping per control");
    learn.armFor(0, gain);
    auto moved = learn.controlLearned(3 * 128 + 4, table);
    require(moved && moved->displacedByTarget && moved->displacedByTarget->controller == 21 && !moved->displacedByControl,
            "re-learning a parameter moves it to the new control");
    cm::bind(table, moved->mapping);
    require(table.size() == 1 && table[0].controller == 4 && table[0].channel == 3, "one control per target after re-learn");
    learn.armFor(0, gain);
    auto same = learn.controlLearned(3 * 128 + 4, table);
    require(same && !same->displacedByControl && !same->displacedByTarget, "learning the same control again displaces nothing");

    // Cancel, and a second arm never leaves two parameters armed.
    learn.arm(0);
    require(learn.parameterTouched(cutoff, 10) && learn.parameter() == cutoff, "first parameter chosen");
    require(learn.parameterTouched(gain, 20) && learn.parameter() == gain, "touching another parameter switches to it");
    learn.arm(30, 7);
    require(learn.state() == Learn::State::awaitingParameter && !learn.parameter(), "arming again starts over with no parameter chosen");
    learn.cancel();
    require(learn.state() == Learn::State::idle && learn.lastOutcome() == Learn::Outcome::cancelled && !learn.controlLearned(5, table),
            "cancel disarms and nothing is captured after it");
    learn.cancel();
    require(learn.lastOutcome() == Learn::Outcome::cancelled && learn.state() == Learn::State::idle, "cancelling when idle is harmless");
    require(!learn.armFor(0, {0, "x"}) && !learn.armed(), "an invalid parameter cannot be armed");

    // Timeout: each stage expires, and a touch refreshes the deadline.
    learn.arm(0, 0);
    require(!learn.tick(Learn::timeoutMs - 1) && learn.armed(), "not timed out before the limit");
    require(learn.tick(Learn::timeoutMs) && learn.lastOutcome() == Learn::Outcome::timedOut && !learn.armed(), "timed out at the limit");
    learn.arm(0, 0);
    learn.parameterTouched(cutoff, 15000);
    require(!learn.tick(30000) && learn.tick(15000 + Learn::timeoutMs), "touching a parameter restarts the clock for the control");
    require(!learn.tick(1 << 30), "ticking while idle does nothing");

    // A full table refuses rather than corrupting it.
    std::vector<cm::Mapping> full;
    for (int i = 0; i < static_cast<int>(cm::maxMappings); ++i) full.push_back({i / 128, i % 128, {cm::Kind::pluginParameter, 0, -1, 3, "p" + std::to_string(i)}});
    learn.armFor(0, {5, "new"});
    require(!learn.controlLearned(15 * 128 + 127, full) && learn.lastOutcome() == Learn::Outcome::refused && !learn.armed(), "a full table refuses the mapping");
    learn.armFor(0, {5, "new"});
    const auto fits = learn.controlLearned(0, full);
    require(fits && learn.lastOutcome() == Learn::Outcome::mapped && fits->displacedByControl, "but a control that replaces an entry still fits");
    cm::bind(full, fits->mapping);
    require(full.size() == cm::maxMappings && cm::validTable(full, 4, 4) && cm::mappingFor(full, 0)->target.parameterId == "new",
            "the bound table stays valid and the replaced entry is the one that changed");

    // Audio-thread handoff: the learn captured by the real lock-free path reaches the learner as the same code.
    MidiControllerMappings engine;
    learn.armFor(0, gain);
    engine.beginLearn(MidiControllerMappings::Learn::cc);
    require(!engine.processCC(4, 74, 100), "the audio thread swallows the learned CC");
    const int captured = engine.takeLearned();
    auto fromEngine = learn.controlLearned(captured, {});
    require(fromEngine && fromEngine->mapping.channel == 4 && fromEngine->mapping.controller == 74, "the audio thread's capture becomes the mapping");
    engine.beginLearn(MidiControllerMappings::Learn::cc);
    engine.beginLearn(MidiControllerMappings::Learn::cc);
    engine.cancelLearn();
    require(!engine.isLearning() && engine.takeLearned() == -1, "cancelling after a repeated arm leaves nothing armed");
    // Learning from a second thread (the MIDI callback) while the message thread polls.
    engine.beginLearn(MidiControllerMappings::Learn::cc);
    std::thread midi([&] { engine.processCC(1, 7, 64); });
    midi.join();
    require(engine.takeLearned() == 1 * 128 + 7, "a CC from the MIDI thread is handed over once");

    std::cout << "PluginMidiLearnTests passed\n";
    return 0;
}
