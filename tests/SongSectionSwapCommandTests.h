#pragma once
// Swapping two Song sections with their clips and what lies between them (T2-04, CHORD-01). TimelineViewTests drives
// the section menu's swap items.
static void songSectionSwapCommandChecks() {
    namespace tl = alien::timeline;
    auto engine = std::make_unique<ToneEngine>();
    alien::ProjectController c(*engine);
    cmd::CommandEngine commands(c);
    c.pushDocumentToEngine();
    const auto bar = tl::ticksPerBar;
    const auto& song = c.timeline();
    const auto run = [&](const cmd::Command& edit, const char* what) { require(commands.execute(edit).changed, what); };

    // Intro (bar 1), a two-bar Verse (bars 3 and 4) holding a clip on track 1 and a two-bar clip on track 2, a Bridge
    // (bar 5) between it and a one-bar Chorus (bar 7) that holds a rack pattern; a clip on track 1 in bar 5 (in the
    // Bridge), one in the Intro and one after the Chorus in bar 9; a chord under the Verse.
    run(cmd::SetSongLength{32}, "fixture: song length");
    run(cmd::PlaceSongClip{0, 0, 2 * bar, bar}, "fixture: Verse clip on track 1");
    run(cmd::PlaceSongClip{1, 0, 2 * bar, 2 * bar}, "fixture: Verse clip on track 2");
    run(cmd::PlaceSongClip{0, 0, 4 * bar, bar}, "fixture: Bridge clip");
    run(cmd::PlaceSongClip{tl::rackRowBase, 0, 6 * bar, bar}, "fixture: Chorus rack pattern");
    run(cmd::PlaceSongClip{0, 0, 0, bar}, "fixture: Intro clip");
    run(cmd::PlaceSongClip{0, 0, 8 * bar, bar}, "fixture: clip after the Chorus");
    const cmd::AddSongSection intro{0, bar, "Intro", 0}, verse{2 * bar, 4 * bar, "Verse", 1}, bridge{4 * bar, 5 * bar, "Bridge", 2},
                              chorus{6 * bar, 7 * bar, "Chorus", 3};
    run(intro, "fixture: Intro"); run(verse, "fixture: Verse"); run(bridge, "fixture: Bridge"); run(chorus, "fixture: Chorus");
    run(cmd::AddSongChord{2 * bar, 3 * bar, 0, alien::ChordType::major}, "fixture: chord");
    c.markAsNewBaseline();
    const auto base = c.document();
    const auto idAt = [&](const tl::Timeline& t, int row, std::int64_t start) {
        for (const auto& r : t.regions) if (r.row == row && r.start == start) return r.id;
        return std::uint32_t{};
    };
    const auto verseOne = idAt(base.timeline, 0, 2 * bar), verseTwo = idAt(base.timeline, 1, 2 * bar), bridgeClip = idAt(base.timeline, 0, 4 * bar);
    const auto pattern = idAt(base.timeline, tl::rackRowBase, 6 * bar), introClip = idAt(base.timeline, 0, 0), after = idAt(base.timeline, 0, 8 * bar);
    require(verseOne && verseTwo && bridgeClip && pattern && introClip && after && base.timeline.regions.size() == 6, "fixture clips found");
    // The clip is what it was, `delta` ticks later.
    const auto shifted = [&](std::uint32_t id, std::int64_t delta) {
        auto expected = *base.timeline.find(id); expected.start += delta;
        const auto* now = song.find(id);
        return now != nullptr && *now == expected;
    };
    const auto sectionAt = [&](std::uint32_t id, std::int64_t start, std::int64_t end) {
        const auto* s = song.findSection(id);
        return s != nullptr && s->start == start && s->end == end;
    };
    const auto step = [&](const cmd::Command& edit, const std::function<bool()>& happened, const char* what) {
        const auto history = historyOf(c);
        const auto preview = commands.preview(edit);
        require(preview.ok && preview.changed && historyOf(c) == history && alien::sameContent(base, c.document()), what);
        const auto result = commands.execute(edit);
        require(result.ok && result.changed && alien::sameContent(preview.after, c.document()) && c.undoLabel() == "Swap sections" && happened(), what);
        require(c.undo() && alien::sameContent(base, c.document()) && c.redo() && happened(), what);
        require(c.undo() && alien::sameContent(base, c.document()), what);
    };

    // Verse and Chorus: bars 3 to 7 become Chorus (bar 3), the stretch that lay between them (bars 4 and 5, the Bridge
    // and its clip), then the Verse (bars 6 and 7). The Verse's chord moves with it; nothing outside bars 3 to 7 moves.
    const auto chordShifted = [&](std::int64_t delta) {
        require(base.timeline.chords.size() == 1, "fixture has one chord");
        const auto& was = base.timeline.chords.front();
        const auto* now = song.findChord(was.id);
        return now != nullptr && now->start == was.start + delta && now->end == was.end + delta
            && now->root == was.root && now->quality == was.quality;
    };
    const auto swapped = [&] {
        return sectionAt(chorus.section, 2 * bar, 3 * bar) && sectionAt(bridge.section, 3 * bar, 4 * bar) && sectionAt(verse.section, 5 * bar, 7 * bar)
            && sectionAt(intro.section, 0, bar) && shifted(pattern, -4 * bar) && shifted(bridgeClip, -bar) && shifted(verseOne, 3 * bar)
            && shifted(verseTwo, 3 * bar) && shifted(introClip, 0) && shifted(after, 0) && song.regions.size() == 6
            && chordShifted(3 * bar) && song.markers == base.timeline.markers && song.loopStart == base.timeline.loopStart
            && song.loopEnd == base.timeline.loopEnd && song.lengthBars == base.timeline.lengthBars
            && std::is_sorted(song.sections.begin(), song.sections.end(), [](const tl::Section& p, const tl::Section& q) { return p.start < q.start; })
            && std::is_sorted(song.chords.begin(), song.chords.end(), [](const tl::SongChord& p, const tl::SongChord& q) { return p.start < q.start; });
    };
    step(cmd::SwapSongSections{verse.section, chorus.section}, swapped, "SwapSongSections trades two sections with their clips and what lies between");
    step(cmd::SwapSongSections{chorus.section, verse.section}, swapped, "the order the two are named in does not matter");
    // Neighbours with nothing between them: Verse and Bridge, the Verse's clips and chord after the Bridge's.
    step(cmd::SwapSongSections{verse.section, bridge.section}, [&] {
        return sectionAt(bridge.section, 2 * bar, 3 * bar) && sectionAt(verse.section, 3 * bar, 5 * bar) && shifted(bridgeClip, -2 * bar)
            && shifted(verseOne, bar) && shifted(verseTwo, bar) && chordShifted(bar) && shifted(pattern, 0)
            && sectionAt(chorus.section, 6 * bar, 7 * bar);
    }, "two touching sections swap");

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
        says(cmd::SwapSongSections{verse.section, 99999999}, "no section");
        says(cmd::SwapSongSections{verse.section, verse.section}, "two different sections");
        require(historyOf(c) == history, "refusals keep the history");
        run(cmd::MoveSongClips{{bridgeClip}, -bar / 2}, "fixture: a clip across the Verse's end");
        says(cmd::SwapSongSections{verse.section, chorus.section}, "crosses the edge");
        require(c.undo() && alien::sameContent(base, c.document()), "undo the crossing fixture");
        run(cmd::GroupSongClips{{verseOne, after}}, "fixture: a group reaching outside the swap");
        says(cmd::SwapSongSections{verse.section, chorus.section}, "grouped with a clip outside");
        require(c.undo(), "undo the outside group");
        run(cmd::GroupSongClips{{verseOne, bridgeClip}}, "fixture: a group across two parts of the swap");
        says(cmd::SwapSongSections{verse.section, chorus.section}, "pulled apart");
        require(c.undo(), "undo the split group");
        run(cmd::GroupSongClips{{verseOne, verseTwo}}, "fixture: a group inside the Verse");
        require(commands.execute(cmd::SwapSongSections{verse.section, chorus.section}).changed && song.find(verseOne)->start == 5 * bar
                && song.find(verseOne)->group != 0 && song.find(verseOne)->group == song.find(verseTwo)->group, "a group inside one part moves with it");
        require(c.undo() && c.undo() && alien::sameContent(base, c.document()), "undo the inside group");
        c.setExternalBusy(true);
        const auto busy = commands.execute(cmd::SwapSongSections{verse.section, chorus.section});
        c.setExternalBusy(false);
        require(!busy.ok && busy.error.contains("busy") && alien::sameContent(base, c.document()), "a busy project refuses it");
        // A frozen track plays its render, so a swap that moves one of its clips is refused (the reducer, on a frozen copy).
        auto frozen = c.document();
        frozen.tracks[1].settings.freezeScene = 0;
        require(alien::song_clip::refusal(frozen, *cmd::songClipEdit(cmd::SwapSongSections{verse.section, chorus.section})).contains("Unfreeze track 2"),
                "a frozen track's clips are refused");
    }

    // Script form and description.
    juce::String error;
    const cmd::Command command = cmd::SwapSongSections{verse.section, chorus.section};
    const auto parsed = cmd::parse(cmd::name(command), juce::JSON::parse(juce::JSON::toString(cmd::arguments(command))), error);
    require(parsed.has_value() && parsed->index() == command.index() && juce::JSON::toString(cmd::arguments(*parsed)) == juce::JSON::toString(cmd::arguments(command)),
            "SwapSongSections round-trips through its script form");
    error.clear();
    require(!cmd::parse("SwapSongSections", juce::JSON::parse(R"({"first": 3})"), error) && error.contains("second"), "it needs both sections");
    const auto said = cmd::describe(c.document(), command);
    require(said.contains("\"Verse\"") && said.contains("\"Chorus\""), "SwapSongSections describes both sections");
}
