// PARITY-42: the three-way merge matches tracks, scenes, clips and notes by identity, applies a one-sided change,
// reports a both-sided change as a conflict, and its result passes the normal project load.
#include "ProjectMergeFiles.h"
#include "ProjectMergeView.h"
#include "ProjectDocument.h"
#include "SceneCommands.h"
#include "TrackStructureCommands.h"
#include <cstdlib>
#include <iostream>

using namespace alien;
using project_merge::merge;

static void require(bool ok, const juce::String& message) {
    if (!ok) { std::cerr << "FAIL: " << message << '\n'; std::exit(1); }
}

static juce::String save(const ProjectDocument& doc) {
    const auto text = serializeSessionProject(toProjectData(doc));
    require(text.isNotEmpty(), "a test project serializes");
    return text;
}
// Every edit starts from a saved file, as two people's copies do.
static ProjectDocument open(const juce::String& text) {
    SessionProjectData data; juce::String error;
    const bool loaded = parseSessionProject(text, data, error);
    require(loaded, "load: " + error);
    return fromProjectData(data);
}
static PianoRollNote note(int pitch, double start, float velocity = 0.8f) {
    PianoRollNote n; n.id = newObjectId(); n.pitch = pitch; n.startStep = start; n.velocity = velocity; return n;
}
static void setNotes(ProjectDocument& d, int track, int scene, std::vector<PianoRollNote> notes) {
    auto pattern = std::make_shared<PianoRollPattern>();
    for (const auto& n : notes) pattern->notes.push_back(n);
    SessionClip clip; clip.pattern = pattern;
    d.setClip(track, scene, clip);
}
static std::vector<PianoRollNote> notesOf(const ProjectDocument& d, int track, int scene) {
    const auto pattern = d.clip(track, scene).pattern;
    std::vector<PianoRollNote> out(pattern->notes.begin(), pattern->notes.end());
    std::sort(out.begin(), out.end(), [](const auto& a, const auto& b) { return a.startStep != b.startStep ? a.startStep < b.startStep : a.pitch < b.pitch; });
    return out;
}
static void structure(ProjectDocument& d, track_structure::Edit edit) {
    const auto why = track_structure::apply(d, edit);
    require(why.isEmpty(), why);
}
static int trackNamed(const ProjectDocument& d, const juce::String& name) {
    for (int t = 0; t < d.trackCount(); ++t) if (d.tracks[static_cast<std::size_t>(t)].name == name) return t;
    return -1;
}
// A merge that must succeed; returns the loaded result.
static ProjectDocument merged(const juce::String& base, const juce::String& mine, const juce::String& theirs,
                              int conflicts, const juce::String& what, bool takeTheirs = false) {
    auto result = merge(base, mine, theirs);
    require(result.ok, what + ": " + result.error);
    juce::String found;
    for (const auto& c : result.conflicts) found << "\n  " << c.label << " | mine " << c.mine << " | theirs " << c.theirs;
    require(static_cast<int>(result.conflicts.size()) == conflicts, what + ": expected " + juce::String(conflicts) + " conflicts, got "
            + juce::String(static_cast<int>(result.conflicts.size())) + found);
    if (takeTheirs) {
        project_merge::Choices choices;
        for (const auto& c : result.conflicts) choices.insert(c.id);
        result = merge(base, mine, theirs, choices);
        require(result.ok, what + " (theirs): " + result.error);
    }
    return open(result.project);
}

// --- With files: three copies in their own folders, each with its own media ---
static juce::File scratch(const juce::String& name) {
    const auto folder = juce::File::getSpecialLocation(juce::File::tempDirectory).getChildFile("alien-merge-tests").getChildFile(name);
    folder.deleteRecursively();
    require(folder.createDirectory().wasOk(), "a scratch folder");
    return folder;
}
static juce::File media(const juce::File& folder, const juce::String& path, const juce::String& content) {
    const auto file = folder.getChildFile(path);
    require(file.create().wasOk() && file.replaceWithText(content), "write media");
    return file;
}
static void setAudio(ProjectDocument& d, int track, int scene, const juce::String& path) {
    SessionClip clip; clip.audioFilePath = path;
    d.setClip(track, scene, clip);
}
static juce::File saveAs(const juce::File& folder, const ProjectDocument& d) {
    const auto file = folder.getChildFile("Song.alienstudio");
    require(file.replaceWithText(save(d)), "write a project");
    return file;
}
static project_merge::Side side(const juce::File& file) { return {file, file.loadFileAsString()}; }

static void mergeWithFiles() {
    const auto a = scratch("base"), b = scratch("mine"), c = scratch("theirs");
    // The same kick under three names, as three collected saves leave it.
    media(a, "Song_media_1/1_kick.wav", "kick"); media(b, "Song_media_2/1_kick.wav", "kick"); media(c, "Song_media_3/1_kick.wav", "kick");
    auto base = ProjectDocument::createDefault(3, 3);
    setAudio(base, 0, 0, "Song_media_1/1_kick.wav");
    auto mine = base, theirs = base;
    setAudio(mine, 0, 0, b.getChildFile("Song_media_2/1_kick.wav").getFullPathName());   // the open project holds full paths
    mine.bpm = 141.0;
    const auto myTake = media(b, "take.wav", "mine only");
    setAudio(mine, 1, 1, myTake.getFullPathName());
    setAudio(theirs, 0, 0, "Song_media_3/1_kick.wav");
    media(c, "Song_media_3/2_vox.wav", "vocals");
    setAudio(theirs, 1, 0, "Song_media_3/2_vox.wav");
    setAudio(theirs, 2, 0, "Song_media_3/2_vox.wav");
    theirs.tracks[1].drumPaths.edit(0) = "Song_media_3/2_vox.wav";
    const auto baseFile = saveAs(a, base), mineFile = saveAs(b, mine), theirsFile = saveAs(c, theirs);

    juce::String error;
    project_merge::Prepared prepared;
    require(project_merge::prepare(side(baseFile), side(mineFile), side(theirsFile), prepared, error), "prepare: " + error);
    const auto result = project_merge::merge(prepared);
    require(result.ok && result.conflicts.empty(), "one recording under three paths is no change: " + result.error);

    const auto inputs = mineFile.loadFileAsString() + theirsFile.loadFileAsString() + baseFile.loadFileAsString();
    int copied = -1;
    for (const auto& input : {baseFile, mineFile, theirsFile})
        require(!project_merge::write(prepared, result.project, input, copied, error) && error.isNotEmpty(), "an input is never the target");
    require(inputs == mineFile.loadFileAsString() + theirsFile.loadFileAsString() + baseFile.loadFileAsString(), "the inputs are unchanged");

    const auto target = b.getChildFile("Song merged.alienstudio");
    require(project_merge::write(prepared, result.project, target, copied, error), "write: " + error);
    require(copied == 1, "their one new file is copied once, however often it is used");
    require(project_merge::missingFiles(prepared, result.project).isEmpty(), "every file of this merge can be found");
    const auto out = open(target.loadFileAsString());
    const auto at = [&](int track, int scene) { return resolveProjectAudio(target, out.clip(track, scene).audioFilePath); };
    require(out.bpm == 141.0, "my tempo is in the result");
    require(at(0, 0) == b.getChildFile("Song_media_2/1_kick.wav") && at(1, 1) == myTake, "my files stay where they are");
    require(at(1, 0).loadFileAsString() == "vocals" && at(1, 0).isAChildOf(b) && at(2, 0) == at(1, 0), "their recording is beside the merged project");
    require(!juce::File::isAbsolutePath(out.clip(1, 0).audioFilePath), "and named from it, so the folder can be moved");
    require(!target.loadFileAsString().contains(project_merge::detail::mediaPrefix), "no internal name is saved");

    // Both sides replaced the same recording: the conflict names the files plainly, and either can be kept.
    media(b, "loud.wav", "loud"); media(c, "soft.wav", "soft");
    auto mineSwap = mine, theirsSwap = theirs;
    setAudio(mineSwap, 0, 0, b.getChildFile("loud.wav").getFullPathName());
    setAudio(theirsSwap, 0, 0, "soft.wav");
    require(project_merge::prepare(side(baseFile), {mineFile, save(mineSwap)}, {theirsFile, save(theirsSwap)}, prepared, error), "prepare: " + error);
    const auto swap = project_merge::merge(prepared);
    require(swap.ok && swap.conflicts.size() == 1, "one conflict, got " + juce::String(static_cast<int>(swap.conflicts.size())));
    require(swap.conflicts[0].mine.contains("loud.wav") && swap.conflicts[0].theirs.contains("soft.wav")
            && !swap.conflicts[0].mine.contains(project_merge::detail::mediaPrefix), "file names, not internal ones: " + swap.conflicts[0].mine);
    const auto taken = project_merge::merge(prepared, {swap.conflicts[0].id});
    const auto second = b.getChildFile("Taken.alienstudio");
    require(taken.ok && project_merge::write(prepared, taken.project, second, copied, error), "write theirs: " + error);
    require(resolveProjectAudio(second, open(second.loadFileAsString()).clip(0, 0).audioFilePath).loadFileAsString() == "soft", "their recording is used");

    // They sent only the project file: the audio both copies started with is still found.
    const auto alone = scratch("alone");
    auto bare = base;
    bare.bpm = 99.0;
    const auto bareFile = saveAs(alone, bare);
    auto still = base;
    setAudio(still, 0, 0, b.getChildFile("Song_media_2/1_kick.wav").getFullPathName());
    require(project_merge::prepare(side(baseFile), {mineFile, save(still)}, side(bareFile), prepared, error), "prepare: " + error);
    const auto third = b.getChildFile("Alone.alienstudio");
    const auto kept = project_merge::merge(prepared);
    require(kept.ok && kept.conflicts.empty() && project_merge::write(prepared, kept.project, third, copied, error) && copied == 0, "write: " + error);
    const auto keptDoc = open(third.loadFileAsString());
    require(keptDoc.bpm == 99.0 && resolveProjectAudio(third, keptDoc.clip(0, 0).audioFilePath).existsAsFile(), "their tempo, with my audio");

    // A recording that is missing everywhere does not stop the merge; it loads as missing.
    auto lost = base;
    setAudio(lost, 2, 2, "gone/lost.wav");
    require(project_merge::prepare(side(baseFile), {mineFile, save(still)}, {theirsFile, save(lost)}, prepared, error), "prepare: " + error);
    const auto fourth = b.getChildFile("Lost.alienstudio");
    const auto gap = project_merge::merge(prepared);
    require(gap.ok && project_merge::write(prepared, gap.project, fourth, copied, error), "write with a gap: " + error);
    require(open(fourth.loadFileAsString()).clip(2, 2).audioFilePath.contains("lost.wav"), "the missing file is still named");

    const auto unfound = project_merge::missingFiles(prepared, gap.project);
    require(unfound.size() == 1 && juce::File::isAbsolutePath(unfound[0]) && unfound[0].endsWith("lost.wav"),
            "the missing file is listed by its full path: " + unfound.joinIntoString(", "));

    // A copy that fails leaves nothing behind.
    auto more = base;
    media(c, "late.wav", "late");
    setAudio(more, 1, 2, "late.wav");
    require(project_merge::prepare(side(baseFile), {mineFile, save(still)}, {theirsFile, save(more)}, prepared, error), "prepare: " + error);
    const auto late = project_merge::merge(prepared);
    require(c.getChildFile("late.wav").deleteFile(), "the file goes away");
    require(project_merge::missingFiles(prepared, late.project).joinIntoString(", ").contains("late.wav"), "a file gone since the check is listed");
    const auto before = b.getNumberOfChildFiles(juce::File::findFilesAndDirectories);
    require(!project_merge::write(prepared, late.project, b.getChildFile("Fails.alienstudio"), copied, error) && error.contains("late.wav"), "a failed copy is named");
    require(b.getNumberOfChildFiles(juce::File::findFilesAndDirectories) == before, "and leaves no folder or project");
    std::cout << "PASS: merging with audio files\n";
}

static void mergeWindow() {
    const auto folder = scratch("window");
    auto base = ProjectDocument::createDefault(2, 2);
    auto mine = base, theirs = base;
    mine.bpm = 141.0; theirs.bpm = 97.0;
    structure(theirs, {track_structure::Kind::rename, 0, -1, "Drums"});
    const auto baseFile = folder.getChildFile("base.alienstudio"), otherFile = folder.getChildFile("other.alienstudio");
    require(baseFile.replaceWithText(save(base)) && otherFile.replaceWithText(save(theirs)), "write the files");
    ProjectMergeView view([&] { return project_merge::Side{folder.getChildFile("mine.alienstudio"), save(mine)}; });
    const auto settle = [&] {
        const auto end = juce::Time::getMillisecondCounter() + 30000;
        while (view.busy() && juce::Time::getMillisecondCounter() < end) juce::MessageManager::getInstance()->runDispatchLoopUntil(10);
        require(!view.busy(), "the merge finishes");
    };
    require(!view.canSave(), "nothing to save before the files are chosen");
    view.setBase(baseFile);
    require(!view.busy() && !view.canSave(), "one file is not enough");
    view.setOther(otherFile);
    settle();
    require(view.canSave() && view.conflictRows() != nullptr && view.conflictRows()->ids.size() == 1, "one conflict is listed: " + view.statusText());
    require(view.conflictRows()->choices().empty(), "mine is the default");
    view.conflictRows()->setAll(true);
    require(view.conflictRows()->choices().size() == 1, "theirs can be chosen for all");
    const auto target = folder.getChildFile("merged");
    view.saveTo(target);
    settle();
    require(open(folder.getChildFile("merged.alienstudio").loadFileAsString()).bpm == 97.0, "the choice is saved: " + view.statusText());
    // An edit made since the check is in the saved file, with the choices shown, while the same things are in question.
    view.conflictRows()->setAll(false);
    mine.bpm = 150.0;
    const auto later = folder.getChildFile("later.alienstudio");
    view.saveTo(later);
    settle();
    const auto moved = open(later.loadFileAsString());
    require(moved.bpm == 150.0 && trackNamed(moved, "Drums") == 0, "the newest edit is saved: " + view.statusText());
    // An edit that puts something new in question is shown before anything is written.
    structure(mine, {track_structure::Kind::rename, 0, -1, "Kick"});
    const auto last = folder.getChildFile("last.alienstudio");
    view.saveTo(last);
    settle();
    require(!last.exists() && view.canSave() && view.conflictRows()->ids.size() == 2 && view.statusText().contains("changed"), "a new conflict is shown first: " + view.statusText());
    view.saveTo(last);
    settle();
    require(trackNamed(open(last.loadFileAsString()), "Kick") == 0, "and saved the second time: " + view.statusText());
    view.setOther(folder.getChildFile("missing.alienstudio"));
    settle();
    require(!view.canSave() && view.statusText().contains("other copy"), "a missing file is refused by name");
    std::cout << "PASS: merge window\n";
}

// The window lists what the merged project would point at and cannot be found, for the choices now shown.
static void missingList() {
    const auto folder = scratch("missing");
    auto base = ProjectDocument::createDefault(2, 2);
    setAudio(base, 0, 0, media(folder, "start.wav", "start").getFullPathName());
    auto mine = base, theirs = base;
    setAudio(mine, 0, 0, media(folder, "kept.wav", "kept").getFullPathName());
    setAudio(theirs, 0, 0, "gone.wav");
    const auto baseFile = folder.getChildFile("base.alienstudio"), otherFile = folder.getChildFile("other.alienstudio");
    require(baseFile.replaceWithText(save(base)) && otherFile.replaceWithText(save(theirs)), "write the files");
    ProjectMergeView view([&] { return project_merge::Side{folder.getChildFile("mine.alienstudio"), save(mine)}; });
    const auto settle = [&] {
        const auto end = juce::Time::getMillisecondCounter() + 30000;
        while (view.busy() && juce::Time::getMillisecondCounter() < end) juce::MessageManager::getInstance()->runDispatchLoopUntil(10);
        require(!view.busy(), "the merge finishes");
    };
    view.setBase(baseFile);
    view.setOther(otherFile);
    settle();
    require(view.conflictRows() != nullptr && view.conflictRows()->ids.size() == 1, "one conflict: " + view.statusText());
    require(view.missingText().isEmpty(), "my file is there: " + view.missingText());
    view.conflictRows()->setAll(true);
    settle();
    require(view.missingText().contains("gone.wav"), "theirs is missing and listed: " + view.missingText());
    view.conflictRows()->boxes[0]->setSelectedId(1, juce::sendNotificationSync);
    settle();
    require(view.missingText().isEmpty(), "choosing mine for one row clears it: " + view.missingText());
    view.conflictRows()->setAll(true);
    view.saveTo(folder.getChildFile("merged"));
    settle();
    require(view.missingText().contains("gone.wav") && view.statusText().contains("cannot be found"), "saving says so: " + view.statusText());
    view.setOther(folder.getChildFile("nothing.alienstudio"));
    settle();
    require(view.missingText().isEmpty(), "a failed check shows no old list");
    std::cout << "PASS: merge window lists missing files\n";
}

int main() {
    juce::ScopedJuceInitialiser_GUI gui;
    mergeWithFiles();
    mergeWindow();
    missingList();
    auto start = ProjectDocument::createDefault(4, 4);
    structure(start, {track_structure::Kind::rename, 0, -1, "Drums"});
    structure(start, {track_structure::Kind::rename, 1, -1, "Bass"});
    structure(start, {track_structure::Kind::rename, 2, -1, "Keys"});
    structure(start, {track_structure::Kind::rename, 3, -1, "Lead"});
    setNotes(start, 1, 0, {note(48, 0.0), note(50, 4.0), note(52, 8.0)});
    const auto base = save(start);

    // Nothing changed on either side.
    require(save(merged(base, base, base, 0, "identical files")) == save(open(base)), "identical files merge to the base");

    // One-sided changes on both sides apply.
    {
        auto mine = open(base), theirs = open(base);
        mine.bpm = 140.0;
        structure(theirs, {track_structure::Kind::rename, 2, -1, "Pads"});
        const auto out = merged(base, save(mine), save(theirs), 0, "separate changes");
        require(out.bpm == 140.0 && trackNamed(out, "Pads") == 2, "both one-sided changes are in the result");
    }
    // The same change on both sides is no conflict; different changes are one.
    {
        auto mine = open(base), theirs = open(base);
        mine.bpm = 140.0; theirs.bpm = 140.0;
        require(merged(base, save(mine), save(theirs), 0, "same change").bpm == 140.0, "the shared change applies");
        theirs.bpm = 90.0;
        require(merged(base, save(mine), save(theirs), 1, "tempo both ways").bpm == 140.0, "a conflict keeps mine by default");
        require(merged(base, save(mine), save(theirs), 1, "tempo theirs", true).bpm == 90.0, "theirs can be chosen");
    }
    // Notes are matched by identity: a note added early does not turn the later ones into changes.
    {
        auto mine = open(base), theirs = open(base);
        setNotes(mine, 1, 0, {note(36, 0.0), note(48, 0.0), note(50, 4.0), note(52, 8.0)});
        setNotes(theirs, 1, 0, {note(48, 0.0), note(50, 4.0, 0.25f), note(52, 8.0)});
        const auto out = notesOf(merged(base, save(mine), save(theirs), 0, "note added and note changed"), 1, 0);
        require(out.size() == 4 && out[2].pitch == 50 && out[2].velocity == 0.25f, "both note edits are in the result");
    }
    // A note moved on one side keeps the other side's edit of it.
    {
        auto mine = open(base), theirs = open(base);
        setNotes(mine, 1, 0, {note(48, 0.0), note(50, 6.0), note(52, 8.0)});
        setNotes(theirs, 1, 0, {note(48, 0.0), note(50, 4.0, 0.25f), note(52, 8.0)});
        const auto out = notesOf(merged(base, save(mine), save(theirs), 0, "note moved and changed"), 1, 0);
        require(out.size() == 3 && out[1].startStep == 6.0 && out[1].velocity == 0.25f, "the moved note carries the new velocity");
    }
    // Deleting a note the other side edited is a conflict.
    {
        auto mine = open(base), theirs = open(base);
        setNotes(mine, 1, 0, {note(48, 0.0), note(52, 8.0)});
        setNotes(theirs, 1, 0, {note(48, 0.0), note(50, 4.0, 0.25f), note(52, 8.0)});
        require(notesOf(merged(base, save(mine), save(theirs), 1, "note deleted and edited"), 1, 0).size() == 2, "mine deletes it");
        require(notesOf(merged(base, save(mine), save(theirs), 1, "note kept", true), 1, 0).size() == 3, "theirs keeps it");
    }
    // Tracks are matched by identity: deleting one does not shift the other side's edits.
    {
        auto mine = open(base), theirs = open(base);
        structure(mine, {track_structure::Kind::remove, 0});
        structure(theirs, {track_structure::Kind::rename, 1, -1, "Sub"});
        setNotes(theirs, 1, 1, {note(40, 2.0)});
        const auto out = merged(base, save(mine), save(theirs), 0, "track deleted and another edited");
        require(out.trackCount() == 3 && trackNamed(out, "Sub") == 0 && notesOf(out, 0, 1).size() == 1 && notesOf(out, 0, 0).size() == 3,
                "the edits land on the same track after the delete");
    }
    // Deleting a track the other side edited is a conflict about the whole track.
    {
        auto mine = open(base), theirs = open(base);
        structure(mine, {track_structure::Kind::remove, 3});
        setNotes(theirs, 3, 0, {note(72, 0.0)});
        require(merged(base, save(mine), save(theirs), 1, "track deleted and edited").trackCount() == 3, "mine deletes the track");
        const auto out = merged(base, save(mine), save(theirs), 1, "track kept", true);
        require(out.trackCount() == 4 && notesOf(out, 3, 0).size() == 1, "theirs keeps the track and its clip");
    }
    // Both sides add a track: two tracks, though each was given the same identity.
    {
        auto mine = open(base), theirs = open(base);
        structure(mine, {track_structure::Kind::create});
        structure(mine, {track_structure::Kind::rename, 4, -1, "Mine"});
        setNotes(mine, 4, 0, {note(60, 0.0)});
        structure(theirs, {track_structure::Kind::create});
        structure(theirs, {track_structure::Kind::rename, 4, -1, "Theirs"});
        setNotes(theirs, 4, 0, {note(65, 0.0)});
        const auto out = merged(base, save(mine), save(theirs), 0, "two added tracks");
        require(out.trackCount() == 6 && trackNamed(out, "Mine") >= 0 && trackNamed(out, "Theirs") >= 0, "both tracks are there");
        require(notesOf(out, trackNamed(out, "Mine"), 0)[0].pitch == 60 && notesOf(out, trackNamed(out, "Theirs"), 0)[0].pitch == 65, "each keeps its clip");
    }
    // Scenes are matched by identity: an inserted scene does not shift the other side's edits.
    {
        auto mine = open(base), theirs = open(base);
        require(scene_edit::apply(mine, {scene_edit::Kind::duplicate, 0}).isEmpty(), "duplicate a scene");
        require(scene_edit::apply(mine, {scene_edit::Kind::rename, 1, -1, "Copy"}).isEmpty(), "name it");
        require(scene_edit::apply(theirs, {scene_edit::Kind::rename, 1, -1, "Verse"}).isEmpty(), "rename scene 2");
        setNotes(theirs, 1, 1, {note(41, 0.0)});
        const auto out = merged(base, save(mine), save(theirs), 0, "scene inserted and scene edited");
        require(out.sceneCount() == 5 && out.scenes[1].name == "Copy" && out.scenes[2].name == "Verse" && notesOf(out, 1, 2)[0].pitch == 41,
                "theirs' scene moved down with its clip");
    }
    // Song regions and their own clips from both sides are both kept.
    {
        auto mine = open(base), theirs = open(base);
        const auto place = [](ProjectDocument& d, int track, std::uint32_t at, int pitch) {
            auto pattern = std::make_shared<PianoRollPattern>();
            pattern->notes.push_back(note(pitch, 0.0));
            timeline::Region r;
            r.row = track; r.source = -1; r.start = at; r.length = 96 * 16; r.clip = d.addPlacementClip(pattern, "Part").value;
            require(d.timeline.place(r), "place a region");
        };
        place(mine, 1, 0, 36);
        place(theirs, 2, 0, 38);
        const auto out = merged(base, save(mine), save(theirs), 0, "two regions");
        require(out.timeline.regions.size() == 2 && out.timeline.regions[0].clip != out.timeline.regions[1].clip, "both regions, each with its own clip");
    }
    // Project settings changed on either side.
    {
        auto mine = open(base), theirs = open(base);
        mine.masterGain = 0.5f;
        theirs.launchQuantizationSteps = 4;
        const auto out = merged(base, save(mine), save(theirs), 0, "project settings");
        require(out.masterGain == 0.5f && out.launchQuantizationSteps == 4, "settings merge");
    }
    // Both sides add a Channel Rack channel and draw steps on it: both channels, though they share a lane number.
    {
        auto mine = open(base), theirs = open(base);
        const auto add = [](ProjectDocument& d, const char* name, int step) {
            auto next = d.channelRack;
            require(next.addChannel(name, "builtin:kick"), "add a channel");
            auto pattern = std::make_shared<rack::Pattern>(*next.patterns[0]);
            pattern->steps[static_cast<std::size_t>(next.channelCount - 1)][static_cast<std::size_t>(step)].on = true;
            next.patterns[0] = pattern;
            require(d.setRack(next), "set the rack");
        };
        add(mine, "MineCh", 1);
        add(theirs, "TheirsCh", 3);
        const auto out = merged(base, save(mine), save(theirs), 0, "two added channels");
        const auto& rack = out.channelRack;
        require(rack.channelCount == start.channelRack.channelCount + 2, "both channels are there");
        for (int c = start.channelRack.channelCount; c < rack.channelCount; ++c) {
            const int step = rack.info[static_cast<std::size_t>(c)].name == "MineCh" ? 1 : 3;
            require(rack.pattern(0).steps[static_cast<std::size_t>(c)][static_cast<std::size_t>(step)].on, "each keeps its step");
        }
    }
    // Both sides add a track folder: two folders, though each was given the same number.
    {
        auto mine = open(base), theirs = open(base);
        const auto group = [](ProjectDocument& d, const char* name, int track) {
            require(d.trackFolders.create(name, {d.trackId(TrackRole::session, track)}) != 0, "create a folder");
        };
        group(mine, "Mine", 0);
        group(theirs, "Theirs", 1);
        const auto out = merged(base, save(mine), save(theirs), 0, "two added folders");
        require(out.trackFolders.all().size() == 2 && out.trackFolders.all()[0].id != out.trackFolders.all()[1].id, "both folders");
    }
    // Linked clips: an inserted scene does not break the link or turn the other side's edit into a conflict.
    {
        const auto linked = [&](const juce::String& from, float velocity) {
            SessionProjectData data; juce::String error;
            require(parseSessionProject(from, data, error), "load: " + error);
            auto pattern = std::make_shared<PianoRollPattern>();
            for (auto n : data.clips[0][1].pattern->notes) { if (n.startStep == 0.0) n.velocity = velocity; pattern->notes.push_back(n); }
            data.clips[0][1].pattern = pattern;
            data.clips[0][1].link = 77;
            data.clips[1][1] = data.clips[0][1];
            return serializeSessionProject(data);
        };
        const auto together = linked(base, 0.8f);
        require(save(merged(together, together, together, 0, "identical linked clips")) == save(open(together)), "identical linked clips keep their link");
        auto mine = open(together);
        require(scene_edit::apply(mine, {scene_edit::Kind::duplicate, 3}).isEmpty(), "duplicate a scene");
        require(scene_edit::apply(mine, {scene_edit::Kind::move, 4, 0}).isEmpty(), "move it above the linked clips");
        const auto out = merged(together, save(mine), linked(together, 0.25f), 0, "linked clips and a moved scene");
        require(out.sceneCount() == 5 && notesOf(out, 1, 1)[0].velocity == 0.25f && notesOf(out, 1, 2)[0].velocity == 0.25f
                && out.linkOf(1, 1) == out.linkOf(1, 2) && out.linkOf(1, 1) != 0, "both linked cells have the new note and stay linked");
    }
    // A parked Session playlist that shares a clip with a cell still shares it.
    {
        SessionProjectData data, out; juce::String error;
        require(parseSessionProject(base, data, error), "load: " + error);
        data.clips[0][1].link = 77;
        SessionPlaylistData active{1, "A", true, {}}, parked{1, "B", false, std::vector<SessionProjectClip>(data.clips.size())};
        parked.column[2] = data.clips[0][1];
        data.sessionPlaylists = {active, parked};
        const auto text = serializeSessionProject(data);
        require(text.isNotEmpty() && parseSessionProject(text, out, error), "a project with a shared playlist clip: " + error);
        const auto result = merge(text, text, text);
        require(result.ok && parseSessionProject(result.project, out, error), "merge it: " + result.error + error);
        require(out.sessionPlaylists.size() == 2 && out.clips[0][1].link != 0 && out.sessionPlaylists[1].column[2].link == out.clips[0][1].link,
                "the playlist clip stays shared with the cell");
    }
    // A parked audio clip is merged like any other: a new take on one side, a tempo change on the other.
    {
        SessionProjectData data, out; juce::String error;
        require(parseSessionProject(base, data, error), "load: " + error);
        SessionPlaylistData active{1, "A", true, {}}, parked{1, "B", false, std::vector<SessionProjectClip>(data.clips.size())};
        parked.column[0].audioFilePath = "C:/songs/take1.wav"; parked.column[0].link = 501;
        parked.column[0].audioLoop = true; parked.column[0].audioPitch = {3, -20};
        data.sessionPlaylists = {active, parked};
        const auto from = serializeSessionProject(data);
        require(parseSessionProject(save(open(from)), out, error), "open and save parked audio: " + error);
        const auto& kept = out.sessionPlaylists[1].column[0];
        require(kept.audioFilePath == "C:/songs/take1.wav" && kept.audioLoop && kept.audioPitch == parked.column[0].audioPitch,
                "an open project saves a parked clip's file, loop and pitch again");
        data.sessionPlaylists[1].column[0].audioFilePath = "C:/songs/take2.wav";
        const auto mine = serializeSessionProject(data);
        data.sessionPlaylists[1].column[0].audioFilePath = "C:/songs/take1.wav"; data.bpm = 97;
        const auto result = merge(from, mine, serializeSessionProject(data));
        require(result.ok && parseSessionProject(result.project, out, error), "merge parked audio: " + result.error + error);
        require(out.bpm == 97 && out.sessionPlaylists.size() == 2 && out.sessionPlaylists[1].column[0].audioFilePath == "C:/songs/take2.wav", "both changes arrive");
    }
    // Song regions keep the order the open project lists them in, so a comparison afterwards shows only real changes.
    {
        auto mine = open(base);
        for (const int track : {2, 1}) {
            auto pattern = std::make_shared<PianoRollPattern>();
            pattern->notes.push_back(note(36 + track, 0.0));
            timeline::Region r;
            r.row = track; r.source = -1; r.length = 96 * 16; r.clip = mine.addPlacementClip(pattern, "Part").value;
            require(mine.timeline.place(r), "place a region");
        }
        const auto text = save(mine);
        const auto out = merged(text, text, text, 0, "identical arrangement");
        require(out.timeline.regions.size() == 2 && out.timeline.regions[0].row == 2, "the order is kept");
    }
    // So do automation lanes, which the saved file lists across tracks.
    {
        SessionProjectData data; juce::String error;
        const bool loaded = parseSessionProject(base, data, error);
        require(loaded, "load: " + error);
        for (const int track : {2, 1}) {
            automation::Lane lane;
            lane.track = track;
            lane.points.push_back({0, 0.0f, automation::Curve{}});
            data.timeline.automationLanes.push_back(lane);
        }
        const auto text = serializeSessionProject(data);
        require(juce::JSON::parse(text)["timeline"]["automation"].size() == 2, "the project has two lanes");
        const auto result = merge(text, text, text);
        require(result.ok, "identical automation: " + result.error);
        const auto out = juce::JSON::parse(result.project)["timeline"]["automation"];
        require(out.size() == 2 && static_cast<int>(out[0]["track"]) == 2, "the lane order is kept");
    }
    // A lane belonging to a track that is not a Session track (a Channel Rack channel) is not lost.
    {
        auto mine = open(base), theirs = open(base);
        mine.timeline.macroLanes.push_back({mine.trackId(TrackRole::rack, 0).value, 2, true, {{0, 0.25f}}});
        theirs.bpm = 150.0;
        const auto out = merged(base, save(mine), save(theirs), 0, "a channel's macro lane");
        require(out.timeline.macroLanes == mine.timeline.macroLanes && out.bpm == 150.0, "the lane is still there");
    }
    // Channel Rack automation lanes (format 158) name their channel: lanes on different channels are different lanes.
    const auto channelLane = [](ProjectDocument& d, int row, automation::Parameter parameter, float value) {
        automation::MixLane lane;
        lane.stage = automation::MixStage::channel;
        lane.parameter = parameter;
        lane.channel = d.trackId(TrackRole::rack, row).value;
        require(lane.channel != 0, "the channel has an identity");
        lane.points.push_back({0, value, automation::Curve{}});
        d.timeline.mixLanes.push_back(lane);
    };
    const auto laneOn = [](const ProjectDocument& d, int row, automation::Parameter parameter) {
        for (const auto& lane : d.timeline.mixLanes)
            if (lane.channel == d.trackId(TrackRole::rack, row).value && lane.parameter == parameter) return lane.points.front().value;
        return -1.0f;
    };
    {
        auto mine = open(base), theirs = open(base);
        channelLane(mine, 0, automation::Parameter::volume, 0.25f);
        channelLane(theirs, 1, automation::Parameter::volume, 0.5f);
        const auto out = merged(base, save(mine), save(theirs), 0, "lanes on two channels");
        require(out.timeline.mixLanes.size() == 2 && laneOn(out, 0, automation::Parameter::volume) == 0.25f
                && laneOn(out, 1, automation::Parameter::volume) == 0.5f, "each channel keeps its lane");
    }
    // Both sides add a channel and mute it over the Song: each lane follows its own channel.
    {
        auto mine = open(base), theirs = open(base);
        const auto add = [&](ProjectDocument& d, const char* name) {
            auto next = d.channelRack;
            require(next.addChannel(name, "builtin:kick"), "add a channel");
            require(d.setRack(next), "set the rack");
            channelLane(d, next.channelCount - 1, automation::Parameter::mute, 1.0f);
        };
        add(mine, "MineCh");
        add(theirs, "TheirsCh");
        const auto out = merged(base, save(mine), save(theirs), 0, "two added channels with lanes");
        require(out.timeline.mixLanes.size() == 2, "both lanes are there");
        for (int c = start.channelRack.channelCount; c < out.channelRack.channelCount; ++c)
            require(laneOn(out, c, automation::Parameter::mute) == 1.0f, "each added channel has its mute lane");
    }
    // Refusals.
    {
        const auto bad = merge("not a project", base, base);
        require(!bad.ok && bad.error.containsIgnoreCase("base"), "a bad base is refused by name");
        require(merge(base, "{}", base).error.containsIgnoreCase("open project"), "a bad open project is refused");
        require(merge(base, base, "[]").error.containsIgnoreCase("other"), "a bad other file is refused");
    }
    std::cout << "Project merge tests passed\n";
    return 0;
}
