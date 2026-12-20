#pragma once
// Transport for hosting a plugin in a separate worker process (roadmap 8.2, part 1).
//
// Standard library plus the operating system's shared-memory and process calls only: no JUCE, so
// it is tested without a plugin. Nothing here loads a plugin; it moves audio blocks and events
// between the host and a worker and notices when the worker stops answering.
//
//   Channel      one block of shared memory holding a header and four single-producer
//                single-consumer rings: audio host->worker, audio worker->host, events both ways.
//   Ring         lock-free, wait-free framed byte ring. try-push and try-pop never allocate, lock
//                or make a system call, so they are safe on the audio thread.
//   HostPort     the host's audio-thread side: exchange() sends one block and waits a bounded time
//                for the worker's answer. On a miss it outputs silence and counts a dropout; it
//                never waits longer than the deadline it was given.
//   WorkerPort   the worker's side: next block in, answer out, heartbeat, "is the host still there".
//   Watchdog     pure health rules (starting, healthy, stalled, dead) with the clock passed in.
//   WorkerProcess  starts, watches and kills the worker process. On Windows the worker is placed in
//                a job object that ends it if the host ends.
//   Sandbox      the message-thread supervisor: starts the worker, polls its health, kills a stalled
//                one and restarts it with the same channel, so the audio thread's HostPort stays valid.
//
// Audio-thread rules: HostPort::exchange allocates nothing, takes no lock and makes no blocking
// call. While it waits for the answer it spins on a ring index and reads the monotonic clock; after
// a short spin it yields the time slice. The wait is bounded by the caller's deadline.
//
// What this part does not do (see docs/changes/PLUGIN-SANDBOX-design.md): load a plugin, editor
// windows, parameters and state, latency compensation, or any change to the project file. (An audio frame
// can carry a block's MIDI after its samples: BlockHeader::midiBytes, ChannelConfig::midiBytes.)
#include <algorithm>
#include <atomic>
#include <chrono>
#include <cstdint>
#include <cstring>
#include <memory>
#include <new>
#include <string>
#include <thread>
#include <vector>

#if defined(_WIN32)
 #ifndef NOMINMAX
  #define NOMINMAX
 #endif
 #ifndef WIN32_LEAN_AND_MEAN
  #define WIN32_LEAN_AND_MEAN
 #endif
 #include <windows.h>
#else
 #include <csignal>
 #include <fcntl.h>
 #include <spawn.h>
 #include <sys/mman.h>
 #include <sys/stat.h>
 #include <sys/wait.h>
 #include <unistd.h>
 extern char** environ;
#endif

namespace alien::sandbox {

static_assert(std::atomic<std::uint64_t>::is_always_lock_free, "the rings need lock-free 64-bit atomics");
static_assert(std::atomic<std::uint32_t>::is_always_lock_free, "the header needs lock-free 32-bit atomics");

constexpr std::uint32_t magic = 0x58425341u;      // "ASBX"
constexpr std::uint32_t protocolVersion = 2;   // 2: an audio frame may carry MIDI after its samples
constexpr std::size_t cacheLine = 64;

inline std::int64_t nowMicros() noexcept {
    using namespace std::chrono;
    return duration_cast<microseconds>(steady_clock::now().time_since_epoch()).count();
}

// ---------------------------------------------------------------------------------------------
// Ring: framed, single producer, single consumer. Each frame is a 4-byte length and the payload,
// padded to 8 bytes. The producer owns `head`, the consumer owns `tail`; both only grow.
// ---------------------------------------------------------------------------------------------
struct RingControl {
    alignas(cacheLine) std::atomic<std::uint64_t> head{0};
    alignas(cacheLine) std::atomic<std::uint64_t> tail{0};
};

class Ring {
public:
    Ring() = default;
    Ring(RingControl* control, std::uint8_t* data, std::uint32_t capacity) noexcept : ctl(control), buf(data), cap(capacity) {}

    bool valid() const noexcept { return ctl != nullptr; }
    std::uint32_t capacity() const noexcept { return cap; }
    // Largest payload one frame can carry.
    std::uint32_t maxPayload() const noexcept { return cap > 4 ? cap - 4 : 0; }

    // Producer. False if the frame does not fit right now (or ever, if it is larger than maxPayload).
    bool tryPush(const void* payload, std::uint32_t size) noexcept {
        const std::uint64_t need = frameBytes(size);
        if (need > cap) return false;
        const std::uint64_t head = ctl->head.load(std::memory_order_relaxed);
        const std::uint64_t tail = ctl->tail.load(std::memory_order_acquire);
        if (cap - (head - tail) < need) return false;
        copyIn(head, &size, 4);
        copyIn(head + 4, payload, size);
        ctl->head.store(head + need, std::memory_order_release);
        return true;
    }

    // Consumer. Copies the next frame into `dst` (at most `maxSize` bytes) and sets `size`.
    // False if there is none. A frame larger than `maxSize` is dropped and reported as size 0 with
    // a true result, so one oversize frame cannot jam the ring.
    bool tryPop(void* dst, std::uint32_t maxSize, std::uint32_t& size) noexcept {
        const std::uint64_t tail = ctl->tail.load(std::memory_order_relaxed);
        const std::uint64_t head = ctl->head.load(std::memory_order_acquire);
        if (head == tail) return false;
        std::uint32_t n = 0;
        copyOut(tail, &n, 4);
        if (n > cap || frameBytes(n) > head - tail) { ctl->tail.store(head, std::memory_order_release); size = 0; return true; }   // corrupt frame: resynchronise by discarding what is queued
        if (n <= maxSize) { copyOut(tail + 4, dst, n); size = n; }
        else size = 0;
        ctl->tail.store(tail + frameBytes(n), std::memory_order_release);
        return true;
    }

    bool empty() const noexcept { return ctl->head.load(std::memory_order_acquire) == ctl->tail.load(std::memory_order_acquire); }
    // Only while the other side is known not to be using the ring (worker dead, audio thread out).
    void reset() noexcept { ctl->head.store(0, std::memory_order_relaxed); ctl->tail.store(0, std::memory_order_release); }

    static constexpr std::uint64_t frameBytes(std::uint32_t payload) noexcept { return (4ull + payload + 7ull) & ~7ull; }

private:
    void copyIn(std::uint64_t pos, const void* src, std::uint32_t n) noexcept {
        const std::uint32_t at = static_cast<std::uint32_t>(pos % cap), first = std::min<std::uint32_t>(n, cap - at);
        if (n == 0) return;
        std::memcpy(buf + at, src, first);
        if (first < n) std::memcpy(buf, static_cast<const std::uint8_t*>(src) + first, n - first);
    }
    void copyOut(std::uint64_t pos, void* dst, std::uint32_t n) const noexcept {
        const std::uint32_t at = static_cast<std::uint32_t>(pos % cap), first = std::min<std::uint32_t>(n, cap - at);
        if (n == 0) return;
        std::memcpy(dst, buf + at, first);
        if (first < n) std::memcpy(static_cast<std::uint8_t*>(dst) + first, buf, n - first);
    }
    RingControl* ctl{};
    std::uint8_t* buf{};
    std::uint32_t cap{};
};

// ---------------------------------------------------------------------------------------------
// Shared block layout
// ---------------------------------------------------------------------------------------------
enum class WorkerState : std::uint32_t { starting = 0, ready = 1, exiting = 2 };

struct SharedHeader {
    std::atomic<std::uint32_t> magicWord{0};           // written last by the creator: the block is usable once it reads `magic`
    std::uint32_t version{0};
    std::uint32_t audioCapacity{0}, eventCapacity{0};  // ring sizes in bytes, multiples of 8
    std::uint32_t maxChannels{0}, maxFrames{0};
    std::uint32_t midiCapacity{0};                     // the most MIDI bytes one host->worker audio frame carries after its samples
    alignas(cacheLine) std::atomic<std::uint64_t> hostHeartbeat{0};     // the host raises it; the worker exits if it stops
    alignas(cacheLine) std::atomic<std::uint64_t> workerHeartbeat{0};   // the worker raises it every loop pass
    alignas(cacheLine) std::atomic<std::uint32_t> workerState{static_cast<std::uint32_t>(WorkerState::starting)};
    std::atomic<std::uint32_t> shutdownRequested{0};
    std::atomic<std::uint32_t> generation{0};          // raised each time the supervisor restarts the worker
};

struct ChannelConfig {
    std::uint32_t maxChannels{2};
    std::uint32_t maxFrames{1024};
    std::uint32_t audioBlocks{4};          // how many full blocks each audio ring can hold
    std::uint32_t eventBytes{16 * 1024};
    std::uint32_t midiBytes{0};            // MIDI room per audio block (0: this channel carries no MIDI)
};

struct BlockHeader {
    std::uint32_t sequence{0};
    std::uint16_t channels{0};
    std::uint16_t flags{0};
    std::uint32_t frames{0};
    std::uint32_t midiBytes{0};           // host->worker: bytes of MIDI that follow the samples (0 when none)
};
constexpr std::uint32_t blockBytes(std::uint32_t channels, std::uint32_t frames) noexcept {
    return static_cast<std::uint32_t>(sizeof(BlockHeader)) + channels * frames * 4u;
}

class Channel {
public:
    ~Channel() { closeMapping(); }
    Channel(const Channel&) = delete;
    Channel& operator=(const Channel&) = delete;

    // Creates a new shared block with a name no other process is using.
    static std::unique_ptr<Channel> create(const ChannelConfig& config, std::string& error) {
        if (config.maxChannels == 0 || config.maxChannels > 64 || config.maxFrames == 0 || config.audioBlocks == 0) { error = "invalid channel configuration"; return nullptr; }
        static std::atomic<std::uint32_t> counter{0};
        std::string name = uniqueName(counter.fetch_add(1));
        std::uint32_t audio = round8(blockBytes(config.maxChannels, config.maxFrames) + config.midiBytes + 8) * config.audioBlocks;
        std::uint32_t events = round8(std::max<std::uint32_t>(config.eventBytes, 256));
        auto channel = std::unique_ptr<Channel>(new Channel());
        channel->mapSize = sizeFor(audio, events);
        if (!channel->mapNew(name, error)) return nullptr;
        auto* h = channel->hdr;
        new (h) SharedHeader();                                       // the mapping is zero-filled; construct the atomics properly anyway
        h->version = protocolVersion;
        h->audioCapacity = audio; h->eventCapacity = events;
        h->maxChannels = config.maxChannels; h->maxFrames = config.maxFrames; h->midiCapacity = config.midiBytes;
        channel->layout();
        for (Ring* r : {&channel->hostAudio, &channel->workerAudio, &channel->hostEvents, &channel->workerEvents}) r->reset();
        h->magicWord.store(magic, std::memory_order_release);
        channel->mapName = name;
        return channel;
    }

    // Opens a block the host created (the worker's side).
    static std::unique_ptr<Channel> open(const std::string& name, std::string& error) {
        auto channel = std::unique_ptr<Channel>(new Channel());
        if (!channel->mapExisting(name, error)) return nullptr;
        if (channel->hdr->magicWord.load(std::memory_order_acquire) != magic || channel->hdr->version != protocolVersion) { error = "shared block has the wrong signature or protocol version"; return nullptr; }
        // (Windows reports the mapped size rounded up to a page, so only a too-small block is wrong.)
        if (sizeFor(channel->hdr->audioCapacity, channel->hdr->eventCapacity) > channel->mapSize) { error = "shared block has an unexpected size"; return nullptr; }
        channel->layout();
        channel->mapName = name;
        return channel;
    }

    const std::string& name() const noexcept { return mapName; }
    SharedHeader& header() noexcept { return *hdr; }
    Ring& hostToWorkerAudio() noexcept { return hostAudio; }
    Ring& workerToHostAudio() noexcept { return workerAudio; }
    Ring& hostToWorkerEvents() noexcept { return hostEvents; }
    Ring& workerToHostEvents() noexcept { return workerEvents; }

private:
    Channel() = default;
    static std::uint32_t round8(std::uint32_t v) noexcept { return (v + 7u) & ~7u; }
    // Each ring starts on a cache line, so its capacity is rounded up to a whole number of them.
    static std::size_t ringBytes(std::uint32_t capacity) noexcept { return sizeof(RingControl) + ((static_cast<std::size_t>(capacity) + cacheLine - 1) / cacheLine) * cacheLine; }
    static std::size_t sizeFor(std::uint32_t audio, std::uint32_t events) noexcept {
        return sizeof(SharedHeader) + 2 * ringBytes(audio) + 2 * ringBytes(events);
    }
    void layout() noexcept {
        std::uint8_t* p = static_cast<std::uint8_t*>(base) + sizeof(SharedHeader);
        auto carve = [&](std::uint32_t capacity) { auto* c = reinterpret_cast<RingControl*>(p); Ring r(c, p + sizeof(RingControl), capacity); p += ringBytes(capacity); return r; };
        hostAudio = carve(hdr->audioCapacity); workerAudio = carve(hdr->audioCapacity);
        hostEvents = carve(hdr->eventCapacity); workerEvents = carve(hdr->eventCapacity);
    }
    static std::string uniqueName(std::uint32_t n) {
#if defined(_WIN32)
        const unsigned long pid = GetCurrentProcessId();
        return "Local\\AlienStudioSandbox-" + std::to_string(pid) + "-" + std::to_string(n) + "-" + std::to_string(nowMicros() & 0xffffff);
#else
        return "/alien-sbx-" + std::to_string(static_cast<long>(getpid())) + "-" + std::to_string(n) + "-" + std::to_string(nowMicros() & 0xffffff);
#endif
    }

#if defined(_WIN32)
    static std::wstring wide(const std::string& s) {
        if (s.empty()) return {};
        const int n = MultiByteToWideChar(CP_UTF8, 0, s.data(), static_cast<int>(s.size()), nullptr, 0);
        std::wstring w(static_cast<std::size_t>(n), L'\0');
        MultiByteToWideChar(CP_UTF8, 0, s.data(), static_cast<int>(s.size()), w.data(), n);
        return w;
    }
    bool mapNew(const std::string& name, std::string& error) {
        handle = CreateFileMappingW(INVALID_HANDLE_VALUE, nullptr, PAGE_READWRITE, static_cast<DWORD>(static_cast<std::uint64_t>(mapSize) >> 32), static_cast<DWORD>(mapSize & 0xffffffffu), wide(name).c_str());
        if (!handle) { error = "CreateFileMapping failed (" + std::to_string(GetLastError()) + ")"; return false; }
        if (GetLastError() == ERROR_ALREADY_EXISTS) { error = "shared block name already in use"; CloseHandle(handle); handle = nullptr; return false; }
        return mapView(error);
    }
    bool mapExisting(const std::string& name, std::string& error) {
        handle = OpenFileMappingW(FILE_MAP_ALL_ACCESS, FALSE, wide(name).c_str());
        if (!handle) { error = "OpenFileMapping failed (" + std::to_string(GetLastError()) + ")"; return false; }
        if (!mapViewUnknownSize(error)) return false;
        return true;
    }
    bool mapView(std::string& error) {
        base = MapViewOfFile(handle, FILE_MAP_ALL_ACCESS, 0, 0, mapSize);
        if (!base) { error = "MapViewOfFile failed (" + std::to_string(GetLastError()) + ")"; closeMapping(); return false; }
        hdr = static_cast<SharedHeader*>(base);
        return true;
    }
    bool mapViewUnknownSize(std::string& error) {
        base = MapViewOfFile(handle, FILE_MAP_ALL_ACCESS, 0, 0, 0);
        if (!base) { error = "MapViewOfFile failed (" + std::to_string(GetLastError()) + ")"; closeMapping(); return false; }
        MEMORY_BASIC_INFORMATION info{};
        if (VirtualQuery(base, &info, sizeof info) == 0) { error = "VirtualQuery failed"; closeMapping(); return false; }
        mapSize = info.RegionSize;
        hdr = static_cast<SharedHeader*>(base);
        return true;
    }
    void closeMapping() noexcept {
        if (base) { UnmapViewOfFile(base); base = nullptr; }
        if (handle) { CloseHandle(handle); handle = nullptr; }
        hdr = nullptr;
    }
    HANDLE handle{};
#else
    bool mapNew(const std::string& name, std::string& error) {
        fd = shm_open(name.c_str(), O_CREAT | O_EXCL | O_RDWR, 0600);
        if (fd < 0) { error = "shm_open failed"; return false; }
        if (ftruncate(fd, static_cast<off_t>(mapSize)) != 0) { error = "ftruncate failed"; shm_unlink(name.c_str()); closeMapping(); return false; }
        owner = name;
        return mapView(error);
    }
    bool mapExisting(const std::string& name, std::string& error) {
        fd = shm_open(name.c_str(), O_RDWR, 0600);
        if (fd < 0) { error = "shm_open failed"; return false; }
        struct stat st{};
        if (fstat(fd, &st) != 0) { error = "fstat failed"; closeMapping(); return false; }
        mapSize = static_cast<std::size_t>(st.st_size);
        if (mapSize < sizeof(SharedHeader)) { error = "shared block too small"; closeMapping(); return false; }
        return mapView(error);
    }
    bool mapView(std::string& error) {
        base = mmap(nullptr, mapSize, PROT_READ | PROT_WRITE, MAP_SHARED, fd, 0);
        if (base == MAP_FAILED) { base = nullptr; error = "mmap failed"; closeMapping(); return false; }
        hdr = static_cast<SharedHeader*>(base);
        return true;
    }
    void closeMapping() noexcept {
        if (base) { munmap(base, mapSize); base = nullptr; }
        if (fd >= 0) { close(fd); fd = -1; }
        if (!owner.empty()) { shm_unlink(owner.c_str()); owner.clear(); }
        hdr = nullptr;
    }
    int fd{-1};
    std::string owner;
#endif
    void* base{};
    std::size_t mapSize{};
    SharedHeader* hdr{};
    Ring hostAudio, workerAudio, hostEvents, workerEvents;
    std::string mapName;
};

// ---------------------------------------------------------------------------------------------
// HostPort: the audio thread's side
// ---------------------------------------------------------------------------------------------
class HostPort {
public:
    enum class Result { ok, timedOut, unavailable, tooLarge, queueFull };

    struct Stats { std::uint64_t exchanged{}, dropouts{}, stale{}; };

    explicit HostPort(Channel& c)
        : channel(c),
          outbound(blockBytes(c.header().maxChannels, c.header().maxFrames) + c.header().midiCapacity),
          inbound(blockBytes(c.header().maxChannels, c.header().maxFrames)) {}   // allocated here, off the audio thread

    // The supervisor says whether a worker is up. While false, exchange() outputs silence at once.
    void setAvailable(bool up) noexcept { available.store(up, std::memory_order_seq_cst); }
    bool isAvailable() const noexcept { return available.load(std::memory_order_acquire); }
    // True while the audio thread is inside exchange(); the supervisor waits for false before touching the rings.
    bool busy() const noexcept { return inExchange.load(std::memory_order_seq_cst); }

    // Sends `frames` samples of `inChannels` input, waits up to `waitMicros` for the worker's answer and
    // writes it to `out` (`outChannels` channels). On any failure `out` is silence. Audio thread.
    // `midi` (optional) travels in the same frame as the samples, so the worker sees exactly this block's events.
    // The caller keeps it within midiCapacity(); a larger payload is not sent (the block still is).
    Result exchange(const float* const* in, int inChannels, float* const* out, int outChannels, int frames, std::int64_t waitMicros,
                    const std::uint8_t* midi = nullptr, std::uint32_t midiBytes = 0) noexcept {
        auto silence = [&] { for (int c = 0; c < outChannels; ++c) std::memset(out[c], 0, sizeof(float) * static_cast<std::size_t>(frames)); };
        inExchange.store(true, std::memory_order_seq_cst);
        if (!available.load(std::memory_order_seq_cst)) { inExchange.store(false, std::memory_order_seq_cst); silence(); return Result::unavailable; }
        const Result r = run(in, inChannels, out, outChannels, frames, waitMicros, midi, midiBytes);
        inExchange.store(false, std::memory_order_seq_cst);
        if (r != Result::ok) { silence(); ++stats_.dropouts; } else ++stats_.exchanged;
        return r;
    }

    std::uint32_t midiCapacity() const noexcept { return channel.header().midiCapacity; }

    // Message thread (or any one thread): proves to the worker that the host is alive.
    void beat() noexcept { channel.header().hostHeartbeat.fetch_add(1, std::memory_order_relaxed); }
    // Reads on the audio thread only; the supervisor reads it when the audio thread is idle or accepts a stale value.
    Stats stats() const noexcept { return stats_; }
    // Forget the answers still queued and the sequence in flight: after a worker restart.
    void resetSequence() noexcept { nextSequence = 0; }

private:
    Result run(const float* const* in, int inChannels, float* const* out, int outChannels, int frames, std::int64_t waitMicros,
               const std::uint8_t* midi, std::uint32_t midiBytes) noexcept {
        auto& header = channel.header();
        if (inChannels < 0 || outChannels < 0 || frames <= 0 || static_cast<std::uint32_t>(inChannels) > header.maxChannels || static_cast<std::uint32_t>(outChannels) > header.maxChannels || static_cast<std::uint32_t>(frames) > header.maxFrames) return Result::tooLarge;
        const std::uint32_t sequence = ++nextSequence;
        BlockHeader bh;
        bh.sequence = sequence; bh.channels = static_cast<std::uint16_t>(inChannels); bh.frames = static_cast<std::uint32_t>(frames);
        if (midi == nullptr || midiBytes > header.midiCapacity) midiBytes = 0;
        bh.midiBytes = midiBytes;
        std::memcpy(outbound.data(), &bh, sizeof bh);
        float* samples = reinterpret_cast<float*>(outbound.data() + sizeof bh);
        for (int c = 0; c < inChannels; ++c) std::memcpy(samples + static_cast<std::size_t>(c) * static_cast<std::size_t>(frames), in[c], sizeof(float) * static_cast<std::size_t>(frames));
        const std::uint32_t sampleEnd = blockBytes(static_cast<std::uint32_t>(inChannels), static_cast<std::uint32_t>(frames));
        if (midiBytes > 0) std::memcpy(outbound.data() + sampleEnd, midi, midiBytes);
        if (!channel.hostToWorkerAudio().tryPush(outbound.data(), sampleEnd + midiBytes)) return Result::queueFull;

        const std::int64_t deadline = nowMicros() + waitMicros;
        int spins = 0;
        for (;;) {
            std::uint32_t size = 0;
            if (channel.workerToHostAudio().tryPop(inbound.data(), static_cast<std::uint32_t>(inbound.size()), size)) {
                BlockHeader got;
                if (size >= sizeof got) std::memcpy(&got, inbound.data(), sizeof got);
                else got.sequence = 0;
                if (size >= sizeof got && got.sequence == sequence && got.frames == static_cast<std::uint32_t>(frames) && got.channels <= header.maxChannels && size >= blockBytes(got.channels, got.frames)) {
                    const float* answer = reinterpret_cast<const float*>(inbound.data() + sizeof got);
                    for (int c = 0; c < outChannels; ++c) {
                        if (c < got.channels) std::memcpy(out[c], answer + static_cast<std::size_t>(c) * static_cast<std::size_t>(frames), sizeof(float) * static_cast<std::size_t>(frames));
                        else std::memset(out[c], 0, sizeof(float) * static_cast<std::size_t>(frames));
                    }
                    return Result::ok;
                }
                ++stats_.stale;           // an answer to an earlier block that arrived late: discard it
                continue;
            }
            if (nowMicros() >= deadline) return Result::timedOut;
            if (++spins > 200) std::this_thread::yield();
        }
    }

    Channel& channel;
    std::vector<std::uint8_t> outbound, inbound;
    std::atomic<bool> available{false}, inExchange{false};
    std::uint32_t nextSequence{0};
    Stats stats_;
};

// ---------------------------------------------------------------------------------------------
// WorkerPort: the worker process's side
// ---------------------------------------------------------------------------------------------
class WorkerPort {
public:
    explicit WorkerPort(Channel& c)
        : channel(c), buffer(blockBytes(c.header().maxChannels, c.header().maxFrames) + c.header().midiCapacity), reply(blockBytes(c.header().maxChannels, c.header().maxFrames)) {}

    struct Block { std::uint32_t sequence{}, channels{}, frames{}; const float* samples{}; const std::uint8_t* midi{}; std::uint32_t midiBytes{}; };   // planar: channel c starts at samples + c * frames

    void setState(WorkerState s) noexcept { channel.header().workerState.store(static_cast<std::uint32_t>(s), std::memory_order_release); }
    void beat() noexcept { channel.header().workerHeartbeat.fetch_add(1, std::memory_order_relaxed); }
    bool shutdownRequested() const noexcept { return channel.header().shutdownRequested.load(std::memory_order_acquire) != 0; }
    std::uint64_t hostBeat() const noexcept { return channel.header().hostHeartbeat.load(std::memory_order_relaxed); }

    // The next block from the host, or false if none is waiting. The samples stay valid until the next call.
    bool next(Block& block) noexcept {
        std::uint32_t size = 0;
        while (channel.hostToWorkerAudio().tryPop(buffer.data(), static_cast<std::uint32_t>(buffer.size()), size)) {
            BlockHeader bh;
            if (size < sizeof bh) continue;
            std::memcpy(&bh, buffer.data(), sizeof bh);
            const std::uint32_t sampleEnd = blockBytes(bh.channels, bh.frames);
            if (size < sampleEnd || bh.midiBytes > size - sampleEnd) continue;
            block = {bh.sequence, bh.channels, bh.frames, reinterpret_cast<const float*>(buffer.data() + sizeof bh),
                     bh.midiBytes > 0 ? buffer.data() + sampleEnd : nullptr, bh.midiBytes};
            return true;
        }
        return false;
    }
    // Answers a block. `samples` is planar like the input.
    bool respond(std::uint32_t sequence, std::uint32_t channels, std::uint32_t frames, const float* samples) noexcept {
        if (channels > channel.header().maxChannels || frames > channel.header().maxFrames) return false;
        BlockHeader bh; bh.sequence = sequence; bh.channels = static_cast<std::uint16_t>(channels); bh.frames = frames;
        std::memcpy(reply.data(), &bh, sizeof bh);
        std::memcpy(reply.data() + sizeof bh, samples, sizeof(float) * static_cast<std::size_t>(channels) * frames);
        return channel.workerToHostAudio().tryPush(reply.data(), blockBytes(channels, frames));
    }

private:
    Channel& channel;
    std::vector<std::uint8_t> buffer, reply;
};

// ---------------------------------------------------------------------------------------------
// Watchdog: the health rules, with time passed in so they are tested without waiting.
// ---------------------------------------------------------------------------------------------
enum class Health { starting, healthy, stalled, dead };

struct WatchdogLimits {
    std::int64_t startMillis{5000};     // a worker that has not shown a first heartbeat by now is stalled
    std::int64_t stallMillis{1000};     // a running worker whose heartbeat has not moved for this long is stalled
};

class Watchdog {
public:
    explicit Watchdog(WatchdogLimits l = {}) : limits(l) {}
    // Call when a worker is started.
    void restart(std::int64_t nowMillis) noexcept { startedAt = nowMillis; lastBeat = 0; lastChange = nowMillis; seenBeat = false; }
    Health observe(std::uint64_t heartbeat, bool processAlive, std::int64_t nowMillis) noexcept {
        if (!processAlive) return Health::dead;
        if (heartbeat != lastBeat) { lastBeat = heartbeat; lastChange = nowMillis; seenBeat = true; }
        if (!seenBeat) return nowMillis - startedAt > limits.startMillis ? Health::stalled : Health::starting;
        return nowMillis - lastChange > limits.stallMillis ? Health::stalled : Health::healthy;
    }
private:
    WatchdogLimits limits;
    std::int64_t startedAt{0}, lastChange{0};
    std::uint64_t lastBeat{0};
    bool seenBeat{false};
};

// ---------------------------------------------------------------------------------------------
// WorkerProcess
// ---------------------------------------------------------------------------------------------
class WorkerProcess {
public:
    WorkerProcess() = default;
    ~WorkerProcess() { terminate(); release(); }
    WorkerProcess(const WorkerProcess&) = delete;
    WorkerProcess& operator=(const WorkerProcess&) = delete;

    // Starts `executable` with `arguments` (no shell; arguments are passed as they are).
    bool start(const std::string& executable, const std::vector<std::string>& arguments, std::string& error) {
        terminate(); release();
#if defined(_WIN32)
        // The worker must never wait for someone to click a system error dialog: nobody may be there.
        std::wstring command = quote(wide(executable));
        for (const auto& a : arguments) command += L" " + quote(wide(a));
        STARTUPINFOW si{}; si.cb = sizeof si;
        PROCESS_INFORMATION pi{};
        if (!CreateProcessW(nullptr, command.data(), nullptr, nullptr, FALSE, CREATE_NO_WINDOW | CREATE_SUSPENDED | CREATE_BREAKAWAY_FROM_JOB, nullptr, nullptr, &si, &pi)) {
            // The host may itself be inside a job that forbids breakaway; start inside it instead.
            if (!CreateProcessW(nullptr, command.data(), nullptr, nullptr, FALSE, CREATE_NO_WINDOW | CREATE_SUSPENDED, nullptr, nullptr, &si, &pi)) { error = "CreateProcess failed (" + std::to_string(GetLastError()) + ")"; return false; }
        }
        if (HANDLE job = killOnCloseJob()) AssignProcessToJobObject(job, pi.hProcess);   // best effort: ends the worker if the host ends
        ResumeThread(pi.hThread);
        CloseHandle(pi.hThread);
        process = pi.hProcess;
        return true;
#else
        std::vector<char*> argv;
        std::vector<std::string> copy;
        copy.push_back(executable);
        for (const auto& a : arguments) copy.push_back(a);
        for (auto& s : copy) argv.push_back(s.data());
        argv.push_back(nullptr);
        pid_t p = 0;
        if (posix_spawn(&p, executable.c_str(), nullptr, nullptr, argv.data(), environ) != 0) { error = "posix_spawn failed"; return false; }
        child = p; running = true;
        return true;
#endif
    }

    bool isAlive() noexcept {
#if defined(_WIN32)
        return process && WaitForSingleObject(process, 0) == WAIT_TIMEOUT;
#else
        if (!running) return false;
        int status = 0;
        const pid_t r = waitpid(child, &status, WNOHANG);
        if (r == 0) return true;
        running = false; exit = decode(status);
        return false;
#endif
    }
    // Ends the worker now. Safe to call when it is already gone.
    void terminate() noexcept {
#if defined(_WIN32)
        if (process && WaitForSingleObject(process, 0) == WAIT_TIMEOUT) { TerminateProcess(process, 1); WaitForSingleObject(process, 2000); }
#else
        if (running) { kill(child, SIGKILL); int status = 0; waitpid(child, &status, 0); running = false; exit = decode(status); }
#endif
    }
    // Waits for the worker to exit on its own; false if it is still running after `millis`.
    bool waitForExit(int millis) noexcept {
        const std::int64_t end = nowMicros() + static_cast<std::int64_t>(millis) * 1000;
        while (isAlive()) { if (nowMicros() >= end) return false; std::this_thread::sleep_for(std::chrono::milliseconds(1)); }
        return true;
    }
    // Windows: the exit code (0xC0000005 for an access violation). Elsewhere: 128 + signal for a signal.
    long exitCode() noexcept {
#if defined(_WIN32)
        DWORD code = 0;
        if (process && GetExitCodeProcess(process, &code) && code != STILL_ACTIVE) return static_cast<long>(code);
        return -1;
#else
        isAlive();
        return exit;
#endif
    }

private:
    void release() noexcept {
#if defined(_WIN32)
        if (process) { CloseHandle(process); process = nullptr; }
#endif
    }
#if defined(_WIN32)
    static std::wstring wide(const std::string& s) {
        if (s.empty()) return {};
        const int n = MultiByteToWideChar(CP_UTF8, 0, s.data(), static_cast<int>(s.size()), nullptr, 0);
        std::wstring w(static_cast<std::size_t>(n), L'\0');
        MultiByteToWideChar(CP_UTF8, 0, s.data(), static_cast<int>(s.size()), w.data(), n);
        return w;
    }
    static std::wstring quote(const std::wstring& arg) {
        std::wstring out = L"\"";
        std::size_t backslashes = 0;
        for (wchar_t ch : arg) {
            if (ch == L'\\') { ++backslashes; continue; }
            if (ch == L'"') { out.append(backslashes * 2 + 1, L'\\'); out += L'"'; }
            else { out.append(backslashes, L'\\'); out += ch; }
            backslashes = 0;
        }
        out.append(backslashes * 2, L'\\');
        out += L'"';
        return out;
    }
    static HANDLE killOnCloseJob() {
        static HANDLE job = [] {
            HANDLE j = CreateJobObjectW(nullptr, nullptr);
            if (!j) return static_cast<HANDLE>(nullptr);
            JOBOBJECT_EXTENDED_LIMIT_INFORMATION info{};
            info.BasicLimitInformation.LimitFlags = JOB_OBJECT_LIMIT_KILL_ON_JOB_CLOSE;
            SetInformationJobObject(j, JobObjectExtendedLimitInformation, &info, sizeof info);
            return j;
        }();
        return job;
    }
    HANDLE process{};
#else
    static long decode(int status) noexcept { return WIFEXITED(status) ? WEXITSTATUS(status) : (WIFSIGNALED(status) ? 128 + WTERMSIG(status) : -1); }
    pid_t child{};
    bool running{false};
    long exit{-1};
#endif
};

// ---------------------------------------------------------------------------------------------
// Sandbox: the message-thread supervisor
// ---------------------------------------------------------------------------------------------
class Sandbox {
public:
    struct Settings {
        ChannelConfig channel;
        WatchdogLimits watchdog;
        std::string executable;                      // the worker program
        std::vector<std::string> arguments;          // before the channel name, which is appended last
    };
    struct Counters { int starts{}, crashes{}, stalls{}, restarts{}; long lastExitCode{-1}; };

    Sandbox() = default;
    ~Sandbox() { stop(); }

    bool start(const Settings& s, std::string& error) {
        settings = s;
        channel = Channel::create(s.channel, error);
        if (!channel) return false;
        port = std::make_unique<HostPort>(*channel);
        watchdog = Watchdog(s.watchdog);
        return launch(error, nowMillis());
    }

    // The clock poll() and start() expect.
    static std::int64_t nowMillis() { return nowMicros() / 1000; }

    // The audio thread's handle. Valid between start() and the destructor, and across restarts.
    HostPort* hostPort() noexcept { return port.get(); }
    Channel* sharedChannel() noexcept { return channel.get(); }
    const Counters& counters() const noexcept { return count; }
    bool workerAlive() noexcept { return process.isAlive(); }
    bool workerReady() const noexcept { return channel && channel->header().workerState.load(std::memory_order_acquire) == static_cast<std::uint32_t>(WorkerState::ready); }

    // Message thread: typed control frames on the event rings (see SandboxProtocol.h).
    bool tryPushHostEvent(const void* payload, std::uint32_t size) noexcept {
        return channel && channel->hostToWorkerEvents().tryPush(payload, size);
    }
    bool tryPopWorkerEvent(void* dst, std::uint32_t maxSize, std::uint32_t& size) noexcept {
        return channel && channel->workerToHostEvents().tryPop(dst, maxSize, size);
    }

    // Message thread, about every 50 ms. Beats for the host, judges the worker, and restarts it if it died or stalled.
    // Returns the health it saw before acting.
    Health poll(std::int64_t nowMillis, bool restartIfFailed = true) {
        if (!channel) return Health::dead;
        port->beat();
        const Health h = watchdog.observe(channel->header().workerHeartbeat.load(std::memory_order_relaxed), process.isAlive(), nowMillis);
        if (h == Health::healthy && workerReady()) port->setAvailable(true);
        if (h == Health::dead || h == Health::stalled) {
            port->setAvailable(false);
            if (h == Health::dead) { ++count.crashes; count.lastExitCode = process.exitCode(); }
            else { ++count.stalls; process.terminate(); count.lastExitCode = process.exitCode(); }
            if (restartIfFailed) { std::string error; ++count.restarts; launch(error, nowMillis); }
        }
        return h;
    }

    void stop() {
        if (!channel) return;
        port->setAvailable(false);
        channel->header().shutdownRequested.store(1, std::memory_order_release);
        if (!process.waitForExit(1000)) process.terminate();
        waitForAudioThread();
        port.reset();
        channel.reset();
    }

private:
    bool launch(std::string& error, std::int64_t nowMillis) {
        port->setAvailable(false);
        waitForAudioThread();                         // the audio thread is out of exchange() and sees "unavailable" from now on
        auto& h = channel->header();
        for (Ring* r : {&channel->hostToWorkerAudio(), &channel->workerToHostAudio(), &channel->hostToWorkerEvents(), &channel->workerToHostEvents()}) r->reset();
        port->resetSequence();
        h.workerHeartbeat.store(0, std::memory_order_relaxed);
        h.workerState.store(static_cast<std::uint32_t>(WorkerState::starting), std::memory_order_release);
        h.shutdownRequested.store(0, std::memory_order_release);
        h.generation.fetch_add(1, std::memory_order_relaxed);
        std::vector<std::string> args = settings.arguments;
        args.push_back(channel->name());
        if (!process.start(settings.executable, args, error)) return false;
        ++count.starts;
        watchdog.restart(nowMillis);
        return true;
    }
    void waitForAudioThread() const {
        const std::int64_t end = nowMicros() + 2'000'000;
        while (port->busy() && nowMicros() < end) std::this_thread::yield();
    }

    Settings settings;
    std::unique_ptr<Channel> channel;
    std::unique_ptr<HostPort> port;
    WorkerProcess process;
    Watchdog watchdog;
    Counters count;
};

} // namespace alien::sandbox
