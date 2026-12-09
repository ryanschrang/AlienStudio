#pragma once
// The External Audio Effect: sends the chain's audio to outboard hardware and brings it back.
// StockEffects.h includes this once Effect is defined; include StockEffects.h, not this file.

#include "ExternalLink.h"

namespace alien::stock {

class ExternalEffect final : public ExternalLink {
public:
    ExternalEffect() : ExternalLink(catalog[18], layout()) { wetness = source(external::mix); sendLevel = source(external::sendGain); }

    void prepareToPlay(double sampleRate, int) override {
        rate = sampleRate;
        for (auto& line : dryLine) line.assign(static_cast<std::size_t>(PluginRuntime::maxDelay) + 1, 0.0f);
        write = 0;
        endPingOnRestart();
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
        beginPing(io);
        const bool busy = pinging();
        if (!busy) send(io, left, right, count);   // a ping sends its click and nothing else

        const float* in[2]{};
        returnChannels(io, in);
        const float gain = decibels(value(returnLevel));
        const float wet = static_cast<float>(value(wetness));
        const auto size = dryLine[0].size();
        const auto delaySamples = static_cast<std::size_t>(targetLatency());
        float* sides[2]{left, right};
        for (int i = 0; i < count; ++i) {
            const auto read = (write + size - delaySamples) % size;
            if (busy) pingSample(io, in, i);
            for (int c = 0; c < 2; ++c) {
                auto& line = dryLine[static_cast<std::size_t>(c)];
                line[write] = sides[c][i];
                float returned = in[c] != nullptr ? in[c][i] * gain : 0.0f;
                if (!dsp::finite(returned)) returned = 0.0f;
                sides[c][i] = busy ? 0.0f : line[read] * (1.0f - wet) + returned * wet;
            }
            write = (write + 1) % size;
        }
    }

    Port sendPort() const noexcept { return {sendFirst.load(), sendStereo.load()}; }
    void setSendPort(Port p) { store("sendFirst", p.first); store("sendStereo", p.stereo); changed(); }
    // What stops the chosen channels from working, as text for the user; empty when nothing does.
    juce::String problem() const override {
        const auto* io = hardware.load();
        const int outs = io != nullptr ? io->outputCount.load() : 0;
        const auto to = sendPort();
        if (to.first >= 0 && to.first < 2) return "Outputs 1 and 2 carry the mix";
        if (const int missing = missingChannel(to, outs); missing >= 0) return "Output " + juce::String(missing + 1) + " is not available";
        if (const auto wrong = returnProblem(); wrong.isNotEmpty()) return wrong;
        if (io != nullptr && to.first >= 0) {
            const auto shared = io->sharedSends.load();
            for (int c = to.first; c < to.first + (to.stereo ? 2 : 1); ++c)
                if (c < 32 && (shared & (1u << c)) != 0) return "Shared with another device";
        }
        return {};
    }

private:
    static constexpr float clickLevel = 0.25f;   // -12 dBFS
    void sendClick(const HardwareIO* io, int i) noexcept override {
        if (io == nullptr) return;
        const auto to = sendPort();
        for (int c = to.first; to.first >= 0 && c < to.first + (to.stereo ? 2 : 1); ++c)
            if (float* out = io->send(c)) out[i] = std::clamp(out[i] + clickLevel, -1.0f, 1.0f);
    }
    void endClick(const HardwareIO*, int) noexcept override {}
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
    void mirrorMore(const juce::ValueTree& s) override {
        sendFirst = std::clamp(static_cast<int>(s.getProperty("sendFirst", -1)), -1, 255);
        sendStereo = static_cast<bool>(s.getProperty("sendStereo", true));
    }
    static Layout layout() {
        Layout l;
        l.add(floatParameter(external::sendGain, "Send gain", {-24, 24, 0}, 0, dbFormat()));
        l.add(floatParameter(external::returnGain, "Return gain", {-24, 24, 0}, 0, dbFormat()));
        l.add(floatParameter(external::mix, "Mix", {0, 1, 0}, 1.0f, percentFormat()));
        l.add(floatParameter(external::offset, "Offset", {-100, 100, 0}, 0, millisecondsFormat()));
        return l;
    }
    Source sendLevel, wetness;
    std::atomic<int> sendFirst{-1};
    std::atomic<bool> sendStereo{true};
    std::array<std::vector<float>, 2> dryLine;
    std::size_t write{};
};

}  // namespace alien::stock
