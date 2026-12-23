// ARA 2 hosting (PARITY-38, docs/ARA2_HOST_DESIGN.md). The SDK's own test plug-in is scanned and marked as ARA-capable,
// and an ordinary VST3 is not. Arguments: the folder ARA_Examples was built in, the configuration, a non-ARA VST3.
#include "PluginScan.h"

#include <iostream>

using namespace alien;

static int failures = 0;
static void check(bool ok, const juce::String& message) {
    if (!ok) { std::cerr << "FAILED: " << message << '\n'; ++failures; }
}

// The test plug-in of this configuration inside the build folder of ARA_Examples.
static juce::File findPlugIn(const juce::File& root, const juce::String& configuration) {
    juce::Array<juce::File> found;
    root.findChildFiles(found, juce::File::findFilesAndDirectories, true, "ARATestPlugIn.vst3");
    for (const auto& f : found)
        if (f.getFullPathName().containsIgnoreCase(juce::File::getSeparatorString() + configuration + juce::File::getSeparatorString())) return f;
    return {};
}

static juce::PluginDescription firstType(juce::AudioPluginFormatManager& formats, const juce::File& file) {
    for (auto* format : formats.getFormats()) {
        juce::OwnedArray<juce::PluginDescription> found;
        format->findAllTypesForFile(found, file.getFullPathName());
        if (!found.isEmpty()) return *found[0];
    }
    return {};
}

int main(int argc, char** argv) {
    if (argc < 4) { std::cerr << "usage: AraHostTests <ara build folder> <configuration> <plain.vst3>\n"; return 2; }
    juce::ScopedJuceInitialiser_GUI juceInitialiser;
    const auto araFile = findPlugIn(juce::File(argv[1]), argv[2]);
    check(araFile.exists(), "the ARA SDK test plug-in was built");
    if (!araFile.exists()) return 1;

    juce::AudioPluginFormatManager formats;
    addHostingFormats(formats);

    const auto ara = firstType(formats, araFile);
    check(ara.name.isNotEmpty() && ara.pluginFormatName == "VST3", "the ARA test plug-in is found as a VST3");
    check(ara.hasARAExtension, "and is marked ARA-capable");
    check(scan::describePlugin(ara).contains("[ARA]"), "the scan result says so (got " + scan::describePlugin(ara) + ")");

    const auto plain = firstType(formats, juce::File(argv[3]));
    check(plain.name.isNotEmpty() && !plain.hasARAExtension, "an ordinary VST3 is not marked");
    check(!scan::describePlugin(plain).contains("[ARA]"), "nor described as ARA");

    // The mark is kept in the saved plug-in list.
    juce::KnownPluginList list;
    list.addType(ara);
    const auto xml = list.createXml();
    juce::KnownPluginList reloaded;
    if (xml != nullptr) reloaded.recreateFromXml(*xml);
    check(reloaded.getNumTypes() == 1 && reloaded.getTypes().getReference(0).hasARAExtension, "the plug-in list remembers it");

    if (failures == 0) std::cout << "ARA host passed\n";
    return failures == 0 ? 0 : 1;
}
