#pragma once
// REQ-27: the second pair of speakers this computer has, for the Alt key on the Master strip. Kept beside the other
// monitoring settings, never in a project. Whether the second pair is being heard is not kept: the app starts on the
// main speakers.
#include "CueOutput.h"
#include <juce_core/juce_core.h>

namespace alien {

inline juce::File speakerSetsFile() {
    return juce::File::getSpecialLocation(juce::File::userApplicationDataDirectory)
        .getChildFile("Alien Studio").getChildFile("SpeakerSets.xml");
}

// The zero-based first physical channel of the second pair, or noAltSpeakers.
inline int loadAltSpeakers(const juce::File& file = speakerSetsFile()) {
    if (!file.existsAsFile()) return noAltSpeakers;
    const auto xml = juce::parseXML(file);
    if (!xml || !xml->hasTagName("SpeakerSets")) return noAltSpeakers;
    const int pair = xml->getIntAttribute("alt", noAltSpeakers);
    return pair >= 2 && pair < physicalOutputLimit - 1 && pair % 2 == 0 ? pair : noAltSpeakers;
}

inline bool saveAltSpeakers(int pair, const juce::File& file = speakerSetsFile()) {
    juce::XmlElement xml("SpeakerSets");
    xml.setAttribute("alt", pair);
    return file.getParentDirectory().createDirectory().wasOk() && xml.writeTo(file);
}

} // namespace alien
