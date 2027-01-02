#pragma once
#include "AssistantAsk.h"

// AI-01: what the offline assistant understands from plain words, and what its mixing help proposes. No project here.
static void askTests() {
    namespace ask = alien::ask;
    using Op = ask::Op;
    ask::State s;
    s.tracks = {{"Drums", 1.0, 0.0, false, false, ask::Kind::drums}, {"Deep Bass", 1.0, 0.0, false, false, ask::Kind::bass},
                {"Pad", 0.8, 0.0, false, false, ask::Kind::other}};
    s.tempo = 120.0; s.bars = 32; s.beatsPerBar = 4; s.key = "C major";

    const auto one = [&](const char* words) {
        const auto r = ask::read(words, s);
        require(r.error.isEmpty() && r.changes.size() == 1, words);
        return r.changes.front();
    };
    // Tempo.
    require(one("set the tempo to 96").op == Op::tempo && one("set the tempo to 96").value == 96.0, "a tempo");
    require(one("128 bpm").value == 128.0, "bpm alone");
    require(!ask::read("set the tempo to 5000", s).error.isEmpty(), "an impossible tempo is refused");
    // Which track: by name, by number, by what it is.
    require(one("mute the drums").op == Op::mute && one("mute the drums").track == 0, "by name");
    require(one("unmute track 2").op == Op::mute && one("unmute track 2").value == 0.0 && one("unmute track 2").track == 1, "by number");
    require(one("solo the deep bass").op == Op::solo && one("solo the deep bass").track == 1, "the longest name wins");
    require(!ask::read("mute track 9", s).error.isEmpty(), "no such track");
    require(!ask::read("mute it", s).error.isEmpty(), "says which track is missing");
    s.selected = 2;
    require(one("mute this track").track == 2, "the selected track");
    // Volume and pan.
    require(one("turn the drums up").value > 1.0 && one("turn the drums down").value < 1.0, "up and down");
    require(one("make the pad a lot louder").value > one("make the pad a bit louder").value, "a lot and a bit");
    require(std::abs(one("set the pad volume to -6 db").value - 0.501) < 0.01, "decibels");
    require(std::abs(one("set the pad volume to 50%").value - 0.5) < 0.001, "percent");
    require(one("turn the master down").op == Op::master, "the master fader");
    require(one("pan the pad left").value < 0.0 && one("pan the pad 40 right").value == 0.4 && one("centre the pad").value == 0.0, "pan");
    // Tracks, loop, key.
    const auto renamed = one("rename track 3 to Warm Glue");
    require(renamed.op == Op::rename && renamed.track == 2 && renamed.text == "Warm Glue", "the new name keeps its case");
    require(one("add a track called Strings").op == Op::addTrack && one("add a track called Strings").text == "Strings", "a new track");
    require(one("delete the drums track").op == Op::removeTrack, "delete");
    const auto loop = one("loop bars 5 to 12");
    require(loop.op == Op::loop && loop.value == 4.0 && loop.value2 == 12.0, "bars count from 1 as shown");
    require(one("turn the loop off").op == Op::loopOff, "loop off");
    const auto key = one("set the key to F# minor");
    require(key.op == Op::key && key.value == 6.0 && key.value2 == 1.0, "a key");

    // Questions change nothing and are answered from the project.
    const auto answered = [&](const char* words, const char* part) {
        const auto r = ask::read(words, s);
        require(r.changes.empty() && r.answer.contains(part), words);
    };
    answered("what is the tempo?", "120");
    answered("what key is this in", "C major");
    answered("how many tracks are there", "3");
    answered("how long is the song", "32");
    s.tracks[0].mute = true;
    answered("which tracks are muted", "Drums");
    s.tracks[0].mute = false;

    // Everything else is a search of the app's commands.
    const auto app = ask::read("how do I export the song?", s);
    require(app.changes.empty() && app.answer.isEmpty() && app.appQuery == "export song" && app.question, "a how-to becomes a search");
    require(ask::read("open the mixer", s).appQuery == "mixer", "filler words are dropped");
    require(one("can you mute the drums?").op == Op::mute, "asking politely is still a command");
    require(ask::read("remove the reverb from the drums track", s).changes.empty(), "only a track is deleted by name");
    require(one("rename track 2 to Sub Loop").text == "Sub Loop", "a name may hold other words");
    require(!ask::read("", s).error.isEmpty() && !ask::read("please can you", s).error.isEmpty(), "nothing asked");
}

static void mixTests() {
    namespace ask = alien::ask;
    using Op = ask::Op;
    ask::State s;
    const auto has = [](const ask::Reply& r, Op op, int track) {
        return std::any_of(r.changes.begin(), r.changes.end(), [&](const auto& c) { return c.op == op && c.track == track; });
    };
    require(!ask::mix(s).error.isEmpty(), "no tracks, no advice");

    s.tracks = {{"Drums", 1.6, 0.6, false, false, ask::Kind::drums}, {"Bass", 1.0, -0.5, false, false, ask::Kind::bass},
                {"Pad", 1.0, 0.0, false, true, ask::Kind::other}, {"Keys", 1.0, 0.0, false, false, ask::Kind::other}};
    s.master = 1.5;
    auto r = ask::mix(s);
    require(r.error.isEmpty() && has(r, Op::solo, 2), "a solo left on is lifted");
    require(has(r, Op::pan, 0) && has(r, Op::pan, 1), "drums and bass go to the middle");
    require(has(r, Op::master, -1) && has(r, Op::volume, 0), "the loud master and faders come down");
    for (const auto& c : r.changes)
        if (c.op == Op::volume) require(c.value < s.tracks[static_cast<std::size_t>(c.track)].gain, "faders only go down");
    require(r.answer.isNotEmpty(), "every suggestion says why");

    // What it proposes leaves nothing further to propose.
    for (const auto& c : r.changes) {
        auto* t = c.track >= 0 ? &s.tracks[static_cast<std::size_t>(c.track)] : nullptr;
        if (c.op == Op::volume) t->gain = c.value;
        else if (c.op == Op::pan) t->pan = c.value;
        else if (c.op == Op::solo) t->solo = c.value != 0.0;
        else if (c.op == Op::master) s.master = c.value;
    }
    r = ask::mix(s);
    require(r.changes.empty() && r.error.isEmpty() && r.answer.isNotEmpty(), "a tidy mix is left alone");

    // Several parts all in the middle are spread, and the lead roles are not.
    s.tracks = {{"A", 0.5, 0.0, false, false, ask::Kind::other}, {"B", 0.5, 0.0, false, false, ask::Kind::other},
                {"C", 0.5, 0.0, false, false, ask::Kind::other}, {"Bass", 0.5, 0.0, false, false, ask::Kind::bass}};
    s.master = 1.0;
    r = ask::mix(s);
    require(has(r, Op::pan, 0) && has(r, Op::pan, 1) && !has(r, Op::pan, 3), "parts are spread, the bass stays");
}
