#pragma once
// PARITY-32 Session playlists (format 134): a track's alternative clip columns. Create, switch, rename and delete are
// one Undo step each, parked clips survive prune and save/load, scene and track edits keep parked columns in step.
static void sessionPlaylistChecks() {
    namespace pl = alien::session_playlist;
    auto engine = std::make_unique<ToneEngine>();
    alien::ProjectController c(*engine);
    cmd::CommandEngine commands(c);
    c.pushDocumentToEngine();
    alien::test::setNotes(c, 0, 0, patternWith(60), "Notes");
    alien::test::setNotes(c, 0, 1, patternWith(62), "Notes");
    c.markAsNewBaseline();
    const auto& d = c.document();
    const auto pitch = [&](int track, int scene) { return d.clip(track, scene).notes().notes.empty() ? -1 : d.clip(track, scene).notes().notes[0].pitch; };
    const auto playlists = [&](int track) { return d.playlistsOf(d.tracks[static_cast<std::size_t>(track)].id); };
    const auto create = [](int track, const char* name) { return cmd::EditSessionPlaylist{pl::Kind::create, track, -1, name}; };
    const auto toPlaylist = [](int track, int place) { return cmd::EditSessionPlaylist{pl::Kind::switchTo, track, place, {}}; };
    const auto base = c.document();
    require(d.sessionPlaylists.empty() && d.playlistsValid(), "a new project has no playlists");


    // Create: the showing column is parked as "Playlist 1" and the new playlist starts empty. One Undo step.
    {
        const auto before = c.document();
        const auto history = historyOf(c);
        const auto preview = commands.preview(cmd::Command{create(0, "Alt")});
        require(preview.ok && preview.changed && alien::sameContent(before, c.document()) && historyOf(c) == history, "Create playlist Preview changes nothing");
        const auto result = commands.execute(create(0, "Alt"));
        require(result.ok && result.changed && alien::sameContent(preview.after, c.document()) && c.undoLabel().contains("playlist"), "Create playlist does what Preview said");
        const auto list = playlists(0);
        require(list.size() == 2 && list[0]->name == "Playlist 1" && !list[0]->active && list[1]->name == "Alt" && list[1]->active, "two playlists, the new one showing");
        require(list[0]->column.size() == static_cast<std::size_t>(d.sceneCount()) && d.cellClip(0, 0) == alien::library::ClipId{} && pitch(0, 0) == -1 && pitch(0, 1) == -1, "the showing column is empty");
        require(d.library.clip(list[0]->column[0]) != nullptr && d.playlistsValid() && playlists(1).empty(), "the parked clips stay in the library; other tracks are untouched");
        auto pruned = c.document(); pruned.prune();
        require(alien::sameContent(pruned, c.document()) && pruned.library.clip(list[0]->column[0]) != nullptr, "prune keeps a parked column's clips");
        require(c.undo() && alien::sameContent(before, c.document()) && d.sessionPlaylists.empty() && pitch(0, 0) == 60, "Undo takes the playlist away and restores the column");
        require(c.redo() && playlists(0).size() == 2, "Redo brings it back");
    }

    // Edit the new playlist, switch back and forth.
    {
        alien::test::setNotes(c, 0, 0, patternWith(70), "Notes");
        require(pitch(0, 0) == 70, "a clip in the new playlist");
        const auto onAlt = c.document();
        const auto result = commands.execute(toPlaylist(0, 0));
        require(result.ok && result.changed && pitch(0, 0) == 60 && pitch(0, 1) == 62 && playlists(0)[0]->active && !playlists(0)[1]->active, "switching shows the other column");
        require(playlists(0)[1]->column.size() == static_cast<std::size_t>(d.sceneCount()) && d.library.clip(playlists(0)[1]->column[0]) != nullptr, "the column left is parked");
        require(!commands.execute(toPlaylist(0, 0)).changed, "switching to the showing playlist is no edit");
        require(c.undo() && alien::sameContent(onAlt, c.document()) && pitch(0, 0) == 70, "one Undo switches back");
        require(c.redo() && pitch(0, 0) == 60, "Redo switches again");
    }

    // Rename and delete.
    {
        require(commands.execute(cmd::EditSessionPlaylist{pl::Kind::rename, 0, 1, "  Take two  "}).changed && playlists(0)[1]->name == "Take two", "a playlist is renamed (trimmed)");
        require(!commands.execute(cmd::EditSessionPlaylist{pl::Kind::rename, 0, 1, "   "}).ok, "a blank name is refused");
        require(!commands.execute(cmd::EditSessionPlaylist{pl::Kind::remove, 0, 0, {}}).ok, "the showing playlist cannot be deleted");
        require(!commands.execute(toPlaylist(0, 5)).ok && !commands.execute(toPlaylist(99, 0)).ok && !commands.execute(create(99, "x")).ok, "a bad playlist or track is refused");
    }

    // Scene edits keep the parked column the length of the grid.
    {
        const auto scenes = d.sceneCount();
        require(commands.execute(cmd::CreateScene{}).changed && playlists(0)[1]->column.size() == static_cast<std::size_t>(scenes + 1) && d.playlistsValid(), "a new scene adds an empty parked cell");
        const auto parkedFirst = playlists(0)[1]->column[0], parkedSecond = playlists(0)[1]->column[1];
        require(commands.execute(cmd::MoveScene{0, 1}).changed && d.playlistsValid() && playlists(0)[1]->column[0] == parkedSecond && playlists(0)[1]->column[1] == parkedFirst,
                "moving a scene swaps its parked cells too");
        require(c.undo() && playlists(0)[1]->column[0] == parkedFirst && playlists(0)[1]->column[1] == parkedSecond, "Undo restores the parked column");
        require(c.undo() && playlists(0)[1]->column.size() == static_cast<std::size_t>(scenes), "Undo of the new scene shrinks it again");
        require(commands.execute(cmd::DeleteScene{0}).changed && playlists(0)[1]->column.size() == static_cast<std::size_t>(scenes - 1) && d.playlistsValid(), "deleting a scene removes its parked cell");
        require(c.undo() && d.playlistsValid() && playlists(0)[1]->column.size() == static_cast<std::size_t>(scenes), "Undo restores the scene and the cell");
    }

    // Save and load.
    {
        const auto saved = alien::serializeSessionProject(alien::toProjectData(c.document()));
        require(saved.contains("sessionPlaylists") && saved.contains("\"version\": " + juce::String(alien::sessionProjectFormatVersion)), "the file writes playlists in the current format");
        alien::SessionProjectData loaded; juce::String error;
        require(alien::parseSessionProject(saved, loaded, error), "the project loads");
        const auto reopened = alien::fromProjectData(loaded);
        require(reopened.playlistsValid(), "the reloaded playlists are valid");
        require(reopened.sessionPlaylists.size() == c.document().sessionPlaylists.size(), "every playlist reloads");
        {
            const auto pitchOf = [](const alien::ProjectDocument& doc, alien::library::ClipId id) { const auto& n = doc.contentOf(id).notes().notes; return n.empty() ? -1 : n[0].pitch; };
            const auto slotOf = [](const alien::ProjectDocument& doc, std::uint64_t id) { for (int t = 0; t < doc.trackCount(); ++t) if (doc.tracks[static_cast<std::size_t>(t)].id == id) return t; return -1; };
            const auto& now = c.document();
            for (std::size_t i = 0; i < now.sessionPlaylists.size(); ++i) {
                const auto& x = now.sessionPlaylists[i]; const auto& y = reopened.sessionPlaylists[i];
                require(slotOf(now, x.track) >= 0 && slotOf(now, x.track) == slotOf(reopened, y.track) && x.name == y.name && x.active == y.active && x.column.size() == y.column.size(), "a playlist reloads with its name and state");
                for (std::size_t s = 0; s < x.column.size(); ++s) {
                    require(static_cast<bool>(x.column[s]) == static_cast<bool>(y.column[s]), "a parked cell stays empty or full");
                    if (x.column[s]) require(now.contentOf(x.column[s]).notes().notes.size() == reopened.contentOf(y.column[s]).notes().notes.size() && pitchOf(now, x.column[s]) == pitchOf(reopened, y.column[s]), "a parked clip reloads with its notes");
                }
            }
        }
        for (int t = 0; t < d.trackCount(); ++t) for (int s = 0; s < d.sceneCount(); ++s)
            require(reopened.clip(t, s).notes().notes.size() == d.clip(t, s).notes().notes.size() && reopened.linkOf(t, s) != 0 == (d.linkOf(t, s) != 0), "the showing clips reload as they were saved");
        const auto showing = reopened.playlistsOf(reopened.tracks[0].id);
        require(showing.size() == 2 && showing[0]->active && showing[1]->name == "Take two" && showing[1]->column.size() == static_cast<std::size_t>(reopened.sceneCount()), "names, the showing playlist and the parked column");
        auto older = juce::JSON::parse(saved);
        older.getDynamicObject()->setProperty("version", 131);
        alien::SessionProjectData refused; error.clear();
        require(!alien::parseSessionProject(juce::JSON::toString(older), refused, error) && error.contains("134"), "an older format refuses playlists");
        auto broken = juce::JSON::parse(saved);
        auto* lists = broken.getDynamicObject()->getProperty("sessionPlaylists").getArray();
        for (auto& item : *lists)
            if (auto* column = item.getDynamicObject()->getProperty("column").getArray()) column->remove(0);
        alien::SessionProjectData bad; error.clear();
        require(!alien::parseSessionProject(juce::JSON::toString(broken), bad, error), "a parked column of the wrong length is refused");
        require(!alien::serializeSessionProject(alien::toProjectData(base)).contains("sessionPlaylists"), "a project without playlists writes no key");
    }

    // The command as a script.
    {
        const cmd::Command command{cmd::EditSessionPlaylist{pl::Kind::rename, 0, 1, "Verse"}};
        juce::String error;
        const auto parsed = cmd::parse(cmd::name(command), juce::JSON::parse(juce::JSON::toString(cmd::arguments(command))), error);
        const auto* back = parsed ? std::get_if<cmd::EditSessionPlaylist>(&*parsed) : nullptr;
        require(back != nullptr && back->kind == pl::Kind::rename && back->track == 0 && back->playlist == 1 && back->name == "Verse", "EditSessionPlaylist round-trips through JSON");
    }

    // Delete a parked playlist; the last two dissolve into none.
    {
        require(commands.execute(cmd::EditSessionPlaylist{pl::Kind::remove, 0, 1, {}}).changed && d.sessionPlaylists.empty() && pitch(0, 0) == 60, "deleting the other playlist leaves none, the showing column kept");
        require(c.undo() && playlists(0).size() == 2 && d.playlistsValid(), "Undo brings the playlist back");
    }

    // A Song clip that plays this track's cells stops a switch; at most 16 playlists.
    {
        require(commands.execute(toPlaylist(0, 1)).changed, "switch to the second playlist");
        require(commands.execute(cmd::PlaceSongClip{0, 0, 0}).changed, "a Song clip plays a cell of the track");
        require(!commands.execute(toPlaylist(0, 0)).ok && !commands.execute(create(0, "More")).ok, "a switch or a new playlist is refused while the Song plays the track");
        require(c.undo(), "remove the Song clip");
        int made = 2;
        while (commands.execute(create(0, "More")).ok) ++made;
        require(made == static_cast<int>(alien::maxSessionPlaylistsPerTrack) && d.playlistsValid(), "a track holds at most sixteen playlists");
    }

    // Audio clips (format 163): parked and brought back whole, kept by prune, one Undo step each.
    {
        auto audio = std::make_shared<alien::SessionAudioClip>();
        audio->sampleRate = 8000; audio->channels = 1; audio->frames = 80; audio->left.assign(80, 0.2f); audio->buildWaveform();
        const auto file = juce::File::getSpecialLocation(juce::File::tempDirectory).getChildFile("playlist-loop.wav");
        require(cmd::installDecodedAudio(c, file, 1, 0, audio).ok && d.clip(1, 0).audio == audio, "an audio clip on a track without playlists");
        const auto before = c.document();
        const auto preview = commands.preview(cmd::Command{create(1, "Take")});
        require(preview.ok && alien::sameContent(before, c.document()), "Preview allows an audio column and changes nothing");
        require(commands.execute(create(1, "Take")).changed && !d.clip(1, 0).isAudioClip() && d.playlistsValid(), "the audio column is parked");
        const auto parked = [&] { return d.contentOf(playlists(1)[0]->column[0]); };
        require(parked().audio == audio && parked().audioFilePath == file.getFullPathName() && parked().audioFileName == file.getFileName(), "with its audio and file");
        alien::test::setNotes(c, 1, 1, patternWith(64), "Notes");
        auto pruned = c.document(); pruned.prune();
        require(parked().audio == audio && pruned.contentOf(playlists(1)[0]->column[0]).audio == audio, "a later edit keeps the parked audio");
        auto lost = c.document();
        auto silent = parked(); silent.audio.reset();
        lost.setClipContent(playlists(1)[0]->column[0], silent);
        require(!alien::sameContent(lost, c.document()), "a change to parked audio is a change to the project");

        const auto data = alien::toProjectData(c.document());
        require(data.sessionPlaylists.size() >= 2 && data.valid(), "the project can be saved");
        alien::SessionProjectData loaded; juce::String error;
        const auto text = alien::serializeSessionProject(data);
        require(alien::parseSessionProject(text, loaded, error), "and opened");
        const auto reopened = alien::fromProjectData(loaded);
        const auto list = reopened.playlistsOf(reopened.tracks[1].id);
        require(list.size() == 2 && reopened.contentOf(list[0]->column[0]).audioFilePath == file.getFullPathName() && reopened.playlistsValid(), "the parked clip still names its file");
        auto older = juce::JSON::parse(text);
        older.getDynamicObject()->setProperty("version", 162);
        require(!alien::parseSessionProject(juce::JSON::toString(older), loaded, error) && error.contains("163"), "format 162 refuses parked audio");

        require(commands.execute(toPlaylist(1, 0)).changed && d.clip(1, 0).audio == audio && !playlists(1)[1]->active, "switching back shows the audio clip");
        require(c.undo() && !d.clip(1, 0).isAudioClip() && parked().audio == audio && c.redo() && d.clip(1, 0).audio == audio, "Undo and Redo of the switch");

        const auto rackClip = d.channelRack.clips[0];
        require(commands.execute(cmd::AssignRackClip{1, 2, rackClip}).changed && d.clip(1, 2).rackClip == rackClip, "a Channel Rack clip in the showing playlist");
        const auto withRack = c.document();
        const auto refused = commands.execute(toPlaylist(1, 1));
        require(!refused.ok && !commands.execute(create(1, "More")).ok && alien::sameContent(withRack, c.document()), "it stops a switch and a new playlist instead of being lost");
        require(c.undo() && commands.execute(toPlaylist(1, 1)).changed, "without it the switch works again");
    }

    // Deleting the track drops its playlists and leaves another track's alone.
    {
        const auto gone = d.tracks[0].id, other = d.tracks[1].id;
        const auto had = d.playlistsOf(gone).size(), kept = d.playlistsOf(other).size();
        require(had > 0 && kept > 0, "both tracks have playlists");
        require(commands.execute(cmd::DeleteTrack{0}).changed && d.playlistsOf(gone).empty() && d.playlistsValid(), "deleting the track drops its playlists");
        require(d.sessionPlaylists.size() == kept && d.playlistsOf(other).size() == kept, "and keeps the other track's");
        require(c.undo() && d.playlistsOf(gone).size() == had && d.playlistsOf(other).size() == kept && d.playlistsValid(), "Undo brings the playlists back with the track");
    }
}
