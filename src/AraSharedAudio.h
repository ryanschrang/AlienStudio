// PARITY-38 part 5: a decoded ARA source handed to a sandbox worker without copying it through the event ring. The host
// writes it to a file in the temporary folder and the worker maps that file, so both read the same pages.
#pragma once

#include <juce_audio_basics/juce_audio_basics.h>
#include <juce_core/juce_core.h>

#include <memory>

namespace alien::ara {

class SharedAudio {
public:
    // Null when the file cannot be written.
    static std::unique_ptr<SharedAudio> write(const juce::File& folder, std::uint64_t key, const juce::AudioBuffer<float>& audio) {
        const auto file = folder.getChildFile("ara-" + juce::String(static_cast<juce::int64>(key)) + ".pcm");
        if (!folder.createDirectory()) return {};
        file.deleteFile();
        std::unique_ptr<SharedAudio> shared(new SharedAudio(file));
        juce::FileOutputStream out(file);
        if (!out.openedOk()) return {};
        bool ok = out.writeInt(magic) && out.writeInt(audio.getNumChannels()) && out.writeInt64(audio.getNumSamples());
        for (int c = 0; ok && c < audio.getNumChannels(); ++c)
            ok = out.write(audio.getReadPointer(c), sizeof(float) * static_cast<size_t>(audio.getNumSamples()));
        out.flush();
        return ok && out.getStatus().wasOk() ? std::move(shared) : nullptr;
    }
    // A worker may still have it mapped, and then the delete waits for the next clear-out of the temporary folder.
    ~SharedAudio() { path.deleteFile(); }
    const juce::File& file() const noexcept { return path; }

    static constexpr int magic = 0x4d435041;   // "APCM"

private:
    explicit SharedAudio(juce::File f) : path(std::move(f)) {}
    juce::File path;
};

// The audio of such a file, as a buffer that reads the mapping and keeps it open. Null for anything else.
inline std::shared_ptr<const juce::AudioBuffer<float>> openSharedAudio(const juce::File& file) {
    struct Mapped {
        juce::MemoryMappedFile map;
        juce::AudioBuffer<float> buffer;
        explicit Mapped(const juce::File& f) : map(f, juce::MemoryMappedFile::readOnly) {}
    };
    auto held = std::make_shared<Mapped>(file);
    auto* data = static_cast<char*>(held->map.getData());
    if (data == nullptr || held->map.getSize() < 16) return {};
    const auto magic = juce::ByteOrder::littleEndianInt(data);
    const auto channels = static_cast<int>(juce::ByteOrder::littleEndianInt(data + 4));
    const auto frames = static_cast<juce::int64>(juce::ByteOrder::littleEndianInt64(data + 8));
    if (static_cast<int>(magic) != SharedAudio::magic || channels < 1 || channels > 32 || frames < 1 || frames > 0x7fffffff
        || static_cast<juce::int64>(held->map.getSize()) < 16 + static_cast<juce::int64>(sizeof(float)) * channels * frames)
        return {};
    std::vector<float*> pointers;
    for (int c = 0; c < channels; ++c) pointers.push_back(reinterpret_cast<float*>(data + 16) + static_cast<size_t>(c) * static_cast<size_t>(frames));
    held->buffer.setDataToReferTo(pointers.data(), channels, static_cast<int>(frames));
    return {held, &held->buffer};
}

}  // namespace alien::ara
