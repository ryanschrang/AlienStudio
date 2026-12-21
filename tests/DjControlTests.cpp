// DJ-06: the mapping rules (one source, one control), saving, the no-jump pickup and the MPK layout.
#include "DjControlMap.h"
#include <iostream>

static int failures = 0;
static void check(bool ok, const char* message) { if (!ok) { std::cerr << "FAILED: " << message << '\n'; ++failures; } }

using namespace alien::dj::controls;

static void testMap() {
    Map map;
    const Source pad{true, 9, 36}, knob{false, 0, 24};
    map.bind(pad, "play", 0);
    map.bind(pad, "cue", 1);
    check(map.all().size() == 1 && map.find(true, 9, 36)->id == "cue" && map.find(true, 9, 36)->deck == 1, "a source is bound once");
    map.bind(knob, "cue", 1);
    check(map.all().size() == 1 && map.find(true, 9, 36) == nullptr, "a control has one source");
    check(map.find(false, 0, 24) != nullptr && map.find(false, 1, 24) == nullptr, "a channel is matched");
    map.bind({false, -1, 31}, "crossfader", deckNone);
    check(map.find(false, 5, 31) != nullptr, "channel -1 matches any channel");

    const auto copy = Map::fromJson(map.toJson());
    check(copy.all().size() == 2 && copy.find(false, 0, 24)->id == "cue" && copy.find(false, 2, 31)->deck == deckNone, "round trip");
    map.unbind("cue", 1);
    check(map.all().size() == 1 && map.find(false, 0, 24) == nullptr, "unbind");

    check(Map::fromJson("garbage").all().empty(), "damaged file");
    check(Map::fromJson({}).all().empty(), "missing file");
    const auto partial = Map::fromJson(R"({"bindings":[{"note":true,"channel":0,"number":1},{"note":true,"channel":0,"number":2,"id":"play","deck":0},{"note":false,"channel":99,"number":500,"id":"cue","deck":0}]})");
    check(partial.all().size() == 1 && partial.all().front().id == "play", "bad entries are skipped, good ones load");
}

static void testPickup() {
    Pickup pickup;
    check(!pickup.accept(0.0, 0.5), "far from the value: ignored");
    check(pickup.accept(0.6, 0.5), "crossed the value: taken");
    check(pickup.accept(0.7, 0.6), "then follows");
    check(!pickup.accept(0.72, 0.1), "the control was moved elsewhere: ignored again");
    check(pickup.accept(0.1, 0.1), "reached it: taken");
    pickup.reset();
    check(!pickup.accept(0.9, 0.1), "reset forgets the knob position");
}

static void testLayout() {
    const auto map = mpkMiniIv();
    check(map.find(true, 9, 36) != nullptr && map.find(true, 9, 36)->id == "hotcue1" && map.find(true, 9, 36)->deck == deckFocused, "pad 1");
    check(map.find(true, 0, 43) != nullptr && map.find(true, 0, 43)->id == "deckswitch", "deck switch pad");
    check(map.find(true, 0, 51) != nullptr && map.find(true, 0, 51)->id == "sampler8" && map.find(true, 0, 51)->deck == deckNone, "bank B pad 8");
    check(map.find(false, 0, 31) != nullptr && map.find(false, 0, 31)->id == "crossfader", "knob 8");
    check(map.all().size() == 24, "16 pads and 8 knobs");
}

int main() {
    testMap();
    testPickup();
    testLayout();
    if (failures == 0) std::cout << "DjControlTests passed\n";
    return failures == 0 ? 0 : 1;
}
