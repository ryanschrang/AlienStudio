#pragma once
#include "RecordingQueue.h"
#include <juce_core/juce_core.h>
#include <algorithm>
#include <atomic>
#include <chrono>
#include <cstdint>
#include <functional>

namespace alien {
// Real-time export (hardware bounce). The live engine copies each block of its finished stereo mix into `queue` from the
// audio callback (ToneEngine::bounce); the export on a worker thread takes the blocks out in order. The queue holds a
// fixed amount of memory and never blocks the callback: a worker that falls behind seals it, and the export fails.
class RealtimeBounce {
public:
    explicit RealtimeBounce(double rate, std::size_t bufferFrames = RecordingQueue::defaultCapacity) : queue(rate, 2, bufferFrames) {}
    RecordingQueue queue;
    // The device's dropout count, when it reports one. A change while the export runs means audio was lost.
    std::function<std::int64_t()> dropouts;
    // How long the worker waits for a block before it decides the device has stalled.
    std::chrono::milliseconds stallLimit{5000};

    // Remember the dropout count the export starts from.
    void begin() { startDropouts = dropouts ? dropouts() : 0; }

    // Worker thread only. Fills `count` frames of both channels of `out`, waiting for the audio callback to deliver them.
    // Returns false with `why` set when the export cannot continue; `cancelled` ends the wait with `cancelMessage`.
    bool pull(float* const* out, int count, const std::atomic<bool>& cancelled, const juce::String& cancelMessage, juce::String& why) {
        int got = 0;
        auto lastProgress = std::chrono::steady_clock::now();
        while (got < count) {
            const bool moved = queue.drain([&](const float* const* data, int, int n) {
                std::copy_n(data[0], n, out[0] + got);
                std::copy_n(data[1], n, out[1] + got);
                got += n;
                return true;
            }, count - got);
            if (moved) { lastProgress = std::chrono::steady_clock::now(); continue; }
            if (cancelled.load()) { why = cancelMessage; return false; }
            // What the queue holds is read first: frames written before the device stopped are still the song.
            if (queue.overrun.load(std::memory_order_acquire)) {
                why = "The export fell behind the audio device and lost audio. Nothing was written; export again.";
                return false;
            }
            if (queue.done.load(std::memory_order_acquire) && queue.empty()) {
                why = "The audio device stopped or changed during the export. Nothing was written; export again.";
                return false;
            }
            if (dropouts && dropouts() != startDropouts) {
                why = "The audio device dropped audio during the export. Nothing was written; export again.";
                return false;
            }
            if (std::chrono::steady_clock::now() - lastProgress > stallLimit) {
                why = "No audio arrived from the device. Nothing was written; export again.";
                return false;
            }
            juce::Thread::sleep(1);
        }
        return true;
    }
private:
    std::int64_t startDropouts{};
};
}
