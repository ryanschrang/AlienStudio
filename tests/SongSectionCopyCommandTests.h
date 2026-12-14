#pragma once
// Copying a Song section with the clips inside it (T2-04, CHORD-01). TimelineViewTests drives the section menu item.
static void songSectionCopyCommandChecks() {
    namespace tl = alien::timeline;
    auto engine = std::make_unique<ToneEngine>();
    alien::ProjectController c(*engine);
    cmd::CommandEngine commands(c);
    c.pushDocumentToEngine();
    const auto bar = tl::ticksPerBar;
    const auto& song = c.timeline();
    const auto run = [&](const cmd::Command& edit, const char* what) { require(commands.execute(edit).changed, what); };

    // The same fixture as the move: a two-bar Verse at bars 3 and 4 holding a clip on track 1, a two-bar clip on track 2
    // and a rack pattern; an Intro in bar 1, an empty Outro in bar 9, a chord under the Verse, and three clips outside.
    run(cmd::SetSongLength{32}, "fixture: song length");
    run(cmd::PlaceSongClip{0, 0, 2 * bar, bar}, "fixture: clip on track 1");
    run(cmd::PlaceSongClip{1, 0, 2 * bar, 2 * bar}, "fixture: clip on track 2");
    run(cmd::PlaceSongClip{tl::rackRowBase, 0, 3 * bar, bar}, "fixture: rack pattern");
    run(cmd::PlaceSongClip{1, 0, 4 * bar, bar}, "fixture: clip after the section");
    run(cmd::PlaceSongClip{0, 0, 6 * bar, bar}, "fixture: clip outside");
    run(cmd::PlaceSongClip{0, 0, 0, bar}, "fixture: clip in the intro");
    const cmd::AddSongSection intro{0, bar, "Intro", 0}, verse{2 * bar, 4 * bar, "Verse", 1}, outro{8 * bar, 9 * bar, "Outro", 2};
    run(intro, "fixture: Intro"); run(verse, "fixture: Verse"); run(outro, "fixture: Outro");
    run(cmd::AddSongChord{2 * bar, 3 * bar, 0, alien::ChordType::major}, "fixture: chord");
    c.markAsNewBaseline();
    const auto base = c.document();

    // How many of the Verse's clips have a copy `delta` ticks later: the same in all but id, start and group.
    const auto copiesAt = [&](std::int64_t delta) {
        int found = 0;
        for (const auto& original : base.timeline.regions) {
            if (original.start < 2 * bar || original.end() > 4 * bar) continue;
            bool there = false;
            for (const auto& r : song.regions) {
                if (r.id == original.id || r.row != original.row || r.start != original.start + delta) continue;
                auto same = r; same.id = original.id; same.start = original.start; same.group = original.group;
                there = there || same == original;
            }
            found += there ? 1 : 0;
        }
        return found;
    };
    const auto sectionsNamed = [&](const char* name) {
        std::vector<tl::Section> list;
        for (const auto& s : song.sections) if (s.name == name) list.push_back(s);
        return list;
    };
    const auto originalsStay = [&] {
        for (const auto& r : base.timeline.regions) if (song.find(r.id) == nullptr || *song.find(r.id) != r) return false;
        for (const auto& chord : base.timeline.chords) if (song.findChord(chord.id) == nullptr || *song.findChord(chord.id) != chord) return false;
        return song.markers == base.timeline.markers && song.loopStart == base.timeline.loopStart
            && song.loopEnd == base.timeline.loopEnd && song.findSection(verse.section) != nullptr && *song.findSection(verse.section) == *base.timeline.findSection(verse.section);
    };
    const auto chordCopiedAt = [&](std::int64_t delta) {
        require(base.timeline.chords.size() == 1, "fixture has one chord");
        const auto& original = base.timeline.chords.front();
        int copies = 0;
        for (const auto& chord : song.chords) {
            if (chord.id == original.id) continue;
            if (chord.start == original.start + delta && chord.end == original.end + delta
                && chord.root == original.root && chord.quality == original.quality) ++copies;
        }
        return copies;
    };

    // Every edit: Preview changes nothing live, execute does what Preview said, one named Undo step, and Undo restores it.
    const auto step = [&](const cmd::Command& edit, const std::function<bool()>& happened, const char* what) {
        const auto history = historyOf(c);
        const auto preview = commands.preview(edit);
        require(preview.ok && preview.changed && historyOf(c) == history && alien::sameContent(base, c.document()), what);
        const auto result = commands.execute(edit);
        require(result.ok && result.changed && alien::sameContent(preview.after, c.document()) && c.undoLabel() == "Copy section, clips and chords" && happened(), what);
        require(c.undo() && alien::sameContent(base, c.document()) && c.redo() && happened(), what);
        require(c.undo() && alien::sameContent(base, c.document()), what);
    };

    // A copy at bar 11: a second Verse with the same colour, copies of its three clips and its chord; originals stay.
    step(cmd::CopySongSection{verse.section, 10 * bar}, [&] {
        const auto verses = sectionsNamed("Verse");
        return verses.size() == 2 && verses[1].start == 10 * bar && verses[1].end == 12 * bar && verses[1].colour == verse.colour
            && verses[1].id != verse.section && copiesAt(8 * bar) == 3 && chordCopiedAt(8 * bar) == 1
            && song.regions.size() == base.timeline.regions.size() + 3 && song.chords.size() == base.timeline.chords.size() + 1
            && originalsStay();
    }, "CopySongSection adds a copy of the section, its clips and chords");
    // An empty section is copied on its own.
    step(cmd::CopySongSection{outro.section, 12 * bar}, [&] {
        const auto outros = sectionsNamed("Outro");
        return outros.size() == 2 && outros[1].start == 12 * bar && outros[1].colour == outro.colour
            && song.regions.size() == base.timeline.regions.size() && song.chords.size() == base.timeline.chords.size()
            && originalsStay();
    }, "an empty section is copied on its own");
    const auto idAt = [&](const alien::timeline::Timeline& t, int row, std::int64_t start) {
        for (const auto& r : t.regions) if (r.row == row && r.start == start) return r.id;
        return std::uint32_t{};
    };
    // A copied rack pattern plays the same pattern, as Copy does.
    {
        require(commands.execute(cmd::CopySongSection{verse.section, 10 * bar}).changed, "copy the verse");
        const auto* copied = song.find(idAt(song, tl::rackRowBase, 11 * bar));
        const auto* original = base.timeline.find(idAt(base.timeline, tl::rackRowBase, 3 * bar));
        require(copied != nullptr && original != nullptr && copied->rackClip == original->rackClip && copied->id != original->id,
                "the copied rack pattern plays the same pattern");
        require(c.undo() && alien::sameContent(base, c.document()), "undo the copy");
    }

    // Refusals change nothing and say why.
    {
        const auto history = historyOf(c);
        const auto says = [&](const cmd::Command& edit, const char* why) {
            const auto before = c.document();
            const auto preview = commands.preview(edit);
            const auto result = commands.execute(edit);
            require(!preview.ok && !result.ok && result.error == preview.error && result.error.contains(why) && !result.changed
                    && alien::sameContent(before, c.document()), why);
        };
        says(cmd::CopySongSection{99999999, bar}, "no section");
        says(cmd::CopySongSection{verse.section, -1}, "does not fit");
        says(cmd::CopySongSection{verse.section, song.length() - bar}, "does not fit");
        says(cmd::CopySongSection{verse.section, 2 * bar}, "cannot overlap the section it copies");
        says(cmd::CopySongSection{verse.section, 3 * bar}, "cannot overlap the section it copies");
        says(cmd::CopySongSection{verse.section, 7 * bar}, "Another section");
        says(cmd::CopySongSection{verse.section, 4 * bar}, "in the way");   // track 2's copy would land on the clip after the section
        says(cmd::CopySongSection{verse.section, 6 * bar}, "in the way");   // track 1's copy would land on bar 7's clip
        require(historyOf(c) == history, "refusals keep the history");
        run(cmd::MoveSongClips{{idAt(base.timeline, 0, 6 * bar)}, -3 * bar + bar / 2}, "fixture: a clip across the section's end");
        says(cmd::CopySongSection{verse.section, 10 * bar}, "crosses");
        require(c.undo() && alien::sameContent(base, c.document()), "undo the crossing fixture");
        c.setExternalBusy(true);
        const auto busy = commands.execute(cmd::CopySongSection{verse.section, 10 * bar});
        c.setExternalBusy(false);
        require(!busy.ok && busy.error.contains("busy") && alien::sameContent(base, c.document()), "a busy project refuses it");
    }

    // Script form and description.
    juce::String error;
    const cmd::Command command = cmd::CopySongSection{verse.section, 10 * bar};
    const auto parsed = cmd::parse(cmd::name(command), juce::JSON::parse(juce::JSON::toString(cmd::arguments(command))), error);
    require(parsed.has_value() && parsed->index() == command.index() && juce::JSON::toString(cmd::arguments(*parsed)) == juce::JSON::toString(cmd::arguments(command)),
            "CopySongSection round-trips through its script form");
    require(cmd::describe(c.document(), command).contains("Copy the section \"Verse\"") && cmd::describe(c.document(), command).contains(juce::String(10 * bar)),
            "CopySongSection describes the section and where the copy goes");
}
