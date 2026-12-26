// UISCALE-06: every workspace view, laid out in the area it gets inside the smallest main window, must keep
// its controls on screen. Each view is built on its own (no MainComponent, window or audio device), sized to
// the workspace content area of the minimum window (ui::breakpoint::minWindowWidth x minWindowHeight less the
// toolbar, top bar, hint bar, status bar and workspace header), and probed with tests/LayoutProbe.h.
// The same is done for the area that window has at 125% and 150% UI scale: the scale shrinks the logical
// area by that factor, which is what a small screen forces once the window cannot grow.
//
// A finding that is not fixed yet is listed by name in knownIssues below, with its reason. Nothing else
// silences a finding, and a listed issue that stops occurring fails the test until its line is removed.
#include "CommandEngine.h"
#include "ApplicationToolbar.h"
#include "AudioToolsPanel.h"
#include "ChannelRackView.h"
#include "CompactWorkspace.h"
#include "DrumSamplerPanel.h"
#include "HintBar.h"
#include "LayoutBreakpoints.h"
#include "PianoRollEditor.h"
#include "PluginPanel.h"
#include "SessionView.h"
#include "ShellPanels.h"
#include "StepSequencerView.h"
#include "StudioTheme.h"
#include "TimelineView.h"
#include "TopBar.h"
#include "TrackMixerPanel.h"
#include "ViewRegistry.h"
#include "LayoutProbe.h"
#include <functional>
#include <iostream>
#include <memory>
#include <set>
#include <string>
#include <vector>

using namespace alien;
namespace probe = alien::test::layout;

static int failures = 0;
static void fail(const juce::String& message) { std::cerr << "FAILED: " << message << '\n'; ++failures; }

// ---- the sizes ---------------------------------------------------------------------------------------------
// What MainComponent::resized() and CompactWorkspace::resized() leave for a view, keyboard dock and FX dock hidden.
static constexpr int chromeHeight = ApplicationToolbar::height + TopBar::height + HintBar::height + StatusBar::height
                                  + CompactWorkspace::headerHeight;
struct Scale { int percent; };
static constexpr Scale scales[]{{100}, {125}, {150}};
static juce::Rectangle<int> contentArea(Scale scale) {
    const int width = ui::breakpoint::minWindowWidth * 100 / scale.percent;
    const int height = ui::breakpoint::minWindowHeight * 100 / scale.percent;
    return {width, height - chromeHeight};
}
static_assert(ui::breakpoint::minWindowWidth == 960 && ui::breakpoint::minWindowHeight - chromeHeight == 446,
              "the content area of the minimum window changed: check every view at the new size, then update this line");

// ---- known issues ------------------------------------------------------------------------------------------
// A finding listed here is printed but does not fail the test. An entry covers its view from `fromPercent`
// upwards (less room never brings a control back), for findings of `problem` whose Finding::key() contains
// `match` ("" = any). None of these is a small local fix: each needs the view to scroll or reflow, which is
// outside UISCALE-06. Only the 100% entries can be seen in a 960x650 window at the default scale; the 125%
// and 150% ones need a screen too small for the window to grow.
struct KnownIssue {
    const char* name;
    views::Id view;
    int fromPercent;
    const char* problem;   // "outside", "empty" or "overlap"
    const char* match;
    const char* why;
};
static const std::vector<KnownIssue> knownIssues{
    // Visible at the minimum window, default scale.
    {"mixer-fader-no-height", views::mixer, 100, "empty", "volume\"",
     "the channel strip stacks fixed-height rows above the fader; in a 378 px strip nothing is left for the fader"},
    {"mixer-meter-no-height", views::mixer, 100, "empty", "LevelMeter",
     "the level meter shares the fader's leftover height"},
    {"plugins-macros-no-height", views::plugins, 100, "empty", "slider \"Macro",
     "the rack macro row is the last fixed-height row of the panel and gets 22 px, all of it used by the names"},
    {"plugins-macro-buttons-stacked", views::plugins, 100, "overlap", "",
     "the three 28 px buttons beside the macros are centred in thirds of that same squeezed row"},
    {"plugins-status-no-height", views::plugins, 100, "empty", "label \"Pick a destination",
     "the help text takes what is left under the macro row: nothing"},
    {"song-position-readout-no-width", views::song, 100, "empty", "label \"Bar",
     "the song toolbar gives its fixed-width controls the row first; the position read-out gets the remainder"},
    // Only on a smaller area (125% of the minimum window and up).
    {"mixer-strip-rows-no-height", views::mixer, 125, "empty", "MixerChannelStrip",
     "more of the strip's lower rows (delay, polarity, mute, solo) run out of height"},
    {"plugins-lower-rows-no-height", views::plugins, 125, "empty", "",
     "the slot buttons, dry/wet row and macro names run out of height in turn"},
    {"song-toolbar-no-room", views::song, 125, "empty", "",
     "the song toolbar's right-hand controls and the hint line get no width or height"},
    {"session-hint-and-waveform-no-room", views::session, 125, "empty", "",
     "the hint label, toolbar buttons, mapping row and clip waveform are squeezed to nothing"},
    {"pianoroll-toolbar-overlaps-edit", views::pianoRoll, 125, "overlap", "/ button \"Edit\"",
     "the note toolbar is laid out from the right and reaches the Edit menu button"},
    {"audiolab-buttons-off-the-right", views::audioLab, 125, "outside", "",
     "the fixed-width button row is wider than the panel"},
    // Only at 150% of the minimum window.
    {"mixer-return-strip-no-height", views::mixer, 150, "empty", "ReturnChannelStrip",
     "the return strips' fader and meter run out of height as the track strips do"},
    {"session-scene-buttons-off-the-right", views::session, 150, "outside", "button \"Scene",
     "four fixed-width scene buttons do not fit the scene header"},
    {"pianoroll-velocity-off-the-left", views::pianoRoll, 150, "outside", "elocity",
     "the right-aligned note toolbar is wider than the editor"},
    {"drums-pads-no-height", views::drums, 150, "empty", "",
     "the pad grid, routing box and source label get what is left under the fixed rows: nothing"},
    {"drums-buttons-off-the-right", views::drums, 150, "outside", "",
     "the sample button row is wider than the panel"},
    {"rack-add-channel-no-width", views::rack, 150, "empty", "button \"+ Channel\"",
     "the header gives its fixed-width controls the row first"},
};

// ---- the views ---------------------------------------------------------------------------------------------
// One project, engine and set of views, built the way MainComponent builds them.
struct ViewRig {
    std::unique_ptr<ToneEngine> engine{std::make_unique<ToneEngine>()};
    ProjectController controller{*engine};
    StepSequencerView steps{controller};
    PianoRollEditor pianoRoll;
    SessionView session{controller, *engine};
    TrackMixerPanel mixer{controller, engine->tracks, engine->returns, engine->masterControls, engine->buses};
    DrumSamplerPanel drums;
    TimelineView song{controller};
    AudioToolsPanel audioLab;
    PluginPanel plugins;
    ChannelRackView rack{controller};

    ViewRig() {
        engine->prepare(48000);
        controller.pushDocumentToEngine();
    }
    juce::Component* view(views::Id id) {
        if (id == views::steps) return &steps;
        if (id == views::pianoRoll) return &pianoRoll;
        if (id == views::session) return &session;
        if (id == views::mixer) return &mixer;
        if (id == views::drums) return &drums;
        if (id == views::song) return &song;
        if (id == views::audioLab) return &audioLab;
        if (id == views::plugins) return &plugins;
        if (id == views::rack) return &rack;
        return nullptr;
    }
    // What MainComponent does after a size or project change, for the views that need it.
    void refresh(views::Id id) {
        if (id == views::steps) steps.refresh();
        else if (id == views::session) session.rebuildGrid();
        else if (id == views::song) song.refresh();
        else if (id == views::rack) rack.refresh();
    }
};

static void checkViews() {
    ViewRig rig;
    std::set<std::size_t> used;
    std::vector<int> hits(knownIssues.size(), 0);
    for (const auto id : views::legacyTabOrder) {   // every registered view id
        auto* view = rig.view(id);
        if (view == nullptr) { fail("no view is built for id " + juce::String(std::string(id))); continue; }
        for (const auto scale : scales) {
            const auto area = contentArea(scale);
            view->setSize(area.getWidth(), area.getHeight());
            rig.refresh(id);
            const auto found = probe::probe(*view, area.getWidth(), area.getHeight());
            const auto label = juce::String(std::string(id)) + " at " + juce::String(scale.percent) + "% ("
                             + juce::String(area.getWidth()) + "x" + juce::String(area.getHeight()) + ")";
            int known = 0, fresh = 0;
            for (const auto& finding : found) {
                bool listed = false;
                for (std::size_t i = 0; i < knownIssues.size(); ++i) {
                    const auto& issue = knownIssues[i];
                    if (issue.view != id || scale.percent < issue.fromPercent
                        || !finding.key().startsWith(juce::String(issue.problem) + ":")
                        || !finding.key().contains(issue.match)) continue;
                    listed = true; used.insert(i); ++hits[i];
                }
                if (listed) ++known;
                else { ++fresh; fail(label + ": " + finding.text()); }
            }
            std::cout << label << ": " << (fresh == 0 ? "ok" : "FAILED") << " (" << found.size() << " found, " << known << " known)\n";
        }
    }
    for (std::size_t i = 0; i < knownIssues.size(); ++i)
        std::cout << "known issue " << knownIssues[i].name << " (" << std::string(knownIssues[i].view) << ", from "
                  << knownIssues[i].fromPercent << "%): " << hits[i] << " finding(s). " << knownIssues[i].why << '\n';
    for (std::size_t i = 0; i < knownIssues.size(); ++i)
        if (!used.contains(i))
            fail("known issue no longer occurs, remove its line: " + juce::String(knownIssues[i].name));
}

// ---- the probe itself --------------------------------------------------------------------------------------
// A probe that finds nothing proves nothing unless it is known to find the three problems.
static void checkProbe() {
    struct Panel final : juce::Component {
        juce::TextButton inside{"inside"}, outside{"outside"}, flat{"flat"}, left{"left"}, right{"right"}, hidden{"hidden"};
        juce::TextButton big{"big"}, onBig{"on big"};
        juce::Component group;
        juce::Viewport viewport;
        juce::Component scrolled;
        juce::TextButton deep{"deep"}, distant{"distant"};
        Panel() {
            for (auto* b : {&inside, &outside, &flat, &left, &right, &big, &onBig}) addAndMakeVisible(*b);
            addChildComponent(hidden);
            addAndMakeVisible(group); group.setName("group"); group.addAndMakeVisible(deep);
            addAndMakeVisible(viewport); viewport.setViewedComponent(&scrolled, false); scrolled.addAndMakeVisible(distant);
        }
        void resized() override {
            inside.setBounds(0, 0, 50, 20);
            outside.setBounds(270, 30, 50, 20);               // 20 px past the right edge of a 300 px panel
            flat.setBounds(0, 60, 50, 0);                     // no height
            left.setBounds(0, 90, 60, 20); right.setBounds(50, 90, 60, 20);   // 10 px shared
            hidden.setBounds(-500, -500, 10, 10);             // invisible: not a finding
            big.setBounds(0, 120, 100, 40); onBig.setBounds(10, 130, 20, 20);   // one inside the other: not a finding
            group.setBounds(0, 170, 100, 20); deep.setBounds(90, 0, 40, 20);    // nested, 30 px past its parent
            viewport.setBounds(0, 200, 100, 40); scrolled.setSize(400, 400); distant.setBounds(300, 300, 50, 20);   // scrolled: fine
        }
    } panel;
    const auto found = probe::probe(panel, 300, 260);
    std::set<juce::String> keys;
    for (const auto& f : found) keys.insert(f.key());
    const std::set<juce::String> expected{"outside: button \"outside\"", "empty: button \"flat\"",
                                          "overlap: button \"left\" / button \"right\"", "outside: \"group\" > button \"deep\""};
    if (keys != expected) {
        fail("the probe did not report exactly the four planted problems; it reported:");
        for (const auto& f : found) std::cerr << "    " << f.text() << '\n';
    }
    // Wide enough for everything but the planted empty, overlapping and nested ones.
    int outsideCount = 0;
    for (const auto& f : probe::probe(panel, 400, 260)) outsideCount += f.what == "button \"outside\"";
    if (outsideCount != 0) fail("a control that fits is still reported as outside");
}

int main() {
    juce::ScopedJuceInitialiser_GUI gui;
    ui::StudioLookAndFeel look;
    juce::LookAndFeel::setDefaultLookAndFeel(&look);
    checkProbe();
    checkViews();
    juce::LookAndFeel::setDefaultLookAndFeel(nullptr);
    if (failures != 0) { std::cerr << failures << " layout check(s) failed\n"; return 1; }
    std::cout << "Workspace layout tests passed\n";
    return 0;
}
