#pragma once
#include "ChordVoicingEditor.h"
#include "LoopParts.h"
#include "AccessibleCanvas.h"
#include "VideoExport.h"
// The Arrangement screen: a horizontal timeline where Session clips (MIDI and
// audio) and Channel Rack patterns are placed, moved, trimmed, split, copied and
// grouped. It also shows the loop range and named markers, and starts playback
// from wherever you click. Everything the user does goes through a named
// CommandEngine command, so undo, saving and the audio engine need nothing from
// this file; a drag is previewed on a copy and committed once, so each gesture is
// one undo step.
#include "AudioGrooveExtract.h"
#include "UserSynthPatchControls.h"
#include "AudioGrooveWarp.h"
#include "ClipBin.h"
#include "ChordDetect.h"
#include "ChordSuggest.h"
#include "ChordDetectAudio.h"
#include "ChordFit.h"
#include "AutomationTools.h"
#include "AutomationClips.h"
#include "CommandEngine.h"
#include "CommandMenu.h"
#include "CommandPaletteSearch.h"
#include "Keymap.h"
#include "SongCommands.h"
#include "NoteBox.h"
#include "TrackHeaderButton.h"
#include "NotesList.h"
#include "ExternalFileDrop.h"
#include "SampleDrag.h"
#include "SongMidiDrop.h"
#include "TempoRamp.h"
#include "TempoLaneView.h"
#include "MidiFxPanel.h"
#include "ProgressionLibrary.h"
#include "ProjectController.h"
#include "StudioWidgets.h"
#include "Timeline.h"
#include <algorithm>
#include <charconv>
#include <map>
#include <cmath>
#include <functional>
#include <memory>
#include <optional>

namespace alien {

namespace tlui {
// How far a dragged edge or a placed clip is pulled to the grid.
enum class Snap { automatic, bar, halfBar, beat, eighth, sixteenth, off };
inline constexpr std::array<Snap, 7> allSnaps{Snap::automatic, Snap::bar, Snap::halfBar, Snap::beat, Snap::eighth, Snap::sixteenth, Snap::off};
inline const char* snapName(Snap s) {
    switch (s) {
    case Snap::automatic: return "Auto (follows zoom)"; case Snap::bar: return "1 bar"; case Snap::halfBar: return "1/2 bar";
    case Snap::beat: return "1 beat"; case Snap::eighth: return "1/8 note"; case Snap::sixteenth: return "1/16 note"; case Snap::off: return "Off";
    }
    return "";
}
inline std::int64_t snapSize(Snap s) {
    switch (s) {
    case Snap::bar: return timeline::ticksPerBar; case Snap::halfBar: return timeline::ticksPerBar / 2;
    case Snap::beat: return timeline::ticksPerBeat; case Snap::eighth: return timeline::ticksPerBeat / 2;
    case Snap::sixteenth: return timeline::ticksPerStep; default: return 0;
    }
}
// Removes a recording take from the take list, as one undo step (ForgetSongTake). The comp and the audio file stay.
inline command::Result forgetTake(ProjectController& controller, std::uint32_t id) {
    return command::CommandEngine(controller).execute(command::ForgetSongTake{id});
}
// Plays `from`..`to` of a take on its track, as one undo step (CompSongTake). The take is kept.
inline command::Result compTake(ProjectController& controller, std::uint32_t id, std::int64_t from, std::int64_t to) {
    return command::CommandEngine(controller).execute(command::CompSongTake{id, from, to});
}
// Pulls `from`..`to` from an inactive track playlist into the active arrangement (CompTrackPlaylist).
inline command::Result compPlaylist(ProjectController& controller, int track, int playlist, std::int64_t from, std::int64_t to) {
    return command::CommandEngine(controller).execute(command::CompTrackPlaylist{track, playlist, from, to});
}
// Turns warp on for an audio clip, fitting its source to it (SetSongClipWarp), as one undo step.
inline command::Result enableWarp(ProjectController& controller, std::uint32_t id) {
    const auto markers = controller.fittedWarp(id);
    if (!markers) { command::Result r; r.error = "That clip has no audio to warp."; return r; }
    return command::CommandEngine(controller).batch({command::SetSongClipWarp{id, *markers}}, "Enable audio warp");
}
} // namespace tlui

// True when no two of the numbers are equal. A class cannot call its own member in a static_assert, so it lives here.
constexpr bool menuNumbersDiffer(std::initializer_list<int> numbers) noexcept {
    for (auto a = numbers.begin(); a != numbers.end(); ++a)
        for (auto b = a + 1; b != numbers.end(); ++b) if (*a == *b) return false;
    return true;
}
class TimelineCanvas final : public juce::Component, public juce::DragAndDropTarget, public juce::FileDragAndDropTarget, public juce::TooltipClient, public ui::AccessibleCanvas, public ProjectChangeListener, private juce::AsyncUpdater,
                             public commands::SongIds {   // the menu item numbers (cmdSplit, ...), UISCALE-10
public:
    static constexpr int headerWidth = 196, markerStripHeight = 20, loopStripHeight = 16, rulerHeight = 24;
    static constexpr int sectionStripHeight = 20, sectionTop = markerStripHeight + loopStripHeight + rulerHeight;
    static constexpr int chordStripHeight = 20, chordTop = sectionTop + sectionStripHeight;
    static constexpr int topHeight = chordTop + chordStripHeight;
    static constexpr int rowHeight = 46, edgeGrab = 6, dragThreshold = 3;
    static constexpr int minRowHeight = 28, maxRowHeight = 120;   // rowHeight is the Normal size; the height a track row has now is rowHeightPx()
    static constexpr int smallRowHeight = 30, largeRowHeight = 74;
    static constexpr int inlineAutomationHeight = 124;
    static constexpr int takeLaneHeight = 30;   // one recording take under its track, when the track shows its take lanes
    static constexpr int playlistLaneHeight = 30;   // one inactive playlist under its track, when playlist lanes are shown
    static constexpr float fadeHandleHeight = 10.0f;   // the top strip of an audio clip where its fade handles are grabbed
    static constexpr double minPixelsPerTick = 0.00001, maxPixelsPerTick = 0.6, defaultPixelsPerTick = 64.0 / 3840.0;

    enum class Zone { none, corner, header, markerStrip, loopStrip, ruler, region, lane, take, playlist, sectionStrip, chordStrip };
    enum class Edge { none, left, right };
    struct Hit {
        Zone zone{Zone::none};
        int displayRow{-1};
        std::uint32_t region{0}, marker{0};
        std::int64_t tempo{-1};   // the tick of the tempo change under the pointer on the ruler
        int meterBar{-1};         // the bar of the time signature change under the pointer on the ruler
        Edge edge{Edge::none};
        Edge fade{Edge::none};   // a fade handle at the top of an audio clip: left is the fade in (or crossfade), right the fade out
        enum class LoopPart { none, start, end, body } loopPart{LoopPart::none};
        std::uint32_t take{0};    // a take lane under a track (its label in the header, or the lane itself)
        int warp{-1}; // index of a marker handle along the bottom of the region
        int takeLane{-1};         // which of the track's take lanes, from 0
        std::uint32_t playlist{}; // an inactive playlist lane under a track (TrackVersion id)
        int playlistLane{-1};     // which inactive playlist lane, from 0
        int playlistNumber{};     // 1-based index in versionsOf for CompTrackPlaylist
        std::uint32_t section{};
        std::uint32_t chord{};
    };

    explicit TimelineCanvas(ProjectController& projectController) : controller(projectController) {
        registerCommands();
        setName("Arrangement timeline");
        describeCanvas(*this, "Arrangement timeline");
        setHelpText("Alt-drag an audio clip's body to slip its source without moving its boundaries. "
                    "Drag right to reveal later source audio; drag left to reveal earlier audio. "
                    "Slip is unsnapped. Edges trim and top-corner handles edit fades. Right-click audio for warp markers; drag their bottom handles to retime source audio. "
                    "Right-click the Sections strip to create a named section from the loop, or edit, colour, navigate and loop an existing section. "
                    "Right-click Chords to create a chord range from the loop or change its root and quality. Chords describe harmony; they do not retune or play notes.");
        setWantsKeyboardFocus(true);
        setMouseClickGrabsKeyboardFocus(true);
        headerButtons.setInterceptsMouseClicks(false, true);   // only the buttons take clicks
        addAndMakeVisible(headerButtons);
        controller.addChangeListener(this);
    }
    ~TimelineCanvas() override { controller.removeChangeListener(this); cancelPendingUpdate(); }

    // ---- Mute and Solo on the track headers ---------------------------------------------------------------------
    // A mute or solo from the Mixer, a controller or OSC arrives here; the owner does not call refresh() for it.
    void projectChanged(ChangeSet changes) override {
        if (changes.any(Change::mixer | Change::tracks | Change::restored | Change::projectLoaded)) syncHeaderButtons();
    }
    juce::Rectangle<int> muteRect(int displayRow) const { return {headerWidth - 68, rowTop(displayRow) + 5, 18, 18}; }
    juce::Rectangle<int> soloRect(int displayRow) const { return {headerWidth - 48, rowTop(displayRow) + 5, 18, 18}; }
    // Puts an M and an S on every track header in view and lights them from the document.
    void syncHeaderButtons() {
        headerButtons.setBounds(0, topHeight, headerWidth, std::max(0, getHeight() - topHeight));
        std::size_t used = 0;
        for (int i = 0; i < displayRowCount(); ++i) {
            const int row = timelineRow(i);
            if (timeline::isPatternRow(row) || rowHidden(i)) continue;
            const int top = rowTop(i);
            if (top >= getHeight()) break;   // rows only go down from here
            if (top + rowHeightAt(i) <= topHeight) continue;
            if (used == headerPairs.size()) addHeaderPair();
            auto& pair = *headerPairs[used++];
            pair.track = row;
            pair.shown = controller.document().trackId(TrackRole::session, row);
            const auto tracks = headerTracks(row);
            const auto name = " " + headerName(row);
            for (auto* button : {&pair.mute, &pair.solo}) {
                const bool solo = button == &pair.solo;
                button->setComponentID((solo ? "solo:" : "mute:") + juce::String(row));
                button->setTitle(button->getTooltip() + name);
                button->setToggleState(headerOn(tracks, solo), juce::dontSendNotification);
                button->setVisible(button->place((solo ? soloRect(i) : muteRect(i)).translated(0, -topHeight), headerButtons.getLocalBounds()));
            }
        }
        for (; used < headerPairs.size(); ++used) {
            headerPairs[used]->mute.setVisible(false);
            headerPairs[used]->solo.setVisible(false);
        }
    }

    // ---- what the owner hears about ---------------------------------------------------------------
    std::function<void(int note, float velocity)> onAuditionNote;   // REQ-43: the voicing editor's Hear button
    std::function<void(std::int64_t)> onSeek;                  // the play position was set (a click on the ruler, a marker...)
    std::function<void(int)> onFreezeTrack, onUnfreezeTrack;
    std::function<void(const timeline::Ids&, std::int64_t, std::int64_t)> onConsolidate;
    // PARITY-38: offered on an audio clip of a track whose ARA plug-in renders it.
    std::function<bool(int row)> canEditInPlugin;
    std::function<void(int row, std::uint32_t region)> onEditInPlugin;
    std::function<void(int row, std::uint32_t region)> onNotesFromPlugin;
    // PARITY-35: separate the selected time range of a Song audio clip into stems (set only when stem separation is built in).
    std::function<void(const timeline::Ids&, std::int64_t, std::int64_t)> onSeparateRange;
    std::function<bool(std::uint32_t)> canSplitStereo;
    std::function<void(std::uint32_t)> onSplitStereo;
    std::function<void(std::uint32_t)> onSeparateClip;   // PARITY-35 (set only when stem separation is built in)
    std::function<void()> onPlayToggle;                        // Space
    std::function<void(int row, int source)> onOpenSource;     // double-click on a region: edit what it plays
    std::function<void(std::uint32_t region)> onOpenPlacement; // Open the notes with this occurrence as context.
    std::function<void(int track, int scene, bool sceneAdded)> onClipCreated;   // a new empty clip was made for a track (a scene is added when none was free)
    std::function<void(const juce::String&)> onMessage;
    // PARITY-29: add an extracted audio groove to the piano-roll Groove Pool.
    std::function<bool(const juce::String&, const groove::Template&)> onAddGrooveToPool;
    // PARITY-29: the Groove Pool's names and grooves, for "Groove audio" on a warped clip.
    std::function<std::vector<std::pair<juce::String, groove::Template>>()> onListGrooves;
    std::function<void()> onRackSampleCreated;
    std::function<void()> onViewChanged;                       // zoom or scroll changed
    std::function<void()> onShowVideo, onExportVideo;          // PARITY-43
    std::function<void(std::function<void(const juce::File&)>)> videoChooser;   // PARITY-43; tests
    std::function<void()> onStateChanged;                      // selection, cursor, loop or length changed
    std::function<void()> onTakesChanged;                      // a take was comped or forgotten from its lane
    std::function<void(juce::PopupMenu, juce::Rectangle<int>, std::function<void(int)>)> menuLauncher;   // seams: the tests answer for the user
    std::function<void(const juce::String&, const juce::String&, std::function<void(const juce::String&)>)> nameRequester;
    std::function<void(const juce::String&, const juce::String&, std::function<void(const juce::String&)>)> noteRequester;   // REQ-13; tests

    // ---- the document, as the view sees it ------------------------------------------------------------
    const timeline::Timeline& committed() const noexcept { return controller.timeline(); }
    juce::Rectangle<float> chordBounds(const timeline::SongChord& c) const {
        return {static_cast<float>(xForTick(c.start)), static_cast<float>(chordTop + 2),
            static_cast<float>(std::max(2.0, xForTick(c.end) - xForTick(c.start))), static_cast<float>(chordStripHeight - 4)};
    }
    // INTEL-01: where a suggested next chord goes: after `after` for as long as it lasts (less where the next chord
    // starts or the Song ends), or with none, the loop range when it is free. Empty when there is no room.
    std::optional<std::pair<std::int64_t, std::int64_t>> suggestionSpace(const std::optional<timeline::SongChord>& after) const {
        const auto& song = committed();
        if (song.chords.size() >= timeline::maxChords) return std::nullopt;
        if (!after) {
            if (song.loopEnd <= song.loopStart || song.loopEnd > song.length() || !song.chordsOverlapping(song.loopStart, song.loopEnd).empty()) return std::nullopt;
            return std::pair{song.loopStart, song.loopEnd};
        }
        auto end = std::min(after->end + (after->end - after->start), song.length());
        for (const auto& c : song.chords) if (c.start >= after->end) end = std::min(end, c.start);
        if (end - after->end < timeline::ticksPerStep) return std::nullopt;
        return std::pair{after->end, end};
    }
    // INTEL-01: the pitch classes the note clips play between two Song ticks.
    std::uint16_t melodyClasses(std::int64_t start, std::int64_t end) const {
        std::uint16_t classes = 0;
        const auto& song = committed();
        for (const auto id : clipsOverlapping(start, end)) {
            const auto* region = song.find(id);
            if (!region || region->isPattern()) continue;
            const auto content = controller.document().placementContent(*region);
            if (content.isAudioClip()) continue;
            for (const auto& note : chord_detect::regionNotes(*region, content.notes()))
                if (note.start < end && note.end > start) classes |= static_cast<std::uint16_t>(1u << (note.pitch % 12));
        }
        return classes;
    }
    // REQ-44: keeps the chord track between two ticks as a progression file, which the Chord assistant's "My
    // progressions" loads in any project. Says what it did, or why not.
    juce::File progressionFolder{music::defaultProgressionFolder()};
    bool saveChordProgression(std::int64_t from, std::int64_t to) {
        const auto& song = committed();
        const auto kept = music::progressionFromTrack(song.chords, song.meterMap(), from, to);
        if (kept.chords.empty()) { say("There are no chords on the chord track to save."); return false; }
        const auto made = music::saveProgression(progressionFolder, kept.chords, controller.document().musicalScale);
        if (made == juce::File()) { say("The progression could not be saved."); return false; }
        say("Saved the progression " + made.getFileNameWithoutExtension() + "."
            + (kept.simplified ? " It keeps whole and half bars, without inversions or slash basses." : "")
            + (kept.cut ? " Only the first " + juce::String(music::maxIdeaBars) + " bars fit." : ""));
        return true;
    }
    bool addChordFromLoop(int root, ChordType quality = ChordType::major) {
        const auto start = committed().loopStart, end = committed().loopEnd;
        return songCommand(command::AddSongChord{start, end, root, quality}).changed;
    }
    bool updateChord(const timeline::SongChord& expected, timeline::SongChord next, std::uint32_t scope) {
        const auto* current = committed().findChord(expected.id);
        if (scope != controller.document().identityScope || !current || *current != expected || next.id != expected.id) return false;
        return songCommand(command::EditSongChord{next.id, next.start, next.end, next.root, next.quality, next.shape}).changed;
    }
    // REQ-43: the voicing editor for a chord as it stands now. Apply does nothing if the chord has changed meanwhile.
    std::unique_ptr<ChordVoicingEditor> voicingEditor(const timeline::SongChord& expected, std::uint32_t scope) {
        auto editor = std::make_unique<ChordVoicingEditor>(expected);
        juce::Component::SafePointer<TimelineCanvas> safe(this);
        editor->onApply = [safe, expected, scope](const ChordShape& shape) {
            if (safe == nullptr) return;
            auto next = expected;
            next.shape = shape;
            safe->updateChord(expected, next, scope);
        };
        editor->onNote = [safe](int note, float velocity) { if (safe != nullptr && safe->onAuditionNote) safe->onAuditionNote(note, velocity); };
        return editor;
    }
    void showVoicingEditor(const timeline::SongChord& expected, std::uint32_t scope) {
        juce::CallOutBox::launchAsynchronously(voicingEditor(expected, scope), localAreaToGlobal(chordBounds(expected).getSmallestIntegerContainer()), nullptr);
    }
    bool removeChord(const timeline::SongChord& expected, std::uint32_t scope) {
        const auto* current = committed().findChord(expected.id);
        if (scope != controller.document().identityScope || !current || *current != expected) return false;
        return songCommand(command::RemoveSongChord{expected.id}).changed;
    }
    bool loopChord(const timeline::SongChord& expected, std::uint32_t scope) {
        const auto* current = committed().findChord(expected.id);
        if (scope != controller.document().identityScope || !current || *current != expected) return false;
        return songCommand(command::SetSongLoop{expected.start, expected.end, true}, "Loop Song chord").changed;
    }
    juce::Rectangle<float> sectionBounds(const timeline::Section& s) const {
        return {static_cast<float>(xForTick(s.start)), static_cast<float>(sectionTop + 2),
            static_cast<float>(std::max(2.0, xForTick(s.end) - xForTick(s.start))), static_cast<float>(sectionStripHeight - 4)};
    }
    bool addSectionFromLoop(const juce::String& name = {}) {
        return addSection(committed().loopStart, committed().loopEnd, name);
    }
    bool addSection(std::int64_t start, std::int64_t end, const juce::String& name = {}) {
        const auto text = name.isEmpty() ? "Section " + juce::String(committed().sections.size() + 1) : name;
        return songCommand(command::AddSongSection{start, end, text, static_cast<int>(committed().sections.size() % 8)}).changed;
    }
    bool updateSection(const timeline::Section& expected, timeline::Section next, std::uint32_t scope) {
        const auto* current = committed().findSection(expected.id);
        if (scope != controller.document().identityScope || !current || *current != expected || next.id != expected.id) return false;
        return songCommand(command::EditSongSection{next.id, next.start, next.end, juce::String::fromUTF8(next.name.c_str()), next.colour}).changed;
    }
    bool removeSection(const timeline::Section& expected, std::uint32_t scope) {
        const auto* current = committed().findSection(expected.id);
        if (scope != controller.document().identityScope || !current || *current != expected) return false;
        return songCommand(command::RemoveSongSection{expected.id}).changed;
    }
    // The section and the clips and chords wholly inside it, moved so the section starts at `tick`. A refusal is said.
    bool moveSectionTo(const timeline::Section& expected, std::int64_t tick, std::uint32_t scope) {
        const auto* current = committed().findSection(expected.id);
        if (scope != controller.document().identityScope || !current || *current != expected) return false;
        return clipCommand(command::MoveSongSection{expected.id, tick}).changed;
    }
    // Two sections trade places with their clips, chords and what lies between them (T2-04). A refusal is said.
    bool swapSections(const timeline::Section& expected, const timeline::Section& other, std::uint32_t scope) {
        const auto* current = committed().findSection(expected.id);
        const auto* neighbour = committed().findSection(other.id);
        if (scope != controller.document().identityScope || !current || *current != expected || !neighbour || *neighbour != other) return false;
        return clipCommand(command::SwapSongSections{expected.id, other.id}).changed;
    }
    // A copy of the section and the clips and chords wholly inside it, starting at `tick` (T2-04). A refusal is said.
    bool copySectionTo(const timeline::Section& expected, std::int64_t tick, std::uint32_t scope) {
        const auto* current = committed().findSection(expected.id);
        if (scope != controller.document().identityScope || !current || *current != expected) return false;
        return clipCommand(command::CopySongSection{expected.id, tick}).changed;
    }
    bool loopSection(const timeline::Section& expected, std::uint32_t scope) {
        const auto* current = committed().findSection(expected.id);
        if (scope != controller.document().identityScope || !current || *current != expected) return false;
        return songCommand(command::SetSongLoop{expected.start, expected.end, true}, "Loop Song section").changed;
    }
    const timeline::Timeline& shown() const noexcept { return preview ? *preview : controller.timeline(); }
    int trackCount() const noexcept { return controller.document().trackCount(); }
    int displayRowCount() const noexcept { return trackCount() + timeline::rackLanes; }
    int timelineRow(int displayRow) const noexcept { return displayRow < trackCount() ? displayRow : timeline::rackRowBase + (displayRow - trackCount()); }
    int displayRowOf(int row) const noexcept { return timeline::isPatternRow(row) ? trackCount() + (row - timeline::rackRowBase) : row; }

    // ---- geometry (public so the tests and the owner share it) --------------------------------------------
    double pixelsPerTick() const noexcept { return ppt; }
    double scrollTicks() const noexcept { return scrollX; }
    int scrollY() const noexcept { return scrollYpx; }
    int laneAreaWidth() const noexcept { return std::max(1, getWidth() - headerWidth); }
    int laneAreaHeight() const noexcept { return std::max(1, getHeight() - topHeight); }
    double visibleTicks() const noexcept { return laneAreaWidth() / ppt; }
    std::int64_t contentTicks() const noexcept {
        const auto& t = committed();
        return std::max<std::int64_t>(t.length(), t.contentEnd()) + timeline::ticksPerBar;
    }
    double maxScrollTicks() const noexcept { return std::max(0.0, static_cast<double>(contentTicks()) - visibleTicks()); }
    int rowHeightPx() const noexcept { return rowPx; }
    // How tall every track row is, in pixels (28 to 120). A view setting, not part of the project; the scroll position stays put.
    void setRowHeight(int pixels) {
        pixels = std::clamp(pixels, minRowHeight, maxRowHeight);
        const bool hadOwn = !trackHeights.empty();
        trackHeights.clear();   // sizing every row at once makes them all alike again
        if (pixels == rowPx && !hadOwn) return;
        rowPx = pixels;
        scrollYpx = std::clamp(scrollYpx, 0, maxScrollY());
        repaint(); notifyView();
    }
    // Small, Normal, Large and back to Small.
    void cycleRowHeight() { setRowHeight(rowPx < rowHeight ? rowHeight : rowPx < largeRowHeight ? largeRowHeight : smallRowHeight); }
    // PARITY-32: one track's own row height, 28 to 120 px (view only, not saved); 0 gives it back to the shared height.
    int trackRowHeight(int track) const {
        if (track < 0 || track >= trackCount() || trackHeights.empty()) return rowPx;
        const auto id = controller.document().trackId(TrackRole::session, track);
        for (const auto& own : trackHeights) if (own.first == id) return own.second;
        return rowPx;
    }
    bool setTrackRowHeight(int track, int pixels) {
        if (track < 0 || track >= trackCount()) return false;
        const auto id = controller.document().trackId(TrackRole::session, track);
        const int was = trackRowHeight(track);
        std::erase_if(trackHeights, [&](const auto& own) { return own.first == id; });
        if (pixels > 0 && std::clamp(pixels, minRowHeight, maxRowHeight) != rowPx) trackHeights.emplace_back(id, std::clamp(pixels, minRowHeight, maxRowHeight));
        if (trackRowHeight(track) == was) return false;
        scrollYpx = std::clamp(scrollYpx, 0, maxScrollY());
        repaint(); notifyView();
        return true;
    }
    // PARITY-32: a track whose folder is collapsed has no row at all (zero height); it still plays.
    bool rowHidden(int track) const noexcept {
        const auto& d = controller.document();
        return !d.trackFolders.empty() && track >= 0 && track < d.trackCount() && d.trackFolders.hidden(d.trackId(TrackRole::session, track));
    }
    int rowHeightAt(int displayRow) const {
        if (displayRow < 0 || displayRow >= trackCount()) return rowPx;
        return rowHidden(displayRow) ? 0 : trackRowHeight(displayRow);
    }
    int contentHeight() const noexcept { return displayRowCount() * rowPx + extraLanesAbove(displayRowCount()); }
    int maxScrollY() const noexcept { return std::max(0, contentHeight() - laneAreaHeight()); }
    double xForTick(double tick) const noexcept { return headerWidth + (tick - scrollX) * ppt; }
    double tickAtX(double x) const noexcept { return scrollX + (x - headerWidth) / ppt; }
    int rowTop(int displayRow) const noexcept { return topHeight + displayRow * rowPx + extraLanesAbove(displayRow) - scrollYpx; }
    int blockHeight(int displayRow) const noexcept {
        const int row = timelineRow(displayRow);
        return rowHeightAt(displayRow) + automationHeightAt(displayRow)
            + takeLaneCount(row) * takeLaneHeight + playlistLaneCount(row) * playlistLaneHeight;
    }
    int automationHeightAt(int displayRow) const noexcept {
        return inlineAutomationRow >= 0 && displayRow == inlineAutomationRow && !rowHidden(displayRow) ? inlineAutomationHeight : 0;
    }
    void setInlineAutomationTrack(int track) {
        const int row = track >= 0 && track < trackCount() ? displayRowOf(track) : -1;
        if (inlineAutomationRow == row) return;
        inlineAutomationRow = row;
        scrollYpx = std::clamp(scrollYpx, 0, maxScrollY());
        repaint();
    }
    juce::Rectangle<int> inlineAutomationBounds() const noexcept {
        if (inlineAutomationRow < 0) return {};
        return {0, rowTop(inlineAutomationRow) + rowHeightAt(inlineAutomationRow), getWidth(), inlineAutomationHeight};
    }
    // The row whose block (with automation and take lanes) is at `y`.
    int displayRowAt(int y) const noexcept {
        if (y < topHeight) return -1;
        const int at = y - topHeight + scrollYpx;
        if (laneTracks.empty() && playlistTracks.empty() && inlineAutomationRow < 0 && trackHeights.empty() && controller.document().trackFolders.empty()) {
            const int row = at / rowPx;
            return row >= 0 && row < displayRowCount() ? row : -1;
        }
        for (int d = 0, top = 0; d < displayRowCount(); ++d) {
            top += blockHeight(d);
            if (at < top) return d;
        }
        return -1;
    }
    juce::Rectangle<int> rowBounds(int row) const noexcept { return {0, rowTop(displayRowOf(row)), getWidth(), rowHeightAt(displayRowOf(row))}; }
    juce::Rectangle<float> regionBounds(const timeline::Region& r) const noexcept {
        const float x0 = static_cast<float>(xForTick(static_cast<double>(r.start))), x1 = static_cast<float>(xForTick(static_cast<double>(r.end())));
        return {x0, static_cast<float>(rowTop(displayRowOf(r.row)) + 3), std::max(1.0f, x1 - x0), static_cast<float>(rowHeightAt(displayRowOf(r.row)) - 6)};
    }
    juce::Rectangle<float> regionBounds(std::uint32_t id) const noexcept {
        const auto* r = shown().find(id);
        return r != nullptr ? regionBounds(*r) : juce::Rectangle<float>{};
    }
    juce::Rectangle<float> markerBounds(const timeline::Marker& m) const {
        const float x = static_cast<float>(xForTick(static_cast<double>(m.tick)));
        const float width = std::max(24.0f, 12.0f + 6.2f * static_cast<float>(juce::String::fromUTF8(m.name.c_str()).length()));
        return {x, 2.0f, width, static_cast<float>(markerStripHeight - 4)};
    }
    // A tempo change is a flag on the lower half of the ruler, labelled with its tempo.
    static juce::String tempoLabel(double bpm) { return juce::String(bpm, std::abs(bpm - std::round(bpm)) < 0.005 ? 0 : 2) + " BPM"; }
    juce::Rectangle<float> tempoBounds(const timeline::TempoChange& c) const {
        const float x = static_cast<float>(xForTick(static_cast<double>(c.tick)));
        const float width = 10.0f + 5.6f * static_cast<float>(tempoLabel(c.bpm).length());
        return {x, static_cast<float>(markerStripHeight + loopStripHeight + 12), width, static_cast<float>(rulerHeight - 13)};
    }
    juce::Rectangle<float> loopBounds() const noexcept {
        const auto& t = shown();
        const float x0 = static_cast<float>(xForTick(static_cast<double>(t.loopStart))), x1 = static_cast<float>(xForTick(static_cast<double>(t.loopEnd)));
        return {x0, static_cast<float>(markerStripHeight), std::max(1.0f, x1 - x0), static_cast<float>(loopStripHeight)};
    }

    // ---- take lanes -----------------------------------------------------------------------------------------------------
    // A track can show its recording takes (every loop pass is one) in lanes under its row, in the order they were
    // recorded. Which tracks show them is a view setting of this window: it is not saved and is not an undo step.
    std::vector<const timeline::Region*> takesOf(int track) const {
        std::vector<const timeline::Region*> list;
        if (timeline::isPatternRow(track)) return list;
        for (const auto& take : committed().takes) if (take.row == track) list.push_back(&take);
        return list;
    }
    const timeline::Region* takeById(std::uint32_t id) const noexcept {
        for (const auto& take : committed().takes) if (take.id == id) return &take;
        return nullptr;
    }
    bool takeLanesShown(int track) const noexcept {
        const auto& d = controller.document();
        if (laneScope != d.identityScope) return false;
        if (track < 0 || track >= d.trackCount()) return false;
        return std::find(laneTracks.begin(), laneTracks.end(), d.trackId(TrackRole::session, track)) != laneTracks.end();
    }
    // How many take lanes are open under a row: none unless its track shows them and has takes.
    int takeLaneCount(int row) const noexcept {
        if (laneTracks.empty() || !takeLanesShown(row) || rowHidden(row)) return 0;
        int count = 0;
        for (const auto& take : committed().takes) count += take.row == row ? 1 : 0;
        return count;
    }
    int extraLanesAbove(int displayRow) const noexcept {
        int own = 0;   // the rows above with a height of their own
        for (const auto& h : trackHeights) {
            const int slot = controller.document().trackSlot(h.first, TrackRole::session);
            if (slot >= 0 && slot < displayRow) own += h.second - rowPx;
        }
        for (int t = 0, n = std::min(displayRow, trackCount()); t < n; ++t) if (rowHidden(t)) own -= trackRowHeight(t);   // a hidden row gives back its whole slot
        return own + extraLanesAboveFixed(displayRow);
    }
    int extraLanesAboveFixed(int displayRow) const noexcept {
        const int automation = inlineAutomationRow >= 0 && inlineAutomationRow < displayRow && !rowHidden(inlineAutomationRow) ? inlineAutomationHeight : 0;
        if (laneTracks.empty() && playlistTracks.empty()) return automation;
        int takeLanes = 0, playLanes = 0;
        for (int t = 0, tracks = std::min(displayRow, trackCount()); t < tracks; ++t) {
            takeLanes += takeLaneCount(t);
            playLanes += playlistLaneCount(t);
        }
        return automation + takeLanes * takeLaneHeight + playLanes * playlistLaneHeight;
    }
    bool setTakeLanesShown(int track, bool show) {
        const auto& d = controller.document();
        if (track < 0 || track >= d.trackCount() || takeLanesShown(track) == show) return false;
        if (laneScope != d.identityScope) { laneTracks.clear(); laneScope = d.identityScope; }
        const auto id = d.trackId(TrackRole::session, track);
        if (show) laneTracks.push_back(id); else std::erase(laneTracks, id);
        scrollYpx = std::clamp(scrollYpx, 0, maxScrollY());
        repaint(); notifyView();
        return true;
    }
    bool toggleTakeLanes(int track) {
        if (!takeLanesShown(track) && takesOf(track).empty()) { say("This track has no recording takes yet."); return false; }
        return setTakeLanesShown(track, !takeLanesShown(track));
    }
    // ---- playlist lanes (PARITY-32) ------------------------------------------------------------------------------------
    // Inactive playlists of a track can open under its row (view-only, like take lanes). Comp a range into the active one.
    bool playlistLanesShown(int track) const noexcept {
        const auto& d = controller.document();
        if (playlistScope != d.identityScope) return false;
        if (track < 0 || track >= d.trackCount()) return false;
        return std::find(playlistTracks.begin(), playlistTracks.end(), d.trackId(TrackRole::session, track)) != playlistTracks.end();
    }
    int playlistLaneCount(int row) const noexcept {
        if (playlistTracks.empty() || !playlistLanesShown(row) || rowHidden(row)) return 0;
        return static_cast<int>(committed().parkedPlaylistsOf(row).size());
    }
    bool setPlaylistLanesShown(int track, bool show) {
        const auto& d = controller.document();
        if (track < 0 || track >= d.trackCount() || playlistLanesShown(track) == show) return false;
        if (playlistScope != d.identityScope) { playlistTracks.clear(); playlistScope = d.identityScope; }
        const auto id = d.trackId(TrackRole::session, track);
        if (show) playlistTracks.push_back(id); else std::erase(playlistTracks, id);
        scrollYpx = std::clamp(scrollYpx, 0, maxScrollY());
        repaint(); notifyView();
        return true;
    }
    bool togglePlaylistLanes(int track) {
        if (!playlistLanesShown(track) && committed().versionsOf(track).empty()) {
            say("This track has no playlists yet. Make one from the track header menu.");
            return false;
        }
        return setPlaylistLanesShown(track, !playlistLanesShown(track));
    }
    juce::Rectangle<int> playlistLaneBounds(int track, int lane) const noexcept {
        const int displayRow = displayRowOf(track);
        return {0, rowTop(displayRow) + rowHeightAt(displayRow) + automationHeightAt(displayRow)
                    + takeLaneCount(track) * takeLaneHeight + lane * playlistLaneHeight,
                getWidth(), playlistLaneHeight};
    }
    juce::Rectangle<int> playlistLanesButtonRect(int displayRow) const {
        return {headerWidth - 52, rowTop(displayRow) + 28, 20, 11};
    }
    // 1-based playlist number for an inactive playlist id on a track, or 0.
    int playlistNumberOf(int track, std::uint32_t id) const noexcept {
        int number = 0;
        for (const auto* v : committed().versionsOf(track)) {
            ++number;
            if (v->id == id) return v->active ? 0 : number;
        }
        return 0;
    }
    bool compFromPlaylist(int track, int playlist, std::int64_t from, std::int64_t to) {
        if (controller.isBusy()) { say("Wait for the save, import or export to finish before changing the arrangement."); return false; }
        const auto result = tlui::compPlaylist(controller, track, playlist, from, to);
        if (!result.ok) say(result.error);
        const bool done = result.changed;
        if (done) {
            afterEdit();
            say("Comped bar " + barBeat(from) + " to " + barBeat(to) + " from the playlist. Undo restores the previous arrangement.");
        }
        return done;
    }
    // Lane `lane` under a track, across the header and the lanes.
    juce::Rectangle<int> takeLaneBounds(int track, int lane) const noexcept {
        const int displayRow = displayRowOf(track);
        return {0, rowTop(displayRow) + rowHeightAt(displayRow) + automationHeightAt(displayRow) + lane * takeLaneHeight,
                getWidth(), takeLaneHeight};
    }
    // Where a take is drawn in its lane: at its song position, like a clip.
    juce::Rectangle<float> takeBounds(std::uint32_t id) const {
        const auto* take = takeById(id);
        if (take == nullptr) return {};
        const auto list = takesOf(take->row);
        const auto lane = static_cast<int>(std::find(list.begin(), list.end(), take) - list.begin());
        const float x0 = static_cast<float>(xForTick(static_cast<double>(take->start))), x1 = static_cast<float>(xForTick(static_cast<double>(take->end())));
        return {x0, static_cast<float>(takeLaneBounds(take->row, lane).getY() + 2), std::max(1.0f, x1 - x0), static_cast<float>(takeLaneHeight - 4)};
    }
    // The small button in a track's header that shows and hides its take lanes (drawn when it has takes).
    juce::Rectangle<int> takeLanesButtonRect(int displayRow) const { return {headerWidth - 28, rowTop(displayRow) + 28, 20, 11}; }
    std::uint32_t selectedTakeId() const noexcept { return selectedTake; }
    void selectTake(std::uint32_t id) { if (id == selectedTake) return; selectedTake = takeById(id) != nullptr ? id : 0; repaint(); }
    // Whether a take can be comped into the arrangement: a plain pass of an audio clip.
    bool canComp(const timeline::Region& take) const {
        const auto& d = controller.document();
        return !take.reversed && !take.loopSource && d.isValidCell(take.row, take.source) && d.clip(take.row, take.source).isAudioClip()
            && !controller.isBusy() && !controller.isRecording();
    }
    // Plays `from`..`to` of a take on its track (one undo step through the controller); the take itself is kept.
    bool compFromTake(std::uint32_t id, std::int64_t from, std::int64_t to) {
        if (controller.isBusy()) { say("Wait for the save, import or export to finish before changing the arrangement."); return false; }
        const auto result = tlui::compTake(controller, id, from, to);
        if (!result.ok) say(result.error);
        const bool done = result.changed;
        if (done) {
            afterEdit();
            say("Comped bar " + barBeat(from) + " to " + barBeat(to) + " from the take. The take is kept; Undo restores the previous comp.");
            if (onTakesChanged) onTakesChanged();
        }
        return done;
    }
    bool playWholeTake(std::uint32_t id) {
        const auto* take = takeById(id);
        return take != nullptr && compFromTake(id, take->start, take->end());
    }
    bool forgetTake(std::uint32_t id) {
        if (controller.isBusy()) { say("Wait for the save, import or export to finish before changing the arrangement."); return false; }
        const auto result = tlui::forgetTake(controller, id);
        if (!result.ok) say(result.error);
        const bool done = result.changed;
        if (done) {
            if (selectedTake == id) selectedTake = 0;
            scrollYpx = std::clamp(scrollYpx, 0, maxScrollY());
            afterEdit();
            if (onTakesChanged) onTakesChanged();
        }
        return done;
    }

    // ---- snapping ---------------------------------------------------------------------------------------------------
    tlui::Snap snap() const noexcept { return snapMode; }
    void setSnap(tlui::Snap s) { snapMode = s; if (onStateChanged) onStateChanged(); }
    // The size of the grid in ticks: what snapping rounds to, and what the arrow keys move by.
    std::int64_t gridTicks() const noexcept {
        if (snapMode != tlui::Snap::automatic) { const auto size = tlui::snapSize(snapMode); if (size > 0) return size; }
        static constexpr std::array<std::int64_t, 9> steps{240, 480, 960, 1920, 3840, 7680, 15360, 30720, 61440};
        for (const auto s : steps) if (static_cast<double>(s) * ppt >= 18.0) return s;
        return steps.back();
    }
    // Rounds to the grid; `bypass` (Alt held) and "Off" keep the exact position, to the tick.
    std::int64_t snapTick(double tick, bool bypass = false) const noexcept {
        if (!std::isfinite(tick)) return 0;
        const auto rounded = static_cast<std::int64_t>(std::llround(std::max(0.0, tick)));
        if (bypass || snapMode == tlui::Snap::off) return std::clamp<std::int64_t>(rounded, 0, timeline::maxLength);
        // A grid of a bar or more snaps to the song's bar lines; a finer one counts from the start of the
        // bar the tick is in, with the beat and the half bar of that bar's time signature.
        const auto map = shown().meterMap();
        const double at = std::max(0.0, tick);
        const auto bar = map.barAt(at);
        const auto grid = gridTicks();
        std::int64_t snapped;
        if (grid >= timeline::ticksPerBar) {
            const auto every = std::max<std::int64_t>(1, grid / timeline::ticksPerBar);
            const auto nearest = bar.index + (at - static_cast<double>(bar.start) >= static_cast<double>(bar.meter.barTicks()) / 2.0 ? 1 : 0);
            snapped = map.tickOfBar(static_cast<std::int64_t>(std::llround(static_cast<double>(nearest) / static_cast<double>(every))) * every);
        } else {
            const auto unit = snapMode == tlui::Snap::beat ? bar.meter.beatTicks() : snapMode == tlui::Snap::halfBar ? bar.meter.barTicks() / 2 : grid;
            snapped = bar.start + static_cast<std::int64_t>(std::llround((at - static_cast<double>(bar.start)) / static_cast<double>(unit))) * unit;
            snapped = std::min(snapped, bar.start + bar.meter.barTicks());
        }
        return std::clamp<std::int64_t>(snapped, 0, timeline::maxLength);
    }
    // "5.3": the bar and beat (of that bar's time signature) a tick falls in, counting from 1.
    juce::String barBeat(std::int64_t tick) const {
        const auto bar = shown().meterMap().barAt(static_cast<double>(std::max<std::int64_t>(0, tick)));
        return juce::String(bar.index + 1) + "." + juce::String((tick - bar.start) / bar.meter.beatTicks() + 1);
    }
    static juce::String meterText(const timeline::Meter& m) { return juce::String(m.numerator) + "/" + juce::String(m.denominator); }
    // A time signature change is a label just after its bar's number on the ruler.
    juce::Rectangle<float> meterBounds(const timeline::MeterChange& c) const {
        const float x = static_cast<float>(xForTick(static_cast<double>(shown().tickOfBar(c.bar))));
        const float numberWidth = 6.4f * static_cast<float>(juce::String(c.bar + 1).length());
        const float width = 8.0f + 6.0f * static_cast<float>(meterText({c.numerator, c.denominator}).length());
        return {x + 6.0f + numberWidth, static_cast<float>(markerStripHeight + loopStripHeight + 1), width, 11.0f};
    }
    // Calls line(tick, kind, bar, beat) for the grid lines from `from` to `to`: kind 2 is a bar line, 1 a
    // beat, 0 a finer line `fine` ticks apart. Bars and beats follow the song's time signatures; when a bar
    // is finer than `fine`, only every few bars get a line.
    template <class Line>
    void forEachGridLine(const timeline::Timeline& t, double from, double to, std::int64_t fine, Line&& line) const {
        const auto map = t.meterMap();
        auto bar = map.barAt(std::max(0.0, from));
        const auto every = std::max<std::int64_t>(1, fine / timeline::ticksPerBar);
        if (every > 1) { const auto first = bar.index / every * every; bar = {first, map.tickOfBar(first), map.meterAtBar(first)}; }
        for (int guard = 0; guard < 200000 && static_cast<double>(bar.start) <= to; ++guard) {
            const auto barTicks = bar.meter.barTicks(), beatTicks = bar.meter.beatTicks();
            line(bar.start, 2, bar.index, std::int64_t{0});
            if (every == 1 && fine < barTicks)
                for (std::int64_t offset = fine; offset < barTicks; offset += fine)
                    line(bar.start + offset, offset % beatTicks == 0 ? 1 : 0, bar.index, offset / beatTicks);
            // The next bar (or the next one with a line), never stepping over a time signature change.
            std::int64_t nextChange = std::numeric_limits<std::int64_t>::max();
            for (const auto& c : t.meterChanges) if (c.bar > bar.index) { nextChange = c.bar; break; }
            const auto step = std::min<std::int64_t>(every, nextChange - bar.index);
            const auto index = bar.index + step;
            bar = {index, bar.start + step * barTicks, index >= nextChange ? map.meterAtBar(index) : bar.meter};
        }
    }

    // ---- zoom and scroll ----------------------------------------------------------------------------------------------
    void setScrollTicks(double ticks) {
        if (!std::isfinite(ticks)) return;
        ticks = std::clamp(ticks, 0.0, maxScrollTicks());
        if (ticks == scrollX) return;
        scrollX = ticks; repaint(); notifyView();
    }
    void setScrollY(int y) {
        y = std::clamp(y, 0, maxScrollY());
        if (y == scrollYpx) return;
        scrollYpx = y; repaint(); notifyView();
    }
    // Zooms by `factor` keeping the tick under `anchorX` where it is.
    void zoomBy(double factor, int anchorX) {
        if (!(factor > 0.0) || !std::isfinite(factor)) return;
        const double anchorTick = tickAtX(static_cast<double>(anchorX));
        ppt = std::clamp(ppt * factor, minPixelsPerTick, maxPixelsPerTick);
        scrollX = std::clamp(anchorTick - (static_cast<double>(anchorX) - headerWidth) / ppt, 0.0, maxScrollTicks());
        repaint(); notifyView();
    }
    void zoomBy(double factor) { zoomBy(factor, headerWidth + laneAreaWidth() / 2); }
    // Fits the song (or the work on it) across the window.
    void zoomToFit() {
        const auto& t = committed();
        const double span = static_cast<double>(std::max<std::int64_t>(timeline::ticksPerBar * 4, std::max(t.contentEnd(), static_cast<std::int64_t>(0)))) * 1.02;
        ppt = std::clamp(laneAreaWidth() / span, minPixelsPerTick, maxPixelsPerTick);
        scrollX = 0.0;
        repaint(); notifyView();
    }
    void zoomToRange(std::int64_t start, std::int64_t end) {
        const auto span = static_cast<double>(end - start);
        ppt = std::clamp(laneAreaWidth() / (span * 1.02), minPixelsPerTick, maxPixelsPerTick);
        const auto padding = std::max(0.0, (visibleTicks() - span) / 2.0);
        scrollX = std::clamp(static_cast<double>(start) - padding, 0.0, maxScrollTicks());
        repaint(); notifyView();
    }
    void scrollRowIntoView(int row) {
        const int d = displayRowOf(row), top = rowTop(d) - topHeight + scrollYpx, bottom = top + blockHeight(d);
        if (top < scrollYpx) setScrollY(top); else if (bottom > scrollYpx + laneAreaHeight()) setScrollY(std::min(top, bottom - laneAreaHeight()));
    }

    // ---- selection, cursor, focus -------------------------------------------------------------------------------------------
    const timeline::Ids& selection() const noexcept { return selected; }
    bool isSelected(std::uint32_t id) const noexcept { return timeline::contains(selected, id); }
    timeline::Ids clipsOverlapping(std::int64_t start, std::int64_t end) const {
        timeline::Ids ids;
        for (const auto& clip : committed().regions)
            if (clip.start < end && clip.end() > start) ids.push_back(clip.id);
        return ids;
    }

    std::pair<std::int64_t, std::int64_t> selectionRange() const {
        auto first = committed().length();
        std::int64_t last = 0;
        for (const auto id : selected) {
            if (const auto* clip = committed().find(id)) {
                first = std::min(first, clip->start);
                last = std::max(last, clip->end());
            }
        }
        return {first, last};
    }
    bool consolidateSelection() {
        if (!onConsolidate) return false;
        const auto [from, to] = timeSelection ? *timeSelection : selectionRange();
        if (from < to) onConsolidate(selected, from, to);
        else say("Select Song clips or Shift-drag across the bar ruler to choose a time range.");
        return true;
    }
    void setSelection(const timeline::Ids& ids) {
        timeSelection.reset();
        selected = committed().expandGroups(ids);
        selectedMarker = 0;
        stateChanged();
    }
    void clearSelection() {
        if (selected.empty() && selectedMarker == 0 && !timeSelection) return;
        selected.clear(); selectedMarker = 0; timeSelection.reset(); stateChanged();
    }
    void selectAll() {
        timeSelection.reset();
        selected.clear();
        for (const auto& r : committed().regions) selected.push_back(r.id);
        selectedMarker = 0; stateChanged();
    }
    std::uint32_t selectedMarkerId() const noexcept { return selectedMarker; }
    std::int64_t cursorTick() const noexcept { return cursor; }
    // The play position: where playback starts, or jumps to if it is running.
    void setCursor(std::int64_t tick, bool seek = true) {
        tick = std::clamp<std::int64_t>(tick, 0, committed().length());
        const bool moved = tick != cursor;
        cursor = tick;
        if (seek && onSeek) onSeek(tick);
        if (moved) { repaint(); stateChanged(); }
    }
    void seekAndReveal(std::int64_t tick) {
        setCursor(tick);
        const auto position = static_cast<double>(cursor);
        if (position < scrollX || position >= scrollX + visibleTicks())
            setScrollTicks(position - visibleTicks() * 0.1);
    }
    int focusRow() const noexcept { return focus; }   // a timeline row
    void setFocusRow(int row) {
        const int d = displayRowOf(row);
        if (d < 0 || d >= displayRowCount() || row == focus) return;
        focus = row; repaint(); stateChanged();
    }
    // The playhead, in ticks (-1 when stopped). With follow on it keeps the playhead in view.
    void setPlayhead(std::int64_t tick) {
        if (tick == playhead) return;
        const auto before = playhead;
        playhead = tick;
        if (follow && tick >= 0 && !dragging()) {
            const double right = scrollX + visibleTicks();
            if (static_cast<double>(tick) < scrollX || static_cast<double>(tick) > right - visibleTicks() * 0.04) {
                const bool jumpedBack = before >= 0 && tick < before;
                setScrollTicks(jumpedBack || static_cast<double>(tick) < scrollX ? static_cast<double>(tick) - visibleTicks() * 0.1 : static_cast<double>(tick) - visibleTicks() * 0.05);
            }
        }
        repaintPlayhead(before); repaintPlayhead(tick);
    }
    std::int64_t playheadTick() const noexcept { return playhead; }
    void setFollow(bool on) { follow = on; }
    bool followsPlayhead() const noexcept { return follow; }

    // Called after the document changed behind the view's back (undo, open, new project, a Session edit).
    void refresh() {
        const auto& t = committed();
        timeline::Ids keep;
        for (const auto id : selected) if (t.find(id) != nullptr) keep.push_back(id);
        selected = keep;
        const bool markerThere = std::any_of(t.markers.begin(), t.markers.end(), [&](const auto& m) { return m.id == selectedMarker; });
        if (!markerThere) selectedMarker = 0;
        if (takeById(selectedTake) == nullptr) selectedTake = 0;
        if (laneScope != controller.document().identityScope) {
            laneTracks.clear(); playlistTracks.clear(); trackHeights.clear(); laneScope = playlistScope = controller.document().identityScope; timeSelection.reset();
        }
        if (timeSelection && timeSelection->second > t.length()) timeSelection.reset();
        std::erase_if(laneTracks, [&](TrackId id) { return controller.document().trackSlot(id, TrackRole::session) < 0; });
        std::erase_if(playlistTracks, [&](TrackId id) { return controller.document().trackSlot(id, TrackRole::session) < 0; });
        std::erase_if(trackHeights, [&](const auto& own) { return controller.document().trackSlot(own.first, TrackRole::session) < 0; });
        cursor = std::clamp<std::int64_t>(cursor, 0, t.length());
        const int d = displayRowOf(focus);
        if (d < 0 || d >= displayRowCount()) focus = timelineRow(0);
        scrollX = std::clamp(scrollX, 0.0, maxScrollTicks());
        scrollYpx = std::clamp(scrollYpx, 0, maxScrollY());
        preview.reset(); drag = {};
        repaint(); notifyView(); stateChanged();
    }

    // ---- commands (the keys, the menus, the toolbar and the tests all come through here) -----------------------------
    bool deleteSelection() {
        if (selectedMarker != 0 && selected.empty()) return removeMarker(selectedMarker);
        if (selected.empty()) return false;
        const auto ids = selected;
        const bool done = clipCommand(command::DeleteSongClips{ids}, ids.size() == 1 ? "Delete clip" : "Delete clips").changed;
        if (done) { selected.clear(); stateChanged(); }
        return done;
    }
    bool copySelection() {
        if (selected.empty()) return false;
        remember(selected);
        say(juce::String(clipboard().regions.size()) + (clipboard().regions.size() == 1 ? " clip copied." : " clips copied."));
        return true;
    }
    bool cutSelection() {
        if (selected.empty()) return false;
        const auto ids = selected;
        // Remembered before the edit: cutting the last region of a placement clip drops the clip.
        const auto before = std::make_pair(clipboard(), clipboardOrigin());
        remember(ids);
        const bool done = clipCommand(command::DeleteSongClips{ids, automationFollowsClips}, ids.size() == 1 ? "Cut clip" : "Cut clips").changed;
        if (done) { selected.clear(); stateChanged(); }
        else { clipboard() = before.first; clipboardOrigin() = before.second; }
        return done;
    }
    // Pastes at the play position (or `at`); rack patterns land on the focused lane.
    // It is the PasteSongClips command: a placement clip that was cut, or edited since it was copied, comes back with
    // the copied notes as part of the same Undo step.
    bool paste(std::optional<std::int64_t> at = std::nullopt) {
        auto pasted = std::make_shared<alien::song_clip::Pasted>();
        pasted->clips = pastable(&pasted->discardedLead);
        if (automationFollowsClips) pasted->automation = clipboardOrigin().automation;
        if (pasted->clips.empty()) { say("Nothing to paste."); return false; }
        for (const auto& r : pasted->clips.regions)
            if (r.ownsClip()) if (const auto found = clipboardOrigin().placements.find(r.clip); found != clipboardOrigin().placements.end()) pasted->placements.insert(*found);
        int laneDelta = 0;
        int firstLane = timeline::rowCount;
        for (const auto& r : pasted->clips.regions) if (r.isPattern()) firstLane = std::min(firstLane, r.row);
        if (firstLane < timeline::rowCount && timeline::isPatternRow(focus)) laneDelta = focus - firstLane;
        const command::PasteSongClips change{pasted, at.value_or(cursor), laneDelta};
        const auto made = alien::song_clip::pastedClips(controller.document(), *command::songClipEdit(change));
        const bool done = clipCommand(change).changed;
        if (done) { selected = made; selectedMarker = 0; stateChanged(); }
        return done;
    }
    void setAutomationFollowsClips(bool enabled) { automationFollowsClips = enabled; }
    bool duplicateSelection() {
        if (selected.empty()) return false;
        const auto ids = selected;
        const auto before = clipIds();
        const bool done = clipCommand(command::DuplicateSongClips{ids, automationFollowsClips}).changed;
        if (done) { selected = clipsSince(before); stateChanged(); }
        return done;
    }
    bool groupSelection() {
        const auto ids = selected;
        if (ids.empty()) { say("Select two or more clips to group them."); return false; }
        const bool done = clipCommand(command::GroupSongClips{ids}).changed;
        if (done) { selected = committed().expandGroups(ids); stateChanged(); }
        return done;
    }
    bool ungroupSelection() {
        const auto ids = selected;
        if (ids.empty()) return false;
        const bool done = clipCommand(command::UngroupSongClips{ids}).changed;
        if (done) stateChanged();
        return done;
    }
    // Cuts the selected clips at the play position, or every clip under it when nothing is selected.
    bool splitAtCursor() {
        timeline::Ids ids = selected;
        if (ids.empty()) for (const auto& r : committed().regions) if (cursor > r.start && cursor < r.end()) ids.push_back(r.id);
        if (ids.empty()) { say("Put the play position inside a clip to split it."); return false; }
        const auto before = clipIds();
        const bool done = clipCommand(command::SplitSongClips{ids, cursor}).changed;
        if (done) { for (const auto id : clipsSince(before)) selected.push_back(id); selected = committed().expandGroups(selected); stateChanged(); }
        return done;
    }
    bool toggleMuteSelection() {
        if (selected.empty()) return false;
        const auto ids = selected;
        bool allMuted = true;
        for (const auto id : ids) { const auto* r = committed().find(id); allMuted = allMuted && r != nullptr && r->muted; }
        return clipCommand(command::SetSongClipsMuted{ids, !allMuted}, allMuted ? "Unmute clips" : "Mute clips").changed;
    }
    bool slipSelection(std::int64_t ticks) {
        if (selected.empty()) return false;
        const auto ids = selected;
        return clipCommand(command::SlipSongClips{ids, ticks}, ticks < 0 ? "Slip clips left" : "Slip clips right", "timeline-slip").changed;
    }
    bool toggleSourceLoopSelection() {
        if (selected.empty()) return false;
        bool all = true; for (const auto id : selected) { const auto* r = committed().find(id); all = all && r != nullptr && r->loopSource; }
        const auto ids = selected; return clipCommand(command::LoopSongClips{ids, !all}, all ? "Disable clip loop" : "Loop clip source").changed;
    }
    bool toggleReverseSelection() {
        if (selected.empty()) return false;
        bool all = true; for (const auto id : selected) { const auto* r = committed().find(id); all = all && r != nullptr && r->reversed; }
        const auto ids = selected; return clipCommand(command::ReverseSongClips{ids, !all}, all ? "Forward clips" : "Reverse clips").changed;
    }
    bool fadeSelection() {
        if (selected.empty()) return false; const auto ids = selected;
        return clipCommand(command::SetSongClipFades{ids, timeline::ticksPerBeat, timeline::ticksPerBeat}).changed;
    }
    // Crosses two selected touching clips, or one selected clip with the clip that ends where it starts.
    // The menu id for giving one fade a shape.
    static int fadeShapeCommand(timeline::FadeEdge edge, timeline::FadeCurve curve) noexcept {
        return cmdFadeShapeBase + static_cast<int>(edge) * 10 + static_cast<int>(curve);
    }
    // Gives the chosen fade of every selected audio clip a shape (one undo step).
    bool setFadeShapeSelection(timeline::FadeEdge edge, timeline::FadeCurve curve) {
        timeline::Ids ids;
        for (const auto id : selected) if (const auto* r = committed().find(id); r != nullptr && isAudioRegion(*r)) ids.push_back(id);
        if (ids.empty()) { say("Select audio clips to shape their fades."); return false; }
        const bool done = clipCommand(command::SetSongClipFadeShape{ids, edge, curve}).changed;
        if (done) say(juce::String(edge == timeline::FadeEdge::in ? "Fade in" : edge == timeline::FadeEdge::out ? "Fade out" : "Crossfade")
                      + ": " + timeline::fadeCurveLabel(curve) + ".");
        return done;
    }
    bool crossfadeSelection() {
        const timeline::Region* a = nullptr; const timeline::Region* b = nullptr;
        if (selected.size() == 1) { b = committed().find(selected[0]); a = committed().crossfadePartner(selected[0]); }
        else if (selected.size() == 2) {
            a = committed().find(selected[0]); b = committed().find(selected[1]);
            if (a != nullptr && b != nullptr && b->start < a->start) std::swap(a, b);
        }
        if (a == nullptr || b == nullptr) { say("Select two touching clips on the same track to crossfade."); return false; }
        const auto left = a->id, right = b->id;
        return clipCommand(command::CrossfadeSongClips{left, right, timeline::ticksPerBeat}).changed;
    }
    bool removeFadesSelection() {
        if (selected.empty()) return false; const auto ids = selected;
        return clipCommand(command::RemoveSongClipFades{ids}).changed;
    }
    bool selectionHasFades() const {
        for (const auto id : selected) if (const auto* r = committed().find(id); r != nullptr && (r->fadeIn > 0 || r->fadeOut > 0 || r->crossfade > 0)) return true;
        return false;
    }
    bool canCrossfadeSelection() const {
        if (selected.size() == 1) return committed().crossfadePartner(selected[0]) != nullptr;
        if (selected.size() != 2) return false;
        const auto* a = committed().find(selected[0]); const auto* b = committed().find(selected[1]);
        return a != nullptr && b != nullptr && a->row == b->row && !a->isPattern() && (a->end() == b->start || b->end() == a->start);
    }
    bool normalizeSelection() {
        if (selected.empty()) return false;
        // One SetSongClipGain per clip, as one Undo step.
        std::vector<command::Command> gains;
        const auto& d = controller.document();
        for (const auto id : selected) if (const auto* r = committed().find(id); r != nullptr && !r->isPattern() && d.isValidCell(r->row, r->source)) {
            const auto& clip = d.clip(r->row, r->source); if (clip.audio == nullptr || clip.audio->waveformCount == 0) continue;
            float peak = 0.0f; for (std::size_t i = 0; i < clip.audio->waveformCount; ++i) { const auto& p = clip.audio->waveform[i]; peak = std::max({peak, std::abs(p.leftMin), std::abs(p.leftMax), std::abs(p.rightMin), std::abs(p.rightMax)}); }
            if (peak > 1.0e-6f) gains.push_back(command::SetSongClipGain{{id}, std::min(64.0, 1.0 / static_cast<double>(peak))});
        }
        if (gains.empty()) { say("Waveform peaks are still loading or the selected clips are silent."); return false; }
        return clipCommands(gains, "Normalize clips").changed;
    }
    // The song length is a command (SetSongLength); quick repeats are one undo step. A number below the shortest
    // the song can be makes it that short; asking for less when it already is says why not.
    bool setSongLength(int bars) {
        const auto& t = committed();
        if (const int shortest = t.minLengthBars(); bars < shortest && t.lengthBars > shortest) bars = shortest;
        return songCommand(command::SetSongLength{bars}, {}, "timeline-length").changed;
    }
    // The loop and markers are commands (SetSongLoop and the marker commands); a refusal is said.
    bool toggleLoop() {
        const auto& t = committed();
        const bool on = !t.loopEnabled;
        return songCommand(command::SetSongLoop{t.loopStart, t.loopEnd, on}, on ? "Loop on" : "Loop off").changed;
    }
    // Makes the loop cover the selected clips (or the song if none are selected) and switches it on.
    bool loopSelection() {
        std::int64_t from = timeline::maxLength, to = 0;
        for (const auto id : selected) if (const auto* r = committed().find(id)) { from = std::min(from, r->start); to = std::max(to, r->end()); }
        if (to <= from) { from = 0; to = committed().length(); }
        return setLoopRange(from, to);
    }
    // The range is kept inside the song; `enable` false leaves the loop on or off as it is.
    bool setLoopRange(std::int64_t from, std::int64_t to, bool enable = true) {
        const auto& t = committed();
        if (to < from) std::swap(from, to);
        from = std::clamp<std::int64_t>(from, 0, t.length()); to = std::clamp<std::int64_t>(to, 0, t.length());
        return songCommand(command::SetSongLoop{from, to, enable || t.loopEnabled}).changed;
    }
    bool addMarkerAtCursor(const juce::String& name = {}) {
        const auto& t = committed();
        const command::AddSongMarker add{cursor, name.isNotEmpty() ? name : "Marker " + juce::String(t.markers.size() + 1), static_cast<int>(t.markers.size() % 8)};
        const bool done = songCommand(add).changed;
        if (done) { selected.clear(); selectedMarker = add.marker; stateChanged(); }
        return done;
    }
    bool removeMarker(std::uint32_t id) {
        const bool done = songCommand(command::RemoveSongMarker{id}).changed;
        if (done && selectedMarker == id) selectedMarker = 0;
        stateChanged();
        return done;
    }
    bool colourMarker(std::uint32_t id, int colour) {
        return songCommand(command::ColourSongMarker{id, colour}).changed;
    }
    void renameMarker(std::uint32_t id) {
        const auto* m = committed().findMarker(id);
        if (m == nullptr) return;
        askForName("Rename marker", juce::String::fromUTF8(m->name.c_str()), [this, id](const juce::String& text) {
            songCommand(command::RenameSongMarker{id, text});
        });
    }
    void editMarkerNote(std::uint32_t id) {
        const auto* m = committed().findMarker(id);
        if (m == nullptr) return;
        const auto scope = controller.document().identityScope;
        juce::Component::SafePointer<TimelineCanvas> safe(this);
        askForNote("Note on " + juce::String::fromUTF8(m->name.c_str()), juce::String::fromUTF8(m->note.c_str()),
            [safe, id, scope](const juce::String& text) {
                if (safe && safe->controller.document().identityScope == scope) safe->songCommand(command::SetSongMarkerNote{id, text});
            });
    }
    void editTrackNotes(int track) {
        const auto& d = controller.document();
        if (track < 0 || track >= d.trackCount()) return;
        const auto id = d.trackId(TrackRole::session, track);
        const auto scope = d.identityScope;
        juce::Component::SafePointer<TimelineCanvas> safe(this);
        askForNote("Notes on " + d.tracks[static_cast<std::size_t>(track)].name, d.tracks[static_cast<std::size_t>(track)].notes,
            [safe, id, scope](const juce::String& text) {
                if (!safe || safe->controller.document().identityScope != scope) return;
                const int slot = safe->controller.document().trackSlot(id, TrackRole::session);
                if (slot >= 0 && safe->clipCommand(command::SetTrackNotes{slot, text}).changed) { safe->repaint(); safe->notifyView(); }
            });
    }
    // REQ-13: every note in the project; picking one opens it for editing.
    std::vector<note_list::Entry> allNotes() const { return note_list::collect(controller.document(), committed()); }
    void editListedNote(const note_list::Entry& e) {
        if (e.onMarker) editMarkerNote(e.marker); else editTrackNotes(e.track);
    }
    // PARITY-43: the project's timecode and video settings.
    const scoring::Settings& scoringSettings() const noexcept { return controller.document().scoring; }
    double songSeconds(std::int64_t tick) const { return controller.songTempo().secondsBetween(0.0, static_cast<double>(tick)); }
    juce::String timecodeAt(std::int64_t tick) const {
        const auto& s = scoringSettings();
        return juce::String(timecode::label(s.startFrame + timecode::frameAt(songSeconds(tick), s.rate), s.rate));
    }
    bool changeScoring(const scoring::Settings& settings) {
        const bool done = songCommand(command::SetScoringSettings{settings}).changed;
        if (done) stateChanged();
        return done;
    }
    bool loadVideo(const juce::File& file, double startSeconds) {
        if (!video::isVideoFile(file) || !file.existsAsFile()) { say("Choose an .mp4, .mov or .m4v video file."); return false; }
        auto next = scoringSettings();
        next.videoPath = file.getFullPathName();
        next.videoStart = startSeconds;
        next.showTimecode = true;
        const bool done = changeScoring(next);
        if (done && onShowVideo) onShowVideo();
        return done;
    }
    void chooseVideo() {
        juce::Component::SafePointer<TimelineCanvas> safe(this);
        const auto scope = controller.document().identityScope;
        std::function<void(const juce::File&)> chosen = [safe, scope](const juce::File& file) {
            // A new video keeps where the old one started, so relinking a moved file changes nothing else.
            if (safe && file != juce::File{} && safe->controller.document().identityScope == scope)
                safe->loadVideo(file, safe->scoringSettings().videoStart);
        };
        if (videoChooser) { videoChooser(std::move(chosen)); return; }
        videoDialog = std::make_unique<juce::FileChooser>("Choose a video", juce::File{}, "*.mp4;*.mov;*.m4v");
        videoDialog->launchAsync(juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles,
            [chosen](const juce::FileChooser& dialog) { chosen(dialog.getResult()); });
    }
    void addScoringSubmenu(juce::PopupMenu& menu) const {
        const auto& s = scoringSettings();
        juce::PopupMenu sub, rates;
        for (int r = 0; r < static_cast<int>(timecode::rates.size()); ++r)
            rates.addItem(cmdFrameRateBase + r, timecode::rates[static_cast<std::size_t>(r)].name, true, static_cast<int>(s.rate) == r);
        sub.addItem(cmdShowTimecode, "Show timecode on the ruler", true, s.showTimecode);
        sub.addSubMenu("Frame rate", rates);
        sub.addItem(cmdStartTimecode, "Start timecode...");
        sub.addItem(cmdAddHitPoint, "Add hit point here");
        sub.addSeparator();
        const bool has = s.videoPath.isNotEmpty();
        const bool missing = has && !juce::File(s.videoPath).existsAsFile();
        sub.addItem(cmdLoadVideo, missing ? "Relink missing video..." : has ? "Replace video..." : "Load video...");
        sub.addItem(cmdVideoHere, "Start the video at the cursor", has);
        sub.addItem(cmdShowVideo, "Show video window", has && onShowVideo != nullptr);
        sub.addItem(cmdExportVideo, "Export video with the mix...", has && !missing && onExportVideo != nullptr);
        sub.addItem(cmdRemoveVideo, "Remove video", has);
        menu.addSubMenu("Timecode and video", sub);
    }
    bool handleScoringChoice(int id, std::int64_t tick) {
        auto next = scoringSettings();
        if (id >= cmdFrameRateBase && id < cmdFrameRateBase + static_cast<int>(timecode::rates.size())) {
            // The start stays the same moment of the day in the new rate.
            const auto rate = static_cast<timecode::Rate>(id - cmdFrameRateBase);
            const double start = timecode::secondsAt(next.startFrame, next.rate);
            next.startFrame = timecode::frameAt(start, rate);
            next.rate = rate;
            changeScoring(next);
        } else if (id == cmdShowTimecode) { next.showTimecode = !next.showTimecode; changeScoring(next); }
        else if (id == cmdStartTimecode) {
            askForName("Timecode at the start of the song (HH:MM:SS:FF)", juce::String(timecode::label(next.startFrame, next.rate)),
                [this](const juce::String& text) {
                    auto edited = scoringSettings();
                    const auto frame = timecode::parse(text.trim().toStdString(), edited.rate);
                    if (!frame) { say("Enter a timecode such as 01:00:00:00."); return; }
                    edited.startFrame = *frame;
                    changeScoring(edited);
                });
        } else if (id == cmdAddHitPoint) {
            setCursor(tick, false);
            const command::AddSongMarker add{cursor, "Hit " + juce::String(committed().markers.size() + 1), static_cast<int>(committed().markers.size() % 8)};
            if (songCommand(add).changed) { selected.clear(); selectedMarker = add.marker; songCommand(command::SetSongMarkerLock{add.marker, true}); stateChanged(); }
        } else if (id == cmdLoadVideo) chooseVideo();
        else if (id == cmdVideoHere) { next.videoStart = songSeconds(cursor); changeScoring(next); }
        else if (id == cmdShowVideo) { if (onShowVideo) onShowVideo(); }
        else if (id == cmdExportVideo) { if (onExportVideo) onExportVideo(); }
        else if (id == cmdRemoveVideo) { next.videoPath.clear(); next.videoStart = 0.0; changeScoring(next); }
        else return false;
        return true;
    }
    void addNotesSubmenu(juce::PopupMenu& menu) const {
        const auto notes = allNotes();
        juce::PopupMenu list;
        for (std::size_t i = 0; i < notes.size() && i < maxListedNotes; ++i)
            list.addItem(cmdNoteListBase + static_cast<int>(i),
                         note_list::summary(notes[i], notes[i].onMarker ? "Bar " + barBeat(notes[i].tick) : juce::String()));
        menu.addSubMenu("Notes (" + juce::String(notes.size()) + ")", list, !notes.empty());
    }
    bool handleNoteListChoice(int id) {
        if (id < cmdNoteListBase || id >= cmdNoteListBase + static_cast<int>(maxListedNotes)) return false;
        const auto notes = allNotes();
        const auto index = static_cast<std::size_t>(id - cmdNoteListBase);
        if (index < notes.size()) editListedNote(notes[index]);
        return true;
    }
    static constexpr std::size_t maxListedNotes = 1000;
    void askForNote(const juce::String& title, const juce::String& current, std::function<void(const juce::String&)> done) {
        if (noteRequester) { noteRequester(title, current, std::move(done)); return; }
        showNoteBox(*this, title, current, timeline::maxNoteCharacters, std::move(done));
    }
    // A marker's note shows when the pointer rests on the marker.
    juce::String getTooltip() override {
        const auto hit = hitTest(getMouseXYRelative());
        if (hit.zone != Zone::markerStrip || hit.marker == 0) return {};
        const auto* m = committed().findMarker(hit.marker);
        return m != nullptr ? juce::String::fromUTF8(m->note.c_str()) : juce::String();
    }
    // Song edits that are commands: tempo, time signature, markers and the loop. A refusal is said here;
    // the caller says why nothing changed. `undoLabel` replaces the command's own Undo name.
    // The Song clip edits are commands too; a refusal is said. Several run as one Undo step named `undoLabel`.
    command::Result clipCommands(const std::vector<command::Command>& changes, const juce::String& undoLabel, const juce::String& key = {}) {
        if (controller.isBusy()) { say("Wait for the save, import or export to finish before changing the arrangement."); return {}; }
        command::CommandEngine commands(controller);
        const auto result = commands.batch(changes, undoLabel, key);
        if (!result.ok) say(result.error);
        else if (result.changed) afterEdit();
        return result;
    }
    command::Result clipCommand(const command::Command& change, const juce::String& undoLabel = {}, const juce::String& key = {}) {
        return clipCommands({change}, undoLabel.isNotEmpty() ? undoLabel : command::label(change), key);
    }
    // Warp on and transient detection are commands too (SetSongClipWarp); a refusal is said.
    bool enableWarp(std::uint32_t id) {
        if (controller.isBusy()) { say("Wait for the save, import or export to finish before changing the arrangement."); return false; }
        const auto result = tlui::enableWarp(controller, id);
        if (!result.ok) say(result.error);
        else if (result.changed) afterEdit();
        return result.changed;
    }
    // REQ-18: with `quantize`, the detected markers are snapped onto the grid as it is now (one Undo step).
    // PARITY-29: with `groove`, each marker moves onto the groove's place for its sixteenth (AudioGrooveWarp.h).
    static constexpr const auto& grooveAudioLevels = commands::songGrooveLevels;   // the Strength and Humanize choices
    int grooveAudioStrength{100}, grooveAudioHumanize{0};   // PARITY-29: kept for the session, applied by Groove audio
    void detectTransients(std::uint32_t id, bool quantize = false, std::optional<groove::Template> groove = {}) {
        juce::Component::SafePointer<TimelineCanvas> safe(this);
        const auto grid = gridTicks();
        controller.detectRegionTransients(id, [safe, quantize, grid, groove, strength = grooveAudioStrength, humanize = grooveAudioHumanize, &c = controller](std::uint32_t clip, std::vector<timeline::WarpMarker> markers) {
            // The canvas may be gone by now; the edit is still the project's.
            if (quantize) markers = quantizeWarpMarkers(markers, grid, 1.0);
            if (groove) if (const auto* r = c.document().timeline.find(clip)) markers = groove::applyToWarp(markers, *groove, groove::Settings{}, r->start - r->offset, strength, humanize);
            const auto result = command::CommandEngine(c).batch({command::SetSongClipWarp{clip, std::move(markers)}}, groove ? "Groove audio" : quantize ? "Quantize audio" : "Detect warp transients");
            if (safe == nullptr) return;
            if (!result.ok) safe->say(result.error);
            else if (result.changed) safe->afterEdit();
        });
    }
    // The Song's clips now, and the ones added since: what a split, duplicate or copy made, in the order it made them.
    timeline::Ids clipIds() const {
        timeline::Ids ids;
        for (const auto& r : committed().regions) ids.push_back(r.id);
        return ids;
    }
    timeline::Ids clipsSince(const timeline::Ids& before) const {
        timeline::Ids made;
        for (const auto& r : committed().regions) if (!timeline::contains(before, r.id)) made.push_back(r.id);
        return made;
    }
    // `coalesceKey` joins quick repeats (the length buttons) into one undo step.
    command::Result songCommand(const command::Command& change, const juce::String& undoLabel = {}, const juce::String& coalesceKey = {}) {
        if (controller.isBusy()) { say("Wait for the save, import or export to finish before changing the arrangement."); return {}; }
        command::CommandEngine commands(controller);
        const auto result = undoLabel.isEmpty() ? commands.execute(change, coalesceKey) : commands.batch({change}, undoLabel, coalesceKey);
        if (!result.ok) say(result.error);
        else if (result.changed) afterEdit();
        return result;
    }
    // Asks for the tempo from `tick` on. Tick 0 is the project tempo, which the transport sets.
    void askTempo(std::int64_t tick) {
        if (tick <= 0) { say("The song starts at the project tempo; set it in the transport, or add a change later in the song."); return; }
        if (tick > committed().length()) { say("A tempo change must be inside the song."); return; }
        const double now = controller.songTempo().tempoAt(static_cast<double>(tick));
        const juce::String where = "Bar " + barBeat(tick);
        askForName("Tempo from " + where + " (20-999 BPM)", juce::String(now, std::abs(now - std::round(now)) < 0.005 ? 0 : 2),
            [this, tick](const juce::String& text) {
                const auto value = text.trim().upToFirstOccurrenceOf(" ", false, true);
                const double bpm = value.getDoubleValue();
                if (value.isEmpty() || !value.containsOnly("0123456789.") || !timeline::validTempo(bpm)) {
                    say("Enter a tempo from 20 to 999 BPM.");
                    return;
                }
                if (const auto done = songCommand(command::SetTempoChange{tick, bpm}); done.ok && !done.changed)
                    say("The tempo there is already " + tempoLabel(bpm) + ".");
            });
    }
    // PARITY-24 part 2: a gradual tempo change from `from` (the cursor) to `to`: asks for the tempo it ends on, then
    // replaces the tempo changes in between with a run of small steps (TempoRamp.h) as one Undo step.
    // Part 3: `shape` bends the ramp (Ease in, Ease out, S-curve); Straight is the part 2 line.
    void askTempoRamp(std::int64_t from, std::int64_t to, tempo_ramp::Shape shape = tempo_ramp::Shape::straight) {
        if (from <= 0 || to <= from) { say("Put the cursor after the start of the song, then ramp to a later point."); return; }
        if (to > committed().length()) { say("A tempo ramp must end inside the song."); return; }
        const double start = controller.songTempo().tempoAt(static_cast<double>(from));
        const double now = controller.songTempo().tempoAt(static_cast<double>(to));
        askForName("Ramp from " + tempoLabel(start) + " at bar " + barBeat(from) + " to this tempo at bar " + barBeat(to) + " (20-999 BPM)",
            juce::String(now, std::abs(now - std::round(now)) < 0.005 ? 0 : 2), [this, from, to, start, shape](const juce::String& text) {
                const auto value = text.trim().upToFirstOccurrenceOf(" ", false, true);
                const double bpm = value.getDoubleValue();
                if (value.isEmpty() || !value.containsOnly("0123456789.") || !timeline::validTempo(bpm)) { say("Enter a tempo from 20 to 999 BPM."); return; }
                applyTempoRamp(from, to, start, bpm, shape);
            });
    }
    // Replaces the tempo changes from `from` to `to` with the ramp's steps, as one Undo step.
    void applyTempoRamp(std::int64_t from, std::int64_t to, double start, double end, tempo_ramp::Shape shape) {
        const auto ramp = tempo_ramp::steps(from, to, start, end, shape);
        if (ramp.empty()) { say("That ramp cannot be made."); return; }
        std::vector<command::Command> edits;
        for (const auto& change : committed().tempoChanges)
            if (change.tick >= from && change.tick <= to) edits.push_back(command::RemoveTempoChange{change.tick});
        for (const auto& step : ramp) edits.push_back(command::SetTempoChange{step.tick, step.bpm});
        if (committed().tempoChanges.size() + ramp.size() > timeline::maxTempoChanges) { say("There are too many tempo changes for that ramp."); return; }
        clipCommands(edits, "Ramp tempo");
    }
    // Analyse one or more Song clips in their arrangement positions and commit one chord track edit.
    bool detectChords(std::uint32_t region) { return detectChords(timeline::Ids{region}); }

    bool detectChords(const timeline::Ids& regions) {
        if (controller.isBusy()) { say("Wait for the save, import or export to finish before changing the arrangement."); return false; }
        const auto& song = committed();
        std::vector<chord_detect::Range> ranges;
        std::vector<chord_detect::TimedNote> notes;
        for (const auto id : regions) {
            const auto* region = song.find(id);
            if (!region || region->isPattern()) {
                say("Select Song MIDI or audio clips to detect chords.");
                return false;
            }
            const auto content = controller.document().placementContent(*region);
            const auto end = std::min(region->end(), song.length());
            if (end <= region->start) continue;
            std::vector<chord_detect::TimedNote> heard;
            if (content.isAudioClip()) {
                if (!content.audio) { say("This clip's audio is not loaded."); return false; }
                if (region->reversed || !region->warp.empty()) { say("Chords are read from audio that plays forward and unwarped."); return false; }
                if (content.audio->streamed()) {
                    if (!ClipMono(*content.audio).ok()) { say("This clip's audio file could not be read."); return false; }
                    if (song.secondsBetween(static_cast<double>(region->start), static_cast<double>(end)) > chord_detect::audioMaxStreamedSeconds) {
                        say("Chords can be read from up to 10 minutes of a clip that streams from disk. Split it and select a part.");
                        return false;
                    }
                }
                if (auto projected = chord_detect::audioRegionNotes(*region, *content.audio, song)) heard = std::move(*projected);
                else if (regions.size() == 1) { say("Nothing clear enough was heard in this audio to read chords from."); return false; }
            } else {
                heard = chord_detect::regionNotes(*region, content.notes());
                if (heard.empty() && (regions.size() == 1 || content.notes().notes.size() != 0)) {
                    say(content.notes().notes.size() == 0 ? "This clip has no notes to read chords from."
                        : "This clip repeats too many notes to read; shorten it or detect a part of it.");
                    return false;
                }
            }
            if (heard.size() > chord_detect::maxNotes - notes.size()) {
                say("The selected clips contain too many notes to analyse together.");
                return false;
            }
            notes.insert(notes.end(), heard.begin(), heard.end());
            ranges.push_back({region->start, end});
        }
        const auto covered = chord_detect::mergeRanges(std::move(ranges));
        std::vector<chord_detect::Chord> chords;
        for (const auto& range : covered) {
            auto detected = chord_detect::detectRange(notes, range.first, range.second, song.meterMap());
            chords.insert(chords.end(), detected.begin(), detected.end());
        }
        if (chords.empty()) { say("No chords found: in no bar do the clip notes clearly name a chord."); return false; }
        const auto change = chord_detect::planSelection(song.chords, covered, chords);
        if (!change.changes()) { say("The chord track already has these chords."); return false; }
        if (committed().chords.size() - change.removed.size() + change.added.size() > timeline::maxChords) {
            say("The chord track cannot hold that many chords.");
            return false;
        }
        std::vector<command::Command> commands;
        for (const auto id : change.removed) commands.push_back(command::RemoveSongChord{id});
        for (const auto& c : change.edited) commands.push_back(command::EditSongChord{c.id, c.start, c.end, c.root, c.quality, c.shape});
        for (const auto& c : change.added) commands.push_back(command::AddSongChord{c.start, c.end, c.root, c.quality});
        const auto result = command::CommandEngine(controller).batch(commands, "Detect chords");
        if (!result.ok) { say(result.error); return false; }
        if (result.changed) afterEdit();
        juce::String text = "Detected " + juce::String(static_cast<int>(chords.size())) + (chords.size() == 1 ? " chord: " : " chords: ");
        for (std::size_t i = 0; i < chords.size() && i < 8; ++i)
            text << (i == 0 ? "" : ", ") << timeline::chordRootName(chords[i].root) << " " << timeline::chordQualityName(chords[i].quality);
        say(text + (chords.size() > 8 ? ", ..." : "") + ".");
        return result.changed;
    }
    // Moves each note of a Song MIDI clip to the nearest tone of the chord it is heard under (ChordFit.h), as one Undo
    // step. Notes with no chord above them keep their pitch. A refusal is said.
    bool fitNotesToChords(std::uint32_t region) {
        if (controller.isBusy()) { say("Wait for the save, import or export to finish before changing the arrangement."); return false; }
        const auto* r = committed().find(region);
        if (r == nullptr || r->isPattern()) return false;
        if (!r->ownsClip()) { say("Fit to chords changes a Song MIDI clip: make this placement unique first, so its Session clip stays as it is."); return false; }
        const auto content = controller.document().placementContent(*r);
        if (content.isAudioClip()) { say("Only MIDI notes can be fitted to chords."); return false; }
        if (committed().chordsOverlapping(r->start, r->end()).empty()) { say("There are no chords under this clip on the chord track."); return false; }
        const auto fitted = chord_fit::fit(committed(), *r, content.notes());
        if (fitted.underChords == 0) { say("None of this clip's notes play under a chord."); return false; }
        if (!fitted.changes()) { say("Every note under a chord is already one of its tones."); return false; }
        const auto result = command::CommandEngine(controller).batch(
            {command::SetPlacementClipNotes{r->clip, std::make_shared<const PianoRollPattern>(fitted.notes)}}, "Fit notes to chords");
        if (!result.ok) { say(result.error); return false; }
        if (result.changed) afterEdit();
        juce::String text = "Fitted " + juce::String(fitted.moved) + (fitted.moved == 1 ? " note" : " notes") + " to the chord track";
        if (fitted.merged > 0) text << "; " << fitted.merged << (fitted.merged == 1 ? " note landed" : " notes landed") << " on another and joined it";
        if (controller.placementShared(region)) text << ". Every placement of this clip plays the change";
        say(text + ".");
        return true;
    }
    // Edits what a region plays: its placement clip, or its cell or rack pattern.
    void openRegion(const timeline::Region& r) {
        if (r.ownsClip()) { if (onOpenPlacement) onOpenPlacement(r.id); }
        else if (onOpenSource) onOpenSource(r.row, r.source);
    }
    // Gives one placement its own copy of what it plays (see ProjectController::makePlacementUnique).
    bool makePlacementUnique(std::uint32_t id) {
        const int scenesBefore = controller.document().sceneCount();
        if (const auto result = songCommand(command::MakeSongClipUnique{id}); !result.ok || !result.changed) return false;
        say("This placement now has its own copy: edit it without changing the others.");
        if (const auto* r = committed().find(id); r != nullptr && r->playsCell() && onClipCreated)   // an audio placement took a cell
            onClipCreated(r->row, r->source, controller.document().sceneCount() != scenesBefore);
        return true;
    }
    bool removeTempoChange(std::int64_t tick) {
        return songCommand(command::RemoveTempoChange{tick}).changed;
    }
    // Asks for the time signature from bar `bar` (counting from 0) on, as "3/4" or "6/8".
    void askMeter(int bar) {
        if (bar < 0 || bar >= committed().lengthBars) { say("A time signature change must be inside the song."); return; }
        const auto now = committed().meterMap().meterAtBar(bar);
        askForName("Time signature from bar " + juce::String(bar + 1) + " (for example 3/4 or 6/8)", meterText(now),
            [this, bar](const juce::String& text) {
                const auto trimmed = text.trim();
                const auto top = trimmed.upToFirstOccurrenceOf("/", false, false).trim(), bottom = trimmed.fromFirstOccurrenceOf("/", false, false).trim();
                const int numerator = top.getIntValue(), denominator = bottom.getIntValue();
                if (!trimmed.contains("/") || top.isEmpty() || bottom.isEmpty() || !top.containsOnly("0123456789") || !bottom.containsOnly("0123456789")
                    || !timeline::validMeter(numerator, denominator)) {
                    say("Enter a time signature such as 3/4 or 6/8: 1 to " + juce::String(timeline::maxMeterNumerator) + " beats of a 2, 4, 8 or 16.");
                    return;
                }
                if (const auto done = songCommand(command::SetMeterChange{bar, numerator, denominator}); done.ok && !done.changed)
                    say("Bar " + juce::String(bar + 1) + " is already in " + meterText({numerator, denominator}) + ".");
            });
    }
    bool removeMeterChange(int bar) {
        return songCommand(command::RemoveMeterChange{bar}).changed;
    }
    // Arrow keys: moves the selection by the grid (or a bar), or the play position when nothing is selected.
    bool nudge(int direction, bool bar = false) {
        const auto from = selected.empty() ? cursor : [&] { const auto* r = committed().find(selected.front()); return r != nullptr ? r->start : cursor; }();
        const auto step = (bar ? committed().meterMap().barAt(static_cast<double>(from)).meter.barTicks() : gridTicks()) * direction;
        if (selected.empty()) { setCursor(cursor + step); return true; }
        const auto ids = selected;
        return clipCommand(command::MoveSongClips{ids, step, 0, automationFollowsClips}, "Nudge clips", "timeline-nudge").changed;
    }
    bool moveSelectionLanes(int direction) {
        if (selected.empty()) { moveFocus(direction); return true; }
        const auto ids = selected;
        return clipCommand(command::MoveSongClips{ids, 0, direction}, "Move to another lane").changed;
    }
    void moveFocus(int direction) {
        int d = displayRowOf(focus);
        const int step = direction < 0 ? -1 : 1;
        for (int left = std::abs(direction); left > 0; --left) {   // rows inside a collapsed folder are stepped over
            int next = d + step;
            while (next >= 0 && next < displayRowCount() && rowHidden(next)) next += step;
            if (next < 0 || next >= displayRowCount()) break;
            d = next;
        }
        setFocusRow(timelineRow(d)); scrollRowIntoView(focus);
    }
    void jumpToAdjacentStart(const auto& ranges, bool forward, const char* rangeName) {
        if (forward) {
            const auto next = std::upper_bound(ranges.begin(), ranges.end(), cursor,
                [](auto tick, const auto& range) { return tick < range.start; });
            if (next != ranges.end()) { seekAndReveal(next->start); return; }
        } else {
            const auto current = std::lower_bound(ranges.begin(), ranges.end(), cursor,
                [](const auto& range, auto tick) { return range.start < tick; });
            if (current != ranges.begin()) { seekAndReveal(std::prev(current)->start); return; }
        }
        say("No " + juce::String(rangeName) + (forward ? " start after the play position." : " start before the play position."));
    }
    void jumpToMarker(bool forward) {
        const auto* m = forward ? committed().markerAfter(cursor) : committed().markerBefore(cursor);
        if (m == nullptr) { say(forward ? "No marker after the play position." : "No marker before the play position."); return; }
        selected.clear(); selectedMarker = m->id;
        setCursor(m->tick);
        if (static_cast<double>(m->tick) < scrollX || static_cast<double>(m->tick) > scrollX + visibleTicks()) setScrollTicks(static_cast<double>(m->tick) - visibleTicks() * 0.1);
        stateChanged();
    }
    // Puts a clip (a Session scene on a track row, or a pattern on a lane) at a position and selects it.
    bool place(int row, int source, std::int64_t tick) {
        if (controller.isBusy()) { say("Wait for the save, import or export to finish before changing the arrangement."); return false; }
        const auto before = controller.timeline();
        const auto* label = song_clip::placesPattern(controller.document(), row, source) ? "Place pattern" : "Place clip";
        const auto result = command::CommandEngine(controller).batch({command::PlaceSongClip{row, source, tick}}, label);
        const auto id = result.changed ? song_clip::placedClip(controller.document(), before, controller.timeline(), row, source, tick) : 0;
        if (id != 0) { selected = {id}; selectedMarker = 0; focus = row; afterEdit(); }
        else say(result.error.isNotEmpty() ? result.error : juce::String("That clip does not fit there."));
        return id != 0;
    }
    // Double-click: the track's selected scene, or the first scene with something in it; on a lane, the selected pattern.
    bool placeDefault(int row, std::int64_t tick) {
        const auto& d = controller.document();
        int source = -1;
        if (timeline::isPatternRow(row)) source = controller.channelRack().selectedPattern;
        else if (d.isValidCell(row, d.selectedScene) && !d.clip(row, d.selectedScene).isEmpty()) source = d.selectedScene;
        else for (int s = 0; s < d.sceneCount() && source < 0; ++s) if (!d.clip(row, s).isEmpty()) source = s;
        // A track with nothing in it yet: start a new, empty clip right here, ready to be opened and filled with notes.
        if (source < 0) return timeline::isPatternRow(row) ? false : newClipHere(row, tick);
        return place(row, source, tick);
    }
    // Makes a new, empty MIDI clip for a track and puts it at `tick`, as one undo step. Double-click it to write notes.
    bool newClipHere(int row, std::int64_t tick) {
        const int scenesBefore = controller.document().sceneCount();
        if (const auto result = songCommand(command::NewSongClip{row, tick}); !result.ok || !result.changed) return false;
        const int scene = controller.document().selectedScene;
        const bool sceneAdded = controller.document().sceneCount() != scenesBefore;
        std::uint32_t id = 0;
        for (const auto& r : committed().regions) if (r.row == row && r.start == tick && r.playsCell() && r.source == scene) id = r.id;
        selected = {id}; selectedMarker = 0; focus = row;
        afterEdit();
        if (onClipCreated) onClipCreated(row, scene, sceneAdded);
        const auto& d = controller.document();
        say("New empty clip on " + (row >= 0 && row < d.trackCount() ? d.tracks[static_cast<std::size_t>(row)].name : juce::String("the track"))
            + ". Double-click it to write notes in the Piano Roll.");
        return true;
    }
    // Where a row of the clip list would land: a clip always goes on its own track's lane; a pattern goes on the pattern lane under
    // the pointer (the first lane when the pointer is over a track lane or the ruler). `pointer` is in this component's coordinates.
    struct DropPlan {
        bool valid{false};
        int row{-1}, source{-1};
        std::int64_t tick{0}, length{0};
        juce::String message;   // what to tell the person while dragging
    };
    DropPlan planDrop(const clipbin::Item& item, juce::Point<int> pointer) const {
        DropPlan plan;
        const auto& d = controller.document();
        if (!item.valid()) return plan;
        if (pointer.x < headerWidth) { plan.message = "Drop it on a lane, to the right of the track names."; return plan; }
        plan.tick = snapTick(tickAtX(static_cast<double>(pointer.x)));
        if (item.kind == clipbin::Item::Kind::pattern) {
            const int displayRow = displayRowAt(pointer.y);
            plan.row = displayRow >= 0 && timeline::isPatternRow(timelineRow(displayRow)) ? timelineRow(displayRow) : timeline::rackRowBase;
            plan.source = item.a;
            if (!controller.channelRack().validPattern(plan.source)) { plan.row = -1; plan.message = "That pattern no longer exists."; return plan; }
        } else {
            plan.row = item.a; plan.source = item.b;
            if (!d.isValidCell(plan.row, plan.source)) { plan.row = -1; plan.message = "That clip no longer exists."; return plan; }
        }
        plan.length = controller.naturalLength(plan.row, plan.source, plan.tick);
        plan.valid = plan.length > 0;
        if (plan.valid) {
            timeline::Region named; named.row = plan.row; named.source = plan.source;
            const auto at = barBeat(plan.tick);
            plan.message = "Drop to put " + regionName(named) + " on " + laneName(plan.row) + " at bar " + at.upToFirstOccurrenceOf(".", false, false)
                         + ", beat " + at.fromFirstOccurrenceOf(".", false, false) + ".";
        }
        return plan;
    }
    DropPlan planSampleDrop(juce::Point<int> pointer) const {
        DropPlan plan;
        plan.message = "Drop on a free track lane, to the right of its name.";
        if (!getLocalBounds().contains(pointer) || pointer.x < headerWidth || pointer.y < topHeight) return plan;
        const int displayRow = displayRowAt(pointer.y);
        if (displayRow < 0 || pointer.y >= rowTop(displayRow) + rowHeightAt(displayRow)) return plan;
        plan.row = timelineRow(displayRow);
        const auto& d = controller.document();
        if (!controller.canImportBrowserSample(plan.row, d.selectedScene, true)) return plan;
        plan.tick = snapTick(tickAtX(static_cast<double>(pointer.x)));
        if (plan.tick < 0 || plan.tick >= timeline::maxLength) return plan;
        // Duration is known only after worker decoding. Refuse an occupied start
        // now, then check the entire decoded range before any document mutation.
        for (const auto& region : d.timeline.regions) if (region.row == plan.row && region.start <= plan.tick && region.start + region.length > plan.tick) {
            plan.message = "Choose a free Song range; existing clips are preserved."; return plan;
        }
        plan.valid = true; plan.length = timeline::ticksPerBeat;
        plan.message = "Drop sample on " + laneName(plan.row) + " at " + barBeat(plan.tick) + ". Existing clips will be preserved.";
        return plan;
    }
    DropPlan dragPlan(const SourceDetails& details) const {
        return sampledrag::decode(details.description) != juce::File{} ? planSampleDrop(details.localPosition)
            : planDrop(clipbin::decode(details.description), details.localPosition);
    }
    juce::String laneName(int row) const {
        const auto& d = controller.document();
        if (timeline::isPatternRow(row)) return "Pattern lane " + juce::String(row - timeline::rackRowBase + 1);
        return row >= 0 && row < d.trackCount() ? d.tracks[static_cast<std::size_t>(row)].name : juce::String("the track");
    }
    // The clip list's double-click: the item at the play position, on the focused pattern lane or the clip's own track.
    bool placeItemAtCursor(const clipbin::Item& item) {
        const int lane = timeline::isPatternRow(focus) ? focus : timeline::rackRowBase;
        const auto pointer = juce::Point<int>(juce::roundToInt(xForTick(static_cast<double>(cursor))), rowTop(displayRowOf(lane)) + rowHeightAt(displayRowOf(lane)) / 2);
        auto plan = planDrop(item, {std::max(pointer.x, headerWidth), pointer.y});
        if (!plan.valid) { say(plan.message); return false; }
        plan.tick = cursor;   // exactly where the play position is, not the grid point nearest to a pixel
        if (item.kind == clipbin::Item::Kind::pattern) plan.row = lane;
        const bool done = place(plan.row, plan.source, plan.tick);
        if (done) { scrollRowIntoView(plan.row); say("Placed on " + laneName(plan.row) + " at the play position."); }
        return done;
    }

    // ---- dropping from the clip list ---------------------------------------------------------------------------------------
    bool isInterestedInDragSource(const SourceDetails& details) override { return sampledrag::decode(details.description) != juce::File{} || clipbin::decode(details.description).valid(); }
    void itemDragEnter(const SourceDetails& details) override {
        const auto plan = dragPlan(details);
        if (plan.valid) scrollRowIntoView(plan.row);
        showDropPlan(plan);
    }
    void itemDragMove(const SourceDetails& details) override { showDropPlan(dragPlan(details)); }
    void itemDragExit(const SourceDetails&) override { showDropPlan({}); say({}); }
    void itemDropped(const SourceDetails& details) override {
        const auto plan = dragPlan(details);
        showDropPlan({});
        if (!plan.valid) { say(plan.message.isNotEmpty() ? plan.message : "That cannot be placed there."); return; }
        const auto file = sampledrag::decode(details.description);
        if (file != juce::File{}) {
            std::function<void()> then;
            if (partsOnDrop) then = [safe = juce::Component::SafePointer<TimelineCanvas>(this), row = plan.row, tick = plan.tick] {
                if (safe == nullptr) return;
                for (const auto& r : safe->committed().regions)
                    if (r.row == row && r.start == tick) { safe->makeLoopParts(r.id); return; }
            };
            command::importSampleToSong(controller, file, plan.row, plan.tick, true, std::move(then));
            return;
        }
        if (place(plan.row, plan.source, plan.tick)) say("Placed on " + laneName(plan.row) + " at bar " + barBeat(plan.tick).upToFirstOccurrenceOf(".", false, false) + ".");
    }
    // A file dragged in from Explorer takes the same route as one from the sample browser.
    static bool oneVideo(const juce::StringArray& files) {
        return files.size() == 1 && juce::File::isAbsolutePath(files[0]) && video::isVideoFile(juce::File(files[0]));
    }
    bool isInterestedInFileDrag(const juce::StringArray& files) override {
        return filedrop::anySample(files) || filedrop::anyMidi(files) || oneVideo(files);
    }
    // A MIDI file becomes note clips on the lane it is dropped on.
    DropPlan planMidiDrop(juce::Point<int> pointer) const {
        DropPlan plan;
        plan.message = "Drop on a free track lane, to the right of its name.";
        if (!getLocalBounds().contains(pointer) || pointer.x < headerWidth || pointer.y < topHeight) return plan;
        const int displayRow = displayRowAt(pointer.y);
        if (displayRow < 0 || pointer.y >= rowTop(displayRow) + rowHeightAt(displayRow)) return plan;
        plan.row = timelineRow(displayRow);
        const auto& d = controller.document();
        if (timeline::isPatternRow(plan.row) || plan.row >= d.trackCount() || !controller.canEditMidiClips() || controller.isTrackFrozen(plan.row))
            return plan;
        plan.tick = snapTick(tickAtX(static_cast<double>(pointer.x)));
        if (plan.tick < 0 || plan.tick >= timeline::maxLength) return plan;
        plan.valid = true; plan.length = timeline::ticksPerBeat;   // the file is read when it is dropped
        plan.message = "Drop MIDI file on " + laneName(plan.row) + " at " + barBeat(plan.tick) + ".";
        return plan;
    }
    void fileDragEnter(const juce::StringArray& files, int x, int y) override {
        if (oneVideo(files)) return;
        if (filedrop::anyMidi(files)) {
            if (files.size() != 1) { say(filedrop::oneFileMessage); return; }
            const auto plan = planMidiDrop({x, y});
            if (plan.valid) scrollRowIntoView(plan.row);
            showDropPlan(plan);
            return;
        }
        const auto payload = filedrop::samplePayload(files);
        if (payload.isVoid()) { say(filedrop::oneFileMessage); return; }
        itemDragEnter(filedrop::details(payload, x, y));
    }
    void fileDragMove(const juce::StringArray& files, int x, int y) override {
        if (oneVideo(files)) return;
        if (filedrop::anyMidi(files)) {
            if (files.size() == 1) showDropPlan(planMidiDrop({x, y}));
            return;
        }
        const auto payload = filedrop::samplePayload(files);
        if (!payload.isVoid()) itemDragMove(filedrop::details(payload, x, y));
    }
    void fileDragExit(const juce::StringArray&) override { itemDragExit(filedrop::details({}, 0, 0)); }
    void filesDropped(const juce::StringArray& files, int x, int y) override {
        if (oneVideo(files)) {   // PARITY-43: the picture starts where it is dropped
            const auto tick = x > headerWidth ? snapTick(tickAtX(x)) : 0;
            loadVideo(juce::File(files[0]), songSeconds(tick));
            return;
        }
        if (filedrop::anyMidi(files)) {
            const auto plan = planMidiDrop({x, y});
            showDropPlan({});
            if (files.size() != 1) { say(filedrop::oneFileMessage); return; }
            if (!plan.valid) { say(plan.message); return; }
            bool placed = false;
            const auto message = song_midi_drop::place(controller, juce::File(files[0]), plan.row, plan.tick, &placed);
            if (placed) afterEdit();
            say(message);
            return;
        }
        const auto payload = filedrop::samplePayload(files);
        if (payload.isVoid()) { showDropPlan({}); say(filedrop::oneFileMessage); return; }
        itemDropped(filedrop::details(payload, x, y));
    }
    void showDropPlan(const DropPlan& plan) {
        dropGhost = plan;
        if (plan.message.isNotEmpty()) say(plan.message);
        repaint();
    }
    const DropPlan& dropPreview() const noexcept { return dropGhost; }
    // REQ-36: the key, the chords and a backing for an audio loop, in one step. Says what it did, or why not.
    void makeLoopParts(std::uint32_t region) {
        say("Listening to the loop...");
        loop_parts::build(controller, region, starterPack::folder(), {},
            [safe = juce::Component::SafePointer<TimelineCanvas>(this)](bool ok, juce::String text) {
                if (safe == nullptr) return;
                if (ok) safe->afterEdit();
                safe->say(text);
            });
    }
    bool partsOnDrop{};   // off until ticked in the empty-track menu, for this run of the app

    // The menu of things that can be placed on a row.
    enum MenuId { placeNewClip = 900, placePartsOnDrop = 901, placeSceneBase = 1000, placePatternBase = 2000 };
    // The items of the right-click menus are numbered in commands::SongIds (SongCommands.h).
    juce::PopupMenu placeMenu(int row) const {
        juce::PopupMenu menu;
        const auto& d = controller.document();
        if (timeline::isPatternRow(row)) {
            const auto& rackProject = controller.channelRack();
            for (int p = 0; p < rackProject.patternCount; ++p)
                menu.addItem(placePatternBase + p, juce::String(p + 1) + "  " + juce::String::fromUTF8(rackProject.patternNames[static_cast<std::size_t>(p)].c_str()));
        } else if (row >= 0 && row < d.trackCount()) {
            menu.addItem(placeNewClip, "New empty clip");
            menu.addItem(placePartsOnDrop, "Make a backing from dropped loops", true, partsOnDrop);
            menu.addSeparator();
            for (int s = 0; s < d.sceneCount(); ++s) {
                const auto& clip = d.clip(row, s);
                const juce::String what = clip.isAudioClip() ? "audio" : clip.notes().notes.size() > 0 ? juce::String(static_cast<int>(clip.notes().notes.size())) + " notes" : "empty";
                menu.addItem(placeSceneBase + s, d.scenes[static_cast<std::size_t>(s)].name + ui::utf8("  \xc2\xb7  ") + what, !clip.isEmpty());
            }
        }
        return menu;
    }
    void showPlaceMenu(int row, std::int64_t tick) {
        const auto area = juce::Rectangle<int>(juce::roundToInt(xForTick(static_cast<double>(tick))), rowTop(displayRowOf(row)), 1, rowHeightAt(displayRowOf(row)));
        launch(placeMenu(row), area, [this, row, tick](int id) {
            if (id == placeNewClip) newClipHere(row, tick);
            else if (id == placePartsOnDrop) partsOnDrop = !partsOnDrop;
            else if (id >= placePatternBase && id < placePatternBase + 1000) place(row, id - placePatternBase, tick);
            else if (id >= placeSceneBase && id < placeSceneBase + 1000) place(row, id - placeSceneBase, tick);
        });
    }
    void askForName(const juce::String& title, const juce::String& current, std::function<void(const juce::String&)> done) {
        if (nameRequester) { nameRequester(title, current, std::move(done)); return; }
        auto* window = new juce::AlertWindow(title, "", juce::MessageBoxIconType::NoIcon, this);
        window->addTextEditor("name", current);
        window->addButton("OK", 1, juce::KeyPress(juce::KeyPress::returnKey));
        window->addButton("Cancel", 0, juce::KeyPress(juce::KeyPress::escapeKey));
        juce::Component::SafePointer<TimelineCanvas> safe(this);
        window->enterModalState(true, juce::ModalCallbackFunction::create([safe, window, done = std::move(done)](int result) {
            if (safe != nullptr && result == 1) done(window->getTextEditorContents("name").trim());
        }), true);
    }

    void askForClipPitch(const timeline::Ids& ids, std::uint32_t scope) {
        if (ids.empty() || scope != controller.document().identityScope) return;
        const auto* first = committed().find(ids.front());
        if (first == nullptr) return;
        auto* window = new juce::AlertWindow("Audio clip pitch", "Apply the same pitch settings to the selected audio clips.",
                                            juce::MessageBoxIconType::NoIcon, this);
        window->addTextEditor("semitones", juce::String(first->transpose), "Transpose (-24 to 24 semitones)");
        window->addTextEditor("cents", juce::String(first->detune), "Detune (-100 to 100 cents)");
        window->addButton("Apply", 1, juce::KeyPress(juce::KeyPress::returnKey));
        window->addButton("Cancel", 0, juce::KeyPress(juce::KeyPress::escapeKey));
        juce::Component::SafePointer<TimelineCanvas> safe(this);
        window->enterModalState(true, juce::ModalCallbackFunction::create([safe, window, ids, scope](int result) {
            if (!safe || result != 1 || scope != safe->controller.document().identityScope) return;
            const auto integer = [&](const char* key) -> std::optional<int> {
                const auto text = window->getTextEditorContents(key).trim().toStdString();
                int n{};
                const auto parsed = std::from_chars(text.data(), text.data() + text.size(), n);
                if (parsed.ec != std::errc{} || parsed.ptr != text.data() + text.size()) return std::nullopt;
                return n;
            };
            const auto semitones = integer("semitones"), cents = integer("cents");
            if (!semitones || !cents || !timeline::validClipPitch(*semitones, *cents)) {
                safe->say("Use whole numbers within 24 semitones and 100 cents.");
                return;
            }
            safe->clipCommand(command::SetSongClipPitch{ids, *semitones, *cents}, "Change audio clip pitch");
        }), true);
    }

    // The clipboard is shared by every timeline. It also remembers which tracks and scenes (by identity, not
    // position) its rows and sources meant, so a paste after tracks or scenes were deleted or reordered still
    // lands on the right ones and skips the clips whose track or scene is gone.
    static timeline::Clipboard& clipboard() { static timeline::Clipboard shared; return shared; }
    struct ClipboardOrigin {
        std::uint32_t scope{};
        std::vector<TrackId> tracks;
        std::vector<std::uint32_t> scenes;
        // Placement clips as they were copied, so a paste can bring back one that was cut (and so is gone).
        std::map<std::uint64_t, std::pair<std::shared_ptr<const PianoRollPattern>, juce::String>> placements;
        std::vector<song_clip::CopiedAutomation> automation;
    };
    static ClipboardOrigin& clipboardOrigin() { static ClipboardOrigin origin; return origin; }
    void remember(const timeline::Ids& ids) {
        clipboard() = committed().copy(ids);
        auto& origin = clipboardOrigin();
        origin = {};
        origin.scope = controller.document().identityScope;
        if (automationFollowsClips) origin.automation = song_clip::copyClipAutomation(controller.document(), ids);
        for (int t = 0; t < controller.document().trackCount(); ++t) origin.tracks.push_back(controller.document().trackId(TrackRole::session, t));
        for (const auto& scene : controller.document().scenes) origin.scenes.push_back(scene.id);
        const auto& d = controller.document();
        for (const auto& r : clipboard().regions)
            if (r.ownsClip()) origin.placements[r.clip] = {d.contentOf(library::ClipId{r.clip}).pattern, d.placementName(r.clip)};
    }
    timeline::Clipboard pastable(std::int64_t* discardedLead = nullptr) const {
        const auto& origin = clipboardOrigin();
        const auto& d = controller.document();
        timeline::Clipboard clip;
        if (origin.scope != d.identityScope) return clip;
        for (auto r : clipboard().regions) {
            if (r.isPattern()) {
                if (r.rackClip == 0) continue; // Clipboard content always comes from an identity-bound document.
                const bool sameDocument = origin.scope == d.identityScope;
                const int source = controller.rackPatternForClip(r.rackClip);
                if (!sameDocument || source < 0) continue;
                r.source = source;
            } else if (r.ownsClip()) {
                if (r.row < 0 || r.row >= static_cast<int>(origin.tracks.size()) || origin.placements.count(r.clip) == 0) continue;
                const int track = d.trackSlot(origin.tracks[static_cast<std::size_t>(r.row)], TrackRole::session);
                if (track < 0) continue;
                r.row = track;
            } else {
                if (r.row < 0 || r.row >= static_cast<int>(origin.tracks.size()) || r.source < 0 || r.source >= static_cast<int>(origin.scenes.size())) continue;
                const int track = d.trackSlot(origin.tracks[static_cast<std::size_t>(r.row)], TrackRole::session);
                const auto scene = std::find_if(d.scenes.begin(), d.scenes.end(), [&](const auto& s) { return s.id == origin.scenes[static_cast<std::size_t>(r.source)]; });
                if (track < 0 || scene == d.scenes.end()) continue;
                r.row = track;
                r.source = static_cast<int>(scene - d.scenes.begin());
            }
            clip.regions.push_back(r);
        }
        std::int64_t first = timeline::maxLength;
        for (const auto& r : clip.regions) first = std::min(first, r.start);
        if (discardedLead && !clip.empty()) *discardedLead = first;
        for (auto& r : clip.regions) r.start -= first;   // starts are relative to the earliest clip left
        return clip;
    }
    bool dragging() const noexcept { return drag.kind != DragKind::none && drag.active; }

    // ---- hit testing ---------------------------------------------------------------------------------------------------
    Hit hitTest(juce::Point<int> p) const {
        Hit hit;
        if (p.y < topHeight) {
            if (p.x < headerWidth) { hit.zone = Zone::corner; return hit; }
            if (p.y < markerStripHeight) {
                hit.zone = Zone::markerStrip;
                const auto& markers = shown().markers;
                for (auto it = markers.rbegin(); it != markers.rend(); ++it)
                    if (markerBounds(*it).expanded(2.0f, 0.0f).contains(p.toFloat())) { hit.marker = it->id; break; }
                return hit;
            }
            if (p.y < markerStripHeight + loopStripHeight) {
                hit.zone = Zone::loopStrip;
                const auto loop = loopBounds();
                const float x = static_cast<float>(p.x);
                if (std::abs(x - loop.getX()) <= edgeGrab) hit.loopPart = Hit::LoopPart::start;
                else if (std::abs(x - loop.getRight()) <= edgeGrab) hit.loopPart = Hit::LoopPart::end;
                else if (x > loop.getX() && x < loop.getRight()) hit.loopPart = Hit::LoopPart::body;
                return hit;
            }
            if (p.y >= chordTop) {
                hit.zone = Zone::chordStrip;
                for (const auto& c : shown().chords) if (chordBounds(c).contains(p.toFloat())) { hit.chord = c.id; break; }
                return hit;
            }
            if (p.y >= sectionTop) {
                hit.zone = Zone::sectionStrip;
                for (const auto& s : shown().sections) if (sectionBounds(s).contains(p.toFloat())) { hit.section = s.id; break; }
                return hit;
            }
            hit.zone = Zone::ruler;
            for (auto it = shown().meterChanges.rbegin(); it != shown().meterChanges.rend(); ++it)
                if (meterBounds(*it).expanded(2.0f, 1.0f).contains(p.toFloat())) { hit.meterBar = it->bar; return hit; }
            const auto& changes = shown().tempoChanges;
            for (auto it = changes.rbegin(); it != changes.rend(); ++it)
                if (tempoBounds(*it).expanded(3.0f, 2.0f).contains(p.toFloat())) { hit.tempo = it->tick; break; }
            return hit;
        }
        hit.displayRow = displayRowAt(p.y);
        if (const int below = hit.displayRow >= 0 ? p.y - rowTop(hit.displayRow) - rowHeightAt(hit.displayRow) : -1; below >= 0) {
            // Under the row: take lanes, then inactive playlist lanes (header labels or across the lanes).
            const int row = timelineRow(hit.displayRow);
            int offset = below - automationHeightAt(hit.displayRow);
            if (offset < 0) return hit;
            const int takes = takeLaneCount(row);
            if (offset < takes * takeLaneHeight) {
                const auto list = takesOf(row);
                const int lane = offset / takeLaneHeight;
                if (lane < static_cast<int>(list.size())) { hit.zone = Zone::take; hit.take = list[static_cast<std::size_t>(lane)]->id; hit.takeLane = lane; }
                return hit;
            }
            offset -= takes * takeLaneHeight;
            const int plays = playlistLaneCount(row);
            if (plays == 0 || offset >= plays * playlistLaneHeight) return hit;
            const auto list = committed().parkedPlaylistsOf(row);
            const int lane = offset / playlistLaneHeight;
            if (lane < static_cast<int>(list.size())) {
                hit.zone = Zone::playlist; hit.playlist = list[static_cast<std::size_t>(lane)]->id; hit.playlistLane = lane;
                hit.playlistNumber = playlistNumberOf(row, hit.playlist);
            }
            return hit;
        }
        if (p.x < headerWidth) { hit.zone = hit.displayRow >= 0 ? Zone::header : Zone::none; return hit; }
        if (hit.displayRow < 0) return hit;
        hit.zone = Zone::lane;
        const int row = timelineRow(hit.displayRow);
        const auto& regions = shown().regions;
        for (auto it = regions.rbegin(); it != regions.rend(); ++it) {
            if (it->row != row) continue;
            const auto box = regionBounds(*it);
            if (!box.contains(p.toFloat())) continue;
            hit.zone = Zone::region; hit.region = it->id;
            if (!it->warp.empty() && p.y >= box.getBottom()-12) {
                for (std::size_t m=0;m<it->warp.size();++m)
                    if (std::abs(p.x-xForTick(static_cast<double>(it->start+it->warp[m].tick-it->offset))) <= edgeGrab) {hit.warp=static_cast<int>(m);return hit;}
            }
            if (isAudioRegion(*it) && box.getWidth() >= edgeGrab * 4.0f && static_cast<float>(p.y) - box.getY() <= fadeHandleHeight) {
                const auto handles = fadeHandles(*it, box);
                const float x = static_cast<float>(p.x);
                // Nearest wins, so the two can be told apart when they meet.
                const float toIn = std::abs(x - handles.first), toOut = std::abs(x - handles.second);
                if (std::min(toIn, toOut) <= edgeGrab) { hit.fade = toIn <= toOut ? Edge::left : Edge::right; break; }
            }
            if (box.getWidth() >= edgeGrab * 3.0f) {
                if (p.x - box.getX() <= edgeGrab) hit.edge = Edge::left;
                else if (box.getRight() - p.x <= edgeGrab) hit.edge = Edge::right;
            }
            break;
        }
        return hit;
    }

    // ---- painting ------------------------------------------------------------------------------------------------------------
    void paint(juce::Graphics& g) override {
        namespace col = ui::colours;
        g.fillAll(col::surface);
        const auto& t = shown();
        const auto lanes = juce::Rectangle<int>(headerWidth, topHeight, getWidth() - headerWidth, getHeight() - topHeight);
        {
            juce::Graphics::ScopedSaveState state(g);
            g.reduceClipRegion(lanes);
            paintLanes(g, t, lanes);
        }
        // A repaint of the headers may follow a row change no other path reports; the buttons are moved after it.
        if (g.getClipBounds().getX() < headerWidth) triggerAsyncUpdate();
        paintHeader(g);
        paintTop(g, t);
    }
    void resized() override {
        scrollX = std::clamp(scrollX, 0.0, maxScrollTicks());
        scrollYpx = std::clamp(scrollYpx, 0, maxScrollY());
        notifyView();
    }

    // ---- mouse ---------------------------------------------------------------------------------------------------------------------
    void mouseMove(const juce::MouseEvent& e) override {
        const auto hit = hitTest(e.getPosition());
        auto cursorType = juce::MouseCursor::NormalCursor;
        if (hit.zone == Zone::region && (hit.warp >= 0 || hit.edge != Edge::none || hit.fade != Edge::none)) cursorType = juce::MouseCursor::LeftRightResizeCursor;
        else if (hit.zone == Zone::region && e.mods.isAltDown() && !e.mods.isShiftDown() && !e.mods.isCommandDown()) {
            if (const auto* r = committed().find(hit.region); r != nullptr && isAudioRegion(*r))
                cursorType = juce::MouseCursor::LeftRightResizeCursor;
        }
        else if (hit.zone == Zone::loopStrip && (hit.loopPart == Hit::LoopPart::start || hit.loopPart == Hit::LoopPart::end)) cursorType = juce::MouseCursor::LeftRightResizeCursor;
        else if (hit.zone == Zone::markerStrip && hit.marker != 0) cursorType = juce::MouseCursor::PointingHandCursor;
        else if (hit.zone == Zone::ruler && hit.tempo >= 0) cursorType = juce::MouseCursor::PointingHandCursor;
        else if (hit.zone == Zone::take && e.x >= headerWidth) cursorType = juce::MouseCursor::IBeamCursor;   // drag across a take to comp that range
        setMouseCursor(cursorType);
    }
    void mouseDown(const juce::MouseEvent& e) override {
        if (isShowing()) grabKeyboardFocus();
        beginDragAutoRepeat(30);
        drag = {};
        const auto hit = hitTest(e.getPosition());
        const bool bypass = e.mods.isAltDown();
        const bool extend = e.mods.isShiftDown() || e.mods.isCommandDown();
        drag.origin = e.getPosition();
        drag.anchorTick = tickAtX(static_cast<double>(e.x));
        drag.mods = e.mods;
        if (envelopeMouseDown(e)) return;
        if (e.mods.isPopupMenu()) { rightClick(hit, e); drag = {}; return; }
        if (timeSelection) { timeSelection.reset(); repaint(); }
        if (hit.displayRow >= 0 && hit.zone != Zone::header) setFocusRow(timelineRow(hit.displayRow));

        switch (hit.zone) {
        case Zone::header:
            if (hit.displayRow >= 0) {
                const int row = timelineRow(hit.displayRow);
                if (!timeline::isPatternRow(row) && isFolderLead(row) && folderToggleRect(hit.displayRow).expanded(2).contains(e.getPosition())) { toggleFolder(row); break; }
                if (!timeline::isPatternRow(row) && armRect(hit.displayRow).expanded(2).contains(e.getPosition())) { toggleArm(row); break; }
                if (!takesOf(row).empty() && takeLanesButtonRect(hit.displayRow).expanded(2).contains(e.getPosition())) { toggleTakeLanes(row); break; }
                if ((!committed().versionsOf(row).empty() || playlistLanesShown(row))
                    && playlistLanesButtonRect(hit.displayRow).expanded(2).contains(e.getPosition())) { togglePlaylistLanes(row); break; }
                setFocusRow(row); scrollRowIntoView(focus);
            }
            break;
        case Zone::ruler:
            if (e.mods.isShiftDown()) {
                clearSelection();
                drag.kind = DragKind::timeRange;
                drag.newAnchor = std::min(snapTick(drag.anchorTick, bypass), committed().length());
                break;
            }
            // PARITY-24 part 4: Ctrl/Cmd-drag draws a tempo ramp.
            if (e.mods.isCommandDown()) {
                drag.kind = DragKind::ramp;
                drag.newAnchor = std::min(snapTick(drag.anchorTick, bypass), committed().length());
                break;
            }
            if (hit.tempo >= 0) {
                drag.kind = DragKind::tempo; drag.newAnchor = hit.tempo;
                drag.grabOffset = static_cast<double>(hit.tempo) - drag.anchorTick;
                drag.base = baseTimeline();
                break;
            }
            drag.kind = DragKind::scrub; drag.active = true;
            setCursor(snapTick(drag.anchorTick, bypass));
            break;
        case Zone::chordStrip:
            if (const auto* c = committed().findChord(hit.chord)) setCursor(c->start);
            break;
        case Zone::sectionStrip:
            if (const auto* s = committed().findSection(hit.section)) setCursor(s->start);
            break;
        case Zone::markerStrip:
            if (hit.marker != 0) {
                selected.clear(); selectedMarker = hit.marker; stateChanged();
                const auto* m = markerById(hit.marker);
                drag.kind = DragKind::marker; drag.grabbed = hit.marker;
                drag.grabOffset = m != nullptr ? static_cast<double>(m->tick) - drag.anchorTick : 0.0;
                drag.base = baseTimeline();
                repaint();
            } else {
                drag.kind = DragKind::scrub; drag.active = true;
                setCursor(snapTick(drag.anchorTick, bypass));
            }
            break;
        case Zone::loopStrip: {
            drag.base = baseTimeline();
            const auto& t = committed();
            if (hit.loopPart == Hit::LoopPart::start) { drag.kind = DragKind::loopStart; }
            else if (hit.loopPart == Hit::LoopPart::end) { drag.kind = DragKind::loopEnd; }
            else if (hit.loopPart == Hit::LoopPart::body) { drag.kind = DragKind::loopMove; drag.grabOffset = static_cast<double>(t.loopStart) - drag.anchorTick; }
            else { drag.kind = DragKind::loopNew; drag.newAnchor = std::min(snapTick(drag.anchorTick, bypass), t.length()); }
            break;
        }
        case Zone::region: {
            const auto* r = committed().find(hit.region);
            if (r == nullptr) break;
            if (hit.warp >= 0) {
                if (controller.isBusy()) break;
                setSelection({hit.region}); drag.kind=DragKind::warp; drag.grabbed=hit.region; drag.warpIndex=static_cast<std::size_t>(hit.warp);
                drag.base=baseTimeline(); break;
            }
            const bool wasSelected = isSelected(hit.region);
            if (hit.fade != Edge::none && !extend) {
                if (!wasSelected || selected.size() > 1) setSelection({hit.region});
                drag.kind = hit.fade == Edge::left ? DragKind::fadeIn : DragKind::fadeOut;
                drag.grabbed = hit.region; drag.base = baseTimeline();
                break;
            }
            // Shift on an audio clip's right edge stretches its audio instead of trimming it.
            const bool stretching = hit.edge == Edge::right && e.mods.isShiftDown() && !e.mods.isCommandDown() && isAudioRegion(*r);
            if (hit.edge != Edge::none && (!extend || stretching)) {
                // Resizing is about one clip: select just it.
                if (!wasSelected || selected.size() > 1) setSelection({hit.region});
                drag.kind = stretching ? DragKind::stretch : hit.edge == Edge::left ? DragKind::trimStart : DragKind::trimEnd;
                drag.grabbed = hit.region; drag.base = baseTimeline();
                drag.edgeTick = hit.edge == Edge::left ? r->start : r->end();
                drag.grabOffset = static_cast<double>(drag.edgeTick) - drag.anchorTick;
                break;
            }
            // Alt on an audio body slips the source; edges and fade handles keep
            // their existing gestures. Other modifier combinations keep selection/copy.
            if (bypass && !extend && isAudioRegion(*r)) {
                if (!wasSelected) setSelection({hit.region});
                drag.kind = DragKind::slip;
                drag.grabbed = hit.region; drag.base = baseTimeline();
                for (const auto id : selected)
                    if (const auto* item = committed().find(id); item != nullptr && isAudioRegion(*item)) drag.ids.push_back(id);
                break;
            }
            if (e.mods.isShiftDown()) {
                timeline::Ids ids = selected;
                const auto group = committed().expandGroups({hit.region});
                if (wasSelected) std::erase_if(ids, [&](std::uint32_t id) { return timeline::contains(group, id); });
                else for (const auto id : group) if (!timeline::contains(ids, id)) ids.push_back(id);
                selected = ids; selectedMarker = 0; stateChanged();
                if (wasSelected) break;   // it was just deselected: nothing to drag
            } else if (e.mods.isCommandDown()) {
                // Ctrl-click toggles; Ctrl-drag copies what is dragged. Which of the two it is is known on release.
                drag.pendingToggle = hit.region; drag.wasSelected = wasSelected;
            } else if (!wasSelected) {
                setSelection({hit.region});
            } else if (selected.size() > 1) {
                drag.collapseOnClick = true;   // a plain click on one of several selected clips picks just that one, on release
            }
            drag.kind = e.mods.isCommandDown() ? DragKind::copy : DragKind::move;
            drag.grabbed = hit.region; drag.base = baseTimeline();
            drag.grabOffset = static_cast<double>(r->start) - drag.anchorTick;
            drag.ids = e.mods.isCommandDown() && !wasSelected ? committed().expandGroups({hit.region}) : selected;
            break;
        }
        case Zone::lane:
            drag.kind = DragKind::marquee; drag.additive = extend; drag.previousSelection = selected;
            drag.emptyRow = timelineRow(hit.displayRow);
            break;
        case Zone::take:
            // A click picks the take; a drag across it comps that range (on release, one undo step).
            selectTake(hit.take);
            if (e.x >= headerWidth) { drag.kind = DragKind::comp; drag.grabbed = hit.take; drag.base = baseTimeline(); }
            break;
        case Zone::playlist:
            // A drag across an inactive playlist comps that range into the active arrangement.
            if (e.x >= headerWidth && hit.playlistNumber > 0) {
                drag.kind = DragKind::compPlaylist; drag.grabbed = hit.playlist; drag.emptyRow = timelineRow(hit.displayRow);
                drag.warpIndex = static_cast<std::size_t>(hit.playlistNumber); drag.base = baseTimeline();
            }
            break;
        default: break;
        }
    }
    void mouseDrag(const juce::MouseEvent& e) override {
        if (drag.kind == DragKind::none) return;
        const auto pos = e.getPosition();
        if (!drag.active) {
            if (std::abs(pos.x - drag.origin.x) < dragThreshold && std::abs(pos.y - drag.origin.y) < dragThreshold) return;
            if (drag.kind != DragKind::scrub) drag.active = true;
            if (drag.kind == DragKind::copy && !drag.wasSelected) { selected = drag.ids; selectedMarker = 0; stateChanged(); }
        }
        autoScroll(pos.x);
        const bool bypass = e.mods.isAltDown();
        const double tickNow = tickAtX(static_cast<double>(pos.x));
        switch (drag.kind) {
        case DragKind::envelope: envelopeMouseDrag(e); break;
        case DragKind::warp: {
            const auto* r=drag.base->find(drag.grabbed); if(!r)break;
            const auto id=drag.grabbed;const auto index=drag.warpIndex;
            const auto tick=std::clamp<std::int64_t>(r->offset+snapTick(tickNow,bypass)-r->start,0,timeline::maxLength);
            drag.label="Move warp marker";
            drag.apply=[=](auto& t){return t.moveWarpMarker(id,index,tick);};
            drag.change=command::MoveSongWarpMarker{id,static_cast<int>(index),tick};updatePreview();break;
        }
        case DragKind::scrub: setCursor(snapTick(tickNow, bypass)); break;
        case DragKind::ramp: {
            // Along the ruler for the range; up or down for the end tempo, one BPM a pixel.
            const auto other = std::min(snapTick(tickNow, bypass), committed().length());
            drag.fromTick = std::min(drag.newAnchor, other);
            drag.toTick = std::max(drag.newAnchor, other);
            drag.rampStart = controller.songTempo().tempoAt(static_cast<double>(drag.fromTick));
            const int rise = drag.origin.y - pos.y;
            drag.rampEnd = rise == 0 ? 0.0 : std::clamp(std::round(drag.rampStart) + rise, timeline::minTempo, timeline::maxTempo);
            repaint();
            break;
        }
        case DragKind::timeRange: {
            const auto end = std::min(snapTick(tickNow, bypass), committed().length());
            if (end == drag.newAnchor) timeSelection.reset();
            else timeSelection = {std::min(drag.newAnchor, end), std::max(drag.newAnchor, end)};
            repaint();
            break;
        }
        case DragKind::slip: {
            // Relative to the original press, never the previous preview. Right
            // reveals later source audio. Alt slips freely at integer-tick resolution.
            const auto delta = static_cast<std::int64_t>(std::llround(tickNow - drag.anchorTick));
            const auto ids = drag.ids;
            drag.label = ids.size() == 1 ? "Slip audio clip" : "Slip audio clips";
            drag.apply = [=](timeline::Timeline& t) { return t.slip(ids, delta); };
            drag.change = command::SlipSongClips{ids, delta};
            updatePreview(); break;
        }
        case DragKind::move: case DragKind::copy: {
            const auto* grabbed = drag.base->find(drag.grabbed);
            if (grabbed == nullptr) break;
            const auto newStart = snapTick(tickNow + drag.grabOffset, bypass);
            const auto delta = newStart - grabbed->start;
            const int rows = timeline::isPatternRow(grabbed->row) ? static_cast<int>(std::lround(static_cast<double>(pos.y - drag.origin.y) / rowPx)) : 0;
            const auto ids = drag.ids;
            if (drag.kind == DragKind::move) {
                drag.label = ids.size() == 1 ? "Move clip" : "Move clips";
                drag.apply = [=](timeline::Timeline& t) { return t.move(ids, delta, rows); };
                drag.change = command::MoveSongClips{ids, delta, rows, automationFollowsClips};
            } else {
                const auto clip = drag.base->copy(ids);
                std::int64_t first = timeline::maxLength;
                for (const auto id : ids) if (const auto* r = drag.base->find(id)) first = std::min(first, r->start);
                int firstLane = timeline::rowCount;
                for (const auto& r : clip.regions) if (r.isPattern()) firstLane = std::min(firstLane, r.row);
                const int laneDelta = firstLane < timeline::rowCount ? std::clamp(rows, timeline::rackRowBase - firstLane, timeline::rowCount - 1 - firstLane) : 0;
                const auto at = std::max<std::int64_t>(0, first + delta);
                drag.label = ids.size() == 1 ? "Copy clip" : "Copy clips";
                drag.apply = [=](timeline::Timeline& t) { return t.paste(clip, at, laneDelta); };
                drag.change = command::CopySongClips{ids, at - first, laneDelta, automationFollowsClips};
            }
            updatePreview(); break;
        }
        case DragKind::trimStart: case DragKind::trimEnd: {
            const auto id = drag.grabbed;
            const auto edgeNow = snapTick(tickNow + drag.grabOffset, bypass);
            drag.label = drag.kind == DragKind::trimStart ? "Trim clip start" : "Resize clip";
            if (drag.kind == DragKind::trimStart) { drag.apply = [=](timeline::Timeline& t) { return t.trimStart(id, edgeNow); }; drag.change = command::TrimSongClipStart{id, edgeNow, automationFollowsClips}; }
            else { drag.apply = [=](timeline::Timeline& t) { return t.trimEnd(id, edgeNow); }; drag.change = command::TrimSongClipEnd{id, edgeNow, automationFollowsClips}; }
            updatePreview(); break;
        }
        case DragKind::stretch: {
            const auto id = drag.grabbed;
            const auto edgeNow = snapTick(tickNow + drag.grabOffset, bypass);
            drag.label = "Stretch clip";
            drag.apply = [=](timeline::Timeline& t) { return t.stretch(id, edgeNow); }; drag.change = command::StretchSongClip{id, edgeNow};
            updatePreview(); break;
        }
        case DragKind::fadeIn: case DragKind::fadeOut: {
            const auto* r = drag.base->find(drag.grabbed);
            if (r == nullptr) break;
            const auto id = drag.grabbed;
            const auto at = std::clamp<std::int64_t>(snapTick(tickNow, bypass), r->start, r->end());
            if (drag.kind == DragKind::fadeIn) {
                const auto ticks = at - r->start;
                drag.label = r->crossfade > 0 ? "Crossfade" : "Fade in";
                drag.apply = [=](timeline::Timeline& t) { return t.setFadeIn(id, ticks); };
                drag.change = command::SetSongClipFadeIn{id, ticks};
            } else {
                const auto ticks = r->end() - at;
                drag.label = "Fade out";
                drag.apply = [=](timeline::Timeline& t) { return t.setFadeOut(id, ticks); };
                drag.change = command::SetSongClipFadeOut{id, ticks};
            }
            updatePreview(); break;
        }
        case DragKind::marker: {
            const auto id = drag.grabbed;
            const auto to = snapTick(tickNow + drag.grabOffset, bypass);
            drag.label = "Move marker";
            drag.toTick = to;
            drag.apply = [=](timeline::Timeline& t) { return t.moveMarker(id, to); };
            updatePreview(); break;
        }
        case DragKind::tempo: {
            const auto from = drag.newAnchor;
            const auto to = snapTick(tickNow + drag.grabOffset, bypass);
            drag.label = "Move tempo change";
            drag.tempoTo = to;
            drag.apply = [=](timeline::Timeline& t) { return to != from && t.moveTempoChange(from, to); };
            updatePreview(); break;
        }
        case DragKind::loopNew: case DragKind::loopStart: case DragKind::loopEnd: case DragKind::loopMove: {
            const auto& base = *drag.base;
            const auto snapped = std::min(snapTick(tickNow, bypass), base.length());   // the loop stays inside the song
            std::int64_t from = base.loopStart, to = base.loopEnd;
            if (drag.kind == DragKind::loopNew) { from = std::min(drag.newAnchor, snapped); to = std::max(drag.newAnchor, snapped); }
            else if (drag.kind == DragKind::loopStart) from = std::min(snapped, base.loopEnd - timeline::ticksPerStep);
            else if (drag.kind == DragKind::loopEnd) to = std::max(snapped, base.loopStart + timeline::ticksPerStep);
            else {
                const auto length = base.loopEnd - base.loopStart;
                from = std::clamp<std::int64_t>(snapTick(tickNow + drag.grabOffset, bypass), 0, base.length() - length); to = from + length;
            }
            if (to - from < timeline::ticksPerStep) break;
            drag.label = "Set loop";
            drag.fromTick = from; drag.toTick = to;
            drag.apply = [=](timeline::Timeline& t) { const bool a = t.setLoop(from, to); const bool b = t.setLoopEnabled(true); return a || b; };
            updatePreview(); break;
        }
        case DragKind::marquee: {
            drag.marquee = juce::Rectangle<int>::leftTopRightBottom(std::min(drag.origin.x, pos.x), std::min(drag.origin.y, pos.y),
                                                                     std::max(drag.origin.x, pos.x), std::max(drag.origin.y, pos.y));
            const auto in = marqueeHits(drag.marquee);
            timeline::Ids next = drag.additive ? drag.previousSelection : timeline::Ids{};
            for (const auto id : in) if (!timeline::contains(next, id)) next.push_back(id);
            selected = committed().expandGroups(next); selectedMarker = 0;
            repaint(); break;
        }
        case DragKind::comp: {
            const auto* take = takeById(drag.grabbed);
            if (take == nullptr) break;
            auto from = snapTick(drag.anchorTick, bypass), to = snapTick(tickNow, bypass);
            if (to < from) std::swap(from, to);
            from = std::clamp(from, take->start, take->end()); to = std::clamp(to, take->start, take->end());
            drag.newAnchor = from; drag.edgeTick = to;
            if (to <= from) { drag.apply = nullptr; preview.reset(); repaint(); break; }
            const auto id = drag.grabbed;
            drag.label = "Comp recording take";
            drag.apply = [=](timeline::Timeline& t) { return t.compTake(id, from, to); };
            updatePreview(); break;
        }
        case DragKind::compPlaylist: {
            const int track = drag.emptyRow, number = static_cast<int>(drag.warpIndex);
            if (number < 1) break;
            auto from = snapTick(drag.anchorTick, bypass), to = snapTick(tickNow, bypass);
            if (to < from) std::swap(from, to);
            from = std::max<std::int64_t>(0, from); to = std::min(to, committed().length());
            drag.newAnchor = from; drag.edgeTick = to;
            if (to <= from) { drag.apply = nullptr; preview.reset(); repaint(); break; }
            drag.label = "Comp track playlist";
            drag.apply = [=](timeline::Timeline& t) { return t.compPlaylist(track, number, from, to); };
            drag.change = command::CompTrackPlaylist{track, number, from, to};
            updatePreview(); break;
        }
        default: break;
        }
    }
    void mouseUp(const juce::MouseEvent& e) override {
        const auto kind = drag.kind;
        const bool active = drag.active;
        const bool bypass = e.mods.isAltDown();
        auto finished = std::move(drag);
        drag = {};
        const bool hadPreview = preview.has_value();
        preview.reset();
        switch (kind) {
        case DragKind::move: case DragKind::copy: case DragKind::slip: case DragKind::trimStart: case DragKind::trimEnd:
        case DragKind::stretch: case DragKind::warp: case DragKind::fadeIn: case DragKind::fadeOut: case DragKind::envelope:
            if (active && finished.apply) {
                // Clip and warp marker drags run their command.
                bool done = false, said = false;
                const auto before = clipIds();
                if (finished.change) { const auto r = clipCommand(*finished.change, finished.label); done = r.changed; said = !r.ok; }
                if (done && kind == DragKind::copy) { selected = clipsSince(before); stateChanged(); }
                if (!done && !said && hadPreview && !controller.isBusy()) say("That does not fit there.");
            } else if (!active) {
                if (kind == DragKind::copy && finished.pendingToggle != 0) {
                    // A Ctrl-click adds a clip to the selection, or takes it out if it was in.
                    const auto group = committed().expandGroups({finished.pendingToggle});
                    if (finished.wasSelected) std::erase_if(selected, [&](std::uint32_t id) { return timeline::contains(group, id); });
                    else for (const auto id : group) if (!isSelected(id)) selected.push_back(id);
                    selectedMarker = 0;
                    stateChanged();
                } else if (kind == DragKind::move && finished.collapseOnClick) {
                    setSelection({finished.grabbed});
                }
            }
            break;
        case DragKind::marker:
            if (active && finished.apply) {
                if (const auto done = songCommand(command::MoveSongMarker{finished.grabbed, finished.toTick}); done.ok && !done.changed && hadPreview) say("That does not fit there.");
            } else if (!active && finished.grabbed != 0) {
                if (const auto* m = markerById(finished.grabbed)) setCursor(m->tick);   // a click on a marker jumps there
            }
            break;
        case DragKind::loopNew: case DragKind::loopStart: case DragKind::loopEnd: case DragKind::loopMove:
            // A click on the loop strip with no drag changes nothing.
            if (active && finished.apply)
                if (const auto done = songCommand(command::SetSongLoop{finished.fromTick, finished.toTick, true}); done.ok && !done.changed && hadPreview) say("That does not fit there.");
            break;
        case DragKind::marquee:
            if (!active) {
                // A click on an empty spot: it deselects, and puts the play position there.
                if (!finished.additive) { selected.clear(); selectedMarker = 0; stateChanged(); }
                setCursor(snapTick(finished.anchorTick, bypass));
            } else stateChanged();
            break;
        case DragKind::ramp:
            if (!active) setCursor(finished.newAnchor);   // a Ctrl-click moves the play position, as any click on the ruler does
            else if (finished.fromTick <= 0) say("A tempo ramp cannot start at the very start of the song.");
            else if (finished.toTick <= finished.fromTick) say("Drag along the ruler to where the ramp ends.");
            else if (finished.rampEnd == 0.0) say("Drag up or down to set the tempo the ramp ends on.");
            else applyTempoRamp(finished.fromTick, finished.toTick, finished.rampStart, finished.rampEnd, tempo_ramp::Shape::straight);
            repaint();
            break;
        case DragKind::tempo:
            if (active && finished.apply) {
                if (const auto done = songCommand(command::MoveTempoChange{finished.newAnchor, finished.tempoTo}); done.ok && !done.changed && hadPreview) say("A tempo change cannot go there.");
            } else if (!active) setCursor(finished.newAnchor);   // a click on a tempo change plays from there
            break;
        case DragKind::comp:
            if (active && finished.apply) {
                compFromTake(finished.grabbed, finished.newAnchor, finished.edgeTick);   // a refusal says why
            } else if (!active) setCursor(snapTick(finished.anchorTick, bypass));   // a click: the take is picked, and plays from there
            break;
        case DragKind::compPlaylist:
            if (active && finished.apply) {
                compFromPlaylist(finished.emptyRow, static_cast<int>(finished.warpIndex), finished.newAnchor, finished.edgeTick);
            } else if (!active) setCursor(snapTick(finished.anchorTick, bypass));
            break;
        default: break;
        }
        repaint();
    }
    void mouseDoubleClick(const juce::MouseEvent& e) override {
        const auto hit = hitTest(e.getPosition());
        const bool bypass = e.mods.isAltDown();
        const auto tick = snapTick(tickAtX(static_cast<double>(e.x)), bypass);
        if (hit.zone == Zone::region) {
            if (const auto* r = committed().find(hit.region); r != nullptr) openRegion(*r);
        } else if (hit.zone == Zone::lane && hit.displayRow >= 0) {
            placeDefault(timelineRow(hit.displayRow), tick);
        } else if (hit.zone == Zone::markerStrip) {
            if (hit.marker != 0) renameMarker(hit.marker);
            else { setCursor(tick, false); addMarkerAtCursor(); }
        } else if (hit.zone == Zone::ruler && hit.meterBar >= 0) {
            askMeter(hit.meterBar);
        } else if (hit.zone == Zone::ruler) {
            askTempo(hit.tempo >= 0 ? hit.tempo : tick);   // a tempo change, or a new one where the pointer is
        } else if (hit.zone == Zone::loopStrip) {
            // Double-click: loop the bar under the pointer.
            const auto bar = committed().meterMap().barAt(std::max(0.0, tickAtX(static_cast<double>(e.x))));
            setLoopRange(bar.start, bar.start + bar.meter.barTicks());
        }
    }
    void mouseWheelMove(const juce::MouseEvent& e, const juce::MouseWheelDetails& wheel) override {
        const float dy = wheel.isReversed ? -wheel.deltaY : wheel.deltaY;
        if (e.mods.isCommandDown() && e.mods.isAltDown()) {   // only the track under the pointer
            if (const int row = displayRowAt(e.y); row >= 0 && row < trackCount()) setTrackRowHeight(row, trackRowHeight(row) + juce::roundToInt(dy * 12.0f));
            return;
        }
        if (e.mods.isCommandDown() && e.mods.isShiftDown()) { setRowHeight(rowPx + juce::roundToInt(dy * 12.0f)); return; }
        if (e.mods.isCommandDown()) { zoomBy(std::pow(1.6, static_cast<double>(dy) * 2.0), e.x); return; }
        if (e.mods.isShiftDown() || wheel.deltaX != 0.0f) {
            const double amount = wheel.deltaX != 0.0f ? static_cast<double>(wheel.deltaX) : static_cast<double>(dy);
            setScrollTicks(scrollX - amount * 400.0 / ppt);
            return;
        }
        setScrollY(scrollYpx - juce::roundToInt(dy * 480.0f));
    }
    void mouseMagnify(const juce::MouseEvent& e, float scale) override { zoomBy(static_cast<double>(scale), e.x); }

    // ---- keys -----------------------------------------------------------------------------------------------------------------------------
    bool keyPressed(const juce::KeyPress& key) override {
        const auto mods = key.getModifiers();
        const int code = key.getKeyCode();
        const bool command = mods.isCommandDown(), shift = mods.isShiftDown();
        // UISCALE-10: the keymap names the command for a chord (S, M, L, K, Ctrl+C...), so a rebound key works here.
        // UISCALE-14: it is asked for the Song scope, so a chord an application command also holds is the
        // timeline's while the timeline has the keyboard. A chord with no Song command goes on to the window.
        if (const auto bound = keymap.commandFor(key, commands::Scope::song); bound.isNotEmpty() && songCommands.find(bound) != nullptr) {
            songCommands.runFromKey(bound);
            return true;
        }
        if (mods.isAltDown()) return false;
        const auto letter = juce::CharacterFunctions::toUpperCase(static_cast<juce::juce_wchar>(code));
        if (code == juce::KeyPress::escapeKey && controller.cancelWarpPreparation()) return true;
        if (code == juce::KeyPress::escapeKey && envelopeClip != 0) { envelopeClip = 0; say({}); repaint(); return true; }
        if (code == juce::KeyPress::escapeKey) {
            if (dragging()) { if (drag.kind == DragKind::timeRange) timeSelection.reset(); drag = {}; preview.reset(); repaint(); return true; }
            clearSelection(); return true;
        }
        if (code == juce::KeyPress::deleteKey || code == juce::KeyPress::backspaceKey) return deleteSelection() || !selected.empty();
        if (code == juce::KeyPress::spaceKey && !command) { if (onPlayToggle) onPlayToggle(); return true; }
        if (code == juce::KeyPress::homeKey) { setCursor(0); setScrollTicks(0); return true; }
        if (code == juce::KeyPress::endKey) { setCursor(committed().length()); return true; }
        if (code == juce::KeyPress::leftKey || code == juce::KeyPress::rightKey) {
            const int dir = code == juce::KeyPress::rightKey ? 1 : -1;
            if (command && shift) { jumpToAdjacentStart(committed().sections, dir > 0, "section"); return true; }
            if (command) { jumpToMarker(dir > 0); return true; }
            nudge(dir, shift); return true;
        }
        if (code == juce::KeyPress::upKey || code == juce::KeyPress::downKey) {
            if (command && shift) {
                jumpToAdjacentStart(committed().chords, code == juce::KeyPress::downKey, "chord");
                return true;
            }
            if (command) return false;
            moveSelectionLanes(code == juce::KeyPress::downKey ? 1 : -1); return true;
        }
        if (code == juce::KeyPress::pageDownKey || code == juce::KeyPress::pageUpKey) {
            setScrollTicks(scrollX + (code == juce::KeyPress::pageDownKey ? 1.0 : -1.0) * visibleTicks() * 0.9); return true;
        }
        if (command) {
            if (letter == 'J' && !shift) return consolidateSelection();
            if (code == '0' || code == juce::KeyPress::numberPad0) { zoomToFit(); return true; }
            if (isZoomIn(key)) { zoomBy(1.25); return true; }
            if (isZoomOut(key)) { zoomBy(0.8); return true; }
            return false;   // Ctrl+Z, Ctrl+S, Ctrl+O... belong to the window
        }
        if (isZoomIn(key)) { zoomBy(1.25); return true; }
        if (isZoomOut(key)) { zoomBy(0.8); return true; }
        return false;   // everything else (the rest of the typing piano, for one) is not ours
    }

    static bool isZoomIn(const juce::KeyPress& key) noexcept {
        const int c = key.getKeyCode();
        const auto t = key.getTextCharacter();
        return c == '=' || c == '+' || c == juce::KeyPress::numberPadAdd || t == '+' || t == '=';
    }
    static bool isZoomOut(const juce::KeyPress& key) noexcept {
        const int c = key.getKeyCode();
        const auto t = key.getTextCharacter();
        return c == '-' || c == '_' || c == juce::KeyPress::numberPadSubtract || t == '-' || t == '_';
    }

    // The regions inside a box, in canvas coordinates.
    timeline::Ids marqueeHits(juce::Rectangle<int> box) const {
        timeline::Ids ids;
        const int firstRow = displayRowAt(std::max(box.getY(), topHeight)), lastRow = displayRowAt(std::max(box.getBottom(), topHeight));
        const int rows = displayRowCount();
        const int lo = firstRow < 0 ? (box.getY() < topHeight ? 0 : rows) : firstRow;
        const int hi = lastRow < 0 ? (box.getBottom() >= getHeight() || box.getBottom() > topHeight ? rows - 1 : -1) : lastRow;
        const auto from = static_cast<std::int64_t>(std::floor(tickAtX(static_cast<double>(box.getX()))));
        const auto to = static_cast<std::int64_t>(std::ceil(tickAtX(static_cast<double>(box.getRight()))));
        for (int d = lo; d <= hi && d < rows; ++d) {
            const auto row = timelineRow(d);
            for (const auto& r : committed().regions)
                if (r.row == row && r.start < to && r.end() > from) ids.push_back(r.id);
        }
        return ids;
    }

private:
    std::unique_ptr<juce::FileChooser> videoDialog;   // PARITY-43
    std::uint32_t envelopeClip{};   // 0: no envelope is being edited
    timeline::ClipEnvelopeTarget envelopeTarget{};
    int envelopeController{1};
    enum class DragKind { envelope, stretch, warp, none, scrub, timeRange, move, copy, slip, trimStart, trimEnd, fadeIn, fadeOut, marker, tempo, ramp, loopNew, loopStart, loopEnd, loopMove, marquee, comp, compPlaylist };
    struct Drag {
        DragKind kind{DragKind::none};
        bool active{};
        std::size_t warpIndex{};   // also the envelope point being dragged
        std::vector<timeline::EnvelopePoint> envelope;
        std::int64_t tempoTo{};
        double rampStart{}, rampEnd{};   // a drawn tempo ramp's tempi; end 0 until dragged up or down
        std::int64_t fromTick{}, toTick{};   // a marker drag's target tick; a loop drag's range
        juce::Point<int> origin;
        juce::ModifierKeys mods;
        double anchorTick{}, grabOffset{};
        std::int64_t newAnchor{}, edgeTick{};
        std::uint32_t grabbed{}, pendingToggle{};
        bool wasSelected{}, additive{}, collapseOnClick{};
        int emptyRow{};
        timeline::Ids ids, previousSelection;
        std::optional<timeline::Timeline> base;
        std::function<bool(timeline::Timeline&)> apply;
        std::optional<command::Command> change;   // a clip drag's command, run on release (`apply` draws its preview)
        juce::String label;
        juce::Rectangle<int> marquee;
    };

    std::optional<timeline::Timeline> baseTimeline() const {
        auto t = committed();
        t.tempo = controller.document().bpm;
        return t;
    }
    void updatePreview() {
        if (!drag.base || !drag.apply) return;
        if (const auto edit = drag.change ? command::songClipEdit(*drag.change) : std::nullopt;
            edit && edit->followAutomation) {
            timeline::id_stream::Scope asking;
            preview = song_clip::outcome(controller.document(), *edit).next;
            repaint();
            return;
        }
        auto t = *drag.base;
        if (drag.apply(t) && t.valid(trackCount(), controller.document().sceneCount(), controller.channelRack().patternCount)) preview = std::move(t);
        else preview.reset();
        repaint();
    }
    // The Session tracks as a destination menu for chord MIDI, with ids from `base` (T2-04 arpeggio and bass styles).
    juce::PopupMenu styledDestinations(int base) {
        juce::PopupMenu tracks;
        for (int row = 0; row < controller.document().trackCount(); ++row)
            tracks.addItem(base + row, juce::String(row + 1) + ". " + laneName(row), !controller.isTrackFrozen(row) && controller.canEditMidiClips());
        return tracks;
    }
    void createHarmonicMidi(const command::PlaceHarmonicMidi& edit) {
        const auto result = command::CommandEngine(controller).execute(edit);
        if (!result.ok) { say(result.error); return; }
        if (!result.changed) return;
        const auto row = controller.document().trackSlot(edit.track, TrackRole::session);
        const auto tick = song_placement::startOf(edit);
        const auto& regions = committed().regions;
        const auto found = std::find_if(regions.begin(), regions.end(), [=](const auto& region) {
            return region.row == row && region.start == tick;
        });
        const auto id = found == regions.end() ? 0u : found->id;
        afterEdit();
        if (id != 0) setSelection({id});
    }
    void afterEdit() {
        timeline::Ids keep;
        for (const auto id : selected) if (committed().find(id) != nullptr) keep.push_back(id);
        selected = keep;
        cursor = std::clamp<std::int64_t>(cursor, 0, committed().length());
        scrollX = std::clamp(scrollX, 0.0, maxScrollTicks());
        repaint(); notifyView(); stateChanged();
    }
    // The decoded audio of each selected audio placement, in selection order (placements with none are left out).
    std::vector<SessionClip> selectedAudioSources() const {
        std::vector<SessionClip> found;
        for (const auto id : selected) {
            const auto* r = committed().find(id);
            if (r == nullptr || r->isPattern() || !isAudioRegion(*r)) continue;
            auto clip = controller.document().placementContent(*r);
            if (clip.audio && !clip.audio->streamed()) found.push_back(std::move(clip));
        }
        return found;
    }
    void say(const juce::String& text) { if (onMessage) onMessage(text); }
    struct HeaderPair {
        TrackHeaderButton mute{false}, solo{true};
        int track{-1};
        TrackId shown{}, pressed{};   // the track the pair stands for now, and when the mouse went down on it
    };
    // The tracks a header's M and S act on: the track, or every member when the row stands for a closed folder.
    std::vector<int> headerTracks(int row) const {
        const auto& d = controller.document();
        const auto id = d.trackId(TrackRole::session, row);
        const auto* folder = d.trackFolders.folderOf(id);
        if (folder == nullptr || !folder->collapsed || folder->members.front() != id) return {row};
        std::vector<int> tracks;
        for (const auto member : folder->members)
            if (const int slot = d.trackSlot(member, TrackRole::session); slot >= 0) tracks.push_back(slot);
        return tracks;
    }
    bool headerOn(const std::vector<int>& tracks, bool solo) const {
        return std::all_of(tracks.begin(), tracks.end(), [&](int track) {
            const auto& s = controller.document().tracks[static_cast<std::size_t>(track)].settings;
            return solo ? s.solo : s.mute;
        });
    }
    void toggleHeaderButton(int row, bool solo) {
        const auto tracks = headerTracks(row);
        const bool on = !headerOn(tracks, solo);
        std::vector<command::Command> edits;
        for (const int track : tracks)
            if (solo) edits.push_back(command::SetTrackSolo{track, on});
            else edits.push_back(command::SetTrackMute{track, on});
        command::CommandEngine commands(controller);
        const auto result = edits.size() == 1 ? commands.execute(edits.front())
            : commands.batch(edits, juce::String(solo ? (on ? "Solo " : "Unsolo ") : (on ? "Mute " : "Unmute ")) + "folder");
        if (!result.ok && result.error.isNotEmpty()) say(result.error);
        syncHeaderButtons();
    }
    void addHeaderPair() {
        auto pair = std::make_unique<HeaderPair>();
        for (auto* button : {&pair->mute, &pair->solo}) {
            const bool solo = button == &pair->solo;
            button->onPress = [p = pair.get()] { p->pressed = p->shown; };
            button->onClick = [this, p = pair.get(), solo] {
                // The rows may have moved under a held button (the wheel, a controller): then the click is nobody's.
                const auto pressed = std::exchange(p->pressed, TrackId{});
                if (pressed == TrackId{} || pressed == p->shown) toggleHeaderButton(p->track, solo);
            };
            button->onMenu = [this](const juce::MouseEvent& e) { mouseDown(e.getEventRelativeTo(this)); };
            headerButtons.addChildComponent(button);
        }
        headerPairs.push_back(std::move(pair));
    }
    void handleAsyncUpdate() override { syncHeaderButtons(); }
    juce::Component headerButtons;   // clips the buttons to the header, below the rulers
    std::vector<std::unique_ptr<HeaderPair>> headerPairs;
    void stateChanged() { repaint(); summaryMayHaveChanged(*this); if (onStateChanged) onStateChanged(); }
public:
    // ---- screen readers (UISCALE-03) ----
    std::unique_ptr<juce::AccessibilityHandler> createAccessibilityHandler() override { return makeCanvasHandler(*this); }
    // "Drums, bar 5.1, 3 clips selected": the focused row, the edit cursor, and what is selected.
    juce::String accessibleSummary() const override {
        auto text = laneName(focus) + ", bar " + barBeat(cursor) + ", ";
        if (const auto* marker = markerById(selectedMarker)) text += "marker " + juce::String::fromUTF8(marker->name.c_str()) + " selected";
        else text += ui::spokenCount(static_cast<int>(selected.size()), "clip", "clips") + " selected";
        if (timeSelection) text += ", time selection bar " + barBeat(timeSelection->first) + " to " + barBeat(timeSelection->second);
        return text;
    }
    juce::String accessibleTransientDetail() const override {
        return playhead >= 0 ? "Playing at bar " + barBeat(playhead) : juce::String();
    }
private:
    void notifyView() { syncHeaderButtons(); if (onViewChanged) onViewChanged(); }
    const timeline::Marker* markerById(std::uint32_t id) const {
        for (const auto& m : committed().markers) if (m.id == id) return &m;
        return nullptr;
    }
    void launch(juce::PopupMenu menu, juce::Rectangle<int> area, std::function<void(int)> chosen) {
        juce::Component::SafePointer<TimelineCanvas> safe(this);
        std::function<void(int)> done = [safe, chosen = std::move(chosen)](int id) { if (safe != nullptr && id != 0) chosen(id); };
        if (menuLauncher) { menuLauncher(std::move(menu), area, std::move(done)); return; }
        menu.showMenuAsync(juce::PopupMenu::Options().withTargetScreenArea(localAreaToGlobal(area)), std::move(done));
    }
    void autoScroll(int x) {
        if (drag.kind == DragKind::marquee || drag.kind == DragKind::move || drag.kind == DragKind::copy || drag.kind == DragKind::slip || drag.kind == DragKind::trimEnd || drag.kind == DragKind::stretch
            || drag.kind == DragKind::loopNew || drag.kind == DragKind::loopEnd || drag.kind == DragKind::scrub || drag.kind == DragKind::comp) {
            const int right = getWidth() - 24;
            if (x > right) setScrollTicks(scrollX + std::min(40, x - right) * 0.6 / ppt);
            else if (x < headerWidth + 24 && scrollX > 0) setScrollTicks(scrollX - std::min(40, headerWidth + 24 - x) * 0.6 / ppt);
        }
    }

    // ---- commands (UISCALE-10) --------------------------------------------------------------------------------------
    // The clip, track, lane and loop menus are built from registered commands (SongCommands.h). A menu pins what
    // was clicked as the commands' target while it is built, and again while the chosen item runs. The command
    // palette and the keys run the same commands with nothing pinned; they then act on the selection, the play
    // position and the focused track.
public:
    struct MenuTarget {
        std::uint32_t region{0};          // the clip that was clicked; with no click, the first selected clip
        int warp{-1};                     // the warp marker under the pointer, or -1
        std::int64_t tick{0};             // where the pointer was, snapped; with no click, the play position
        int track{-1};                    // the track whose header was clicked; with no click, the focused track
        bool clicked{false};              // false when the command comes from the palette or a key
        // What the menu saw when it opened, so a choice made after the project changed under it is refused.
        std::uint32_t scope{0};
        std::shared_ptr<const SessionAudioClip> audio;
        juce::String path;
        timeline::Ids selection;
    };
    const commands::Registry& commandRegistry() const noexcept { return songCommands; }
    void setKeymap(const keys::Keymap& next) { keymap = next; }
    // What the commands would act on now: the pinned target while a menu is being built or answered.
    MenuTarget commandTarget() const {
        if (menuTarget.isPinned() || itemFrames == 0) return menuTarget.get();
        if (!frameTarget) frameTarget = menuTarget.get();
        return *frameTarget;
    }
    MenuTarget selectionTarget() const {
        MenuTarget t;
        const auto& doc = controller.document();
        t.region = selected.empty() ? 0u : *selected.begin();
        t.tick = cursor;
        t.track = !timeline::isPatternRow(focus) && focus >= 0 && focus < doc.trackCount() ? focus : -1;
        t.scope = doc.identityScope;
        t.selection = selected;
        if (const auto* r = committed().find(t.region)) {
            const auto source = doc.placementContent(*r);
            t.audio = source.audio; t.path = source.audioFilePath;
        }
        return t;
    }
    MenuTarget clipTarget(std::uint32_t region, int warp, std::int64_t tick) const {
        auto t = selectionTarget();
        t.region = region; t.warp = warp; t.tick = tick; t.track = -1; t.clicked = true;
        t.audio = nullptr; t.path = {};
        if (const auto* r = committed().find(region)) {
            const auto source = controller.document().placementContent(*r);
            t.audio = source.audio; t.path = source.audioFilePath;
        }
        return t;
    }
    MenuTarget trackTarget(int track) const {
        auto t = selectionTarget();
        t.track = track; t.clicked = true;
        return t;
    }
    // The Song commands the palette lists now, numbered from commands::songNumberBase.
    std::vector<palette::Entry> paletteEntries() const {
        const ItemFrame frame(*this);
        auto rows = palette::entriesFor(songCommands, [this](const juce::String& id) { return keymap.shortcutFor(id); });
        for (auto& row : rows) row.id += commands::songNumberBase;
        return rows;
    }
    bool runPaletteCommand(int id) { return commands::isSongNumber(id) && songCommands.runNumber(id - commands::songNumberBase); }

    // The menu for a clip. Its order and submenus are written here; the items come from the registry.
    juce::PopupMenu clipMenu(const MenuTarget& target) const {
        const auto pin = menuTarget.pin(target);
        const ItemFrame frame(*this);
        const auto* r = committed().find(target.region);
        juce::PopupMenu menu;
        const auto item = [&](int id) { addCommand(menu, id); };
        item(cmdSplit); item(cmdMute);
        if (r != nullptr && !r->isPattern()) {
            menu.addSeparator();
            for (const int id : {cmdSlipLeft, cmdSlipRight, cmdSourceLoop, cmdReverse, cmdNormalize, cmdEnvelopeVolume, cmdEnvelopePan}) item(id);
            const bool midiClip = !isAudioRegion(*r);
            if (midiClip) {   // PARITY-18: velocity and CC1 are MIDI-only
                item(cmdEnvelopeVelocity);
                juce::PopupMenu controllers;
                for (const auto& [number, name] : envelopeControllers) { juce::ignoreUnused(name); addCommand(controllers, cmdEnvelopeCcBase + number); }
                controllers.addSeparator();
                addCommand(controllers, cmdEnvelopeCcOther);
                menu.addSubMenu("Edit CC envelope", controllers, true, nullptr,
                                envelopeClip == r->id && envelopeTarget == timeline::ClipEnvelopeTarget::cc);
            }
            const int loopChoices = static_cast<int>(envelopeLoops.size());
            for (int which = 0; which < (midiClip ? 4 : 2); ++which) {   // T1-07 / PARITY-18: each envelope can repeat at its own length
                juce::PopupMenu loops;
                for (int i = 0; i < loopChoices; ++i) addCommand(loops, cmdEnvelopeLoopBase + which * loopChoices + i);
                menu.addSubMenu(commands::songEnvelopeLoopMenus[static_cast<std::size_t>(which)], loops,
                                !r->envelope(static_cast<timeline::ClipEnvelopeTarget>(which)).empty());
            }
            item(cmdEnvelopeRemove);
            if (isAudioRegion(*r)) {   // fades act on audio only
                const auto source = controller.document().placementContent(*r);
                for (const int id : {cmdQuickSampleSource, cmdQuickGranularSource, cmdQuickResynthesisSource}) item(id);
                juce::PopupMenu slices;
                for (const int n : commands::songQuickSlices) addCommand(slices, cmdQuickSliceBase + n);
                menu.addSubMenu("Quick slice source to Channel Rack", slices, canQuickSample(*r, source) && source.audio != nullptr);
                item(cmdQuickSliceBase);   // T2-01: two or more selected audio clips become one multisample
                for (const int id : {cmdClipPitch, cmdStretch, cmdStretchHalf, cmdWarp}) item(id);
                juce::PopupMenu warpMode;
                for (const int id : {cmdCachedWarp, cmdLiveRepitch, cmdLiveStretch, cmdLiveBeats, cmdLiveTexture, cmdLiveComplex, cmdLiveSlices, cmdLiveCycles}) addCommand(warpMode, id);
                menu.addSubMenu("Warp mode", warpMode);
                for (const int id : {cmdAddWarp, cmdRemoveWarp, cmdDetectTransients, cmdQuantizeAudio}) item(id);
                {   // PARITY-29: a Groove Pool groove applied through the warp markers. The pool's grooves are rows, not commands.
                    juce::PopupMenu grooveMenu;
                    const auto pool = onListGrooves ? onListGrooves() : std::vector<std::pair<juce::String, groove::Template>>{};
                    for (std::size_t i = 0; i < pool.size(); ++i) grooveMenu.addItem(cmdGrooveAudioBase + static_cast<int>(i), pool[i].first, !r->warp.empty());
                    if (pool.empty()) grooveMenu.addItem(-1, "The Groove Pool is empty", false);
                    grooveMenu.addSeparator();
                    juce::PopupMenu strengthMenu, humanizeMenu;
                    for (int i = 0; i < static_cast<int>(grooveAudioLevels.size()); ++i) {
                        addCommand(strengthMenu, cmdGrooveStrengthBase + i);
                        addCommand(humanizeMenu, cmdGrooveHumanizeBase + i);
                    }
                    grooveMenu.addSubMenu("Strength (how far transients move to the groove)", strengthMenu);
                    grooveMenu.addSubMenu("Humanize (random shift, up to 30 ticks)", humanizeMenu);
                    menu.addSubMenu("Groove audio (from transients)", grooveMenu);
                }
                for (const int id : {cmdExtractAudioGroove, cmdDisableWarp, cmdRebuildWarp, cmdFade, cmdCrossfade, cmdRemoveFades}) item(id);
                for (int edge = 0; edge < 3; ++edge) {   // one submenu per fade: its shape (the clicked clip's is ticked)
                    juce::PopupMenu sub;
                    for (int curve = 0; curve < timeline::fadeCurveCount; ++curve) addCommand(sub, commands::songFadeShapeNumber(edge, curve));
                    menu.addSubMenu(commands::songFadeShapeMenus[static_cast<std::size_t>(edge)], sub);
                }
            }
        }
        menu.addSeparator();
        for (const int id : {cmdConsolidate, cmdSplitStereo, cmdSeparateClip, cmdDuplicate, cmdCopy, cmdCut, cmdDelete}) item(id);
        menu.addSeparator();
        item(cmdGroup); item(cmdUngroup);
        menu.addSeparator();
        for (const int id : {cmdOpen, cmdEditInPlugin, cmdNotesFromPlugin, cmdMakeUnique, cmdDetectChords, cmdFitChords, cmdDetectSelectedChords, cmdLoopParts}) item(id);
        return menu;
    }

private:
    static_assert(commands::songEnvelopeLoops[2].first == timeline::ticksPerBar && static_cast<int>(commands::songFadeCurves.size()) == timeline::fadeCurveCount
                  && commands::songMidiPorts == static_cast<int>(MidiInputPipe::maxSources)
                  && commands::songPlaylists == static_cast<int>(timeline::maxVersionsPerTrack)
                  && commands::songFadeShapeNumber(1, 2) == cmdFadeShapeBase + 12,
                  "SongCommands.h repeats these sizes of the model");
    // UISCALE-12: the rows of one menu each need their own number, or the menu cannot tell which one was chosen.
    static_assert(menuNumbersDiffer({cmdJump, cmdRename, cmdMarkerNote, cmdLockMarker, cmdRemoveMarker, cmdColourBase, cmdColourBase + 7})
                  && (cmdLockMarker < cmdColourBase || cmdLockMarker > cmdColourBase + 7), "the marker menu");
    static_assert(menuNumbersDiffer({cmdShowTimecode, cmdStartTimecode, cmdAddHitPoint, cmdLoadVideo, cmdVideoHere, cmdShowVideo, cmdExportVideo, cmdRemoveVideo})
                  && cmdAddHitPoint < cmdFrameRateBase, "the scoring menu");

    commands::Registry songCommands;
    mutable commands::Target<MenuTarget> menuTarget;
    keys::Keymap keymap = keys::Keymap::stock();
    // While a menu or the palette's rows are being built, each command's state is worked out once.
    mutable int itemFrames{0};
    mutable std::map<int, commands::SongItem> itemCache;
    mutable std::optional<MenuTarget> frameTarget;
    struct ItemFrame {
        explicit ItemFrame(const TimelineCanvas& owner) : canvas(owner) { ++canvas.itemFrames; }
        ~ItemFrame() { if (--canvas.itemFrames == 0) { canvas.itemCache.clear(); canvas.frameTarget.reset(); } }
        ItemFrame(const ItemFrame&) = delete;
        ItemFrame& operator=(const ItemFrame&) = delete;
        const TimelineCanvas& canvas;
    };

    void registerCommands() {
        menuTarget.fallback = [this] { return selectionTarget(); };
        commands::registerSongCommands(songCommands, {[this](int number) { return songItem(number); },
                                                      [this](int number) { performSong(number); }});
    }
    void addCommand(juce::PopupMenu& menu, int id) const {
        commands::addToMenu(menu, songCommands, id, [this](const juce::String& command) { return keymap.shortcutFor(command); });
    }
    void addCommands(juce::PopupMenu& menu, const MenuTarget& target, std::initializer_list<int> ids) const {
        const auto pin = menuTarget.pin(target);
        const ItemFrame frame(*this);
        for (const int id : ids) addCommand(menu, id);
    }
    // Shows a menu of commands for a target. A chosen command runs with that target pinned again; any other
    // row of the menu (a list the project owns: grooves, inputs, things to place) goes to `otherRows`.
    void launchCommands(juce::PopupMenu menu, juce::Rectangle<int> area, MenuTarget target, std::function<void(int)> otherRows = {}) {
        launch(std::move(menu), area, [this, target = std::move(target), otherRows = std::move(otherRows)](int id) {
            const auto pin = menuTarget.pin(target);
            if (!commands::runMenuChoice(songCommands, id) && otherRows) otherRows(id);
        });
    }

    static commands::SongItem shownItem(bool enabled = true, bool ticked = false, juce::String label = {}) { return {std::move(label), enabled, ticked, true}; }
    static commands::SongItem notShown() { return {{}, false, false, false}; }
    static bool isTrackCommand(int id) noexcept {
        return (id >= cmdArm && id <= cmdTakeLanes) || id == cmdFlatten || id == cmdFollowChords
            || (id >= cmdMonitorBase && id <= cmdMonitorBase + 2) || (id >= cmdFolderNew && id <= cmdFolderDissolve)
            || (id >= cmdVersionNew && id <= cmdVersionDelete) || id == cmdPlaylistLanes
            || (id >= cmdVersionBase && id < cmdVersionBase + commands::songPlaylists) || id == cmdTrackNotes
            || (id >= cmdMidiSourceBase && id <= cmdMidiSourceBase + commands::songMidiPorts)
            || (id >= cmdMidiChannelBase && id <= cmdMidiChannelBase + 16);
    }
    bool canQuickSample(const timeline::Region& r, const SessionClip& source) const {
        return controller.canEditMidiClips() && controller.document().channelRack.channelCount < rack::maxChannels
            && !controller.isTrackFrozen(r.row) && controller.sharedRackSampleRefusal(source.audioFilePath, source.audio).isEmpty();
    }

    // What a command says and allows for the current target (SongHost::item).
    commands::SongItem songItem(int id) const {
        if (itemFrames > 0) if (const auto found = itemCache.find(id); found != itemCache.end()) return found->second;
        const auto item = describeSongItem(id);
        if (itemFrames > 0) itemCache.emplace(id, item);
        return item;
    }
    commands::SongItem describeSongItem(int id) const {
        const auto t = commandTarget();
        switch (id) {
        case cmdPaste: return shownItem(!pastable().empty());
        case cmdSelectAll: case cmdAddMarker: return shownItem();
        case cmdToggleLoop: return shownItem(true, false, committed().loopEnabled ? "Loop off" : "Loop on");
        case cmdLoopSelection: return shownItem(!selected.empty());
        default: break;
        }
        return isTrackCommand(id) ? describeTrackItem(id, t.track) : describeClipItem(id, t);
    }
    commands::SongItem describeTrackItem(int id, int track) const {
        const auto& d = controller.document();
        if (track < 0 || track >= d.trackCount()) return notShown();
        const auto& s = d.tracks[static_cast<std::size_t>(track)].settings;
        const bool idle = !controller.isBusy() && !controller.isRecording();
        const bool live = !s.frozen();   // a frozen track's input menus are off
        if (id == cmdArm) return shownItem(live, s.armed, s.armed ? "Disarm recording" : "Arm for recording");
        if (id == cmdFreeze) return s.frozen() ? notShown() : shownItem(idle);
        if (id == cmdUnfreeze) return s.frozen() ? shownItem(idle) : notShown();
        if (id == cmdFlatten) return s.frozen() ? shownItem(controller.canEditMidiClips()) : notShown();
        if (id == cmdFollowChords) return shownItem(controller.canEditMidiClips() && live && s.instrument == 0 && (s.followsChords() || !d.timeline.chords.empty()), s.followsChords());
        if (id >= cmdMonitorBase && id <= cmdMonitorBase + 2) return shownItem(live, s.monitor == id - cmdMonitorBase);
        if (id >= cmdMidiSourceBase && id <= cmdMidiSourceBase + commands::songMidiPorts)
            return shownItem(live, id == cmdMidiSourceBase ? s.midiInputSource < 0 : s.midiInputSource == id - cmdMidiSourceBase - 1);
        if (id >= cmdMidiChannelBase && id <= cmdMidiChannelBase + 16) return shownItem(live, s.midiInputChannel == id - cmdMidiChannelBase);
        if (id >= cmdFolderNew && id <= cmdFolderDissolve) {   // PARITY-32: track folders
            const auto* mine = d.trackFolders.folderOf(d.trackId(TrackRole::session, track));
            const auto* above = track > 0 ? d.trackFolders.folderOf(d.trackId(TrackRole::session, track - 1)) : nullptr;
            switch (id) {
            case cmdFolderNew: return shownItem(mine == nullptr);
            case cmdFolderAddAbove: return shownItem(mine == nullptr && above != nullptr);
            case cmdFolderToggle: return shownItem(mine != nullptr, false, mine && mine->collapsed ? "Expand folder" : "Collapse folder");
            case cmdFolderLink: return shownItem(mine != nullptr, mine && mine->linkParameters);
            default: return shownItem(mine != nullptr);   // rename, leave, dissolve
            }
        }
        if (id == cmdTrackNotes) return shownItem(idle, d.tracks[static_cast<std::size_t>(track)].notes.isNotEmpty());
        if (id == cmdTakeLanes) {
            const auto takes = takesOf(track).size();
            return shownItem(takes > 0 || takeLanesShown(track), takeLanesShown(track),
                             takes == 0 ? juce::String("Show take lanes (no takes yet)") : "Show take lanes (" + juce::String(static_cast<int>(takes)) + ")");
        }
        // PARITY-32: track playlists (stored as versions)
        const auto versions = controller.timeline().versionsOf(track);
        const bool open = live && idle;
        if (id >= cmdVersionBase) {
            const auto index = static_cast<std::size_t>(id - cmdVersionBase);
            if (index >= versions.size()) return notShown();
            return shownItem(open, versions[index]->active, "Play " + juce::String::fromUTF8(versions[index]->name.c_str()));
        }
        if (id == cmdVersionNew) return shownItem(open && versions.size() < timeline::maxVersionsPerTrack);
        if (id == cmdPlaylistLanes)
            return shownItem(!versions.empty() || playlistLanesShown(track), playlistLanesShown(track),
                             versions.empty() ? juce::String("Show playlist lanes (no playlists yet)")
                                              : "Show playlist lanes (" + juce::String(static_cast<int>(versions.size())) + ")");
        return shownItem(open && !versions.empty());   // rename, delete
    }
    commands::SongItem describeClipItem(int id, const MenuTarget& t) const {
        using Envelope = timeline::ClipEnvelopeTarget;
        const auto* r = committed().find(t.region);
        const auto& doc = controller.document();
        const bool any = !selected.empty();
        const bool one = t.clicked || selected.size() == 1;   // a command for one clip needs to know which
        const bool clip = r != nullptr && !r->isPattern();
        const bool audioClip = clip && isAudioRegion(*r), midiClip = clip && !audioClip;
        const auto when = [](bool shown, bool enabled = true, bool ticked = false, juce::String label = {}) {
            return shown ? shownItem(enabled, ticked, std::move(label)) : notShown();
        };
        const auto editing = [&](Envelope target) { return clip && envelopeClip == r->id && envelopeTarget == target; };

        if (id >= cmdEnvelopeCcBase && id <= cmdEnvelopeCcBase + timeline::maxEnvelopeController) {   // PARITY-18
            if (!(midiClip && one)) return notShown();
            const int number = id - cmdEnvelopeCcBase;
            return shownItem(true, editing(Envelope::cc) ? envelopeController == number : !r->ccEnvelope.empty() && r->ccController == number);
        }
        const int loopChoices = static_cast<int>(envelopeLoops.size());
        if (id >= cmdEnvelopeLoopBase && id < cmdEnvelopeLoopBase + 4 * loopChoices) {
            const int which = (id - cmdEnvelopeLoopBase) / loopChoices, choice = (id - cmdEnvelopeLoopBase) % loopChoices;
            if (!(clip && one) || which >= (midiClip ? 4 : 2)) return notShown();
            const auto target = static_cast<Envelope>(which);
            return shownItem(!r->envelope(target).empty(), r->envelopeLoop(target) == envelopeLoops[static_cast<std::size_t>(choice)].first);
        }
        const int levels = static_cast<int>(grooveAudioLevels.size());
        if (id >= cmdGrooveStrengthBase && id < cmdGrooveStrengthBase + levels)
            return when(audioClip && one, true, grooveAudioLevels[static_cast<std::size_t>(id - cmdGrooveStrengthBase)] == grooveAudioStrength);
        if (id >= cmdGrooveHumanizeBase && id < cmdGrooveHumanizeBase + levels)
            return when(audioClip && one, true, grooveAudioLevels[static_cast<std::size_t>(id - cmdGrooveHumanizeBase)] == grooveAudioHumanize);
        if (id >= cmdFadeShapeBase && id < cmdFadeShapeBase + 30) {
            if (!audioClip) return notShown();
            const int edge = (id - cmdFadeShapeBase) / 10, curve = (id - cmdFadeShapeBase) % 10;
            const auto current = edge == 0 ? r->fadeInCurve : edge == 1 ? r->fadeOutCurve : r->crossfadeCurve;
            return shownItem(true, static_cast<int>(current) == curve);
        }
        if (id > cmdQuickSliceBase && id <= cmdQuickSliceBase + 99) {
            if (!(audioClip && one)) return notShown();
            const auto source = doc.placementContent(*r);
            const int slices = id - cmdQuickSliceBase;
            const bool can = canQuickSample(*r, source) && source.audio != nullptr && !source.audio->streamed();
            return shownItem(slices == 99 ? can : can && doc.channelRack.channelCount + slices + 1 <= rack::maxChannels);
        }
        switch (id) {
        case cmdSplit: {
            const auto inside = [&](const timeline::Region& x) { return cursor > x.start && cursor < x.end(); };
            if (t.clicked) return shownItem(r != nullptr && inside(*r));
            bool can = false;   // the S key splits the selected clips, or with none selected whatever is under the play position
            if (any) { for (const auto clipId : selected) if (const auto* x = committed().find(clipId)) can = can || inside(*x); }
            else for (const auto& x : committed().regions) can = can || inside(x);
            return shownItem(can);
        }
        case cmdMute: {
            bool allMuted = any;
            for (const auto clipId : selected) { const auto* x = committed().find(clipId); allMuted = allMuted && x != nullptr && x->muted; }
            return shownItem(any, false, allMuted ? "Unmute" : "Mute");
        }
        case cmdSlipLeft: case cmdSlipRight: case cmdSourceLoop: case cmdReverse: case cmdNormalize: return when(clip);
        case cmdEnvelopeVolume: return when(clip && one, true, editing(Envelope::volume));
        case cmdEnvelopePan: return when(clip && one, true, editing(Envelope::pan));
        case cmdEnvelopeVelocity: return when(midiClip && one, true, editing(Envelope::velocity));
        case cmdEnvelopeCcOther: return when(midiClip && one);
        case cmdEnvelopeRemove:
            return when(clip && one, clip && (!r->volumeEnvelope.empty() || !r->panEnvelope.empty() || !r->velocityEnvelope.empty() || !r->ccEnvelope.empty()));
        case cmdQuickSampleSource: case cmdQuickGranularSource: case cmdQuickResynthesisSource: {
            if (!(audioClip && one)) return notShown();
            const auto source = doc.placementContent(*r);
            const bool can = canQuickSample(*r, source);
            return shownItem(id == cmdQuickResynthesisSource ? can && source.audio != nullptr : can);
        }
        case cmdQuickSliceBase: {   // T2-01: two or more selected audio clips become one multisample
            if (!audioClip) return notShown();
            const auto clips = selectedAudioSources();
            return shownItem(controller.canEditMidiClips() && doc.channelRack.channelCount < rack::maxChannels && clips.size() >= 2
                                 && clips.size() <= static_cast<std::size_t>(rack::maxKeyZones),
                             false, "Multisample the " + juce::String(static_cast<int>(clips.size())) + " selected clips to Channel Rack");
        }
        case cmdClipPitch: return when(audioClip);
        case cmdStretch: case cmdStretchHalf: {
            // Right-click moves the play position, so these take their length from the clip. Each is off when it cannot
            // be reached in full (next clip in the way, looped, reversed, or past the stretch range).
            if (!(audioClip && one)) return notShown();
            const auto length = id == cmdStretch ? r->length * 2 : r->length / 2;
            auto probe = committed();
            return shownItem(probe.stretch(r->id, r->start + length) && probe.find(r->id)->length == length);
        }
        case cmdWarp: return when(audioClip && one, audioClip && r->warp.empty());
        case cmdCachedWarp: return when(audioClip && one, audioClip && !r->needsWarpCache(), audioClip && r->needsWarpCache());
        case cmdLiveRepitch: {
            if (!(audioClip && one)) return notShown();
            const auto source = doc.placementContent(*r);
            return shownItem(source.audio != nullptr, r->liveRepitch());
        }
        case cmdLiveStretch: case cmdLiveBeats: case cmdLiveTexture: case cmdLiveComplex: case cmdLiveSlices: case cmdLiveCycles: {
            if (!(audioClip && one)) return notShown();
            const auto source = doc.placementContent(*r);
            const auto mode = id == cmdLiveStretch ? timeline::WarpMode::stretch : id == cmdLiveBeats ? timeline::WarpMode::beats : id == cmdLiveComplex ? timeline::WarpMode::complex
                : id == cmdLiveSlices ? timeline::WarpMode::slices : id == cmdLiveCycles ? timeline::WarpMode::cycles : timeline::WarpMode::texture;
            return shownItem(source.audio != nullptr, r->liveWarp() && r->warpMode == mode);
        }
        case cmdAddWarp: return when(audioClip && t.clicked, audioClip && !r->warp.empty());   // "here" is where the pointer was
        case cmdRemoveWarp: return when(audioClip && t.clicked, audioClip && t.warp > 0 && t.warp + 1 < static_cast<int>(r->warp.size()));
        case cmdDetectTransients: case cmdQuantizeAudio: case cmdDisableWarp: return when(audioClip && one, audioClip && !r->warp.empty());
        case cmdExtractAudioGroove: {
            if (!(audioClip && one)) return notShown();
            const auto source = doc.placementContent(*r);
            return shownItem(source.audio != nullptr && onAddGrooveToPool != nullptr);
        }
        case cmdRebuildWarp: return when(audioClip && one, audioClip && r->needsWarpCache());
        case cmdFade: return when(audioClip);
        case cmdCrossfade: return when(audioClip, canCrossfadeSelection());
        case cmdRemoveFades: return when(audioClip, selectionHasFades());
        case cmdConsolidate: return shownItem(onConsolidate != nullptr);
        case cmdSplitStereo: return shownItem(onSplitStereo != nullptr && selected.size() == 1 && canSplitStereo && canSplitStereo(*selected.begin()));
        case cmdSeparateClip:
            return shownItem(onSeparateClip != nullptr && audioClip && one && doc.placementContent(*r).isAudioClip());
        case cmdDuplicate: case cmdCopy: case cmdCut: case cmdDelete: return shownItem(any);
        case cmdGroup: return shownItem(selected.size() > 1);
        case cmdUngroup:
            return shownItem(std::any_of(selected.begin(), selected.end(), [&](std::uint32_t clipId) { const auto* x = committed().find(clipId); return x != nullptr && x->group != 0; }));
        case cmdOpen: return when(t.clicked || (r != nullptr && one), true, false, r != nullptr && r->isPattern() ? "Open in Channel Rack" : "Open clip");
        case cmdEditInPlugin: return when(clip && one && canEditInPlugin && canEditInPlugin(r->row));
        case cmdNotesFromPlugin: return when(clip && one && canEditInPlugin && canEditInPlugin(r->row), onNotesFromPlugin != nullptr);
        case cmdMakeUnique: return when(r != nullptr && one, controller.placementShared(t.region));
        case cmdDetectChords: {
            if (!(clip && one)) return notShown();
            if (!doc.placementContent(*r).isAudioClip()) return shownItem(true, false, "Detect chords into the chord track");
            return shownItem(!r->reversed && r->warp.empty(), false, "Detect chords from the audio into the chord track");   // CONV-03 part 2
        }
        case cmdLoopParts:
            return when(clip && one && doc.placementContent(*r).isAudioClip(), controller.canEditMidiClips() && r->warp.empty() && !r->reversed);
        case cmdFitChords:
            return when(clip && one && !doc.placementContent(*r).isAudioClip(), clip && r->ownsClip() && !committed().chordsOverlapping(r->start, r->end()).empty());
        case cmdDetectSelectedChords: return when(selected.size() > 1);
        default: return notShown();
        }
    }

    // Carries a command out for the current target (SongHost::perform).
    void performSong(int id) {
        const auto t = commandTarget();
        switch (id) {
        case cmdPaste: if (t.clicked) paste(t.tick); else paste(); return;
        case cmdSelectAll: selectAll(); return;
        case cmdAddMarker: if (t.clicked) setCursor(t.tick, false); addMarkerAtCursor(); return;
        case cmdToggleLoop: toggleLoop(); return;
        case cmdLoopSelection: loopSelection(); return;
        default: break;
        }
        if (isTrackCommand(id)) {
            if (t.track >= 0 && t.track < controller.document().trackCount()) recordingMenuChosen(t.track, id);
            return;
        }
        clipMenuChosen(t, id);
    }
    // A choice from the clip menu: a command, or one of the Groove Pool's rows.
    void clipMenuChosen(const MenuTarget& target, int id) {
        const auto region = target.region;
        const int warpIndex = target.warp;
        const auto tick = target.tick;
        const auto scope = target.scope;
        const auto audio = target.audio;
        const auto path = target.path;
        const auto chordSelection = target.selection;
        if (id >= cmdEnvelopeCcBase && id <= cmdEnvelopeCcBase + timeline::maxEnvelopeController) {   // PARITY-18
            editCcEnvelope(region, id - cmdEnvelopeCcBase);
            return;
        }
        if (id >= cmdGrooveStrengthBase && id < cmdGrooveStrengthBase + static_cast<int>(grooveAudioLevels.size())) { grooveAudioStrength = grooveAudioLevels[static_cast<std::size_t>(id - cmdGrooveStrengthBase)]; return; }
        if (id >= cmdGrooveHumanizeBase && id < cmdGrooveHumanizeBase + static_cast<int>(grooveAudioLevels.size())) { grooveAudioHumanize = grooveAudioLevels[static_cast<std::size_t>(id - cmdGrooveHumanizeBase)]; return; }
        if (id >= cmdGrooveAudioBase && id < cmdGrooveAudioBase + 64) {   // PARITY-29: Groove audio
            const auto pool = onListGrooves ? onListGrooves() : std::vector<std::pair<juce::String, groove::Template>>{};
            const auto index = static_cast<std::size_t>(id - cmdGrooveAudioBase);
            if (index < pool.size()) detectTransients(region, false, pool[index].second);
            return;
        }
        switch (id) {
        case cmdQuickSampleSource:
        case cmdQuickGranularSource:
        case cmdQuickResynthesisSource: {
            const auto& current = controller.document();
            const auto* placement = committed().find(region);
            if (scope != current.identityScope || placement == nullptr || placement->isPattern()) {
                say("That Song clip changed while the menu was open.");
                break;
            }
            const auto clip = current.placementContent(*placement);
            if (!audio || clip.audio != audio || clip.audioFilePath != path) {
                say("That Song clip's audio changed while the menu was open.");
                break;
            }
            if (controller.isTrackFrozen(placement->row)) {
                say("Unfreeze the track before creating a sampler.");
                break;
            }
            if (id == cmdQuickResynthesisSource) {
                const auto result = command::quickResynthesisToRack(controller, clip);
                if (result.changed && onRackSampleCreated) onRackSampleCreated();
                say(result.ok ? juce::String("Added a resynthesis channel to Channel Rack.") : result.error);
                break;
            }
            const bool granular = id == cmdQuickGranularSource;
            const auto result = command::quickSampleToRack(controller, clip, granular);
            if (result.changed && onRackSampleCreated) onRackSampleCreated();
            const auto status = granular ? "Added a granular sampler to Channel Rack." : "Added the source audio to Channel Rack.";
            say(result.ok ? juce::String(status) : result.error);
            break;
        }
        case cmdClipPitch: askForClipPitch(chordSelection, scope); break;
        case cmdStretch:
        case cmdStretchHalf:
            if (const auto* r = committed().find(region))
                clipCommand(command::StretchSongClip{region, r->start + (id == cmdStretch ? r->length * 2 : r->length / 2)}, "Stretch clip");
            break;
        case cmdWarp: enableWarp(region); break;
        case cmdCachedWarp:
        case cmdLiveRepitch:
        case cmdLiveStretch:
        case cmdLiveBeats:
        case cmdLiveTexture:
        case cmdLiveComplex:
        case cmdLiveSlices:
        case cmdLiveCycles:
            if (const auto* r = committed().find(region)) {
                const auto mode = id == cmdLiveRepitch ? timeline::WarpMode::repitch : id == cmdLiveStretch ? timeline::WarpMode::stretch : id == cmdLiveBeats ? timeline::WarpMode::beats : id == cmdLiveTexture ? timeline::WarpMode::texture : id == cmdLiveComplex ? timeline::WarpMode::complex : id == cmdLiveSlices ? timeline::WarpMode::slices : id == cmdLiveCycles ? timeline::WarpMode::cycles : timeline::WarpMode::pitchPreserving;
                auto markers = r->warp.empty() ? controller.fittedWarp(region) : std::optional{r->warp};
                if (markers) clipCommand(command::SetSongClipWarp{region, std::move(*markers), mode}, "Change warp mode");
            }
            break;
        case cmdAddWarp: if (const auto* r = committed().find(region)) clipCommand(command::AddSongWarpMarker{region, r->offset + tick - r->start}); break;
        case cmdRemoveWarp: clipCommand(command::RemoveSongWarpMarker{region, warpIndex}); break;
        case cmdDisableWarp: clipCommand(command::SetSongClipWarp{region, {}}, "Disable audio warp"); break;
        case cmdRebuildWarp: controller.retryWarpPreparation();break;
        case cmdDetectTransients: detectTransients(region); break;
        case cmdQuantizeAudio: detectTransients(region, true); break;
        case cmdExtractAudioGroove: {
            if (!onAddGrooveToPool) { say("The Groove Pool is not available."); break; }
            const auto& current = controller.document();
            const auto* placement = committed().find(region);
            if (scope != current.identityScope || placement == nullptr || placement->isPattern()) {
                say("That Song clip changed while the menu was open.");
                break;
            }
            const auto clip = current.placementContent(*placement);
            if (!audio || clip.audio != audio || clip.audioFilePath != path) {
                say("That Song clip's audio changed while the menu was open.");
                break;
            }
            const auto extracted = groove::extractFromClip(*clip.audio, current.bpm);
            if (!extracted.value) { say(extracted.error); break; }
            auto name = clip.audioFileName.trim();
            if (name.isEmpty()) name = juce::File(clip.audioFilePath).getFileNameWithoutExtension();
            if (name.isEmpty()) name = "Audio groove";
            if (!onAddGrooveToPool(name, extracted.value->groove)) break;
            say("Heard " + juce::String(extracted.value->bpm, 1) + " BPM; added the groove to the Groove Pool. Commit or play it live from Create.");
            break;
        }
        case cmdEnvelopeVolume: editEnvelope(region, timeline::ClipEnvelopeTarget::volume); break;
        case cmdEnvelopePan: editEnvelope(region, timeline::ClipEnvelopeTarget::pan); break;
        case cmdEnvelopeVelocity: editEnvelope(region, timeline::ClipEnvelopeTarget::velocity); break;
        case cmdEnvelopeCcOther:
            askForName("Controller number the envelope drives (0-119)", juce::String(committed().find(region) != nullptr ? committed().find(region)->ccController : 1),
                [this, region](const juce::String& text) {
                    const auto value = text.trim();
                    if (value.isEmpty() || !value.containsOnly("0123456789") || !timeline::validEnvelopeController(value.getIntValue())) {
                        say("Enter a controller number from 0 to 119.");
                        return;
                    }
                    editCcEnvelope(region, value.getIntValue());
                });
            break;
        case cmdEnvelopeRemove:
            for (const auto target : {timeline::ClipEnvelopeTarget::volume, timeline::ClipEnvelopeTarget::pan,
                                      timeline::ClipEnvelopeTarget::velocity, timeline::ClipEnvelopeTarget::cc})
                if (const auto* r = committed().find(region); r != nullptr && !r->envelope(target).empty())
                    clipCommand(command::SetSongClipEnvelope{region, target, {}});
            break;
        case cmdEnvelopeLoopBase + 0: case cmdEnvelopeLoopBase + 1: case cmdEnvelopeLoopBase + 2: case cmdEnvelopeLoopBase + 3: case cmdEnvelopeLoopBase + 4:
        case cmdEnvelopeLoopBase + 5: case cmdEnvelopeLoopBase + 6: case cmdEnvelopeLoopBase + 7: case cmdEnvelopeLoopBase + 8: case cmdEnvelopeLoopBase + 9:
        case cmdEnvelopeLoopBase + 10: case cmdEnvelopeLoopBase + 11: case cmdEnvelopeLoopBase + 12: case cmdEnvelopeLoopBase + 13: case cmdEnvelopeLoopBase + 14:
        case cmdEnvelopeLoopBase + 15: case cmdEnvelopeLoopBase + 16: case cmdEnvelopeLoopBase + 17: case cmdEnvelopeLoopBase + 18: case cmdEnvelopeLoopBase + 19: {
            const int entry = id - cmdEnvelopeLoopBase, count = static_cast<int>(envelopeLoops.size());
            const auto target = static_cast<timeline::ClipEnvelopeTarget>(entry / count);
            if (const auto* r = committed().find(region))
                clipCommand(command::SetSongClipEnvelope{region, target, r->envelope(target),
                                                         envelopeLoops[static_cast<std::size_t>(entry % count)].first});
            break;
        }
        case cmdSplit: splitAtCursor(); break; case cmdMute: toggleMuteSelection(); break;
        case cmdSlipLeft: slipSelection(-timeline::ticksPerStep); break; case cmdSlipRight: slipSelection(timeline::ticksPerStep); break;
        case cmdSourceLoop: toggleSourceLoopSelection(); break; case cmdReverse: toggleReverseSelection(); break;
        case cmdNormalize: normalizeSelection(); break; case cmdFade: fadeSelection(); break; case cmdCrossfade: crossfadeSelection(); break;
        case cmdRemoveFades: removeFadesSelection(); break;
        case cmdFadeShapeBase + 0: case cmdFadeShapeBase + 1: case cmdFadeShapeBase + 2: case cmdFadeShapeBase + 3: case cmdFadeShapeBase + 4:
        case cmdFadeShapeBase + 10: case cmdFadeShapeBase + 11: case cmdFadeShapeBase + 12: case cmdFadeShapeBase + 13: case cmdFadeShapeBase + 14:
        case cmdFadeShapeBase + 20: case cmdFadeShapeBase + 21: case cmdFadeShapeBase + 22: case cmdFadeShapeBase + 23: case cmdFadeShapeBase + 24:
            setFadeShapeSelection(static_cast<timeline::FadeEdge>((id - cmdFadeShapeBase) / 10), static_cast<timeline::FadeCurve>((id - cmdFadeShapeBase) % 10));
            break;
        case cmdConsolidate: consolidateSelection(); break;
        case cmdSplitStereo: if (onSplitStereo && selected.size() == 1) onSplitStereo(*selected.begin()); break;
        case cmdSeparateClip: if (onSeparateClip && selected.size() == 1) onSeparateClip(*selected.begin()); break;
        case cmdDuplicate: duplicateSelection(); break; case cmdCopy: copySelection(); break;
        case cmdCut: cutSelection(); break; case cmdDelete: deleteSelection(); break;
        case cmdGroup: groupSelection(); break; case cmdUngroup: ungroupSelection(); break;
        case cmdOpen: if (const auto* r = committed().find(region); r != nullptr) openRegion(*r); break;
        case cmdEditInPlugin: if (const auto* r = committed().find(region); r != nullptr && onEditInPlugin) onEditInPlugin(r->row, r->id); break;
        case cmdNotesFromPlugin: if (const auto* r = committed().find(region); r != nullptr && onNotesFromPlugin) onNotesFromPlugin(r->row, r->id); break;
        case cmdMakeUnique: makePlacementUnique(region); break;
        case cmdDetectChords:
            if (scope == controller.document().identityScope) detectChords(region);
            break;
        case cmdDetectSelectedChords:
            if (scope == controller.document().identityScope && selected == chordSelection) detectChords(chordSelection);
            else say("The Song selection changed while the menu was open.");
            break;
        case cmdFitChords: fitNotesToChords(region); break;
        case cmdLoopParts: if (scope == controller.document().identityScope) makeLoopParts(region); break;
        default:
            if (id == cmdQuickSliceBase) {
                if (scope != controller.document().identityScope || selected != chordSelection) { say("The Song selection changed while the menu was open."); break; }
                const auto result = command::quickMultisampleToRack(controller, selectedAudioSources());
                if (result.changed && onRackSampleCreated) onRackSampleCreated();
                say(result.ok ? juce::String("Added a multisample to Channel Rack.") : result.error);
                break;
            }
            if (id > cmdQuickSliceBase && id <= cmdQuickSliceBase + 99) {
                const auto& current = controller.document();
                const auto* placement = committed().find(region);
                if (scope != current.identityScope || placement == nullptr || placement->isPattern()) { say("That Song clip changed while the menu was open."); break; }
                const auto clip = current.placementContent(*placement);
                if (!audio || clip.audio != audio || clip.audioFilePath != path) { say("That Song clip's audio changed while the menu was open."); break; }
                if (controller.isTrackFrozen(placement->row)) { say("Unfreeze the track before creating a sampler."); break; }
                if (id == cmdQuickSliceBase + 99) {
                    const auto result = command::quickSliceAtAttacks(controller, clip);
                    if (result.changed && onRackSampleCreated) onRackSampleCreated();
                    say(result.ok ? juce::String("Added the sampler to Channel Rack; finding its attacks...") : result.error);
                    break;
                }
                const auto result = command::quickSliceToRack(controller, clip, id - cmdQuickSliceBase);
                if (result.changed && onRackSampleCreated) onRackSampleCreated();
                say(result.ok ? "Added " + juce::String(id - cmdQuickSliceBase) + " slice channels to Channel Rack." : result.error);
            }
            break;
        }
    }

    // Right-click: a menu for what is under the pointer.
    void rightClick(const Hit& hit, const juce::MouseEvent& e) {
        const auto tick = snapTick(tickAtX(static_cast<double>(e.x)), e.mods.isAltDown());
        const auto area = juce::Rectangle<int>(e.x, e.y, 1, 1);
        if (hit.zone == Zone::region) {
            if (!isSelected(hit.region)) setSelection({hit.region});
            setCursor(tick, false);
            const auto target = clipTarget(hit.region, hit.warp, tick);
            launchCommands(clipMenu(target), area, target, [this, target](int id) { clipMenuChosen(target, id); });
        } else if (hit.zone == Zone::lane && hit.displayRow >= 0) {
            const int row = timelineRow(hit.displayRow);
            setFocusRow(row); setCursor(tick, false);
            auto menu = placeMenu(row);
            juce::PopupMenu full;
            full.addSectionHeader(timeline::isPatternRow(row) ? "Place pattern here" : "Place clip here");
            full.addSeparator();
            juce::PopupMenu::MenuItemIterator it(menu, true);
            while (it.next()) full.addItem(it.getItem());
            full.addSeparator();
            const auto target = clipTarget(0, -1, tick);
            addCommands(full, target, {cmdPaste, cmdSelectAll, cmdAddMarker});
            launchCommands(std::move(full), area, target, [this, row, tick](int id) {
                if (id == placeNewClip) newClipHere(row, tick);
                else if (id == placePartsOnDrop) partsOnDrop = !partsOnDrop;
                else if (id >= placePatternBase && id < placePatternBase + 1000) place(row, id - placePatternBase, tick);
                else if (id >= placeSceneBase && id < placeSceneBase + 1000) place(row, id - placeSceneBase, tick);
            });
        } else if (hit.zone == Zone::chordStrip) {
            enum { add = 8001, jump, loop, resize, remove, splitChord, joinChord, addChordFromClips, fitChordToClips, selectChordClips,
                   moveChord, swapPreviousChord, swapNextChord, voicingChord, rootBase = 8100, qualityBase = 8200, trackBase = 8300, arpeggioBase = 8500,
                   bassBase = 8700, pulsesBase = 8900, descendingBase = 9100, octaveBassBase = 9300, upDownBase = 9700,
                   suggestNextBase = 10000, suggestInsteadBase = 10100 };
            const auto scope = controller.document().identityScope;
            constexpr int zoomChord = 8050, copyChord = 8051, saveAllChords = 8052, saveSectionChords = 8053;
            const auto playPosition = cursor;
            const auto* found = committed().findChord(hit.chord);
            const auto expected = found ? *found : timeline::SongChord{};
            const auto* joinCandidate = found ? committed().chordAt(expected.end) : nullptr;
            const auto adjacent = joinCandidate && joinCandidate->start == expected.end
                && joinCandidate->root == expected.root && joinCandidate->quality == expected.quality && joinCandidate->shape == expected.shape
                ? *joinCandidate : timeline::SongChord{};
            timeline::SongChord previousNeighbour{}, nextNeighbour{};
            if (found)
                for (const auto& chord : committed().chords) {
                    if (chord.end <= expected.start) previousNeighbour = chord;
                    if (chord.start >= expected.end && nextNeighbour.id == 0) nextNeighbour = chord;
                }
            const auto start = committed().loopStart, end = committed().loopEnd;
            const auto& key = controller.document().musicalScale;
            const int createRoot = key.defined && key.valid() ? key.rootPitchClass : 0;
            juce::PopupMenu menu, roots, qualities, destinations;
            std::vector<TrackId> tracks;
            menu.addItem(add, "Create " + juce::String(timeline::chordRootName(createRoot)) + " Major chord from loop", !found);
            const auto selectedRange = selectionRange();
            menu.addItem(addChordFromClips, "Create chord from selected clips", selectedRange.first < selectedRange.second);
            // INTEL-01: what could come next (after this chord, or in the loop range) and what could stand in for it.
            const auto space = suggestionSpace(found ? std::optional{expected} : std::nullopt);
            std::vector<timeline::SongChord> earlier;
            for (const auto& c : committed().chords) if (space && c.end <= space->first) earlier.push_back(c);
            const auto nextChords = space ? music::suggestNextChords(key, earlier, 6) : std::vector<music::ChordSuggestion>{};
            const auto insteadChords = found ? music::suggestReplacements(key, committed().chords, expected.id, melodyClasses(expected.start, expected.end), 8)
                                             : std::vector<music::ChordSuggestion>{};
            const auto listed = [](const char* prefix, const std::vector<music::ChordSuggestion>& list, int base) {
                juce::PopupMenu sub;
                for (std::size_t i = 0; i < list.size(); ++i)
                    sub.addItem(base + static_cast<int>(i), juce::String(prefix) + timeline::chordRootName(list[i].root) + " "
                        + timeline::chordQualityName(list[i].quality) + "  -  " + juce::String(list[i].reason));
                return sub;
            };
            menu.addSubMenu("Suggest next chord", listed("Next: ", nextChords, suggestNextBase), !nextChords.empty());
            if (found) menu.addSubMenu("Suggest a replacement", listed("Instead: ", insteadChords, suggestInsteadBase), !insteadChords.empty());
            if (found) {
                for (int r = 0; r < 12; ++r) roots.addItem(rootBase + r, timeline::chordRootName(r), true, expected.root == r);
                for (int q = 0; q < timeline::chordQualityCount; ++q) qualities.addItem(qualityBase + q, timeline::chordQualityName(static_cast<ChordType>(q)), true, static_cast<int>(expected.quality) == q);
                menu.addSubMenu("Root", roots); menu.addSubMenu("Quality", qualities);
                menu.addItem(voicingChord, "Voicing and bass note...");   // REQ-43
                for (int row = 0; row < controller.document().trackCount(); ++row) {
                    tracks.push_back(controller.document().trackId(TrackRole::session, row));
                    destinations.addItem(trackBase + row, juce::String(row + 1) + ". " + laneName(row),
                                         !controller.isTrackFrozen(row) && controller.canEditMidiClips());
                }
                menu.addSubMenu("Create MIDI clip on", destinations);
                menu.addSubMenu("Create arpeggio MIDI on", styledDestinations(arpeggioBase));
                menu.addSubMenu("Create descending arpeggio MIDI on", styledDestinations(descendingBase));
                menu.addSubMenu("Create up-down arpeggio MIDI on", styledDestinations(upDownBase));
                menu.addSubMenu("Create bass line MIDI on", styledDestinations(bassBase));
                menu.addSubMenu("Create octave bass MIDI on", styledDestinations(octaveBassBase));
                menu.addSubMenu("Create chord pulses MIDI on", styledDestinations(pulsesBase));
                menu.addItem(jump, "Go to chord start");
                const auto copyEnd = playPosition + (expected.end - expected.start);
                menu.addItem(copyChord, "Copy chord to playhead", committed().chords.size() < timeline::maxChords
                             && copyEnd <= committed().length() && committed().chordsOverlapping(playPosition, copyEnd).empty());
                const auto moveEnd = playPosition + (expected.end - expected.start);
                const auto moveBlocked = committed().chordsOverlapping(playPosition, moveEnd);
                const bool moveClear = moveEnd <= committed().length()
                    && (moveBlocked.empty() || (moveBlocked.size() == 1 && moveBlocked.front().id == expected.id));
                menu.addItem(moveChord, "Move chord to playhead", playPosition != expected.start && moveClear);
                menu.addItem(swapPreviousChord, "Swap with previous chord", previousNeighbour.id != 0);
                menu.addItem(swapNextChord, "Swap with next chord", nextNeighbour.id != 0);
                menu.addItem(zoomChord, "Zoom to chord");
                menu.addItem(loop, "Loop this chord");
                menu.addItem(splitChord, "Split chord at play position",
                             playPosition - expected.start >= timeline::ticksPerStep
                                 && expected.end - playPosition >= timeline::ticksPerStep);
                menu.addItem(joinChord, "Join with next matching chord", adjacent.id != 0);
                menu.addItem(selectChordClips, "Select clips in chord",
                             !clipsOverlapping(expected.start, expected.end).empty());
                menu.addItem(fitChordToClips, "Fit chord to selected clips",
                             selectedRange.first < selectedRange.second
                                 && selectedRange != std::pair{expected.start, expected.end});
                menu.addItem(resize, "Use current loop as chord range"); menu.addItem(remove, "Delete chord");
            }
            // REQ-44: the chord track, or the part of it in this chord's section, as a progression for any project.
            std::pair<std::int64_t, std::int64_t> inSection{};
            if (found)
                for (const auto& section : committed().sections)
                    if (expected.start >= section.start && expected.start < section.end) inSection = {section.start, section.end};
            menu.addSeparator();
            menu.addItem(saveAllChords, "Save all chords as a progression", !committed().chords.empty());
            if (inSection.second > inSection.first) menu.addItem(saveSectionChords, "Save this section's chords as a progression");
            launch(std::move(menu), area, [this, scope, expected, start, end, createRoot, playPosition, adjacent,
                                           previousNeighbour, nextNeighbour, selectedRange, tracks = std::move(tracks),
                                           space, nextChords, insteadChords, inSection](int id) {
                if (scope != controller.document().identityScope) return;
                if (id == saveAllChords) { saveChordProgression(0, committed().length()); return; }
                if (id == saveSectionChords) { saveChordProgression(inSection.first, inSection.second); return; }
                if (id == add) {
                    if (committed().loopStart == start && committed().loopEnd == end) addChordFromLoop(createRoot);
                    return;
                }
                if (id >= suggestNextBase && id - suggestNextBase < static_cast<int>(nextChords.size())) {
                    const auto& pick = nextChords[static_cast<std::size_t>(id - suggestNextBase)];
                    if (space && suggestionSpace(expected.id != 0 ? std::optional{expected} : std::nullopt) == space)
                        songCommand(command::AddSongChord{space->first, space->second, pick.root, pick.quality}, "Add suggested chord");
                    return;
                }
                if (id == addChordFromClips) {
                    if (selectedRange.first < selectedRange.second && selectionRange() == selectedRange)
                        songCommand(command::AddSongChord{selectedRange.first, selectedRange.second, createRoot, ChordType::major});
                    return;
                }
                const auto* now = committed().findChord(expected.id);
                if (!now || *now != expected) return;
                auto next = expected;
                if (id == jump) setCursor(expected.start);
                else if (id == copyChord) {
                    if (cursor != playPosition) return;
                    command::AddSongChord copy{playPosition, playPosition + (expected.end - expected.start), expected.root, expected.quality};
                    copy.shape = expected.shape;
                    songCommand(copy, "Copy Song chord");
                }
                else if (id == moveChord) {
                    if (cursor != playPosition || playPosition == expected.start) return;
                    next.start = playPosition;
                    next.end = playPosition + (expected.end - expected.start);
                    songCommand(command::EditSongChord{next.id, next.start, next.end, next.root, next.quality, next.shape}, "Move Song chord");
                }
                else if (id == swapPreviousChord || id == swapNextChord) {
                    const auto neighbour = id == swapPreviousChord ? previousNeighbour : nextNeighbour;
                    const auto* currentNeighbour = committed().findChord(neighbour.id);
                    if (!currentNeighbour || *currentNeighbour != neighbour) return;
                    const auto& earlier = expected.start < neighbour.start ? expected : neighbour;
                    const auto& later = expected.start < neighbour.start ? neighbour : expected;
                    const auto lengthEarlier = earlier.end - earlier.start, lengthLater = later.end - later.start;
                    const auto gap = later.start - earlier.end;
                    const auto laterStart = earlier.start;
                    const auto earlierStart = earlier.start + lengthLater + gap;
                    const auto laterEnd = laterStart + lengthLater, earlierEnd = earlierStart + lengthEarlier;
                    for (const auto& chord : committed().chords) {
                        if (chord.id == earlier.id || chord.id == later.id) continue;
                        if ((chord.start < laterEnd && chord.end > laterStart)
                            || (chord.start < earlierEnd && chord.end > earlierStart)) {
                            say("Another chord is in the way of that swap.");
                            return;
                        }
                    }
                    // Remove both first so neither temporary range overlaps the other.
                    const auto result = command::CommandEngine(controller).batch({
                        command::RemoveSongChord{earlier.id},
                        command::RemoveSongChord{later.id},
                        command::AddSongChord{laterStart, laterEnd, later.root, later.quality, later.id, later.shape},
                        command::AddSongChord{earlierStart, earlierEnd, earlier.root, earlier.quality, earlier.id, earlier.shape}},
                        "Swap Song chords");
                    if (!result.ok) say(result.error);
                    else if (result.changed) afterEdit();
                }
                else if (id == zoomChord) zoomToRange(expected.start, expected.end);
                else if (id == loop) loopChord(expected, scope);
                else if (id == splitChord) {
                    if (cursor != playPosition || playPosition - expected.start < timeline::ticksPerStep
                        || expected.end - playPosition < timeline::ticksPerStep) return;
                    command::AddSongChord second{playPosition, expected.end, expected.root, expected.quality};
                    second.shape = expected.shape;
                    const auto result = command::CommandEngine(controller).batch({
                        command::EditSongChord{expected.id, expected.start, playPosition, expected.root, expected.quality, expected.shape},
                        second}, "Split Song chord");
                    if (!result.ok) say(result.error);
                    else if (result.changed) afterEdit();
                }
                else if (id == joinChord) {
                    const auto* currentNext = committed().findChord(adjacent.id);
                    if (!currentNext || *currentNext != adjacent) return;
                    const auto result = command::CommandEngine(controller).batch({
                        command::RemoveSongChord{adjacent.id},
                        command::EditSongChord{expected.id, expected.start, adjacent.end, expected.root, expected.quality, expected.shape}},
                        "Join Song chords");
                    if (!result.ok) say(result.error);
                    else if (result.changed) afterEdit();
                }
                else if (id == selectChordClips) {
                    const auto ids = clipsOverlapping(expected.start, expected.end);
                    if (!ids.empty()) setSelection(ids);
                }
                else if (id == fitChordToClips) {
                    if (selectedRange.first >= selectedRange.second || selectionRange() != selectedRange) return;
                    next.start = selectedRange.first;
                    next.end = selectedRange.second;
                    updateChord(expected, next, scope);
                }
                else if (id >= suggestInsteadBase && id - suggestInsteadBase < static_cast<int>(insteadChords.size())) {
                    const auto& pick = insteadChords[static_cast<std::size_t>(id - suggestInsteadBase)];
                    next.root = pick.root; next.quality = pick.quality; next.shape = {}; updateChord(expected, next, scope);
                }
                else if (id == remove) removeChord(expected, scope);
                else if (id == resize && committed().loopStart == start && committed().loopEnd == end) { next.start = start; next.end = end; updateChord(expected, next, scope); }
                else if (id >= rootBase && id < rootBase + 12) { next.root = id - rootBase; next.shape.bass = -1; updateChord(expected, next, scope); }
                else if (id == voicingChord) showVoicingEditor(expected, scope);
                else if (id >= qualityBase && id < qualityBase + timeline::chordQualityCount) { next.quality = static_cast<ChordType>(id - qualityBase); updateChord(expected, next, scope); }
                else if (id >= trackBase && id - trackBase < static_cast<int>(tracks.size())) {
                    createHarmonicMidi({scope, tracks[id - trackBase], expected});
                }
                else if (id >= arpeggioBase && id - arpeggioBase < static_cast<int>(tracks.size()))
                    createHarmonicMidi({scope, tracks[id - arpeggioBase], expected, song_placement::HarmonicStyle::arpeggio});
                else if (id >= descendingBase && id - descendingBase < static_cast<int>(tracks.size()))
                    createHarmonicMidi({scope, tracks[id - descendingBase], expected, song_placement::HarmonicStyle::descendingArpeggio});
                else if (id >= upDownBase && id - upDownBase < static_cast<int>(tracks.size()))
                    createHarmonicMidi({scope, tracks[id - upDownBase], expected, song_placement::HarmonicStyle::upDownArpeggio});
                else if (id >= bassBase && id - bassBase < static_cast<int>(tracks.size()))
                    createHarmonicMidi({scope, tracks[id - bassBase], expected, song_placement::HarmonicStyle::bass});
                else if (id >= octaveBassBase && id - octaveBassBase < static_cast<int>(tracks.size()))
                    createHarmonicMidi({scope, tracks[id - octaveBassBase], expected, song_placement::HarmonicStyle::octaveBass});
                else if (id >= pulsesBase && id - pulsesBase < static_cast<int>(tracks.size()))
                    createHarmonicMidi({scope, tracks[id - pulsesBase], expected, song_placement::HarmonicStyle::pulses});
            });
        } else if (hit.zone == Zone::sectionStrip) {
            enum { add = 7001, jump, loop, rename, resize, remove, moveHere, copyHere, swapPrevious, swapNext, selectClips, addFromSelection, zoomSection, fitSectionToClips, trackBase = 7100, arpeggioBase = 7300, bassBase = 7500, pulsesBase = 7700, descendingBase = 7900, octaveBassBase = 9500, upDownBase = 9900 };
            constexpr int splitSection = 7050, joinNextSection = 7051, transposeUp = 7052, transposeDown = 7053;
            const auto target = cursor;   // where the play position was when the menu opened
            const auto scope = controller.document().identityScope;
            const auto* found = committed().findSection(hit.section);
            const auto expected = found ? *found : timeline::Section{};
            const auto start = committed().loopStart, end = committed().loopEnd;
            juce::PopupMenu menu, colours, destinations;
            std::vector<TrackId> tracks;
            const auto chords = found ? committed().chordsOverlapping(found->start, found->end) : std::vector<timeline::SongChord>{};
            // The sections just before and after this one (an id of 0 where there is none).
            std::pair<timeline::Section, timeline::Section> neighbours;
            if (found)
                for (const auto& s : committed().sections) {
                    if (s.end <= found->start) neighbours.first = s;
                    if (s.start >= found->end && neighbours.second.id == 0) neighbours.second = s;
                }
            const auto selectedRange = selectionRange();
            menu.addItem(add, "Create section from loop", !found);
            menu.addItem(addFromSelection, "Create section from selected clips",
                         selectedRange.first < selectedRange.second);
            if (found) {
                menu.addItem(jump, "Go to section start"); menu.addItem(loop, "Loop this section");
                menu.addItem(zoomSection, "Zoom to section");
                menu.addItem(splitSection, "Split section at play position",
                             target - found->start >= timeline::ticksPerStep && found->end - target >= timeline::ticksPerStep);
                menu.addItem(selectClips, "Select clips in section",
                             !clipsOverlapping(expected.start, expected.end).empty());
                menu.addItem(rename, "Rename section..."); menu.addItem(resize, "Use current loop as section range");
                menu.addItem(fitSectionToClips, "Fit section to selected clips",
                             selectedRange.first < selectedRange.second
                                 && selectedRange != std::pair{expected.start, expected.end});
                // The section, its clips and wholly-contained chords move; tempo, markers, automation and the loop stay.
                menu.addItem(moveHere, "Move section, clips and chords to playhead (tempo and automation stay)", target != found->start);
                menu.addItem(copyHere, "Copy section, clips and chords to playhead", target >= found->end || target + (found->end - found->start) <= found->start);
                // Reordering (T2-04): the sections are kept in Song order, so the neighbours are the ones on either side.
                menu.addItem(swapPrevious, "Swap with previous section", neighbours.first.id != 0);
                menu.addItem(swapNext, "Swap with next section", neighbours.second.id != 0);
                menu.addItem(joinNextSection, "Join with next section",
                             neighbours.second.id != 0 && neighbours.second.start == found->end);
                for (int c = 0; c < 8; ++c) colours.addColouredItem(cmdColourBase + c, "Colour " + juce::String(c + 1), ui::trackColour(c));
                menu.addSubMenu("Colour", colours); menu.addItem(remove, "Delete section");
                for (int row = 0; row < controller.document().trackCount(); ++row) {
                    tracks.push_back(controller.document().trackId(TrackRole::session, row));
                    destinations.addItem(trackBase + row, juce::String(row + 1) + ". " + laneName(row),
                                         !controller.isTrackFrozen(row) && controller.canEditMidiClips());
                }
                const bool hasContainedChord = std::any_of(chords.begin(), chords.end(), [&](const auto& chord) {
                    return chord.start >= expected.start && chord.end <= expected.end;
                });
                juce::PopupMenu transpose;
                transpose.addItem(transposeUp, "Up one semitone");
                transpose.addItem(transposeDown, "Down one semitone");
                menu.addSubMenu("Transpose contained chords", transpose, hasContainedChord);
                menu.addSubMenu("Create progression MIDI on", destinations, !chords.empty());
                menu.addSubMenu("Create arpeggio MIDI on", styledDestinations(arpeggioBase), !chords.empty());
                menu.addSubMenu("Create descending arpeggio MIDI on", styledDestinations(descendingBase), !chords.empty());
                menu.addSubMenu("Create up-down arpeggio MIDI on", styledDestinations(upDownBase), !chords.empty());
                menu.addSubMenu("Create bass line MIDI on", styledDestinations(bassBase), !chords.empty());
                menu.addSubMenu("Create octave bass MIDI on", styledDestinations(octaveBassBase), !chords.empty());
                menu.addSubMenu("Create chord pulses MIDI on", styledDestinations(pulsesBase), !chords.empty());
            }
            launch(std::move(menu), area, [this, scope, expected, start, end, target, chords, neighbours, selectedRange,
                                                tracks = std::move(tracks)](int id) {
                if (scope != controller.document().identityScope) return;
                if (id == add) {
                    if (committed().loopStart == start && committed().loopEnd == end) addSectionFromLoop();
                    return;
                }
                if (id == addFromSelection) {
                    if (selectedRange.first < selectedRange.second && selectionRange() == selectedRange)
                        addSection(selectedRange.first, selectedRange.second);
                    return;
                }
                const auto* now = committed().findSection(expected.id);
                if (!now || *now != expected) return;
                auto next = expected;
                if (id == jump) setCursor(expected.start);
                else if (id == zoomSection) zoomToRange(expected.start, expected.end);
                else if (id == transposeUp || id == transposeDown) {
                    if (committed().chordsOverlapping(expected.start, expected.end) != chords) return;
                    std::vector<command::Command> edits;
                    for (const auto& chord : chords) {
                        if (chord.start < expected.start || chord.end > expected.end) continue;
                        const int root = (chord.root + (id == transposeUp ? 1 : 11)) % 12;
                        auto shape = chord.shape;
                        if (shape.bass >= 0) shape.bass = (shape.bass + (id == transposeUp ? 1 : 11)) % 12;
                        edits.emplace_back(command::EditSongChord{chord.id, chord.start, chord.end, root, chord.quality, shape});
                    }
                    if (edits.empty()) return;
                    const auto result = command::CommandEngine(controller).batch(edits, "Transpose section chords");
                    if (!result.ok) say(result.error);
                    else if (result.changed) afterEdit();
                }
                else if (id == splitSection) {
                    if (cursor != target || target - expected.start < timeline::ticksPerStep
                        || expected.end - target < timeline::ticksPerStep) return;
                    const auto name = juce::String::fromUTF8(expected.name.c_str());
                    const auto result = command::CommandEngine(controller).batch({
                        command::EditSongSection{expected.id, expected.start, target, name, expected.colour},
                        command::AddSongSection{target, expected.end, name, expected.colour}}, "Split Song section");
                    if (!result.ok) say(result.error);
                    else if (result.changed) afterEdit();
                }
                else if (id == selectClips) {
                    const auto ids = clipsOverlapping(expected.start, expected.end);
                    if (!ids.empty()) setSelection(ids);
                }
                else if (id == loop) loopSection(expected, scope);
                else if (id == remove) removeSection(expected, scope);
                else if (id == moveHere) moveSectionTo(expected, target, scope);
                else if (id == copyHere) copySectionTo(expected, target, scope);
                else if (id == swapPrevious) swapSections(expected, neighbours.first, scope);
                else if (id == swapNext) swapSections(expected, neighbours.second, scope);
                else if (id == joinNextSection) {
                    const auto* adjacent = committed().findSection(neighbours.second.id);
                    if (!adjacent || *adjacent != neighbours.second || adjacent->start != expected.end) return;
                    const auto result = command::CommandEngine(controller).batch({
                        command::RemoveSongSection{adjacent->id},
                        command::EditSongSection{expected.id, expected.start, adjacent->end,
                            juce::String::fromUTF8(expected.name.c_str()), expected.colour}}, "Join Song sections");
                    if (!result.ok) say(result.error);
                    else if (result.changed) afterEdit();
                }
                else if (id >= trackBase && id - trackBase < static_cast<int>(tracks.size())) {
                    createHarmonicMidi({scope, tracks[id - trackBase], song_placement::SectionProgression{expected, chords}});
                }
                else if (id >= arpeggioBase && id - arpeggioBase < static_cast<int>(tracks.size()))
                    createHarmonicMidi({scope, tracks[id - arpeggioBase], song_placement::SectionProgression{expected, chords}, song_placement::HarmonicStyle::arpeggio});
                else if (id >= descendingBase && id - descendingBase < static_cast<int>(tracks.size()))
                    createHarmonicMidi({scope, tracks[id - descendingBase], song_placement::SectionProgression{expected, chords}, song_placement::HarmonicStyle::descendingArpeggio});
                else if (id >= upDownBase && id - upDownBase < static_cast<int>(tracks.size()))
                    createHarmonicMidi({scope, tracks[id - upDownBase], song_placement::SectionProgression{expected, chords}, song_placement::HarmonicStyle::upDownArpeggio});
                else if (id >= bassBase && id - bassBase < static_cast<int>(tracks.size()))
                    createHarmonicMidi({scope, tracks[id - bassBase], song_placement::SectionProgression{expected, chords}, song_placement::HarmonicStyle::bass});
                else if (id >= octaveBassBase && id - octaveBassBase < static_cast<int>(tracks.size()))
                    createHarmonicMidi({scope, tracks[id - octaveBassBase], song_placement::SectionProgression{expected, chords}, song_placement::HarmonicStyle::octaveBass});
                else if (id >= pulsesBase && id - pulsesBase < static_cast<int>(tracks.size()))
                    createHarmonicMidi({scope, tracks[id - pulsesBase], song_placement::SectionProgression{expected, chords}, song_placement::HarmonicStyle::pulses});
                else if (id == resize && committed().loopStart == start && committed().loopEnd == end) { next.start = start; next.end = end; updateSection(expected, next, scope); }
                else if (id == fitSectionToClips && selectedRange.first < selectedRange.second && selectionRange() == selectedRange) {
                    next.start = selectedRange.first;
                    next.end = selectedRange.second;
                    updateSection(expected, next, scope);
                }
                else if (id >= cmdColourBase && id < cmdColourBase + 8) { next.colour = static_cast<std::uint8_t>(id - cmdColourBase); updateSection(expected, next, scope); }
                else if (id == rename) askForName("Rename section", juce::String::fromUTF8(expected.name.c_str()), [this, expected, scope](const juce::String& text) {
                    auto edited = expected; edited.name = text.toStdString(); updateSection(expected, edited, scope);
                });
            });
        } else if (hit.zone == Zone::markerStrip && hit.marker != 0) {
            selected.clear(); selectedMarker = hit.marker; stateChanged();
            juce::PopupMenu menu, colours;
            for (int c = 0; c < 8; ++c) colours.addColouredItem(cmdColourBase + c, "Colour " + juce::String(c + 1), ui::trackColour(c));
            menu.addItem(cmdJump, "Play from here");
            menu.addItem(cmdRename, "Rename...");
            menu.addSubMenu("Colour", colours);
            const auto* noted = markerById(hit.marker);
            menu.addItem(cmdMarkerNote, "Note...", true, noted != nullptr && !noted->note.empty());
            menu.addItem(cmdLockMarker, "Lock to timecode", true, noted != nullptr && noted->lockSeconds >= 0.0);   // PARITY-43
            menu.addItem(cmdRemoveMarker, "Delete marker");
            launch(std::move(menu), area, [this, marker = hit.marker](int id) {
                if (id == cmdJump) { if (const auto* m = markerById(marker)) setCursor(m->tick); }
                else if (id == cmdRename) renameMarker(marker);
                else if (id == cmdRemoveMarker) removeMarker(marker);
                else if (id == cmdMarkerNote) editMarkerNote(marker);
                else if (id == cmdLockMarker) { if (const auto* m = markerById(marker)) songCommand(command::SetSongMarkerLock{marker, m->lockSeconds < 0.0}); }
                else if (id >= cmdColourBase && id < cmdColourBase + 8) colourMarker(marker, id - cmdColourBase);
            });
        } else if (hit.zone == Zone::ruler && hit.meterBar >= 0) {
            juce::PopupMenu menu;
            menu.addItem(cmdJump, "Play from here");
            menu.addItem(cmdMeter, "Change time signature...");
            menu.addItem(cmdRemoveMeter, "Delete time signature change");
            launch(std::move(menu), area, [this, bar = hit.meterBar](int id) {
                if (id == cmdJump) setCursor(committed().tickOfBar(bar));
                else if (id == cmdMeter) askMeter(bar);
                else if (id == cmdRemoveMeter) removeMeterChange(bar);
            });
        } else if (hit.zone == Zone::ruler && hit.tempo >= 0) {
            juce::PopupMenu menu;
            menu.addItem(cmdJump, "Play from here");
            menu.addItem(cmdTempo, "Change tempo...");
            menu.addItem(cmdRemoveTempo, "Delete tempo change");
            launch(std::move(menu), area, [this, at = hit.tempo](int id) {
                if (id == cmdJump) setCursor(at);
                else if (id == cmdTempo) askTempo(at);
                else if (id == cmdRemoveTempo) removeTempoChange(at);
            });
        } else if (hit.zone == Zone::markerStrip || hit.zone == Zone::ruler) {
            juce::PopupMenu menu;
            menu.addItem(cmdAddMarker, "Add marker here");
            addNotesSubmenu(menu);
            addScoringSubmenu(menu);
            if (hit.zone == Zone::ruler) {
                menu.addItem(cmdConsolidate, "Consolidate time selection (Ctrl+J)", timeSelection.has_value() && onConsolidate != nullptr);
                if (onSeparateRange) menu.addItem(cmdSeparateRange, "Separate time selection into stems...", timeSelection.has_value());
                menu.addSeparator();
                menu.addItem(cmdTempo, "Add tempo change here...", tick > 0);
                {   // PARITY-24 part 3: the ramp's shape is chosen first, then its end tempo is asked for.
                    juce::PopupMenu ramp;
                    static constexpr const char* shapes[] = {"Straight...", "Ease in (slow, then faster)...", "Ease out (fast, then slower)...", "S-curve (gentle at both ends)..."};
                    for (int s = 0; s < tempo_ramp::shapeCount; ++s) ramp.addItem(cmdRampShapeBase + s, shapes[s]);
                    menu.addSubMenu("Ramp tempo from the cursor to here", ramp, cursor > 0 && tick > cursor);
                }
                menu.addItem(cmdRemoveTempo, "Remove all tempo changes", !committed().tempoChanges.empty());
                menu.addSeparator();
                const auto bar = static_cast<int>(committed().meterMap().barAt(static_cast<double>(tick)).index);
                menu.addItem(cmdMeter, "Time signature from bar " + juce::String(bar + 1) + "...", bar < committed().lengthBars);
                menu.addItem(cmdRemoveMeter, "Remove all time signature changes", !committed().meterChanges.empty());
            }
            launch(std::move(menu), area, [this, tick](int id) {
                if (id == cmdAddMarker) { setCursor(tick, false); addMarkerAtCursor(); }
                else if (handleNoteListChoice(id)) {}
                else if (handleScoringChoice(id, tick)) {}
                else if (id == cmdConsolidate && timeSelection) consolidateSelection();
                else if (id == cmdSeparateRange && timeSelection && onSeparateRange) onSeparateRange(selected, timeSelection->first, timeSelection->second);
                else if (id == cmdTempo) askTempo(tick);
                else if (id >= cmdRampShapeBase && id < cmdRampShapeBase + tempo_ramp::shapeCount)
                    askTempoRamp(cursor, tick, static_cast<tempo_ramp::Shape>(id - cmdRampShapeBase));
                else if (id == cmdRemoveTempo) songCommand(command::ClearTempoChanges{});
                else if (id == cmdMeter) askMeter(static_cast<int>(committed().meterMap().barAt(static_cast<double>(tick)).index));
                else if (id == cmdRemoveMeter) songCommand(command::ClearMeterChanges{});
            });
        } else if (hit.zone == Zone::loopStrip) {
            juce::PopupMenu menu;
            const auto target = clipTarget(0, -1, tick);
            addCommands(menu, target, {cmdToggleLoop, cmdLoopSelection});
            launchCommands(std::move(menu), area, target);
        } else if (hit.zone == Zone::take) {
            selectTake(hit.take);
            const int track = timelineRow(hit.displayRow);
            setFocusRow(track);
            if (e.x >= headerWidth) setCursor(tick, false);
            const auto* take = takeById(hit.take);
            if (take == nullptr) return;
            const auto& t = committed();
            const bool ready = canComp(*take);
            juce::PopupMenu menu;
            menu.addSectionHeader("Take " + juce::String(hit.takeLane + 1));
            menu.addItem(cmdPlayTake, "Play this take", ready);
            menu.addItem(cmdPlayTakeLoop, "Play this take in the loop range", ready && t.loopStart >= take->start && t.loopEnd <= take->end());
            menu.addSeparator();
            menu.addItem(cmdForgetTake, "Forget take", !controller.isBusy() && !controller.isRecording());
            menu.addItem(cmdTakeLanes, "Hide take lanes");
            launch(std::move(menu), area, [this, id = hit.take, track](int chosen) {
                if (chosen == cmdPlayTake) playWholeTake(id);
                else if (chosen == cmdPlayTakeLoop) compFromTake(id, committed().loopStart, committed().loopEnd);
                else if (chosen == cmdForgetTake) forgetTake(id);
                else if (chosen == cmdTakeLanes) setTakeLanesShown(track, false);
            });
        } else if (hit.zone == Zone::header && hit.displayRow >= 0 && !timeline::isPatternRow(timelineRow(hit.displayRow))) {
            const int track = timelineRow(hit.displayRow);
            launchCommands(recordingMenu(track), area, trackTarget(track), [this, track](int id) { recordingMenuChosen(track, id); });
        }
    }

    // ---- recording settings of a track (header) -------------------------------------------------------------------
public:
    // Enabled audio inputs of the current device, in the order the audio callback receives them. Set by the owner.
    std::function<juce::StringArray()> inputNames;
    // ---- track folders (PARITY-32) ---------------------------------------------------------------------------
    juce::Rectangle<int> folderToggleRect(int displayRow) const { return {headerWidth - 88, rowTop(displayRow) + 8, 16, 16}; }
    bool isFolderLead(int track) const {
        const auto& d = controller.document();
        const auto id = d.trackId(TrackRole::session, track);
        const auto* folder = d.trackFolders.folderOf(id);
        return folder != nullptr && folder->members.front() == id;
    }
    bool setTrackFolders(TrackFolders next, const juce::String& label) {
        const auto result = command::CommandEngine(controller).batch({command::SetTrackFolders{std::move(next)}}, label);
        if (!result.ok && result.error.isNotEmpty()) say(result.error);
        if (result.ok && result.changed) {
            if (rowHidden(timeline::isPatternRow(focus) ? -1 : focus))   // focus was inside a folder that just closed: move it to the folder's row
                if (const auto* f = controller.document().trackFolders.folderOf(controller.document().trackId(TrackRole::session, focus)))
                    if (const int lead = controller.document().trackSlot(f->members.front(), TrackRole::session); lead >= 0) setFocusRow(lead);
            scrollYpx = std::clamp(scrollYpx, 0, maxScrollY());
            repaint(); notifyView();
        }
        return result.ok && result.changed;
    }
    bool toggleFolder(int track) {
        const auto& d = controller.document();
        const auto* folder = d.trackFolders.folderOf(d.trackId(TrackRole::session, track));
        if (folder == nullptr) return false;
        auto next = d.trackFolders;
        next.toggle(folder->id);
        return setTrackFolders(std::move(next), folder->collapsed ? "Expand " + juce::String(folder->name) : "Collapse " + juce::String(folder->name));
    }
    void folderMenuChosen(int track, int id) {
        const auto& d = controller.document();
        const auto tid = d.trackId(TrackRole::session, track);
        const auto* mine = d.trackFolders.folderOf(tid);
        auto next = d.trackFolders;
        if (id == cmdFolderNew && mine == nullptr) {
            if (next.create("Folder " + std::to_string(next.all().size() + 1), {tid}) == 0) { say("The project already has the most folders allowed (" + juce::String(static_cast<int>(maxTrackFolders)) + ")."); return; }
            setTrackFolders(std::move(next), "Start a track folder");
        } else if (id == cmdFolderAddAbove && mine == nullptr && track > 0) {
            if (const auto* above = d.trackFolders.folderOf(d.trackId(TrackRole::session, track - 1)); above && next.addMember(above->id, tid))
                setTrackFolders(std::move(next), "Add a track to a folder");
        } else if (id == cmdFolderToggle && mine != nullptr) {
            toggleFolder(track);
        } else if (id == cmdFolderLeave && mine != nullptr) {
            next.removeTrack(tid);
            setTrackFolders(std::move(next), "Take a track out of its folder");
        } else if (id == cmdFolderLink && mine != nullptr) {
            const bool link = !mine->linkParameters;
            next.setLinkParameters(mine->id, link);
            setTrackFolders(std::move(next), link ? "Link plugin parameters in a folder" : "Unlink plugin parameters in a folder");
        } else if (id == cmdFolderDissolve && mine != nullptr) {
            next.remove(mine->id);
            setTrackFolders(std::move(next), "Dissolve a track folder");
        } else if (id == cmdFolderRename && mine != nullptr) {
            askForName("Rename folder", juce::String(mine->name), [this, folderId = mine->id](const juce::String& text) {
                auto renamed = controller.document().trackFolders;
                if (text.isNotEmpty() && renamed.rename(folderId, text.toStdString())) setTrackFolders(std::move(renamed), "Rename a track folder");
            });
        }
    }
    // ---- track versions (PARITY-32) --------------------------------------------------------------------------
    // What a row's header says: the folder's name when it stands for a closed folder, else the track's name, with the
    // version that is playing when the track has several.
    juce::String headerName(int row) const {
        if (timeline::isPatternRow(row)) return "Pattern lane " + juce::String(row - timeline::rackRowBase + 1);
        const auto& d = controller.document();
        const auto id = d.trackId(TrackRole::session, row);
        if (const auto* folder = d.trackFolders.folderOf(id); folder != nullptr && folder->collapsed && folder->members.front() == id)
            return juce::String(folder->name) + " (" + juce::String(static_cast<int>(folder->members.size())) + ")";
        auto name = d.tracks[static_cast<std::size_t>(row)].name;
        for (const auto* v : committed().versionsOf(row)) if (v->active) name << " [" << juce::String::fromUTF8(v->name.c_str()) << "]";
        return name;
    }
    void versionMenuChosen(int track, int id) {
        using Action = command::TrackVersionAction;
        int playing = 0, number = 0;
        std::string current;
        for (const auto* v : controller.timeline().versionsOf(track)) { ++number; if (v->active) { playing = number; current = v->name; } }
        const auto edit = [this, track](Action action, int version, std::string name = {}) {
            if (clipCommand(command::EditTrackVersion{track, action, version, std::move(name)}).changed) { repaint(); notifyView(); }
        };
        if (id == cmdVersionNew) edit(Action::add, 0);
        else if (id == cmdVersionDelete && playing > 0) edit(Action::remove, playing);
        else if (id == cmdVersionRename && playing > 0)
            askForName("Rename playlist", juce::String::fromUTF8(current.c_str()), [edit, playing](const juce::String& text) {
                if (text.trim().isNotEmpty()) edit(Action::rename, playing, text.toStdString());
            });
        else if (id >= cmdVersionBase) edit(Action::play, id - cmdVersionBase + 1);
    }
    juce::Rectangle<int> armRect(int displayRow) const { return {headerWidth - 28, rowTop(displayRow) + 6, 20, 20}; }
    bool toggleArm(int track) {
        const auto& d = controller.document();
        if (track < 0 || track >= d.trackCount()) return false;
        const bool arm = !d.tracks[static_cast<std::size_t>(track)].settings.armed;
        const auto result = command::CommandEngine(controller).batch({command::SetTrackArmed{track, arm}}, (arm ? "Arm " : "Disarm ") + d.tracks[static_cast<std::size_t>(track)].name);
        const bool done = result.ok && result.changed;
        if (!result.ok && result.error.isNotEmpty()) say(result.error);
        if (done && arm && !inputAvailable(track)) say("Track armed, but its input is not enabled. Enable it in Audio settings or pick another input (right-click the track name).");
        repaint(0, topHeight, headerWidth, getHeight() - topHeight);
        return done;
    }
    bool setTrackInput(int track, int first, bool stereo) {
        const auto result = command::CommandEngine(controller).execute(command::SetTrackInput{track, first, stereo});
        const bool done = result.ok && result.changed;
        if (!result.ok && result.error.isNotEmpty()) say(result.error);
        repaint(0, topHeight, headerWidth, getHeight() - topHeight);
        return done;
    }
    bool setTrackRecordMode(int track, int mode) {
        const auto& d = controller.document();
        if (track < 0 || track >= d.trackCount()) return false;
        const auto& s = d.tracks[static_cast<std::size_t>(track)].settings;
        const auto result = command::CommandEngine(controller).execute(command::SetTrackInput{track, s.input, s.stereoInput, mode});
        const bool done = result.ok && result.changed;
        if (!result.ok && result.error.isNotEmpty()) say(result.error);
        return done;
    }
    bool setTrackMonitor(int track, InputMonitor mode) {
        const auto result = command::CommandEngine(controller).execute(command::SetTrackMonitor{track, static_cast<int>(mode)});
        const bool done = result.ok && result.changed;
        if (!result.ok && result.error.isNotEmpty()) say(result.error);
        repaint(0, topHeight, headerWidth, getHeight() - topHeight);
        return done;
    }
    // "In 1", "In 1+2" (the device's channel names in the menu), and whether the device has that input enabled.
    juce::String inputText(int track) const {
        if(controller.isTrackFrozen(track))return "Frozen audio";
        const auto& s = controller.document().tracks[static_cast<std::size_t>(track)].settings;
        if (isInternalInput(s.input)) return internalSourceName(s.input);
        return "In " + juce::String(s.input + 1) + (s.stereoInput ? "+" + juce::String(s.input + 2) : juce::String());
    }
    // "Resampling", "Drums (pre-FX)", "Drums (post-FX)", "Bus 1": what an internal input records.
    juce::String internalSourceName(int input) const {
        const auto& d = controller.document();
        const auto source = decodeInternalInput(input);
        if (!source) return "Unknown source";
        switch (source->kind) {
        case InternalKind::master: return "Resampling";
        case InternalKind::bus: return source->index < maxBuses && d.buses[static_cast<std::size_t>(source->index)].used ? d.buses[static_cast<std::size_t>(source->index)].name : "Bus " + juce::String(source->index + 1);
        case InternalKind::trackPreFx: case InternalKind::trackPostFx: {
            const auto name = source->index < d.trackCount() ? d.tracks[static_cast<std::size_t>(source->index)].name : "Track " + juce::String(source->index + 1);
            return name + (source->kind == InternalKind::trackPreFx ? " (pre-FX)" : " (post-FX)");
        }
        }
        return {};
    }
    bool inputAvailable(int track) const {
        const auto& s = controller.document().tracks[static_cast<std::size_t>(track)].settings;
        const int count = inputNames ? inputNames().size() : 0;
        return inputUsable(s.input, s.stereoInput, count);
    }
    // Called a few times a second: reads each track's input level and repaints the headers whose meters moved.
    void updateInputMeters() {
        const auto& d = controller.document();
        inputLevels.resize(static_cast<std::size_t>(d.trackCount()), 0.0f);
        bool moved = false;
        for (int t = 0; t < d.trackCount(); ++t) {
            auto& shown = inputLevels[static_cast<std::size_t>(t)];
            const float next = std::max(controller.takeInputLevel(t), shown * 0.7f);
            const float level = next < 0.001f ? 0.0f : next;
            moved = moved || std::abs(level - shown) > 0.002f;
            shown = level;
        }
        if (moved) repaint(0, topHeight, headerWidth, getHeight() - topHeight);
    }
    float inputLevel(int track) const { return track >= 0 && track < static_cast<int>(inputLevels.size()) ? inputLevels[static_cast<std::size_t>(track)] : 0.0f; }
private:
    std::vector<float> inputLevels;
    juce::PopupMenu recordingMenu(int track) const {
        const auto& s = controller.document().tracks[static_cast<std::size_t>(track)].settings;
        const auto names = inputNames ? inputNames() : juce::StringArray();
        juce::PopupMenu menu, inputs, monitor, midiSource, midiChannel, records;
        const char* recordNames[] = {"Automatic (from the track's setup)", "Notes", "Audio"};
        for (int mode = 0; mode < 3; ++mode) records.addItem(cmdRecordModeBase + mode, recordNames[mode], true, static_cast<int>(s.recordMode) == mode);
        if (names.isEmpty()) inputs.addItem(cmdInputMonoBase, "No inputs are enabled (Audio settings)", false);
        for (int i = 0; i < names.size() && i < maxTrackInputs; ++i)
            inputs.addItem(cmdInputMonoBase + i, "Mono: " + juce::String(i + 1) + "  " + names[i], true, !s.stereoInput && s.input == i);
        if (names.size() > 1) inputs.addSeparator();
        for (int i = 0; i + 1 < names.size() && i + 1 < maxTrackInputs; i += 2)
            inputs.addItem(cmdInputStereoBase + i, "Stereo: " + juce::String(i + 1) + "+" + juce::String(i + 2) + "  " + names[i] + " / " + names[i + 1],
                           true, s.stereoInput && s.input == i);
        // ROADMAP 7.2: record what the project plays instead of a device input. Always stereo, never monitored.
        const auto& d = controller.document();
        juce::PopupMenu internal;
        internal.addItem(cmdInternalBase + resamplingTap, "Resampling (the master)", true, s.input == internalInput(InternalKind::master));
        internal.addSeparator();
        for (int t = 0; t < d.trackCount(); ++t) {
            const auto& name = d.tracks[static_cast<std::size_t>(t)].name;
            internal.addItem(cmdInternalBase + trackPreTap(t), name + " (pre-FX)", true, s.input == internalInput(InternalKind::trackPreFx, t));
            internal.addItem(cmdInternalBase + trackPostTap(t), name + " (post-FX)", true, s.input == internalInput(InternalKind::trackPostFx, t));
        }
        bool anyBus = false;
        for (int b = 0; b < maxBuses; ++b) {
            if (!d.buses[static_cast<std::size_t>(b)].used) continue;
            if (!anyBus) internal.addSeparator();
            anyBus = true;
            internal.addItem(cmdInternalBase + busTapBase + b, d.buses[static_cast<std::size_t>(b)].name, true, s.input == internalInput(InternalKind::bus, b));
        }
        // UISCALE-10: from here on the items are registered commands; the track is their target.
        const auto pin = menuTarget.pin(trackTarget(track));
        const ItemFrame frame(*this);
        const auto item = [&](int id) { addCommand(menu, id); };
        for (int which = 0; which < 3; ++which) addCommand(monitor, cmdMonitorBase + which);
        for (int source = 0; source <= commands::songMidiPorts; ++source) addCommand(midiSource, cmdMidiSourceBase + source);
        for (int channel = 0; channel <= 16; ++channel) addCommand(midiChannel, cmdMidiChannelBase + channel);
        item(cmdArm); item(cmdFreeze); item(cmdUnfreeze); item(cmdFlatten);
        menu.addSubMenu("Records on the Song", records, !s.frozen());
        menu.addSubMenu("Input (" + inputText(track) + ")", inputs,!s.frozen());
        menu.addSubMenu("Audio from (resample)", internal, !s.frozen());
        menu.addSubMenu("Monitor input", monitor,!s.frozen());
        menu.addSubMenu("MIDI input port", midiSource, !s.frozen());
        menu.addSubMenu("MIDI input channel", midiChannel, !s.frozen());
        menu.addSeparator();
        for (const int id : {cmdFolderNew, cmdFolderAddAbove, cmdFolderToggle, cmdFolderRename, cmdFolderLeave, cmdFolderLink, cmdFolderDissolve}) item(id);   // PARITY-32
        menu.addSeparator();
        for (int playlist = 0; playlist < commands::songPlaylists; ++playlist) item(cmdVersionBase + playlist);   // PARITY-32: the track's playlists
        item(cmdVersionNew); item(cmdVersionRename); item(cmdVersionDelete); item(cmdPlaylistLanes);
        menu.addSeparator();
        item(cmdTrackNotes); item(cmdFollowChords);
        menu.addSeparator();
        item(cmdTakeLanes);
        return menu;
    }
    void recordingMenuChosen(int track, int id) {
        if (id == cmdTrackNotes) { editTrackNotes(track); return; }
        if (id == cmdFollowChords) {
            clipCommand(command::SetTrackGroove{track, {}, !controller.document().tracks[static_cast<std::size_t>(track)].settings.followsChords()});
            return;
        }
        if (id >= cmdFolderNew && id <= cmdFolderDissolve) folderMenuChosen(track, id);
        else if (id != cmdPlaylistLanes && id >= cmdVersionNew && id < cmdVersionBase + static_cast<int>(timeline::maxVersionsPerTrack)) versionMenuChosen(track, id);
        else if (id == cmdTakeLanes) toggleTakeLanes(track);
        else if (id == cmdPlaylistLanes) togglePlaylistLanes(track);
        else if(id==cmdFreeze){if(onFreezeTrack)onFreezeTrack(track);}
        else if(id==cmdUnfreeze){if(onUnfreezeTrack)onUnfreezeTrack(track);}
        else if (id == cmdFlatten) {
            if (clipCommand(command::FlattenTrack{track}).changed)
                say("Frozen audio is now editable in Song.");
        }
        else if (id == cmdArm) toggleArm(track);
        else if (id >= cmdRecordModeBase && id <= cmdRecordModeBase + 2) setTrackRecordMode(track, id - cmdRecordModeBase);
        else if (id >= cmdMonitorBase && id <= cmdMonitorBase + 2) setTrackMonitor(track, static_cast<InputMonitor>(id - cmdMonitorBase));
        else if (id >= cmdInternalBase && id < cmdInternalBase + internalTapCount) setTrackInput(track, internalInputForTap(id - cmdInternalBase), true);
        else if (id >= cmdInputMonoBase && id < cmdInputMonoBase + maxTrackInputs) setTrackInput(track, id - cmdInputMonoBase, false);
        else if (id >= cmdInputStereoBase && id < cmdInputStereoBase + maxTrackInputs) setTrackInput(track, id - cmdInputStereoBase, true);
        else if (id >= cmdMidiSourceBase && id <= cmdMidiSourceBase + static_cast<int>(MidiInputPipe::maxSources)) {
            const int source = id == cmdMidiSourceBase ? -1 : id - cmdMidiSourceBase - 1;
            const auto& settings = controller.document().tracks[static_cast<std::size_t>(track)].settings;
            command::CommandEngine(controller).execute(command::SetTrackMidiInput{track, source, settings.midiInputChannel});
        } else if (id >= cmdMidiChannelBase && id <= cmdMidiChannelBase + 16) {
            const auto& settings = controller.document().tracks[static_cast<std::size_t>(track)].settings;
            command::CommandEngine(controller).execute(command::SetTrackMidiInput{track, settings.midiInputSource, id - cmdMidiChannelBase});
        }
    }

    // ---- painting pieces ----------------------------------------------------------------------------------------
    void repaintPlayhead(std::int64_t tick) {
        if (tick < 0) return;
        const int x = juce::roundToInt(xForTick(static_cast<double>(tick)));
        if (x >= headerWidth - 2 && x <= getWidth() + 2) repaint(x - 3, 0, 7, getHeight());
    }
    // The finest grid worth drawing at this zoom, in ticks.
    std::int64_t fineGrid() const noexcept {
        static constexpr std::array<std::int64_t, 10> steps{240, 480, 960, 1920, 3840, 7680, 15360, 30720, 61440, 122880};
        for (const auto s : steps) if (static_cast<double>(s) * ppt >= 9.0) return s;
        return steps.back();
    }
    int barLabelStep() const noexcept {
        for (const int s : {1, 2, 4, 8, 16, 32, 64, 128, 256, 512, 1024, 2048, 4096}) if (static_cast<double>(s) * timeline::ticksPerBar * ppt >= 50.0) return s;
        return 8192;
    }
    juce::Colour rowColour(int row) const {
        if (timeline::isPatternRow(row)) return ui::colours::warning;
        const auto& d = controller.document();
        return row >= 0 && row < d.trackCount() ? ui::trackColour(d.tracks[static_cast<std::size_t>(row)].colour) : ui::colours::accent;
    }
    juce::String regionName(const timeline::Region& r) const {
        const auto& d = controller.document();
        if (r.isPattern()) {
            const auto& p = controller.channelRack();
            return p.validPattern(r.source) ? juce::String::fromUTF8(p.patternNames[static_cast<std::size_t>(r.source)].c_str()) : juce::String("Pattern");
        }
        if (r.ownsClip()) {
            const auto name = d.placementName(r.clip);
            return (name.isNotEmpty() ? name : juce::String("Clip")) + ui::utf8("  \xc2\xb7  ") + "Song clip";
        }
        if (!d.isValidCell(r.row, r.source)) return "Clip";
        const auto& clip = d.clip(r.row, r.source);
        const auto scene = d.scenes[static_cast<std::size_t>(r.source)].name;
        return clip.isAudioClip() && clip.audioFileName.isNotEmpty() ? scene + ui::utf8("  \xc2\xb7  ") + clip.audioFileName : scene;
    }

    void paintLanes(juce::Graphics& g, const timeline::Timeline& t, juce::Rectangle<int> lanes) {
        namespace col = ui::colours;
        const int rows = displayRowCount();
        for (int d = 0; d < rows; ++d) {
            const int y = rowTop(d);
            if (rowHidden(d) || y + blockHeight(d) < topHeight || y > getHeight()) continue;
            g.setColour(d % 2 == 0 ? col::surface : col::raised.withAlpha(0.55f));
            g.fillRect(lanes.getX(), y, lanes.getWidth(), rowHeightAt(d));
            if (d == displayRowOf(focus)) { g.setColour(col::accent.withAlpha(0.05f)); g.fillRect(lanes.getX(), y, lanes.getWidth(), rowHeightAt(d)); }
            if (d == trackCount()) { g.setColour(col::lineStrong); g.fillRect(lanes.getX(), y, lanes.getWidth(), 2); }
            for (int lane = 0, count = takeLaneCount(timelineRow(d)); lane < count; ++lane) {   // the take lanes: sunk below the row
                const int top = takeLaneBounds(timelineRow(d), lane).getY();
                g.setColour(col::inset); g.fillRect(lanes.getX(), top, lanes.getWidth(), takeLaneHeight);
                g.setColour(col::line); g.fillRect(lanes.getX(), top, lanes.getWidth(), 1);
            }
        }
        // The song's end, and the loop.
        const float endX = static_cast<float>(xForTick(static_cast<double>(t.length())));
        if (endX < getWidth()) { g.setColour(col::window.withAlpha(0.55f)); g.fillRect(juce::Rectangle<float>(std::max(endX, static_cast<float>(headerWidth)), static_cast<float>(topHeight), getWidth() - endX, static_cast<float>(getHeight() - topHeight))); }
        if (t.loopEnabled) {
            const auto loop = loopBounds();
            g.setColour(col::accent.withAlpha(0.07f));
            g.fillRect(juce::Rectangle<float>(loop.getX(), static_cast<float>(topHeight), loop.getWidth(), static_cast<float>(getHeight() - topHeight)));
        }
        // Grid lines.
        forEachGridLine(t, scrollX, scrollX + visibleTicks(), fineGrid(), [&](std::int64_t whole, int kind, std::int64_t, std::int64_t) {
            const float x = static_cast<float>(xForTick(static_cast<double>(whole)));
            if (x < headerWidth || x > getWidth()) return;
            g.setColour((kind == 2 ? col::lineStrong : kind == 1 ? col::line.brighter(0.15f) : col::line).withAlpha(kind == 2 ? 1.0f : 0.7f));
            g.fillRect(x, static_cast<float>(topHeight), 1.0f, static_cast<float>(getHeight() - topHeight));
        });
        // Markers run down through the lanes.
        for (const auto& m : t.markers) {
            const float x = static_cast<float>(xForTick(static_cast<double>(m.tick)));
            if (x < headerWidth || x > getWidth()) continue;
            g.setColour(ui::trackColour(m.colour).withAlpha(m.id == selectedMarker ? 0.7f : 0.3f));
            g.fillRect(x, static_cast<float>(topHeight), 1.0f, static_cast<float>(getHeight() - topHeight));
        }
        // Regions.
        for (const auto& r : t.regions) {
            if (rowHidden(r.row)) continue;
            const auto box = regionBounds(r);
            if (box.getRight() < headerWidth || box.getX() > getWidth() || box.getBottom() < topHeight || box.getY() > getHeight()) continue;
            paintRegion(g, r, box, isSelected(r.id));
        }
        // Takes, in their lanes.
        for (int track = 0; track < trackCount() && !laneTracks.empty(); ++track) {
            if (takeLaneCount(track) == 0) continue;
            for (const auto* take : takesOf(track)) {
                const auto box = takeBounds(take->id);
                if (box.getRight() < headerWidth || box.getX() > getWidth() || box.getBottom() < topHeight || box.getY() > getHeight()) continue;
                paintTake(g, t, *take, box);
            }
        }
        // Inactive playlists, in their lanes (PARITY-32).
        for (int track = 0; track < trackCount() && !playlistTracks.empty(); ++track) {
            if (playlistLaneCount(track) == 0) continue;
            const auto playlists = t.parkedPlaylistsOf(track);
            for (std::size_t lane = 0; lane < playlists.size(); ++lane) {
                for (const auto& r : t.parked) {
                    if (r.version != playlists[lane]->id || r.row != track) continue;
                    const float x0 = static_cast<float>(xForTick(static_cast<double>(r.start)));
                    const float x1 = static_cast<float>(xForTick(static_cast<double>(r.end())));
                    const auto area = playlistLaneBounds(track, static_cast<int>(lane));
                    const juce::Rectangle<float> box{x0, static_cast<float>(area.getY() + 2), std::max(1.0f, x1 - x0), static_cast<float>(playlistLaneHeight - 4)};
                    if (box.getRight() < headerWidth || box.getX() > getWidth() || box.getBottom() < topHeight || box.getY() > getHeight()) continue;
                    g.setColour(rowColour(track).withAlpha(0.22f)); g.fillRoundedRectangle(box, 3.0f);
                    g.setColour(rowColour(track).withAlpha(0.75f)); g.drawRoundedRectangle(box, 3.0f, 1.0f);
                }
            }
        }
        if (preview && drag.base && (drag.kind == DragKind::move || drag.kind == DragKind::copy)) {
            // A guide where the grabbed clip will start.
            if (const auto* r = preview->find(drag.grabbed)) {
                const float x = static_cast<float>(xForTick(static_cast<double>(r->start)));
                g.setColour(col::accent.withAlpha(0.6f)); g.fillRect(x, static_cast<float>(topHeight), 1.0f, static_cast<float>(getHeight() - topHeight));
            }
        }
        if (dropGhost.valid) {
            // A row from the clip list is being dragged over: show the lane and where its clip would sit.
            const int displayRow = displayRowOf(dropGhost.row);
            g.setColour(col::accent.withAlpha(0.10f));
            g.fillRect(lanes.getX(), rowTop(displayRow), lanes.getWidth(), rowHeightAt(displayRow));
            timeline::Region ghost; ghost.row = dropGhost.row; ghost.source = dropGhost.source; ghost.start = dropGhost.tick; ghost.length = dropGhost.length;
            const auto box = regionBounds(ghost);
            g.setColour(rowColour(ghost.row).withAlpha(0.35f)); g.fillRoundedRectangle(box, 4.0f);
            g.setColour(col::accent); g.drawRoundedRectangle(box, 4.0f, 1.6f);
            const float x = static_cast<float>(xForTick(static_cast<double>(dropGhost.tick)));
            g.fillRect(x, static_cast<float>(topHeight), 1.0f, static_cast<float>(getHeight() - topHeight));
        }
        // The play position, then the playhead.
        const float cx = static_cast<float>(xForTick(static_cast<double>(cursor)));
        if (cx >= headerWidth && cx <= getWidth()) { g.setColour(col::solo.withAlpha(0.9f)); g.fillRect(cx, static_cast<float>(topHeight), 1.5f, static_cast<float>(getHeight() - topHeight)); }
        if (playhead >= 0) {
            const float px = static_cast<float>(xForTick(static_cast<double>(playhead)));
            if (px >= headerWidth && px <= getWidth()) { g.setColour(col::warning); g.fillRect(px, static_cast<float>(topHeight), 2.0f, static_cast<float>(getHeight() - topHeight)); }
        }
        if (drag.kind == DragKind::marquee && drag.active) {
            g.setColour(col::accent.withAlpha(0.12f)); g.fillRect(drag.marquee);
            g.setColour(col::accent.withAlpha(0.8f)); g.drawRect(drag.marquee, 1);
        }
    }

    void paintRegion(juce::Graphics& g, const timeline::Region& r, juce::Rectangle<float> box, bool isSel) {
        namespace col = ui::colours;
        const auto colour = rowColour(r.row);
        const float alpha = r.muted ? 0.10f : isSel ? 0.46f : 0.26f;
        g.setColour(colour.withAlpha(alpha));
        g.fillRoundedRectangle(box, 4.0f);
        {
            juce::Graphics::ScopedSaveState state(g);
            juce::Path clip; clip.addRoundedRectangle(box, 4.0f);
            g.reduceClipRegion(box.toNearestInt());
            g.setColour(colour.withAlpha(r.muted ? 0.35f : 0.95f));
            paintContent(g, r, box, colour.withAlpha(r.muted ? 0.35f : 0.9f));
            if (r.muted) {
                g.setColour(col::textFaint.withAlpha(0.35f));
                for (float x = box.getX() - box.getHeight(); x < box.getRight(); x += 9.0f) g.drawLine(x, box.getBottom(), x + box.getHeight(), box.getY(), 1.0f);
            }
            if (box.getWidth() > 24.0f) {
                g.setColour(col::text.withAlpha(r.muted ? 0.5f : 0.95f));
                g.setFont(ui::font(11.0f, true));
                g.drawText(r.warp.empty() ? regionName(r) : (r.liveStretch() ? (r.warpMode == timeline::WarpMode::beats ? "Beats: " : r.warpMode == timeline::WarpMode::texture ? "Texture: " : r.warpMode == timeline::WarpMode::complex ? "Complex: " : "Stretch: ") : r.liveRepitch() ? "Re-Pitch: " : r.liveSlice() ? (r.warpMode == timeline::WarpMode::slices ? "Slices: " : "Cycles: ") : "Warp: ") + regionName(r), box.withTrimmedLeft(6.0f).withTrimmedRight(14.0f).withHeight(15.0f).toNearestInt(), juce::Justification::centredLeft, true);
            }
            if (r.group != 0 && box.getWidth() > 16.0f) {
                g.setColour(col::text.withAlpha(0.8f));
                const auto link = juce::Rectangle<float>(box.getRight() - 14.0f, box.getY() + 4.0f, 9.0f, 6.0f);
                g.drawRoundedRectangle(link, 2.5f, 1.2f);
            }
        }
        if (isAudioRegion(r)) paintFades(g, r, box);
        if (!r.warp.empty()) {
            g.setColour(col::accent);
            for (std::size_t i=0;i<r.warp.size();++i) {
                const float x=static_cast<float>(xForTick(static_cast<double>(r.start+r.warp[i].tick-r.offset)));
                if(x<box.getX() || x>box.getRight())continue;
                g.drawVerticalLine(static_cast<int>(x),box.getY()+15,box.getBottom()-6);
                g.fillRect(x-3,box.getBottom()-9,6.0f,7.0f);
            }
        }
        g.setColour(colour.withAlpha(r.muted ? 0.4f : 1.0f));
        g.fillRoundedRectangle(box.withWidth(std::min(3.0f, box.getWidth())), 1.5f);
        g.setColour(isSel ? juce::Colours::white : colour.withAlpha(0.65f));
        g.drawRoundedRectangle(box, 4.0f, isSel ? 1.6f : 1.0f);
        paintEnvelope(g, r, box);
    }

    // A take in its lane: its waveform dim, and bright where the arrangement plays it (the range being dragged is outlined).
    void paintTake(juce::Graphics& g, const timeline::Timeline& t, const timeline::Region& take, juce::Rectangle<float> box) {
        namespace col = ui::colours;
        const auto colour = rowColour(take.row);
        const bool isSel = take.id == selectedTake;
        g.setColour(colour.withAlpha(isSel ? 0.14f : 0.08f)); g.fillRoundedRectangle(box, 3.0f);
        {
            juce::Graphics::ScopedSaveState state(g);
            g.reduceClipRegion(box.toNearestInt());
            paintContent(g, take, box, colour.withAlpha(0.32f), 2.0f);
        }
        for (const auto& [from, to] : t.takePlays(take.id, controller.songTempo())) {
            const float x0 = std::max(box.getX(), static_cast<float>(xForTick(static_cast<double>(from))));
            const float x1 = std::min(box.getRight(), static_cast<float>(xForTick(static_cast<double>(to))));
            if (x1 - x0 < 0.5f) continue;
            const auto part = juce::Rectangle<float>(x0, box.getY(), x1 - x0, box.getHeight());
            juce::Graphics::ScopedSaveState state(g);
            g.reduceClipRegion(part.toNearestInt());
            g.setColour(colour.withAlpha(0.30f)); g.fillRect(part);
            paintContent(g, take, box, colour.withAlpha(0.95f), 2.0f);
            g.setColour(colour); g.fillRect(part.withHeight(2.0f));
        }
        if (drag.kind == DragKind::comp && drag.active && drag.grabbed == take.id && drag.edgeTick > drag.newAnchor) {
            const float x0 = static_cast<float>(xForTick(static_cast<double>(drag.newAnchor))), x1 = static_cast<float>(xForTick(static_cast<double>(drag.edgeTick)));
            g.setColour(col::accent.withAlpha(0.18f)); g.fillRect(juce::Rectangle<float>(x0, box.getY(), x1 - x0, box.getHeight()));
            g.setColour(col::accent); g.drawRect(juce::Rectangle<float>(x0, box.getY(), x1 - x0, box.getHeight()), 1.5f);
        }
        g.setColour(isSel ? juce::Colours::white.withAlpha(0.85f) : colour.withAlpha(0.5f));
        g.drawRoundedRectangle(box, 3.0f, isSel ? 1.4f : 1.0f);
    }

    // ---- clip envelopes (PARITY-18) ------------------------------------------------------------------------------
public:
    // Shows one envelope of an audio clip on the clip itself: click adds a point, drag moves it, right-click removes it.
    // The same choice again, or Escape, puts it away.
    void editEnvelope(std::uint32_t clip, timeline::ClipEnvelopeTarget target) {
        const bool same = envelopeClip == clip && envelopeTarget == target;
        envelopeClip = same ? 0 : clip; envelopeTarget = target;
        if (const auto* r = committed().find(clip)) envelopeController = r->ccController;
        static constexpr const char* labels[]{"Volume", "Pan", "Velocity", "CC"};
        juce::String label = labels[static_cast<int>(target)];
        if (target == timeline::ClipEnvelopeTarget::cc) label << envelopeController;
        say(same ? juce::String{}
                 : juce::String(label) + " envelope: click to add; drag to move; right-click a point to delete. Escape leaves.");
        repaint();
    }
    // PARITY-18: opens the clip's CC envelope on controller `number`; an envelope already drawn moves to it (one Undo).
    // Choosing the controller being edited again puts the envelope away.
    void editCcEnvelope(std::uint32_t clip, int number) {
        using Target = timeline::ClipEnvelopeTarget;
        const bool editing = envelopeClip == clip && envelopeTarget == Target::cc;
        if (editing && envelopeController == number) { editEnvelope(clip, Target::cc); return; }
        if (const auto* r = committed().find(clip); r != nullptr && !r->ccEnvelope.empty() && r->ccController != number)
            clipCommand(command::SetSongClipEnvelope{clip, Target::cc, r->ccEnvelope, std::nullopt, number});
        envelopeClip = clip; envelopeTarget = Target::cc; envelopeController = number;
        say("CC" + juce::String(number) + " envelope: click to add; drag to move; right-click a point to delete. Escape leaves.");
        repaint();
    }
    std::uint32_t envelopeEditClip() const noexcept { return envelopeClip; }
    juce::Point<float> envelopePointPosition(const timeline::Region& r, const timeline::EnvelopePoint& p) const {
        const auto area = envelopeArea(r);
        const float part = timeline::envelopePartFromValue(envelopeTarget, p.value);
        std::int64_t shown = p.tick;
        if (const auto loop = envelopeLoopOf(r); loop > 0 && shown < r.offset) shown += (r.offset - shown + loop - 1) / loop * loop;
        return {static_cast<float>(xForTick(static_cast<double>(r.start + shown - r.offset))), area.getBottom() - part * area.getHeight()};
    }
private:
    static constexpr const auto& envelopeLoops = commands::songEnvelopeLoops;
    static constexpr const auto& envelopeControllers = commands::songEnvelopeControllers;
    std::optional<int> chosenController() const noexcept {
        return envelopeTarget == timeline::ClipEnvelopeTarget::cc ? std::optional<int>(envelopeController) : std::nullopt;
    }
    std::int64_t envelopeLoopOf(const timeline::Region& r) const { return r.envelopeLoop(envelopeTarget); }
    juce::Rectangle<float> envelopeArea(const timeline::Region& r) const { return regionBounds(r).withTrimmedTop(16.0f).withTrimmedBottom(4.0f); }
    const std::vector<timeline::EnvelopePoint>& envelopeOf(const timeline::Region& r) const { return r.envelope(envelopeTarget); }
    int envelopePointAt(const timeline::Region& r, juce::Point<int> p) const {
        const auto& points = envelopeOf(r);
        for (std::size_t i = 0; i < points.size(); ++i)
            if (envelopePointPosition(r, points[i]).getDistanceFrom(p.toFloat()) <= 6.0f) return static_cast<int>(i);
        return -1;
    }
    // The point a mouse position stands for, kept between its neighbours.
    timeline::EnvelopePoint envelopePointFrom(const timeline::Region& r, juce::Point<int> p, bool bypass) const {
        const auto area = envelopeArea(r);
        const float part = juce::jlimit(0.0f, 1.0f, (area.getBottom() - static_cast<float>(p.y)) / std::max(1.0f, area.getHeight()));
        const auto tick = std::clamp(snapTick(tickAtX(static_cast<double>(p.x)), bypass), r.start, r.end());
        auto content = r.offset + tick - r.start;
        if (const auto loop = envelopeLoopOf(r); loop > 0) content %= loop;
        return {content, timeline::envelopeValueFromPart(envelopeTarget, part)};
    }
    void previewEnvelope(std::vector<timeline::EnvelopePoint> points) {
        const auto id = envelopeClip; const auto target = envelopeTarget; const auto controllerNumber = chosenController();
        drag.label = "Edit clip envelope";
        drag.apply = [=](timeline::Timeline& t) { return t.setEnvelope(id, target, points, {}, controllerNumber); };
        drag.change = command::SetSongClipEnvelope{id, target, points, std::nullopt, controllerNumber};
        updatePreview();
    }
    // A press on the clip being edited, or on one of its points, belongs to the envelope. False lets it go on as usual.
    bool envelopeMouseDown(const juce::MouseEvent& e) {
        const auto clip = envelopeClip;
        const auto* r = clip != 0 ? committed().find(clip) : nullptr;
        if (r == nullptr || controller.isBusy() || e.x < headerWidth || e.y < topHeight) return false;
        auto points = envelopeOf(*r);
        int at = envelopePointAt(*r, e.getPosition());   // a point on the clip's end reaches past its box
        if (at < 0 && !envelopeArea(*r).expanded(0.0f, 4.0f).contains(e.position)) return false;
        if (e.mods.isPopupMenu()) {
            if (at < 0) return false;
            points.erase(points.begin() + at);
            clipCommand(command::SetSongClipEnvelope{clip, envelopeTarget, std::move(points), std::nullopt, chosenController()});
            repaint();
            return true;
        }
        if (at < 0) {
            const auto added = envelopePointFrom(*r, e.getPosition(), e.mods.isAltDown());
            const auto after = std::lower_bound(points.begin(), points.end(), added.tick, [](const timeline::EnvelopePoint& p, std::int64_t tick) { return p.tick < tick; });
            at = static_cast<int>(after - points.begin());
            if (after != points.end() && after->tick == added.tick) after->value = added.value;
            else if (points.size() >= timeline::maxEnvelopePoints) { say("An envelope holds up to 64 points."); return true; }
            else points.insert(after, added);
        }
        drag.kind = DragKind::envelope; drag.grabbed = clip; drag.active = true; drag.base = baseTimeline();
        drag.warpIndex = static_cast<std::size_t>(at);
        drag.envelope = std::move(points);
        previewEnvelope(drag.envelope);
        return true;
    }
    void envelopeMouseDrag(const juce::MouseEvent& e) {
        const auto* r = drag.base ? drag.base->find(drag.grabbed) : nullptr;
        const auto at = drag.warpIndex;
        if (r == nullptr || at >= drag.envelope.size()) return;
        auto points = drag.envelope;
        auto moved = envelopePointFrom(*r, e.getPosition(), e.mods.isAltDown());
        if (at > 0) moved.tick = std::max(moved.tick, points[at - 1].tick + 1);
        if (at + 1 < points.size()) moved.tick = std::min(moved.tick, points[at + 1].tick - 1);
        points[at] = moved;
        previewEnvelope(std::move(points));
    }
    void paintEnvelope(juce::Graphics& g, const timeline::Region& r, juce::Rectangle<float> box) {
        if (r.id != envelopeClip) return;
        namespace col = ui::colours;
        const auto& points = envelopeOf(r);
        const float plain = static_cast<float>(timeline::envelopeFallback(envelopeTarget));
        const auto at = [&](std::int64_t contentTick) {
            const auto value = static_cast<float>(timeline::envelopeValue(points, static_cast<double>(contentTick), plain));
            return envelopePointPosition(r, {contentTick, value});
        };
        juce::Graphics::ScopedSaveState state(g);
        g.reduceClipRegion(box.toNearestInt());
        juce::Path line;
        if (const auto loop = envelopeLoopOf(r); loop > 0) {   // the repeats are sampled across the box
            const auto area = envelopeArea(r);
            for (float x = box.getX(); ; x = std::min(x + 2.0f, box.getRight())) {
                const double content = static_cast<double>(r.offset) + tickAtX(x) - static_cast<double>(r.start);
                const auto value = static_cast<float>(timeline::envelopeValue(points, timeline::envelopeTick(content, loop), plain));
                const float part = timeline::envelopePartFromValue(envelopeTarget, value);
                const juce::Point<float> to{x, area.getBottom() - part * area.getHeight()};
                if (x <= box.getX()) line.startNewSubPath(to); else line.lineTo(to);
                if (x >= box.getRight()) break;
            }
        } else {
            line.startNewSubPath(at(r.offset));
            for (const auto& p : points) if (p.tick > r.offset && p.tick < r.offset + r.length) line.lineTo(envelopePointPosition(r, p));
            line.lineTo(at(r.offset + r.length));
        }
        g.setColour(col::accent); g.strokePath(line, juce::PathStrokeType(1.6f));
        for (const auto& p : points) g.fillEllipse(juce::Rectangle<float>(7.0f, 7.0f).withCentre(envelopePointPosition(r, p)));
    }

    bool isAudioRegion(const timeline::Region& r) const {
        const auto& d = controller.document();
        return !r.isPattern() && d.placementContent(r).audio != nullptr;
    }
    // Where the fade-in (or crossfade) and fade-out handles sit across a clip's box.
    std::pair<float, float> fadeHandles(const timeline::Region& r, juce::Rectangle<float> box) const {
        const auto in = static_cast<float>(static_cast<double>(r.crossfade > 0 ? r.crossfade : r.fadeIn) * ppt);
        const auto out = static_cast<float>(static_cast<double>(r.fadeOut) * ppt);
        return {std::min(box.getX() + in, box.getRight()), std::max(box.getRight() - out, box.getX())};
    }
    // Shades what each fade takes away and draws its curve in the shape it plays (FadeCurve).
    void paintFades(juce::Graphics& g, const timeline::Region& r, juce::Rectangle<float> box) {
        juce::Graphics::ScopedSaveState state(g);
        g.reduceClipRegion(box.toNearestInt());
        const float top = box.getY() + 2.0f, bottom = box.getBottom() - 1.0f;
        const auto [inX, outX] = fadeHandles(r, box);
        auto shade = [&](float from, float to, bool rising, timeline::FadeCurve shape) {
            if (to - from < 1.0f) return;
            juce::Path curve, area;
            const int steps = shape == timeline::FadeCurve::linear ? 1 : 24;
            for (int i = 0; i <= steps; ++i) {
                const float x = static_cast<float>(i) / static_cast<float>(steps);
                const auto level = static_cast<float>(timeline::fadeGain(shape, rising ? x : 1.0f - x));
                const float y = bottom - (bottom - top) * level;
                const float px = from + (to - from) * x;
                if (i == 0) curve.startNewSubPath(px, y); else curve.lineTo(px, y);
            }
            area = curve;
            area.lineTo(to, top); area.lineTo(from, top); area.closeSubPath();   // everything above the curve is faded away
            g.setColour(juce::Colours::black.withAlpha(0.28f)); g.fillPath(area);
            g.setColour(juce::Colours::white.withAlpha(r.muted ? 0.35f : 0.8f)); g.strokePath(curve, juce::PathStrokeType(1.2f));
        };
        if (r.crossfade > 0) {
            shade(box.getX(), inX, true, r.crossfadeCurve);
            // The outgoing clip's falling curve, mirrored across the same span.
            juce::Path falling;
            for (int i = 0; i <= 24; ++i) {
                const float x = static_cast<float>(i) / 24.0f;
                const float px = box.getX() + (inX - box.getX()) * x;
                const float y = bottom - (bottom - top) * static_cast<float>(timeline::fadeGain(r.crossfadeCurve, 1.0f - x));
                if (i == 0) falling.startNewSubPath(px, y); else falling.lineTo(px, y);
            }
            g.setColour(juce::Colours::white.withAlpha(0.45f)); g.strokePath(falling, juce::PathStrokeType(1.0f));
        } else shade(box.getX(), inX, true, r.fadeInCurve);
        shade(outX, box.getRight(), false, r.fadeOutCurve);
        if (box.getWidth() >= edgeGrab * 4.0f) {
            g.setColour(juce::Colours::white.withAlpha(r.muted ? 0.4f : 0.9f));
            for (const float x : {inX, outX})
                g.fillRect(juce::Rectangle<float>(5.0f, 5.0f).withCentre({std::clamp(x, box.getX() + 3.0f, box.getRight() - 3.0f), box.getY() + 4.0f}));
        }
    }

    // What is inside a region: notes, a waveform, or a pattern's steps, repeated for as long as the region lasts.
    void paintContent(juce::Graphics& g, const timeline::Region& r, juce::Rectangle<float> box, juce::Colour ink, float labelSpace = 16.0f) {
        const auto& d = controller.document();
        const auto inner = box.withTrimmedTop(labelSpace).withTrimmedBottom(3.0f).reduced(2.0f, 0.0f);
        if (inner.getHeight() < 4.0f || box.getWidth() < 12.0f) return;
        const float visibleLeft = std::max(inner.getX(), static_cast<float>(headerWidth)), visibleRight = std::min(inner.getRight(), static_cast<float>(getWidth()));
        const double x0 = xForTick(static_cast<double>(r.start));
        if (r.isPattern()) {
            const auto& p = controller.channelRack();
            if (!p.validPattern(r.source)) return;
            const auto& pattern = p.pattern(r.source);
            const std::int64_t length = static_cast<std::int64_t>(pattern.length) * timeline::ticksPerStep;
            int used = 0;
            std::array<int, rack::maxChannels> lane{};
            for (int c = 0; c < p.channelCount; ++c) {
                bool any = false;
                for (int s = 0; s < pattern.length; ++s) any = any || pattern.steps[static_cast<std::size_t>(c)][static_cast<std::size_t>(s)].on;
                if (any) lane[static_cast<std::size_t>(c)] = used++;
                else lane[static_cast<std::size_t>(c)] = -1;
            }
            if (used == 0) return;
            const float laneH = inner.getHeight() / static_cast<float>(used);
            const std::int64_t firstCycle = r.offset / length, lastCycle = (r.offset + r.length - 1) / length;
            if (lastCycle - firstCycle > 400) return;
            g.setColour(ink);
            for (std::int64_t cycle = firstCycle; cycle <= lastCycle; ++cycle) {
                const std::int64_t cycleStart = cycle * length - r.offset;   // tick within the region where this pass begins
                if (cycle > firstCycle) { g.setColour(ink.withAlpha(0.25f)); g.fillRect(static_cast<float>(x0 + cycleStart * ppt), inner.getY(), 1.0f, inner.getHeight()); g.setColour(ink); }
                for (int c = 0; c < p.channelCount; ++c) {
                    if (lane[static_cast<std::size_t>(c)] < 0) continue;
                    for (int s = 0; s < pattern.length; ++s) {
                        if (!pattern.steps[static_cast<std::size_t>(c)][static_cast<std::size_t>(s)].on) continue;
                        const std::int64_t at = cycleStart + static_cast<std::int64_t>(s) * timeline::ticksPerStep;
                        if (at < 0 || at >= r.length) continue;
                        const float x = static_cast<float>(x0 + at * ppt);
                        if (x + 2.0f < visibleLeft || x > visibleRight) continue;
                        const float w = std::max(1.5f, static_cast<float>(timeline::ticksPerStep * ppt) - 1.0f);
                        g.fillRect(x, inner.getY() + laneH * static_cast<float>(lane[static_cast<std::size_t>(c)]) + 0.5f, w, std::max(1.5f, laneH - 1.0f));
                    }
                }
            }
            return;
        }
        if (!r.ownsClip() && !d.isValidCell(r.row, r.source)) return;
        const auto clip = d.placementContent(r);
        if (clip.audio != nullptr) {
            const auto& audio = *clip.audio;
            if (audio.streamed() && audio.waveformCount == 0) {   // too long to keep in memory: its waveform is in the clip detail view
                g.setColour(ink.withAlpha(0.45f));
                g.fillRect(inner.getX(), inner.getCentreY(), inner.getWidth(), 1.0f);
                g.setFont(ui::font(10.0f));
                g.drawText("streamed from disk", inner.toNearestInt(), juce::Justification::bottomLeft, true);
                return;
            }
            if (audio.waveformCount == 0 || audio.frames == 0) return;
            const double duration = static_cast<double>(audio.frames) / audio.sampleRate;
            const float mid = inner.getCentreY(), half = inner.getHeight() * 0.5f;
            g.setColour(ink);
            const int first = static_cast<int>(std::floor(visibleLeft)), last = static_cast<int>(std::ceil(visibleRight));
            const auto tempo = controller.songTempo();
            const double start = static_cast<double>(r.start);
            // WARP-04: a reversed or looped region is drawn as it plays.
            const double loopStart = std::clamp(r.warp.empty() ? r.audioOffset
                : timeline::warpSeconds(r.warp, static_cast<double>(std::min(r.offset, r.warp.front().tick))), 0.0, duration);
            const auto played = [&](double at) {
                return playedSourceFrame(at, duration, loopStart, r.reversed, r.loopSource, [](double a, double b) { return std::fmod(a, b); })
                    + (r.reversed ? 1.0 : 0.0);   // the helper counts frames, whose last is one before the end; seconds have no such step
            };
            for (int px = first; px <= last; ++px) {
                const double tickInRegion = (static_cast<double>(px) - x0) / ppt;
                if (tickInRegion < 0 || tickInRegion >= static_cast<double>(r.length)) continue;
                const double seconds = r.warp.empty() ? r.audioOffset + tempo.secondsBetween(start, start + tickInRegion) : timeline::warpSeconds(r.warp, r.offset + tickInRegion);
                if (seconds < 0) continue;
                if (seconds >= duration && !r.loopSource) break;
                const double secondsNext = r.warp.empty() ? r.audioOffset + tempo.secondsBetween(start, start + tickInRegion + 1.0 / ppt) : timeline::warpSeconds(r.warp, r.offset + tickInRegion + 1.0 / ppt);
                const double from = std::clamp(played(seconds), 0.0, duration);
                double to = std::clamp(r.loopSource || secondsNext < duration ? played(secondsNext) : played(duration), 0.0, duration);
                if (r.reversed ? to > from : to < from) to = from;   // this pixel is where the loop goes round
                const auto b0 = std::min(audio.waveformCount - 1, static_cast<std::size_t>(std::min(from, to) / duration * static_cast<double>(audio.waveformCount)));
                const auto b1 = std::min(audio.waveformCount - 1, std::max(b0, static_cast<std::size_t>(std::max(from, to) / duration * static_cast<double>(audio.waveformCount))));
                float amp = 0.0f;
                for (auto b = b0; b <= b1; ++b) {
                    const auto& peak = audio.waveform[b];
                    amp = std::max({amp, std::abs(peak.leftMin), std::abs(peak.leftMax), std::abs(peak.rightMin), std::abs(peak.rightMax)});
                }
                const float h = std::max(0.5f, std::min(1.0f, amp) * half);
                g.fillRect(static_cast<float>(px), mid - h, 1.0f, h * 2.0f);
            }
            return;
        }
        if (clip.audioOffline()) {
            g.setColour(ui::colours::danger.withAlpha(0.8f)); g.setFont(ui::font(10.5f));
            g.drawText("audio file missing", inner.toNearestInt(), juce::Justification::centredLeft, true);
            return;
        }
        const auto& notes = clip.notes();
        if (notes.notes.size() == 0) return;
        const std::int64_t length = static_cast<std::int64_t>(notes.loopSteps) * timeline::ticksPerStep;
        int low = 127, high = 0;
        for (std::size_t i = 0; i < notes.notes.size(); ++i) { low = std::min(low, notes.notes[i].pitch); high = std::max(high, notes.notes[i].pitch); }
        const float noteH = std::clamp(inner.getHeight() / static_cast<float>(high - low + 1), 1.5f, 5.0f);
        const float span = inner.getHeight() - noteH;
        const std::int64_t firstCycle = r.offset / length, lastCycle = (r.offset + r.length - 1) / length;
        if (lastCycle - firstCycle > 400) return;
        for (std::int64_t cycle = firstCycle; cycle <= lastCycle; ++cycle) {
            const std::int64_t cycleStart = cycle * length - r.offset;
            if (cycle > firstCycle) { g.setColour(ink.withAlpha(0.25f)); g.fillRect(static_cast<float>(x0 + cycleStart * ppt), inner.getY(), 1.0f, inner.getHeight()); }
            g.setColour(ink);
            for (std::size_t i = 0; i < notes.notes.size(); ++i) {
                const auto& n = notes.notes[i];
                std::int64_t a = cycleStart + static_cast<std::int64_t>(std::llround(n.startStep * timeline::ticksPerStep));
                std::int64_t b = a + static_cast<std::int64_t>(std::llround(n.lengthSteps * timeline::ticksPerStep));
                a = std::max<std::int64_t>(a, 0); b = std::min<std::int64_t>(b, r.length);
                if (b <= a) continue;
                const float x = static_cast<float>(x0 + a * ppt), w = std::max(1.5f, static_cast<float>((b - a) * ppt));
                if (x + w < visibleLeft || x > visibleRight) continue;
                g.setColour(ui::noteColourFor(n.pitch).value_or(ink));
                const float y = inner.getY() + (high == low ? span * 0.5f : span * static_cast<float>(high - n.pitch) / static_cast<float>(high - low));
                g.fillRect(x, y, w, noteH);
            }
        }
    }

    void paintHeader(juce::Graphics& g) {
        namespace col = ui::colours;
        const auto& d = controller.document();
        const auto area = juce::Rectangle<int>(0, topHeight, headerWidth, getHeight() - topHeight);
        juce::Graphics::ScopedSaveState state(g);
        g.reduceClipRegion(area);
        g.setColour(col::raised); g.fillRect(area);
        for (int i = 0; i < displayRowCount(); ++i) {
            const int y = rowTop(i);
            if (rowHidden(i) || y + blockHeight(i) < topHeight || y > getHeight()) continue;
            const int row = timelineRow(i);
            const bool isLane = timeline::isPatternRow(row);
            g.setColour(i == displayRowOf(focus) ? col::hover : (i % 2 == 0 ? col::raised : col::control.withAlpha(0.5f)));
            g.fillRect(0, y, headerWidth - 1, rowHeightAt(i));
            g.setColour(rowColour(row)); g.fillRect(0, y, 4, rowHeightAt(i));
            g.setColour(col::text); g.setFont(ui::font(12.0f, true));
            const auto* folder = isLane ? nullptr : d.trackFolders.folderOf(d.trackId(TrackRole::session, row));
            const bool folderLead = folder != nullptr && folder->members.front() == d.trackId(TrackRole::session, row);
            const juce::String name = headerName(row);
            const int textWidth = headerWidth - (isLane ? 20 : 88) - (folderLead ? 22 : 0);
            if (folder != nullptr) {   // a rail down the left edge marks every row of a folder; the first row also holds the fold arrow
                g.setColour(col::accent.withAlpha(0.8f)); g.fillRect(4, y, 2, rowHeightAt(i));
                if (folderLead) {
                    const auto r = folderToggleRect(i).toFloat();
                    juce::Path arrow;
                    if (folder->collapsed) arrow.addTriangle(r.getX() + 4, r.getY() + 2, r.getX() + 4, r.getBottom() - 2, r.getRight() - 2, r.getCentreY());
                    else arrow.addTriangle(r.getX() + 2, r.getY() + 4, r.getRight() - 2, r.getY() + 4, r.getCentreX(), r.getBottom() - 2);
                    g.setColour(col::text); g.fillPath(arrow);
                }
                g.setColour(col::text); g.setFont(ui::font(12.0f, true));
            }
            g.drawText(name, 12, y + 7, textWidth, 16, juce::Justification::centredLeft, true);
            g.setColour(col::textFaint); g.setFont(ui::font(10.5f));
            if (isLane) { g.drawText("Channel Rack", 12, y + 24, textWidth, 14, juce::Justification::centredLeft, true); }
            else paintRecordingControls(g, i, row);
            g.setColour(col::line); g.fillRect(0, y + rowHeightAt(i) - 1, headerWidth, 1);
            if (!isLane) { paintTakeLaneHeaders(g, i, row); paintPlaylistLaneHeaders(g, i, row); }
        }
        g.setColour(col::lineStrong); g.fillRect(headerWidth - 1, topHeight, 1, getHeight() - topHeight);
    }

    // The button that shows a track's take lanes (with how many takes it has), and the label of each open lane.
    void paintTakeLaneHeaders(juce::Graphics& g, int displayRow, int track) {
        namespace col = ui::colours;
        const auto list = takesOf(track);
        if (list.empty()) return;
        const bool open = takeLanesShown(track);
        const auto button = takeLanesButtonRect(displayRow).toFloat();
        g.setColour(open ? col::accent.withAlpha(0.8f) : col::control); g.fillRoundedRectangle(button, 2.5f);
        g.setColour(open ? col::accentInk : col::textDim); g.setFont(ui::monoFont(9.0f));
        g.drawText(juce::String(static_cast<int>(list.size())), button.toNearestInt(), juce::Justification::centred, false);
        if (!open) return;
        const auto tempo = controller.songTempo();
        for (std::size_t lane = 0; lane < list.size(); ++lane) {
            const auto area = takeLaneBounds(track, static_cast<int>(lane)).withWidth(headerWidth - 1);
            const bool isSel = list[lane]->id == selectedTake;
            g.setColour(isSel ? col::hover : col::inset); g.fillRect(area);
            g.setColour(rowColour(track).withAlpha(0.6f)); g.fillRect(area.withWidth(4).withTrimmedLeft(2));
            g.setColour(col::line); g.fillRect(area.withHeight(1));
            const bool plays = !shown().takePlays(list[lane]->id, tempo).empty();
            g.setColour(plays ? col::text : col::textDim); g.setFont(ui::font(11.0f, plays));
            g.drawText("Take " + juce::String(static_cast<int>(lane) + 1) + (plays ? "  (playing)" : ""), area.withTrimmedLeft(14), juce::Justification::centredLeft, true);
        }
    }

    void paintPlaylistLaneHeaders(juce::Graphics& g, int displayRow, int track) {
        namespace col = ui::colours;
        const auto list = committed().versionsOf(track);
        if (list.empty()) return;
        const bool open = playlistLanesShown(track);
        const auto button = playlistLanesButtonRect(displayRow).toFloat();
        g.setColour(open ? col::accent.withAlpha(0.55f) : col::control); g.fillRoundedRectangle(button, 2.5f);
        g.setColour(open ? col::accentInk : col::textDim); g.setFont(ui::monoFont(9.0f));
        g.drawText("P", button.toNearestInt(), juce::Justification::centred, false);
        if (!open) return;
        const auto parked = committed().parkedPlaylistsOf(track);
        for (std::size_t lane = 0; lane < parked.size(); ++lane) {
            const auto area = playlistLaneBounds(track, static_cast<int>(lane)).withWidth(headerWidth - 1);
            g.setColour(col::inset); g.fillRect(area);
            g.setColour(rowColour(track).withAlpha(0.45f)); g.fillRect(area.withWidth(4).withTrimmedLeft(2));
            g.setColour(col::line); g.fillRect(area.withHeight(1));
            g.setColour(col::textDim); g.setFont(ui::font(11.0f));
            g.drawText(juce::String::fromUTF8(parked[lane]->name.c_str()), area.withTrimmedLeft(14), juce::Justification::centredLeft, true);
        }
    }

    // The second line of a track's header (its input, and whether it monitors), its arm button and its input meter.
    void paintRecordingControls(juce::Graphics& g, int displayRow, int track) {
        namespace col = ui::colours;
        const auto& s = controller.document().tracks[static_cast<std::size_t>(track)].settings;
        const int y = rowTop(displayRow);
        const bool available = inputAvailable(track);
        juce::String line = inputText(track);
        if (s.monitoring()) line << "  ·  monitoring";
        else if (s.monitor == static_cast<int>(InputMonitor::off)) line << "  ·  monitor off";
        g.setColour(!available && (s.armed || s.monitoring()) ? col::warning : col::textFaint);
        g.setFont(ui::font(10.5f));
        g.drawText(available || !(s.armed || s.monitoring()) ? line : inputText(track) + "  ·  input not enabled", 12, y + 24, headerWidth - 48, 14,
                   juce::Justification::centredLeft, true);
        const auto arm = armRect(displayRow).toFloat();
        const auto recordRed = juce::Colour(0xffe5484d);
        g.setColour(s.armed ? recordRed : col::control);
        g.fillEllipse(arm);
        g.setColour(s.armed ? recordRed.brighter(0.4f) : col::textFaint);
        g.drawEllipse(arm.reduced(0.5f), 1.0f);
        g.setColour(s.armed ? juce::Colours::white : col::textFaint);
        g.fillEllipse(arm.withSizeKeepingCentre(7.0f, 7.0f));
        if (s.armed || s.monitoring()) {   // input level along the bottom of the row
            const float level = std::min(1.0f, inputLevel(track));
            const auto meter = juce::Rectangle<float>(12.0f, static_cast<float>(y + rowHeightAt(track) - 5), static_cast<float>(headerWidth - 24), 2.0f);
            g.setColour(col::inset); g.fillRect(meter);
            g.setColour(level > 0.95f ? recordRed : col::accent);
            g.fillRect(meter.withWidth(meter.getWidth() * level));
        }
    }

    void paintTop(juce::Graphics& g, const timeline::Timeline& t) {
        namespace col = ui::colours;
        g.setColour(col::raised); g.fillRect(0, 0, getWidth(), topHeight);
        g.setColour(col::textFaint); g.setFont(ui::font(10.5f, true));
        g.drawText("MARKERS", 12, 0, headerWidth - 16, markerStripHeight, juce::Justification::centredLeft);
        g.drawText("LOOP", 12, markerStripHeight, headerWidth - 16, loopStripHeight, juce::Justification::centredLeft);
        g.drawText("BARS", 12, markerStripHeight + loopStripHeight, headerWidth - 16, rulerHeight, juce::Justification::centredLeft);
        g.drawText("SECTIONS", 12, sectionTop, headerWidth - 16, sectionStripHeight, juce::Justification::centredLeft);
        g.drawText("CHORDS", 12, chordTop, headerWidth - 16, chordStripHeight, juce::Justification::centredLeft);
        juce::Graphics::ScopedSaveState state(g);
        g.reduceClipRegion(headerWidth, 0, getWidth() - headerWidth, topHeight);
        g.setColour(col::inset); g.fillRect(headerWidth, chordTop, getWidth() - headerWidth, chordStripHeight);
        for (const auto& c : t.chords) {
            const auto bounds = chordBounds(c);
            g.setColour(ui::trackColour(c.root % 8).withAlpha(.6f)); g.fillRoundedRectangle(bounds, 2);
            const auto label = juce::String(timeline::chordText(c));
            g.setColour(col::text); g.drawFittedText(label, bounds.reduced(4, 0).toNearestInt(), juce::Justification::centredLeft, 1);
        }
        g.setColour(col::inset); g.fillRect(headerWidth, sectionTop, getWidth() - headerWidth, sectionStripHeight);
        for (const auto& s : t.sections) {
            const auto bounds = sectionBounds(s);
            g.setColour(ui::trackColour(s.colour % 8).withAlpha(.6f)); g.fillRoundedRectangle(bounds, 2);
            g.setColour(col::text); g.drawFittedText(juce::String::fromUTF8(s.name.c_str()), bounds.reduced(4, 0).toNearestInt(), juce::Justification::centredLeft, 1);
        }
        // Loop strip.
        {
            const auto loop = loopBounds();
            g.setColour(col::inset); g.fillRect(headerWidth, markerStripHeight, getWidth() - headerWidth, loopStripHeight);
            g.setColour(t.loopEnabled ? col::accent.withAlpha(0.55f) : col::textFaint.withAlpha(0.3f));
            g.fillRect(loop.reduced(0.0f, 2.0f));
            g.setColour(t.loopEnabled ? col::accent : col::textFaint);
            g.fillRect(loop.getX(), loop.getY() + 1.0f, 2.0f, loop.getHeight() - 2.0f);
            g.fillRect(loop.getRight() - 2.0f, loop.getY() + 1.0f, 2.0f, loop.getHeight() - 2.0f);
        }
        // Ruler: a number every few bars, ticks at the bars, beats and sixteenths that fit.
        const int labelStep = barLabelStep();
        const int rulerTop = markerStripHeight + loopStripHeight;
        if (timeSelection) {
            const auto [from, to] = *timeSelection;
            const float left = static_cast<float>(std::max<double>(headerWidth, xForTick(static_cast<double>(from))));
            const float right = static_cast<float>(std::min<double>(getWidth(), xForTick(static_cast<double>(to))));
            if (right > left) {
                g.setColour(col::accent.withAlpha(0.45f));
                g.fillRect(left, static_cast<float>(rulerTop), right - left, static_cast<float>(rulerHeight));
            }
        }
        const bool timecodeRuler = scoringSettings().showTimecode;   // PARITY-43
        float timecodeFree = 0.0f;   // the right edge of the last timecode drawn
        forEachGridLine(t, scrollX, scrollX + visibleTicks(), fineGrid(), [&](std::int64_t whole, int kind, std::int64_t barIndex, std::int64_t beatIndex) {
            const float x = static_cast<float>(xForTick(static_cast<double>(whole)));
            if (x < headerWidth || x > getWidth()) return;
            const bool bar = kind == 2, beat = kind == 1;
            g.setColour(bar ? col::textDim : col::textFaint.withAlpha(0.7f));
            g.fillRect(x, static_cast<float>(rulerTop + (bar ? 4 : beat ? 14 : 18)), 1.0f, static_cast<float>(rulerHeight - (bar ? 4 : beat ? 14 : 18)));
            if (timecodeRuler) {
                if ((bar || beat) && x >= timecodeFree) {
                    g.setColour(col::text); g.setFont(ui::monoFont(10.5f));
                    g.drawText(timecodeAt(whole), juce::roundToInt(x) + 3, rulerTop, 80, 14, juce::Justification::centredLeft);
                    timecodeFree = x + 92.0f;
                }
            } else if (bar && barIndex % labelStep == 0) {
                g.setColour(col::text); g.setFont(ui::monoFont(10.5f));
                g.drawText(juce::String(barIndex + 1), juce::roundToInt(x) + 3, rulerTop, 40, 14, juce::Justification::centredLeft);
            } else if (beat && ppt * static_cast<double>(t.meterMap().meterAtBar(barIndex).beatTicks()) >= 30.0) {
                g.setColour(col::textFaint); g.setFont(ui::monoFont(9.5f));
                g.drawText(juce::String(barIndex + 1) + "." + juce::String(beatIndex + 1), juce::roundToInt(x) + 3, rulerTop + 2, 40, 12, juce::Justification::centredLeft);
            }
        });
        // Time signature changes: a label after the bar number.
        for (const auto& c : t.meterChanges) {
            const auto box = meterBounds(c);
            if (box.getRight() < headerWidth || box.getX() > getWidth()) continue;
            g.setColour(col::accent.withAlpha(0.85f));
            g.fillRoundedRectangle(box, 2.5f);
            g.setColour(col::accentInk); g.setFont(ui::monoFont(9.5f));
            g.drawText(meterText({c.numerator, c.denominator}), box.toNearestInt().reduced(4, 0), juce::Justification::centredLeft, false);
        }
        g.setColour(col::line); g.fillRect(headerWidth, topHeight - 1, getWidth() - headerWidth, 1);
        // Markers.
        for (const auto& m : t.markers) {
            const auto box = markerBounds(m);
            if (box.getRight() < headerWidth || box.getX() > getWidth()) continue;
            const auto colour = ui::trackColour(m.colour);
            g.setColour(colour.withAlpha(m.id == selectedMarker ? 1.0f : 0.8f));
            g.fillRoundedRectangle(box, 3.0f);
            if (m.lockSeconds >= 0.0) {   // PARITY-43: locked to its time
                g.setColour(juce::Colours::white); g.fillRect(box.getX(), box.getY(), 2.0f, box.getHeight());
            }
            if (!m.note.empty()) {   // REQ-13
                g.setColour(col::accentInk); g.fillEllipse(box.getRight() - 7.0f, box.getY() + 2.0f, 4.0f, 4.0f);
            }
            g.setColour(col::accentInk); g.setFont(ui::font(10.5f, true));
            g.drawText(juce::String::fromUTF8(m.name.c_str()), box.toNearestInt().reduced(5, 0), juce::Justification::centredLeft, true);
            if (m.id == selectedMarker) { g.setColour(juce::Colours::white); g.drawRoundedRectangle(box, 3.0f, 1.5f); }
        }
        // Tempo changes: a line through the ruler and a flag with the tempo.
        for (const auto& c : t.tempoChanges) {
            const auto box = tempoBounds(c);
            if (box.getRight() < headerWidth || box.getX() > getWidth()) continue;
            g.setColour(col::warning);
            g.fillRect(box.getX(), static_cast<float>(rulerTop), 1.5f, static_cast<float>(rulerHeight));
            g.setColour(col::warning.withAlpha(0.85f));
            g.fillRoundedRectangle(box, 2.5f);
            g.setColour(col::accentInk); g.setFont(ui::monoFont(9.5f));
            g.drawText(tempoLabel(c.bpm), box.toNearestInt().reduced(4, 0), juce::Justification::centredLeft, false);
        }
        // A tempo ramp being drawn: its range and the tempi it would run between.
        if (drag.kind == DragKind::ramp && drag.active) {
            const float left = static_cast<float>(std::max<double>(headerWidth, xForTick(static_cast<double>(drag.fromTick))));
            const float right = static_cast<float>(std::min<double>(getWidth(), xForTick(static_cast<double>(drag.toTick))));
            g.setColour(col::warning.withAlpha(0.35f));
            if (right > left) g.fillRect(left, static_cast<float>(rulerTop), right - left, static_cast<float>(rulerHeight));
            g.setColour(col::text); g.setFont(ui::monoFont(10.5f));
            g.drawText(tempoLabel(drag.rampStart) + " to " + (drag.rampEnd == 0.0 ? juce::String("?") : tempoLabel(drag.rampEnd)),
                juce::roundToInt(left) + 4, rulerTop + rulerHeight - 14, 160, 13, juce::Justification::centredLeft, false);
        }
        // The play position and the playhead on the ruler.
        const float cx = static_cast<float>(xForTick(static_cast<double>(cursor)));
        if (cx >= headerWidth && cx <= getWidth()) {
            g.setColour(col::solo);
            juce::Path flag; flag.addTriangle(cx - 5.0f, static_cast<float>(rulerTop), cx + 5.0f, static_cast<float>(rulerTop), cx, static_cast<float>(rulerTop) + 8.0f);
            g.fillPath(flag);
        }
        if (playhead >= 0) {
            const float px = static_cast<float>(xForTick(static_cast<double>(playhead)));
            if (px >= headerWidth && px <= getWidth()) { g.setColour(col::warning); g.fillRect(px, static_cast<float>(rulerTop), 2.0f, static_cast<float>(rulerHeight)); }
        }
    }

    ProjectController& controller;
    double ppt{defaultPixelsPerTick}, scrollX{0.0};
    int scrollYpx{0};
    int inlineAutomationRow{-1};
    int rowPx{rowHeight};
    tlui::Snap snapMode{tlui::Snap::automatic};
    timeline::Ids selected;
    std::optional<std::pair<std::int64_t, std::int64_t>> timeSelection;
    std::uint32_t selectedMarker{0};
    std::int64_t cursor{0}, playhead{-1};
    int focus{0};
    bool follow{true};
    bool automationFollowsClips{};
    std::optional<timeline::Timeline> preview;
    std::uint32_t laneScope{};
    std::vector<std::pair<TrackId, int>> trackHeights;   // tracks with a row height of their own (PARITY-32; view only, not saved)
    std::vector<TrackId> laneTracks;   // ids of the tracks showing their take lanes (view only, not saved)
    std::vector<TrackId> playlistTracks;   // ids of the tracks showing inactive playlist lanes (view only, not saved)
    std::uint32_t playlistScope{};
    std::uint32_t selectedTake{0};
    DropPlan dropGhost;   // where a row dragged from the clip list would land, while it is over the lanes
    Drag drag;
};

// The whole screen: the toolbar, the timeline, its scroll bars and a line of help.

// One editable automation lane at a time. Edits stay in a local preview during a
// gesture and commit once on mouse-up, so a drag is one undo transaction. Every change is an automation command
// (SetAutomationRead, AddAutomationPoint, MoveAutomationPoint, RemoveAutomationPoint).
// A lane is a track's volume, pan or send, or (T1-09) a parameter of a plugin on the track: the owner lists those
// through pluginParameters, and they are offered in one submenu per plugin. Plugin values are normalized (0 to 1).
// A mixer rack's eight macros (RACK-01 part 2) are offered in a Macros submenu, also 0 to 1.
class TrackAutomationEditor final : public juce::Component {
public:
    struct PluginParameter { automation::ParameterTarget target; juce::String plugin, parameter; };
    // The automatable parameters of the plugins on a track (its instrument, then its FX), or none.
    // `track` is a track index, or the rack number of one of pluginTargets' entries.
    std::function<std::vector<PluginParameter>(int track)> pluginParameters;
    // Where else plugins sit (T1-09): the master, returns, buses and the Channel Rack, by rack number and name. They
    // are offered after the tracks, with their plugins' parameters only (they have no volume, pan or send lanes here).
    std::function<std::vector<std::pair<int, juce::String>>()> pluginTargets;
    std::function<void()> onTargetChanged;

    int trackRow() const { return trackChosen() ? selectedTrack() : -1; }
    void setInlineCanvas(TimelineCanvas* next) {
        if (inlineCanvas == next) return;
        inlineCanvas = next;
        preview.reset(); base.reset(); origin.reset();
        repaint();
    }
    static constexpr int pluginBase = 1000;   // parameter chooser ids of plugin parameters
    static constexpr int targetBase = 10000;  // target chooser ids of pluginTargets' entries (plus the rack number)
    static constexpr int noParameter = 999;   // the greyed-out item shown where a target has no plugin parameters
    static constexpr int macroBase = 900;     // parameter chooser ids of the rack's macros
    static constexpr int fxBase = 5000;       // parameter chooser ids of the track's MIDI effect numbers (PARITY-09)
    static constexpr int mixBase = 800;       // parameter chooser ids of a master, return, bus or channel strip's Volume (800), Pan (801) and Mute (802) (PARITY-33)
    // One MIDI effect number of the chosen track: its effect's id in the chain, and which of the effect's numbers.
    struct FxChoice { int device{}, param{}; juce::String label; };

    explicit TrackAutomationEditor(ProjectController& owner) : controller(owner) {
        setName("Track automation");
        addAndMakeVisible(trackBox); addAndMakeVisible(parameterBox); addAndMakeVisible(curveBox);
        addAndMakeVisible(enableButton); addAndMakeVisible(modeBox); addAndMakeVisible(toolsButton); addAndMakeVisible(pencilButton); addAndMakeVisible(hint);
        pencilButton.setButtonText("Pencil"); pencilButton.setName("Automation pencil"); pencilButton.setClickingTogglesState(true);
        pencilButton.setTooltip("Draw freehand: drag across the lane and the stroke becomes points on the Song grid, replacing what was there. One Undo step");
        pencilButton.onClick = [this] { tell({}); repaint(); };
        toolsButton.setButtonText("Tools"); toolsButton.setName("Automation tools");
        toolsButton.setTooltip("Reshape this lane: thin out points, scale or compress it, flip, reverse or tilt it, or stamp an LFO. Works on the Song loop range when a loop is set, otherwise on the whole lane");
        toolsButton.onClick = [this] { showToolsMenu(); };
        // P0 WS-5: how the lane records the mixer's moves while the Song plays. Off is the read mode: it plays only.
        modeBox.setName("Automation mode");
        modeBox.addItem("Off", 1); modeBox.addItem("Write", 2); modeBox.addItem("Latch", 3); modeBox.addItem("Touch", 4);
        modeBox.setTooltip("Record this lane from the mixer, the macro knob or the plugin's own window while the Song plays: Write from play to stop, Latch from the first move to stop, Touch while the control moves");
        modeBox.onChange = [this] {
            const auto lane = laneRef();
            const int id = modeBox.getSelectedId();
            if (!lane || id < 1 || !armable()) return;
            const auto mode = static_cast<automation::WriteMode>(id - 1);
            juce::String why;
            if (automation_edit::laneMode(controller.document(), *lane) != mode)
                why = command::CommandEngine(controller).batch({command::SetAutomationMode{*lane, mode}}, "Set automation mode").error;
            refresh();
            tell(why);
        };
        // P0 WS-5: a bezier point's two handles, shown while Bezier is chosen, in percent like the piano roll's Chance.
        for (auto* handle : {&handle1, &handle2}) {
            addChildComponent(*handle);
            handle->setSliderStyle(juce::Slider::LinearHorizontal);
            handle->setTextBoxStyle(juce::Slider::TextBoxRight, false, 38, 24);
            handle->setRange(0, 100, 1);
        }
        handle1.setName("Bezier handle 1"); handle2.setName("Bezier handle 2");
        handle1.setTooltip("How far a new bezier point's curve has risen a third of the way to the next point, from 0 to 100 percent");
        handle2.setTooltip("How far a new bezier point's curve has risen two thirds of the way to the next point, from 0 to 100 percent");
        handle1.setValue(0, juce::dontSendNotification); handle2.setValue(100, juce::dontSendNotification);   // an S-curve
        handle1Label.setText("Start", juce::dontSendNotification); handle2Label.setText("End", juce::dontSendNotification);
        handle1Label.attachToComponent(&handle1, true); handle2Label.attachToComponent(&handle2, true);
        trackBox.setName("Automation track"); parameterBox.setName("Automation parameter");
        refreshParameters(); parameterBox.setSelectedId(1);
        curveBox.setName("Automation interpolation");
        curveBox.addItem("Linear", 1); curveBox.addItem("Hold", 2); curveBox.addItem("Exponential", 3); curveBox.addItem("Bezier", 4); curveBox.setSelectedId(1);
        curveBox.onChange = [this] { resized(); };
        enableButton.setButtonText("Read"); enableButton.setName("Automation read"); enableButton.setClickingTogglesState(true);
        enableButton.setTooltip("Enable playback of this automation lane");
        hint.setText(helpText, juce::dontSendNotification);
        hint.setColour(juce::Label::textColourId, ui::colours::textDim); hint.setFont(ui::font(11.0f));
        trackBox.onChange = [this] {
            // A macro belongs to its rack: another track or place starts again from its first lane, as for a plugin.
            if (parameterBox.getSelectedId() >= macroBase && parameterBox.getSelectedId() < macroBase + rackMacroCount) parameterBox.setSelectedId(1, juce::dontSendNotification);
            trackOwner = trackChosen() ? controller.document().trackId(TrackRole::session, selectedTrack()) : TrackId{};
            preview.reset(); base.reset(); refresh();
            if (onTargetChanged) onTargetChanged();
        };
        parameterBox.onChange = [this] {
            const auto* plugin = selectedPlugin();
            chosenPlugin = plugin != nullptr ? std::optional<automation::ParameterTarget>(plugin->target) : std::nullopt;
            preview.reset(); base.reset(); refresh();
        };
        enableButton.onClick = [this] {
            const auto lane = laneRef();
            bool found = false, enabled = false;
            withLane(controller.timeline(), [&](const auto& l) { found = true; enabled = l.enabled; });
            juce::String why;
            if (lane && found) why = command::CommandEngine(controller).batch({command::SetAutomationRead{*lane, !enabled}}, "Toggle automation read").error;
            refresh();
            tell(why);
        };
        refresh();
    }
    void refresh() {
        const auto& d = controller.document();
        const int previous = trackBox.getSelectedId();
        trackBox.clear(juce::dontSendNotification);
        for (int t = 0; t < d.trackCount(); ++t) trackBox.addItem("Track " + juce::String(t + 1), t + 1);
        bool keep = false;
        if (pluginTargets) for (const auto& [rack, name] : pluginTargets()) {
            trackBox.addItem(name, targetBase + rack);
            keep = keep || previous == targetBase + rack;
        }
        // A target that has gone (a removed return or bus) falls back to track 1.
        const int row = d.trackSlot(trackOwner, TrackRole::session);
        const int fallback = std::clamp(d.selectedTrack, 0, d.trackCount() - 1);
        trackBox.setSelectedId(keep ? previous : (row >= 0 ? row : fallback) + 1, juce::dontSendNotification);
        trackOwner = trackChosen() ? d.trackId(TrackRole::session, selectedTrack()) : TrackId{};
        refreshParameters();
        bool found = false, enabled = false;
        withLane(controller.timeline(), [&](const auto& lane) { found = true; enabled = lane.enabled; });
        enableButton.setToggleState(found && enabled, juce::dontSendNotification);
        enableButton.setEnabled(found && !controller.isBusy());
        const auto lane = laneRef();
        modeBox.setSelectedId(lane && armable() ? static_cast<int>(automation_edit::laneMode(d, *lane)) + 1 : 1, juce::dontSendNotification);
        modeBox.setEnabled(lane.has_value() && armable() && !controller.isBusy());
        toolsButton.setEnabled(lane.has_value() && !controller.isBusy());
        repaint();
    }
    void resized() override {
        auto bar = getLocalBounds().removeFromTop(30).reduced(6, 3);
        trackBox.setBounds(bar.removeFromLeft(110)); bar.removeFromLeft(6);
        parameterBox.setBounds(bar.removeFromLeft(normalized() ? 220 : 110)); bar.removeFromLeft(6);
        curveBox.setBounds(bar.removeFromLeft(95)); bar.removeFromLeft(6);
        const bool bezier = curveBox.getSelectedId() == 4;
        handle1.setVisible(bezier); handle2.setVisible(bezier);
        if (bezier) {
            bar.removeFromLeft(36); handle1.setBounds(bar.removeFromLeft(110)); bar.removeFromLeft(6);
            bar.removeFromLeft(30); handle2.setBounds(bar.removeFromLeft(110)); bar.removeFromLeft(6);
        }
        enableButton.setBounds(bar.removeFromLeft(60)); bar.removeFromLeft(6);
        modeBox.setBounds(bar.removeFromLeft(80)); bar.removeFromLeft(6);
        toolsButton.setBounds(bar.removeFromLeft(56)); bar.removeFromLeft(6);
        pencilButton.setBounds(bar.removeFromLeft(64)); bar.removeFromLeft(6);
        hint.setBounds(bar);
    }
    void paint(juce::Graphics& g) override {
        g.fillAll(ui::colours::raised);
        const auto area = plot(); if (area.isEmpty()) return;
        g.setColour(ui::colours::window); g.fillRect(area);
        g.reduceClipRegion(area.getSmallestIntegerContainer());
        const auto& t = preview ? *preview : controller.timeline();
        const float baseline = !normalized() && selectedParameter() == automation::Parameter::volume ? 1.0f : 0.0f;
        const float baselineY = yFor(baseline);
        g.setColour(ui::colours::line); g.drawHorizontalLine(juce::roundToInt(baselineY), area.getX(), area.getRight());
        withLane(t, [&](const auto& lane) {
            if (lane.points.empty()) return;
            g.setColour(lane.enabled ? ui::colours::accent : ui::colours::textDim);
            juce::Path path; path.startNewSubPath(std::min(area.getX(), xFor(lane.points.front().tick)), yFor(lane.points.front().value));
            for (std::size_t i = 0; i < lane.points.size(); ++i) {
                const auto& p = lane.points[i]; const float x = xFor(p.tick), y = yFor(p.value);
                if (i > 0 && (lane.points[i - 1].curve == automation::Curve::hold || steppedLane())) path.lineTo(x, yFor(lane.points[i - 1].value));
                if (i > 0 && !steppedLane() && (lane.points[i - 1].curve == automation::Curve::exponential
                              || lane.points[i - 1].curve == automation::Curve::bezier)) {   // drawn as the engine plays it
                    const auto& left = lane.points[i - 1];
                    const float x0 = xFor(left.tick);
                    for (int step = 1; step < 24; ++step) {
                        const double amount = step / 24.0;
                        path.lineTo(x0 + (x - x0) * static_cast<float>(amount),
                                    yFor(static_cast<float>(automation::interpolate(left.value, p.value, amount, left.curve, left.handle1, left.handle2))));
                    }
                }
                path.lineTo(x, y);
            }
            path.lineTo(std::max(area.getRight(), xFor(lane.points.back().tick)), yFor(lane.points.back().value));
            g.strokePath(path, juce::PathStrokeType(1.5f));
            for (const auto& p : lane.points) g.fillEllipse(xFor(p.tick) - 4.0f, yFor(p.value) - 4.0f, 8.0f, 8.0f);
        });
        if (strokeBase && stroke.size() > 1) {   // the pencil stroke being drawn
            juce::Path line;
            for (std::size_t i = 0; i < stroke.size(); ++i) { const auto x = xFor(stroke[i].tick), y = yFor(stroke[i].value); if (i == 0) line.startNewSubPath(x, y); else line.lineTo(x, y); }
            g.setColour(ui::colours::accent); g.strokePath(line, juce::PathStrokeType(1.5f));
        }
        if (const auto* info = selectedFxInfo()) {   // a MIDI effect number reads in its own units
            g.setFont(ui::font(10.5f)); g.setColour(ui::colours::textDim);
            g.drawText(midiFxParamText(*info, info->max), area.toNearestInt().withHeight(14).translated(4, 0), juce::Justification::topLeft, false);
            g.drawText(midiFxParamText(*info, info->min), area.toNearestInt().removeFromBottom(14).translated(4, 0), juce::Justification::bottomLeft, false);
            withLane(t, [&](const auto& lane) {
                for (const auto& p : lane.points)
                    g.drawText(midiFxParamText(*info, midifx::paramFromNormalized(*info, p.value)),
                               juce::Rectangle<float>(xFor(p.tick) + 6.0f, yFor(p.value) - 16.0f, 110.0f, 14.0f).toNearestInt(), juce::Justification::centredLeft, false);
            });
        }
    }
    void mouseDown(const juce::MouseEvent& e) override {
        if (controller.isBusy() || !plot().contains(e.position)) return;
        const auto lane = laneRef();
        if (!lane) return;   // nothing to draw where there is no plugin parameter
        tell({});
        if (pencilButton.getToggleState() && !e.mods.isPopupMenu()) {   // PARITY-33 part 2: a freehand stroke, written on release
            stroke.clear(); strokeBase = controller.timeline(); addStrokeSample(e.position); repaint();
            return;
        }
        // The point under the mouse, if any: a drag moves it, a right-click deletes it.
        std::optional<automation::Point> nearest;
        withLane(controller.timeline(), [&](const auto& l) {
            float distance = 100.0f;
            for (const auto& p : l.points) {
                const float dx = xFor(p.tick) - e.position.x, dy = yFor(p.value) - e.position.y;
                if (const float d = dx * dx + dy * dy; d < distance) { distance = d; nearest = p; }
            }
        });
        if (e.mods.isPopupMenu()) {
            if (nearest) tell(command::CommandEngine(controller).batch({command::RemoveAutomationPoint{*lane, nearest->tick}}, "Delete automation point").error);
            refresh();
            return;
        }
        base = controller.timeline(); origin = nearest;
        updatePoint(e.position, e.mods.isAltDown()); repaint();
    }
    void mouseDrag(const juce::MouseEvent& e) override {
        if (strokeBase) { addStrokeSample(e.position); repaint(); return; }
        if (preview && !e.mods.isPopupMenu()) { updatePoint(e.position, e.mods.isAltDown()); repaint(); }
    }
    void mouseWheelMove(const juce::MouseEvent& e, const juce::MouseWheelDetails& wheel) override {
        if (inlineCanvas) inlineCanvas->mouseWheelMove(e.getEventRelativeTo(inlineCanvas), wheel);
        else juce::Component::mouseWheelMove(e, wheel);
    }
    void mouseUp(const juce::MouseEvent&) override { if (strokeBase) finishStroke(); else if (preview) finish(); }
private:
    inline static const juce::String helpText{"Click to add; drag to move; right-click a point to delete. Values are absolute."};
    // PARITY-33 part 1: reshapes the Song loop range of the lane (the whole lane when no loop is set): thin out points,
    // scale or compress the values, stamp an LFO. Each is one WriteAutomationLane, so one Undo step.
    void showToolsMenu() {
        const auto lane = laneRef();
        if (!lane || controller.isBusy()) return;
        juce::PopupMenu menu, thin, scale, stamp;
        static constexpr const char* tolerance[] = {"Light", "Medium", "Strong"};
        static constexpr double factors[] = {0.25, 0.5, 0.75, 1.25, 1.5, 2.0};
        static constexpr const char* shapes[] = {"Sine", "Triangle", "Saw", "Square"};
        static constexpr double cycles[] = {1.0, 2.0, 4.0, 8.0};
        for (int i = 0; i < 3; ++i) thin.addItem(100 + i, tolerance[i]);
        for (int i = 0; i < 6; ++i) scale.addItem(200 + i, juce::String(juce::roundToInt(factors[i] * 100.0)) + "%");
        for (int s = 0; s < 4; ++s) {
            juce::PopupMenu shape;
            for (int c = 0; c < 4; ++c) shape.addItem(300 + s * 10 + c, juce::String(static_cast<int>(cycles[c])) + (c == 0 ? " cycle" : " cycles"));
            stamp.addSubMenu(shapes[s], shape);
        }
        menu.addSubMenu("Thin out points", thin);
        menu.addSubMenu("Scale or compress", scale);
        menu.addSubMenu("Stamp an LFO (needs a loop)", stamp);
        // PARITY-33 part 3: transforms.
        juce::PopupMenu tilt;
        for (int i = 0; i < 6; ++i) tilt.addItem(130 + i, tiltNames[i]);
        menu.addItem(120, "Flip upside down");
        menu.addItem(121, "Reverse (play it backwards)");
        menu.addSubMenu("Tilt", tilt);
        juce::PopupMenu skewMenu;
        for (int i = 0; i < 4; ++i) skewMenu.addItem(150 + i, skewNames[i]);
        menu.addSubMenu("Time skew (bend the timing)", skewMenu);
        // PARITY-18 part 1: reusable automation clips, kept in the user's own folder so every project can use them.
        menu.addSeparator();
        menu.addItem(400, "Save range as automation clip...");
        const auto clips = automation_clips::list(clipFolder());
        static constexpr const char* stampWhere[] = {"Across the loop range (or this lane)", "Loop range, repeated twice", "Loop range, repeated 4 times",
                                                     "1 bar from the loop start", "2 bars from the loop start", "4 bars from the loop start", "8 bars from the loop start"};
        juce::PopupMenu stampClip, renameClip, deleteClip;
        for (std::size_t i = 0; i < clips.size() && i < maxClipsListed; ++i) {
            juce::PopupMenu where;
            for (int w = 0; w < 7; ++w) where.addItem(1000 + static_cast<int>(i) * 10 + w, stampWhere[w]);
            stampClip.addSubMenu(juce::String(clips[i].name), where);
            renameClip.addItem(600 + static_cast<int>(i), juce::String(clips[i].name));
            deleteClip.addItem(700 + static_cast<int>(i), juce::String(clips[i].name));
        }
        menu.addSubMenu("Stamp automation clip", stampClip, !clips.empty());
        menu.addSubMenu("Rename automation clip", renameClip, !clips.empty());
        menu.addSubMenu("Delete automation clip", deleteClip, !clips.empty());
        // T1-07: linked stamps. The clip is kept in the project; editing it rewrites every stamp made from it.
        menu.addSeparator();
        const bool linkable = !lane->isMacro() && !lane->isMidiFx();
        juce::PopupMenu stampLinked, editLinked;
        for (std::size_t i = 0; i < clips.size() && i < maxClipsListed; ++i) {
            juce::PopupMenu where;
            for (int w = 0; w < 7; ++w) where.addItem(2000 + static_cast<int>(i) * 10 + w, stampWhere[w]);
            stampLinked.addSubMenu(juce::String(clips[i].name), where);
        }
        const auto& pooled = controller.document().automationLinks.pool;
        for (std::size_t i = 0; i < pooled.size() && i < 100; ++i) editLinked.addItem(800 + static_cast<int>(i), juce::String(pooled[i].name));
        menu.addSubMenu("Stamp linked automation clip", stampLinked, linkable && !clips.empty());
        menu.addSubMenu("Update linked clip from this range", editLinked, linkable && !pooled.empty());
        menu.addItem(450, "Unlink stamps on this lane", linkable);
        menu.showMenuAsync(juce::PopupMenu::Options().withTargetComponent(&toolsButton), [this, safe = juce::Component::SafePointer<TrackAutomationEditor>(this), lane = *lane](int id) {
            if (safe == nullptr || id == 0) return;
            applyTool(lane, id);
        });
    }
    static constexpr std::size_t maxClipsListed = 40;
    static constexpr double tiltAmounts[] = {-0.5, -0.25, -0.1, 0.1, 0.25, 0.5};
    static constexpr double skewPowers[] = {2.0, 1.5, 0.67, 0.5};
    static constexpr const char* skewNames[] = {"Earlier, strong", "Earlier", "Later", "Later, strong"};
    static constexpr const char* tiltNames[] = {"Down, strong", "Down", "Down, light", "Up, light", "Up", "Up, strong"};
    static juce::File clipFolder() {
        return juce::File::getSpecialLocation(juce::File::userApplicationDataDirectory).getChildFile("Alien Studio").getChildFile("AutomationClips");
    }
    // The range a tool works on: the Song loop range, or the whole lane when no loop is set.
    bool toolRange(const std::vector<automation::Point>* held, std::int64_t& from, std::int64_t& to) const {
        const auto& d = controller.document();
        if (d.timeline.loopEnabled && d.timeline.loopEnd > d.timeline.loopStart) { from = d.timeline.loopStart; to = d.timeline.loopEnd; return true; }
        if (held != nullptr && !held->empty()) { from = held->front().tick; to = held->back().tick; return to > from; }
        return false;
    }
    // Asks for a clip name, then calls `done` with it.
    void askClipName(const juce::String& title, const juce::String& initial, std::function<void(std::string)> done) {
        auto* dialog = new juce::AlertWindow(title, "Names are kept in your own automation clip folder.", juce::MessageBoxIconType::NoIcon, this);
        dialog->addTextEditor("name", initial, "Name");
        dialog->addButton("OK", 1, juce::KeyPress(juce::KeyPress::returnKey));
        dialog->addButton("Cancel", 0, juce::KeyPress(juce::KeyPress::escapeKey));
        dialog->enterModalState(true, juce::ModalCallbackFunction::create([safe = juce::Component::SafePointer<TrackAutomationEditor>(this), dialog, done = std::move(done)](int result) {
            if (safe == nullptr || result != 1) return;
            done(dialog->getTextEditorContents("name").trim().toStdString());
        }), true);
    }
    void applyClipTool(const automation_edit::LaneRef& lane, int id) {
        const auto folder = clipFolder();
        const auto clips = automation_clips::list(folder);
        const auto& d = controller.document();
        const auto* held = automation_edit::pointsOf(d, lane);
        const bool limited = !normalized();
        const float low = limited ? parameterMinimum() : 0.0f, high = limited ? parameterMaximum() : 1.0f;
        if (id == 400) {
            std::int64_t from = 0, to = 0;
            if (held == nullptr || !toolRange(held, from, to)) { tell("This lane has no shape to save yet: draw some points, or set a loop range."); return; }
            askClipName("Save automation clip", "My shape", [this, lane, folder, low, high](std::string name) {
                const auto* points = automation_edit::pointsOf(controller.document(), lane);
                std::int64_t a = 0, b = 0;
                if (points == nullptr || !toolRange(points, a, b)) return;
                const auto clip = automation_clips::capture(*points, a, b, low, high, name);
                if (!clip) { tell("That range has no points to save, or the name is empty."); return; }
                tell(automation_clips::save(folder, *clip) ? "Saved automation clip " + juce::String(name) + "." : juce::String("The automation clip could not be saved."));
            });
            return;
        }
        if (id >= 600 && id < 700) {
            const auto i = static_cast<std::size_t>(id - 600);
            if (i >= clips.size()) return;
            const auto from = clips[i].name;
            askClipName("Rename automation clip", juce::String(from), [this, folder, from](std::string to) {
                tell(automation_clips::rename(folder, from, to) ? "Renamed to " + juce::String(to) + "." : juce::String("Could not rename: the name is empty or already used."));
            });
            return;
        }
        if (id >= 700 && id < 800) {
            const auto i = static_cast<std::size_t>(id - 700);
            if (i >= clips.size()) return;
            tell(automation_clips::remove(folder, clips[i].name) ? "Deleted " + juce::String(clips[i].name) + "." : juce::String("Could not delete the automation clip."));
            return;
        }
        if (id == 450) {
            const auto why = command::CommandEngine(controller).batch({command::UnlinkAutomationStamps{lane}}, "Unlink automation stamps").error;
            refresh();
            tell(why);
            return;
        }
        if (id >= 800 && id < 900) {
            const auto& pool = d.automationLinks.pool;
            const auto i = static_cast<std::size_t>(id - 800);
            std::int64_t a = 0, b = 0;
            if (i >= pool.size()) return;
            if (held == nullptr || !toolRange(held, a, b)) { tell("This lane has no shape to take: draw some points, or set a loop range."); return; }
            const auto clip = automation_clips::capture(*held, a, b, low, high, pool[i].name);
            if (!clip) { tell("That range has no points to take."); return; }
            const auto why = command::CommandEngine(controller).batch({command::EditLinkedAutomationClip{*clip}}, "Edit linked automation clip").error;
            refresh();
            tell(why);
            return;
        }
        // Stamp: 1000 + clip * 10 + where; linked stamps are the same plus 1000.
        const bool linked = id >= 2000;
        const int code = linked ? id - 1000 : id;
        const auto index = static_cast<std::size_t>((code - 1000) / 10);
        const int where = (code - 1000) % 10;
        if (index >= clips.size() || where < 0 || where > 6) return;
        std::int64_t from = 0, to = 0;
        const bool haveRange = toolRange(held, from, to);
        std::int64_t start = 0, span = 0;
        int repeats = 1;
        if (where <= 2) {
            if (!haveRange) { tell("Set a loop range on the Song first, or draw points to stamp across."); return; }
            start = from; span = to - from; repeats = where == 0 ? 1 : where == 1 ? 2 : 4;
        } else {
            const bool loop = d.timeline.loopEnabled && d.timeline.loopEnd > d.timeline.loopStart;
            start = loop ? d.timeline.loopStart : 0;
            static constexpr std::int64_t bars[] = {1, 2, 4, 8};
            span = bars[where - 3] * timeline::ticksPerBar;
        }
        auto placed = automation_clips::place(clips[index], start, span, repeats, low, high);
        for (auto& p : placed) p.value = stepValue(p.value);
        if (placed.empty()) { tell("That automation clip does not fit there."); return; }
        const auto why = linked ? command::CommandEngine(controller).batch({command::StampLinkedAutomation{lane, clips[index], start, span, repeats, low, high}}, "Stamp linked automation clip").error
            : command::CommandEngine(controller).batch({command::WriteAutomationLane{lane, start, start + span, std::make_shared<const std::vector<automation::Point>>(placed)}}, "Stamp automation clip").error;
        refresh();
        tell(why);
    }
    void applyTool(const automation_edit::LaneRef& lane, int id) {
        if (controller.isBusy()) return;
        if (id >= 400) { applyClipTool(lane, id); return; }
        static constexpr double tolerances[] = {0.005, 0.02, 0.05};
        static constexpr double factors[] = {0.25, 0.5, 0.75, 1.25, 1.5, 2.0};
        static constexpr double cycles[] = {1.0, 2.0, 4.0, 8.0};
        const auto& d = controller.document();
        const auto* held = automation_edit::pointsOf(d, lane);
        const bool limited = !normalized();
        const float low = limited ? parameterMinimum() : 0.0f, high = limited ? parameterMaximum() : 1.0f;
        std::int64_t from = 0, to = 0;
        if (d.timeline.loopEnabled && d.timeline.loopEnd > d.timeline.loopStart) { from = d.timeline.loopStart; to = d.timeline.loopEnd; }
        else if (held != nullptr && !held->empty()) { from = held->front().tick; to = held->back().tick; }
        std::vector<automation::Point> result;
        juce::String name;
        if (id >= 300) {
            if (!(d.timeline.loopEnabled && d.timeline.loopEnd > d.timeline.loopStart)) { tell("Set a loop range on the Song first: an LFO is stamped across it."); return; }
            const int shape = (id - 300) / 10, cycle = (id - 300) % 10;
            if (shape < 0 || shape > 3 || cycle < 0 || cycle > 3) return;
            float centre = (low + high) / 2.0f;
            if (held != nullptr) {
                const auto inside = automation_tools::within(*held, from, to);
                if (!inside.empty()) { double sum = 0.0; for (const auto& p : inside) sum += p.value; centre = static_cast<float>(sum / static_cast<double>(inside.size())); }
            }
            // The waves in the menu are Sine, Triangle, Saw, Square: LfoShape's first four.
            result = automation_tools::stampLfo(from, to, shape, cycles[cycle], 0.5, centre, low, high);
            name = "Stamp LFO";
        } else {
            if (held == nullptr || held->empty()) { tell("This lane has no points to reshape yet."); return; }
            if (id == 120) { result = automation_tools::flip(*held, from, to, low, high); name = "Flip automation"; }
            else if (id == 121) { result = automation_tools::reverse(*held, from, to); name = "Reverse automation"; }
            else if (id >= 150 && id < 160) { const int i = id - 150; if (i < 0 || i > 3) return; result = automation_tools::skew(*held, from, to, skewPowers[i]); name = "Skew automation timing"; }
            else if (id >= 130 && id < 200) { const int i = id - 130; if (i < 0 || i > 5) return; result = automation_tools::tilt(*held, from, to, tiltAmounts[i], low, high); name = "Tilt automation"; }
            else if (id >= 200) { const int i = id - 200; if (i < 0 || i > 5) return; result = automation_tools::scale(*held, from, to, factors[i], low, high); name = "Scale automation"; }
            else { const int i = id - 100; if (i < 0 || i > 2) return; result = automation_tools::thin(*held, from, to, tolerances[i] * static_cast<double>(high - low)); name = "Thin automation"; }
        }
        if (result.empty()) { tell("Nothing to change in that range."); return; }
        for (auto& p : result) p.value = stepValue(p.value);
        const auto why = command::CommandEngine(controller).batch({command::WriteAutomationLane{lane, from, to, std::make_shared<const std::vector<automation::Point>>(std::move(result))}}, name).error;
        refresh();
        tell(why);
    }
    // Shows why an automation command was refused in place of the help line, or the help line again.
    void tell(const juce::String& why) { hint.setText(why.isNotEmpty() ? why : helpText, juce::dontSendNotification); }
    // The chosen lane, as the automation commands name it, or none where there is no plugin parameter to choose.
    std::optional<automation_edit::LaneRef> laneRef() const {
        automation_edit::LaneRef lane;
        if (mixSelected()) { lane.mixStage = static_cast<int>(mixStrip()->first); lane.mixIndex = mixStrip()->second; lane.parameter = selectedParameter(); return lane; }
        if (const int macro = selectedMacro(); macro >= 0) {
            if (const auto rack = macroRack()) return automation_edit::macroLaneRef(rack->first, rack->second, macro);
            return std::nullopt;
        }
        if (const auto* plugin = selectedPlugin()) { lane.plugin = plugin->target; return lane; }
        if (!trackChosen()) return std::nullopt;
        if (const auto* fx = selectedFx()) { lane.track = selectedTrack(); lane.fxDevice = fx->device; lane.fxParam = fx->param; return lane; }
        lane.track = selectedTrack(); lane.parameter = selectedParameter();
        return lane;
    }
    bool trackChosen() const { return trackBox.getSelectedId() < targetBase; }
    // A track's volume, pan and send lanes record from the mixer, a rack's macro lanes from its macro knobs, and a
    // plugin parameter's lane from the plugin's own window.
    // A MIDI effect's lane is drawn, not recorded.
    bool armable() const { return selectedFx() == nullptr && (trackChosen() || normalized()); }
    int selectedTrack() const { return std::max(0, trackBox.getSelectedId() - 1); }
    // What pluginParameters is asked about: the track, or the chosen entry's rack number.
    int selectedRack() const { return trackChosen() ? selectedTrack() : trackBox.getSelectedId() - targetBase; }
    // The mixer rack whose macros are offered, as the macro commands name it: the chosen track, the master, a return
    // or a bus. None for the Channel Rack, whose channels have no macros.
    std::optional<std::pair<RackStage, int>> macroRack() const {
        if (trackChosen()) return std::pair{RackStage::track, selectedTrack()};
        const int rack = selectedRack();
        if (rack == PluginRuntime::masterIndex) return std::pair{RackStage::master, 0};
        if (PluginRuntime::isReturn(rack)) return std::pair{RackStage::returnTrack, rack - PluginRuntime::returnBase};
        if (PluginRuntime::isBus(rack)) return std::pair{RackStage::bus, rack - PluginRuntime::busBase};
        return std::nullopt;
    }
    // The chosen macro (0 to 7), or -1 when the chosen lane is not a macro's.
    int selectedMacro() const {
        const int index = parameterBox.getSelectedId() - macroBase;
        return index >= 0 && index < rackMacroCount && macroRack().has_value() ? index : -1;
    }
    // Plugin parameters and macros run from 0 to 1.
    bool normalized() const { return selectedPlugin() != nullptr || selectedMacro() >= 0 || selectedFx() != nullptr; }
    const FxChoice* selectedFx() const {
        const int index = parameterBox.getSelectedId() - fxBase;
        return trackChosen() && index >= 0 && index < static_cast<int>(fxChoices.size()) ? &fxChoices[static_cast<std::size_t>(index)] : nullptr;
    }
    // The chosen MIDI effect number's description (its range and steps), or null.
    const midifx::ParamInfo* selectedFxInfo() const {
        const auto* fx = selectedFx();
        if (fx == nullptr || selectedTrack() >= controller.document().trackCount()) return nullptr;
        const auto& chain = controller.document().tracks[static_cast<std::size_t>(selectedTrack())].settings.midiFx;
        const int index = chain.indexOfId(static_cast<std::uint16_t>(fx->device));
        return index >= 0 ? &midifx::info(chain.devices[static_cast<std::size_t>(index)].kind).param[static_cast<std::size_t>(fx->param)] : nullptr;
    }
    // Volume, pan, one "Send" item per return that exists (its slot's lane; a removed return's choice falls back
    // to Volume), then the track's plugins' parameters, one submenu per plugin.
    void refreshParameters() {
        juce::StringArray items;
        juce::Array<int> ids;
        if (trackChosen()) {
            items.add("Volume"); items.add("Pan"); items.add("Mute");
            ids.add(1); ids.add(2); ids.add(static_cast<int>(automation::Parameter::mute) + 1);
        }
        else if (const auto strip = mixStrip()) {   // PARITY-33: a master, return or bus has a Volume lane (and a Pan lane, but the master)
            items.add("Volume"); ids.add(mixBase);
            if (strip->first != automation::MixStage::master) { items.add("Pan"); ids.add(mixBase + 1); }
            items.add("Mute"); ids.add(mixBase + 2);
        }
        const auto& returns = controller.document().returns;
        for (int r = 0; r < maxReturns && trackChosen(); ++r) {
            const auto& ret = returns[static_cast<std::size_t>(r)];
            if (!ret.used) continue;
            const auto letter = juce::String::charToString(static_cast<juce::juce_wchar>('A' + r));
            items.add("Send " + letter + (ret.name != defaultReturnName(r) ? " (" + ret.name + ")" : juce::String{}));
            ids.add(3 + r);
        }
        // PARITY-15: a lane per synth setting the track's patch uses; the id is the parameter plus one, as for the others.
        if (trackChosen() && selectedTrack() < controller.document().trackCount())
            if (const auto patch = user_synth::synthPatchOf(controller.document().tracks[static_cast<std::size_t>(selectedTrack())].settings))
                for (int p = 2 + maxReturns; p < static_cast<int>(automation::Parameter::mute); ++p)
                    if (const auto* control = user_synth::controlFor(automation::synthKey(static_cast<automation::Parameter>(p)));
                        control != nullptr && control->appliesTo(*patch)) {
                        items.add("Synth " + juce::String(control->label).toLowerCase());
                        ids.add(p + 1);
                    }
        auto plugins = pluginParameters ? pluginParameters(selectedRack()) : std::vector<PluginParameter>{};
        juce::StringArray macros;
        if (const auto rack = macroRack())
            if (const auto* state = sidechain_edit::rackOf(controller.document(), rack->first, rack->second))
                for (int m = 0; m < rackMacroCount; ++m) macros.add(macroDisplayName(state->macros[static_cast<std::size_t>(m)], m));
        std::vector<FxChoice> fx;
        if (trackChosen() && selectedTrack() < controller.document().trackCount()) {
            const auto& chain = controller.document().tracks[static_cast<std::size_t>(selectedTrack())].settings.midiFx;
            for (int i = 0; i < chain.count; ++i) {
                const auto& device = chain.devices[static_cast<std::size_t>(i)];
                const auto& kind = midifx::info(device.kind);
                for (int p = 0; p < kind.params; ++p)
                    fx.push_back({device.id, p, juce::String(i + 1) + ". " + kind.title + ": " + kind.param[static_cast<std::size_t>(p)].name});
            }
        }
        juce::String signature = juce::String(trackBox.getSelectedId()) + "|" + items.joinIntoString("|") + "|" + macros.joinIntoString("|");
        for (const auto& f : fx) signature << "|fx" << f.device << ":" << f.param << ":" << f.label;
        for (const auto& p : plugins) signature << "|" << p.plugin << ":" << p.parameter << ":" << juce::String(p.target.instance) << ":" << p.target.parameterId;
        if (signature == shownSignature) return;
        shownSignature = signature;
        const int selected = parameterBox.getSelectedId();
        pluginChoices = std::move(plugins);
        // A MIDI effect number stays chosen while its effect (by id) and number are still there.
        int fxRestored = 0;
        if (const auto* before = selectedFx())
            for (std::size_t i = 0; i < fx.size(); ++i)
                if (fx[i].device == before->device && fx[i].param == before->param) fxRestored = fxBase + static_cast<int>(i);
        fxChoices = std::move(fx);
        parameterBox.clear(juce::dontSendNotification);
        for (int i = 0; i < items.size(); ++i) parameterBox.addItem(items[i], ids[i]);
        int restored = 0;
        if (mixStrip() && ids.contains(selected) && selected >= mixBase && selected <= mixBase + 2) restored = selected;   // Volume, Pan or Mute stays chosen
        if (!macros.isEmpty()) {
            juce::PopupMenu macroMenu;
            for (int m = 0; m < macros.size(); ++m) macroMenu.addItem(macroBase + m, macros[m]);
            parameterBox.getRootMenu()->addSubMenu("Macros", macroMenu);
            if (selected >= macroBase && selected < macroBase + macros.size()) restored = selected;   // a macro stays chosen
        }
        if (!fxChoices.empty()) {
            juce::PopupMenu fxMenu;
            for (std::size_t i = 0; i < fxChoices.size(); ++i) fxMenu.addItem(fxBase + static_cast<int>(i), fxChoices[i].label);
            parameterBox.getRootMenu()->addSubMenu("MIDI effects", fxMenu);
            if (fxRestored != 0) restored = fxRestored;
        }
        juce::String group; juce::PopupMenu sub;
        const auto flush = [&] { if (group.isNotEmpty()) parameterBox.getRootMenu()->addSubMenu(group, sub); sub = {}; };
        for (std::size_t i = 0; i < pluginChoices.size(); ++i) {
            const auto& p = pluginChoices[i];
            if (p.plugin != group) { flush(); group = p.plugin; }
            const int id = pluginBase + static_cast<int>(i);
            sub.addItem(id, p.parameter.isNotEmpty() ? p.parameter : juce::String(p.target.parameterId));
            if (restored == 0 && chosenPlugin && p.target == *chosenPlugin) restored = id;
        }
        flush();
        // A macro or plugin parameter stays chosen while it is still there (a plugin parameter found by its target);
        // otherwise back to Volume, or (where there is no Volume) to the first plugin parameter, then the first macro.
        if (restored != 0) { parameterBox.setSelectedId(restored, juce::dontSendNotification); if (restored < pluginBase) chosenPlugin.reset(); }
        else if (!trackChosen()) {
            if (pluginChoices.empty() && macros.isEmpty() && !mixStrip()) { parameterBox.addItem("No plugin parameters", noParameter); parameterBox.setItemEnabled(noParameter, false); }
            parameterBox.setSelectedId(mixStrip() ? mixBase : !pluginChoices.empty() ? pluginBase : !macros.isEmpty() ? macroBase : noParameter, juce::dontSendNotification);
            const auto* first = selectedPlugin();
            chosenPlugin = first != nullptr ? std::optional<automation::ParameterTarget>(first->target) : std::nullopt;
        }
        else { chosenPlugin.reset(); parameterBox.setSelectedId(selected > 0 && selected < pluginBase && ids.contains(selected) ? selected : 1, juce::dontSendNotification); }
        resized();
    }
    const PluginParameter* selectedPlugin() const {
        const int index = parameterBox.getSelectedId() - pluginBase;
        return index >= 0 && index < static_cast<int>(pluginChoices.size()) ? &pluginChoices[static_cast<std::size_t>(index)] : nullptr;
    }
    automation::Parameter selectedParameter() const {
        if (mixSelected()) return parameterBox.getSelectedId() == mixBase + 1 ? automation::Parameter::pan
            : parameterBox.getSelectedId() == mixBase + 2 ? automation::Parameter::mute : automation::Parameter::volume;
        return static_cast<automation::Parameter>(std::clamp(parameterBox.getSelectedId() - 1, 0, automation::parametersPerTrack - 1));
    }
    // PARITY-33: the chosen master, return, bus or channel (its strip), and whether its Volume, Pan or Mute is what the parameter box shows.
    std::optional<std::pair<automation::MixStage, int>> mixStrip() const {
        if (trackChosen()) return std::nullopt;
        const int rack = selectedRack();
        if (rack == PluginRuntime::masterIndex) return std::pair{automation::MixStage::master, 0};
        if (PluginRuntime::isReturn(rack)) return std::pair{automation::MixStage::returnTrack, rack - PluginRuntime::returnBase};
        if (PluginRuntime::isBus(rack)) return std::pair{automation::MixStage::bus, rack - PluginRuntime::busBase};
        if (PluginRuntime::isRackChannel(rack) && controller.document().channelRack.validChannel(rack - PluginRuntime::channelBase))
            return std::pair{automation::MixStage::channel, rack - PluginRuntime::channelBase};
        return std::nullopt;
    }
    // A mute or bypass lane is stepped: its values are exactly 0 or 1.
    bool steppedLane() const {
        if (const auto* plugin = selectedPlugin()) return automation::isBypass(plugin->target);
        return selectedMacro() < 0 && selectedFx() == nullptr && automation::stepped(selectedParameter());
    }
    float stepValue(float value) const { return steppedLane() ? (value >= 0.5f ? 1.0f : 0.0f) : value; }
    bool mixSelected() const { const int id = parameterBox.getSelectedId(); return (id >= mixBase && id <= mixBase + 2) && mixStrip().has_value(); }
    float parameterMinimum() const { return mixSelected() ? automation::mixMinimum(selectedParameter()) : automation::minimum(selectedParameter()); }
    float parameterMaximum() const { return mixSelected() ? automation::mixMaximum(mixStrip()->first, selectedParameter()) : automation::maximum(selectedParameter()); }
    float low() const { return normalized() ? 0.0f : parameterMinimum(); }
    float high() const { return normalized() ? 1.0f : parameterMaximum(); }
    // The chosen macro lane's rack, by track identity (0 when it cannot be resolved).
    std::uint64_t macroTrack() const {
        const auto lane = laneRef();
        return lane && lane->isMacro() ? automation_edit::macroTrack(controller.document(), *lane) : 0;
    }
    // Calls f with the chosen lane (a track lane, a plugin parameter lane or a macro lane) if it exists.
    template <class F> void withLane(const timeline::Timeline& t, F&& f) const {
        if (mixSelected()) {
            const auto ref = *laneRef();
            for (const auto& lane : t.mixLanes) if (automation_edit::isMixLane(controller.document(), lane, ref)) { f(lane); return; }
            return;
        }
        if (const int macro = selectedMacro(); macro >= 0) {
            const auto track = macroTrack();
            for (const auto& lane : t.macroLanes) if (track != 0 && lane.track == track && lane.macro == macro) { f(lane); return; }
            return;
        }
        if (const auto* plugin = selectedPlugin()) {
            for (const auto& lane : t.parameterLanes) if (lane.target == plugin->target) { f(lane); return; }
            return;
        }
        if (!trackChosen()) return;
        if (const auto* fx = selectedFx()) {
            for (const auto& lane : t.midiFxLanes)
                if (lane.track == selectedTrack() && lane.device == fx->device && lane.param == fx->param) { f(lane); return; }
            return;
        }
        for (const auto& lane : t.automationLanes) if (lane.track == selectedTrack() && lane.parameter == selectedParameter()) { f(lane); return; }
    }
    // Calls f with the chosen lane, adding it first if it does not exist yet.
    template <class F> void withEditable(timeline::Timeline& t, F&& f) {
        if (mixSelected()) {
            const auto strip = *mixStrip();
            const auto ref = *laneRef();
            for (auto& lane : t.mixLanes) if (automation_edit::isMixLane(controller.document(), lane, ref)) { f(lane); return; }
            const bool channel = strip.first == automation::MixStage::channel;
            t.mixLanes.push_back({strip.first, channel ? 0 : strip.second, selectedParameter(), true, {}});
            if (channel) t.mixLanes.back().channel = controller.document().trackId(TrackRole::rack, strip.second).value;
            f(t.mixLanes.back()); return;
        }
        if (const int macro = selectedMacro(); macro >= 0) {
            const auto track = macroTrack();
            if (track == 0) return;
            for (auto& lane : t.macroLanes) if (lane.track == track && lane.macro == macro) { f(lane); return; }
            t.macroLanes.push_back({track, macro, true, {}});
            f(t.macroLanes.back()); return;
        }
        if (const auto* plugin = selectedPlugin()) {
            for (auto& lane : t.parameterLanes) if (lane.target == plugin->target) { f(lane); return; }
            t.parameterLanes.push_back({plugin->target, true, {}});
            f(t.parameterLanes.back()); return;
        }
        if (!trackChosen()) return;   // nothing to draw where there is no plugin parameter
        if (const auto* fx = selectedFx()) {
            for (auto& lane : t.midiFxLanes)
                if (lane.track == selectedTrack() && lane.device == fx->device && lane.param == fx->param) { f(lane); return; }
            t.midiFxLanes.push_back({selectedTrack(), static_cast<std::uint16_t>(fx->device), fx->param, true, {}});
            f(t.midiFxLanes.back()); return;
        }
        for (auto& lane : t.automationLanes) if (lane.track == selectedTrack() && lane.parameter == selectedParameter()) { f(lane); return; }
        t.automationLanes.push_back({selectedTrack(), selectedParameter(), true, {}});
        f(t.automationLanes.back());
    }
    juce::Rectangle<float> plot() const {
        auto area = getLocalBounds().withTrimmedTop(34).reduced(0, 8);
        return (inlineCanvas ? area.withTrimmedLeft(TimelineCanvas::headerWidth) : area.reduced(12, 0)).toFloat();
    }
    float xFor(std::int64_t tick) const {
        if (inlineCanvas) return static_cast<float>(inlineCanvas->xForTick(static_cast<double>(tick)));
        const auto area = plot();
        return area.getX() + area.getWidth() * static_cast<float>(static_cast<double>(tick) / controller.timeline().length());
    }
    float yFor(float value) const { const auto a = plot(); return a.getBottom() - (value - low()) / (high() - low()) * a.getHeight(); }
    // Where the gesture puts its point: the dragged point (`origin`) leaves its tick, and the point lands under the
    // mouse, replacing any point already at that tick. The preview is worked out afresh from `base` each time, as
    // MoveAutomationPoint will do it, so a drag across another point does not take that point with it.
    // One sample of a pencil stroke: where the pointer is, as a tick (unsnapped; the grid is applied when it is written) and a value.
    void addStrokeSample(juce::Point<float> position) {
        const auto a = plot();
        if (a.getWidth() <= 0 || a.getHeight() <= 0 || stroke.size() >= 8192) return;
        const auto length = controller.timeline().length();
        const double x = std::clamp(static_cast<double>(position.x), static_cast<double>(a.getX()), static_cast<double>(a.getRight()));
        const double tick = inlineCanvas ? inlineCanvas->tickAtX(x) : (x - a.getX()) / a.getWidth() * static_cast<double>(length);
        float value = low() + (high() - low()) * std::clamp((a.getBottom() - position.y) / a.getHeight(), 0.0f, 1.0f);
        if (const auto* info = selectedFxInfo()) value = midifx::paramToNormalized(*info, midifx::paramFromNormalized(*info, value));
        automation::Point p;
        p.tick = std::clamp<std::int64_t>(static_cast<std::int64_t>(std::llround(tick)), 0, length); p.value = stepValue(value);
        stroke.push_back(p);
    }
    // Writes the stroke as points on the Song grid in one step. A load, undo or edit elsewhere during the stroke is not overwritten.
    void finishStroke() {
        juce::String why;
        const auto lane = laneRef();
        if (strokeBase && lane && controller.timeline() == *strokeBase && !stroke.empty()) {
            auto drawn = automation_tools::pencil(stroke, strokeStep(), low(), high());
            for (auto& p : drawn.points) p.value = stepValue(p.value);
            if (!drawn.points.empty())
                why = command::CommandEngine(controller).batch({command::WriteAutomationLane{*lane, drawn.from, drawn.to, std::make_shared<const std::vector<automation::Point>>(drawn.points)}}, "Draw automation").error;
        }
        stroke.clear(); strokeBase.reset(); refresh();
        tell(why);
    }
    // The grid a stroke lands on: the Song's snap when this lane sits under the Song view, otherwise a step.
    std::int64_t strokeStep() const {
        if (inlineCanvas) if (const auto s = inlineCanvas->gridTicks(); s > 0) return s;
        return timeline::ticksPerStep;
    }
    void updatePoint(juce::Point<float> position, bool bypassSnap) {
        const auto a = plot();
        if (!base || a.getWidth() <= 0 || a.getHeight() <= 0) return;
        const double fraction = std::clamp(static_cast<double>((position.x - a.getX()) / a.getWidth()), 0.0, 1.0);
        const auto length = base->length();
        const auto snapped = inlineCanvas
            ? inlineCanvas->snapTick(inlineCanvas->tickAtX(std::clamp(position.x, a.getX(), a.getRight())), bypassSnap)
            : static_cast<std::int64_t>(std::llround(fraction * length / timeline::ticksPerStep)) * timeline::ticksPerStep;
        const auto tick = std::clamp<std::int64_t>(snapped, 0, length);
        float value = low() + (high() - low()) * std::clamp((a.getBottom() - position.y) / a.getHeight(), 0.0f, 1.0f);
        // A MIDI effect number moves in whole steps: the point lands on the value the engine will play.
        if (const auto* info = selectedFxInfo()) value = midifx::paramToNormalized(*info, midifx::paramFromNormalized(*info, value));
        placed = {tick, stepValue(value), curveBox.getSelectedId() == 2 ? automation::Curve::hold
                             : curveBox.getSelectedId() == 3 ? automation::Curve::exponential
                             : curveBox.getSelectedId() == 4 ? automation::Curve::bezier : automation::Curve::linear};
        if (placed.curve == automation::Curve::bezier) {
            placed.handle1 = static_cast<float>(handle1.getValue() / 100.0);
            placed.handle2 = static_cast<float>(handle2.getValue() / 100.0);
        }
        auto next = *base;
        withEditable(next, [&](auto& lane) {
            if (origin) std::erase_if(lane.points, [&](const automation::Point& p) { return p.tick == origin->tick; });
            lane.put(placed);
        });
        preview = std::move(next);
    }
    void finish() {
        // A load, undo or edit elsewhere during the gesture must not be overwritten.
        juce::String why;
        const auto lane = laneRef();
        if (base && preview && lane && controller.timeline() == *base) {
            const auto change = origin ? command::Command{command::MoveAutomationPoint{*lane, origin->tick, placed.tick, placed.value, placed.curve, placed.handle1, placed.handle2}}
                                       : command::Command{command::AddAutomationPoint{*lane, placed.tick, placed.value, placed.curve, placed.handle1, placed.handle2}};
            why = command::CommandEngine(controller).batch({change}, "Edit automation point").error;
        }
        preview.reset(); base.reset(); origin.reset(); refresh();
        tell(why);
    }
    ProjectController& controller;
    TimelineCanvas* inlineCanvas{};
    TrackId trackOwner;
    juce::ComboBox trackBox, parameterBox, curveBox, modeBox;
    juce::Slider handle1, handle2;
    juce::Label handle1Label, handle2Label;
    juce::TextButton enableButton, toolsButton;
    juce::ToggleButton pencilButton;
    std::vector<automation::Point> stroke;   // the pencil stroke being drawn
    std::optional<timeline::Timeline> strokeBase;
    juce::Label hint;
    std::optional<timeline::Timeline> preview, base;
    std::optional<automation::Point> origin;   // the point a drag moves, or none when it adds one
    automation::Point placed;                  // where the gesture puts its point
    std::vector<PluginParameter> pluginChoices;
    std::vector<FxChoice> fxChoices;
    std::optional<automation::ParameterTarget> chosenPlugin;
    juce::String shownSignature;
};

// Recording passes remain separate from the active arrangement. Comping places
// an ordinary audio region, so live playback and WAV export share the result.
class RecordingTakesPanel final : public juce::Component, private juce::ListBoxModel {
public:
    explicit RecordingTakesPanel(ProjectController& owner) : controller(owner), list("Recording takes", this) {
        setName("Recording takes");
        addAndMakeVisible(list); addAndMakeVisible(whole); addAndMakeVisible(range); addAndMakeVisible(forget); addAndMakeVisible(hint);
        list.setRowHeight(26); list.setMultipleSelectionEnabled(false);
        whole.setButtonText("Use whole take"); whole.setName("Comp whole take");
        range.setButtonText("Use loop range"); range.setName("Comp loop range");
        range.setTooltip("Replace only the loop-marker range on this take's track; the rest of the comp stays.");
        forget.setButtonText("Forget take"); forget.setName("Forget recording take");
        forget.setTooltip("Remove this pass from the take list. Active comp and audio file stay; Undo restores the list entry.");
        forget.onClick = [this] {
            const auto result = tlui::forgetTake(controller, selectedId);
            refresh();
            if (!result.ok) hint.setText(result.error, juce::dontSendNotification);
            if (result.changed && onChanged) onChanged();
        };
        whole.onClick = [this] { apply(false); };
        range.onClick = [this] { apply(true); };
        hint.setColour(juce::Label::textColourId, ui::colours::textDim);
        hint.setFont(ui::font(12.0f));
        refresh();
    }
    ~RecordingTakesPanel() override { list.setModel(nullptr); }
    std::function<void()> onChanged;   // a take was comped or forgotten here
    void refresh() {
        const auto old = selectedId;
        ids.clear();
        for (const auto& take : controller.timeline().takes) ids.push_back(take.id);
        list.updateContent();
        auto found = std::find(ids.begin(), ids.end(), old);
        if (!ids.empty()) list.selectRow(found == ids.end() ? static_cast<int>(ids.size()) - 1 : static_cast<int>(found - ids.begin()));
        else { list.deselectAllRows(); selectedId = 0; }
        updateButtons(); list.repaint();
    }
    void resized() override {
        auto area = getLocalBounds().reduced(8);
        list.setBounds(area.removeFromLeft(std::max(160, area.getWidth() / 2)));
        area.removeFromLeft(12);
        auto buttons = area.removeFromTop(28);
        whole.setBounds(buttons.removeFromLeft(124)); buttons.removeFromLeft(6);
        range.setBounds(buttons.removeFromLeft(124));
        forget.setBounds(area.removeFromBottom(26).removeFromLeft(124));
        hint.setBounds(area.reduced(0, 4));
    }
    void paint(juce::Graphics& g) override { g.fillAll(ui::colours::raised); }
private:
    int getNumRows() override { return static_cast<int>(ids.size()); }
    const timeline::Region* selected() const {
        for (const auto& take : controller.timeline().takes) if (take.id == selectedId) return &take;
        return nullptr;
    }
    void paintListBoxItem(int row, juce::Graphics& g, int width, int height, bool selectedRow) override {
        if (row < 0 || row >= static_cast<int>(ids.size())) return;
        if (selectedRow) g.fillAll(ui::colours::accent.withAlpha(0.2f));
        const auto& takes = controller.timeline().takes;
        const auto found = std::find_if(takes.begin(), takes.end(), [&](const auto& take) { return take.id == ids[static_cast<std::size_t>(row)]; });
        if (found == takes.end() || !controller.document().isValidCell(found->row, found->source)) return;
        const auto& clip = controller.document().clip(found->row, found->source);
        g.setColour(ui::colours::text); g.setFont(ui::font(12.0f));
        g.drawText("Take " + juce::String(row + 1) + " | Track " + juce::String(found->row + 1)
            + " | " + clip.audioFileName, 8, 0, width - 16, height, juce::Justification::centredLeft, true);
    }
    void selectedRowsChanged(int row) override {
        selectedId = row >= 0 && row < static_cast<int>(ids.size()) ? ids[static_cast<std::size_t>(row)] : 0;
        updateButtons();
    }
    void updateButtons() {
        const auto* take = selected(); const auto& t = controller.timeline();
        const bool idle = take != nullptr && !controller.isBusy() && !controller.isRecording();
        forget.setEnabled(idle);
        const bool ready = idle && !take->reversed && !take->loopSource
            && controller.document().isValidCell(take->row, take->source)
            && controller.document().clip(take->row, take->source).isAudioClip();
        whole.setEnabled(ready);
        range.setEnabled(ready && t.loopStart >= take->start && t.loopEnd <= take->end());
        hint.setText(ids.empty() ? "Record a pass in Song view to keep a take here."
            : "Choose a pass. Use loop markers to comp a smaller range. Original passes are kept; Undo restores the previous comp.", juce::dontSendNotification);
    }
    void apply(bool loopRange) {
        const auto* take = selected(); if (take == nullptr) return;
        const auto id = take->id;
        const auto from = loopRange ? controller.timeline().loopStart : take->start;
        const auto to = loopRange ? controller.timeline().loopEnd : take->end();
        const auto result = tlui::compTake(controller, id, from, to);
        refresh();
        if (!result.ok) hint.setText(result.error, juce::dontSendNotification);
        if (result.changed && onChanged) onChanged();
    }
    ProjectController& controller;
    juce::ListBox list;
    juce::TextButton whole, range, forget;
    juce::Label hint;
    std::vector<std::uint32_t> ids;
    std::uint32_t selectedId{};
};

class TimelineView final : public juce::Component, private juce::ScrollBar::Listener {
public:
    static constexpr int toolbarHeight = 46, scrollBarSize = 12, helpHeight = 22;

    explicit TimelineView(ProjectController& projectController)
        : controller(projectController), canvas(projectController), clipBin(projectController), hBar(false), vBar(true), automationEditor(projectController), takesPanel(projectController) {
        namespace col = ui::colours;
        canvas.onAuditionNote = [this](int note, float velocity) { if (onAuditionNote) onAuditionNote(note, velocity); };
        canvas.onFreezeTrack=[this](int track){if(onFreezeTrack)onFreezeTrack(track);};
        canvas.onUnfreezeTrack=[this](int track){if(onUnfreezeTrack)onUnfreezeTrack(track);};
        canvas.onAddGrooveToPool = [this](const juce::String& name, const groove::Template& groove) {
            return onAddGrooveToPool ? onAddGrooveToPool(name, groove) : false;
        };
        canvas.onListGrooves = [this] { return onListGrooves ? onListGrooves() : std::vector<std::pair<juce::String, groove::Template>>{}; };
        setName("Arrangement");
        addAndMakeVisible(sectionsButton);
        sectionsButton.setButtonText("Sections...");
        sectionsButton.setName("Go to Song section");
        sectionsButton.setTooltip("Jump to, loop, or zoom to a Song section. On the Song canvas, use Ctrl+Shift+Left or Right to jump between section starts.");
        sectionsButton.onClick = [this] { showSectionsMenu(); };
        addAndMakeVisible(chordsButton);
        chordsButton.setButtonText("Chords...");
        chordsButton.setName("Go to Song chord");
        chordsButton.setTooltip("Jump to, loop, or zoom to a Song chord");
        chordsButton.onClick = [this] { showChordsMenu(); };
        addChildComponent(takesPanel);
        addAndMakeVisible(takesButton);
        takesButton.setButtonText("Takes"); takesButton.setName("Show recording takes");
        takesButton.setClickingTogglesState(true);
        takesButton.onClick = [this] { takesPanel.refresh(); takesPanel.setVisible(takesButton.getToggleState()); resized(); };
        addAndMakeVisible(followAutomationButton);
        followAutomationButton.setButtonText("Automation follows clips");
        followAutomationButton.setName("Automation follows clips");
        followAutomationButton.setClickingTogglesState(true);
        followAutomationButton.setTooltip("Carry track automation with Song clips, including Copy, Cut and Paste. Trimming removes points in the cut-off portion.");
        followAutomationButton.onClick = [this] { canvas.setAutomationFollowsClips(followAutomationButton.getToggleState()); };
        addChildComponent(automationEditor);
        addAndMakeVisible(automationButton);
        automationButton.setButtonText("Automation"); automationButton.setClickingTogglesState(true);
        automationButton.setName("Show automation lanes");
        automationButton.onClick = [this] {
            resized();
            if (automationButton.getToggleState() && automationEditor.trackRow() >= 0)
                canvas.scrollRowIntoView(automationEditor.trackRow());
        };
        automationEditor.onTargetChanged = [this] {
            resized();
            if (automationButton.getToggleState() && automationEditor.trackRow() >= 0)
                canvas.scrollRowIntoView(automationEditor.trackRow());
        };
        canvas.addChildComponent(inlineAutomationClip);
        inlineAutomationClip.setInterceptsMouseClicks(false, true);
        addAndMakeVisible(canvas); addAndMakeVisible(hBar); addAndMakeVisible(vBar); addAndMakeVisible(clipBin);
        addAndMakeVisible(clipsButton);
        clipsButton.setButtonText("Clips"); clipsButton.setName("Show clip list"); clipsButton.setClickingTogglesState(true);
        clipsButton.setToggleState(true, juce::dontSendNotification);
        clipsButton.setTooltip("Show or hide the list of patterns and clips. Drag a row onto a lane to place it.");
        clipsButton.onClick = [this] { clipBin.setVisible(clipsButton.getToggleState()); resized(); };
        clipBin.onPlace = [this](const clipbin::Item& item) { canvas.placeItemAtCursor(item); };
        hBar.addListener(this); vBar.addListener(this);
        hBar.setAutoHide(false); vBar.setAutoHide(true);
        for (auto* label : {&snapLabel, &lengthLabel}) {
            addAndMakeVisible(label);
            label->setFont(ui::font(10.5f, true)); label->setColour(juce::Label::textColourId, col::textFaint);
        }
        snapLabel.setText("SNAP", juce::dontSendNotification); lengthLabel.setText("SONG BARS", juce::dontSendNotification);
        addAndMakeVisible(snapBox); snapBox.setName("Snap"); snapBox.setTooltip("Round dragged clips, edges and the play position to this grid. Alt bypasses snap; Alt-drag on an audio body slips its source.");
        for (std::size_t i = 0; i < tlui::allSnaps.size(); ++i) snapBox.addItem(tlui::snapName(tlui::allSnaps[i]), static_cast<int>(i) + 1);
        snapBox.setSelectedId(1, juce::dontSendNotification);
        snapBox.onChange = [this] { canvas.setSnap(tlui::allSnaps[static_cast<std::size_t>(snapBox.getSelectedId() - 1)]); };
        for (auto* b : {&zoomOutButton, &zoomInButton, &fitButton, &heightButton, &loopButton, &markerButton, &placeButton, &exportButton}) addAndMakeVisible(b);
        followButton.setButtonText("Follow"); followButton.setName("Follow playhead"); followButton.setToggleState(true, juce::dontSendNotification);
        followButton.setClickingTogglesState(true); followButton.setTooltip("Scroll with the playhead while it plays");
        followButton.onClick = [this] { canvas.setFollow(followButton.getToggleState()); };
        addAndMakeVisible(followButton);
        zoomOutButton.setButtonText("-"); zoomOutButton.setName("Zoom out"); zoomOutButton.setTooltip("Zoom out (Ctrl+wheel, or the - key)");
        zoomOutButton.onClick = [this] { canvas.zoomBy(0.8); };
        zoomInButton.setButtonText("+"); zoomInButton.setName("Zoom in"); zoomInButton.setTooltip("Zoom in (Ctrl+wheel, or the + key)");
        zoomInButton.onClick = [this] { canvas.zoomBy(1.25); };
        fitButton.setButtonText("Fit"); fitButton.setName("Fit song"); fitButton.setTooltip("Zoom to show the whole song (Ctrl+0)");
        fitButton.onClick = [this] { canvas.zoomToFit(); };
        heightButton.setButtonText("Height"); heightButton.setName("Track height");
        heightButton.setTooltip("Make every track row Small, Normal or Large (click to cycle; Ctrl+Shift+wheel for any size)");
        heightButton.onClick = [this] { canvas.cycleRowHeight(); };
        loopButton.setButtonText("Loop"); loopButton.setName("Loop"); loopButton.setClickingTogglesState(false);
        loopButton.setTooltip("Repeat the loop range while playing (L). Drag in the strip above the bars to set the range.");
        loopButton.onClick = [this] { canvas.toggleLoop(); };
        markerButton.setButtonText("+ Marker"); markerButton.setName("Add marker"); markerButton.setTooltip("Drop a marker at the play position (K)");
        markerButton.onClick = [this] { canvas.addMarkerAtCursor(); };
        placeButton.setButtonText("Place..."); placeButton.setName("Place clip"); placeButton.setTooltip("Put a clip or pattern at the play position, on the selected row");
        placeButton.onClick = [this] { canvas.showPlaceMenu(canvas.focusRow(), canvas.cursorTick()); };
        exportButton.setButtonText("Export audio"); exportButton.setName("Export WAV"); exportButton.setTooltip("Render the song, or just the loop range, to a WAV, FLAC or AIFF file");
        exportButton.onClick = [this] { if (exporting) { if (onExport) onExport(0, -1); } else showExportMenu(); };
        addAndMakeVisible(lengthSlider);
        lengthSlider.setName("Song length"); lengthSlider.setSliderStyle(juce::Slider::IncDecButtons);
        lengthSlider.setRange(1, timeline::maxBars, 1); lengthSlider.setTextBoxStyle(juce::Slider::TextBoxLeft, false, 52, 24);
        lengthSlider.setTooltip("How many bars the song lasts. It cannot be shorter than the last clip.");
        lengthSlider.onValueChange = [this] {
            if (updating) return;
            const int bars = static_cast<int>(lengthSlider.getValue());
            canvas.setSongLength(bars);
            refresh();
        };
        addAndMakeVisible(readout); addAndMakeVisible(help);
        readout.setFont(ui::monoFont(11.5f)); readout.setColour(juce::Label::textColourId, col::textDim);
        readout.setJustificationType(juce::Justification::centredRight);
        help.setFont(ui::font(12.0f)); help.setColour(juce::Label::textColourId, col::textFaint);
        help.setJustificationType(juce::Justification::centredLeft);
        defaultHelp = "Double-click a lane to place a clip. Drag to move, Alt-drag audio to slip its source, drag an edge to resize (Shift-drag the right edge of audio to stretch it) or a top corner to fade. S splits, M mutes, L loops, K adds a marker, Ctrl+wheel zooms.";
        help.setText(defaultHelp, juce::dontSendNotification);
        canvas.onViewChanged = [this] { layoutScroll(); };
        canvas.onShowVideo = [this] { if (onShowVideo) onShowVideo(); };
        canvas.onExportVideo = [this] { if (onExportVideo) onExportVideo(); };
        canvas.onStateChanged = [this] { updateControls(); };
        canvas.onMessage = [this](const juce::String& text) { setStatus(text); };
        canvas.onTakesChanged = [this] { takesPanel.refresh(); };
        takesPanel.onChanged = [this] { canvas.refresh(); };
        addChildComponent(tempoLaneView);
        tempoLaneView.labelWidth = TimelineCanvas::headerWidth;
        tempoLaneView.xForTick = [this](std::int64_t tick) { return canvas.xForTick(static_cast<double>(tick)); };
        tempoLaneView.tickAtX = [this](double x) { return canvas.tickAtX(x); };
        tempoLaneView.snapTick = [this](double tick, bool bypass) { return canvas.snapTick(tick, bypass); };
        tempoLaneView.gridTicks = [this] { return canvas.gridTicks(); };
        tempoLaneView.apply = [this](const std::vector<command::Command>& edits, const juce::String& label) { canvas.clipCommands(edits, label); };
        addAndMakeVisible(tempoButton);
        tempoButton.setButtonText("Tempo"); tempoButton.setName("Show tempo lane"); tempoButton.setClickingTogglesState(true);
        tempoButton.setTooltip("Show the tempo lane: click to add a change, drag to move it, right-click to remove it, Shift-drag to draw.");
        tempoButton.onClick = [this] { tempoLaneView.setVisible(tempoButton.getToggleState()); resized(); };
        refresh();
    }
    ~TimelineView() override { hBar.removeListener(this); vBar.removeListener(this); }

    TimelineCanvas& timelineCanvas() noexcept { return canvas; }
    std::function<void(int note, float velocity)> onAuditionNote;   // REQ-43
    ClipBin& clipList() noexcept { return clipBin; }
    bool clipListShown() const noexcept { return clipBin.isVisible(); }
    std::function<void(int)> onFreezeTrack, onUnfreezeTrack;
    std::function<void(std::int64_t from, std::int64_t to)> onExportStems;
    std::function<void()> onShowVideo, onExportVideo;   // PARITY-43
    std::function<void(std::int64_t from, std::int64_t to)> onExportMidi;
    std::function<void(std::int64_t from, std::int64_t to)> onExport;   // to == -1: through the end of the song; while exporting, the button asks to cancel with (0, -1)
    // PARITY-29: Session/Song audio extract lands in the piano-roll Groove Pool.
    std::function<bool(const juce::String&, const groove::Template&)> onAddGrooveToPool;
    std::function<std::vector<std::pair<juce::String, groove::Template>>()> onListGrooves;   // PARITY-29: the Groove Pool
    std::function<void()> onTitleChanged;                                // the subtitle (length, clips, loop) changed
    std::function<void(juce::PopupMenu, std::function<void(int)>)> menuLauncher;   // lets the tests answer for the user

    void setStatus(const juce::String& text) { help.setText(text.isEmpty() ? defaultHelp : text, juce::dontSendNotification); help.setTooltip(text); }
    void setPlayhead(std::int64_t tick) { canvas.setPlayhead(tick); }
    // While a render is running the Export button becomes a cancel button.
    void setExporting(bool on) {
        exporting = on;
        exportButton.setButtonText(on ? "Cancel export" : "Export audio");
        exportButton.setTooltip(on ? "Stop rendering" : "Render the song, or just the loop range, to a WAV file");
    }

    juce::String subtitle() const {
        const auto& t = controller.timeline();
        const auto dot = juce::String(juce::CharPointer_UTF8("  \xc2\xb7  "));
        return juce::String(t.lengthBars) + " bars" + dot + juce::String(static_cast<int>(t.regions.size())) + " clips" + dot
             + (t.loopEnabled ? "loop on" : "loop off");
    }

    TrackAutomationEditor& trackAutomation() noexcept { return automationEditor; }
    // PARITY-33: the tempo lane under the Song.
    TempoLaneView& tempoLane() noexcept { return tempoLaneView; }
    bool tempoLaneShown() const noexcept { return tempoLaneView.isVisible(); }
    void setTempoLaneShown(bool shown) { tempoButton.setToggleState(shown, juce::dontSendNotification); tempoLaneView.setVisible(shown); resized(); }
    // Re-read the document (after undo, open, new project, or an edit made elsewhere).
    void refresh() {
        const auto& t = controller.timeline();
        updating = true;
        lengthSlider.setValue(t.lengthBars, juce::dontSendNotification);
        updating = false;
        canvas.refresh();
        clipBin.refresh();
        automationEditor.refresh();
        takesPanel.refresh();
        tempoLaneView.repaint();
        updateControls();
        if (automationButton.getToggleState()) resized();
        else layoutScroll();
    }
    // The clip list reads the project, which may have changed while another view was showing.
    void visibilityChanged() override { if (isVisible()) clipBin.refresh(); }

    void paint(juce::Graphics& g) override { g.fillAll(ui::colours::surface); }
    void resized() override {
        const bool automationOpen = automationButton.getToggleState();
        const int track = automationOpen ? automationEditor.trackRow() : -1;
        canvas.setInlineAutomationTrack(track);
        juce::Component* parent = track >= 0 ? &inlineAutomationClip : this;
        if (automationEditor.getParentComponent() != parent) parent->addChildComponent(automationEditor);
        automationEditor.setInlineCanvas(track >= 0 ? &canvas : nullptr);
        automationEditor.setVisible(automationOpen);
        inlineAutomationClip.setVisible(track >= 0);

        auto r = getLocalBounds();
        auto bar = r.removeFromTop(toolbarHeight).reduced(14, 6);
        auto column = [&](juce::Label& label, int width) {
            auto c = bar.removeFromLeft(width);
            label.setBounds(c.removeFromTop(14));
            return c;
        };
        // UISCALE-09: in a narrow view the fixed-width controls used the whole row, leaving the position read-out no
        // width and cutting the Export button short. There the snap and length controls and the gaps narrow, and the
        // read-out moves to the free line above the buttons, level with the two captions.
        const bool compact = getWidth() < ui::breakpoint::songToolbarCompactWidth;
        const int gap = compact ? 6 : 8;
        snapBox.setBounds(column(snapLabel, compact ? 132 : 168)); bar.removeFromLeft(compact ? 8 : 12);
        const int buttonsLeft = bar.getX();
        auto zoom = bar.removeFromLeft(142).withTrimmedTop(14);
        zoomOutButton.setBounds(zoom.removeFromLeft(34)); zoom.removeFromLeft(4);
        zoomInButton.setBounds(zoom.removeFromLeft(34)); zoom.removeFromLeft(4);
        fitButton.setBounds(zoom.removeFromLeft(54)); bar.removeFromLeft(4);
        heightButton.setBounds(bar.removeFromLeft(62).withTrimmedTop(14)); bar.removeFromLeft(gap);
        followButton.setBounds(bar.removeFromLeft(74).withTrimmedTop(14)); bar.removeFromLeft(gap);
        loopButton.setBounds(bar.removeFromLeft(64).withTrimmedTop(14)); bar.removeFromLeft(gap);
        markerButton.setBounds(bar.removeFromLeft(92).withTrimmedTop(14)); bar.removeFromLeft(gap);
        placeButton.setBounds(bar.removeFromLeft(88).withTrimmedTop(14));
        const int buttonsRight = bar.getX();
        bar.removeFromLeft(compact ? 8 : 14);
        lengthSlider.setBounds(column(lengthLabel, compact ? 96 : 120));
        exportButton.setBounds(bar.removeFromRight(110).withTrimmedTop(14)); bar.removeFromRight(10);
        if (compact) readout.setBounds(buttonsLeft, bar.getY(), buttonsRight - buttonsLeft, 14);
        else readout.setBounds(bar.withTrimmedTop(14));
        auto helpRow = r.removeFromBottom(helpHeight).reduced(14, 0);
        automationButton.setBounds(helpRow.removeFromLeft(110)); helpRow.removeFromLeft(8);
        followAutomationButton.setBounds(helpRow.removeFromLeft(152)); helpRow.removeFromLeft(8);
        takesButton.setBounds(helpRow.removeFromLeft(68)); helpRow.removeFromLeft(8);
        tempoButton.setBounds(helpRow.removeFromLeft(68)); helpRow.removeFromLeft(8);
        clipsButton.setBounds(helpRow.removeFromRight(70)); helpRow.removeFromRight(8);
        sectionsButton.setBounds(helpRow.removeFromRight(88)); helpRow.removeFromRight(8);
        chordsButton.setBounds(helpRow.removeFromRight(82)); helpRow.removeFromRight(8);
        help.setBounds(helpRow);
        if (takesPanel.isVisible()) takesPanel.setBounds(r.removeFromBottom(std::min(150, std::max(100, r.getHeight() / 3))));
        if (automationOpen && track < 0) automationEditor.setBounds(r.removeFromBottom(std::min(180, std::max(80, r.getHeight() / 3))));
        if (clipBin.isVisible()) clipBin.setBounds(r.removeFromRight(ClipBin::width));
        if (tempoLaneView.isVisible()) {   // as wide as the canvas, so a tick is at the same x in both
            auto lane = r.removeFromBottom(std::min(TempoLaneView::laneHeight, r.getHeight() / 3));
            tempoLaneView.setBounds(lane.withTrimmedRight(scrollBarSize));
        }
        auto bottom = r.removeFromBottom(scrollBarSize);
        hBar.setBounds(bottom.withTrimmedLeft(TimelineCanvas::headerWidth).withTrimmedRight(scrollBarSize));
        vBar.setBounds(r.removeFromRight(scrollBarSize).withTrimmedTop(TimelineCanvas::topHeight));
        canvas.setBounds(r);
        layoutScroll();
    }

private:
    void showSectionsMenu() {
        const auto& document = controller.document();
        const auto& song = document.timeline;
        if (song.sections.empty()) return;
        const auto meter = song.meterMap();
        constexpr int loopBase = static_cast<int>(timeline::maxSections);
        constexpr int zoomBase = 2 * loopBase;
        juce::PopupMenu menu, loops, zooms;
        for (std::size_t i = 0; i < song.sections.size(); ++i) {
            const auto& section = song.sections[i];
            const int bar = meter.barAt(static_cast<double>(section.start)).index + 1;
            const auto label = juce::String::fromUTF8(section.name.c_str()) + " (bar " + juce::String(bar) + ")";
            const auto id = static_cast<int>(i) + 1;
            loops.addItem(loopBase + id, label, true,
                          song.loopEnabled && song.loopStart == section.start && song.loopEnd == section.end);
            zooms.addItem(zoomBase + id, label);
            menu.addItem(id, label,
                         true, section.start <= canvas.cursorTick() && canvas.cursorTick() < section.end);
        }
        menu.addSubMenu("Loop section", loops);
        menu.addSubMenu("Zoom to section", zooms);
        juce::Component::SafePointer<TimelineView> safe(this);
        std::function<void(int)> done = [safe, scope = document.identityScope, sections = song.sections](int id) {
            const bool zoom = id > zoomBase;
            const bool loop = !zoom && id > loopBase;
            const int item = id - (zoom ? zoomBase : loop ? loopBase : 0);
            if (safe == nullptr || item <= 0 || static_cast<std::size_t>(item) > sections.size()) return;
            const auto& current = safe->controller.document();
            if (current.identityScope != scope) return;
            const auto& expected = sections[static_cast<std::size_t>(item - 1)];
            const auto* section = current.timeline.findSection(expected.id);
            if (section == nullptr || *section != expected) return;
            if (zoom) safe->canvas.zoomToRange(section->start, section->end);
            else if (loop) safe->canvas.loopSection(*section, scope);
            else safe->canvas.seekAndReveal(section->start);
        };
        if (menuLauncher) { menuLauncher(std::move(menu), std::move(done)); return; }
        menu.showMenuAsync(juce::PopupMenu::Options().withTargetComponent(&sectionsButton), std::move(done));
    }

    void showChordsMenu() {
        const auto& document = controller.document();
        const auto& song = document.timeline;
        if (song.chords.empty()) return;
        const auto meter = song.meterMap();
        constexpr int loopBase = static_cast<int>(timeline::maxChords);
        constexpr int zoomBase = 2 * loopBase;
        juce::PopupMenu menu, loops, zooms;
        const auto cursor = canvas.cursorTick();
        for (std::size_t i = 0; i < song.chords.size(); ++i) {
            const auto& chord = song.chords[i];
            const int bar = meter.barAt(static_cast<double>(chord.start)).index + 1;
            const auto label = juce::String(timeline::chordText(chord)) + " (bar " + juce::String(bar) + ")";
            const int id = static_cast<int>(i) + 1;
            menu.addItem(id, label, true, chord.start <= cursor && cursor < chord.end);
            loops.addItem(loopBase + id, label, true,
                          song.loopEnabled && song.loopStart == chord.start && song.loopEnd == chord.end);
            zooms.addItem(zoomBase + id, label);
        }
        menu.addSubMenu("Loop chord", loops);
        menu.addSubMenu("Zoom to chord", zooms);
        juce::Component::SafePointer<TimelineView> safe(this);
        std::function<void(int)> done = [safe, scope = document.identityScope, chords = song.chords](int id) {
            const bool zoom = id > zoomBase;
            const bool loop = !zoom && id > loopBase;
            const int item = id - (zoom ? zoomBase : loop ? loopBase : 0);
            if (safe == nullptr || item <= 0 || static_cast<std::size_t>(item) > chords.size()) return;
            const auto& current = safe->controller.document();
            if (current.identityScope != scope) return;
            const auto& expected = chords[static_cast<std::size_t>(item - 1)];
            const auto* chord = current.timeline.findChord(expected.id);
            if (chord == nullptr || *chord != expected) return;
            if (zoom) safe->canvas.zoomToRange(chord->start, chord->end);
            else if (loop) safe->canvas.loopChord(*chord, scope);
            else safe->canvas.seekAndReveal(chord->start);
        };
        if (menuLauncher) { menuLauncher(std::move(menu), std::move(done)); return; }
        menu.showMenuAsync(juce::PopupMenu::Options().withTargetComponent(&chordsButton), std::move(done));
    }

    enum ExportId { exportSong = 1, exportLoop, exportStems, exportLoopStems, exportSectionBase,
                    exportSectionStemsBase = exportSectionBase + static_cast<int>(timeline::maxSections),
                    exportMidiSong = 500, exportMidiLoop = 501 };
    void showExportMenu() {
        const auto& document = controller.document();
        const auto& t = document.timeline;
        const auto hasClips = [](const timeline::Timeline& song, const timeline::Section& section) {
            return std::any_of(song.regions.begin(), song.regions.end(), [&](const auto& clip) {
                return clip.start < section.end && clip.end() > section.start;
            });
        };
        juce::PopupMenu menu;
        menu.addItem(exportSong, "Whole song (" + juce::String(t.lengthBars) + " bars)", t.hasRegions());
        menu.addItem(exportLoop, "Loop range (bars " + juce::String(t.meterMap().barAt(static_cast<double>(t.loopStart)).index + 1) + " to "
                     + juce::String(t.meterMap().barsCovering(t.loopEnd)) + ")", t.hasRegions());
        juce::PopupMenu sectionStems;
        if (!t.sections.empty()) {
            juce::PopupMenu sections;
            const auto meter = t.meterMap();
            for (std::size_t i = 0; i < t.sections.size(); ++i) {
                const auto& section = t.sections[i];
                const auto bar = meter.barAt(static_cast<double>(section.start)).index + 1;
                const auto label = juce::String::fromUTF8(section.name.c_str()) + " (bar " + juce::String(bar) + ")";
                const auto enabled = hasClips(t, section);
                sections.addItem(exportSectionBase + static_cast<int>(i), label, enabled);
                sectionStems.addItem(exportSectionStemsBase + static_cast<int>(i), label, enabled);
            }
            menu.addSubMenu("Song section", sections);
        }
        menu.addSeparator();
        menu.addItem(exportStems, "Track and return stems - whole song", t.hasRegions());
        menu.addItem(exportLoopStems, "Track and return stems - loop range", t.hasRegions());
        if (!t.sections.empty()) menu.addSubMenu("Track and return stems - Song section", sectionStems);
        if (onExportMidi) {
            menu.addSeparator();
            menu.addItem(exportMidiSong, "Standard MIDI (.mid) - whole song", t.hasRegions());
            menu.addItem(exportMidiLoop, "Standard MIDI (.mid) - loop range", t.hasRegions());
        }
        juce::Component::SafePointer<TimelineView> safe(this);
        std::function<void(int)> done = [safe, scope = document.identityScope, sections = t.sections, hasClips](int id) {
            if (safe == nullptr || id == 0) return;
            const auto& current = safe->controller.document();
            const auto& tl = current.timeline;
            if (id == exportMidiSong || id == exportMidiLoop) {
                if (safe->onExportMidi) safe->onExportMidi(id == exportMidiSong ? 0 : tl.loopStart, id == exportMidiSong ? -1 : tl.loopEnd);
                return;
            }
            if (id >= exportSectionBase) {
                const bool stems = id >= exportSectionStemsBase;
                const auto index = static_cast<std::size_t>(id - (stems ? exportSectionStemsBase : exportSectionBase));
                const auto& callback = stems ? safe->onExportStems : safe->onExport;
                if (current.identityScope != scope || index >= sections.size() || !callback) return;
                const auto& expected = sections[index];
                const auto* section = tl.findSection(expected.id);
                if (section != nullptr && *section == expected && hasClips(tl, *section))
                    callback(section->start, section->end);
                return;
            }
            if (id == exportStems || id == exportLoopStems) {
                if (safe->onExportStems) safe->onExportStems(id == exportStems ? 0 : tl.loopStart, id == exportStems ? -1 : tl.loopEnd);
            } else if (safe->onExport) {
                if (id == exportSong) safe->onExport(0, -1); else if (id == exportLoop) safe->onExport(tl.loopStart, tl.loopEnd);
            }
        };
        if (menuLauncher) { menuLauncher(std::move(menu), std::move(done)); return; }
        menu.showMenuAsync(juce::PopupMenu::Options().withTargetComponent(&exportButton), std::move(done));
    }
    void updateControls() {
        const auto& t = controller.timeline();
        sectionsButton.setEnabled(!t.sections.empty());
        chordsButton.setEnabled(!t.chords.empty());
        loopButton.setToggleState(t.loopEnabled, juce::dontSendNotification);
        loopButton.setColour(juce::TextButton::buttonColourId, t.loopEnabled ? ui::colours::accent.withAlpha(0.35f) : ui::colours::control);
        const auto tick = canvas.cursorTick();
        const double seconds = controller.songTempo().secondsBetween(0.0, static_cast<double>(tick));
        const int minutes = static_cast<int>(seconds / 60.0);
        const auto bar = t.meterMap().barAt(static_cast<double>(tick));
        juce::String text = "Bar " + juce::String(bar.index + 1) + "." + juce::String((tick - bar.start) / bar.meter.beatTicks() + 1)
            + "  " + TimelineCanvas::meterText(bar.meter) + "  " + juce::String(minutes) + ":" + juce::String(seconds - minutes * 60.0, 2).paddedLeft('0', 5);
        const auto count = canvas.selection().size();
        if (count > 0) text += "   " + juce::String(static_cast<int>(count)) + (count == 1 ? " clip selected" : " clips selected");
        readout.setText(text, juce::dontSendNotification);
        lengthSlider.setValue(t.lengthBars, juce::dontSendNotification);
        repaint();
        if (onTitleChanged) onTitleChanged();
    }
    void layoutScroll() {
        if (canvas.getWidth() <= 0) return;
        tempoLaneView.repaint();
        const double total = static_cast<double>(canvas.contentTicks()), visible = canvas.visibleTicks();
        hBar.setRangeLimits(0.0, std::max(total, visible));
        hBar.setCurrentRange(canvas.scrollTicks(), visible);
        hBar.setSingleStepSize(visible * 0.1);
        vBar.setRangeLimits(0.0, static_cast<double>(std::max(canvas.contentHeight(), canvas.laneAreaHeight())));
        vBar.setCurrentRange(canvas.scrollY(), canvas.laneAreaHeight());
        if (inlineAutomationClip.isVisible()) {
            inlineAutomationClip.setBounds(canvas.getLocalBounds().withTrimmedTop(TimelineCanvas::topHeight));
            automationEditor.setBounds(canvas.inlineAutomationBounds().translated(0, -TimelineCanvas::topHeight));
            automationEditor.repaint();
        }
    }
    void scrollBarMoved(juce::ScrollBar* bar, double start) override {
        if (bar == &vBar) canvas.setScrollY(static_cast<int>(start));
        else canvas.setScrollTicks(start);
    }

    ProjectController& controller;
    TimelineCanvas canvas;
    ClipBin clipBin;
    juce::ScrollBar hBar, vBar;
    juce::Component inlineAutomationClip;
    TrackAutomationEditor automationEditor;
    RecordingTakesPanel takesPanel;
    TempoLaneView tempoLaneView{controller};
    juce::TextButton tempoButton;
    juce::TextButton automationButton, followAutomationButton, clipsButton, takesButton, sectionsButton, chordsButton;
    juce::Label snapLabel, lengthLabel, readout, help;
    juce::ComboBox snapBox;
    juce::TextButton zoomOutButton, zoomInButton, fitButton, heightButton, loopButton, markerButton, placeButton, exportButton;
    juce::ToggleButton followButton;
    juce::Slider lengthSlider;
    juce::String defaultHelp;
    bool updating{}, exporting{};
};

} // namespace alien
