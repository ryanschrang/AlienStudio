#pragma once
#include "SampleBrowser.h"
#include "AudioFileWrite.h"
#include "ExternalFileDrop.h"

static void sampleBrowserChecks() {
    alien::timeline::Timeline tempoSong;
    tempoSong.tempo = 80; // The live project BPM, not this cached base, is authoritative.
    require(tempoSong.setTempoChange(960, 180) && tempoSong.setTempoChange(1920, 90), "preview tempo-map fixture");
    const auto target = [&](bool song, bool playing, std::int64_t position, std::int64_t cursor) {
        return alien::sample_preview::tempoTarget(tempoSong, 120, song, playing, position, cursor);
    };
    require(!target(false, true, 960, 1920).song && target(false, true, 960, 1920).bpm == 120,
        "Session, Steps and Rack previews keep the project BPM");
    require(target(true, true, 959, 1920).bpm == 120 && target(true, true, 960, 0).bpm == 180
        && target(true, true, 1920, 0).bpm == 90, "Song preview tempo changes at the exact map boundaries");
    require(target(true, false, 1920, 960).bpm == 180 && target(true, true, -1, 1920).bpm == 90,
        "stopped Song and an unpublished playhead use the insertion cursor");
    require(target(true, true, 0, 1920).bpm == 120 && target(true, false, 1920, -1).bpm == 120,
        "loop wraps and negative cursor fallback return to the base tempo");
    {   // T1-10: the tempo course a preview plays through, from the beat it would start on.
        namespace sp = alien::sample_preview;
        const auto sameValue = [](double a, double b) { return std::abs(a - b) < 1.0e-9; };
        require(sp::previewStartTick(tempoSong, true, 0, 500) == 960 && sp::previewStartTick(tempoSong, true, 959, 0) == 960
            && sp::previewStartTick(tempoSong, true, 960, 0) == 1920 && sp::previewStartTick(tempoSong, false, 960, 500) == 500
            && sp::previewStartTick(tempoSong, true, -1, 700) == 700, "a playing preview starts on the next quarter note, a stopped one at the cursor");
        auto course = sp::tempoCourse(tempoSong, 120, 0);
        require(course.size() == 3 && course[0] == sp::TempoSpan{1, 120} && course[1] == sp::TempoSpan{1, 180}
            && course[2].bpm == 90 && sameValue(course[2].beats, (5 - .5 - 1.0 / 3) * 1.5), "a course splits at each change and lasts five seconds");
        course = sp::tempoCourse(tempoSong, 120, 1920);
        require(course.size() == 1 && course[0].bpm == 90 && sameValue(course[0].beats, 7.5), "after the last change the course is one tempo");
        require(target(true, true, 0, 0).course.size() == 2 && target(true, true, 0, 0).startTick == 960 && target(true, true, 960, 0).course.size() == 1
            && target(true, true, 960, 0).startTick == 1920 && target(false, true, 0, 0).course.empty(),
            "the Song target carries the course from the beat it would start on; Session has none");
        auto looped = tempoSong; looped.loopEnabled = true; looped.loopStart = 0; looped.loopEnd = 1920;
        require(sp::previewStartTick(looped, true, 1500, 0) == 0 && sp::previewStartTick(looped, true, 2000, 0) == 2880,
            "the next beat at the loop end is the loop start");
        course = sp::tempoCourse(looped, 120, 960);
        double seconds = 0; for (const auto& span : course) seconds += span.beats * 60 / span.bpm;
        require(course.size() > 4 && course[0] == sp::TempoSpan{1, 180} && course[1] == sp::TempoSpan{1, 120}
            && course[2] == sp::TempoSpan{1, 180} && sameValue(seconds, 5), "a loop sends the course back to the loop start");
        auto edited = tempoSong; require(edited.setTempoChange(2880, 100), "edit the tempo map");
        require(sp::tempoMapFingerprint(edited, 120) != sp::tempoMapFingerprint(tempoSong, 120)
            && sp::tempoMapFingerprint(looped, 120) != sp::tempoMapFingerprint(tempoSong, 120)
            && sp::tempoMapFingerprint(tempoSong, 125) != sp::tempoMapFingerprint(tempoSong, 120)
            && sp::tempoMapFingerprint(tempoSong, 120) == sp::tempoMapFingerprint(alien::timeline::Timeline(tempoSong), 120),
            "the map fingerprint changes with any tempo change, the loop or the project tempo, and only then");
        alien::timeline::Timeline dense; dense.loopEnabled = true; dense.loopStart = 0; dense.loopEnd = 240;
        require(dense.setTempoChange(60, 200) && dense.setTempoChange(120, 199) && dense.setTempoChange(180, 200), "dense loop fixture");
        course = sp::tempoCourse(dense, 199, 0);
        seconds = 0; for (const auto& span : course) seconds += span.beats * 60 / span.bpm;
        require(course.size() == sp::maxCourseSpans && sameValue(seconds, 5), "a dense loop stops splitting at the span limit and still lasts five seconds");
    }
    const auto root = juce::File::getSpecialLocation(juce::File::tempDirectory).getNonexistentChildFile("AlienSampleBrowser", "", false);
    require(root.createDirectory().wasOk(), "sample browser fixture directory");
    alien::SessionAudioClip clip; clip.sampleRate = 8000; clip.channels = 1; clip.frames = 8000 * 6; clip.left.assign(clip.frames, .2f); clip.buildWaveform();
    std::atomic<bool> cancel{false}; juce::String error;
    const auto wav = root.getChildFile("Deep/Kick.wav"); require(wav.getParentDirectory().createDirectory().wasOk(), "sample subfolder");
    require(alien::writeClipWav(wav, clip, cancel, error), "write browser audio fixture");
    root.getChildFile("ignore.txt").replaceWithText("ignored");
    require(alien::SampleBrowser::supported(juce::File("C:/Snare.MP3")) && !alien::SampleBrowser::supported(root.getChildFile("ignore.txt")), "WAV and MP3 extension filtering");
    for (const auto* sampleName : {"Lead.flac", "Pad.FLAC", "Strings.aiff", "Vox.AIF", "FX.ogg", "Perc.OGG"}) {
        const auto f = root.getChildFile(sampleName);
        require(alien::SampleBrowser::supported(f), "SampleBrowser lists FLAC/AIFF/AIF/OGG");
        require(alien::sampledrag::decode(alien::sampledrag::encode(f)) == f, "sampledrag preserves FLAC/AIFF/AIF/OGG");
        require(alien::filedrop::anySample(juce::StringArray{f.getFullPathName()}), "filedrop::anySample accepts FLAC/AIFF/AIF/OGG");
    }
    require(alien::SampleBrowser::supported(juce::File("C:/Groove.MID")) && alien::SampleBrowser::supported(juce::File("C:/Chords.midi")), "MIDI clips are listed too");
    require(alien::mididrag::decode(alien::mididrag::encode(juce::File("C:/My Clips/Groove.mid"))) == juce::File("C:/My Clips/Groove.mid"), "a MIDI drag keeps its full path");
    for (const juce::var bad : {juce::var(3), juce::var("alien-midi-clip\nrelative.mid"), juce::var("alien-midi-clip\nC:/song.wav"), juce::var("alien-local-sample\nC:/clip.mid"),
                                juce::var("alien-midi-clip\nC:/one.mid\nC:/two.mid")})
        require(alien::mididrag::decode(bad) == juce::File{}, "malformed MIDI clip payload refused");
    require(alien::sampledrag::encode(juce::File("C:/clip.mid")).isVoid() && alien::sampledrag::decode(alien::mididrag::encode(juce::File("C:/clip.mid"))) == juce::File{},
            "a MIDI clip is never a sample drag, so Session and Song ignore it");
    {
        alien::SampleBrowser browser; browser.setSize(360, 400); browser.addToDesktop(0); browser.setVisible(true); browser.scan(root);
        auto pump = [] { juce::MessageManager::getInstance()->runDispatchLoopUntil(10); };
        for (int i = 0; i < 400 && browser.resultCount() == 0; ++i) pump();
        require(browser.resultCount() == 1 && browser.selectedFile() == wav, "recursive scan selects WAV and excludes other files");
        juce::TextEditor* search = nullptr; juce::Button* preview = nullptr; juce::Button* import = nullptr;
        for (auto* c : browser.getChildren()) {
            if (auto* editor = dynamic_cast<juce::TextEditor*>(c); editor && editor->getName() == "Sample search") search = editor;
            if (auto* button = dynamic_cast<juce::Button*>(c)) {
                if (button->getButtonText() == "Preview 5s") preview = button;
                if (button->getButtonText() == "Import to empty Session cell") import = button;
            }
            require(browser.getLocalBounds().contains(c->getBounds()), "sample controls fit compact layout");
        }
        require(search && preview && import, "sample browser controls available");
        require(alien::sampledrag::decode(browser.dragDescriptionFor(0)) == wav, "drag payload preserves selected full path with spaces");
        require(browser.dragDescriptionFor(-1).isVoid() && browser.dragDescriptionFor(9).isVoid(), "invalid browser drag rows refused");
        for (const juce::var bad : {juce::var(3), juce::var("alien-local-sample\nrelative.wav"), juce::var("alien-local-sample\nC:/sample.txt"), juce::var("alien-local-sample\nC:/one.wav\nC:/two.wav")})
            require(alien::sampledrag::decode(bad) == juce::File{}, "malformed sample payload refused");
        int dragViews = 0; browser.onDragStarted = [&](bool song) { require(song, "drag destination selector chooses Song"); ++dragViews; };
        for (auto* child : browser.getChildren()) if (auto* combo = dynamic_cast<juce::ComboBox*>(child); combo && child->getName() == "Sample drag destination") combo->setSelectedId(2);
        juce::SparseSet<int> rows; rows.addRange({0, 1});
        require(alien::sampledrag::decode(browser.getDragSourceDescription(rows)) == wav, "list model supplies sample drag description");
        pump(); require(dragViews == 1, "drag start asynchronously reveals selected destination");
        int imports = 0, previews = 0; browser.onImport = [&](const juce::File& file, bool song) { require(file == wav && !song, "explicit Session target"); ++imports; };
        browser.onPreview = [&](const alien::SessionAudioClip& sample, bool matched) { require(!matched && sample.frames == 40000, "preview decoding capped at five seconds"); ++previews; };
        search->setText("DEEP kick", false); search->onTextChange(); require(browser.resultCount() == 1, "search matches case-insensitive path terms");
        require(!import->isEnabled() && preview->isEnabled(), "busy imports do not block browsing");
        preview->onClick(); for (int i = 0; i < 400 && previews == 0; ++i) pump();
        require(previews == 1 && imports == 0, "preview does not import");
        preview->onClick(); browser.stop(); for (int i = 0; i < 10; ++i) pump(); require(previews == 1, "stop invalidates pending decode");
        juce::Slider* sourceBpm = nullptr; juce::ToggleButton* sync = nullptr;
        for (auto* child : browser.getChildren()) {
            if (child->getName() == "Sample source BPM") sourceBpm = dynamic_cast<juce::Slider*>(child);
            if (child->getName() == "Match sample preview tempo") sync = dynamic_cast<juce::ToggleButton*>(child);
        }
        require(sourceBpm && sync, "manual source BPM and tempo-match controls available");
        sync->setToggleState(true, juce::dontSendNotification); sync->onClick(); sourceBpm->setValue(60, juce::dontSendNotification); sourceBpm->onValueChange();
        browser.onPreview = [&](const alien::SessionAudioClip& sample, bool matched) { require(matched && sample.frames == 20000, "faster preview uses source/project tempo ratio"); ++previews; };
        preview->onClick(); for (int i = 0; i < 400 && previews == 1; ++i) pump(); require(previews == 2 && imports == 0, "synced preview does not import");
        sourceBpm->setValue(240, juce::dontSendNotification); sourceBpm->onValueChange();
        browser.onPreview = [&](const alien::SessionAudioClip& sample, bool matched) { require(matched && sample.frames == 40000, "slower preview stays within five-second playback cap"); ++previews; };
        preview->onClick(); for (int i = 0; i < 400 && previews == 2; ++i) pump(); require(previews == 3, "slower preview rendered");
        preview->onClick(); browser.setProjectTempo(140); for (int i = 0; i < 400 && previews == 3; ++i) pump();
        require(previews == 4, "a project tempo change during a render renders the preview again at the new tempo, once");
        sourceBpm->setValue(30, juce::dontSendNotification); sourceBpm->onValueChange(); require(!preview->isEnabled(), "unsupported BPM ratio disables preview");
        sync->setToggleState(false, juce::dontSendNotification); sync->onClick(); require(preview->isEnabled(), "original-tempo preview remains available");
        juce::ToggleButton* matchKey = nullptr; juce::ComboBox* sourceKey = nullptr; juce::ComboBox* targetKey = nullptr;
        for (auto* child : browser.getChildren()) {
            if (child->getName() == "Match sample preview key") matchKey = dynamic_cast<juce::ToggleButton*>(child);
            if (child->getName() == "Sample source key") sourceKey = dynamic_cast<juce::ComboBox*>(child);
            if (child->getName() == "Sample preview target key") targetKey = dynamic_cast<juce::ComboBox*>(child);
        }
        require(matchKey && sourceKey && targetKey && sourceKey->getNumItems() == 12 && sourceKey->getSelectedId() == 1 && targetKey->getSelectedId() == 1, "source and target key controls available, both starting at C");
        targetKey->setSelectedId(3, juce::sendNotificationSync); require(preview->isEnabled() && !matchKey->getToggleState(), "key controls change nothing until Match key is on");
        matchKey->setToggleState(true, juce::dontSendNotification); matchKey->onClick();
        browser.onPreview = [&](const alien::SessionAudioClip& sample, bool matched) { require(!matched && sample.frames == 40000, "key-shifted preview keeps its length"); ++previews; };
        preview->onClick(); for (int i = 0; i < 400 && previews == 4; ++i) pump(); require(previews == 5 && imports == 0, "key-shifted preview rendered without importing");
        bool keyStatus = false;
        for (auto* child : browser.getChildren()) if (auto* l = dynamic_cast<juce::Label*>(child); l && l->getText().contains("key C to D (+2 semitones)")) keyStatus = true;
        require(keyStatus, "status line names the key shift");
        sync->setToggleState(true, juce::dontSendNotification); sync->onClick(); sourceBpm->setValue(70, juce::dontSendNotification); sourceBpm->onValueChange();
        require(preview->isEnabled(), "half-tempo preview shifted up stays in range");
        targetKey->setSelectedId(11, juce::sendNotificationSync);
        require(!preview->isEnabled() && preview->getTooltip().contains("key shift"), "half-tempo preview shifted down is refused with a reason");
        matchKey->setToggleState(false, juce::dontSendNotification); matchKey->onClick(); require(preview->isEnabled(), "turning Match key off allows the tempo-only preview");
        sync->setToggleState(false, juce::dontSendNotification); sync->onClick();

        const auto projectTarget = targetKey->getItemId(targetKey->getNumItems() - 1);
        require(targetKey->getItemText(targetKey->getNumItems() - 1) == "Project", "target menu offers the project key");
        targetKey->setSelectedId(projectTarget, juce::sendNotificationSync);
        require(preview->isEnabled(), "the project target only applies when Match key is on");
        matchKey->setToggleState(true, juce::dontSendNotification); matchKey->onClick();
        require(!preview->isEnabled() && preview->getTooltip().contains("Set a project key"), "undefined project key explains why Preview is unavailable");
        search->onReturnKey();
        require(previews == 5, "keyboard audition also refuses an undefined project key");
        browser.setProjectScale({true, 2, alien::ScaleType::major});
        require(preview->isEnabled(), "defining the project key enables preview");
        preview->onClick();
        browser.setProjectScale({true, 4, alien::ScaleType::naturalMinor});
        for (int i = 0; i < 400 && previews == 5; ++i) pump();
        for (int i = 0; i < 10; ++i) pump();
        bool projectKeyStatus = false;
        for (auto* child : browser.getChildren())
            if (auto* label = dynamic_cast<juce::Label*>(child); label && label->getText().contains("key C to E (+4 semitones)"))
                projectKeyStatus = true;
        require(previews == 6 && imports == 0 && projectKeyStatus, "a project root change during a render renders the preview once, at the new root, and reports the shift");
        browser.setProjectScale({});
        require(!preview->isEnabled(), "clearing the project key disables the followed target");
        targetKey->setSelectedId(3, juce::sendNotificationSync);
        require(preview->isEnabled(), "a manual target still works without a project key");

        browser.setImportEnabled(true, true); import->onClick(); require(imports == 1, "import requires explicit action");
        search->setText("no match", false); search->onTextChange(); require(browser.dragDescriptionFor(0).isVoid(), "empty filtered list has no stale drag payload"); require(browser.resultCount() == 0 && !import->isEnabled() && !preview->isEnabled(), "empty search clears stale actions");
    }
    {
        // The Starter Pack: shown at once from its button, with its samples and its MIDI clips.
        alien::SampleBrowser browser; browser.setSize(360, 400); browser.addToDesktop(0); browser.setVisible(true);
        const juce::File pack{juce::String(ALIEN_STARTER_PACK_DIR)};
        browser.setStarterFolder(pack); browser.showStarterPack();
        for (int i = 0; i < 400 && browser.resultCount() == 0; ++i) juce::MessageManager::getInstance()->runDispatchLoopUntil(10);
        const auto clips = alien::starterPack::midiClips(pack);
        require(browser.resultCount() == static_cast<int>(alien::starterPack::drumSamples(pack).size() + clips.size()), "the Starter Pack button browses the pack's samples and MIDI clips");
        // A MIDI clip row drags as a MIDI clip; it cannot be previewed or imported as audio.
        int midiRow = -1;
        for (int row = 0; row < browser.resultCount() && midiRow < 0; ++row)
            if (alien::mididrag::decode(browser.dragDescriptionFor(row)) == clips.back().file) midiRow = row;
        require(midiRow >= 0, "the last Starter Pack clip is a MIDI drag source");
        juce::ListBox* list = nullptr; juce::Button* preview = nullptr; juce::Button* import = nullptr; juce::Label* status = nullptr;
        for (auto* c : browser.getChildren()) {
            if (auto* l = dynamic_cast<juce::ListBox*>(c)) list = l;
            if (auto* b = dynamic_cast<juce::Button*>(c); b && b->getButtonText() == "Preview 5s") preview = b;
            if (auto* b = dynamic_cast<juce::Button*>(c); b && b->getButtonText() == "Import to empty Session cell") import = b;
            if (auto* l = dynamic_cast<juce::Label*>(c); l && l->getText().contains("samples and")) status = l;
        }
        require(list && preview && import && status, "the status line counts samples and MIDI clips");
        browser.setImportEnabled(true, true);
        list->selectRow(midiRow);
        require(!preview->isEnabled() && !import->isEnabled() && !browser.selectedIsSample(), "a MIDI clip cannot be previewed or imported as audio");
        require(status->getText().startsWith("MIDI clip: drag it into the piano roll"), "and the status line says how to use it");
        juce::File dragged; int sampleDrags = 0;
        browser.onMidiDragStarted = [&](const juce::File& file) { dragged = file; };
        browser.onDragStarted = [&](bool) { ++sampleDrags; };
        juce::SparseSet<int> rows; rows.addRange({midiRow, midiRow + 1});
        require(alien::mididrag::decode(browser.getDragSourceDescription(rows)) == clips.back().file, "the list supplies the MIDI drag");
        for (int i = 0; i < 5; ++i) juce::MessageManager::getInstance()->runDispatchLoopUntil(10);
        require(dragged == clips.back().file && sampleDrags == 0, "dragging a MIDI clip asks the owner to show where it can land, not the sample destination");
        juce::Button* starter = nullptr;
        for (auto* c : browser.getChildren()) if (auto* b = dynamic_cast<juce::Button*>(c); b && b->getButtonText() == "Starter Pack") starter = b;
        require(starter && starter->isEnabled(), "the Starter Pack button is offered");
        browser.setStarterFolder(pack.getChildFile("missing")); require(!starter->isEnabled(), "and disabled when the pack is missing");
    }
    {
        const auto folder = root.getChildFile("Tempo"); require(folder.createDirectory().wasOk(), "tempo fixture folder");
        alien::SessionAudioClip loop; loop.sampleRate = 8000; loop.channels = 1; loop.frames = 8000 * 15; loop.left.assign(loop.frames, 0.f);
        const auto beat = 60.0 / 128 * 8000;
        for (int b = 0; b * beat < static_cast<double>(loop.frames); ++b)
            for (int n = 0; n < 400 && static_cast<std::size_t>(b * beat) + static_cast<std::size_t>(n) < loop.frames; ++n)
                loop.left[static_cast<std::size_t>(b * beat) + static_cast<std::size_t>(n)] = .8f * std::exp(-n / 80.f) * (n % 2 == 0 ? 1.f : -1.f);
        loop.buildWaveform();
        alien::SessionAudioClip flat; flat.sampleRate = 8000; flat.channels = 1; flat.frames = 8000 * 6; flat.left.assign(flat.frames, .2f); flat.buildWaveform();
        std::atomic<bool> writing{false}; juce::String writeError;
        require(alien::writeClipWav(folder.getChildFile("Flat.wav"), flat, writing, writeError) && alien::writeClipWav(folder.getChildFile("Loop.wav"), loop, writing, writeError), "write tempo fixtures");
        const auto loopBytes = folder.getChildFile("Loop.wav").getSize();
        alien::SampleBrowser browser; browser.setSize(360, 400); browser.addToDesktop(0); browser.setVisible(true); browser.scan(folder);
        auto pump = [] { juce::MessageManager::getInstance()->runDispatchLoopUntil(10); };
        for (int i = 0; i < 400 && browser.resultCount() == 0; ++i) pump();
        juce::Slider* bpm = nullptr; juce::Button* detect = nullptr; juce::Button* stop = nullptr; juce::ListBox* list = nullptr; juce::Label* status = nullptr;
        for (auto* c : browser.getChildren()) {
            if (c->getName() == "Sample source BPM") bpm = dynamic_cast<juce::Slider*>(c);
            if (c->getName() == "Detect sample BPM") detect = dynamic_cast<juce::Button*>(c);
            if (auto* b = dynamic_cast<juce::Button*>(c); b && b->getButtonText() == "Stop") stop = b;
            if (auto* l = dynamic_cast<juce::ListBox*>(c)) list = l;
            if (auto* l = dynamic_cast<juce::Label*>(c); l && l->getText().contains("samples (limit")) status = l;
            require(browser.getLocalBounds().contains(c->getBounds()), "the tempo row fits the compact layout");
        }
        require(browser.resultCount() == 2 && bpm && detect && stop && list && status, "tempo controls available");
        auto waitFor = [&](const juce::String& text) { for (int i = 0; i < 800 && !status->getText().contains(text); ++i) pump(); return status->getText().contains(text); };
        int previews = 0, imports = 0; browser.onPreview = [&](const alien::SessionAudioClip&, bool) { ++previews; }; browser.onImport = [&](const juce::File&, bool) { ++imports; };

        list->selectRow(1); require(browser.selectedFile().getFileName() == "Loop.wav" && detect->isEnabled(), "a sample can be detected");
        detect->onClick(); require(!detect->isEnabled() && status->getText() == "Detecting tempo...", "the button waits for the result");
        require(waitFor("Estimated"), "the loop's tempo is found");
        require(std::abs(bpm->getValue() - 128) <= .5 && detect->isEnabled(), "the result fills in Source BPM");
        require(status->getText().contains("half or double"), "and says it may be off by an octave");
        require(previews == 0 && imports == 0 && folder.getChildFile("Loop.wav").getSize() == loopBytes, "detecting does not preview, import or change the file");

        bpm->setValue(99, juce::dontSendNotification); list->selectRow(0);
        detect->onClick(); require(waitFor("No steady tempo"), "a flat sample reports no tempo");
        require(juce::approximatelyEqual(bpm->getValue(), 99.0), "and keeps the BPM already set");

        list->selectRow(1); detect->onClick(); stop->onClick();
        require(status->getText() == "Tempo detection stopped." && detect->isEnabled(), "Stop abandons detection");
        for (int i = 0; i < 100; ++i) pump();
        require(juce::approximatelyEqual(bpm->getValue(), 99.0), "and a late result is discarded");

        detect->onClick(); list->selectRow(0);
        for (int i = 0; i < 100; ++i) pump();
        require(juce::approximatelyEqual(bpm->getValue(), 99.0) && detect->isEnabled(), "choosing another sample discards the result");

        detect->onClick(); bpm->setValue(101, juce::dontSendNotification); bpm->onValueChange();
        for (int i = 0; i < 100; ++i) pump();
        require(juce::approximatelyEqual(bpm->getValue(), 101.0), "a typed BPM wins over a pending result");
    }
    {
        const auto folder = root.getChildFile("Key"); require(folder.createDirectory().wasOk(), "key fixture folder");
        // F minor chords, written at a low sample rate to keep the fixture small.
        alien::SessionAudioClip chords; chords.sampleRate = 8000; chords.channels = 1; chords.frames = 8000 * 12; chords.left.assign(chords.frames, 0.f);
        const std::array<std::array<int, 3>, 4> progression{{{0, 3, 7}, {5, 8, 12}, {7, 10, 14}, {0, 3, 7}}};
        for (std::size_t n = 0; n < chords.frames; ++n) {
            const auto& chord = progression[(n / 8000) % progression.size()];
            for (const auto interval : chord)
                for (int partial = 1; partial <= 3; ++partial)
                    chords.left[n] += .1f / static_cast<float>(partial) * static_cast<float>(std::sin(2 * juce::MathConstants<double>::pi * 440 * std::pow(2.0, (65 + interval - 69) / 12.0) * partial * static_cast<double>(n) / 8000));
        }
        chords.buildWaveform();
        alien::SessionAudioClip flat; flat.sampleRate = 8000; flat.channels = 1; flat.frames = 8000 * 6; flat.left.assign(flat.frames, .2f); flat.buildWaveform();
        std::atomic<bool> writing{false}; juce::String writeError;
        require(alien::writeClipWav(folder.getChildFile("Flat.wav"), flat, writing, writeError) && alien::writeClipWav(folder.getChildFile("Keys.wav"), chords, writing, writeError), "write key fixtures");
        const auto bytes = folder.getChildFile("Keys.wav").getSize();
        alien::SampleBrowser browser; browser.setSize(360, 400); browser.addToDesktop(0); browser.setVisible(true); browser.scan(folder);
        auto pump = [] { juce::MessageManager::getInstance()->runDispatchLoopUntil(10); };
        for (int i = 0; i < 400 && browser.resultCount() == 0; ++i) pump();
        juce::ComboBox* source = nullptr; juce::Button* detect = nullptr; juce::Button* tempo = nullptr; juce::Button* stop = nullptr; juce::ListBox* list = nullptr; juce::Label* status = nullptr;
        for (auto* c : browser.getChildren()) {
            if (c->getName() == "Sample source key") source = dynamic_cast<juce::ComboBox*>(c);
            if (c->getName() == "Detect sample key") detect = dynamic_cast<juce::Button*>(c);
            if (c->getName() == "Detect sample BPM") tempo = dynamic_cast<juce::Button*>(c);
            if (auto* b = dynamic_cast<juce::Button*>(c); b && b->getButtonText() == "Stop") stop = b;
            if (auto* l = dynamic_cast<juce::ListBox*>(c)) list = l;
            if (auto* l = dynamic_cast<juce::Label*>(c); l && l->getText().contains("samples (limit")) status = l;
            require(browser.getLocalBounds().contains(c->getBounds()), "the key row fits the compact layout");
        }
        require(browser.resultCount() == 2 && source && detect && tempo && stop && list && status, "key controls available");
        auto waitFor = [&](const juce::String& text) { for (int i = 0; i < 800 && !status->getText().contains(text); ++i) pump(); return status->getText().contains(text); };
        int previews = 0, imports = 0; browser.onPreview = [&](const alien::SessionAudioClip&, bool) { ++previews; }; browser.onImport = [&](const juce::File&, bool) { ++imports; };

        list->selectRow(1); require(browser.selectedFile().getFileName() == "Keys.wav" && detect->isEnabled(), "a sample's key can be detected");
        detect->onClick(); require(!detect->isEnabled() && !tempo->isEnabled() && status->getText() == "Detecting key...", "both detect buttons wait for the result");
        require(waitFor("Estimated"), "the key is found");
        require(source->getSelectedId() == 6, "the result fills in the source key");
        require(status->getText().contains("F minor") && status->getText().contains("relative Ab major"), "and names the mode and the relative key");
        require(detect->isEnabled() && previews == 0 && imports == 0 && folder.getChildFile("Keys.wav").getSize() == bytes, "detecting does not preview, import or change the file");

        source->setSelectedId(3, juce::dontSendNotification); list->selectRow(0);
        detect->onClick(); require(waitFor("No clear key"), "a flat sample reports no key");
        require(source->getSelectedId() == 3, "and keeps the key already set");

        list->selectRow(1); detect->onClick(); stop->onClick();
        require(status->getText() == "Key detection stopped." && detect->isEnabled(), "Stop abandons detection");
        for (int i = 0; i < 100; ++i) pump();
        require(source->getSelectedId() == 3, "and a late result is discarded");

        detect->onClick(); list->selectRow(0);
        for (int i = 0; i < 100; ++i) pump();
        require(source->getSelectedId() == 3 && detect->isEnabled(), "choosing another sample discards the result");

        list->selectRow(1); detect->onClick(); source->setSelectedId(8, juce::sendNotificationSync);
        for (int i = 0; i < 100; ++i) pump();
        require(source->getSelectedId() == 8, "a chosen key wins over a pending result");
    }
    {
        alien::SampleBrowser browser; browser.setSize(360, 400); browser.addToDesktop(0); browser.setVisible(true);
        browser.scan(wav.getParentDirectory());
        auto pump = [] { juce::MessageManager::getInstance()->runDispatchLoopUntil(10); };
        for (int i = 0; i < 400 && browser.resultCount() == 0; ++i) pump();
        juce::Button* preview = nullptr; juce::ToggleButton* match = nullptr; juce::Slider* source = nullptr;
        const auto hasLabel = [&](const juce::String& text) {
            for (auto* child : browser.getChildren()) if (auto* label = dynamic_cast<juce::Label*>(child); label && label->getText().contains(text)) return true;
            return false;
        };
        for (auto* child : browser.getChildren()) {
            if (child->getName() == "Match sample preview tempo") match = dynamic_cast<juce::ToggleButton*>(child);
            if (child->getName() == "Sample source BPM") source = dynamic_cast<juce::Slider*>(child);
            if (auto* b = dynamic_cast<juce::Button*>(child); b && b->getButtonText() == "Preview 5s") preview = b;
        }
        require(browser.selectedFile() == wav && preview && match && source, "Song preview browser fixture");
        source->setValue(90, juce::sendNotificationSync);
        match->setToggleState(true, juce::dontSendNotification); match->onClick();
        browser.setTransportTempo(target(true, true, 0, 0));
        require(hasLabel("Song: 120.0 BPM"), "browser names the Song tempo target");
        int previews = 0, stops = 0, imports = 0; std::size_t frames = 0;
        browser.onStop = [&] { ++stops; };
        browser.onImport = [&](const juce::File&, bool) { ++imports; };
        browser.onPreview = [&](const alien::SessionAudioClip& audio, bool matched) { require(matched, "Song matched preview carries beat-alignment intent"); ++previews; frames = audio.frames; };
        browser.tempoForPreview = [&] { return target(true, true, 960, 0); };
        preview->onClick();
        browser.tempoForPreview = nullptr;
        for (int i = 0; i < 400 && previews == 0; ++i) pump();
        require(previews == 1 && frames == 40000 && imports == 0 && hasLabel("Song: 180.0 BPM") && hasLabel("90.0 to 90.0 BPM"),
            "preview refreshes its target at the click and renders for the beat it starts on (90 BPM after the next beat) without importing");
        auto previousStops = stops;
        browser.setTransportTempo(target(true, true, 1200, 0));
        require(stops == previousStops, "movement inside a tempo segment does not stop the preview");
        browser.setTransportTempo(target(true, true, 1920, 0));
        require(stops == previousStops + 1 && hasLabel("Song tempo changed"), "a map boundary stops an active matched preview");
        preview->onClick(); browser.setTransportTempo(target(true, true, 0, 0));
        for (int i = 0; i < 400 && previews == 1; ++i) pump();
        for (int i = 0; i < 10; ++i) pump();
        require(previews == 2 && frames == 40000 && hasLabel("Song: 120.0 BPM") && hasLabel("following the Song tempo (90.0 to 180.0 BPM)"),
            "a loop wrap during a render renders the preview for the new position, following the tempo changes ahead of it");
        // The engine still playing that preview: it plays through the change by itself.
        bool sounding = true;
        browser.previewSounding = [&] { return sounding; };
        previousStops = stops;
        browser.setTransportTempo(target(true, true, 960, 0));
        for (int i = 0; i < 10; ++i) pump();
        require(previews == 2 && stops == previousStops && hasLabel("Song: 180.0 BPM") && hasLabel("following the Song tempo"),
            "a preview following the Song tempo is not restarted when the playhead crosses a change");
        // Editing the map is not the playhead crossing it: the preview is matched again.
        require(tempoSong.setTempoChange(2880, 100), "edit the tempo map during a preview");
        browser.setTransportTempo(target(true, true, 960, 0));
        require(hasLabel("Song tempo map changed. Matching the preview again"), "a tempo map edit during a sounding preview matches it again");
        for (int i = 0; i < 400 && previews == 2; ++i) pump();
        require(previews == 3 && imports == 0 && hasLabel("(90.0 to 100.0 BPM)"), "and the new preview follows the edited map");
        require(tempoSong.removeTempoChange(2880), "restore the tempo map");
        browser.setTransportTempo(target(true, true, 960, 0));
        for (int i = 0; i < 400 && previews == 3; ++i) pump();
        require(previews == 4, "restoring the map matches it again too");
        // A render that would now start on a later beat with a different course is rendered again for that beat.
        browser.tempoForPreview = [&] { return target(true, true, 0, 0); };
        preview->onClick();
        browser.tempoForPreview = nullptr;
        browser.setTransportTempo(target(true, true, 1000, 0));
        for (int i = 0; i < 400 && previews == 4; ++i) pump();
        for (int i = 0; i < 10; ++i) pump();
        require(previews == 5 && hasLabel("90.0 to 90.0 BPM"), "a late render is rendered again for the beat it will start on, once");
        sounding = false; previousStops = stops;
        browser.setTransportTempo(target(true, true, 1920, 0));
        require(stops == previousStops + 1 && hasLabel("Press Preview"), "a preview that has finished is not started again by a tempo change");
        sounding = true; source->setValue(30, juce::sendNotificationSync); previousStops = stops;
        browser.setTransportTempo(target(true, true, 960, 0));
        for (int i = 0; i < 30; ++i) pump();
        require(previews == 5 && stops > previousStops && hasLabel("ratio"), "a new tempo outside the stretch range stops the preview with the reason");
        source->setValue(90, juce::sendNotificationSync);
        browser.previewSounding = nullptr;
        browser.setTransportTempo(target(true, false, 0, 1920));
        preview->onClick();
        for (int i = 0; i < 400 && previews == 5; ++i) pump();
        require(previews == 6 && frames == 40000 && imports == 0, "stopped Song preview renders at the cursor's 90 BPM");
        previousStops = stops;
        browser.transportSeek();
        require(stops == previousStops + 1 && hasLabel("Song position changed"), "explicit same-tempo seek stops a matched audition");
        preview->onClick(); browser.transportSeek();
        for (int i = 0; i < 400 && previews == 6; ++i) pump();
        for (int i = 0; i < 10; ++i) pump();
        require(previews == 7 && imports == 0, "a seek during a render renders the preview once more, aligned to the new position");
        bool stillSounding = true;
        browser.previewSounding = [&] { return stillSounding; };
        browser.transportSeek();
        require(hasLabel("Aligning the preview again"), "a seek while the preview sounds aligns it again");
        for (int i = 0; i < 400 && previews == 7; ++i) pump();
        require(previews == 8 && imports == 0, "and the realigned preview is handed to the engine");
        stillSounding = false; previousStops = stops;
        browser.transportSeek();
        require(stops == previousStops + 1 && hasLabel("Press Preview to align"), "a finished preview is not restarted by a seek");
        browser.previewSounding = nullptr;
        match->setToggleState(false, juce::dontSendNotification); match->onClick();
        previousStops = stops;
        browser.setTransportTempo(target(false, true, 1920, 0));
        require(stops == previousStops && hasLabel("Project: 120.0 BPM"), "original-tempo previews ignore tempo changes and label the new context");
        browser.transportSeek();
        require(stops == previousStops, "explicit seek does not stop an unmatched browser preview");
        browser.onStop = nullptr;
    }
    {
        const auto multiRoot = root.getChildFile("MultiFormat");
        require(multiRoot.createDirectory().wasOk(), "multi-format browser fixture directory");
        juce::AudioBuffer<float> tone(1, 8000 * 6);
        for (int i = 0; i < tone.getNumSamples(); ++i)
            tone.setSample(0, i, 0.2f * static_cast<float>(std::sin(2.0 * juce::MathConstants<double>::pi * 220.0 * i / 8000.0)));
        auto writeFmt = [&](const juce::File& target, juce::AudioFormat& fmt, int bits, int quality = 0) {
            target.deleteFile();
            std::unique_ptr<juce::OutputStream> s(target.createOutputStream());
            if (!s) return false;
            auto w = fmt.createWriterFor(s, juce::AudioFormatWriterOptions().withSampleRate(8000.0).withNumChannels(1)
                .withBitsPerSample(bits).withQualityOptionIndex(quality));
            const bool ok = w && w->writeFromAudioSampleBuffer(tone, 0, tone.getNumSamples());
            w.reset();
            return ok;
        };
        juce::FlacAudioFormat flacFmt; juce::AiffAudioFormat aiffFmt; juce::OggVorbisAudioFormat oggFmt;
        require(writeFmt(multiRoot.getChildFile("Loop.flac"), flacFmt, 16), "write browser FLAC fixture");
        require(writeFmt(multiRoot.getChildFile("Pad.aiff"), aiffFmt, 16), "write browser AIFF fixture");
        require(writeFmt(multiRoot.getChildFile("Vox.ogg"), oggFmt, 32, 6), "write browser OGG fixture");

        alien::SampleBrowser browser; browser.setSize(360, 400); browser.addToDesktop(0); browser.setVisible(true);
        browser.scan(multiRoot);
        auto pump = [] { juce::MessageManager::getInstance()->runDispatchLoopUntil(10); };
        for (int i = 0; i < 400 && browser.resultCount() < 3; ++i) pump();
        require(browser.resultCount() == 3, "SampleBrowser recursive scan finds FLAC, AIFF and OGG files");
        int previews = 0;
        browser.onPreview = [&](const alien::SessionAudioClip& sample, bool matched) {
            require(!matched && sample.frames == 40000, "multi-format browser preview renders five seconds");
            ++previews;
        };
        for (auto* c : browser.getChildren()) {
            if (auto* b = dynamic_cast<juce::Button*>(c); b && b->getButtonText() == "Preview 5s") {
                b->onClick();
                break;
            }
        }
        for (int i = 0; i < 400 && previews == 0; ++i) pump();
        require(previews == 1, "Preview 5s succeeds on scanned multi-format sample");
    }
    {
        const auto drums = root.getChildFile("LibraryDrums");
        const auto music = root.getChildFile("LibraryMusic");
        require(drums.createDirectory().wasOk() && music.createDirectory().wasOk(), "library place folders");
        alien::SessionAudioClip tone; tone.sampleRate = 8000; tone.channels = 1; tone.frames = 2000; tone.left.assign(tone.frames, .2f); tone.buildWaveform();
        std::atomic<bool> writing{false}; juce::String writeError;
        const auto kick = drums.getChildFile("Kick_128bpm_Cmin.wav");
        const auto pad = music.getChildFile("Pad_100bpm_Fmaj.wav");
        require(alien::writeClipWav(kick, tone, writing, writeError) && alien::writeClipWav(pad, tone, writing, writeError), "library browser fixtures");
        alien::SampleBrowser browser; browser.setSize(360, 400); browser.addToDesktop(0); browser.setVisible(true);
        browser.useLibraryStore(root.getChildFile("browser-library.json"));
        juce::String error;
        std::atomic<bool> cancel{false};
        auto supported = [](const juce::File& file) { return alien::SampleBrowser::supported(file); };
        auto audio = [](const juce::File& file) { return alien::audio_import::isSupportedFile(file); };
        require(browser.library().addPlace(drums, error) && browser.library().ingest(0, cancel, supported, audio), "index the drum place");
        require(browser.library().addPlace(music, error) && browser.library().ingest(1, cancel, supported, audio), "index the music place");
        require(browser.library().setFavorite(kick, true) && browser.library().setTagsCsv(kick, "dusty"), "star and tag the kick");
        browser.showLibraryResults();
        for (int i = 0; i < 20; ++i) juce::MessageManager::getInstance()->runDispatchLoopUntil(10);
        require(browser.resultCount() == 2, "the library lists both places at once");
        juce::TextEditor* search = nullptr; juce::TextEditor* bpm = nullptr; juce::ComboBox* collection = nullptr; juce::ComboBox* places = nullptr; juce::Button* similar = nullptr;
        for (auto* child : browser.getChildren()) {
            require(browser.getLocalBounds().contains(child->getBounds()), "library controls fit the compact browser");
            if (child->getName() == "Sample search") search = dynamic_cast<juce::TextEditor*>(child);
            if (child->getName() == "Sample BPM filter") bpm = dynamic_cast<juce::TextEditor*>(child);
            if (child->getName() == "Sample collection") collection = dynamic_cast<juce::ComboBox*>(child);
            if (child->getName() == "Sample places") places = dynamic_cast<juce::ComboBox*>(child);
            if (child->getName() == "Find similar sounds") similar = dynamic_cast<juce::Button*>(child);
        }
        require(search && bpm && collection && places && similar && places->getSelectedId() == 2, "places, collection, bpm and similar controls are in the browser");
        search->setText("dusty", false); search->onTextChange();
        require(browser.resultCount() == 1 && browser.selectedFile() == kick, "search matches a saved tag across places");
        search->setText({}, false); search->onTextChange();
        collection->setSelectedId(2, juce::sendNotificationSync);
        require(browser.resultCount() == 1 && browser.selectedFile() == kick, "Favorites shows the starred sample");
        collection->setSelectedId(1, juce::sendNotificationSync);
        bpm->setText("120-140", false); bpm->onTextChange();
        require(browser.resultCount() == 1 && browser.selectedFile() == kick, "the bpm filter uses the saved tempo");
        bpm->setText({}, false); bpm->onTextChange();
        require(browser.resultCount() == 2, "clearing the bpm filter restores both places");
        places->setSelectedId(10, juce::sendNotificationSync); // first pinned place (drums)
        require(browser.resultCount() == 1 && browser.selectedFile() == kick, "single place filter shows the drum place");
        juce::Button* discover = nullptr; juce::Button* local = nullptr;
        for (auto* child : browser.getChildren()) {
            if (child->getName() == "Sample browser discover mode") discover = dynamic_cast<juce::Button*>(child);
            if (child->getName() == "Sample browser local mode") local = dynamic_cast<juce::Button*>(child);
        }
        require(discover && local, "Discover/Local toggles exist in library browser");
        discover->triggerClick();
        require(browser.isDiscoverMode(), "Discover opens from a single place");
        local->triggerClick();
        require(!browser.isDiscoverMode() && places->getSelectedId() == 10 && browser.resultCount() == 1
                    && browser.selectedFile() == kick,
                "returning from Discover keeps the selected place");
    }
    {
        // C9 / BROWSE-01: Discover tab offline catalog (no Splice credentials).
        alien::SampleBrowser browser;
        browser.setSize(360, 420);
        browser.addToDesktop(0);
        browser.setVisible(true);
        browser.setStarterFolder(alien::starterPack::folder());
        juce::Button* discover = nullptr;
        juce::Button* local = nullptr;
        juce::Button* connect = nullptr;
        for (auto* child : browser.getChildren()) {
            if (child->getName() == "Sample browser discover mode") discover = dynamic_cast<juce::Button*>(child);
            if (child->getName() == "Sample browser local mode") local = dynamic_cast<juce::Button*>(child);
            if (child->getName() == "Connect Splice") connect = dynamic_cast<juce::Button*>(child);
            require(browser.getLocalBounds().contains(child->getBounds()), "discover mode controls fit compact layout");
        }
        require(discover && local && connect && !connect->isEnabled() && !browser.isDiscoverMode(), "Discover/Local toggle and disabled Connect Splice");
        discover->triggerClick();
        require(browser.isDiscoverMode() && browser.resultCount() == static_cast<int>(alien::splice::offlineCatalog().size()),
                "Discover shows the offline catalog");
        juce::TextEditor* search = nullptr;
        juce::ComboBox* dragDestination = nullptr;
        for (auto* child : browser.getChildren()) {
            if (child->getName() == "Sample search") search = dynamic_cast<juce::TextEditor*>(child);
            if (child->getName() == "Sample drag destination") dragDestination = dynamic_cast<juce::ComboBox*>(child);
        }
        require(search != nullptr, "discover search field");
        require(dragDestination != nullptr && dragDestination->isVisible(), "Discover keeps Session/Song drag destination");
        dragDestination->setSelectedId(2, juce::dontSendNotification);
        require(dragDestination->getSelectedId() == 2, "Discover can choose Song drag destination");
        search->setText("dusty", false);
        search->onTextChange();
        require(browser.resultCount() == 1 && browser.selectedFile() == juce::File{},
                "remote Discover placeholder has no local file yet");
        search->setText("kick", false);
        search->onTextChange();
        require(browser.resultCount() >= 1, "offline Discover filters Starter Pack kicks");
        local->triggerClick();
        require(!browser.isDiscoverMode(), "Local restores folder browsing");
    }
    require(root.deleteRecursively(), "remove sample fixtures");
}
