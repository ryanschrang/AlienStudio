#include "ExternalSyncEngine.h"
#include "LinkTransport.h"
#include "MtcSync.h"
#include <array>
#include <cmath>
#include <cstdlib>
#include <iostream>
#include <limits>

static void require(bool ok, const char* message) {
    if (!ok) { std::cerr << message << '\n'; std::exit(1); }
}

static void linkTransportTests() {
    using namespace alien;
    LinkTransport link;
    // Alone in a new session: the project keeps its tempo instead of taking Link's default.
    auto s = link.step({128.0, false}, 0.0, {120.0, false}, 0, false);
    require(s.commitTempo && s.tempo == 128.0 && !s.commitPlaying && !s.playing, "Link alone keeps the project tempo");
    // A local Play is sent to the session, not overwritten by it.
    s = link.step({128.0, true}, 0.0, {128.0, false}, 1, false);
    require(s.commitPlaying && s.playing && !s.commitTempo, "local play is committed to Link");
    // A peer's stop and tempo are followed.
    s = link.step({128.0, true}, 0.0, {90.0, false}, 1, false);
    require(!s.commitPlaying && !s.commitTempo && !s.playing && s.tempo == 90.0, "peer stop and tempo are followed");
    // A tempo the user asks for is committed; an engine tempo restored from the document is not.
    s = link.step({128.0, false}, 0.0, {90.0, false}, 1, false);
    require(!s.commitTempo && s.tempo == 90.0, "a restored document tempo does not override the session");
    s = link.step({90.0, false}, 140.0, {90.0, false}, 1, false);
    require(s.commitTempo && s.tempo == 140.0, "a requested tempo is committed");
    s = link.step({140.0, false}, 500.0, {140.0, false}, 1, false);
    require(s.tempo == 300.0, "a requested tempo is kept in range");
    // While the engine holds playback (background rendering), its forced stop is not sent to the peers.
    link.step({300.0, false}, 0.0, {120.0, true}, 1, false);
    s = link.step({120.0, false}, 0.0, {120.0, true}, 1, true);
    require(!s.commitPlaying && !s.playing, "a held stop is not committed");
    s = link.step({120.0, false}, 0.0, {120.0, true}, 1, false);
    require(!s.commitPlaying && s.playing, "playback rejoins the session after the hold");
    // Joining a session with peers adopts it.
    link.reset();
    s = link.step({128.0, false}, 0.0, {100.0, true}, 2, false);
    require(!s.commitTempo && !s.commitPlaying && s.tempo == 100.0 && s.playing, "joining adopts the session");
}

static void linkSongSeekTests() {
    using alien::linkSongSeek;
    require(!linkSongSeek(8.0, 100.0, 4.0, 120.0, false), "Song in phase with Link is not moved");
    require(!linkSongSeek(8.0, 100.02, 4.0, 120.0, false), "10 ms of jitter does not move a playing Song");
    require(linkSongSeek(8.0, 100.02, 4.0, 120.0, true).has_value(), "starting aligns closely");
    const auto late = linkSongSeek(8.0, 101.0, 4.0, 120.0, false);
    require(late && std::abs(*late - 9.0) < 1.0e-9, "a drifted Song moves to the session's phase");
    const auto early = linkSongSeek(8.0, 103.0, 4.0, 120.0, false);
    require(early && std::abs(*early - 7.0) < 1.0e-9, "the nearest matching position is used, not the session's beat");
    const auto first = linkSongSeek(0.0, -1.0, 4.0, 120.0, true);
    require(first && std::abs(*first - 3.0) < 1.0e-9, "the Song is never moved before its start");
}

// The output is checked by the input: what MtcOutputScheduler sends, MtcSync must read back as the same position.
static void mtcOutputTests() {
    using namespace alien;
    MtcOutputScheduler out;
    MtcSync in;
    SyncCommand last{};
    int quarters = 0, fulls = 0, reads = 0;
    double at = 0.0, worst = 0.0, clockMs = 0.0;   // the receiver's arrival clock never goes back
    const auto send = [&](const std::uint8_t* bytes, std::size_t size) {
        if (size == 2) ++quarters; else ++fulls;
        in.process({bytes, size}, clockMs, 1, 1, [&](const SyncCommand& command) {
            last = command; ++reads;
            worst = std::max(worst, std::abs(command.position - at));
        });
    };
    const auto play = [&](double from, double seconds) {
        for (int i = 0; i < static_cast<int>(seconds * 48000.0); ++i) { at = from + i / 48000.0; clockMs += 1000.0 / 48000.0; out.process(at, send); }
    };
    play(3661.5, 1.0);   // 01:01:01:15
    require(fulls == 1 && quarters >= 112 && quarters <= 121, "playing sends one locate then 120 quarter frames a second");
    require(reads > 10 && worst <= 1.0 / 30.0 + 1.0e-3, "quarter frames read back within a frame");
    require((last.flags & timecodeRolling) != 0, "the receiver sees the timecode rolling");
    play(10.0, 0.5);
    require(fulls == 2, "a jump sends a new full-frame locate");
    require(std::abs(last.position - at) <= 1.0 / 30.0 + 1.0e-3, "timecode follows the jump");
    out.stop();
    play(10.5, 0.1);
    require(fulls == 3, "starting again locates first");
    // PARITY-19: a move while stopped is one Full Frame the receiver takes as a position that is not rolling.
    out.stop();
    at = 125.0; clockMs += 10.0;
    const int before = quarters;
    out.locate(at, send);
    require(fulls == 4 && quarters == before, "a stopped locate is one full frame and no quarter frames");
    require(std::abs(last.position - at) <= 1.0e-6 && last.flags == 0, "the receiver moves there without rolling");
}

static void mtcTests() {
    using namespace alien;
    MtcSync mtc;
    SyncCommand last{};
    int events = 0;
    const auto emit = [&](const SyncCommand& command) { last = command; ++events; };
    constexpr std::uint64_t source = 6, alternate = 7, generation = 42;
    const auto quarter = [&](int part, int value, double timestamp, std::uint64_t token) {
        const std::array bytes{std::uint8_t{0xf1}, static_cast<std::uint8_t>((part << 4) | value)};
        mtc.process(bytes, timestamp, token, generation, emit);
    };
    const auto cycle = [&](int hourAndRate, int minute, int second, int frame, bool reverse,
                           double start, std::uint64_t token) {
        const std::array fields{frame, second, minute, hourAndRate};
        for (int i = 0; i < 8; ++i) {
            const int part = reverse ? 7 - i : i;
            quarter(part, (fields[static_cast<std::size_t>(part / 2)] >> (4 * (part % 2))) & 15,
                    start + i * 10.0, token);
        }
    };
    const auto locate = [&](std::uint8_t hourAndRate, std::uint8_t minute, std::uint8_t second,
                            std::uint8_t frame, double timestamp, std::uint64_t token) {
        const std::array<std::uint8_t, 10> bytes{0xf0, 0x7f, 0x7f, 1, 1, hourAndRate, minute, second, frame, 0xf7};
        mtc.process(bytes, timestamp, token, generation, emit);
    };
    const auto near = [&](double seconds) { return std::abs(last.position - seconds) < 1.0e-8; };

    quarter(0, 10, 10, source);
    quarter(1, 0, 20, alternate);
    quarter(2, 2, 30, source);
    for (int part = 3; part < 8; ++part) quarter(part, 0, 30 + part, alternate);
    require(events == 0, "MTC never assembles a partial frame from another input");

    cycle(0, 0, 2, 10, false, 100, source);
    require(events == 1 && last.generation == generation && last.source == SyncSource::mtc
        && last.action == SyncAction::setTimecode && last.flags == timecodeRolling
        && last.timestamp == 170 && near(2.5), "24 fps forward quarter frames compensate by two frames");

    locate(32, 0, 4, 0, 180, alternate);
    mtc.poll(419, generation, emit);
    require(events == 1, "a competing source cannot locate during active chase or extend its timeout");
    mtc.poll(420, generation, emit);
    mtc.poll(430, generation, emit);
    require(events == 2 && last.action == SyncAction::stop, "MTC loss sends precisely one stop");

    locate(32, 0, 4, 5, 440, alternate);
    require(events == 3 && last.action == SyncAction::setTimecode && last.flags == 0
        && near(4.2), "25 fps Full Frame takes over the released input and locates stopped");
    mtc.poll(690, generation, emit);
    require(events == 3, "stopped timecode does not send another stop on timeout");

    locate(64, 1, 0, 1, 700, source);
    require(events == 3, "29.97 drop rejects nonexistent minute-boundary labels");
    locate(64, 1, 0, 2, 701, source);
    require(events == 4 && near(60.06), "29.97 drop maps the first valid label to elapsed seconds");
    locate(64, 10, 0, 0, 702, source);
    require(events == 5 && near(600.0 - 0.0006), "29.97 drop keeps labels on the tenth minute");
    locate(24, 0, 0, 0, 703, source);
    locate(128, 0, 0, 0, 704, source);
    locate(0, 0, 0, 24, 705, source);
    require(events == 5, "invalid high bits, hours and frames cannot move the transport");

    cycle(96, 0, 2, 10, true, 720, source);
    require(events == 6 && last.flags == 0 && near(2.0 + 8.0 / 30.0),
        "reverse 30 fps compensates backwards and locates without playback");
    cycle(96 + 23, 59, 59, 29, false, 800, source);
    require(events == 7 && last.flags == timecodeRolling && near(1.0 / 30.0), "MTC wraps across midnight");
    mtc.reset();
    mtc.poll(2000, generation, emit);
    require(events == 7, "switching sync sources clears MTC state");
}

int main() {
    linkTransportTests();
    linkSongSeekTests();
    mtcOutputTests();
    mtcTests();
    using namespace alien;
    ExternalSyncMailbox<4> mailbox;
    const auto generation = mailbox.advanceGeneration();
    SyncCommand first{generation, SyncSource::midiClock, SyncAction::start, 0.0, 120.0, 0, 1.0};
    SyncCommand second{generation, SyncSource::midiClock, SyncAction::setPosition, 3.5, 120.0, 0, 2.0};
    require(mailbox.publish(first), "mailbox accepts first command");
    require(mailbox.publish(second), "mailbox accepts second command");
    SyncCommand read{};
    require(mailbox.consume(read) && read.action == SyncAction::start, "mailbox preserves command order");
    require(mailbox.consume(read) && read.position == 3.5, "mailbox preserves payload");
    require(!mailbox.consume(read), "mailbox reports empty after draining");

    require(mailbox.publish(first), "mailbox accepts queued command before generation switch");
    const auto nextGeneration = mailbox.advanceGeneration();
    SyncCommand current{nextGeneration, SyncSource::osc, SyncAction::setTempo, 0.0, 96.0, 0, 3.0};
    require(mailbox.publish(current), "mailbox accepts command in current generation");
    require(mailbox.consume(read) && read.generation == nextGeneration && read.tempo == 96.0,
        "stale commands are discarded after source generation changes");
    require(!mailbox.consume(read), "stale command does not survive generation switch");

    require(mailbox.publish(current), "mailbox accepts command for overflow test");
    require(mailbox.publish(current), "mailbox accepts second command for overflow test");
    require(mailbox.publish(current), "mailbox accepts third command for overflow test");
    require(!mailbox.publish(current) && mailbox.overflowCount() == 1,
        "full mailbox refuses writes and counts overflow");
    while (mailbox.consume(read)) {}
    require(!mailbox.publish(SyncCommand{nextGeneration, SyncSource::internal, SyncAction::setTempo,
        0.0, std::numeric_limits<double>::quiet_NaN(), 0, 4.0}),
        "non-finite tempo is refused before entering mailbox");
    return 0;
}
