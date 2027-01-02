// CLAP hosting (PARITY-38): the format finds a CLAP effect and a CLAP instrument, creates them, runs audio through the
// effect, plays the instrument from MIDI (note on/off at their sample offsets, all-notes-off, controllers, the level
// parameter), drives parameters, saves and restores state, reports latency, and refuses what it does not host (a note
// effect, a missing file, a file that is not a CLAP). A floating-window GUI and an embedded GUI (a native child window of
// the editor, with resizing) are driven through their editors. The plugins are small plain-C++ CLAPs built beside this test; the
// path is the first argument.
#include "PluginScan.h"

#include <iostream>
#include <thread>

#if JUCE_WINDOWS
#include <windows.h>
#endif

using namespace alien;

static int failures = 0;
static void check(bool ok, const juce::String& message) {
    if (!ok) { std::cerr << "FAILED: " << message << '\n'; ++failures; }
}

static float firstSample(const juce::AudioBuffer<float>& b, int channel = 0) { return b.getSample(channel, 0); }

struct TestPlayHead final : juce::AudioPlayHead {
    juce::Optional<PositionInfo> getPosition() const override { return info; }
    PositionInfo info;
};

// What the app's own listener would hear from a parameter, and on which thread.
struct Heard final : juce::AudioProcessorParameter::Listener {
    void parameterValueChanged(int, float value) override { note("value " + juce::String(value, 3)); }
    void parameterGestureChanged(int, bool starting) override { note(starting ? "begin" : "end"); }
    void note(const juce::String& what) {
        events.add(what);
        offMessageThread = offMessageThread || !juce::MessageManager::existsAndIsCurrentThread();
    }
    juce::StringArray events;
    bool offMessageThread = false;
};

int main(int argc, char** argv) {
    if (argc < 2) { std::cerr << "usage: ClapHostTests <plugin.clap>\n"; return 2; }
    juce::ScopedJuceInitialiser_GUI juceInitialiser;
    const juce::File file(argv[1]);
    check(file.existsAsFile(), "the test CLAP plugin was built: " + file.getFullPathName());

    // The format is registered and counts as a hosted format.
    check(isHostedPluginFormat(clapFormatName), "CLAP is a hosted format");
    juce::AudioPluginFormatManager formats;
    addHostingFormats(formats);
    clap::PluginFormat* format = nullptr;
    for (auto* f : formats.getFormats()) if (f->getName() == clapFormatName) format = dynamic_cast<clap::PluginFormat*>(f);
    check(format != nullptr, "addHostingFormats registers the CLAP format");
    if (format == nullptr) return 1;
    check(scan::isHostedBundleName(file), "the scanner treats a .clap file as a plugin to scan");
    check(!scan::isHostedBundleName(juce::File("x.txt")), "other files are not plugins");

    // Scan: the effect and the instrument are listed; the note effect in the same file is not.
    check(format->fileMightContainThisPluginType(file.getFullPathName()), "a .clap file might contain a plugin");
    check(!format->fileMightContainThisPluginType(file.getSiblingFile("nothing.clap").getFullPathName()), "a missing file does not");
    check(!format->fileMightContainThisPluginType(juce::File::getSpecialLocation(juce::File::tempDirectory).getFullPathName()), "a folder is not a .clap");
    juce::OwnedArray<juce::PluginDescription> found;
    format->findAllTypesForFile(found, file.getFullPathName());
    check(found.size() == 3, "two CLAP effects and a CLAP instrument are listed (found " + juce::String(found.size()) + ")");
    if (found.size() != 3) return 1;
    juce::PluginDescription description, synthDescription, panelDescription;
    for (auto* d : found) (d->isInstrument ? synthDescription : d->name == "Alien CLAP Panel" ? panelDescription : description) = *d;
    check(synthDescription.name == "Alien CLAP Synth" && synthDescription.isInstrument && synthDescription.category == "Instrument"
              && synthDescription.numInputChannels == 0 && synthDescription.numOutputChannels == 2,
          "the instrument is described as an instrument with no audio input");
    check(description.name == "Alien CLAP Gain" && description.pluginFormatName == "CLAP" && !description.isInstrument, "the description names the effect");
    check(description.manufacturerName == "Alien Studio" && description.version == "1.0", "vendor and version are read");
    check(format->doesPluginStillExist(description) && !format->pluginNeedsRescanning(description), "an unchanged file needs no rescan");

    // A folder search finds the file.
    juce::FileSearchPath path(file.getParentDirectory().getFullPathName());
    check(format->searchPathsForPlugins(path, false, false).contains(file.getFullPathName()), "a folder search finds the .clap file");
    check(format->getDefaultLocationsToSearch().getNumPaths() > 0, "there are default CLAP folders");

    // Create it.
    juce::String error;
    auto plugin = format->createInstanceFromDescription(description, 48000.0, 256, error);
    check(plugin != nullptr, "the effect is created: " + error);
    if (plugin == nullptr) return 1;
    check(plugin->getTotalNumInputChannels() == 2 && plugin->getTotalNumOutputChannels() == 2, "it is stereo in and out");
    check(!plugin->acceptsMidi() && !plugin->hasEditor(), "an effect without MIDI or an editor window");

    // Parameter: one, named, default 1.0 over 0..2 so 0.5 normalised.
    auto& parameters = plugin->getParameters();
    check(parameters.size() == 1, "one parameter is exposed");
    auto* gain = parameters[0];
    check(gain->getName(32) == "Gain", "parameter name");
    check(std::abs(gain->getValue() - 0.5f) < 1e-6f && std::abs(gain->getDefaultValue() - 0.5f) < 1e-6f, "its default is 1.0 of 0..2");
    check(gain->getText(1.0f, 16) == "2.00x", "the plugin's own text is used (got " + gain->getText(1.0f, 16) + ")");
    check(std::abs(gain->getValueForText("1.5") - 0.75f) < 1e-6f, "text to value goes through the plugin");

    // Audio: default gain 1.0 passes the signal; latency is reported after prepare.
    plugin->setRateAndBufferSizeDetails(48000.0, 256);
    plugin->prepareToPlay(48000.0, 256);
    check(plugin->getLatencySamples() == 5, "latency comes from the plugin (got " + juce::String(plugin->getLatencySamples()) + ")");
    juce::AudioBuffer<float> block(2, 256);
    juce::MidiBuffer midi;
    auto fill = [&](float left, float right) { for (int i = 0; i < 256; ++i) { block.setSample(0, i, left); block.setSample(1, i, right); } };
    fill(0.25f, -0.5f);
    plugin->processBlock(block, midi);
    check(std::abs(firstSample(block, 0) - 0.25f) < 1e-6f && std::abs(firstSample(block, 1) + 0.5f) < 1e-6f, "unity gain passes the audio");

    // A parameter change reaches the plugin on the next block.
    gain->setValue(1.0f);   // normalised 1.0 is 2.0x
    fill(0.25f, -0.5f);
    plugin->processBlock(block, midi);
    check(std::abs(firstSample(block, 0) - 0.5f) < 1e-6f && std::abs(firstSample(block, 1) + 1.0f) < 1e-6f, "the gain parameter doubles the audio");
    check(std::abs(block.getSample(0, 255) - 0.5f) < 1e-6f, "the whole block is changed");

    // State: save at 2.0x, change to 0, restore, and the audio and the parameter agree again.
    juce::MemoryBlock saved;
    plugin->getStateInformation(saved);
    check(saved.getSize() == 4, "state is what the plugin wrote (" + juce::String((int) saved.getSize()) + " bytes)");
    gain->setValue(0.0f);
    fill(0.25f, 0.25f);
    plugin->processBlock(block, midi);
    check(firstSample(block) == 0.0f, "gain 0 silences the audio");
    plugin->setStateInformation(saved.getData(), static_cast<int>(saved.getSize()));
    check(std::abs(gain->getValue() - 1.0f) < 1e-6f, "the parameter follows the restored state");
    fill(0.25f, 0.25f);
    plugin->processBlock(block, midi);
    check(std::abs(firstSample(block) - 0.5f) < 1e-6f, "the restored state is what the plugin plays (and was not overwritten by a stale change)");
    plugin->setStateInformation("xy", 2);   // a truncated state: the plugin refuses it and nothing breaks
    plugin->processBlock(block, midi);

    // Prepared twice and released, then unprepared audio is left alone.
    plugin->prepareToPlay(44100.0, 128);
    plugin->releaseResources();
    fill(0.125f, 0.125f);
    plugin->processBlock(block, midi);
    check(std::abs(firstSample(block) - 0.125f) < 1e-6f, "a released plugin leaves the audio untouched");
    plugin.reset();

    // Instrument: loads with no audio input and a note input, and plays from MIDI.
    {
        juce::String why;
        auto synth = format->createInstanceFromDescription(synthDescription, 48000.0, 256, why);
        check(synth != nullptr, "the instrument is created: " + why);
        if (synth == nullptr) return 1;
        check(synth->getTotalNumInputChannels() == 0 && synth->getTotalNumOutputChannels() == 2, "an instrument has no input and a stereo output");
        check(synth->acceptsMidi() && !synth->producesMidi(), "an instrument accepts MIDI");
        check(synth->getParameters().size() == 1, "its level parameter is exposed");
        synth->setRateAndBufferSizeDetails(48000.0, 256);
        synth->prepareToPlay(48000.0, 256);
        juce::AudioBuffer<float> out(2, 256);
        juce::MidiBuffer notes;
        auto run = [&](juce::MidiBuffer& m) { out.setSize(2, 256, false, false, true); for (int c = 0; c < 2; ++c) for (int i = 0; i < 256; ++i) out.setSample(c, i, 0.9f); synth->processBlock(out, m); };
        const float velocity = juce::MidiMessage::noteOn(1, 69, (juce::uint8) 100).getFloatVelocity();

        // A note starts and stops at its sample offsets.
        notes.addEvent(juce::MidiMessage::noteOn(1, 69, (juce::uint8) 100), 100);
        notes.addEvent(juce::MidiMessage::noteOff(1, 69), 200);
        run(notes);
        bool silentBefore = true, silentAfter = true, soundsBetween = true;
        for (int i = 0; i < 100; ++i) silentBefore = silentBefore && out.getSample(0, i) == 0.0f;
        for (int i = 100; i < 200; ++i) soundsBetween = soundsBetween && std::abs(std::abs(out.getSample(0, i)) - 0.1f * velocity) < 1e-5f && out.getSample(0, i) == out.getSample(1, i);
        for (int i = 200; i < 256; ++i) silentAfter = silentAfter && out.getSample(0, i) == 0.0f;
        check(silentBefore, "silence before the note-on offset");
        check(soundsBetween, "the note sounds at its velocity between note-on and note-off, on both channels");
        check(silentAfter, "silence from the note-off offset");
        check(notes.isEmpty(), "the instrument consumed the block's MIDI");

        // All notes off releases a held note, even though the CLAP note dialect has no such message.
        notes.addEvent(juce::MidiMessage::noteOn(2, 60, (juce::uint8) 127), 0);
        run(notes);
        check(std::abs(out.getSample(0, 255)) > 0.05f, "a held note keeps sounding");
        notes.addEvent(juce::MidiMessage::allNotesOff(2), 10);
        run(notes);
        check(std::abs(out.getSample(0, 9)) > 0.05f && out.getSample(0, 10) == 0.0f && out.getSample(0, 255) == 0.0f, "all-notes-off silences a held note at its offset");
        run(notes);
        check(out.getSample(0, 0) == 0.0f, "and it stays silent");

        // A controller reaches a plugin that takes MIDI (here volume 0, then full).
        notes.addEvent(juce::MidiMessage::controllerEvent(1, 7, 0), 0);
        notes.addEvent(juce::MidiMessage::noteOn(1, 69, (juce::uint8) 100), 0);
        run(notes);
        check(out.getSample(0, 50) == 0.0f, "controller 7 = 0 mutes the instrument through raw MIDI");
        notes.addEvent(juce::MidiMessage::controllerEvent(1, 7, 127), 0);
        run(notes);
        check(std::abs(std::abs(out.getSample(0, 5)) - 0.1f * velocity) < 1e-5f, "controller 7 = 127 restores it");
        notes.addEvent(juce::MidiMessage::allSoundOff(1), 0);
        run(notes);

        // The level parameter doubles it.
        synth->getParameters()[0]->setValue(1.0f);
        notes.addEvent(juce::MidiMessage::noteOn(1, 69, (juce::uint8) 100), 0);
        run(notes);
        check(std::abs(std::abs(out.getSample(0, 5)) - 0.2f * velocity) < 1e-5f, "the level parameter reaches the instrument");

        // A block with more events than the host reserves room for must not lose a note-off.
        notes.addEvent(juce::MidiMessage::allSoundOff(1), 0);
        run(notes);
        const auto flood = [&](int count) { for (int i = 0; i < count; ++i) notes.addEvent(juce::MidiMessage::controllerEvent(1, 1, i % 128), 50); };
        notes.addEvent(juce::MidiMessage::noteOn(1, 69, (juce::uint8) 100), 0);
        run(notes);
        flood(3000);
        notes.addEvent(juce::MidiMessage::noteOff(1, 69), 200);
        run(notes);
        check(out.getSample(0, 199) != 0.0f && out.getSample(0, 200) == 0.0f, "a note-off in an overfull block still releases its key");
        run(notes);
        check(out.getSample(0, 0) == 0.0f, "and the key stays released");

        notes.addEvent(juce::MidiMessage::noteOn(1, 69, (juce::uint8) 100), 0);
        run(notes);
        flood(3000);
        notes.addEvent(juce::MidiMessage::allNotesOff(1), 200);
        run(notes);
        check(out.getSample(0, 199) != 0.0f && out.getSample(0, 200) == 0.0f, "all-notes-off in an overfull block still releases held keys");

        // Even more releases than the reserve holds: what did not fit goes out on the next block.
        notes.addEvent(juce::MidiMessage::noteOn(1, 69, (juce::uint8) 100), 0);
        run(notes);
        for (int i = 0; i < 8000; ++i) notes.addEvent(juce::MidiMessage::noteOff(1, 1), 50);
        notes.addEvent(juce::MidiMessage::noteOff(1, 69), 200);
        run(notes);
        run(notes);
        check(out.getSample(0, 0) == 0.0f, "a note-off that did not fit is sent at the start of the next block");

        // An instrument that is not prepared is silent, not passed through.
        synth->releaseResources();
        run(notes);
        check(out.getSample(0, 5) == 0.0f, "an instrument that is not running is silent");
        synth.reset();
    }

    // The host's playhead reaches the plugin as the CLAP transport.
    {
        juce::DynamicLibrary library(file.getFullPathName());
        const auto told = reinterpret_cast<double (*)(int)>(library.getFunction("alien_test_transport"));
        juce::String why;
        auto effect = format->createInstanceFromDescription(description, 48000.0, 256, why);
        check(told != nullptr && effect != nullptr, "the test plugin reports its transport");
        if (told != nullptr && effect != nullptr) {
            effect->prepareToPlay(48000.0, 256);
            juce::AudioBuffer<float> audio(2, 256);
            juce::MidiBuffer none;
            audio.clear();
            effect->processBlock(audio, none);
            check(told(0) == -1.0, "without a playhead there is no transport");

            TestPlayHead head;
            head.info.setBpm(93.5);
            head.info.setPpqPosition(17.25);
            head.info.setTimeInSeconds(11.5);
            head.info.setTimeSignature(juce::AudioPlayHead::TimeSignature{7, 8});
            head.info.setPpqPositionOfLastBarStart(14.0);
            head.info.setIsPlaying(true);
            head.info.setIsRecording(true);
            head.info.setIsLooping(true);
            head.info.setLoopPoints(juce::AudioPlayHead::LoopPoints{8.0, 24.0});
            effect->setPlayHead(&head);
            effect->processBlock(audio, none);
            const auto flags = static_cast<uint32_t>(juce::jmax(0.0, told(0)));
            const uint32_t expected = CLAP_TRANSPORT_HAS_TEMPO | CLAP_TRANSPORT_HAS_BEATS_TIMELINE | CLAP_TRANSPORT_HAS_SECONDS_TIMELINE
                | CLAP_TRANSPORT_HAS_TIME_SIGNATURE | CLAP_TRANSPORT_IS_PLAYING | CLAP_TRANSPORT_IS_RECORDING | CLAP_TRANSPORT_IS_LOOP_ACTIVE;
            check(told(0) >= 0.0 && flags == expected, "the transport says what it knows (flags " + juce::String(told(0)) + ")");
            check(told(1) == 93.5 && told(2) == 17.25 && told(3) == 11.5, "tempo and position arrive");
            check(told(4) == 7.0 && told(5) == 8.0 && told(6) == 14.0, "the time signature and bar start arrive");
            check(told(7) == 8.0 && told(8) == 24.0, "the loop range arrives");

            head.info.setIsPlaying(false);
            head.info.setIsRecording(false);
            head.info.setIsLooping(false);
            effect->processBlock(audio, none);
            check(told(0) >= 0.0 && (static_cast<uint32_t>(told(0)) & (CLAP_TRANSPORT_IS_PLAYING | CLAP_TRANSPORT_IS_RECORDING | CLAP_TRANSPORT_IS_LOOP_ACTIVE)) == 0,
                  "a stopped transport is reported as stopped");
            effect->setPlayHead(nullptr);
        }
    }

    // A knob moved in the plugin's own window reaches the host parameter, and its listeners hear it on the message thread.
    {
        juce::DynamicLibrary library(file.getFullPathName());
        const auto emit = reinterpret_cast<void (*)(double, int)>(library.getFunction("alien_test_emit"));
        juce::String why;
        auto effect = format->createInstanceFromDescription(description, 48000.0, 256, why);
        check(emit != nullptr && effect != nullptr, "the test plugin can report a knob move");
        if (emit != nullptr && effect != nullptr) {
            effect->prepareToPlay(48000.0, 256);
            auto* gain = effect->getParameters()[0];
            auto* hosted = dynamic_cast<juce::HostedAudioProcessorParameter*>(gain);
            check(hosted != nullptr && hosted->getParameterID() == "7", "the parameter has the id that automation is recorded against");
            Heard heard;
            gain->addListener(&heard);
            juce::AudioBuffer<float> audio(2, 256);
            juce::MidiBuffer none;
            const auto pump = [] { juce::MessageManager::getInstance()->runDispatchLoopUntil(200); };
            const auto process = [&] { for (int c = 0; c < 2; ++c) for (int i = 0; i < 256; ++i) audio.setSample(c, i, 0.25f); effect->processBlock(audio, none); };

            emit(1.5, 1);
            std::thread(process).join();   // as the audio device does, off the message thread
            check(heard.events.isEmpty(), "no listener is called from the audio callback");
            check(std::abs(gain->getValue() - 0.75f) < 1e-6f, "the parameter has the new value at once");
            pump();
            check(heard.events.joinIntoString(", ") == "begin, value 0.750, end",
                  "listeners hear the gesture and the value in order (heard " + heard.events.joinIntoString(", ") + ")");
            check(!heard.offMessageThread, "on the message thread");
            std::thread(process).join();
            check(std::abs(firstSample(audio) - 0.375f) < 1e-6f, "the host does not send an old value back");

            // More moves in one block than the host queues: the last value and a closed gesture still arrive.
            heard.events.clear();
            emit(0.5, 5000);
            std::thread(process).join();
            pump();
            check(heard.events.contains("begin") && heard.events[heard.events.size() - 1] == "end", "a burst leaves no gesture open");
            check(heard.events.contains("value 0.250") && std::abs(gain->getValue() - 0.25f) < 1e-6f, "and the last value is heard");
            gain->removeListener(&heard);
        }
    }

    // What is not hosted is refused with a reason.
    {
        auto noteFx = description;
        noteFx.uniqueId = noteFx.deprecatedUid = clap::idHash("org.alienstudio.test.notefx");
        juce::String why;
        auto made = format->createInstanceFromDescription(noteFx, 48000.0, 256, why);
        check(made == nullptr && why.contains("audio effect"), "a CLAP note effect is refused (reason: " + why + ")");
        auto stale = description;
        stale.uniqueId = stale.deprecatedUid = 12345;
        why = {};
        made = format->createInstanceFromDescription(stale, 48000.0, 256, why);
        check(made == nullptr && why.isNotEmpty(), "a plugin that is no longer in the file is refused");
        auto gone = description;
        gone.fileOrIdentifier = file.getSiblingFile("gone.clap").getFullPathName();
        why = {};
        made = format->createInstanceFromDescription(gone, 48000.0, 256, why);
        check(made == nullptr && why.isNotEmpty(), "a missing file is refused");
        check(!format->doesPluginStillExist(gone), "and reported as gone");
        const auto notClap = juce::File::getSpecialLocation(juce::File::tempDirectory).getChildFile("alien_not_a.clap");
        notClap.replaceWithText("this is not a library");
        juce::OwnedArray<juce::PluginDescription> none;
        format->findAllTypesForFile(none, notClap.getFullPathName());
        check(none.isEmpty(), "a file that is not a library lists nothing");
        auto bogus = description;
        bogus.fileOrIdentifier = notClap.getFullPathName();
        why = {};
        made = format->createInstanceFromDescription(bogus, 48000.0, 256, why);
        check(made == nullptr && why.isNotEmpty(), "a file that is not a library is refused");
        notClap.deleteFile();
    }

    // Two instances from one library at once, each with its own state.
    {
        juce::String e1, e2;
        auto a = format->createInstanceFromDescription(description, 48000.0, 256, e1);
        auto b = format->createInstanceFromDescription(description, 48000.0, 256, e2);
        check(a != nullptr && b != nullptr, "two instances load from one file");
        if (a != nullptr && b != nullptr) {
            a->getParameters()[0]->setValue(1.0f);
            check(std::abs(b->getParameters()[0]->getValue() - 0.5f) < 1e-6f, "instances do not share parameter values");
        }
    }

    // PARITY-38 part 2: a plugin with a floating window gets an editor that opens it, can hide and show it, hears that the
    // window was closed, and destroys it with the editor. The effect has no GUI and so no editor.
    {
        juce::DynamicLibrary library(file.getFullPathName());   // the library the host already loaded: its counters are shared
        using Counter = int (*)(int);
        const auto count = reinterpret_cast<Counter>(library.getFunction("alien_test_gui_count"));
        check(count != nullptr, "the test plugin reports what its GUI was asked to do");
        if (count != nullptr) {
            const auto base = [&](int i) { return count(i); };
            const int created0 = base(0), shown0 = base(1), hidden0 = base(2), destroyed0 = base(3);
            juce::String why;
            auto synth = format->createInstanceFromDescription(synthDescription, 48000.0, 256, why);
            check(synth != nullptr && synth->hasEditor(), "an instrument with a floating window has an editor");
            auto effect = format->createInstanceFromDescription(description, 48000.0, 256, why);
            check(effect != nullptr && !effect->hasEditor() && effect->createEditorAndMakeActive() == nullptr, "an effect without a GUI has none");
            check(base(0) == created0, "nothing is created until the editor opens");
            if (synth != nullptr) {
                std::unique_ptr<juce::AudioProcessorEditor> editor(synth->createEditorAndMakeActive());
                check(editor != nullptr && base(0) == created0 + 1 && base(1) == shown0 + 1 && base(4) == 1, "opening the editor creates and shows the plug-in's window");
                if (editor != nullptr) {
                    auto* button = [&]() -> juce::TextButton* {
                        for (auto* child : editor->getChildren()) if (auto* b = dynamic_cast<juce::TextButton*>(child)) return b;
                        return nullptr;
                    }();
                    check(button != nullptr && button->getButtonText() == "Hide plug-in window", "the button offers to hide the open window");
                    if (button != nullptr) {
                        button->onClick();
                        check(base(2) == hidden0 + 1 && base(4) == 1 && button->getButtonText() == "Show plug-in window", "the button hides it, keeping the window");
                        button->onClick();
                        check(base(1) == shown0 + 2 && base(0) == created0 + 1 && button->getButtonText() == "Hide plug-in window", "and shows the same window again");
                        check(count(5) == 1, "the plug-in can tell the host its window closed");
                        for (int i = 0; i < 20 && button->getButtonText() != "Show plug-in window"; ++i) juce::MessageManager::getInstance()->runDispatchLoopUntil(100);
                        check(button->getButtonText() == "Show plug-in window", "the editor notices and offers to show it again");
                    }
                }
                editor.reset();
                check(base(3) == destroyed0 + 1 && base(4) == 0, "closing the editor destroys the plug-in's window");
                {   // The host opens editors this way; a closed one must be forgotten, or the window cannot open again.
                    std::unique_ptr<juce::AudioProcessorEditor> viaHost(synth->createEditorAndMakeActive());
                    viaHost.reset();
                    check(synth->getActiveEditor() == nullptr, "a closed editor is forgotten by its plug-in, so its window can open again");
                }
                // A window left open is destroyed before the plug-in is.
                editor.reset(synth->createEditorAndMakeActive());
                const int destroyed1 = base(3);
                editor.reset();
                synth.reset();
                check(base(3) == destroyed1 + 1 && base(4) == 0, "a window is destroyed once, with its editor");
            }
        }
    }

    // PARITY-38: a plugin whose GUI can only be embedded gets an editor that hands it a native child window, at the
    // plugin's size, follows resizing from either side, and takes the GUI down with the editor.
    {
        juce::DynamicLibrary library(file.getFullPathName());
        const auto value = reinterpret_cast<int (*)(int)>(library.getFunction("alien_test_panel_value"));
        const auto window = reinterpret_cast<void* (*)(int)>(library.getFunction("alien_test_panel_window"));
        const auto request = reinterpret_cast<int (*)(int, int)>(library.getFunction("alien_test_panel_request"));
        check(value != nullptr && window != nullptr && request != nullptr, "the test panel reports what its GUI was asked to do");
        juce::String why;
        auto plugin = format->createInstanceFromDescription(panelDescription, 48000.0, 256, why);
        check(plugin != nullptr && plugin->hasEditor(), "a plug-in with an embedded GUI has an editor: " + why);
        if (value != nullptr && window != nullptr && request != nullptr && plugin != nullptr) {
            const auto pump = [](int ms) { juce::MessageManager::getInstance()->runDispatchLoopUntil(ms); };
            std::unique_ptr<juce::AudioProcessorEditor> editor(plugin->createEditorAndMakeActive());
            check(editor != nullptr && value(0) == 1 && value(6) == 1, "opening the editor creates the GUI");
            if (editor != nullptr) {
                check(value(1) == 0, "it is not parented before the editor is on screen");
                check(editor->isResizable(), "a resizable GUI makes a resizable editor");
                juce::Component holder;
                holder.addAndMakeVisible(*editor);
                holder.setSize(editor->getWidth(), editor->getHeight());
                holder.addToDesktop(juce::ComponentPeer::windowHasTitleBar);
                holder.setVisible(true);
                pump(200);
                check(value(1) == 1 && value(7) == 1, "on screen, the plug-in is given a parent window and shown");
                const double scale = value(5) / 100.0;
                const auto about = [](double a, double b) { return std::abs(a - b) <= 1.5; };
                check(about(editor->getWidth(), 320 / scale) && about(editor->getHeight(), 200 / scale),
                      "the editor takes the plug-in's size (" + juce::String(editor->getWidth()) + "x" + juce::String(editor->getHeight()) + ")");
               #if JUCE_WINDOWS
                const auto parent = static_cast<HWND>(window(0));
                const auto top = static_cast<HWND>(holder.getPeer()->getNativeHandle());
                check(parent != nullptr && parent != top && IsChild(top, parent), "the parent is a native child of the editor's window");
                RECT client{};
                const auto parentSize = [&] { client = {}; if (parent != nullptr) GetClientRect(parent, &client); };
                parentSize();
                check(about(client.right, value(3)) && about(client.bottom, value(4)),
                      "the child window has the plug-in's size (" + juce::String((int) client.right) + "x" + juce::String((int) client.bottom) + ")");
               #endif
                // The host resizes: the plug-in is offered the size and may round it.
                editor->setSize(juce::roundToInt(405 / scale), juce::roundToInt(255 / scale));
                pump(100);
                check(value(3) % 10 == 0 && value(4) % 10 == 0 && value(3) > 320 && value(4) > 200, "the plug-in gets the new size in its own steps");
                check(about(editor->getWidth(), value(3) / scale) && about(editor->getHeight(), value(4) / scale), "and the editor follows its rounding");
               #if JUCE_WINDOWS
                parentSize();
                check(about(client.right, value(3)) && about(client.bottom, value(4)), "the child window follows");
               #endif
                // The plug-in resizes.
                check(request(500, 400) == 1, "the host accepts a resize request");
                pump(300);
                check(about(editor->getWidth(), 500 / scale) && about(editor->getHeight(), 400 / scale) && value(3) == 500 && value(4) == 400, "the editor grows to it");
               #if JUCE_WINDOWS
                parentSize();
                check(about(client.right, 500) && about(client.bottom, 400), "and so does the child window");
               #endif
                // Off the screen (an editor moved out of its window, as between tabs) the GUI goes, and a new window gets a
                // new one: CLAP allows one set_parent per GUI.
                holder.removeChildComponent(editor.get());
                pump(100);
                check(value(6) == 0 && value(2) == 1, "leaving the window takes the GUI down");
                juce::Component other;
                other.setSize(editor->getWidth(), editor->getHeight());
                other.addToDesktop(juce::ComponentPeer::windowHasTitleBar);
                other.setVisible(true);
                other.addAndMakeVisible(*editor);
                pump(200);
                check(value(0) == 2 && value(1) == 2 && value(6) == 1, "a new window gets a new, parented GUI");
                other.removeFromDesktop();
                other.addToDesktop(juce::ComponentPeer::windowHasTitleBar);
                pump(200);
                check(value(0) == 3 && value(1) == 3 && value(6) == 1, "so does the same window made again");
                other.removeChildComponent(editor.get());
                holder.addAndMakeVisible(*editor);
                pump(200);
                holder.removeChildComponent(editor.get());
                editor.reset();
                check(value(6) == 0 && value(2) == value(0), "closing the editor destroys the GUI, once");
                check(request(300, 300) == 0, "a resize request without an editor is refused");
            }
        }
    }

    if (failures == 0) std::cout << "CLAP host passed\n";
    return failures == 0 ? 0 : 1;
}
