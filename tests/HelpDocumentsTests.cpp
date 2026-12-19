// Help > User manual / What's New: where the app looks for the shipped PDFs, its GitHub fallback, and that the
// names in src/HelpDocuments.h match the copy step in CMakeLists.txt (ALIEN_HELP_DOCUMENTS).
#include "HelpDocuments.h"
#include <cstdlib>
#include <iostream>

static void require(bool ok, const char* what) {
    if (!ok) { std::cerr << "FAILED: " << what << '\n'; std::exit(1); }
}

int main() {
    using alien::help::Document;
    const auto app = juce::File::getSpecialLocation(juce::File::tempDirectory).getChildFile("AlienHelpDocsTest");
    app.deleteRecursively();
    require(app.createDirectory().wasOk(), "test app folder");

    for (auto d : {Document::userManual, Document::whatsNew}) {
        const auto file = alien::help::installedFile(app, d);
        require(file.getParentDirectory() == app.getChildFile("Documentation"), "PDF lives in Documentation beside the app");
        require(file.hasFileExtension("pdf") && alien::help::repositoryName(d).endsWith(".pdf"), "both names are PDFs");
        require(!file.existsAsFile(), "a build without the PDFs has no local copy (Help then opens GitHub)");
        require(file.getParentDirectory().createDirectory().wasOk() && file.replaceWithText("%PDF-1.7"), "write fake PDF");
        require(alien::help::installedFile(app, d).existsAsFile(), "the copied PDF is found");
        const auto url = alien::help::onlineUrl(d).toString(false);
        require(url.startsWith("https://github.com/ryanschrang/AlienStudio/blob/main/docs/")
                && url.endsWith(alien::help::repositoryName(d)), "GitHub fallback points at docs/ on main");
    }
    require(alien::help::installedName(Document::userManual) != alien::help::installedName(Document::whatsNew), "distinct names");
    require(alien::help::repositoryName(Document::userManual) == "Alien_Studio_User_Manual.pdf"
            && alien::help::repositoryName(Document::whatsNew) == "Alien_Studio_README.pdf", "repository PDF names");

    // The build's copy step must give the PDFs the names the app opens.
    const auto cmake = juce::File(ALIEN_SOURCE_DIR).getChildFile("CMakeLists.txt").loadFileAsString();
    for (auto d : {Document::userManual, Document::whatsNew})
        require(cmake.contains("\"" + alien::help::repositoryName(d) + "=" + alien::help::installedName(d) + "\""),
                "CMakeLists.txt copies each PDF under the name the app opens");
    // The installer ships the folder.
    const auto iss = juce::File(ALIEN_SOURCE_DIR).getChildFile("packaging/windows/AlienStudio.iss").loadFileAsString();
    require(iss.contains("{#SourceDir}\\Documentation\\*.pdf") && iss.contains("{app}\\Documentation"), "installer ships Documentation");

    app.deleteRecursively();
    std::cout << "HelpDocumentsTests passed\n";
    return 0;
}
