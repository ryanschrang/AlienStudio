// Multi-clip editing (PROD-05): several Session clips merged into one piano-roll pattern and each edit split
// back into the clips its notes came from, which clips take part, and the editor's switch and colours.
#include "CommandEngine.h"
#include "PianoRollEditor.h"
#include "PianoRollGhostSources.h"
#include "PianoRollMultiClip.h"
#include <cstdlib>
#include <iostream>
#include <limits>
#include <vector>

using namespace alien;

static void require(bool ok, const char* message) {
    if (!ok) { std::cerr << "FAILED: " << message << '\n'; std::exit(1); }
}

static std::shared_ptr<const PianoRollPattern> notes(int loopSteps, std::initializer_list<std::pair<int, double>> pitchStarts) {
    auto p = std::make_shared<PianoRollPattern>();
    p->loopSteps = loopSteps;
    for (const auto& [pitch, start] : pitchStarts) p->add(pitch, start, 2);
    return p;
}
static bool same(const PianoRollPattern& a, const PianoRollPattern& b) {
    if (a.notes.size() != b.notes.size() || a.loopSteps != b.loopSteps) return false;
    for (std::size_t i = 0; i < a.notes.size(); ++i) {
        const auto& x = a.notes[i]; const auto* y = b.find(x.id);
        if (y == nullptr || y->pitch != x.pitch || y->startStep != x.startStep || y->lengthSteps != x.lengthSteps
            || y->velocity != x.velocity || y->probability != x.probability) return false;
    }
    return true;
}
static std::uint32_t idOf(const PianoRollPattern& p, int pitch) {
    for (std::size_t i = 0; i < p.notes.size(); ++i) if (p.notes[i].pitch == pitch) return p.notes[i].id;
    return 0;
}

static void wrappedOriginalIds() {
    auto primary=std::make_shared<PianoRollPattern>(*notes(16,{{40,0},{42,2},{44,4}}));
    primary->notes[0].id=std::numeric_limits<std::uint32_t>::max();
    primary->notes[1].id=1; primary->notes[2].id=2;
    const auto secondary=notes(16,{{60,0}});
    require(primary->valid(),"maximum and low note IDs are valid together");
    MultiClipEdit edit;
    require(edit.begin({{0,0,primary},{1,0,secondary}}),"merge clips with wrapping original IDs");
    auto edited=edit.combined();
    const auto first=edited.add(48,6,1), second=edited.add(50,8,1);
    std::vector<std::shared_ptr<const PianoRollPattern>> parts{secondary};
    require(first && second && edit.split(edited,parts),"new multi-clip notes allocate valid IDs after uint32 wrap");
    require(parts.size()==2 && parts[0]->valid() && parts[1]->valid()
        && parts[0]->find(std::numeric_limits<std::uint32_t>::max())->pitch==40
        && parts[0]->find(1)->pitch==42 && parts[0]->find(2)->pitch==44 && same(*parts[1],*secondary),
        "wrap preserves all original note identities and the other clip");
    const auto firstId=idOf(*parts[0],48), secondId=idOf(*parts[0],50);
    require(firstId!=0 && secondId!=0 && firstId!=secondId && firstId!=1 && firstId!=2 && secondId!=1 && secondId!=2,
        "wrapped allocation skips zero, live low IDs and other new notes");
    require(edited.setVelocity(first,.4f) && edit.split(edited,parts)
        && idOf(*parts[0],48)==firstId && idOf(*parts[0],50)==secondId
        && edit.ownerOf(first)==0 && edit.ownerOf(second)==0,"later edits retain wrapped IDs and primary ownership");
    const auto kept=parts;
    auto invalid=edited; invalid.notes[0].id=0;
    require(!edit.split(invalid,parts) && parts==kept,"refused split preserves every caller output pointer");
    require(edit.split(edited,parts) && idOf(*parts[0],48)==firstId,"refusal preserves the ownership mapping");
}

static void mergeAndSplit() {
    const auto bass = notes(16, {{40, 0}, {43, 8}});
    const auto chords = notes(16, {{60, 0}, {64, 0}, {67, 0}});
    const auto lead = notes(16, {{72, 4}});
    MultiClipEdit edit;
    require(edit.begin({{0, 0, bass}, {1, 0, chords}, {2, 0, lead}}) && edit.active(), "three clips of one length merge");
    const auto& merged = edit.combined();
    require(merged.notes.size() == 6 && merged.loopSteps == 16 && merged.valid(), "every note is in the merged pattern");
    require(edit.ownerOf(idOf(merged, 40)) == 0 && edit.ownerOf(idOf(merged, 64)) == 1 && edit.ownerOf(idOf(merged, 72)) == 2,
            "each note knows its clip");

    std::vector<std::shared_ptr<const PianoRollPattern>> parts;
    require(edit.split(merged, parts) && parts.size() == 3, "splitting gives one pattern per clip");
    require(same(*parts[0], *bass) && same(*parts[1], *chords) && same(*parts[2], *lead), "unedited, each clip is exactly as it was, ids and all");

    // Move a chord note, delete the lead note, add a note: only the clips concerned change.
    auto edited = merged;
    require(edited.move(idOf(edited, 64), 65, 2), "move a note of the second clip");
    require(edited.erase(idOf(edited, 72)), "delete the third clip's note");
    const auto added = edited.add(48, 12, 2);
    require(added != 0, "add a note");
    require(edit.split(edited, parts), "split the edit");
    require(same(*parts[0], *bass) == false && parts[0]->notes.size() == 3 && same(*parts[2], *notes(16, {})) , "the new note joins the opened clip; the third clip is empty");
    const auto* moved = parts[1]->find(chords->find(idOf(*chords, 64))->id);
    require(moved != nullptr && moved->pitch == 65 && moved->startStep == 2 && parts[1]->notes.size() == 3, "the moved note keeps its id in its own clip");
    const auto newId = idOf(*parts[0], 48);
    require(newId != 0 && bass->find(newId) == nullptr, "the new note has an id of its own in the opened clip");
    // A later edit of the new note keeps that id.
    require(edited.setVelocity(added, 0.4f) && edit.split(edited, parts) && idOf(*parts[0], 48) == newId
            && parts[0]->find(newId)->velocity == 0.4f, "and keeps it through later edits");
    require(edit.ownerOf(added) == 0, "a note the editor added belongs to the opened clip");

    // Refusals.
    auto other = edited; other.setLoopSteps(32);
    require(!edit.split(other, parts), "a pattern of another length is not split");
    MultiClipEdit refused;
    require(!refused.begin({{0, 0, bass}}) && !refused.active(), "one clip is not a multi-clip edit");
    require(!refused.begin({{0, 0, bass}, {1, 0, notes(32, {{60, 0}})}}), "clips of another length are not merged");
    auto full = std::make_shared<PianoRollPattern>(); full->loopSteps = 16;
    for (int i = 0; i < static_cast<int>(PianoRollPattern::maxNotes); ++i) full->add(i % 128, (i / 128) * 2.0, 1);
    require(full->notes.size() == PianoRollPattern::maxNotes && !refused.begin({{0, 0, full}, {1, 0, bass}}), "more notes than one pattern holds is refused");
    edit.end();
    require(!edit.active() && edit.combined().notes.size() == 0, "ending leaves nothing behind");
    std::puts("PASS: merging clips and splitting edits back");
}

// The editor changes only notes, so each clip keeps its own controller lanes, clip envelopes and live groove when
// the split notes are written back with SetClipNotes.
static void keepsWhatTheEditorDoesNotChange() {
    const auto dressed = [](int pitch, int controller) {
        auto p = std::make_shared<PianoRollPattern>(*notes(16, {{pitch, 0}}));
        require(p->setControllerPoint({240, controller, 90}), "controller point fixture");
        p->velocityEnvelope.points = {{0, .5f}, {960, 1.5f}};
        p->ccEnvelope.points = {{0, 0.0f}, {960, 1.0f}};
        p->ccController = controller;
        p->groove.amount = controller;
        p->groove.grid[1].timingTicks = 30;
        require(p->valid(), "dressed clip fixture");
        return std::shared_ptr<const PianoRollPattern>(std::move(p));
    };
    const std::shared_ptr<const PianoRollPattern> clips[] = {dressed(40, 11), dressed(60, 74)};
    auto doc = ProjectDocument::createDefault(2, 1);
    for (int t = 0; t < 2; ++t) { SessionClip c; c.pattern = clips[t]; doc.setClip(t, 0, c); }

    MultiClipEdit edit;
    require(edit.begin({{0, 0, clips[0]}, {1, 0, clips[1]}}), "merge the dressed clips");
    auto edited = edit.combined();
    require(edited.setVelocity(idOf(edited, 40), .3f) && edited.setVelocity(idOf(edited, 60), .3f), "edit a note of each clip");
    std::vector<std::shared_ptr<const PianoRollPattern>> parts;
    require(edit.split(edited, parts) && parts.size() == 2, "split the edit");
    for (int t = 0; t < 2; ++t)
        require(alien::command::applyTo(doc, alien::command::SetClipNotes{t, 0, parts[static_cast<std::size_t>(t)]}).isEmpty(),
                "write each clip's notes");
    for (int t = 0; t < 2; ++t) {
        const auto& after = doc.clip(t, 0).notes();
        const auto& before = *clips[t];
        require(after.notes.size() == 1 && after.notes[0].velocity == .3f, "the note edit reaches the clip");
        require(after.controllers == before.controllers, "controller lanes are kept");
        require(after.velocityEnvelope == before.velocityEnvelope && after.ccEnvelope == before.ccEnvelope
                && after.ccController == before.ccController, "clip envelopes are kept");
        require(after.groove == before.groove, "the live groove is kept");
    }

    // Deleting every note of a clip leaves the rest of the clip.
    require(edited.erase(idOf(edited, 60)) && edit.split(edited, parts), "delete the second clip's only note");
    require(parts[1]->notes.empty() && parts[1]->controllers == clips[1]->controllers
            && parts[1]->ccEnvelope == clips[1]->ccEnvelope && parts[1]->groove == clips[1]->groove,
            "an emptied clip keeps its lanes, envelopes and groove");
    std::puts("PASS: multi-clip edits keep what the editor does not change");
}

// PARITY-06 across clips: each clip's controller lane points follow that clip's notes.
namespace {
using Parts = std::vector<std::shared_ptr<const PianoRollPattern>>;
using Lanes = std::vector<MidiControllerPoint>;

// Two clips of one loop: a note at step 0 with a CC 11 point under it, and a note at step 4 with a CC 74 point under
// it plus a CC 74 point at tick 100, before any note.
struct LaneClips {
    std::shared_ptr<const PianoRollPattern> a, b;
    explicit LaneClips(int loop = 16) {
        auto one = std::make_shared<PianoRollPattern>(*notes(loop, {{40, 0}}));
        one->setControllerPoint({240, 11, 90});
        auto two = std::make_shared<PianoRollPattern>(*notes(loop, {{60, 4}}));
        two->setControllerPoint({100, 74, 5});
        two->setControllerPoint({1200, 74, 80});
        a = std::move(one); b = std::move(two);
    }
    std::vector<MultiClipSource> sources() const { return {{0, 0, a}, {1, 0, b}}; }
};
}

static void lanesFollowNotes() {
    const LaneClips clips;
    MultiClipEdit edit;
    require(edit.begin(clips.sources()), "merge the clips with lanes");
    Parts parts;

    // One drag gesture: over the point at tick 100, then on to step 8.
    auto edited = edit.combined();
    const auto low = idOf(edited, 40), high = idOf(edited, 60);
    require(edited.move(high, 60, 0) && edit.split(edited, parts), "drag the second clip's note to the start");
    require(edited.move(high, 60, 8) && edit.split(edited, parts), "and on to step 8");
    edit.commit();
    require(parts[1]->controllers == Lanes{{100, 74, 5}, {2160, 74, 80}},
            "the dragged note takes its point, and the point it passed over is still there");
    require(parts[0]->controllers == clips.a->controllers, "the other clip's lane is untouched");

    // A second gesture moves it on from where the first one left it.
    require(edited.move(high, 60, 10) && edit.split(edited, parts), "move it again");
    edit.commit();
    require(parts[1]->controllers == Lanes{{100, 74, 5}, {2640, 74, 80}}, "a later move follows from the last one");
    const auto beforeResize = parts[1]->controllers;
    require(edited.resize(high, 4) && edit.split(edited, parts), "resize it");
    edit.commit();
    require(parts[1]->controllers == beforeResize, "a resize leaves the points where they are");

    // Moving onto a point replaces it; undo (the editor restores its earlier notes) brings it back.
    const auto beforeMove = edited;
    require(edited.move(high, 60, 0) && edit.split(edited, parts), "move onto the early point");
    edit.commit();
    require(parts[1]->controllers == Lanes{{240, 74, 80}}, "the moved lane replaces the point in the note's new span");
    require(edit.split(beforeMove, parts), "undo");
    edit.commit();
    require(parts[1]->controllers == beforeResize, "undo restores the replaced point");

    // Delete keeps lanes, and undoing it puts the note back in its own clip.
    auto deleted = beforeMove;
    require(deleted.erase(low) && edit.split(deleted, parts), "delete the first clip's note");
    edit.commit();
    require(parts[0]->controllers == clips.a->controllers && parts[0]->notes.empty(), "delete keeps the lane points");
    require(edit.split(beforeMove, parts), "undo the delete");
    require(parts[0]->notes.size() == 1 && parts[1]->notes.size() == 1 && edit.ownerOf(low) == 0
            && parts[1]->controllers == beforeResize, "the note returns to its clip");
    std::puts("PASS: lanes follow moved notes in every clip");
}

static void lanesFollowStretch() {
    const LaneClips clips;
    MultiClipEdit edit;
    require(edit.begin(clips.sources()), "merge");
    auto edited = edit.combined();
    PianoRollSelection selection; selection.selectAll(edited);
    require(processStretch(edited, selection, {2}).changed(), "stretch to 200%");
    Parts parts;
    PianoRollEditDetails details; details.scaleTimes = true;
    require(edit.split(edited, parts, details), "split the stretch");
    require(parts[0]->controllers == Lanes{{480, 11, 90}}, "a point's distance from its note scales");
    require(parts[1]->controllers == Lanes{{100, 74, 5}, {2400, 74, 80}}, "in the second clip too");
    std::puts("PASS: lanes scale with stretched notes");
}

// The editor wired to the split the way MainComponent wires it.
static void editorLanes() {
    const LaneClips clips(32);   // room to paste the six-step block after the duplicate
    MultiClipEdit edit;
    require(edit.begin(clips.sources()), "merge");
    juce::Component host;   // keys reach the editor only while it has keyboard focus
    host.setSize(900, 520);
    PianoRollEditor editor;
    host.addAndMakeVisible(editor);
    editor.setBounds(0, 0, 900, 520);
    host.addToDesktop(0);
    host.setVisible(true);
    host.getPeer()->handleFocusGain();
    editor.grabKeyboardFocus();
    for (int i = 0; i < 5 && !editor.hasKeyboardFocus(false); ++i) juce::MessageManager::getInstance()->runDispatchLoopUntil(20);
    require(editor.hasKeyboardFocus(false), "the piano roll takes focus");
    editor.setPattern(edit.combined());
    Parts parts;
    editor.onChange = [&] { require(edit.split(editor.getPattern(), parts, editor.editDetails()), "split an editor edit"); };
    editor.onEditCommitted = [&] { edit.commit(); };
    editor.selectionControllers = [&](const PianoRollSelection& s) { return edit.selectionControllers(s); };
    const auto press = [&](int code, juce::ModifierKeys mods) { require(editor.keyPressed({code, mods, 0}), "editor key"); };
    const juce::ModifierKeys ctrl(juce::ModifierKeys::commandModifier), alt(juce::ModifierKeys::altModifier);

    // Stretch through the tool panel.
    press('A', ctrl);
    press('Q', alt);
    juce::ComboBox* tools = nullptr;
    juce::TextButton* apply = nullptr;
    for (auto* child : editor.getChildren()) {
        if (auto* box = dynamic_cast<juce::ComboBox*>(child))
            for (int i = 0; i < box->getNumItems(); ++i) if (box->getItemText(i) == "Stretch") tools = box;
        if (child->getName() == "Apply piano roll processing") apply = dynamic_cast<juce::TextButton*>(child);
    }
    require(tools != nullptr && apply != nullptr, "tool controls");
    tools->setSelectedId(23, juce::sendNotificationSync);
    apply->onClick();
    require(parts.size() == 2 && parts[0]->controllers == Lanes{{480, 11, 90}}, "the Stretch tool scales the lanes");
    editor.undo();
    require(parts[0]->controllers == clips.a->controllers && parts[1]->controllers == clips.b->controllers,
            "undo restores both clips' lanes");

    // Duplicate: the block is steps 0 to 6, so the copy starts at step 6 (tick 1440), in the opened clip.
    press('A', ctrl);
    press('C', ctrl);
    press('D', ctrl);
    require(parts[0]->notes.size() == 3, "the copies join the opened clip");
    require(parts[0]->controllers == Lanes{{240, 11, 90}, {1680, 11, 90}, {2640, 74, 80}},
            "a duplicate copies the points of the notes, from both clips");
    require(parts[1]->controllers == clips.b->controllers, "the source clip keeps its points");

    // Paste at the cursor the duplicate left, step 12 (tick 2880).
    press('V', ctrl);
    require(parts[0]->notes.size() == 5 && parts[0]->controllers
                == Lanes{{240, 11, 90}, {1680, 11, 90}, {2640, 74, 80}, {3120, 11, 90}, {4080, 74, 80}},
            "paste copies them too");
    std::puts("PASS: the editor's stretch, duplicate, paste and undo keep the lanes with the notes");
}

static void whichClips() {
    auto doc = ProjectDocument::createDefault(4, 2);
    const auto put = [&](int t, int s, std::shared_ptr<const PianoRollPattern> p) { SessionClip c; c.pattern = std::move(p); doc.setClip(t, s, c); };
    put(0, 0, notes(16, {{40, 0}}));
    put(1, 0, notes(16, {{60, 0}}));
    put(2, 0, notes(32, {{72, 0}}));   // another length: stays a ghost
    put(3, 0, notes(16, {{50, 0}}));
    put(0, 1, notes(16, {{41, 0}}));
    // In scene 1, track 2's cell shares track 1's content: one content, edited once.
    put(1, 1, notes(16, {{61, 0}}));
    doc.cells[1][2] = doc.library.linkClip(doc.cellClip(1, 1));
    const auto all = [](int, int) { return true; };
    auto rackDoc = ProjectDocument::createDefault(1, 1);
    require(rackDoc.bindRackClip(0, 0, rackDoc.channelRack.clips[0]), "rack assignment fixture");
    require(multiClipSourcesFor(rackDoc, 0, 0, GhostNoteSource::sameScene, all).empty()
        && ghostClipsFor(rackDoc, 0, 0, GhostNoteSource::sameTrack).empty(),
        "composite rack assignments cannot enter the single-channel multi-clip editor or ghost view");
    auto sources = multiClipSourcesFor(doc, 0, 0, GhostNoteSource::sameScene, all);
    require(sources.size() == 3 && sources[0].track == 0 && sources[1].track == 1 && sources[2].track == 3, "the opened clip first, then the scene's clips of its length");
    sources = multiClipSourcesFor(doc, 0, 0, GhostNoteSource::sameScene, [](int track, int) { return track != 1; });
    require(sources.size() == 2 && sources[1].track == 3, "a clip the owner cannot edit (frozen, recording) is left out");
    sources = multiClipSourcesFor(doc, 0, 0, GhostNoteSource::sameTrack, all);
    require(sources.size() == 2 && sources[1].scene == 1, "or this track's clips in other scenes");
    sources = multiClipSourcesFor(doc, 0, 1, GhostNoteSource::sameScene, all);
    require(sources.size() == 2 && sources[1].track == 1, "two linked cells are one content: it is edited once");
    sources = multiClipSourcesFor(doc, 1, 1, GhostNoteSource::sameScene, all);
    require(sources.size() == 2 && sources[1].track == 0, "and a cell linked to the opened one is not a second copy of its notes");
    std::puts("PASS: which clips are edited together");
}

static void editorSwitch() {
    PianoRollEditor editor;
    editor.setSize(900, 520);
    std::vector<bool> changes;
    editor.onMultiClipChanged = [&](bool on) { changes.push_back(on); };
    require(!editor.isMultiClipEditing(), "multi-clip editing starts off");
    editor.setMultiClipEditing(true);
    editor.setMultiClipEditing(true);
    require(editor.isMultiClipEditing() && changes == std::vector<bool>{true}, "turning it on tells the owner once");
    editor.setEditingClipCount(3);
    require(editor.editingClipCount() == 3, "the editor knows how many clips it edits");
    MultiClipEdit edit;
    require(edit.begin({{0, 0, notes(16, {{40, 0}})}, {1, 0, notes(16, {{60, 0}})}}), "two clips");
    editor.setPattern(edit.combined());
    std::vector<std::uint32_t> tinted;
    editor.noteTint = [&](std::uint32_t id) -> std::optional<juce::Colour> {
        tinted.push_back(id);
        return edit.ownerOf(id) > 0 ? std::optional<juce::Colour>(juce::Colours::orange) : std::nullopt;
    };
    juce::Image image(juce::Image::ARGB, editor.getWidth(), editor.getHeight(), true);
    juce::Graphics g(image);
    editor.paintEntireComponent(g, false);
    require(!tinted.empty(), "painting asks which clip each note belongs to");
    editor.setMultiClipEditing(false);
    require(changes == std::vector<bool>{true, false}, "and turning it off tells the owner too");
    std::puts("PASS: the editor's multi-clip switch and note colours");
}

int main() {
    juce::ScopedJuceInitialiser_GUI juce;
    mergeAndSplit();
    wrappedOriginalIds();
    keepsWhatTheEditorDoesNotChange();
    lanesFollowNotes();
    lanesFollowStretch();
    editorLanes();
    whichClips();
    editorSwitch();
    return 0;
}
