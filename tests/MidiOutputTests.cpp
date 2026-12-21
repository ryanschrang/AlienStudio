#include "MidiOutputDeviceManager.h"
#include "MtcSync.h"
#include <array>
#include <atomic>
#include <cmath>
#include <cstdlib>
#include <iostream>
#include <memory>
#include <new>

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

struct ConnectionState { int starts{}, stops{}; std::string lastOpened; };
class FakeConnection final : public alien::MidiOutputConnection {
public:
    explicit FakeConnection(std::shared_ptr<ConnectionState> s) : state(std::move(s)) {}
    bool start() override { ++state->starts; return true; }
    void stop() override { ++state->stops; }
private:
    std::shared_ptr<ConnectionState> state;
};

class FakeBackend final : public alien::MidiOutputBackend {
public:
    std::vector<alien::MidiOutputDevice> available() override { return devices; }
    std::unique_ptr<alien::MidiOutputConnection> open(const std::string& id, alien::MidiOutputPipe&) override {
        bool exists = false;
        for (const auto& device : devices) if (device.identifier == id) exists = true;
        if (failOpen || !exists) return {};
        state->lastOpened = id;
        return std::make_unique<FakeConnection>(state);
    }
    std::vector<alien::MidiOutputDevice> devices{{"out-1", "External synth"}};
    std::shared_ptr<ConnectionState> state = std::make_shared<ConnectionState>();
    bool failOpen{};
};

static void pipeTests() {
    alien::MidiOutputPipe pipe;
    pipe.setEnabled(true);
    pipe.beginBlock(48000.0, 1000.0);
    const auto before = allocations.load(std::memory_order_relaxed);
    require(pipe.push(0x90, 60, 100, 240, -1.25), "MIDI output accepts a valid note");
    require(allocations.load(std::memory_order_relaxed) == before, "MIDI output push does not allocate");
    require(pipe.push(0x80, 60, 0, 480), "MIDI output accepts a matching note-off");
    pipe.endBlock();

    alien::MidiOutputPipe::Event event;
    require(pipe.popCompleted(event) && event.bytes[0] == 0x90 && event.bytes[1] == 60 && event.bytes[2] == 100
        && event.size == 3 && std::abs(event.timestampMs - 1003.75) < 1.0e-9,
        "queued note has the expected bytes and sample-time timestamp");
    require(pipe.popCompleted(event) && event.bytes[0] == 0x80, "queued note-off preserves order");

    pipe.beginBlock(48000.0, 1500.0);
    require(pipe.push(0x90, 62, 90), "note can be queued before a block-local panic");
    pipe.reset();
    require(pipe.push(0x90, 63, 90), "note can be queued after a block-local panic");
    pipe.endBlock();
    require(pipe.popCompleted(event) && event.bytes[1] == 63 && !pipe.popCompleted(event),
        "a same-block panic invalidates earlier events while preserving later events");

    pipe.beginBlock(48000.0, 1750.0);
    const std::array<std::uint8_t, 2> quarterFrame{0xf1, 0x12};
    const std::array<std::uint8_t, 10> fullFrame{0xf0, 0x7f, 0x7f, 0x01, 0x01, 0, 0, 0, 0, 0xf7};
    require(pipe.pushRealtime(0xf8, 24) && !pipe.pushRealtime(0xf9), "only supported clock realtime bytes are queued");
    require(pipe.pushMtc(quarterFrame.data(), quarterFrame.size()), "MTC quarter-frame message is queued");
    require(pipe.pushMtc(fullFrame.data(), fullFrame.size()), "MTC full-frame locate is queued");
    auto malformedFrame = fullFrame; malformedFrame[9] = 0;
    require(!pipe.pushMtc(malformedFrame.data(), malformedFrame.size()), "malformed full-frame SysEx is rejected");
    pipe.endBlock();
    require(pipe.popCompleted(event) && event.size == 1 && event.bytes[0] == 0xf8 && std::abs(event.timestampMs - 1750.5) < 1.0e-9,
        "one-byte clock uses the audio sample timestamp");
    require(pipe.popCompleted(event) && event.size == 2 && event.bytes[0] == 0xf1, "quarter-frame remains a two-byte message");
    require(pipe.popCompleted(event) && event.size == 10 && event.bytes[9] == 0xf7, "full-frame locate preserves all SysEx bytes");
    pipe.beginBlock(48000.0, 2000.0);
    require(pipe.push(0x90, 61, 90), "active session accepts a new note");
    pipe.endBlock();
    pipe.beginSession();
    require(!pipe.popCompleted(event), "a device-session change rejects queued events from the old port");

    pipe.beginBlock(48000.0, 3000.0);
    for (std::size_t i = 0; i < alien::MidiOutputPipe::capacity - 1; ++i)
        require(pipe.push(0x90, static_cast<std::uint8_t>(i % 128), 1), "pipe accepts entries until full");
    require(!pipe.push(0x90, 60, 1) && pipe.overflowCount() == 1, "overflow is counted and refused");
    pipe.endBlock();
    require(!pipe.popCompleted(event), "overflow invalidates stale queued events for the worker panic");
}

static void deviceManagerTests() {
    alien::MidiOutputPipe pipe;
    FakeBackend backend;
    alien::MidiOutputDeviceManager manager(backend, pipe);
    manager.refresh();
    manager.selectDevice("out-1");
    require(manager.getState() == alien::MidiOutputDeviceManager::State::connected && pipe.enabled()
        && backend.state->starts == 1, "manager opens and starts an available output");
    backend.devices.clear();
    manager.refresh();
    require(manager.getState() == alien::MidiOutputDeviceManager::State::disconnected && !pipe.enabled()
        && backend.state->stops == 1, "disconnect stops the connection and invalidates its session");
    backend.devices.push_back({"out-2", "External synth"});
    manager.refresh();
    require(manager.getState() == alien::MidiOutputDeviceManager::State::connected && backend.state->starts == 2
        && backend.state->lastOpened == "out-2",
        "a renamed identifier reconnects by its unique saved device name");
    manager.selectOff();
    require(manager.getState() == alien::MidiOutputDeviceManager::State::off && backend.state->stops == 2,
        "selecting off closes and quiesces the output connection");
    backend.devices = {{"out-3", "Twin"}, {"out-4", "Twin"}};
    manager.selectDevice("missing", "Twin");
    require(manager.getState() == alien::MidiOutputDeviceManager::State::disconnected && !pipe.enabled(),
        "ambiguous same-name ports are left for explicit selection");
}

// The audio thread schedules timecode into a pipe: every message is accepted and nothing is allocated.
static void timecodeTests() {
    alien::MidiOutputPipe pipe;
    pipe.setEnabled(true);
    pipe.beginSession();
    alien::MtcOutputScheduler timecode;
    const auto before = allocations.load();
    pipe.beginBlock(48000.0, 1000.0);
    int sent = 0;
    bool accepted = true;
    for (int i = 0; i < 4800; ++i)
        timecode.process(i / 48000.0, [&](const std::uint8_t* bytes, std::size_t size) {
            accepted = pipe.pushMtc(bytes, size, i) && accepted; ++sent;
        });
    pipe.endBlock();
    require(accepted && sent >= 12 && allocations.load() == before, "timecode is queued without allocating");
    alien::MidiOutputPipe::Event event{};
    require(pipe.popCompleted(event) && event.size == 10 && event.bytes[0] == 0xf0, "timecode starts with a full frame");
}

int main() {
    pipeTests();
    timecodeTests();
    deviceManagerTests();
    std::cout << "MidiOutputTests passed\n";
}
