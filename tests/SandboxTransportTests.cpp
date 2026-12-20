// The transport for hosting a plugin in a separate process (roadmap 8.2, part 1): the lock-free rings,
// the bounded audio-thread exchange, the watchdog rules, and a real second process that really
// crashes, really hangs and really outlives a host that stopped. No plugin and no JUCE: the worker
// here is this same program started with "--worker", answering each block with half its level.
#include "SandboxProtocol.h"
#include "SandboxTransport.h"
#include <atomic>
#include <cmath>
#include <cstdlib>
#include <cstring>
#include <iostream>
#include <string>
#include <thread>
#include <vector>

using namespace alien::sandbox;

// Counts allocations on the calling thread, so the audio path can be shown not to allocate.
static thread_local std::size_t allocations{};
void* operator new(std::size_t n) { ++allocations; if (auto* p = std::malloc(n ? n : 1)) return p; throw std::bad_alloc(); }
void* operator new[](std::size_t n) { return ::operator new(n); }
void operator delete(void* p) noexcept { std::free(p); }
void operator delete[](void* p) noexcept { std::free(p); }
void operator delete(void* p, std::size_t) noexcept { std::free(p); }
void operator delete[](void* p, std::size_t) noexcept { std::free(p); }

static int failures = 0;
static void check(bool ok, const char* message) { if (!ok) { std::cerr << "FAILED: " << message << '\n'; ++failures; } }
static volatile std::uintptr_t zeroAddress = 0;
static void crash() { *reinterpret_cast<volatile int*>(zeroAddress) = 1; }
static void sleepMs(int millis) { std::this_thread::sleep_for(std::chrono::milliseconds(millis)); }

// ---------------------------------------------------------------------------------------------
// The worker program
// ---------------------------------------------------------------------------------------------
// --worker <mode> <channel name>. Modes: "echo", "crash:N" (access violation after N blocks, first start only),
// "hang:N" (stops answering and stops its heartbeat after N blocks, first start only).
static int workerMain(const std::string& mode, const std::string& name) {
#if defined(_WIN32)
    SetErrorMode(SEM_NOGPFAULTERRORBOX | SEM_FAILCRITICALERRORS);   // never wait for someone to click a crash dialog
#endif
    std::string error;
    auto channel = Channel::open(name, error);
    if (!channel) { std::cerr << "worker: " << error << '\n'; return 2; }
    WorkerPort port(*channel);
    const bool firstStart = channel->header().generation.load() == 1;
    int crashAfter = -1, hangAfter = -1;
    if (mode.rfind("crash:", 0) == 0) crashAfter = std::atoi(mode.c_str() + 6);
    if (mode.rfind("hang:", 0) == 0) hangAfter = std::atoi(mode.c_str() + 5);
    std::vector<float> out(static_cast<std::size_t>(channel->header().maxChannels) * channel->header().maxFrames);
    port.setState(WorkerState::ready);
    int served = 0;
    std::uint64_t lastHostBeat = port.hostBeat();
    std::int64_t lastHostChange = nowMicros();
    while (!port.shutdownRequested()) {
        port.beat();
        // An orphaned worker must end itself: the host's heartbeat has not moved for a while.
        const std::uint64_t hb = port.hostBeat();
        if (hb != lastHostBeat) { lastHostBeat = hb; lastHostChange = nowMicros(); }
        else if (nowMicros() - lastHostChange > 1'500'000) return 3;
        WorkerPort::Block block;
        if (!port.next(block)) { std::this_thread::yield(); continue; }
        if (firstStart && served == crashAfter) crash();
        if (firstStart && served == hangAfter) { for (;;) sleepMs(1000); }
        const std::size_t count = static_cast<std::size_t>(block.channels) * block.frames;
        for (std::size_t i = 0; i < count; ++i) out[i] = block.samples[i] * 0.5f;
        port.respond(block.sequence, block.channels, block.frames, out.data());
        ++served;
    }
    return 0;
}

// ---------------------------------------------------------------------------------------------
// Helpers
// ---------------------------------------------------------------------------------------------
static std::string selfPath;

struct Audio {
    int channels, frames;
    std::vector<std::vector<float>> in, out;
    std::vector<const float*> inPtr;
    std::vector<float*> outPtr;
    Audio(int c, int f) : channels(c), frames(f), in(c, std::vector<float>(f)), out(c, std::vector<float>(f, 9.0f)), inPtr(c), outPtr(c) {
        for (int i = 0; i < c; ++i) { inPtr[i] = in[i].data(); outPtr[i] = out[i].data(); }
    }
    void fill(int block) { for (int c = 0; c < channels; ++c) for (int i = 0; i < frames; ++i) in[c][i] = 0.001f * static_cast<float>((c + 1) * (i + block % 50 + 1)); }
    void dirty() { for (auto& o : out) std::fill(o.begin(), o.end(), 9.0f); }
    bool isHalfOfInput() const { for (int c = 0; c < channels; ++c) for (int i = 0; i < frames; ++i) if (std::fabs(out[c][i] - in[c][i] * 0.5f) > 1e-7f) return false; return true; }
    bool isSilent() const { for (auto& o : out) for (float v : o) if (v != 0.0f) return false; return true; }
};

// ---------------------------------------------------------------------------------------------
// Ring
// ---------------------------------------------------------------------------------------------
static void testRing() {
    RingControl control;
    std::vector<std::uint8_t> storage(64);
    Ring ring(&control, storage.data(), 64);
    std::uint8_t in[64], out[64];
    std::uint32_t size = 99;
    check(!ring.tryPop(out, 64, size), "an empty ring has nothing to pop");
    check(ring.maxPayload() == 60, "a 64-byte ring carries a 60-byte payload at most");
    check(!ring.tryPush(in, 61), "a frame larger than the ring can ever hold is refused");

    // Fill with 10-byte frames (16 bytes each): four fit, the fifth does not, and wrapping keeps contents intact.
    int pushed = 0;
    for (int round = 0; round < 500; ++round) {
        for (int i = 0; i < 10; ++i) in[i] = static_cast<std::uint8_t>(round + i);
        if (ring.tryPush(in, 10)) ++pushed;
        if (round % 4 == 3) {
            std::uint32_t popped = 0;
            while (ring.tryPop(out, 64, size)) {
                check(size == 10, "a popped frame has the size it was pushed with");
                const int base = round - 3 + popped;
                for (int i = 0; i < 10; ++i) if (out[i] != static_cast<std::uint8_t>(base + i)) { check(false, "wrapped frames keep their contents and order"); break; }
                ++popped;
            }
            check(popped == 4, "four frames queued and popped per round");
        }
    }
    check(pushed == 500, "every frame fits when the consumer keeps up");
    for (int i = 0; i < 4; ++i) check(ring.tryPush(in, 10), "four 16-byte frames fit a 64-byte ring");
    check(!ring.tryPush(in, 10), "a full ring refuses a fifth frame without overwriting");
    check(ring.tryPop(out, 64, size) && size == 10, "popping frees room");
    check(ring.tryPush(in, 10), "and the refused frame now fits");

    // A frame bigger than the reader's buffer is dropped, not left jamming the ring.
    ring.reset();
    check(ring.tryPush(in, 40) && ring.tryPush(in, 8), "two frames queued");
    std::uint8_t small[8];
    check(ring.tryPop(small, 8, size) && size == 0, "an oversize frame is reported as size 0");
    check(ring.tryPop(small, 8, size) && size == 8, "and the next frame is still readable");
}

static void testRingStress() {
    RingControl control;
    std::vector<std::uint8_t> storage(4096);
    Ring ring(&control, storage.data(), 4096);
    constexpr std::uint32_t total = 200000;
    std::atomic<bool> good{true};
    std::thread consumer([&] {
        std::uint8_t buf[300];
        std::uint32_t expected = 0, size = 0;
        while (expected < total) {
            if (!ring.tryPop(buf, sizeof buf, size)) { std::this_thread::yield(); continue; }
            std::uint32_t seq; std::memcpy(&seq, buf, 4);
            const std::uint32_t want = 4 + (expected * 7) % 200;
            if (seq != expected || size != want) { good = false; return; }
            for (std::uint32_t i = 4; i < size; ++i) if (buf[i] != static_cast<std::uint8_t>(expected + i)) { good = false; return; }
            ++expected;
        }
    });
    std::uint8_t buf[300];
    for (std::uint32_t n = 0; n < total && good; ++n) {
        const std::uint32_t size = 4 + (n * 7) % 200;
        std::memcpy(buf, &n, 4);
        for (std::uint32_t i = 4; i < size; ++i) buf[i] = static_cast<std::uint8_t>(n + i);
        while (!ring.tryPush(buf, size) && good) std::this_thread::yield();
    }
    consumer.join();
    check(good.load(), "200000 variable-length frames cross threads in order and intact");

    const std::size_t before = allocations;
    std::uint32_t size = 0;
    for (int i = 0; i < 1000; ++i) { ring.tryPush(buf, 100); ring.tryPop(buf, 300, size); }
    check(allocations == before, "pushing and popping allocates nothing");
}

// ---------------------------------------------------------------------------------------------
// MIDI in the audio frame (part 3): same frame as the samples, sample positions kept, bounded, no allocation
// ---------------------------------------------------------------------------------------------
static void testMidiInFrame() {
    using alien::sandbox::proto::MidiWriter;
    using alien::sandbox::proto::forEachMidiEvent;

    // The byte format alone.
    {
        std::uint8_t bytes[64]{};
        MidiWriter writer{bytes, sizeof bytes, 0};
        const std::uint8_t noteOn[3]{0x90, 60, 100}, noteOff[3]{0x80, 60, 0};
        check(writer.add(5, noteOn, 3) && writer.add(90, noteOff, 3), "two events are written");
        check(!writer.add(1, noteOn, 0), "an empty event is refused");
        std::vector<std::uint32_t> at; std::vector<int> first;
        forEachMidiEvent(bytes, writer.used, [&](std::uint32_t o, const std::uint8_t* b, std::uint32_t n) { at.push_back(o); first.push_back(b[0]); check(n == 3, "event length survives"); });
        check(at.size() == 2 && at[0] == 5 && at[1] == 90 && first[0] == 0x90 && first[1] == 0x80, "events read back in order with their sample positions");
        MidiWriter tiny{bytes, 8, 0};
        check(!tiny.add(0, noteOn, 3), "an event that does not fit is refused, not truncated");
        int seen = 0;
        forEachMidiEvent(bytes, writer.used - 2, [&](std::uint32_t, const std::uint8_t*, std::uint32_t) { ++seen; });
        check(seen == 1, "a truncated payload yields only its whole events");
        std::uint8_t junk[8]{1, 0, 0, 0, 0xff, 0xff, 1, 2};
        forEachMidiEvent(junk, sizeof junk, [&](std::uint32_t, const std::uint8_t*, std::uint32_t) { ++seen; });
        check(seen == 1, "a length that overruns the payload is ignored");
    }

    ChannelConfig config; config.maxChannels = 2; config.maxFrames = 256; config.audioBlocks = 4; config.midiBytes = 256;
    std::string error;
    auto host = Channel::create(config, error);
    check(host != nullptr, "a channel with MIDI room is created");
    if (!host) return;
    auto worker = Channel::open(host->name(), error);
    check(worker != nullptr && worker->header().midiCapacity == 256, "the worker reads the MIDI capacity from the header");
    if (!worker) return;

    HostPort port(*host);
    check(port.midiCapacity() == 256, "the host port reports the MIDI capacity");
    std::atomic<bool> stop{false};
    std::atomic<int> lastMidiBytes{-1}, lastFirstOffset{-1}, lastStatus{-1};
    std::thread workerThread([&] {
        WorkerPort wp(*worker);
        std::vector<float> out(2 * 256);
        WorkerPort::Block block;
        while (!stop) {
            if (!wp.next(block)) { std::this_thread::yield(); continue; }
            lastMidiBytes = static_cast<int>(block.midiBytes);
            int first = -1, status = -1;
            forEachMidiEvent(block.midi, block.midiBytes, [&](std::uint32_t o, const std::uint8_t* b, std::uint32_t) { if (first < 0) { first = static_cast<int>(o); status = b[0]; } });
            lastFirstOffset = first; lastStatus = status;
            const std::size_t count = static_cast<std::size_t>(block.channels) * block.frames;
            for (std::size_t i = 0; i < count; ++i) out[i] = block.samples[i] * 0.5f;
            for (int tries = 0; tries < 100000 && !stop && !wp.respond(block.sequence, block.channels, block.frames, out.data()); ++tries) std::this_thread::yield();
        }
    });
    port.setAvailable(true);
    Audio audio(2, 128);
    audio.fill(3);

    std::uint8_t payload[64]{};
    MidiWriter writer{payload, sizeof payload, 0};
    const std::uint8_t noteOn[3]{0x90, 64, 90};
    writer.add(77, noteOn, 3);
    check(port.exchange(audio.inPtr.data(), 2, audio.outPtr.data(), 2, 128, 2'000'000, payload, writer.used) == HostPort::Result::ok && audio.isHalfOfInput(),
          "a block with MIDI still returns its audio");
    check(lastMidiBytes == static_cast<int>(writer.used) && lastFirstOffset == 77 && lastStatus == 0x90, "the worker saw the block's MIDI at its sample position");

    audio.fill(4);
    check(port.exchange(audio.inPtr.data(), 2, audio.outPtr.data(), 2, 128, 2'000'000) == HostPort::Result::ok && lastMidiBytes == 0, "a block without MIDI carries none");
    std::vector<std::uint8_t> tooBig(300, 0);
    audio.fill(5);
    check(port.exchange(audio.inPtr.data(), 2, audio.outPtr.data(), 2, 128, 2'000'000, tooBig.data(), 300) == HostPort::Result::ok && lastMidiBytes == 0,
          "MIDI past the channel's room is not sent, and the audio still is");

    int wrong = 0;
    const std::size_t before = allocations;
    for (int i = 0; i < 1000; ++i) {
        audio.fill(i);
        if (port.exchange(audio.inPtr.data(), 2, audio.outPtr.data(), 2, 128, 2'000'000, payload, writer.used) != HostPort::Result::ok || !audio.isHalfOfInput() || lastFirstOffset != 77) ++wrong;
    }
    check(wrong == 0, "1000 blocks with MIDI round-trip correctly");
    check(allocations == before, "exchanging MIDI allocates nothing");
    stop = true;
    workerThread.join();

    // A channel made without MIDI room refuses to carry any, and the audio is unaffected.
    ChannelConfig plain; plain.maxChannels = 2; plain.maxFrames = 256; plain.audioBlocks = 4;
    auto host2 = Channel::create(plain, error);
    check(host2 != nullptr && host2->header().midiCapacity == 0, "a default channel has no MIDI room");
}

// ---------------------------------------------------------------------------------------------
// Exchange, in one process with a worker thread (the worker side is the real WorkerPort over a second mapping)
// ---------------------------------------------------------------------------------------------
static void testExchange() {
    ChannelConfig config; config.maxChannels = 2; config.maxFrames = 256; config.audioBlocks = 4;
    std::string error;
    auto host = Channel::create(config, error);
    check(host != nullptr, "a shared block can be created");
    if (!host) return;
    auto worker = Channel::open(host->name(), error);
    check(worker != nullptr, "and opened a second time by name");
    if (!worker) return;
    check(Channel::open(host->name() + "-missing", error) == nullptr, "a name nobody created does not open");

    HostPort port(*host);
    std::atomic<bool> stop{false}, hold{false};
    std::thread workerThread([&] {
        WorkerPort wp(*worker);
        std::vector<float> out(2 * 256);
        WorkerPort::Block block;
        while (!stop) {
            if (hold || !wp.next(block)) { std::this_thread::yield(); continue; }
            const std::size_t count = static_cast<std::size_t>(block.channels) * block.frames;
            for (std::size_t i = 0; i < count; ++i) out[i] = block.samples[i] * 0.5f;
            for (int tries = 0; tries < 100000 && !stop && !wp.respond(block.sequence, block.channels, block.frames, out.data()); ++tries) std::this_thread::yield();
        }
    });

    Audio audio(2, 128);
    audio.fill(0);
    check(port.exchange(audio.inPtr.data(), 2, audio.outPtr.data(), 2, 128, 50'000) == HostPort::Result::unavailable, "no worker is up until the supervisor says so");
    check(audio.isSilent(), "an unavailable worker leaves silence");
    port.setAvailable(true);

    audio.dirty();
    check(port.exchange(audio.inPtr.data(), 2, audio.outPtr.data(), 2, 128, 2'000'000) == HostPort::Result::ok && audio.isHalfOfInput(), "a block comes back at half level");
    Audio big(3, 512);   // buffers as long as the frames claimed: the caller's contract
    check(port.exchange(big.inPtr.data(), 2, big.outPtr.data(), 2, 512, 50'000) == HostPort::Result::tooLarge, "a block larger than the channel was made for is refused");
    check(port.exchange(big.inPtr.data(), 3, big.outPtr.data(), 2, 128, 50'000) == HostPort::Result::tooLarge, "more channels than the channel was made for are refused");

    int wrong = 0;
    const std::size_t before = allocations;
    for (int i = 0; i < 2000; ++i) {
        audio.fill(i);
        if (port.exchange(audio.inPtr.data(), 2, audio.outPtr.data(), 2, 128, 2'000'000) != HostPort::Result::ok || !audio.isHalfOfInput()) ++wrong;
    }
    check(wrong == 0, "2000 blocks round-trip correctly");
    check(allocations == before, "the audio-thread exchange allocates nothing");

    // A worker that stops answering: the host never waits past its deadline, outputs silence, and recovers when it returns.
    hold = true;
    sleepMs(5);
    audio.fill(1); audio.dirty();
    const std::int64_t t0 = nowMicros();
    const auto r = port.exchange(audio.inPtr.data(), 2, audio.outPtr.data(), 2, 128, 20'000);
    const std::int64_t waited = nowMicros() - t0;
    check(r == HostPort::Result::timedOut, "a silent worker is a timeout");
    check(waited >= 19'000 && waited < 500'000, "and the wait is bounded by the deadline");
    check(audio.isSilent(), "a missed block outputs silence");
    int full = 0;
    for (int i = 0; i < 8; ++i) { audio.dirty(); if (port.exchange(audio.inPtr.data(), 2, audio.outPtr.data(), 2, 128, 1'000) == HostPort::Result::queueFull) ++full; check(audio.isSilent(), "every missed block outputs silence"); }
    check(full > 0, "a full queue is reported, not overwritten");
    const auto dropouts = port.stats().dropouts;
    check(dropouts >= 9, "each miss is counted as a dropout");

    hold = false;
    sleepMs(50);   // the worker works through the backlog (the queue was full, so a block sent now would be refused)
    audio.fill(2); audio.dirty();
    check(port.exchange(audio.inPtr.data(), 2, audio.outPtr.data(), 2, 128, 2'000'000) == HostPort::Result::ok && audio.isHalfOfInput(), "after the worker returns, the right answer is picked out of the late ones");
    check(port.stats().stale > 0, "and the late answers were discarded as stale");

    stop = true;
    workerThread.join();
}

// ---------------------------------------------------------------------------------------------
// Watchdog rules
// ---------------------------------------------------------------------------------------------
static void testWatchdog() {
    Watchdog w(WatchdogLimits{5000, 1000});
    w.restart(0);
    check(w.observe(0, true, 100) == Health::starting, "a new worker is starting");
    check(w.observe(0, true, 5001) == Health::stalled, "one that never shows a heartbeat is stalled");
    w.restart(10'000);
    check(w.observe(1, true, 10'010) == Health::healthy, "a first heartbeat makes it healthy");
    check(w.observe(1, true, 10'900) == Health::healthy, "within the stall limit it stays healthy");
    check(w.observe(1, true, 11'100) == Health::stalled, "a heartbeat that stops is a stall");
    check(w.observe(2, true, 11'200) == Health::healthy, "and a new heartbeat clears it");
    check(w.observe(2, false, 11'300) == Health::dead, "a process that is gone is dead whatever its heartbeat says");
}

// ---------------------------------------------------------------------------------------------
// Real processes
// ---------------------------------------------------------------------------------------------
static Sandbox::Settings settingsFor(const std::string& mode) {
    Sandbox::Settings s;
    s.channel.maxChannels = 2; s.channel.maxFrames = 256; s.channel.audioBlocks = 4;
    s.executable = selfPath;
    s.arguments = {"--worker", mode};
    return s;
}

static bool waitUntilServing(Sandbox& sb, int millis) {
    const std::int64_t end = nowMicros() + static_cast<std::int64_t>(millis) * 1000;
    while (nowMicros() < end) {
        sb.poll(Sandbox::nowMillis(), false);
        if (sb.hostPort()->isAvailable()) return true;
        sleepMs(5);
    }
    return false;
}

static void testEcho() {
    Sandbox sb;
    std::string error;
    check(sb.start(settingsFor("echo"), error), "the worker process starts");
    check(waitUntilServing(sb, 15000), "and reports ready with a heartbeat");
    Audio audio(2, 128);
    int bad = 0;
    std::int64_t worst = 0;
    for (int i = 0; i < 300; ++i) {
        audio.fill(i); audio.dirty();
        const std::int64_t t0 = nowMicros();
        if (sb.hostPort()->exchange(audio.inPtr.data(), 2, audio.outPtr.data(), 2, 128, 500'000) != HostPort::Result::ok || !audio.isHalfOfInput()) ++bad;
        worst = std::max(worst, nowMicros() - t0);
        if (i % 20 == 0) sb.poll(Sandbox::nowMillis());
    }
    check(bad == 0, "300 blocks round-trip through a second process");
    std::cout << "  across processes: worst round trip " << worst << " us\n";
    check(sb.counters().crashes == 0 && sb.counters().restarts == 0, "a healthy worker is never restarted");
    sb.stop();
}

// Runs blocks and polls until the failed worker has been replaced and serves again; returns whether it did.
static bool recoverAfterFailure(Sandbox& sb, bool& sawFailure, bool& silentOnFailure) {
    Audio audio(2, 128);
    sawFailure = false; silentOnFailure = true;
    int okAfter = 0, valuesWrong = 0;
    const std::int64_t end = nowMicros() + 20'000'000;
    for (int i = 0; nowMicros() < end && okAfter < 50; ++i) {
        audio.fill(i); audio.dirty();
        const auto r = sb.hostPort()->exchange(audio.inPtr.data(), 2, audio.outPtr.data(), 2, 128, 50'000);
        if (r != HostPort::Result::ok) { sawFailure = true; if (!audio.isSilent()) silentOnFailure = false; }
        else if (sawFailure) { ++okAfter; if (!audio.isHalfOfInput()) ++valuesWrong; }
        sb.poll(Sandbox::nowMillis());
        sleepMs(2);
    }
    return okAfter >= 50 && valuesWrong == 0;
}

static void testCrash() {
    Sandbox sb;
    std::string error;
    check(sb.start(settingsFor("crash:25"), error), "a worker that will crash starts");
    check(waitUntilServing(sb, 15000), "and serves at first");
    bool saw = false, silent = true;
    const bool recovered = recoverAfterFailure(sb, saw, silent);
    check(saw, "the host noticed the worker crash");
    check(silent, "every block lost to the crash was silence, not noise");
    check(recovered, "a replacement worker took over and 50 blocks came back correct");
    check(sb.counters().crashes == 1 && sb.counters().restarts == 1, "one crash and one restart were counted");
#if defined(_WIN32)
    check(static_cast<unsigned long>(sb.counters().lastExitCode) == 0xC0000005ul, "the exit code shows an access violation");
#endif
    check(sb.counters().lastExitCode != 0, "the exit code is not a clean exit");
    sb.stop();
}

static void testHang() {
    Sandbox sb;
    std::string error;
    auto settings = settingsFor("hang:25");
    settings.watchdog.stallMillis = 300;
    check(sb.start(settings, error), "a worker that will hang starts");
    check(waitUntilServing(sb, 15000), "and serves at first");
    bool saw = false, silent = true;
    const bool recovered = recoverAfterFailure(sb, saw, silent);
    check(saw && silent, "the host noticed the hang and played silence meanwhile");
    check(recovered, "the hung worker was ended and replaced");
    check(sb.counters().stalls == 1 && sb.counters().crashes == 0, "it was counted as a stall, not a crash");
    sb.stop();
}

static void testOrphan() {
    Sandbox sb;
    std::string error;
    check(sb.start(settingsFor("echo"), error), "a worker starts");
    check(waitUntilServing(sb, 15000), "and serves");
    // The host goes quiet (no poll, no heartbeat): the worker must end itself rather than linger.
    sleepMs(3000);
    check(!sb.workerAlive(), "a worker whose host stopped beating exits by itself");
    sb.stop();
}

int main(int argc, char** argv) {
    if (argc >= 4 && std::string(argv[1]) == "--worker") return workerMain(argv[2], argv[3]);
#if defined(_WIN32)
    wchar_t path[MAX_PATH * 4]{};
    GetModuleFileNameW(nullptr, path, MAX_PATH * 4);
    const int n = WideCharToMultiByte(CP_UTF8, 0, path, -1, nullptr, 0, nullptr, nullptr);
    selfPath.resize(static_cast<std::size_t>(n > 0 ? n - 1 : 0));
    WideCharToMultiByte(CP_UTF8, 0, path, -1, selfPath.data(), n, nullptr, nullptr);
#else
    selfPath = argv[0];
#endif
    testRing();
    testRingStress();
    testExchange();
    testMidiInFrame();
    testWatchdog();
    testEcho();
    testCrash();
    testHang();
    testOrphan();
    if (failures == 0) std::cout << "SandboxTransportTests: all passed\n";
    return failures == 0 ? 0 : 1;
}
