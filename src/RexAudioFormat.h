#pragma once

// PARITY-03: AudioFormatManager registration for .rex / .rx2 (see RexImport.h / docs/AUDIO_REX.md).

#include "RexImport.h"
#include <juce_audio_formats/juce_audio_formats.h>
#include <vector>

namespace alien {

namespace rex_format_detail {

// Floating-point reader: when usesFloatingPointData is true, dest buffers are float bit-patterns.
class BufferReader final : public juce::AudioFormatReader {
public:
    BufferReader(std::vector<float> leftIn, std::vector<float> rightIn, double rate)
        : juce::AudioFormatReader(nullptr, "REX"), left(std::move(leftIn)), right(std::move(rightIn)) {
        sampleRate = rate;
        bitsPerSample = 32;
        usesFloatingPointData = true;
        lengthInSamples = static_cast<juce::int64>(left.size());
        numChannels = right.empty() ? 1u : 2u;
    }

    bool readSamples(int* const* destSamples, int numDestChannels, int startOffsetInDestBuffer,
                     juce::int64 startSampleInFile, int numSamples) override {
        clearSamplesBeyondAvailableLength(destSamples, numDestChannels, startOffsetInDestBuffer,
                                          startSampleInFile, numSamples, lengthInSamples);
        if (destSamples == nullptr || numSamples <= 0 || startSampleInFile >= lengthInSamples)
            return true;
        auto* const* floatDest = reinterpret_cast<float* const*>(destSamples);
        const auto begin = static_cast<int>(startSampleInFile);
        for (int i = 0; i < numSamples; ++i) {
            const auto index = begin + i;
            if (index < 0 || index >= static_cast<int>(left.size())) break;
            if (numDestChannels > 0 && floatDest[0] != nullptr)
                floatDest[0][startOffsetInDestBuffer + i] = left[static_cast<std::size_t>(index)];
            if (numDestChannels > 1 && floatDest[1] != nullptr) {
                floatDest[1][startOffsetInDestBuffer + i] = right.empty()
                    ? left[static_cast<std::size_t>(index)]
                    : right[static_cast<std::size_t>(index)];
            }
        }
        return true;
    }

private:
    std::vector<float> left, right;
};

inline juce::AudioFormatReader* readerFromImport(rex::ImportResult&& imported, juce::InputStream* stream,
                                                 bool deleteStreamIfOpeningFails) {
    if (!imported.clip) {
        if (deleteStreamIfOpeningFails) delete stream;
        return nullptr;
    }
    auto left = std::move(imported.clip->left);
    auto right = std::move(imported.clip->right);
    const auto rate = imported.clip->sampleRate;
    if (deleteStreamIfOpeningFails) delete stream;
    return new BufferReader(std::move(left), std::move(right), rate);
}

inline juce::AudioFormatReader* readerFromStream(juce::InputStream* in, bool deleteStreamIfOpeningFails,
                                                 const juce::String& extension) {
    if (in == nullptr) return nullptr;
    juce::MemoryBlock block;
    const auto read = in->readIntoMemoryBlock(block);
    if (read <= 0 || block.getSize() == 0) {
        if (deleteStreamIfOpeningFails) delete in;
        return nullptr;
    }
    return readerFromImport(rex::importData(block, extension), in, deleteStreamIfOpeningFails);
}

} // namespace rex_format_detail

class Rex1AudioFormat final : public juce::AudioFormat {
public:
    Rex1AudioFormat() : juce::AudioFormat("REX", juce::StringArray{".rex"}) {}
    juce::Array<int> getPossibleSampleRates() override { return {}; }
    juce::Array<int> getPossibleBitDepths() override { return {}; }
    bool canDoStereo() override { return true; }
    bool canDoMono() override { return true; }
    juce::AudioFormatReader* createReaderFor(juce::InputStream* in, bool deleteStreamIfOpeningFails) override {
        return rex_format_detail::readerFromStream(in, deleteStreamIfOpeningFails, ".rex");
    }
    std::unique_ptr<juce::AudioFormatWriter> createWriterFor(std::unique_ptr<juce::OutputStream>&,
                                                             const juce::AudioFormatWriterOptions&) override {
        return nullptr;
    }
    using juce::AudioFormat::createWriterFor;
};

class Rex2AudioFormat final : public juce::AudioFormat {
public:
    Rex2AudioFormat() : juce::AudioFormat("REX2", juce::StringArray{".rx2"}) {}
    juce::Array<int> getPossibleSampleRates() override { return {}; }
    juce::Array<int> getPossibleBitDepths() override { return {}; }
    bool canDoStereo() override { return true; }
    bool canDoMono() override { return true; }
    bool isCompressed() override { return true; }
    juce::AudioFormatReader* createReaderFor(juce::InputStream* in, bool deleteStreamIfOpeningFails) override {
        return rex_format_detail::readerFromStream(in, deleteStreamIfOpeningFails, ".rx2");
    }
    std::unique_ptr<juce::AudioFormatWriter> createWriterFor(std::unique_ptr<juce::OutputStream>&,
                                                             const juce::AudioFormatWriterOptions&) override {
        return nullptr;
    }
    using juce::AudioFormat::createWriterFor;
};

inline constexpr bool rexImportSupported = true;

template <typename FormatManager>
inline void registerRex(FormatManager& formats) {
    formats.registerFormat(new Rex1AudioFormat(), false);
    formats.registerFormat(new Rex2AudioFormat(), false);
}

} // namespace alien
