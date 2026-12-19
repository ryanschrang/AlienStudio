#pragma once
// PLUGMAN-01: the folders Alien Studio searches for plugins, remembered between runs.
//
// Until now a folder chosen with "Scan a folder" was searched once and forgotten, and the startup scan and
// "Scan all" only knew the standard VST3 folders. This keeps a user's own list (a second drive, a shared
// plugin folder, a project's own plugins) beside the standard folders, so one scan covers all of them and
// every plugin shows up in the same Plugin Library.
//
// App-level settings in %APPDATA%/Alien Studio/PluginLibrary.xml. Nothing here is saved in a project, so
// the project format does not change.
#include "PluginScan.h"
#include <algorithm>
#include <vector>

namespace alien {

class PluginLibrarySettings {
public:
    struct Folder {
        juce::String path;
        bool enabled{true};
        bool operator==(const Folder&) const = default;
    };
    // What one scan should search, from the list.
    struct Roots {
        std::vector<juce::File> scan;       // existing folders to search, each once, none inside another
        std::vector<juce::File> offline;    // listed and enabled but not reachable now (an unplugged or network drive)
        std::vector<juce::String> notes;    // one line each: a folder dropped because another one already covers it
    };

    explicit PluginLibrarySettings(juce::File storage = {}) : file(std::move(storage)) { load(); }
    static juce::File defaultFile() { return scan::ScanDatabase::defaultFile().getSiblingFile("PluginLibrary.xml"); }

    const std::vector<Folder>& folders() const noexcept { return list; }
    bool includeStandard() const noexcept { return standard; }
    void setIncludeStandard(bool on) { if (standard != on) { standard = on; save(); } }

    // Adds a folder to the list. False when it is already listed (any letter case, with or without a trailing
    // separator), is not a folder, or is empty.
    bool addFolder(const juce::File& folder) {
        if (folder == juce::File() || !folder.isDirectory()) return false;
        const auto path = clean(folder);
        if (indexOf(path) >= 0) return false;
        list.push_back({path, true});
        save();
        return true;
    }
    bool removeFolder(const juce::String& path) {
        const int i = indexOf(path);
        if (i < 0) return false;
        list.erase(list.begin() + i);
        save();
        return true;
    }
    bool setEnabled(const juce::String& path, bool on) {
        const int i = indexOf(path);
        if (i < 0) return false;
        if (list[static_cast<std::size_t>(i)].enabled != on) { list[static_cast<std::size_t>(i)].enabled = on; save(); }
        return true;
    }
    bool contains(const juce::String& path) const { return indexOf(path) >= 0; }

    // A drive's top folder (C:\) or the file system root: searching it means walking the whole drive.
    static bool isDriveRoot(const juce::File& folder) { return folder.getParentDirectory() == folder; }

    // Which folders to search: the standard ones (when included) and the enabled listed ones.
    //  * a folder is searched once however it is spelled or how often it is listed;
    //  * a folder inside another searched folder is dropped, because searching the outer one finds its plugins;
    //  * a standard folder that does not exist is simply left out (most machines lack some of them);
    //  * a listed folder that does not exist is `offline`, so the scan leaves its plugins in the list rather than
    //    removing them as "uninstalled".
    static Roots effectiveFolders(const std::vector<Folder>& listed, bool includeStandard, const std::vector<juce::File>& standardFolders) {
        Roots roots;
        struct Candidate { juce::File folder; bool listed; };
        std::vector<Candidate> candidates;
        if (includeStandard) for (const auto& f : standardFolders) candidates.push_back({f, false});
        for (const auto& f : listed) if (f.enabled && f.path.isNotEmpty()) candidates.push_back({juce::File(f.path), true});

        std::vector<Candidate> reachable;
        std::vector<juce::String> seen;
        for (const auto& c : candidates) {
            const auto key = keyOf(c.folder);
            if (std::find(seen.begin(), seen.end(), key) != seen.end()) continue;
            seen.push_back(key);
            if (c.folder.isDirectory()) reachable.push_back(c);
            else if (c.listed) roots.offline.push_back(c.folder);
        }
        for (const auto& c : reachable) {
            const auto inside = std::find_if(reachable.begin(), reachable.end(), [&](const Candidate& o) {
                return keyOf(o.folder) != keyOf(c.folder) && within(c.folder, o.folder); });
            if (inside != reachable.end()) {
                if (c.listed) roots.notes.push_back(c.folder.getFullPathName() + " is inside " + inside->folder.getFullPathName() + ", which is searched already.");
                continue;
            }
            roots.scan.push_back(c.folder);
        }
        return roots;
    }
    Roots roots(const std::vector<juce::File>& standardFolders = scan::standardPluginFolders()) const {
        return effectiveFolders(list, standard, standardFolders);
    }
    // True when `path` is `folder` or somewhere below it.
    static bool within(const juce::File& path, const juce::File& folder) {
        const auto p = keyOf(path), f = keyOf(folder);
        return p == f || p.startsWith(f.endsWithChar(juce::File::getSeparatorChar()) ? f : f + juce::File::getSeparatorString());
    }

private:
    static juce::String clean(const juce::File& f) { return f.getFullPathName(); }
    static juce::String keyOf(const juce::File& f) { return f.getFullPathName().toLowerCase(); }
    int indexOf(const juce::String& path) const {
        const auto key = keyOf(juce::File(path));
        for (std::size_t i = 0; i < list.size(); ++i) if (keyOf(juce::File(list[i].path)) == key) return static_cast<int>(i);
        return -1;
    }
    void load() {
        if (file == juce::File()) return;
        auto xml = juce::parseXML(file);
        if (!xml || xml->getTagName() != "PluginLibrary") return;
        standard = xml->getBoolAttribute("includeStandardFolders", true);
        for (auto* x : xml->getChildWithTagNameIterator("Folder")) {
            const auto path = x->getStringAttribute("path");
            if (path.isEmpty() || !juce::File::isAbsolutePath(path) || indexOf(path) >= 0) continue;
            list.push_back({path, x->getBoolAttribute("enabled", true)});
        }
    }
    // Written beside the file and moved over it, so another instance or a crash never leaves half a file.
    bool save() const {
        if (file == juce::File()) return true;
        juce::XmlElement root("PluginLibrary");
        root.setAttribute("version", 1); root.setAttribute("includeStandardFolders", standard);
        for (const auto& f : list) {
            auto* x = root.createNewChildElement("Folder");
            x->setAttribute("path", f.path); x->setAttribute("enabled", f.enabled);
        }
        if (!file.getParentDirectory().createDirectory()) return false;
        return file.replaceWithText(root.toString());
    }

    juce::File file;
    std::vector<Folder> list;
    bool standard{true};
};

} // namespace alien
