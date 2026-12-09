#pragma once
// What the External Audio Effect and the External Instrument share: a return from the audio device, a measured
// round trip and the latency ping. Included by StockEffects.h once Effect is defined; include StockEffects.h instead.

namespace alien::stock {

namespace external {
inline constexpr const char *sendGain = "sendGain", *returnGain = "returnGain", *mix = "mix", *offset = "offset";
}

// Where a latency ping has got to.
enum class PingState { idle, listening, measuring, done, noSignal, tooNoisy, transportBusy };

class ExternalLink : public Effect, public HardwareDevice {
public:
    struct Port { int first{-1}; bool stereo{true}; };   // channel index; first < 0: none

    void bindHardware(const HardwareIO* io) noexcept override { hardware.store(io); }
    double getTailLengthSeconds() const override { return 2.0; }   // outboard reverbs and delays ring on

    Port returnPort() const noexcept { return {returnFirst.load(), returnStereo.load()}; }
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
        case PingState::transportBusy: return "Stop playback to measure";
        case PingState::idle:
        case PingState::done: break;
        }
        if (measurementStale()) return "Measured at a different setting, ping again";
        const int samples = getLatencySamples();
        return "Latency: " + juce::String(samples) + " samples (" + juce::String(samples * 1000.0 / currentSampleRate(), 1) + " ms)";
    }
    // What stops the chosen channels from working, as text for the user; empty when nothing does.
    virtual juce::String problem() const { return returnProblem(); }
    // How many channels the device offers right now (0 while it is stopped).
    int availableOutputs() const noexcept { const auto* io = hardware.load(); return io != nullptr ? io->outputCount.load() : 0; }
    int availableInputs() const noexcept { const auto* io = hardware.load(); return io != nullptr ? io->inputCount.load() : 0; }
    void setStateInformation(const void* data, int size) override {
        Effect::setStateInformation(data, size);
        mirror();
        refreshLatency();
    }

protected:
    static constexpr int listenSamples = 4096;
    ExternalLink(const Info& info, Layout layout) : Effect(info, std::move(layout)) {
        returnLevel = source(external::returnGain); trim = source(external::offset);
    }
    // Whether a ping can send its click at all (the instrument needs an open MIDI output).
    virtual bool canPing(const HardwareIO*) const noexcept { return true; }
    // What a refused ping leaves behind: idle (nothing was measured, so nothing failed) unless a device says more.
    virtual PingState refusedState(const HardwareIO*) const noexcept { return PingState::idle; }
    // The click a ping sends, and what ends it: the effect adds audio to its send, the instrument plays a note.
    virtual void sendClick(const HardwareIO* io, int sample) noexcept = 0;
    virtual void endClick(const HardwareIO* io, int sample) noexcept = 0;
    virtual void mirrorMore(const juce::ValueTree&) {}

    // A ping cannot span a device restart.
    void endPingOnRestart() noexcept {
        const auto phase = pingPhase.load();
        if (pingRequested.exchange(false) || phase == PingState::listening || phase == PingState::measuring)
            pingPhase = PingState::noSignal;
    }
    // At the top of a block, on the audio thread: begins a requested ping.
    void beginPing(const HardwareIO* io) noexcept {
        if (!pingRequested.exchange(false)) return;
        if (!canPing(io)) { pingPhase = refusedState(io); return; }
        // Audio already sent is still on its way back: wait it out before listening for the noise floor.
        const int inFlight = measuredSamples() + 2 * (io != nullptr ? io->deviceBlock : 0) + listenSamples;
        pingWait = std::max(static_cast<int>(0.5 * currentSampleRate()), inFlight);
        pingPhase = PingState::listening; pingCount = 0; pingNoise = 0.0f;
    }
    bool pinging() const noexcept {
        const auto phase = pingPhase.load(std::memory_order_relaxed);
        return phase == PingState::listening || phase == PingState::measuring;
    }
    // The return's two channels for this block, or nulls when there is none to read.
    void returnChannels(const HardwareIO* io, const float* (&in)[2]) const noexcept {
        in[0] = in[1] = nullptr;
        const auto from = returnPort();
        if (io == nullptr || from.first < 0) return;
        in[0] = io->input(from.first);
        in[1] = from.stereo ? io->input(from.first + 1) : in[0];
        if (in[0] == nullptr || in[1] == nullptr) in[0] = in[1] = nullptr;
    }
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
        if (pingCount == 0) sendClick(io, i);
        if (level > pingThreshold) {
            endClick(io, i);
            // A real round trip is at least one device buffer; anything sooner is something else on the return.
            if (io != nullptr && pingCount < io->deviceBlock) { pingPhase = PingState::tooNoisy; return; }
            pingResult = pingCount;
            pingRate = currentSampleRate();
            pingBlock = io != nullptr ? io->deviceBlock : 0;
            pingReady = true;
            pingPhase = PingState::done;
        } else if (++pingCount >= static_cast<int>(2.0 * currentSampleRate())) {
            endClick(io, i);
            pingPhase = PingState::noSignal;
        }
    }
    juce::String returnProblem() const {
        const auto* io = hardware.load();
        const int ins = io != nullptr ? io->inputCount.load() : 0;
        if (const int missing = missingChannel(returnPort(), ins); missing >= 0) return "Input " + juce::String(missing + 1) + " is not available";
        return {};
    }
    static int missingChannel(Port p, int available) noexcept {
        if (p.first < 0) return -1;
        if (p.first >= available) return p.first;
        return p.stereo && p.first + 1 >= available ? p.first + 1 : -1;
    }
    static float decibels(double db) noexcept { return static_cast<float>(std::pow(10.0, db / 20.0)); }
    void store(const char* name, const juce::var& v) { parameters.state.setProperty(name, v, nullptr); }
    // The saved tree is the record; the audio thread reads these copies.
    void mirror() {
        const auto& s = parameters.state;
        returnFirst = std::clamp(static_cast<int>(s.getProperty("returnFirst", -1)), -1, 255);
        returnStereo = static_cast<bool>(s.getProperty("returnStereo", true));
        measured = std::max(0, static_cast<int>(s.getProperty("measured", 0)));
        const double at = static_cast<double>(s.getProperty("measuredRate", 0.0));
        measuredRate = std::isfinite(at) ? at : 0.0;
        measuredBlock = static_cast<int>(s.getProperty("measuredBlock", 0));
        mirrorMore(s);
    }
    void changed() {
        mirror();
        refreshLatency();
        updateHostDisplay(juce::AudioProcessorListener::ChangeDetails().withNonParameterStateChanged(true));
    }

    Source returnLevel, trim;
    std::atomic<const HardwareIO*> hardware{nullptr};
    std::atomic<int> returnFirst{-1}, measured{0}, measuredBlock{0};
    std::atomic<bool> returnStereo{true};
    std::atomic<double> measuredRate{0.0};
    std::atomic<bool> pingRequested{false}, pingReady{false};
    std::atomic<PingState> pingPhase{PingState::idle};
    std::atomic<int> pingResult{0}, pingBlock{0};
    std::atomic<double> pingRate{0.0};
    int pingCount{}, pingWait{};               // audio thread
    float pingNoise{}, pingThreshold{};        // audio thread
};

}  // namespace alien::stock
