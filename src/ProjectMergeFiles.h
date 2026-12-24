#pragma once
// PARITY-42: merging three project files with their audio. ProjectMerge.h merges project text; two copies of one
// project name the same audio differently (each collected save makes a new media folder, and relative paths belong to
// each copy's own folder), so here every file is first named by its content. The merged project then points at the open
// project's files where they are, and files only the other copy has are copied beside the merged project.
// Reads, compares and copies files: call it on a worker thread. Nothing here changes any of the three inputs.
#include "PortableProject.h"
#include "ProjectMerge.h"
#include <array>
#include <map>
#include <vector>

namespace alien::project_merge {

// A project as saved text, and the file its relative audio paths start from.
struct Side { juce::File file; juce::String text; };

struct Prepared {
    juce::String base, mine, theirs;              // project text whose files are named by content
    struct Media { juce::File file; bool open{}; };   // `open`: the open project uses this very file
    std::map<juce::String, Media> media;          // content name to a file that holds it
    std::array<juce::File, 3> inputs;             // never written to
};

namespace detail {
inline constexpr const char* mediaPrefix = "merge-media/";
// "merge-media/12/kick.wav" reads as "kick.wav".
inline juce::String withoutMediaNames(juce::String text) {
    for (int at = text.indexOf(mediaPrefix); at >= 0; at = text.indexOf(mediaPrefix)) {
        int end = at + juce::String(mediaPrefix).length();
        while (end < text.length() && text[end] != '/') ++end;
        text = text.substring(0, at) + text.substring(end + 1);
    }
    return text;
}
} // namespace detail

inline bool readSide(const juce::File& file, const juce::String& which, Side& out, juce::String& error) {
    if (!file.existsAsFile() || file.getSize() <= 0 || file.getSize() > maxProjectFileBytes) {
        error = which + ": choose a saved project file (up to 128 MiB).";
        return false;
    }
    out = {file, file.loadFileAsString()};
    return true;
}

inline bool prepare(const Side& base, const Side& mine, const Side& theirs, Prepared& out, juce::String& error) {
    out = {};
    out.inputs = {base.file, mine.file, theirs.file};
    struct Known { juce::File file; juce::int64 size{}; juce::String name; };
    std::vector<Known> known;                   // one file for each different content
    std::map<juce::String, juce::String> names; // full path to content name
    const auto nameOf = [&](const juce::File& file) {
        auto& name = names[file.getFullPathName()];
        if (name.isNotEmpty()) return name;
        const auto size = file.getSize();
        for (const auto& k : known)
            if (k.size == size && k.file.hasIdenticalContentTo(file)) { name = k.name; return name; }
        name = detail::mediaPrefix + juce::String(static_cast<int>(known.size()) + 1) + "/" + file.getFileName();
        known.push_back({file, size, name});
        return name;
    };
    // The file a saved path means. A copy sent without its media folder still names the media the open project or the
    // base has beside it.
    const auto locate = [&](const Side& side, const juce::String& path) {
        juce::File first;
        for (const auto* from : {&side, &mine, &base, &theirs}) {
            if (from->file == juce::File{} && !juce::File::isAbsolutePath(path)) continue;
            const auto file = resolveProjectAudio(from->file, path);
            if (file.existsAsFile()) return file;
            if (first == juce::File{}) first = file;
        }
        return first;
    };
    const auto rename = [&](const Side& side, bool open, const char* which, juce::String& text) {
        SessionProjectData data;
        juce::String why;
        if (!parseSessionProject(side.text, data, why)) { error = juce::String(which) + ": " + why; return false; }
        forEachProjectFile(data, [&](juce::String& path) {
            if (path.isEmpty()) return true;
            const auto file = locate(side, path);
            if (file == juce::File{}) return true;   // an unusable path stays as it is, and loads as missing
            if (!file.existsAsFile()) {              // a missing file is known by its saved path only
                out.media.try_emplace(path, Prepared::Media{file, true});
                return true;
            }
            path = nameOf(file);
            auto& media = out.media[path];
            if (media.file == juce::File{}) media = {file, open};
            return true;
        });
        text = serializeSessionProject(data);
        if (text.isEmpty()) { error = juce::String(which) + ": the project could not be read."; return false; }
        return true;
    };
    // The open project first, so its file names are the ones shown and kept.
    return rename(mine, true, "The open project", out.mine) && rename(theirs, false, "The other project", out.theirs)
        && rename(base, false, "The base project", out.base);
}

inline Result merge(const Prepared& prepared, const Choices& takeTheirs = {}) {
    auto out = merge(prepared.base, prepared.mine, prepared.theirs, takeTheirs);
    for (auto& c : out.conflicts) {
        c.mine = detail::withoutMediaNames(c.mine);
        c.theirs = detail::withoutMediaNames(c.theirs);
    }
    return out;
}

// The files a merged project's text names that cannot be found now, each listed once: the full path where there is
// one, else the path as saved.
inline juce::StringArray missingFiles(const Prepared& prepared, const juce::String& merged) {
    juce::StringArray out;
    SessionProjectData data;
    juce::String error;
    if (!parseSessionProject(merged, data, error)) return out;
    forEachProjectFile(data, [&](juce::String& path) {
        if (path.isEmpty()) return true;
        const auto found = prepared.media.find(path);
        auto file = found != prepared.media.end() ? found->second.file
                  : juce::File::isAbsolutePath(path) ? juce::File(path) : juce::File{};
        if (!file.existsAsFile()) out.addIfNotAlreadyThere(file == juce::File{} ? path : file.getFullPathName());
        return true;
    });
    return out;
}

// Saves a merged project's text as a new project. `copied` counts the audio files brought beside it.
inline bool write(const Prepared& prepared, const juce::String& merged, const juce::File& target, int& copied, juce::String& error) {
    copied = 0;
    for (const auto& input : prepared.inputs)
        if (input != juce::File{} && input == target) { error = "Choose a new file name. The projects being merged are left as they are."; return false; }
    SessionProjectData data;
    if (!parseSessionProject(merged, data, error)) return false;
    juce::File folder;
    std::map<juce::String, juce::String> placed;
    const bool ok = forEachProjectFile(data, [&](juce::String& path) {
        const auto found = prepared.media.find(path);
        if (found == prepared.media.end()) return true;
        if (found->second.open) { path = found->second.file.getFullPathName(); return true; }
        auto& place = placed[path];
        if (place.isEmpty()) {
            if (folder == juce::File{}) {
                const auto next = target.getSiblingFile(target.getFileNameWithoutExtension() + "_media_" + juce::Uuid().toString());
                if (next.createDirectory().failed()) { error = "Could not create the merged project's media folder."; return false; }
                folder = next;
            }
            const auto copy = folder.getChildFile(juce::String(copied + 1) + "_" + found->second.file.getFileName());
            if (!found->second.file.copyFileTo(copy)) { error = "Could not copy audio: " + found->second.file.getFullPathName(); return false; }
            ++copied;
            place = copy.getFullPathName();
        }
        path = place;
        return true;
    });
    SessionProjectData saved;
    if (ok && writeSessionProjectFile(target, std::move(data), false, saved, error)) return true;
    if (folder != juce::File{}) folder.deleteRecursively();   // only the folder made above
    copied = 0;
    return false;
}

} // namespace alien::project_merge
