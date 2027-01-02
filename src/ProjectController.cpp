#include "ProjectController.h"
#include "DrumKits.h"
#include "ProjectChangeDiff.h"
#include "ForeignImport.h"
#include "AudioFileWrite.h"
#include "AudioImportFormats.h"
#include "SharedProjectSnapshot.h"
#include <algorithm>
#include <utility>

// Out-of-line members of ProjectController (moved from ProjectController.h so they compile once instead of in
// every file that includes the header).

namespace alien {

ProjectController::ProjectController(ToneEngine& toneEngine) : engine(toneEngine), doc(ProjectDocument::createDefault()) {
    runtimeDirty = false;
    history.reset(doc);
    savedId = history.currentId();
    markStreamProblemsReported();   // only what happens from here on is reported (T1-04 D12)
}

ProjectController::~ProjectController() {
    warpCancelled.store(true);
    alive.reset();
    audioFileChooser.reset();
    projectFileChooser.reset();
    backupCancelled.store(true);   // it stays remembered, so the next start makes up for it
    backupPool.removeAllJobs(true, -1);
    pool.removeAllJobs(true, -1);
    engine.arrangementPreparing.store(false);
}

bool ProjectController::applyProjectScale(int root, ScaleType type) {
    const ProjectMusicalScale next{true, root, type};
    if (!projectScaleOpen() || !next.valid()) return false;
    doc.musicalScale = next;
    engine.projectKey.store(ToneEngine::chordKeyValue(next));   // REQ-33
    if (onMusicalScaleChanged) onMusicalScaleChanged();
    return true;
}

bool ProjectController::applyProjectTuning(const ProjectTuning& tuning) {
    if (!projectScaleOpen() || !tuning.valid()) return false;
    doc.tuning = tuning;
    engine.tuning.set(doc.tuning);
    return true;
}

void ProjectController::commit(const juce::String& label, int focusTrack, int focusScene, const juce::String& coalesceKey, bool continuous, int undoTrack, int undoScene) {
    endAudition();   // AI-01: an edit is heard as the project now is
    for(int t=0;t<doc.trackCount();++t)engine.tracks[static_cast<std::size_t>(t)].freezeScene.store(doc.tracks[static_cast<std::size_t>(t)].settings.freezeScene);
    doc.synchronizeTrackRegistry();
    const auto previous = history.currentId();
    // UISCALE-07: what this edit changed, against the state the history stands on (read before record() replaces it).
    ChangeSet changed;
    if (const auto* before = history.current()) changed = project_changes::between(*before, doc);
    history.record(doc, label, focusTrack, focusScene, coalesceKey, continuous, undoTrack, undoScene);
    if (history.currentId() != previous || (engine.arrangementPreparing.load() && !warpWorkActive)) publishArrangement();
    historyChanged();
    publishChanges(changed);
}

void ProjectController::publishChanges(ChangeSet set) {
    // Listeners are views: they are told on the message thread, never from the audio callback or a worker.
    jassert(juce::MessageManager::getInstanceWithoutCreating() == nullptr
            || juce::MessageManager::getInstanceWithoutCreating()->isThisTheMessageThread());
    set |= takeMovedSelection();
    if (set.empty()) return;
    ++changeCount;
    changes.publish(set);
}

ChangeSet ProjectController::takeMovedSelection() {
    const ToldSelection now{doc.selectedTrack, doc.selectedScene, doc.channelRack.selectedPattern};
    ChangeSet moved;
    if (now.track != toldSelection.track || now.scene != toldSelection.scene) moved |= Change::selection;
    if (now.pattern != toldSelection.pattern) moved |= Change::rack;
    toldSelection = now;
    return moved;
}

void ProjectController::markAsNewBaseline() {
    runtimeDirty = false;
    history.reset(doc);
    savedId = history.currentId();
    historyChanged();
}

void ProjectController::setPluginRacks(const std::vector<PluginRackState>& racks, const PluginRackState& master) {
    setPluginRacks(racks, master, returnRacks());
}

void ProjectController::setPluginRacks(const std::vector<PluginRackState>& racks, const PluginRackState& master, const ReturnRacks& returns) {
    setPluginRacks(racks, master, returns, busRacks());
}

void ProjectController::setPluginRacks(const std::vector<PluginRackState>& racks, const PluginRackState& master, const ReturnRacks& returns, const BusRacks& buses) {
    if (racks.size() != doc.tracks.size()) return;
    for (std::size_t t=0;t<racks.size();++t) doc.tracks[t].plugins = racks[t];
    doc.masterPlugins = master; runtimeDirty = false;
    for (std::size_t r=0;r<returns.size();++r) if (doc.returns[r].used) doc.returns[r].plugins = returns[r];
    for (std::size_t b=0;b<buses.size();++b) if (doc.buses[b].used) doc.buses[b].plugins = buses[b];
    commit("Change plugins");
}

BusRacks ProjectController::busRacks() const {
    BusRacks racks;
    for (std::size_t b=0;b<racks.size();++b) if (doc.buses[b].used) racks[b] = doc.buses[b].plugins;
    return racks;
}

ReturnRacks ProjectController::returnRacks() const {
    ReturnRacks racks;
    for (std::size_t r=0;r<racks.size();++r) if (doc.returns[r].used) racks[r] = doc.returns[r].plugins;
    return racks;
}

bool ProjectController::undo() {
    if (take.active || songTake.active) return false; // the take would be written over the restored clip
    DocumentHistory::Step step;
    if (const auto* state = history.undo(step)) { restore(*state, step); return true; }
    return false;
}

bool ProjectController::redo() {
    if (take.active || songTake.active) return false;
    DocumentHistory::Step step;
    if (const auto* state = history.redo(step)) { restore(*state, step); return true; }
    return false;
}

bool ProjectController::jumpToHistory(std::uint64_t node) {
    if (take.active || songTake.active) return false;
    DocumentHistory::Step step;
    if (const auto* state = history.jumpTo(node, step)) { restore(*state, step); return true; }
    return false;
}

void ProjectController::newProject() {
    abandonRecording();
    engine.playing.store(false);
    engine.requestedRackClip.store(rack::RackPlayer::noLaunchRequest);
    engine.sceneRackClip.store(rack::RackPlayer::noLaunchRequest);
    for (auto& request : engine.requestedTrackRackClip) request.store(rack::RackPlayer::noLaunchRequest);
    for (auto& request : engine.sceneTrackRackClip) request.store(rack::RackPlayer::noLaunchRequest);
    engine.rackPerformMode.store(false);
    engine.resetRackPlayback.store(true);
    copiedCell = {};
    if (copiedContent && copiedContent->rackClip != 0) copiedContent.reset();
    if (beforeDocumentReplaced) beforeDocumentReplaced();
    releaseReplacedAudio();
    stopEverySlot();
    doc = ProjectDocument::createDefault();
    projectFile = juce::File{};
    pushDocumentToEngine();
    runtimeDirty = false;
    history.reset(doc);
    // The replaced project's audio, and the rack samples only it used (D14), freed once the engine lets go of them.
    awaitAudioRelease(setAsideRetainedAudio(forgetUnusedRackAudio()));
    savedId = history.currentId();
    discardRecovery();
    publishChanges(ChangeSet::everything());   // UISCALE-07: a whole project
    if (onDocumentReplaced) onDocumentReplaced();
    historyChanged();
    setVersionChanges({});
    status("New session", {});
}

void ProjectController::newProjectFromDefault() {
    if (busy || isRecording() || engine.recording.active()) return;
    if (hasDefaultTemplate()) openTemplate(defaultTemplateFile());
    else newProject();
}

void ProjectController::openTemplate(const juce::File& templateFile) {
    if (busy || isRecording() || engine.recording.active() || !templateFile.existsAsFile()) return;
    openingTemplate = true;
    openProject(templateFile, false);
}

// REQ-31: the project as it goes into a file: with the versions of the plugins running now. Only the copy has them;
// changing the open project's descriptions would load its plugins again.
SessionProjectData ProjectController::projectToWrite() const {
    auto project = toProjectData(doc);
    plugin_versions::record(project, installedPluginVersion);
    return project;
}

void ProjectController::setVersionChanges(std::vector<plugin_versions::Change> changes) {
    if (changes.empty() && versionChanges.empty()) return;
    versionChanges = std::move(changes);
    if (onPluginVersionChanges) onPluginVersionChanges();
}

void ProjectController::saveTemplate(const juce::File& target, bool asDefault, std::function<void(bool)> done) {
    if (busy || isRecording() || engine.recording.active() || target == juce::File{}) {
        if (done) done(false);
        return;
    }
    if (onBeforeSnapshot) onBeforeSnapshot();
    for (int t = 0; t < doc.trackCount(); ++t) trackSettingsEdited(t);
    for (int r = 0; r < maxReturns; ++r) returnSettingsEdited(r);
    for (int b = 0; b < maxBuses; ++b) busSettingsEdited(b);
    masterGainEdited();
    const auto project = projectToWrite();
    if (!project.valid()) {
        const auto reason = describeInvalidSession(doc);
        status("Could not save template: " + reason, reason);
        if (done) done(false);
        return;
    }
    const auto file = target.hasFileExtension("alienstudio") ? target : target.withFileExtension("alienstudio");
    setBusy(true);
    status(ui8("Saving template\xe2\x80\xa6"), {});
    std::weak_ptr<int> token = alive;
    std::function<juce::ThreadPoolJob::JobStatus()> job = [this, token, file, project, asDefault, done] {
        auto saved = std::make_shared<SessionProjectData>();
        juce::String error;
        bool success = file.getParentDirectory().createDirectory().wasOk();
        if (!success) error = "Could not create template folder.";
        else success = writeSessionProjectFile(file, project, false, *saved, error);
        juce::MessageManager::callAsync([this, token, file, asDefault, success, error, done] {
            if (token.lock() == nullptr) return;
            setBusy(false);
            if (!success) {
                status("Template save failed: " + error, error);
                if (done) done(false);
                return;
            }
            status(asDefault ? juce::String("Saved default template")
                             : "Saved template " + templateLabel(file),
                   file.getFullPathName());
            if (done) done(true);
        });
        return juce::ThreadPoolJob::jobHasFinished;
    };
    pool.addJob(std::move(job));
}

void ProjectController::saveAsDefaultTemplate(std::function<void(bool)> done) {
    saveTemplate(defaultTemplateFile(), true, std::move(done));
}

void ProjectController::chooseTemplateToSave(std::function<void(bool)> done) {
    if (busy || isRecording() || engine.recording.active()) {
        if (done) done(false);
        return;
    }
    const auto dir = templatesDirectory();
    dir.createDirectory();
    projectFileChooser = std::make_unique<juce::FileChooser>("Save Alien Studio project template",
        dir.getChildFile("New Template.alienstudio"), "*.alienstudio");
    std::weak_ptr<int> token = alive;
    projectFileChooser->launchAsync(juce::FileBrowserComponent::saveMode
        | juce::FileBrowserComponent::canSelectFiles | juce::FileBrowserComponent::warnAboutOverwriting,
        [this, token, done](const juce::FileChooser& chooser) {
            if (token.lock() == nullptr) return;
            if (chooser.getResult() != juce::File{}) saveTemplate(chooser.getResult(), false, done);
            else if (done) done(false);
        });
}

juce::File ProjectController::recoveryDirectory() {
    if (recoveryDirectoryOverride() != juce::File{}) return recoveryDirectoryOverride();
    return juce::File::getSpecialLocation(juce::File::userApplicationDataDirectory)
        .getChildFile("Alien Studio").getChildFile("Recovery");
}

juce::File ProjectController::recoveredOriginalFile() {
    const auto info = juce::JSON::parse(recoveryInfoFile().loadFileAsString());
    if (auto* object = info.getDynamicObject()) {
        const auto path = object->getProperty("projectFile").toString();
        if (path.isNotEmpty() && juce::File::isAbsolutePath(path)) return juce::File(path);
    }
    return {};
}

namespace {
bool samePath(const juce::String& a, const juce::String& b) {
    return juce::File::areFileNamesCaseSensitive() ? a == b : a.equalsIgnoreCase(b);
}

bool sameFile(const juce::File& a, const juce::File& b) {
    return samePath(a.getFullPathName(), b.getFullPathName());
}

bool isExcludedFromRecent(const juce::File& file) {
    if (file == juce::File{} || !file.hasFileExtension("alienstudio")) return true;
    if (!juce::File::isAbsolutePath(file.getFullPathName())) return true;
    if (sameFile(file, ProjectController::recoveryFile())) return true;
    if (sameFile(file, ProjectController::defaultTemplateFile())) return true;
    if (file.isAChildOf(ProjectController::templatesDirectory())) return true;
    return false;
}

bool writeRecentProjects(const std::vector<juce::File>& files) {
    const auto store = ProjectController::recentProjectsFile();
    if (!store.getParentDirectory().createDirectory().wasOk()) return false;
    auto root = std::make_unique<juce::DynamicObject>();
    root->setProperty("version", 1);
    juce::Array<juce::var> list;
    for (const auto& f : files) list.add(f.getFullPathName());
    root->setProperty("recent", list);
    juce::TemporaryFile temp(store);
    return temp.getFile().replaceWithText(juce::JSON::toString(juce::var(root.release())))
        && temp.overwriteTargetFileWithTemporary();
}
} // namespace

juce::File ProjectController::templatesDirectory() {
    if (recoveryDirectoryOverride() != juce::File{})
        return recoveryDirectoryOverride().getChildFile("Templates");
    return juce::File::getSpecialLocation(juce::File::userApplicationDataDirectory)
        .getChildFile("Alien Studio").getChildFile("Templates");
}

juce::File ProjectController::defaultTemplateFile() {
    if (recoveryDirectoryOverride() != juce::File{})
        return recoveryDirectoryOverride().getChildFile("DefaultTemplate.alienstudio");
    return juce::File::getSpecialLocation(juce::File::userApplicationDataDirectory)
        .getChildFile("Alien Studio").getChildFile("DefaultTemplate.alienstudio");
}

std::vector<juce::File> ProjectController::recentProjects() {
    const auto store = recentProjectsFile();
    if (!store.existsAsFile() || store.getSize() <= 0 || store.getSize() > 262144) return {};
    const auto parsed = juce::JSON::parse(store.loadFileAsString());
    const auto* root = parsed.getDynamicObject();
    if (root == nullptr || !root->getProperty("version").isInt() || static_cast<int>(root->getProperty("version")) != 1)
        return {};
    const auto entries = root->getProperty("recent");
    const auto* array = entries.getArray();
    if (array == nullptr) return {};
    std::vector<juce::File> out;
    for (const auto& entry : *array) {
        if (!entry.isString()) continue;
        const auto raw = entry.toString();
        if (raw.isEmpty() || !juce::File::isAbsolutePath(raw)) continue;
        const juce::File candidate(raw);
        if (isExcludedFromRecent(candidate)) continue;
        const bool duplicate = std::any_of(out.begin(), out.end(), [&](const juce::File& existing) {
            return sameFile(existing, candidate);
        });
        if (!duplicate) {
            out.push_back(candidate);
            if (static_cast<int>(out.size()) >= maxRecentProjects) break;
        }
    }
    return out;
}

bool ProjectController::recordRecentProject(const juce::File& project) {
    if (isExcludedFromRecent(project)) return false;
    auto list = recentProjects();
    std::erase_if(list, [&](const juce::File& f) { return sameFile(f, project); });
    list.insert(list.begin(), project);
    if (static_cast<int>(list.size()) > maxRecentProjects)
        list.resize(static_cast<std::size_t>(maxRecentProjects));
    return writeRecentProjects(list);
}

bool ProjectController::removeRecentProject(const juce::File& project) {
    auto list = recentProjects();
    const auto erased = std::erase_if(list, [&](const juce::File& f) { return sameFile(f, project); });
    if (erased == 0) return true;
    return writeRecentProjects(list);
}

bool ProjectController::clearRecentProjects() {
    const auto store = recentProjectsFile();
    if (!store.exists()) return true;
    return store.deleteFile() && !store.exists();
}

juce::String ProjectController::recentProjectLabel(const juce::File& project, const std::vector<juce::File>& all) {
    const auto stem = project.getFileNameWithoutExtension();
    std::vector<juce::File> colliding;
    for (const auto& other : all) {
        if (sameFile(other, project)) continue;
        if (samePath(other.getFileNameWithoutExtension(), stem)) colliding.push_back(other);
    }
    if (colliding.empty()) return stem;
    const auto parentName = project.getParentDirectory().getFileName();
    const bool parentNameUnique = parentName.isNotEmpty()
        && std::none_of(colliding.begin(), colliding.end(), [&](const juce::File& other) {
            return samePath(other.getParentDirectory().getFileName(), parentName);
        });
    if (parentNameUnique) return stem + " (" + parentName + ")";
    return stem + " (" + project.getParentDirectory().getFullPathName() + ")";
}

std::vector<juce::File> ProjectController::projectTemplates() {
    const auto dir = templatesDirectory();
    if (!dir.isDirectory()) return {};
    std::vector<juce::File> found;
    for (const auto& entry : juce::RangedDirectoryIterator(dir, false, "*.alienstudio", juce::File::findFiles))
        found.push_back(entry.getFile());
    std::sort(found.begin(), found.end(), [](const juce::File& a, const juce::File& b) {
        const int cmp = a.getFileNameWithoutExtension().compareIgnoreCase(b.getFileNameWithoutExtension());
        return cmp != 0 ? cmp < 0 : a.getFullPathName().compareIgnoreCase(b.getFullPathName()) < 0;
    });
    if (static_cast<int>(found.size()) > maxListedTemplates)
        found.resize(static_cast<std::size_t>(maxListedTemplates));
    return found;
}

juce::String ProjectController::sanitizeTemplateName(const juce::String& name) {
    juce::String filtered;
    const juce::String forbidden("<>:\"/\\|?*");
    const auto trimmed = name.trim();
    for (auto p = trimmed.getCharPointer(); !p.isEmpty();) {
        const auto ch = p.getAndAdvance();
        if (ch < 32 || ch == 127 || forbidden.containsChar(ch)) continue;
        filtered << juce::String::charToString(ch);
    }
    filtered = filtered.trimCharactersAtStart(". \t\r\n").trimCharactersAtEnd(". \t\r\n");
    if (filtered.length() > 80)
        filtered = filtered.substring(0, 80).trimCharactersAtEnd(". \t\r\n");
    if (filtered.isEmpty()) return {};
    const auto baseUpper = filtered.upToFirstOccurrenceOf(".", false, false).trimCharactersAtEnd(" \t").toUpperCase();
    static constexpr const char* reserved[] = {
        "CON", "PRN", "AUX", "NUL",
        "COM1", "COM2", "COM3", "COM4", "COM5", "COM6", "COM7", "COM8", "COM9",
        "LPT1", "LPT2", "LPT3", "LPT4", "LPT5", "LPT6", "LPT7", "LPT8", "LPT9"
    };
    for (const auto* r : reserved) {
        if (baseUpper == r) return {};
    }
    return filtered;
}

juce::File ProjectController::templateFileForName(const juce::String& name) {
    const auto clean = sanitizeTemplateName(name);
    if (clean.isEmpty()) return {};
    return templatesDirectory().getChildFile(clean + ".alienstudio");
}

bool ProjectController::clearDefaultTemplate() {
    const auto file = defaultTemplateFile();
    if (!file.exists()) return true;
    return file.deleteFile() && !file.exists();
}

bool ProjectController::keepsVersionHistory() {
    const auto settings = juce::JSON::parse(versionSettingsFile().loadFileAsString());
    return settings.getDynamicObject() != nullptr && static_cast<bool>(settings.getProperty("keepVersions", false));
}

bool ProjectController::setKeepVersionHistory(bool keep) {
    auto settings = std::make_unique<juce::DynamicObject>();
    settings->setProperty("keepVersions", keep);
    const auto file = versionSettingsFile();
    return file.getParentDirectory().createDirectory().wasOk()
        && file.replaceWithText(juce::JSON::toString(juce::var(settings.release())));
}

juce::File ProjectController::versionDirectory(const juce::File& project) {
    return project.getParentDirectory().getChildFile(project.getFileNameWithoutExtension() + " versions");
}

namespace {
// A kept version is named "<Name> yyyy-mm-dd hh-mm-ss[ (n)].alienstudio"; its order is the time, then n.
std::optional<std::pair<juce::String, int>> versionKey(const juce::File& project, const juce::File& version) {
    const auto prefix = project.getFileNameWithoutExtension() + " ";
    const auto name = version.getFileNameWithoutExtension();
    if (!version.hasFileExtension("alienstudio") || !name.startsWith(prefix)) return std::nullopt;
    const auto rest = name.substring(prefix.length());
    const auto stamp = rest.substring(0, 19);
    if (stamp.length() != 19 || !stamp.containsOnly("0123456789- ")) return std::nullopt;
    const auto suffix = rest.substring(19);
    if (suffix.isEmpty()) return std::make_pair(stamp, 1);
    if (!suffix.startsWith(" (") || !suffix.endsWith(")")) return std::nullopt;
    const auto count = suffix.substring(2, suffix.length() - 1);
    if (count.isEmpty() || !count.containsOnly("0123456789") || count.length() > 4) return std::nullopt;
    return std::make_pair(stamp, count.getIntValue());
}
}

std::vector<juce::File> ProjectController::projectVersions(const juce::File& project) {
    std::vector<std::pair<std::pair<juce::String, int>, juce::File>> found;
    if (project == juce::File{}) return {};
    for (const auto& entry : juce::RangedDirectoryIterator(versionDirectory(project), false, "*.alienstudio", juce::File::findFiles))
        if (const auto key = versionKey(project, entry.getFile())) found.emplace_back(*key, entry.getFile());
    std::sort(found.begin(), found.end(), [](const auto& a, const auto& b) {
        return a.first.first != b.first.first ? a.first.first > b.first.first : a.first.second > b.first.second;
    });
    std::vector<juce::File> versions;
    for (auto& [key, file] : found) versions.push_back(file);
    return versions;
}

juce::String ProjectController::versionLabel(const juce::File& version) {
    const auto name = version.getFileNameWithoutExtension();
    const int at = name.length() - 19 - (name.endsWithChar(')') ? name.length() - name.lastIndexOf(" (") : 0);
    if (at < 0) return name;
    const auto stamp = name.substring(at, at + 19);
    auto label = stamp.substring(0, 11) + stamp.substring(11).replaceCharacter('-', ':');
    if (name.endsWithChar(')')) label << name.substring(at + 19);
    return label;
}

bool ProjectController::keepProjectVersion(const juce::File& project, const SessionProjectData& data, juce::String& error) {
    const auto folder = versionDirectory(project);
    if (!folder.createDirectory().wasOk()) { error = "could not create " + folder.getFileName(); return false; }
    const auto previous = projectVersions(project);
    auto stamp = juce::Time::getCurrentTime().formatted("%Y-%m-%d %H-%M-%S");
    // Within one second the newest so far has the highest number; pruning frees lower ones, which must not be reused.
    // When the clock was put back (summer time, another time zone) this one follows the newest too, or it would be the first to go.
    int n = 1;
    if (!previous.empty())
        if (const auto key = versionKey(project, previous.front()); key && key->first >= stamp) { stamp = key->first; n = key->second + 1; }
    stamp = project.getFileNameWithoutExtension() + " " + stamp;
    const auto named = [&] { return folder.getChildFile(n == 1 ? stamp + ".alienstudio" : stamp + " (" + juce::String(n) + ").alienstudio"); };
    auto version = named();
    while (version.exists() && n < 10000) { ++n; version = named(); }
    if (version.exists()) { error = "too many versions in one second"; return false; }
    SessionProjectData written;
    if (!writeSessionProjectFile(version, data, false, written, error)) { version.deleteFile(); return false; }
    // Saving again without a change keeps no second copy.
    if (!previous.empty() && previous.front().loadFileAsString() == version.loadFileAsString()) version.deleteFile();
    const auto kept = projectVersions(project);
    for (std::size_t i = maxProjectVersions; i < kept.size(); ++i) kept[i].deleteFile();
    return true;
}

namespace {
// Backup.json: {"folder": where, "waiting": the projects whose last save is not backed up yet}.
struct BackupSettings { juce::String folder; juce::StringArray waiting; };
BackupSettings readBackupSettings() {
    const auto json = juce::JSON::parse(ProjectController::backupSettingsFile().loadFileAsString());
    BackupSettings s;
    if (json.getDynamicObject() == nullptr) return s;
    s.folder = json["folder"].toString();
    if (const auto* list = json["waiting"].getArray()) for (const auto& path : *list) if (juce::File::isAbsolutePath(path.toString())) s.waiting.addIfNotAlreadyThere(path.toString());
    return s;
}
bool writeBackupSettings(const BackupSettings& s) {
    auto json = std::make_unique<juce::DynamicObject>();
    json->setProperty("folder", s.folder);
    juce::Array<juce::var> waiting; for (const auto& path : s.waiting) waiting.add(path);
    json->setProperty("waiting", waiting);
    const auto file = ProjectController::backupSettingsFile();
    return file.getParentDirectory().createDirectory().wasOk() && file.replaceWithText(juce::JSON::toString(juce::var(json.release())));
}
void rememberBackup(const juce::File& project, bool waiting) {
    auto s = readBackupSettings();
    if (s.waiting.contains(project.getFullPathName()) == waiting) return;
    if (waiting) s.waiting.add(project.getFullPathName()); else s.waiting.removeString(project.getFullPathName());
    writeBackupSettings(s);
}
}

juce::File ProjectController::backupFolder() {
    const auto path = readBackupSettings().folder;
    return juce::File::isAbsolutePath(path) ? juce::File(path) : juce::File{};
}

bool ProjectController::setBackupFolder(const juce::File& folder) {
    if (folder == juce::File{}) return writeBackupSettings({});   // off: nothing waits either
    if (!folder.isDirectory()) return false;
    auto s = readBackupSettings();
    s.folder = folder.getFullPathName();
    return writeBackupSettings(s);
}

void ProjectController::backUpSaved() {
    if (projectFile.existsAsFile() && backupFolder() != juce::File{}) queueBackup(projectFile, BackupSays::alone);
}

void ProjectController::backUpNow() {
    if (busy || backupFolder() == juce::File{}) return;
    if (projectFile == juce::File{} || isDirty() || !projectFile.existsAsFile()) save();   // which backs it up
    else backUpSaved();
}

void ProjectController::resumeBackups() {
    if (backupFolder() == juce::File{}) return;
    for (const auto& path : readBackupSettings().waiting) {
        if (juce::File(path).existsAsFile()) queueBackup(juce::File(path), BackupSays::onlyProblems);
        else if (juce::File(path).getParentDirectory().isDirectory()) rememberBackup(juce::File(path), false);   // deleted since
    }
}

void ProjectController::queueBackup(const juce::File& project, BackupSays says) {
    rememberBackup(project, true);
    const auto same = std::find_if(backupQueue.begin(), backupQueue.end(), [&](const WaitingBackup& w) { return w.project == project; });
    if (same != backupQueue.end()) same->says = says;   // it reads the file when its turn comes, so once is enough
    else backupQueue.push_back({project, says});
    startNextBackup();
}

void ProjectController::startNextBackup() {
    if (backingUp != juce::File{} || backupQueue.empty()) return;
    const auto folder = backupFolder();
    if (folder == juce::File{}) { backupQueue.clear(); return; }
    backingUp = backupQueue.front().project;
    backupSays = backupQueue.front().says;
    backupQueue.erase(backupQueue.begin());
    std::weak_ptr<int> token = alive;
    std::function<juce::ThreadPoolJob::JobStatus()> job = [this, token, folder, project = backingUp] {
        const auto result = project_backup::run(folder, project, [this] { return backupCancelled.load(); });
        juce::MessageManager::callAsync([this, token, project, result] {
            if (token.lock() != nullptr) finishBackup(project, result);
        });
        return juce::ThreadPoolJob::jobHasFinished;
    };
    backupPool.addJob(std::move(job));
}

void ProjectController::finishBackup(const juce::File& project, const project_backup::Result& result) {
    const auto name = project.getFileName();
    backingUp = juce::File{};
    const bool saved = backupSays == BackupSays::afterSave, quiet = backupSays == BackupSays::onlyProblems;
    const bool savedAgain = std::any_of(backupQueue.begin(), backupQueue.end(), [&](const WaitingBackup& w) { return w.project == project; });
    if (result.error.isEmpty() && !result.cancelled && !savedAgain) rememberBackup(project, false);
    if (result.error.isNotEmpty())
        status((saved ? "Saved " + name + ", but it could not be backed up" : name + " could not be backed up") + juce::String(". The next save tries again."), result.error);
    else if (!result.missing.isEmpty())
        status((saved ? "Saved and backed up " : "Backed up ") + name + ", but " + juce::String(result.missing.size()) + (result.missing.size() == 1 ? " sound" : " sounds") + " could not be read",
               "Not in the backup:\n" + result.missing.joinIntoString("\n"));
    else if (result.inside) { if (!saved && !quiet) status(name + " is in the backup folder itself, so it is not copied", project.getFullPathName()); }
    else if (!result.cancelled && !quiet) status((saved ? "Saved and backed up " : "Backed up ") + name, result.file.getFullPathName());
    startNextBackup();
}

void ProjectController::openVersion(const juce::File& version) {
    if (busy || projectFile == juce::File{} || !version.existsAsFile()) return;
    openingVersionOf = projectFile;
    openProject(version, false);
}

void ProjectController::publishSharedSnapshot(const juce::File& folder) {
    if (!canEditMidiClips()) return;
    if (onBeforeSnapshot) onBeforeSnapshot();
    const auto snapshot = std::make_shared<SessionProjectData>(projectToWrite());
    const auto name = projectFile.getFileNameWithoutExtension();
    setBusy(true);
    status("Publishing shared snapshot...", folder.getFullPathName());
    std::weak_ptr<int> token = alive;
    std::function<juce::ThreadPoolJob::JobStatus()> job = [this, token, folder, name, snapshot] {
        juce::String error;
        const auto published = project_sharing::publish(folder, name, *snapshot, error);
        juce::MessageManager::callAsync([this, token, published, error] {
            if (token.lock() == nullptr) return;
            setBusy(false);
            if (published == juce::File{}) status("Could not publish shared snapshot", error);
            else status("Snapshot ready in the shared folder", published.getFullPathName());
        });
        return juce::ThreadPoolJob::jobHasFinished;
    };
    pool.addJob(std::move(job));
}

void ProjectController::openSharedSnapshot(const juce::File& file) {
    if (!canEditMidiClips()) return;
    beginProjectOpen(file, false, true);
}

void ProjectController::deleteRecoveryFiles() {
    recoveryFile().deleteFile();
    recoveryInfoFile().deleteFile();
}

void ProjectController::discardRecovery() {
    recoveryGeneration.fetch_add(1);
    std::lock_guard<std::mutex> lock(recoveryMutex);
    deleteRecoveryFiles();
    autosaving = false;
    autosavedId = 0;
}

void ProjectController::autosaveIfNeeded() {
    if (busy || autosaving || !isDirty()) return;
    if (onBeforeAutosaveSnapshot) onBeforeAutosaveSnapshot();
    else if (onBeforeSnapshot) onBeforeSnapshot();
    if (history.currentId() == autosavedId) return;
    for (int t = 0; t < doc.trackCount(); ++t) trackSettingsEdited(t);
    for (int r = 0; r < maxReturns; ++r) returnSettingsEdited(r);
    for (int b = 0; b < maxBuses; ++b) busSettingsEdited(b);
    masterGainEdited();
    auto project = projectToWrite();

    if (!project.valid()) {
        // Say so once; a silent failure would leave the user believing they are protected.
        if (!autosaveWarned) {
            autosaveWarned = true;
            const auto reason = describeInvalidSession(doc);
            status("Autosave skipped: " + reason, reason);
        }
        return;
    }
    autosaveWarned = false;
    autosaving = true;
    const auto id = history.currentId();
    const auto original = projectFile.getFullPathName();
    const auto generation = recoveryGeneration.load();
    std::weak_ptr<int> token = alive;
    std::function<juce::ThreadPoolJob::JobStatus()> job = [this, token, project, id, original, generation] {
        std::lock_guard<std::mutex> lock(recoveryMutex);
        if (generation != recoveryGeneration.load()) return juce::ThreadPoolJob::jobHasFinished;
        bool ok = recoveryDirectory().createDirectory().wasOk();
        SessionProjectData written;
        juce::String error;
        ok = ok && writeSessionProjectFile(recoveryFile(), project, false, written, error);
        if (ok) {
            auto info = juce::var(new juce::DynamicObject());
            info.getDynamicObject()->setProperty("projectFile", original);
            info.getDynamicObject()->setProperty("savedAt", juce::Time::getCurrentTime().toISO8601(true));
            ok = recoveryInfoFile().replaceWithText(juce::JSON::toString(info));
        }
        juce::MessageManager::callAsync([this, token, id, ok, generation] {
            if (token.lock() == nullptr || generation != recoveryGeneration.load()) return;
            autosaving = false;
            if (ok) autosavedId = id;
        });
        return juce::ThreadPoolJob::jobHasFinished;
    };
    pool.addJob(std::move(job));
}

void ProjectController::recoverSession() {
    recoveringFrom = recoveredOriginalFile();
    openProject(recoveryFile(), true);
}

bool ProjectController::audition(const ProjectDocument& proposed) {
    if (busy || warpWorkActive || isRecording() || engine.recording.phase.load() != RecordControls::idle) return false;
    for (const auto* d : {&std::as_const(doc), &proposed})
        for (const auto& region : d->timeline.regions)
            if (region.needsWarpCache()) return false;
    if (proposed.trackCount() > doc.trackCount() && !prepareEngineTracks(proposed.trackCount(), "Could not audition")) return false;
    auto project = std::move(doc);
    doc = proposed;
    published.known = false;
    pushDocumentToEngine();
    doc = std::move(project);
    auditionActive = true;
    return true;
}

void ProjectController::endAudition() {
    if (!auditionActive) return;
    published.known = false;
    pushDocumentToEngine();
}

void ProjectController::pushDocumentToEngine() {
    auditionActive = false;
    doc.synchronizeTrackRegistry();
    engine.bpm.store(doc.bpm);
    engine.launchQuantizationSteps.store(doc.launchQuantizationSteps);
    engine.preset.store(doc.livePreset);
    if (doc.liveUsesCustom) engine.liveCustomPatch.publish(doc.liveCustomPatch);
    else engine.liveCustomPatch.clear();
    engine.liveSound.set(doc.liveDrum, doc.liveStrings);
    engine.tuning.set(doc.tuning);   // MIDI-09
    for (std::size_t i = 0; i < doc.steps.on.size(); ++i) {
        engine.steps[i].store(doc.steps.on[i]);
        engine.stepPitches[i].store(doc.steps.pitch[i]);
        engine.stepVelocities[i].store(doc.steps.velocity[i]);
    }
    for (std::size_t t = 0; t < engine.tracks.size(); ++t)
        engine.tracks[t].set(t < doc.tracks.size() ? doc.tracks[t].settings : TrackSettings{});
    engine.crossfadePosition.store(doc.crossfadePosition, std::memory_order_relaxed);
    engine.setActiveTracks(doc.trackCount());
    engine.projectKey.store(ToneEngine::chordKeyValue(doc.musicalScale));   // REQ-33
    for (std::size_t t = 0; t < engine.tracks.size(); ++t) {   // PARITY-09: each track's MIDI FX chain (none for a slot not in use)
        if (t < doc.tracks.size()) engine.midiFxChains[t].publish(doc.tracks[t].settings.midiFx);
        else if (engine.midiFxChains.reserved(t)) engine.midiFxChains[t].publish(midifx::ChainSettings{});
        if (t < doc.tracks.size()) engine.trackGrooves[t].publish(doc.tracks[t].settings.grooveRef());   // MIDI-05
        else if (engine.trackGrooves.reserved(t)) engine.trackGrooves[t].publish(ClipGroove{});
    }
    engine.masterControls.gain.store(doc.masterGain);
    for (std::size_t r = 0; r < engine.returns.size(); ++r) {
        engine.returns[r].set(doc.returns[r].settings);
        engine.returns[r].active.store(doc.returns[r].used);
    }
    for (std::size_t b = 0; b < engine.buses.size(); ++b) {
        engine.buses[b].set(doc.buses[b].settings);
        engine.buses[b].active.store(doc.buses[b].used);
        engine.plugins->setBusOutput(static_cast<int>(b), doc.buses[b].used ? doc.buses[b].settings.output : -1);
    }
    for (std::size_t v = 0; v < engine.vcas.size(); ++v) engine.vcas[v].set(doc.vcas[v]);
    engine.recording.apply(doc.recording);

    for (std::size_t t = 0; t < engine.tracks.size(); ++t)
        for (int pad = 0; pad < drumPadCount && (t < doc.tracks.size() || engine.drumKits.reserved(t)); ++pad)   // a slot never used has no kit
        {
            const SessionAudioClip* sample = t < doc.tracks.size() ? doc.tracks[t].drumAssets[pad].get() : nullptr;
            auto sound = t < doc.tracks.size() ? doc.tracks[t].drumPads[pad] : DrumPadSettings::initial(pad);
            if (sample != nullptr && drum_stretch::processed(sound))
                if (const auto copy = stretchedPad(doc.tracks[t].drumAssets[pad], sound)) { sample = copy.get(); sound = drum_stretch::playback(sound); }
            engine.drumKits[t].samples[pad].store(sample);
            engine.drumKits[t].pads[pad].store(sound);
        }
    pushRackToEngine();
    publishArrangement();
}

bool ProjectController::applySessionPlaylistCommand(const session_playlist::Edit& edit) {
    if (busy || isRecording()) return false;
    auto next = doc;
    if (session_playlist::apply(next, edit).isNotEmpty()) return false;
    if (sameContent(next, doc)) return true;
    // A switch or a new playlist changes what the track's column launches: stop what it plays first.
    if (edit.kind == session_playlist::Kind::create || edit.kind == session_playlist::Kind::switchTo) stopEverySlot();
    doc = std::move(next);
    pushDocumentToEngine();
    return true;
}

bool ProjectController::applyTrackStructureCommand(const track_structure::Edit& edit) {
    if (busy) return false;
    {
        object_ids::PreviewScope identities;
        auto candidate = doc;
        if (track_structure::apply(candidate,edit).isNotEmpty()) return false;
        if (sameContent(candidate,doc)) return true;
    }
    using Kind = track_structure::Kind;
    const bool structural = edit.kind == Kind::create || edit.kind == Kind::remove || edit.kind == Kind::move;
    if (edit.kind == Kind::create && !prepareEngineTracks(doc.trackCount()+1,"Could not add a track")) return false;
    if (structural && beforeStructureEdit) beforeStructureEdit();
    auto next = doc; // retain freshly captured plugin state
    if (track_structure::apply(next,edit).isNotEmpty()) return false;
    if (edit.kind == Kind::remove || edit.kind == Kind::move) {
        stopEverySlot();
        int route = engine.liveDrumTrack.load();
        if (edit.kind == Kind::remove) {
            if (route == edit.track) route=-1; else if (route > edit.track) --route;
        } else if (route == edit.track) route=edit.to;
        else if (edit.track < edit.to && route > edit.track && route <= edit.to) --route;
        else if (edit.to < edit.track && route >= edit.to && route < edit.track) ++route;
        engine.liveDrumTrack.store(route);
    }
    doc = std::move(next);
    if (edit.kind == Kind::create) publishStop(static_cast<std::size_t>(doc.trackCount()-1));
    if (structural) pushDocumentToEngine();
    return true;
}

bool ProjectController::addTrack() { return applyTrackStructureCommand({track_structure::Kind::create}); }
bool ProjectController::deleteTrack(int track) { return applyTrackStructureCommand({track_structure::Kind::remove,track}); }
bool ProjectController::moveTrack(int track, int delta) {
    if (track < 0 || track >= doc.trackCount() || delta < -track || delta >= doc.trackCount()-track) return false;
    return applyTrackStructureCommand({track_structure::Kind::move,track,track+delta});
}
bool ProjectController::renameTrack(int track, const juce::String& name) {
    return applyTrackStructureCommand({track_structure::Kind::rename,track,-1,name});
}
bool ProjectController::setTrackColour(int track, int colour) {
    return applyTrackStructureCommand({track_structure::Kind::colour,track,-1,{},colour});
}

bool ProjectController::applySceneCommand(const scene_edit::Edit& edit) {
    if (busy) return false;
    {
        object_ids::PreviewScope identities;
        auto candidate = doc;
        if (scene_edit::apply(candidate, edit).isNotEmpty()) return false;
        if (sameContent(candidate, doc)) return true;
    }
    const bool structural = edit.kind != scene_edit::Kind::rename && edit.kind != scene_edit::Kind::follow && edit.kind != scene_edit::Kind::trigger;
    const bool renumbers = edit.kind == scene_edit::Kind::move || edit.kind == scene_edit::Kind::remove
        || (edit.kind == scene_edit::Kind::duplicate && edit.scene + 1 < doc.sceneCount());
    if (structural && beforeStructureEdit) beforeStructureEdit();
    // The host may have captured dirty plugin state. Reduce from that refreshed
    // document, and allocate real identities only for the accepted edit.
    auto next = doc;
    if (scene_edit::apply(next, edit).isNotEmpty()) return false;
    const bool rackChanged = next.channelRack != doc.channelRack;
    if (renumbers) stopEverySlot();
    doc = std::move(next);
    if (rackChanged) pushRackToEngine();
    return true;
}

bool ProjectController::addScene() {
    return applySceneCommand({scene_edit::Kind::create});
}

bool ProjectController::duplicateScene(int scene) {
    return applySceneCommand({scene_edit::Kind::duplicate, scene});
}

bool ProjectController::deleteScene(int scene) {
    return applySceneCommand({scene_edit::Kind::remove, scene});
}

bool ProjectController::moveScene(int scene, int delta) {
    // Validate before adding so malformed direct calls cannot overflow.
    if (scene < 0 || scene >= doc.sceneCount() || delta < -scene || delta >= doc.sceneCount() - scene) return false;
    return applySceneCommand({scene_edit::Kind::move, scene, scene + delta});
}

bool ProjectController::renameScene(int scene, const juce::String& name) {
    return applySceneCommand({scene_edit::Kind::rename, scene, -1, name});
}

bool ProjectController::setMasterVolume(double gain) {
    if(busy || !std::isfinite(gain) || gain<0 || gain>maxMasterGain)return false;
    doc.masterGain=static_cast<float>(gain);
    engine.masterControls.gain.store(doc.masterGain);
    return true; // CommandEngine owns the history entry
}

void ProjectController::returnSettingsEdited(int r) {
    if (r < 0 || r >= maxReturns || !doc.returns[static_cast<std::size_t>(r)].used) return;
    const auto next = engine.returns[static_cast<std::size_t>(r)].snapshot();
    if (next.valid()) doc.returns[static_cast<std::size_t>(r)].settings = next;
}

void ProjectController::busSettingsEdited(int b) {
    if (b < 0 || b >= maxBuses || !doc.buses[static_cast<std::size_t>(b)].used) return;
    auto next = engine.buses[static_cast<std::size_t>(b)].snapshot();
    next.output = doc.buses[static_cast<std::size_t>(b)].settings.output;   // the controls do not carry the destination
    if (next.valid()) doc.buses[static_cast<std::size_t>(b)].settings = next;
}

int ProjectController::addBus(const juce::String& name) {
    const int b = bus_edit::firstFreeSlot(doc);
    if (busy || bus_edit::apply(doc, {bus_edit::Kind::create, -1, name}).isNotEmpty()) return -1;
    pushDocumentToEngine();
    return b;
}

bool ProjectController::renameBus(int b, const juce::String& name) {
    return !busy && bus_edit::apply(doc, {bus_edit::Kind::rename, b, name}).isEmpty();
}

bool ProjectController::deleteBus(int b) {
    if (busy || !bus_edit::slotInUse(doc, b)) return false;
    for (int t = 0; t < doc.trackCount(); ++t) trackSettingsEdited(t);
    if (bus_edit::apply(doc, {bus_edit::Kind::remove, b}).isNotEmpty()) return false;
    pushDocumentToEngine();
    return true;
}

bool ProjectController::setBusVolume(int b, double gain) {
    if (busy || !bus_edit::slotInUse(doc, b) || !std::isfinite(gain) || gain < 0 || gain > 2) return false;
    const auto value = static_cast<float>(gain); const auto slot = static_cast<std::size_t>(b);
    doc.buses[slot].settings.gain = value;
    engine.buses[slot].gain.store(value);
    return true;
}

bool ProjectController::setBusPan(int b, double pan) {
    if (busy || !bus_edit::slotInUse(doc, b) || !std::isfinite(pan) || pan < -1 || pan > 1) return false;
    const auto value = static_cast<float>(pan); const auto slot = static_cast<std::size_t>(b);
    doc.buses[slot].settings.pan = value;
    engine.buses[slot].pan.store(value);
    return true;
}

bool ProjectController::setBusMute(int b, bool muted) {
    if (busy || !bus_edit::slotInUse(doc, b)) return false;
    doc.buses[static_cast<std::size_t>(b)].settings.mute = muted;
    engine.buses[static_cast<std::size_t>(b)].mute.store(muted);
    return true;
}

bool ProjectController::setVca(int vca, double gain, bool muted) {
    if (busy || vca < 0 || vca >= maxVcas || !std::isfinite(gain) || gain < 0 || gain > 2) return false;
    const auto slot = static_cast<std::size_t>(vca);
    doc.vcas[slot] = {static_cast<float>(gain), muted};
    engine.vcas[slot].set(doc.vcas[slot]);
    return true;
}

bool ProjectController::setMemberVca(bool bus, int index, int vca) {
    if (busy || vca < -1 || vca >= maxVcas) return false;
    if (bus) {
        if (!bus_edit::slotInUse(doc, index)) return false;
        doc.buses[static_cast<std::size_t>(index)].settings.vca = vca;
        engine.buses[static_cast<std::size_t>(index)].vca.store(vca, std::memory_order_relaxed);
    } else {
        if (index < 0 || index >= doc.trackCount()) return false;
        doc.tracks[static_cast<std::size_t>(index)].settings.vca = vca;
        engine.tracks[static_cast<std::size_t>(index)].vca.store(vca, std::memory_order_relaxed);
    }
    return true;
}

bool ProjectController::setBusSolo(int b, bool soloed) {
    if (busy || !bus_edit::slotInUse(doc, b)) return false;
    doc.buses[static_cast<std::size_t>(b)].settings.solo = soloed;
    engine.buses[static_cast<std::size_t>(b)].solo.store(soloed);
    return true;
}

bool ProjectController::setBusOutput(int b, int output) {
    if (busy || bus_edit::apply(doc, {bus_edit::Kind::output, b, {}, output}).isNotEmpty()) return false;
    engine.plugins->setBusOutput(b, output);
    return true;
}

bool ProjectController::setReturnVolume(int r, double gain) {
    if (busy || !return_edit::slotInUse(doc, r) || !std::isfinite(gain) || gain < 0 || gain > 2) return false;
    const auto value = static_cast<float>(gain); const auto slot = static_cast<std::size_t>(r);
    doc.returns[slot].settings.gain = value;
    engine.returns[slot].gain.store(value);
    return true;
}

bool ProjectController::setReturnPan(int r, double pan) {
    if (busy || !return_edit::slotInUse(doc, r) || !std::isfinite(pan) || pan < -1 || pan > 1) return false;
    const auto value = static_cast<float>(pan); const auto slot = static_cast<std::size_t>(r);
    doc.returns[slot].settings.pan = value;
    engine.returns[slot].pan.store(value);
    return true;
}

bool ProjectController::setReturnMute(int r, bool muted) {
    if (busy || !return_edit::slotInUse(doc, r)) return false;
    doc.returns[static_cast<std::size_t>(r)].settings.mute = muted;
    engine.returns[static_cast<std::size_t>(r)].mute.store(muted);
    return true;
}

int ProjectController::addReturn(const juce::String& name) {
    const int r = return_edit::firstFreeSlot(doc);
    if (busy || return_edit::apply(doc, {return_edit::Kind::create, -1, name}).isNotEmpty()) return -1;
    pushDocumentToEngine();
    return r;
}

bool ProjectController::renameReturn(int r, const juce::String& name) {
    if (busy || !return_edit::slotInUse(doc, r) || doc.returns[static_cast<std::size_t>(r)].name == return_edit::storedName(name)) return false;
    return return_edit::apply(doc, {return_edit::Kind::rename, r, name}).isEmpty();
}

bool ProjectController::deleteReturn(int r) {
    if (busy || !return_edit::slotInUse(doc, r)) return false;
    for (int t = 0; t < doc.trackCount(); ++t) trackSettingsEdited(t);
    if (return_edit::apply(doc, {return_edit::Kind::remove, r}).isNotEmpty()) return false;
    pushDocumentToEngine();
    return true;
}

bool ProjectController::setTrackOutput(int track, int output) {
    if (busy || track < 0 || track >= doc.trackCount() || track >= static_cast<int>(engine.tracks.size())
        || (output < -1 && !isHardwareTrackOutput(output)) || output >= maxBuses
        || (output >= 0 && !doc.buses[static_cast<std::size_t>(output)].used)) return false;
    auto& settings = doc.tracks[static_cast<std::size_t>(track)].settings;
    if (settings.output == output) return false;
    settings.output = output;
    engine.tracks[static_cast<std::size_t>(track)].output.store(output);
    return true;
}

bool ProjectController::setTrackMidiOutput(int track, MidiOutputTarget target) {
    if (busy || track < 0 || track >= doc.trackCount() || track >= static_cast<int>(engine.tracks.size())) return false;
    if (target.deviceIdentifier.isEmpty()) target = MidiOutputTarget{{}, {}, target.channel};   // off, but keep the chosen channel (matches the command preview)
    if (!target.deviceIdentifier.isEmpty() && !target.valid()) return false;
    auto& settings = doc.tracks[static_cast<std::size_t>(track)].settings;
    if (settings.midiOut == target) return false;
    settings.midiOut = std::move(target);
    engine.tracks[static_cast<std::size_t>(track)].setMidiOutput(settings.midiOut);
    return true;
}

bool ProjectController::setTrackMidiFx(int track, const midifx::ChainSettings& chain) {
    if (busy || track < 0 || track >= doc.trackCount() || track >= static_cast<int>(engine.tracks.size()) || !chain.valid()) return false;
    auto& settings = doc.tracks[static_cast<std::size_t>(track)].settings;
    if (settings.midiFx == chain) return false;
    settings.midiFx = chain;
    engine.midiFxChains[static_cast<std::size_t>(track)].publish(chain);
    const auto lanes = doc.timeline.midiFxLanes.size();
    automation_edit::pruneMidiFxLanes(doc, track);   // lanes of an effect that is gone go with it
    if (doc.timeline.midiFxLanes.size() != lanes) publishArrangement();
    return true;
}

bool ProjectController::setTrackArticulations(int track, const std::vector<Articulation>& list) {
    if (busy || track < 0 || track >= doc.trackCount() || !articulations::valid(list)) return false;
    doc.tracks[static_cast<std::size_t>(track)].articulations = list;
    return true;
}

bool ProjectController::setTrackNotes(int track, const juce::String& text) {
    if (busy || track < 0 || track >= doc.trackCount() || text.length() > timeline::maxNoteCharacters) return false;
    doc.tracks[static_cast<std::size_t>(track)].notes = text;
    return true;
}

bool ProjectController::setTrackMidiOutputOptions(int track, bool clock, bool programChange, double offsetMs, bool timecode) {
    if (busy || track < 0 || track >= doc.trackCount() || track >= static_cast<int>(engine.tracks.size())
        || !std::isfinite(offsetMs) || offsetMs < -5000.0 || offsetMs > 5000.0) return false;
    auto& target = doc.tracks[static_cast<std::size_t>(track)].settings.midiOut;
    if (target.sendClock == clock && target.sendProgramChange == programChange && target.offsetMs == offsetMs
        && target.sendTimecode == timecode) return false;
    target.sendClock = clock; target.sendProgramChange = programChange; target.offsetMs = offsetMs; target.sendTimecode = timecode;
    engine.tracks[static_cast<std::size_t>(track)].setMidiOutput(target);
    return true;
}

bool ProjectController::setTrackMidiInput(int track, int source, int channel) {
    if (busy || track < 0 || track >= doc.trackCount() || track >= static_cast<int>(engine.tracks.size())
        || source < -1 || source >= static_cast<int>(MidiInputPipe::maxSources) || channel < 0 || channel > 16
        || doc.tracks[static_cast<std::size_t>(track)].settings.frozen()) return false;
    auto& settings = doc.tracks[static_cast<std::size_t>(track)].settings;
    if (settings.midiInputSource == source && settings.midiInputChannel == channel) return false;
    settings.midiInputSource = source; settings.midiInputChannel = channel;
    engine.tracks[static_cast<std::size_t>(track)].midiInputSource.store(source, std::memory_order_relaxed);
    engine.tracks[static_cast<std::size_t>(track)].midiInputChannel.store(channel, std::memory_order_relaxed);
    return true;
}

bool ProjectController::applyPluginPresetCommand(const preset_edit::Prepared& edit) {
    return canEditMidiClips() && preset_edit::apply(doc, edit).isEmpty();
}

bool ProjectController::applyConvolutionResponseCommand(const device_edit::ConvolutionResponseEdit& edit) {
    return canEditMidiClips() && device_edit::applyConvolutionResponse(doc, edit).isEmpty();
}

bool ProjectController::setTrackVolume(int track, double gain) {
    if (busy || track < 0 || track >= doc.trackCount() || !std::isfinite(gain) || gain < 0 || gain > 2) return false;
    const auto value = static_cast<float>(gain);
    doc.tracks[static_cast<std::size_t>(track)].settings.gain = value;
    engine.tracks[static_cast<std::size_t>(track)].gain.store(value);
    return true;
}

bool ProjectController::setTrackSend(int track, int r, double level) {
    if (busy || track < 0 || track >= doc.trackCount() || !return_edit::slotInUse(doc, r) || !std::isfinite(level) || level < 0 || level > 1) return false;
    const auto value = static_cast<float>(level); const auto slot = static_cast<std::size_t>(r);
    doc.tracks[static_cast<std::size_t>(track)].settings.send[slot] = value;
    engine.tracks[static_cast<std::size_t>(track)].send[slot].store(value);
    return true;
}

bool ProjectController::setTrackSendMode(int track, int r, bool preFader) {
    if (busy || track < 0 || track >= doc.trackCount() || !return_edit::slotInUse(doc, r)) return false;
    const auto slot = static_cast<std::size_t>(r);
    doc.tracks[static_cast<std::size_t>(track)].settings.sendPre[slot] = preFader;
    engine.tracks[static_cast<std::size_t>(track)].sendPre[slot].store(preFader);
    return true;
}

bool ProjectController::setTrackPan(int track, double pan) {
    if (busy || track < 0 || track >= doc.trackCount() || !std::isfinite(pan) || pan < -1 || pan > 1) return false;
    const auto value = static_cast<float>(pan);
    doc.tracks[static_cast<std::size_t>(track)].settings.pan = value;
    engine.tracks[static_cast<std::size_t>(track)].pan.store(value);
    return true;
}

bool ProjectController::editTrackStereo(int track, float width, bool invert, const juce::String& gesture) {
    if (busy || track < 0 || track >= doc.trackCount() || !std::isfinite(width) || width < 0.0f || width > 2.0f)
        return false;
    const auto index = static_cast<std::size_t>(track);
    auto& settings = doc.tracks[index].settings;
    const bool polarityChanged = settings.invertPolarity != invert;
    if (settings.stereoWidth == width && !polarityChanged) return false;
    settings.stereoWidth = width;
    settings.invertPolarity = invert;
    engine.tracks[index].stereoWidth.store(width, std::memory_order_relaxed);
    engine.tracks[index].invertPolarity.store(invert, std::memory_order_relaxed);
    commit(polarityChanged ? "Change track polarity" : "Change stereo width", -1, -1, gesture, gesture.isNotEmpty());
    return true;
}

bool ProjectController::editTrackSplitPan(int track, SplitPanSettings splitPan, const juce::String& gesture) {
    if (busy || track < 0 || track >= doc.trackCount() || !splitPan.valid()) return false;
    const auto index = static_cast<std::size_t>(track);
    auto& settings = doc.tracks[index].settings;
    if (settings.splitPan == splitPan) return false;
    const bool modeChanged = settings.splitPan.enabled != splitPan.enabled;
    settings.splitPan = splitPan;
    engine.tracks[index].setSplitPan(splitPan);
    commit(modeChanged ? "Change pan mode" : "Change split stereo pan", -1, -1, gesture, gesture.isNotEmpty());
    return true;
}

bool ProjectController::editTrackDelay(int track, float delayMs, const juce::String& gesture) {
    if (busy || track < 0 || track >= doc.trackCount() || !std::isfinite(delayMs) || delayMs < -maxTrackDelayMs || delayMs > maxTrackDelayMs)
        return false;
    const auto index = static_cast<std::size_t>(track);
    auto& settings = doc.tracks[index].settings;
    if (settings.delayMs == delayMs) return false;
    settings.delayMs = delayMs;
    engine.tracks[index].delayMs.store(delayMs, std::memory_order_relaxed);
    commit("Change track delay", -1, -1, gesture, gesture.isNotEmpty());
    return true;
}

bool ProjectController::editTrackCrossfade(int track, CrossfadeSide side) {
    if (busy || track < 0 || track >= doc.trackCount()
        || (side != CrossfadeSide::off && side != CrossfadeSide::a && side != CrossfadeSide::b))
        return false;
    const auto index = static_cast<std::size_t>(track);
    auto& settings = doc.tracks[index].settings;
    if (settings.crossfade == side) return false;
    settings.crossfade = side;
    engine.tracks[index].crossfadeSide.store(side, std::memory_order_relaxed);
    commit("Change track crossfader assignment");
    return true;
}

bool ProjectController::editCrossfadePosition(float position, const juce::String& gesture) {
    if (busy || !validCrossfadePosition(position)) return false;
    if (doc.crossfadePosition == position) return false;
    doc.crossfadePosition = position;
    engine.crossfadePosition.store(position, std::memory_order_relaxed);
    commit("Move Session crossfader", -1, -1, gesture, gesture.isNotEmpty());
    return true;
}

bool ProjectController::setTrackMute(int track, bool muted) {
    if (busy || track < 0 || track >= doc.trackCount()) return false;
    doc.tracks[static_cast<std::size_t>(track)].settings.mute = muted;
    engine.tracks[static_cast<std::size_t>(track)].mute.store(muted);
    return true;
}

bool ProjectController::setTrackSound(int track, int preset, bool drumKit) {
    if (busy || track < 0 || track >= doc.trackCount() || track >= static_cast<int>(engine.tracks.size()) || isTrackFrozen(track)
        || (!drumKit && (preset < 0 || preset >= presetCount))) return false;
    auto& settings = doc.tracks[static_cast<std::size_t>(track)].settings;
    settings.instrument = drumKit ? 1 : 0;
    engine.tracks[static_cast<std::size_t>(track)].instrument.store(settings.instrument);
    if (!drumKit) {
        settings.preset = preset;
        settings.usesCustomPatch = false;   // a factory sound replaces a user patch (PARITY-15)
        engine.tracks[static_cast<std::size_t>(track)].preset.store(preset);
        engine.tracks[static_cast<std::size_t>(track)].customPatch->clear();
    }
    return true;
}

bool ProjectController::setTrackGroove(int track, const ClipGroove& groove) {
    if (busy || track < 0 || track >= doc.trackCount() || track >= static_cast<int>(engine.tracks.size()) || !groove.valid()) return false;
    auto& settings = doc.tracks[static_cast<std::size_t>(track)].settings;
    if (settings.sameGroove(groove)) return false;
    settings.assignGroove(groove);
    engine.trackGrooves[static_cast<std::size_t>(track)].publish(groove);
    return true;
}

bool ProjectController::setTrackChordFollow(int track, bool follow) {
    if (busy || track < 0 || track >= doc.trackCount() || isTrackFrozen(track)) return false;
    auto& settings = doc.tracks[static_cast<std::size_t>(track)].settings;
    if (settings.followsChords() == follow || (follow && doc.timeline.chords.empty())) return false;
    if (follow) settings.follow = std::make_shared<const std::vector<timeline::SongChord>>(doc.timeline.chords);
    else settings.follow.reset();
    publishArrangement();
    return true;
}

bool ProjectController::setTrackUserPatch(int track, int base, const Patch& patch) {
    if (busy || track < 0 || track >= doc.trackCount() || track >= static_cast<int>(engine.tracks.size()) || isTrackFrozen(track)
        || !user_synth::validLive(base, patch)) return false;
    auto& settings = doc.tracks[static_cast<std::size_t>(track)].settings;
    settings.instrument = 0;
    settings.preset = base;
    settings.usesCustomPatch = true;
    settings.customPatch = patch;
    auto& controls = engine.tracks[static_cast<std::size_t>(track)];
    controls.customPatch->publish(patch);   // before the preset, so the block that sees the base also sees the patch
    controls.instrument.store(0);
    controls.preset.store(base);
    return true;
}

bool ProjectController::setTrackSoundSettings(int track, const DrumSettings& drum, const StringSettings& strings) {
    if (busy || track < 0 || track >= doc.trackCount() || track >= static_cast<int>(engine.tracks.size()) || isTrackFrozen(track)
        || !drum.valid() || !strings.valid()) return false;
    auto& settings = doc.tracks[static_cast<std::size_t>(track)].settings;
    settings.drum = drum; settings.strings = strings;
    engine.tracks[static_cast<std::size_t>(track)].setSound(drum, strings);
    return true;
}

bool ProjectController::setTrackSolo(int track, bool soloed) {
    if (busy || track < 0 || track >= doc.trackCount()) return false;
    doc.tracks[static_cast<std::size_t>(track)].settings.solo = soloed;
    engine.tracks[static_cast<std::size_t>(track)].solo.store(soloed);
    return true;
}

void ProjectController::trackSettingsEdited(int track) {
    if (track < 0 || track >= doc.trackCount() || track >= static_cast<int>(engine.tracks.size())) return;
    auto next=engine.tracks[static_cast<std::size_t>(track)].snapshot();
    const auto& previous=doc.tracks[static_cast<std::size_t>(track)].settings;
    // The audio-thread snapshot deliberately omits JUCE strings. Preserve the
    // persistent MIDI port identity when unrelated engine controls are copied
    // back to the document.
    next.midiOut = previous.midiOut;
    next.midiFx = previous.midiFx;   // PARITY-09: the engine's snapshot carries no MIDI FX chain
    next.groove = previous.groove;   // MIDI-05: nor the track's groove
    next.usesCustomPatch = previous.usesCustomPatch;   // PARITY-15: nor the track's user patch
    next.customPatch = previous.customPatch;
    if (next.preset != previous.preset && previous.usesCustomPatch) {   // another factory sound took the track over
        next.usesCustomPatch = false;
        engine.tracks[static_cast<std::size_t>(track)].customPatch->clear();
    }
    if(previous.frozen()) {
        next.preset=previous.preset;next.instrument=previous.instrument;next.freezeScene=previous.freezeScene;
        engine.tracks[static_cast<std::size_t>(track)].preset.store(previous.preset);
        engine.tracks[static_cast<std::size_t>(track)].instrument.store(previous.instrument);
    }
    doc.tracks[static_cast<std::size_t>(track)].settings=next;
}

bool ProjectController::setTrackArmed(int track, bool armed) {
    if (!recordingSetupOpen(track)) return false;
    doc.tracks[static_cast<std::size_t>(track)].settings.armed = armed;
    engine.tracks[static_cast<std::size_t>(track)].armed.store(armed);
    return true;
}

bool ProjectController::setTrackInput(int track, int input, bool stereo, int recordMode) {
    if (!recordingSetupOpen(track) || !validTrackInput(input, stereo, maxTrackInputs) || recordMode > static_cast<int>(TrackRecordMode::audio)) return false;
    auto& settings = doc.tracks[static_cast<std::size_t>(track)].settings;
    settings.input = input; settings.stereoInput = stereo;
    if (recordMode >= 0) settings.recordMode = static_cast<TrackRecordMode>(recordMode);
    auto& controls = engine.tracks[static_cast<std::size_t>(track)];
    controls.input.store(input); controls.stereoInput.store(stereo);
    return true;
}

bool ProjectController::setTrackMonitor(int track, int mode) {
    if (!recordingSetupOpen(track) || mode < 0 || mode > 2) return false;
    doc.tracks[static_cast<std::size_t>(track)].settings.monitor = mode;
    engine.tracks[static_cast<std::size_t>(track)].monitor.store(mode);
    return true;
}

bool ProjectController::recordingSetupOpen(int track) const {
    return !busy && track >= 0 && track < doc.trackCount() && track < static_cast<int>(engine.tracks.size()) && !isTrackFrozen(track);
}

float ProjectController::takeInputLevel(int track) noexcept {
    if (track < 0 || track >= static_cast<int>(engine.tracks.size())) return 0.0f;
    return engine.tracks[static_cast<std::size_t>(track)].inputPeak.exchange(0.0f, std::memory_order_relaxed);
}

void ProjectController::selectClip(int track, int scene) {
    if (!doc.isValidCell(track, scene)) return;
    doc.selectedTrack = track;
    doc.selectedScene = scene;
}

void ProjectController::launchClip(int track, int scene) {
    selectClip(track, scene);
    launchCell(doc.selectedTrack, doc.selectedScene);
}

void ProjectController::launchCell(int track, int scene) {
    if (doc.isValidCell(track, scene) && doc.clip(track, scene).rackClip != 0) {
        if (launchRackClip(doc.clip(track, scene).rackClip, track)) publishStop(static_cast<std::size_t>(track));
        return;
    }
    if (doc.isValidCell(track, scene)) stopRackOnTrack(track);
    publishClip(track, scene);
}

namespace {
// How long one launch period of a clip is, in quarter notes (the engine's grid is a sixteenth).
double launchPeriodBeats(const ClipLaunch& launch, int projectSteps) {
    const int steps = launch.steps(projectSteps);
    return std::max(1, steps) / 4.0;
}
} // namespace

bool ProjectController::clipActive(int track, int scene) const {
    if (!doc.isValidCell(track, scene) || track >= static_cast<int>(ToneEngine::sessionTracks)) return false;
    const auto t = static_cast<std::size_t>(track);
    if (const auto source = doc.clip(track, scene).rackClip; source != 0)
        return engine.activeTrackRackClip[t].load(std::memory_order_relaxed) == source
            || engine.queuedTrackRackClip[t].load(std::memory_order_relaxed) == source;
    return engine.requestedPianoRollClip[t].load() == scene || engine.activePianoRollClip[t].load(std::memory_order_relaxed) == scene;
}

void ProjectController::pressClip(int track, int scene) {
    if (!doc.isValidCell(track, scene)) return;
    const auto settings = doc.clipLaunch(track, scene);
    if (settings.mode == LaunchMode::toggle && clipActive(track, scene)) {
        selectClip(track, scene);
        stopTrack(track);
        return;
    }
    if ((settings.mode == LaunchMode::gate || settings.mode == LaunchMode::repeat) && track < static_cast<int>(heldClips.size())) {
        const double beat = engine.sessionBeat.load(std::memory_order_relaxed);
        const double period = launchPeriodBeats(settings, doc.launchQuantizationSteps);
        heldClips[static_cast<std::size_t>(track)] = {scene, beat >= 0.0 ? std::floor(beat / period + 1e-9) : -1.0};
    }
    launchClip(track, scene);
}

void ProjectController::releaseClip(int track, int scene) {
    if (track < 0 || track >= static_cast<int>(heldClips.size())) return;
    auto& held = heldClips[static_cast<std::size_t>(track)];
    if (held.scene != scene) return;
    held = {};
    // Only a pad that still owns the track stops it: another launch since the press keeps playing.
    if (doc.isValidCell(track, scene) && doc.clipLaunch(track, scene).mode == LaunchMode::gate && clipActive(track, scene)) stopTrack(track);
}

int ProjectController::runRepeatingClips() {
    const double beat = engine.sessionBeat.load(std::memory_order_relaxed);
    if (beat < 0.0 || engine.patternMode.load() != sessionMode) {   // a stopped transport lets go of every held pad
        for (auto& held : heldClips) held = {};
        return 0;
    }
    int asked = 0;
    for (std::size_t t = 0; t < heldClips.size(); ++t) {
        auto& held = heldClips[t];
        if (held.scene < 0 || !doc.isValidCell(static_cast<int>(t), held.scene)) { held = {}; continue; }
        const auto settings = doc.clipLaunch(static_cast<int>(t), held.scene);
        if (settings.mode != LaunchMode::repeat) continue;
        const double slot = std::floor(beat / launchPeriodBeats(settings, doc.launchQuantizationSteps) + 1e-9);
        if (slot <= held.slot) continue;
        held.slot = slot;
        launchCell(static_cast<int>(t), held.scene);   // it starts at the next boundary, so it restarts once per period
        ++asked;
    }
    return asked;
}

bool ProjectController::startTransportForLaunch() {
    if (engine.patternMode.load() != sessionMode || engine.playing.load()
        || engine.recording.phase.load() == RecordControls::countIn) return false;
    engine.playing.store(true);
    return true;
}

void ProjectController::launchScene(int scene) {
    scene = juce::jlimit(0, doc.sceneCount() - 1, scene);
    bool hasRack = false;
    for (int track = 0; track < doc.trackCount(); ++track)
        if (const auto source = doc.clip(track, scene).rackClip) {
            if (!canLaunchRackClip(source)) return;
            hasRack = true;
        }
    if (hasRack) {
        pushRackToEngine(); engine.rackPerformMode.store(true); engine.patternMode.store(1); engine.playing.store(true);
    }
    engine.requestedRackClip.store(rack::RackPlayer::noLaunchRequest);
    engine.sceneRackClip.store(0); // A scene owns every Session slot and stops the menu's standalone launch.
    for (std::size_t track = 0; track < ToneEngine::sessionTracks; ++track) {
        engine.requestedTrackRackClip[track].store(rack::RackPlayer::noLaunchRequest);
        auto source = static_cast<int>(track) < doc.trackCount() ? doc.clip(static_cast<int>(track), scene).rackClip : 0;
        if (doc.legacyRackSceneLaunch && source != 0)
            for (int earlier = 0; earlier < static_cast<int>(track); ++earlier)
                if (doc.clip(earlier, scene).rackClip == source) { source = 0; break; }
        engine.sceneTrackRackClip[track].store(source);
    }
    engine.synchronizedSceneLaunch.store(true);
    for (int track = 0; track < doc.trackCount(); ++track) {
        const auto rack = doc.clip(track, scene).rackClip;
        if (rack != 0) publishStop(static_cast<std::size_t>(track));
        else publishClip(track, scene);
    }
    followPending = true; followPendingId = doc.scenes[static_cast<std::size_t>(scene)].id;
}

void ProjectController::stopAllTracks() {
    engine.sceneRackClip.store(0);
    for (auto& source : engine.sceneTrackRackClip) source.store(0);
    engine.synchronizedSceneLaunch.store(true);
    for (int track = 0; track < doc.trackCount(); ++track) publishStop(static_cast<std::size_t>(track));
    stopRackClip();
    followPending = true; followPendingId = 0;
}

std::vector<int> ProjectController::playingScenes() const {
    // Each track's scene: the cell holding the rack clip it plays, or the scene of its MIDI or audio clip.
    std::vector<int> playing(static_cast<std::size_t>(std::min<int>(doc.trackCount(), static_cast<int>(ToneEngine::sessionTracks))), -1);
    for (std::size_t t = 0; t < playing.size(); ++t) {
        if (const auto rack = engine.activeTrackRackClip[t].load(std::memory_order_relaxed); rack != 0) {
            for (int s = 0; s < doc.sceneCount(); ++s) if (doc.clip(static_cast<int>(t), s).rackClip == rack) { playing[t] = s; break; }
            continue;
        }
        const int scene = engine.activePianoRollClip[t].load(std::memory_order_relaxed);
        playing[t] = scene >= 0 && scene < doc.sceneCount() ? scene : -1;
    }
    return playing;
}

int ProjectController::runClipFollowActions() {
    const double beat = engine.sessionBeat.load(std::memory_order_relaxed);
    if (beat < 0.0 || engine.patternMode.load() != sessionMode) { clipFollow.fill({}); return 0; }
    const auto playing = playingScenes();
    const int quantization = doc.launchQuantizationSteps;
    const double quantum = follow::quantumBeats(quantization, sessionBeatsPerBar);
    int asked = 0;
    for (std::size_t t = 0; t < playing.size() && t < clipFollow.size(); ++t) {
        auto& state = clipFollow[t];
        if (state.scene != playing[t]) {
            // A clip starts on a launch boundary: the one just passed.
            state = {playing[t], std::floor(beat / quantum + 1e-9) * quantum, false};
        }
        if (state.scene < 0 || state.requested) continue;
        const auto f = doc.clipFollow(static_cast<int>(t), state.scene);
        if (!f.follows() || !follow::due(state.start, beat, f.bars, quantization, sessionBeatsPerBar)) continue;
        std::vector<int> filled;
        for (int s = 0; s < doc.sceneCount(); ++s) if (doc.cellClip(static_cast<int>(t), s)) filled.push_back(s);
        // 7.4: one draw chooses between the two actions, a second one picks among the scenes for "any other".
        followRandom ^= followRandom << 13; followRandom ^= followRandom >> 17; followRandom ^= followRandom << 5;
        const auto chosen = follow::pick(f, followRandom);
        followRandom ^= followRandom << 13; followRandom ^= followRandom >> 17; followRandom ^= followRandom << 5;
        if (chosen == FollowAction::none) { state.start += f.bars * sessionBeatsPerBar; continue; }   // this time the clip plays on
        if (chosen == FollowAction::again) {   // launched again on the boundary this follow point sits on
            launchCell(static_cast<int>(t), state.scene); ++asked;
            state.start += f.bars * sessionBeatsPerBar;
            continue;
        }
        const int target = follow::targetAmong(chosen, state.scene, filled, followRandom);
        if (target == state.scene) { state.start += f.bars * sessionBeatsPerBar; continue; }   // it is the only clip: it plays on
        state.requested = true;
        if (target == follow::stopAll) { stopTrack(static_cast<int>(t)); ++asked; }
        else if (target >= 0) { launchCell(static_cast<int>(t), target); ++asked; }
    }
    return asked;
}

void ProjectController::observePerformance() {
    if (!performance.active() || engine.patternMode.load() != sessionMode) return;
    const double beat = engine.sessionBeat.load(std::memory_order_relaxed);
    if (beat < 0.0) return;
    const auto playing = playingScenes();
    performance.observe(playing, beat, doc.launchQuantizationSteps);
    performanceBeat = std::max(performanceBeat, beat);
}

int ProjectController::followedScene() const noexcept {
    if (followSceneId != 0)
        for (int s = 0; s < doc.sceneCount(); ++s) if (doc.scenes[static_cast<std::size_t>(s)].id == followSceneId) return s;
    return -1;
}

void ProjectController::applySceneTrigger(const SceneTrigger& trigger) {
    if (trigger.hasTempo()) { engine.bpm.store(trigger.tempo); engine.linkTempoRequest.store(trigger.tempo); triggerApplied = true; }
    if (trigger.hasMeter()) {
        engine.sessionBarSteps.store(trigger.stepsPerBar(), std::memory_order_relaxed);
        sessionBeatsPerBar = trigger.beatsPerBar(); triggerApplied = true;
    }
}

// The project's own tempo and 4/4 come back once the Session stops.
void ProjectController::restoreSessionTrigger() {
    if (!triggerApplied) return;
    triggerApplied = false;
    engine.bpm.store(doc.bpm);
    engine.sessionBarSteps.store(16, std::memory_order_relaxed);
    sessionBeatsPerBar = 4.0;
}

int ProjectController::runFollowActions() {
    const double now = engine.sessionBeat.load(std::memory_order_relaxed);
    if (now < 0.0 || engine.patternMode.load() != sessionMode) { followSceneId = 0; restoreSessionTrigger(); return follow::nothing; }   // a waiting launch is kept
    if (const auto starts = engine.sceneStarts.load(std::memory_order_acquire); starts != seenSceneStarts) {
        seenSceneStarts = starts;
        if (followPending) {
            followPending = false; followSceneId = followPendingId; followRequested = false;
            followStart = engine.sceneStartBeat.load(std::memory_order_relaxed);
            if (const int started = followedScene(); started >= 0) applySceneTrigger(doc.scenes[static_cast<std::size_t>(started)].trigger);
        }
    }
    if (followPending || followRequested) return follow::nothing;   // a launch is already waiting for its boundary
    const int scene = followedScene();
    if (scene < 0) { followSceneId = 0; return follow::nothing; }   // the scene was deleted
    const auto& f = doc.scenes[static_cast<std::size_t>(scene)].follow;
    if (!f.follows() || !follow::due(followStart, now, f.bars, doc.launchQuantizationSteps, sessionBeatsPerBar)) return follow::nothing;
    // One draw chooses between the two actions, a second one picks among the scenes for "any other".
    followRandom ^= followRandom << 13; followRandom ^= followRandom >> 17; followRandom ^= followRandom << 5;
    const auto chosen = follow::pick(f, followRandom);
    followRandom ^= followRandom << 13; followRandom ^= followRandom >> 17; followRandom ^= followRandom << 5;
    if (chosen == FollowAction::none) { followStart += f.bars * sessionBeatsPerBar; return follow::nothing; }   // this time the scene plays on
    const int target = follow::target(chosen, scene, doc.sceneCount(), followRandom);
    if (target == follow::nothing) { followStart += f.bars * sessionBeatsPerBar; return follow::nothing; }
    followRequested = true;
    if (target == follow::stopAll) stopAllTracks();
    else if (target >= 0) launchScene(target);
    return target;
}

int ProjectController::rackPatternForClip(std::uint64_t clip) const noexcept {
    return doc.rackPatternForClip(clip);
}

bool ProjectController::rackPatternInUse(int pattern) const {
    if (!doc.channelRack.validPattern(pattern)) return false;
    const auto id = doc.channelRack.clips[static_cast<std::size_t>(pattern)];
    for (const auto& scene : doc.cells) for (auto cell : scene) if (cell.value == id) return true;
    for (const auto& r : doc.timeline.regions) if (r.isPattern() && r.rackClip == id) return true;
    return false;
}

bool ProjectController::canLaunchRackClip(std::uint64_t clip) const {
    if (busy || isRecording() || engine.patternMode.load() == 2 || rackPatternForClip(clip) < 0) return false;
    for (int c = 0; c < doc.channelRack.channelCount; ++c)
        if (isTrackFrozen(doc.channelRack.channels[static_cast<std::size_t>(c)].output)) return false;
    return true;
}

bool ProjectController::launchRackClip(std::uint64_t clip, int track) {
    if (track < -1 || track >= doc.trackCount()) return false;
    if (!canLaunchRackClip(clip)) return false;
    pushRackToEngine();
    engine.rackPerformMode.store(true);
    engine.patternMode.store(1);
    if (track >= 0) engine.requestedTrackRackClip[static_cast<std::size_t>(track)].store(clip);
    else engine.requestedRackClip.store(clip);
    engine.playing.store(true);
    return true;
}

bool ProjectController::stopRackClip() {
    if (busy || isRecording()) return false;
    engine.requestedRackClip.store(0);
    return true;
}

void ProjectController::stopTrack(int track) {
    if (track < 0 || track >= doc.trackCount()) return;
    publishStop(static_cast<std::size_t>(track));
    stopRackOnTrack(track);
}

void ProjectController::stopRackOnTrack(int track) {
    if (track < 0 || track >= doc.trackCount()) return;
    const auto index = static_cast<std::size_t>(track);
    const auto hasSource = [](std::uint64_t id) { return id != 0 && id != rack::RackPlayer::noLaunchRequest; };
    if (hasSource(engine.activeTrackRackClip[index].load()) || hasSource(engine.queuedTrackRackClip[index].load())
        || hasSource(engine.requestedTrackRackClip[index].load()) || hasSource(engine.sceneTrackRackClip[index].load()))
        engine.requestedTrackRackClip[index].store(0);
    else if (doc.legacyRackSceneLaunch) {
        // Before D3, duplicate assignments in a scene controlled one occurrence.
        for (int scene = 0; scene < doc.sceneCount(); ++scene) if (const auto source = doc.clip(track, scene).rackClip; source != 0)
            for (std::size_t other = 0; other < ToneEngine::sessionTracks; ++other)
                if (engine.activeTrackRackClip[other].load() == source || engine.queuedTrackRackClip[other].load() == source
                    || engine.requestedTrackRackClip[other].load() == source || engine.sceneTrackRackClip[other].load() == source)
                    engine.requestedTrackRackClip[other].store(0);
    }
}

void ProjectController::publishClip(int track, int scene) {
    if (!doc.isValidCell(track, scene)) return;
    if (doc.clip(track, scene).rackClip != 0) return;
    if(isTrackFrozen(track) && scene!=doc.tracks[static_cast<std::size_t>(track)].settings.freezeScene){publishStop(static_cast<std::size_t>(track));return;}
    const auto& clip = doc.clip(track, scene);
    const auto index = static_cast<std::size_t>(track);
    engine.requestedPianoRollClip[index].store(scene);
    SessionClipLaunch launch;
    launch.pattern = clip.isAudioClip() ? PianoRollPattern{} : clip.notes();
    launch.audio = clip.playbackAudio().get();
    launch.loop = clip.audioLoop;
    launch.keepPlaying = launch.audio != nullptr && launch.audio == seamlessLoop;   // T2-05 overdub
    launch.clipIndex = scene;
    const auto settings = doc.clipLaunch(track, scene);   // 7.4: this clip's own launch quantization and legato
    launch.quantization = settings.quantization;
    launch.legato = settings.legato;
    engine.pianoRollLaunches[index].publish(launch);
}

ProjectController::RecordStart ProjectController::startRecording() {
    endAudition();   // AI-01: a take is of the project, not of a suggestion being heard
    if (take.active || songTake.active) return {false, "Already recording."};
    if (busy) return {false, "Wait for the current operation to finish."};
    if (!recordMidiNotes) return {false, "MIDI recording commands are not connected."};
    if (engine.recording.active()) return {false, "The previous take is still finishing. Try again in a moment."};
    if (engine.patternMode.load() != 1)
        return {false, "Open the Piano Roll or Session view to record."};
    const int track = doc.selectedTrack, scene = doc.selectedScene;
    if(isTrackFrozen(track))return {false,"Unfreeze the track before recording."};
    if (!doc.isValidCell(track, scene)) return {false, "Select a clip to record into."};
    const auto& clip = doc.clip(track, scene);
    if (clip.isAudioClip()) return {false, "This clip holds audio. Choose an empty or MIDI clip to record into."};
    if (clip.rackClip != 0) return {false, "This cell launches a Channel Rack clip. Choose an empty or MIDI clip to record into."};

    take = {};
    take.active = true;
    take.track = track; take.scene = scene;
    take.replace = doc.recording.replace;
    take.id = ++lastTakeId;
    // Loop recording: an empty clip takes the length as its loop; a clip with notes records as many passes as fill it.
    int passes = 0;
    if (loopRecordBars > 0) {
        const int steps = loopRecordBars * 16;
        if (clip.notes().notes.size() == 0) { take.fixedSteps = steps; passes = 1; }
        else passes = std::max(1, (steps + clip.notes().loopSteps - 1) / clip.notes().loopSteps);
    }
    take.assembler.reset(take.fixedSteps > 0 ? take.fixedSteps : clip.notes().loopSteps);
    take.droppedAtStart = engine.recording.events.droppedCount();
    for (RecordEvent stale; engine.recording.events.pop(stale);) {}

    engine.recording.apply(doc.recording);
    engine.recording.songMidi.store(false);
    engine.recording.targetTrack.store(track);
    engine.recording.targetScene.store(scene);
    engine.recording.take.store(take.id);
    engine.recording.passes.store(passes);
    engine.recording.firstCycle.store(-1);
    prepareClipForTake(track, scene, take.replace);
    engine.recording.stopRequested.store(false);
    engine.recording.startRequested.store(true);
    return {true, {}};
}

ProjectController::RecordStart ProjectController::startAudioLoop(int track, int scene, int bars, const juce::File& folder, double sampleRate, int deviceInputs) {
    endAudition();   // AI-01: a take is of the project, not of a suggestion being heard
    if (loopCapture) return {false, "An audio loop is already being recorded."};
    if (take.active || songTake.active || engine.recording.active()) return {false, "Finish the current take first."};
    if (busy) return {false, "Wait for the current operation to finish."};
    if (engine.patternMode.load() != sessionMode) return {false, "Open the Session view to record an audio loop."};
    if (!doc.isValidCell(track, scene) || track >= static_cast<int>(ToneEngine::sessionTracks)) return {false, "Choose a Session cell to record into."};
    if (doc.cellClip(track, scene)) return {false, "Choose an empty Session cell to record an audio loop into."};
    if (isTrackFrozen(track)) return {false, "Unfreeze the track before recording."};
    if (std::find(audioLoopChoices.begin(), audioLoopChoices.end(), bars) == audioLoopChoices.end()) return {false, "A loop is 1, 2, 4, 8 or 16 bars long."};
    if (!(sampleRate > 0.0)) return {false, "No audio device is open. Choose one in Audio settings."};
    const auto& settings = doc.tracks[static_cast<std::size_t>(track)].settings;
    if (!inputUsable(settings.input, settings.stereoInput, deviceInputs))
        return {false, "This track's audio input is not enabled. Turn it on in Audio settings, or choose another input for the track."};
    if (!folder.createDirectory().wasOk()) return {false, "Cannot create the folder for recordings: " + folder.getFullPathName()};
    const double seconds = bars * 4.0 * 60.0 / std::max(1.0, doc.bpm);
    const auto frames = static_cast<std::size_t>(std::llround(seconds * sampleRate));
    auto capture = std::make_unique<SessionLoopCapture>();
    auto clip = std::make_shared<SessionAudioClip>();
    clip->sampleRate = sampleRate; clip->channels = settings.stereoInput ? 2 : 1; clip->frames = frames;
    try {
        clip->left.assign(frames, 0.0f);
        if (settings.stereoInput) clip->right.assign(frames, 0.0f);
    } catch (const std::bad_alloc&) { return {false, "There is not enough memory for a loop that long."}; }
    capture->clip = std::move(clip);
    capture->track = track; capture->scene = scene;
    capture->input = settings.input; capture->stereo = settings.stereoInput;
    capture->quantization = doc.launchQuantizationSteps;
    capture->latency = engine.sourceLatencySamples(settings.input);   // hardware: the device round trip; internal audio: the tap and the chain before it
    loopCapture = std::move(capture);
    loopFolder = folder;
    publishStop(static_cast<std::size_t>(track));   // the track stops on the boundary the recording begins on
    startTransportForLaunch();                       // the transport plays first, so the engine does not drop the take
    engine.sessionLoop.store(loopCapture.get(), std::memory_order_release);
    return {true, {}};
}

juce::String ProjectController::audioOverdubRefusal(int track, int scene) const {
    if (loopCapture) return "An audio loop is already being recorded.";
    if (take.active || songTake.active || engine.recording.active()) return "Finish the current take first.";
    if (busy) return "Wait for the current operation to finish.";
    if (engine.patternMode.load() != sessionMode) return "Open the Session view to overdub an audio loop.";
    if (!doc.isValidCell(track, scene) || track >= static_cast<int>(ToneEngine::sessionTracks)) return "Choose a Session cell to overdub.";
    if (isTrackFrozen(track)) return "Unfreeze the track before recording.";
    const auto& clip = doc.clip(track, scene);
    if (!clip.isAudioClip() || clip.audio == nullptr || !clip.audioLoop) return "Overdub needs a looping audio clip. Turn on Loop audio in the clip's menu first.";
    if (clip.audioPitch.active()) return "Reset the loop's pitch before overdubbing.";
    if (clip.audio->streamed() || clip.audio->sliceSource || clip.audio->keyZones) return "This clip is too long to overdub in memory.";
    if (!engine.playing.load() || engine.activePianoRollClip[static_cast<std::size_t>(track)].load() != scene)
        return "Launch the loop first: overdub adds to a loop while it plays.";
    return {};
}

ProjectController::RecordStart ProjectController::startAudioOverdub(int track, int scene, const juce::File& folder, double sampleRate, int deviceInputs,
                                                                    bool continuous) {
    endAudition();   // AI-01: a take is of the project, not of a suggestion being heard
    if (const auto why = audioOverdubRefusal(track, scene); why.isNotEmpty()) return {false, why};
    if (!(sampleRate > 0.0)) return {false, "No audio device is open. Choose one in Audio settings."};
    const auto source = doc.clip(track, scene).audio;
    if (source->sampleRate != sampleRate)
        return {false, "The loop was made at " + juce::String(source->sampleRate, 0) + " Hz and the device runs at " + juce::String(sampleRate, 0)
                     + " Hz. Overdub needs them to match."};
    const auto& settings = doc.tracks[static_cast<std::size_t>(track)].settings;
    if (!inputUsable(settings.input, settings.stereoInput, deviceInputs))
        return {false, "This track's audio input is not enabled. Turn it on in Audio settings, or choose another input for the track."};
    if (!folder.createDirectory().wasOk()) return {false, "Cannot create the folder for recordings: " + folder.getFullPathName()};
    auto capture = std::make_unique<SessionLoopCapture>();
    try { capture->clip = std::make_shared<SessionAudioClip>(*source); }
    catch (const std::bad_alloc&) { return {false, "There is not enough memory to overdub this loop."}; }
    capture->source = source;
    capture->continuous = continuous;
    capture->track = track; capture->scene = scene;
    capture->input = settings.input; capture->stereo = settings.stereoInput;
    capture->quantization = doc.launchQuantizationSteps;
    capture->latency = engine.sourceLatencySamples(settings.input);   // hardware: the device round trip; internal audio: the tap and the chain before it
    loopCapture = std::move(capture);
    loopFolder = folder;
    engine.sessionLoop.store(loopCapture.get(), std::memory_order_release);
    return {true, {}};
}

void ProjectController::cancelAudioLoop() {
    if (!loopCapture) return;
    if (engine.sessionLoop.exchange(nullptr, std::memory_order_acq_rel) == loopCapture.get()) {   // the engine never took it
        AudioLoopOutcome outcome{loopCapture->track, loopCapture->scene, false, true};
        loopCapture.reset();
        if (onAudioLoopFinished) onAudioLoopFinished(outcome);
        return;
    }
    loopCapture->cancelRequested.store(true, std::memory_order_relaxed);   // the engine ends it; pollAudioLoop reports
}

void ProjectController::finishAudioOverdub() {
    if (!audioOverdubContinuous()) return;
    if (engine.sessionLoop.load(std::memory_order_acquire) == loopCapture.get()) { cancelAudioLoop(); return; }   // not begun
    loopCapture->finishRequested.store(true, std::memory_order_relaxed);   // the engine ends it; pollAudioLoop commits
}

void ProjectController::pollAudioLoop() {
    if (!loopCapture) return;
    const int state = loopCapture->state.load(std::memory_order_acquire);
    if (state != SessionLoopCapture::done && state != SessionLoopCapture::cancelled) return;
    AudioLoopOutcome outcome{loopCapture->track, loopCapture->scene};
    outcome.overdub = loopCapture->overdub();
    outcome.passes = static_cast<int>(loopCapture->passes());
    auto clip = loopCapture->clip;
    loopCapture.reset();
    // The engine may still hold the copy (an overdub cancelled while its track handed it on), so it is kept alive.
    if (outcome.overdub || state == SessionLoopCapture::done) recordedLoops.push_back(clip);
    if (state == SessionLoopCapture::cancelled) {
        outcome.cancelled = true;
        if (onAudioLoopFinished) onAudioLoopFinished(outcome);
        return;
    }
    clip->buildWaveform();
    const auto name = doc.isValidCell(outcome.track, outcome.scene) ? doc.tracks[static_cast<std::size_t>(outcome.track)].name : juce::String("Track");
    auto naming = namingValues();
    naming.track = name; naming.kind = outcome.overdub ? "overdub" : "loop";
    outcome.file = loopFolder.getNonexistentChildFile(file_naming::fileName(doc.fileNaming.loop, "{track} {kind}", naming), ".wav", false);
    const std::atomic<bool> never{false};
    const auto& commit = outcome.overdub ? overdubAudioLoop : recordAudioLoop;
    if (!writeClipWav(outcome.file, *clip, never, outcome.error)) outcome.error = "The loop could not be saved: " + outcome.error;
    else outcome.error = commit ? commit(outcome.track, outcome.scene, outcome.file, clip) : juce::String("Audio loop commands are not connected.");
    outcome.recorded = outcome.error.isEmpty();
    // A loop that could not be kept stops playing at the next boundary; an overdub that could not goes back to the
    // cell's own audio there.
    if (!outcome.recorded && doc.isValidCell(outcome.track, outcome.scene)) {
        if (outcome.overdub && engine.activePianoRollClip[static_cast<std::size_t>(outcome.track)].load() == outcome.scene) publishClip(outcome.track, outcome.scene);
        else if (!outcome.overdub) publishStop(static_cast<std::size_t>(outcome.track));
    }
    if (onAudioLoopFinished) onAudioLoopFinished(outcome);
}

void ProjectController::stopRecording() {
    if (songTake.active) { stopSongTake(); return; }
    if (!take.active) return;
    // Cancelled before the engine saw the request: nothing was recorded.
    if (engine.recording.startRequested.exchange(false)) {
        RecordEvent refusal;
        refusal.kind = RecordEventKind::refused;
        refusal.take = take.id;
        take.assembler.consume(refusal);
        take.cancelled = true;
        finishTake();
        return;
    }
    engine.recording.stopRequested.store(true);
}

void ProjectController::abandonRecording() {
    if (songTake.active) { songTake.abandoned = true; stopSongTake(); }
    if (!take.active) return;
    take.active = false;
    engine.recording.startRequested.store(false);
    engine.recording.stopRequested.store(true);
}

void ProjectController::pollRecording() {
    if (songTake.active) { pollSongTake(); return; }
    if (!take.active) {
        for (RecordEvent stale; engine.recording.events.pop(stale);) {}
        return;
    }
    bool changed = false, ended = false;
    for (RecordEvent event; engine.recording.events.pop(event);) {
        if (event.take != take.id) continue;
        take.assembler.consume(event);
        changed = true;
        if (event.kind == RecordEventKind::refused) take.refused = true;
        if (event.kind == RecordEventKind::end || event.kind == RecordEventKind::refused) { ended = true; break; }
    }
    if (ended) finishTake();
    else if (changed) previewTake();
}

ProjectController::RecordStart ProjectController::startSongTake(const juce::File& folder, double sampleRate, int deviceInputs) {
    endAudition();   // AI-01: a take is of the project, not of a suggestion being heard
    if (take.active || songTake.active) return {false, "Already recording."};
    if (busy) return {false, "Wait for the current operation to finish."};
    if (!recordAudioTakes) return {false, "Audio recording commands are not connected."};
    if (engine.recording.active()) return {false, "The previous take is still finishing. Try again in a moment."};
    if (engine.patternMode.load() != 2) return {false, "Open the Song view (or turn on Song mode) to record onto the timeline."};
    std::vector<int> armed, noted;
    bool anyArmed = false, frozenArmed=false;
    for (int t = 0; t < doc.trackCount() && t < maxSessionTracks; ++t) {
        const auto& s = doc.tracks[static_cast<std::size_t>(t)].settings;
        anyArmed = anyArmed || s.armed;
        frozenArmed=frozenArmed || (s.armed && s.frozen());
        if (!s.armed || s.frozen()) continue;
        if (recordsSongNotes(t, deviceInputs)) noted.push_back(t);
        else if (inputUsable(s.input, s.stereoInput, deviceInputs)) armed.push_back(t);
    }
    if(armed.empty() && noted.empty() && frozenArmed)return {false,"Unfreeze an armed track before recording."};
    if (armed.empty() && noted.empty())
        return {false, anyArmed ? "The armed tracks' inputs are not enabled. Turn them on in Audio settings."
                                : "Arm a track in the Song view (the button on its header) to record onto it."};
    if (doc.timeline.takes.size() + armed.size() + noted.size() > timeline::maxTakes)
        return {false, "The recording take list is full. Forget unused takes in the Takes panel before recording."};
    // Refused now rather than after the take: a track whose every cell is in use needs a new scene,
    // and a project at its scene limit cannot add one (T1-04 E2).
    if (!doc.canAddScene())
        for (const int t : armed)
            if (recorded_take::freeScene(doc,t) < 0)
                return {false, doc.tracks[static_cast<std::size_t>(t)].name + " has no free clip slot for the take, and the project has "
                               + juce::String(doc.sceneCount()) + " scenes, the most it can hold. Delete a clip or scene on it, or disarm it."};
    if (!armed.empty() && !folder.createDirectory().wasOk()) return {false, "Cannot create the folder for takes: " + folder.getFullPathName()};

    SongTake next;
    next.target=recorded_take::capture(doc);
    for (const int t : armed) {
        const auto& track = doc.tracks[static_cast<std::size_t>(t)];
        auto naming = namingValues();
        naming.track = track.name; naming.number = t + 1;
        const auto file = folder.getNonexistentChildFile(file_naming::fileName(doc.fileNaming.take, "{track} take", naming), ".wav", false);
        juce::String error;
        // Tests that move the autosave folder keep take journals next to it too.
        const auto journals = recoveryDirectoryOverride() != juce::File{} ? recoveryDirectoryOverride().getChildFile("Recording Recovery")
                                                                           : RecordingFile::recoveryDirectory();
        auto recording = DiskRecording::start(file, sampleRate, track.settings.stereoInput ? 2 : 1, error, journals);
        if (!recording) {
            for (auto& started : next.recordings) started.second->finish(); // nothing captured: removes its files
            return {false, "Cannot record " + track.name + ": " + error};
        }
        next.recordings.emplace_back(t, std::move(recording));
    }
    next.active = true;
    next.id = ++lastTakeId;
    next.sampleRate = sampleRate;
    next.bpm = doc.bpm;
    next.tempoChanges = doc.timeline.tempoChanges;
    next.offsetMs = doc.recording.audioLatencyOffsetMs;
    next.internalLatency.fill(-1.0);
    for (const int t : armed)   // an internal source is late by its own tap and chain, not by the device
        if (const int input = doc.tracks[static_cast<std::size_t>(t)].settings.input; isInternalInput(input)) next.internalLatency[static_cast<std::size_t>(t)] = engine.sourceLatencySamples(input);
    next.punch = doc.recording.punch;
    next.punchIn = doc.timeline.loopStart;
    next.punchOut = doc.timeline.loopEnd;
    next.loopStart = doc.timeline.loopStart;
    next.loopEnd = doc.timeline.loopEnd;
    for (const int t : noted) {
        next.notes.emplace_back(t, SongMidiAssembler{});
        if (next.punch) next.notes.back().second.reset(next.loopEnd, next.punchIn, next.punchOut);
        else next.notes.back().second.reset(next.loopEnd);
    }
    next.droppedAtStart = engine.recording.events.droppedCount();
    songTake = std::move(next);
    for (RecordEvent stale; engine.recording.events.pop(stale);) {}

    auto& capture = *engine.songTake;
    for (auto& sink : capture.sinks) sink.store(nullptr);
    for (const auto& [t, recording] : songTake.recordings) capture.sinks[static_cast<std::size_t>(t)].store(recording.get());
    capture.punch.store(songTake.punch);
    capture.punchIn.store(songTake.punchIn);
    capture.punchOut.store(songTake.punchOut);
    engine.recording.apply(doc.recording);
    // The computer keyboard records onto the selected track when it takes notes, else onto the first that does.
    const int keys = noted.empty() ? -1
        : std::find(noted.begin(), noted.end(), doc.selectedTrack) != noted.end() ? doc.selectedTrack : noted.front();
    for (auto& flag : engine.recording.songMidiTracks) flag.store(false);
    for (const int t : noted) engine.recording.songMidiTracks[static_cast<std::size_t>(t)].store(true);
    engine.recording.songMidi.store(!noted.empty());
    engine.recording.passes.store(0);
    engine.recording.notePunchOut.store(songTake.punch ? songTake.punchOut : std::int64_t{-1});
    engine.recording.targetTrack.store(keys);
    engine.recording.targetScene.store(noted.empty() ? -1 : 0);
    engine.recording.take.store(songTake.id);
    engine.recording.audioTake.store(!armed.empty());
    engine.recording.stopRequested.store(false);
    engine.recording.startRequested.store(true);
    return {true, {}};
}

bool ProjectController::recordsSongNotes(int track, int deviceInputs) const {
    if (track < 0 || track >= doc.trackCount()) return false;
    const auto& entry = doc.tracks[static_cast<std::size_t>(track)];
    const auto& s = entry.settings;
    if (s.recordMode != TrackRecordMode::automatic) return s.recordMode == TrackRecordMode::notes;   // the track's own switch
    if (!entry.plugins.instrument.descriptionXml.isEmpty()) return true;
    // What the user chose for the track comes first: a drum kit or a MIDI input, then an audio input of its own.
    if (s.instrument == 1 || s.midiInputSource >= 0 || s.midiInputChannel > 0) return true;
    if (s.input != 0 || s.stereoInput) return false;
    // Then what is on it: a track holding audio goes on recording audio, one holding notes records notes.
    bool notes = false;
    for (int scene = 0; scene < doc.sceneCount(); ++scene) {
        if (!doc.cellClip(track, scene)) continue;
        const auto& clip = doc.clip(track, scene);
        if (clip.isAudioClip()) return false;
        notes = notes || !clip.notes().empty();
    }
    for (const auto& region : doc.timeline.regions) {
        if (region.row != track || !region.clip) continue;
        const auto content = doc.contentOf(library::ClipId{region.clip});
        notes = notes || !content.notes().empty();
    }
    // A plain track with nothing on it records audio, unless the device has no input for it.
    return notes || !inputUsable(s.input, s.stereoInput, deviceInputs);
}

std::vector<int> ProjectController::songTakeTracks() const {
    std::vector<int> result;
    for (const auto& recording : songTake.recordings) result.push_back(recording.first);
    return result;
}

std::vector<int> ProjectController::songNoteTracks() const {
    std::vector<int> result;
    for (const auto& notes : songTake.notes) result.push_back(notes.first);
    return result;
}

bool ProjectController::applyRecordSettings(const RecordSettings& settings) {
    if (busy || !settings.valid()) return false;
    doc.recording = settings;
    engine.recording.apply(settings);
    return true;
}

bool ProjectController::applyExportSettings(const ExportFileSettings& settings) {
    if (busy || !settings.valid()) return false;
    doc.exportSettings = settings;
    return true;
}

bool ProjectController::applyMasteringSettings(const mastering::Settings& settings) {
    if (busy || !settings.valid()) return false;
    doc.mastering = settings;
    return true;
}

bool ProjectController::applyScoringSettings(const scoring::Settings& settings) {
    if (busy || !settings.valid()) return false;
    doc.scoring = settings;
    return true;
}

bool ProjectController::applySyncSettings(const SyncSettings& settings) {
    if (busy || !settings.valid()) return false;
    doc.sync = settings;
    return true;
}

bool ProjectController::applyTrackFolders(const TrackFolders& folders) {
    if (busy || trackFoldersRefusal(doc, folders).isNotEmpty()) return false;
    doc.trackFolders = folders;
    return true;
}

bool ProjectController::applyControllerMappings(std::vector<controller_map::Mapping> table) {
    if (busy || !controller_map::validTable(table, maxSessionScenes, maxReturns)) return false;
    doc.controllerMappings = std::move(table);
    return true;
}

void ProjectController::republishLinked(int track, int scene) {
    const auto link = doc.isValidCell(track, scene) ? doc.linkOf(track, scene) : 0;
    if (link == 0) return;
    for (int s = 0; s < doc.sceneCount(); ++s) for (int t = 0; t < doc.trackCount(); ++t)
        if ((t != track || s != scene) && doc.linkOf(t, s) == link) republishIfLive(t, s);
}

bool ProjectController::applyRackCommand(const rack_command::Edit& edit) {
    if (!canEditMidiClips()) return false;
    const auto before = doc;
    if (rack_command::apply(doc, edit).isNotEmpty()) return false;
    if (sameContent(before, doc)) return true;
    if (edit.kind == rack_command::Kind::create) pushRackToEngine();
    else publishStop(static_cast<std::size_t>(edit.track)); // preserve existing assignment playback semantics
    return true;
}

bool ProjectController::copyCell(int track, int scene) {
    if (!doc.isValidCell(track, scene) || !doc.cellClip(track, scene)) return false;
    copiedCell = doc.cellClip(track, scene);
    copiedContent = doc.clip(track, scene);
    return true;
}

bool ProjectController::applyClipboardClipCommand(const clipboard_clip::Edit& edit, const clipboard_clip::Clipboard& clipboard) {
    if (!canEditMidiClips()) return false;
    const auto before = doc;
    if (clipboard_clip::apply(doc, edit, &clipboard).isNotEmpty()) return false;
    if (sameContent(before, doc)) return true;
    if (doc.channelRack != before.channelRack) pushRackToEngine();
    if (doc.clip(edit.track, edit.scene).rackClip) publishStop(static_cast<std::size_t>(edit.track));
    else if (edit.kind != clipboard_clip::Kind::unique) republishIfLive(edit.track, edit.scene);
    return true;
}

bool ProjectController::applyMidiClipCommand(const midi_clip::Edit& edit) {
    if (!canEditMidiClips() || midi_clip::refusal(doc,edit).isNotEmpty()) return false;
    const auto id=doc.cellClip(edit.track,edit.scene);const auto link=doc.linkOf(edit.track,edit.scene);
    if (!midi_clip::apply(doc,edit)) return false;
    if (edit.kind!=midi_clip::Kind::makeUnique && (id!=doc.cellClip(edit.track,edit.scene) || link!=doc.linkOf(edit.track,edit.scene))) republishIfLive(edit.track,edit.scene);
    return true;
}

bool ProjectController::applyDuplicateClipCommand(const session_clip::Duplicate& edit) {
    if (!canEditMidiClips()) return false;
    const auto rackBefore = doc.channelRack;
    if (session_clip::duplicate(doc, edit).isNotEmpty()) return false;
    if (doc.channelRack != rackBefore) pushRackToEngine();
    const auto index = static_cast<std::size_t>(edit.toTrack);
    if (engine.requestedPianoRollClip[index].load() == edit.toScene) {
        if (doc.clip(edit.toTrack, edit.toScene).rackClip) publishStop(index);
        else publishClip(edit.toTrack, edit.toScene);
    }
    return true;
}

bool ProjectController::applyMoveClipCommand(const session_clip::Move& edit) {
    if (!canEditMidiClips() || session_clip::moveRefusal(doc, edit).isNotEmpty()) return false;
    if (edit.track == edit.toTrack && edit.scene == edit.toScene) return true;
    const auto sourceRequest = engine.requestedPianoRollClip[static_cast<std::size_t>(edit.track)].load();
    const auto targetRequest = engine.requestedPianoRollClip[static_cast<std::size_t>(edit.toTrack)].load();
    if (!session_clip::move(doc, edit)) return false;
    // Do not replace another scene's queued request, including a pending stop.
    if (sourceRequest == edit.scene) publishClip(edit.track, edit.scene);
    if (targetRequest == edit.toScene) {
        if (doc.clip(edit.toTrack, edit.toScene).rackClip) publishStop(static_cast<std::size_t>(edit.toTrack));
        else publishClip(edit.toTrack, edit.toScene);
    }
    return true;
}

bool ProjectController::applyDeleteClipCommand(int track, int scene) {
    if (!canEditMidiClips() || session_clip::deleteRefusal(doc, track, scene).isNotEmpty()) return false;
    const bool present = static_cast<bool>(doc.cellClip(track, scene));
    if (!session_clip::remove(doc, track, scene)) return false;
    if (present) republishIfLive(track, scene);
    return true;
}

bool ProjectController::applyMakePlacementUnique(std::uint32_t regionId) {
    if (busy || isRecording()) return false;
    auto candidate = doc;
    if (song_placement::makeUnique(candidate, regionId).isNotEmpty()) return false;
    if (candidate.sceneCount() != doc.sceneCount() && beforeStructureEdit) beforeStructureEdit();
    const bool rackChanged = !(candidate.channelRack == doc.channelRack);
    doc = std::move(candidate);
    if (rackChanged) pushRackToEngine();
    return true;
}

void ProjectController::republishIfLive(int track, int scene) {
    if (!doc.isValidCell(track, scene)) return;
    const auto index = static_cast<std::size_t>(track);
    if (engine.activePianoRollClip[index].load() == scene || engine.requestedPianoRollClip[index].load() == scene)
        publishClip(track, scene);
}

bool ProjectController::setStepOn(int step, bool on) {
    if (busy || !validStep(step)) return false;
    doc.steps.on[static_cast<std::size_t>(step)] = on;
    engine.steps[static_cast<std::size_t>(step)].store(on);
    return true;
}

bool ProjectController::setStepPitch(int step, int pitch) {
    if (busy || !validStep(step) || pitch < 0 || pitch > 127) return false;
    doc.steps.pitch[static_cast<std::size_t>(step)] = pitch;
    engine.stepPitches[static_cast<std::size_t>(step)].store(pitch);
    return true;
}

bool ProjectController::setStepVelocity(int step, int velocity) {
    if (busy || !validStep(step) || velocity < 1 || velocity > 127) return false;
    doc.steps.velocity[static_cast<std::size_t>(step)] = velocity;
    engine.stepVelocities[static_cast<std::size_t>(step)].store(velocity);
    return true;
}

bool ProjectController::hasWarpedAudio() const {
    return std::any_of(doc.timeline.regions.begin(),doc.timeline.regions.end(),[](const auto& r){return !r.warp.empty() || r.pitchShifted();});
}

bool ProjectController::hasCachedWarpAudio() const {
    return std::any_of(doc.timeline.regions.begin(), doc.timeline.regions.end(), [](const auto& r) { return r.needsWarpCache(); });
}

bool ProjectController::tempoLocked() const {
    return hasWarpedAudio() && (isRecording() || engine.recording.phase.load()!=RecordControls::idle);
}

juce::String ProjectController::tempoEditRefusal(const tempo_edit::Edit& e) const {
    const bool meter=!tempo_edit::changesTempo(e);
    const bool map=!meter && e.kind!=tempo_edit::Kind::projectTempo;
    if(tempoLocked() || (map && isRecording()))return meter?"Stop recording before changing the time signature.":"Stop recording before changing the tempo.";
    return {};
}

juce::String ProjectController::songEditRefusal(const song_edit::Edit& e) const {
    if(song_edit::changesLoop(e) && tempoLocked() && !song_edit::changesNothing(doc,e))return "Stop recording before changing the loop while the song has warped audio.";
    if(song_edit::changesLength(e) && tempoLocked() && !song_edit::changesNothing(doc,e))return "Stop recording before changing the song length while the song has warped audio.";
    return {};
}

juce::String ProjectController::songClipRefusal(const song_clip::Edit& e) const {
    if(!isRecording() && engine.recording.phase.load()==RecordControls::idle)return {};
    if(song_clip::takeEdit(e.kind))return e.kind==song_clip::Kind::comp?"Stop recording before comping a take.":"Stop recording before forgetting a take.";
    if(song_clip::versionEdit(e.kind))return "Stop recording before changing track versions.";
    if(e.kind==song_clip::Kind::moveSection)return "Stop recording before moving a section and its clips and chords.";
    timeline::id_stream::Scope asking;   // a split or copy's new ids are the live edit's to take
    const auto o=song_clip::outcome(doc,e);
    if(!o.next)return {};
    const bool warp=hasWarpedAudio() || std::any_of(o.next->regions.begin(),o.next->regions.end(),[](const auto& r){return !r.warp.empty() || r.pitchShifted();});
    if(warp && !o.next->playbackEquals(doc.timeline))return "Stop recording before changing Song clips while the song has warped audio.";
    return {};
}

juce::String ProjectController::automationRefusal(const automation_edit::Edit& e) const {
    if(tempoLocked() && !automation_edit::changesNothing(doc,e))return "Stop recording before changing automation while the song has warped audio.";
    return {};
}

bool ProjectController::applyAutomationCommand(const automation_edit::Edit& e) {
    if(busy || automationRefusal(e).isNotEmpty())return false;
    return automation_edit::apply(doc,e).isEmpty();
}

juce::String ProjectController::linkedAutomationRefusal(const automation_link::Edit& e) const {
    if(tempoLocked() && e.kind!=automation_link::Kind::unlink)return "Stop recording before changing automation while the song has warped audio.";
    return {};
}

bool ProjectController::applyLinkedAutomation(const automation_link::Edit& e) {
    if(busy || linkedAutomationRefusal(e).isNotEmpty())return false;
    return automation_link::apply(doc,e).isEmpty();
}

bool ProjectController::applySongClipCommand(const song_clip::Edit& e) {
    if(busy || songClipRefusal(e).isNotEmpty())return false;
    return song_clip::apply(doc,e).isEmpty();
}

bool ProjectController::applySongCommand(const song_edit::Edit& e) {
    if(busy || songEditRefusal(e).isNotEmpty())return false;
    return song_edit::apply(doc,e).isEmpty();
}

bool ProjectController::applyTempoCommand(const tempo_edit::Edit& e) {
    if(busy || tempoEditRefusal(e).isNotEmpty() || tempo_edit::refusal(doc,e).isNotEmpty())return false;
    if(tempo_edit::changesNothing(doc,e))return true;
    const bool unfreezing=tempo_edit::changesTempo(e) && anyFrozenTrack();
    if(e.kind==tempo_edit::Kind::projectTempo && hasCachedWarpAudio()){engine.arrangementPreparing.store(true);engine.playing.store(false);}
    if(tempo_edit::apply(doc,e).isNotEmpty())return false;
    engine.bpm.store(doc.bpm);
    if(e.kind==tempo_edit::Kind::projectTempo)engine.linkTempoRequest.store(doc.bpm);
    if(unfreezing){
        pushDocumentToEngine();
        status("Tracks unfrozen for tempo change.",{});
        notifyDocumentRestored();
    }
    return true;
}

void ProjectController::auditionTempo(double bpm) {
    if(busy || tempoLocked())return;
    const double value=tempo_edit::rounded(juce::jlimit<double>(tempo_edit::minProjectBpm,tempo_edit::maxProjectBpm,bpm));
    if(value!=doc.bpm && hasCachedWarpAudio()){engine.arrangementPreparing.store(true);engine.playing.store(false);}
    engine.bpm.store(value);
    engine.linkTempoRequest.store(value);
}

void ProjectController::endTempoAudition() {
    engine.bpm.store(doc.bpm);
    engine.linkTempoRequest.store(doc.bpm);
    if(engine.arrangementPreparing.load() && !warpWorkActive)publishArrangement();
}

bool ProjectController::setLivePreset(int preset) {
    if (busy || preset < 0 || preset >= presetCount) return false;
    doc.livePreset = preset;
    doc.liveUsesCustom = false;
    doc.liveCustomPatch = presets[static_cast<std::size_t>(preset)];
    engine.preset.store(preset);
    engine.liveCustomPatch.clear();
    return true;
}

bool ProjectController::setLiveUserPatch(int base, const Patch& patch) {
    if (busy || !user_synth::validLive(base, patch)) return false;
    doc.livePreset = base;
    doc.liveUsesCustom = true;
    doc.liveCustomPatch = patch;
    engine.preset.store(base);
    engine.liveCustomPatch.publish(patch);
    return true;
}

bool ProjectController::setLiveSoundSettings(const DrumSettings& drum, const StringSettings& strings) {
    if (busy || !drum.valid() || !strings.valid()) return false;
    doc.liveDrum = drum; doc.liveStrings = strings;
    engine.liveSound.set(drum, strings);
    return true;
}

bool ProjectController::setLaunchQuantization(int steps) {
    if (busy || (steps != 4 && steps != 16)) return false;
    doc.launchQuantizationSteps = steps;
    engine.launchQuantizationSteps.store(steps);
    return true;
}

bool ProjectController::initializeStartupClip(int track, int scene, const PianoRollPattern& pattern) {
    if (busy || !doc.isValidCell(track, scene) || doc.cellClip(track, scene)) return false;
    auto clip = doc.clip(track, scene);
    if (samePianoRollPattern(*clip.pattern, pattern)) return true;
    clip.pattern = std::make_shared<const PianoRollPattern>(pattern);
    doc.setClip(track, scene, clip);
    return true;
}

juce::String ProjectController::clipNotesRefusal(const clip_notes::Edit& e) const {
    if (e.kind == clip_notes::Kind::cell && take.active && e.track == take.track && e.scene == take.scene)
        return "The take recording into this clip owns its notes until it ends.";
    return {};
}

bool ProjectController::applyClipNotesCommand(const clip_notes::Edit& e) {
    if (busy || clipNotesRefusal(e).isNotEmpty() || clip_notes::refusal(doc, e).isNotEmpty()) return false;
    if (clip_notes::changesNothing(doc, e)) return true;
    if (clip_notes::apply(doc, e).isNotEmpty()) return false;
    if (e.kind == clip_notes::Kind::placement) { publishArrangement(); return true; }
    republishLinked(e.track, e.scene);   // cells linked to this one now play the new notes too
    if (doc.clip(e.track, e.scene).isAudioClip()) return true;
    const auto index = static_cast<std::size_t>(e.track);
    engine.requestedPianoRollClip[index].store(e.scene);
    if (engine.activePianoRollClip[index].load() == e.scene) engine.pianoRollNotes[index].publish(*e.notes);
    else publishClip(e.track, e.scene);
    return true;
}

int ProjectController::placementTrack(std::uint64_t clip) const {
    for (const auto& r : doc.timeline.regions) if (clip != 0 && r.clip == clip) return r.row;
    return -1;
}

static std::shared_ptr<const SessionPitchRender> prepareSessionPitch(
    const std::shared_ptr<const SessionAudioClip>& source, SessionClipPitch settings, juce::String& error) {
    if (!source || !settings.active()) return {};
    const std::atomic<bool> cancelled{false};
    try {
        if (auto playback = renderSessionClipPitch(*source, settings.semitones, settings.cents, cancelled, error))
            return std::make_shared<SessionPitchRender>(SessionPitchRender{source, std::move(playback), settings});
    } catch (const std::exception& e) {
        error = "Could not prepare Session clip pitch. " + juce::String(e.what());
    }
    return {};
}

void ProjectController::prepareSessionAudioPitch(int track, int scene, SessionClipPitch settings) {
    if (!canEditMidiClips() || audioLoopActive() || !doc.isValidCell(track, scene) || isTrackFrozen(track)) {
        importStatus("Finish recording or unfreeze the track before changing clip pitch.", {});
        return;
    }
    const auto clip = doc.clip(track, scene);
    if (!settings.valid() || !clip.audio) {
        importStatus("Choose valid transpose and detune values for a loaded audio clip.", {});
        return;
    }
    if (settings == clip.audioPitch && (!settings.active() || clip.audioPitchRender)) return;
    const auto scope = doc.identityScope;
    const auto cell = doc.cellClip(track, scene);
    const auto source = clip.audio;
    std::weak_ptr<int> token = alive;
    auto install = [this, token, track, scene, settings, scope, cell, source](const auto& render, const juce::String& error) {
        if (!token.lock()) return;
        setBusy(false);
        if (doc.identityScope != scope || !doc.isValidCell(track, scene) || doc.cellClip(track, scene) != cell
            || doc.clip(track, scene).audio != source || !canEditMidiClips() || audioLoopActive() || isTrackFrozen(track)) {
            importStatus("The clip changed while preparing pitch.", {});
            return;
        }
        if (settings.active() && (!render || !retain(render->playback))) {
            importStatus(error.isNotEmpty() ? error : "Could not keep the prepared Session audio.", {});
            return;
        }
        auto revised = doc.clip(track, scene);
        revised.audioPitch = settings;
        revised.audioPitchRender = render;
        doc.setClip(track, scene, revised);
        republishIfLive(track, scene);
        republishLinked(track, scene);
        commit("Change Session clip pitch", track, scene);
        importStatus(settings.active() ? "Session clip pitch updated." : "Session clip pitch reset.", {});
    };
    if (!settings.active()) { install(std::shared_ptr<const SessionPitchRender>{}, {}); return; }
    setBusy(true);
    importStatus("Preparing Session clip pitch.", {});
    std::function<juce::ThreadPoolJob::JobStatus()> job = [source, settings, install = std::move(install)] {
        juce::String error;
        auto render = prepareSessionPitch(source, settings, error);
        juce::MessageManager::callAsync([install, render = std::move(render), error] { install(render, error); });
        return juce::ThreadPoolJob::jobHasFinished;
    };
    pool.addJob(std::move(job));
}

bool ProjectController::applyClipAudioLoopCommand(int track, int scene, bool loop) {
    if (!canEditMidiClips() || session_clip::audioLoopRefusal(doc, track, scene).isNotEmpty()) return false;
    const auto link = doc.linkOf(track, scene);
    if (!session_clip::setAudioLoop(doc, track, scene, loop)) return false;
    // The cells playing it, or queued to, start again with the new setting at the next launch boundary.
    for (int s = 0; s < doc.sceneCount(); ++s) for (int t = 0; t < doc.trackCount(); ++t)
        if (((t == track && s == scene) || (link != 0 && doc.linkOf(t, s) == link))
            && engine.requestedPianoRollClip[static_cast<std::size_t>(t)].load() == s) publishClip(t, s);
    return true;
}

bool ProjectController::applyRemoveClipAudioCommand(int track, int scene) {
    if (!canEditMidiClips() || session_clip::removeAudioRefusal(doc,track,scene).isNotEmpty()) return false;
    if (!doc.clip(track,scene).isAudioClip()) return true;
    const auto link = doc.linkOf(track,scene);
    if (!session_clip::removeAudio(doc,track,scene)) return false;
    const bool shared = doc.linkOf(track,scene) == link;
    for (int s = 0; s < doc.sceneCount(); ++s) for (int t = 0; t < doc.trackCount(); ++t)
        if (((t == track && s == scene) || (shared && doc.linkOf(t,s) == link))
            && engine.requestedPianoRollClip[static_cast<std::size_t>(t)].load() == s) publishClip(t,s);
    return true;
}

void ProjectController::save(std::function<void(bool)> done) {
    if (projectFile.existsAsFile()) writeProject(projectFile, false, std::move(done));
    else chooseSavePath(false, std::move(done));
}

void ProjectController::chooseSavePath(bool portable, std::function<void(bool)> done) {
    projectFileChooser = std::make_unique<juce::FileChooser>("Save Alien Studio session",
        projectFile.getParentDirectory().exists()
            ? projectFile : juce::File::getSpecialLocation(juce::File::userDocumentsDirectory)
                .getChildFile("AlienStudioSession.alienstudio"), "*.alienstudio");
    std::weak_ptr<int> token = alive;
    projectFileChooser->launchAsync(juce::FileBrowserComponent::saveMode
        | juce::FileBrowserComponent::canSelectFiles | juce::FileBrowserComponent::warnAboutOverwriting,
        [this, token, portable, done](const juce::FileChooser& chooser) {
            if (token.lock() == nullptr) return;
            if (chooser.getResult() != juce::File{}) writeProject(chooser.getResult(), portable, done);
            else if (done) done(false);
        });
}

void ProjectController::chooseProjectToOpen() {
    projectFileChooser = std::make_unique<juce::FileChooser>("Open Alien Studio session",
        projectFile.getParentDirectory().exists() ? projectFile : juce::File{}, "*.alienstudio");
    std::weak_ptr<int> token = alive;
    openPreview = std::make_unique<project_preview::OpenDialogPreview>();
    openPreview->play = [this](const std::vector<float>& left, const std::vector<float>& right, double rate) {
        engine.samplePreview.request(left.data(), right.data(), static_cast<int>(left.size()), rate);
    };
    openPreview->stop = [this] { engine.samplePreview.stop(); };
    projectFileChooser->launchAsync(juce::FileBrowserComponent::openMode
        | juce::FileBrowserComponent::canSelectFiles,
        [this, token](const juce::FileChooser& chooser) {
            if (token.lock() == nullptr) return;
            engine.samplePreview.stop();
            if (chooser.getResult().existsAsFile()) openProject(chooser.getResult());
        }, openPreview.get());
}

void ProjectController::chooseAudioFile(std::function<void(const juce::File&)> chosen) {
    audioFileChooser = std::make_unique<juce::FileChooser>("Import audio clip", juce::File{}, audio_import::wildcard);
    std::weak_ptr<int> token = alive;
    audioFileChooser->launchAsync(juce::FileBrowserComponent::openMode
        | juce::FileBrowserComponent::canSelectFiles,
        [token, chosen = std::move(chosen)](const juce::FileChooser& chooser) {
            if (token.lock() != nullptr && chooser.getResult().existsAsFile())
                chosen(chooser.getResult());
        });
}

bool ProjectController::snapshotSession(SessionProjectData& out) {
    if (busy) return false;
    if (onBeforeSnapshot) onBeforeSnapshot();
    for (int t = 0; t < doc.trackCount(); ++t) trackSettingsEdited(t);
    for (int r = 0; r < maxReturns; ++r) returnSettingsEdited(r);
    for (int b = 0; b < maxBuses; ++b) busSettingsEdited(b);
    masterGainEdited();
    out = toProjectData(doc);
    if (out.valid()) return true;
    const auto reason = describeInvalidSession(doc);
    status("Could not export: " + reason, reason);
    return false;
}

void ProjectController::writeForeignProject(const juce::File& file, SessionProjectData data, foreign_export::PluginIdentities plugins,
                                            std::function<void(const juce::StringArray&, const juce::String&)> done) {
    if (busy) return;
    setBusy(true);
    status("Exporting " + file.getFileName() + ui8("\xe2\x80\xa6"), {});
    std::weak_ptr<int> token = alive;
    std::function<juce::ThreadPoolJob::JobStatus()> job = [this, token, file, data = std::move(data), plugins = std::move(plugins), done] {
        juce::StringArray notes;
        juce::String error;
        foreign_export::write(data, file, plugins, notes, error);
        juce::MessageManager::callAsync([this, token, file, notes, error, done] {
            if (token.lock() == nullptr) return;
            setBusy(false);
            status(error.isEmpty() ? "Exported " + file.getFileName() : "Export failed: " + error, error);
            if (done) done(notes, error);
        });
        return juce::ThreadPoolJob::jobHasFinished;
    };
    pool.addJob(std::move(job));
}

void ProjectController::writeProject(juce::File file, bool portable, std::function<void(bool)> done) {
    if (busy) { if (done) done(false); return; }
    if (onBeforeSnapshot) onBeforeSnapshot();
    for (int t = 0; t < doc.trackCount(); ++t) trackSettingsEdited(t);
    for (int r = 0; r < maxReturns; ++r) returnSettingsEdited(r);
    for (int b = 0; b < maxBuses; ++b) busSettingsEdited(b);
    masterGainEdited();
    const auto project = projectToWrite();

    if (!project.valid()) {
        const auto reason = describeInvalidSession(doc);
        status("Could not save: " + reason, reason);
        if (done) done(false);
        return;
    }
    history.breakCoalescing();
    const auto savingId = history.currentId();
    const auto target = file.hasFileExtension("alienstudio") ? file : file.withFileExtension("alienstudio");
    const bool keepVersion = !portable && keepsVersionHistory();
    const bool backUp = !portable && backupFolder() != juce::File{};
    setBusy(true);
    status(portable ? ui8("Collecting audio\xe2\x80\xa6") : ui8("Saving project\xe2\x80\xa6"), {});
    std::weak_ptr<int> token = alive;
    std::function<juce::ThreadPoolJob::JobStatus()> job = [this, token, target, project, portable, keepVersion, savingId, done, backUp] {
        auto saved = std::make_shared<SessionProjectData>();
        juce::String error, versionError;
        const bool success = writeSessionProjectFile(target, project, portable, *saved, error);
        // CLOUD-01: a version that cannot be kept is reported, but the save itself stands.
        if (success && keepVersion) keepProjectVersion(target, project, versionError);
        juce::MessageManager::callAsync([this, token, target, success, saved, project, error, versionError, savingId, done, backUp] {
            if (token.lock() == nullptr) return;
            setBusy(false);
            if (!success) { status("Save failed: " + error, error); if (done) done(false); return; }
            // Relocate every matching reference, including undo/redo and
            // edits made while saving. Track indices can change during IO.
            std::map<juce::String, juce::String> relocated;
            for (int scene = 0; scene < project.sceneCount(); ++scene)
                for (int track = 0; track < project.trackCount(); ++track) {
                    const auto& old = project.clips[scene][track].audioFilePath;
                    const auto& written = saved->clips[scene][track].audioFilePath;
                    if (old.isNotEmpty() && written.isNotEmpty())
                        relocated[old] = resolveProjectAudio(target, written).getFullPathName();
                }
            for (std::size_t p = 0; p < project.sessionPlaylists.size(); ++p)   // clips in parked playlists
                for (std::size_t s = 0; s < project.sessionPlaylists[p].column.size(); ++s) {
                    const auto& old = project.sessionPlaylists[p].column[s].audioFilePath;
                    if (old.isNotEmpty()) relocated[old] = resolveProjectAudio(target, saved->sessionPlaylists[p].column[s].audioFilePath).getFullPathName();
                }
            for (int t = 0; t < project.trackCount(); ++t) for (int pad = 0; pad < drumPadCount; ++pad)
                if (project.drumPaths[t][pad].isNotEmpty())
                    relocated[project.drumPaths[t][pad]] = resolveProjectAudio(target, saved->drumPaths[t][pad]).getFullPathName();
            if (project.scoring.videoPath.isNotEmpty())
                relocated[project.scoring.videoPath] = resolveProjectAudio(target, saved->scoring.videoPath).getFullPathName();
            std::map<std::string, std::string> relocatedRack;
            for (int c = 0; c < project.channelRack.channelCount; ++c) {
                const auto old = project.channelRack.info[static_cast<std::size_t>(c)].files();
                const auto written = saved->channelRack.info[static_cast<std::size_t>(c)].files();
                for (std::size_t k = 0; k < old.size() && old.size() == written.size(); ++k)
                    relocatedRack[old[k]] = resolveProjectAudio(target, juce::String::fromUTF8(written[k].c_str(), static_cast<int>(written[k].size()))).getFullPathName().toStdString();
            }
            for (const auto& [from, to] : relocatedRack)   // the decoded audio follows its new path
                if (auto clip = rackAudio.find(from); clip != rackAudio.end() && rackAudio.find(to) == rackAudio.end()) rackAudio[to] = clip->second;
            auto relocate = [&](ProjectDocument& document) {
                for (int c = 0; c < document.channelRack.channelCount; ++c)
                    document.channelRack.info[static_cast<std::size_t>(c)].moveFiles([&](const std::string& path) {
                        const auto found = relocatedRack.find(path);
                        return found != relocatedRack.end() ? found->second : path;
                    });
                if (auto found = relocated.find(document.scoring.videoPath); found != relocated.end()) document.scoring.videoPath = found->second;
                for (auto& track : document.tracks) for (auto& path : track.drumPaths)
                    if (auto found = relocated.find(path); found != relocated.end()) path = found->second;
                for (auto& [id, media] : document.media)   // a file moved, not new content
                    if (auto found = relocated.find(media.filePath); found != relocated.end())
                        media.filePath = found->second;
            };
            relocate(doc);
            history.relocateMedia(relocate);
            projectFile = target;
            recordRecentProject(target);
            savedId = savingId;
            if (!isDirty()) discardRecovery();
            setVersionChanges({});   // the file now has this computer's versions
            if (versionError.isNotEmpty())
                status("Saved " + target.getFileName() + juce::String(juce::CharPointer_UTF8(" \xe2\x80\x94 could not keep a version: ")) + versionError, target.getFullPathName());
            else status("Saved " + target.getFileName(), target.getFullPathName());
            historyChanged();
            if (backUp) queueBackup(target, versionError.isEmpty() ? BackupSays::afterSave : BackupSays::onlyProblems);   // keeps that message
            if (done) done(true);
        });
        return juce::ThreadPoolJob::jobHasFinished;
    };
    pool.addJob(std::move(job));
}

void ProjectController::openProject(const juce::File& file, bool recovered) {
    if (!recovered && !openingTemplate && openingVersionOf == juce::File{} && project_sharing::isSnapshotFile(file)) {
        openSharedSnapshot(file);
        return;
    }
    beginProjectOpen(file, recovered, false);
}

void ProjectController::beginProjectOpen(const juce::File& file, bool recovered, bool shared) {
    if (busy) return;
    setBusy(true);
    status(ui8("Opening project\xe2\x80\xa6"), {});
    std::weak_ptr<int> token = alive;
    std::function<juce::ThreadPoolJob::JobStatus()> job = [this, token, file, recovered, shared] {
        auto result = std::make_shared<LoadResult>(loadProjectFile(file, shared));
        juce::MessageManager::callAsync([this, token, file, result, recovered, shared] {
            if (token.lock() != nullptr) finishLoad(file, *result, recovered, shared);
        });
        return juce::ThreadPoolJob::jobHasFinished;
    };
    pool.addJob(std::move(job));
}

void ProjectController::chooseForeignProject(juce::Array<juce::PluginDescription> known) {
    projectFileChooser = std::make_unique<juce::FileChooser>("Import a project from another DAW",
        projectFile.getParentDirectory(), foreign_import::wildcard);
    std::weak_ptr<int> token = alive;
    projectFileChooser->launchAsync(juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles,
        [this, token, known = std::move(known)](const juce::FileChooser& chooser) {
            if (token.lock() != nullptr && chooser.getResult().existsAsFile()) openForeignProject(chooser.getResult(), known);
        });
}

void ProjectController::openForeignProject(const juce::File& file, juce::Array<juce::PluginDescription> known) {
    if (busy) return;
    setBusy(true);
    status(ui8("Importing project\xe2\x80\xa6"), {});
    std::weak_ptr<int> token = alive;
    std::function<juce::ThreadPoolJob::JobStatus()> job = [this, token, file, known = std::move(known)] {
        auto built = foreign_import::load(file, known);
        auto result = std::make_shared<LoadResult>();
        result->imported = true;
        result->error = built.error;
        result->importNotes = built.notes;
        if (built.error.isEmpty()) {
            result->project = std::move(built.project);
            loadProjectMedia(file, *result);
        }
        juce::MessageManager::callAsync([this, token, file, result] {
            if (token.lock() != nullptr) finishLoad(file, *result, false, false);
        });
        return juce::ThreadPoolJob::jobHasFinished;
    };
    pool.addJob(std::move(job));
}

void ProjectController::chooseProjectToImportFrom(ImportSourceReady done) {
    if (!canEditMidiClips()) return;
    projectFileChooser = std::make_unique<juce::FileChooser>("Import tracks from an Alien Studio project",
        projectFile.getParentDirectory(), "*.alienstudio");
    std::weak_ptr<int> token = alive;
    projectFileChooser->launchAsync(juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles,
        [this, token, done](const juce::FileChooser& chooser) {
            if (token.lock() != nullptr && chooser.getResult().existsAsFile()) loadImportSource(chooser.getResult(), done);
        });
}

void ProjectController::loadImportSource(const juce::File& file, ImportSourceReady done) {
    if (busy) return;
    setBusy(true);
    status(ui8("Reading project\xe2\x80\xa6"), {});
    std::weak_ptr<int> token = alive;
    std::function<juce::ThreadPoolJob::JobStatus()> job = [this, token, file, done = std::move(done)] {
        auto result = std::make_shared<LoadResult>(loadProjectFile(file, false));
        juce::MessageManager::callAsync([this, token, file, result, done] {
            if (token.lock() == nullptr) return;
            setBusy(false);
            if (result->error.isNotEmpty()) { done(nullptr, result->error); return; }
            auto loaded = std::make_shared<ProjectDocument>(fromProjectData(result->project));
            auto request = std::make_shared<project_import::Request>();
            for (int s = 0; s < loaded->sceneCount(); ++s)
                for (int t = 0; t < loaded->trackCount(); ++t) {
                    auto clip = loaded->clip(t, s);
                    if (clip.audioFilePath.isEmpty()) continue;
                    const auto resolved = resolveProjectAudio(file, clip.audioFilePath);
                    if (resolved != juce::File{}) {
                        clip.audioFilePath = resolved.getFullPathName();
                        clip.audioFileName = resolved.getFileName();
                    } else clip.audioFileName = MissingMedia::fileNameOf(clip.audioFilePath);
                    const auto cell = static_cast<std::size_t>(s * loaded->trackCount() + t);
                    clip.audio = result->audio[cell];
                    if (const auto pitched = result->pitchRenders.find(cell); pitched != result->pitchRenders.end())
                        clip.audioPitchRender = pitched->second;
                    loaded->setClip(t, s, clip, true);
                    if (result->audio[cell] != nullptr) request->streams.push_back(result->audio[cell]);
                }
            for (int t = 0; t < loaded->trackCount(); ++t) for (int p = 0; p < drumPadCount; ++p) {
                auto& track = loaded->tracks[static_cast<std::size_t>(t)];
                if (result->drums[static_cast<std::size_t>(t)][static_cast<std::size_t>(p)])
                    track.drumAssets.edit(static_cast<std::size_t>(p)) = result->drums[static_cast<std::size_t>(t)][static_cast<std::size_t>(p)];
                if (track.drumPaths[static_cast<std::size_t>(p)].isNotEmpty()) {
                    const auto resolved = resolveProjectAudio(file, track.drumPaths[static_cast<std::size_t>(p)]);
                    if (resolved != juce::File{}) track.drumPaths.edit(static_cast<std::size_t>(p)) = resolved.getFullPathName();
                }
            }
            request->source = loaded;
            done(request, {});
        });
        return juce::ThreadPoolJob::jobHasFinished;
    };
    pool.addJob(std::move(job));
}

bool ProjectController::applyImportTracksCommand(const project_import::Request& request) {
    if (!canEditMidiClips()) return false;
    {
        object_ids::PreviewScope identities;
        auto candidate = doc;
        if (project_import::apply(candidate, request).isNotEmpty()) return false;
    }
    if (!prepareEngineTracks(doc.trackCount() + static_cast<int>(request.tracks.size()), "Could not import the tracks")) return false;
    if (beforeStructureEdit) beforeStructureEdit();
    auto next = doc;   // with any freshly captured plugin state
    if (project_import::apply(next, request).isNotEmpty()) return false;
    const auto savedBytes = retainedBytes, savedSize = retained.size();
    for (const auto& clip : project_import::audio(request))
        if (!retain(clip)) { retained.resize(savedSize); retainedBytes = savedBytes; return false; }
    for (const auto& stream : request.streams) registerStream(stream);
    const int first = doc.trackCount();
    doc = std::move(next);
    for (int t = first; t < doc.trackCount(); ++t) publishStop(static_cast<std::size_t>(t));
    pushDocumentToEngine();
    notifyDocumentRestored();   // the host loads the imported plugins
    return true;
}

std::optional<session_audio_import::Plan> ProjectController::prepareAudioImport(const juce::File& file,int track,int scene,bool emptyOnly) const {
    if(!canEditMidiClips())return {};
    return session_audio_import::prepare(doc,file,track,scene,emptyOnly);
}

bool ProjectController::applyImportAudioCommand(const session_audio_import::Prepared& prepared) {
    if(!canEditMidiClips())return false;
    auto candidate=doc;
    if(session_audio_import::apply(candidate,prepared).isNotEmpty() || !retain(prepared.decoded.clip))return false;
    const auto [track,scene]=session_audio_import::resolve(doc,prepared.plan);
    doc=std::move(candidate);
    const auto link=doc.linkOf(track,scene);
    for(int s=0;s<doc.sceneCount();++s)for(int t=0;t<doc.trackCount();++t)
        if(((t==track && s==scene) || (link && doc.linkOf(t,s)==link))
            && engine.requestedPianoRollClip[static_cast<std::size_t>(t)].load()==s)publishClip(t,s);
    return true;
}

void ProjectController::decodeAudioImport(session_audio_import::Plan plan,std::function<void(const session_audio_import::Prepared&)> done) {
    setBusy(true);
    importStatus(ui8("Loading audio\xe2\x80\xa6"),plan.file.getFullPathName());
    std::weak_ptr<int> token=alive;
    std::function<juce::ThreadPoolJob::JobStatus()> job=[this,token,plan=std::move(plan),done=std::move(done)] {
        auto prepared=std::make_shared<session_audio_import::Prepared>(session_audio_import::Prepared{plan,importSessionAudioClip(plan.file)});
        juce::MessageManager::callAsync([this,token,prepared,done] {
            if(token.lock()){setBusy(false);done(*prepared);}
        });
        return juce::ThreadPoolJob::jobHasFinished;
    };
    pool.addJob(std::move(job));
}

void ProjectController::audioImportFinished(const session_audio_import::Prepared& prepared,const juce::String& refused) {
    const auto path=prepared.plan.file.getFullPathName();
    if(refused.isNotEmpty()){importStatus(refused,path);return;}
    importStatus("Imported "+prepared.plan.file.getFileName(),path);
    const auto [track,scene]=session_audio_import::resolve(doc,prepared.plan);
    if(onClipContentChanged)onClipContentChanged(track,scene);
}

bool ProjectController::canImportBrowserSample(int track, int scene, bool song) const {
    return !busy && !isRecording() && engine.recording.phase.load() == RecordControls::idle
        && doc.isValidCell(track, scene) && !isTrackFrozen(track) && (song || !doc.cellClip(track, scene));
}

void ProjectController::decodeSongSample(const juce::File& file, int track, std::function<void(std::shared_ptr<SessionAudioClip>)> done) {
    if (busy || isRecording() || engine.recording.phase.load() != RecordControls::idle || track < 0 || track >= doc.trackCount() || isTrackFrozen(track)) return;
    setBusy(true); importStatus("Loading sample...", file.getFullPathName());
    std::weak_ptr<int> token = alive;
    pool.addJob([this, token, file, done = std::move(done)] {
        auto result = std::make_shared<AudioClipImportResult>(importSessionAudioClip(file));
        juce::MessageManager::callAsync([this, token, file, done, result] {
            if (!token.lock()) return;
            setBusy(false);
            if (!result->clip) { importStatus(result->error, file.getFullPathName()); return; }
            done(result->clip);
        });
    });
}

void ProjectController::splitStereoClip(std::uint32_t id, const juce::File& folder, std::function<void(const juce::String&)> done) {
    if (busy || isRecording() || engine.recording.phase.load() != RecordControls::idle) { done("Stop recording before splitting a clip."); return; }
    if (const auto why = stereo_split::refusal(doc, id); why.isNotEmpty()) { done(why); return; }
    const auto& region = *doc.timeline.find(id);
    auto source = doc.placementContent(region).audio;
    const auto base = juce::File::createLegalFileName(doc.tracks[static_cast<std::size_t>(region.row)].name);
    const auto tag = juce::Uuid().toString().substring(0, 8);
    stereo_split::Request request{id, {folder.getChildFile(base + " L-" + tag + ".wav"), folder.getChildFile(base + " R-" + tag + ".wav")}, {}};
    setBusy(true);
    std::weak_ptr<int> token = alive;
    pool.addJob([this, token, source, request, done = std::move(done)] {
        auto result = std::make_shared<stereo_split::Request>(request);
        juce::String error;
        if (const auto made = request.files[0].getParentDirectory().createDirectory(); made.failed()) error = made.getErrorMessage();
        for (std::size_t side = 0; side < 2 && error.isEmpty(); ++side)
            if (stereo_split::writeChannel(result->files[side], *source, static_cast<int>(side), error)) {
                auto loaded = importSessionAudioClip(result->files[side]);
                result->clips[side] = loaded.clip;
                if (!loaded.clip) error = loaded.error;
            }
        juce::MessageManager::callAsync([this, token, done, result, error] {
            if (!token.lock()) return;
            setBusy(false);
            done(error.isNotEmpty() ? error : commitStereoSplit(*result));
        });
    });
}

juce::String ProjectController::commitStereoSplit(const stereo_split::Request& request) {
    {
        object_ids::PreviewScope identities;
        auto trial = doc;
        if (const auto why = stereo_split::apply(trial, request); why.isNotEmpty()) return why;
    }
    if (request.clips[0]->decodedBytes() + request.clips[1]->decodedBytes() > availableAudioBytes()) return "Session audio storage is full (512 MiB limit)";
    if (!prepareEngineTracks(doc.trackCount() + 2, "Could not add the split tracks")) return "Could not add the split tracks.";
    if (beforeStructureEdit) beforeStructureEdit();
    auto next = doc;
    if (const auto why = stereo_split::apply(next, request); why.isNotEmpty()) return why;
    if (!retain(request.clips[0]) || !retain(request.clips[1])) return "Session audio storage is full (512 MiB limit)";
    doc = std::move(next);
    publishStop(static_cast<std::size_t>(doc.trackCount() - 2));
    publishStop(static_cast<std::size_t>(doc.trackCount() - 1));
    pushDocumentToEngine();
    commit("Split stereo into two mono tracks");
    notifyDocumentRestored();
    return {};
}

void ProjectController::separateStemsClip(std::uint32_t id, std::function<StemFiles(const juce::File&)> separate,
                                          std::function<void(const juce::String&)> done) {
    if (busy || isRecording() || engine.recording.phase.load() != RecordControls::idle) { done("Stop recording before separating a clip."); return; }
    if (const auto why = stem_tracks::refusal(doc, id); why.isNotEmpty()) { done(why); return; }
    const juce::File source(doc.placementContent(*doc.timeline.find(id)).audioFilePath);
    setBusy(true);
    std::weak_ptr<int> token = alive;
    pool.addJob([this, token, id, source, separate = std::move(separate), done = std::move(done)] {
        auto made = separate(source);
        auto request = std::make_shared<stem_tracks::Request>();
        request->region = id;
        request->files = made.files;
        juce::String error = made.error;
        for (std::size_t stem = 0; stem < request->files.size() && error.isEmpty() && !made.cancelled; ++stem) {
            auto loaded = importSessionAudioClip(request->files[stem]);
            request->clips[stem] = loaded.clip;
            if (!loaded.clip) error = loaded.error;
        }
        juce::MessageManager::callAsync([this, token, done, request, error, cancelled = made.cancelled] {
            if (!token.lock()) return;
            setBusy(false);
            if (cancelled) done("Stem separation cancelled.");
            else done(error.isNotEmpty() ? error : commitStemTracks(*request));
        });
    });
}

juce::String ProjectController::commitStemTracks(const stem_tracks::Request& request) {
    {
        object_ids::PreviewScope identities;
        auto trial = doc;
        if (const auto why = stem_tracks::apply(trial, request); why.isNotEmpty()) return why;
    }
    std::size_t needed = 0;
    for (const auto& clip : request.clips) needed += clip->decodedBytes();
    if (needed > availableAudioBytes()) return "Session audio storage is full (512 MiB limit)";
    const int added = static_cast<int>(request.clips.size());
    if (!prepareEngineTracks(doc.trackCount() + added, "Could not add the stem tracks")) return "Could not add the stem tracks.";
    if (beforeStructureEdit) beforeStructureEdit();
    auto next = doc;
    if (const auto why = stem_tracks::apply(next, request); why.isNotEmpty()) return why;
    for (const auto& clip : request.clips)
        if (!retain(clip)) return "Session audio storage is full (512 MiB limit)";
    doc = std::move(next);
    for (int side = 1; side <= added; ++side) publishStop(static_cast<std::size_t>(doc.trackCount() - side));
    pushDocumentToEngine();
    commit("Separate stems into tracks");
    notifyDocumentRestored();
    return {};
}

bool ProjectController::applySongAudioImport(const song_audio_import::Request& request) {
    if (busy || isRecording() || engine.recording.phase.load() != RecordControls::idle) return false;
    auto candidate = doc;
    if (song_audio_import::apply(candidate, request).isNotEmpty()) return false;
    if (candidate.sceneCount() != doc.sceneCount() && beforeStructureEdit) beforeStructureEdit();
    if (!retain(request.clip)) return false;
    doc = std::move(candidate);
    return true;
}

void ProjectController::songSampleImported(const juce::File& file, const juce::String& error) {
    if (error.isNotEmpty()) { importStatus(error, {}); return; }
    importStatus("Imported " + file.getFileName() + " to Song", file.getFullPathName());
    notifyDocumentRestored();
}

std::shared_ptr<ArrangementPlayback> ProjectController::captureArrangement() const {
    auto song = std::make_shared<ArrangementPlayback>();
    song->timeline = doc.timeline; song->timeline.tempo = doc.bpm;
    for (int s = 0; s < doc.sceneCount(); ++s) for (int t = 0; t < doc.trackCount(); ++t) {
        // An offline audio clip stays silent; it must not fall back to playing stray notes.
        const auto clip = doc.clip(t, s);
        if (!clip.audioOffline()) song->clips[s][t].pattern = clip.pattern;   // shared, not copied
        song->clips[s][t].audio = clip.playbackAudio().get();
    }
    for (const auto id : doc.placementClips()) song->placements.push_back({id, {doc.contentOf(alien::library::ClipId{id}).pattern, nullptr}});
    song->macros = automation_edit::macroPlayback(doc);
    song->channelLanes = automation_edit::channelPlayback(doc);
    song->lfos = automation_edit::macroLfoPlayback(doc);
    for (int t = 0; t < doc.trackCount(); ++t) {
        const auto& settings = doc.tracks[static_cast<std::size_t>(t)].settings;
        if (settings.instrument == 0) song->follow[static_cast<std::size_t>(t)] = settings.follow;   // drum kits are not moved
    }
    return song;
}

bool ProjectController::songDiffersFromPublished() const {
    if (!published.known || (published.bpm != doc.bpm && std::any_of(doc.timeline.regions.begin(),doc.timeline.regions.end(),[](const auto& r){return !r.warp.empty() || r.pitchShifted();})) || published.tracks != doc.trackCount() || published.scenes != doc.sceneCount()
        || !published.timeline.playbackEquals(doc.timeline)) return true;
    bool following = false;
    for (int t = 0; t < doc.trackCount(); ++t) {
        const auto& settings = doc.tracks[static_cast<std::size_t>(t)].settings;
        const auto follow = settings.instrument == 0 ? settings.follow : nullptr;
        if (published.follow.size() != static_cast<std::size_t>(doc.trackCount()) || published.follow[static_cast<std::size_t>(t)] != follow) return true;
        following |= follow != nullptr;
    }
    if (following && published.timeline.chords != doc.timeline.chords) return true;
    std::size_t index = 0;
    for (int s = 0; s < doc.sceneCount(); ++s)
        for (int t = 0; t < doc.trackCount(); ++t, ++index) {
            const auto& clip = doc.clip(t, s);
            if (published.patterns[index] != clip.pattern || published.audio[index] != clip.playbackAudio()) return true;
        }
    const auto ids = doc.placementClips();
    if (ids.size() != published.placements.size()) return true;
    for (std::size_t i = 0; i < ids.size(); ++i)
        if (published.placements[i] != doc.contentOf(alien::library::ClipId{ids[i]}).pattern) return true;
    if (!doc.timeline.macroLanes.empty() || !published.macros.empty())
        if (automation_edit::macroPlayback(doc) != published.macros) return true;
    if (automation_edit::macroLfoPlayback(doc) != published.lfos) return true;
    if (automation_edit::channelPlayback(doc) != published.channelLanes) return true;
    return false;
}

void ProjectController::rememberPublishedSong() {
    published.known = true; published.bpm = doc.bpm;
    published.timeline = doc.timeline;
    published.tracks = doc.trackCount();
    published.scenes = doc.sceneCount();
    published.patterns.clear(); published.audio.clear();
    for (int s = 0; s < doc.sceneCount(); ++s)
        for (int t = 0; t < doc.trackCount(); ++t) {
            published.patterns.push_back(doc.clip(t, s).pattern);
            published.audio.push_back(doc.clip(t, s).playbackAudio());
        }
    published.placements.clear();
    for (const auto id : doc.placementClips()) published.placements.push_back(doc.contentOf(alien::library::ClipId{id}).pattern);
    published.macros = automation_edit::macroPlayback(doc);
    published.channelLanes = automation_edit::channelPlayback(doc);
    published.lfos = automation_edit::macroLfoPlayback(doc);
    published.follow.clear();
    for (int t = 0; t < doc.trackCount(); ++t) {
        const auto& settings = doc.tracks[static_cast<std::size_t>(t)].settings;
        published.follow.push_back(settings.instrument == 0 ? settings.follow : nullptr);
    }
}

void ProjectController::publishArrangement() {
    if (warpWorkActive) return;
    if (!songDiffersFromPublished()) { if(!warpWorkActive)engine.arrangementPreparing.store(false); return; }
    auto song = captureArrangement();
    const bool warped = std::any_of(song->timeline.regions.begin(), song->timeline.regions.end(), [](const auto& r) { return r.needsWarpCache(); });
    const auto turnStreamsRound = [this](ArrangementPlayback& playback) {   // WARP-04: reversed and looped disk clips
        for (auto& file : streamedClipViews.apply(playback)) engine.retainDiskAudioSource(std::move(file));
    };
    if (!warped) { turnStreamsRound(*song); if(decorateSong)decorateSong(*song); if (engine.arrangementMailbox.publish(song)) rememberPublishedSong(); engine.arrangementPreparing.store(false); return; }
    // The document is committed immediately; edits wait while a private cache
    // is rendered. Never publish mismatched tempo/audio or do DSP in the GUI.
    engine.arrangementPreparing.store(true); engine.playing.store(false);
    setBusy(true); warpWorkActive=true; warpCancelled.store(false);
    status("Preparing warped audio...", "Press Play when ready; Escape cancels preparation.");
    const auto revision=history.currentId();
    std::weak_ptr<int> token = alive;
    std::function<juce::ThreadPoolJob::JobStatus()> job = [this, token, song, revision, turnStreamsRound] {
        juce::String error;
        bool ok = false;
        try { ok = prepareArrangementWarps(*song, warpCancelled, error); }
        catch (...) { error = "Not enough resources to render warped audio."; }
        juce::MessageManager::callAsync([this, token, song, ok, error, revision, turnStreamsRound] {
            if (!token.lock()) return;
            if(history.currentId()!=revision && !warpCancelled.load()) {
                warpWorkActive=false;setBusy(false);published.known=false;publishArrangement();return;
            }
            // MIDI edits may update a shared clip during a gesture before
            // its commit. Include those latest notes in the completed song.
            const auto current=captureArrangement();song->clips=current->clips;song->placements=current->placements;song->macros=current->macros;
            const bool cancelled=warpCancelled.load();
            const bool ready=ok && !cancelled;
            const juce::String problem=cancelled?"Warp preparation cancelled; markers kept. Use Rebuild warped audio to retry.":error;
            if (ready) {
                for (const auto& w : song->warped) engine.retainDiskAudioSource(w.owner->streamSource);
            } else {
                // A failed warp is silent, never silently played unstretched.
                for (auto& r : song->timeline.regions) if (r.needsWarpCache() || std::any_of(song->warped.begin(),song->warped.end(),[&](const auto& w){return w.id==r.id;})) {r.muted = true;r.warp.clear();r.transpose=0;r.detune=0;}
            }
            turnStreamsRound(*song);
            if(decorateSong)decorateSong(*song);
            if (!engine.arrangementMailbox.publish(song)) {
                warpWorkActive=false;setBusy(false);status("Warp playback snapshot was rejected; Undo or rebuild before playing.",{});return;
            }
            rememberPublishedSong();
            warpWorkActive=false;
            engine.arrangementPreparing.store(false, std::memory_order_release);
            setBusy(false);
            status(ready ? "Warped audio ready" : "Warp render failed: " + problem, problem);
        });
        return juce::ThreadPoolJob::jobHasFinished;
    };
    pool.addJob(std::move(job));
}

void ProjectController::detectRegionTransients(std::uint32_t id,WarpFound found) {
    const auto* r=doc.timeline.find(id);
    if(busy || isRecording() || engine.recording.phase.load()!=RecordControls::idle || !r || r->warp.empty() || !doc.isValidCell(r->row,r->source))return;
    const auto audio=doc.clip(r->row,r->source).audio;if(!audio)return;
    const auto map=r->warp;setBusy(true);warpWorkActive=true;warpCancelled.store(false);status("Detecting transients...","Escape cancels analysis.");
    std::weak_ptr<int> token=alive;
    std::function<juce::ThreadPoolJob::JobStatus()> job=[this,token,id,audio,map,found=std::move(found)] {
        juce::String error;std::vector<timeline::WarpMarker> result;
        try {result=detectWarpTransients(*audio,map,warpCancelled,error);}catch(...){error="Transient analysis failed.";}
        juce::MessageManager::callAsync([this,token,id,result=std::move(result),error,found] {
            if(!token.lock())return;warpWorkActive=false;setBusy(false);
            if(warpCancelled.load()){status("Transient analysis cancelled",{});return;}
            if(result.size()>2 && error.isEmpty()){if(found)found(id,result);}
            else status(error.isEmpty()?"No additional transients found":error,{});
        });return juce::ThreadPoolJob::jobHasFinished;
    };pool.addJob(std::move(job));
}

std::optional<std::vector<timeline::WarpMarker>> ProjectController::fittedWarp(std::uint32_t id) const {
    const auto* r = doc.timeline.find(id);
    if (!r || r->isPattern() || !r->warp.empty() || !doc.isValidCell(r->row,r->source)) return std::nullopt;
    const auto audio=doc.clip(r->row,r->source).audio;
    if (!audio || audio->sampleRate <= 0) return std::nullopt;
    const double end=static_cast<double>(audio->frames)/audio->sampleRate;
    if (r->audioOffset >= end || r->offset > timeline::maxLength-r->length) return std::nullopt;
    return std::vector<timeline::WarpMarker>{{r->offset,r->audioOffset},{r->offset+r->length,end}};
}

std::int64_t ProjectController::naturalLength(int row, int source, std::int64_t start) const {
    return song_clip::naturalLength(doc, row, source, start);
}

bool ProjectController::applyNewSongClip(int row, std::int64_t start, std::uint32_t* idOut) {
    if (busy) return false;
    auto candidate = doc;
    if (song_placement::newClip(candidate, row, start, idOut).isNotEmpty()) return false;
    if (candidate.sceneCount() != doc.sceneCount() && beforeStructureEdit) beforeStructureEdit();
    doc = std::move(candidate);
    return true;
}

bool ProjectController::applyHarmonicMidiCommand(const song_placement::HarmonicMidi& edit) {
    return canEditMidiClips() && song_placement::applyHarmonicMidi(doc, edit).isEmpty();
}

bool ProjectController::applyRecordedTakesCommand(const recorded_take::Prepared& prepared) {
    if (!canEditMidiClips() || recorded_take::audioBytes(prepared)>availableAudioBytes()) return false;
    // Validate all clips/placements and budget before capture or retention.
    // A valid streamed clip's source was checked by the reducer too.
    auto candidate=doc;
    {
        object_ids::PreviewScope identities;
        if (recorded_take::apply(candidate,prepared).isNotEmpty()) return false;
    }
    if (candidate.sceneCount()!=doc.sceneCount() && beforeStructureEdit) beforeStructureEdit();
    candidate=doc; // the host may have captured dirty plugin state
    if (recorded_take::apply(candidate,prepared).isNotEmpty()) return false;
    const auto savedBytes=retainedBytes, savedSize=retained.size();
    std::set<const SessionAudioClip*> seen;
    retained.reserve(retained.size()+prepared.takes.size());
    for (const auto& take : prepared.takes) if (take.clip && seen.insert(take.clip.get()).second && !retain(take.clip)) {   // a MIDI take has no audio
        retained.resize(savedSize); retainedBytes=savedBytes;
        return false;
    }
    doc=std::move(candidate);
    return true;
}

bool ProjectController::isTrackFrozen(int track) const noexcept {
    return track>=0 && track<doc.trackCount() && doc.tracks[static_cast<std::size_t>(track)].settings.frozen();
}

bool ProjectController::anyFrozenTrack() const noexcept {
    for(const auto& track:doc.tracks) if(track.settings.frozen())return true;
    return false;
}

juce::String ProjectController::freezeRefusal(int track) const {
    if (!canEditMidiClips()) return "Finish the current operation before freezing.";
    return freeze_edit::freezeRefusal(doc, track);
}

bool ProjectController::applyFreezeTrackCommand(const freeze_edit::Install& edit) {
    if (!canEditMidiClips()) return false;
    auto candidate = doc;
    if (freeze_edit::install(candidate, edit, ToneEngine::audioClipLevel).isNotEmpty() || !retain(edit.audio)) return false;
    doc = std::move(candidate);
    pushDocumentToEngine();
    return true;
}

bool ProjectController::applyFlattenCommand(int track) {
    if (!canEditMidiClips() || freeze_edit::flatten(doc, track).isNotEmpty()) return false;
    pushDocumentToEngine();
    notifyDocumentRestored();
    return true;
}

bool ProjectController::applyUnfreezeCommand(int track) {
    if(!canEditMidiClips())return false;
    auto candidate=doc;
    if(freeze_edit::unfreeze(candidate,track).isNotEmpty())return false;
    doc=std::move(candidate);
    pushDocumentToEngine();
    notifyDocumentRestored();
    return true;
}

DrumSliceTarget ProjectController::drumSliceTarget(int track, int pad) const {
    if (track < 0 || track >= doc.trackCount() || pad < 0 || pad >= drumPadCount) return {};
    const auto& owner = doc.tracks[track];
    return {doc.identityScope, owner.id, pad, owner.drumAssets[pad], owner.settings.frozen()};
}

bool ProjectController::applyDrumPadCommand(const drum_pad::Edit& e) {
    if (busy || ((e.kind == drum_pad::Kind::range || e.kind == drum_pad::Kind::slice) && !drumSliceOpen())) return false;
    if (e.kind == drum_pad::Kind::clip && !canEditMidiClips()) return false;
    auto candidate = doc;
    if (drum_pad::apply(candidate, e).isNotEmpty()) return false;
    if (e.kind == drum_pad::Kind::load && !retain(e.clip)) return false;
    if (e.kind == drum_pad::Kind::sound) {   // REQ-11: refused, not silently played plain, when the copy cannot be made
        const auto t = static_cast<std::size_t>(e.track), p = static_cast<std::size_t>(e.pad);
        const auto sample = std::as_const(candidate).tracks[t].drumAssets[p];
        const auto& sound = std::as_const(candidate).tracks[t].drumPads[p];
        if (sample != nullptr && drum_stretch::processed(sound) && stretchedPad(sample, sound) == nullptr) return false;
    }
    // Slice views own no PCM. Keep them alive past any in-flight callback, as with loaded samples;
    // their source was counted and retained when it was loaded.
    const auto& was = doc.tracks[static_cast<std::size_t>(e.track)].drumAssets;
    const auto& now = candidate.tracks[static_cast<std::size_t>(e.track)].drumAssets;
    for (std::size_t p = 0; p < now.size(); ++p) if (now[p] && now[p]->sliceSource && now[p] != was[p]) retained.push_back(now[p]);
    doc = std::move(candidate);
    pushDocumentToEngine();
    return true;
}

juce::String ProjectController::commitDrumPad(const drum_pad::Edit& e, const juce::String& label) {
    if (drumPadCommands) return drumPadCommands(e, label);
    return "Drum pad command route is not configured.";
}

int ProjectController::drumTargetTrack(const DrumSliceTarget& target) const {
    if (target.scope != doc.identityScope || !target.asset || target.frozen || target.pad < 0 || target.pad >= drumPadCount) return -1;
    for (int t = 0; t < doc.trackCount(); ++t)
        if (doc.tracks[t].id == target.trackId) return !isTrackFrozen(t) && doc.tracks[t].drumAssets[target.pad] == target.asset ? t : -1;
    return -1;
}

bool ProjectController::editDrumSlice(const DrumSliceTarget& target, DrumSlice range) {
    if (busy || !drumSliceOpen() || !range.valid()) return false;
    const int track = drumTargetTrack(target);
    if (track < 0) return false;
    const auto source = target.asset->sliceSource ? target.asset->sliceSource : target.asset;
    const bool whole = range.whole() || (range.start == 0 && static_cast<std::size_t>(range.end) == source->frames);
    const auto slices = doc.tracks[track].drumSlices;
    drum_pad::Edit e; e.kind = drum_pad::Kind::range; e.track = track; e.pad = target.pad; e.range = range;
    if (commitDrumPad(e, whole ? "Restore whole drum sample" : "Edit drum slice").isNotEmpty()) return false;
    if (doc.tracks[track].drumSlices != slices) notifyDocumentRestored();
    return true;
}

bool ProjectController::autoSliceDrum(const DrumSliceTarget& target) {
    if (busy || !drumSliceOpen()) return false;
    const int track = drumTargetTrack(target);
    if (track < 0) return false;
    const auto& owner = doc.tracks[track];
    if (owner.drumPaths[target.pad].isEmpty()) return false;
    if (target.asset->streamed() || target.asset->frames / target.asset->sampleRate > 60) {
        importStatus("Auto slice needs a decoded sample range of at most one minute.", {}); return false;
    }
    const auto assets = owner.drumAssets; const auto ranges = owner.drumSlices;
    const auto paths = owner.drumPaths; const auto instrument = owner.settings.instrument;
    setBusy(true); importStatus("Finding sample attacks...", {});
    std::weak_ptr<int> token = alive;
    std::function<juce::ThreadPoolJob::JobStatus()> job = [this, token, target, assets, ranges, paths, instrument] {
        const auto detected = detectDrumTransientSlices(*target.asset);
        juce::MessageManager::callAsync([this, token, target, assets, ranges, paths, instrument, detected] {
            if (!token.lock()) return;
            setBusy(false);
            if (target.scope != doc.identityScope || isRecording() || engine.recording.active()) {
                importStatus("Auto slice discarded: project or recording state changed.", {}); return;
            }
            for (int t = 0; t < doc.trackCount(); ++t) if (doc.tracks[t].id == target.trackId) {
                const auto& kit = doc.tracks[t];
                if (isTrackFrozen(t) || kit.drumAssets != assets || kit.drumSlices != ranges
                    || kit.drumPaths != paths || kit.settings.instrument != instrument) break;
                if (detected.count < 2) {
                    importStatus("No useful attack boundaries found. Kit unchanged; try equal slicing or edit ranges.", {}); return;
                }
                // The detected slices follow one another, inside the range the pad plays.
                const auto offset = static_cast<std::int64_t>(target.asset->sliceSource ? target.asset->sliceOffset : 0);
                drum_pad::Edit e; e.kind = drum_pad::Kind::slice; e.track = t; e.pad = target.pad;
                e.bounds.push_back(offset + detected.ranges[0].start);
                for (int p = 0; p < detected.count; ++p) e.bounds.push_back(offset + detected.ranges[p].end);
                if (const auto why = commitDrumPad(e, "Auto slice sample to pads"); why.isNotEmpty()) { importStatus(why, {}); return; }
                notifyDocumentRestored();
                importStatus("Found " + juce::String(detected.count) + " slices. Unused pads cleared; Undo restores the kit.", {});
                return;
            }
            importStatus("Auto slice discarded: the target kit changed.", {});
        });
        return juce::ThreadPoolJob::jobHasFinished;
    };
    pool.addJob(std::move(job));
    return true;
}

bool ProjectController::sliceDrum(int track, int pad) {
    if (busy || !drumSliceOpen() || isTrackFrozen(track) || track < 0 || track >= doc.trackCount() || pad < 0 || pad >= drumPadCount) return false;
    const auto& owner = doc.tracks[track];
    const auto selected = owner.drumAssets[pad];
    if (!canSliceDrumSource(selected, owner.drumPaths[pad])) {
        importStatus("Load a sample with at least eight frames before slicing.", {}); return false;
    }
    // Eight equal parts of the range the pad plays.
    const auto offset = selected->sliceSource ? selected->sliceOffset : std::size_t{};
    drum_pad::Edit e; e.kind = drum_pad::Kind::slice; e.track = track; e.pad = pad;
    for (int p = 0; p <= drumSlicePadCount; ++p) e.bounds.push_back(static_cast<std::int64_t>(offset + selected->frames * static_cast<std::size_t>(p) / drumSlicePadCount));
    if (const auto why = commitDrumPad(e, "Slice sample to 8 pads"); why.isNotEmpty()) { importStatus(why, {}); return false; }
    notifyDocumentRestored();
    importStatus("Sample split into eight pads. Undo restores the previous kit.", {});
    return true;
}

bool ProjectController::canSliceSessionAudio(int track, int scene) const {
    if (!doc.isValidCell(track, scene) || !canEditMidiClips() || isTrackFrozen(track)) return false;
    const auto clip = doc.clip(track, scene);
    return canSliceDrumSource(clip.audio, clip.audioFilePath);
}

void ProjectController::sessionAudioSliced() {
    notifyDocumentRestored();
    importStatus("Sample split into eight pads. Undo restores the previous kit.", {});
}

bool ProjectController::sliceSessionAudio(int track, int scene) {
    if (!canSliceSessionAudio(track, scene)) return false;
    drum_pad::Edit e; e.kind = drum_pad::Kind::clip; e.track = track; e.scene = scene;
    if (commitDrumPad(e, "Slice sample to 8 pads").isNotEmpty()) return false;
    sessionAudioSliced();
    return true;
}

bool ProjectController::canSliceDrumSource(const std::shared_ptr<const SessionAudioClip>& audio, const juce::String& path) {
    return audio && !audio->streamed() && audio->frames >= drumSlicePadCount && path.isNotEmpty();
}

void ProjectController::loadDrum(const juce::File& file, int track, int pad) {
    if(isTrackFrozen(track)){importStatus("Unfreeze the track before changing its samples.",{});return;}
    if (busy || track < 0 || track >= doc.trackCount() || pad < 0 || pad >= drumPadCount) return;
    const auto trackId = doc.tracks[track].id;
    setBusy(true);
    std::weak_ptr<int> token = alive;
    std::function<juce::ThreadPoolJob::JobStatus()> job = [this, token, file, trackId, pad] {
        auto result = std::make_shared<AudioClipImportResult>(decodeSessionAudioClip(file));
        juce::MessageManager::callAsync([this, token, file, trackId, pad, result] {
            if (!token.lock()) return;
            setBusy(false);
            for (int t = 0; t < doc.trackCount(); ++t) if (doc.tracks[t].id == trackId) {
                drum_pad::Edit e; e.kind = drum_pad::Kind::load; e.track = t; e.pad = pad; e.path = file.getFullPathName(); e.clip = result->clip;
                if (!result->clip || commitDrumPad(e, "Load drum sample").isNotEmpty()) { importStatus("Could not load drum sample (format or memory limit)", {}); return; }
                notifyDocumentRestored();
                return;
            }
        });
        return juce::ThreadPoolJob::jobHasFinished;
    };
    pool.addJob(std::move(job));
}

void ProjectController::loadDrumKit(int kit, int track, const juce::File& root) {
    if (busy || track < 0 || track >= doc.trackCount() || kit < 0 || kit >= static_cast<int>(drum_kits::kits.size())) return;
    if (isTrackFrozen(track)) { importStatus("Unfreeze the track before changing its samples.", {}); return; }
    const auto& chosen = drum_kits::kits[static_cast<std::size_t>(kit)];
    if (!drum_kits::available(chosen, root)) { importStatus(locale::tr(locale::Id::drumKitMissing), {}); return; }
    const auto trackId = doc.tracks[track].id;
    setBusy(true);
    std::weak_ptr<int> token = alive;
    std::function<juce::ThreadPoolJob::JobStatus()> job = [this, token, &chosen, root, trackId] {
        auto edits = std::make_shared<std::vector<drum_pad::Edit>>();
        bool decoded = true;
        for (int p = 0; p < drum_kits::padCount; ++p) {
            drum_pad::Edit e; e.pad = p;
            if (const auto file = drum_kits::padFile(chosen, p, root); file != juce::File{}) {
                e.kind = drum_pad::Kind::load; e.path = file.getFullPathName(); e.clip = decodeSessionAudioClip(file).clip;
                decoded = decoded && e.clip != nullptr;
            }
            edits->push_back(std::move(e));
        }
        juce::MessageManager::callAsync([this, token, edits, decoded, trackId] {
            if (!token.lock()) return;
            setBusy(false);
            for (int t = 0; t < doc.trackCount(); ++t) if (doc.tracks[t].id == trackId) {
                for (auto& e : *edits) e.track = t;
                if (!decoded || !drumKitCommands || drumKitCommands(*edits, "Load drum kit").isNotEmpty()) { importStatus(locale::tr(locale::Id::drumKitFailed), {}); return; }
                notifyDocumentRestored();
                importStatus(locale::tr(locale::Id::drumKitLoaded), {});
                return;
            }
        });
        return juce::ThreadPoolJob::jobHasFinished;
    };
    pool.addJob(std::move(job));
}

std::array<const SessionAudioClip*, rack::maxChannels> ProjectController::rackClipsForExport(std::vector<std::shared_ptr<const SessionAudioClip>>& keepAlive) const {
    std::array<const SessionAudioClip*, rack::maxChannels> clips{};
    for (int c = 0; c < doc.channelRack.channelCount; ++c) {
        const auto& info = doc.channelRack.info[static_cast<std::size_t>(c)];
        if (info.isFile()) {
            auto asset = rackAsset(info);
            if (asset == nullptr) continue;
            clips[static_cast<std::size_t>(c)] = asset.get();
            keepAlive.push_back(std::move(asset));
        } else clips[static_cast<std::size_t>(c)] = rackClip(info);
    }
    return clips;
}

juce::String ProjectController::rackSliceRefusal(const rack_channel::Edit& e) const {
    const bool keys = e.kind == rack_channel::Kind::keys && !e.bounds.empty();
    if ((e.kind != rack_channel::Kind::slice && !keys) || !doc.channelRack.validChannel(e.channel)) return {};
    const auto& info = doc.channelRack.info[static_cast<std::size_t>(e.channel)];
    if (!info.isFile()) return {};   // the reducer says why
    const auto found = rackAudio.find(info.sample);
    if (found == rackAudio.end()) return "Load the channel's sample before slicing it.";
    if (found->second->streamed() || found->second->sliceSource) return "That sample cannot be sliced.";
    const auto frames = static_cast<std::int64_t>(found->second->frames);
    if (frames > std::numeric_limits<int>::max()) return "That sample is too long to slice.";
    if (!e.bounds.empty() && e.bounds.back() > frames) return "The slices run past the end of the sample (" + juce::String(frames) + " frames).";
    return {};
}

bool ProjectController::findRackAttacks(int channel, std::function<void(const std::vector<std::int64_t>&)> found, bool addsChannels) {
    if (busy || isRecording() || engine.recording.active() || !found || !doc.channelRack.validChannel(channel)) return false;
    const auto info = doc.channelRack.info[static_cast<std::size_t>(channel)];
    if (!info.isFile() || doc.channelRack.channels[static_cast<std::size_t>(channel)].isInstrument()) return false;
    const auto asset = rackRangeAsset(info);
    if (!asset) { importStatus("Load the channel's sample before slicing it.", {}); return false; }
    if (asset->streamed() || asset->frames / asset->sampleRate > 60) {
        importStatus("Attack slicing needs a decoded sample range of at most one minute.", {}); return false;
    }
    const int room = addsChannels ? std::min(rack_channel::maxSlices, rack::maxChannels - doc.channelRack.channelCount) : rack::maxKeyZones;
    if (room < 2) { importStatus("The Channel Rack has no room for two more channels.", {}); return false; }
    const auto scope = doc.identityScope;
    setBusy(true); importStatus("Finding sample attacks...", {});
    std::weak_ptr<int> token = alive;
    std::function<juce::ThreadPoolJob::JobStatus()> job = [this, token, channel, info, asset, room, scope, found, addsChannels] {
        auto bounds = detectAttackBounds(*asset, room);
        const auto offset = asset->sliceSource ? static_cast<std::int64_t>(asset->sliceOffset) : std::int64_t{};
        for (auto& edge : bounds) edge += offset;
        juce::MessageManager::callAsync([this, token, channel, info, asset, scope, found, bounds, addsChannels] {
            if (!token.lock()) return;
            setBusy(false);
            if (scope != doc.identityScope || isRecording() || engine.recording.active()) {
                importStatus("Attack slicing discarded: project or recording state changed.", {}); return;
            }
            const auto& rack = doc.channelRack;
            if (!rack.validChannel(channel) || !(rack.info[static_cast<std::size_t>(channel)] == info) || rackRangeAsset(info) != asset
                || (addsChannels && rack.channelCount + static_cast<int>(bounds.size()) - 1 > rack::maxChannels)) {
                importStatus("Attack slicing discarded: the channel changed.", {}); return;
            }
            if (bounds.size() < 3) {
                importStatus("No useful attack boundaries found. Channels unchanged; try equal slices.", {}); return;
            }
            importStatus("Found " + juce::String(static_cast<int>(bounds.size()) - 1) + " slices at attacks.", {});
            found(bounds);
        });
        return juce::ThreadPoolJob::jobHasFinished;
    };
    pool.addJob(std::move(job));
    return true;
}

bool ProjectController::measureRackResynthesis(int channel, double position, std::function<void(const resynthesis::Analysis&)> found) {
    if (busy || isRecording() || engine.recording.active() || !found || !doc.channelRack.validChannel(channel)) return false;
    if (!std::isfinite(position) || position < 0.0 || position > 1.0) return false;
    const auto info = doc.channelRack.info[static_cast<std::size_t>(channel)];
    if (!info.isFile() || doc.channelRack.channels[static_cast<std::size_t>(channel)].isInstrument()) return false;
    const auto asset = rackRangeAsset(info);
    if (!asset) { importStatus("Load the channel's sample before resynthesizing it.", {}); return false; }
    if (asset->streamed() || asset->frames / asset->sampleRate > 60) {
        importStatus("Resynthesis needs a decoded sample range of at most one minute.", {}); return false;
    }
    const auto scope = doc.identityScope;
    setBusy(true); importStatus("Measuring the sample's pitch...", {});
    std::weak_ptr<int> token = alive;
    std::function<juce::ThreadPoolJob::JobStatus()> job = [this, token, channel, info, asset, position, scope, found] {
        const auto analysis = resynthesis::analyse(*asset, position);
        juce::MessageManager::callAsync([this, token, channel, info, asset, scope, found, analysis] {
            if (!token.lock()) return;
            setBusy(false);
            if (scope != doc.identityScope || isRecording() || engine.recording.active()) {
                importStatus("Resynthesis discarded: project or recording state changed.", {}); return;
            }
            const auto& rack = doc.channelRack;
            if (!rack.validChannel(channel) || !(rack.info[static_cast<std::size_t>(channel)] == info) || rackRangeAsset(info) != asset) {
                importStatus("Resynthesis discarded: the channel changed.", {}); return;
            }
            if (!analysis.found()) { importStatus("No clear pitch there: the channel is unchanged. Try another position.", {}); return; }
            importStatus("Found a pitch of " + juce::String(analysis.fundamental, 1) + " Hz.", {});
            found(analysis);
        });
        return juce::ThreadPoolJob::jobHasFinished;
    };
    pool.addJob(std::move(job));
    return true;
}

bool ProjectController::applyRackChannelCommand(const rack_channel::Edit& e) {
    if (rackSliceRefusal(e).isNotEmpty()) return false;
    if (busy || rack_channel::apply(doc, e).isNotEmpty()) return false;
    pushRackToEngine();
    return true;
}

bool ProjectController::applyRackPatternCommand(const rack_pattern::Edit& e) {
    if (busy || rack_pattern::apply(doc, e).isNotEmpty()) return false;
    pushRackToEngine();
    return true;
}

juce::String ProjectController::sharedRackSampleRefusal(const juce::String& path,
    const std::shared_ptr<const SessionAudioClip>& clip) const {
    if (!clip || clip->streamed() || clip->sliceSource || path.isEmpty())
        return "Quick sample needs decoded audio with a file reference.";
    if (std::find(retained.begin(), retained.end(), clip) == retained.end())
        return "The source audio is no longer available.";
    const auto cached = rackAudio.find(path.toStdString());
    if (cached != rackAudio.end() && cached->second != clip)
        return "This file is already loaded in the rack from a different decode.";
    return {};
}

bool ProjectController::applyRackSampleCommand(const rack_channel::Edit& e, const std::shared_ptr<const SessionAudioClip>& clip, bool share) {
    if (busy || clip == nullptr || rack_channel::refusal(doc, e).isNotEmpty()) return false;
    if (share ? sharedRackSampleRefusal(e.description, clip).isNotEmpty() : !retain(clip)) return false;
    if (rack_channel::apply(doc, e).isNotEmpty()) return false;
    rackAudio[e.description.toStdString()] = clip;
    pushRackToEngine();
    return true;
}

bool ProjectController::applyRackMultisampleCommand(const rack_channel::Edit& e, const std::vector<std::shared_ptr<const SessionAudioClip>>& clips, bool share) {
    if (busy || e.kind != rack_channel::Kind::multisample || clips.size() != e.files.size() || rack_channel::refusal(doc, e).isNotEmpty()) return false;
    std::size_t bytes = 0;
    for (const auto& clip : clips) {
        if (clip == nullptr || clip->streamed()) return false;
        bytes += clip->decodedBytes();
    }
    if (share) {
        for (std::size_t k = 0; k < clips.size(); ++k) if (sharedRackSampleRefusal(e.files[k], clips[k]).isNotEmpty()) return false;
    } else {
        if (bytes > availableAudioBytes()) return false;
        for (const auto& clip : clips) if (!retain(clip)) return false;
    }
    if (rack_channel::apply(doc, e).isNotEmpty()) return false;
    for (std::size_t k = 0; k < clips.size(); ++k) rackAudio[e.files[k].toStdString()] = clips[k];
    pushRackToEngine();
    return true;
}

bool ProjectController::replaceRackSampleAudio(const std::string& path, const std::shared_ptr<SessionAudioClip>& clip) {
    if (clip == nullptr || !retain(clip)) return false;
    rackAudio[path] = clip;
    pushRackToEngine();
    return true;
}

void ProjectController::setRackPluginStates(const std::vector<std::pair<std::uint64_t, juce::String>>& states) {
    auto next = doc.channelRack;
    bool changed = false;
    for (const auto& [instance, state] : states) changed = next.setPluginState(instance, state.toStdString()) || changed;
    if (!changed || !next.valid() || !doc.setRack(std::move(next))) return;
    runtimeDirty = true;
    pushRackToEngine();
}

std::vector<PluginState> ProjectController::rackPlugins() const {
    std::vector<PluginState> plugins;
    for (int c = 0; c < doc.channelRack.channelCount; ++c) {
        const auto& info = doc.channelRack.info[static_cast<std::size_t>(c)];
        PluginState plugin;
        if (info.hasPlugin()) {
            plugin.descriptionXml = juce::String::fromUTF8(info.pluginDescription().c_str());
            plugin.stateBase64 = juce::String::fromUTF8(info.pluginState().c_str());
            plugin.instanceId = info.pluginInstance();
        }
        plugins.push_back(std::move(plugin));
    }
    return plugins;
}

bool ProjectController::selectRackPattern(int index) {
    if (!doc.channelRack.selectPattern(index)) return false;
    pushRackToEngine();
    return true;
}

void ProjectController::previewRackChannel(int channel, float velocity, int pitch, bool held) {
    if (doc.channelRack.validChannel(channel))
        engine.rackAuditions.push(ToneEngine::rackAuditionEvent(channel, std::clamp(pitch, -rack::channelRootPitch, 127 - rack::channelRootPitch), held), velocity);
}

void ProjectController::decodeRackSample(const juce::File& file, std::function<void(const AudioClipImportResult&)> done) {
    setBusy(true);
    std::weak_ptr<int> token = alive;
    std::function<juce::ThreadPoolJob::JobStatus()> job = [this, token, file, done = std::move(done)] {
        auto result = std::make_shared<AudioClipImportResult>(decodeRackAudioClip(file));
        juce::MessageManager::callAsync([this, token, result, done] {
            if (token.lock()) { setBusy(false); done(*result); }
        });
        return juce::ThreadPoolJob::jobHasFinished;
    };
    pool.addJob(std::move(job));
}

void ProjectController::decodeRackSamples(std::vector<juce::File> files, std::function<void(const std::vector<AudioClipImportResult>&)> done) {
    setBusy(true);
    std::weak_ptr<int> token = alive;
    std::function<juce::ThreadPoolJob::JobStatus()> job = [this, token, files = std::move(files), done = std::move(done)] {
        auto results = std::make_shared<std::vector<AudioClipImportResult>>();
        for (const auto& file : files) {
            results->push_back(decodeRackAudioClip(file));
            if (!results->back().clip) break;   // the first file that fails says why; the rest need not be read
        }
        juce::MessageManager::callAsync([this, token, results, done] {
            if (token.lock()) { setBusy(false); done(*results); }
        });
        return juce::ThreadPoolJob::jobHasFinished;
    };
    pool.addJob(std::move(job));
}

void ProjectController::rackSampleFinished(const juce::File& file, const juce::String& refused) {
    importStatus(refused.isNotEmpty() ? refused : "Loaded " + file.getFileName(), file.getFullPathName());
    if (refused.isEmpty()) notifyDocumentRestored();
}

const SessionAudioClip* ProjectController::rackChannelAudio(int channel) const {
    return doc.channelRack.validChannel(channel) ? rackClip(doc.channelRack.info[static_cast<std::size_t>(channel)]) : nullptr;
}

bool ProjectController::rackChannelOffline(int channel) const {
    if (!doc.channelRack.validChannel(channel)) return false;
    const auto files = doc.channelRack.info[static_cast<std::size_t>(channel)].files();
    return std::any_of(files.begin(), files.end(), [&](const std::string& path) { return rackAudio.find(path) == rackAudio.end(); });
}


std::vector<MissingMedia> ProjectController::missingMedia() const {
    std::vector<MissingMedia> result;
    for (int s = 0; s < doc.sceneCount(); ++s)
        for (int t = 0; t < doc.trackCount(); ++t) {
            const auto& clip = doc.clip(t, s);
            if (clip.audioOffline()) result.push_back({false, t, s, clip.audioFilePath, {}});
        }
    // Clips in parked playlists, each shared clip once.
    std::set<std::uint64_t> seen;
    for (int s = 0; s < doc.sceneCount(); ++s) for (int t = 0; t < doc.trackCount(); ++t) seen.insert(doc.linkOf(t, s));
    for (const auto& playlist : doc.sessionPlaylists)
        for (std::size_t s = 0; s < playlist.column.size(); ++s) {
            const auto* held = doc.library.clip(playlist.column[s]);
            if (held == nullptr || !seen.insert(held->pattern.value).second) continue;
            const auto clip = doc.contentOf(playlist.column[s]);
            if (!clip.audioOffline()) continue;
            for (int t = 0; t < doc.trackCount(); ++t)
                if (doc.tracks[static_cast<std::size_t>(t)].id == playlist.track)
                    result.push_back({false, t, static_cast<int>(s), clip.audioFilePath, {}, false, playlist.name});
        }
    for (int t = 0; t < doc.trackCount(); ++t)
        for (int p = 0; p < drumPadCount; ++p) {
            const auto& track = doc.tracks[static_cast<std::size_t>(t)];
            if (track.drumPaths[static_cast<std::size_t>(p)].isNotEmpty() && track.drumAssets[static_cast<std::size_t>(p)] == nullptr)
                result.push_back({true, t, p, track.drumPaths[static_cast<std::size_t>(p)], {}});
        }
    std::set<std::string> listed; // one entry per missing file, however many channels use it
    for (int c = 0; c < doc.channelRack.channelCount; ++c) {
        for (const auto& path : doc.channelRack.info[static_cast<std::size_t>(c)].files())   // a multisample's zones name files too
            if (rackAudio.find(path) == rackAudio.end() && listed.insert(path).second)
                result.push_back({false, c, 0, juce::String::fromUTF8(path.c_str(), static_cast<int>(path.size())), {}, true});
    }
    return result;
}

void ProjectController::relinkMissingAudio(const juce::File& folder, RelinkCompletion complete) {
    if (!canEditMidiClips()) {
        importStatus("Wait until recording or project work finishes.", {});
        return;
    }
    const auto missing = missingMedia();
    if (missing.empty()) { importStatus("No audio is missing.", {}); return; }
    if (!folder.isDirectory()) { importStatus("Choose a folder to search for the missing audio.", {}); return; }
    auto prepared = std::make_shared<PreparedRelink>();
    prepared->scope = doc.identityScope;
    prepared->folder = folder;
    for (const auto& item : missing) {
        RelinkTarget target;
        target.item = item;
        if (!item.rackChannel) {
            target.trackId = doc.tracks[static_cast<std::size_t>(item.track)].id;
            if (item.playlist.isNotEmpty()) {
                target.sceneId = doc.scenes[static_cast<std::size_t>(item.slot)].id;
                for (const auto& playlist : doc.sessionPlaylists) {
                    if (playlist.track != target.trackId || playlist.active || playlist.name != item.playlist) continue;
                    const auto id = playlist.column[static_cast<std::size_t>(item.slot)];
                    const auto clip = doc.contentOf(id);
                    // Two playlists may have one name: each missing clip gets its own target.
                    const bool taken = std::any_of(prepared->targets.begin(), prepared->targets.end(), [&](const RelinkTarget& t) { return id && t.cell == id; });
                    if (clip.audioOffline() && clip.audioFilePath == item.path && !taken) { target.cell = id; break; }
                }
                target.pitch = doc.contentOf(target.cell).audioPitch;
            } else if (!item.drumPad) {
                target.sceneId = doc.scenes[static_cast<std::size_t>(item.slot)].id;
                target.cell = doc.cellClip(item.track, item.slot);
                target.pitch = doc.clip(item.track, item.slot).audioPitch;
            }
        }
        prepared->targets.push_back(std::move(target));
    }
    setBusy(true);
    importStatus(ui8("Searching for missing audio\xe2\x80\xa6"), folder.getFullPathName());
    std::weak_ptr<int> token = alive;
    std::function<juce::ThreadPoolJob::JobStatus()> job = [this, token, prepared, complete = std::move(complete)] {
        const MediaIndex index(prepared->folder);
        prepared->truncated = index.wasTruncated();
        // A source used by several clips is decoded once and shared; decoded audio is immutable.
        std::map<juce::String, RelinkedAudio> decodedByPath;
        for (auto& target : prepared->targets) {
            auto found = decodedByPath.find(target.item.path);
            if (found == decodedByPath.end())
                found = decodedByPath.emplace(target.item.path, decodeFirstCandidate(index.candidates(target.item.path))).first;
            target.found = found->second;
            if (target.found.clip && target.pitch.active()) {
                juce::String error;
                target.pitchRender = prepareSessionPitch(target.found.clip, target.pitch, error);
                if (!target.pitchRender) target.found.clip.reset();
            }
        }
        juce::MessageManager::callAsync([this, token, prepared, complete] {
            if (token.lock() == nullptr) return;
            setBusy(false);
            complete(prepared);
        });
        return juce::ThreadPoolJob::jobHasFinished;
    };
    pool.addJob(std::move(job));
}

std::shared_ptr<const SessionAudioClip> ProjectController::rackAsset(const rack::ChannelInfo& info) const {
    auto base = rackRangeAsset(info);
    if (base == nullptr || !info.hasZones()) return base;
    const auto& file = rackAudio.find(info.sample)->second;
    std::vector<std::shared_ptr<const SessionAudioClip>> views;
    std::vector<const SessionAudioClip*> sources;
    for (const auto& z : *info.zones) {
        const auto& path = z.file.empty() ? info.sample : z.file;
        const auto source = rackAudio.find(path);
        if (source == rackAudio.end()) { views.emplace_back(); continue; }   // its own file is offline: the other zones still play
        if (source->second->streamed()) return {};
        sources.push_back(source->second.get());
        rack::ChannelInfo part;
        part.sample = path; part.sliceStart = z.start; part.sliceEnd = z.end;
        const bool whole = z.wholeFile() || (z.start == 0 && z.end == static_cast<std::int64_t>(source->second->frames));
        auto view = whole ? source->second : rackRangeAsset(part);
        if (view == nullptr) return {};   // a zone past the end of its file plays nothing
        views.push_back(std::move(view));
    }
    for (const auto& made : rackKeyMaps)
        if (made.file == file && made.base == base && made.zones == *info.zones && made.views == views) return made.map;
    auto zones = std::make_shared<std::vector<SampleKeyZone>>();
    for (std::size_t k = 0; k < views.size(); ++k)
        if (views[k]) zones->push_back({(*info.zones)[k].low, (*info.zones)[k].high, (*info.zones)[k].root, views[k]});
    auto map = std::make_shared<SessionAudioClip>();
    map->sampleRate = base->sampleRate; map->channels = base->channels; map->frames = base->frames;
    map->waveform = base->waveform; map->waveformCount = base->waveformCount;
    map->keyZones = std::move(zones);
    rackKeyMaps.push_back({file, base, *info.zones, std::move(views), std::move(sources), map});
    return map;
}

std::shared_ptr<const SessionAudioClip> ProjectController::rackRangeAsset(const rack::ChannelInfo& info) const {
    if (info.isBuiltin()) return rack::builtinClip(info.builtinId());
    if (!info.isFile()) return {};
    const auto found = rackAudio.find(info.sample);
    if (found == rackAudio.end()) return {};
    if (const auto& font = found->second->soundFont) {   // a SoundFont plays a preset, never a slice
        if (info.soundFontPreset == found->second->soundFontPreset) return found->second;
        if (info.soundFontPreset < 0 || static_cast<std::size_t>(info.soundFontPreset) >= font->presets.size()) return {};   // a preset the file lacks is silent
        const auto key = std::make_pair(info.sample, info.soundFontPreset);
        if (const auto view = rackSoundFontViews.find(key); view != rackSoundFontViews.end() && view->second->soundFont == font) return view->second;
        auto view = std::make_shared<SessionAudioClip>(*found->second);
        view->soundFontPreset = info.soundFontPreset;
        rackSoundFontViews[key] = view;
        retainedSliceViews.push_back(view);   // a replaced view may still be playing
        return view;
    }
    if (info.wholeSample()) return found->second;
    const auto key = std::make_tuple(info.sample, info.sliceStart, info.sliceEnd);
    if (const auto view = rackSliceViews.find(key); view != rackSliceViews.end() && view->second->sliceSource == found->second) return view->second;
    if (info.sliceEnd > static_cast<std::int64_t>(found->second->frames) || info.sliceEnd > std::numeric_limits<int>::max()) return {};
    auto view = drumSliceView(found->second, {static_cast<int>(info.sliceStart), static_cast<int>(info.sliceEnd)});
    if (view == nullptr || view == found->second) return {};
    rackSliceViews[key] = view;
    retainedSliceViews.push_back(view);   // a replaced view may still be playing
    return view;
}

void ProjectController::notifyRackPlugins() {
    // One number for which channel holds which instrument, rather than a copy of every identity.
    std::uint64_t now = 1469598103934665603ull;
    for (int c = 0; c < doc.channelRack.channelCount; ++c)
        now = (now ^ doc.channelRack.info[static_cast<std::size_t>(c)].pluginInstance()) * 1099511628211ull + static_cast<std::uint64_t>(c);
    if (now == notifiedRackPlugins) return;
    notifiedRackPlugins = now;
    if (onRackPluginsChanged) onRackPluginsChanged();
}

void ProjectController::pushRackToEngine() {
    std::array<const SessionAudioClip*, rack::maxChannels> clips{};
    for (int c = 0; c < doc.channelRack.channelCount; ++c)
        clips[static_cast<std::size_t>(c)] = rackClip(doc.channelRack.info[static_cast<std::size_t>(c)]);
    if (rackPublished.known && rackPublished.clips == clips && rackPublished.project == doc.channelRack) return;
    for (std::size_t c = 0; c < clips.size(); ++c) engine.rackSamples[c].store(clips[c]);
    // The edit has happened; if its channels' hit queue cannot be reserved, say so. The rack still
    // plays, and hits beyond the room it has are counted rather than kept (T1-04 D8).
    if (!engine.prepareRackChannels(doc.channelRack.channelCount))
        status("Not enough memory for " + juce::String(doc.channelRack.channelCount) + " Channel Rack channels",
               "Hits that wait for their time (nudges, ratchets) on channels past " + juce::String(engine.preparedRackChannels())
               + " may not play. Close other programs, save, and reopen the project.");
    engine.rackMailbox.publish(doc.channelRack.snapshot());
    rackPublished.known = true; rackPublished.clips = clips; rackPublished.project = doc.channelRack;
}

// REQ-11: the pad's copy, rendered here on the message thread the first time and kept like a loaded sample. Null when
// it cannot be made or would pass the audio memory limit.
std::shared_ptr<const SessionAudioClip> ProjectController::stretchedPad(const std::shared_ptr<const SessionAudioClip>& input, const DrumPadSettings& sound) {
    if (auto made = stretchedPads.find(input, sound)) return made;
    if (input->decodedBytes() > maxSessionAudioBytes - retainedBytes) return {};
    auto copy = drum_stretch::render(*input, sound);
    if (copy == nullptr || !retain(copy)) return {};
    stretchedPads.add(input, sound, copy);
    return copy;
}

bool ProjectController::retain(const std::shared_ptr<const SessionAudioClip>& clip) {
    const auto bytes = clip->decodedBytes();
    if (bytes > maxSessionAudioBytes - retainedBytes) return false;
    if (clip->streamed() && !engine.retainDiskAudioSource(clip->streamSource)) return false;
    retained.push_back(clip); retainedBytes += bytes; return true;
}

ProjectController::ReplacedAudio ProjectController::setAsideRetainedAudio(std::vector<std::shared_ptr<const SessionAudioClip>> dropped) {
    using Clip = const SessionAudioClip*;
    std::map<Clip, long> listed;                                       // times in `retained` or `dropped`
    std::map<Clip, const std::shared_ptr<const SessionAudioClip>*> owner;   // one of those, for use_count
    for (const auto* list : {&retained, &dropped})
        for (const auto& clip : *list) { ++listed[clip.get()]; owner.emplace(clip.get(), &clip); }
    // Start from "all of them go" and take back, until nothing changes, any clip with a reference from outside.
    std::set<Clip> going;
    for (const auto& [clip, times] : listed) going.insert(clip);
    for (bool changed = true; changed;) {
        changed = false;
        std::map<Clip, long> inner;   // references held by clips that are going
        for (const auto* clip : going) {
            if (clip->sliceSource) ++inner[clip->sliceSource.get()];
            if (clip->keyZones) for (const auto& zone : *clip->keyZones) if (zone.clip) ++inner[zone.clip.get()];
        }
        for (auto it = going.begin(); it != going.end();) {
            const auto found = inner.find(*it);
            const long internal = listed[*it] + (found == inner.end() ? 0 : found->second);
            if (owner[*it]->use_count() != internal) { it = going.erase(it); changed = true; } else ++it;
        }
    }
    ReplacedAudio out;
    std::vector<std::shared_ptr<const SessionAudioClip>> kept;
    for (auto& clip : retained) {
        if (!going.contains(clip.get())) { kept.push_back(std::move(clip)); continue; }
        out.bytes += clip->decodedBytes();
        out.clips.push_back(std::move(clip));
    }
    for (auto& clip : dropped) out.clips.push_back(std::move(clip));
    out.bytes = std::min(out.bytes, retainedBytes);
    retained = std::move(kept);
    return out;
}

void ProjectController::addRackFiles(const rack::Project& rackProject, std::set<std::string>& files) {
    for (int c = 0; c < rackProject.channelCount; ++c)
        for (auto& path : rackProject.info[static_cast<std::size_t>(c)].files()) files.insert(std::move(path));
}

std::vector<std::shared_ptr<const SessionAudioClip>> ProjectController::forgetUnusedRackAudio(std::set<std::string> used) {
    addRackFiles(doc.channelRack, used);
    std::vector<std::shared_ptr<const SessionAudioClip>> dropped;
    for (auto it = rackAudio.begin(); it != rackAudio.end();) {
        if (used.contains(it->first)) { ++it; continue; }
        dropped.push_back(std::move(it->second)); it = rackAudio.erase(it);
    }
    const auto current = [&](const std::string& path, const std::shared_ptr<const SessionAudioClip>& file) {
        const auto found = rackAudio.find(path);
        return found != rackAudio.end() && found->second == file;
    };
    for (auto it = rackSliceViews.begin(); it != rackSliceViews.end();) {
        if (current(std::get<0>(it->first), it->second->sliceSource)) { ++it; continue; }
        dropped.push_back(std::move(it->second)); it = rackSliceViews.erase(it);
    }
    for (auto it = rackSoundFontViews.begin(); it != rackSoundFontViews.end();) {
        const auto found = rackAudio.find(it->first.first);
        if (found != rackAudio.end() && found->second->soundFont == it->second->soundFont) { ++it; continue; }
        dropped.push_back(std::move(it->second)); it = rackSoundFontViews.erase(it);
    }
    std::set<const SessionAudioClip*> files;
    for (const auto& [path, file] : rackAudio) files.insert(file.get());
    for (auto it = rackKeyMaps.begin(); it != rackKeyMaps.end();) {
        if (files.contains(it->file.get()) && std::all_of(it->sources.begin(), it->sources.end(), [&](const auto* s) { return files.contains(s); })) { ++it; continue; }
        dropped.push_back(std::move(it->map)); it = rackKeyMaps.erase(it);
    }
    // Views handed to the engine that no kept cache entry uses any more go the same way (including the zones
    // of a key map dropped above, which that map still names).
    std::set<const SessionAudioClip*> cached;
    for (const auto& [key, view] : rackSliceViews) cached.insert(view.get());
    for (const auto& [key, view] : rackSoundFontViews) cached.insert(view.get());
    for (const auto& made : rackKeyMaps) {
        cached.insert(made.base.get());
        if (made.map->keyZones) for (const auto& zone : *made.map->keyZones) cached.insert(zone.clip.get());
    }
    for (auto& view : retainedSliceViews) if (!cached.contains(view.get())) dropped.push_back(std::move(view));
    std::erase(retainedSliceViews, nullptr);
    return dropped;
}

void ProjectController::awaitAudioRelease(ReplacedAudio replaced) {
    if (replaced.clips.empty()) return;
    for (auto& clip : replaced.clips) replacedAudio.push_back(std::move(clip));
    replacedBytes += replaced.bytes;
    replacedFence = engine.audioReleaseRequest.load() + 1;   // covers everything set aside so far
    engine.audioReleaseRequest.store(replacedFence, std::memory_order_release);
}

bool ProjectController::reportDroppedNotes(std::uint32_t nowMs) {
    const auto rack = engine.droppedRackHits(), track = engine.droppedTrackMidi();
    if (rack <= reportedRackDrops && track <= reportedTrackDrops) return false;
    if (dropReported && nowMs - dropReportedAt < 1000) return false;
    const auto newRack = rack - reportedRackDrops, newTrack = track - reportedTrackDrops;
    juce::String tip;
    if (newRack > 0) tip << rackDropTip;
    if (newTrack > 0) tip << (tip.isEmpty() ? "" : "\n") << trackMidiDropTip;
    status(droppedNotesText(newRack, newTrack), tip);
    reportedRackDrops = rack; reportedTrackDrops = track; dropReportedAt = nowMs; dropReported = true;
    return true;
}

bool ProjectController::reportStreamProblems(std::uint32_t nowMs) {
    juce::Array<int> droppedOut, unreadable;
    for (std::size_t t = 0; t < ToneEngine::sessionTracks; ++t) {
        if (engine.sessionStreamUnderruns(t) > reportedUnderruns[t]) droppedOut.add(static_cast<int>(t) + 1);
        if (engine.sessionStreamFailures(t) > reportedStreamFailures[t]) unreadable.add(static_cast<int>(t) + 1);
    }
    if (droppedOut.isEmpty() && unreadable.isEmpty()) return false;
    if (streamReported && nowMs - streamReportedAt < 1000) return false;
    juce::String tip;
    if (!droppedOut.isEmpty()) tip << streamDropoutTip;
    if (!unreadable.isEmpty()) tip << (tip.isEmpty() ? "" : "\n") << streamUnreadableTip;
    status(streamProblemText(droppedOut, unreadable), tip);
    markStreamProblemsReported();
    streamReportedAt = nowMs; streamReported = true;
    return true;
}

std::size_t ProjectController::releaseReplacedAudio() {
    // Old Song and Channel Rack snapshots go once the engine has begun a block after leaving them (T1-04 D6).
    engine.arrangementMailbox.collect();
    engine.rackMailbox.collect();
    if (replacedAudio.empty() || warpWorkActive
        || engine.audioReleaseDone.load(std::memory_order_acquire) < replacedFence) return 0;
    const auto freed = replacedBytes;
    replacedAudio.clear();
    retainedBytes -= std::min(retainedBytes, replacedBytes);
    replacedBytes = 0;
    return freed;
}

std::size_t ProjectController::releaseUnreachableAudio(std::uint32_t nowMs) {
    engine.arrangementMailbox.collect();   // old snapshots give up their references first (D6)
    engine.rackMailbox.collect();
    if (!unreachableAudio.empty()) {
        if (engine.editedAudioDone.load(std::memory_order_acquire) < unreachableFence) return 0;
        const auto freed = unreachableBytes;
        unreachableAudio.clear();
        retainedBytes -= std::min(retainedBytes, unreachableBytes);
        unreachableBytes = 0;
        return freed;
    }
    if (busy || warpWorkActive || isRecording() || engine.playing.load()) return 0;
    if (unreachableSwept && nowMs - unreachableSweptAt < 1000) return 0;
    unreachableSwept = true; unreachableSweptAt = nowMs;
    // REQ-26: old undo branches are kept while there is room for them.
    if (availableAudioBytes() < maxSessionAudioBytes / 4) history.dropSideBranches();
    // D17: rack files no channel names, now or in any undo/redo step, leave the caches first.
    std::set<std::string> reachableRackFiles;
    history.forEachDocument([&](const ProjectDocument& state) { addRackFiles(state.channelRack, reachableRackFiles); });
    auto found = setAsideRetainedAudio(forgetUnusedRackAudio(std::move(reachableRackFiles)));
    if (found.clips.empty()) return 0;
    unreachableAudio = std::move(found.clips);
    unreachableBytes = found.bytes;
    unreachableFence = engine.editedAudioRequest.load() + 1;
    engine.editedAudioRequest.store(unreachableFence, std::memory_order_release);
    return 0;
}

void ProjectController::registerStream(const std::shared_ptr<SessionAudioClip>& clip) {
    if (clip && clip->streamed()) engine.retainDiskAudioSource(clip->streamSource);
}

ProjectController::RelinkPlan ProjectController::planRelink(const PreparedRelink& prepared) const {
    RelinkPlan plan(doc);
    if (doc.identityScope != prepared.scope || !canEditMidiClips()) {
        plan.error = "The project changed or is recording. Search for missing audio again.";
        return plan;
    }
    auto remaining = availableAudioBytes();
    std::set<const SessionAudioClip*> counted;
    const auto reserve = [&](const std::shared_ptr<SessionAudioClip>& clip) {
        if (counted.contains(clip.get())) return true;
        const auto bytes = clip->decodedBytes();
        if (bytes > remaining) return false;
        remaining -= bytes;
        counted.insert(clip.get());
        plan.sources.push_back(clip);
        return true;
    };
    const auto trackIndex = [&plan](std::uint32_t id) {
        for (int t = 0; t < plan.after.trackCount(); ++t) if (plan.after.tracks[static_cast<std::size_t>(t)].id == id) return t;
        return -1;
    };
    const auto sceneIndex = [&plan](std::uint32_t id) {
        for (int s = 0; s < plan.after.sceneCount(); ++s) if (plan.after.scenes[static_cast<std::size_t>(s)].id == id) return s;
        return -1;
    };
    for (const auto& want : prepared.targets) {
        const auto& found = want.found;
        if (want.item.rackChannel) {
            if (!found.clip || !found.clip->valid() || found.file == juce::File{}) { plan.stillOffline.addIfNotAlreadyThere(want.item.fileName()); continue; }
            const auto oldPath = want.item.path.toStdString();
            bool stillWanted = false; // skip anything the user changed while the search ran
            for (int c = 0; c < plan.after.channelRack.channelCount; ++c) {
                const auto files = plan.after.channelRack.info[static_cast<std::size_t>(c)].files();
                stillWanted = stillWanted || (std::find(files.begin(), files.end(), oldPath) != files.end() && rackAudio.find(oldPath) == rackAudio.end());
            }
            if (!stillWanted) continue;
            const auto newPath = found.file.getFullPathName().toStdString();
            if (newPath.size() > static_cast<std::size_t>(rack::maxSampleBytes)) {
                plan.stillOffline.addIfNotAlreadyThere(want.item.fileName());
                continue;
            }
            if (!rackAudio.contains(newPath) && !plan.rackAssets.contains(newPath)) {
                if (!reserve(found.clip)) {
                    plan.memoryFull = true;
                    plan.stillOffline.addIfNotAlreadyThere(want.item.fileName());
                    continue;
                }
                plan.rackAssets.emplace(newPath, found.clip);
            }
            plan.after.channelRack.moveFile(oldPath, newPath);   // keeps the channels' slices and key zones
            ++plan.relinked;
            continue;
        }
        if (want.item.playlist.isNotEmpty()) {   // a clip in a parked playlist: nothing plays it, so only its content changes
            auto clip = plan.after.contentOf(want.cell);
            if (!clip.audioOffline() || clip.audioFilePath != want.item.path) continue;   // changed or removed while searching
            if (!found.clip || !found.clip->valid() || found.file == juce::File{}) { plan.stillOffline.addIfNotAlreadyThere(want.item.fileName()); continue; }
            if (!reserve(found.clip)) {
                plan.memoryFull = true;
                plan.stillOffline.addIfNotAlreadyThere(want.item.fileName());
                continue;
            }
            clip.audio = found.clip;
            clip.audioPitchRender = want.pitchRender;
            clip.audioFilePath = found.file.getFullPathName();
            clip.audioFileName = found.file.getFileName();
            plan.after.setClipContent(want.cell, clip);
            if (want.pitchRender) plan.parkedRenders.push_back(want.pitchRender->playback);
            ++plan.relinked;
            continue;
        }
        const int track = trackIndex(want.trackId);
        const int scene = want.item.drumPad ? 0 : sceneIndex(want.sceneId);
        if (track < 0 || scene < 0 || (want.item.drumPad && (want.item.slot < 0 || want.item.slot >= drumPadCount))) continue; // removed while searching
        auto& owner = plan.after.tracks[static_cast<std::size_t>(track)];
        const auto pad = static_cast<std::size_t>(want.item.slot);
        // Skip anything the user changed while the search ran.
        const bool unchanged = want.item.drumPad
            ? owner.drumPaths[pad] == want.item.path && owner.drumAssets[pad] == nullptr
            : plan.after.cellClip(track, scene) == want.cell && plan.after.clip(track, scene).audioOffline()
                && plan.after.clip(track, scene).audioFilePath == want.item.path;
        if (!unchanged || owner.settings.frozen()) continue;
        if (!want.item.drumPad && session_audio_import::destinationRefusal(plan.after, track, scene).isNotEmpty())
            continue;
        if (!found.clip || !found.clip->valid() || found.file == juce::File{}) { plan.stillOffline.addIfNotAlreadyThere(want.item.fileName()); continue; }
        const auto drumView = want.item.drumPad ? drumSliceView(found.clip, owner.drumSlices[pad]) : std::shared_ptr<const SessionAudioClip>{};
        if (want.item.drumPad && !drumView) { plan.stillOffline.addIfNotAlreadyThere(want.item.fileName()); continue; }
        if (!reserve(found.clip)) {
            plan.memoryFull = true;
            plan.stillOffline.addIfNotAlreadyThere(want.item.fileName());
            continue;
        }
        if (want.item.drumPad) {
            owner.drumAssets.edit(pad) = drumView;
            plan.drumViews.push_back(drumView);
            owner.drumPaths.edit(pad) = found.file.getFullPathName();
        } else {
            auto clip = plan.after.clip(track, scene);
            clip.audio = found.clip;
            clip.audioPitchRender = want.pitchRender;
            clip.audioFilePath = found.file.getFullPathName();
            clip.audioFileName = found.file.getFileName();
            plan.after.setClip(track, scene, clip);
            plan.cells.emplace_back(track, scene);
        }
        ++plan.relinked;
    }
    return plan;
}

void ProjectController::installRelink(RelinkPlan& plan) {
    for (const auto& clip : plan.sources) {
        retainedBytes += clip->decodedBytes();
        retained.push_back(clip);
    }
    retained.insert(retained.end(), plan.drumViews.begin(), plan.drumViews.end());
    for (auto& [path, clip] : plan.rackAssets) rackAudio.try_emplace(path, std::move(clip));
    doc = std::move(plan.after);
    for (const auto& render : plan.parkedRenders) retain(render);
    for (const auto& [track, scene] : plan.cells) {
        const auto clip = doc.clip(track, scene);
        if (clip.audioPitchRender) retain(clip.audioPitchRender->playback);
        republishIfLive(track, scene);
        republishLinked(track, scene);
    }
    pushDocumentToEngine();
}

void ProjectController::reportRelink(const PreparedRelink& prepared, const RelinkPlan& plan) {
    const auto& folder = prepared.folder;
    if (plan.error.isNotEmpty()) {
        importStatus(plan.error, folder.getFullPathName());
        return;
    }
    auto text = "Relinked " + juce::String(plan.relinked) + " of " + juce::String(static_cast<int>(prepared.targets.size()))
              + " missing audio file" + (prepared.targets.size() == 1 ? "" : "s");
    if (prepared.truncated) text += " (only the first " + juce::String(static_cast<int>(MediaIndex::maxFilesIndexed)) + " files were searched)";
    if (plan.memoryFull) text += "; audio memory limit reached";
    if (!plan.stillOffline.isEmpty()) {
        text += ". Still offline: ";
        for (int i = 0; i < plan.stillOffline.size() && i < 3; ++i) text += (i ? ", " : "") + plan.stillOffline[i];
        if (plan.stillOffline.size() > 3) text += " and " + juce::String(plan.stillOffline.size() - 3) + " more";
    }
    importStatus(text, folder.getFullPathName());
    status(text, folder.getFullPathName());
}

juce::String ProjectController::describeOffline(const std::vector<MissingMedia>& missing) {
    juce::String text;
    for (std::size_t i = 0; i < missing.size() && i < 10; ++i) {
        const auto& m = missing[i];
        text += (m.rackChannel ? "Channel Rack, channel " + juce::String(m.track + 1)
               : m.drumPad ? "Track " + juce::String(m.track + 1) + ", drum pad " + juce::String(m.slot + 1)
                           : "Track " + juce::String(m.track + 1) + ", Scene " + juce::String(m.slot + 1)
                               + (m.playlist.isNotEmpty() ? " in playlist \"" + m.playlist + "\"" : juce::String{}))
              + ": " + m.fileName() + (m.reason.isNotEmpty() ? " (" + m.reason + ")" : juce::String{}) + "\n";
    }
    if (missing.size() > 10) text += "and " + juce::String(static_cast<int>(missing.size()) - 10) + " more\n";
    return text.trimEnd();
}

ProjectController::LoadResult ProjectController::loadProjectFile(const juce::File& file, bool shared) {
    LoadResult result;
    if (shared && (!project_sharing::isSnapshotFile(file)
                   || !project_sharing::regularSharedEntry(file.getParentDirectory(), true)
                   || !project_sharing::regularSharedEntry(file, false))) {
        result.error = "Choose Session.alienstudio inside a published snapshot folder.";
        return result;
    }
    if (file.getSize() <= 0 || file.getSize() > maxProjectFileBytes) {
        result.error = "Project file is empty or exceeds the 128 MiB limit.";
        return result;
    }
    if (!parseSessionProject(file.loadFileAsString(), result.project, result.error)) return result;
    if (shared && !project_sharing::mediaAvailable(file, result.project)) {
        result.error = "Snapshot audio is missing or invalid. Wait for the shared folder to finish syncing and try again.";
        return result;
    }
    loadProjectMedia(file, result);
    return result;
}

void ProjectController::loadProjectMedia(const juce::File& file, LoadResult& result) {
    const int tracks = result.project.trackCount(), scenes = result.project.sceneCount();
    result.audio.resize(static_cast<std::size_t>(tracks * scenes));
    std::map<juce::String, AudioClipImportResult> drumSources;
    std::set<const SessionAudioClip*> drumCounted;
    std::map<juce::String, std::shared_ptr<SessionAudioClip>> decodedFiles;
    for (int s = 0; s < scenes; ++s)
        for (int t = 0; t < tracks; ++t) {
            const auto& clip = result.project.clips[static_cast<std::size_t>(s)][static_cast<std::size_t>(t)];
            if (clip.audioFilePath.isEmpty()) continue;
            const auto location = resolveProjectAudio(file, clip.audioFilePath);
            const auto key = location == juce::File{} ? clip.audioFilePath : location.getFullPathName();
            const auto known = decodedFiles.find(key);
            const auto decoded = known != decodedFiles.end() ? AudioClipImportResult{known->second, {}}
                               : location == juce::File{} ? AudioClipImportResult{{}, "The saved audio location is not valid."}
                                                          : importSessionAudioClip(location);
            if (!decoded.clip) {
                // A moved or deleted file must not make the whole project unopenable.
                result.missing.push_back({false, t, s, location == juce::File{} ? clip.audioFilePath : location.getFullPathName(), decoded.error});
                continue;
            }
            const auto bytes = decoded.clip->decodedBytes();
            if (known == decodedFiles.end() && bytes > maxSessionAudioBytes - result.decodedBytes) {
                result.error = "Project audio exceeds the 512 MiB session limit.";
                return;
            }
            const auto cell = static_cast<std::size_t>(s * tracks + t);
            if (clip.audioPitch.active()) {
                juce::String error;
                auto render = prepareSessionPitch(decoded.clip, clip.audioPitch, error);
                if (!render) {
                    result.missing.push_back({false, t, s, location.getFullPathName(), error});
                    continue;
                }
                result.pitchRenders.emplace(cell, std::move(render));
            }
            result.audio[cell] = decoded.clip;
            if (known != decodedFiles.end()) continue;
            decodedFiles.emplace(key, decoded.clip);
            result.sessionSources.push_back(decoded.clip);
            result.decodedBytes += bytes;
            // Kits made from Session clips can reuse their decoded file.
            if (!decoded.clip->streamed()) {
                drumSources.try_emplace(location.getFullPathName(), decoded);
                drumCounted.insert(decoded.clip.get());
            }
        }
    for (std::size_t p = 0; p < result.project.sessionPlaylists.size(); ++p) {
        const auto& playlist = result.project.sessionPlaylists[p];
        std::set<std::uint64_t> links;   // cells that share a clip are built once, from the first
        for (std::size_t s = 0; s < playlist.column.size(); ++s) {
            const auto& clip = playlist.column[s];
            if (clip.audioFilePath.isEmpty() || !links.insert(clip.link).second) continue;
            const auto location = resolveProjectAudio(file, clip.audioFilePath);
            const auto key = location == juce::File{} ? clip.audioFilePath : location.getFullPathName();
            const auto miss = [&](const juce::String& why) { result.missing.push_back({false, playlist.track, static_cast<int>(s), key, why, false, playlist.name}); };
            auto known = decodedFiles.find(key);
            if (known == decodedFiles.end()) {
                const auto decoded = location == juce::File{} ? AudioClipImportResult{{}, "The saved audio location is not valid."}
                                                              : importSessionAudioClip(location);
                if (!decoded.clip) { miss(decoded.error); continue; }
                const auto bytes = decoded.clip->decodedBytes();
                if (bytes > maxSessionAudioBytes - result.decodedBytes) { result.error = "Project audio exceeds the 512 MiB session limit."; return; }
                result.decodedBytes += bytes;
                result.sessionSources.push_back(decoded.clip);
                if (!decoded.clip->streamed()) {
                    drumSources.try_emplace(key, decoded);
                    drumCounted.insert(decoded.clip.get());
                }
                known = decodedFiles.emplace(key, decoded.clip).first;
            }
            LoadResult::ParkedAudio parked{known->second, {}};
            if (clip.audioPitch.active()) {
                juce::String error;
                parked.render = prepareSessionPitch(parked.audio, clip.audioPitch, error);
                if (!parked.render) { miss(error); continue; }
            }
            result.parkedAudio.emplace(std::pair{p, s}, std::move(parked));
        }
    }
    result.drums.resize(tracks);
    const auto drumBudget = maxSessionAudioBytes - result.decodedBytes;
    std::size_t cachedDrumBytes{};
    for (int t = 0; t < tracks; ++t) for (int p = 0; p < drumPadCount; ++p) {
        const auto& path = result.project.drumPaths[t][p];
        if (path.isEmpty()) continue;
        const auto location = resolveProjectAudio(file, path);
        const auto key = location == juce::File{} ? path : location.getFullPathName();
        auto found = drumSources.find(key);
        if (found == drumSources.end()) {
            auto decoded = location == juce::File{} ? AudioClipImportResult{{}, "The saved audio location is not valid."} : decodeSessionAudioClip(location);
            if (decoded.clip) {
                const auto bytes = decoded.clip->decodedBytes();
                if (bytes > drumBudget - cachedDrumBytes) { result.error = "Drum audio exceeds memory limit"; return; }
                cachedDrumBytes += bytes;
            }
            found = drumSources.emplace(key, std::move(decoded)).first;
        }
        const auto& decoded = found->second;
        auto view = drumSliceView(decoded.clip, result.project.drumSlices[t][p]);
        if (!view) {
            result.missing.push_back({true, t, p, key, decoded.clip ? "Saved slice exceeds the source audio." : decoded.error});
            continue;
        }
        if (drumCounted.insert(decoded.clip.get()).second) {
            const auto bytes = decoded.clip->decodedBytes();
            if (bytes > maxSessionAudioBytes - result.decodedBytes) { result.error = "Drum audio exceeds memory limit"; return; }
            result.decodedBytes += bytes;
        }
        result.drums[t][p] = std::move(view);
    }
    std::set<std::string> attempted; // a sample used by several channels is decoded once
    for (int c = 0; c < result.project.channelRack.channelCount; ++c) {
        for (const auto& path : result.project.channelRack.info[static_cast<std::size_t>(c)].files()) {   // its sample and a multisample's files
            const auto stored = juce::String::fromUTF8(path.c_str(), static_cast<int>(path.size()));
            const auto location = resolveProjectAudio(file, stored);
            const auto key = (location == juce::File{} ? stored : location.getFullPathName());
            if (!attempted.insert(key.toStdString()).second) continue;
            const auto decoded = location == juce::File{} ? AudioClipImportResult{{}, "The saved audio location is not valid."}
                                                          : decodeRackAudioClip(location);
            if (!decoded.clip) { result.missing.push_back({false, c, 0, key, decoded.error, true}); continue; }
            const auto bytes = decoded.clip->decodedBytes();
            if (bytes > maxSessionAudioBytes - result.decodedBytes) { result.error = "Channel Rack audio exceeds memory limit"; return; }
            result.decodedBytes += bytes; result.rackClips.emplace_back(key.toStdString(), decoded.clip);
        }
    }
}

void ProjectController::finishLoad(const juce::File& file, const LoadResult& result, bool recovered, bool shared) {
    setBusy(false);
    const auto versionOf = std::exchange(openingVersionOf, juce::File{});
    const bool asVersion = versionOf != juce::File{} && !recovered;
    const bool asTemplate = std::exchange(openingTemplate, false) && !recovered && !asVersion;
    if (result.error.isNotEmpty()) { status((asTemplate ? "Template open failed: " : "Open failed: ") + result.error, result.error); return; }
    if (shared && !result.missing.empty()) {
        status("Could not open the shared snapshot", describeOffline(result.missing));
        return;
    }
    releaseReplacedAudio();   // what earlier opens replaced, if the engine has let go of it
    if (result.decodedBytes > maxSessionAudioBytes - retainedBytes) {
        status(asTemplate ? "Template open failed: retained audio memory limit reached" : "Open failed: retained audio memory limit reached",
               "Close and restart Alien Studio to release audio from older sessions.");
        return;
    }
    // T1-04 D7: the engine's track slots are prepared before anything is replaced, so an open that cannot
    // have them leaves the open project as it was.
    const juce::String openFailurePrefix = asTemplate ? "Template open failed" : "Open failed";
    if (!prepareEngineTracks(result.project.trackCount(), openFailurePrefix)) return;
    // T1-04 D8: and so is the Channel Rack's pending-hit queue for its channels.
    if (!prepareRackChannels(result.project.channelRack.channelCount, openFailurePrefix)) return;
    abandonRecording();
    engine.playing.store(false);
    engine.requestedRackClip.store(rack::RackPlayer::noLaunchRequest);
    engine.sceneRackClip.store(rack::RackPlayer::noLaunchRequest);
    for (auto& request : engine.requestedTrackRackClip) request.store(rack::RackPlayer::noLaunchRequest);
    for (auto& request : engine.sceneTrackRackClip) request.store(rack::RackPlayer::noLaunchRequest);
    engine.rackPerformMode.store(false);
    engine.resetRackPlayback.store(true);
    copiedCell = {};
    if (copiedContent && copiedContent->rackClip != 0) copiedContent.reset();
    engine.synchronizedSceneLaunch.store(false);
    if (beforeDocumentReplaced) beforeDocumentReplaced();
    // A slot without a launch mailbox never played; stopping it would only create one (T1-04 D3).
    for (std::size_t track = 0; track < ToneEngine::sessionTracks; ++track)
        if (engine.pianoRollLaunches.reserved(track)) publishStop(track);

    auto loaded = fromProjectData(result.project);
    // PARITY-43: a relative video path is rooted at the project, like audio.
    if (const auto video = resolveProjectAudio(file, loaded.scoring.videoPath); video != juce::File{}) loaded.scoring.videoPath = video.getFullPathName();
    for (int s = 0; s < loaded.sceneCount(); ++s)
        for (int t = 0; t < loaded.trackCount(); ++t) {
            auto clip = loaded.clip(t, s);
            if (clip.audioFilePath.isEmpty()) continue;
            const auto resolved = resolveProjectAudio(file, clip.audioFilePath);
            if (resolved != juce::File{}) {
                clip.audioFilePath = resolved.getFullPathName();
                clip.audioFileName = resolved.getFileName();
            } else {
                clip.audioFileName = MissingMedia::fileNameOf(clip.audioFilePath); // keep the saved reference as written
            }
            const auto cell = static_cast<std::size_t>(s * loaded.trackCount() + t);
            const auto& asset = result.audio[cell];
            clip.audio = asset;
            if (const auto pitched = result.pitchRenders.find(cell); pitched != result.pitchRenders.end()
                && retain(pitched->second->playback))
                clip.audioPitchRender = pitched->second;
            loaded.setClip(t, s, clip);
        }
    for (std::size_t p = 0; p < loaded.sessionPlaylists.size(); ++p) {   // clips in parked playlists
        std::set<std::uint64_t> built;
        for (std::size_t s = 0; s < loaded.sessionPlaylists[p].column.size(); ++s) {
            const auto id = loaded.sessionPlaylists[p].column[s];
            const auto* held = loaded.library.clip(id);
            if (held == nullptr || !built.insert(held->pattern.value).second) continue;
            auto clip = loaded.contentOf(id);
            if (clip.audioFilePath.isEmpty()) continue;
            const auto resolved = resolveProjectAudio(file, clip.audioFilePath);
            if (resolved != juce::File{}) {
                clip.audioFilePath = resolved.getFullPathName();
                clip.audioFileName = resolved.getFileName();
            } else clip.audioFileName = MissingMedia::fileNameOf(clip.audioFilePath);
            if (const auto found = result.parkedAudio.find({p, s}); found != result.parkedAudio.end()) {
                clip.audio = found->second.audio;
                if (found->second.render && retain(found->second.render->playback)) clip.audioPitchRender = found->second.render;
            }
            loaded.setClipContent(id, clip);
        }
    }
    for (const auto& source : result.sessionSources) { registerStream(source); retained.push_back(source); }
    for (int t = 0; t < loaded.trackCount(); ++t) for (int p = 0; p < drumPadCount; ++p) {
        auto& track = loaded.tracks[t];
        if (result.drums[t][p]) track.drumAssets.edit(p) = result.drums[t][p];
        if (track.drumPaths[p].isNotEmpty()) {
            const auto resolved = resolveProjectAudio(file, track.drumPaths[p]);
            if (resolved != juce::File{}) track.drumPaths.edit(p) = resolved.getFullPathName();
        }
        if (result.drums[t][p]) retained.push_back(result.drums[t][p]);
    }
    for (int c = 0; c < loaded.channelRack.channelCount; ++c) {   // point rack samples at where they were found
        loaded.channelRack.info[static_cast<std::size_t>(c)].moveFiles([&](const std::string& path) {
            const auto resolved = resolveProjectAudio(file, juce::String::fromUTF8(path.c_str(), static_cast<int>(path.size())));
            const auto absolute = resolved.getFullPathName().toStdString();
            return resolved != juce::File{} && absolute.size() <= static_cast<std::size_t>(rack::maxSampleBytes) ? absolute : path;
        });
    }
    for (const auto& [path, clip] : result.rackClips) { rackAudio[path] = clip; retained.push_back(clip); }
    retainedBytes += result.decodedBytes;
    doc = std::move(loaded);
    projectFile = (asTemplate || shared || result.imported) ? juce::File{} : recovered ? recoveringFrom : asVersion ? versionOf : file;
    pushDocumentToEngine();
    runtimeDirty = false;
    history.reset(doc);
    // The replaced project's audio, and the rack samples only it used (D14), freed once the engine lets go of them.
    awaitAudioRelease(setAsideRetainedAudio(forgetUnusedRackAudio()));
    // Recovered sessions and opened snapshots start unsaved. Templates start clean and untitled.
    savedId = (recovered || asVersion || shared || result.imported) ? 0 : history.currentId();
    autosavedId = 0;
    if (!recovered) discardRecovery();
    if (!recovered && !asVersion && !asTemplate && !shared && !result.imported) recordRecentProject(file);
    publishChanges(ChangeSet::everything());   // UISCALE-07: a whole project
    if (onDocumentReplaced) onDocumentReplaced();
    historyChanged();
    setVersionChanges(plugin_versions::changes(result.project, installedPluginVersion));   // the plugins are loaded by now
    const auto offline = (result.missing.empty() ? juce::String{}
        : " - " + juce::String(static_cast<int>(result.missing.size())) + " audio file"
          + (result.missing.size() == 1 ? " is" : "s are") + " offline (use Relink audio on the Session tab)")
        + (versionChanges.empty() ? juce::String{} : " - " + plugin_versions::summary(versionChanges));
    juce::StringArray details;
    if (!result.missing.empty()) details.add(describeOffline(result.missing));
    if (!versionChanges.empty()) details.add(plugin_versions::describe(versionChanges));
    const auto offlineDetail = details.joinIntoString("\n");
    if (recovered) status("Recovered unsaved work" + (projectFile != juce::File{} ? " for " + projectFile.getFileName() : juce::String{})
                          + juce::String(juce::CharPointer_UTF8(" \xe2\x80\x94 save to keep it")) + offline, offlineDetail);
    else if (asVersion) status("Opened the version of " + projectFile.getFileName() + " from " + versionLabel(file)
                               + juce::String(juce::CharPointer_UTF8(" \xe2\x80\x94 save to keep it")) + offline, offlineDetail.isEmpty() ? file.getFullPathName() : offlineDetail);
    else if (shared) status("Opened a shared snapshot as an untitled project" + offline, offlineDetail.isEmpty() ? file.getFullPathName() : offlineDetail);
    else if (result.imported) {
        status("Imported " + file.getFileName() + " - save to keep it" + offline, offlineDetail);
        if (onImportReport) onImportReport(file, result.importNotes);
    }
    else if (asTemplate) {
        const auto name = sameFile(file, defaultTemplateFile()) ? juce::String("Default") : templateLabel(file);
        status("New session from template " + name + offline, offlineDetail.isEmpty() ? file.getFullPathName() : offlineDetail);
    }
    else status("Opened " + file.getFileName() + offline, offlineDetail.isEmpty() ? file.getFullPathName() : offlineDetail);
}

void ProjectController::restore(const ProjectDocument& state, const DocumentHistory::Step& step) {
    const auto previous = doc;
    bool reordered = previous.trackCount() != state.trackCount() || previous.sceneCount() != state.sceneCount();
    for (int t = 0; !reordered && t < state.trackCount(); ++t)
        reordered = previous.tracks[static_cast<std::size_t>(t)].id != state.tracks[static_cast<std::size_t>(t)].id;
    for (int s = 0; !reordered && s < state.sceneCount(); ++s)
        reordered = previous.scenes[static_cast<std::size_t>(s)].id != state.scenes[static_cast<std::size_t>(s)].id;
    doc = state;
    doc.library.retainIssuedIdsFrom(previous.library);
    doc.trackRegistry.retainIssuedIdsFrom(previous.trackRegistry);
    // Keep the user's current selection unless the step names a clip. The selection is kept by identity: after
    // undoing a reorder the same track and scene stay selected, wherever they now are (T1-04 E1). One the
    // restored project does not have (undoing its creation) keeps the position, as before.
    const auto follow = [](const auto& items, const auto& before, int selected) {
        if (selected < 0 || selected >= static_cast<int>(before.size())) return selected;
        const auto id = before[static_cast<std::size_t>(selected)].id;
        for (std::size_t i = 0; i < items.size(); ++i) if (items[i].id == id) return static_cast<int>(i);
        return selected;
    };
    doc.selectedTrack = step.focusTrack >= 0 ? step.focusTrack : follow(doc.tracks, previous.tracks, previous.selectedTrack);
    doc.selectedScene = step.focusScene >= 0 ? step.focusScene : follow(doc.scenes, previous.scenes, previous.selectedScene);
    doc.clampSelection();
    doc.channelRack.selectedPattern = juce::jlimit(0, doc.channelRack.patternCount - 1, previous.channelRack.selectedPattern);
    doc.channelRack.nameColumnWidth = previous.channelRack.nameColumnWidth;
    if (reordered) stopEverySlot();
    pushDocumentToEngine();
    if (!reordered) {
        // Live clips pick up restored content; audio changes relaunch.
        for (int t = 0; t < doc.trackCount(); ++t) {
            const auto index = static_cast<std::size_t>(t);
            const int active = engine.activePianoRollClip[index].load();
            const int requested = engine.requestedPianoRollClip[index].load();
            if (requested >= 0 && requested < doc.sceneCount() && requested != active) publishClip(t, requested);
            if (active < 0 || active >= doc.sceneCount() || requested != active) continue;
            const auto& before = previous.clip(t, active);
            const auto& after = doc.clip(t, active);
            if (before.playbackAudio() != after.playbackAudio()) publishClip(t, active);
            else if (!after.isAudioClip() && before.pattern != after.pattern) engine.pianoRollNotes[index].publish(after.notes());
        }
    }
    publishChanges(project_changes::between(previous, doc) | Change::restored);   // UISCALE-07: only what the step changed
    if (onDocumentRestored) onDocumentRestored();
    historyChanged();
}

juce::String ProjectController::describeInvalidSession(const ProjectDocument& d) {
    auto name = oversizedPluginName(d.masterPlugins);
    for (std::size_t t = 0; name.isEmpty() && t < d.tracks.size(); ++t) name = oversizedPluginName(d.tracks[t].plugins);
    if (name.isNotEmpty())
        return "the saved state of " + name + " is too large to store (limit about "
            + juce::String(maxPluginStateChars / (1024 * 1024) * 3 / 4) + " MB per plugin, "
            + juce::String(maxLooperStateChars / (1024 * 1024) * 3 / 4) + " MB for Alien Looper)";
    return "session data is invalid";
}

void ProjectController::prepareClipForTake(int track, int scene, bool replace) {
    const auto index = static_cast<std::size_t>(track);
    const bool live = engine.playing.load() && engine.activePianoRollClip[index].load() == scene;
    if (!replace && take.fixedSteps == 0) {
        if (!live) publishClip(track, scene);
        return;
    }
    auto silent = takeBase();   // a loop recording length plays from the take's start
    silent.clear();
    if (live) {
        engine.pianoRollNotes[index].publish(silent);
        return;
    }
    engine.requestedPianoRollClip[index].store(scene);
    SessionClipLaunch launch;
    launch.pattern = silent;
    launch.clipIndex = scene;
    engine.pianoRollLaunches[index].publish(launch);
}

void ProjectController::syncLiveClip(int track, int scene) {
    const auto index = static_cast<std::size_t>(track);
    if (engine.activePianoRollClip[index].load() == scene) engine.pianoRollNotes[index].publish(doc.clip(track, scene).notes());
    else republishIfLive(track, scene);
}

void ProjectController::previewTake() {
    if (!take.active || !doc.isValidCell(take.track, take.scene)) return;
    if (take.track < 0 || take.track >= static_cast<int>(ToneEngine::sessionTracks)) return;
    if (take.assembler.notes().size() == take.previewedNotes) return;
    const auto index = static_cast<std::size_t>(take.track);
    if (engine.activePianoRollClip[index].load() != take.scene) return;
    if (doc.clip(take.track, take.scene).isAudioClip()) return;
    bool truncated = false;
    engine.pianoRollNotes[index].publish(take.assembler.mergeInto(takeBase(), take.replace, truncated));
    take.previewedNotes = take.assembler.notes().size();
}

void ProjectController::finishTake() {
    RecordingOutcome outcome;
    outcome.track = take.track; outcome.scene = take.scene; outcome.replaced = take.replace;
    outcome.droppedEvents = engine.recording.events.droppedCount() - take.droppedAtStart;
    outcome.noteLimitReached = take.assembler.noteLimitReached();
    outcome.refused = take.refused && !take.cancelled;
    const int track = take.track, scene = take.scene;
    const auto recorded = take.assembler.notes().size();
    const auto assembler = take.assembler;
    const auto takeClip = doc.isValidCell(track, scene) && !doc.clip(track, scene).isAudioClip() ? takeBase() : PianoRollPattern{};
    take.active = false; // before the clip is written: the take no longer owns it
    auto announce = [&] { if (onRecordingFinished) onRecordingFinished(outcome); };

    if (!doc.isValidCell(track, scene) || doc.clip(track, scene).isAudioClip()) {
        outcome.discarded = true;
        announce();
        return;
    }
    if (recorded == 0) { // keep what was there (replace played the clip silent)
        syncLiveClip(track, scene);
        announce();
        return;
    }
    const auto& base = doc.clip(track, scene).notes();
    bool truncated = false;
    const auto merged = assembler.mergeInto(takeClip, take.replace, truncated);   // with a loop recording length, the clip takes it
    outcome.noteLimitReached = outcome.noteLimitReached || truncated;
    outcome.notesAdded = static_cast<int>(merged.notes.size()) - (take.replace ? 0 : static_cast<int>(base.notes.size()));
    const bool changes = !samePianoRollPattern(base, merged);
    outcome.error = recordMidiNotes ? recordMidiNotes(track, scene, merged)
                                    : juce::String("MIDI recording commands are not connected.");
    if (outcome.error.isNotEmpty()) {
        outcome.discarded = true;
        outcome.notesAdded = 0;
    }
    if (!changes || outcome.discarded) syncLiveClip(track, scene);
    announce();
}

bool ProjectController::prepareEngineTracks(int tracks, const juce::String& action) {
    if (engine.prepareTracks(tracks)) return true;
    status(action + ": not enough memory for " + juce::String(tracks) + " tracks",
           "Alien Studio could prepare " + juce::String(engine.preparedTracks())
           + " tracks. Close other programs or open a project with fewer tracks, then try again.");
    return false;
}

bool ProjectController::prepareRackChannels(int channels, const juce::String& action) {
    if (engine.prepareRackChannels(channels)) return true;
    status(action + ": not enough memory for " + juce::String(channels) + " Channel Rack channels",
           "Alien Studio could prepare " + juce::String(engine.preparedRackChannels())
           + " channels. Close other programs or remove Channel Rack channels, then try again.");
    return false;
}

void ProjectController::publishStop(std::size_t track) {
    engine.requestedPianoRollClip[track].store(-1);
    SessionClipLaunch stopped;
    stopped.pattern.clear();
    stopped.clipIndex = -1;
    engine.pianoRollLaunches[track].publish(stopped);
}

void ProjectController::stopEverySlot() {
    abandonRecording(); // tracks or scenes are being renumbered, so the target is no longer valid
    engine.synchronizedSceneLaunch.store(false);
    for (std::size_t track = 0; track < ToneEngine::sessionTracks; ++track) {
        publishStop(track);
        engine.requestedTrackRackClip[track].store(0);
        engine.sceneTrackRackClip[track].store(rack::RackPlayer::noLaunchRequest);
    }
}

void ProjectController::stopSongTake() {
    // Cancelled before the engine saw the request: nothing was recorded.
    if (engine.recording.startRequested.exchange(false)) { finishSongTake(true); return; }
    engine.recording.stopRequested.store(true);
}

void ProjectController::pollSongTake() {
    bool ended = false, refused = false;
    for (RecordEvent event; engine.recording.events.pop(event);) {
        if (event.take != songTake.id) continue;
        for (auto& [track, notes] : songTake.notes)
            if (event.kind == RecordEventKind::end || event.track == track) notes.consume(event);
        if (event.kind == RecordEventKind::refused) refused = true;
        if (event.kind == RecordEventKind::end || event.kind == RecordEventKind::refused) { ended = true; break; }
    }
    if (ended) finishSongTake(refused);
}

namespace {
// The note takes of one finished Song take, ready to install. Each loop pass is a take. A take longer than one clip
// holds (16 bars) is split, and one command holds at most one Take for a track, so piece k of every track goes in
// command k. `outcome` gets the counts of what was prepared.
std::vector<std::vector<recorded_take::Take>> noteTakes(const std::vector<std::pair<int, SongMidiAssembler>>& recorded,
                                                        std::int64_t loopStart, std::int64_t loopEnd,
                                                        ProjectController::SongTakeOutcome& outcome) {
    constexpr std::int64_t bar = timeline::ticksPerBar;
    constexpr std::int64_t chunk = static_cast<std::int64_t>(PianoRollPattern::maxLoopSteps) * PianoRollPattern::ticksPerStep;
    std::vector<std::vector<recorded_take::Take>> commands;
    for (const auto& [track, notes] : recorded) {
        outcome.noteLimitReached = outcome.noteLimitReached || notes.noteLimitReached();
        if (notes.noteCount() == 0) continue;
        std::int64_t first = std::numeric_limits<std::int64_t>::max(), last = 0;
        for (const auto& [cycle, pass] : notes.passes())
            for (const auto& note : pass) { first = std::min(first, note.start); last = std::max(last, note.start + note.length); }
        for (const auto& [cycle, pass] : notes.controls())
            for (const auto& point : pass) { first = std::min(first, point.tick); last = std::max(last, point.tick + 1); }
        // Passes of a loop all cover the loop, so they can be comped against each other.
        const bool looped = first >= loopStart && last <= loopEnd && loopEnd > loopStart;
        const auto start = looped ? loopStart : first / bar * bar;
        const auto end = looped ? loopEnd : (last + bar - 1) / bar * bar;
        std::size_t command = 0;
        for (auto from = start; from < end; from += chunk) {
            recorded_take::Take piece;
            piece.track = track;
            const auto length = std::min(chunk, end - from);
            for (const auto& [cycle, pass] : notes.passes()) {
                PianoRollPattern pattern;
                pattern.loopSteps = static_cast<int>((length + PianoRollPattern::ticksPerStep - 1) / PianoRollPattern::ticksPerStep);
                for (const auto& note : pass) {
                    if (note.start < from || note.start >= from + length) continue;
                    const auto at = static_cast<int>(note.start - from);
                    const auto held = static_cast<int>(std::min(note.length, from + length - note.start));
                    if (pattern.add(note.pitch, PianoRollPattern::fromTicks(at), PianoRollPattern::fromTicks(held), note.velocity) == 0)
                        outcome.noteLimitReached = true;
                    else ++outcome.notes;
                }
                // A controller never makes a take of its own: it would hide the notes under it with none.
                if (pattern.notes.size() == 0) continue;
                if (const auto found = notes.controls().find(cycle); found != notes.controls().end())
                    for (const auto& point : found->second) {
                        if (point.tick < from || point.tick >= from + length) continue;
                        if (!pattern.setControllerPoint({static_cast<int>(point.tick - from), point.controller, point.value}))
                            outcome.noteLimitReached = true;
                    }
                TakePlacement placement;
                placement.start = from; placement.length = length; placement.valid = true;
                piece.passes.push_back(placement);
                piece.patterns.push_back(std::make_shared<const PianoRollPattern>(std::move(pattern)));
            }
            if (piece.patterns.empty()) continue;
            piece.activePass = piece.patterns.size() - 1;
            if (command == commands.size()) commands.emplace_back();
            commands[command++].push_back(std::move(piece));
        }
    }
    return commands;
}
}

void ProjectController::finishSongTake(bool refused) {
    auto& capture = *engine.songTake;
    for (auto& sink : capture.sinks) sink.store(nullptr);
    engine.recording.audioTake.store(false);
    const double firstTick = capture.firstTick.load();
    const auto frames = refused ? 0 : capture.frames.load();
    const double latency = capture.latencySamples.load() + songTake.offsetMs * songTake.sampleRate / 1000.0;   // hardware inputs; an internal source has its own, below
    const auto trackLatency = songTake.internalLatency;
    const int ended = capture.ended.load();
    std::vector<alien::TakePass> passes;
    const int passCount = refused ? 0 : std::clamp(capture.passes.load(), 1, alien::SongTakeCapture::maxPasses);
    for (int k = 0; k < passCount; ++k)
        passes.push_back(k == 0 ? alien::TakePass{0, firstTick}
                                : alien::TakePass{capture.passFrame[static_cast<std::size_t>(k)].load(), capture.passTick[static_cast<std::size_t>(k)].load()});
    auto recordings = std::move(songTake.recordings);
    const auto finished = songTake;
    songTake = {};
    SongTakeOutcome noted;
    noted.refused = refused; noted.abandoned = finished.abandoned;
    if (!recordings.empty()) noted.ended = ended;   // only an audio take reports how it ended
    noted.noteTracks = static_cast<int>(finished.notes.size());
    if (noted.noteTracks > 0) noted.droppedEvents = engine.recording.events.droppedCount() - finished.droppedAtStart;
    // Places the audio takes, if any, with the note takes: one command, so one undo step, unless a note take is long.
    auto place = [this, finished](std::vector<recorded_take::Take> audio, SongTakeOutcome& outcome) {
        auto commands = finished.abandoned || outcome.refused ? std::vector<std::vector<recorded_take::Take>>{}
                            : noteTakes(finished.notes, finished.loopStart, finished.loopEnd, outcome);
        if (commands.empty() && !audio.empty()) commands.emplace_back();
        for (std::size_t k = 0; k < commands.size(); ++k) {
            recorded_take::Prepared prepared{finished.target, k == 0 ? audio : std::vector<recorded_take::Take>{}};
            prepared.takes.insert(prepared.takes.end(), commands[k].begin(), commands[k].end());
            const auto why = recordAudioTakes ? recordAudioTakes(prepared) : juce::String("Recording commands are not connected.");
            if (why.isEmpty()) { if (k == 0) outcome.placed = static_cast<int>(audio.size()); continue; }
            outcome.problems << "The takes could not be placed on the timeline: " << why << " ";
            if (k == 0) { outcome.notes = 0; for (const auto& t : audio) outcome.kept.push_back(t.file); }
            else for (std::size_t rest = k; rest < commands.size(); ++rest)
                for (const auto& t : commands[rest]) for (const auto& pattern : t.patterns) outcome.notes -= static_cast<int>(pattern->notes.size());
            break;
        }
    };
    if (recordings.empty()) {   // only notes: nothing to load
        place({}, noted);
        if (onSongTakeFinished) onSongTakeFinished(noted);
        return;
    }
    struct Loaded { int track{}; RecordingResult result; AudioClipImportResult audio; };
    auto loaded = std::make_shared<std::vector<Loaded>>();
    setBusy(true);
    std::weak_ptr<int> token = alive;
    std::function<juce::ThreadPoolJob::JobStatus()> job = [this, token, recordings, loaded, finished, firstTick, frames, latency, trackLatency, passes, noted, place] {
        for (const auto& [t, recording] : recordings) {
            Loaded item; item.track = t; item.result = recording->finish();
            if (item.result.file.existsAsFile() && !finished.abandoned) item.audio = importSessionAudioClip(item.result.file);
            loaded->push_back(std::move(item));
        }
        juce::MessageManager::callAsync([this, token, loaded, finished, firstTick, frames, latency, trackLatency, passes, noted, place] {
            if (token.lock() == nullptr) return;
            setBusy(false);
            SongTakeOutcome outcome = noted;
            std::vector<recorded_take::Take> takes;
            for (const auto& item : *loaded) {
                if (item.result.error.isNotEmpty() && item.result.writtenFrames > 0) outcome.problems << item.result.error << " ";
                if (!item.result.file.existsAsFile()) continue;
                ++outcome.recorded;
                if (finished.abandoned) { outcome.kept.push_back(item.result.file); continue; }
                if (!item.audio.clip) {
                    outcome.problems << "Could not load " << item.result.file.getFileName() << ": " << item.audio.error << " ";
                    outcome.kept.push_back(item.result.file);
                    continue;
                }
                recorded_take::Take recorded;
                recorded.track = item.track; recorded.file = item.result.file; recorded.clip = item.audio.clip;
                const double takeLatency = item.track >= 0 && item.track < maxSessionTracks && trackLatency[static_cast<std::size_t>(item.track)] >= 0.0
                    ? trackLatency[static_cast<std::size_t>(item.track)] + finished.offsetMs * finished.sampleRate / 1000.0 : latency;
                const timeline::TempoMap tempo{finished.tempoChanges, static_cast<double>(finished.bpm)};
                const auto written = std::min<std::uint64_t>(frames, item.result.writtenFrames);
                if (passes.size() > 1) {
                    // A loop recording: every pass with something in it becomes a take; the last full pass plays.
                    for (const auto& pass : placePasses(tempo, passes, written, finished.sampleRate, takeLatency,
                                                        finished.punch ? finished.punchIn : 0, finished.punch ? finished.punchOut : -1,
                                                        finished.loopStart, finished.loopEnd)) {
                        if (!pass.placement.valid) continue;
                        if (pass.complete || recorded.passes.empty()) recorded.activePass = recorded.passes.size();
                        recorded.passes.push_back(pass.placement);
                    }
                    outcome.passes = std::max(outcome.passes, static_cast<int>(recorded.passes.size()));
                    recorded.placement.valid = !recorded.passes.empty();
                } else {
                    recorded.placement = placeTake(tempo, firstTick, written, finished.sampleRate, takeLatency,
                                                   finished.punch ? finished.punchIn : 0, finished.punch ? finished.punchOut : -1);
                }
                if (!recorded.placement.valid) { outcome.kept.push_back(item.result.file); continue; }
                takes.push_back(std::move(recorded));
            }
            place(takes, outcome);
            if (onSongTakeFinished) onSongTakeFinished(outcome);
        });
        return juce::ThreadPoolJob::jobHasFinished;
    };
    pool.addJob(std::move(job));
}

void ProjectController::markStreamProblemsReported() noexcept {
    for (std::size_t t = 0; t < ToneEngine::sessionTracks; ++t) {
        reportedUnderruns[t] = engine.sessionStreamUnderruns(t);
        reportedStreamFailures[t] = engine.sessionStreamFailures(t);
    }
}

} // namespace alien
