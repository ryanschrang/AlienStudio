// External hardware devices: the engine's view of the audio interface, and the devices that use it.
#include "HardwareIO.h"
#include "ToneEngine.h"
#include <array>
#include <cstdio>
#include <string>
#include <vector>

using namespace alien;

static int failures = 0;
static void check(bool ok, const std::string& message) {
    if (!ok) { ++failures; std::fprintf(stderr, "FAIL: %s\n", message.c_str()); }
}

static void hardwareViewRefusesMainOutputs() {
    std::array<std::array<float, 16>, 4> buffers{};
    float* outs[]{buffers[0].data(), buffers[1].data(), buffers[2].data(), buffers[3].data()};
    const float* ins[]{buffers[0].data(), buffers[1].data(), buffers[2].data(), buffers[3].data()};
    HardwareIO io;
    io.inputs = ins; io.inputCount = 4; io.outputs = outs; io.outputCount = 4; io.offset = 5;
    check(io.send(0) == nullptr && io.send(1) == nullptr, "outputs 1 and 2 cannot be sends");
    check(io.send(-1) == nullptr && io.send(4) == nullptr && io.send(99) == nullptr, "an absent output is null");
    check(io.send(2) == outs[2] + 5, "a send is offset into the device buffer");
    check(io.input(0) == ins[0] + 5 && io.input(3) == ins[3] + 5, "every input is available, offset");
    check(io.input(-1) == nullptr && io.input(4) == nullptr, "an absent input is null");
}

static void mixStaysOnOutputsOneAndTwo() {
    ToneEngine engine;
    engine.prepare(48000);
    for (auto& step : engine.steps) step.store(false);
    engine.steps[0].store(true);
    engine.patternMode.store(0);
    engine.playing.store(true);
    std::array<std::array<float, 1024>, 4> buffers{};
    for (auto& b : buffers) b.fill(0.5f);
    float* outs[]{buffers[0].data(), buffers[1].data(), buffers[2].data(), buffers[3].data()};
    engine.audioDeviceIOCallbackWithContext(nullptr, 0, outs, 4, 1024, {});
    double main = 0, extra = 0;
    for (std::size_t i = 0; i < 1024; ++i) {
        main += std::abs(buffers[0][i]) + std::abs(buffers[1][i]);
        extra += std::abs(buffers[2][i]) + std::abs(buffers[3][i]);
    }
    check(main > 1.0, "the mix plays on outputs 1 and 2");
    check(extra == 0.0, "outputs 3 and up are silent without a hardware device");
}

int main() {
    juce::ScopedJuceInitialiser_GUI init;
    hardwareViewRefusesMainOutputs();
    mixStaysOnOutputsOneAndTwo();
    if (failures) { std::fprintf(stderr, "%d failure(s)\n", failures); return 1; }
    std::puts("External device tests passed.");
    return 0;
}
