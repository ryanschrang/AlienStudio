#pragma once
#include "StudioWidgets.h"
#include "AudioClipImport.h"
#include "StarterPack.h"
#include "SamplePreviewRender.h"
#include "SamplePreviewTempo.h"
#include "SampleTempoDetect.h"
#include "SampleKeyDetect.h"
#include "SampleDrag.h"
#include "MidiClipDrag.h"
#include "SampleLibrary.h"
#include "SpliceDiscovery.h"
#include "PianoRollScale.h"
#include <algorithm>
#include <functional>
#include <optional>

namespace alien {
class SampleBrowser final : public juce::Component, private juce::ListBoxModel, private juce::Timer {
public:
    SampleBrowser() {
        setName("Local sample browser");
        for (auto* component : std::initializer_list<juce::Component*>{&localMode, &discoverMode, &connectSplice, &folder, &starter, &search, &placeFilter, &collectionFilter, &keyFilter, &bpmFilter, &similarButton, &list, &preview, &stopButton, &session, &song, &status, &empty, &dragDestination, &matchTempo, &sourceTempo, &detectTempo, &tempoLabel, &matchKey, &sourceKey, &targetKey, &detectKey}) addAndMakeVisible(component);
        localMode.setButtonText("Local"); localMode.setName("Sample browser local mode"); localMode.setClickingTogglesState(true); localMode.setRadioGroupId(9101); localMode.setToggleState(true, juce::dontSendNotification);
        localMode.setTooltip("Browse pinned folders and the Starter Pack.");
        // Only react when this radio becomes selected. Deselecting the other radio also
        // fires onClick; without the toggle guard Discover would flip back to Local.
        localMode.onClick = [this] { if (localMode.getToggleState()) setDiscoverMode(false); };
        discoverMode.setButtonText("Discover"); discoverMode.setName("Sample browser discover mode"); discoverMode.setClickingTogglesState(true); discoverMode.setRadioGroupId(9101);
        discoverMode.setTooltip("Splice-style discovery. Offline catalog works without sign-in; live Splice MCP needs a later OAuth slice.");
        discoverMode.onClick = [this] { if (discoverMode.getToggleState()) setDiscoverMode(true); };
        connectSplice.setButtonText("Connect Splice"); connectSplice.setName("Connect Splice");
        connectSplice.setTooltip("OAuth sign-in and credit downloads ship in later Splice slices (S2–S4). Offline Discover works now.");
        connectSplice.setEnabled(false);
        dragDestination.setName("Sample drag destination"); dragDestination.addItem("Drag into Session", 1); dragDestination.addItem("Drag into Song", 2); dragDestination.setSelectedId(1);
        dragDestination.setTooltip("Dragging a sample reveals this editor. Drop it onto an empty Session cell or a free Song lane position.");
        list.setTooltip("Drag a sample to import it. Choose Session or Song above; the editor opens when dragging starts. Drag a MIDI clip into the piano roll, or a drum groove onto the Channel Rack.");
        matchTempo.setButtonText("Match tempo"); matchTempo.setName("Match sample preview tempo");
        matchTempo.setTooltip("Match the project tempo, or the tempo at the Song playhead (cursor while stopped). While playing, start on the next quarter-note beat. In the Song, a preview follows the tempo changes in its five seconds. When the tempo, the project key or the Song position changes during a preview, it is matched again.");
        matchTempo.onClick = [this] { stop(); updateButtons(); };
        sourceTempo.setName("Sample source BPM"); sourceTempo.setRange(30, 300, .1); sourceTempo.setValue(120);
        sourceTempo.setSliderStyle(juce::Slider::IncDecButtons); sourceTempo.setTextBoxStyle(juce::Slider::TextBoxLeft, false, 65, 24);
        sourceTempo.setTooltip("Source BPM of the selected sample. Type it, or press Detect BPM. Only preview is stretched.");
        sourceTempo.onValueChange = [this] { stop(); updateButtons(); };
        detectTempo.setButtonText("Detect BPM"); detectTempo.setName("Detect sample BPM");
        detectTempo.setTooltip("Estimate the selected sample's tempo from its first minute and fill in Source BPM. It can be off by half or double, so check it by ear.");
        detectTempo.onClick = [this] { detect(); };
        tempoLabel.setText("Source BPM   |   Project: 120 BPM", juce::dontSendNotification); tempoLabel.setFont(ui::font(11));
        for (auto* key : {&sourceKey, &targetKey}) {
            for (int i = 0; i < 12; ++i) key->addItem(previewKeyNames[i], i + 1);
            key->setSelectedId(1, juce::dontSendNotification); key->onChange = [this] { stop(); updateButtons(); };
        }
        targetKey.addSeparator();
        targetKey.addItem("Project", projectKeyId);
        sourceKey.setName("Sample source key"); sourceKey.setTooltip("Root key of the selected sample. Choose it, or press Detect key.");
        targetKey.setName("Sample preview target key"); targetKey.setTooltip("Choose a root or Project to follow the project scale's root. Preview shifts by at most six semitones.");
        matchKey.setButtonText("Match key"); matchKey.setName("Match sample preview key");
        matchKey.setTooltip("Shift the preview's pitch from the source key to the target key. Only preview is changed.");
        matchKey.onClick = [this] { stop(); updateButtons(); };
        detectKey.setButtonText("Detect key"); detectKey.setName("Detect sample key");
        detectKey.setTooltip("Estimate the selected sample's key from its first minute and fill in the source key. It can be the relative major or minor instead, so check it by ear.");
        detectKey.onClick = [this] { detectSampleKeyNow(); };
        folder.setButtonText("Add place..."); folder.setTooltip("Pin another sample folder. Pinned places stay in the library and are searched together."); folder.onClick = [this] { chooseFolder(); };
        starter.setButtonText("Starter Pack"); starter.setTooltip("Drum sounds that come with Alien Studio");
        starter.onClick = [this] { showStarterPack(); };
        search.setName("Sample search"); search.setTextToShowWhenEmpty(juce::String("Search ") + audio_import::shortFormatList + " / MIDI, tags, BPM and key", ui::colours::textFaint);
        search.onTextChange = [this] { rebuild(); }; search.onReturnKey = [this] { audition(); }; search.onEscapeKey = [this] { stop(); };
        placeFilter.setName("Sample places"); placeFilter.setTooltip("This folder is a one-off scan. All places searches every pinned folder from the saved library.");
        collectionFilter.setName("Sample collection"); collectionFilter.setTooltip("Favorites and colour-coded collections. New collection... adds one.");
        keyFilter.setName("Sample key filter"); keyFilter.setTooltip("Show samples whose saved key matches. Key is read from the file name, or from Detect key.");
        bpmFilter.setName("Sample BPM filter"); bpmFilter.setTextToShowWhenEmpty("BPM", ui::colours::textFaint);
        bpmFilter.setTooltip("Saved BPM. Try 128, 120-140, >100 or <90.");
        bpmFilter.onTextChange = [this] { if (!libraryEvents) rebuild(); };
        similarButton.setName("Find similar sounds"); similarButton.setButtonText("Find similar");
        similarButton.setTooltip("Rank the current list by the sound of the selection. The first pass reads audio in the background and saves the result in the library.");
        similarButton.onClick = [this] { if (similarActive) clearSimilar(); else findSimilar(); };
        keyFilter.addItem("Any", 1);
        for (int i = 0; i < 12; ++i) keyFilter.addItem(previewKeyNames[i], i + 2);
        keyFilter.setSelectedId(1, juce::dontSendNotification);
        keyFilter.onChange = [this] { if (!libraryEvents) rebuild(); };
        collectionFilter.onChange = [this] { collectionChanged(); };
        placeFilter.onChange = [this] { placeChanged(); };
        refreshLibraryCombos();
        empty.setText("No matching samples", juce::dontSendNotification); empty.setInterceptsMouseClicks(false, false);
        list.setColour(juce::ListBox::backgroundColourId, ui::colours::inset);
        list.setName("Sample results"); list.setModel(this); list.setRowHeight(26);
        preview.setButtonText("Preview 5s"); preview.onClick = [this] { audition(); };
        stopButton.setButtonText("Stop"); stopButton.onClick = [this] { stop(); };
        session.setButtonText("Import to empty Session cell"); session.onClick = [this] { if (canImport && selectedIsSample() && onImport) { stop(); onImport(selectedFile(), false); } };
        song.setButtonText("Import to Song cursor"); song.onClick = [this] { if (canImportSong && selectedIsSample() && onImport) { stop(); onImport(selectedFile(), true); } };
        status.setText("Choose a folder to browse local samples.", juce::dontSendNotification);
        updateButtons();
        applyModeVisibility();
        // Open on the Starter Pack, so there is something to browse before any folder is chosen.
        if (starterFolder.isDirectory()) scan(starterFolder);
    }
    ~SampleBrowser() override { stopTimer(); stop(); cancelled->store(true); pool.removeAllJobs(true, -1); list.setModel(nullptr); }
    std::function<void(bool)> onDragStarted;
    // A MIDI clip started dragging: the owner shows where it can be dropped (the piano roll, or the Channel Rack for a groove).
    std::function<void(const juce::File&)> onMidiDragStarted;
    std::function<void(const SessionAudioClip&, bool matchTempo)> onPreview;
    std::function<void()> onStop;
    std::function<void(const juce::File&, bool)> onImport;
    // Refresh at the click/Enter event as well as on the owner's regular UI tick.
    std::function<sample_preview::TempoTarget()> tempoForPreview;
    // Whether the preview last handed to onPreview is still queued or playing (the engine's SamplePreview).
    std::function<bool()> previewSounding;
    void setProjectTempo(double bpm) {
        setTransportTempo({bpm, false});
    }
    // A tempo change while a matched preview is rendering or sounding renders it again at the new tempo
    // (it restarts from the sample's start, on the next beat while playing); with nothing sounding, the
    // next Preview uses the new tempo.
    void setTransportTempo(sample_preview::TempoTarget target) { setTransportTempo(target, true); }
    void setTransportTempo(sample_preview::TempoTarget target, bool rematch) {
        const bool tempoChanged = target.bpm != projectTempo;
        // A preview following the Song's tempo course plays through the map's changes by itself; only an
        // edit of the map or loop (a new fingerprint) needs it matched again.
        const bool mapEdited = target.song && songTempo && target.map != latestMap;
        const bool matchedLive = previewLive() && matchTempo.getToggleState(), courseLive = followingCourse && matchedLive;
        latestCourse = std::move(target.course); latestMap = target.map;
        if (matchedLive && mapEdited && rematch && !tempoChanged) {
            matchAgainOrStop("Song tempo map changed. Matching the preview again...", "Song tempo map changed. ", "Press Preview to hear the new tempo.", false);
            return;
        }
        if (!tempoChanged && target.song == songTempo) return;
        if (courseLive && target.song == songTempo && !mapEdited) {
            projectTempo = target.bpm;
            tempoLabel.setText("Source BPM   |   Song: " + juce::String(projectTempo, 1) + " BPM", juce::dontSendNotification);
            return;
        }
        projectTempo = target.bpm;
        songTempo = target.song;
        const juce::String context = songTempo ? "Song" : "Project";
        tempoLabel.setText("Source BPM   |   " + context + ": " + juce::String(projectTempo, 1) + " BPM", juce::dontSendNotification);
        if (tempoChanged && matchTempo.getToggleState()) {
            if (rematch) matchAgainOrStop(context + " tempo changed to " + juce::String(projectTempo, 1) + " BPM. Matching the preview again...",
                                          context + " tempo changed. ", "Press Preview to hear the new tempo.", false);
            else stop();
        }
        updateButtons();
    }
    void setProjectScale(const ProjectMusicalScale& scale) {
        const auto root = scale.defined && scale.valid() ? std::optional<int>{scale.rootPitchClass} : std::nullopt;
        if (projectRoot == root) return;
        projectRoot = root;
        if (followsProjectKey()) {
            if (projectRoot) matchAgainOrStop("Project key changed. Matching the preview again...", "Project key changed. ", "Press Preview to hear the new key.", true);
            else { stop(); setStatus(missingProjectKey); }
        }
        updateButtons();
    }
    void focusSearch() { search.grabKeyboardFocus(); }
    bool isDiscoverMode() const noexcept { return discoverActive; }
    void setDiscoverMode(bool enabled) {
        if (discoverActive == enabled) {
            localMode.setToggleState(!enabled, juce::dontSendNotification);
            discoverMode.setToggleState(enabled, juce::dontSendNotification);
            return;
        }
        stop();
        discoverActive = enabled;
        localMode.setToggleState(!enabled, juce::dontSendNotification);
        discoverMode.setToggleState(enabled, juce::dontSendNotification);
        applyModeVisibility();
        if (enabled) {
            // Drop in-flight Local scan / similar / library-index jobs so their completions
            // cannot overwrite Discover status or re-enable similar results. Remember what to
            // resume when returning to Local (scan clears files immediately; a show-all index
            // may never merge). Prefer an in-flight scan's root over a stale folderRoot.
            // pendingShowAllIndex stays as set by an in-flight indexPlaceAsync(..., true).
            if (!libraryView && files.empty() && !resumeFolderScan.isDirectory()) {
                if (folderRoot.isDirectory()) resumeFolderScan = folderRoot;
                else if (starterFolder.isDirectory()) resumeFolderScan = starterFolder;
            }
            cancelled->store(true);
            cancelled = std::make_shared<std::atomic<bool>>(false);
            clearSimilarList();
            discoveryClient.mode = splice::Mode::offlineDemo;
            rebuildDiscover();
        } else {
            discoveryHits.clear();
            const auto folderToRescan = resumeFolderScan;
            const bool indexAgain = pendingShowAllIndex;
            resumeFolderScan = {};
            if (libraryView) {
                // Keep a single pinned place selected across Discover; showLibraryResults()
                // always resets placeScope to All places.
                if (placeScope >= 0 && placeScope < catalog.placeCount())
                    showPlaceResults(placeScope);
                else
                    showLibraryResults();
                if (indexAgain) indexPlaceAsync(-1, true);
            } else if (folderToRescan.isDirectory() && files.empty()) {
                // scan() clears pendingShowAllIndex; restore so the watch timer can finish
                // the interrupted show-all index after the folder scan (starting index now
                // would cancel the scan).
                scan(folderToRescan);
                pendingShowAllIndex = indexAgain;
            } else {
                refreshLibraryCombos();
                rebuild();
                if (!folderRoot.isDirectory()) setStatus("Choose a folder to browse local samples.");
                else setStatus(juce::String(static_cast<int>(files.size())) + " local files. Preview is isolated.");
                if (indexAgain) indexPlaceAsync(-1, true);
            }
            if (watchLibrary && catalog.placeCount() > 0) startTimer(3000);
        }
        resized();
    }
    void transportSeek() {
        if (!matchTempo.getToggleState()) return;
        matchAgainOrStop("Song position changed. Aligning the preview again...", "Song position changed. ", "Press Preview to align to the new position.", true);
    }
    // Browses the Starter Pack that ships with Alien Studio; tests point it at another folder.
    void setStarterFolder(const juce::File& root) { starterFolder = root; updateButtons(); }
    void showStarterPack() { if (starterFolder.isDirectory()) scan(starterFolder); }
    samplelib::Library& library() noexcept { return catalog; }
    void useLibraryStore(const juce::File& file) { catalogFile = file; }
    // Loads the saved places, tags and fingerprints. An empty file leaves the Starter Pack scan alone.
    void loadPersistedLibrary() {
        if (catalogFile == juce::File{}) catalogFile = samplelib::defaultLibraryFile();
        if (!catalog.load(catalogFile)) {
            setStatus("The sample library file could not be read, so a new one was started. Add your folders again.");
            refreshLibraryCombos();
            return;
        }
        if (catalog.placeCount() == 0) return;
        watchLibrary = true;
        showLibraryResults();
    }
    void showLibraryResults() {
        stop(); cancelled->store(true); cancelled = std::make_shared<std::atomic<bool>>(false);
        libraryView = true; placeScope = -1; clearSimilarList();
        files.clear();
        for (const auto& path : catalog.paths()) files.emplace_back(path);
        refreshLibraryCombos(); rebuild(); setStatus(libraryStatus());
        if (watchLibrary && isShowing()) startTimer(3000);
    }
    void showPlaceResults(int scope) {
        if (scope < 0 || scope >= catalog.placeCount()) { showLibraryResults(); return; }
        stop(); cancelled->store(true); cancelled = std::make_shared<std::atomic<bool>>(false);
        libraryView = true; placeScope = scope; clearSimilarList();
        files.clear();
        for (const auto& path : catalog.pathsInPlace(placeScope)) files.emplace_back(path);
        refreshLibraryCombos(); rebuild();
        setStatus(catalog.placeAt(placeScope).name + " — " + juce::String(static_cast<int>(files.size())) + " files in this place.");
        if (watchLibrary && isShowing()) startTimer(3000);
    }
    void setImportEnabled(bool enabled, bool songEnabled) { canImport = enabled; canImportSong = songEnabled; updateButtons(); }
    juce::File selectedFile() const {
        const int row = list.getSelectedRow();
        if (discoverActive) {
            if (row < 0 || row >= static_cast<int>(discoveryHits.size())) return {};
            return splice::resolvePackFile(discoveryHits[static_cast<std::size_t>(row)], starterFolder);
        }
        return row >= 0 && row < static_cast<int>(matches.size()) ? matches[static_cast<std::size_t>(row)] : juce::File{};
    }
    juce::var dragDescriptionFor(int row) const {
        if (discoverActive) {
            if (row < 0 || row >= static_cast<int>(discoveryHits.size())) return {};
            const auto file = splice::resolvePackFile(discoveryHits[static_cast<std::size_t>(row)], starterFolder);
            if (file == juce::File{}) return {};
            return mididrag::supported(file) ? mididrag::encode(file) : sampledrag::encode(file);
        }
        if (row < 0 || row >= static_cast<int>(matches.size())) return {};
        const auto& file = matches[static_cast<std::size_t>(row)];
        return mididrag::supported(file) ? mididrag::encode(file) : sampledrag::encode(file);
    }
    // The selected row is an audio sample that can be previewed and imported; a MIDI clip is only dragged.
    bool selectedIsSample() const { const auto file = selectedFile(); return file.existsAsFile() && !mididrag::supported(file); }
    int resultCount() const { return discoverActive ? static_cast<int>(discoveryHits.size()) : static_cast<int>(matches.size()); }
    void setStatus(const juce::String& text) { status.setText(text, juce::dontSendNotification); }
    void stop() {
        previewCancelled->store(true); ++previewGeneration; previewPending = false; followingCourse = false; if (onStop) onStop();
        if (detecting.isNotEmpty()) { setStatus(detecting + " detection stopped."); detecting.clear(); updateButtons(); }
    }
    void visibilityChanged() override { if (!isShowing()) stop(); }
    void resized() override {
        auto r = getLocalBounds();
        auto mode = r.removeFromTop(26);
        localMode.setBounds(mode.removeFromLeft(64)); mode.removeFromLeft(4);
        discoverMode.setBounds(mode.removeFromLeft(84)); mode.removeFromLeft(6);
        connectSplice.setBounds(mode.removeFromRight(118));
        r.removeFromTop(4);
        auto top = r.removeFromTop(28); starter.setBounds(top.removeFromRight(110)); top.removeFromRight(6); folder.setBounds(top); r.removeFromTop(4); search.setBounds(r.removeFromTop(24)); r.removeFromTop(4);
        auto libraryRow = r.removeFromTop(24); similarButton.setBounds(libraryRow.removeFromRight(86)); libraryRow.removeFromRight(4); bpmFilter.setBounds(libraryRow.removeFromRight(54)); libraryRow.removeFromRight(4); keyFilter.setBounds(libraryRow.removeFromRight(46)); libraryRow.removeFromRight(4); collectionFilter.setBounds(libraryRow.removeFromRight(88)); libraryRow.removeFromRight(4); placeFilter.setBounds(libraryRow); r.removeFromTop(4); dragDestination.setBounds(r.removeFromTop(24)); r.removeFromTop(4);
        tempoLabel.setBounds(r.removeFromTop(18)); auto tempo = r.removeFromTop(26); sourceTempo.setBounds(tempo.removeFromLeft(108)); tempo.removeFromLeft(6); detectTempo.setBounds(tempo.removeFromLeft(84)); tempo.removeFromLeft(6); matchTempo.setBounds(tempo); r.removeFromTop(4);
        auto key = r.removeFromTop(26); sourceKey.setBounds(key.removeFromLeft(64)); key.removeFromLeft(6); targetKey.setBounds(key.removeFromLeft(64)); key.removeFromLeft(6); detectKey.setBounds(key.removeFromLeft(78)); key.removeFromLeft(6); matchKey.setBounds(key); r.removeFromTop(6);
        status.setBounds(r.removeFromBottom(38)); song.setBounds(r.removeFromBottom(28)); r.removeFromBottom(4); session.setBounds(r.removeFromBottom(28)); r.removeFromBottom(6);
        auto buttons = r.removeFromBottom(28); preview.setBounds(buttons.removeFromLeft(100)); buttons.removeFromLeft(6); stopButton.setBounds(buttons.removeFromLeft(60)); r.removeFromBottom(6); list.setBounds(r); empty.setBounds(r.reduced(8));
    }
    void scan(const juce::File& root) {
        stop(); cancelled->store(true); cancelled = std::make_shared<std::atomic<bool>>(false);
        // A folder browse replaces a waiting show-all library switch; do not revive it later.
        pendingShowAllIndex = false;
        libraryView = false; placeScope = -1; clearSimilarList(); resumeFolderScan = root;
        const auto cancel = cancelled; files.clear(); refreshLibraryCombos(); rebuild(); setStatus("Searching sample folder...");
        juce::Component::SafePointer<SampleBrowser> safe(this);
        pool.addJob([safe, root, cancel] {
            std::vector<juce::File> found; int inspected = 0;
            for (const auto& entry : juce::RangedDirectoryIterator(root, true, "*", juce::File::findFilesAndDirectories, juce::File::FollowSymlinks::no)) {
                if (cancel->load() || ++inspected > 50000) break;
                const auto file = entry.getFile();
                if (file.existsAsFile() && supported(file)) found.push_back(file);
                if (found.size() >= 5000) break;
            }
            std::sort(found.begin(), found.end(), [](const auto& a, const auto& b) { return a.getFullPathName().compareNatural(b.getFullPathName()) < 0; });
            juce::MessageManager::callAsync([safe, root, cancel, found = std::move(found)]() mutable {
                if (!safe || cancel->load() || safe->discoverActive) return;
                safe->resumeFolderScan = {};
                safe->folderRoot = root; safe->files = std::move(found); safe->refreshLibraryCombos(); safe->rebuild();
                const auto clips = static_cast<int>(std::count_if(safe->files.begin(), safe->files.end(), [](const auto& f) { return mididrag::supported(f); }));
                safe->setStatus(juce::String(static_cast<int>(safe->files.size()) - clips) + " samples" + (clips > 0 ? " and " + juce::String(clips) + " MIDI clips" : juce::String())
                                + " (limit 5,000 files / 50,000 entries). Preview is isolated; set source BPM to match the project tempo.");
            });
        });
    }
    static bool supported(const juce::File& file) { return audio_import::isSupportedFile(file) || mididrag::supported(file); }
private:
    void chooseFolder() {
        chooser = std::make_unique<juce::FileChooser>("Add a sample place", folderRoot.isDirectory() ? folderRoot : juce::File{});
        juce::Component::SafePointer<SampleBrowser> safe(this);
        chooser->launchAsync(juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectDirectories, [safe](const auto& choice) {
            if (!safe || !choice.getResult().isDirectory()) return;
            if (safe->catalogFile == juce::File{}) safe->catalogFile = samplelib::defaultLibraryFile();
            juce::String error;
            if (!safe->catalog.addPlace(choice.getResult(), error)) { safe->setStatus(error); return; }
            safe->saveCatalog();
            safe->watchLibrary = true;
            safe->indexPlaceAsync(safe->catalog.placeCount() - 1, true);
        });
    }
    void rebuild() {
        if (discoverActive) { rebuildDiscover(); return; }
        const auto selected = selectedFile(); stop(); matches.clear();
        const auto terms = juce::StringArray::fromTokens(search.getText().toLowerCase(), false);
        const auto bpm = samplelib::parseBpmFilter(bpmFilter.getText());
        auto accept = [&](const juce::File& file) {
            if (libraryView) {
                samplelib::Filter filter;
                filter.favoritesOnly = collectionFilter.getSelectedId() == favoritesItem;
                if (collectionFilter.getSelectedId() >= collectionItemBase) {
                    const int index = collectionFilter.getSelectedId() - collectionItemBase;
                    if (juce::isPositiveAndBelow(index, catalog.collectionCount())) filter.collectionId = catalog.collectionAt(index).id;
                }
                if (keyFilter.getSelectedId() > 1) filter.keyRoot = keyFilter.getSelectedId() - 2;
                if (!bpm.valid) return;
                filter.bpmMin = bpm.min; filter.bpmMax = bpm.max;
                if (!catalog.passes(file, filter)) return;
            }
            const auto name = (libraryView ? catalog.searchBlob(file) : file.getRelativePathFrom(folderRoot)).toLowerCase();
            for (const auto& term : terms) if (term.isNotEmpty() && !name.contains(term)) return;
            matches.push_back(file);
        };
        if (similarActive) { for (const auto& path : similarPaths) accept(juce::File(path)); }
        else for (const auto& file : files) accept(file);
        list.updateContent(); list.deselectAllRows();
        if (!matches.empty()) { const auto found = std::find(matches.begin(), matches.end(), selected); list.selectRow(found == matches.end() ? 0 : static_cast<int>(found - matches.begin())); }
        updateButtons(); repaint();
    }
    void rebuildDiscover() {
        const auto previousId = juce::isPositiveAndBelow(list.getSelectedRow(), static_cast<int>(discoveryHits.size()))
            ? discoveryHits[static_cast<std::size_t>(list.getSelectedRow())].id : juce::String{};
        stop();
        const auto bpm = samplelib::parseBpmFilter(bpmFilter.getText());
        if (!bpm.valid) {
            discoveryHits.clear();
            list.updateContent(); list.deselectAllRows();
            setStatus("BPM filter not understood. Try 128, 120-140, >100 or <90.");
            updateButtons(); repaint();
            return;
        }
        splice::Query query;
        query.text = search.getText();
        query.bpmMin = bpm.min; query.bpmMax = bpm.max;
        if (keyFilter.getSelectedId() > 1) query.keyRoot = keyFilter.getSelectedId() - 2;
        const auto result = discoveryClient.search(query);
        discoveryHits = result.assets;
        list.updateContent(); list.deselectAllRows();
        int select = discoveryHits.empty() ? -1 : 0;
        if (previousId.isNotEmpty()) {
            for (int i = 0; i < static_cast<int>(discoveryHits.size()); ++i)
                if (discoveryHits[static_cast<std::size_t>(i)].id == previousId) { select = i; break; }
        }
        if (select >= 0) list.selectRow(select);
        setStatus(result.status);
        updateButtons();
        repaint();
    }
    void applyModeVisibility() {
        const bool local = !discoverActive;
        for (auto* c : std::initializer_list<juce::Component*>{&folder, &starter, &placeFilter, &collectionFilter, &similarButton})
            c->setVisible(local);
        // Discover keeps search, key/BPM filters, and the Session/Song drag destination.
        // Connect stays visible but disabled until S2.
        dragDestination.setVisible(true);
        keyFilter.setVisible(true);
        bpmFilter.setVisible(true);
        connectSplice.setVisible(true);
        search.setTextToShowWhenEmpty(discoverActive
            ? juce::String("Search offline Discover (tags, BPM, key) — Splice live search later")
            : juce::String("Search ") + audio_import::shortFormatList + " / MIDI, tags, BPM and key",
            ui::colours::textFaint);
    }
    juce::String previewProblem() const {
        if (followsProjectKey() && !projectRoot) return missingProjectKey;
        const bool sync = matchTempo.getToggleState();
        const double sourceBpm = sourceTempo.getValue();
        if (sync && !validPreviewTempoRatio(sourceBpm, projectTempo)) return "Use a source/project tempo ratio between 0.5 and 2.";
        if (!validPreviewSettings(sync, sourceBpm, projectTempo, keyShift())) return "This key shift and tempo ratio together stretch the sample too far.";
        return {};
    }
    void updateButtons() {
        const bool selected = selectedIsSample();
        const auto problem = previewProblem();
        starter.setEnabled(starterFolder.isDirectory()); empty.setVisible(resultCount() == 0);
        preview.setEnabled(selected && problem.isEmpty());
        detectTempo.setEnabled(!discoverActive && selected && detecting.isEmpty());
        detectKey.setEnabled(!discoverActive && selected && detecting.isEmpty());
        similarButton.setEnabled(!discoverActive && (similarActive || selected));
        preview.setTooltip(problem.isEmpty() ? "Preview up to five seconds without changing the project" : problem);
        session.setEnabled(selected && canImport); song.setEnabled(selected && canImportSong);
        if (discoverActive && !selected && juce::isPositiveAndBelow(list.getSelectedRow(), static_cast<int>(discoveryHits.size()))) {
            const auto& hit = discoveryHits[static_cast<std::size_t>(list.getSelectedRow())];
            if (hit.remoteOnly)
                preview.setTooltip("Remote Discover hit — Splice download (S4) is not in this slice. Offline Starter Pack rows still preview.");
        }
    }
    // One job at a time with preview: it shares the cancel flag and generation, so a new
    // selection, a typed value, Stop or leaving the browser all discard the result.
    template <class Run, class Finish>
    void runDetection(const juce::String& what, Run run, Finish finish) {
        const auto file = selectedFile(); stop(); if (!selectedIsSample()) return;
        previewCancelled = std::make_shared<std::atomic<bool>>(false); const auto cancel = previewCancelled;
        const auto generation = previewGeneration; detecting = what; updateButtons(); setStatus("Detecting " + what.toLowerCase() + "...");
        juce::Component::SafePointer<SampleBrowser> safe(this);
        pool.addJob([safe, file, generation, cancel, run, finish] {
            if (cancel->load()) return;
            auto result = std::make_shared<decltype(run(file, *cancel))>(run(file, *cancel));
            juce::MessageManager::callAsync([safe, generation, result, finish] {
                if (!safe || generation != safe->previewGeneration) return;
                safe->detecting.clear(); finish(*safe, *result); safe->updateButtons();
            });
        });
    }
    void detect() {
        runDetection("Tempo", [](const juce::File& file, const std::atomic<bool>& cancel) { return detectSampleTempo(file, cancel); },
            [](SampleBrowser& browser, const SampleTempoResult& result) {
                if (!result.tempo) { browser.setStatus(result.message); return; }
                browser.sourceTempo.setValue(result.tempo->bpm, juce::dontSendNotification);
                if (browser.catalog.noteTempo(browser.selectedFile(), result.tempo->bpm)) browser.saveCatalog();
                browser.setStatus("Estimated " + juce::String(result.tempo->bpm, 1) + " BPM. It can be off by half or double, so check it by ear.");
            });
    }
    void detectSampleKeyNow() {
        runDetection("Key", [](const juce::File& file, const std::atomic<bool>& cancel) { return detectSampleKey(file, cancel); },
            [](SampleBrowser& browser, const SampleKeyResult& result) {
                if (!result.key) { browser.setStatus(result.message); return; }
                const auto& key = *result.key;
                browser.sourceKey.setSelectedId(key.root + 1, juce::dontSendNotification);
                if (browser.catalog.noteKey(browser.selectedFile(), key.root, key.minor)) browser.saveCatalog();
                browser.setStatus("Estimated " + juce::String(previewKeyNames[key.root]) + (key.minor ? " minor" : " major") + ". It can be the relative "
                    + previewKeyNames[key.relativeRoot()] + (key.minor ? " major" : " minor") + " instead, so check it by ear.");
            });
    }
    // A change that a sounding (or rendering) matched preview no longer fits: render it again, or, with nothing
    // sounding or a new setting it cannot meet, stop and say so.
    bool previewLive() const { return previewPending || (previewSounding && previewSounding()); }
    void matchAgainOrStop(const juce::String& again, const juce::String& changed, const juce::String& idle, bool refreshTempo) {
        const bool live = previewLive();
        if (refreshTempo && live && tempoForPreview) setTransportTempo(tempoForPreview(), false);
        if (live && previewProblem().isEmpty() && selectedIsSample()) { audition(false); setStatus(again); return; }
        stop();
        setStatus(changed + (live && previewProblem().isNotEmpty() ? previewProblem() : idle));
    }
    // A Song preview whose course has tempo changes is rendered for the beat it was expected to start on;
    // if the render took long enough that it would now start later, it is rendered again (twice at most).
    static constexpr int maxCourseRetries = 2;
    void audition(bool refreshTempo = true, int attempt = 0) {
        if (refreshTempo && tempoForPreview) setTransportTempo(tempoForPreview(), false);
        const auto file = selectedFile(); stop(); if (file == juce::File{}) return;
        if (mididrag::supported(file)) { setStatus(midiHint); return; }
        if (const auto problem = previewProblem(); problem.isNotEmpty()) { setStatus(problem); return; }
        previewCancelled = std::make_shared<std::atomic<bool>>(false); const auto cancel = previewCancelled;
        const bool sync = matchTempo.getToggleState(); const double sourceBpm = sourceTempo.getValue(), targetBpm = projectTempo;
        const int semitones = keyShift();
        const auto generation = previewGeneration; setStatus(sync || semitones != 0 ? "Matching preview tempo and key..." : "Loading preview...");
        juce::String keyText;
        if (semitones != 0 || followsProjectKey()) keyText = juce::String(previewKeyNames[sourceKey.getSelectedId() - 1]) + " to " + previewKeyNames[targetPitchClass()]
                                      + " (" + (semitones > 0 ? "+" : "") + juce::String(semitones) + " semitones)";
        juce::Component::SafePointer<SampleBrowser> safe(this);
        auto course = sync && songTempo ? latestCourse : std::vector<sample_preview::TempoSpan>{};
        previewPending = true; followingCourse = course.size() > 1;
        pool.addJob([safe, file, generation, cancel, sync, sourceBpm, targetBpm, semitones, keyText, course, attempt] {
            if (cancel->load()) return;
            bool stoppedAtTempo = false;
            auto result = std::make_shared<AudioClipImportResult>(course.size() > 1
                ? renderSamplePreview(file, sourceBpm, course, *cancel, semitones, stoppedAtTempo)
                : renderSamplePreview(file, sync, sourceBpm, course.empty() ? targetBpm : course.front().bpm, *cancel, semitones));
            juce::MessageManager::callAsync([safe, generation, result, sync, sourceBpm, targetBpm, keyText, course, attempt, stoppedAtTempo] {
                if (!safe || generation != safe->previewGeneration || !safe->isShowing()) return;
                safe->previewPending = false;
                if (!result->clip) { safe->setStatus(result->error); return; }
                if (course.size() > 1 && safe->latestCourse != course && attempt < maxCourseRetries) { safe->audition(false, attempt + 1); return; }
                auto low = targetBpm, high = targetBpm;
                if (!course.empty()) { low = high = course.front().bpm; for (const auto& span : course) { low = std::min(low, span.bpm); high = std::max(high, span.bpm); } }
                const auto tempoText = !sync ? juce::String("original tempo")
                    : course.size() > 1 ? juce::String(sourceBpm, 1) + " BPM following the Song tempo (" + juce::String(low, 1) + " to " + juce::String(high, 1) + " BPM)"
                        + (stoppedAtTempo ? juce::String(", ending at a tempo it cannot stretch to") : juce::String())
                    : juce::String(sourceBpm, 1) + " to " + juce::String(course.empty() ? targetBpm : course.front().bpm, 1) + " BPM";
                safe->setStatus(keyText.isNotEmpty() ? "Preview: " + tempoText + "; key " + keyText + " (up to 5s)."
                    : sync ? "Preview: " + tempoText + "; pitch preserved (up to 5s)." : "Preview: first five seconds at original pitch and tempo.");
                if (safe->onPreview) safe->onPreview(*result->clip, sync);
            });
        });
    }
public:
    juce::var getDragSourceDescription(const juce::SparseSet<int>& rows) override {
        const auto description = rows.size() == 1 ? dragDescriptionFor(rows[0]) : juce::var{};
        if (!description.isVoid()) {
            stop(); const bool song = dragDestination.getSelectedId() == 2;
            juce::Component::SafePointer<SampleBrowser> safe(this);
            if (const auto clip = mididrag::decode(description); clip != juce::File{})
                juce::MessageManager::callAsync([safe, clip] { if (safe && safe->onMidiDragStarted) safe->onMidiDragStarted(clip); });
            else juce::MessageManager::callAsync([safe, song] { if (safe && safe->onDragStarted) safe->onDragStarted(song); });
        }
        return description;
    }
private:
    int getNumRows() override { return resultCount(); }
    void selectedRowsChanged(int) override {
        stop(); updateButtons();
        if (discoverActive) {
            if (juce::isPositiveAndBelow(list.getSelectedRow(), static_cast<int>(discoveryHits.size()))) {
                const auto& hit = discoveryHits[static_cast<std::size_t>(list.getSelectedRow())];
                if (hit.remoteOnly)
                    setStatus(hit.title + " — remote placeholder. Connect Splice (later) to download with credit confirmation.");
                else if (selectedFile() == juce::File{})
                    setStatus(hit.title + " — Starter Pack file missing on disk.");
                else
                    setStatus(hit.displayLine() + " — offline Discover (local preview/import).");
            }
            return;
        }
        if (mididrag::supported(selectedFile())) setStatus(midiHint);
    }
    void listBoxItemClicked(int row, const juce::MouseEvent& event) override {
        if (event.mods.isPopupMenu()) {
            if (discoverActive) return;
            list.selectRow(row); showItemMenu();
        }
    }
    void listBoxItemDoubleClicked(int, const juce::MouseEvent&) override { audition(); }
    void returnKeyPressed(int) override { audition(); }
    void paintListBoxItem(int row, juce::Graphics& g, int width, int height, bool selected) override {
        if (row < 0 || row >= resultCount()) return;
        if (selected) g.fillAll(ui::colours::accent.withAlpha(.2f));
        if (discoverActive) {
            const auto& hit = discoveryHits[static_cast<std::size_t>(row)];
            int x = 6;
            g.setColour(hit.remoteOnly ? ui::colours::warning : ui::colours::accent);
            g.fillRoundedRectangle(6.f, height * .5f - 5.f, 10.f, 10.f, 2.f);
            x = 22;
            g.setColour(ui::colours::text); g.setFont(ui::font(12));
            g.drawText(hit.displayLine(), x, 0, width - x - 6, height, juce::Justification::centredLeft);
            return;
        }
        const auto& file = matches[static_cast<std::size_t>(row)];
        auto text = libraryView ? catalog.displayPath(file) : file.getRelativePathFrom(folderRoot);
        int x = 6;
        if (const auto* record = libraryView ? catalog.find(file) : nullptr; record != nullptr && (record->favorite || !record->collectionIds.isEmpty())) {
            const int colour = record->collectionIds.isEmpty() ? -1 : catalog.colourOf(record->collectionIds[0]);
            g.setColour(colour >= 0 ? ui::trackColour(colour) : ui::colours::mute);
            g.fillRoundedRectangle(6.f, height * .5f - 5.f, 10.f, 10.f, 2.f);
            if (record->favorite) { g.setColour(ui::colours::mute); g.fillEllipse(13.f, 3.f, 6.f, 6.f); }
            x = 22;
        }
        g.setColour(ui::colours::text); g.setFont(ui::font(12)); g.drawText(text, x, 0, width - x - 6, height, juce::Justification::centredLeft);
    }
    void timerCallback() override {
        if (discoverActive || !watchLibrary || !isShowing() || catalog.placeCount() == 0 || pool.getNumJobs() > 0) return;
        if (pendingShowAllIndex) {
            indexPlaceAsync(-1, true);
            return;
        }
        indexPlaceAsync(-1, false);
    }
    void clearSimilarList() { similarActive = false; similarPaths.clear(); similarButton.setButtonText("Find similar"); }
    void clearSimilar() { clearSimilarList(); rebuild(); if (libraryView) setStatus(libraryStatus()); }
    juce::String libraryStatus() const {
        const int samples = catalog.audioCount(), clips = catalog.recordCount() - samples;
        juce::String text = "Library: " + juce::String(samples) + " samples";
        if (clips > 0) text << " and " + juce::String(clips) + " MIDI clips";
        text << " across " + juce::String(catalog.placeCount()) + (catalog.placeCount() == 1 ? " place." : " places.");
        text << " Saved on this computer, so reopening does not scan from scratch.";
        if (catalog.wasTruncated()) text << " Stopped at 5,000 files.";
        return text;
    }
    void saveCatalog() {
        if (catalogFile == juce::File{}) catalogFile = samplelib::defaultLibraryFile();
        if (!catalog.save(catalogFile)) setStatus("The sample library could not be saved.");
    }
    void replaceVisibleLibraryFiles() {
        const int scope = placeScope;
        files.clear();
        for (const auto& path : (scope >= 0 ? catalog.pathsInPlace(scope) : catalog.paths())) files.emplace_back(path);
        refreshLibraryCombos(); rebuild();
    }
    void indexPlaceAsync(int index, bool showAllWhenDone = true) {
        std::vector<juce::String> roots;
        if (index < 0) { for (int i = 0; i < catalog.placeCount(); ++i) roots.push_back(catalog.placeAt(i).path); }
        else if (juce::isPositiveAndBelow(index, catalog.placeCount())) roots.push_back(catalog.placeAt(index).path);
        if (roots.empty()) return;
        // Only a show-all index may later force All places; timer refreshes must not.
        pendingShowAllIndex = showAllWhenDone;
        cancelled->store(true); cancelled = std::make_shared<std::atomic<bool>>(false);
        const auto cancel = cancelled;
        juce::Component::SafePointer<SampleBrowser> safe(this);
        pool.addJob([safe, cancel, roots, showAllWhenDone] {
            struct Batch { juce::String root; std::vector<samplelib::Library::Listed> files; bool exhaustive = true; };
            std::vector<Batch> batches;
            for (const auto& root : roots) {
                if (cancel->load()) return;
                Batch batch; batch.root = root;
                batch.files = samplelib::Library::listFolder(juce::File(root), *cancel,
                    [](const juce::File& file) { return SampleBrowser::supported(file); },
                    [](const juce::File& file) { return audio_import::isSupportedFile(file); }, batch.exhaustive);
                if (cancel->load()) return;
                batches.push_back(std::move(batch));
            }
            juce::MessageManager::callAsync([safe, cancel, batches = std::move(batches), showAllWhenDone]() mutable {
                if (!safe || cancel->load()) return;
                bool changed = false;
                for (const auto& batch : batches) changed = safe->catalog.mergePlace(batch.root, batch.files, batch.exhaustive) || changed;
                if (changed) safe->saveCatalog();
                if (showAllWhenDone) safe->pendingShowAllIndex = false;
                if (safe->discoverActive) return;
                if (showAllWhenDone) {
                    // Do not wipe a pinned place the user already restored (e.g. after Discover).
                    if (safe->libraryView && safe->placeScope >= 0 && safe->placeScope < safe->catalog.placeCount())
                        safe->showPlaceResults(safe->placeScope);
                    else
                        safe->showLibraryResults();
                    if (safe->watchLibrary) safe->startTimer(3000);
                    return;
                }
                if (changed && safe->libraryView) { safe->replaceVisibleLibraryFiles(); safe->setStatus(safe->libraryStatus()); }
            });
        });
    }
    void refreshLibraryCombos() {
        const bool events = libraryEvents; libraryEvents = true;
        placeFilter.clear(juce::dontSendNotification);
        placeFilter.addItem("This folder", thisFolderItem);
        placeFilter.addItem("All places", allPlacesItem);
        for (int i = 0; i < catalog.placeCount(); ++i) placeFilter.addItem(catalog.placeAt(i).name, placeItemBase + i);
        if (libraryView && placeScope >= 0) placeFilter.addItem("Remove this place", removePlaceItem);
        placeFilter.setItemEnabled(thisFolderItem, folderRoot.isDirectory());
        const int desiredPlace = libraryView ? (placeScope >= 0 ? placeItemBase + placeScope : allPlacesItem) : thisFolderItem;
        placeFilter.setSelectedId(desiredPlace, juce::dontSendNotification);
        const int selectedCollection = collectionSelection > 0 ? collectionSelection : collectionFilter.getSelectedId();
        collectionFilter.clear(juce::dontSendNotification);
        collectionFilter.addItem("All", allCollectionsItem);
        collectionFilter.addItem("Favorites", favoritesItem);
        for (int i = 0; i < catalog.collectionCount(); ++i) collectionFilter.addItem(catalog.collectionAt(i).name, collectionItemBase + i);
        collectionFilter.addSeparator();
        collectionFilter.addItem("New collection...", newCollectionItem);
        collectionFilter.setSelectedId(collectionFilter.indexOfItemId(selectedCollection) >= 0 && selectedCollection != newCollectionItem ? selectedCollection : allCollectionsItem, juce::dontSendNotification);
        libraryEvents = events;
    }
    void placeChanged() {
        if (libraryEvents) return;
        const int id = placeFilter.getSelectedId();
        if (id == removePlaceItem) {
            if (placeScope >= 0) { catalog.removePlace(placeScope); saveCatalog(); }
            showLibraryResults(); return;
        }
        if (id == thisFolderItem) { if (folderRoot.isDirectory()) scan(folderRoot); return; }
        if (id == allPlacesItem) { showLibraryResults(); return; }
        if (id >= placeItemBase && id < placeItemBase + catalog.placeCount())
            showPlaceResults(id - placeItemBase);
    }
    void collectionChanged() {
        if (libraryEvents) return;
        if (collectionFilter.getSelectedId() == newCollectionItem) {
            collectionFilter.setSelectedId(collectionSelection > 0 ? collectionSelection : allCollectionsItem, juce::dontSendNotification);
            promptCollection({}); return;
        }
        collectionSelection = collectionFilter.getSelectedId();
        rebuild();
    }
    void promptCollection(std::optional<juce::File> assign) {
        auto* window = new juce::AlertWindow("New collection", "Collections are colour-coded and saved with the library.", juce::AlertWindow::NoIcon);
        window->addTextEditor("name", {}, "Name");
        window->addButton("Create", 1, juce::KeyPress(juce::KeyPress::returnKey));
        window->addButton("Cancel", 0, juce::KeyPress(juce::KeyPress::escapeKey));
        window->enterModalState(true, juce::ModalCallbackFunction::create([safe = juce::Component::SafePointer<SampleBrowser>(this), window, assign](int result) {
            if (result != 1 || !safe) return;
            juce::String error;
            const auto* created = safe->catalog.addCollection(window->getTextEditorContents("name"), error);
            if (created == nullptr) { safe->setStatus(error); return; }
            if (assign) safe->catalog.setCollection(*assign, created->id, true);
            safe->collectionSelection = collectionItemBase + safe->catalog.collectionCount() - 1;
            safe->saveCatalog(); safe->refreshLibraryCombos(); safe->rebuild();
        }), true);
    }
    void editTags(const juce::File& file) {
        auto* window = new juce::AlertWindow("Sample tags", "Comma-separated tags. They are saved in the library, not written into the audio file.", juce::AlertWindow::NoIcon);
        window->addTextEditor("tags", catalog.tagsCsv(file), "Tags");
        window->addButton("Save", 1, juce::KeyPress(juce::KeyPress::returnKey));
        window->addButton("Cancel", 0, juce::KeyPress(juce::KeyPress::escapeKey));
        window->enterModalState(true, juce::ModalCallbackFunction::create([safe = juce::Component::SafePointer<SampleBrowser>(this), window, file](int result) {
            if (result != 1 || !safe) return;
            if (!safe->catalog.setTagsCsv(file, window->getTextEditorContents("tags"))) { safe->setStatus("Add this folder as a place before tagging its samples."); return; }
            safe->saveCatalog(); safe->rebuild();
        }), true);
    }
    void showItemMenu() {
        const auto file = selectedFile();
        if (file == juce::File{}) return;
        const auto* record = catalog.find(file);
        juce::PopupMenu menu, collectionsMenu;
        menu.addItem(1, record != nullptr && record->favorite ? "Remove from Favorites" : "Add to Favorites", record != nullptr);
        for (int i = 0; i < catalog.collectionCount(); ++i) {
            const bool member = record != nullptr && record->collectionIds.contains(catalog.collectionAt(i).id);
            collectionsMenu.addItem(100 + i, (member ? "Remove from " : "Add to ") + catalog.collectionAt(i).name, record != nullptr);
        }
        collectionsMenu.addItem(99, "New collection...");
        menu.addSubMenu("Collections", collectionsMenu);
        menu.addItem(2, "Edit tags...", record != nullptr);
        menu.addItem(3, "Find similar sounds", selectedIsSample());
        menu.showMenuAsync(juce::PopupMenu::Options(), [safe = juce::Component::SafePointer<SampleBrowser>(this), file](int result) {
            if (!safe || result == 0) return;
            if (result == 1 && safe->catalog.find(file) != nullptr) {
                safe->catalog.setFavorite(file, !safe->catalog.find(file)->favorite); safe->saveCatalog(); safe->rebuild(); return;
            }
            if (result == 2) { safe->editTags(file); return; }
            if (result == 3) { safe->list.selectRow(static_cast<int>(std::find(safe->matches.begin(), safe->matches.end(), file) - safe->matches.begin())); safe->findSimilar(); return; }
            if (result == 99) { safe->promptCollection(file); return; }
            if (result >= 100) {
                const int index = result - 100;
                if (!juce::isPositiveAndBelow(index, safe->catalog.collectionCount())) return;
                const auto id = safe->catalog.collectionAt(index).id;
                const auto* current = safe->catalog.find(file);
                safe->catalog.setCollection(file, id, current == nullptr || !current->collectionIds.contains(id));
                safe->saveCatalog(); safe->rebuild();
            }
        });
    }
    void findSimilar() {
        const auto file = selectedFile();
        if (!selectedIsSample()) { setStatus("Choose an audio sample to find similar sounds."); return; }
        std::vector<juce::File> candidates = files;
        if (std::find(candidates.begin(), candidates.end(), file) == candidates.end()) candidates.push_back(file);
        if (static_cast<int>(candidates.size()) > 400) candidates.resize(400);
        pendingShowAllIndex = false;
        cancelled->store(true); cancelled = std::make_shared<std::atomic<bool>>(false);
        const auto cancel = cancelled;
        const auto source = file.getFullPathName();
        setStatus("Finding similar sounds...");
        juce::Component::SafePointer<SampleBrowser> safe(this);
        pool.addJob([safe, cancel, candidates, source] {
            std::vector<std::pair<juce::String, std::array<float, samplelib::fingerprintBands>>> ready;
            for (const auto& candidate : candidates) {
                if (cancel->load()) return;
                if (!audio_import::isSupportedFile(candidate)) continue;
                const auto computed = samplelib::fingerprintFile(candidate, *cancel);
                if (cancel->load() || !computed) continue;
                ready.emplace_back(candidate.getFullPathName(), *computed);
            }
            juce::MessageManager::callAsync([safe, cancel, source, ready = std::move(ready)] {
                if (!safe || cancel->load() || safe->discoverActive) return;
                bool stored = false;
                for (const auto& item : ready) stored = safe->catalog.storePrint(juce::File(item.first), item.second) || stored;
                if (stored) safe->saveCatalog();
                const auto origin = std::find_if(ready.begin(), ready.end(), [&](const auto& item) { return item.first == source; });
                if (origin == ready.end()) { safe->setStatus("That sample could not be read."); return; }
                std::vector<samplelib::SimilarHit> hits;
                for (const auto& item : ready) {
                    if (item.first == source) continue;
                    const float score = samplelib::fingerprintSimilarity(origin->second, item.second);
                    if (score >= 0.72f) hits.push_back({item.first, score});
                }
                std::sort(hits.begin(), hits.end(), [](const auto& a, const auto& b) { return a.score == b.score ? a.path < b.path : a.score > b.score; });
                if (hits.size() > 16) hits.resize(16);
                safe->similarPaths.clear();
                for (const auto& hit : hits) safe->similarPaths.push_back(hit.path);
                safe->similarActive = true;
                safe->similarButton.setButtonText("Clear similar");
                safe->rebuild();
                safe->setStatus(hits.empty() ? juce::String("No similar sounds in this list yet.") : juce::String("Similar sounds, closest first. Clear similar restores the list."));
            });
        });
    }
    juce::TextButton localMode, discoverMode, connectSplice, folder, starter, preview, stopButton, session, song, detectTempo, similarButton;
    juce::ToggleButton matchTempo; juce::Slider sourceTempo; juce::Label tempoLabel;
    juce::ToggleButton matchKey; juce::ComboBox sourceKey, targetKey; juce::TextButton detectKey;
    static constexpr int projectKeyId = 13;
    static constexpr const char* missingProjectKey = "Set a project key or choose a manual preview target.";
    bool followsProjectKey() const { return matchKey.getToggleState() && targetKey.getSelectedId() == projectKeyId; }
    int targetPitchClass() const { return targetKey.getSelectedId() == projectKeyId ? projectRoot.value_or(-1) : targetKey.getSelectedId() - 1; }
    int keyShift() const { return matchKey.getToggleState() ? previewKeyShift(sourceKey.getSelectedId() - 1, targetPitchClass()) : 0; }
    std::optional<int> projectRoot;
    double projectTempo{120};
    bool songTempo{};
    // The Song tempo course a preview handed over now would play through, and the one the current
    // preview was rendered with (more than one span: it follows tempo changes by itself).
    std::vector<sample_preview::TempoSpan> latestCourse;
    std::uint64_t latestMap{};
    bool followingCourse{};
    juce::ComboBox dragDestination;
    static constexpr const char* midiHint = "MIDI clip: drag it into the piano roll to add its notes at the drop point, or a drum groove onto the Channel Rack.";
    static constexpr int thisFolderItem = 1, allPlacesItem = 2, placeItemBase = 10, removePlaceItem = 9000;
    static constexpr int allCollectionsItem = 1, favoritesItem = 2, collectionItemBase = 3, newCollectionItem = 9001;
    juce::ComboBox placeFilter, collectionFilter, keyFilter;
    juce::TextEditor search, bpmFilter; juce::ListBox list; juce::Label status, empty;
    samplelib::Library catalog;
    splice::Client discoveryClient;
    std::vector<splice::Asset> discoveryHits;
    bool discoverActive = false;
    juce::File resumeFolderScan;
    // Set while a show-all library index is in flight or was interrupted by Discover only.
    bool pendingShowAllIndex = false;
    juce::File catalogFile, folderRoot, starterFolder{starterPack::folder()};
    std::vector<juce::File> files, matches;
    std::vector<juce::String> similarPaths;
    bool libraryView = false, watchLibrary = false, libraryEvents = false, similarActive = false;
    int placeScope = -1, collectionSelection = allCollectionsItem;
    std::unique_ptr<juce::FileChooser> chooser; juce::ThreadPool pool{1};
    std::shared_ptr<std::atomic<bool>> cancelled{std::make_shared<std::atomic<bool>>(false)};
    std::shared_ptr<std::atomic<bool>> previewCancelled{std::make_shared<std::atomic<bool>>(false)};
    unsigned previewGeneration{}; bool previewPending{}, canImport{}, canImportSong{}; juce::String detecting;   // "Tempo" or "Key" while detecting
};
} // namespace alien
