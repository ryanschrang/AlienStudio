// PARITY-43: SMPTE timecode math at every offered frame rate, including 29.97 drop-frame.
#include "Timecode.h"
#include "MarkerLock.h"
#include <cstdlib>
#include <iostream>
#include <string>

using namespace alien::timecode;

namespace {
void require(bool ok, const std::string& what) {
    if (!ok) { std::cerr << "FAILED: " << what << '\n'; std::exit(1); }
}

// A locked hit marker keeps its song time when the tempo changes around it.
void markerLock() {
    namespace tl = alien::timeline;
    namespace lock = alien::marker_lock;
    tl::Timeline song; song.lengthBars = 8; song.tempo = 120.0;
    const auto hit = song.addMarker(3840, "cut"), free = song.addMarker(3840, "verse");   // 2.0 s at 120
    require(lock::set(song, hit, true, 120.0), "a marker locks");
    require(!lock::set(song, hit, true, 120.0), "locking twice changes nothing");
    const auto at = [&](std::uint32_t id) { return *song.findMarker(id); };

    auto held = lock::hold(song, 120.0);
    lock::restore(song, held, 90.0);
    require(at(hit).tick == 2880 && at(free).tick == 3840, "only the locked marker moves to stay at 2 s");
    require(song.markers.front().id == hit, "markers stay sorted by tick");

    // A hundred tempo edits and back again: no drift from rounding ticks.
    double bpm = 90.0;
    for (int i = 0; i < 100; ++i) {
        const double next = 60.0 + (i * 37) % 160 + 0.37;
        auto h = lock::hold(song, bpm); lock::restore(song, h, next); bpm = next;
    }
    auto back = lock::hold(song, bpm); lock::restore(song, back, 120.0);
    require(at(hit).tick == 3840 && at(hit).lockSeconds == 2.0, "rounding never accumulates");

    // A tempo change before the marker moves it in ticks, not in seconds.
    held = lock::hold(song, 120.0);
    song.tempoChanges.push_back({1920, 60.0});
    lock::restore(song, held, 120.0);
    require(at(hit).tick == 1920 + 960, "1 s at 120, then 1 s at 60");

    // A marker moved by hand (or by a section move) takes its new time.
    song.tempoChanges.clear();
    song.moveMarker(hit, 7680);
    held = lock::hold(song, 120.0);
    lock::restore(song, held, 240.0);
    require(at(hit).tick == 15360 && at(hit).lockSeconds == 4.0, "the lock follows a moved marker");

    // Faster than the song is long: the song grows to keep the hit.
    require(song.length() >= at(hit).tick, "the song is long enough for its locked markers");
    held = lock::hold(song, 240.0);
    lock::restore(song, held, 960.0);
    require(at(hit).tick == 61440 && song.lengthBars >= 16, "the song grows past its old end");

    require(lock::set(song, hit, false, 960.0) && at(hit).lockSeconds < 0, "a marker unlocks");
}
}

int main() {
    require(rates.size() == 7, "seven frame rates are offered");
    require(label(0, Rate::fps25) == "00:00:00:00", "frame zero");
    require(label(25 * 3661 + 7, Rate::fps25) == "01:01:01:07", "hours, minutes, seconds and frames");
    require(label(-26, Rate::fps25) == "-00:00:01:01", "a time before zero is signed");

    // Whole and pulled-down rates: the frame on screen at a song time.
    require(frameAt(1.0, Rate::fps24) == 24, "24 fps counts 24 frames a second");
    require(frameAt(1001.0, Rate::fps23976) == 24000, "23.976 is exactly 24000 frames in 1001 seconds");
    require(frameAt(1001.0, Rate::fps2997) == 30000, "29.97 is exactly 30000 frames in 1001 seconds");
    require(frameAt(0.999999999, Rate::fps30) == 30, "floating noise just under a boundary does not lose a frame");
    require(frameAt(0.99, Rate::fps30) == 29, "a time inside a frame stays in it");
    for (const auto rate : {Rate::fps23976, Rate::fps24, Rate::fps25, Rate::fps2997, Rate::fps2997Drop, Rate::fps30, Rate::fps60})
        for (std::int64_t f = 0; f < 200000; f += 997)
            require(frameAt(secondsAt(f, rate), rate) == f, "a frame's own start time maps back to it");

    // Drop-frame skips labels ;00 and ;01 at each minute, except every tenth minute.
    require(label(1799, Rate::fps2997Drop) == "00:00:59;29", "last label of the first minute");
    require(label(1800, Rate::fps2997Drop) == "00:01:00;02", "labels 00 and 01 are skipped");
    require(label(17981, Rate::fps2997Drop) == "00:09:59;29", "last label before the tenth minute");
    require(label(17982, Rate::fps2997Drop) == "00:10:00;00", "the tenth minute drops nothing");
    require(label(107892, Rate::fps2997Drop) == "01:00:00;00", "drop-frame matches the clock at an hour");
    require(label(1800, Rate::fps2997) == "00:01:00:00", "non-drop keeps counting");

    // Parsing is the inverse, and refuses what does not exist.
    for (const auto rate : {Rate::fps25, Rate::fps2997Drop, Rate::fps60})
        for (std::int64_t f = 0; f < 500000; f += 1237) {
            const auto parsed = parse(label(f, rate), rate);
            require(parsed && *parsed == f, "parse reads back every label");
        }
    require(!parse("00:01:00;00", Rate::fps2997Drop), "a dropped label is refused");
    require(parse("00:10:00;00", Rate::fps2997Drop).has_value(), "the tenth minute's label exists");
    require(!parse("00:00:00:25", Rate::fps25), "a frame number past the rate is refused");
    require(!parse("00:60:00:00", Rate::fps25), "sixty minutes is refused");
    require(!parse("1:2:3", Rate::fps25) && !parse("", Rate::fps25) && !parse("aa:00:00:00", Rate::fps25), "malformed text is refused");
    require(parse("00:00:02:00", Rate::fps2997Drop) == 60, "either separator is accepted when typing");

    require(rateNamed("29.97df") == Rate::fps2997Drop && rateNamed("23.976") == Rate::fps23976 && !rateNamed("48"), "rates have stable names");
    for (const auto rate : {Rate::fps23976, Rate::fps2997Drop, Rate::fps60}) require(rateNamed(info(rate).id) == rate, "a rate's name reads back");

    markerLock();
    std::cout << "PASS: timecode\n";
    return 0;
}
