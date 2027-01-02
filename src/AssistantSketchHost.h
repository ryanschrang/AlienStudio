#pragma once
// AI-01: the assistant's offline window (melody, bass, synth sound, song layout, mixing, and requests in plain words)
// and the commands behind it. Suggest says what would change; Hear it plays it without changing the project; nothing
// changes until Apply, which is one Undo step. Everything is worked out on this computer (AssistantSketch.h,
// AssistantAsk.h). Message thread only.
#include "AssistantAsk.h"
#include "AssistantSketch.h"
#include "CommandPaletteSearch.h"
#include "ChordDetect.h"
#include "CommandEngine.h"
#include "SessionPlayersPanel.h"
#include "StudioTheme.h"
#include "UiLocale.h"
#include <juce_gui_basics/juce_gui_basics.h>

namespace alien::sketch {

enum class What { melody, bass, sound, layout, ask, mix };
struct Query {
    What what{What::melody};
    juce::String request;
    std::uint32_t take{1};
    std::uint32_t section{};      // melody and bass: 0 is the Song loop
    std::optional<TrackId> track;   // sound
};
struct Proposal {
    juce::String error, text, label;   // `error`: why there is nothing to apply
    std::vector<command::Command> commands;
    int appCommand{};   // a menu command to run instead (the command palette's number)
    bool ok() const noexcept { return error.isEmpty() && (!commands.empty() || appCommand != 0); }
};
// The app around the window. Any may be left empty; what needs it then does not happen.
struct App {
    std::function<std::vector<palette::Entry>()> commands;   // the command palette's rows
    std::function<bool(int)> run;
    std::function<void(std::int64_t from)> play;             // starts the Song there
    std::function<void()> stop;                              // puts the transport back as `play` found it
    std::function<bool()> playing;
    std::function<void(int row, int note, float velocity)> note;   // velocity 0 releases it
};

namespace detail {
inline Proposal refuse(juce::String why) { Proposal p; p.error = std::move(why); return p; }

inline juce::String barsText(const timeline::Timeline& song, std::int64_t from, std::int64_t to) {
    const auto map = song.meterMap();
    const auto first = map.barAt(static_cast<double>(from)).index + 1, last = map.barAt(static_cast<double>(std::max(from, to - 1))).index + 1;
    return first == last ? "bar " + juce::String(static_cast<juce::int64>(first))
                         : "bars " + juce::String(static_cast<juce::int64>(first)) + " to " + juce::String(static_cast<juce::int64>(last));
}

inline Proposal part(const ProjectController& controller, const Query& query) {
    const auto& d = controller.document();
    const auto& song = d.timeline;
    auto from = song.loopStart, to = song.loopEnd;
    if (query.section != 0) {
        const auto* section = song.findSection(query.section);
        if (section == nullptr) return refuse("That section is no longer in the Song.");
        from = section->start; to = section->end;
    }
    to = std::min(to, song.length());
    if (to <= from) return refuse("That part of the Song is no longer there.");
    if (!d.canAddTrack()) return refuse("There is no free track for the new part.");
    if (song.chordsOverlapping(from, to).empty()) return refuse("There are no chords there. Add some to the chord track first (the chord assistant can).");

    const bool bass = query.what == What::bass;
    const auto wish = wishes(query.request);
    session_player::Settings settings;
    settings.player = bass ? session_player::Player::bass : session_player::Player::keys;   // keys: only names the clips
    settings.style = wish.style;
    settings.busyness = wish.busyness;
    settings.swing = session_player::usualSwing(wish.style);
    settings.take = query.take;
    std::vector<session_player::Note> notes;
    if (bass) {
        notes = session_player::perform(song, from, to, settings);
        for (auto& n : notes)
            if (wish.octave > 0) n.pitch = std::min(127, n.pitch + 12);
    } else notes = melody(song, from, to, d.musicalScale, wish, query.take);
    const auto parts = session_player::pieces(song, from, to, notes);
    if (parts.empty()) return refuse("There is nothing to play there.");

    const juce::String name = bass ? "Assistant bass" : "Assistant melody";
    const int row = d.trackCount();
    int preset = bass ? session_player::soundPreset(session_player::Player::bass, wish.style) : -1;
    for (const auto i : suggestSounds(bass ? "bass" : "lead " + query.request, 1))
        if (preset < 0) preset = i;
    preset = std::max(0, preset);
    std::optional<session_player::Part> kept;
    if (bass) kept = session_player::Part{settings, std::nullopt, from, to, {}};   // follows the chords, as a Session Player's does
    auto pasted = session_player::pastedPart(parts, settings, row, from, std::move(kept));
    for (auto& [id, clip] : pasted->placements) clip.second = name;

    Proposal p;
    p.label = bass ? "Add assistant bass line" : "Add assistant melody";
    p.commands = {command::CreateTrack{}, command::RenameTrack{row, name}, command::SetTrackSound{row, preset, false},
                  command::PasteSongClips{pasted, from, 0}};
    p.text = juce::String(bass ? "A bass line" : "A melody") + " in " + barsText(song, from, to) + ": " + juce::String(static_cast<int>(notes.size()))
        + " notes on a new track, playing " + presetNames[static_cast<std::size_t>(preset)] + ".\nStyle " + session_player::styleNames[static_cast<std::size_t>(wish.style)]
        + ", " + (wish.busyness > 50 ? "busy" : wish.busyness < 50 ? "simple" : "medium") + ". It follows the chord track.";
    return p;
}

inline Proposal sound(const ProjectController& controller, const Query& query) {
    const auto& d = controller.document();
    const int row = query.track ? d.trackSlot(*query.track, TrackRole::session) : -1;
    if (row < 0) return refuse("Choose a track first.");
    const auto& track = d.tracks[static_cast<std::size_t>(row)];
    if (track.settings.frozen()) return refuse("Unfreeze that track first.");
    if (track.settings.instrument == 1) return refuse("That is a drum kit track. Choose a synth track.");
    if (track.plugins.instrument.descriptionXml.isNotEmpty() || !track.plugins.layers.empty())
        return refuse("That track plays an instrument plug-in. The assistant only changes the built-in synth.");
    if (query.request.trim().isEmpty()) return refuse("Say what you want, such as \"a warm pad\" or \"make it brighter\".");
    const int base = juce::jlimit(0, presetCount - 1, track.settings.preset);
    const auto before = track.settings.usesCustomPatch ? track.settings.customPatch : presets[static_cast<std::size_t>(base)];
    const auto changed = tweak(before, query.request);
    Proposal p;
    if (!changed.changed.isEmpty()) {
        juce::StringArray lines;
        for (const auto& control : user_synth::controls) {
            const auto was = before.*control.field, now = changed.patch.*control.field;
            if (std::abs(was - now) > 1.0e-9) lines.add(juce::String(control.label) + ": " + juce::String(was, 3) + " to " + juce::String(now, 3));
        }
        if (lines.isEmpty()) return refuse("That sound is already as far that way as it goes.");
        p.label = "Change the sound as asked";
        p.commands = {command::SetTrackUserPatch{row, base, changed.patch}};
        p.text = "Make " + juce::String(track.name) + " " + changed.changed.joinIntoString(", ") + ":\n" + lines.joinIntoString("\n");
        return p;
    }
    const auto choices = suggestSounds(query.request);
    if (choices.empty()) return refuse("No built-in sound fits those words.");
    const auto at = static_cast<std::size_t>((query.take - 1) % choices.size());
    const int preset = choices[at];
    juce::StringArray others;
    for (const auto i : choices)
        if (i != preset) others.add(presetNames[static_cast<std::size_t>(i)]);
    p.label = "Use the suggested sound";
    p.commands = {command::SetTrackSound{row, preset, false}};
    p.text = "Give " + juce::String(track.name) + " the sound " + presetNames[static_cast<std::size_t>(preset)] + "."
        + (others.isEmpty() ? juce::String() : "\nAlso worth trying (Another idea): " + others.joinIntoString(", ") + ".");
    return p;
}

// What a track's part is, from its instrument and the notes of one of its clips.
inline Role roleOf(const ProjectDocument& d, const timeline::Region& region) {
    if (region.isPattern()) return Role::drums;
    const auto& settings = d.tracks[static_cast<std::size_t>(region.row)].settings;
    if (settings.instrument == 1
        || presets[static_cast<std::size_t>(juce::jlimit(0, presetCount - 1, settings.preset))].waveform == Waveform::drum) return Role::drums;
    const auto content = d.placementContent(region);
    if (content.isAudioClip()) return Role::other;
    const auto notes = chord_detect::regionNotes(region, content.notes());
    if (notes.empty()) return Role::other;
    double sum = 0.0;
    int together = 0, most = 0;
    for (const auto& n : notes) {
        sum += n.pitch;
        together = static_cast<int>(std::count_if(notes.begin(), notes.end(), [&](const auto& m) { return m.start == n.start; }));
        most = std::max(most, together);
    }
    if (sum / static_cast<double>(notes.size()) < 52.0) return Role::bass;
    return most >= 3 ? Role::harmony : Role::melody;
}

inline Proposal songLayout(const ProjectController& controller, const Query& query) {
    const auto& d = controller.document();
    const auto& song = d.timeline;
    const auto from = song.loopStart, to = song.loopEnd;
    const auto map = song.meterMap();
    const int firstBar = static_cast<int>(map.barAt(static_cast<double>(from)).index);
    const int bars = static_cast<int>(map.barAt(static_cast<double>(to)).index) - firstBar;
    if (bars < 1 || song.tickOfBar(firstBar) != from || song.tickOfBar(firstBar + bars) != to)
        return refuse("Set the Song loop to whole bars around the idea to build from.");
    for (const auto& change : song.meterChanges)
        if (change.bar > firstBar) return refuse("The time signature changes later in the Song. The layout needs one time signature.");
    for (const auto& s : song.sections)
        if (s.end > from) return refuse("The Song already has sections there. The layout starts from a loop with nothing arranged after it.");
    for (const auto& c : song.chords)
        if (c.end > to || (c.start < from && c.end > from)) return refuse("There are chords beyond the Song loop. The layout needs that space empty.");
    std::vector<std::pair<std::uint32_t, Role>> clips;
    unsigned present = 0;
    for (const auto& r : song.regions) {
        if (r.end() > to || (r.start < from && r.end() > from))
            return refuse("There are clips beyond the Song loop or crossing its ends. The layout needs that space empty.");
        if (r.start < from || r.muted) continue;
        if (!r.isPattern() && (r.row < 0 || r.row >= d.trackCount())) continue;
        const auto role = roleOf(d, r);
        clips.push_back({r.id, role});
        present |= 1u << static_cast<unsigned>(role);
    }
    if (clips.empty()) return refuse("There are no clips in the Song loop to build from.");

    const auto form = formFor(query.request);
    const auto blocks = layout(form);
    const auto length = to - from;
    const int endBar = firstBar + bars * static_cast<int>(blocks.size());
    if (endBar > timeline::maxBars) return refuse("The Song would be too long.");
    Proposal p;
    p.label = "Lay out the song";
    if (endBar > song.lengthBars) p.commands.push_back(command::SetSongLength{endBar});
    constexpr std::array<const char*, 5> roleNames{"drums", "bass", "chords", "melody", "other parts"};
    juce::StringArray lines;
    timeline::Ids muted;
    for (std::size_t i = 0; i < blocks.size(); ++i) {
        const auto& block = blocks[i];
        const auto start = from + length * static_cast<std::int64_t>(i);
        p.commands.push_back(command::AddSongSection{start, start + length, block.name, static_cast<int>(i % 6)});
        timeline::Ids ids;
        for (const auto& [id, role] : clips) {
            if (playsIn(block, role, present)) ids.push_back(id);
            else if (i == 0) muted.push_back(id);
        }
        if (i > 0) {
            p.commands.push_back(command::CopySongClips{ids, length * static_cast<std::int64_t>(i), 0});
            for (const auto& c : song.chords)
                if (c.start >= from && c.end <= to)
                    p.commands.push_back(command::AddSongChord{c.start + (start - from), c.end + (start - from), c.root, c.quality, timeline::newId(), c.shape});
        }
        juce::StringArray playing;
        for (std::size_t r = 0; r < roleNames.size(); ++r)
            if ((present & (1u << r)) != 0 && playsIn(block, static_cast<Role>(r), present)) playing.add(roleNames[r]);
        lines.add(juce::String(block.name) + " (" + barsText(song, start, start + length) + "): " + playing.joinIntoString(", "));
    }
    // After the copies, which are made from these clips while they still sound.
    if (!muted.empty()) p.commands.push_back(command::SetSongClipsMuted{muted, true});
    p.commands.push_back(command::SetSongLoop{from, from + length * static_cast<std::int64_t>(blocks.size()), song.loopEnabled});
    p.text = "Lay out the loop as " + juce::String(static_cast<int>(blocks.size())) + " sections:\n" + lines.joinIntoString("\n")
        + (muted.empty() ? juce::String() : "\nThe parts the first section leaves out are muted there, not deleted.");
    return p;
}
// What the words and the mixing rules see of the project.
inline ask::State stateOf(const ProjectController& controller) {
    const auto& d = controller.document();
    ask::State s;
    for (int row = 0; row < d.trackCount(); ++row) {
        const auto& t = d.tracks[static_cast<std::size_t>(row)];
        const auto& settings = t.settings;
        const juce::String name{t.name};
        const juce::String sound{presetNames[static_cast<std::size_t>(juce::jlimit(0, presetCount - 1, settings.preset))]};
        auto kind = ask::Kind::other;
        if (settings.instrument == 1 || name.containsIgnoreCase("drum") || name.containsIgnoreCase("kick")) kind = ask::Kind::drums;
        else if (name.containsIgnoreCase("bass") || sound.containsIgnoreCase("bass")) kind = ask::Kind::bass;
        for (const auto& region : d.timeline.regions)
            if (kind == ask::Kind::other && region.row == row && !region.muted) {
                const auto role = roleOf(d, region);
                if (role == Role::drums) kind = ask::Kind::drums;
                else if (role == Role::bass) kind = ask::Kind::bass;
            }
        s.tracks.push_back({name, settings.gain, settings.pan, settings.mute, settings.solo, kind});
    }
    s.selected = d.selectedTrack;
    s.master = d.masterGain;
    s.tempo = d.bpm;
    s.bars = d.timeline.lengthBars;
    s.beatsPerBar = d.timeline.meterMap().meterAtBar(0).numerator;
    if (d.musicalScale.defined && d.musicalScale.valid())
        s.key = juce::String(timeline::chordRootName(d.musicalScale.rootPitchClass)) + " "
            + std::array{"major", "natural minor", "harmonic minor", "melodic minor", "Dorian", "Mixolydian", "major pentatonic",
                         "minor pentatonic", "blues", "chromatic"}[static_cast<std::size_t>(d.musicalScale.type)];
    return s;
}

inline std::vector<command::Command> commandsFor(const ProjectDocument& d, const ask::Change& c) {
    using Op = ask::Op;
    const auto& song = d.timeline;
    const bool on = c.value != 0.0;
    switch (c.op) {
    case Op::tempo: return {command::SetTempo{c.value}};
    case Op::volume: return {command::SetTrackVolume{c.track, c.value}};
    case Op::pan: return {command::SetTrackPan{c.track, c.value}};
    case Op::mute: return {command::SetTrackMute{c.track, on}};
    case Op::solo: return {command::SetTrackSolo{c.track, on}};
    case Op::rename: return {command::RenameTrack{c.track, c.text}};
    case Op::addTrack:
        if (c.text.isEmpty()) return {command::CreateTrack{}};
        return {command::CreateTrack{}, command::RenameTrack{d.trackCount(), c.text}};
    case Op::removeTrack: return {command::DeleteTrack{c.track}};
    case Op::master: return {command::SetMasterVolume{c.value}};
    case Op::loop: return {command::SetSongLoop{song.tickOfBar(static_cast<int>(c.value)), song.tickOfBar(static_cast<int>(c.value2)), true}};
    case Op::loopOff: return {command::SetSongLoop{song.loopStart, song.loopEnd, false}};
    case Op::key: return {command::SetProjectScale{static_cast<int>(c.value), static_cast<int>(c.value2)}};
    }
    return {};
}

// A menu command the words name: every word must be in its label or its menu. `take` steps through the matches.
inline Proposal menuCommand(const App& app, const ask::Reply& reply, std::uint32_t take) {
    const auto unknown = refuse("I did not understand that. Try \"mute the drums\", \"set the tempo to 96\", \"what key is this in\", "
                                "or name something from the menus, such as \"export\" or \"mixer\".");
    if (!app.commands || reply.appQuery.isEmpty()) return unknown;
    const auto entries = app.commands();
    juce::StringArray words;
    words.addTokens(reply.appQuery, " ", "");
    std::vector<const palette::Entry*> found;
    for (const auto& match : palette::rank(entries, reply.appQuery, 200)) {
        const auto& e = entries[static_cast<std::size_t>(match.index)];
        const auto text = (e.label + " " + e.group).toLowerCase();
        if (std::all_of(words.begin(), words.end(), [&](const auto& w) { return text.contains(w); })) found.push_back(&e);
        if (found.size() == 5) break;
    }
    if (found.empty()) return unknown;
    const auto& e = *found[static_cast<std::size_t>((take - 1) % found.size())];
    const auto name = e.label.upToLastOccurrenceOf("...", false, false).isNotEmpty() ? e.label.upToLastOccurrenceOf("...", false, false) : e.label;
    Proposal p;
    p.label = name;
    p.text = "\"" + name + "\"" + (e.group.isEmpty() ? juce::String() : " is in the " + e.group + " menu")
        + (e.shortcut.isEmpty() ? juce::String() : " (" + e.shortcut + ")") + ".";
    if (!e.enabled) { p.text << "\nIt is greyed out just now."; return p; }
    p.appCommand = e.id;
    p.text << "\nPress Apply to do it now.";
    if (found.size() > 1) p.text << " Another idea shows the next match.";
    return p;
}

inline Proposal spoken(const ProjectController& controller, const Query& query, const App& app) {
    const auto& d = controller.document();
    const auto state = stateOf(controller);
    const auto reply = query.what == What::mix ? ask::mix(state) : ask::read(query.request, state);
    if (reply.error.isNotEmpty()) return refuse(reply.error);
    if (reply.appQuery.isNotEmpty()) return menuCommand(app, reply, query.take);
    Proposal p;
    p.text = reply.answer;
    if (reply.changes.empty()) return p;
    for (const auto& change : reply.changes) {
        if (change.op == ask::Op::addTrack && !d.canAddTrack()) return refuse("There is no free track.");
        const auto more = commandsFor(d, change);
        p.commands.insert(p.commands.end(), more.begin(), more.end());
    }
    // The project's own checks, before anything is offered.
    const auto preview = command::CommandEngine(const_cast<ProjectController&>(controller)).preview(p.commands);
    if (!preview.ok) return refuse(preview.error);
    if (!preview.changed) return refuse("It is already that way.");
    p.label = query.what == What::mix ? "Apply mixing suggestions" : preview.changes[0];
    if (p.text.isEmpty()) p.text = preview.changes.joinIntoString("\n");
    return p;
}
} // namespace detail

inline Proposal propose(const ProjectController& controller, const Query& query, const App& app = {}) {
    switch (query.what) {
    case What::ask: case What::mix: return detail::spoken(controller, query, app);
    case What::sound: return detail::sound(controller, query);
    case What::layout: return detail::songLayout(controller, query);
    case What::melody: case What::bass: break;
    }
    return detail::part(controller, query);
}

inline juce::String apply(ProjectController& controller, const Proposal& proposal) {
    if (controller.isBusy()) return "Wait for the save, import or export to finish first.";
    if (!controller.canEditMidiClips()) return "Stop recording first.";
    if (!proposal.ok() || proposal.commands.empty()) return proposal.error.isNotEmpty() ? proposal.error : juce::String("There is nothing to change.");
    const auto result = command::CommandEngine(controller).batch(proposal.commands, proposal.label);
    return result.ok ? juce::String() : juce::String(result.error);
}

class Panel final : public juce::Component, private juce::Timer {
public:
    Panel(ProjectController& c, std::function<void()> changedCallback, std::function<bool()> blockedCheck = {}, App appCalls = {})
        : controller(c), changed(std::move(changedCallback)), blocked(std::move(blockedCheck)), app(std::move(appCalls)) {
        using locale::tr;
        using Id = locale::Id;
        what.addItemList({tr(Id::sketchMelody), tr(Id::sketchBass), tr(Id::sketchSound), tr(Id::sketchSong), tr(Id::sketchCommand), tr(Id::sketchMix)}, 1);
        what.setSelectedId(1, juce::dontSendNotification);
        whatLabel.setText(tr(Id::sketchWhat), juce::dontSendNotification);
        askLabel.setText(tr(Id::sketchAsk), juce::dontSendNotification);
        ask.setTextToShowWhenEmpty(tr(Id::sketchHint), ui::colours::textDim);
        ask.setInputRestrictions(200);
        answer.setMultiLine(true);
        answer.setReadOnly(true);
        suggest.setButtonText(tr(Id::sketchSuggest));
        another.setButtonText(tr(Id::sketchAnother));
        applyButton.setButtonText(tr(Id::sketchApply));
        hear.setButtonText(tr(Id::sketchAudition));
        hear.onClick = [this] { toggleAudition(); };
        suggest.getProperties().set("style", "accent");
        const std::initializer_list<std::pair<juce::Component*, const char*>> names{{&what, "Help with"}, {&ask, "Help request"},
            {&range, "Help range"}, {&track, "Help track"}, {&suggest, "Suggest"}, {&another, "Another idea"}, {&applyButton, "Apply suggestion"},
            {&hear, "Hear suggestion"},
            {&answer, "Suggestion"}, {&status, "Help status"}};
        for (const auto& [component, name] : names) { component->setName(name); component->setTitle(name); addAndMakeVisible(component); }
        for (auto* label : {&whatLabel, &askLabel, &whereLabel}) addAndMakeVisible(label);
        status.setMinimumHorizontalScale(1.0f);
        what.onChange = [this] { clear(); refresh(); };
        range.onChange = track.onChange = [this] { clear(); };
        ask.onTextChange = [this] { clear(); };
        ask.onReturnKey = [this] { take = 1; show(); };
        suggest.onClick = [this] { take = 1; show(); };
        another.onClick = [this] { ++take; show(); };
        applyButton.onClick = [this] { commit(); };
        clear();
        refresh();
        setSize(520, 420);
        startTimer(400);   // the Song and its tracks can change while the window is open
    }
    ~Panel() override { stopAudition(); }

    void choose(What chosen) { what.setSelectedId(static_cast<int>(chosen) + 1, juce::sendNotificationSync); }

    void paint(juce::Graphics& g) override { g.fillAll(ui::colours::surface); }
    void resized() override {
        auto area = getLocalBounds().reduced(12);
        const auto line = [&](juce::Label& label, juce::Component& control) {
            auto r = area.removeFromTop(26);
            area.removeFromTop(6);
            label.setBounds(r.removeFromLeft(100));
            control.setBounds(r);
        };
        line(whatLabel, what);
        line(askLabel, ask);
        auto r = area.removeFromTop(26);
        area.removeFromTop(6);
        whereLabel.setBounds(r.removeFromLeft(100));
        range.setBounds(r);
        track.setBounds(r);
        r = area.removeFromTop(28);
        suggest.setBounds(r.removeFromLeft(130)); r.removeFromLeft(6);
        another.setBounds(r.removeFromLeft(130)); r.removeFromLeft(6);
        applyButton.setBounds(r.removeFromLeft(110)); r.removeFromLeft(6);
        hear.setBounds(r);
        area.removeFromTop(6);
        status.setBounds(area.removeFromBottom(36));
        answer.setBounds(area);
    }

    Query query() const {
        Query q;
        q.what = static_cast<What>(what.getSelectedId() - 1);
        q.request = ask.getText();
        q.take = take;
        const int s = range.getSelectedId() - 2;
        if (s >= 0 && s < static_cast<int>(sections.size())) q.section = sections[static_cast<std::size_t>(s)];
        const int t = track.getSelectedId() - 1;
        if (t >= 0 && t < static_cast<int>(tracks.size())) q.track = tracks[static_cast<std::size_t>(t)];
        return q;
    }

private:
    void timerCallback() override {
        refresh();
        if (!auditioning) return;
        if (held >= 0 && juce::Time::getMillisecondCounter() >= releaseAt) release();
        // Something else took the engine back, the transport was stopped, or the project moved on.
        const bool transportStopped = startedSong && app.playing && !app.playing();
        const auto now = propose(controller, query(), app);
        if (!controller.auditioning() || transportStopped || !now.ok() || now.text != shown.text) { stopAudition(); say({}); }
    }

    void release() {
        if (held >= 0 && app.note) app.note(held, heldNote, 0.0f);
        held = -1;
    }
    void stopAudition() {
        if (!auditioning) return;
        auditioning = false;
        release();
        if (startedSong && app.stop) app.stop();
        startedSong = false;
        controller.endAudition();
        hear.setButtonText(locale::tr(locale::Id::sketchAudition));
    }
    void toggleAudition() {
        if (auditioning) { stopAudition(); say({}); return; }
        if (!shown.ok() || shown.commands.empty()) return;
        if (blocked && blocked()) { say("Wait for the save, import or export to finish first."); return; }
        auto preview = command::CommandEngine(controller).preview(shown.commands);
        if (!preview.ok) { say(preview.error); return; }
        auto& song = preview.after.timeline;
        const bool wasPlaying = app.playing && app.playing();
        // Round the part being heard, in the copy only.
        std::int64_t from = song.loopStart, to = song.loopEnd;
        const auto q = query();
        if ((q.what == What::melody || q.what == What::bass) && q.section != 0)
            if (const auto* section = song.findSection(q.section)) { from = section->start; to = section->end; }
        if (to > from) { song.loopStart = from; song.loopEnd = to; song.loopEnabled = true; }
        if (!controller.audition(preview.after)) { say("This cannot be heard before it is applied while the Song has warped or stretched audio, or while recording."); return; }
        auditioning = true;
        hear.setButtonText(locale::tr(locale::Id::sketchStop));
        if (!wasPlaying && app.play && !song.regions.empty()) { app.play(from); startedSong = true; }
        else if (!wasPlaying && app.note && q.what == What::sound && q.track) {
            held = controller.document().trackSlot(*q.track, TrackRole::session);
            heldNote = 60;
            if (held >= 0) app.note(held, heldNote, 0.8f);
            releaseAt = juce::Time::getMillisecondCounter() + 1500;
        }
        say(locale::tr(locale::Id::sketchAuditioning));
    }

    void clear() {
        stopAudition();
        hear.setEnabled(false);
        shown = {};
        answer.setText({}, false);
        say({});
        another.setEnabled(false);
        applyButton.setEnabled(false);
    }
    void say(const juce::String& text) { status.setText(text, juce::dontSendNotification); }
    void show() {
        stopAudition();
        refresh();
        shown = propose(controller, query(), app);
        answer.setText(shown.error.isEmpty() ? shown.text : juce::String(), false);
        say(shown.error);
        another.setEnabled(shown.ok());
        applyButton.setEnabled(shown.ok());
        hear.setEnabled(shown.ok() && !shown.commands.empty());
    }
    void commit() {
        if (!shown.ok()) return;
        if (blocked && blocked()) { say("Wait for the save, import or export to finish first."); return; }
        stopAudition();
        // Worked out again, so that what is applied is what is shown for the Song as it is now.
        const auto now = propose(controller, query(), app);
        if (!now.ok() || now.text != shown.text) {
            show();
            if (shown.ok()) say("The Song changed. Check the suggestion again, then press Apply.");
            return;
        }
        if (now.appCommand != 0) {
            // The command may open a window, close this one or replace the project.
            const juce::Component::SafePointer<Panel> safe(this);
            const bool ran = app.run && app.run(now.appCommand);
            if (safe != nullptr) { clear(); say(ran ? juce::String() : juce::String("That is not available just now.")); }
            return;
        }
        const auto error = apply(controller, now);
        if (error.isNotEmpty()) { say(error); return; }
        if (changed) changed();
        clear();
        refresh();
        say(locale::tr(locale::Id::sketchApplied));
    }

    static void fill(juce::ComboBox& box, const juce::StringArray& names, juce::StringArray& was, int selected) {
        if (names != was) {
            box.clear(juce::dontSendNotification);
            box.addItemList(names, 1);
            was = names;
        }
        box.setSelectedId(selected, juce::dontSendNotification);
    }
    void refresh() {
        const auto& d = controller.document();
        if (d.identityScope != scope) { scope = d.identityScope; chosenSection = 0; chosenTrack.reset(); take = 1; clear(); }
        else {
            const auto q = query();
            if (range.getSelectedId() > 0) chosenSection = q.section;
            if (q.track) chosenTrack = q.track;
        }
        juce::StringArray rangeNames{locale::tr(locale::Id::sketchLoop)}, trackNames;
        int rangeAt = 1, trackAt = 0;
        sections.clear(); tracks.clear();
        for (const auto& s : d.timeline.sections) {
            sections.push_back(s.id);
            rangeNames.add(juce::String::fromUTF8(s.name.c_str()));
            if (s.id == chosenSection) rangeAt = rangeNames.size();
        }
        for (int row = 0; row < d.trackCount(); ++row) {
            tracks.push_back(d.trackId(TrackRole::session, row));
            trackNames.add(juce::String(row + 1) + ". " + d.tracks[static_cast<std::size_t>(row)].name);
            if (chosenTrack == tracks.back() || (!chosenTrack && row == d.selectedTrack)) trackAt = row + 1;
        }
        fill(range, rangeNames, shownRanges, rangeAt);
        fill(track, trackNames, shownTracks, trackAt == 0 && !trackNames.isEmpty() ? 1 : trackAt);
        const auto chosen = static_cast<What>(what.getSelectedId() - 1);
        const bool soundChosen = chosen == What::sound;
        const bool partChosen = chosen == What::melody || chosen == What::bass;
        range.setVisible(partChosen);
        track.setVisible(soundChosen);
        whereLabel.setText(locale::tr(soundChosen ? locale::Id::sketchTrack : locale::Id::sketchRange), juce::dontSendNotification);
        whereLabel.setVisible(partChosen || soundChosen);
        ask.setVisible(chosen != What::mix);
        askLabel.setVisible(chosen != What::mix);
        ask.setTextToShowWhenEmpty(locale::tr(chosen == What::ask ? locale::Id::sketchCommandHint : locale::Id::sketchHint), ui::colours::textDim);

    }

    ProjectController& controller;
    std::function<void()> changed;
    std::function<bool()> blocked;
    App app;
    bool auditioning{}, startedSong{};
    int held{-1}, heldNote{60};
    juce::uint32 releaseAt{};
    juce::ComboBox what, range, track;
    juce::Label whatLabel, askLabel, whereLabel, status;
    juce::TextEditor ask, answer;
    juce::TextButton suggest, another, applyButton, hear;
    Proposal shown;
    std::uint32_t take{1}, scope{}, chosenSection{};
    std::optional<TrackId> chosenTrack;
    std::vector<std::uint32_t> sections;
    std::vector<TrackId> tracks;
    juce::StringArray shownRanges, shownTracks;
};

} // namespace alien::sketch
