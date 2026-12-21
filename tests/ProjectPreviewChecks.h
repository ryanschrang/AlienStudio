#pragma once
#include "ProjectPreview.h"

// REQ-25: the audio preview of a closed project.
static void projectPreviewChecks() {
    namespace preview = alien::project_preview;
    juce::TemporaryFile folder("");
    const auto dir = folder.getFile();
    require(dir.createDirectory().wasOk(), "preview test folder");
    const auto project = dir.getChildFile("Night Drive.alienstudio");
    require(project.replaceWithText("x"), "a project file");
    require(preview::fileFor(project) == dir.getChildFile("Night Drive.preview.ogg"), "the preview sits beside its project");

    const auto render = dir.getChildFile("render.wav");
    {
        juce::AudioBuffer<float> tone(2, 48000 * 25);
        for (int c = 0; c < 2; ++c)
            for (int i = 0; i < tone.getNumSamples(); ++i) tone.setSample(c, i, 0.25f * std::sin(i * 0.05f));
        std::unique_ptr<juce::OutputStream> out = render.createOutputStream();
        auto writer = juce::WavAudioFormat().createWriterFor(out, juce::AudioFormatWriterOptions{}
            .withSampleRate(48000).withNumChannels(2).withBitsPerSample(16));
        require(writer != nullptr && writer->writeFromAudioSampleBuffer(tone, 0, tone.getNumSamples()), "a rendered song");
    }
    require(preview::writeFromAudio(render, preview::fileFor(project)), "a preview is written from rendered audio");
    std::vector<float> left, right;
    double rate = 0;
    require(preview::read(preview::fileFor(project), left, right, rate) && rate == 48000.0 && left.size() == right.size()
            && std::abs(static_cast<int>(left.size()) - 48000 * 20) < 4096, "it keeps the first 20 seconds");
    require(!preview::writeFromAudio(project, dir.getChildFile("bad.preview.ogg"))
            && !dir.getChildFile("bad.preview.ogg").existsAsFile(), "a file that is not audio writes nothing");

    int played = 0, stopped = 0;
    preview::OpenDialogPreview panel;
    panel.play = [&](const std::vector<float>& l, const std::vector<float>&, double r) { if (!l.empty() && r == 48000.0) ++played; };
    panel.stop = [&] { ++stopped; };
    panel.selectedFileChanged(project);
    require(panel.playButton().isEnabled() && panel.text().startsWith("Preview from "), "the dialog shows the preview's date");
    panel.playButton().onClick();
    require(played == 1, "and plays it");
    panel.selectedFileChanged(dir.getChildFile("Other.alienstudio"));
    require(!panel.playButton().isEnabled() && panel.text() == "No preview" && stopped > 0, "a project without one says so and goes quiet");
    dir.deleteRecursively();
    std::puts("PASS: a closed project has an audio preview");
}
