#pragma once
// PARITY-16: a window of a streamed (disk-read) audio file that the audio thread can read at any position, so Live Stretch
// and Live Re-Pitch can play audio that is too long to hold in memory. The audio thread says where it is reading (want) and copies frames
// out (read); a service thread keeps a few seconds around that position loaded. Neither side blocks or allocates on the
// audio thread: a frame the window does not hold yet reads as silence and is counted, and the stretch carries on.
#include "DiskAudioStream.h"
#include <algorithm>
#include <array>
#include <atomic>
#include <chrono>
#include <cstdint>
#include <memory>
#include <mutex>
#include <thread>
#include <vector>

namespace alien {

class StreamWindow {
public:
    static constexpr double seconds = 4.0;          // how much source one fill loads
    static constexpr double behindSeconds = 0.5;    // of that, how much lies behind the wanted position
    static constexpr double aheadSeconds = 1.5;     // the audio thread needs at least this much ahead before a refill

    // Message thread. Null when the file cannot be opened.
    static std::shared_ptr<StreamWindow> make(std::shared_ptr<const DiskAudioFile> file) {
        if (!file || !file->valid() || !(file->sampleRate >= 8000.0)) return {};
        auto reader = file->open();
        if (!reader) return {};
        return std::shared_ptr<StreamWindow>(new StreamWindow(std::move(file), std::move(reader)));
    }

    // Audio thread: the frame the stretcher is about to read from, and whether it is working towards the file's start
    // (a reversed clip), so the window keeps most of what it loads behind that frame.
    void want(std::int64_t frame, bool towardsStart = false) noexcept {
        backwards.store(towardsStart, std::memory_order_relaxed);
        wanted.store(frame, std::memory_order_relaxed);
    }

    // Audio thread: read() for a reversed clip; the next reads will lie before this one.
    void readBackwards(std::int64_t start, int count, float* left, float* right) noexcept {
        read(start, count, left, right, true);
    }

    // Audio thread: `count` frames from `start` into both outputs; what the window does not hold reads as silence.
    void read(std::int64_t start, int count, float* left, float* right, bool towardsStart = false) noexcept {
        want(start, towardsStart);
        if (onReader) service();
        std::fill(left, left + count, 0.0f);
        std::fill(right, right + count, 0.0f);
        for (int attempt = 0; attempt < 2; ++attempt) {
            const int index = front.load(std::memory_order_seq_cst);
            if (index < 0) break;
            busy.store(index, std::memory_order_seq_cst);
            if (front.load(std::memory_order_seq_cst) != index) continue;   // replaced while we claimed it: take the new one
            const auto& block = blocks[static_cast<std::size_t>(index)];
            const auto from = std::max(start, block.start), to = std::min(start + count, block.start + block.count);
            if (to > from) {
                const auto n = static_cast<std::size_t>(to - from);
                std::copy_n(block.left.begin() + (from - block.start), n, left + (from - start));
                std::copy_n(block.right.begin() + (from - block.start), n, right + (from - start));
            }
            busy.store(-1, std::memory_order_seq_cst);
            if (to - from < count) misses.fetch_add(1, std::memory_order_relaxed);
            return;
        }
        busy.store(-1, std::memory_order_seq_cst);
        misses.fetch_add(1, std::memory_order_relaxed);
    }
    // Reads that found part of what they asked for missing (a window still filling, or a seek past it).
    std::uint64_t missedReads() const noexcept { return misses.load(std::memory_order_relaxed); }
    bool ready() const noexcept { return front.load(std::memory_order_acquire) >= 0; }

    // Before the window is shared: the thread that reads it also loads it, so an offline render, which runs faster than
    // the service thread can follow, never finds a gap. Reading then blocks on the disk.
    void loadOnReader() noexcept { onReader = true; }
    // True once the file could not be read.
    bool failed() const noexcept { return broken.load(std::memory_order_relaxed); }

    // Service thread (or the reading one, after loadOnReader): reloads the window when the wanted position is not well inside it. True when it read the disk.
    bool service() {
        const auto at = wanted.load(std::memory_order_relaxed);
        const bool reverse = backwards.load(std::memory_order_relaxed);
        // What must lie each side of the wanted frame: a little on the side already played, more on the side coming.
        const auto played = static_cast<std::int64_t>(0.1 * file->sampleRate), coming = static_cast<std::int64_t>(aheadSeconds * file->sampleRate);
        const auto before = reverse ? coming : played, after = reverse ? played : coming;
        const int current = front.load(std::memory_order_seq_cst);
        if (current >= 0) {
            const auto& block = blocks[static_cast<std::size_t>(current)];
            const bool endOfFile = block.start + block.count >= file->frames;
            if ((at - before >= block.start || block.start == 0) && at >= block.start
                && (at + after <= block.start + block.count || endOfFile) && (at <= block.start + block.count || endOfFile)) return false;
            if (at < 0 && block.start == 0) return false;
        }
        const auto span = static_cast<std::int64_t>(seconds * file->sampleRate);
        const auto lead = static_cast<std::int64_t>((reverse ? seconds - behindSeconds : behindSeconds) * file->sampleRate);
        const auto start = std::clamp<std::int64_t>(at - lead, 0, std::max<std::int64_t>(0, file->frames - 1));
        const auto count = static_cast<int>(std::min<std::int64_t>(span, file->frames - start));
        if (count <= 0) return false;
        int target = 0;
        const int inUse = busy.load(std::memory_order_seq_cst);
        while (target == current || target == inUse) ++target;   // three blocks: one is always free
        auto& block = blocks[static_cast<std::size_t>(target)];
        if (!reader->read(start, block.left.data(), file->channels == 2 ? block.right.data() : nullptr, count)) { broken.store(true, std::memory_order_relaxed); return false; }
        if (file->channels != 2) std::copy_n(block.left.begin(), count, block.right.begin());
        block.start = start; block.count = count;
        front.store(target, std::memory_order_seq_cst);
        return true;
    }

private:
    StreamWindow(std::shared_ptr<const DiskAudioFile> source, std::unique_ptr<DiskAudioReader> opened)
        : file(std::move(source)), reader(std::move(opened)) {
        const auto span = static_cast<std::size_t>(seconds * file->sampleRate) + 16;
        for (auto& block : blocks) { block.left.assign(span, 0.0f); block.right.assign(span, 0.0f); }
    }
    struct Block { std::int64_t start{}, count{}; std::vector<float> left, right; };
    std::shared_ptr<const DiskAudioFile> file;
    std::unique_ptr<DiskAudioReader> reader;   // service thread only
    std::array<Block, 3> blocks;
    std::atomic<int> front{-1}, busy{-1};
    std::atomic<std::int64_t> wanted{0};
    std::atomic<bool> backwards{false}, broken{false};
    bool onReader{};   // set before the window is shared
    std::atomic<std::uint64_t> misses{0};
};

// One thread that keeps every registered window filled. The audio thread never touches it.
class StreamWindowService {
public:
    StreamWindowService() : worker([this] { run(); }) {}
    ~StreamWindowService() { stopping.store(true); worker.join(); }
    StreamWindowService(const StreamWindowService&) = delete;
    StreamWindowService& operator=(const StreamWindowService&) = delete;

    // Message thread. A window created through the service is serviced until the returned pointer is released.
    // It loads around `frame` first (`towardsStart` as in want()).
    std::shared_ptr<StreamWindow> open(std::shared_ptr<const DiskAudioFile> file, std::int64_t frame = 0, bool towardsStart = false) {
        auto window = StreamWindow::make(std::move(file));
        if (!window) return {};
        window->want(frame, towardsStart);
        if (deterministic) { window->loadOnReader(); return window; }
        std::lock_guard lock(mutex);
        windows.push_back(window);
        return window;
    }
    // Message thread, before any window is opened: windows opened from now on are loaded by the thread that reads them
    // (offline rendering, as DiskAudioStreamService::setDeterministic).
    void setDeterministic() noexcept { deterministic = true; }
    bool isDeterministic() const noexcept { return deterministic; }

private:
    bool deterministic{};   // message thread
    void run() {
        std::vector<std::shared_ptr<StreamWindow>> work;
        while (!stopping.load()) {
            bool busyNow = false;
            {
                std::lock_guard lock(mutex);
                std::erase_if(windows, [](const std::weak_ptr<StreamWindow>& w) { return w.expired(); });
                work.clear();
                for (auto& w : windows) if (auto strong = w.lock()) work.push_back(std::move(strong));
            }
            for (auto& window : work) busyNow = window->service() || busyNow;
            work.clear();
            if (!busyNow) std::this_thread::sleep_for(std::chrono::milliseconds(3));
        }
    }
    std::mutex mutex;
    std::vector<std::weak_ptr<StreamWindow>> windows;
    std::atomic<bool> stopping{false};
    std::thread worker;
};

} // namespace alien
