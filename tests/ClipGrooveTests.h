#pragma once
// PARITY-29 part 2: a groove a clip carries shapes how it plays and leaves its notes alone; Commit writes the same
// result into the notes; the same groove always gives the same result.
#include "PianoRollGroove.h"
#include "PianoRollGrooveFile.h"

static void clipGrooveChecks() {
    using namespace alien;
    PianoRollPattern p;
    p.loopSteps = 16;
    const auto a = p.add(60, 0.0, 1.0, 0.8f), b = p.add(62, 1.0, 1.0, 0.8f), c = p.add(64, 2.0, 1.0, 0.8f);
    (void)a; (void)b; (void)c;
    groove::Template swing;
    swing.grid[1] = {60, -0.2};      // odd sixteenths late and softer
    swing.grid[3] = {60, -0.2};
    const auto shaper = groove::toClipGroove(swing, {100, 100, 0, 100, 1});
    require(shaper.valid() && shaper.on(), "a groove with an offset is valid and on");
    require(ClipGroove{}.on() == false && ClipGroove{}.valid(), "the default groove is off");

    const auto& n0 = p.notes[0];
    const auto& n1 = p.notes[1];
    const auto s0 = shaper.shape(n0, 16), s1 = shaper.shape(n1, 16);
    require(s0.startStep == n0.startStep && s0.velocity == n0.velocity, "a note on a cell with no offset is unchanged");
    require(std::abs(s1.startStep - (1.0 + 60.0 / 240.0)) < 1e-9, "an odd sixteenth moves 60 ticks later");
    require(s1.lengthSteps == n1.lengthSteps && s1.velocity < n1.velocity && s1.velocity >= 1.0f / 127.0f, "length is kept and velocity softens inside 1..127");
    require(shaper.shape(n1, 16).startStep == s1.startStep, "shaping twice gives the same result");

    // Amount and timing scale the offset; zero is off.
    auto half = shaper; half.amount = 50;
    require(std::abs(half.shape(n1, 16).startStep - (1.0 + 30.0 / 240.0)) < 1e-9, "50% amount moves half as far");
    auto none = shaper; none.amount = 0;
    require(!none.on() && none.shape(n1, 16).startStep == n1.startStep, "amount 0 changes nothing");

    // A note at the end of the loop never moves past it.
    PianoRollNote last; last.id = 9; last.startStep = 15.0; last.lengthSteps = 1.0;
    require(shaper.shape(last, 16).startStep + last.lengthSteps <= 16.0 + 1e-9, "a late note stays inside the loop");

    // Randomize is fixed per note, within its limits, and differs between notes.
    auto jitter = groove::toClipGroove(groove::Template{}, {100, 100, 100, 100, 7});
    require(jitter.on(), "randomize alone turns a groove on");
    const auto j1 = jitter.shape(n1, 16), j1b = jitter.shape(n1, 16), j2 = jitter.shape(p.notes[2], 16);
    require(j1.startStep == j1b.startStep && j1.velocity == j1b.velocity, "randomize repeats exactly for one note");
    require(std::abs(j1.startStep - n1.startStep) <= 30.0 / 240.0 + 1e-9 && std::abs(j2.startStep - p.notes[2].startStep) <= 30.0 / 240.0 + 1e-9, "jitter stays within 30 ticks");

    // Commit equals playback.
    auto live = p; live.groove = shaper;
    require(live.valid(), "a pattern with a groove is valid");
    const auto baked = groove::apply(p, swing, {100, 100, 0, 100, 1});
    require(baked.has_value() && baked->groove == ClipGroove{}, "Commit drops the groove from the notes it writes");
    for (std::size_t i = 0; i < p.notes.size(); ++i) {
        const auto played = live.groove.shape(live.notes[i], live.loopSteps);
        require(played.startStep == baked->notes[i].startStep && played.velocity == baked->notes[i].velocity, "what plays is what Commit writes");
    }
    require(!samePianoRollPattern(p, live), "a clip with a groove is not the same as one without");
    require(live.notes[1].startStep == 1.0, "the notes themselves stay as written");

    // The scheduler plays the shaped notes: the second note's on-event comes 60 ticks late.
    PianoRollScheduler scheduler;
    struct Rec { std::array<std::pair<int, bool>, 64> ev{}; std::size_t n{}; int sample{};
        void operator()(int pitch, float, bool on) noexcept { if (n < ev.size() && pitch == 62) ev[n++] = {sample, on}; } };
    Rec plain, grooved;
    PianoRollScheduler a1, a2;
    PianoRollMailbox m1, m2;
    m1.publish(p); m2.publish(live);
    a1.beginBlock(m1, true, 800, 120, plain);
    a2.beginBlock(m2, true, 800, 120, grooved);
    for (plain.sample = 0; plain.sample < 1600; ++plain.sample) a1.nextSample(plain);
    for (grooved.sample = 0; grooved.sample < 1600; ++grooved.sample) a2.nextSample(grooved);
    require(plain.n > 0 && grooved.n > 0 && grooved.ev[0].first > plain.ev[0].first, "the player starts the swung note later than the straight one");

    // MIDI-05: a track's groove shapes a clip that has none, exactly as the clip's own would; the clip's own wins.
    {
        Rec onTrack, ownWins, untouched;
        PianoRollScheduler t1, t2, t3;
        PianoRollMailbox plainBox, liveBox, plainBox2;
        plainBox.publish(p); liveBox.publish(live); plainBox2.publish(p);
        t1.trackGroove = shaper;
        auto flat = shaper; flat.amount = 0;
        t2.trackGroove = flat;                    // a track groove that is off leaves the clip's own alone
        t1.beginBlock(plainBox, true, 800, 120, onTrack);
        t2.beginBlock(liveBox, true, 800, 120, ownWins);
        t3.beginBlock(plainBox2, true, 800, 120, untouched);
        for (onTrack.sample = 0; onTrack.sample < 1600; ++onTrack.sample) t1.nextSample(onTrack);
        for (ownWins.sample = 0; ownWins.sample < 1600; ++ownWins.sample) t2.nextSample(ownWins);
        for (untouched.sample = 0; untouched.sample < 1600; ++untouched.sample) t3.nextSample(untouched);
        require(onTrack.n > 0 && onTrack.ev[0].first == grooved.ev[0].first, "a track's groove moves the note exactly as the clip's own groove does");
        require(untouched.n > 0 && untouched.ev[0].first == plain.ev[0].first, "no groove anywhere leaves the note where it was written");
        require(ownWins.n > 0 && ownWins.ev[0].first == grooved.ev[0].first, "a clip's own groove still plays when the track has none");
        PianoRollScheduler t4;
        PianoRollMailbox liveBox2; Rec clipWins;
        liveBox2.publish(live);
        auto other = groove::toClipGroove(swing, {100, 100, 0, 50, 1});
        t4.trackGroove = other;                   // a different track groove: the clip's own is the one that plays
        t4.beginBlock(liveBox2, true, 800, 120, clipWins);
        for (clipWins.sample = 0; clipWins.sample < 1600; ++clipWins.sample) t4.nextSample(clipWins);
        require(clipWins.n > 0 && clipWins.ev[0].first == grooved.ev[0].first, "the clip's own groove wins over the track's");
        require(p.notes[1].startStep == 1.0, "the notes stay as written");
    }
}

// PARITY-29 groove files: save and load give the same groove; anything malformed is refused with a reason.
static void grooveFileChecks() {
    using namespace alien;
    groove::Template swing;
    swing.grid[1] = {60, -0.2}; swing.grid[3] = {-45, 0.125}; swing.grid[15] = {120, 1.0}; swing.grid[7] = {-120, -1.0};
    juce::String name, error;
    groove::Template loaded;
    const auto text = groove::grooveToText("1. Shuffle", swing);
    require(groove::grooveFromText(text, name, loaded, error) && name == "1. Shuffle" && error.isEmpty(), "a groove file loads");
    bool same = true;
    for (std::size_t i = 0; i < swing.grid.size(); ++i)
        same = same && loaded.grid[i].timingTicks == swing.grid[i].timingTicks && loaded.grid[i].velocityDelta == swing.grid[i].velocityDelta;
    require(same, "a loaded groove has the saved timings and velocity changes exactly");
    require(groove::grooveToText("1. Shuffle", swing) == text, "saving the same groove twice writes the same text");
    // A loaded groove shapes notes the way the saved one did.
    PianoRollPattern p; p.loopSteps = 16; p.add(60, 1.0, 1.0, 0.8f); p.add(62, 3.0, 1.0, 0.8f);
    const groove::Settings settings{100, 100, 0, 100, 1};
    const auto before = groove::apply(p, swing, settings), after = groove::apply(p, loaded, settings);
    require(before && after && samePianoRollPattern(*before, *after), "a loaded groove commits the same result");

    // File round trip, in a folder of our own.
    const auto folder = juce::File::getSpecialLocation(juce::File::tempDirectory).getChildFile("alien-groove-test-" + juce::String(juce::Time::currentTimeMillis()));
    require(folder.createDirectory().wasOk(), "a test folder exists");
    const auto file = folder.getChildFile("shuffle.agr");
    require(groove::saveGrooveFile(file, "Shuffle", swing, error) && file.existsAsFile(), "a groove file is written");
    groove::Template again; juce::String again_name;
    require(groove::loadGrooveFile(file, again_name, again, error) && again_name == "Shuffle" && again.grid[1].timingTicks == 60, "a groove file is read back");
    require(!groove::loadGrooveFile(folder.getChildFile("missing.agr"), again_name, again, error) && error.isNotEmpty(), "a missing file is refused");
    const auto big = folder.getChildFile("big.agr");
    big.replaceWithText(juce::String::repeatedString("x", groove::grooveFileMaxBytes + 1));
    require(!groove::loadGrooveFile(big, again_name, again, error) && error.contains("too large"), "an oversized file is refused");
    folder.deleteRecursively();

    // Mutations: every one is refused, and the target is left as it was.
    const auto refused = [&](const juce::String& bad) {
        juce::String n = "keep"; groove::Template t = swing; juce::String e;
        const bool ok = groove::grooveFromText(bad, n, t, e);
        return !ok && e.isNotEmpty() && n == "keep" && t.grid[1].timingTicks == 60;
    };
    const auto mutate = [&](const juce::String& from, const juce::String& to) { return text.replace(from, to); };
    require(refused("") && refused("not json") && refused("[]") && refused("{}"), "empty, non-JSON and empty objects are refused");
    require(refused(mutate("alien-groove", "other")) && refused(mutate("\"version\": 1", "\"version\": 2")) && refused(mutate("\"version\": 1", "\"version\": \"1\"")), "a wrong format or version is refused");
    require(refused(mutate("\"1. Shuffle\"", "\"\"")) && refused(mutate("\"1. Shuffle\"", "\"" + juce::String::repeatedString("a", 65) + "\"")) && refused(mutate("\"1. Shuffle\"", "\"a\\nb\"")) && refused(mutate("\"1. Shuffle\"", "7")), "a missing, long, multi-line or non-text name is refused");
    require(refused(mutate("\"timing\": 60", "\"timing\": 121")) && refused(mutate("\"timing\": 60", "\"timing\": -121")) && refused(mutate("\"timing\": 60", "\"timing\": 60.5"))
            && refused(mutate("\"timing\": 60", "\"timing\": 99999999999999")) && refused(mutate("\"timing\": 60", "\"timing\": \"60\"")), "timing outside half a step, fractional, huge or not a number is refused");
    const auto withVelocity = [&](const juce::var& value) {
        juce::var tree = juce::JSON::parse(text);
        tree.getDynamicObject()->getProperty("cells").getArray()->getReference(15).getDynamicObject()->setProperty("velocity", value);
        return juce::JSON::toString(tree);
    };
    require(refused(withVelocity(1.5)) && refused(withVelocity(-1.01)) && refused(withVelocity("1")) && refused(withVelocity(juce::var())), "a velocity change outside -1 to 1 or not a number is refused");
    require(groove::grooveFromText(withVelocity(1), name, loaded, error) && loaded.grid[15].velocityDelta == 1.0, "a whole-number velocity change is accepted");
    require(refused(mutate("\"timing\": 60", "\"timing\": null")) && refused(text.replace("\"cells\"", "\"cell\"")), "a missing field is refused");
    auto fewer = text; fewer = fewer.replaceFirstOccurrenceOf("\"cells\": [", "\"cells\": [0,");
    require(refused(fewer), "a cell that is not a cell is refused");
    juce::var parsed = juce::JSON::parse(text);
    auto* cells = parsed.getDynamicObject()->getProperty("cells").getArray();
    cells->removeLast();
    require(refused(juce::JSON::toString(parsed)), "fifteen cells are refused");
    cells->add(cells->getFirst()); cells->add(cells->getFirst());
    require(refused(juce::JSON::toString(parsed)), "seventeen cells are refused");
}
