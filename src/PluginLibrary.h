#pragma once
// PLUGMAN-01: one list of every plugin file Alien Studio knows about, whatever happened to it.
//
// The plugin list, the scan database and the blocklist each know part of the story. A plugin that scanned
// fine is in the plugin list; one that crashed or timed out when scanned has no description at all and
// only appears in the scan database; one that crashed while hosted is in the blocklist; one whose file
// was deleted is still listed until the next scan. This builds a single row per plugin file with a
// state, the folder it was found under, and the scanner's own explanation, so the Plugin Library can
// show them together and the user can filter to what needs attention.
//
// Pure data, built on the message thread from copies; it loads no plugin and touches no disk
// (a missing file is one `exists()` check per VST3 or CLAP row when the list is built, not per paint).
#include "PluginBlocklist.h"
#include "PluginLibrarySettings.h"
#include <algorithm>
#include <map>
#include <set>
#include <vector>

namespace alien::plugin_library {

enum class State { ok, blocked, crashed, timedOut, incompatible, noPlugins, failed, missing };

inline const char* stateLabel(State s) {
    switch (s) {
        case State::ok: return "OK"; case State::blocked: return "BLOCKED"; case State::crashed: return "CRASHED";
        case State::timedOut: return "TIMED OUT"; case State::incompatible: return "INCOMPATIBLE"; case State::noPlugins: return "NO PLUGINS";
        case State::failed: return "FAILED"; case State::missing: return "MISSING";
    }
    return "";
}
inline State stateFor(scan::Status s) {
    switch (s) {
        case scan::Status::ok: return State::ok; case scan::Status::noPlugins: return State::noPlugins;
        case scan::Status::incompatible: return State::incompatible; case scan::Status::crashed: return State::crashed;
        case scan::Status::timedOut: return State::timedOut;
        case scan::Status::failed: case scan::Status::couldNotStart: return State::failed;
    }
    return State::failed;
}
// What the user can do about a state, one sentence, shown under the list.
inline juce::String adviceFor(State s) {
    switch (s) {
        case State::ok: return {};
        case State::blocked: return "It crashed while it was hosted, so it is not loaded. Allow it to try again, or update the plugin.";
        case State::crashed: return "It crashed while it was being scanned. Update or reinstall it, then use Rescan.";
        case State::timedOut: return "It did not finish loading in time. Rescan may work if it was only slow the first time.";
        case State::incompatible: return "It cannot be loaded here, usually because it is a 32-bit plugin or for another system.";
        case State::noPlugins: return "The file loaded but holds no plugin this version can host.";
        case State::failed: return "The scanner could not read it. Rescan, or check that the file is complete.";
        case State::missing: return "The file is gone. Its settings stay in any project that used it. Locate it by adding its folder, or remove it from the list.";
    }
    return {};
}

struct Row {
    juce::String name, maker, category, format, path, folder, detail;
    bool instrument{false};
    State state{State::ok};
    juce::int64 scannedAt{0};
    int choice{0};                  // PluginBrowser choice id (index in the plugin list + 1); 0 when it has no description
    juce::String searchKey;
    juce::String searchText() const { return searchKey; }
    bool needsAttention() const noexcept { return state != State::ok; }
};

inline juce::String searchTextFor(const Row& r) {
    return (r.name + " " + r.maker + " " + r.category + " " + r.format + " " + juce::File(r.path).getFileName() + " " + r.folder + " "
            + stateLabel(r.state) + (r.choice != 0 ? (r.instrument ? " instrument synth" : " effect fx") : "")).toLowerCase();
}

// The listed folder a path is under (the deepest one), or "Elsewhere".
inline juce::String folderFor(const juce::File& path, const std::vector<juce::File>& roots) {
    const juce::File* best = nullptr;
    for (const auto& r : roots)
        if (PluginLibrarySettings::within(path, r) && (best == nullptr || r.getFullPathName().length() > best->getFullPathName().length())) best = &r;
    return best != nullptr ? best->getFullPathName() : juce::String("Elsewhere");
}

// Formats whose plugins are files in a folder, so a file can be missing, blocked or moved.
inline bool isFileFormat(const juce::String& format) { return format == scan::vst3FormatName || format == scan::clapFormatName; }

// One row per plugin file. `roots` are the folders that are searched or listed (offline ones too), used only to
// say where a plugin came from. `blocked` is the blocklist's entries.
inline std::vector<Row> build(const juce::KnownPluginList& known, const scan::ScanDatabase& database,
                              const std::vector<PluginBlocklist::Entry>& blocked, const std::vector<juce::File>& roots) {
    std::vector<Row> rows;
    std::set<juce::String> blockedKeys;
    for (const auto& b : blocked) blockedKeys.insert(juce::File(b.path).getFullPathName().toLowerCase());
    const auto isBlocked = [&](const juce::String& path) { return blockedKeys.count(juce::File(path).getFullPathName().toLowerCase()) > 0; };
    std::set<juce::String> described;               // files that have at least one plugin in the list

    const auto types = known.getTypes();
    for (int i = 0; i < types.size(); ++i) {
        const auto& d = types.getReference(i);
        Row r;
        r.name = d.name; r.maker = d.manufacturerName; r.category = d.category.replace("|", " / "); r.format = d.pluginFormatName;
        r.instrument = d.isInstrument; r.choice = i + 1; r.path = d.fileOrIdentifier;
        const bool fileBacked = isFileFormat(d.pluginFormatName) && r.path.isNotEmpty();
        if (fileBacked) {
            described.insert(juce::File(r.path).getFullPathName().toLowerCase());
            r.folder = folderFor(juce::File(r.path), roots);
            if (const auto* e = database.find(juce::File(r.path))) { r.detail = e->detail; r.scannedAt = e->scannedAt; }
            r.state = isBlocked(r.path) ? State::blocked : !juce::File(r.path).exists() ? State::missing : State::ok;
        } else r.folder = d.pluginFormatName;
        if (r.state == State::blocked && r.detail.isEmpty())
            for (const auto& b : blocked) if (juce::File(b.path) == juce::File(r.path)) r.detail = b.why;
        r.searchKey = searchTextFor(r);
        rows.push_back(std::move(r));
    }
    // Files the scanner could not read: no description, so only the database knows them.
    for (const auto& e : database.failures()) {
        const auto key = juce::File(e.path).getFullPathName().toLowerCase();
        if (described.count(key) > 0) continue;
        Row r; const juce::File f(e.path);
        r.name = f.getFileNameWithoutExtension(); r.format = f.getFileExtension().trimCharactersAtStart(".").toUpperCase(); r.path = e.path;
        r.folder = folderFor(f, roots); r.detail = e.detail; r.scannedAt = e.scannedAt;
        r.state = isBlocked(e.path) ? State::blocked : !f.exists() ? State::missing : stateFor(e.status);
        r.searchKey = searchTextFor(r);
        rows.push_back(std::move(r));
        described.insert(key);
    }
    // Blocked files that the plugin list no longer describes.
    for (const auto& b : blocked) {
        const auto key = juce::File(b.path).getFullPathName().toLowerCase();
        if (described.count(key) > 0) continue;
        Row r; const juce::File f(b.path);
        r.name = b.name; r.format = "VST3"; r.path = b.path; r.folder = folderFor(f, roots); r.detail = b.why; r.state = State::blocked;
        r.searchKey = searchTextFor(r);
        rows.push_back(std::move(r));
        described.insert(key);
    }
    std::stable_sort(rows.begin(), rows.end(), [](const Row& a, const Row& b) { return a.name.compareNatural(b.name) < 0; });
    return rows;
}

enum class StateFilter { all, ok, attention, blocked, missing };
enum class KindFilter { all, instruments, effects };
enum class SortKey { name, maker, folder, state };

struct Query {
    juce::String text;
    StateFilter state{StateFilter::all};
    KindFilter kind{KindFilter::all};
    juce::String folder;                 // empty: every folder
    SortKey sort{SortKey::name};
};

// Positions in `rows` that match every word of the query and the filters, in the requested order.
inline std::vector<int> select(const std::vector<Row>& rows, const Query& q) {
    const auto terms = juce::StringArray::fromTokens(q.text.toLowerCase(), false);
    std::vector<int> found;
    for (int i = 0; i < static_cast<int>(rows.size()); ++i) {
        const auto& r = rows[static_cast<std::size_t>(i)];
        if (q.state == StateFilter::ok && r.state != State::ok) continue;
        if (q.state == StateFilter::attention && r.state == State::ok) continue;
        if (q.state == StateFilter::blocked && r.state != State::blocked) continue;
        if (q.state == StateFilter::missing && r.state != State::missing) continue;
        if (q.kind != KindFilter::all && r.choice == 0) continue;           // no description: kind unknown
        if ((q.kind == KindFilter::instruments && !r.instrument) || (q.kind == KindFilter::effects && r.instrument)) continue;
        if (q.folder.isNotEmpty() && r.folder != q.folder) continue;
        bool match = true;
        for (const auto& t : terms) if (t.isNotEmpty() && !r.searchKey.contains(t)) { match = false; break; }
        if (match) found.push_back(i);
    }
    const auto key = [&](const Row& r) -> juce::String {
        switch (q.sort) {
            case SortKey::maker: return r.maker;
            case SortKey::folder: return r.folder;
            case SortKey::state: return juce::String(static_cast<int>(r.state)).paddedLeft('0', 2);
            case SortKey::name: break;
        }
        return r.name;
    };
    std::stable_sort(found.begin(), found.end(), [&](int a, int b) {
        const auto& x = rows[static_cast<std::size_t>(a)]; const auto& y = rows[static_cast<std::size_t>(b)];
        if (const int c = key(x).compareNatural(key(y)); c != 0) return c < 0;
        return x.name.compareNatural(y.name) < 0;
    });
    return found;
}

// Folders that hold at least one row, for the folder filter, most plugins first.
inline std::vector<juce::String> foldersOf(const std::vector<Row>& rows) {
    std::map<juce::String, int> counts;
    for (const auto& r : rows) ++counts[r.folder];
    std::vector<std::pair<juce::String, int>> sorted(counts.begin(), counts.end());
    std::stable_sort(sorted.begin(), sorted.end(), [](const auto& a, const auto& b) { return a.second > b.second; });
    std::vector<juce::String> names;
    for (const auto& [name, n] : sorted) names.push_back(name);
    return names;
}

// A plugin a project refers to, as its saved description names it.
struct ProjectPlugin { juce::String name, format, path; };

// Project plugins the library cannot supply: not listed at all, or listed but the file is gone. Each once.
inline std::vector<ProjectPlugin> missingFromLibrary(const std::vector<ProjectPlugin>& used, const std::vector<Row>& rows) {
    std::vector<ProjectPlugin> missing;
    std::set<juce::String> reported;
    for (const auto& u : used) {
        if (!isFileFormat(u.format)) continue;                  // stock devices and other formats are not files in a folder
        const auto key = u.path.isNotEmpty() ? juce::File(u.path).getFullPathName().toLowerCase() : u.name.toLowerCase();
        bool present = false;
        for (const auto& r : rows) {
            if (r.state == State::missing || r.choice == 0) continue;
            const bool samePath = u.path.isNotEmpty() && juce::File(r.path) == juce::File(u.path);
            const bool sameName = r.name.equalsIgnoreCase(u.name) && r.format == u.format;   // a plugin moved to another folder is still here
            if (samePath || sameName) { present = true; break; }
        }
        if (!present && reported.insert(key).second) missing.push_back(u);
    }
    return missing;
}

} // namespace alien::plugin_library
