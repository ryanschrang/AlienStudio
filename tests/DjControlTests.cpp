// DJ-06: the mapping rules (one source, one control), saving, the no-jump pickup and the MPK layout.
#include "DjControlMap.h"
#include "DjMidiTap.h"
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
    check(map.find(true, 9, 43) != nullptr && map.find(true, 9, 43)->id == "deckswitch", "deck switch pad");
    check(map.find(true, 9, 51) != nullptr && map.find(true, 9, 51)->id == "sampler8" && map.find(true, 9, 51)->deck == deckNone, "bank B pad 8");
    check(map.find(false, 0, 31) != nullptr && map.find(false, 0, 31)->id == "crossfader", "knob 8");
    check(map.all().size() == 24, "16 pads and 8 knobs");
    check(map.find(true, 0, 48) == nullptr, "the keyboard's own notes are not pads");
}

static void testTap() {
    using alien::dj::MidiTap;
    auto tap = std::make_unique<MidiTap>();
    Map map;
    map.bind({true, 9, 36}, "benddown", 0);
    map.bind({false, -1, 24}, "eqlow", 0);
    tap->publish(map);
    MidiTap::Event e;
    check(!tap->takeNote(9, 36, true) && !tap->takeControl(0, 24, 5), "closed: the studio keeps everything");
    tap->setOpen(true);
    check(!tap->takeNote(0, 60, true) && !tap->takeControl(0, 1, 5) && !tap->takeControl(0, 128, 5), "unmapped is left alone");
    check(tap->takeNote(9, 36, true) && tap->pop(e) && e.note && e.number == 36 && e.value == 127 && !e.learned, "mapped pad");
    check(tap->takeControl(3, 24, 64) && tap->pop(e) && !e.note && e.channel == 3 && e.value == 64, "mapped knob on any channel");
    tap->setOpen(false);
    check(tap->takeNote(9, 36, false), "the note-off of a taken pad is taken after closing");
    check(!tap->takeNote(9, 36, false), "once");
    tap->setOpen(true);
    check(!tap->pop(e), "nothing stale on reopen");
    check(!tap->takeNote(0, 60, false), "an unmapped note-off is left alone");

    tap->beginLearn();
    check(tap->takeNote(0, 70, true) && tap->pop(e) && e.learned && e.number == 70, "learn reports the pad and takes it");
    check(tap->takeNote(0, 70, false) && tap->pop(e) && e.value == 0, "and its release");
    tap->beginLearn();
    check(tap->takeControl(0, 9, 1) && tap->pop(e) && e.learned, "learn reports a knob");
    check(tap->takeControl(0, 9, 2) && tap->pop(e) && !e.learned, "and keeps taking it until published");
    tap->beginLearn();
    tap->cancelLearn();
    check(!tap->takeControl(0, 11, 1), "cancelled");

    tap->takeNote(9, 36, true);
    while (tap->pop(e)) {}
    tap->reset();
    check(tap->pop(e) && e.reset, "a device reset is reported");
    check(!tap->takeNote(9, 36, false), "and forgets held pads");
}

// The studio's Pad Bank sits before the pipe; pads the DJ window wants must get past it, press and release alike.
static void testClaim() {
    using alien::dj::MidiTap;
    auto tap = std::make_unique<MidiTap>();
    Map map;
    map.bind({true, 9, 36}, "hotcue1", 0);
    tap->publish(map);
    alien::dj::PadClaim claim;
    check(!claim.claim(tap.get(), 9, 36, true) && !claim.claim(tap.get(), 9, 36, false), "closed: the Pad Bank keeps it");
    check(!claim.claim(nullptr, 9, 36, true), "no DJ module");
    tap->setOpen(true);
    check(claim.claim(tap.get(), 9, 36, true), "a mapped pad is claimed");
    tap->setOpen(false);
    check(claim.claim(tap.get(), 9, 36, false), "and so is its release");
    tap->setOpen(true);
    check(!claim.claim(tap.get(), 0, 60, true), "an unmapped note is not");
    tap->beginLearn();
    check(claim.claim(tap.get(), 0, 60, true), "while learning, any pad is");
}

int main() {
    testMap();
    testPickup();
    testLayout();
    testTap();
    testClaim();
    for (const auto& a : keys)
        for (const auto& b : keys) check(&a == &b || a.code != b.code, "a key does one thing");
    check(std::size(keys) == 28, "14 keys for each deck");
    if (failures == 0) std::cout << "DjControlTests passed\n";
    return failures == 0 ? 0 : 1;
}
