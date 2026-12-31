#pragma once
#include <juce_audio_processors/juce_audio_processors.h>
#include <juce_gui_basics/juce_gui_basics.h>
#include "../DiagnosticLog.h"
#include "../PluginBlocklist.h"
#include "../PluginHost.h"
#include "../PluginLibrary.h"
#include "../PluginLibrarySettings.h"
#include "../PluginPanel.h"
#include "../PluginPreflight.h"
#include "../PluginScan.h"
#include "../ProjectController.h"
#include <atomic>
#include <functional>
#include <memory>
#include <vector>

namespace alien {

// UISCALE-08: the plug-in library, moved out of MainComponent.h. It owns the list of known plug-ins, the scan database,
// the blocklist of plug-ins that crashed, the folders searched, the safety check run before a plug-in is first loaded,
// and the background scan (its own thread, cancel flag and file dialog). The Plugins page and the plug-in host reach
// it through wire(); the window reads knownPlugins to offer plug-ins and is told through Host when the list changed.
class PluginLibraryCoordinator final {
public:
    struct Host {
        std::function<bool()> projectBusy;       // a save, import or export is running
        std::function<void()> refreshPlugins;    // the known list changed: the Plugins page and the FX dock rebuild
        std::function<void()> reloadPlugins;     // capture the project's plug-ins and load them again (a block was lifted)
    };
    // Where the library keeps its files. The defaults are the user's application-data folder.
    struct Files {
        juce::File blocklist = PluginBlocklist::defaultFile();
        juce::File librarySettings = PluginLibrarySettings::defaultFile();
    };

    PluginLibraryCoordinator(PluginPanel& panel, PluginHost& host_, ProjectController& projectController)
        : PluginLibraryCoordinator(panel, host_, projectController, Files{}) {}

    PluginLibraryCoordinator(PluginPanel& panel, PluginHost& host_, ProjectController& projectController, Files files)
        : pluginPanel(panel), pluginHost(host_), controller(projectController), blocklist(files.blocklist), librarySettings(files.librarySettings) {}
    ~PluginLibraryCoordinator() { shutdown(); masterReference.clear(); }

    Host host;
    juce::KnownPluginList knownPlugins;   // every plug-in found so far; the window offers these

    // Stops a running scan and waits for its thread. Called before the audio device and the panels go.
    void shutdown() {
        if (scanCancel) scanCancel->store(true);
        scanPool.removeAllJobs(true, 20000);
    }
    bool isScanning() const noexcept { return scanning; }
    bool scansAtStartup() const { return blocklist.scanAtStartup(); }

    static juce::File hostLogFile() { return DiagnosticLog::defaultFile("plugin-host.log"); }
    static juce::File scanLogFile() { return DiagnosticLog::defaultFile("plugin-scan.log"); }
    static juce::File lastScanFile() { return DiagnosticLog::defaultFile("plugin-scan-last.txt"); }
    static juce::File pluginListFile() {
        return juce::File::getSpecialLocation(juce::File::userApplicationDataDirectory).getChildFile("Alien Studio/Plugins.xml");
    }

    // ---- plugin scanning -------------------------------------------------------------------------------

    void handleScanCommand(alien::ScanCommand command) {
        using C = alien::ScanCommand;
        switch (command) {
            case C::standardFolders: { alien::scan::ScanOptions o; o.folders = alien::scan::standardPluginFolders(); startScan(std::move(o)); break; }
            case C::folder: chooseScanFolder(); break;
            case C::singleFile: choosePluginScan(); break;
            case C::retryFailed: {
                alien::scan::ScanOptions o; o.retryFailed = true;
                for (const auto& failed : scanDatabase.failures()) if (juce::File(failed.path).exists()) o.bundles.push_back(juce::File(failed.path));
                if (o.bundles.empty()) { pluginPanel.setStatus("No plugin has failed to scan, so there is nothing to retry."); break; }
                startScan(std::move(o)); break; }
            case C::rescanAll: {
                auto o = libraryScanOptions(); o.rescanUnchanged = true; o.retryFailed = true;
                for (const auto& entry : scanDatabase.all()) if (juce::File(entry.path).exists()) o.bundles.push_back(juce::File(entry.path));
                startScan(std::move(o)); break; }
            case C::recheckBlocked: recheckBlockedPlugins(); break;
            case C::toggleStartupScan:
                blocklist.setScanAtStartup(pluginPanel.startupScanIsEnabled());
                pluginPanel.setStatus(blocklist.scanAtStartup() ? "New and updated plugins will be found when Alien Studio starts, in the background."
                                                                : "Plugins will only be scanned when you choose a scan.");
                break;
            case C::togglePreflight:
                if (preflight) {
                    preflight->setEnabled(pluginPanel.preflightIsEnabled());
                    pluginPanel.setStatus(preflight->enabled() ? "Plugins will be tried out in a separate process the first time they are loaded."
                                                               : "Plugins will be loaded without a safety check. A plugin that crashes while loading will end the session.");
                }
                break;
            case C::toggleSandbox: {
                pluginHost.sandboxEnabled = pluginPanel.sandboxIsEnabled();
                pluginHost.sandboxWorker = alien::defaultSandboxWorkerExecutable();
                const bool haveWorker = pluginHost.sandboxWorker.existsAsFile();
                if (pluginHost.sandboxEnabled && !haveWorker) {
                    pluginPanel.setStatus("Out-of-process hosting needs AlienPluginWorker beside the app (it was not found).");
                } else {
                    pluginPanel.setStatus(pluginHost.sandboxEnabled
                        ? "Third-party VST3 effects will load in a separate process. Instruments and stock devices stay in-process."
                        : "Plugins load in-process again (faults are contained on the calling thread only).");
                }
                break;
            }
            case C::toggleSandboxInstruments: {
                pluginHost.sandboxInstruments = pluginPanel.sandboxInstrumentsIsEnabled();
                pluginHost.sandboxWorker = alien::defaultSandboxWorkerExecutable();
                if (pluginHost.sandboxInstruments && !pluginHost.sandboxWorker.existsAsFile())
                    pluginPanel.setStatus("Out-of-process hosting needs AlienPluginWorker beside the app (it was not found).");
                else
                    pluginPanel.setStatus(pluginHost.sandboxInstruments
                        ? "Third-party VST3 instruments will load in a separate process (stereo output only). Instruments already loaded stay as they are until reloaded."
                        : "Instruments load in-process again.");
                break;
            }
            case C::openScanLog: openDiagnosticFile(lastScanFile(), "No scan has been run yet."); break;
            case C::openProblemLog: openDiagnosticFile(hostLogFile(), "No plugin problems have been logged."); break;
        }
    }
    void openDiagnosticFile(const juce::File& file, const juce::String& missing) {
        if (!file.existsAsFile()) { pluginPanel.setStatus(missing); return; }
        if (!file.startAsProcess()) file.revealToUser();
    }
    void recheckBlockedPlugins() {
        if (projectBusy() || controller.isBusy() || !preflight) return;
        const int n = preflight->forgetBlocked();
        if (n == 0) { pluginPanel.setStatus("No plugin is blocked."); return; }
        pluginPanel.setStatus("Checking " + juce::String(n) + " blocked plugin(s) again...");
        host.reloadPlugins();
    }
    // Lets a plugin blocked after a crash load again (index into the Blocked plugins list; -1: all of them),
    // then reloads the project's plugins so it comes back where it was.
    void allowBlockedPlugin(int index) {
        if (projectBusy() || controller.isBusy()) return;
        const auto list = blocklist.blocked();
        juce::String what;
        if (index < 0) { if (blocklist.allowAll() == 0) return; what = "every blocked plugin"; }
        else if (index < static_cast<int>(list.size()) && blocklist.allow(list[static_cast<std::size_t>(index)].path)) what = list[static_cast<std::size_t>(index)].name;
        else return;
        pluginPanel.setStatus("Allowed " + what + " to load again. If it crashes again it will be switched off and blocked again.");
        host.reloadPlugins();
    }
    // At startup, in the background: finds plugins installed or updated since the last scan. Files that are
    // unchanged, or failed before and have not changed, are not loaded again, so this is quick when nothing is new.
    void startupPluginScan() {
        if (!blocklist.scanAtStartup() || scanning) return;
        auto o = libraryScanOptions();
        startupScanRunning = true;
        startScan(std::move(o));
    }
    // ---- Plugin Library (PLUGMAN-01) -------------------------------------------------------------------
    // What a whole scan searches: the standard folders and the user's own list. A listed folder that cannot be
    // reached now (an unplugged or network drive) is passed as offline, so its plugins are kept, not pruned.
    alien::scan::ScanOptions libraryScanOptions() const {
        const auto roots = librarySettings.roots();
        alien::scan::ScanOptions o; o.folders = roots.scan; o.offlineFolders = roots.offline;
        return o;
    }
    // Every project plugin that is a VST3 file, as its saved description names it.
    std::vector<alien::plugin_library::ProjectPlugin> projectPluginReferences() const {
        std::vector<alien::plugin_library::ProjectPlugin> used;
        const auto add = [&](const alien::PluginState& p) {
            if (p.descriptionXml.isEmpty()) return;
            if (auto xml = juce::parseXML(p.descriptionXml)) {
                juce::PluginDescription d;
                if (d.loadFromXml(*xml)) used.push_back({d.name, d.pluginFormatName, d.fileOrIdentifier});
            }
        };
        const auto addRack = [&](const alien::PluginRackState& r) {
            add(r.instrument);
            for (const auto& e : r.effects) add(e);
            for (const auto& l : r.layers) { add(l.instrument); for (const auto& e : l.effects) add(e); }
            for (const auto& m : r.midiEffect) add(m);
        };
        const auto& d = controller.document();
        for (const auto& t : d.tracks) addRack(t.plugins);
        addRack(d.masterPlugins);
        for (const auto& b : d.buses) if (b.used) addRack(b.plugins);
        for (const auto& r : d.returns) if (r.used) addRack(r.plugins);
        return used;
    }
    // Rebuilds the Plugin Library's rows. Only while it is open: it checks each listed file exists.
    void refreshLibrary() {
        if (!pluginPanel.libraryShown()) return;
        const auto roots = librarySettings.roots();
        std::vector<juce::File> where = roots.scan;
        for (const auto& f : roots.offline) where.push_back(f);
        for (const auto& f : librarySettings.folders()) where.push_back(juce::File(f.path));
        for (const auto& f : alien::scan::standardPluginFolders()) where.push_back(f);
        auto rows = alien::plugin_library::build(knownPlugins, scanDatabase, blocklist.blocked(), where);
        auto missing = alien::plugin_library::missingFromLibrary(projectPluginReferences(), rows);
        pluginPanel.libraryView().setData(std::move(rows), librarySettings.folders(), librarySettings.includeStandard(), std::move(missing),
                                          controller.pluginVersionChanges());
    }
    void savePluginLists() {
        if (auto xml = knownPlugins.createXml()) { pluginListFile().getParentDirectory().createDirectory(); xml->writeTo(pluginListFile()); }
        scanDatabase.save(alien::scan::ScanDatabase::defaultFile());
    }
    // Everything the Plugins page, the Plugin Library and the plug-in host ask of the library. Called once, by the window.
    void wire() {
        pluginPanel.onScanCommand = [this](alien::ScanCommand command) { handleScanCommand(command); };
        pluginPanel.onCancelScan = [this] { if (scanCancel) scanCancel->store(true); };
        // The first time a plugin file is seen it is tried out in a separate process, so a plugin that
        // crashes or hangs while loading cannot take the session (and unsaved work) with it.
        preflight = std::make_unique<alien::Preflight>(alien::scan::ScanDatabase::defaultFile().getSiblingFile("PluginPreflight.xml"),
            alien::isolatedPreflightChecker(juce::File::getSpecialLocation(juce::File::currentExecutableFile), 45000), alien::DiagnosticLog(hostLogFile()));
        pluginPanel.setPreflightEnabled(preflight->enabled());
        // A plugin that crashed while hosted earlier is refused before the safety check is even asked.
        pluginHost.preflight = [this](const juce::PluginDescription& description) {
            if (const auto refused = blocklist.refusal(description); refused.isNotEmpty()) return refused;
            return preflight->verify(description);
        };
        pluginHost.onCrash = [this](const juce::String& descriptionXml, const juce::String& why) {
            juce::PluginDescription description;
            const auto xml = juce::parseXML(descriptionXml);
            return xml != nullptr && description.loadFromXml(*xml) && blocklist.recordCrash(description, why);
        };
        pluginPanel.setStartupScanEnabled(blocklist.scanAtStartup());
        pluginPanel.blockedPlugins = [this] {
            juce::StringArray names;
            for (const auto& entry : blocklist.blocked()) names.add(entry.name);
            return names;
        };
        pluginPanel.onAllowBlocked = [this](int index) { allowBlockedPlugin(index); };
        pluginPanel.isBlocked = [this](const juce::PluginDescription& d) {
            return alien::isHostedPluginFormat(d.pluginFormatName) && d.pluginFormatName != "AudioUnit" && blocklist.isBlocked(juce::File(d.fileOrIdentifier));
        };
        scanDatabase.load(alien::scan::ScanDatabase::defaultFile());
        if (auto xml = juce::parseXML(pluginListFile())) knownPlugins.recreateFromXml(*xml);
        auto& view = pluginPanel.libraryView();
        pluginPanel.onLibraryOpened = [this] { refreshLibrary(); };
        view.onAddFolder = [this] { chooseLibraryFolder(); };
        view.onRemoveFolder = [this](const juce::String& path) {
            if (librarySettings.removeFolder(path)) pluginPanel.setStatus("Stopped searching " + path + ". Plugins already found there stay in the list until their files are gone.");
            refreshLibrary();
        };
        view.onSetFolderEnabled = [this](const juce::String& path, bool on) { librarySettings.setEnabled(path, on); refreshLibrary(); };
        view.onSetIncludeStandard = [this](bool on) { librarySettings.setIncludeStandard(on); refreshLibrary(); };
        view.onScanFolders = [this] {
            if (scanning) return;
            auto o = libraryScanOptions();
            if (o.folders.empty()) { pluginPanel.setStatus("There are no folders to search. Add a folder, or turn on the standard plugin folders."); return; }
            startScan(std::move(o));
        };
        view.onReveal = [](const juce::String& path) {
            const juce::File f(path);
            if (f.exists()) f.revealToUser(); else if (f.getParentDirectory().isDirectory()) f.getParentDirectory().revealToUser();
        };
        view.onRescan = [this](const juce::String& path) {
            if (scanning || projectBusy() || controller.isBusy()) return;
            alien::scan::ScanOptions o; o.bundles.push_back(juce::File(path)); o.retryFailed = true; o.rescanUnchanged = true;
            startScan(std::move(o));
        };
        view.onAllow = [this](const juce::String& path) {
            const auto list = blocklist.blocked();
            for (std::size_t i = 0; i < list.size(); ++i)
                if (juce::File(list[i].path) == juce::File(path)) { allowBlockedPlugin(static_cast<int>(i)); break; }
            refreshLibrary();
        };
        view.onRemoveEntry = [this](const juce::String& path) {
            if (scanning) return;
            const juce::File file(path);
            const auto types = knownPlugins.getTypes();
            for (int i = 0; i < types.size(); ++i) if (juce::File(types.getReference(i).fileOrIdentifier) == file) knownPlugins.removeType(types.getReference(i));
            scanDatabase.erase(file);
            savePluginLists();
            host.refreshPlugins();
            refreshLibrary();
            pluginPanel.setStatus("Removed " + file.getFileName() + " from the list. A scan adds it back if the file is still in a searched folder.");
        };
    }
    // Library > Add folder: remembered, then searched at once.
    void chooseLibraryFolder() {
        if (projectBusy() || controller.isBusy() || scanning) return;
        pluginChooser = std::make_unique<juce::FileChooser>("Choose a folder to search for plugins (subfolders are included)", juce::File{});
        juce::WeakReference<PluginLibraryCoordinator> safe(this);
        pluginChooser->launchAsync(juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectDirectories,
            [safe](const juce::FileChooser& chooser) {
                if (!safe || chooser.getResult() == juce::File{}) return;
                const auto folder = chooser.getResult();
                if (alien::PluginLibrarySettings::isDriveRoot(folder)) {
                    safe->pluginPanel.setStatus("Choose the folder your plugins are in, not a whole drive. Searching a drive can take a very long time.");
                    return;
                }
                if (!safe->librarySettings.addFolder(folder)) { safe->pluginPanel.setStatus(folder.getFullPathName() + " is already in the list."); return; }
                safe->refreshLibrary();
                alien::scan::ScanOptions o; o.folders.push_back(folder);
                safe->startScan(std::move(o));
            });
    }
    void chooseScanFolder() {
        if(projectBusy() || controller.isBusy() || scanning)return;
        pluginChooser=std::make_unique<juce::FileChooser>("Choose a folder to search for plugins (subfolders are included)",juce::File{});
        juce::WeakReference<PluginLibraryCoordinator> safe(this);
        pluginChooser->launchAsync(juce::FileBrowserComponent::openMode|juce::FileBrowserComponent::canSelectDirectories,
            [safe](const juce::FileChooser& chooser){
                if(!safe||chooser.getResult()==juce::File{})return;
                alien::scan::ScanOptions o; o.folders.push_back(chooser.getResult()); safe->startScan(std::move(o));
            });
    }
    void choosePluginScan() {
        if(projectBusy() || controller.isBusy() || scanning)return;
        const auto filter = alien::audioUnitHostingEnabled() ? juce::String("*.vst3;*.component") : juce::String("*.vst3");
        pluginChooser=std::make_unique<juce::FileChooser>("Select a plugin to scan",juce::File{},filter);
        juce::WeakReference<PluginLibraryCoordinator> safe(this);
        pluginChooser->launchAsync(juce::FileBrowserComponent::openMode|juce::FileBrowserComponent::canSelectFiles|juce::FileBrowserComponent::canSelectDirectories,
            [safe](const juce::FileChooser& chooser){
                if(!safe||chooser.getResult()==juce::File{})return;
                const auto bundle=chooser.getResult();
                if(!alien::scan::isHostedBundleName(bundle)){
                    safe->pluginPanel.setStatus(alien::audioUnitHostingEnabled()
                        ? "Choose a .vst3 or .component plugin, or use Scan a folder to search a folder."
                        : "Choose a .vst3 plugin, or use Scan a folder to search a folder.");
                    return;
                }
                // Asked for by name, so it is tried even if it failed before and has not changed.
                alien::scan::ScanOptions o; o.bundles.push_back(bundle); o.retryFailed=true; o.rescanUnchanged=true; safe->startScan(std::move(o));
            });
    }
    // A scan runs on its own thread so the project stays usable. It works on copies of the plugin list and the
    // scan database, saves both after every file (so a crash of the whole application loses nothing), and
    // hands the result back here when it ends.
    struct ScanSession {
        alien::scan::ScanDatabase database;
        juce::KnownPluginList known;
        std::atomic<bool> refreshQueued{false};
    };
    void startScan(alien::scan::ScanOptions options) {
        if (scanning) return;
        options.executable = juce::File::getSpecialLocation(juce::File::currentExecutableFile);
        if (auto* app = juce::JUCEApplication::getInstance()) options.appVersion = app->getApplicationVersion();
        scanning = true; pluginPanel.setScanning(true);
        pluginPanel.setStatus("Scanning for VST3 plugins. Each file is loaded in a separate process, so a plugin that crashes or hangs is recorded and skipped.");
        scanCancel = std::make_shared<std::atomic<bool>>(false);
        auto session = std::make_shared<ScanSession>();
        session->database = scanDatabase;
        if (auto xml = knownPlugins.createXml()) session->known.recreateFromXml(*xml);
        auto cancel = scanCancel;
        juce::WeakReference<PluginLibraryCoordinator> safe(this);
        std::function<juce::ThreadPoolJob::JobStatus()> job = [safe, session, cancel, options] {
            alien::DiagnosticLog log(scanLogFile(), 4 * 1024 * 1024);
            alien::scan::ScanHooks hooks;
            hooks.progress = [safe](int done, int total, const juce::String& current) {
                if (current.isEmpty()) return;
                const auto text = "Scanning " + juce::String(done + 1) + " of " + juce::String(total) + ": " + current + "\nCancel scan stops after the current file.";
                juce::MessageManager::callAsync([safe, text] { if (safe) safe->pluginPanel.setStatus(text); });
            };
            hooks.checkpoint = [safe, session] {
                session->database.save(alien::scan::ScanDatabase::defaultFile());
                std::shared_ptr<juce::XmlElement> xml = session->known.createXml();
                if (xml) { pluginListFile().getParentDirectory().createDirectory(); xml->writeTo(pluginListFile()); }
                if (!session->refreshQueued.exchange(true))
                    juce::MessageManager::callAsync([safe, session, xml] {
                        session->refreshQueued = false;
                        if (!safe) return;
                        if (xml) safe->knownPlugins.recreateFromXml(*xml);
                        safe->host.refreshPlugins();
                    });
            };
            auto report = std::make_shared<alien::scan::ScanReport>(alien::scan::runScan(options, session->database, session->known, &alien::scan::runChildProcess, log, *cancel, hooks));
            lastScanFile().getParentDirectory().createDirectory();
            lastScanFile().replaceWithText(report->fullText());
            juce::MessageManager::callAsync([safe, session, report] { if (safe) safe->finishScan(*session, *report); });
            return juce::ThreadPoolJob::jobHasFinished;
        };
        scanPool.addJob(std::move(job));
    }
    void finishScan(ScanSession& session, const alien::scan::ScanReport& report) {
        scanning = false; scanCancel.reset(); pluginPanel.setScanning(false);
        scanDatabase = session.database;
        if (auto xml = session.known.createXml()) knownPlugins.recreateFromXml(*xml);
        // Kept for continuity with earlier versions: a plain list of files that failed to scan.
        auto failures = pluginListFile().getSiblingFile("PluginScanFailures.txt");
        for (const auto& b : report.bundles)
            if (b.action == alien::scan::BundleReport::Action::scanned && b.status != alien::scan::Status::ok && b.status != alien::scan::Status::couldNotStart) {
                failures.getParentDirectory().createDirectory(); failures.appendText(b.bundle.getFullPathName() + "\n");
            }
        host.refreshPlugins();
        const bool quiet = std::exchange(startupScanRunning, false) && report.pluginsAdded == 0 && report.pluginsRemoved == 0 && !report.cancelled;
        int newFailures = 0;
        for (const auto& b : report.bundles) newFailures += b.action == alien::scan::BundleReport::Action::scanned && b.status != alien::scan::Status::ok;
        if (quiet && newFailures == 0) {
            pluginPanel.setStatus("Plugin list is up to date: " + juce::String(static_cast<int>(report.bundles.size())) + " plugin file(s) checked at startup.");
            return;
        }
        auto text = report.summary();
        if (report.failedCount() > 0) text += "\nScan plugins > Show the last scan log lists each file that failed and why. Retry plugins that failed tries them again.";
        pluginPanel.setStatus(text);
    }

private:
    bool projectBusy() const { return host.projectBusy && host.projectBusy(); }

    PluginPanel& pluginPanel;
    PluginHost& pluginHost;
    ProjectController& controller;
    scan::ScanDatabase scanDatabase;       // what has been scanned, and what happened to each file
    bool startupScanRunning{};
    std::unique_ptr<Preflight> preflight;  // the safety check before a plugin is loaded into a project
    bool scanning{};
    std::shared_ptr<std::atomic<bool>> scanCancel;
    juce::ThreadPool scanPool{1};   // plugin scans can take minutes; they must not queue behind audio-tool jobs
    PluginBlocklist blocklist;                // plugins that crashed while hosted
    PluginLibrarySettings librarySettings;    // folders searched for plugins (PLUGMAN-01)
    std::unique_ptr<juce::FileChooser> pluginChooser;
    JUCE_DECLARE_WEAK_REFERENCEABLE(PluginLibraryCoordinator)
};

}  // namespace alien
