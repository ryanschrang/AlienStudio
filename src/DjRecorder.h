#pragma once
// DJ-07: records the DJ module's main output to a 24-bit WAV through alien::DiskRecording. It hears only the decks
// (and their effects), not Alien Studio's own playback.
//
// Message thread: start(), stop(), poll(), seconds(). Audio thread: process(), which only reads an atomic pointer
// and appends to the recording's queue; stop() detaches that pointer and waits for a callback in progress
// before the file is finished.
#include "DiskRecording.h"
#include <atomic>
#include <memory>
#include <thread>

namespace alien::dj {

class DjRecorder {
public:
    ~DjRecorder() { stop(); }

    bool start(const juce::File& target, double rate, juce::String& error,
               juce::File recovery = alien::RecordingFile::recoveryDirectory()) {
        if (take) { error = "A recording is already running"; return false; }
        take = alien::DiskRecording::start(target, rate, 2, error, std::move(recovery));
        if (!take) return false;
        sink.store(take.get());
        return true;
    }

    void process(const float* left, const float* right, int frames, double rate) noexcept {
        busy.store(true);
        if (auto* s = sink.load()) {
            const float* const data[2] = {left, right};
            if (rate == s->sampleRate) s->append(data, 2, frames);
            else s->done.store(true, std::memory_order_release);   // the device changed rate: end the take
        }
        busy.store(false);
    }

    bool recording() const noexcept { return take != nullptr; }
    // True once the take has ended by itself (rate change or the disk falling behind) and needs stop().
    bool ended() const noexcept { return take && take->done.load(std::memory_order_acquire); }
    double seconds() const noexcept { return take ? static_cast<double>(take->frames.load()) / take->sampleRate : 0.0; }

    alien::RecordingResult stop() {
        if (!take) return {};
        sink.store(nullptr);
        while (busy.load()) std::this_thread::yield();
        auto result = take->finish();
        take.reset();
        return result;
    }

private:
    std::shared_ptr<alien::DiskRecording> take;
    std::atomic<alien::DiskRecording*> sink{nullptr};
    std::atomic<bool> busy{false};
};

}  // namespace alien::dj
