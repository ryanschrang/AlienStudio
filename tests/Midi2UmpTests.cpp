#include "Midi2Ump.h"
#include "Midi2Sysex7.h"
#include "MidiInputEngine.h"
#include <array>
#include <cstdlib>
#include <iostream>
#include <vector>

static void require(bool ok, const char* message) {
    if (!ok) { std::cerr << message << '\n'; std::exit(1); }
}

static void wordCountTests() {
    using namespace alien::midi2;
    require(wordCount(0x0) == 1 && wordCount(0x2) == 1 && wordCount(0x4) == 2 && wordCount(0x5) == 4,
        "UMP message-type word counts match the UMP Format table");
    require(wordCount(0xb) == 3 && wordCount(0xf) == 4, "reserved multi-word types keep stated sizes");
}

static void midi1ParseRouteTests() {
    using namespace alien::midi2;
    Packet packet{};
    const std::uint32_t noteOn = midi1Word(1, 0x92, 60, 100);
    require(parse(&noteOn, 1, packet) && packet.kind == Kind::midi1ChannelVoice
        && packet.group == 1 && packet.status == 0x92 && packet.index == 60 && packet.detail == 100,
        "MIDI 1.0 channel-voice UMP parses status/data");
    const auto m = toMidi1(packet);
    require(m.valid && m.status == 0x92 && m.data1 == 60 && m.data2 == 100,
        "MIDI 1.0 UMP round-trips to a MIDI 1.0 triple");
}

static void midi2NoteAndPressureTests() {
    using namespace alien::midi2;
    Packet packet{};
    const std::array<std::uint32_t, 2> noteOn{
        midi2Word0(0, 0x9, 2, 64, 0),
        (std::uint32_t{0x8000} << 16) // velocity mid-scale → ~64
    };
    require(parse(noteOn.data(), noteOn.size(), packet) && packet.kind == Kind::midi2ChannelVoice
        && packet.opcode == 0x9 && packet.channel == 2 && packet.index == 64 && packet.value16 == 0x8000,
        "MIDI 2.0 note-on UMP parses opcode, channel, note, velocity");
    auto m = toMidi1(packet);
    require(m.valid && m.status == 0x92 && m.data1 == 64 && m.data2 == scale16To7(0x8000),
        "MIDI 2.0 note-on downscales velocity to 7-bit");

    const std::array<std::uint32_t, 2> poly{
        midi2Word0(3, 0xa, 0, 60, 0),
        0xffffffffu
    };
    require(parse(poly.data(), poly.size(), packet) && packet.opcode == 0xa,
        "MIDI 2.0 poly pressure parses");
    m = toMidi1(packet);
    require(m.valid && m.status == 0xa0 && m.data1 == 60 && m.data2 == 127,
        "MIDI 2.0 poly pressure downscales to 0xA0 aftertouch");
}

static void midi2ProgramBankOrderTests() {
    using namespace alien::midi2;
    // Bank-valid flag in detail bit0; word 1 (UMP spec): program | reserved | bankMSB | bankLSB
    const std::array<std::uint32_t, 2> pc{
        midi2Word0(0, 0xc, 4, 0, 0x01),
        (std::uint32_t{17} << 24) | (std::uint32_t{2} << 8) | 3
    };
    Packet packet{};
    require(parse(pc.data(), pc.size(), packet), "MIDI 2.0 program change parses");
    std::array<std::array<int, 3>, 8> out{};
    std::size_t n = 0;
    routeMidi1(packet, [&](int status, int a, int b) noexcept {
        if (n < out.size()) out[n++] = {status, a, b};
    });
    require(n == 3 && out[0][0] == 0xb4 && out[0][1] == 0 && out[0][2] == 2
        && out[1][0] == 0xb4 && out[1][1] == 32 && out[1][2] == 3
        && out[2][0] == 0xc4 && out[2][1] == 17 && out[2][2] == 0,
        "bank-valid program change emits CC0, CC32, then program change in order");
}

static void midi2PitchBendAndCcTests() {
    using namespace alien::midi2;
    Packet packet{};
    const std::array<std::uint32_t, 2> bend{
        midi2Word0(0, 0xe, 1, 0, 0),
        0x80000000u // centre
    };
    require(parse(bend.data(), bend.size(), packet), "MIDI 2.0 pitch bend parses");
    auto m = toMidi1(packet);
    require(m.valid && m.status == 0xe1 && m.data1 == 0 && m.data2 == 0x40,
        "MIDI 2.0 centre pitch bend maps to MIDI 1.0 0x2000");

    const std::array<std::uint32_t, 2> cc{
        midi2Word0(0, 0xb, 0, 7, 0),
        0xfffffffeu
    };
    require(parse(cc.data(), cc.size(), packet) && toMidi1(packet).valid
        && toMidi1(packet).status == 0xb0 && toMidi1(packet).data1 == 7 && toMidi1(packet).data2 == 127,
        "MIDI 2.0 CC7 downscales to MIDI 1.0");
}

static void streamRouteAndPipeTests() {
    using namespace alien::midi2;
    const std::array<std::uint32_t, 4> stream{
        midi1Word(0, 0x90, 60, 100),
        midi2Word0(0, 0x9, 0, 64, 0),
        (std::uint32_t{0xffff} << 16),
        systemWord(0, 0xf8)
    };
    std::size_t packets = 0;
    std::array<std::array<int, 3>, 8> midi{};
    std::size_t midiCount = 0;
    const auto seen = route(stream.data(), stream.size(),
        [&](const Packet&) noexcept { ++packets; },
        [&](int status, int a, int b) noexcept {
            if (midiCount < midi.size()) midi[midiCount++] = {status, a, b};
        });
    require(seen == 3 && packets == 3, "stream route consumes three complete packets");
    require(midiCount == 3 && midi[0][0] == 0x90 && midi[1][0] == 0x90 && midi[1][1] == 64
        && midi[1][2] == 127 && midi[2][0] == 0xf8,
        "stream route emits MIDI 1.0 note-on then clock");

    // Feed downscaled MIDI 2.0 note + poly pressure into the existing live pipe.
    alien::MidiInputPipe pipe;
    const auto token = pipe.beginSession();
    require(pipe.push(token, midi[1][0], midi[1][1], midi[1][2]), "pipe accepts downscaled MIDI 2.0 note-on");
    Packet poly{};
    const std::array<std::uint32_t, 2> polyWords{midi2Word0(0, 0xa, 0, 64, 0), 0x80000000u};
    require(parse(polyWords.data(), polyWords.size(), poly), "poly packet for pipe");
    int voiceStatus = -1, voiceA = -1, voiceB = -1;
    std::array<int, 3> note{-1, -1, -1};
    routeMidi1(poly, [&](int status, int a, int b) noexcept {
        require(pipe.push(token, status, a, b), "pipe accepts downscaled poly pressure");
    });
    pipe.processRoutedWithToken(
        [&](int n, float, int ch, std::uint8_t) noexcept { note = {n, 1, ch}; },
        [](int, int, int, std::uint8_t, alien::MidiInputPipe::Token) noexcept {},
        [](int, int, bool) noexcept { return false; },
        [&](int status, int a, int b, std::uint8_t) noexcept { voiceStatus = status; voiceA = a; voiceB = b; });
    require(note[0] == 64 && voiceStatus == 0xa0 && voiceA == 64 && voiceB == scale32To7(0x80000000u),
        "UMP→MIDI1 route reaches note gates and channel-voice (poly pressure) path");
}

static void zeroVelocityNoteOnTests() {
    using namespace alien::midi2;
    Packet packet{};
    const std::array<std::uint32_t, 2> quiet{
        midi2Word0(0, 0x9, 3, 61, 0),
        0u // MIDI 2.0 note-on velocity 0
    };
    require(parse(quiet.data(), quiet.size(), packet), "zero-velocity MIDI 2.0 note-on parses");
    const auto m = toMidi1(packet);
    require(m.valid && m.status == 0x93 && m.data1 == 61 && m.data2 == 1,
        "MIDI 2.0 note-on velocity 0 downscales to MIDI 1.0 velocity 1 (not note-off)");
}

static void invalidPacketSkipsTests() {
    using namespace alien::midi2;
    // MIDI 1.0 channel-voice mt with invalid status 0x70, then a valid note-on.
    const std::array<std::uint32_t, 2> stream{
        midi1Word(0, 0x70, 0, 0),
        midi1Word(0, 0x90, 60, 100)
    };
    Packet rejected{};
    require(!parse(stream.data(), 1, rejected), "invalid MIDI 1.0 status is rejected by parse");
    std::size_t packets = 0;
    std::array<int, 3> midi{-1, -1, -1};
    const auto seen = route(stream.data(), stream.size(),
        [&](const Packet&) noexcept { ++packets; },
        [&](int status, int a, int b) noexcept { midi = {status, a, b}; });
    require(seen == 1 && packets == 1 && midi[0] == 0x90 && midi[1] == 60 && midi[2] == 100,
        "route skips a complete invalid packet and still delivers the next valid one");
}

static void refusalTests() {
    using namespace alien::midi2;
    Packet packet{};
    require(!parse(nullptr, 1, packet), "null buffer refused");
    const std::uint32_t midi2 = midi2Word0(0, 0x9, 0, 60, 0);
    require(!parse(&midi2, 1, packet), "short MIDI 2.0 packet refused");
    const std::array<std::uint32_t, 2> perNote{
        midi2Word0(0, 0x0, 0, 60, 0), // registered per-note controller — not in this slice
        0x12345678u
    };
    require(parse(perNote.data(), perNote.size(), packet) && !toMidi1(packet).valid,
        "per-note controllers parse but do not downscale in this slice");
}

// MIDI-10: SysEx over UMP (7-bit). The program change above is checked against the spec layout (program in bits 31-24).
static void programLayoutTests() {
    using namespace alien::midi2;
    const std::array<std::uint32_t, 2> pc{midi2Word0(0, 0xc, 1, 0, 0x00), std::uint32_t{0x7f} << 24 | std::uint32_t{0x00ff0000}};
    Packet packet{};
    require(parse(pc.data(), pc.size(), packet), "program change parses");
    const auto m = toMidi1(packet);
    require(m.valid && m.status == 0xc1 && m.data1 == 0x7f, "the program is the top byte of the second word; the reserved byte is ignored");
    int calls = 0;
    routeMidi1(packet, [&](int, int, int) noexcept { ++calls; });
    require(calls == 1, "no bank change without the bank-valid flag");
}

static void sysex7Tests() {
    using namespace alien::midi2;
    auto roundTrip = [](std::uint8_t group, const std::vector<std::uint8_t>& message, std::size_t expectedPackets) {
        std::vector<std::array<std::uint32_t, 2>> packets;
        require(encodeSysex7(group, message.data(), message.size(), [&](std::uint32_t a, std::uint32_t b) { packets.push_back({a, b}); }), "encodes");
        require(packets.size() == expectedPackets, "the right number of packets");
        Sysex7Assembler<> assembler;
        std::vector<std::vector<std::uint8_t>> got; std::vector<int> groups;
        for (const auto& p : packets)
            require(assembler.feed(p[0], p[1], [&](std::uint8_t g, const std::uint8_t* d, std::size_t n) { groups.push_back(g); got.emplace_back(d, d + n); }), "feeds");
        require(got.size() == 1 && got[0] == message && groups[0] == group, "the message comes back whole, on its group");
        return packets;
    };
    const auto one = roundTrip(3, {0x7e, 0x7f, 0x09}, 1);
    require(((one[0][0] >> 20) & 0xf) == sysex7::complete && ((one[0][0] >> 16) & 0xf) == 3 && one[0][0] >> 28 == 3 && ((one[0][0] >> 24) & 0xf) == 3,
            "a short message is one complete packet with its count");
    roundTrip(0, {1, 2, 3, 4, 5, 6}, 1);                       // exactly six: still one packet
    const auto two = roundTrip(0, {1, 2, 3, 4, 5, 6, 7}, 2);   // seven: start(6) + end(1)
    require(((two[0][0] >> 20) & 0xf) == sysex7::start && ((two[1][0] >> 20) & 0xf) == sysex7::end && ((two[1][0] >> 16) & 0xf) == 1, "start then end");
    std::vector<std::uint8_t> long20;
    for (int i = 0; i < 20; ++i) long20.push_back(static_cast<std::uint8_t>(i));
    const auto four = roundTrip(15, long20, 4);                // 6 + 6 + 6 + 2
    require(((four[1][0] >> 20) & 0xf) == sysex7::continuation && ((four[2][0] >> 20) & 0xf) == sysex7::continuation, "continue packets in the middle");
    roundTrip(1, {}, 1);                                       // an empty message is one complete packet
    std::uint8_t bad[] = {0x10, 0x80};
    int emitted = 0;
    require(!encodeSysex7(0, bad, 2, [&](std::uint32_t, std::uint32_t) { ++emitted; }) && emitted == 0, "a byte with its top bit set is refused, with nothing emitted");

    {   // two groups interleave without mixing
        Sysex7Assembler<> assembler;
        std::vector<std::vector<std::uint8_t>> got;
        auto on = [&](std::uint8_t, const std::uint8_t* d, std::size_t n) { got.emplace_back(d, d + n); };
        assembler.feed(sysex7Word0(0, sysex7::start, 2, 1, 2), 0, on);
        assembler.feed(sysex7Word0(1, sysex7::complete, 1, 9, 0), 0, on);
        assembler.feed(sysex7Word0(0, sysex7::end, 1, 3, 0), 0, on);
        require(got.size() == 2 && got[0] == std::vector<std::uint8_t>{9} && got[1] == std::vector<std::uint8_t>{1, 2, 3}, "messages on different groups interleave");
    }
    {   // damaged streams are counted and never produce a message
        Sysex7Assembler<8> assembler;
        int messages = 0;
        auto on = [&](std::uint8_t, const std::uint8_t*, std::size_t) { ++messages; };
        assembler.feed(sysex7Word0(0, sysex7::end, 1, 5, 0), 0, on);
        assembler.feed(sysex7Word0(0, sysex7::continuation, 1, 5, 0), 0, on);
        require(messages == 0 && assembler.sequenceErrors == 2, "an end or continue with no start is dropped");
        assembler.feed(sysex7Word0(2, sysex7::start, 2, 1, 1), 0, on);
        assembler.feed(sysex7Word0(2, sysex7::start, 2, 2, 2), 0, on);
        assembler.feed(sysex7Word0(2, sysex7::end, 1, 3, 0), 0, on);
        require(messages == 1 && assembler.sequenceErrors == 3, "a second start restarts the message");
        assembler.feed(sysex7Word0(4, sysex7::start, 6, 1, 1), sysex7Word1(1, 1, 1, 1), on);
        assembler.feed(sysex7Word0(4, sysex7::end, 6, 1, 1), sysex7Word1(1, 1, 1, 1), on);
        require(messages == 1 && assembler.overflows == 1, "a message longer than the capacity is dropped whole");
        assembler.feed(sysex7Word0(4, sysex7::complete, 1, 7, 0), 0, on);
        require(messages == 2, "the group takes its next message after an overflow");
        require(!assembler.feed(0x20000000u, 0, on) && !assembler.feed(sysex7Word0(0, sysex7::complete, 7, 1, 1), 0, on),
                "other packet types and a count over six are ignored");
    }
    std::cout << "PASS: SysEx over UMP\n";
}

static void registeredControllerTests() {
    using namespace alien::midi2;
    for (const bool registered : {true, false}) {
        const std::array<std::uint32_t, 2> words{midi2Word0(0, registered ? 0x2 : 0x3, 3, 1, 2), 0x80000000u};
        Packet packet{};
        require(parse(words.data(), 2, packet), "a registered or assignable controller parses");
        std::vector<std::array<int, 3>> out;
        routeMidi1(packet, [&](int s, int a, int b) noexcept { out.push_back({s, a, b}); });
        require(out == std::vector<std::array<int, 3>>{{0xb3, registered ? 101 : 99, 1}, {0xb3, registered ? 100 : 98, 2},
                                                       {0xb3, 6, 64}, {0xb3, 38, 0}}, "it becomes the RPN or NRPN sequence");
    }
    const std::array<std::uint32_t, 2> perNote{midi2Word0(0, 0x6, 0, 60, 0), 0x90000000u};
    Packet packet{};
    require(parse(perNote.data(), 2, packet), "per-note pitch bend parses");
    routeMidi1(packet, [](int, int, int) noexcept { require(false, "per-note pitch bend has no MIDI 1.0 form"); });
}

int main() {
    wordCountTests();
    midi1ParseRouteTests();
    midi2NoteAndPressureTests();
    midi2ProgramBankOrderTests();
    midi2PitchBendAndCcTests();
    streamRouteAndPipeTests();
    zeroVelocityNoteOnTests();
    invalidPacketSkipsTests();
    refusalTests();
    programLayoutTests();
    sysex7Tests();
    registeredControllerTests();
    std::cout << "Midi2UmpTests passed\n";
    return 0;
}
