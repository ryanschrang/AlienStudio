#pragma once
// Alien Afterglow (docs/NEW_DEVICES_PLAN.md, E5): a spectral freeze. The loudness of each frequency is kept and its
// phase keeps turning, so one moment hangs on as a pad with no loop point. Hold keeps sounding when the transport
// stops, and the held spectrum is saved with the project. Include StockEffects.h, not this file.
#include "DeviceSupport.h"
#include <complex>

namespace alien::stock {
namespace afterglow {
inline constexpr const char *hold = "hold", *blur = "blur", *melt = "melt", *shimmer = "shimmer", *shift = "shift",
    *tilt = "tilt", *width = "width", *mix = "mix";
inline constexpr std::array<double, 4> ratios{0.5, 1.0, 1.4983070768766815, 2.0};   // per choice of Shift
inline constexpr std::array<locale::Id, 4> shifts{locale::Id::afterglowDownOctave, locale::Id::afterglowNoShift,
                                                  locale::Id::afterglowUpFifth, locale::Id::afterglowUpOctave};
inline constexpr Control controls[] = {
    {hold, locale::Id::afterglowHold},           {blur, locale::Id::afterglowBlur},
    {melt, locale::Id::afterglowMelt},           {shimmer, locale::Id::afterglowShimmer},
    {shift, locale::Id::afterglowShift, shifts}, {tilt, locale::Id::afterglowTilt},
    {width, locale::Id::afterglowWidth},         {mix, locale::Id::afterglowMix},
};
inline constexpr DeviceText text{locale::Id::afterglowTip, controls};
} // namespace afterglow

class AfterglowEffect final : public Effect {
public:
    static constexpr int frame = 4096, hop = frame / 4, bins = frame / 2 + 1;

    AfterglowEffect() : Effect(catalog[39], layout()), kept(2 * bins) {
        hold = source(afterglow::hold); blur = source(afterglow::blur); melt = source(afterglow::melt);
        shimmer = source(afterglow::shimmer); shift = source(afterglow::shift); tilt = source(afterglow::tilt);
        width = source(afterglow::width); mix = source(afterglow::mix);
    }
    const DeviceText* deviceText() const noexcept override { return &afterglow::text; }
    double getTailLengthSeconds() const override { return 30.0; }   // the app's longest; Hold sounds until it is off

    void prepareToPlay(double sampleRate, int) override {
        rate = sampleRate;
        const double pi = juce::MathConstants<double>::pi;
        window.resize(frame);
        twiddle.resize(frame / 2);
        reversed.resize(frame);
        work.resize(frame);
        for (int i = 0; i < frame; ++i) window[static_cast<std::size_t>(i)] = static_cast<float>(0.5 - 0.5 * std::cos(2.0 * pi * i / frame));
        for (int i = 0; i < frame / 2; ++i)
            twiddle[static_cast<std::size_t>(i)] = {static_cast<float>(std::cos(2.0 * pi * i / frame)), static_cast<float>(-std::sin(2.0 * pi * i / frame))};
        for (int i = 0, j = 0; i < frame; ++i) {
            reversed[static_cast<std::size_t>(i)] = j;
            int bit = frame >> 1;
            for (; j & bit; bit >>= 1) j ^= bit;
            j ^= bit;
        }
        for (auto* lines : {&input, &output, &smooth, &phase}) for (auto& line : *lines) line.assign(frame, 0.0f);
        mixGlide.prepare(sampleRate, 0.02);
        mixGlide.snap(static_cast<float>(value(mix)));
        reset();
    }
    // What is held is kept: a render or a device restart carries on with it.
    void reset() override {
        for (auto* lines : {&input, &output, &smooth, &phase}) for (auto& line : *lines) std::fill(line.begin(), line.end(), 0.0f);
        position = since = 0;
        frames = 0;
        holding = false;
        random.reseed(devices::seedFrom(0x4166746572ull));
        devices::Random offsets(devices::seedFrom(0x576964ull));
        for (auto& offset : apart) offset = offsets.bipolar() * juce::MathConstants<float>::pi;
    }
    void processBlock(juce::AudioBuffer<float>& buffer, juce::MidiBuffer&) override {
        juce::ScopedNoDenormals noDenormals;
        const int count = buffer.getNumSamples();
        float* side[2]{buffer.getWritePointer(0), buffer.getWritePointer(1)};
        sanitise(side[0], side[1], count);
        if (count == 0 || work.empty()) return;
        mixGlide.aim(static_cast<float>(value(mix)));
        for (int i = 0; i < count; ++i) {
            const float wet = mixGlide.next();
            for (int c = 0; c < 2; ++c) {
                const float dry = side[c][i];
                input[c][static_cast<std::size_t>(position)] = dry;
                const float y = 2.0f * std::tanh(0.5f * output[c][static_cast<std::size_t>(position)]);
                output[c][static_cast<std::size_t>(position)] = 0.0f;
                side[c][i] = dry + wet * (y - dry);
            }
            position = (position + 1) % frame;
            if (++since == hop) { since = 0; analyse(); synthesise(); }
        }
    }
    void getStateInformation(juce::MemoryBlock& destination) override {
        juce::MemoryBlock plain;
        Effect::getStateInformation(plain);
        auto xml = getXmlFromBinary(plain.getData(), static_cast<int>(plain.getSize()));
        if (!xml) return;
        xml->removeAttribute("held");
        xml->removeAttribute("heldRate");
        if (value(hold) > 0.5 && heldRate.load() > 0.0) {
            juce::MemoryOutputStream bytes;
            for (const auto& bin : kept) bytes.writeFloat(bin.load(std::memory_order_relaxed));
            xml->setAttribute("heldRate", heldRate.load());
            xml->setAttribute("held", bytes.getMemoryBlock().toBase64Encoding());
        }
        copyXmlToBinary(*xml, destination);
    }
    void setStateInformation(const void* data, int size) override {
        const auto xml = getXmlFromBinary(data, size);
        if (!xml || !xml->hasTagName(parameters.state.getType())) return;
        heldRate.store(0.0);
        Effect::setStateInformation(data, size);
        juce::MemoryBlock bytes;
        const double saved = xml->getDoubleAttribute("heldRate");
        if (!(saved >= 8000.0 && saved <= 768000.0) || !bytes.fromBase64Encoding(xml->getStringAttribute("held"))
            || bytes.getSize() != kept.size() * sizeof(float)) return;
        juce::MemoryInputStream in(bytes, false);
        for (auto& bin : kept) {
            const float v = in.readFloat();
            bin.store(v >= 0.0f && v <= 1.0e6f ? v : 0.0f, std::memory_order_relaxed);
        }
        heldRate.store(saved);
    }

private:
    void transform(bool inverse) noexcept {
        for (int i = 0; i < frame; ++i)
            if (const int j = reversed[static_cast<std::size_t>(i)]; i < j) std::swap(work[static_cast<std::size_t>(i)], work[static_cast<std::size_t>(j)]);
        for (int size = 2; size <= frame; size <<= 1) {
            const int half = size / 2, step = frame / size;
            for (int start = 0; start < frame; start += size)
                for (int k = 0; k < half; ++k) {
                    auto w = twiddle[static_cast<std::size_t>(k * step)];
                    if (inverse) w = std::conj(w);
                    auto& a = work[static_cast<std::size_t>(start + k)];
                    auto& b = work[static_cast<std::size_t>(start + k + half)];
                    const std::complex<float> t{b.real() * w.real() - b.imag() * w.imag(), b.real() * w.imag() + b.imag() * w.real()};
                    b = a - t;
                    a += t;
                }
        }
    }
    // Follows the loudness of each frequency coming in; Blur makes it follow slowly.
    void analyse() noexcept {
        const float follow = 1.0f - 0.98f * static_cast<float>(value(blur));
        for (int c = 0; c < 2; ++c) {
            for (int i = 0; i < frame; ++i)
                work[static_cast<std::size_t>(i)] = {input[c][static_cast<std::size_t>((position + i) % frame)] * window[static_cast<std::size_t>(i)], 0.0f};
            transform(false);
            for (int k = 0; k < bins; ++k) {
                float& bin = smooth[c][static_cast<std::size_t>(k)];
                bin += follow * (std::abs(work[static_cast<std::size_t>(k)]) - bin);
                if (bin < 1.0e-9f) bin = 0.0f;
            }
        }
    }
    void synthesise() noexcept {
        const bool held = value(hold) > 0.5;
        // Taking the moment tells the host nothing: turning Hold is the edit, and automation turning it is not one.
        if (held && !holding) {
            holding = true;
            frames = 0;
            if (heldRate.load(std::memory_order_relaxed) <= 0.0) {   // nothing reloaded or carried over: take this moment
                for (int c = 0; c < 2; ++c)
                    for (int k = 0; k < bins; ++k)
                        kept[static_cast<std::size_t>(c * bins + k)].store(smooth[c][static_cast<std::size_t>(k)], std::memory_order_relaxed);
                heldRate.store(currentSampleRate(), std::memory_order_relaxed);            }
        } else if (!held && holding) {
            holding = false;
            heldRate.store(0.0, std::memory_order_relaxed);
        }
        const double sampleRate = currentSampleRate(), pi = juce::MathConstants<double>::pi;
        const double seconds = holding ? static_cast<double>(frames) * hop / sampleRate : 0.0;
        ++frames;
        const double ratio = afterglow::ratios[static_cast<std::size_t>(juce::jlimit(0, 3, juce::roundToInt(value(shift))))];
        // Where in the kept spectrum an output bin reads from: transposed, and at the rate it was held at.
        const double stride = (holding ? sampleRate / heldRate.load(std::memory_order_relaxed) : 1.0) / ratio;
        const double fading = std::pow(value(melt), 2.0) * seconds * 6.9 / 3.0 / 8000.0;   // highs go first
        const double slope = 2.0 * value(tilt) - 1.0;                                      // up to 6 dB an octave
        const float wander = static_cast<float>(value(shimmer) * pi), wide = static_cast<float>(value(width));
        for (auto& turn : turns) turn = random.bipolar();
        for (int c = 0; c < 2; ++c) {
            std::fill(work.begin(), work.end(), std::complex<float>{});
            for (int k = 1; k < bins - 1; ++k) {
                const double from = k * stride;
                const int low = static_cast<int>(from);
                float loudness = 0.0f;
                if (low < bins - 1) {
                    const float f = static_cast<float>(from - low);
                    const auto at = [&](int bin) {
                        const float own = holding ? kept[static_cast<std::size_t>(c * bins + bin)].load(std::memory_order_relaxed)
                                                  : smooth[c][static_cast<std::size_t>(bin)];
                        const float other = holding ? kept[static_cast<std::size_t>((1 - c) * bins + bin)].load(std::memory_order_relaxed)
                                                    : smooth[1 - c][static_cast<std::size_t>(bin)];
                        return own + (1.0f - wide) * 0.5f * (other - own);
                    };
                    loudness = at(low) * (1.0f - f) + at(low + 1) * f;
                }
                const double frequency = k * sampleRate / frame;
                if (slope != 0.0) loudness *= static_cast<float>(std::min(4.0, std::pow(std::max(frequency, 20.0) / 1000.0, slope)));
                if (fading > 0.0) loudness *= static_cast<float>(std::exp(-fading * frequency));
                // The turn a steady tone of this bin makes in one hop, and the shimmer on top.
                float& angle = phase[0][static_cast<std::size_t>(k)];
                if (c == 0) angle = static_cast<float>(std::fmod(angle + 2.0 * pi * k * hop / frame + wander * turns[static_cast<std::size_t>(k)], 2.0 * pi));
                const float here = angle + (c == 1 ? wide * apart[static_cast<std::size_t>(k)] : 0.0f);
                const std::complex<float> value_{loudness * std::cos(here), loudness * std::sin(here)};
                work[static_cast<std::size_t>(k)] = value_;
                work[static_cast<std::size_t>(frame - k)] = std::conj(value_);
            }
            transform(true);
            for (int i = 0; i < frame; ++i)
                output[c][static_cast<std::size_t>((position + i) % frame)] +=
                    work[static_cast<std::size_t>(i)].real() * window[static_cast<std::size_t>(i)] / frame;
        }
    }
    static Layout layout() {
        Layout l;
        l.add(std::make_unique<juce::AudioParameterBool>(juce::ParameterID{afterglow::hold, 1}, "Hold", false));
        l.add(floatParameter(afterglow::blur, "Blur", {0, 1, 0}, 0.6f, percentFormat()));
        l.add(floatParameter(afterglow::melt, "Melt", {0, 1, 0}, 0, percentFormat()));
        l.add(floatParameter(afterglow::shimmer, "Shimmer", {0, 1, 0}, 0.3f, percentFormat()));
        l.add(std::make_unique<juce::AudioParameterChoice>(juce::ParameterID{afterglow::shift, 1}, "Shift",
            juce::StringArray{"-12", "0", "+7", "+12"}, 1));
        l.add(floatParameter(afterglow::tilt, "Tilt", {0, 1, 0}, 0.5f, percentFormat()));
        l.add(floatParameter(afterglow::width, "Width", {0, 1, 0}, 0.8f, percentFormat()));
        l.add(floatParameter(afterglow::mix, "Mix", {0, 1, 0}, 0.4f, percentFormat()));
        return l;
    }

    Source hold, blur, melt, shimmer, shift, tilt, width, mix;
    std::vector<std::atomic<float>> kept;   // the held loudness, left then right: the message thread saves it
    std::atomic<double> heldRate{0.0};      // the sample rate it was held at; 0 while nothing is held
    std::vector<float> window;
    std::vector<std::complex<float>> twiddle, work;
    std::vector<int> reversed;
    std::array<std::vector<float>, 2> input, output, smooth, phase;
    std::array<float, bins> apart{}, turns{};
    devices::Random random;
    devices::Smoother mixGlide;
    std::int64_t frames{};
    int position{}, since{};
    bool holding{};
};

} // namespace alien::stock
