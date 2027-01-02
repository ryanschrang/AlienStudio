#pragma once
#include "AssistantSketchHost.h"

// AI-01: the assistant's offline melody, bass, synth sound and song layout help. The rules first, then each kind of
// suggestion on a real project: nothing changes before Apply, and Apply is one Undo step.
static void assistantSketchTests() {
    using namespace alien;
    namespace sk = sketch;
    constexpr auto bar = timeline::ticksPerBar;

    // Words.
    require(sk::wishes("a busy house bass, lower").style == session_player::Style::house, "the style is heard");
    require(sk::wishes("a busy house bass, lower").busyness > 50 && sk::wishes("a busy house bass, lower").octave == -1, "busy and low");
    require(sk::wishes("simple hip hop").style == session_player::Style::hipHop && sk::wishes("simple hip hop").busyness < 50, "hip hop in two words");
    require(sk::formFor("make a dance arrangement") == sk::Form::dance && sk::formFor("a song") == sk::Form::song, "the form is heard");

    // Sound words.
    const auto pad = presets[5];
    require(sk::tweak(pad, "make this pad brighter").patch.cutoff > pad.cutoff, "brighter opens the filter");
    require(sk::tweak(pad, "much darker please").patch.cutoff < sk::tweak(pad, "a bit darker").patch.cutoff, "much and a bit differ");
    require(sk::tweak(pad, "less bright").patch.cutoff < pad.cutoff, "less bright is darker");
    require(sk::tweak(pad, "pluckier").patch.sustain < pad.sustain, "pluckier lets go");
    require(sk::tweak(pad, "a warm pad").changed.isEmpty(), "a plain description is not a change");
    const auto named = [](int i) { return juce::String(presetNames[static_cast<std::size_t>(i)]); };
    const auto pads = sk::suggestSounds("a dark slow pad");
    require(!pads.empty(), "pads are found");
    for (const auto i : pads) require(named(i).contains("Pad"), "only pads are offered for a pad");
    for (const auto i : sk::suggestSounds("something bright")) require(presets[static_cast<std::size_t>(i)].waveform != Waveform::drum, "no drums unasked");

    // A melody: repeatable, inside the range, on the chord at each beat, ending on a root.
    timeline::Timeline song;
    song.lengthBars = 16;
    const std::array<int, 4> roots{0, 9, 5, 7};
    for (int i = 0; i < 4; ++i) song.chords.push_back({static_cast<std::uint32_t>(i + 1), i * bar, (i + 1) * bar, roots[static_cast<std::size_t>(i)],
                                                      i == 1 ? ChordType::minor : ChordType::major});
    const ProjectMusicalScale cMajor{true, 0, ScaleType::major};
    const auto tune = sk::melody(song, 0, 4 * bar, cMajor, {}, 1);
    require(tune.size() > 8, "there are notes");
    require(tune == sk::melody(song, 0, 4 * bar, cMajor, {}, 1), "the same take is the same tune");
    require(!(tune == sk::melody(song, 0, 4 * bar, cMajor, {}, 2)), "another take differs");
    const int white = (1 << 0) | (1 << 2) | (1 << 4) | (1 << 5) | (1 << 7) | (1 << 9) | (1 << 11);
    for (const auto& n : tune) require(n.pitch >= 60 && n.pitch <= 79 && ((white >> (n.pitch % 12)) & 1) != 0 && n.start + n.length <= 4 * bar, "in key and range");
    require(tune.back().pitch % 12 == 7, "the phrase ends on the last chord's root");
    require(sk::melody(song, 8 * bar, 12 * bar, cMajor, {}, 1).empty(), "no chords, no tune");

    // On a project.
    ToneEngine engine; ProjectController c(engine);
    command::CommandEngine commands(c);
    const auto tracksBefore = c.document().trackCount();
    sk::Query query;
    query.what = sk::What::melody;
    require(!sk::propose(c, query).ok() && sk::propose(c, query).error.contains("chord"), "a melody needs chords");
    std::vector<command::Command> chords;
    for (const auto& ch : song.chords) chords.push_back(command::AddSongChord{ch.start, ch.end, ch.root, ch.quality});
    chords.push_back(command::SetSongLoop{0, 4 * bar, true});
    require(commands.batch(chords, "Set up").ok, "chords and loop set up");

    for (const auto what : {sk::What::melody, sk::What::bass}) {
        query.what = what;
        const auto proposal = sk::propose(c, query);
        require(proposal.ok(), proposal.error.toRawUTF8());
        require(c.document().trackCount() == tracksBefore, "suggesting changes nothing");
        require(sk::apply(c, proposal).isEmpty(), "the part is applied");
        require(c.document().trackCount() == tracksBefore + 1 && !c.timeline().regions.empty(), "a new track with a clip");
        require(commands.undo() && c.document().trackCount() == tracksBefore && c.timeline().regions.empty(), "one Undo removes it");
    }

    // Sound: a change to what the track plays, then a suggested preset.
    query.what = sk::What::sound;
    query.track = c.document().trackId(TrackRole::session, 0);
    require(commands.execute(command::SetTrackSound{0, 5, false}).ok, "a pad on the first track");
    query.request = "brighter";
    auto proposal = sk::propose(c, query);
    require(proposal.ok() && proposal.text.contains("Cutoff") && sk::apply(c, proposal).isEmpty(), "the change is applied");
    require(c.document().tracks[0].settings.usesCustomPatch && c.document().tracks[0].settings.customPatch.cutoff > presets[5].cutoff, "brighter than the preset");
    require(commands.undo() && !c.document().tracks[0].settings.usesCustomPatch, "undone in one step");
    query.request = "a deep bass";
    proposal = sk::propose(c, query);
    require(proposal.ok() && sk::apply(c, proposal).isEmpty() && named(c.document().tracks[0].settings.preset).contains("Bass"), "a bass is chosen");
    require(commands.execute(command::SetTrackSound{0, 0, true}).ok && !sk::propose(c, query).ok(), "a drum kit is left alone");
    require(commands.execute(command::SetTrackSound{0, 5, false}).ok, "back to a synth");

    // Song layout from a loop with drums, bass and chords.
    query.what = sk::What::layout;
    query.request = "a short one";
    require(!sk::propose(c, query).ok(), "nothing to build from yet");
    ProjectController band(engine);
    command::CommandEngine bandCommands(band);
    require(bandCommands.batch(chords, "Set up").ok, "chords on a fresh project");
    require(session_player::addBacking(band, {}, band.timeline(), 0, 4 * bar, {}).isEmpty(), "a backing to lay out");
    const auto regionsBefore = band.timeline().regions.size();
    const auto layout = sk::propose(band, query);
    require(layout.ok() && layout.text.contains("Chorus"), layout.error.toRawUTF8());
    require(sk::apply(band, layout).isEmpty(), "the layout is applied");
    require(band.timeline().sections.size() == 4 && band.timeline().chords.size() == 16 && band.timeline().regions.size() > regionsBefore, "four sections with their chords and clips");
    require(std::any_of(band.timeline().regions.begin(), band.timeline().regions.end(), [&](const auto& r) { return r.start < 4 * bar && r.muted; }), "the intro mutes the drums");
    require(band.timeline().loopEnd == 16 * bar, "the loop covers the layout");
    require(!sk::propose(band, query).ok(), "a laid out song is not laid out again");
    require(bandCommands.undo() && band.timeline().sections.empty() && band.timeline().regions.size() == regionsBefore && band.timeline().chords.size() == 4, "one Undo removes the layout");

    // The window: nothing to apply until something was suggested, and Apply writes it.
    ProjectController shownOn(engine);
    command::CommandEngine shownCommands(shownOn);
    require(shownCommands.batch(chords, "Set up").ok, "chords for the window");
    int refreshed = 0;
    sk::Panel panel(shownOn, [&] { ++refreshed; });
    const auto child = [&](const char* name) -> juce::Component* {
        for (auto* component : panel.getChildren()) if (component->getName() == name) return component;
        require(false, name);
        return nullptr;
    };
    const auto button = [&](const char* name) { return dynamic_cast<juce::Button*>(child(name)); };
    require(!button("Apply suggestion")->isEnabled(), "nothing to apply yet");
    button("Suggest")->triggerClick(); pump(30);
    require(button("Apply suggestion")->isEnabled() && shownOn.timeline().regions.empty(), "suggested, not applied");
    button("Apply suggestion")->triggerClick(); pump(30);
    require(refreshed == 1 && !shownOn.timeline().regions.empty() && !button("Apply suggestion")->isEnabled(), "applied once");

    // Requests in plain words: a change is offered, then made as one Undo step.
    ProjectController asked(engine);
    command::CommandEngine askedCommands(asked);
    query = {};
    query.what = sk::What::ask;
    query.request = "set the tempo to 96";
    proposal = sk::propose(asked, query);
    require(proposal.ok() && asked.document().bpm != 96.0, proposal.error.toRawUTF8());
    require(sk::apply(asked, proposal).isEmpty() && asked.document().bpm == 96.0, "the tempo is set");
    require(!sk::propose(asked, query).ok(), "already that way");
    require(askedCommands.undo() && asked.document().bpm != 96.0, "one Undo");
    query.request = "add a track called Strings";
    proposal = sk::propose(asked, query);
    const auto rows = asked.document().trackCount();
    require(proposal.ok() && sk::apply(asked, proposal).isEmpty() && asked.document().trackCount() == rows + 1
            && juce::String(asked.document().tracks.back().name) == "Strings", "a named track");
    require(askedCommands.undo() && asked.document().trackCount() == rows, "the track and its name go together");
    query.request = "what is the tempo?";
    proposal = sk::propose(asked, query);
    require(!proposal.ok() && proposal.error.isEmpty() && proposal.text.contains("BPM"), "a question is only answered");

    // A menu command named in words runs only through Apply.
    sk::App app;
    int ran = 0;
    app.commands = [] { return std::vector<palette::Entry>{{7, "Export song...", "File", "Ctrl+E", true}, {8, "Mixer", "View", "", true}}; };
    app.run = [&](int number) { ran = number; return true; };
    query.request = "how do I export the song";
    proposal = sk::propose(asked, query, app);
    require(proposal.ok() && proposal.appCommand == 7 && proposal.text.contains("File") && proposal.text.contains("Ctrl+E") && ran == 0, "where it is");
    query.request = "make me a sandwich";
    require(!sk::propose(asked, query, app).ok() && sk::propose(asked, query, app).error.isNotEmpty(), "nothing matches");

    // Mixing help, and hearing it without changing the project.
    require(askedCommands.execute(command::SetTrackPan{0, 0.8}).ok && askedCommands.execute(command::RenameTrack{0, "Bass"}).ok, "a bass off centre");
    query.what = sk::What::mix;
    proposal = sk::propose(asked, query);
    require(proposal.ok() && proposal.text.contains("Bass"), proposal.error.toRawUTF8());
    const auto unsaved = asked.isDirty();
    const auto pan = asked.document().tracks[0].settings.pan;
    auto preview = askedCommands.preview(proposal.commands);
    require(preview.ok && asked.audition(preview.after) && asked.auditioning(), "heard");
    require(engine.tracks[0].pan.load() == 0.0f, "the engine plays the suggestion");
    require(asked.document().tracks[0].settings.pan == pan && asked.isDirty() == unsaved, "the project is as it was");
    asked.endAudition();
    require(!asked.auditioning() && engine.tracks[0].pan.load() == pan, "the engine is put back");
    require(asked.audition(preview.after) && askedCommands.execute(command::SetTrackPan{0, 0.5}).ok && !asked.auditioning()
            && engine.tracks[0].pan.load() == 0.5f && askedCommands.undo(), "an edit ends it");
    // A part on a new track can be heard the same way.
    query.what = sk::What::melody;
    require(askedCommands.batch(chords, "Set up").ok, "chords to play over");
    proposal = sk::propose(asked, query);
    preview = askedCommands.preview(proposal.commands);
    const auto clips = asked.timeline().regions.size();
    require(preview.ok && asked.audition(preview.after), "a melody is heard");
    asked.endAudition();
    require(asked.document().trackCount() == rows && asked.timeline().regions.size() == clips, "and leaves nothing behind");

    // The window's Hear it button: on, off, and off by itself when Apply is pressed.
    ProjectController heard(engine);
    command::CommandEngine heardCommands(heard);
    require(heardCommands.batch(chords, "Set up").ok, "chords for the window");
    int started = 0, stopped = 0;
    sk::App transport;
    transport.play = [&](std::int64_t) { ++started; };
    transport.stop = [&] { ++stopped; };
    sk::Panel listening(heard, [] {}, {}, transport);
    const auto of = [&](const char* name) -> juce::Button* {
        for (auto* component : listening.getChildren()) if (component->getName() == name) return dynamic_cast<juce::Button*>(component);
        require(false, name);
        return nullptr;
    };
    require(!of("Hear suggestion")->isEnabled(), "nothing to hear yet");
    of("Suggest")->triggerClick(); pump(30);
    of("Hear suggestion")->triggerClick(); pump(30);
    require(heard.auditioning() && started == 1 && heard.timeline().regions.empty(), "playing, not applied");
    of("Hear suggestion")->triggerClick(); pump(30);
    require(!heard.auditioning() && stopped == 1, "stopped");
    of("Hear suggestion")->triggerClick(); pump(30);
    of("Apply suggestion")->triggerClick(); pump(30);
    require(!heard.auditioning() && stopped == 2 && !heard.timeline().regions.empty(), "Apply stops it first");
}
