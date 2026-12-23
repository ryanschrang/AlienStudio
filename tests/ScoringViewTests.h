#pragma once
// PARITY-43: timecode and video from the Song view, through its menus and a file drop.
static void scoringViewChecks() {
    Rig rig; auto& canvas = rig.c;
    const auto choose = [&](const juce::String& label) {
        int id = 0; for (const auto& item : rig.menu.items()) if (item.text == label && item.enabled && id == 0) id = item.id;
        require(id != 0 && rig.menu.done != nullptr, ("the Song menu offers " + label).toRawUTF8()); auto done = rig.menu.done; done(id);
    };
    const auto ruler = [&](std::int64_t tick) { return juce::Point<int>{juce::roundToInt(canvas.xForTick(static_cast<double>(tick))), TimelineCanvas::markerStripHeight + TimelineCanvas::loopStripHeight + 8}; };
    const auto settings = [&] { return rig.controller.document().scoring; };

    rig.rightClick(ruler(bar)); choose("Show timecode on the ruler");
    require(settings().showTimecode, "the ruler can show timecode");
    rig.rightClick(ruler(bar)); choose("29.97 fps drop");
    require(settings().rate == alien::timecode::Rate::fps2997Drop, "the frame rate is chosen from the menu");
    rig.rightClick(ruler(bar)); choose("25 fps");

    rig.rightClick(ruler(bar)); choose("Add hit point here");
    require(rig.t().markers.size() == 1 && rig.t().markers.front().lockSeconds >= 0.0, "a hit point is a marker locked to its time");

    const juce::TemporaryFile video(".mp4");
    require(video.getFile().replaceWithText("not a real video"), "a file to drop");
    int shown = 0; rig.view.onShowVideo = [&] { ++shown; };
    canvas.zoomToFit();
    require(canvas.isInterestedInFileDrag({video.getFile().getFullPathName()}), "the Song view takes a video file");
    canvas.filesDropped({video.getFile().getFullPathName()}, juce::roundToInt(canvas.xForTick(2.0 * bar)), 200);
    const double expected = rig.controller.songTempo().secondsBetween(0.0, 2.0 * bar);
    require(settings().videoPath == video.getFile().getFullPathName() && std::abs(settings().videoStart - expected) < 0.3 && shown == 1,
        "a dropped video starts where it was dropped and its window opens");
    canvas.setCursor(bar, false);
    rig.rightClick(ruler(bar)); choose("Start the video at the cursor");
    require(std::abs(settings().videoStart - rig.controller.songTempo().secondsBetween(0.0, bar)) < 1e-9, "the video can start at the cursor");
    rig.rightClick(ruler(bar)); choose("Remove video");
    require(settings().videoPath.isEmpty(), "the video can be removed");

    // The picture is drawn from the Song mix's own clock: the mix is aligned to the video before muxing.
    const juce::TemporaryFile mix(".wav"), aligned(".wav");
    {
        juce::WavAudioFormat wav;
        std::unique_ptr<juce::OutputStream> stream = mix.getFile().createOutputStream();
        auto writer = wav.createWriterFor(stream, juce::AudioFormatWriterOptions{}.withSampleRate(48000).withNumChannels(2).withBitsPerSample(16));
        juce::AudioBuffer<float> tone(2, 48000);
        for (int i = 0; i < tone.getNumSamples(); ++i) for (int c = 0; c < 2; ++c) tone.setSample(c, i, i < 24000 ? 0.25f : 0.75f);
        require(writer != nullptr && writer->writeFromAudioSampleBuffer(tone, 0, tone.getNumSamples()), "write a mix");
    }
    const auto sampleAt = [&](double seconds) {
        juce::WavAudioFormat wav;
        const std::unique_ptr<juce::AudioFormatReader> reader(wav.createReaderFor(aligned.getFile().createInputStream().release(), true));
        juce::AudioBuffer<float> one(2, 1);
        reader->read(&one, 0, 1, static_cast<juce::int64>(seconds * 48000), true, true);
        return std::make_pair(one.getSample(0, 0), reader->lengthInSamples);
    };
    juce::String error;
    require(alien::video::alignMix(mix.getFile(), aligned.getFile(), 0.75, 1.0, error), "a video starting late skips the mix before it");
    require(std::abs(sampleAt(0.0).first - 0.75f) < 0.001f && sampleAt(0.5).first == 0.0f && sampleAt(0.0).second == 48000,
        "the audio starts where the video does and is as long as the video");
    require(alien::video::alignMix(mix.getFile(), aligned.getFile(), -0.5, 2.0, error), "a video starting before the Song");
    require(sampleAt(0.25).first == 0.0f && std::abs(sampleAt(0.75).first - 0.25f) < 0.001f, "gets silence in front");
}
