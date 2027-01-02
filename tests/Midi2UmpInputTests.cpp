#include "Midi2UmpInput.h"
#include <algorithm>
#include <array>
#include <cstdlib>
#include <iostream>
#include <string>
#include <vector>

static void require(bool ok, const char* message) {
    if (!ok) { std::cerr << message << '\n'; std::exit(1); }
}

static void feedPipeChannelVoiceTests() {
    using namespace alien::midi2;
    alien::MidiInputPipe pipe;
    const auto token = pipe.beginSession();
    const std::array<std::uint32_t, 5> stream{
        midi1Word(0, 0x90, 60, 100),
        midi2Word0(0, 0x9, 1, 64, 0),
        (std::uint32_t{0xffff} << 16),
        midi2Word0(0, 0xa, 1, 64, 0),
        0x80000000u
    };
    require(feedPipe(pipe, token, stream.data(), stream.size()) == stream.size(),
        "fixture UMP stream consumes every complete word");

    std::vector<std::array<int, 3>> notes;
    std::vector<std::array<int, 3>> voice;
    pipe.processRoutedWithToken(
        [&](int n, float v, int ch, std::uint8_t) noexcept {
            notes.push_back({n, v > 0.0f ? 1 : 0, ch});
        },
        [](int, int, int, std::uint8_t, alien::MidiInputPipe::Token) noexcept {},
        [](int, int, bool) noexcept { return false; },
        [&](int status, int a, int b, std::uint8_t) noexcept {
            voice.push_back({status, a, b});
        });
    require(notes.size() == 2 && notes[0][0] == 60 && notes[0][2] == 1
        && notes[1][0] == 64 && notes[1][2] == 2,
        "UMP→pipe delivers MIDI 1.0 and downscaled MIDI 2.0 note-ons to gates");
    require(voice.size() == 1 && voice[0][0] == 0xa1 && voice[0][1] == 64,
        "UMP→pipe delivers poly pressure on the channel-voice path");
}

static void feedPipeSystemRealtimeTests() {
    using namespace alien::midi2;
    alien::MidiInputPipe pipe;
    const auto token = pipe.beginSession();
    const std::uint32_t clock = systemWord(0, 0xf8);
    require(feedPipe(pipe, token, &clock, 1, 12.5) == 1, "system realtime UMP feeds");
    alien::MidiInputPipe::SystemEvent event{};
    require(pipe.popSystem(event) && event.size == 1 && event.bytes[0] == 0xf8
        && event.timestampMs == 12.5,
        "system realtime UMP reaches pushSystem");
}

static void feedPipeProgramBankOrderTests() {
    using namespace alien::midi2;
    alien::MidiInputPipe pipe;
    const auto token = pipe.beginSession();
    const std::array<std::uint32_t, 2> pc{
        midi2Word0(0, 0xc, 2, 0, 0x01),
        (std::uint32_t{5} << 24) | (std::uint32_t{1} << 8) | 4
    };
    require(feedPipe(pipe, token, pc.data(), pc.size()) == 2, "program-change UMP feeds");
    std::vector<std::array<int, 4>> controls;
    std::vector<std::array<int, 3>> programs;
    pipe.processRoutedWithToken(
        [](int, float, int, std::uint8_t) noexcept {},
        [&](int ch, int cc, int value, std::uint8_t, alien::MidiInputPipe::Token) noexcept {
            if (ch < 0) return; // pipe reset/panic sentinel
            controls.push_back({ch, cc, value, 0});
        },
        [](int, int, bool) noexcept { return false; },
        [&](int status, int a, int b, std::uint8_t) noexcept {
            programs.push_back({status, a, b});
        });
    require(controls.size() == 2 && controls[0][0] == 2 && controls[0][1] == 0 && controls[0][2] == 1
        && controls[1][0] == 2 && controls[1][1] == 32 && controls[1][2] == 4,
        "bank-valid program change pushes CC0 then CC32 before program");
    require(programs.size() == 1 && programs[0][0] == 0xc2 && programs[0][1] == 5,
        "program change follows bank select on the channel-voice path");
}

static void fixtureBackendInjectTests() {
    using namespace alien::midi2;
    FixtureUmpInputBackend backend;
    backend.setEndpoints({{"fix-ump", "Fixture UMP", true}});
    alien::MidiInputPipe pipe;
    UmpInputDeviceManager manager(backend, pipe);
    require(manager.probe() == Availability::ready, "fixture backend probes ready");
    require(manager.selectEndpoint("fix-ump"), "fixture endpoint opens");
    require(manager.getState() == UmpInputDeviceManager::State::connected, "manager connected");
    auto* connection = backend.lastConnection();
    require(connection != nullptr, "fixture connection retained");

    const std::array<std::uint32_t, 2> note{
        midi2Word0(0, 0x9, 0, 72, 0),
        (std::uint32_t{0x8000} << 16)
    };
    require(connection->inject(note.data(), note.size()) == 2, "inject consumes complete UMP");
    std::array<int, 3> heard{-1, -1, -1};
    pipe.processRoutedWithToken(
        [&](int n, float v, int ch, std::uint8_t) noexcept { heard = {n, v > 0.0f ? 1 : 0, ch}; },
        [](int, int, int, std::uint8_t, alien::MidiInputPipe::Token) noexcept {},
        [](int, int, bool) noexcept { return false; },
        [](int, int, int, std::uint8_t) noexcept {});
    require(heard[0] == 72 && heard[1] == 1 && heard[2] == 1,
        "fixture inject reaches live MIDI 1.0 note path");
}

static void fixtureCarryAndNonCapableRefuseTests() {
    using namespace alien::midi2;
    FixtureUmpInputBackend backend;
    backend.setEndpoints({
        {"ump-ok", "Capable", true},
        {"midi1-only", "No UMP", false}
    });
    alien::MidiInputPipe pipe;
    UmpInputDeviceManager manager(backend, pipe);
    require(!manager.selectEndpoint("midi1-only"), "non-UMP endpoint refused");
    require(manager.getState() == UmpInputDeviceManager::State::error, "refuse is error state");
    require(manager.refuseReason() == Availability::refused
        || backend.lastRefuse() == Availability::refused,
        "non-capable open records refuse");

    require(manager.selectEndpoint("ump-ok"), "capable endpoint opens after refuse");
    auto* connection = backend.lastConnection();
    require(connection != nullptr, "connection after reopen");
    const auto word0 = midi2Word0(0, 0x9, 0, 60, 0);
    require(connection->inject(&word0, 1) == 0 && connection->pendingWords() == 1,
        "truncated MIDI 2.0 UMP stays in carry");
    const std::uint32_t word1 = (std::uint32_t{0xffff} << 16);
    require(connection->inject(&word1, 1) == 1 && connection->pendingWords() == 0,
        "second word completes carried UMP");
    std::array<int, 3> heard{-1, -1, -1};
    pipe.processRoutedWithToken(
        [&](int n, float, int ch, std::uint8_t) noexcept { heard = {n, 1, ch}; },
        [](int, int, int, std::uint8_t, alien::MidiInputPipe::Token) noexcept {},
        [](int, int, bool) noexcept { return false; },
        [](int, int, int, std::uint8_t) noexcept {});
    require(heard[0] == 60, "carried UMP delivers after completion");
}

static void windowsRefuseTests() {
    using namespace alien::midi2;
    WindowsUmpInputBackend backend;
    alien::MidiInputPipe pipe;
    UmpInputDeviceManager manager(backend, pipe);

#if !defined(_WIN32)
    require(backend.probe() == Availability::osNotSupported,
        "non-Windows probe refuses with osNotSupported");
    require(availabilityMessage(Availability::osNotSupported) != nullptr,
        "refuse message is non-null");
#else
    const auto availability = backend.probe();
    require(availability == Availability::serviceUnavailable
        || availability == Availability::sdkRuntimeUnavailable
        || availability == Availability::ready,
        "Windows probe returns a known availability");
#endif

    backend.setProbeOverride(Availability::serviceUnavailable);
    require(manager.probe() == Availability::serviceUnavailable, "override service unavailable");
    require(backend.available().empty(), "no endpoints when service unavailable");
    require(!manager.selectEndpoint("any"), "open refused when service unavailable");
    require(manager.getState() == UmpInputDeviceManager::State::unavailable, "unavailable state");
    require(manager.refuseReason() == Availability::serviceUnavailable, "refuse reason preserved");

    backend.setProbeOverride(Availability::sdkRuntimeUnavailable);
    require(manager.probe() == Availability::sdkRuntimeUnavailable, "sdk runtime refuse");
    require(!manager.selectEndpoint("diag"), "open refused without App SDK link");
    require(std::string(availabilityMessage(manager.refuseReason())).find("MIDI 1.0") != std::string::npos,
        "the refusal says MIDI 1.0 still works");

    backend.clearProbeOverride();
}

static void appSdkStubEndpointOpenTests() {
    using namespace alien::midi2;
    StubWindowsMidiServicesSdk sdk;
    sdk.setEndpoints({{"\\\\?\\SWD#MIDISRV#MIDI_DIAG_LOOPBACK_A#", "Diag Loopback A", true}});
    WindowsUmpInputBackend backend;
    backend.setSdk(&sdk);
    alien::MidiInputPipe pipe;
    UmpInputDeviceManager manager(backend, pipe);

    require(manager.probe() == Availability::ready, "injected App SDK probes ready");
    require(backend.available().size() == 1
        && backend.available()[0].identifier.find("MIDI_DIAG_LOOPBACK_A") != std::string::npos,
        "App SDK stub enumerates endpoint");
    require(manager.selectEndpoint(backend.available()[0].identifier),
        "App SDK stub endpoint opens");
    require(manager.getState() == UmpInputDeviceManager::State::connected, "manager connected via App SDK");
    auto* connection = sdk.lastConnection();
    require(connection != nullptr, "stub connection retained");

    const std::array<std::uint32_t, 2> note{
        midi2Word0(0, 0x9, 0, 67, 0),
        (std::uint32_t{0x8000} << 16)
    };
    require(connection->inject(note.data(), note.size()) == 2, "App SDK stub inject feeds UMP");
    std::array<int, 3> heard{-1, -1, -1};
    pipe.processRoutedWithToken(
        [&](int n, float v, int ch, std::uint8_t) noexcept { heard = {n, v > 0.0f ? 1 : 0, ch}; },
        [](int, int, int, std::uint8_t, alien::MidiInputPipe::Token) noexcept {},
        [](int, int, bool) noexcept { return false; },
        [](int, int, int, std::uint8_t) noexcept {});
    require(heard[0] == 67 && heard[1] == 1 && heard[2] == 1,
        "App SDK open path delivers MIDI 1.0 note through feedPipe");

    sdk.setOpenFail(true);
    backend.invalidateProbe();
    require(!manager.selectEndpoint(backend.available()[0].identifier),
        "App SDK openFailed refuses cleanly");
    require(manager.getState() == UmpInputDeviceManager::State::error, "open fail is error state");
    require(manager.refuseReason() == Availability::openFailed
        || backend.lastRefuse() == Availability::openFailed,
        "openFailed refuse recorded");

    sdk.setOpenFail(false);
    sdk.setEndpoints({});
    backend.invalidateProbe();
    require(backend.available().empty(), "empty App SDK enumeration");
    require(!manager.selectEndpoint("missing"), "missing endpoint refused");
}

static void arrivalTimeTests() {
    using namespace alien::midi2;
    require(arrivalMs(2.0, 2004.0) == 2000.0, "a recent driver stamp is used");
    require(arrivalMs(0.0, 2004.0) == 2004.0, "no stamp falls back to now");
    require(arrivalMs(3.0, 2004.0) == 2004.0, "a future stamp is not trusted");
    require(arrivalMs(1.0, 2004.0) == 2004.0, "a stale stamp is not trusted");
}

static void idleManagerLeavesTheSlotAloneTests() {
    using namespace alien::midi2;
    alien::MidiInputPipe pipe;
    const auto legacy = pipe.beginSession(0);
    WindowsUmpInputBackend backend;
    UmpInputDeviceManager manager(backend, pipe);
    manager.selectOff();
    require(pipe.push(legacy, 0x90, 60, 100), "turning an unused MIDI 2.0 input off keeps the port that shares its slot");
}

static void sysexReachesSinkTests() {
    using namespace alien::midi2;
    std::vector<std::vector<std::uint8_t>> heard;
    StubWindowsMidiServicesSdk sdk;
    sdk.setEndpoints({{"a", "A", true}});
    sdk.setSysexSink([&](const std::uint8_t* data, std::size_t size) { heard.emplace_back(data, data + size); });
    WindowsUmpInputBackend backend;
    backend.setSdk(&sdk);
    alien::MidiInputPipe pipe;
    UmpInputDeviceManager manager(backend, pipe);
    require(manager.selectEndpoint("a"), "stub endpoint opens");
    std::vector<std::uint8_t> body(20);
    for (std::size_t i = 0; i < body.size(); ++i) body[i] = static_cast<std::uint8_t>(i);
    std::vector<std::uint32_t> words;
    require(encodeSysex7(0, body.data(), body.size(), [&](std::uint32_t a, std::uint32_t b) { words.push_back(a); words.push_back(b); }),
            "a dump encodes");
    for (std::size_t i = 0; i < words.size(); i += 2) sdk.lastConnection()->inject(words.data() + i, 2);
    require(heard.size() == 1 && heard[0].size() == 22 && heard[0].front() == 0xf0 && heard[0].back() == 0xf7
            && std::equal(body.begin(), body.end(), heard[0].begin() + 1),
            "packets arriving one at a time give one whole F0..F7 message");
}

static void nullAndEmptyFeedTests() {
    using namespace alien::midi2;
    alien::MidiInputPipe pipe;
    const auto token = pipe.beginSession();
    require(feedPipe(pipe, token, nullptr, 4) == 0, "null buffer refused");
    const std::uint32_t word = midi1Word(0, 0x90, 60, 100);
    require(feedPipe(pipe, 0, &word, 1) == 0, "zero token refused");
}

int main() {
    feedPipeChannelVoiceTests();
    feedPipeSystemRealtimeTests();
    feedPipeProgramBankOrderTests();
    fixtureBackendInjectTests();
    fixtureCarryAndNonCapableRefuseTests();
    windowsRefuseTests();
    appSdkStubEndpointOpenTests();
    nullAndEmptyFeedTests();
    arrivalTimeTests();
    idleManagerLeavesTheSlotAloneTests();
    sysexReachesSinkTests();
    std::cout << "Midi2UmpInputTests passed\n";
    return 0;
}
