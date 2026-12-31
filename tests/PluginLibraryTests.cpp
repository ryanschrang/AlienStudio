// PLUGMAN-01: the Plugin Library. Remembered plugin folders (settings, which folders a scan searches,
// what a missing drive does to the list), one merged list of every plugin file with its state (OK, blocked,
// crashed, missing and so on), search, filters and sort, the project's missing-plugin report, and the
// library tab in the Plugins panel (what it shows, which actions it offers, that it hides and restores
// the controls it covers). No plugin is loaded: files are placeholders.
#include "PluginLibrary.h"
#include "PluginLibraryView.h"
#include "PluginPanel.h"
#include <algorithm>
#include <cstdlib>
#include <iostream>

using namespace alien;
namespace pl = alien::plugin_library;
namespace pv = alien::plugin_versions;

static void require(bool ok, const char* message) {
    if (!ok) { std::cerr << "FAILED: " << message << '\n'; std::exit(1); }
}
static juce::File placeholder(const juce::File& folder, const char* name) {
    const auto f = folder.getChildFile(name);
    f.getParentDirectory().createDirectory();
    f.replaceWithText("not really a plugin");
    return f;
}
static juce::PluginDescription describe(const juce::File& file, const char* name, const char* maker, bool instrument, int uid) {
    juce::PluginDescription d; d.name = name; d.manufacturerName = maker; d.pluginFormatName = "VST3"; d.fileOrIdentifier = file.getFullPathName();
    d.isInstrument = instrument; d.uniqueId = uid; d.deprecatedUid = uid; d.category = instrument ? "Instrument|Synth" : "Fx|Reverb";
    return d;
}
static scan::ScanDatabase::Entry failure(const juce::File& file, scan::Status status, const char* detail) {
    scan::ScanDatabase::Entry e; e.path = file.getFullPathName(); e.status = status; e.detail = detail; e.scannedAt = 1000;
    return e;
}

static void settings(const juce::File& temp) {
    const auto storage = temp.getChildFile("settings/PluginLibrary.xml");
    const auto a = temp.getChildFile("A plugins"), b = temp.getChildFile("B plugins"), nested = a.getChildFile("deeper");
    nested.createDirectory(); b.createDirectory();
    {
        PluginLibrarySettings s(storage);
        require(s.folders().empty() && s.includeStandard(), "a new list is empty and includes the standard folders");
        require(s.addFolder(a) && s.addFolder(b), "folders are added");
        require(!s.addFolder(a) && !s.addFolder(juce::File(a.getFullPathName().toUpperCase())), "the same folder is not listed twice, in any letter case");
        require(!s.addFolder(temp.getChildFile("no such folder")) && !s.addFolder(juce::File()), "a missing folder or none is refused");
        require(s.setEnabled(b.getFullPathName(), false) && !s.setEnabled("nowhere", true), "a folder can be switched off");
        s.setIncludeStandard(false);
    }
    {
        PluginLibrarySettings s(storage);
        require(s.folders().size() == 2 && s.folders()[0].path == a.getFullPathName() && !s.folders()[1].enabled && !s.includeStandard(),
                "the list, the switches and the standard-folder choice survive a restart");
        require(s.removeFolder(b.getFullPathName()) && !s.removeFolder(b.getFullPathName()) && s.folders().size() == 1, "a folder is removed once");
    }
    storage.replaceWithText("<PluginLibrary><Folder path=\"\"/><Folder/><Folder path=\"relative/dir\"/></PluginLibrar");
    require(PluginLibrarySettings(storage).folders().empty(), "a damaged file is ignored rather than trusted");
    storage.replaceWithText("<PluginLibrary version=\"7\" future=\"yes\"><Folder path=\"" + a.getFullPathName() + "\" extra=\"1\"/></PluginLibrary>");
    require(PluginLibrarySettings(storage).folders().size() == 1, "attributes it does not know are tolerated");
    require(PluginLibrarySettings::isDriveRoot(juce::File(a.getFullPathName().substring(0, 3))) && !PluginLibrarySettings::isDriveRoot(a), "a drive's top folder is recognised");
}

static void folders(const juce::File& temp) {
    const auto standard = temp.getChildFile("Standard"), mine = temp.getChildFile("Mine"), inside = standard.getChildFile("Vendor"), gone = temp.getChildFile("Unplugged drive");
    inside.createDirectory(); mine.createDirectory();
    const std::vector<juce::File> stock{standard, temp.getChildFile("No such standard folder")};
    using F = PluginLibrarySettings::Folder;
    {
        const auto roots = PluginLibrarySettings::effectiveFolders({{mine.getFullPathName(), true}}, true, stock);
        require(roots.scan.size() == 2 && roots.scan[0] == standard && roots.scan[1] == mine && roots.offline.empty(),
                "the standard folders that exist and the listed ones are searched; a standard folder that does not exist is left out quietly");
    }
    {
        const auto roots = PluginLibrarySettings::effectiveFolders({{mine.getFullPathName(), true}, {mine.getFullPathName().toUpperCase(), true}}, false, stock);
        require(roots.scan.size() == 1 && roots.scan[0] == mine, "a folder listed twice is searched once, and the standard ones can be left out");
    }
    {
        const auto roots = PluginLibrarySettings::effectiveFolders({{inside.getFullPathName(), true}}, true, stock);
        require(roots.scan.size() == 1 && roots.scan[0] == standard && roots.notes.size() == 1 && roots.notes[0].contains("searched already"),
                "a folder inside a searched folder is not searched again, and the user is told why");
    }
    {
        const auto roots = PluginLibrarySettings::effectiveFolders({{mine.getFullPathName(), false}, {gone.getFullPathName(), true}}, false, stock);
        require(roots.scan.empty() && roots.offline.size() == 1 && roots.offline[0] == gone, "a switched-off folder is skipped; a listed folder that cannot be reached is offline");
    }
    require(PluginLibrarySettings::within(inside, standard) && PluginLibrarySettings::within(standard, standard)
            && !PluginLibrarySettings::within(juce::File(standard.getFullPathName() + " copy"), standard), "inside means below the folder, not just sharing its first letters");
    require(scan::underAny(inside.getChildFile("X.vst3"), {standard}) && !scan::underAny(mine.getChildFile("X.vst3"), {standard})
            && !scan::underAny(mine, {}), "the scan's offline check follows folder boundaries");
}

static void merging(const juce::File& temp) {
    const auto root = temp.getChildFile("Plugins"), other = temp.getChildFile("Elsewhere");
    const auto reverb = placeholder(root, "Reverb One.vst3"), synth = placeholder(root, "Sub/Alien Synth.vst3"), crashy = placeholder(root, "Crashy.vst3");
    const auto broken = placeholder(root, "Broken.vst3"), slow = placeholder(root, "Slow.vst3"), blockedAndListed = placeholder(root, "Unstable.vst3");
    const auto gone = root.getChildFile("Deleted.vst3"), moved = placeholder(other, "Moved.vst3");

    juce::KnownPluginList known;
    known.addType(describe(reverb, "Reverb One", "Acme", false, 1));
    known.addType(describe(synth, "Alien Synth", "Zeta", true, 2));
    known.addType(describe(gone, "Deleted", "Acme", false, 3));
    known.addType(describe(blockedAndListed, "Unstable", "Acme", false, 4));
    known.addType(describe(moved, "Moved", "Zeta", false, 5));
    juce::PluginDescription au; au.name = "Apple Thing"; au.pluginFormatName = "AudioUnit"; au.fileOrIdentifier = "AudioUnit:Effects/aufx,abcd,appl"; au.uniqueId = 9; au.deprecatedUid = 9;
    known.addType(au);

    scan::ScanDatabase db;
    db.put(failure(crashy, scan::Status::crashed, "It crashed (access violation) while loading."));
    db.put(failure(broken, scan::Status::incompatible, "32-bit plugin."));
    db.put(failure(slow, scan::Status::timedOut, "No answer after 60 s."));
    PluginBlocklist list(temp.getChildFile("PluginBlocklist.xml"));
    list.recordCrash(describe(blockedAndListed, "Unstable", "Acme", false, 4), "it failed while processing audio");
    const auto blocklistOnly = placeholder(root, "Hosted Crash.vst3");
    list.recordCrash(describe(blocklistOnly, "Hosted Crash", "Acme", false, 6), "it crashed while loading");

    const auto rows = pl::build(known, db, list.blocked(), {root});
    const auto find = [&](const char* name) -> const pl::Row* { for (const auto& r : rows) if (r.name == name) return &r; return nullptr; };
    require(rows.size() == 10, "one row per plugin file: six described plugins, three failed scans and a blocked file the list no longer describes");
    require(find("Reverb One") && find("Reverb One")->state == pl::State::ok && find("Reverb One")->folder == root.getFullPathName() && !find("Reverb One")->instrument,
            "a plugin that scanned is OK and shows the folder it was found under");
    require(find("Alien Synth") && find("Alien Synth")->instrument && find("Alien Synth")->choice != 0, "an instrument is marked, with its plugin-list choice id");
    require(find("Deleted") && find("Deleted")->state == pl::State::missing, "a listed plugin whose file is gone is MISSING");
    require(find("Unstable") && find("Unstable")->state == pl::State::blocked && find("Unstable")->detail.contains("processing audio"), "a plugin blocked after a hosted crash is BLOCKED, with why");
    require(find("Crashy") && find("Crashy")->state == pl::State::crashed && find("Crashy")->choice == 0 && find("Crashy")->detail.contains("access violation"),
            "a file that crashed the scanner has no description but is listed, with the scanner's words");
    require(find("Broken")->state == pl::State::incompatible && find("Slow")->state == pl::State::timedOut, "incompatible and timed-out files are listed with their own states");
    require(find("Hosted Crash") && find("Hosted Crash")->state == pl::State::blocked, "a blocked file the plugin list no longer describes is still shown");
    require(find("Moved")->folder == "Elsewhere", "a plugin outside every listed folder says so");
    require(find("Apple Thing") && find("Apple Thing")->folder == "AudioUnit" && find("Apple Thing")->state == pl::State::ok, "a plugin that is not a file is not checked against the disk");
    require(rows.front().name == "Alien Synth", "the list is in name order");
    require(!pl::adviceFor(pl::State::missing).isEmpty() && pl::adviceFor(pl::State::ok).isEmpty(), "every problem state says what to do");

    pl::Query q;
    require(pl::select(rows, q).size() == rows.size(), "an empty query shows everything");
    q.text = "one.vst3 acme";
    require(pl::select(rows, q).size() == 1 && rows[static_cast<std::size_t>(pl::select(rows, q)[0])].name == "Reverb One", "every word must match, across file name and maker");
    q = {}; q.text = "crashed";
    require(pl::select(rows, q).size() == 1, "the state's own word finds it");
    q = {}; q.state = pl::StateFilter::attention;
    require(pl::select(rows, q).size() == 6, "Needs attention is everything that is not OK");
    q.state = pl::StateFilter::blocked;  require(pl::select(rows, q).size() == 2, "Blocked");
    q.state = pl::StateFilter::missing;  require(pl::select(rows, q).size() == 1, "Missing");
    q.state = pl::StateFilter::ok;       require(pl::select(rows, q).size() == 4, "OK");
    q = {}; q.kind = pl::KindFilter::instruments;
    require(pl::select(rows, q).size() == 1, "instruments only; a file with no description has no kind");
    q = {}; q.sort = pl::SortKey::state;
    require(rows[static_cast<std::size_t>(pl::select(rows, q).front())].state == pl::State::ok, "sorting by state puts OK first");
    q = {}; q.sort = pl::SortKey::maker;
    require(rows[static_cast<std::size_t>(pl::select(rows, q).back())].maker == "Zeta", "sorting by maker");
    q = {}; q.folder = "Elsewhere";
    require(pl::select(rows, q).size() == 1, "one folder only");
    require(pl::foldersOf(rows).front() == root.getFullPathName(), "folders are offered busiest first");

    // The open project refers to plugins by their saved description.
    const std::vector<pl::ProjectPlugin> used{{"Reverb One", "VST3", reverb.getFullPathName()}, {"Deleted", "VST3", gone.getFullPathName()},
        {"Never Installed", "VST3", "C:\\Somewhere\\Never Installed.vst3"}, {"Never Installed", "VST3", "C:\\Somewhere\\Never Installed.vst3"},
        {"Moved Reverb", "VST3", "D:\\Old PC\\Reverb One.vst3"}, {"Alien Eq", "Alien", ""}};
    const auto missing = pl::missingFromLibrary(used, rows);
    require(missing.size() == 3 && missing[0].name == "Deleted" && missing[1].name == "Never Installed" && missing[2].name == "Moved Reverb",
            "the project's missing plugins: a deleted file, one never installed (once), one by another path with no namesake; stock devices are not files");
    require(pl::missingFromLibrary({{"Reverb One", "VST3", "D:\\Old PC\\Reverb One.vst3"}}, rows).empty(), "a plugin of the same name in another folder is found");

    // CLAP plugins are files too: their folder and state show, and a project's missing one is reported.
    const auto clapFile = placeholder(root, "Clapper.clap"), clapGone = root.getChildFile("Gone.clap");
    auto here = describe(clapFile, "Clapper", "Acme", true, 11), away = describe(clapGone, "Gone Clap", "Acme", false, 12);
    here.pluginFormatName = away.pluginFormatName = "CLAP";
    juce::KnownPluginList claps; claps.addType(here); claps.addType(away);
    const auto clapRows = pl::build(claps, {}, {}, {root});
    require(clapRows.size() == 2 && clapRows[0].name == "Clapper" && clapRows[0].folder == root.getFullPathName() && clapRows[0].state == pl::State::ok
            && clapRows[1].state == pl::State::missing, "a CLAP plugin shows its folder, and MISSING when its file is gone");
    const auto missingClaps = pl::missingFromLibrary({{"Clapper", "CLAP", clapFile.getFullPathName()}, {"Gone Clap", "CLAP", clapGone.getFullPathName()},
        {"Reverb One", "CLAP", "C:\\Somewhere\\Reverb One.clap"}}, clapRows);
    require(missingClaps.size() == 2 && missingClaps[0].name == "Gone Clap" && missingClaps[1].name == "Reverb One", "a project's missing CLAP plugins are reported");
}

// REQ-31: the version a saved plugin records, reading and writing it, and how two versions compare.
static void versions(const juce::File& temp) {
    using D = pv::Direction;
    const auto file = placeholder(temp.getChildFile("Version plugins"), "Echo.vst3");
    auto d = describe(file, "Echo", "Acme", false, 77);
    d.version = " 1.2.0 ";
    const auto xml = d.createXml()->toString();
    require(pv::recordedVersion(xml) == "1.2.0", "a saved plugin's version is read, without stray spaces");
    const auto updated = pv::withVersion(xml, "1.10.0");
    juce::PluginDescription back;
    require(pv::recordedVersion(updated) == "1.10.0" && back.loadFromXml(*juce::parseXML(updated)) && back.isDuplicateOf(d) && back.name == "Echo",
            "recording a version changes nothing else about the plugin");
    require(pv::withVersion(updated, "1.10.0") == updated && pv::withVersion(xml, {}) == xml && pv::withVersion("not xml", "1") == "not xml",
            "the same, an unknown version and a damaged description are left as they are");
    require(pv::recordedVersion(pv::withVersion(xml, juce::String::repeatedString("9", 500))).length() == 64, "an absurdly long version is cut short");
    const auto stock = stock::describe(stock::catalog[0]).createXml()->toString();
    require(pv::recordedVersion(stock).isEmpty() && pv::withVersion(stock, "9") == stock, "Alien Studio's own devices record no version");

    require(pv::compare("1.9", "1.10") == D::newer && pv::compare("2.0.1", "2.0") == D::older, "versions compare number by number, not as text");
    require(pv::compare("1.2", "1.2.0") == D::same && pv::compare("v1.2", "1.2") == D::same && pv::compare("1.2b", "1.2B") == D::same, "the same version written differently is the same");
    require(pv::compare("1.2b", "1.2c") == D::different && pv::compare("1.99999999999999999999999", "1.2") == D::different, "versions with letters or impossible numbers are only different");

    // The scanned list answers only for the file it scanned.
    juce::KnownPluginList known;
    d.version = "1.3.0"; d.lastFileModTime = file.getLastModificationTime();
    known.addType(d);
    require(pv::listedVersion(known, xml) == "1.3.0", "the scanned version of the plugin the project names");
    auto other = d; other.uniqueId = other.deprecatedUid = 78;
    require(pv::listedVersion(known, other.createXml()->toString()).isEmpty(), "another plugin in the same file is not it");
    require(file.setLastModificationTime(juce::Time(2020, 1, 1, 0, 0)) && pv::listedVersion(known, xml).isEmpty(), "a file changed since the scan is not known");

    const pv::Change older{"Echo", "1.3", "1.2", D::older}, newer{"Verb", "1", "2", D::newer}, odd{"Amp", "a", "b", D::different};
    require(pv::describe(older) == "Echo: saved with 1.3, this computer has 1.2 (older, so some of its settings may not come back)", "an older plugin says what can go wrong");
    require(pv::describe(newer) == "Verb: saved with 1, this computer has 2 (newer)" && pv::describe(odd) == "Amp: saved with a, this computer has b", "the other two are plain");
    require(pv::describe(std::vector<pv::Change>{older, newer}) == pv::describe(older) + "\n" + pv::describe(newer), "one line each");
    require(pv::summary({}).isEmpty() && pv::summary({older}) == "1 plugin has a different version than this project was saved with"
            && pv::summary({older, newer}) == "2 plugins have a different version than this project was saved with", "and one short line for all of them");
}

static void libraryTab(const juce::File& temp) {
    const auto root = temp.getChildFile("View plugins");
    const auto ok = placeholder(root, "Fine.vst3"), crashy = placeholder(root, "Crashy.vst3");
    juce::KnownPluginList known; known.addType(describe(ok, "Fine", "Acme", false, 1));
    scan::ScanDatabase db; db.put(failure(crashy, scan::Status::crashed, "It crashed while loading."));
    PluginBlocklist list(temp.getChildFile("ViewBlocklist.xml"));
    list.recordCrash(describe(ok, "Fine", "Acme", false, 1), "it failed while preparing to play");
    auto rows = pl::build(known, db, list.blocked(), {root});

    PluginLibraryView v;
    v.setSize(900, 620);
    v.setData(rows, {{root.getFullPathName(), true}, {temp.getChildFile("Offline").getFullPathName(), false}}, true, {{"Lost", "VST3", "C:\\Lost.vst3"}});
    require(v.resultCount() == 2 && v.folderCount() == 2 && v.projectMissingCount() == 1, "the view shows the rows, the folders and the project's missing plugins");
    require(v.projectText().contains("Lost") && v.projectText().contains("Add the folder"), "the missing report names the plugin and says what to do");
    require(v.selected() != nullptr && v.selected()->name == "Crashy", "the first row is selected (name order)");
    require(v.detailsText().contains("crashed while loading") && v.canReveal() && v.canRescan() && !v.canAllow(), "a crashed file offers rescan and reveal, not Allow, and shows the scanner's words");
    require(v.select(ok.getFullPathName()) && v.selected()->state == pl::State::blocked && v.canAllow(), "a blocked plugin offers Allow");
    require(v.detailsText().contains("preparing to play"), "and says why it is blocked");
    v.setQuery("zzz");
    require(v.resultCount() == 0 && v.selected() == nullptr && !v.canReveal() && !v.canRescan() && !v.canAllow(), "no match, no selection, no actions");
    v.setQuery({}); v.setStateFilter(pl::StateFilter::blocked);
    require(v.resultCount() == 1, "the state filter narrows the list");
    // Refreshing keeps the selected plugin selected.
    v.setStateFilter(pl::StateFilter::all); v.select(ok.getFullPathName());
    v.setData(rows, {}, true, {});
    require(v.selected() != nullptr && v.selected()->name == "Fine" && v.projectText().isEmpty(), "new data keeps the selected plugin and clears the project report");

    // REQ-31: plugins whose version changed since the project was saved, alone and beside a missing one.
    v.setData(rows, {}, true, {}, {{"Fine", "2.0", "1.0", pv::Direction::older}});
    require(v.projectText().contains("1 plugin has a different version") && v.projectText().contains("Fine: saved with 2.0"), "the project note names a plugin whose version changed");
    v.setData(rows, {}, true, {{"Lost", "VST3", "C:\\Lost.vst3"}}, {{"Fine", "2.0", "1.0", pv::Direction::older}});
    require(v.projectText().contains("Lost") && v.projectText().contains("Fine: saved with 2.0"), "and keeps the missing one");
    v.setData(rows, {}, true, {});
    require(v.projectText().isEmpty(), "with neither there is no note");

    std::vector<juce::String> asked;
    v.onRescan = [&](const juce::String& p) { asked.push_back("rescan " + p); };
    v.onAllow = [&](const juce::String& p) { asked.push_back("allow " + p); };
    v.onReveal = [&](const juce::String& p) { asked.push_back("reveal " + p); };
    v.onRemoveEntry = [&](const juce::String& p) { asked.push_back("remove " + p); };
    for (auto* c : v.getChildren())
        if (auto* b = dynamic_cast<juce::TextButton*>(c); b != nullptr && b->isEnabled())
            if (b->getButtonText() == "Allow" || b->getButtonText() == "Rescan" || b->getButtonText() == "Remove from list" || b->getButtonText() == "Show in folder") b->onClick();
    require(asked.size() == 4 && asked[0].startsWith("reveal") && asked[1].startsWith("rescan") && asked[2].startsWith("allow") && asked[3].startsWith("remove"),
            "the buttons ask the main window to reveal, rescan, allow and remove the selected file");
}

static void panel() {
    PluginPanel p;
    p.setSize(1400, 900);
    bool filled = false; p.onLibraryOpened = [&] { filled = true; };
    require(!p.libraryShown() && !p.libraryView().isVisible(), "the library starts closed");
    p.showLibrary(true); p.showLibrary(false);         // the panel settles its own controls the first time
    filled = false;
    std::vector<juce::Component*> before;
    for (auto* c : p.getChildren()) if (c->isVisible()) before.push_back(c);
    p.showLibrary(true);
    require(p.libraryShown() && p.libraryView().isVisible() && filled, "opening the library shows it and asks for its rows");
    int stillVisible = 0; for (auto* c : p.getChildren()) stillVisible += c->isVisible();
    require(stillVisible >= 4 && stillVisible < static_cast<int>(before.size()), "the controls it covers are hidden, so Tab cannot reach them");
    p.showLibrary(true);
    // A refresh while the library is open (a folder added, a scan finishing) must not put rack controls back on top of it.
    p.refresh({"Track 1"}, PluginRackState{}, juce::KnownPluginList{});
    int shownAfterRefresh = 0; for (auto* c : p.getChildren()) shownAfterRefresh += c->isVisible();
    require(shownAfterRefresh == stillVisible, "a refresh while the library is open leaves the covered controls hidden");
    p.showLibrary(false);
    std::vector<juce::Component*> after;
    for (auto* c : p.getChildren()) if (c->isVisible()) after.push_back(c);
    std::vector<juce::Component*> a = before, b = after;
    std::sort(a.begin(), a.end()); std::sort(b.begin(), b.end());
    require(!p.libraryShown() && !p.libraryView().isVisible() && a == b, "closing it brings back exactly the controls that were showing");
}

int main() {
    juce::ScopedJuceInitialiser_GUI gui;
    const auto temp = juce::File::getSpecialLocation(juce::File::tempDirectory).getChildFile("AlienPluginLibraryTests-" + juce::String(juce::Time::currentTimeMillis()));
    temp.createDirectory();
    settings(temp);
    folders(temp);
    merging(temp);
    versions(temp);
    libraryTab(temp);
    panel();
    temp.deleteRecursively();
    std::puts("PASS: plugin folders are remembered, searched once and kept when offline; the library merges every plugin file with its state; the tab shows, filters and acts");
    return 0;
}
