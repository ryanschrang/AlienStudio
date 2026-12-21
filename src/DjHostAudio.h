#pragma once
// DJ-02: the app's side of the DJ module's audio. The module renders; this registers on the shared audio
// device, asks the module for the main and cue buses every callback and writes them to the device channels.
// JUCE mixes every callback registered on the device manager, so the DJ output is summed with Alien Studio's
// own playback: main goes to the first two output channels, cue to the cue output pair chosen for the
// project (CueOutput.h), and cue is dropped when no such pair is active.
#include "CueOutput.h"
#include "DjFxChain.h"
#include "DjModuleLoader.h"
#include "DjRecorder.h"
#include <atomic>
#include <juce_audio_devices/juce_audio_devices.h>
#include <vector>

namespace alien::dj {

class DjHostAudio final : public juce::AudioIODeviceCallback {
public:
    DjHostAudio(const Api& moduleApi, void* moduleInstance, const alien::CueOutputControls& cueControls, DjFxChain* effects = nullptr, DjRecorder* recorder = nullptr)
        : api(moduleApi), instance(moduleInstance), cue(cueControls), fx(effects), record(recorder) {}

    void audioDeviceAboutToStart(juce::AudioIODevice* device) override {
        const double rate = device->getCurrentSampleRate();
        chunk = std::max(256, device->getCurrentBufferSizeSamples());
        for (auto& s : scratch) s.assign(static_cast<std::size_t>(chunk), 0.0f);
        outputChannels.store(device->getActiveOutputChannels().countNumberOfSetBits());
        if (fx) fx->prepare(rate, chunk);   // before the module renders: its effects run inside render
        ready = api.prepare(instance, rate, chunk) == 1;
        sampleRateNow.store(rate);
    }
    void audioDeviceStopped() override { ready = false; }

    void audioDeviceIOCallbackWithContext(const float* const*, int, float* const* output, int outputCount, int frames,
                                          const juce::AudioIODeviceCallbackContext&) override {
        for (int c = 0; c < outputCount; ++c)
            if (output[c]) std::fill(output[c], output[c] + frames, 0.0f);
        if (!ready || outputCount < 1) return;
        const int target = cue.target.load();
        const int cueChannel = target >= 0 ? hardwareCallbackChannel(cue.activeChannels.load(), target) : -1;
        const bool cueOk = cueChannel >= 0 && cueChannel + 1 < outputCount;
        for (int done = 0; done < frames;) {
            const int n = std::min(frames - done, chunk);
            api.render(instance, n, scratch[0].data(), scratch[1].data(), scratch[2].data(), scratch[3].data());
            if (record) record->process(scratch[0].data(), scratch[1].data(), n, sampleRateNow.load());
            if (outputCount >= 2) {
                std::copy(scratch[0].begin(), scratch[0].begin() + n, output[0] + done);
                std::copy(scratch[1].begin(), scratch[1].begin() + n, output[1] + done);
            } else {
                for (int i = 0; i < n; ++i) output[0][done + i] = 0.5f * (scratch[0][static_cast<std::size_t>(i)] + scratch[1][static_cast<std::size_t>(i)]);
            }
            if (cueOk) {
                std::copy(scratch[2].begin(), scratch[2].begin() + n, output[cueChannel] + done);
                std::copy(scratch[3].begin(), scratch[3].begin() + n, output[cueChannel + 1] + done);
            }
            done += n;
        }
    }

    double sampleRate() const noexcept { return sampleRateNow.load(); }
    // Whether headphone cue can be heard: a cue output pair is chosen and active on this device.
    bool cueAvailable() const noexcept {
        const int target = cue.target.load();
        if (target < 0) return false;
        const int channel = hardwareCallbackChannel(cue.activeChannels.load(), target);
        return channel >= 0 && channel + 1 < outputChannels.load();
    }

private:
    Api api;
    void* instance;
    const alien::CueOutputControls& cue;
    std::array<std::vector<float>, 4> scratch;
    DjFxChain* fx{};
    DjRecorder* record{};
    int chunk{512};
    bool ready{};
    std::atomic<double> sampleRateNow{0.0};
    std::atomic<int> outputChannels{0};
};

}  // namespace alien::dj
