#pragma once
// The External Audio Effect: sends the chain's audio to outboard hardware and brings it back.
// StockEffects.h includes this once Effect is defined; include StockEffects.h, not this file.

namespace alien::stock {

namespace external {
inline constexpr const char *sendGain = "sendGain", *returnGain = "returnGain", *mix = "mix", *offset = "offset";
}

// Where a latency ping has got to.
enum class PingState { idle, listening, measuring, done, noSignal, tooNoisy };

class ExternalEffect final : public Effect, public HardwareDevice {
public:
    struct Port { int first{-1}; bool stereo{true}; };   // channel index; first < 0: none

    ExternalEffect() : Effect(catalog[18], layout()) {
        sendLevel = source(external::sendGain); returnLevel = source(external::returnGain);
        wetness = source(external::mix); trim = source(external::offset);
    }
    void bindHardware(const HardwareIO* io) noexcept override { hardware.store(io); }

    void prepareToPlay(double sampleRate, int) override {
        rate = sampleRate;
        for (auto& line : dryLine) line.assign(static_cast<std::size_t>(PluginRuntime::maxDelay) + 1, 0.0f);
        write = 0;
        // A ping cannot span a device restart.
        const auto phase = pingPhase.load();
        if (pingRequested.exchange(false) || phase == PingState::listening || phase == PingState::measuring)
            pingPhase = PingState::noSignal;
        prepared = true;
        refreshLatency();
    }
    void reset() override { for (auto& line : dryLine) std::fill(line.begin(), line.end(), 0.0f); }

    void processBlock(juce::AudioBuffer<float>& buffer, juce::MidiBuffer&) override {
        juce::ScopedNoDenormals noDenormals;
        if (!prepared || buffer.getNumChannels() < 2) return;
        const int count = buffer.getNumSamples();
        float* left = buffer.getWritePointer(0);
        float* right = buffer.getWritePointer(1);
        sanitise(left, right, count);
        const auto* io = hardware.load(std::memory_order_relaxed);
        if (pingRequested.exchange(false)) {
            // Audio already sent is still on its way back: wait it out before listening for the noise floor.
            const int inFlight = measuredSamples() + 2 * (io != nullptr ? io->deviceBlock : 0) + listenSamples;
            pingWait = std::max(static_cast<int>(0.5 * currentSampleRate()), inFlight);
            pingPhase = PingState::listening; pingCount = 0; pingNoise = 0.0f;
        }
        const auto phase = pingPhase.load(std::memory_order_relaxed);
        const bool pinging = phase == PingState::listening || phase == PingState::measuring;
        if (!pinging) send(io, left, right, count);   // a ping sends its click and nothing else

        const float* in[2]{};
        const auto from = returnPort();
        if (io != nullptr && from.first >= 0) {
            in[0] = io->input(from.first);
            in[1] = from.stereo ? io->input(from.first + 1) : in[0];
            if (in[0] == nullptr || in[1] == nullptr) in[0] = in[1] = nullptr;
        }
        const float gain = decibels(value(returnLevel));
        const float wet = static_cast<float>(value(wetness));
        const auto size = dryLine[0].size();
        const auto delaySamples = static_cast<std::size_t>(targetLatency());
        float* sides[2]{left, right};
        for (int i = 0; i < count; ++i) {
            const auto read = (write + size - delaySamples) % size;
            if (pinging) pingSample(io, in, i);
            for (int c = 0; c < 2; ++c) {
                auto& line = dryLine[static_cast<std::size_t>(c)];
                line[write] = sides[c][i];
                float returned = in[c] != nullptr ? in[c][i] * gain : 0.0f;
                if (!dsp::finite(returned)) returned = 0.0f;
                sides[c][i] = pinging ? 0.0f : line[read] * (1.0f - wet) + returned * wet;
            }
            write = (write + 1) % size;
        }
    }
    double getTailLengthSeconds() const override { return 2.0; }   // outboard reverbs and delays ring on

    Port sendPort() const noexcept { return {sendFirst.load(), sendStereo.load()}; }
    Port returnPort() const noexcept { return {returnFirst.load(), returnStereo.load()}; }
    void setSendPort(Port p) { store("sendFirst", p.first); store("sendStereo", p.stereo); changed(); }
    void setReturnPort(Port p) { store("returnFirst", p.first); store("returnStereo", p.stereo); changed(); }
    // A measured round trip, with the sample rate and device buffer it was taken at.
    void setMeasured(int samples, double sampleRate, int deviceBlock) {
        store("measured", samples); store("measuredRate", sampleRate); store("measuredBlock", deviceBlock);
        changed();
    }
    int measuredSamples() const noexcept {
        const double at = measuredRate.load();
        if (at <= 0.0) return 0;
        const double samples = measured.load() * currentSampleRate() / at;
        return static_cast<int>(std::clamp(std::round(samples), 0.0, 10.0 * PluginRuntime::maxDelay));
    }
    bool measurementStale() const noexcept {
        if (measured.load() <= 0 || measuredRate.load() <= 0.0) return false;
        const auto* io = hardware.load();
        const int block = io != nullptr ? io->deviceBlock : 0;
        return std::abs(measuredRate.load() - currentSampleRate()) > 0.5 || (block > 0 && block != measuredBlock.load());
    }
    // The measurement plus the offset, within what the host can line up. Safe on any thread.
    int targetLatency() const noexcept {
        const double offsetSamples = std::round(value(trim) * currentSampleRate() / 1000.0);
        return static_cast<int>(std::clamp(measuredSamples() + offsetSamples, 0.0, static_cast<double>(PluginRuntime::maxDelay)));
    }
    // Message thread: tells the host about a changed latency. True when it changed.
    bool refreshLatency() {
        const int next = targetLatency();
        if (next == getLatencySamples()) return false;
        setLatencySamples(next);
        return true;
    }
    // Message thread: asks the audio thread to send a click and time its return.
    void startPing() noexcept { pingRequested = true; }
    PingState pingState() const noexcept { return pingRequested.load() ? PingState::listening : pingPhase.load(); }
    // Message thread (the host's poll): applies a finished ping and a changed offset. True when the latency changed.
    bool collectPing() {
        const int before = getLatencySamples();
        if (pingReady.exchange(false)) setMeasured(pingResult.load(), pingRate.load(), pingBlock.load());
        else refreshLatency();
        return getLatencySamples() != before;
    }
    // The one line the device shows: what is wrong, what the ping is doing, or the latency.
    juce::String status() const {
        if (const auto wrong = problem(); wrong.isNotEmpty()) return wrong;
        switch (pingState()) {
        case PingState::listening:
        case PingState::measuring: return "Measuring...";
        case PingState::noSignal: return "No signal came back";
        case PingState::tooNoisy: return "Too much noise on the return";
        case PingState::idle:
        case PingState::done: break;
        }
        if (measurementStale()) return "Measured at a different setting, ping again";
        const int samples = getLatencySamples();
        return "Latency: " + juce::String(samples) + " samples (" + juce::String(samples * 1000.0 / currentSampleRate(), 1) + " ms)";
    }
    // What stops the chosen channels from working, as text for the user; empty when nothing does.
    juce::String problem() const {
        const auto* io = hardware.load();
        const int outs = io != nullptr ? io->outputCount.load() : 0;
        const int ins = io != nullptr ? io->inputCount.load() : 0;
        const auto to = sendPort(), from = returnPort();
        if (to.first >= 0 && to.first < 2) return "Outputs 1 and 2 carry the mix";
        if (const int missing = missingChannel(to, outs); missing >= 0) return "Output " + juce::String(missing + 1) + " is not available";
        if (const int missing = missingChannel(from, ins); missing >= 0) return "Input " + juce::String(missing + 1) + " is not available";
        if (io != nullptr && to.first >= 0) {
            const auto shared = io->sharedSends.load();
            for (int c = to.first; c < to.first + (to.stereo ? 2 : 1); ++c)
                if (c < 32 && (shared & (1u << c)) != 0) return "Shared with another device";
        }
        return {};
    }
    // How many channels the device offers right now (0 while it is stopped).
    int availableOutputs() const noexcept { const auto* io = hardware.load(); return io != nullptr ? io->outputCount.load() : 0; }
    int availableInputs() const noexcept { const auto* io = hardware.load(); return io != nullptr ? io->inputCount.load() : 0; }
    void setStateInformation(const void* data, int size) override {
        Effect::setStateInformation(data, size);
        mirror();
        refreshLatency();
    }

private:
    static constexpr int listenSamples = 4096;
    static constexpr float clickLevel = 0.25f;   // -12 dBFS
    // One sample of a ping, on the audio thread: listen for the return's noise, send one click, count until it is back.
    void pingSample(const HardwareIO* io, const float* const (&in)[2], int i) noexcept {
        float level = 0.0f;
        bool glitch = false;
        for (const float* channel : in) {
            if (channel == nullptr) continue;
            const float v = std::abs(channel[i]);
            if (dsp::finite(v)) level = std::max(level, v);
            else glitch = true;   // noise while listening, never the click
        }
        const auto phase = pingPhase.load(std::memory_order_relaxed);
        if (phase == PingState::listening) {
            if (pingCount >= pingWait - listenSamples) pingNoise = std::max(pingNoise, glitch ? 1.0f : level);
            if (++pingCount < pingWait) return;
            pingThreshold = std::max(0.02f, 4.0f * pingNoise);
            pingCount = 0;
            pingPhase = pingNoise > 0.1f ? PingState::tooNoisy : PingState::measuring;
            return;
        }
        if (phase != PingState::measuring) return;
        if (pingCount == 0 && io != nullptr) {
            const auto to = sendPort();
            for (int c = to.first; to.first >= 0 && c < to.first + (to.stereo ? 2 : 1); ++c)
                if (float* out = io->send(c)) out[i] = std::clamp(out[i] + clickLevel, -1.0f, 1.0f);
        }
        if (level > pingThreshold) {
            // A real round trip is at least one device buffer; anything sooner is something else on the return.
            if (io != nullptr && pingCount < io->deviceBlock) { pingPhase = PingState::tooNoisy; return; }
            pingResult = pingCount;
            pingRate = currentSampleRate();
            pingBlock = io != nullptr ? io->deviceBlock : 0;
            pingReady = true;
            pingPhase = PingState::done;
        } else if (++pingCount >= static_cast<int>(2.0 * currentSampleRate())) {
            pingPhase = PingState::noSignal;
        }
    }
    static int missingChannel(Port p, int available) noexcept {
        if (p.first < 0) return -1;
        if (p.first >= available) return p.first;
        return p.stereo && p.first + 1 >= available ? p.first + 1 : -1;
    }
    static float decibels(double db) noexcept { return static_cast<float>(std::pow(10.0, db / 20.0)); }
    // Adds into the send channels (another device may use them too) and keeps them within full scale.
    void send(const HardwareIO* io, const float* left, const float* right, int count) noexcept {
        const auto to = sendPort();
        if (io == nullptr || to.first < 0) return;
        float* first = io->send(to.first);
        float* second = to.stereo ? io->send(to.first + 1) : nullptr;
        if (first == nullptr || (to.stereo && second == nullptr)) return;
        const float gain = decibels(value(sendLevel));
        const auto add = [gain](float& out, float in) {
            float v = in * gain;
            if (!dsp::finite(v)) v = 0.0f;
            out = std::clamp(out + v, -1.0f, 1.0f);
        };
        for (int i = 0; i < count; ++i) {
            if (second != nullptr) { add(first[i], left[i]); add(second[i], right[i]); }
            else add(first[i], 0.5f * (left[i] + right[i]));
        }
        io->claim(to.first);
        if (to.stereo) io->claim(to.first + 1);
    }
    void store(const char* name, const juce::var& v) { parameters.state.setProperty(name, v, nullptr); }
    // The saved tree is the record; the audio thread reads these copies.
    void mirror() {
        const auto& s = parameters.state;
        sendFirst = std::clamp(static_cast<int>(s.getProperty("sendFirst", -1)), -1, 255);
        sendStereo = static_cast<bool>(s.getProperty("sendStereo", true));
        returnFirst = std::clamp(static_cast<int>(s.getProperty("returnFirst", -1)), -1, 255);
        returnStereo = static_cast<bool>(s.getProperty("returnStereo", true));
        measured = std::max(0, static_cast<int>(s.getProperty("measured", 0)));
        const double at = static_cast<double>(s.getProperty("measuredRate", 0.0));
        measuredRate = std::isfinite(at) ? at : 0.0;
        measuredBlock = static_cast<int>(s.getProperty("measuredBlock", 0));
    }
    void changed() {
        mirror();
        refreshLatency();
        updateHostDisplay(juce::AudioProcessorListener::ChangeDetails().withNonParameterStateChanged(true));
    }
    static Layout layout() {
        Layout l;
        l.add(floatParameter(external::sendGain, "Send gain", {-24, 24, 0}, 0, dbFormat()));
        l.add(floatParameter(external::returnGain, "Return gain", {-24, 24, 0}, 0, dbFormat()));
        l.add(floatParameter(external::mix, "Mix", {0, 1, 0}, 1.0f, percentFormat()));
        l.add(floatParameter(external::offset, "Offset", {-100, 100, 0}, 0, millisecondsFormat()));
        return l;
    }
    Source sendLevel, returnLevel, wetness, trim;
    std::atomic<const HardwareIO*> hardware{nullptr};
    std::atomic<int> sendFirst{-1}, returnFirst{-1}, measured{0}, measuredBlock{0};
    std::atomic<bool> sendStereo{true}, returnStereo{true};
    std::atomic<double> measuredRate{0.0};
    std::array<std::vector<float>, 2> dryLine;
    std::atomic<bool> pingRequested{false}, pingReady{false};
    std::atomic<PingState> pingPhase{PingState::idle};
    std::atomic<int> pingResult{0}, pingBlock{0};
    std::atomic<double> pingRate{0.0};
    int pingCount{}, pingWait{};               // audio thread
    float pingNoise{}, pingThreshold{};        // audio thread
    std::size_t write{};
};

}  // namespace alien::stock
