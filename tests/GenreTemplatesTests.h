#pragma once
#include "GenreTemplates.h"
#include "SessionPlayersPanelTests.h"

// REQ-37: a genre template is a new project that plays on the first press.
namespace genretemplatetests {
using namespace alien;

static void all() {
    constexpr auto bar = timeline::ticksPerBar;
    const juce::File pack(ALIEN_STARTER_PACK_DIR);
    struct Expected { genre::Genre genre; double bpm; const char* recording; const char* guide; };
    const std::array<Expected, 4> expected{{{genre::Genre::edm, 128.0, "Vocals", "Vocal guide"}, {genre::Genre::pop, 104.0, "Vocals", "Vocal guide"},
        {genre::Genre::rock, 115.0, "Guitar", "Guitar guide"}, {genre::Genre::punk, 170.0, "Guitar", "Guitar guide"}}};
    for (const auto& e : expected) {
        ToneEngine engine;
        ProjectController c(engine);
        juce::String result = "not finished";
        double shownBpm = 0.0;   // what the window reads when it last refreshes
        int shownBars = 0;
        c.onDocumentReplaced = [&] { shownBpm = c.document().bpm; shownBars = c.document().timeline.lengthBars; };
        genre::start(c, e.genre, pack, [&](juce::String note) { result = note; });
        for (int i = 0; i < 300 && result == "not finished"; ++i) pump(20);
        require(result.isEmpty(), "the template is built with no note");
        require(shownBpm == e.bpm && shownBars == 8, "the window is refreshed after the template is filled");
        const auto& d = c.document();
        require(d.bpm == e.bpm && d.timeline.lengthBars == 8 && d.timeline.loopEnabled && d.timeline.loopEnd == 8 * bar, "tempo, length and loop");
        require(d.timeline.chords.size() == 4, "four chords on the chord track");
        juce::StringArray names;
        for (const auto& t : d.tracks) names.add(t.name);
        require(names == juce::StringArray{"Drums", "Bass", "Chords", e.recording, e.guide}, "five named tracks and no others");
        for (int row = 0; row < d.trackCount(); ++row) {
            int clips = 0;
            for (const auto& r : d.timeline.regions) {
                if (r.row != row) continue;
                ++clips;
                require(r.end() <= 8 * bar && !d.placementContent(r).notes().notes.empty(), "a clip has notes inside the loop");
            }
            require((clips == 0) == (row == 3), "every track plays except the recording track");
        }
        require(d.tracks[0].settings.instrument == 1 && d.tracks[0].drumAssets[0] && d.tracks[0].drumAssets[2], "the drums have their sounds");
        require(!c.isDirty() && !c.canUndo() && c.currentFile() == juce::File{}, "it opens clean and untitled");
    }
    ToneEngine engine;
    ProjectController c(engine);
    juce::String result = "not finished";
    genre::start(c, genre::Genre::pop, juce::File::getSpecialLocation(juce::File::tempDirectory).getChildFile("no-such-pack"),
                 [&](juce::String note) { result = note; });
    require(result.contains("Starter Pack") && c.document().tracks.size() == 5, "without the Starter Pack it still opens and says so");
}
} // namespace genretemplatetests
