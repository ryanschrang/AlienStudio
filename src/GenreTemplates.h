#pragma once
// REQ-37: genre starter templates, built rather than shipped as project files. Each is a new project of eight looped
// bars: drums, bass and chords from the Session Players, an empty track to record on, and a separate guide track that
// plays on a built-in sound, to be muted or deleted. Message thread only.
#include "SessionPlayersPanel.h"

namespace alien::genre {

enum class Genre { edm, pop, rock, punk };

namespace detail {
struct Spec {
    double bpm;
    session_player::Style style;
    int busyness;
    std::array<std::pair<int, ChordType>, 4> chords;   // two bars each
    const char* recording;
    const char* guide;
    const char* guideSound;
};
inline Spec spec(Genre genre) {
    constexpr auto M = ChordType::major;
    constexpr auto m = ChordType::minor;
    using session_player::Style;
    switch (genre) {
    case Genre::edm: return {128.0, Style::house, 50, {{{9, m}, {5, M}, {0, M}, {7, M}}}, "Vocals", "Vocal guide", "Square Lead"};
    case Genre::pop: return {104.0, Style::pop, 50, {{{0, M}, {7, M}, {9, m}, {5, M}}}, "Vocals", "Vocal guide", "Square Lead"};
    case Genre::rock: return {115.0, Style::rock, 50, {{{4, M}, {2, M}, {9, M}, {4, M}}}, "Guitar", "Guitar guide", "Nylon Guitar"};
    case Genre::punk: return {170.0, Style::rock, 90, {{{7, M}, {2, M}, {4, m}, {0, M}}}, "Guitar", "Guitar guide", "Nylon Guitar"};
    }
    return {};
}

// A vocal guide holds chord tones; a guitar guide strums the chord on each beat (each half beat for punk).
inline std::vector<session_player::Note> guideNotes(Genre genre, const Spec& s) {
    constexpr auto beat = timeline::ticksPerBeat;
    constexpr auto bar = timeline::ticksPerBar;
    std::vector<session_player::Note> notes;
    for (int b = 0; b < 8; ++b) {
        const auto [root, quality] = s.chords[static_cast<std::size_t>(b / 2)];
        const int third = quality == ChordType::minor ? 3 : 4;
        const std::int64_t at = b * bar;
        if (genre == Genre::edm || genre == Genre::pop) {
            const int base = 60 + root;
            notes.push_back({at, 2 * beat, base, 0.7f});
            notes.push_back({at + 2 * beat, beat, base + 7, 0.65f});
            notes.push_back({at + 3 * beat, beat, base + third, 0.6f});
            continue;
        }
        const std::int64_t step = genre == Genre::punk ? beat / 2 : beat;
        const int base = 48 + root;
        for (std::int64_t offset = 0; offset < bar; offset += step)
            for (const int above : {0, 7, 12 + third})
                notes.push_back({at + offset, step * 3 / 4, base + above, offset % beat == 0 ? 0.65f : 0.5f});
    }
    return notes;
}

inline int preset(const char* name) {
    for (std::size_t i = 0; i < alien::presetNames.size(); ++i)
        if (std::string_view(alien::presetNames[i]) == name) return static_cast<int>(i);
    return 0;
}

// Fills a new project. Returns why not, or nothing.
inline juce::String build(ProjectController& controller, Genre genre, const session_player::KitSounds& kit) {
    namespace sp = session_player;
    const auto s = spec(genre);
    constexpr auto bar = timeline::ticksPerBar;
    constexpr auto end = 8 * bar;
    controller.newProject();
    const auto& d = controller.document();
    const int defaultTracks = d.trackCount();
    command::CommandEngine engine(controller);
    std::vector<command::Command> setup{command::SetTempo{s.bpm}, command::SetSongLength{8}, command::SetSongLoop{0, end, true}};
    for (int i = 0; i < 4; ++i) {
        const auto [root, quality] = s.chords[static_cast<std::size_t>(i)];
        setup.push_back(command::AddSongChord{2 * i * bar, 2 * (i + 1) * bar, root, quality});
    }
    if (const auto result = engine.batch(setup, "Genre template"); !result.ok) return result.error;

    for (const auto player : {sp::Player::drums, sp::Player::bass, sp::Player::keys}) {
        sp::Settings settings;
        settings.player = player;
        settings.style = s.style;
        settings.busyness = s.busyness;
        settings.fillEvery = 8;
        sp::Placed placed;
        const auto error = sp::place(controller, 0, end, settings, std::nullopt, player == sp::Player::drums ? kit : sp::KitSounds{},
                                     false, placed, std::nullopt, true);
        if (error.isNotEmpty()) return error;
    }

    const int chords = d.trackCount() - 1, recording = chords + 1, guide = chords + 2;
    auto pasted = std::make_shared<song_clip::Pasted>();
    const auto parts = sp::pieces(d.timeline, 0, end, guideNotes(genre, s));
    for (std::size_t i = 0; i < parts.size(); ++i) {
        timeline::Region region;
        region.id = static_cast<std::uint32_t>(i + 1);
        region.row = guide;
        region.source = -1;
        region.start = parts[i].start;
        region.length = parts[i].length;
        region.clip = i + 1;
        pasted->placements[region.clip] = {std::make_shared<const PianoRollPattern>(parts[i].pattern), juce::String(s.guide)};
        pasted->clips.regions.push_back(region);
    }
    std::vector<command::Command> finish{command::RenameTrack{chords, "Chords"}, command::CreateTrack{}, command::RenameTrack{recording, s.recording},
        command::CreateTrack{}, command::RenameTrack{guide, s.guide}, command::SetTrackSound{guide, preset(s.guideSound), false},
        command::SetTrackVolume{guide, 0.6}, command::PasteSongClips{pasted, 0, 0}};
    for (int i = 0; i < defaultTracks; ++i) finish.push_back(command::DeleteTrack{0});
    if (const auto result = engine.batch(finish, "Genre template"); !result.ok) return result.error;
    controller.adoptAsNewProject();
    return {};
}
} // namespace detail

// Loads the drum sounds off the message thread, then replaces the project. `done` gets what went wrong or what is
// missing, or nothing. The caller has already asked about unsaved work.
inline void start(ProjectController& controller, Genre genre, const juce::File& starterPackFolder,
                  std::function<void(juce::String)> done) {
    namespace sp = session_player;
    if (controller.isBusy() || controller.isRecording()) { done("Wait for the save, import, export or recording to finish first."); return; }
    sp::KitSounds kit;
    kit.pads = sp::kitFor(detail::spec(genre).style);
    for (const auto& pad : kit.pads) kit.files.push_back(sp::kitFile(starterPackFolder, pad));
    const juce::String noSounds = "The Starter Pack's drum sounds could not be loaded, so the drum pads are empty.";
    const auto finish = [&controller, genre, noSounds](const sp::KitSounds& sounds, const std::function<void(juce::String)>& then) {
        const auto error = detail::build(controller, genre, sounds);
        then(error.isNotEmpty() ? error : sounds.complete() ? juce::String() : noSounds);
    };
    if (!std::all_of(kit.files.begin(), kit.files.end(), [](const juce::File& f) { return f.existsAsFile(); })) {
        finish({}, done);
        return;
    }
    const auto files = kit.files;
    controller.decodeRackSamples(files, [kit = std::move(kit), finish, done = std::move(done)](const std::vector<AudioClipImportResult>& results) mutable {
        for (const auto& r : results) if (r.clip) kit.clips.push_back(r.clip);
        finish(kit, done);
    });
}
} // namespace alien::genre
