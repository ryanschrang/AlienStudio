#pragma once
#include <juce_audio_formats/juce_audio_formats.h>

// M4A / AAC import (PARITY-03). JUCE's Windows Media reader decodes anything Media Foundation can, including AAC in
// an MP4 container, but it only claims .mp3, .wma and a few other extensions, so AudioFormatManager would never offer
// it an .m4a file. This format claims the AAC extensions and hands the stream to that reader. Read only.
namespace alien {

#if JUCE_WINDOWS && JUCE_USE_WINDOWS_MEDIA_FORMAT
class M4aAudioFormat final : public juce::AudioFormat {
public:
    M4aAudioFormat() : juce::AudioFormat("M4A / AAC", juce::StringArray{".m4a", ".aac"}) {}
    juce::Array<int> getPossibleSampleRates() override { return {}; }
    juce::Array<int> getPossibleBitDepths() override { return {}; }
    bool canDoStereo() override { return true; }
    bool canDoMono() override { return true; }
    bool isCompressed() override { return true; }
    juce::AudioFormatReader* createReaderFor(juce::InputStream* in, bool deleteStreamIfOpeningFails) override {
        return media.createReaderFor(in, deleteStreamIfOpeningFails);
    }
    std::unique_ptr<juce::AudioFormatWriter> createWriterFor(std::unique_ptr<juce::OutputStream>&, const juce::AudioFormatWriterOptions&) override {
        return nullptr;
    }
    using juce::AudioFormat::createWriterFor;
private:
    juce::WindowsMediaAudioFormat media;
};
// True where this build can decode M4A / AAC.
inline constexpr bool m4aSupported = true;
template <typename FormatManager>
inline void registerM4a(FormatManager& formats) { formats.registerFormat(new M4aAudioFormat(), false); }
#else
inline constexpr bool m4aSupported = false;
template <typename FormatManager>
inline void registerM4a(FormatManager&) {}
#endif

}
