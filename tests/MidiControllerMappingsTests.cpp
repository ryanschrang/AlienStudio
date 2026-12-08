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
    std::cout << "MIDI controller mapping (learn, publish, queue, conversions, table rules) passed\n";
}
