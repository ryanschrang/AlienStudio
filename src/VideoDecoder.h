#pragma once
#include <algorithm>
#include <atomic>
#include <chrono>
#include <cmath>
#include <condition_variable>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <list>
#include <memory>
#include <mutex>
#include <thread>
#include <vector>

// PARITY-43: frames of the reference video, decoded on a thread of their own with
// a bounded cache. The message thread asks for a time and takes what is ready;
// neither call waits for a decode, and the audio thread never comes here.
namespace alien::video {

struct Frame {
    int width{}, height{};
    std::vector<std::uint8_t> bgra;   // width * height * 4, top row first
    double time{}, duration{};        // shown from `time` for `duration` seconds
};
struct Info { int width{}, height{}; double duration{}, framesPerSecond{}; };

// One open video file. Made, used and destroyed on the decoder's thread.
struct FrameSource {
    virtual ~FrameSource() = default;
    virtual Info info() const = 0;
    // The frame on screen at `seconds`, or nullptr when there is none or `cancel` was set.
    virtual std::shared_ptr<Frame> read(double seconds, const std::atomic<bool>& cancel) = 0;
};

class Decoder {
public:
    using Factory = std::function<std::unique_ptr<FrameSource>()>;
    static constexpr int readAhead = 6;

    Decoder(Factory open, std::size_t maxCacheBytes)
        : limit(maxCacheBytes), worker([this, make = std::move(open)] { run(make); }) {}
    ~Decoder() {
        cancel.store(true);
        { std::lock_guard lock(mutex); ++generation; }
        changed.notify_all();
        worker.join();
    }
    Decoder(const Decoder&) = delete;
    Decoder& operator=(const Decoder&) = delete;

    // The time the preview wants now. Only the newest request is decoded.
    void request(double seconds) {
        if (!std::isfinite(seconds)) return;
        { std::lock_guard lock(mutex); wanted = seconds; ++generation; }
        changed.notify_all();
    }
    // The cached frame on screen at `seconds`, or nullptr while it is not decoded.
    std::shared_ptr<const Frame> frame(double seconds) const {
        std::lock_guard lock(mutex);
        return find(seconds);
    }
    Info info() const { std::lock_guard lock(mutex); return opened; }
    bool failed() const noexcept { return broken.load(); }
    std::size_t cacheBytes() const { std::lock_guard lock(mutex); return bytes; }

private:
    static bool covers(const Frame& f, double t) noexcept { return t >= f.time - 1e-6 && t < f.time + f.duration - 1e-6; }
    std::shared_ptr<const Frame> find(double seconds) const {
        for (const auto& f : cache) if (covers(*f, seconds)) return f;
        return nullptr;
    }
    void keep(std::shared_ptr<Frame> f) {
        std::lock_guard lock(mutex);
        const auto size = f->bgra.size();
        if (size > limit) { broken.store(true); return; }
        while (bytes + size > limit && !cache.empty()) { bytes -= cache.back()->bgra.size(); cache.pop_back(); }
        bytes += size;
        cache.push_front(std::move(f));
    }
    void run(const Factory& make) {
        auto source = make();
        if (source == nullptr) { broken.store(true); return; }
        { std::lock_guard lock(mutex); opened = source->info(); }
        std::uint64_t seen = 0;
        while (!cancel.load()) {
            double at{};
            {
                std::unique_lock lock(mutex);
                changed.wait(lock, [&] { return generation != seen || cancel.load(); });
                seen = generation; at = wanted;
            }
            // The wanted frame first, then a few after it unless a newer request comes in.
            for (int ahead = 0; ahead <= readAhead && !cancel.load(); ++ahead) {
                std::shared_ptr<const Frame> have;
                double length{};
                {
                    std::lock_guard lock(mutex);
                    if (generation != seen) break;
                    have = find(at); length = opened.duration;
                }
                if (have == nullptr) {
                    if (at < 0.0 || (length > 0.0 && at >= length)) break;
                    auto next = source->read(at, cancel);
                    if (next == nullptr) break;
                    have = next;
                    keep(std::move(next));
                }
                // Half a frame into the next one; never fill more than half the cache ahead.
                at = have->time + have->duration * 1.5;
                if (static_cast<std::size_t>(ahead + 2) * have->bgra.size() > limit / 2) break;
            }
        }
    }

    const std::size_t limit;
    mutable std::mutex mutex;
    std::condition_variable changed;
    std::list<std::shared_ptr<const Frame>> cache;   // newest first
    std::size_t bytes{};
    double wanted{};
    std::uint64_t generation{};
    Info opened{};
    std::atomic<bool> cancel{false}, broken{false};
    std::thread worker;   // last: it starts once everything above exists
};

} // namespace alien::video
