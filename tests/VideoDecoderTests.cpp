// PARITY-43: the background video decoder, driven by a fake frame source: requests never block,
// the newest wins, the cache stays inside its limit, and closing cancels a decode in progress.
#include "VideoDecoder.h"
#include <cstdlib>
#include <iostream>

using namespace alien::video;
using namespace std::chrono_literals;

namespace {
void require(bool ok, const char* what) {
    if (!ok) { std::cerr << "FAILED: " << what << '\n'; std::exit(1); }
}
template <class Test> bool eventually(Test test) {
    for (int i = 0; i < 600; ++i) { if (test()) return true; std::this_thread::sleep_for(5ms); }
    return false;
}

struct Counters { std::atomic<int> reads{0}, cancelled{0}; std::atomic<int> delayMs{0}; std::atomic<bool> stuck{false}; };

// Ten seconds of 25 fps, each frame 4000 bytes.
struct FakeSource : FrameSource {
    Counters& count;
    explicit FakeSource(Counters& c) : count(c) {}
    Info info() const override { return {40, 25, 10.0, 25.0}; }
    std::shared_ptr<Frame> read(double seconds, const std::atomic<bool>& cancel) override {
        ++count.reads;
        const auto until = std::chrono::steady_clock::now() + std::chrono::milliseconds(count.delayMs.load());
        while (count.stuck.load() || std::chrono::steady_clock::now() < until) {
            if (cancel.load()) { ++count.cancelled; return nullptr; }
            std::this_thread::sleep_for(1ms);
        }
        if (seconds < 0 || seconds >= 10.0) return nullptr;
        auto frame = std::make_shared<Frame>();
        frame->width = 40; frame->height = 25; frame->bgra.assign(40 * 25 * 4, 0);
        frame->time = std::floor(seconds * 25.0 + 1e-6) / 25.0; frame->duration = 1.0 / 25.0;
        return frame;
    }
};
auto factory(Counters& c) { return [&c]() -> std::unique_ptr<FrameSource> { return std::make_unique<FakeSource>(c); }; }
bool covers(const std::shared_ptr<const Frame>& f, double t) { return f && t >= f->time - 1e-9 && t < f->time + f->duration; }
}

int main() {
    {   // a request returns at once and the frame follows
        Counters count; count.delayMs = 150;
        Decoder decoder(factory(count), 1 << 20);
        const auto before = std::chrono::steady_clock::now();
        decoder.request(2.0);
        require(std::chrono::steady_clock::now() - before < 100ms, "asking for a frame does not wait for the decode");
        require(eventually([&] { return covers(decoder.frame(2.0), 2.0); }), "the frame arrives");
        require(decoder.info().duration == 10.0, "the video's length is known once open");
    }
    {   // memory stays bounded however far playback runs
        Counters count;
        Decoder decoder(factory(count), 10 * 4000);
        for (int i = 0; i < 200; ++i) {
            const double t = i / 25.0;
            decoder.request(t);
            require(eventually([&] { return covers(decoder.frame(t), t); }), "each frame arrives in order");
            require(decoder.cacheBytes() <= 10 * 4000, "the cache keeps to its limit");
        }
        const int reads = count.reads;
        decoder.request(199 / 25.0);
        std::this_thread::sleep_for(50ms);
        require(count.reads <= reads + 8, "a cached frame is not decoded again (only read ahead)");
    }
    {   // scrubbing: a slow decoder skips to the newest request
        Counters count; count.delayMs = 40;
        Decoder decoder(factory(count), 1 << 20);
        for (int i = 0; i < 100; ++i) decoder.request(i / 20.0);
        require(eventually([&] { return covers(decoder.frame(99 / 20.0), 99 / 20.0); }), "the last position is shown");
        require(count.reads < 25, "positions passed over were not all decoded");
    }
    {   // past the end: nothing new, and the worker does not spin on it
        Counters count;
        Decoder decoder(factory(count), 1 << 20);
        decoder.request(50.0);
        std::this_thread::sleep_for(80ms);
        require(!decoder.frame(50.0) && count.reads <= 1, "a time with no frame is asked for once");
    }
    {   // closing cancels a decode that would never finish
        Counters count; count.stuck = true;
        auto decoder = std::make_unique<Decoder>(factory(count), 1 << 20);
        decoder->request(1.0);
        require(eventually([&] { return count.reads.load() == 1; }), "decoding");
        const auto before = std::chrono::steady_clock::now();
        decoder.reset();
        require(std::chrono::steady_clock::now() - before < 1s && count.cancelled == 1, "close cancels and joins");
    }
    {   // a file that cannot be opened reports it
        Decoder decoder([]() -> std::unique_ptr<FrameSource> { return nullptr; }, 1 << 20);
        require(eventually([&] { return decoder.failed(); }), "a source that will not open is reported");
    }
    std::cout << "PASS: video decoder\n";
    return 0;
}
