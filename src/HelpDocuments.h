#pragma once
#include <juce_core/juce_core.h>

// Help > User manual / What's New: the two PDFs from docs/ that the build copies into a Documentation folder
// beside "Alien Studio.exe" (CMakeLists.txt, ALIEN_HELP_DOCUMENTS) and the installer ships with the app.
// A build without the PDFs (a developer build from a checkout that predates them) falls back to the copy on
// GitHub. Keep the file names here in step with CMakeLists.txt.
namespace alien::help {

enum class Document { userManual, whatsNew };

inline juce::String folderName() { return "Documentation"; }

// The name the build gives the installed copy.
inline juce::String installedName(Document d) {
    return d == Document::userManual ? "Alien Studio User Manual.pdf" : "What's New in Alien Studio.pdf";
}

// The source file in the repository's docs/ folder.
inline juce::String repositoryName(Document d) {
    return d == Document::userManual ? "Alien_Studio_User_Manual.pdf" : "Alien_Studio_README.pdf";
}

inline juce::File installedFile(const juce::File& appFolder, Document d) {
    return appFolder.getChildFile(folderName()).getChildFile(installedName(d));
}

inline juce::URL onlineUrl(Document d) {
    return juce::URL("https://github.com/ryanschrang/AlienStudio/blob/main/docs/" + repositoryName(d));
}

} // namespace alien::help
