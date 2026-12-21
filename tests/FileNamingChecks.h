#pragma once
#include "FileNaming.h"
#include "CommandEngine.h"

// REQ-24: folder layout and file-naming wildcards.
static void fileNamingChecks() {
    using alien::FileNaming;
    namespace naming = alien::file_naming;
    FileNaming settings;
    require(settings.isDefault() && settings.valid(), "the usual names are the default");
    naming::Values v;
    v.project = "Night Drive"; v.track = "Bass"; v.kind = "loop"; v.number = 3; v.name = "Bass"; v.source = "vox"; v.bpm = 128.4;
    require(naming::fileName(settings.take, "{track} take", v) == "Bass take" && naming::fileName(settings.loop, "{track} {kind}", v) == "Bass loop"
            && naming::fileName(settings.stem, "{number} - {name}", v) == "03 - Bass" && naming::fileName(settings.render, "{source}", v) == "vox"
            && naming::fileName(settings.exportName, "{project}", v) == "Night Drive", "the default patterns give the names used before");
    require(naming::fileName("{project} {bpm} {track}", "x", v) == "Night Drive 128 Bass", "wildcards are filled in");
    require(naming::fileName("{date}", "x", v).length() == 10, "a date is year-month-day");
    require(naming::fileName("../..\\evil:{track}", "x", v) == "evilBass", "a name cannot leave its folder");
    require(naming::fileName("  ", "{track} take", v) == "Bass take" && naming::fileName("...", "{track} take", v) == "Bass take",
            "an empty result falls back to the usual name");

    const auto base = juce::File::getSpecialLocation(juce::File::tempDirectory).getChildFile("alien-naming");
    require(naming::folderBelow(base, "{project} takes", "{project} takes", v) == base.getChildFile("Night Drive takes"), "the usual take folder");
    require(naming::folderBelow(base, "Audio/{project}/takes", "x", v) == base.getChildFile("Audio").getChildFile("Night Drive").getChildFile("takes"),
            "a layout with subfolders");
    require(naming::folderBelow(base, "../../up", "x", v) == base.getChildFile("up") && naming::folderBelow(base, "C:\\abs", "x", v).isAChildOf(base),
            "folders stay under the project's folder");

    settings.take = "{project} - {track}";
    settings.takesFolder = "Audio/{project}";
    auto doc = alien::ProjectDocument::createDefault();
    const auto plain = alien::serializeSessionProject(alien::toProjectData(doc));
    require(!plain.contains("fileNaming"), "default naming writes nothing");
    doc.fileNaming = settings;
    const auto json = alien::serializeSessionProject(alien::toProjectData(doc));
    alien::SessionProjectData loaded;
    juce::String error;
    require(alien::parseSessionProject(json, loaded, error) && loaded.fileNaming == settings, "naming settings are saved with the project");

    ToneEngine engine;
    engine.prepare(48000);
    alien::ProjectController controller(engine);
    alien::command::CommandEngine commands(controller);
    require(commands.execute(alien::command::SetFileNaming{settings}).changed && controller.document().fileNaming == settings, "a command sets them");
    require(controller.undo() && controller.document().fileNaming.isDefault(), "and Undo takes them back");
    FileNaming tooLong;
    tooLong.take = juce::String::repeatedString("a", 200);
    require(!commands.execute(alien::command::SetFileNaming{tooLong}).ok, "an overlong pattern is refused");
    std::puts("PASS: file-naming wildcards and folder layout");
}
