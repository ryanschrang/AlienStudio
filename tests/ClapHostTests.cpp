// CLAP hosting (PARITY-38, first slice): the format finds a CLAP effect, creates it, runs audio through it, drives its
// parameter, saves and restores its state, reports its latency, and refuses what it does not host (a CLAP instrument,
// a missing file, a file that is not a CLAP). The plugin is a small plain-C++ CLAP built beside this test; its path
// is the first argument.
#include "PluginScan.h"

#include <iostream>

using namespace alien;

static int failures = 0;
static void check(bool ok, const juce::String& message) {
    if (!ok) { std::cerr << "FAILED: " << message << '\n'; ++failures; }
}

static float firstSample(const juce::AudioBuffer<float>& b, int channel = 0) { return b.getSample(channel, 0); }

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

    // Scan: one effect is listed, the instrument in the same file is not.
    check(format->fileMightContainThisPluginType(file.getFullPathName()), "a .clap file might contain a plugin");
    check(!format->fileMightContainThisPluginType(file.getSiblingFile("nothing.clap").getFullPathName()), "a missing file does not");
    check(!format->fileMightContainThisPluginType(juce::File::getSpecialLocation(juce::File::tempDirectory).getFullPathName()), "a folder is not a .clap");
    juce::OwnedArray<juce::PluginDescription> found;
    format->findAllTypesForFile(found, file.getFullPathName());
    check(found.size() == 1, "one CLAP effect is listed (found " + juce::String(found.size()) + ")");
    if (found.size() != 1) return 1;
    const auto description = *found[0];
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

    // What is not hosted is refused with a reason.
    {
        auto synth = description;
        synth.uniqueId = synth.deprecatedUid = clap::idHash("org.alienstudio.test.synth");
        juce::String why;
        auto made = format->createInstanceFromDescription(synth, 48000.0, 256, why);
        check(made == nullptr && why.contains("audio effect"), "a CLAP instrument is refused (reason: " + why + ")");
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

    if (failures == 0) std::cout << "CLAP host passed\n";
    return failures == 0 ? 0 : 1;
}
