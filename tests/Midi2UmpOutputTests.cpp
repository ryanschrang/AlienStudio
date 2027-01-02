#include "Midi2UmpOutput.h"
#include <atomic>
#include <cstdlib>
#include <iostream>
#include <new>
#include <string>
#include <vector>

static std::atomic<std::size_t> allocations{};
void* operator new(std::size_t n) {
    allocations.fetch_add(1, std::memory_order_relaxed);
    if (auto* p = std::malloc(n ? n : 1)) return p;
    throw std::bad_alloc{};
}
void operator delete(void* p) noexcept { std::free(p); }
void operator delete(void* p, std::size_t) noexcept { std::free(p); }

static void require(bool ok, const char* message) {
    if (!ok) { std::cerr << message << '\n'; std::exit(1); }
}

using namespace alien::midi2;

// What the existing UMP input makes of one packet: the MIDI 1.0 triple it routes.
static bool decode(const UmpPacketOut& packet, int& status, int& a, int& b) {
    Packet parsed{};
    if (!packet || !parse(packet.words.data(), packet.count, parsed) || parsed.wordCount != packet.count) return false;
    int emitted = 0;
    routeMidi1(parsed, [&](int s, int x, int y) noexcept { status = s; a = x; b = y; ++emitted; });
    return emitted == 1;
}

static void scalingTests() {
    require(scaleUp(0, 7, 16) == 0 && scaleUp(64, 7, 16) == (64u << 9) && scaleUp(127, 7, 16) == 0xffffu, "7 to 16 bits keeps zero, centre and top");
    require(scaleUp(0, 7, 32) == 0 && scaleUp(64, 7, 32) == 0x80000000u && scaleUp(127, 7, 32) == 0xffffffffu, "7 to 32 bits keeps zero, centre and top");
    require(scaleUp(0x2000, 14, 32) == 0x80000000u && scaleUp(0x3fff, 14, 32) == 0xffffffffu && scaleUp(0, 14, 32) == 0, "pitch bend centre stays the centre");
    for (std::uint32_t v = 0; v < 128; ++v)
        require((scaleUp(v, 7, 32) >> 25) == v && (scaleUp(v, 7, 16) >> 9) == v, "the top bits of a scaled value are the value");
    for (std::uint32_t v = 0; v < 128; ++v)
        require(v == 0 || scaleUp(v, 7, 32) > scaleUp(v - 1, 7, 32), "scaling is strictly increasing");
}

static void midi1ModeTests() {
    // Every channel-voice status and a spread of data bytes survive encode, parse and route unchanged.
    const int data[] = {0, 1, 63, 64, 65, 100, 126, 127};
    for (int status = 0x80; status <= 0xef; ++status)
        for (int a = 0; a < 128; ++a)
            for (int b : data) {
                const auto packet = encode(status, a, b, 3);
                int s = -1, x = -1, y = -1;
                require(packet.count == 1 && groupOf(packet.words[0]) == 3 && decode(packet, s, x, y), "a MIDI 1.0 packet decodes");
                const bool oneData = (status & 0xf0) == 0xc0 || (status & 0xf0) == 0xd0;
                require(s == status && x == a && y == (oneData ? 0 : b), "a MIDI 1.0 message comes back unchanged");
            }
}

static void midi2ModeTests() {
    const auto roundTrip = [](int status, int a, int b, int& s, int& x, int& y) {
        const auto packet = encode(status, a, b, 0, UmpMode::midi2);
        return packet.count == 2 && messageTypeOf(packet.words[0]) == mtMidi2ChannelVoice && decode(packet, s, x, y);
    };
    int s = 0, x = 0, y = 0;
    for (int channel = 0; channel < 16; ++channel)
        for (int a = 0; a < 128; ++a) {
            for (int b = 0; b < 128; ++b) {
                // Controllers and pressure are exact.
                require(roundTrip(0xb0 | channel, a, b, s, x, y) && s == (0xb0 | channel) && x == a && y == b, "control change round-trips as MIDI 2.0");
                require(roundTrip(0xa0 | channel, a, b, s, x, y) && s == (0xa0 | channel) && x == a && y == b, "polyphonic pressure round-trips as MIDI 2.0");
                // Velocity: a note-on at 0 is a note-off; the rest come back to within one (the input rounds 16 bits to 7).
                require(roundTrip(0x80 | channel, a, b, s, x, y) && s == (0x80 | channel) && x == a && std::abs(y - b) <= 1 && (b <= 64 || b == 127 ? y == b : true), "note-off velocity scales");
                if (b == 0) require(roundTrip(0x90 | channel, a, 0, s, x, y) && s == (0x80 | channel) && x == a, "note-on with velocity 0 is a note-off");
                else require(roundTrip(0x90 | channel, a, b, s, x, y) && s == (0x90 | channel) && x == a && std::abs(y - b) <= 1 && y >= 1, "note-on velocity scales");
            }
            require(roundTrip(0xd0 | channel, a, 0, s, x, y) && s == (0xd0 | channel) && x == a, "channel pressure round-trips as MIDI 2.0");
        }
    for (int lsb : {0, 1, 63, 64, 127})
        for (int msb = 0; msb < 128; ++msb)
            require(roundTrip(0xe3, lsb, msb, s, x, y) && s == 0xe3 && x == lsb && y == msb, "pitch bend round-trips as MIDI 2.0");
    require(roundTrip(0xe0, 0, 64, s, x, y) && encode(0xe0, 0, 64, 0, UmpMode::midi2).words[1] == 0x80000000u, "pitch bend centre is 0x80000000");
    // Program change stays a MIDI 1.0 packet in this slice.
    const auto program = encode(0xc2, 9, 0, 0, UmpMode::midi2);
    require(program.count == 1 && messageTypeOf(program.words[0]) == mtMidi1ChannelVoice && decode(program, s, x, y) && s == 0xc2 && x == 9, "program change stays a one-word packet");
}

static void systemAndRefusalTests() {
    for (int status : {0xf8, 0xfa, 0xfb, 0xfc, 0xfe, 0xff}) {
        const auto packet = encode(status, 0, 0, 5);
        Packet parsed{};
        require(packet.count == 1 && groupOf(packet.words[0]) == 5 && parse(packet.words.data(), 1, parsed) && parsed.kind == Kind::system && parsed.status == status, "real-time messages encode as system packets");
        require(encode(status, 0, 0, 0, UmpMode::midi2).count == 1, "and are the same in MIDI 2.0 mode");
    }
    for (int status : {0xf0, 0xf1, 0xf2, 0xf3, 0xf6, 0xf7, 0xf9, 0xfd})
        require(!encode(status, 0, 0), "SysEx, common and undefined system messages are not encoded in this slice");
    require(!encode(0x7f, 0, 0) && !encode(-1, 0, 0) && !encode(0x100, 0, 0) && !encode(0, 0, 0), "a data byte or out-of-range value as a status is refused");
    require(!encode(0x90, -1, 0) && !encode(0x90, 128, 0) && !encode(0x90, 60, -1) && !encode(0x90, 60, 128), "a data byte above 127 or below 0 is refused");
    require(!encode(0x90, 60, 128, 0, UmpMode::midi2) && !encode(0xe0, 0, 200, 0, UmpMode::midi2), "the same in MIDI 2.0 mode");
    require(encode(0x90, 60, 100, 15).words[0] >> 24 == ((mtMidi1ChannelVoice << 4) | 15), "the group goes in the first word");
}

static void backendTests() {
    FixtureUmpOutputBackend backend;
    backend.setEndpoints({{"a", "Synth A", true}, {"b", "Plain B", false}});
    require(backend.probe() == Availability::ready && backend.available().size() == 2, "the fixture lists its endpoints");
    require(!backend.open("missing") && backend.lastRefuse() == Availability::noEndpoint, "an unknown endpoint is refused");
    require(!backend.open("b") && backend.lastRefuse() == Availability::refused, "an endpoint without UMP is refused");
    auto connection = backend.open("a");
    require(connection && backend.lastRefuse() == Availability::ready, "a listed endpoint opens");
    const auto on = encode(0x90, 60, 100, 0, UmpMode::midi2), off = encode(0x80, 60, 0);
    require(connection->send(on.words.data(), on.count) && connection->send(off.words.data(), off.count), "whole packets are sent");
    require(backend.sentWords().size() == 3 && backend.sentWords()[0] == on.words[0] && backend.sentWords()[1] == on.words[1] && backend.sentWords()[2] == off.words[0], "the words arrive in order");
    const std::array<std::uint32_t, 2> two{on.words[0], on.words[1]};
    require(!connection->send(two.data(), 1) && !connection->send(nullptr, 1) && !connection->send(two.data(), 0), "a truncated packet, no words or a null pointer is refused");
    const std::array<std::uint32_t, 3> mixed{off.words[0], two[0], two[1]};
    require(connection->send(mixed.data(), 3) && backend.sentWords().size() == 6, "several packets in one send are accepted");
    const std::array<std::uint32_t, 2> reservedType{0x60000000u, 0};
    require(!connection->send(reservedType.data(), 1) && backend.sentWords().size() == 6, "a reserved message type is refused and nothing is kept");
    connection->close();
    require(!connection->send(off.words.data(), 1) && backend.sentWords().size() == 6, "nothing is sent after close");
}

static void windowsBackendTests() {
    WindowsUmpOutputBackend backend;
    for (const auto reason : {Availability::osNotSupported, Availability::serviceUnavailable, Availability::sdkRuntimeUnavailable, Availability::noEndpoint}) {
        backend.setProbeOverride(reason);
        require(backend.probe() == reason && backend.available().empty(), "a forced probe result is reported and lists nothing");
        require(!backend.open("any") && backend.lastRefuse() == reason, "open is refused with that reason");
    }
    backend.setProbeOverride(Availability::ready);
    require(!backend.open("any") && backend.lastRefuse() == Availability::sdkRuntimeUnavailable, "even a ready probe refuses open until the App SDK is linked");
    backend.clearProbeOverride();
    WindowsUmpOutputBackend real;
    const auto availability = real.probe();
    require(availability != Availability::refused && !real.open("any") && real.lastRefuse() != Availability::ready, "the real probe never opens an endpoint in this build");
    require(std::string(availabilityMessageOut(Availability::sdkRuntimeUnavailable)).size() > 0, "the refusal has a message");
}

static void bridgeOutputTests() {
    StubWindowsMidiServicesSdk sdk;
    sdk.setEndpoints({{"a", "A", true}, {"in", "Input only", true, true, false}});
    WindowsUmpOutputBackend backend;
    backend.setSdk(&sdk);
    require(backend.probe() == Availability::ready && backend.available().size() == 1, "only endpoints that can send are listed");
    require(!backend.open("in") && backend.lastRefuse() == Availability::noEndpoint, "an input-only endpoint is refused");
    auto connection = backend.open("a");
    const std::uint8_t note[3] = {0x90, 60, 100};
    require(connection && sendMidi1Bytes(*connection, note, 3, UmpMode::midi2) && sdk.sent().size() == 2,
            "output goes through the bridge as MIDI 2.0 packets");
}

static void pipeRoundTripTests() {
    require(isUmpOutputId("ump:endpoint-a") && !isUmpOutputId("endpoint-a") && !isUmpOutputId("ump:"),
        "UMP output ids use the ump: prefix");
    require(makeUmpOutputId("a") == "ump:a" && stripUmpOutputId("ump:a") == "a", "prefix helpers round-trip");

    FixtureUmpOutputBackend backend;
    backend.setEndpoints({{"synth", "Fixture synth", true}, {"plain", "No UMP", false}});
    require(!backend.open("plain") && backend.lastRefuse() == Availability::refused, "non-UMP endpoints are refused");
    auto connection = backend.open("synth");
    require(connection && backend.lastRefuse() == Availability::ready, "UMP-capable fixture opens");

    alien::MidiOutputPipe pipe;
    pipe.setEnabled(true);
    pipe.beginBlock(48000.0, 1000.0);
    const auto before = allocations.load(std::memory_order_relaxed);
    require(pipe.push(0x90, 60, 100, 0), "pipe accepts note-on");
    require(pipe.push(0x80, 60, 0, 24), "pipe accepts note-off");
    require(pipe.pushRealtime(0xf8, 48), "pipe accepts clock");
    require(allocations.load(std::memory_order_relaxed) == before, "pipe push does not allocate");
    pipe.endBlock();

    require(drainPipeToUmp(pipe, *connection, UmpMode::midi2) == 3, "three encodable events drain to UMP");
    require(backend.sentWords().size() == 5, "MIDI 2.0 note-on/off are two words each plus one clock word");

    // Decode the first packet back through the existing input path.
    Packet parsed{};
    require(parse(backend.sentWords().data(), 2, parsed)
            && (parsed.kind == Kind::midi2ChannelVoice || parsed.kind == Kind::midi1ChannelVoice),
        "first packet is channel voice");
    int status = -1, a = -1, b = -1, emitted = 0;
    routeMidi1(parsed, [&](int s, int x, int y) noexcept { status = s; a = x; b = y; ++emitted; });
    require(emitted == 1 && status == 0x90 && a == 60 && std::abs(b - 100) <= 1, "note-on round-trips through UMP encode");

    // Stack-only encode path: a connection that keeps no heap copy.
    struct CountingConnection final : UmpOutputConnection {
        bool send(const std::uint32_t* words, std::size_t count) override {
            if (!wholePackets(words, count)) return false;
            total += count;
            return true;
        }
        void close() override {}
        std::size_t total{};
    } counter;
    alien::MidiOutputPipe again;
    again.setEnabled(true);
    again.beginBlock(48000.0, 2000.0);
    require(again.push(0xb0, 7, 64) && again.push(0xe0, 0, 64), "controller and pitch bend queue");
    again.endBlock();
    const auto beforeDrain = allocations.load(std::memory_order_relaxed);
    require(drainPipeToUmp(again, counter, UmpMode::midi2) == 2, "two more events drain without a heap sink");
    require(allocations.load(std::memory_order_relaxed) == beforeDrain, "drainPipeToUmp does not allocate");
    require(counter.total == 4, "MIDI 2.0 CC and pitch bend are two words each");

    const std::uint8_t sysex[] = {0xf0, 0x7f, 0x7f, 0x01, 0x01, 0, 0, 0, 0, 0xf7};
    require(!sendMidi1Bytes(*connection, sysex, sizeof(sysex)), "SysEx is refused on the UMP output path in this slice");
    require(!sendMidi1Bytes(*connection, nullptr, 1) && !sendMidi1Bytes(*connection, sysex, 0), "null or empty sends are refused");

    // No backend / closed connection refuses cleanly.
    connection->close();
    const std::uint8_t note[3] = {0x90, 60, 100};
    require(!sendMidi1Bytes(*connection, note, 3), "send after close is refused");
}

int main() {
    scalingTests();
    midi1ModeTests();
    midi2ModeTests();
    systemAndRefusalTests();
    backendTests();
    windowsBackendTests();
    pipeRoundTripTests();
    bridgeOutputTests();
    std::cout << "PASS: MIDI 2.0 UMP output (encoder, scaling, backend contract, pipe drain)" << std::endl;
    return 0;
}
