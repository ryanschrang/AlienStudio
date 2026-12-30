#pragma once
// PLAYER-01: the Session Players window (Tools > Session players...). It asks SessionPlayer.h for a part and puts it in
// the Song as ordinary MIDI clips, on a new track with a fitting sound or on a track the user picks. Each press is one
// Undo step. Message thread only.
#include "CommandEngine.h"
#include "ProjectController.h"
#include "SessionPlayer.h"
#include "SessionPlayerParts.h"
#include "StarterPack.h"
#include "SynthEngine.h"
#include <juce_gui_basics/juce_gui_basics.h>
#include <algorithm>
#include <array>
#include <functional>
#include <memory>
#include <optional>
#include <string_view>
#include <vector>

namespace alien::session_player {

// ---- Placing a performance -------------------------------------------------------------------------------------

struct KitPad { int pad; const char* file; };   // the file is under the Starter Pack's Drums folder
inline std::vector<KitPad> kitFor(Style style) {
    const auto pad = [](int pitch) { return pitch - drumBaseNote; };
    std::vector<KitPad> kit{{pad(kick), "Kicks/Kick.wav"}, {pad(rim), "Snares/Snare Cross-stick.wav"}, {pad(snare), "Snares/Snare.wav"},
        {pad(clap), "Claps/Clap.wav"}, {pad(closedHat), "Hats/Hat Closed.wav"}, {pad(tomLow), "Toms/Tom Low.wav"}, {pad(openHat), "Hats/Hat Open.wav"},
        {pad(tomMid), "Toms/Tom Low Rimshot.wav"}, {pad(tomHigh), "Toms/Tom High.wav"}, {pad(crash), "Cymbals/Crash.wav"}, {pad(ride), "Cymbals/Ride.wav"}};
    const auto use = [&](int pitch, const char* file) { for (auto& k : kit) if (k.pad == pad(pitch)) k.file = file; };
    switch (style) {
    case Style::pop: use(kick, "Kicks/Pop Kick.wav"); use(snare, "Snares/Pop Snare.wav"); break;
    case Style::rock: break;
    case Style::hipHop: use(kick, "Kicks/Trap Kick.wav"); use(snare, "Snares/Trap Snare.wav"); use(closedHat, "Hats/Trap Hat.wav"); break;
    case Style::house:
        use(kick, "Kicks/House Kick.wav"); use(clap, "Claps/EDM Clap.wav"); use(closedHat, "Hats/EDM Hat Closed.wav"); use(openHat, "Hats/EDM Hat Open.wav"); break;
    case Style::jazz: case Style::ballad:
        use(kick, "Kicks/Kick Soft.wav"); use(snare, "Snares/Snare Soft.wav"); use(closedHat, "Hats/Hat Closed Soft.wav"); break;
    }
    return kit;
}
inline juce::File kitFile(const juce::File& starterPack, const KitPad& pad) { return starterPack.getChildFile("Drums").getChildFile(pad.file); }

inline const char* soundName(Player player, Style style) noexcept {
    if (player == Player::bass)
        switch (style) {
        case Style::hipHop: return "808 Bass";
        case Style::house: return "Deep House Bass";
        case Style::rock: return "Bass (square)";
        case Style::ballad: return "Sub Bass";
        case Style::pop: case Style::jazz: return "Plucked Bass";
        }
    switch (style) {
    case Style::rock: return "Organ";
    case Style::hipHop: return "Electric Keys";
    case Style::house: return "Pop Keys";
    case Style::jazz: return "FM Electric Piano";
    case Style::pop: case Style::ballad: return "Concert Piano";
    }
    return "Concert Piano";
}
inline int soundPreset(Player player, Style style) noexcept {
    for (std::size_t i = 0; i < alien::presetNames.size(); ++i)
        if (std::string_view(alien::presetNames[i]) == soundName(player, style)) return static_cast<int>(i);
    return -1;
}

// The decoded sounds of a new drum track. Empty when the Starter Pack is not there: the track's pads then stay empty.
struct KitSounds {
    std::vector<KitPad> pads;
    std::vector<juce::File> files;
    std::vector<std::shared_ptr<SessionAudioClip>> clips;
    bool complete() const noexcept { return !pads.empty() && files.size() == pads.size() && clips.size() == pads.size(); }
};

// What the last press put in the Song, so that another take can stand in for it.
struct Placed {
    std::uint32_t scope{};
    TrackId track;
    timeline::Ids clips;
    bool still(const ProjectDocument& d) const {
        const int row = d.identityScope == scope && !clips.empty() ? d.trackSlot(track, TrackRole::session) : -1;
        return row >= 0 && std::all_of(clips.begin(), clips.end(), [&](std::uint32_t id) {
            const auto* r = d.timeline.find(id);
            return r != nullptr && r->row == row;
        });
    }
};

// A track that would play a drum part's notes as pitches of its synth sound. A drum kit track and a track with an
// instrument of its own (which may be a drum plugin) play them as hits.
inline bool playsSynthSound(const SessionTrack& track) {
    return track.settings.instrument != 1 && track.plugins.instrument.descriptionXml.isEmpty() && track.plugins.layers.empty();
}
// A track whose pads a part's notes would hit: a drum kit with no instrument of its own over it.
inline bool playsKit(const SessionTrack& track) {
    return track.settings.instrument == 1 && track.plugins.instrument.descriptionXml.isEmpty() && track.plugins.layers.empty();
}
// True when a track has Song clips other than `ignored`, or a Session clip: they would change with its sound.
inline bool hasOtherClips(const ProjectDocument& d, int row, const timeline::Ids& ignored) {
    for (const auto& r : d.timeline.regions)
        if (r.row == row && std::find(ignored.begin(), ignored.end(), r.id) == ignored.end()) return true;
    for (int scene = 0; scene < d.sceneCount(); ++scene)
        if (!d.clip(row, scene).isEmpty()) return true;
    return false;
}
inline bool hasPadSounds(const SessionTrack& track) {
    return std::any_of(track.drumPaths.begin(), track.drumPaths.end(), [](const juce::String& path) { return path.isNotEmpty(); });
}

// The commands that make track row `row` a drum kit. Pads that already hold sounds are left as they are.
inline void appendKit(std::vector<command::Command>& commands, int row, const KitSounds& kit, bool keepPads) {
    commands.push_back(command::SetTrackSound{row, 0, true});
    if (keepPads) return;
    if (kit.complete())
        for (std::size_t i = 0; i < kit.pads.size(); ++i)
            commands.push_back(command::LoadDrumSample{row, kit.pads[i].pad, kit.files[i].getFullPathName(), kit.clips[i]});
    // Pads 3 and 4 start as a hat pair that cuts each other off. Here they are the snare and the clap, and the
    // hats are pads 7 and 11.
    for (const int pad : {snare - drumBaseNote, clap - drumBaseNote}) commands.push_back(command::SetDrumPadSound{row, pad});
    for (const int pad : {closedHat - drumBaseNote, openHat - drumBaseNote}) {
        command::SetDrumPadSound sound{row, pad};
        sound.choke = 1;
        commands.push_back(sound);
    }
}
// The commands that make a new track for a part, at track row `row`, with its sound.
inline void appendTrack(std::vector<command::Command>& commands, const Settings& settings, int row, const KitSounds& kit) {
    commands.push_back(command::CreateTrack{});
    commands.push_back(command::RenameTrack{row, playerNames[static_cast<std::size_t>(settings.player)]});
    if (settings.player == Player::drums) appendKit(commands, row, kit, false);
    else commands.push_back(command::SetTrackSound{row, std::max(0, soundPreset(settings.player, settings.style)), false});
}
// A part's clips, ready to paste on track row `row` from Song tick `from`.
inline std::shared_ptr<song_clip::Pasted> pastedPart(const std::vector<Piece>& parts, const Settings& settings, int row,
                                                     std::int64_t from, std::optional<Part> kept) {
    const juce::String name = juce::String(playerNames[static_cast<std::size_t>(settings.player)]) + " " + styleNames[static_cast<std::size_t>(settings.style)];
    auto pasted = std::make_shared<song_clip::Pasted>();
    for (std::size_t i = 0; i < parts.size(); ++i) {
        timeline::Region region;
        region.id = static_cast<std::uint32_t>(i + 1);
        region.row = row;
        region.source = -1;   // a placement clip belongs to no scene
        region.start = parts[i].start - from;
        region.length = parts[i].length;
        region.clip = i + 1;   // names the entry in `placements`; the paste gives it a library clip of its own
        pasted->placements[region.clip] = {std::make_shared<const PianoRollPattern>(parts[i].pattern), name};
        pasted->clips.regions.push_back(region);
    }
    pasted->part = std::move(kept);
    return pasted;
}

// Reads the drum sounds of `style` off the message thread and hands them to `then`: empty when the Starter Pack is not
// there or the project is busy.
inline void withKit(ProjectController& controller, const juce::File& starterFolder, Style style, std::function<void(const KitSounds&)> then) {
    KitSounds kit;
    kit.pads = kitFor(style);
    for (const auto& pad : kit.pads) kit.files.push_back(kitFile(starterFolder, pad));
    if (controller.isBusy() || !std::all_of(kit.files.begin(), kit.files.end(), [](const juce::File& f) { return f.existsAsFile(); })) {
        then({});
        return;
    }
    const auto files = kit.files;
    controller.decodeRackSamples(files, [then = std::move(then), kit = std::move(kit)](const std::vector<AudioClipImportResult>& results) mutable {
        for (const auto& r : results) if (r.clip) kit.clips.push_back(r.clip);
        then(kit);
    });
}

// REQ-36: a pad holds each chord for as long as it lasts, struck again at each bar.
inline std::vector<Note> padNotes(const timeline::Timeline& song, std::int64_t from, std::int64_t to) {
    std::vector<Note> notes;
    ChordPitches before;
    for (const auto& bar : detail::barsIn(song, from, to))
        for (const auto& chord : song.chords) {
            const auto start = std::max({chord.start, bar.start, from}), end = std::min({chord.end, bar.end(), to});
            if (end <= start) continue;
            const auto pitches = detail::voicing(chord, before);   // the chord's own voicing, led from the last one
            before = pitches;
            for (std::size_t i = 0; i < pitches.count; ++i) notes.push_back({start, end - start, pitches.values[i], 0.5f});
        }
    std::sort(notes.begin(), notes.end(), [](const Note& a, const Note& b) { return a.start != b.start ? a.start < b.start : a.pitch < b.pitch; });
    return notes;
}

// REQ-42: a backing track in one Undo step. `commands` (the chord edit) run first, then a drum, a bass and a keys
// player each get a new track playing from `from` up to `to` over `song`, the Song as it will be after that edit. The
// bass and keys keep following the chords. Returns why not, or nothing.
inline juce::String addBacking(ProjectController& controller, std::vector<command::Command> commands, const timeline::Timeline& song,
                               std::int64_t from, std::int64_t to, const KitSounds& kit, Style style = Style::pop,
                               bool pad = false, const juce::String& label = "Add backing track") {
    const auto& d = controller.document();
    if (controller.isBusy()) return "Wait for the save, import or export to finish first.";
    if (!controller.canEditMidiClips()) return "Stop recording first.";
    to = std::min(to, song.length());
    if (from < 0 || to <= from) return "That part of the Song is no longer there.";
    int row = d.trackCount();
    for (const auto player : {Player::drums, Player::bass, Player::keys}) {
        Settings settings;
        settings.player = player;
        settings.style = style;
        settings.swing = usualSwing(style);
        const auto parts = pieces(song, from, to, perform(song, from, to, settings, nullptr));
        if (parts.empty()) return "There is nothing to play there.";
        std::optional<Part> kept;
        if (needsChords(player)) kept = Part{settings, std::nullopt, from, to, {}};
        appendTrack(commands, settings, row, kit);
        commands.push_back(command::PasteSongClips{pastedPart(parts, settings, row, from, std::move(kept)), from, 0});
        ++row;
    }
    if (pad) {   // REQ-36: a pad that follows the chord track (REQ-41)
        const auto parts = pieces(song, from, to, padNotes(song, from, to));
        if (parts.empty()) return "There is nothing to play there.";
        int preset = 0;
        for (std::size_t i = 0; i < presetNames.size(); ++i)
            if (std::string_view(presetNames[i]) == "Soft Pad") preset = static_cast<int>(i);
        commands.push_back(command::CreateTrack{});
        commands.push_back(command::RenameTrack{row, "Pad"});
        commands.push_back(command::SetTrackSound{row, preset, false});
        Settings settings;
        settings.player = Player::keys;
        settings.style = style;
        auto pasted = pastedPart(parts, settings, row, from, std::nullopt);
        for (auto& [id, clip] : pasted->placements) clip.second = "Pad";
        commands.push_back(command::PasteSongClips{pasted, from, 0});
        commands.push_back(command::SetTrackChordFollow{row, true});
    }
    const auto result = command::CommandEngine(controller).batch(commands, label);
    return result.ok ? juce::String() : juce::String(result.error);
}

// Writes the part as one Undo step. No `destination` means a new track. With `replace`, the clips in `placed` give way
// and the new take goes on their track. Returns why not, or nothing.
inline juce::String place(ProjectController& controller, std::int64_t from, std::int64_t to, const Settings& settings,
                          std::optional<TrackId> destination, const KitSounds& kit, bool replace, Placed& placed,
                          std::optional<TrackId> follow = std::nullopt, bool keep = false) {
    const auto& d = controller.document();
    if (controller.isBusy()) return "Wait for the save, import or export to finish first.";
    if (!controller.canEditMidiClips()) return "Stop recording first.";
    if (replace && !placed.still(d)) return "The last take is no longer in the Song.";
    if (replace) destination = placed.track;
    if (!destination && !d.canAddTrack()) return "There is no free track. Choose one of the tracks instead.";
    const int row = destination ? d.trackSlot(*destination, TrackRole::session) : d.trackCount();
    if (row < 0) return "That track is no longer in the project.";
    if (destination && d.tracks[static_cast<std::size_t>(row)].settings.frozen()) return "Unfreeze that track first.";
    from = std::max<std::int64_t>(0, from);
    to = std::min(to, d.timeline.length());
    if (to <= from) return "That part of the Song is no longer there.";
    if (needsChords(settings.player) && d.timeline.chordsOverlapping(from, to).empty())
        return "There are no chords there. Add some to the chord track first.";
    for (const auto& r : d.timeline.regions)
        if (r.row == row && r.start < to && r.end() > from
            && !(replace && std::find(placed.clips.begin(), placed.clips.end(), r.id) != placed.clips.end()))
            return "That track already has clips there. Choose a new track or an empty range.";
    // A chosen track with a synth sound and nothing else on it becomes a drum kit; with other clips it is left alone.
    const bool needsKit = settings.player == Player::drums && destination && playsSynthSound(d.tracks[static_cast<std::size_t>(row)]);
    if (needsKit && hasOtherClips(d, row, replace ? placed.clips : timeline::Ids{}))
        return "That track has other clips on a synth sound, so drum hits would play as notes. Choose a new track or a drum kit track.";
    // The reverse: an empty drum kit track takes the bass or keys sound, and its pads keep their samples.
    const bool needsSynth = settings.player != Player::drums && destination && playsKit(d.tracks[static_cast<std::size_t>(row)]);
    if (needsSynth && hasOtherClips(d, row, replace ? placed.clips : timeline::Ids{}))
        return "That track has other clips on a drum kit, so these notes would hit its pads. Choose a new track or a synth track.";
    if (needsSynth && d.tracks[static_cast<std::size_t>(row)].settings.usesCustomPatch)
        return "That drum kit track also keeps your own synth patch, which a new sound would replace. Choose a new track or a synth track.";
    std::vector<std::int64_t> rhythm;
    if (follow) {
        const int followedRow = d.trackSlot(*follow, TrackRole::session);
        if (followedRow < 0) return "The track to follow is no longer in the project.";
        if (followedRow == row) return "A track cannot follow itself.";
        rhythm = onsetsOf(d, followedRow, from, to);
        if (rhythm.empty()) return "That track has no notes there to follow.";
    }
    const auto parts = pieces(d.timeline, from, to, perform(d.timeline, from, to, settings, follow ? &rhythm : nullptr));
    if (parts.empty()) return "There is nothing to play there.";

    std::optional<Part> kept;
    if (keep && needsChords(settings.player)) kept = Part{settings, follow, from, to, {}};
    std::vector<command::Command> commands;
    if (!destination) appendTrack(commands, settings, row, kit);
    else if (needsKit) appendKit(commands, row, kit, hasPadSounds(d.tracks[static_cast<std::size_t>(row)]));
    else if (needsSynth) commands.push_back(command::SetTrackSound{row, std::max(0, soundPreset(settings.player, settings.style)), false});
    const auto pasted = pastedPart(parts, settings, row, from, std::move(kept));
    if (replace) commands.push_back(command::DeleteSongClips{placed.clips});
    commands.push_back(command::PasteSongClips{pasted, from, 0});

    std::vector<std::uint32_t> before;
    for (const auto& r : d.timeline.regions) before.push_back(r.id);
    const auto result = command::CommandEngine(controller).batch(commands, replace ? "New take from session player" : "Add session player");
    if (!result.ok) return result.error;
    placed = {d.identityScope, d.trackId(TrackRole::session, row), {}};
    for (const auto& r : d.timeline.regions)
        if (r.row == row && std::find(before.begin(), before.end(), r.id) == before.end()) placed.clips.push_back(r.id);
    return {};
}

// ---- The window ------------------------------------------------------------------------------------------------

class Panel final : public juce::Component, private juce::Timer {
public:
    // `changed` runs after the Song changed. `starterPack` is where a new drum track's sounds come from.
    Panel(ProjectController& c, std::function<void()> changedCallback, juce::File starterPackFolder = starterPack::folder())
        : controller(c), changed(std::move(changedCallback)), starter(std::move(starterPackFolder)) {
        for (std::size_t i = 0; i < playerNames.size(); ++i) player.addItem(playerNames[i], static_cast<int>(i) + 1);
        for (std::size_t i = 0; i < styleNames.size(); ++i) style.addItem(styleNames[i], static_cast<int>(i) + 1);
        fills.addItem("None", 1);
        for (const int bars : {2, 4, 8}) fills.addItem("Every " + juce::String(bars) + " bars", bars + 1);
        const auto percent = [](juce::Slider& s, int value) {
            s.setSliderStyle(juce::Slider::LinearHorizontal);
            s.setTextBoxStyle(juce::Slider::TextBoxRight, false, 56, 22);
            s.setRange(0, 100, 1);
            s.setTextValueSuffix("%");
            s.setValue(value, juce::dontSendNotification);
            s.setDoubleClickReturnValue(true, value);
        };
        const Settings initial;
        percent(busyness, initial.busyness); percent(loudness, initial.loudness); percent(swing, initial.swing);
        player.setSelectedId(static_cast<int>(initial.player) + 1, juce::dontSendNotification);
        style.setSelectedId(static_cast<int>(initial.style) + 1, juce::dontSendNotification);
        fills.setSelectedId(initial.fillEvery + 1, juce::dontSendNotification);
        busyness.setTooltip("How many extra notes the player adds");
        swing.setTooltip("0% is straight, 100% is a full triplet swing. Bars of 6/8, 9/8 and 12/8 do not swing.");
        take.setTooltip("Plays the part again differently, with the settings above, in place of the last one");
        const std::initializer_list<std::tuple<juce::Label*, juce::Component*, const char*>> rows{{&playerLabel, &player, "Player"},
            {&styleLabel, &style, "Style"}, {&rangeLabel, &range, "Play in"}, {&trackLabel, &track, "Track"}, {&followLabel, &follow, "Follow"}, {&busynessLabel, &busyness, "Busyness"},
            {&loudnessLabel, &loudness, "Loudness"}, {&swingLabel, &swing, "Swing"}, {&fillsLabel, &fills, "Drum fills"}};
        for (const auto& [label, control, text] : rows) {
            label->setText(text, juce::dontSendNotification);
            control->setName(text);
            control->setTitle(text);
            addAndMakeVisible(label); addAndMakeVisible(control);
        }
        add.setName("Add part"); take.setName("Another take"); status.setName("Session player status");
        for (auto* c2 : std::initializer_list<juce::Component*>{&add, &take, &status}) addAndMakeVisible(c2);
        status.setMinimumHorizontalScale(1.0f);
        status.setJustificationType(juce::Justification::topLeft);
        player.onChange = [this] { refresh(); };
        style.onChange = [this] { swing.setValue(usualSwing(settings().style), juce::dontSendNotification); refresh(); };
        range.onChange = track.onChange = follow.onChange = [this] { refresh(); };
        follow.setTooltip("Strike where another track's notes start. The followed notes keep their own timing, so Swing does not apply.");
        add.onClick = [this] { start(false); };
        take.onClick = [this] { start(true); };
        refresh();
        keepFollowing.setToggleState(true, juce::dontSendNotification);
        keepFollowing.setTooltip("Rewrites this bass or keys part when its chords change, until you edit its clips yourself");
        addAndMakeVisible(keepFollowing);
        setSize(420, 460);
        startTimer(400);   // the Song can change while the window is open
    }

    void resized() override {
        auto area = getLocalBounds().reduced(12);
        const auto line = [&](juce::Label& label, juce::Component& control) {
            auto r = area.removeFromTop(26);
            area.removeFromTop(6);
            label.setBounds(r.removeFromLeft(90));
            control.setBounds(r);
        };
        line(playerLabel, player); line(styleLabel, style); line(rangeLabel, range); line(trackLabel, track); line(followLabel, follow);
        line(busynessLabel, busyness); line(loudnessLabel, loudness); line(swingLabel, swing); line(fillsLabel, fills);
        keepFollowing.setBounds(area.removeFromTop(24));
        area.removeFromTop(4);
        auto buttons = area.removeFromTop(28);
        add.setBounds(buttons.removeFromLeft(130));
        buttons.removeFromLeft(8);
        take.setBounds(buttons.removeFromLeft(130));
        area.removeFromTop(6);
        status.setBounds(area);
    }

    Settings settings() const {
        Settings s;
        s.player = static_cast<Player>(player.getSelectedId() - 1);
        s.style = static_cast<Style>(style.getSelectedId() - 1);
        s.busyness = juce::roundToInt(busyness.getValue());
        s.loudness = juce::roundToInt(loudness.getValue());
        s.swing = juce::roundToInt(swing.getValue());
        s.fillEvery = fills.getSelectedId() - 1;
        s.take = takeNumber;
        return s;
    }
    const Placed& lastPlaced() const noexcept { return placed; }
    std::function<bool()> blocked;   // true while the app must not change the Song, such as during an export

    // Rebuilds the lists from the project and enables what can be pressed. The timer calls it.
    void refresh() {
        const auto& d = controller.document();
        if (d.identityScope != scope) {   // another project was opened
            scope = d.identityScope;
            placed = {};
            chosenSection = 0;
            chosenTrack.reset();
            chosenFollow.reset();
            follow.setSelectedId(0, juce::dontSendNotification);
            range.setSelectedId(0, juce::dontSendNotification);
            track.setSelectedId(0, juce::dontSendNotification);
        }
        if (range.getSelectedId() > 0) chosenSection = range.getSelectedId() > firstSection - 1 && range.getSelectedId() - firstSection < static_cast<int>(sections.size())
            ? sections[static_cast<std::size_t>(range.getSelectedId() - firstSection)] : 0;
        const bool whole = range.getSelectedId() == wholeSong;
        if (track.getSelectedId() > 0) chosenTrack = track.getSelectedId() == newTrack ? std::nullopt
            : std::optional{tracks[static_cast<std::size_t>(track.getSelectedId() - firstTrack)]};

        if (follow.getSelectedId() > 0) chosenFollow = follow.getSelectedId() == newTrack ? std::nullopt
            : std::optional{tracks[static_cast<std::size_t>(follow.getSelectedId() - firstTrack)]};

        juce::StringArray rangeNames{"The Song loop", "The whole Song"}, trackNames{"A new track"};
        sections.clear(); tracks.clear();
        for (const auto& s : d.timeline.sections) { sections.push_back(s.id); rangeNames.add("Section: " + juce::String::fromUTF8(s.name.c_str())); }
        for (int row = 0; row < d.trackCount(); ++row) {
            tracks.push_back(d.trackId(TrackRole::session, row));
            trackNames.add(juce::String(row + 1) + ". " + d.tracks[static_cast<std::size_t>(row)].name);
        }
        fill(range, rangeNames, shownRanges, whole ? wholeSong : indexIn(sections, chosenSection, firstSection, songLoop));
        fill(track, trackNames, shownTracks, chosenTrack ? indexIn(tracks, *chosenTrack, firstTrack, newTrack) : newTrack);
        auto followNames = trackNames;
        followNames.set(0, "The chord track only");
        fill(follow, followNames, shownFollows, chosenFollow ? indexIn(tracks, *chosenFollow, firstTrack, newTrack) : newTrack);
        swing.setEnabled(!chosenFollow);

        const bool ready = !loading && !(blocked && blocked()) && !controller.isBusy() && controller.canEditMidiClips();
        fills.setEnabled(settings().player == Player::drums);
        keepFollowing.setEnabled(needsChords(settings().player));
        add.setEnabled(ready);
        take.setEnabled(ready && placed.still(d));
    }

private:
    static constexpr int songLoop = 1, wholeSong = 2, firstSection = 3, newTrack = 1, firstTrack = 2;

    template <typename Id>
    static int indexIn(const std::vector<Id>& ids, const Id& wanted, int first, int otherwise) {
        const auto found = std::find(ids.begin(), ids.end(), wanted);
        return found == ids.end() ? otherwise : first + static_cast<int>(found - ids.begin());
    }
    // Leaves an unchanged list alone, so an open menu is not disturbed.
    static void fill(juce::ComboBox& box, const juce::StringArray& names, juce::StringArray& shown, int selected) {
        if (names != shown) {
            box.clear(juce::dontSendNotification);
            box.addItemList(names, 1);
            shown = names;
        }
        box.setSelectedId(selected, juce::dontSendNotification);
    }
    std::pair<std::int64_t, std::int64_t> chosenRange() const {
        const auto& song = controller.timeline();
        if (range.getSelectedId() == wholeSong) return {0, song.length()};
        if (range.getSelectedId() == songLoop) return {song.loopStart, song.loopEnd};
        const auto* section = song.findSection(chosenSection);
        return section == nullptr ? std::pair<std::int64_t, std::int64_t>{0, 0} : std::pair{section->start, section->end};
    }
    void start(bool replace) {
        refresh();
        if (!add.isEnabled()) return;
        if (replace) ++takeNumber;
        const auto wanted = settings();
        const auto target = replace ? std::optional<TrackId>{placed.track} : chosenTrack;
        const auto& d = controller.document();
        const int row = target ? d.trackSlot(*target, TrackRole::session) : -1;
        const bool emptyKit = !target || (row >= 0 && playsSynthSound(d.tracks[static_cast<std::size_t>(row)])
                                          && !hasPadSounds(d.tracks[static_cast<std::size_t>(row)]));
        if (wanted.player != Player::drums || !emptyKit) { finish(wanted, {}, replace, {}); return; }
        // A new drum kit needs its sounds, which are read off the message thread.
        KitSounds kit;
        kit.pads = kitFor(wanted.style);
        for (const auto& pad : kit.pads) kit.files.push_back(kitFile(starter, pad));
        const juce::String noSounds = " The Starter Pack's drum sounds could not be loaded, so the track's pads are empty.";
        if (controller.isBusy() || !std::all_of(kit.files.begin(), kit.files.end(), [](const juce::File& f) { return f.existsAsFile(); })) {
            finish(wanted, {}, replace, noSounds);
            return;
        }
        loading = true;
        status.setText("Loading the drum sounds...", juce::dontSendNotification);
        juce::Component::SafePointer<Panel> safe(this);
        const auto files = kit.files;
        controller.decodeRackSamples(files, [safe, wanted, replace, kit = std::move(kit), noSounds](const std::vector<AudioClipImportResult>& results) mutable {
            if (safe == nullptr) return;
            safe->loading = false;
            for (const auto& r : results) if (r.clip) kit.clips.push_back(r.clip);
            safe->finish(wanted, kit, replace, kit.complete() ? juce::String() : noSounds);
        });
        refresh();
    }
    void finish(const Settings& wanted, const KitSounds& kit, bool replace, const juce::String& note) {
        const auto [from, to] = chosenRange();
        const auto error = blocked && blocked() ? juce::String("Wait for the save, import or export to finish first.")
                                                : place(controller, from, to, wanted, chosenTrack, kit, replace, placed, chosenFollow, keepFollowing.getToggleState());
        if (error.isEmpty() && changed) changed();
        refresh();
        if (error.isNotEmpty()) { status.setText(error, juce::dontSendNotification); return; }
        const auto& d = controller.document();
        const int row = d.trackSlot(placed.track, TrackRole::session);
        status.setText((replace ? "Take " + juce::String(wanted.take) + " is on \"" : juce::String("Added to \""))
                           + (row >= 0 ? d.tracks[static_cast<std::size_t>(row)].name : juce::String()) + "\"." + note, juce::dontSendNotification);
    }
    void timerCallback() override { refresh(); }

    ProjectController& controller;
    std::function<void()> changed;
    juce::File starter;
    std::uint32_t scope{}, takeNumber{1}, chosenSection{};
    std::optional<TrackId> chosenTrack, chosenFollow;
    std::vector<std::uint32_t> sections;
    std::vector<TrackId> tracks;
    juce::StringArray shownRanges, shownTracks, shownFollows;
    Placed placed;
    bool loading{};
    juce::Label playerLabel, styleLabel, rangeLabel, trackLabel, followLabel, busynessLabel, loudnessLabel, swingLabel, fillsLabel, status;
    juce::ComboBox player, style, range, track, follow, fills;
    juce::Slider busyness, loudness, swing;
    juce::ToggleButton keepFollowing{"Keep following the chords"};
    juce::TextButton add{"Add to Song"}, take{"Another take"};
};

} // namespace alien::session_player
