#pragma once
#include <juce_audio_formats/juce_audio_formats.h>
#include <juce_gui_basics/juce_gui_basics.h>
#include <algorithm>
#include <functional>
#include <memory>
#include <vector>

// REQ-25: an audio preview of a closed project: "<name>.preview.ogg" beside the project file, holding the Song's first
// seconds. It is written by "Save preview" and after a Song export, and the Open dialog plays it without loading the
// project.
namespace alien::project_preview {
inline constexpr double seconds = 20.0;   // at 48 kHz this fits SamplePreview's buffer

inline juce::File fileFor(const juce::File& project) {
    return project.getSiblingFile(project.getFileNameWithoutExtension() + ".preview.ogg");
}

// Writes the first `seconds` of a rendered audio file as the preview. On failure the previous preview is left alone.
inline bool writeFromAudio(const juce::File& rendered, const juce::File& target) {
    juce::AudioFormatManager formats;
    formats.registerBasicFormats();
    std::unique_ptr<juce::AudioFormatReader> reader(formats.createReaderFor(rendered));
    if (reader == nullptr || reader->lengthInSamples <= 0 || reader->sampleRate < 8000) return false;
    juce::TemporaryFile temporary(target);
    {
        std::unique_ptr<juce::OutputStream> stream = temporary.getFile().createOutputStream();
        if (stream == nullptr) return false;
        auto writer = juce::OggVorbisAudioFormat().createWriterFor(stream, juce::AudioFormatWriterOptions{}
            .withSampleRate(reader->sampleRate).withNumChannels(2).withBitsPerSample(32).withQualityOptionIndex(4));
        const auto frames = std::min<juce::int64>(reader->lengthInSamples, static_cast<juce::int64>(seconds * reader->sampleRate));
        if (writer == nullptr || !writer->writeFromAudioReader(*reader, 0, frames)) return false;
    }
    return temporary.overwriteTargetFileWithTemporary();
}

inline bool read(const juce::File& preview, std::vector<float>& left, std::vector<float>& right, double& rate) {
    juce::AudioFormatManager formats;
    formats.registerBasicFormats();
    std::unique_ptr<juce::AudioFormatReader> reader(formats.createReaderFor(preview));
    if (reader == nullptr || reader->lengthInSamples <= 0 || reader->sampleRate <= 0) return false;
    const auto frames = static_cast<int>(std::min<juce::int64>(reader->lengthInSamples,
                                                               static_cast<juce::int64>(seconds * reader->sampleRate)));
    juce::AudioBuffer<float> audio(2, frames);
    if (!reader->read(&audio, 0, frames, 0, true, true)) return false;
    left.assign(audio.getReadPointer(0), audio.getReadPointer(0) + frames);
    right.assign(audio.getReadPointer(1), audio.getReadPointer(1) + frames);
    rate = reader->sampleRate;
    return true;
}

class OpenDialogPreview : public juce::FilePreviewComponent {
public:
    std::function<void(const std::vector<float>& left, const std::vector<float>& right, double rate)> play;
    std::function<void()> stop;

    OpenDialogPreview() {
        addAndMakeVisible(label); addAndMakeVisible(button);
        label.setJustificationType(juce::Justification::centred);
        label.setText("No preview", juce::dontSendNotification);
        button.setEnabled(false);
        button.onClick = [this] {
            std::vector<float> left, right;
            double rate = 0;
            if (play && read(preview, left, right, rate)) play(left, right, rate);
        };
        setSize(220, 80);
    }
    ~OpenDialogPreview() override { if (stop) stop(); }
    void selectedFileChanged(const juce::File& file) override {
        if (stop) stop();
        preview = fileFor(file);
        const bool there = file.hasFileExtension("alienstudio") && preview.existsAsFile();
        button.setEnabled(there);
        label.setText(there ? "Preview from " + preview.getLastModificationTime().formatted("%Y-%m-%d %H:%M") : juce::String("No preview"),
                      juce::dontSendNotification);
    }
    juce::Button& playButton() { return button; }
    juce::String text() const { return label.getText(); }
    void resized() override {
        auto area = getLocalBounds().reduced(8);
        label.setBounds(area.removeFromTop(area.getHeight() / 2));
        button.setBounds(area.withSizeKeepingCentre(std::min(120, area.getWidth()), std::min(28, area.getHeight())));
    }
private:
    juce::File preview;
    juce::Label label;
    juce::TextButton button{"Play preview"};
};
}
