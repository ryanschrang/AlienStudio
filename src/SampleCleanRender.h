#pragma once
// REQ-20 slice 1: Clean sample. A decoded audio clip rendered offline through a fixed chain of the stock processors
// (DC removal, high-pass, gate, de-esser, compressor, peak ceiling) chosen by a preset, as a new clip of the same
// rate, channels and length. It uses no model and no network, and it does not remove steady noise the way a denoiser
// does (that is REQ-20 slice 2). The Limiter's look-ahead delay is dropped so the result lines up with the original.
// Message thread or a worker: it allocates.
#include "SessionAudioClip.h"
#include "StockDsp.h"
#include <algorithm>
#include <array>
#include <cmath>
#include <memory>
#include <new>

namespace alien::sample_clean {

enum class Preset { speech, vocal, fieldRecording, musicGentle };
constexpr int presetCount = 4;
constexpr double maxSeconds = 120.0;

inline const char* presetName(Preset p) noexcept {
    switch (p) {
        case Preset::speech: return "Speech";
        case Preset::vocal: return "Vocal";
        case Preset::fieldRecording: return "Field recording";
        case Preset::musicGentle: return "Music (gentle)";
    }
    return "Speech";
}

struct Chain {
    double highPassHz;            // rumble below this goes (0 = none)
    double gateThresholdDb;       // 0 = no gate
    double gateRangeDb;
    double deEssDb;               // 0 = no de-esser
    double compThresholdDb, compRatio;
    double ceilingDb;
};

inline Chain chainFor(Preset p) noexcept {
    switch (p) {
        case Preset::speech: return {90.0, -48.0, -18.0, 5.0, -22.0, 3.0, -1.0};
        case Preset::vocal: return {70.0, -54.0, -12.0, 4.0, -20.0, 2.5, -1.0};
        case Preset::fieldRecording: return {60.0, -42.0, -24.0, 0.0, -24.0, 2.0, -1.0};
        case Preset::musicGentle: return {30.0, 0.0, 0.0, 0.0, -18.0, 1.5, -0.5};
    }
    return {};
}

// The mean of one channel, which is the offset a DC-blocked recording should lose.
inline float channelMean(const SessionAudioClip& input, int channel) noexcept {
    double sum = 0.0;
    for (std::size_t i = 0; i < input.frames; ++i) sum += input.sampleAt(channel, i);
    return input.frames > 0 ? static_cast<float>(sum / static_cast<double>(input.frames)) : 0.0f;
}

inline std::shared_ptr<SessionAudioClip> renderClip(const SessionAudioClip& input, Preset preset) try {
    if (input.streamed() || input.keyZones || input.frames == 0 || !(input.sampleRate > 0.0)) return {};
    if (static_cast<double>(input.frames) / input.sampleRate > maxSeconds) return {};
    const auto chain = chainFor(preset);
    const auto rate = input.sampleRate;

    dsp::MultimodeFilter highPass;
    highPass.prepare(rate);
    dsp::MultimodeFilter::Settings hp;
    hp.mode = dsp::FilterMode::highPass; hp.steep = true; hp.frequency = std::max(chain.highPassHz, 20.0);
    dsp::Gate gate; gate.prepare(rate);
    dsp::Gate::Settings gs; gs.thresholdDb = chain.gateThresholdDb; gs.rangeDb = chain.gateRangeDb; gs.attackMs = 2; gs.holdMs = 80; gs.releaseMs = 250;
    dsp::DeEsser deEsser; deEsser.prepare(rate);
    dsp::DeEsser::Settings ds; ds.frequency = 6000; ds.thresholdDb = -28; ds.reductionDb = chain.deEssDb; ds.mix = 1;
    dsp::Compressor compressor; compressor.prepare(rate);
    dsp::Compressor::Settings cs; cs.thresholdDb = chain.compThresholdDb; cs.ratio = chain.compRatio; cs.attackMs = 15; cs.releaseMs = 200; cs.kneeDb = 8;
    // Makeup that brings the compressed peaks back up about half the way they were pulled down.
    cs.makeupDb = std::max(0.0, -chain.compThresholdDb * (1.0 - 1.0 / chain.compRatio) * 0.4);
    dsp::Limiter limiter; limiter.prepare(rate);
    dsp::Limiter::Settings ls; ls.ceilingDb = chain.ceilingDb; ls.releaseMs = 120;
    const auto latency = static_cast<std::size_t>(limiter.latencySamples());

    auto out = std::make_shared<SessionAudioClip>();
    out->sampleRate = input.sampleRate; out->channels = input.channels; out->frames = input.frames;
    out->left.assign(input.frames, 0.0f);
    if (input.channels == 2) out->right.assign(input.frames, 0.0f);
    const float meanLeft = channelMean(input, 0), meanRight = input.channels == 2 ? channelMean(input, 1) : meanLeft;

    constexpr std::size_t block = 512;
    std::array<float, block> l{}, r{};
    const auto total = input.frames + latency;   // the input, then silence while the limiter delay empties
    for (std::size_t at = 0; at < total; at += block) {
        const auto count = std::min(block, total - at);
        for (std::size_t i = 0; i < count; ++i) {
            const auto frame = at + i;
            l[i] = frame < input.frames ? input.sampleAt(0, frame) - meanLeft : 0.0f;
            r[i] = frame < input.frames ? input.sampleAt(1, frame) - meanRight : 0.0f;
        }
        const auto n = static_cast<int>(count);
        if (chain.highPassHz > 0.0) highPass.process(l.data(), r.data(), n, hp);
        if (chain.gateThresholdDb < 0.0) gate.process(l.data(), r.data(), n, gs);
        if (chain.deEssDb > 0.0) deEsser.process(l.data(), r.data(), n, ds);
        compressor.process(l.data(), r.data(), n, cs);
        limiter.process(l.data(), r.data(), n, ls);
        for (std::size_t i = 0; i < count; ++i) {
            const auto frame = at + i;
            if (frame < latency) continue;
            const auto target = frame - latency;
            out->left[target] = l[i];
            if (input.channels == 2) out->right[target] = r[i];
        }
    }
    out->buildWaveform();
    return out;
} catch (const std::bad_alloc&) { return {}; }

} // namespace alien::sample_clean
