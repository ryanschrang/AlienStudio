#pragma once
// The looper's saved audio: a binary block that follows the effect's usual XML in its state, so the audio is
// not base64 text inside the XML (the host base64-encodes the whole state once). Each lane is 24-bit FLAC,
// scaled down first when an overdubbed loop peaks past full scale. Everything read back is checked: a short or
// damaged block loads as no loops, or as the lanes that did decode.
#include "LooperDsp.h"
#include <juce_audio_formats/juce_audio_formats.h>
#include <array>
#include <optional>

namespace alien::stock::looperstate {

inline constexpr int magic = 0x524c5041;   // "APLR"
inline constexpr int version = 1;

struct Lane {
    int length{};        // frames; 0: nothing to save
    float scale{1.0f};   // what the decoded samples are multiplied by
    bool muted{};
    int offset{};        // see dsp::Looper::Loop
    juce::MemoryBlock flac;
};
struct Saved {
    double rate{};
    int base{};
    bool stopped{};
    std::array<Lane, dsp::Looper::lanes> lanes;
};

inline Lane encode(const dsp::Looper::Loop& loop) {
    Lane lane;
    const int length = static_cast<int>(std::min(loop.left.size(), loop.right.size()));
    if (length <= 0) return lane;
    float peak = 1.0f;
    for (const auto* channel : {&loop.left, &loop.right})
        for (float v : *channel) peak = std::max(peak, std::abs(v));
    juce::AudioBuffer<float> audio(2, length);
    audio.copyFrom(0, 0, loop.left.data(), length);
    audio.copyFrom(1, 0, loop.right.data(), length);
    if (peak > 1.0f) audio.applyGain(1.0f / peak);
    std::unique_ptr<juce::OutputStream> stream = std::make_unique<juce::MemoryOutputStream>(lane.flac, false);
    juce::FlacAudioFormat format;
    // The rate written here is nominal; the block records the real one.
    auto writer = format.createWriterFor(stream, juce::AudioFormatWriterOptions{}.withSampleRate(48000.0).withNumChannels(2).withBitsPerSample(24));
    if (!writer || !writer->writeFromAudioSampleBuffer(audio, 0, length)) { lane.flac.reset(); return lane; }
    writer.reset();   // finishes the stream, and trims the block to what was written
    lane.length = length;
    lane.scale = peak;
    lane.offset = loop.offset;
    return lane;
}

inline std::optional<dsp::Looper::Loop> decode(const Lane& lane) {
    if (lane.length <= 0 || lane.flac.isEmpty()) return std::nullopt;
    juce::FlacAudioFormat format;
    std::unique_ptr<juce::AudioFormatReader> reader(
        format.createReaderFor(new juce::MemoryInputStream(lane.flac.getData(), lane.flac.getSize(), false), true));
    if (!reader || reader->numChannels != 2 || reader->lengthInSamples != lane.length) return std::nullopt;
    juce::AudioBuffer<float> audio(2, lane.length);
    if (!reader->read(&audio, 0, lane.length, 0, true, true)) return std::nullopt;
    audio.applyGain(lane.scale);
    dsp::Looper::Loop loop;
    loop.left.assign(audio.getReadPointer(0), audio.getReadPointer(0) + lane.length);
    loop.right.assign(audio.getReadPointer(1), audio.getReadPointer(1) + lane.length);
    loop.muted = lane.muted;
    loop.offset = lane.offset;
    return loop;
}

// Appends the block to `destination`. Lanes are taken in order while the block stays within `budget` bytes;
// one that does not fit is left out and reported in `left out`.
inline void append(const Saved& saved, juce::MemoryBlock& destination, std::size_t budget, std::array<bool, dsp::Looper::lanes>& leftOut) {
    constexpr std::size_t header = 4 + 4 + 8 + 4 + 1, laneHeader = 4 + 4 + 1 + 4 + 4;
    std::size_t used = header + saved.lanes.size() * laneHeader;
    juce::MemoryOutputStream out(destination, true);
    out.writeInt(magic); out.writeInt(version); out.writeDouble(saved.rate); out.writeInt(saved.base); out.writeBool(saved.stopped);
    for (std::size_t i = 0; i < saved.lanes.size(); ++i) {
        const auto& lane = saved.lanes[i];
        const bool present = lane.length > 0;
        const bool fits = present && used + lane.flac.getSize() <= budget;
        leftOut[i] = present && !fits;
        if (fits) used += lane.flac.getSize();
        out.writeInt(fits ? lane.length : 0);
        out.writeFloat(lane.scale);
        out.writeBool(lane.muted);
        out.writeInt(lane.offset);
        out.writeInt(fits ? static_cast<int>(lane.flac.getSize()) : 0);
        if (fits) out.write(lane.flac.getData(), lane.flac.getSize());
    }
}

inline std::optional<Saved> read(const void* data, std::size_t size) {
    juce::MemoryInputStream in(data, size, false);
    const auto left = [&in] { return in.getTotalLength() - in.getPosition(); };
    if (left() < 21 || in.readInt() != magic || in.readInt() != version) return std::nullopt;
    Saved saved;
    saved.rate = in.readDouble(); saved.base = in.readInt(); saved.stopped = in.readBool();
    if (!(saved.rate >= 1000.0 && saved.rate <= 768000.0) || saved.base < 0) return std::nullopt;
    const int maxFrames = static_cast<int>(std::lround(saved.rate * dsp::Looper::maxSeconds));
    for (auto& lane : saved.lanes) {
        if (left() < 17) return std::nullopt;
        lane.length = in.readInt(); lane.scale = in.readFloat(); lane.muted = in.readBool(); lane.offset = in.readInt();
        const int bytes = in.readInt();
        if (lane.length < 0 || lane.length > maxFrames || bytes < 0 || bytes > left() || lane.offset < 0 || lane.offset > maxFrames || !std::isfinite(lane.scale) || lane.scale < 1.0f || lane.scale > 1.0e6f)
            return std::nullopt;
        if (bytes > 0) in.readIntoMemoryBlock(lane.flac, bytes);
        else lane.length = 0;
    }
    return saved;
}

}  // namespace alien::stock::looperstate
