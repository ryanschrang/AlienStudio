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
        require(commands.undo().ok && c.document().trackCount() == tracksBefore && c.timeline().regions.empty(), "one Undo removes it");
    }

    // Sound: a change to what the track plays, then a suggested preset.
    query.what = sk::What::sound;
    query.track = c.document().trackId(TrackRole::session, 0);
    require(commands.execute(command::SetTrackSound{0, 5, false}).ok, "a pad on the first track");
    query.request = "brighter";
    auto proposal = sk::propose(c, query);
    require(proposal.ok() && proposal.text.contains("Cutoff") && sk::apply(c, proposal).isEmpty(), "the change is applied");
    require(c.document().tracks[0].settings.usesCustomPatch && c.document().tracks[0].settings.customPatch.cutoff > presets[5].cutoff, "brighter than the preset");
    require(commands.undo().ok && !c.document().tracks[0].settings.usesCustomPatch, "undone in one step");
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
    require(bandCommands.undo().ok && band.timeline().sections.empty() && band.timeline().regions.size() == regionsBefore && band.timeline().chords.size() == 4, "one Undo removes the layout");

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
}
