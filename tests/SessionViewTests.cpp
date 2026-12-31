#include "CommandEngine.h"
#include "PlaceSongClipFixture.h"

namespace rack_cmd = alien::command;
// The Session (clip launcher) page driven through its real controls: the FL Studio-style layout (a row per
// track with its header at the left, a column per scene with its launch button on top, Stop all in the
// corner), launching, the per-track Stop, the header's light/knobs/solo that are the Mixer's own controls,
// scrolling, what the tiles and headers look like (checked pixel by pixel), tooltips, and screenshots.
// No audio device or window is needed.
#include "SessionView.h"
#include "TrackMixerPanel.h"
#include "StudioTheme.h"
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdlib>
#include <iostream>
#include <set>
#include <vector>

static void require(bool condition, const char* message) {
    if (!condition) { std::cerr << "FAILED: " << message << '\n'; std::exit(1); }
}

using namespace alien;

static const juce::ModifierKeys leftButton(juce::ModifierKeys::leftButtonModifier);
static const juce::ModifierKeys rightButton(juce::ModifierKeys::rightButtonModifier);
static const juce::ModifierKeys shiftLeft(juce::ModifierKeys::leftButtonModifier | juce::ModifierKeys::shiftModifier);

static juce::MouseEvent mouse(juce::Component& c, juce::Point<int> p, juce::ModifierKeys mods = leftButton, int clicks = 1, bool dragged = false) {
    const auto now = juce::Time::getCurrentTime();
    const auto pf = p.toFloat();
    return juce::MouseEvent(juce::Desktop::getInstance().getMainMouseSource(), pf, mods, 1.0f, 0.0f, 0.0f, 0.0f, 0.0f, &c, &c, now, pf, now, clicks, dragged);
}

static void pump(int ms = 30) { juce::MessageManager::getInstance()->runDispatchLoopUntil(ms); }

// Button::triggerClick() posts a message; running the message loop delivers it.
static void clickButton(juce::Button& button) { button.triggerClick(); pump(); }

static PianoRollPattern oneNote() {
    PianoRollPattern p;
    p.notes.push_back(PianoRollNote{1, 60, 0.0, 1.0, 0.8f, 1.0f});
    return p;
}

struct Rig {
    ToneEngine engine;
    ProjectController controller{engine};
    SessionView view{controller, engine};
    std::vector<std::pair<int, bool>> mixEdits;   // what the view reported: track, committed
    std::vector<int> mixCommands; // refresh notifications for edits already committed by commands

    explicit Rig(int width = 1280, int height = 720) {
        engine.prepare(48000);
        controller.pushDocumentToEngine();
        view.onTrackMixEdited = [this](int track, bool committed) { mixEdits.emplace_back(track, committed); };
        view.onTrackMixCommandExecuted = [this](int track) { mixCommands.push_back(track); };
        view.setSize(width, height);
        view.rebuildGrid();
    }
    // Makes a clip with one note in a cell (the tile then shows as a clip, not an empty slot).
    void fillClip(int track, int scene) { alien::test::setNotes(controller, track, scene, oneNote()); view.rebuildGrid(); }
    SessionTrackStrip& strip() { return view.tracks(); }
    void press(juce::Component& c, juce::Point<int> p, juce::ModifierKeys mods = leftButton, int clicks = 1) {
        c.mouseDown(mouse(c, p, mods, clicks)); c.mouseUp(mouse(c, p, mods, clicks));
    }
    void click(juce::Point<int> p, juce::ModifierKeys mods = leftButton, int clicks = 1) { press(strip(), p, mods, clicks); }
    // Press, drag through the points, release (all in the strip's own coordinates).
    void drag(juce::Point<int> from, std::initializer_list<juce::Point<int>> via, juce::ModifierKeys mods = leftButton) {
        strip().mouseDown(mouse(strip(), from, mods));
        juce::Point<int> last = from;
        for (const auto& p : via) { strip().mouseDrag(mouse(strip(), p, mods, 1, true)); last = p; }
        strip().mouseUp(mouse(strip(), last, mods));
    }
    juce::Image snapshot() { return view.createComponentSnapshot(view.getLocalBounds(), true, 1.0f); }
    int requested(int track) const { return engine.requestedPianoRollClip[static_cast<std::size_t>(track)].load(); }
    float gain(int track) const { return engine.tracks[static_cast<std::size_t>(track)].gain.load(); }
    float pan(int track) const { return engine.tracks[static_cast<std::size_t>(track)].pan.load(); }
    bool muted(int track) const { return engine.tracks[static_cast<std::size_t>(track)].mute.load(); }
    bool soloed(int track) const { return engine.tracks[static_cast<std::size_t>(track)].solo.load(); }
};

static juce::Point<int> centre(juce::Rectangle<int> r) { return r.getCentre(); }

// ---- layout ---------------------------------------------------------------------------------
static void layoutChecks() {
    ui::StudioLookAndFeel look;
    juce::LookAndFeel::setDefaultLookAndFeel(&look);
    Rig rig(1280, 720);
    auto& v = rig.view;
    auto& strip = rig.strip();
    const auto& d = rig.controller.document();
    require(d.trackCount() == 4 && d.sceneCount() == 4, "the starting session is four tracks by four scenes");

    // A row per track: the header and the clips of one track sit on one line, the header to the left of its clips.
    for (int t = 0; t < d.trackCount(); ++t) {
        const auto header = strip.rowBounds(t).translated(strip.getX(), strip.getY());
        require(header.getHeight() == SessionView::rowHeight && header.getWidth() == SessionView::headerWidth, "a track header is one row high and the header width wide");
        for (int s = 0; s < d.sceneCount(); ++s) {
            const auto clip = v.clipArea(t, s);
            require(clip.getY() == header.getY() && clip.getHeight() == header.getHeight(), "a track's clips line up with its header");
            require(clip.getX() >= header.getRight(), "the clips start to the right of the track headers");
        }
    }
    // Rows follow each other from the top, one gap apart.
    require(strip.rowBounds(1).getY() - strip.rowBounds(0).getBottom() == SessionView::gap, "rows are one gap apart");

    // A column per scene: its launch button is on top of its clips and as wide as they are.
    for (int s = 0; s < d.sceneCount(); ++s) {
        const auto scene = v.sceneArea(s);
        const auto clip = v.clipArea(0, s);
        require(scene.getX() == clip.getX() && scene.getWidth() == clip.getWidth(), "a scene's launch button is as wide as its column and lines up with it");
        require(scene.getBottom() <= clip.getY() && scene.getHeight() == SessionView::sceneBarHeight, "the scene buttons are a row above the clips");
        if (s > 0) require(scene.getX() - v.sceneArea(s - 1).getRight() == SessionView::gap, "columns are one gap apart");
    }
    // Stop all sits in the corner, above the headers and left of the scene buttons.
    const auto stopAll = v.stopAllArea();
    require(stopAll.getX() == strip.getX() && stopAll.getWidth() == SessionView::headerWidth && stopAll.getBottom() <= strip.getY()
            && stopAll.getRight() <= v.sceneArea(0).getX() && stopAll.getY() == v.sceneArea(0).getY(), "Stop all is in the corner");

    // Everything that is drawn is where a click would land on it (not clipped away by the row or column it sits in).
    v.setVisible(true);   // (hit testing skips a component that is not visible)
    for (int s = 0; s < d.sceneCount(); ++s) {
        require(v.getComponentAt(centre(v.sceneArea(s))) == v.sceneLauncher(s), "every scene button can be clicked where it is drawn");
        for (int t = 0; t < d.trackCount(); ++t)
            require(v.getComponentAt(centre(v.clipArea(t, s))) == v.clipSlot(t, s), "every clip can be clicked where it is drawn");
    }

    // The columns are sized knowing whether the rows scroll, so a vertical bar never forces a horizontal one.
    {
        Rig squeezed(900, 700);
        int withBar = 0;
        for (int h = 300; h <= 700; ++h) {
            squeezed.view.setSize(900, h);
            auto& viewport = squeezed.view.clipViewport();
            if (viewport.getVerticalScrollBar().isVisible()) {
                ++withBar;
                require(!viewport.getHorizontalScrollBar().isVisible(), "four scenes fit beside the vertical scroll bar at every window height");
            }
        }
        require(withBar > 20, "the check ran over window heights that need the vertical bar");
    }

    // Columns take the window's width up to a limit, then stop growing.
    require(v.sceneWidth() == SessionView::maxSceneWidth, "four scenes in a wide window fill it up to the column limit");
    Rig wide(2600, 900);
    require(wide.view.sceneWidth() == SessionView::maxSceneWidth && wide.view.clipArea(0, 3).getRight() < 2600 - 32 - 100, "columns stop growing in a very wide window");
    Rig mid(1000, 700);
    require(mid.view.sceneWidth() < SessionView::maxSceneWidth && mid.view.sceneWidth() >= SessionView::minSceneWidth
            && mid.view.clipArea(0, 3).getRight() <= 1000 - 16, "columns shrink to fit a narrower window");

    // Many scenes scroll sideways; the scene buttons and the clips move together and the headers stay put.
    Rig many(1000, 700);
    for (int i = 0; i < 12; ++i) require(many.controller.addScene(), "scenes can be added");
    many.view.rebuildGrid();
    require(many.view.sceneWidth() == SessionView::minSceneWidth && many.view.clipViewport().getHorizontalScrollBar().isVisible(), "sixteen scenes scroll sideways at the minimum column width");
    const auto sceneBefore = many.view.sceneArea(5), clipBefore = many.view.clipArea(2, 5), headerBefore = many.strip().rowBounds(2);
    many.view.clipViewport().setViewPosition(150, 0);
    require(many.view.sceneArea(5).getX() == sceneBefore.getX() - 150 && many.view.clipArea(2, 5).getX() == clipBefore.getX() - 150, "scrolling sideways moves the scene buttons with the clips");
    require(many.strip().rowBounds(2) == headerBefore, "and leaves the track headers where they are");

    // Many tracks scroll up and down; the headers move with their rows and the scene row stays put.
    Rig tall(1280, 600);
    for (int i = 0; i < 12; ++i) require(tall.controller.addTrack(), "tracks can be added");
    tall.view.rebuildGrid();
    require(tall.controller.document().trackCount() == 16 && tall.view.clipViewport().getVerticalScrollBar().isVisible(), "sixteen tracks scroll vertically in a short window");
    const auto sceneRow = tall.view.sceneArea(0);
    tall.view.clipViewport().setViewPosition(0, 120);
    for (int t : {0, 5, 11}) {
        const auto header = tall.strip().rowBounds(t).translated(tall.strip().getX(), tall.strip().getY());
        require(header.getY() == tall.view.clipArea(t, 0).getY(), "after scrolling down a track's header is still level with its clips");
    }
    require(tall.strip().rowBounds(0).getY() == -120 && tall.view.sceneArea(0) == sceneRow, "scrolling down moves the headers and leaves the scene row");
    require(tall.strip().trackAt(-120 + SessionView::rowHeight / 2 + 2 * (SessionView::rowHeight + SessionView::gap)) == 2, "a click lands on the row that is drawn there");
    require(tall.strip().trackAt(-120 + SessionView::rowHeight + 2) == -1, "and the gap between rows is no row");
    // The mouse wheel over the headers scrolls the clips.
    tall.view.clipViewport().setViewPosition(0, 0);
    tall.view.mouseWheelMove(mouse(tall.view, {20, 300}), juce::MouseWheelDetails{0.0f, -0.5f, false, false, false});
    require(tall.view.clipViewport().getViewPositionY() > 0, "the wheel over the session scrolls the rows");
}

// ---- a large grid ----------------------------------------------------------------------------
// LIVE-04: past SessionView::eagerClipCells only the cells in view have buttons, and scrolling makes the rest.
static void largeGrid() {
    Rig rig(1280, 600);
    while (rig.controller.document().canAddTrack()) require(rig.controller.addTrack(), "tracks can be added");
    while (rig.controller.document().canAddScene()) require(rig.controller.addScene(), "scenes can be added");
    rig.view.rebuildGrid();
    const auto& d = rig.controller.document();
    const int tracks = d.trackCount(), scenes = d.sceneCount(), cells = tracks * scenes;
    require(cells > SessionView::eagerClipCells, "the grid is large enough to be built on demand");
    require(rig.view.madeClipCount() > 0 && rig.view.madeClipCount() < cells / 4, "only the cells in view have buttons");
    require(!rig.view.clipArea(0, 0).isEmpty(), "the first cell is there");
    require(rig.view.clipArea(tracks - 1, scenes - 1).isEmpty(), "the last cell is not yet");
    auto& viewport = rig.view.clipViewport();
    viewport.setViewPosition(viewport.getViewedComponent()->getWidth(), viewport.getViewedComponent()->getHeight());
    require(!rig.view.clipArea(tracks - 1, scenes - 1).isEmpty(), "scrolling to the end makes the last cell");
    require(rig.view.clipArea(0, 0).isEmpty() && rig.view.madeClipCount() < cells / 4, "and drops the cells scrolled away");
    viewport.setViewPosition(0, 0);
    require(!rig.view.clipArea(0, 0).isEmpty(), "scrolling back makes the first cell again");
}

// ---- the mouse wheel -------------------------------------------------------------------------
// A wheel turn over any part of the page scrolls the rows when they can scroll. When they cannot, it must go on to the
// parent once and stop there (it used to be handed back and forth between the page and its viewport without end).
struct WheelCatcher : juce::Component {
    int wheels = 0;
    void mouseWheelMove(const juce::MouseEvent&, const juce::MouseWheelDetails&) override { ++wheels; }
};
static void wheelEvents() {
    ui::StudioLookAndFeel look;
    juce::LookAndFeel::setDefaultLookAndFeel(&look);
    const juce::MouseWheelDetails down{0.0f, -0.5f, false, false, false};
    {
        Rig rig;
        WheelCatcher parent;
        parent.setSize(1280, 720);
        parent.addAndMakeVisible(rig.view);
        auto& v = rig.view;
        require(!v.clipViewport().canScrollVertically() && !v.clipViewport().canScrollHorizontally(), "a four by four session fits: nothing scrolls");
        auto* clip = v.clipSlot(1, 1);
        auto* scene = v.sceneLauncher(1);
        rig.strip().mouseWheelMove(mouse(rig.strip(), centre(rig.strip().nameRect(0))), down);
        require(parent.wheels == 1, "a wheel turn over a track name that cannot scroll anything goes on to the parent, once");
        clip->mouseWheelMove(mouse(*clip, {20, 10}), down);
        require(parent.wheels == 2, "and so does one over a clip");
        scene->mouseWheelMove(mouse(*scene, {20, 10}), down);
        require(parent.wheels == 3, "and one over a scene button");
        v.mouseWheelMove(mouse(v, {5, 5}), down);
        require(parent.wheels == 4, "and one over the page itself");
        parent.removeChildComponent(&v);
    }
    {
        Rig tall(1280, 560);
        for (int i = 0; i < 10; ++i) tall.controller.addTrack();
        tall.view.rebuildGrid();
        WheelCatcher parent;
        parent.setSize(1280, 560);
        parent.addAndMakeVisible(tall.view);
        auto& viewport = tall.view.clipViewport();
        require(viewport.canScrollVertically(), "fourteen tracks need scrolling in a short window");
        int last = viewport.getViewPositionY();
        auto scrolled = [&] { const bool moved = viewport.getViewPositionY() > last; last = viewport.getViewPositionY(); return moved; };
        tall.strip().mouseWheelMove(mouse(tall.strip(), centre(tall.strip().nameRect(0))), down);
        require(scrolled(), "the wheel over a track name scrolls the rows");
        auto* clip = tall.view.clipSlot(0, 0);
        clip->mouseWheelMove(mouse(*clip, {20, 10}), down);
        require(scrolled(), "the wheel over a clip scrolls the rows");
        auto* scene = tall.view.sceneLauncher(0);
        scene->mouseWheelMove(mouse(*scene, {20, 10}), down);
        require(scrolled(), "the wheel over a scene button scrolls the rows");
        require(parent.wheels == 0, "and the parent hears nothing of a wheel turn the page used");
        parent.removeChildComponent(&tall.view);
    }
}

// ---- launching and stopping ----------------------------------------------------------------
static void launching() {
    ui::StudioLookAndFeel look;
    juce::LookAndFeel::setDefaultLookAndFeel(&look);
    Rig rig;
    auto& v = rig.view;
    // A clip's launch button launches that clip on its track and selects it.
    clickButton(*v.clipSlot(2, 3));
    require(rig.requested(2) == 3 && rig.controller.document().selectedTrack == 2 && rig.controller.document().selectedScene == 3, "clicking a clip launches it and selects it");
    require(rig.requested(0) == -1 && rig.requested(1) == -1 && rig.requested(3) == -1, "and only on its own track");
    // A scene's launch button launches every track's clip in that scene.
    clickButton(*v.sceneLauncher(1));
    for (int t = 0; t < 4; ++t) require(rig.requested(t) == 1, "a scene button launches the whole scene");
    // The stop button of one track stops that track alone.
    int stopped = -1;
    rig.strip().onStop = [&](int track) { stopped = track; };
    rig.click(centre(rig.strip().stopRect(2)));
    require(rig.requested(2) == -1 && rig.requested(0) == 1 && rig.requested(1) == 1 && rig.requested(3) == 1, "a track's stop button stops that track and no other");
    require(stopped == 2, "and the owner is told");
    // Stop all stops every track.
    clickButton(*v.sceneLauncher(0));
    for (int t = 0; t < 4; ++t) require(rig.requested(t) == 0, "the scene launched again");
    // (the corner button is a child of the view; find it by what it is called)
    juce::Button* stopAll = nullptr;
    for (auto* child : v.getChildren())
        if (auto* b = dynamic_cast<juce::Button*>(child); b != nullptr && b->getName().startsWith("Stop all")) stopAll = b;
    require(stopAll != nullptr && stopAll->getBounds() == v.stopAllArea(), "Stop all is the corner button");
    clickButton(*stopAll);
    for (int t = 0; t < 4; ++t) require(rig.requested(t) == -1, "Stop all stops every track");
    // The controller refuses a track that does not exist.
    rig.controller.stopTrack(-1); rig.controller.stopTrack(99);
    clickButton(*v.sceneLauncher(2));
    rig.controller.stopTrack(99);
    require(rig.requested(0) == 2, "stopping a track that does not exist does nothing");
    // A right-click on a clip edits it instead of launching.
    rig.controller.stopAllTracks();
    int edited = -1;
    v.onEditClip = [&](int track, int scene) { edited = track * 10 + scene; };
    v.clipSlot(1, 2)->mouseUp(mouse(*v.clipSlot(1, 2), {10, 10}, rightButton));
    require(edited == 12 && rig.requested(1) == -1, "right-clicking a clip opens it for editing and does not launch it");
}

// Clicking a clip with the transport stopped makes it heard: the transport starts and the clip plays from the
// first boundary. With the Song playing instead, or the 16-step sequencer, the transport is left alone.
static void launchingIsHeard() {
    ui::StudioLookAndFeel look;
    juce::LookAndFeel::setDefaultLookAndFeel(&look);
    Rig rig;
    auto& e = rig.engine;
    rig.fillClip(0, 0);
    e.patternMode.store(1);
    std::vector<bool> reports;
    rig.view.onLaunched = [&](bool started) { reports.push_back(started); };
    require(!e.playing.load(), "the transport starts stopped");
    clickButton(*rig.view.clipSlot(0, 0));
    require(e.playing.load() && reports == std::vector<bool>{true}, "clicking a clip starts the stopped transport");
    std::array<float, 512> left{}, right{};
    float peak = 0;
    for (int b = 0; b < 8; ++b) {   // the first 85 ms
        float* outputs[]{left.data(), right.data()};
        e.audioDeviceIOCallbackWithContext(nullptr, 0, outputs, 2, 512, {});
        for (const float v : left) peak = std::max(peak, std::abs(v));
    }
    require(peak > 0.01f, "and the clip is heard straight away");
    clickButton(*rig.view.sceneLauncher(0));
    require(e.playing.load() && reports.back() == false, "launching while playing leaves the transport running");
    e.playing.store(false);
    e.patternMode.store(2);   // Song mode: the Session view plays the Song
    clickButton(*rig.view.clipSlot(0, 0));
    require(!e.playing.load() && reports.back() == false && rig.requested(0) == 0, "with the Song playing the clip is queued but the transport stays as it was");
    e.patternMode.store(0);   // the 16-step sequencer
    clickButton(*rig.view.sceneLauncher(0));
    require(!e.playing.load(), "and so it does for the 16-step sequencer");
    e.patternMode.store(sessionMode);
    rig.view.handleControllerAction(0);
    require(e.playing.load() && reports.back(), "hardware scene launch starts stopped Session transport just like the scene button");
}

// The real device callback rendered without a device: two tracks loop a clip, one is stopped from its header, and at the
// next bar that track is stopped while the other keeps playing.
static void renderBlocks(ToneEngine& engine, int samples) {
    std::array<float, 256> left{}, right{};
    while (samples > 0) {
        const int count = std::min(samples, static_cast<int>(left.size()));
        float* outputs[]{left.data(), right.data()};
        engine.audioDeviceIOCallbackWithContext(nullptr, 0, outputs, 2, count, {});
        samples -= count;
    }
}
static void engineStopsOneTrack() {
    ui::StudioLookAndFeel look;
    juce::LookAndFeel::setDefaultLookAndFeel(&look);
    Rig rig;
    auto& e = rig.engine;
    auto active = [&](int track) { return e.activePianoRollClip[static_cast<std::size_t>(track)].load(); };
    rig.fillClip(0, 0); rig.fillClip(1, 0);
    e.patternMode.store(1);
    e.playing.store(true);
    clickButton(*rig.view.clipSlot(0, 0));
    clickButton(*rig.view.clipSlot(1, 0));
    renderBlocks(e, 512);
    require(active(0) == 0 && active(1) == 0, "both tracks are playing their clip");
    rig.click(centre(rig.strip().stopRect(0)));
    renderBlocks(e, 90000);   // a bar is 96000 samples at 120 BPM
    require(active(0) == 0 && active(1) == 0, "the stop waits for the launch boundary");
    renderBlocks(e, 8000);
    require(active(0) == -1, "at the bar the track whose stop button was pressed has stopped");
    require(active(1) == 0, "and the other track is still playing");
    renderBlocks(e, 96000 * 2);
    require(active(0) == -1 && active(1) == 0, "and stays that way");
    rig.view.refreshClips();
    const auto image = rig.snapshot();
    const auto at = [&](juce::Point<int> p) { return image.getPixelAt(rig.strip().getX() + p.x, rig.strip().getY() + p.y); };
    require(at(centre(rig.strip().stopRect(1))) == ui::colours::accent
            && at(centre(rig.strip().stopRect(0))) == ui::colours::textFaint,
            "the headers show which track plays and which stopped");
}

// ---- the track header's controls ----------------------------------------------------------
static void headerControls() {
    ui::StudioLookAndFeel look;
    juce::LookAndFeel::setDefaultLookAndFeel(&look);
    Rig rig;
    auto& strip = rig.strip();
    int selected = -1, renamed = -1, menu = -1;
    strip.onSelect = [&](int t) { selected = t; };
    strip.onRename = [&](int t) { renamed = t; };
    strip.onMenu = [&](int t) { menu = t; };

    // The parts do not overlap and fit in the header.
    for (int t = 0; t < 4; ++t) {
        const std::vector<juce::Rectangle<int>> parts{strip.ledRect(t), strip.panRect(t), strip.volumeRect(t), strip.nameRect(t), strip.soloRect(t), strip.stopRect(t)};
        for (std::size_t i = 0; i < parts.size(); ++i) {
            require(strip.rowBounds(t).contains(parts[i]), "every part of a header is inside its row");
            for (std::size_t j = i + 1; j < parts.size(); ++j) require(!parts[i].intersects(parts[j]), "header parts do not overlap");
        }
    }

    // The light mutes; a right-click on it soloes; the S button soloes. Commands report refresh-only notifications.
    rig.click(centre(strip.ledRect(1)));
    require(rig.muted(1) && !rig.muted(0), "the light mutes its track");
    require(rig.mixCommands == std::vector<int>{1} && rig.mixEdits.empty(), "mute reports refresh without a legacy edit commit");
    rig.click(centre(strip.ledRect(1)));
    require(!rig.muted(1), "clicking the light again unmutes");
    rig.click(centre(strip.ledRect(2)), rightButton);
    require(rig.soloed(2), "right-clicking the light soloes");
    require(rig.mixCommands.back() == 2 && rig.mixEdits.empty(), "solo reports refresh without a legacy edit commit");
    rig.mixEdits.clear();
    rig.mixCommands.clear();
    rig.click(centre(strip.soloRect(2)));
    require(!rig.soloed(2), "the S button toggles solo");
    require(rig.mixCommands == std::vector<int>{2} && rig.mixEdits.empty(), "the S button also uses the command notification");
    rig.click(centre(strip.soloRect(3)));
    require(rig.soloed(3) && !rig.soloed(2), "and soloes the track it is on");
    rig.click(centre(strip.soloRect(3)));
    rig.mixEdits.clear();

    // Dragging the volume knob up raises the track's gain, a drag down lowers it; the final value is reported once.
    const auto knob = centre(strip.volumeRect(0));
    require(std::abs(rig.gain(0) - 1.0f) < 1e-6f, "tracks start at unity gain");
    rig.drag(knob, {knob + juce::Point<int>(0, -10), knob + juce::Point<int>(0, -25)});
    require(rig.gain(0) > 1.25f && rig.gain(0) < 1.35f, "dragging the volume knob up raises the gain");
    require(rig.mixCommands.size() >= 2 && rig.mixEdits.empty(), "drag updates execute named commands and emit refresh-only notifications");
    rig.drag(knob, {knob + juce::Point<int>(0, 37)});
    require(rig.gain(0) > 0.84f && rig.gain(0) < 0.88f, "dragging down lowers it");
    const float stored = rig.gain(0);
    require(std::abs(stored * 100.0f - std::round(stored * 100.0f)) < 1e-3f, "volume is stored in whole percent, as the Mixer does");
    // Limits.
    rig.drag(knob, {knob + juce::Point<int>(0, -400)});
    require(rig.gain(0) == 2.0f, "volume stops at +6 dB (200%)");
    rig.drag(knob, {knob + juce::Point<int>(0, 400)});
    require(rig.gain(0) == 0.0f, "and at silence");
    // Near unity it snaps there; Shift drags finely; double-click resets.
    rig.controller.setTrackVolume(0, 1.0);
    rig.drag(knob, {knob + juce::Point<int>(0, -1)});
    require(rig.gain(0) == 1.0f, "a nudge near unity snaps to unity");
    rig.drag(knob, {knob + juce::Point<int>(0, -10)}, shiftLeft);
    require(rig.gain(0) > 1.02f && rig.gain(0) < 1.05f, "Shift drags in fine steps");
    rig.mixEdits.clear();
    rig.click(knob, leftButton, 2);
    require(rig.gain(0) == 1.0f, "double-clicking the volume knob resets it to unity");
    require(rig.mixEdits.empty() && rig.mixCommands.back() == 0, "reset reports a committed command without the legacy callback");

    // Pan: left of centre is negative, snaps to the centre, double-click centres it.
    const auto panKnob = centre(strip.panRect(0));
    rig.drag(panKnob, {panKnob + juce::Point<int>(0, 33)});
    require(rig.pan(0) < -0.38f && rig.pan(0) > -0.42f, "dragging the pan knob down pans left");
    require(std::abs(rig.pan(0) * 100.0f - std::round(rig.pan(0) * 100.0f)) < 1e-3f, "and pan is stored in whole percent too");
    rig.drag(panKnob, {panKnob + juce::Point<int>(0, -300)});
    require(rig.pan(0) == 1.0f, "and up pans right, up to the limit");
    rig.controller.setTrackPan(0, 0.0);
    rig.drag(panKnob, {panKnob + juce::Point<int>(0, -2)});
    require(rig.pan(0) == 0.0f, "a nudge near the centre snaps to the centre");
    rig.controller.setTrackPan(0, 0.6);
    rig.click(panKnob, leftButton, 2);
    require(rig.pan(0) == 0.0f, "double-clicking the pan knob centres it");
    // The mouse wheel over a knob turns it.
    const float before = rig.gain(1);
    strip.mouseWheelMove(mouse(strip, centre(strip.volumeRect(1))), juce::MouseWheelDetails{0.0f, 0.2f, false, false, false});
    require(rig.gain(1) > before, "the wheel over the volume knob raises it");
    // A knob drag does not change which track is selected or what it plays.
    require(selected == -1 && rig.requested(0) == -1, "using a control does not select the track or launch anything");

    // The name button selects the track; a double-click renames; a right-click opens the menu. Knobs and buttons do not.
    rig.click(centre(strip.nameRect(2)));
    require(selected == 2 && renamed == -1 && menu == -1, "clicking the name selects the track");
    rig.click(centre(strip.nameRect(3)), leftButton, 2);
    require(renamed == 3, "double-clicking the name renames it");
    rig.click(centre(strip.nameRect(1)), rightButton);
    require(menu == 1, "right-clicking the name opens the track menu");
    renamed = -1; menu = -1;
    rig.click(centre(strip.panRect(0)), leftButton, 2);
    rig.click(centre(strip.ledRect(0)), leftButton, 2);
    rig.click(centre(strip.ledRect(0)), leftButton, 1);   // restore the light
    require(renamed == -1, "double-clicking a knob or the light does not rename");
    rig.click(centre(strip.volumeRect(0)), rightButton);
    require(menu == 0, "right-clicking a knob opens the track menu");
    rig.click({SessionTrackStrip::width - 2, strip.rowBounds(0).getCentreY()}, rightButton);
    // Between rows nothing happens.
    selected = -1;
    rig.click({40, strip.rowBounds(0).getBottom() + 2});
    require(selected == -1, "the gap between rows is not a header");
}

// ---- selection, rename, menu and a changing number of tracks -------------------------------
static void selectionAndStructure() {
    ui::StudioLookAndFeel look;
    juce::LookAndFeel::setDefaultLookAndFeel(&look);
    Rig rig;
    auto& strip = rig.strip();
    int changed = 0;
    rig.view.onSelectionChanged = [&] { ++changed; };
    // Clicking a track's name selects the track and keeps the selected scene (the view's own wiring).
    rig.controller.selectClip(0, 2);
    rig.click(centre(strip.nameRect(3)));
    require(rig.controller.document().selectedTrack == 3 && rig.controller.document().selectedScene == 2 && changed == 1, "clicking a track's name selects it and keeps the scene");
    rig.click(centre(strip.panRect(1)));
    rig.click(centre(strip.volumeRect(1)));
    rig.click(centre(strip.soloRect(1)));
    rig.click(centre(strip.stopRect(1)));
    rig.click(centre(strip.ledRect(1)));
    require(rig.controller.document().selectedTrack == 3 && changed == 1, "using a track's controls does not select it");
    // A double-click on the name opens the rename box; a right-click opens the track menu.
    rig.click(centre(strip.nameRect(1)), leftButton, 2);
    pump();
    require(juce::ModalComponentManager::getInstance()->getNumModalComponents() == 1, "double-clicking a track's name opens the rename box");
    juce::ModalComponentManager::getInstance()->cancelAllModalComponents();
    pump();
    require(juce::ModalComponentManager::getInstance()->getNumModalComponents() == 0 && rig.controller.document().tracks[1].name == "Track 2", "and cancelling it leaves the name alone");
    int menuRequests = 0;
    std::function<void(int)> menuResult;
    rig.view.trackMenuLauncher = [&](juce::PopupMenu menu, std::function<void(int)> done) {
        ++menuRequests;
        bool rename = false, add = false, remove = false;
        juce::PopupMenu::MenuItemIterator items(menu, true);
        while (items.next()) {
            const auto& item = items.getItem();
            rename = rename || (item.itemID == 1 && item.text == "Rename..." && item.isEnabled);
            add = add || (item.itemID == 4 && item.text == "Add track" && item.isEnabled);
            remove = remove || (item.itemID == 5 && item.text == "Delete track" && item.isEnabled);
        }
        require(rename && add && remove, "the track context menu contains its enabled editing actions");
        menuResult = std::move(done);
    };
    rig.click(centre(strip.nameRect(1)), rightButton);
    require(menuRequests == 1 && static_cast<bool>(menuResult), "right-clicking a track's name requests a menu");
    menuResult(0);
    require(rig.controller.document().trackCount() == 4 && rig.controller.document().tracks[1].name == "Track 2",
        "cancelling the track menu leaves the document unchanged");
    // Command-backed menus own their commit; the view has no separate edit callback for the host to commit.
    int structureEdits = 0;
    rig.view.onStructureChanged = [&] { ++structureEdits; };
    rig.controller.commit("Baseline");
    const auto baseline = rig.controller.document();
    menuResult(4);
    require(rig.controller.document().trackCount() == 5 && rig.controller.undoLabel() == "Add track",
        "the menu adds a track through a named command");
    require(structureEdits == 1, "command menus refresh the host without a second commit");
    require(rig.controller.undo() && sameContent(rig.controller.document(), baseline), "one undo restores the menu edit");
    require(rig.controller.redo() && rig.controller.document().trackCount() == 5, "the menu edit can be redone");
    require(rig.controller.undo(), "restore baseline for move");
    rig.view.rebuildGrid();
    rig.click(centre(strip.nameRect(1)), rightButton);
    menuResult(2);
    require(rig.controller.document().tracks[0].name == "Track 2" && rig.controller.undoLabel() == "Move track",
        "the menu moves the selected track through a command");
    require(rig.controller.undo() && sameContent(rig.controller.document(), baseline), "one undo restores track order");
    rig.view.rebuildGrid();
    rig.click(centre(strip.nameRect(1)), rightButton);
    const int beforeBusy = structureEdits;
    rig.controller.setExternalBusy(true);
    menuResult(5);
    rig.controller.setExternalBusy(false);
    require(sameContent(rig.controller.document(), baseline) && structureEdits == beforeBusy && rig.controller.canRedo(),
        "a stale menu refuses edits while busy and preserves redo and UI notifications");
    menuResult(5);
    require(rig.controller.document().trackCount() == 3 && rig.controller.undoLabel() == "Delete track",
        "the menu deletes through a named command");
    require(rig.controller.undo() && sameContent(rig.controller.document(), baseline), "one undo restores the deleted track");
    rig.view.rebuildGrid();
    rig.click(centre(strip.nameRect(1)), leftButton, 2);
    auto* renameBox = dynamic_cast<juce::AlertWindow*>(juce::ModalComponentManager::getInstance()->getModalComponent(0));
    require(renameBox != nullptr, "the track rename command uses the existing name dialog");
    renameBox->getTextEditor("name")->setText("Command bass");
    renameBox->exitModalState(1);
    pump();
    require(rig.controller.document().tracks[1].name == "Command bass" && rig.controller.undoLabel() == "Rename track",
        "accepting the dialog executes the named rename command");
    require(rig.controller.undo() && sameContent(rig.controller.document(), baseline), "one undo restores the old name");
    juce::Button* addButton = nullptr;
    for (auto* child : rig.view.getChildren())
        if (child->getName() == "Add track") addButton = dynamic_cast<juce::Button*>(child);
    require(addButton != nullptr, "the add-track toolbar button exists");
    clickButton(*addButton);
    require(rig.controller.document().trackCount() == 5 && rig.controller.undoLabel() == "Add track",
        "the toolbar also creates a track through a command");
    require(rig.controller.undo() && sameContent(rig.controller.document(), baseline),
        "toolbar and dialog commands each commit once without legacy notifications");
    rig.view.onStructureChanged = {};
    rig.view.trackMenuLauncher = {};
    rig.view.rebuildGrid();

    // The rows follow the tracks: adding one adds a row, deleting one takes a row away.
    require(strip.trackAt(strip.rowBounds(4).getCentreY()) == -1, "there is no fifth row yet");
    require(rig.controller.addTrack(), "a track can be added");
    rig.view.rebuildGrid();
    require(strip.trackAt(strip.rowBounds(4).getCentreY()) == 4 && rig.view.clipSlot(4, 3) != nullptr, "a new track gets a row of clips and a header");
    require(rig.view.clipArea(4, 0).getY() == strip.rowBounds(4).translated(strip.getX(), strip.getY()).getY(), "lined up with each other");
    require(rig.controller.deleteTrack(0), "a track can be deleted");
    rig.view.rebuildGrid();
    require(strip.trackAt(strip.rowBounds(4).getCentreY()) == -1 && rig.view.clipSlot(4, 0) == nullptr, "and its row goes");
    // The header shows each track's own name, in the order they are in.
    require(rig.controller.moveTrack(0, 1), "a track can be moved");
    rig.view.rebuildGrid();
    rig.view.refreshFromDocument();
    const auto image = rig.snapshot();
    require(rig.controller.document().tracks[0].name == "Track 3" && image.getWidth() > 0, "tracks keep their order after a move");
}

// INST-06 / INST-05: a track playing a drum or string preset offers its drum or string settings in its menu.
static void soundSettingsMenu() {
    Rig rig;
    namespace cmd = alien::command;
    require(cmd::CommandEngine(rig.controller).execute(cmd::SetTrackSound{0, 22, false}).ok
            && cmd::CommandEngine(rig.controller).execute(cmd::SetTrackSound{1, 35, false}).ok
            && cmd::CommandEngine(rig.controller).execute(cmd::SetTrackSound{2, 9, false}).ok, "a drum, a bowed string and an organ track");
    rig.view.rebuildGrid();
    std::vector<std::pair<int, juce::String>> items;   // id and text of every enabled item
    std::vector<juce::String> headings;               // submenus
    std::function<void(int)> chosen;
    rig.view.trackMenuLauncher = [&](juce::PopupMenu menu, std::function<void(int)> done) {
        items.clear(); headings.clear();
        juce::PopupMenu::MenuItemIterator it(menu, true);
        while (it.next()) {
            const auto& item = it.getItem();
            if (item.subMenu != nullptr) headings.push_back(item.text);
            else if (item.itemID != 0 && item.isEnabled) items.emplace_back(item.itemID, item.text);
        }
        chosen = std::move(done);
    };
    const auto has = [&](const juce::String& text) { return std::find(headings.begin(), headings.end(), text) != headings.end(); };
    const auto idOf = [&](const juce::String& text) {
        for (const auto& [id, t] : items) if (t == text) return id;
        return 0;
    };
    const auto& d = rig.controller.document();
    rig.click(centre(rig.strip().nameRect(0)), rightButton);
    require(has("Drum settings") && !has("String settings") && idOf("+7 semitones") != 0, "a drum track offers drum settings");
    chosen(idOf("+7 semitones"));
    require(d.tracks[0].settings.drum.tune == 7.0f && rig.engine.tracks[0].snapshot().drum.tune == 7.0f
            && rig.controller.undoLabel() == "Set track drum settings", "choosing one sets it as one Undo step, and the engine plays it");
    rig.click(centre(rig.strip().nameRect(1)), rightButton);
    require(has("String settings") && has("Bow pressure") && idOf("+0.30") != 0, "a bowed string track offers string settings with the bow");
    chosen(idOf("+0.30"));   // the first +0.30 is brightness
    require(d.tracks[1].settings.strings.brightness == 0.3f, "a string setting is set");
    rig.click(centre(rig.strip().nameRect(2)), rightButton);
    require(!has("Drum settings") && !has("String settings"), "an organ track offers neither");
    require(rig.controller.undo() && d.tracks[1].settings.strings.isDefault(), "Undo takes it back");
    rig.view.trackMenuLauncher = {};
    std::puts("PASS: Session track sound settings menu");
}

static void muteSoloCommandHistory() {
    Rig rig;
    auto& c = rig.controller;
    auto& strip = rig.strip();
    c.selectClip(3, 2);
    require(c.setTrackVolume(0, .5) && c.setTrackPan(0, -.25) && c.setTrackSolo(2, true), "prepare mix settings");
    c.markAsNewBaseline();
    const auto baseline = c.document();
    rig.engine.requestedPianoRollClip[0].store(1);
    int legacyCommits = 0;
    rig.view.onTrackMixEdited = [&](int track, bool committed) {
        ++legacyCommits;
        c.trackSettingsEdited(track);
        if (committed) c.commit("Legacy mix");
    };
    rig.click(centre(strip.ledRect(0)));
    require(c.document().tracks[0].settings.mute && rig.muted(0) && c.undoLabel() == "Set track mute"
        && c.isDirty() && rig.mixCommands == std::vector<int>{0} && legacyCommits == 0,
        "mute click uses the named command, commits once and refreshes without the legacy callback");
    require(c.undo() && !c.canUndo() && !c.isDirty() && sameContent(c.document(), baseline) && !rig.muted(0),
        "one undo restores document, live mute and clean baseline");
    require(c.redo() && rig.muted(0) && c.document().tracks[0].settings.mute, "redo restores mute");
    rig.click(centre(strip.ledRect(0)));
    require(!rig.muted(0) && !c.document().tracks[0].settings.mute && c.undoLabel() == "Set track mute", "second mute click unmutes through a command");
    require(c.undo() && rig.muted(0), "undo unmute restores mute");
    require(c.undo() && sameContent(c.document(), baseline), "restore baseline and redo for refusal checks");
    const auto redoLabel = c.redoLabel();
    const auto notifications = rig.mixCommands.size();
    c.setExternalBusy(true);
    rig.click(centre(strip.ledRect(0)));
    rig.click(centre(strip.ledRect(1)), rightButton);
    rig.click(centre(strip.soloRect(1)));
    c.setExternalBusy(false);
    require(sameContent(c.document(), baseline) && !rig.muted(0) && !rig.soloed(1) && rig.soloed(2)
        && c.canRedo() && c.redoLabel() == redoLabel && rig.mixCommands.size() == notifications && legacyCommits == 0,
        "all three busy controls refuse without live writes, notifications or lost redo");
    require(c.redo() && rig.muted(0) && c.undo(), "redo still works after busy refusal");
    rig.click(centre(strip.ledRect(1)), rightButton);
    require(rig.soloed(1) && rig.soloed(2) && c.document().tracks[1].settings.solo && c.undoLabel() == "Set track solo",
        "right-click light solo is a named additive command");
    require(c.undo() && !rig.soloed(1) && rig.soloed(2) && sameContent(c.document(), baseline), "one undo restores the previous solo set");
    require(c.redo() && rig.soloed(1) && rig.soloed(2), "redo restores additive solo");
    rig.click(centre(strip.soloRect(1)));
    require(!rig.soloed(1) && rig.soloed(2) && !c.document().tracks[1].settings.solo && c.undoLabel() == "Set track solo",
        "the S button unsolos through the same command without clearing another solo");
    require(c.undo() && rig.soloed(1) && c.redo() && !rig.soloed(1), "S button command undo and redo restore live solo");
    require(c.document().selectedTrack == 3 && c.document().selectedScene == 2 && rig.requested(0) == 1
        && rig.gain(0) == .5f && rig.pan(0) == -.25f && legacyCommits == 0,
        "mute/solo preserve selection, queued launch and unrelated mix settings");
}

static void volumePanCommandHistory() {
    Rig rig;
    auto& c = rig.controller; auto& strip = rig.strip();
    c.selectClip(3, 2); c.setTrackSolo(2, true); c.markAsNewBaseline();
    const auto baseline = c.document();
    rig.engine.requestedPianoRollClip[0].store(1);
    int legacy = 0;
    rig.view.onTrackMixEdited = [&](int track, bool committed) { ++legacy; c.trackSettingsEdited(track); if (committed) c.commit("Legacy"); };
    const auto volume = centre(strip.volumeRect(0)), pan = centre(strip.panRect(0));
    strip.mouseDown(mouse(strip, volume));
    strip.mouseDrag(mouse(strip, {volume.x, volume.y - 10}, leftButton, 1, true));
    require(c.isDirty() && c.undoLabel() == "Set track volume" && c.document().tracks[0].settings.gain == rig.gain(0),
        "drag updates named document/live gain and history immediately");
    juce::Thread::sleep(alien::DocumentHistory::coalesceMilliseconds + 20);
    strip.mouseDrag(mouse(strip, {volume.x, volume.y - 30}, leftButton, 1, true));
    strip.mouseUp(mouse(strip, volume));
    const float gained = rig.gain(0);
    require(gained == 1.36f && c.undo() && !c.canUndo() && !c.isDirty() && sameContent(c.document(), baseline),
        "a drag stays one undo step across a pause longer than the wheel grouping window");
    require(c.redo() && rig.gain(0) == gained, "redo restores the final drag value");
    rig.drag(volume, {volume + juce::Point<int>(0, 10)});
    const auto second = rig.gain(0);
    require(second != gained && c.undo() && rig.gain(0) == gained, "a separate drag on the same control is a separate undo step");
    require(c.redo() && rig.gain(0) == second, "separate gesture redo");
    rig.drag(pan, {pan + juce::Point<int>(0, 20)});
    require(rig.pan(0) == -.24f && c.undoLabel() == "Set track pan", "pan gesture uses its named command");
    require(c.undo() && rig.pan(0) == 0 && rig.gain(0) == second, "pan undo leaves volume alone");
    const auto notifications = rig.mixCommands.size(); const auto redo = c.redoLabel();
    rig.click(pan); rig.click(pan, leftButton, 2); // already centred: both are no-ops
    require(c.canRedo() && c.redoLabel() == redo && rig.mixCommands.size() == notifications, "unchanged click/reset preserve redo and emit no edit");
    c.setExternalBusy(true);
    rig.drag(volume, {volume + juce::Point<int>(0, -30)});
    rig.click(volume, leftButton, 2);
    strip.mouseWheelMove(mouse(strip, pan), juce::MouseWheelDetails{0, .2f, false, false, false});
    c.setExternalBusy(false);
    require(rig.gain(0) == second && rig.pan(0) == 0 && c.canRedo() && rig.mixCommands.size() == notifications,
        "busy drag, reset and wheel refuse without document/live writes, history loss or notifications");
    c.markAsNewBaseline();
    const auto beforeWheel = c.document();
    for (int i = 0; i < 2; ++i) strip.mouseWheelMove(mouse(strip, pan), juce::MouseWheelDetails{0, .2f, false, false, false});
    require(rig.pan(0) == .16f && c.undo() && !c.canUndo() && sameContent(c.document(), beforeWheel), "rapid wheel changes group in one named undo step");
    require(c.redo() && rig.pan(0) == .16f, "wheel redo");
    rig.click(pan, leftButton, 2);
    require(rig.pan(0) == 0 && c.undo() && rig.pan(0) == .16f, "double-click reset is a separate named undo step");
    require(legacy == 0 && c.document().selectedTrack == 3 && c.document().selectedScene == 2
        && rig.requested(0) == 1 && rig.soloed(2), "knob commands preserve unrelated mix, selection and queued playback without legacy commits");
    c.markAsNewBaseline();
    strip.mouseDown(mouse(strip, volume));
    strip.mouseDrag(mouse(strip, {volume.x, volume.y - 10}, leftButton, 1, true));
    const float accepted = rig.gain(0);
    c.setExternalBusy(true);
    strip.mouseDrag(mouse(strip, {volume.x, volume.y - 20}, leftButton, 1, true));
    strip.mouseUp(mouse(strip, volume)); c.setExternalBusy(false);
    require(rig.gain(0) == accepted && c.undo() && !c.canUndo(), "becoming busy cancels further events while preserving the accepted prefix as one undo step");
    strip.mouseDown(mouse(strip, volume));
    require(c.moveTrack(0, 1), "move the gesture's row before its next queued event"); c.commit("Move row");
    const auto moved = c.document(); const auto count = rig.mixCommands.size();
    strip.mouseDrag(mouse(strip, {volume.x, volume.y - 20}, leftButton, 1, true)); strip.mouseUp(mouse(strip, volume));
    require(sameContent(c.document(), moved) && rig.mixCommands.size() == count && strip.knobReadout().isEmpty(), "a stale drag cannot edit a replacement row");
}

// The light is small, so its click zone reaches a few pixels past the drawn circle; further out is something else.
static void lightHitArea() {
    ui::StudioLookAndFeel look;
    juce::LookAndFeel::setDefaultLookAndFeel(&look);
    Rig rig;
    auto& strip = rig.strip();
    const auto led = strip.ledRect(1);
    rig.click({led.getRight() + 2, led.getCentreY()});
    require(rig.muted(1), "a click just right of the light mutes");
    rig.click({led.getX() - 2, led.getCentreY()});
    require(!rig.muted(1), "and one just left of it unmutes");
    rig.click({led.getCentreX(), led.getBottom() + 2});
    require(rig.muted(1), "and one just below it mutes");
    rig.click({led.getCentreX(), led.getY() - 2});
    require(!rig.muted(1), "and one just above it unmutes");
    rig.click({led.getRight() + 6, led.getCentreY()});
    require(!rig.muted(1) && rig.controller.document().selectedTrack == 1, "six pixels away it is the row, not the light: the track is selected and nothing is muted");
}

// While a knob is dragged a bubble says what its value is.
static void knobReadouts() {
    ui::StudioLookAndFeel look;
    juce::LookAndFeel::setDefaultLookAndFeel(&look);
    Rig rig;
    auto& strip = rig.strip();
    require(strip.knobReadout().isEmpty(), "no bubble when no knob is being dragged");
    const auto pan = centre(strip.panRect(0));
    strip.mouseDown(mouse(strip, pan));
    strip.mouseDrag(mouse(strip, {pan.x, pan.y - 25}, leftButton, 1, true));
    require(strip.knobReadout() == "Pan R 30", "dragging the pan knob up 25 px reads 'Pan R 30'");
    strip.mouseDrag(mouse(strip, {pan.x, pan.y + 25}, leftButton, 1, true));
    require(strip.knobReadout() == "Pan L 30", "and down 25 px reads 'Pan L 30'");
    strip.mouseDrag(mouse(strip, pan, leftButton, 1, true));
    require(strip.knobReadout() == "Pan centre", "and back where it started reads 'Pan centre'");
    strip.mouseUp(mouse(strip, pan));
    require(strip.knobReadout().isEmpty(), "the bubble goes when the knob is let go");
    const auto volume = centre(strip.volumeRect(0));
    strip.mouseDown(mouse(strip, volume));
    strip.mouseDrag(mouse(strip, {volume.x, volume.y - 25}, leftButton, 1, true));
    require(strip.knobReadout() == "Volume " + mixer_text::gainToText(130.0) && strip.knobReadout().endsWith("dB"), "dragging the volume knob up 25 px reads its level in dB");
    strip.mouseUp(mouse(strip, volume));
}

// ---- tooltips ---------------------------------------------------------------------------------
static void tooltips() {
    Rig rig;
    auto& strip = rig.strip();
    auto tip = [&](juce::Point<int> p) { strip.mouseMove(mouse(strip, p)); return strip.getTooltip(); };
    require(tip(centre(strip.ledRect(0))).containsIgnoreCase("mute") && tip(centre(strip.ledRect(0))).containsIgnoreCase("solo"), "the light's tooltip says it mutes and soloes");
    require(tip({strip.ledRect(0).getRight() + 2, strip.ledRect(0).getCentreY()}).containsIgnoreCase("mute"), "and so does the margin around it that a click counts for");
    require(tip(centre(strip.soloRect(0))).containsIgnoreCase("solo"), "the S button says it soloes");
    require(tip(centre(strip.stopRect(0))).containsIgnoreCase("stop"), "the stop button says it stops the track");
    require(tip(centre(strip.panRect(0))).containsIgnoreCase("pan") && tip(centre(strip.volumeRect(0))).containsIgnoreCase("volume"), "the knobs say what they are");
    const auto name = tip(centre(strip.nameRect(1)));
    require(name.contains(rig.controller.document().tracks[1].name) && name.containsIgnoreCase("double-click to rename"), "the name button's tooltip names the track and what a click does");
    strip.mouseExit(mouse(strip, {0, 0}));
    require(strip.getTooltip().isEmpty(), "no tooltip when the mouse is away");
    require(tip({40, strip.rowBounds(0).getBottom() + 2}).isEmpty(), "none between rows either");
}

// ---- the header follows the Mixer's values ---------------------------------------------------
static void followsMixer() {
    ui::StudioLookAndFeel look;
    juce::LookAndFeel::setDefaultLookAndFeel(&look);
    Rig rig;
    auto& strip = rig.strip();
    // The Mixer writes the same atomics; the header shows them without being told (it repaints from them).
    rig.engine.tracks[1].mute.store(true);
    rig.engine.tracks[2].gain.store(0.0f);
    rig.engine.tracks[3].pan.store(-1.0f);
    strip.refresh();
    const auto image = rig.snapshot();
    const auto origin = strip.getPosition();
    auto at = [&](juce::Point<int> p) { return image.getPixelAt(origin.x + p.x, origin.y + p.y); };
    require(at(centre(strip.ledRect(0))).getBrightness() > 0.6f && at(centre(strip.ledRect(1))).getBrightness() < 0.35f, "a track muted in the Mixer shows a dark light here");
}

// ---- what it looks like ------------------------------------------------------------------------
// A session with something in it: clips, a muted track, a soloed one, knobs off centre, two clips playing.
static void dress(Rig& rig);

static void headerLook() {
    ui::StudioLookAndFeel look;
    juce::LookAndFeel::setDefaultLookAndFeel(&look);
    {
        Rig rig;
        dress(rig);
        auto& strip = rig.strip();
        const auto image = rig.snapshot();
        const auto origin = strip.getPosition();
        auto at = [&](juce::Point<int> p) { return image.getPixelAt(origin.x + p.x, origin.y + p.y); };
        const auto trackColour = [&](int t) { return ui::trackColour(rig.controller.document().tracks[static_cast<std::size_t>(t)].colour); };
        // Track 3 is the soloed one, so it is the only audible track: its light is lit in its colour, the others are dark, and the muted track is ringed.
        const auto lit = at(centre(strip.ledRect(2)));
        require(lit.getRed() > 200 && lit.getBlue() < 140 && lit.getBrightness() > 0.7f, "the light of an audible track glows in the track's colour");
        require(at(centre(strip.ledRect(0))).getBrightness() < 0.3f && at(centre(strip.ledRect(3))).getBrightness() < 0.3f, "tracks silenced by another track's solo have a dark light");
        auto ringPixel = [&](int t) {   // the mute ring is 8.5 px from the light's centre
            const auto c = centre(strip.ledRect(t));
            for (const int dx : {-9, -8, 8, 9}) { const auto p = at({c.x + dx, c.y}); if (p.getRed() > 190 && p.getGreen() > 140 && p.getBlue() < 120) return true; }
            return false;
        };
        require(ringPixel(1) && !ringPixel(0) && !ringPixel(2), "a muted track's light is ringed and no other is");
        // The solo and stop buttons light when they are on / the track is playing.
        auto solo = [&](int t) { return at({strip.soloRect(t).getX() + 3, strip.soloRect(t).getCentreY()}); };
        require(solo(2).getBlue() > 200 && solo(2).getRed() < 120 && solo(0).getBlue() < 120, "a soloed track's S button is lit blue and the others are not");
        auto stop = [&](int t) { return at(centre(strip.stopRect(t))); };
        require(stop(0).getGreen() > 180 && stop(0).getRed() < 120 && stop(2).getGreen() > 180, "the stop button of a playing track shows a lit square");
        require(stop(1) == ui::colours::textFaint, "a stopped track shows the inactive square");
        // The selected track's row has a bar in the track's colour at its left edge.
        const auto bar = at({1, strip.rowBounds(2).getCentreY()});
        require(bar.getRed() > 200 && bar.getBlue() < 140, "the selected track has a bar in its colour at the left edge");
        require(at({1, strip.rowBounds(1).getCentreY()}).getBrightness() < 0.25f, "and no other track does");
        // The name button is raised and has grip lines at its right end; the selected track's is lighter.
        const auto name = strip.nameRect(0);
        require(at({name.getX() + 30, name.getY() + 2}).getBrightness() > at({name.getX() + 30, name.getBottom() - 3}).getBrightness(), "the name button is raised: lighter at the top than the bottom");
        const int gripX = name.getRight() - 15;
        for (int line = 0; line < 4; ++line)
            require(at({gripX + 3 * line, name.getCentreY()}).getBrightness() + 0.03f < at({gripX + 3 * line + 2, name.getCentreY()}).getBrightness(), "the name button has four grip lines");
        require(at({name.getX() + 40, name.getY() + 4}).getBrightness() < at({strip.nameRect(2).getX() + 40, strip.nameRect(2).getY() + 4}).getBrightness(), "the selected track's name button is lighter");
        (void) trackColour;
    }
    {   // The knobs' pointers follow their values.
        Rig rig;
        rig.engine.tracks[0].gain.store(0.0f);  rig.engine.tracks[0].pan.store(-1.0f);
        rig.engine.tracks[1].gain.store(2.0f);  rig.engine.tracks[1].pan.store(1.0f);
        rig.strip().refresh();
        auto& strip = rig.strip();
        const auto image = rig.snapshot();
        const auto origin = strip.getPosition();
        auto at = [&](juce::Point<int> p) { return image.getPixelAt(origin.x + p.x, origin.y + p.y); };
        for (const auto& knob : {std::pair<int, bool>{0, true}, {0, false}}) {   // (track, isPan): value at the lower end
            const auto c = centre(knob.second ? strip.panRect(knob.first) : strip.volumeRect(knob.first));
            require(at({c.x - 4, c.y + 3}).getBrightness() > 0.7f && at({c.x + 3, c.y + 3}).getBrightness() < 0.5f, "a knob at its lowest points to the lower left");
        }
        for (const auto& knob : {std::pair<int, bool>{1, true}, {1, false}}) {
            const auto c = centre(knob.second ? strip.panRect(knob.first) : strip.volumeRect(knob.first));
            require(at({c.x + 3, c.y + 3}).getBrightness() > 0.7f && at({c.x - 4, c.y + 3}).getBrightness() < 0.5f, "a knob at its highest points to the lower right");
        }
        const auto c = centre(strip.volumeRect(2));   // untouched: straight up
        require(at({c.x, c.y - 5}).getBrightness() > 0.7f && at({c.x - 4, c.y + 3}).getBrightness() < 0.5f && at({c.x + 3, c.y + 3}).getBrightness() < 0.5f, "a knob at its default points straight up");
        // A knob off its default has a dot in the track's colour at the tip of its pointer; one at its default does not.
        const auto moved = centre(strip.volumeRect(0)), rest = centre(strip.volumeRect(2));
        const auto dot = at({moved.x - 6, moved.y + 6});
        require(dot.getGreen() > 190 && dot.getRed() < 140 && dot.getBlue() > 140, "a knob off its default shows a dot in its track's colour (track 1 is teal)");
        const auto panDot = at({centre(strip.panRect(0)).x - 6, centre(strip.panRect(0)).y + 6});
        require(panDot.getSaturation() > 0.4f && at({centre(strip.panRect(2)).x, centre(strip.panRect(2)).y - 8}).getSaturation() < 0.2f, "the pan knob shows the dot too when it is off centre");
        const auto none = at({rest.x, rest.y - 8});
        require(none.getSaturation() < 0.2f && dot.getSaturation() > 0.4f, "and a knob at its default shows none (the end of its pointer stays grey)");
    }
}

// PITCH-01 part 2: the note rows of the Edit note pitch dialog list each note and report only the sliders that moved.
static void notePitchRows() {
    const std::vector<alien::pitch_notes::Note> notes{{0, 24000, 69.0}, {30000, 60000, 64.4}, {70000, 90000, 60.0}};
    SessionView::NotePitchRows rows(notes, 48000.0);
    require(rows.sliders.size() == 3 && rows.labels.size() == 3 && rows.getHeight() == 3 * SessionView::NotePitchRows::rowHeight, "one row per note");
    require(rows.labels[0]->getText().contains("A3") || rows.labels[0]->getText().contains("A"), "a row names its note");
    require(rows.edits().empty(), "nothing moved, nothing to apply");
    rows.sliders[1]->setValue(-2.5, juce::dontSendNotification);
    const auto edits = rows.edits();
    require(edits.size() == 1 && edits[0].start == 30000 && edits[0].end == 60000 && std::abs(edits[0].semitones + 2.5) < 1e-9, "only the moved note is an edit");
    rows.sliders[0]->setValue(99.0, juce::dontSendNotification);
    require(std::abs(rows.sliders[0]->getValue()) <= alien::pitch_notes::maxSemitones, "a slider stops at twelve semitones");
    require(rows.vibratos.size() == 3 && rows.vibratos[2]->getValue() == 100.0, "each note has a vibrato depth, unchanged at 100%");
    rows.sliders[0]->setValue(0.0, juce::dontSendNotification); rows.sliders[1]->setValue(0.0, juce::dontSendNotification);
    rows.vibratos[2]->setValue(50.0, juce::dontSendNotification);
    const auto depth = rows.edits();
    require(depth.size() == 1 && depth[0].start == 70000 && depth[0].semitones == 0.0 && std::abs(depth[0].vibrato - 0.5) < 1e-9, "a depth change alone is an edit");
    rows.vibratos[2]->setValue(500.0, juce::dontSendNotification);
    require(rows.vibratos[2]->getValue() == 200.0, "depth stops at 200%");
    rows.vibratos[2]->setValue(100.0, juce::dontSendNotification);
    require(rows.formants.size() == 3 && rows.formants[0]->getValue() == 0.0 && rows.edits().empty(), "each note has its formants, unmoved at first");
    rows.formants[0]->setValue(-3.0, juce::dontSendNotification);
    const auto formant = rows.edits();
    require(formant.size() == 1 && formant[0].start == 0 && formant[0].semitones == 0.0 && formant[0].vibrato == 1.0 && std::abs(formant[0].formant + 3.0) < 1e-9, "a formant move alone is an edit");
    require(rows.formants[0]->getRight() <= rows.getWidth() && rows.formants[0]->getWidth() > 150 && rows.vibratos[0]->getRight() <= rows.formants[0]->getX(), "and all three sliders fit the row");
}

// PARITY-39: the note rows of the Edit note timing dialog report only the sliders that moved, as frames.
static void noteTimingRows() {
    const std::vector<alien::pitch_notes::Note> notes{{0, 24000, 69.0}, {30000, 60000, 64.4}, {70000, 90000, 60.0}};
    SessionView::NoteTimingRows rows(notes, 48000.0);
    require(rows.sliders.size() == 3 && rows.labels.size() == 3 && rows.getHeight() == 3 * SessionView::NoteTimingRows::rowHeight, "one timing row per note");
    require(rows.edits().empty(), "nothing moved, nothing to apply");
    rows.sliders[1]->setValue(-250.0, juce::dontSendNotification);
    const auto edits = rows.edits();
    require(edits.size() == 1 && edits[0].start == 30000 && edits[0].end == 60000 && edits[0].shift == -12000, "only the moved note is an edit, in frames");
    rows.sliders[0]->setValue(5000.0, juce::dontSendNotification);
    require(rows.sliders[0]->getValue() <= alien::pitch_notes::maxShiftSeconds * 1000.0, "a slider stops at one second");
    rows.sliders[0]->setValue(0.0, juce::dontSendNotification); rows.sliders[1]->setValue(0.0, juce::dontSendNotification);
    require(rows.lengths.size() == 3 && rows.lengths[2]->getValue() == 100.0, "each note has a length, unchanged at 100%");
    rows.lengths[2]->setValue(150.0, juce::dontSendNotification);
    const auto stretched = rows.edits();
    require(stretched.size() == 1 && stretched[0].start == 70000 && stretched[0].shift == 0 && stretched[0].grow == 10000, "a length change alone is an edit, in frames");
    rows.lengths[2]->setValue(1.0, juce::dontSendNotification);
    require(rows.lengths[2]->getValue() == 50.0, "length stops at half");
}

// PARITY-39: the audio clip editor renders off the message thread; Save makes a new clip as one Undo step.
static void writePng(const juce::Image& image, const char* directory, const juce::String& name);
static void clipEditorChecks() {
    Rig rig;
    auto& c = rig.controller;
    const auto folder = juce::File::getSpecialLocation(juce::File::tempDirectory).getChildFile("alien-clip-editor-test");
    folder.deleteRecursively();
    rig.view.generatedAudioFolder = [folder] { return folder; };
    auto audio = std::make_shared<SessionAudioClip>();
    audio->sampleRate = 8000; audio->channels = 1; audio->frames = 8000;
    audio->left.assign(8000, 0.25f); audio->buildWaveform();
    require(command::installDecodedAudio(c, folder.getSiblingFile("alien-clip-editor-source.wav"), 0, 0, audio).ok, "install the clip editor fixture");
    c.selectClip(0, 0);
    std::function<void(int)> choose;
    std::unique_ptr<juce::Component> window;
    rig.view.linkMenuLauncher = [&](juce::PopupMenu menu, std::function<void(int)> done) {
        bool offered = false;
        for (juce::PopupMenu::MenuItemIterator it(menu); it.next();) offered = offered || (it.getItem().itemID == 24 && it.getItem().isEnabled);
        require(offered, "a decoded audio clip offers Edit audio");
        choose = std::move(done);
    };
    rig.view.windowLauncher = [&](std::unique_ptr<juce::Component> content, const juce::String&) { window = std::move(content); };
    rig.view.showLinkMenu();
    choose(24);
    auto* editor = dynamic_cast<ClipEditorView*>(window.get());
    require(editor != nullptr && editor->working() == audio, "Edit audio opens the editor on the clip's audio");
    const auto wait = [editor] { for (int i = 0; i < 200 && editor->busy(); ++i) pump(10); require(!editor->busy(), "the render finishes"); };

    const auto area = editor->waveArea();
    const auto y = area.getCentreY();
    editor->mouseDown(mouse(*editor, {area.getX(), y}));
    editor->mouseDrag(mouse(*editor, {area.getCentreX(), y}, leftButton, 1, true));
    editor->mouseUp(mouse(*editor, {area.getCentreX(), y}));
    require(editor->selectionStart() == 0 && std::abs(static_cast<int>(editor->selectionEnd()) - 4000) < 40, "a drag over the waveform selects frames");

    editor->select(0, 4000);
    clickButton(editor->cut);
    wait();
    require(editor->working()->frames == 4000 && c.document().clip(0, 0).audio == audio, "Cut changes the editor's copy, not the clip");
    clickButton(editor->undo);
    wait();
    require(editor->working()->frames == 8000, "Undo edit takes the last edit back");
    editor->select(0, 0);   // nothing selected: the whole clip
    editor->gainDb.setValue(6.0, juce::dontSendNotification);
    clickButton(editor->gain);
    wait();
    require(std::abs(editor->working()->left[4000] - 0.498816f) < 1.0e-4f, "Gain with no selection changes the whole clip");
    clickButton(editor->normalise);
    wait();
    require(std::abs(editor->working()->left[4000] - 0.891251f) < 1.0e-4f, "Normalise brings the peak to -1 dBFS");
    clickButton(editor->fadeIn); wait();
    require(editor->working()->left[0] == 0.0f, "Fade in starts from silence");
    clickButton(editor->fadeOut); wait();
    clickButton(editor->reverse); wait();
    require(editor->working()->left[7999] == 0.0f, "Fade out and Reverse run on the whole clip");

    const auto* before = c.document().clip(0, 1).audio.get();
    require(before == nullptr, "the next cell is empty before saving");
    clickButton(editor->save);
    require(c.document().clip(0, 1).audio && c.document().clip(0, 0).audio == audio, "Save makes a new clip in the next empty cell and keeps the original");
    require(c.undo() && !c.document().clip(0, 1).audio, "one Undo removes the edited clip");
    window.reset();
    folder.deleteRecursively();
    if (const char* directory = std::getenv("ALIEN_SNAPSHOT_DIR")) {   // the editor's layout, to look at
        ui::StudioLookAndFeel look;
        juce::LookAndFeel::setDefaultLookAndFeel(&look);
        auto tone = std::make_shared<SessionAudioClip>();
        tone->sampleRate = 8000; tone->channels = 2; tone->frames = 16000;
        for (int i = 0; i < 16000; ++i) {
            const float s = 0.6f * std::sin(0.3f * static_cast<float>(i)) * std::abs(std::sin(0.0011f * static_cast<float>(i)));
            tone->left.push_back(s); tone->right.push_back(0.5f * s);
        }
        ClipEditorView shot(tone);
        shot.select(3000, 7000);
        writePng(shot.createComponentSnapshot(shot.getLocalBounds()), directory, "clip-editor.png");
        juce::LookAndFeel::setDefaultLookAndFeel(nullptr);
    }
}

// PARITY-39: the editor's spectrogram view: a time and frequency box, then lower or remove it.
static void spectrogramChecks() {
    ui::StudioLookAndFeel look;
    juce::LookAndFeel::setDefaultLookAndFeel(&look);
    auto audio = std::make_shared<SessionAudioClip>();
    audio->sampleRate = 16000; audio->channels = 1; audio->frames = 16000;
    for (int i = 0; i < 16000; ++i) {
        const double t = 2.0 * juce::MathConstants<double>::pi * i / 16000.0;
        audio->left.push_back(static_cast<float>(0.25 * std::sin(500.0 * t) + 0.25 * std::sin(3000.0 * t)));
    }
    audio->buildWaveform();
    ClipEditorView editor(audio);
    const auto wait = [&editor] {
        for (int i = 0; i < 300 && (editor.busy() || !editor.pictureReady()); ++i) pump(10);
        require(!editor.busy() && editor.pictureReady(), "the spectrogram and its render finish");
    };
    require(!editor.removeBox.isVisible() && !editor.lowerBox.isVisible(), "the box buttons belong to the spectrogram");
    clickButton(editor.spectrogram);
    wait();
    require(editor.removeBox.isVisible() && editor.lowerBox.isVisible(), "Spectrogram shows the box buttons");
    {   // A row of the picture covers many bins at the top of a log scale: a steady tone must still show brightly.
        const auto area = editor.waveArea();
        const auto image = editor.createComponentSnapshot(editor.getLocalBounds());
        for (const double hz : {500.0, 3000.0}) {
            const int y = area.getBottom() - juce::roundToInt(std::log(hz / 20.0) / std::log(8000.0 / 20.0) * area.getHeight());
            float brightest = 0.0f;
            for (int row = y - 2; row <= y + 2; ++row) brightest = std::max(brightest, image.getPixelAt(area.getCentreX(), row).getBrightness());
            require(brightest > 0.75f, "each tone shows as a bright line");
        }
    }

    const auto area = editor.waveArea();
    const juce::Point<int> corner(area.getX() + area.getWidth() / 4, area.getY() + 10), other(area.getRight() - area.getWidth() / 4, area.getCentreY());
    editor.mouseDown(mouse(editor, corner));
    editor.mouseDrag(mouse(editor, other, leftButton, 1, true));
    editor.mouseUp(mouse(editor, other));
    require(std::abs(static_cast<int>(editor.selectionStart()) - 4000) < 40 && std::abs(static_cast<int>(editor.selectionEnd()) - 12000) < 40, "the box's sides are times");
    require(editor.boxHighHz() > 5000.0 && editor.boxHighHz() < 8000.0 && editor.boxLowHz() > 200.0 && editor.boxLowHz() < 800.0, "and its top and bottom frequencies, on a log scale");

    const auto level = [&editor](double hz) {
        double re = 0.0, im = 0.0;
        for (int i = 4000; i < 12000; ++i) {
            const double phase = 2.0 * juce::MathConstants<double>::pi * hz * i / 16000.0;
            re += editor.working()->left[static_cast<std::size_t>(i)] * std::cos(phase); im += editor.working()->left[static_cast<std::size_t>(i)] * std::sin(phase);
        }
        return 2.0 * std::sqrt(re * re + im * im) / 8000.0;
    };
    editor.selectBox(0, 16000, 2500.0, 3500.0);
    clickButton(editor.lowerBox);
    wait();
    require(std::abs(level(3000.0) - 0.25 * 0.251189) < 0.002 && std::abs(level(500.0) - 0.25) < 0.002, "Lower box takes 12 dB off what is in the box");
    clickButton(editor.removeBox);
    wait();
    require(level(3000.0) < 0.002 && editor.selectionEnd() == 16000, "Remove box takes it out and keeps the box");
    if (const char* directory = std::getenv("ALIEN_SNAPSHOT_DIR")) {
        clickButton(editor.undo); wait();
        clickButton(editor.undo); wait();
        editor.selectBox(3000, 11000, 2000.0, 4500.0);
        writePng(editor.createComponentSnapshot(editor.getLocalBounds()), directory, "clip-editor-spectrogram.png");
    }
    clickButton(editor.spectrogram);
    require(!editor.removeBox.isVisible(), "Spectrogram again goes back to the waveform");
    juce::LookAndFeel::setDefaultLookAndFeel(nullptr);
}

static void tileLook() {
    ui::StudioLookAndFeel look;
    juce::LookAndFeel::setDefaultLookAndFeel(&look);
    const auto teal = juce::Colour(0xff4fe0b6);
    auto draw = [&](SessionClipButton::Visual v, int width = 200) {
        SessionClipButton b;
        b.setSize(width, SessionView::rowHeight);
        b.setVisual(v);
        return b.createComponentSnapshot(b.getLocalBounds(), true, 1.0f);
    };
    SessionClipButton::Visual idle;
    idle.kind = SessionClipButton::Kind::midi; idle.colour = teal; idle.label = "4 notes";
    auto playing = idle; playing.playing = true;
    SessionClipButton::Visual empty;
    const auto imIdle = draw(idle), imPlaying = draw(playing), imEmpty = draw(empty);
    const int w = 200, h = SessionView::rowHeight;
    const juce::Point<int> face{w - 14, h / 2};                         // clear of the launch button and the label
    const juce::Point<int> triangle{static_cast<int>(SessionClipButton::launchWidth / 2), h / 2};

    // A clip is a tile in its track's colour, dimmer until it plays.
    const auto idleFace = imIdle.getPixelAt(face.x, face.y), playingFace = imPlaying.getPixelAt(face.x, face.y);
    require(idleFace.getGreen() > idleFace.getRed() + 15 && idleFace.getBrightness() > 0.35f && idleFace.getBrightness() < 0.75f, "an idle clip is a tile in its track's colour, dimmed");
    require(playingFace.getGreen() > 180 && playingFace.getRed() < 150 && playingFace.getBrightness() > idleFace.getBrightness() + 0.1f, "a playing clip is brighter");
    // The clip's label is drawn.
    int labelPixels = 0;
    for (int y = 8; y < h - 8; ++y) for (int x = static_cast<int>(SessionClipButton::launchWidth) + 6; x < 90; ++x) if (imIdle.getPixelAt(x, y).getBrightness() > 0.85f) ++labelPixels;
    require(labelPixels > 15, "a clip shows its label");
    // Raised: lighter along the top than the bottom.
    require(imIdle.getPixelAt(face.x, 4).getBrightness() > imIdle.getPixelAt(face.x, h - 5).getBrightness(), "clip tiles are raised: lighter at the top than the bottom");
    // The launch button: a darker square with a white triangle on it.
    require(imIdle.getPixelAt(triangle.x, triangle.y).getBrightness() > 0.8f && imIdle.getPixelAt(4, h / 2).getBrightness() < idleFace.getBrightness(), "an idle clip has a white launch triangle on a darker button");
    require(imPlaying.getPixelAt(triangle.x, triangle.y).getBrightness() < 0.2f, "a playing clip's triangle is dark on the bright tile");
    // An empty slot is a dark tile with a dim triangle (a little brighter than the tile), also raised.
    const auto emptyFace = imEmpty.getPixelAt(face.x, face.y);
    require(emptyFace.getBrightness() < 0.3f && imEmpty.getPixelAt(triangle.x, triangle.y).getBrightness() > emptyFace.getBrightness() + 0.05f, "an empty slot is dark with a dim launch triangle");
    require(imEmpty.getPixelAt(face.x, 4).getBrightness() > imEmpty.getPixelAt(face.x, h - 5).getBrightness(), "and raised");
    auto emptyPlaying = empty; emptyPlaying.playing = true;
    require(draw(emptyPlaying).getPixelAt(triangle.x, triangle.y).getBrightness() > imEmpty.getPixelAt(triangle.x, triangle.y).getBrightness() + 0.15f, "an empty slot the track is sitting on has a lit triangle");
    // Hover and press. (The button is painted directly with the state a mouse would give it.)
    auto drawState = [&](SessionClipButton::Visual v, bool over, bool down) {
        SessionClipButton b;
        b.setSize(w, h);
        b.setVisual(v);
        juce::Image image(juce::Image::ARGB, w, h, true);
        juce::Graphics g(image);
        g.fillAll(juce::Colour(0xff101114));
        b.paintButton(g, over, down);
        return image;
    };
    const auto hovered = drawState(idle, true, false), pressed = drawState(idle, true, true);
    require(hovered.getPixelAt(face.x, face.y).getBrightness() > idleFace.getBrightness() + 0.01f, "a clip under the mouse is a little lighter");
    require(pressed.getPixelAt(face.x, face.y).getBrightness() > hovered.getPixelAt(face.x, face.y).getBrightness() + 0.01f, "and one being pressed is lighter again");
    auto labelOf = [&](const juce::Image& image) {
        int n = 0;
        for (int y = 8; y < h - 8; ++y) for (int x = static_cast<int>(SessionClipButton::launchWidth) + 6; x < 90; ++x) if (image.getPixelAt(x, y).getBrightness() > 0.45f) ++n;
        return n;
    };
    require(labelOf(drawState(empty, true, false)) > 10 && labelOf(imEmpty) == 0, "an empty slot under the mouse says 'Empty'; at rest it says nothing");
    require(drawState(empty, true, false).getPixelAt(face.x, face.y).getBrightness() > emptyFace.getBrightness() + 0.01f, "and is a little lighter");
    // Progress along the bottom of a playing MIDI clip.
    auto progressing = playing; progressing.progress = 0.5f;
    const auto imProgress = draw(progressing);
    const int barY = h - 4;
    require(imProgress.getPixelAt(40, barY).getBrightness() + 0.08f < imProgress.getPixelAt(w - 30, barY).getBrightness(), "a playing clip shows how far through it is");
    require(std::abs(imPlaying.getPixelAt(40, barY).getBrightness() - imPlaying.getPixelAt(w - 30, barY).getBrightness()) < 0.05f, "and none when its position is unknown");
    // Offline audio is red and cannot be mistaken for a clip; audio has its waveform badge.
    auto offline = idle; offline.kind = SessionClipButton::Kind::offline; offline.label = "missing.wav";
    const auto imOffline = draw(offline);
    require(imOffline.getPixelAt(face.x - 14, face.y).getRed() > imOffline.getPixelAt(face.x - 14, face.y).getGreen() + 15, "an offline clip is red");
    auto audio = idle; audio.kind = SessionClipButton::Kind::audio; audio.label = "loop.wav";
    const auto imAudio = draw(audio);
    int badge = 0;
    for (int y = 10; y < h - 10; ++y) for (int x = w - 21; x < w - 7; ++x) if (imAudio.getPixelAt(x, y).getBrightness() > 0.75f) ++badge;
    int noBadge = 0;
    for (int y = 10; y < h - 10; ++y) for (int x = w - 21; x < w - 7; ++x) if (imIdle.getPixelAt(x, y).getBrightness() > 0.75f) ++noBadge;
    require(badge > noBadge + 5, "an audio clip has a waveform badge");
    // Selected: a white outline. Queued: an amber outline that blinks (so check it differs from none in either phase).
    auto selected = idle; selected.selected = true;
    require(draw(selected).getPixelAt(1, h / 2).getBrightness() > 0.8f && imIdle.getPixelAt(1, h / 2).getBrightness() + 0.2f < draw(selected).getPixelAt(1, h / 2).getBrightness(), "the selected clip has a white outline");
    auto queued = idle; queued.queued = true;
    const auto q = draw(queued).getPixelAt(1, h / 2), n = imIdle.getPixelAt(1, h / 2);
    require(std::abs(q.getRed() - n.getRed()) + std::abs(q.getGreen() - n.getGreen()) + std::abs(q.getBlue() - n.getBlue()) > 40, "a queued clip has an amber outline");
}

static void sceneAndTrackLook() {
    ui::StudioLookAndFeel look;
    juce::LookAndFeel::setDefaultLookAndFeel(&look);
    Rig rig;
    dress(rig);
    const auto image = rig.snapshot();
    auto at = [&](juce::Point<int> p) { return image.getPixelAt(p.x, p.y); };
    // Scene buttons are raised; a scene that is playing is tinted green.
    const auto scene = rig.view.sceneArea(1);
    require(at({scene.getRight() - 12, scene.getY() + 3}).getBrightness() > at({scene.getRight() - 12, scene.getBottom() - 4}).getBrightness(), "scene buttons are raised: lighter at the top than the bottom");
    const auto playingScene = at({rig.view.sceneArea(0).getRight() - 12, rig.view.sceneArea(0).getCentreY()});
    require(playingScene.getGreen() > playingScene.getRed() + 12, "a scene with a clip playing is tinted green");
    require(at({scene.getRight() - 12, scene.getCentreY()}).getGreen() <= at({scene.getRight() - 12, scene.getCentreY()}).getRed() + 12, "and one with none is not");
    // The corner's Stop all is raised too.
    const auto stopAll = rig.view.stopAllArea();
    require(at({stopAll.getRight() - 12, stopAll.getY() + 3}).getBrightness() > at({stopAll.getRight() - 12, stopAll.getBottom() - 4}).getBrightness(), "Stop all is raised");
    // The tiles in place: a clip playing in the grid is lit; the selected one is outlined; the queued one blinks an outline.
    const auto playingClip = rig.view.clipArea(0, 0), idleClip = rig.view.clipArea(0, 3);
    require(at({playingClip.getRight() - 14, playingClip.getCentreY()}).getBrightness() > at({idleClip.getRight() - 14, idleClip.getCentreY()}).getBrightness() + 0.1f, "in the grid, the playing clip is brighter than an idle one on the same track");
    const auto selectedClip = rig.view.clipArea(2, 1);
    require(at({selectedClip.getX() + 1, selectedClip.getCentreY()}).getBrightness() > 0.8f, "the selected clip is outlined in white");
    const auto queuedClip = rig.view.clipArea(3, 3);
    const auto queuedBefore = at({queuedClip.getX() + 1, queuedClip.getCentreY()});
    rig.engine.requestedPianoRollClip[3].store(-1);
    rig.view.refreshClips();
    const auto queuedAfter = rig.snapshot().getPixelAt(queuedClip.getX() + 1, queuedClip.getCentreY());
    require(std::abs(queuedBefore.getRed() - queuedAfter.getRed()) + std::abs(queuedBefore.getGreen() - queuedAfter.getGreen()) + std::abs(queuedBefore.getBlue() - queuedAfter.getBlue()) > 40, "a queued clip in the grid has an outline that goes when it is not queued");
}

// ---- screenshots -------------------------------------------------------------------------------
static void writePng(const juce::Image& image, const char* directory, const juce::String& name) {
    if (directory == nullptr) return;
    juce::File(directory).createDirectory();
    juce::FileOutputStream out(juce::File(directory).getChildFile(name));
    require(out.openedOk(), "can write the screenshot");
    out.setPosition(0); out.truncate();
    juce::PNGImageFormat().writeImageToStream(image, out);
}
static bool hasDetail(const juce::Image& image) {
    std::set<juce::uint32> colours;
    for (int y = 0; y < image.getHeight(); y += 3) for (int x = 0; x < image.getWidth(); x += 3) colours.insert(image.getPixelAt(x, y).getARGB());
    return colours.size() > 12;
}
static void dress(Rig& rig) {
    for (int t = 0; t < 4; ++t) for (int s = 0; s < 4; ++s) if ((t + s) % 3 != 1) rig.fillClip(t, s);
    rig.engine.tracks[1].mute.store(true);
    rig.engine.tracks[2].solo.store(true);
    rig.engine.tracks[0].gain.store(0.62f);
    rig.engine.tracks[3].pan.store(-0.45f);
    rig.engine.tracks[2].gain.store(1.4f);
    rig.engine.activePianoRollClip[0].store(0);
    rig.engine.sessionTrackPositions[0].store(21000);
    rig.engine.activePianoRollClip[2].store(2);
    rig.engine.requestedPianoRollClip[3].store(3);
    rig.controller.selectClip(2, 1);
    rig.view.refreshFromDocument();
    rig.view.refreshClips();
}
static void snapshots() {
    ui::StudioLookAndFeel look;
    juce::LookAndFeel::setDefaultLookAndFeel(&look);
    const char* directory = std::getenv("ALIEN_SNAPSHOT_DIR");
    {
        Rig rig(1280, 720);
        dress(rig);
        const auto image = rig.snapshot();
        require(image.getWidth() == rig.view.getWidth() && image.getHeight() == rig.view.getHeight() && hasDetail(image), "the session page draws real content");
        writePng(image, directory, "session-4x4.png");
    }
    {
        Rig rig(1280, 720);
        for (int i = 0; i < 10; ++i) rig.controller.addTrack();
        for (int i = 0; i < 4; ++i) rig.controller.addScene();
        rig.view.rebuildGrid();
        for (int t = 0; t < 14; t += 2) for (int s = 0; s < 8; s += 3) rig.fillClip(t, s);
        rig.view.refreshClips();
        rig.controller.selectClip(5, 2);
        rig.view.refreshFromDocument();
        writePng(rig.snapshot(), directory, "session-14x8.png");
    }
    {
        Rig rig(900, 640);
        dress(rig);
        writePng(rig.snapshot(), directory, "session-narrow.png");
    }
}

// The Copy / link menu for the selected cell (T1-03 B2a).
static void sliceSessionAudioMenu() {
    Rig rig;
    auto& c = rig.controller;
    const auto path = juce::File::getSpecialLocation(juce::File::tempDirectory).getChildFile("menu-slice.wav");
    const auto install = [&](float sample) {
        auto audio = std::make_shared<SessionAudioClip>();
        audio->sampleRate = 8000; audio->channels = 1; audio->frames = 80;
        audio->left.assign(80, sample); audio->buildWaveform();
        require(alien::command::installDecodedAudio(c,path, 0, 0, audio).ok, "install Session slice menu fixture");
        return audio;
    };
    install(.2f);
    c.selectClip(0, 0);
    std::function<void(int)> choose;
    rig.view.linkMenuLauncher = [&](juce::PopupMenu menu, std::function<void(int)> done) {
        for (juce::PopupMenu::MenuItemIterator it(menu); it.next();) {
            if (it.getItem().itemID == 8 && it.getItem().isEnabled) { choose = std::move(done); return; }
        }
        require(false, "slice action is enabled for decoded Session audio");
    };
    rig.view.showLinkMenu();
    const auto current = install(.3f);
    choose(8);
    require(!c.document().tracks[0].drumAssets[0], "menu refuses a replaced audio asset");
    rig.view.showLinkMenu();
    rig.engine.recording.phase.store(RecordControls::countIn);
    choose(8);
    require(!c.document().tracks[0].drumAssets[0], "queued menu refuses during count-in");
    rig.engine.recording.phase.store(RecordControls::idle);
    rig.view.showLinkMenu();
    choose(8);
    require(c.document().tracks[0].drumAssets[7] &&
            c.document().tracks[0].drumAssets[7]->sliceSource == current &&
            c.undoLabel() == "Slice sample to 8 pads", "Session menu publishes the current sample as one kit edit");
    const int channel = c.document().channelRack.channelCount;
    const auto bytes = c.availableAudioBytes();
    rig.view.linkMenuLauncher = [&](juce::PopupMenu menu, std::function<void(int)> done) {
        for (juce::PopupMenu::MenuItemIterator it(menu); it.next();) {
            const auto& item = it.getItem();
            if (item.itemID == 9 || item.itemID == 10)
                require(item.isEnabled, "both Quick Sample options are enabled for decoded Session audio");
        }
        choose = std::move(done);
    };
    rig.view.showLinkMenu();
    choose(9);
    require(c.document().channelRack.channelCount == channel + 1
        && c.rackChannelAudio(channel) == current.get() && c.availableAudioBytes() == bytes
        && c.undoLabel() == "Quick sample", "quick sample shares audio and creates one Undo step");
    require(c.undo() && c.document().channelRack.channelCount == channel
        && c.document().clip(0, 0).audio == current, "Undo removes the sampler while preserving the source clip");
    require(c.redo() && c.rackChannelAudio(channel) == current.get(), "Redo restores the shared sampler");
    require(c.undo(), "remove the regular sampler before creating a granular sampler");
    rig.view.showLinkMenu();
    choose(10);
    require(c.document().channelRack.channelCount == channel + 1
        && c.document().channelRack.channels[static_cast<std::size_t>(channel)].granular.on
        && c.rackChannelAudio(channel) == current.get() && c.availableAudioBytes() == bytes,
        "Session Quick Granular Sample reuses decoded audio and enables grains");
    require(c.undoLabel() == "Quick granular sample" && c.undo()
        && c.document().channelRack.channelCount == channel && c.document().clip(0, 0).audio == current,
        "one Undo removes the granular sampler and keeps the Session clip");
    // Quick slice (T2-01): the whole sample on one channel and four equal slices of it after, in one Undo step.
    rig.view.showLinkMenu();
    choose(3200 + 4);
    require(c.document().channelRack.channelCount == channel + 5, "Quick slice adds the sampler and four slices");
    require(c.undoLabel() == "Quick slice", "as one Undo step");
    require(c.rackChannelAudio(channel) == current.get(), "sharing the clip's decoded audio");
    require(c.availableAudioBytes() == bytes, "without decoding it again");
    require(c.document().channelRack.info[static_cast<std::size_t>(channel + 1)].sliceStart == 0
        && c.document().channelRack.info[static_cast<std::size_t>(channel + 4)].sliceEnd == static_cast<std::int64_t>(current->frames),
        "and the slices cover the whole clip");
    require(c.undo() && c.document().channelRack.channelCount == channel && c.document().clip(0, 0).audio == current,
            "one Undo removes the sampler and every slice");
    require(c.redo() && c.document().channelRack.channelCount == channel + 5, "Redo restores them");
    require(c.undo(), "remove the slices again");
    {
        SessionClip streamed; streamed.audioFilePath = "C:/tones/none.wav";
        require(!command::quickSliceToRack(c, streamed, 4).ok, "audio that is not decoded is refused");
        SessionClip clip = c.document().clip(0, 0);
        require(!command::quickSliceToRack(c, clip, 1).ok && !command::quickSliceToRack(c, clip, 17).ok, "fewer than two or more than sixteen slices are refused");
        require(c.document().channelRack.channelCount == channel, "refusals change nothing");
    }
    // Quick multisample (T2-01): two decoded clips share their audio as zones on one new channel's keys.
    {
        const auto make = [](float level) {
            auto clip = std::make_shared<SessionAudioClip>();
            clip->sampleRate = 8000; clip->channels = 1; clip->frames = 800; clip->left.assign(800, level);
            clip->buildWaveform();
            return clip;
        };
        const auto lowPath = juce::File::getSpecialLocation(juce::File::tempDirectory).getChildFile("Keys C3.wav");
        const auto highPath = juce::File::getSpecialLocation(juce::File::tempDirectory).getChildFile("Keys C5.wav");
        require(alien::command::installDecodedAudio(c, lowPath, 1, 0, make(0.2f)).ok && alien::command::installDecodedAudio(c, highPath, 2, 0, make(0.4f)).ok,
                "install two clips for a multisample");
        const auto before = c.document().channelRack.channelCount;
        const auto bytesBefore = c.availableAudioBytes();
        const auto result = command::quickMultisampleToRack(c, {c.document().clip(1, 0), c.document().clip(2, 0)});
        require(result.ok && result.changed && c.document().channelRack.channelCount == before + 1 && c.undoLabel() == "Quick multisample",
                "Quick multisample adds one channel as one Undo step");
        require(c.availableAudioBytes() == bytesBefore, "and shares the clips' audio instead of decoding it again");
        require(c.undo() && c.document().channelRack.channelCount == before, "one Undo removes it");
        // From the menu: the scene's audio clips (the selected cell's, and the two installed above) become one multisample.
        rig.view.showLinkMenu();
        choose(3300);
        require(c.document().channelRack.channelCount == before + 1 && c.undoLabel() == "Quick multisample",
                "the clip menu's Multisample this scene's clips makes one channel");
        require(c.undo() && c.document().channelRack.channelCount == before, "and one Undo removes it");
        rig.view.showLinkMenu();
        choose(3301);
        require(c.document().channelRack.channelCount == before, "a track with one audio clip is not a multisample");
        require(!command::quickMultisampleToRack(c, {c.document().clip(1, 0)}).ok, "one clip is not a multisample");
        require(!command::quickMultisampleToRack(c, {c.document().clip(1, 0), c.document().clip(1, 0)}).ok, "the same file twice is refused");
        require(c.document().channelRack.channelCount == before, "refusals change nothing");
        require(c.undo() && c.undo(), "remove the two installs");
    }
    // Quick resynthesis (T2-01): this fixture is 80 frames of a flat level, with no pitch, so nothing changes.
    const auto label = c.undoLabel();
    rig.view.showLinkMenu();
    choose(11);
    require(c.document().channelRack.channelCount == channel && c.undoLabel() == label,
            "Quick resynthesis of audio without a pitch changes nothing");
    {
        auto tone = std::make_shared<SessionAudioClip>();
        tone->sampleRate = 8000; tone->channels = 1; tone->frames = 16000; tone->left.resize(16000);
        for (std::size_t i = 0; i < tone->left.size(); ++i) tone->left[i] = 0.4f * std::sin(static_cast<float>(i) * 0.2f);
        tone->buildWaveform();
        const auto tonePath = juce::File::getSpecialLocation(juce::File::tempDirectory).getChildFile("session-resynthesis-tone.wav");
        require(alien::command::installDecodedAudio(c, tonePath, 1, 0, tone).ok, "install a tone in another Session cell");
        const auto clip = c.document().clip(1, 0);
        const auto result = command::quickResynthesisToRack(c, clip);
        const auto& made = c.document().channelRack.channels[static_cast<std::size_t>(channel)].resynthesis;
        require(result.ok && result.changed && made.on && std::abs(made.fundamental() - 254.65f) < 1.0f && c.undoLabel() == "Quick resynthesis",
                "Quick resynthesis of a tone measures it and turns resynthesis on, as one Undo step");
        require(c.undo() && c.document().channelRack.channelCount == channel, "and one Undo removes it");
        require(c.undo(), "remove the tone's install");
        SessionClip streamed; streamed.audioFilePath = "C:/tones/none.wav";
        require(!command::quickResynthesisToRack(c, streamed).ok, "audio that is not decoded is refused");
    }

}

static void linkMenu() {
    Rig rig;
    auto& c = rig.controller;
    rig.fillClip(0, 0);
    juce::PopupMenu shown; std::function<void(int)> choose;
    rig.view.linkMenuLauncher = [&](juce::PopupMenu m, std::function<void(int)> done) { shown = std::move(m); choose = std::move(done); };
    int changed = 0;
    rig.view.onCellContentChanged = [&] { ++changed; };
    const auto enabled = [&](int id) {
        for (juce::PopupMenu::MenuItemIterator it(shown); it.next();) if (it.getItem().itemID == id) return it.getItem().isEnabled;
        return false;
    };
    c.selectClip(0, 0); rig.view.showLinkMenu();
    require(enabled(1) && !enabled(2) && !enabled(3) && !enabled(4), "a filled cell can be copied; nothing to paste or unlink yet");
    choose(1);
    c.selectClip(1, 2); rig.view.showLinkMenu();
    require(enabled(2) && enabled(3) && !enabled(1), "after Copy, an empty cell offers both pastes");
    choose(3);
    require(changed == 1 && c.document().linkedCells(1, 2) == 2 && c.undoLabel() == "Paste linked clip", "Paste linked here links the cell");
    rig.view.refreshClips();
    c.selectClip(0, 0); rig.view.showLinkMenu();
    bool namesOther = false;
    for (juce::PopupMenu::MenuItemIterator it(shown); it.next();) namesOther = namesOther || it.getItem().text == "Make unique (linked with 1 other cell)";
    require(enabled(4) && namesOther, "Make unique says how many cells it is linked with");
    choose(4);
    require(changed == 2 && c.document().linkedCells(0, 0) == 1 && c.document().linkedCells(1, 2) == 1, "and makes the cell its own again");
    std::cout << "PASS: the Copy / link menu\n";
}

static void rackLaunchMenu() {
    Rig rig;
    auto& c = rig.controller;
    require(rack_cmd::CommandEngine(c).batch({rack_cmd::CloneRackPattern{0}}, "Second pattern").changed, "second rack source");
    c.selectRackPattern(0); c.markAsNewBaseline();
    const auto before = c.document();
    const auto second = c.channelRack().clips[1];
    std::function<void(int)> choose;
    rig.view.rackMenuLauncher = [&](juce::PopupMenu, std::function<void(int)> done) { choose = std::move(done); };
    rig.view.showRackClipMenu(); choose(2);
    require(rig.engine.requestedRackClip.load() == second && rig.engine.playing.load()
        && c.channelRack().selectedPattern == 0 && sameContent(before, c.document()) && !c.canUndo() && !c.isDirty(),
        "Perform launch addresses the shared source without selection, edit, dirty state or undo");
    std::uint64_t opened{};
    rig.view.onEditRackClip = [&](std::uint64_t id) { opened = id; };
    rig.view.showRackClipMenu(); choose(1002);
    require(opened == second && rig.engine.requestedRackClip.load() == second, "Edit opens the same source without launching another clip");
    rig.view.showRackClipMenu(); choose(2000);
    require(rig.engine.requestedRackClip.load() == 0, "menu offers quantized rack stop");
    rig.view.showRackClipMenu();
    require(alien::command::CommandEngine(c).execute(alien::command::DeleteRackPattern{1}).changed, "remove a source while popup is open"); choose(2);
    require(rig.engine.requestedRackClip.load() == 0, "a stale menu cannot launch whichever slot replaced its source");
    c.setExternalBusy(true); require(!c.launchRackClip(c.channelRack().clips[0]), "busy launches refused"); c.setExternalBusy(false);
    rig.engine.patternMode.store(2); require(!c.launchRackClip(c.channelRack().clips[0]), "Song playback is not silently replaced");
    c.newProject();
    require(rig.engine.requestedRackClip.load() == rack::RackPlayer::noLaunchRequest && !rig.engine.rackPerformMode.load(),
            "new document clears pending rack launches and Perform mode");
    rig.engine.patternMode.store(1);
    require(rack_cmd::CommandEngine(c).batch({rack_cmd::CreateRackPattern{}}, "New pattern").changed, "new source for undo");
    const auto removed = c.channelRack().clips[1];
    require(c.launchRackClip(removed) && c.undo(), "undo creation with launch still pending");
    require(rack_cmd::CommandEngine(c).batch({rack_cmd::CreateRackPattern{}}, "Another pattern").changed, "a different source after undo");
    require(c.channelRack().clips[1] != removed && !c.launchRackClip(removed),
            "undo followed by creation cannot redirect an old launch to a different clip");
}

static void savedRackAssignmentMenu() {
    Rig rig;
    auto& c = rig.controller;
    const auto source = c.channelRack().clips[0];
    std::function<void(int)> choose;
    rig.view.linkMenuLauncher = [&](juce::PopupMenu, std::function<void(int)> done) { choose = std::move(done); };
    c.selectClip(0, 0); rig.view.showLinkMenu(); choose(1000);
    require(c.document().clip(0, 0).rackClip == source && rig.view.clipSlot(0, 0)->getButtonText().contains("Rack"),
            "the assignment submenu creates a labelled saved rack cell");
    clickButton(*rig.view.clipSlot(0, 0));
    require(rig.engine.requestedTrackRackClip[0].load() == source, "the actual tile launches the composite source");
    rig.view.showLinkMenu(); choose(5);
    require(c.timeline().regions.size() == 1 && c.timeline().regions[0].isPattern() && c.timeline().regions[0].rackClip == source,
            "the placement menu places that same shared rack source in Song");
    require(c.copyCell(0, 0), "copy bound rack cell"); c.selectClip(1, 1);
    rig.view.showLinkMenu(); choose(2);
    require(c.document().clip(1, 1).rackClip != 0 && c.document().clip(1, 1).rackClip != source,
            "Paste a copy creates an independent composite source");
    require(c.undo() && c.document().clip(1, 1).isEmpty() && c.redo(), "assignment copies have one-step undo and redo");
    const auto other = c.document().clip(1, 1).rackClip;
    require(alien::command::CommandEngine(c).execute(alien::command::AssignRackClip{1, 0, other}).changed, "a scene accepts a different source on another row");
    rig.engine.activeTrackRackClip[0].store(source); rig.engine.activeTrackRackClip[1].store(other);
    rig.view.refreshClips();
    require(rig.view.clipSlot(0, 0)->getButtonText().contains("Playing") && rig.view.clipSlot(1, 0)->getButtonText().contains("Playing"),
        "overlapping rack tiles report their own row's playing state");
    rig.engine.activeTrackRackClip[0].store(0); rig.view.refreshClips();
    require(!rig.view.clipSlot(0, 0)->getButtonText().contains("Playing") && rig.view.clipSlot(1, 0)->getButtonText().contains("Playing"),
        "stopping one row leaves the other tile's playing state visible");
    juce::Button* rackButton = nullptr;
    for (auto* child : rig.view.getChildren())
        if (child->getName() == "Launch or edit a Channel Rack clip") rackButton = dynamic_cast<juce::Button*>(child);
    require(rackButton && rackButton->getButtonText() == "Rack playing...", "rack summary includes Session-owned occurrences");
    std::cout << "PASS: saved rack assignment, tile launch, independent paste and Song placement menu\n";
}

static void midiClipMenuCommands() {
    auto rig=std::make_unique<Rig>();auto& c=rig->controller;
    juce::PopupMenu shown;std::function<void(int)> choose;int notifications=0;
    rig->view.linkMenuLauncher=[&](juce::PopupMenu menu,std::function<void(int)> done){shown=std::move(menu);choose=std::move(done);};
    rig->view.onCellContentChanged=[&]{++notifications;};
    const auto enabled=[&](int id){for(juce::PopupMenu::MenuItemIterator it(shown);it.next();)if(it.getItem().itemID==id)return it.getItem().isEnabled;return false;};
    c.selectClip(0,0);c.markAsNewBaseline();rig->view.showLinkMenu();
    require(enabled(6) && !enabled(7),"empty cell offers creation but not duplication");choose(6);
    require(c.document().cellClip(0,0) && c.undoLabel()=="Create MIDI clip" && notifications==1,"menu creation uses one command-owned edit");
    rig->view.showLinkMenu();require(!enabled(6) && enabled(7),"explicit empty MIDI clip is occupied and can be duplicated");choose(7);
    require(c.document().selectedScene==1 && c.document().cellClip(0,1) && c.document().linkOf(0,0)!=c.document().linkOf(0,1)
        && c.undoLabel()=="Duplicate clip" && notifications==2,"menu duplication selects a free cell and independent content");
    require(c.undo() && !c.document().cellClip(0,1) && c.document().selectedScene==0,"one undo removes the menu duplicate and restores selection");
    require(c.undo() && !c.document().cellClip(0,0) && !c.canUndo(),"no legacy host commit duplicates clip history");
    require(c.redo() && c.redo(),"redo both menu clip commands");
    c.selectClip(2,2);rig->view.showLinkMenu();auto stale=choose;
    require(c.moveTrack(2,1),"reorder while menu is open");c.commit("Move row");const auto moved=c.document();stale(6);
    require(sameContent(c.document(),moved) && notifications==2,"stale cell menu cannot create on a replacement track");
    c.setExternalBusy(true);rig->view.showLinkMenu();require(!enabled(6) && !enabled(7),"busy menu disables MIDI edits");c.setExternalBusy(false);
    rig->view.linkMenuLauncher={};rig->view.onCellContentChanged={};
    std::cout<<"PASS: Session clip command menu, destination selection, single history steps and stale identities\n";
}

#include "SampleDropFixture.h"

static void sampleDropChecks() {
    SampleDropFixture audio; ToneEngine engine; ProjectController c(engine); SessionView view(c, engine); view.setSize(1200, 700);
    juce::Component source; const auto desc = sampledrag::encode(audio.file);
    using Details = juce::DragAndDropTarget::SourceDetails;
    const auto cell = view.clipArea(1, 1).getCentre();
    Details drag(desc, &source, cell);
    require(view.isInterestedInDragSource(drag) && view.sampleDropCell(cell) == std::pair<int,int>{1,1}, "Session drop resolves pointed cell");
    require(!view.isInterestedInDragSource(Details("other payload", &source, cell)), "Session ignores other drags");
    require(view.sampleDropCell(view.sceneArea(1).getCentre()).first < 0, "scene header cannot receive sample");
    c.setExternalBusy(true); view.itemDropped(drag); require(!c.document().cellClip(1,1), "busy drop does not mutate cell"); c.setExternalBusy(false);
    view.itemDragEnter(drag); view.itemDropped(drag); SampleDropFixture::wait(c);
    require(c.document().clip(1,1).isAudioClip() && !c.document().cellClip(0,1), "drop imports into pointer cell rather than selected cell");
    const auto id = c.document().cellClip(1,1); view.itemDropped(drag); require(!c.isBusy() && c.document().cellClip(1,1) == id, "occupied drop preserves clip");
    c.undo(); require(!c.document().cellClip(1,1), "Session drop has one Undo step"); c.redo(); require(c.document().clip(1,1).isAudioClip(), "Session drop redo restores clip");
    view.itemDragExit(drag);
}

// Files from Explorer: the real window route (peer -> component under the pointer -> nearest interested parent), then the import.
static void explorerDropChecks() {
    SampleDropFixture audio; ToneEngine engine; ProjectController c(engine); SessionView view(c, engine); view.setSize(1200, 700);
    const juce::StringArray one{audio.file.getFullPathName()};
    const juce::StringArray both{audio.file.getFullPathName(), audio.file.getFullPathName()};
    const auto cell = view.clipArea(1, 1).getCentre();
    require(view.isInterestedInFileDrag(one), "Session takes an audio file from Explorer");
    require(view.isInterestedInFileDrag(both), "several audio files still reach the view, to say why they are refused");
    require(!view.isInterestedInFileDrag({"C:\\clips\\groove.mid"}) && !view.isInterestedInFileDrag({"C:\\notes.txt"}) && !view.isInterestedInFileDrag({"relative.wav"}),
            "Session leaves MIDI, other files and relative paths alone");

    view.fileDragEnter(one, cell.x, cell.y); require(view.sampleDropTarget() == std::pair<int,int>{1,1}, "hovering marks the cell under the pointer");
    view.fileDragExit(one); require(view.sampleDropTarget().first < 0, "leaving clears the mark");
    view.fileDragEnter(both, cell.x, cell.y); require(view.sampleDropTarget().first < 0, "several files mark nothing");
    view.filesDropped(both, cell.x, cell.y);
    require(!c.isBusy() && !c.document().cellClip(1, 1) && view.sampleDropTarget().first < 0, "several files import nothing");

    view.setVisible(true); view.addToDesktop(0);
    auto* peer = view.getPeer(); require(peer != nullptr, "Session has a window");
    juce::ComponentPeer::DragInfo info; info.files = one; info.position = cell;
    require(peer->handleDragMove(info) && view.sampleDropTarget() == std::pair<int,int>{1,1}, "a window-level drag reaches the view through the clip button under it");
    require(peer->handleDragDrop(info), "the window takes the drop");
    juce::MessageManager::getInstance()->runDispatchLoopUntil(50); SampleDropFixture::wait(c);
    require(c.document().clip(1, 1).isAudioClip() && !c.document().cellClip(0, 1), "a window-level drop imports into the pointed cell");
    c.undo(); require(!c.document().cellClip(1, 1), "an Explorer drop has one Undo step");
    view.removeFromDesktop();
}

static void sceneMenuCommands() {
    Rig rig; auto& c = rig.controller; auto& view = rig.view;
    int refresh = 0; view.onStructureChanged = [&] { ++refresh; };
    std::function<void(int)> choose; juce::PopupMenu menu;
    view.sceneMenuLauncher = [&](juce::PopupMenu shown, std::function<void(int)> callback) { menu = std::move(shown); choose = std::move(callback); };
    const auto open = [&](int scene) { view.sceneLauncher(scene)->onRightClick(); };
    const int original = c.document().sceneCount();
    const int track = c.document().selectedTrack;
    const int requested = rig.engine.requestedPianoRollClip[static_cast<std::size_t>(track)].load();
    const auto pendingScene = rig.engine.synchronizedSceneLaunch.load();
    open(1);
    int selectScene = 0;
    for (juce::PopupMenu::MenuItemIterator item(menu); item.next();)
        if (item.getItem().text == "Select scene without launching" && item.getItem().isEnabled)
            selectScene = item.getItem().itemID;
    require(selectScene != 0, "the scene menu offers selection without launch");
    choose(selectScene);
    require(c.document().selectedScene == 1 && c.document().selectedTrack == track && !c.canUndo()
        && rig.engine.requestedPianoRollClip[static_cast<std::size_t>(track)].load() == requested
        && rig.engine.synchronizedSceneLaunch.load() == pendingScene, "scene selection keeps the current track and queues no playback");
    open(0); choose(2);
    require(c.document().sceneCount() == original + 1 && c.undoLabel() == "Duplicate scene" && refresh == 1, "scene menu owns one named command commit and refreshes host");
    require(c.undo() && c.document().sceneCount() == original && !c.canUndo(), "one Undo removes scene duplicate without a legacy step"); view.rebuildGrid();
    open(0); auto stale = choose; require(c.moveScene(0, 1), "stale menu fixture reorder"); c.commit("Fixture reorder");
    stale(5); require(c.document().sceneCount() == original, "stale scene menu cannot delete replacement row"); view.rebuildGrid();
    std::function<void(const juce::String&)> rename;
    view.namePrompt = [&](const juce::String&, const juce::String&, std::function<void(const juce::String&)> done) { rename = std::move(done); };
    open(0); choose(1); const auto renamedId = c.document().scenes[0].id;
    require(c.moveScene(0, 1), "pending rename fixture reorder"); c.commit("Move fixture"); rename("My scene");
    require(c.document().scenes[1].id == renamedId && c.document().scenes[1].name == "My scene", "deferred scene rename follows identity without extra commit");
    c.setExternalBusy(true); view.rebuildGrid(); open(0);
    for (juce::PopupMenu::MenuItemIterator item(menu); item.next();) if (item.getItem().itemID > 0) require(!item.getItem().isEnabled, "scene menu actions disabled while busy");
    const auto label = c.undoLabel(); choose(2); require(c.undoLabel() == label && c.document().sceneCount() == original, "busy scene menu refuses queued action");
    c.setExternalBusy(false);
    // Follow action (T2-05): choosing a bar count on a scene with none follows on to the next scene; an action keeps the bars.
    view.rebuildGrid(); open(0);
    const auto hasDuration = [&](int bars) {
        for (juce::PopupMenu::MenuItemIterator item(menu, true); item.next();)
            if (item.getItem().itemID == SessionView::followBarsBase + bars
                && item.getItem().text == juce::String(bars) + " bars") return true;
        return false;
    };
    require(hasDuration(3) && hasDuration(12) && hasDuration(64), "the scene menu keeps the duration shortcuts");
    for (int bars = 2; bars <= alien::SceneFollow::maxBars; ++bars)
        require(hasDuration(bars), "the scene menu offers every supported duration");
    choose(SessionView::followBarsBase + 7);
    require(c.document().scenes[0].follow == alien::SceneFollow{alien::FollowAction::next, 7} && c.undoLabel() == "Set scene follow action",
            "After > 7 bars on a scene without a follow action follows on to the next scene");
    open(0); choose(SessionView::followActionBase + 6);
    require(c.document().scenes[0].follow == alien::SceneFollow{alien::FollowAction::stop, 7}, "Stop all clips keeps the bars");
    bool ticked = false;
    open(0);
    for (juce::PopupMenu::MenuItemIterator item(menu, true); item.next();)
        if (item.getItem().itemID == SessionView::followActionBase + 6) ticked = item.getItem().isTicked;
    require(ticked, "the menu ticks the scene's follow action");
    bool summarizesFollow = false;
    for (juce::PopupMenu::MenuItemIterator item(menu); item.next();)
        if (item.getItem().text == "Follow action: Stop all clips after 7 bars") summarizesFollow = true;
    require(summarizesFollow, "the scene menu summarizes the configured action and duration");
    int disable = 0;
    for (juce::PopupMenu::MenuItemIterator item(menu); item.next();)
        if (item.getItem().text == "Disable follow action" && item.getItem().isEnabled)
            disable = item.getItem().itemID;
    require(disable != 0, "the scene menu exposes a direct disable action");
    choose(disable);
    require(c.document().scenes[0].follow.action == alien::FollowAction::none,
        "the direct action disables the follow action");
    require(c.undo() && c.document().scenes[0].follow == alien::SceneFollow{alien::FollowAction::stop, 7},
        "one Undo restores the configured action and duration");
    const auto previousFollow = c.document().scenes[0].follow;
    const auto targetFollow = c.document().scenes[1].follow;
    open(1);
    int copy = 0;
    for (juce::PopupMenu::MenuItemIterator item(menu); item.next();)
        if (item.getItem().text == "Copy follow action from previous scene" && item.getItem().isEnabled)
            copy = item.getItem().itemID;
    require(copy != 0, "the next scene can copy a configured follow action");
    choose(copy);
    require(c.document().scenes[0].follow == previousFollow && c.document().scenes[1].follow == previousFollow,
        "copy applies the action and duration to the destination scene");
    require(c.undo() && c.document().scenes[1].follow == targetFollow,
        "one Undo restores the destination scene's previous settings");
    open(1);
    require(alien::command::CommandEngine(c).execute(alien::command::SetSceneFollowAction{0, alien::FollowAction::next, 8}).changed, "change the source while the menu is open");
    choose(copy);
    require(c.document().scenes[1].follow == targetFollow, "the menu refuses to copy stale source settings");
    require(c.undo(), "restore source fixture");
    require(c.undo() && c.undo() && c.document().scenes[0].follow.isDefault(), "each choice is one Undo step");

    // 7.4 (format 102): dual A/B probabilistic scene follow submenus.
    const auto hasMenuItemText = [&](const juce::String& wanted) {
        for (juce::PopupMenu::MenuItemIterator item(menu, true); item.next();)
            if (item.getItem().text == wanted) return true;
        return false;
    };
    const auto isTicked = [&](int itemId) {
        for (juce::PopupMenu::MenuItemIterator item(menu, true); item.next();)
            if (item.getItem().itemID == itemId) return item.getItem().isTicked;
        return false;
    };
    open(0);
    require(hasMenuItemText("Otherwise") && hasMenuItemText("Chance of the first action"),
            "scene follow menu includes Otherwise and Chance of the first action submenus");
    choose(SessionView::followActionBase + 7);   // Play this scene again
    open(0); choose(SessionView::followActionBBase + 1);   // Otherwise: Next scene
    open(0); choose(SessionView::followChanceBase + 70);   // 70%
    require(c.document().scenes[0].follow == alien::SceneFollow{alien::FollowAction::again, 4, alien::FollowAction::next, 70},
            "scene follow menu configures dual A/B actions and chance");
    open(0);
    require(isTicked(SessionView::followActionBase + 7) && isTicked(SessionView::followActionBBase + 1)
            && isTicked(SessionView::followChanceBase + 70),
            "scene follow menu ticks active action, actionB and chance");
    require(hasMenuItemText("Follow action: 70% Play this scene again, else Next scene after 4 bars"),
            "scene follow menu summarizes dual A/B split");
    choose(SessionView::followBarsBase + 2);
    require(c.document().scenes[0].follow == alien::SceneFollow{alien::FollowAction::again, 2, alien::FollowAction::next, 70},
            "changing bar duration preserves actionB and chanceA");
    open(1);
    int copyDual = 0;
    for (juce::PopupMenu::MenuItemIterator item(menu); item.next();)
        if (item.getItem().text == "Copy follow action from previous scene" && item.getItem().isEnabled)
            copyDual = item.getItem().itemID;
    require(copyDual != 0, "next scene can copy dual follow action from previous scene");
    choose(copyDual);
    require(c.document().scenes[1].follow == alien::SceneFollow{alien::FollowAction::again, 2, alien::FollowAction::next, 70},
            "Copy follow action from previous scene copies dual fields");
    require(c.undo() && c.document().scenes[1].follow.isDefault(),
            "one Undo restores destination scene from dual copy");
    open(0);
    int disableDual = 0;
    for (juce::PopupMenu::MenuItemIterator item(menu); item.next();)
        if (item.getItem().text == "Disable follow action" && item.getItem().isEnabled)
            disableDual = item.getItem().itemID;
    require(disableDual != 0, "disable action is available for dual follow");
    choose(disableDual);
    require(c.document().scenes[0].follow == alien::SceneFollow{alien::FollowAction::none, 2, alien::FollowAction::none, 100}
            && !c.document().scenes[0].follow.follows(),
            "Disable follow action clears both action and actionB and resets chanceA");
    require(c.undo() && c.document().scenes[0].follow == alien::SceneFollow{alien::FollowAction::again, 2, alien::FollowAction::next, 70},
            "one Undo restores the dual follow action");
    // Reset to default (4 bars, no follow), then pick Otherwise -> Stop all clips directly.
    require(c.undo() && c.undo() && c.undo() && c.undo() && c.document().scenes[0].follow.isDefault(),
            "undo back to default scene follow");
    open(0); choose(SessionView::followActionBBase + 6);
    require(c.document().scenes[0].follow == alien::SceneFollow{alien::FollowAction::none, 4, alien::FollowAction::stop, 50},
            "choosing Otherwise on an unconfigured scene sets 50% chance");
    open(0);
    require(hasMenuItemText("Follow action: 50% play on, else Stop all clips after 4 bars"),
            "menu summarizes 50% play on, else Stop all clips");
}

static void masterFaderCommandHistory() {
    Rig rig;auto& c=rig.controller;TrackMixerPanel panel(c,rig.engine.tracks,rig.engine.returns,rig.engine.masterControls,rig.engine.buses);
    juce::Slider* gain=nullptr;
    for(auto* child:panel.getChildren())if(auto* master=dynamic_cast<MasterChannelStrip*>(child))
        for(auto* control:master->getChildren())if(control->getName()=="Master volume")gain=dynamic_cast<juce::Slider*>(control);
    require(gain!=nullptr,"master fader is present");int refresh=0;panel.onMasterCommandExecuted=[&]{++refresh;};c.selectClip(2,2);c.markAsNewBaseline();
    gain->onDragStart();gain->setValue(75,juce::sendNotificationSync);
    juce::Thread::sleep(DocumentHistory::coalesceMilliseconds+20);gain->setValue(50,juce::sendNotificationSync);gain->onDragEnd();
    require(c.document().masterGain==.5f && rig.engine.masterControls.gain.load()==.5f && c.undoLabel()=="Set master volume" && refresh==2,"real master fader updates command-owned document/engine/history");
    require(c.undo() && !c.canUndo() && c.document().masterGain==1 && rig.engine.masterControls.gain.load()==1,"paused master drag undoes in one step");
    require(c.redo() && c.document().masterGain==.5f,"master drag redo restores final value");panel.refreshSettings();
    gain->onDragStart();gain->setValue(60,juce::sendNotificationSync);gain->onDragEnd();
    require(c.undo() && c.document().masterGain==.5f && c.canUndo(),"a second master drag is a distinct undo step");panel.refreshSettings();
    const auto notifications=refresh;gain->onDragStart();gain->onValueChange();gain->onDragEnd();
    require(c.canRedo() && refresh==notifications,"master no-op drag preserves redo and avoids host notifications");
    c.setExternalBusy(true);gain->setValue(20,juce::sendNotificationSync);c.setExternalBusy(false);
    require(c.document().masterGain==.5f && rig.engine.masterControls.gain.load()==.5f && gain->getValue()==50 && c.canRedo(),"busy master fader refuses and refreshes visible value");
    gain->setValue(30,juce::sendNotificationSync);gain->setValue(40,juce::sendNotificationSync);
    require(c.undo() && c.document().masterGain==.5f,"non-drag master edits group by timed key");panel.refreshSettings();
    gain->onDragStart();c.newProject();const auto fresh=c.document();const auto count=refresh;
    gain->setValue(10,juce::sendNotificationSync);gain->setValue(20,juce::sendNotificationSync);gain->onDragEnd();
    require(sameContent(fresh,c.document()) && rig.engine.masterControls.gain.load()==1 && refresh==count,"stale master drag cannot mutate replacement project on repeated queued updates");
    gain->onDragStart();gain->setValue(125,juce::sendNotificationSync);gain->onDragEnd();
    require(c.document().masterGain==1.25f && c.undo() && c.document().masterGain==1,"fresh master gesture works after project replacement");
    panel.refreshSettings();require(gain->getValue()==100 && gain->getDoubleClickReturnValue()==100,"master refresh and unity reset stay consistent");
}

static void removeAudioCommandButton() {
    Rig rig; auto& c=rig.controller; juce::Button* remove=nullptr;
    for(auto* child:rig.view.getChildren())if(child->getName()=="Remove audio from selected Session clip")remove=dynamic_cast<juce::Button*>(child);
    require(remove!=nullptr,"Remove audio button exists");
    auto audio=std::make_shared<SessionAudioClip>();audio->sampleRate=8000;audio->channels=1;audio->frames=80;audio->left.assign(80,.2f);audio->buildWaveform();
    require(alien::command::installDecodedAudio(c,juce::File::getSpecialLocation(juce::File::tempDirectory).getChildFile("remove-button.wav"),0,0,audio).ok,"remove button fixture");
    c.selectClip(0,0);c.markAsNewBaseline();rig.view.refreshSelectedClip();int refresh=0;
    rig.view.onCellContentChanged=[&]{++refresh;};clickButton(*remove);
    require(!c.document().clip(0,0).isAudioClip() && c.undoLabel()=="Remove audio" && refresh==1 && !remove->isEnabled(),"remove button uses command and refresh-only notification");
    require(c.undo() && !c.canUndo() && c.document().clip(0,0).audio==audio,"remove button Undo restores audio in one step");
    rig.view.refreshSelectedClip();rig.engine.recording.phase.store(RecordControls::countIn);clickButton(*remove);
    require(c.document().clip(0,0).audio==audio && refresh==1 && c.canRedo(),"queued remove button refuses during count-in and preserves redo");rig.engine.recording.phase.store(RecordControls::idle);
}

static void rackAssignmentCommandMenu() {
    Rig rig; auto& c = rig.controller; rig.fillClip(0,0); c.selectClip(0,0); c.markAsNewBaseline();
    std::function<void(int)> choose;
    rig.view.linkMenuLauncher = [&](juce::PopupMenu, std::function<void(int)> done) { choose = std::move(done); };
    int refresh = 0; rig.view.onCellContentChanged = [&] { ++refresh; }; const auto before = c.document(); rig.view.showLinkMenu(); choose(1000);
    require(c.document().clip(0,0).rackClip == c.channelRack().clips[0] && c.undoLabel() == "Assign rack clip" && refresh == 1,
        "Session assignment uses command and refresh-only host notification");
    require(c.undo() && !c.canUndo() && sameContent(before,c.document()), "rack assignment menu Undo restores replaced MIDI in one step");
    rig.view.showLinkMenu(); rig.fillClip(1,0); require(c.moveTrack(0,1), "stale rack assignment row fixture"); c.commit("Move fixture");
    const auto moved = c.document(); choose(1000);
    require(sameContent(moved,c.document()) && refresh == 1, "stale rack assignment cannot replace a different track");
}

static void allTypeDuplicateMenu() {
    Rig rig; auto& c = rig.controller;
    std::function<void(int)> choose; juce::PopupMenu shown;
    rig.view.linkMenuLauncher = [&](juce::PopupMenu menu, std::function<void(int)> done) { shown = std::move(menu); choose = std::move(done); };
    int notifications = 0;
    rig.view.onCellContentChanged = [&] { ++notifications; };
    auto audio = std::make_shared<SessionAudioClip>(); audio->sampleRate = 8000; audio->channels = 1;
    audio->frames = 80; audio->left.assign(80,.2f); audio->buildWaveform();
    require(alien::command::installDecodedAudio(c,juce::File::getSpecialLocation(juce::File::tempDirectory).getChildFile("menu-duplicate.wav"),0,0,audio).ok, "audio menu fixture");
    c.selectClip(0,0); c.markAsNewBaseline(); rig.view.showLinkMenu(); choose(7);
    require(c.document().clip(0,1).audio == audio && c.document().selectedScene == 1 && c.undoLabel() == "Duplicate clip" && notifications == 1,
        "audio duplicate menu uses one command and selects independent destination");
    require(c.undo() && !c.canUndo() && !c.document().cellClip(0,1), "audio menu Undo has no legacy second commit");
    require(alien::command::CommandEngine(c).execute(alien::command::AssignRackClip{1,0,c.channelRack().clips[0]}).changed, "rack menu fixture"); c.selectClip(1,0); c.markAsNewBaseline();
    rig.view.showLinkMenu(); choose(7);
    require(c.document().clip(1,1).rackClip && c.document().clip(1,1).rackClip != c.document().clip(1,0).rackClip && notifications == 2,
        "rack duplicate menu allocates independent pattern");
    require(c.undo() && !c.canUndo(), "rack menu undo is one step");
    rig.view.showLinkMenu(); require(c.moveTrack(1,1), "stale all-type duplicate fixture"); c.commit("Move row fixture"); const auto moved = c.document(); choose(7);
    require(sameContent(moved,c.document()) && notifications == 2, "stale duplicate source identity refuses after row reorder");
}

static void moveClipMenuCommands() {
    Rig rig; auto& c = rig.controller; rig.fillClip(0,0); c.selectClip(0,0); c.markAsNewBaseline();
    std::function<void(int)> choose;
    rig.view.linkMenuLauncher = [&](juce::PopupMenu, std::function<void(int)> done) { choose = std::move(done); };
    int selection = 0, refreshed = 0;
    rig.view.onSelectionChanged = [&] { ++selection; };
    rig.view.onCellContentChanged = [&] { ++refreshed; };
    const auto source = c.document().cellClip(0,0);
    rig.view.showLinkMenu(); choose(2000); // first empty cell: same track, next scene
    require(!c.document().cellClip(0,0) && c.document().cellClip(0,1) == source && c.document().selectedScene == 1
        && c.undoLabel() == "Move clip" && selection == 1 && refreshed == 1, "Move submenu executes command and refreshes without legacy commit");
    require(c.undo() && !c.canUndo() && c.document().selectedScene == 0 && c.document().cellClip(0,0) == source, "menu move undoes once and restores selection");
    rig.view.showLinkMenu(); rig.fillClip(0,1); const auto replacement = c.document(); choose(2000);
    require(sameContent(replacement,c.document()) && refreshed == 1, "stale destination cannot overwrite newly inserted clip");
    rig.view.showLinkMenu(); require(c.moveScene(2,1), "stale destination scene reorder fixture"); c.commit("Reorder fixture"); const auto reordered = c.document(); choose(2000);
    require(sameContent(reordered,c.document()) && refreshed == 1, "stale destination scene identity refuses after reorder");
    c.selectClip(0,0); rig.view.showLinkMenu(); rig.engine.recording.phase.store(RecordControls::countIn); const auto countIn = c.document(); choose(2000);
    require(sameContent(countIn,c.document()), "queued move refuses during count-in"); rig.engine.recording.phase.store(RecordControls::idle);
}

static void clipboardMenuCommands() {
    Rig rig; auto& c = rig.controller; rig.fillClip(0, 0); c.selectClip(0, 0);
    std::function<void(int)> choose;
    rig.view.linkMenuLauncher = [&](juce::PopupMenu, std::function<void(int)> done) { choose = std::move(done); };
    int refresh = 0;
    rig.view.onCellContentChanged = [&] { ++refresh; };
    rig.view.showLinkMenu(); choose(1); c.selectClip(1, 1); c.markAsNewBaseline();
    rig.view.showLinkMenu(); choose(2);
    require(c.undoLabel() == "Paste clip" && c.document().cellClip(1, 1) && refresh == 1,
        "Paste copy menu uses a command with refresh-only notification");
    require(c.undo() && !c.canUndo() && !c.document().cellClip(1, 1), "menu paste has one undo step");
    rig.view.showLinkMenu(); choose(3);
    require(c.document().linkOf(1, 1) == c.document().linkOf(0, 0) && c.undoLabel() == "Paste linked clip", "linked menu uses named command");
    rig.view.showLinkMenu(); choose(4);
    require(c.document().linkOf(1, 1) != c.document().linkOf(0, 0) && c.undoLabel() == "Make clip independent", "menu independence uses named all-type command");
    c.selectClip(2, 2); rig.view.showLinkMenu(); rig.fillClip(2, 2); const auto stale = c.document(); choose(2);
    require(sameContent(stale, c.document()), "stale paste cannot overwrite replacement content");
    rig.view.showLinkMenu(); const auto before = c.document(); rig.engine.recording.phase.store(RecordControls::countIn); choose(3);
    require(sameContent(before, c.document()), "queued linked paste refuses during count-in"); rig.engine.recording.phase.store(RecordControls::idle);
}

static void clearClipCommandButton() {
    Rig rig; auto& c = rig.controller;
    juce::Button* clear = nullptr;
    for (auto* child : rig.view.getChildren())
        if (child->getName() == "Clear selected Session clip") clear = dynamic_cast<juce::Button*>(child);
    require(clear != nullptr, "Session clear button exists");
    int refreshed = 0;
    rig.view.onClearClip = [&] { ++refreshed; };
    rig.fillClip(0, 0); c.selectClip(0, 0); c.markAsNewBaseline(); rig.view.refreshSelectedClip();
    clickButton(*clear);
    require(!c.document().cellClip(0, 0) && c.undoLabel() == "Clear clip" && refreshed == 1 && !clear->isEnabled(),
        "real clear control commits the command and only notifies its host to refresh");
    require(c.undo() && !c.canUndo() && c.document().clip(0, 0).notes().notes.size() == 1,
        "button clear has exactly one undo step");
    rig.view.refreshSelectedClip();
    rig.engine.recording.phase.store(RecordControls::countIn); clickButton(*clear);
    require(c.document().cellClip(0, 0) && refreshed == 1 && c.canRedo(), "queued button clear refuses during count-in without consuming redo");
    rig.engine.recording.phase.store(RecordControls::idle);
    c.setExternalBusy(true); clickButton(*clear); c.setExternalBusy(false);
    require(c.document().cellClip(0, 0) && refreshed == 1, "busy clear leaves the editor and cell intact");
    require(c.redo(), "redo clear"); rig.view.refreshSelectedClip();
    require(!clear->isEnabled(), "absent cell disables clear");
    require(command::CommandEngine(c).execute(command::CreateClip{0, 0}).changed, "empty MIDI cell fixture");
    rig.view.refreshSelectedClip(); require(clear->isEnabled(), "explicit empty MIDI identity can be cleared");
    clickButton(*clear); require(!c.document().cellClip(0, 0) && refreshed == 2, "empty MIDI clear removes its cell identity");
    require(alien::command::CommandEngine(c).execute(alien::command::AssignRackClip{0, 0, c.channelRack().clips[0]}).changed, "rack button fixture");
    rig.view.refreshSelectedClip(); clickButton(*clear);
    require(!c.document().cellClip(0, 0) && c.channelRack().patternCount > 0 && refreshed == 3,
        "button clears rack assignment without deleting rack pattern");
}

static void captureSceneChecks() {
    auto rig = std::make_unique<Rig>();
    auto& controller = rig->controller;
    rig->fillClip(0, 0);
    rig->fillClip(1, 1);
    rig->fillClip(2, 0);
    const int moreScenes = std::max(0, 12 - controller.document().sceneCount());
    if (moreScenes > 0)
        require(alien::test::run(controller, std::vector<alien::command::Command>(
            static_cast<std::size_t>(moreScenes), alien::command::CreateScene{})), "add enough scenes for horizontal scrolling");
    rig->view.rebuildGrid();
    rig->view.setVisible(true);
    auto& viewport = rig->view.clipViewport();
    viewport.setViewPosition(0, viewport.getViewPositionY());
    const int initialY = viewport.getViewPositionY();
    const auto capturedSceneIsVisible = [&](int scene) {
        const auto bounds = rig->view.sceneArea(scene);
        return !bounds.isEmpty() && bounds.getX() >= viewport.getX()
            && bounds.getRight() <= viewport.getX() + viewport.getViewArea().getWidth()
            && rig->view.getComponentAt(bounds.getCentre()) == rig->view.sceneLauncher(scene);
    };
    controller.markAsNewBaseline();
    juce::TextButton* capture = nullptr;
    juce::TextButton* captureLinked = nullptr;
    for (auto* child : rig->view.getChildren()) {
        if (auto* button = dynamic_cast<juce::TextButton*>(child)) {
            if (button->getButtonText() == "Capture scene") capture = button;
            if (button->getButtonText() == "Capture linked") captureLinked = button;
        }
    }
    require(capture != nullptr && !capture->getBounds().isEmpty(), "Session exposes scene capture");
    require(captureLinked != nullptr && !captureLinked->getBounds().isEmpty(), "Session exposes linked capture");
    if (capture == nullptr || captureLinked == nullptr) return;
    const int destination = controller.document().sceneCount();
    clickButton(*capture);
    require(controller.document().sceneCount() == destination && !controller.canUndo(), "stopped capture adds no scene");
    rig->engine.patternMode.store(sessionMode);
    rig->engine.playing.store(true);
    rig->engine.activePianoRollClip[0].store(0);
    rig->engine.activePianoRollClip[1].store(1);
    rig->engine.requestedPianoRollClip[2].store(0);
    const auto before = controller.document();
    clickButton(*capture);
    const auto& after = controller.document();
    require(after.sceneCount() == destination + 1 && controller.undoLabel() == "Capture scene",
        "scene capture appends one scene in one Undo step");
    require(viewport.getViewPositionX() > 0 && viewport.getViewPositionY() == initialY
        && capturedSceneIsVisible(destination), "capture reveals the new scene without vertical scrolling");
    require(after.cellClip(0, destination) && after.cellClip(0, destination) != before.cellClip(0, 0)
        && after.cellClip(1, destination) && after.cellClip(1, destination) != before.cellClip(1, 1)
        && !after.cellClip(2, destination), "capture copies active clips and skips the queued clip");
    require(controller.undo() && sameContent(before, controller.document()) && !controller.canUndo(),
        "one Undo removes the entire captured scene");

    rig->view.rebuildGrid();
    viewport.setViewPosition(0, initialY);
    clickButton(*captureLinked);
    require(viewport.getViewPositionX() > 0 && viewport.getViewPositionY() == initialY
        && capturedSceneIsVisible(destination), "linked capture also reveals the new scene");
    require(after.sceneCount() == destination + 1 && controller.undoLabel() == "Capture linked scene",
        "linked capture appends a scene in one Undo step");
    require(after.cellClip(0, destination) && after.linkOf(0, destination) == before.linkOf(0, 0)
        && after.cellClip(1, destination) && after.linkOf(1, destination) == before.linkOf(1, 1)
        && !after.cellClip(2, destination), "linked capture shares the active sources and skips the queued clip");
    require(controller.undo() && sameContent(before, controller.document()) && !controller.canUndo(),
        "one Undo removes the linked scene and preserves its sources");
}

// P0 WS-3: the MIDI map chooser offers Session, transport and per-track mixer targets; Learn binds the next CC to the
// chosen one through MapController (one Undo step), and Unmap removes it.
static void controllerMappingChecks() {
    Rig rig;
    auto& v = rig.view;
    juce::ComboBox* target = nullptr; juce::Button* learn = nullptr; juce::Button* unmap = nullptr; juce::Label* shown = nullptr;
    juce::Button* options = nullptr;
    for (auto* child : v.getChildren()) {
        if (child->getName() == "MIDI controller mapping action") target = dynamic_cast<juce::ComboBox*>(child);
        if (child->getName() == "Learn MIDI controller") learn = dynamic_cast<juce::Button*>(child);
        if (child->getName() == "Clear MIDI controller mapping") unmap = dynamic_cast<juce::Button*>(child);
        if (child->getName() == "MIDI controller assignment") shown = dynamic_cast<juce::Label*>(child);
        if (child->getName() == "MIDI control options") options = dynamic_cast<juce::Button*>(child);
    }
    require(target != nullptr && learn != nullptr && unmap != nullptr && shown != nullptr, "the MIDI map controls are there");
    require(target->getItemText(4) == "Stop all" && target->getItemText(5) == "Play" && target->getItemText(6) == "Stop"
            && target->getItemText(7) == "Session crossfader",
            "the chooser offers Stop all, Play, Stop and the Session crossfader after the scenes");
    require(options && !options->isVisible(), "press-only targets hide continuous options");
    target->setSelectedId(SessionView::crossfaderTargetId, juce::sendNotificationSync);
    require(target->getSelectedId() == SessionView::crossfaderTargetId && options->isVisible(),
            "the Session crossfader exposes continuous MIDI control options");
    // Track 2's pan, from its submenu.
    target->setSelectedId(SessionView::trackTargetId(1, 1), juce::sendNotificationSync);
    require(target->getSelectedId() == SessionView::trackTargetId(1, 1) && shown->getText() == "Unmapped" && !unmap->isEnabled(),
            "a track's pan can be chosen, unmapped at first");
    require(options->isVisible(), "track pan exposes advanced MIDI control options");
    clickButton(*learn);
    require(rig.engine.controllerMappings.isLearning() && shown->getText().startsWith("Move a MIDI control"), "Learn listens for the next CC or pad");
    require(!rig.engine.controllerMappings.processCC(2, 10, 64), "the CC that arrives is learned, not played");
    v.tick();
    const auto& table = rig.controller.document().controllerMappings;
    require(table.size() == 1 && table[0].channel == 2 && table[0].controller == 10 && table[0].target.kind == alien::controller_map::Kind::trackPan
            && rig.controller.undoLabel() == "Map MIDI control", "the next tick binds it with one Map MIDI control step");
    require(shown->getText() == "CC 10  |  Ch 3" && unmap->isEnabled(), "the label shows the mapped CC");
    clickButton(*unmap);
    require(rig.controller.document().controllerMappings.empty() && rig.controller.undoLabel() == "Unmap MIDI control" && shown->getText() == "Unmapped",
            "Unmap removes it as one step");
    require(rig.controller.undo() && rig.controller.document().controllerMappings.size() == 1, "and Undo puts it back");
    v.tick();
    require(shown->getText() == "CC 10  |  Ch 3", "the label follows Undo");
    // While the view is hidden its owner only polls the learn; that alone must still bind the control.
    clickButton(*learn);
    require(!rig.engine.controllerMappings.processCC(3, 20, 64), "a CC that arrives while hidden is learned too");
    v.pollControllerLearn();
    require(table.size() == 1 && table[0].channel == 3 && table[0].controller == 20 && rig.controller.undoLabel() == "Map MIDI control"
            && !rig.engine.controllerMappings.isLearning(), "polling the learn without a full tick binds it");
    require(rig.controller.undo() && table.size() == 1 && table[0].controller == 10, "and Undo returns the earlier mapping");
    v.tick();
    require(shown->getText() == "CC 10  |  Ch 3", "the label shows the earlier mapping again");
    clickButton(*learn); clickButton(*learn);
    require(!rig.engine.controllerMappings.isLearning(), "pressing Learn again cancels it");
    // Track 1's macro 3, from the same submenu (P0 WS-3 part 2).
    const int macroItem = SessionView::trackTargetId(0, SessionView::macroTargetItem + 2);
    target->setSelectedId(macroItem, juce::sendNotificationSync);
    require(target->getSelectedId() == macroItem && shown->getText() == "Unmapped", "a track rack's macro can be chosen");
    clickButton(*learn);
    require(!rig.engine.controllerMappings.processCC(0, 30, 10), "the knob is learned");
    v.tick();
    const auto* bound = alien::controller_map::mappingFor(rig.controller.document().controllerMappings, 30);
    require(bound != nullptr && bound->target.kind == alien::controller_map::Kind::macro && bound->target.slot == 2
            && bound->target.track == rig.controller.document().trackId(alien::TrackRole::session, 0).value && shown->getText() == "CC 30  |  Ch 1",
            "Learn binds it to that track's macro");
    // The plugin parameter last touched in a plugin's window (P0 WS-3 part 3).
    require(!target->isItemEnabled(SessionView::pluginTargetId), "with no parameter touched, the plugin choice is off");
    v.lastTouchedParameter = [] { return std::optional(std::pair{alien::automation::ParameterTarget{0x42, "gain"}, juce::String("Synth: Gain")}); };
    v.tick();
    require(target->isItemEnabled(SessionView::pluginTargetId) && target->getItemText(8) == "Plugin: Synth: Gain", "a touched parameter is offered by name");
    target->setSelectedId(SessionView::pluginTargetId, juce::sendNotificationSync);
    clickButton(*learn);
    require(!rig.engine.controllerMappings.processCC(5, 70, 10), "its knob is learned");
    v.tick();
    const auto* knob = alien::controller_map::mappingFor(rig.controller.document().controllerMappings, 5 * 128 + 70);
    require(knob != nullptr && knob->target == alien::controller_map::Target{alien::controller_map::Kind::pluginParameter, 0, -1, 0x42, "gain"}
            && shown->getText() == "CC 70  |  Ch 6", "Learn binds the next CC to that parameter");
    target->setSelectedId(SessionView::nextPluginTargetId, juce::sendNotificationSync);
    clickButton(*learn);
    require(!rig.engine.controllerMappings.isLearning() && shown->getText() == "Touch a plug-in parameter",
            "next-touch learn waits for a plug-in gesture before taking MIDI");
    v.learnPluginParameter({0x43, "tone"});
    v.learnPluginParameter({0x44, "other"});
    require(rig.engine.controllerMappings.isLearning() && !rig.engine.controllerMappings.processCC(5, 71, 64),
            "the first plug-in gesture arms CC capture");
    v.tick();
    const auto* nextKnob = alien::controller_map::mappingFor(rig.controller.document().controllerMappings, 5 * 128 + 71);
    require(nextKnob != nullptr && nextKnob->target.instance == 0x43 && nextKnob->target.parameterId == "tone",
            "learn binds the exact parameter from the first gesture");
    // PARITY-15: a setting of the track's synth, from its Synth submenu.
    const int synthItem = SessionView::synthTargetId(1, 4);
    target->setSelectedId(synthItem, juce::sendNotificationSync);
    require(target->getSelectedId() == synthItem && target->getText() == "Cutoff (Hz)", "a synth setting can be chosen");
    clickButton(*learn);
    require(!rig.engine.controllerMappings.processCC(0, 31, 10), "the synth knob is learned");
    v.tick();
    const auto* synthKnob = alien::controller_map::mappingFor(rig.controller.document().controllerMappings, 31);
    require(synthKnob != nullptr && synthKnob->target.kind == alien::controller_map::Kind::synth && synthKnob->target.parameterId == "cutoff"
            && shown->getText() == "CC 31  |  Ch 1", "Learn binds it to the synth's cutoff");
    // One clip, from the track's Clip submenu: track 1, scene 2.
    const int clipItem = SessionView::clipTargetId(0, 1);
    target->setSelectedId(clipItem, juce::sendNotificationSync);
    require(target->getSelectedId() == clipItem && shown->getText() == "Unmapped", "a clip can be chosen, unmapped at first");
    clickButton(*learn);
    require(!rig.engine.controllerMappings.processCC(9, 36, 127), "the pad is learned");
    v.tick();
    const auto* pad = alien::controller_map::mappingFor(rig.controller.document().controllerMappings, 9 * 128 + 36);
    require(pad != nullptr && pad->target == alien::controller_map::Target{alien::controller_map::Kind::clip, rig.controller.document().trackId(alien::TrackRole::session, 0).value, 1}
            && shown->getText() == "CC 36  |  Ch 10", "Learn binds the next CC to that clip");
    // A pad that sends notes, learned onto a clip, and one refused for a fader target.
    const int padClipItem = SessionView::clipTargetId(1, 1);
    target->setSelectedId(padClipItem, juce::sendNotificationSync);
    clickButton(*learn);
    require(rig.engine.controllerMappings.processNote(9, 37, true).consumed && !rig.engine.controllerMappings.isLearning(), "a pad's note-on is learned and does not play");
    v.tick();
    alien::controller_map::Mapping expectedPad{9, 37, {alien::controller_map::Kind::clip, rig.controller.document().trackId(alien::TrackRole::session, 1).value, 1}};
    expectedPad.source = alien::controller_map::Source::note;
    const auto* learnedPad = alien::controller_map::mappingFor(rig.controller.document().controllerMappings, expectedPad.code());
    require(learnedPad != nullptr && *learnedPad == expectedPad && shown->getText() == "Note 37  |  Ch 10", "Learn binds a pad's note to that clip and the label says Note");
    const auto learnedRelease = rig.engine.controllerMappings.processNote(9, 37, false);
    require(learnedRelease.consumed && learnedRelease.code == -1, "the learned pad's release is taken too, and delivers nothing");
    const auto tableBefore = rig.controller.document().controllerMappings;
    target->setSelectedId(SessionView::trackTargetId(0, 0), juce::sendNotificationSync);
    clickButton(*learn);
    require(rig.engine.controllerMappings.processNote(9, 38, true).consumed, "a pad is learned for a volume target");
    v.tick();
    require(rig.controller.document().controllerMappings == tableBefore && shown->getText().contains("note can only press"),
            "but a note cannot move a fader, and the label says so instead of Unmapped");
    v.handleControllerClip(1, 0);
    require(rig.controller.document().selectedTrack == 1 && rig.controller.document().selectedScene == 0, "a mapped pad launches its clip, selecting it as a click does");
    const auto selected = std::pair{rig.controller.document().selectedTrack, rig.controller.document().selectedScene};
    v.handleControllerClip(99, 0); v.handleControllerClip(0, 999);
    require(std::pair{rig.controller.document().selectedTrack, rig.controller.document().selectedScene} == selected, "a clip that is not there is ignored");
}

// PARITY-32: a track's playlists from its menu: add, switch, rename and delete, one Undo step each, and a refusal says why.
static void trackPlaylistMenuChecks() {
    Rig rig;
    rig.fillClip(0, 0);
    rig.controller.commit("Baseline");
    const auto& d = rig.controller.document();
    const auto baseline = d;
    struct Item { int id; juce::String text; bool ticked; };
    std::vector<Item> items;
    std::function<void(int)> menuResult;
    rig.view.trackMenuLauncher = [&](juce::PopupMenu menu, std::function<void(int)> done) {
        items.clear();
        juce::PopupMenu::MenuItemIterator all(menu, true);
        while (all.next()) { const auto& i = all.getItem(); if (i.isEnabled && i.subMenu == nullptr) items.push_back({i.itemID, i.text, i.isTicked}); }
        menuResult = std::move(done);
    };
    juce::String offered;
    std::function<void(const juce::String&)> named;
    rig.view.namePrompt = [&](const juce::String&, const juce::String& current, std::function<void(const juce::String&)> done) { offered = current; named = std::move(done); };
    const auto open = [&](int track) { rig.view.rebuildGrid(); rig.click(centre(rig.strip().nameRect(track)), rightButton); };
    // The nth enabled item of that text: a playlist's name appears to switch to it, then again to delete it.
    const auto choose = [&](const juce::String& text, int nth = 0) {
        for (const auto& i : items) if (i.text == text && nth-- == 0) { menuResult(i.id); return true; }
        return false;
    };
    const auto ticked = [&](const juce::String& text) { return std::any_of(items.begin(), items.end(), [&](const Item& i) { return i.text == text && i.ticked; }); };
    const auto list = [&] { return d.playlistsOf(d.tracks[0].id); };
    const auto hasNotes = [&] { return !d.clip(0, 0).notes().notes.empty(); };
    const auto statusSays = [&](const juce::String& text) {
        for (auto* child : rig.view.getChildren()) if (auto* label = dynamic_cast<juce::Label*>(child)) if (label->getText().contains(text)) return true;
        return false;
    };

    open(0);
    require(choose("New playlist...") && offered == "Playlist 2" && sameContent(d, baseline), "New playlist asks for a name first");
    named("Verse idea");
    require(list().size() == 2 && list()[1]->name == "Verse idea" && list()[1]->active && !hasNotes(), "the new playlist shows, empty");
    require(rig.controller.undo() && sameContent(d, baseline) && rig.controller.redo(), "adding a playlist is one Undo step");

    open(0);
    require(ticked("Verse idea") && !ticked("Playlist 1"), "the menu ticks the showing playlist");
    const auto stale = menuResult;
    int playlistOneId = 0; for (const auto& i : items) if (playlistOneId == 0 && i.text == "Playlist 1") playlistOneId = i.id;
    require(choose("Playlist 1") && list()[0]->active && hasNotes(), "choosing a playlist brings its clips back");

    open(0);
    require(choose("Rename this playlist...") && offered == "Playlist 1", "rename offers the showing playlist's name");
    named("Main");
    require(list()[0]->name == "Main", "the showing playlist is renamed");
    const auto renamed = d;
    stale(playlistOneId);
    require(sameContent(d, renamed), "a menu opened before the list changed does nothing");

    open(0);
    require(choose("Verse idea", 1) && list().empty() && hasNotes(), "deleting the other playlist leaves the showing clips");
    require(rig.controller.undo() && list().size() == 2, "and Undo brings it back");

    alien::test::setNotes(rig.controller, 1, 0, oneNote());
    require(command::CommandEngine(rig.controller).execute(command::PlaceSongClip{1, 0, 0, 3840}).changed, "a Song clip plays track 2");
    const auto placed = d;
    named = {};
    open(1);
    require(choose("New playlist...") && !named && sameContent(d, placed) && statusSays("A Song clip plays this track"), "a refusal says why instead of asking for a name");
    rig.view.trackMenuLauncher = {}; rig.view.namePrompt = {};
}

// REQ-12: colours chosen from track names, from the menu in one Undo step and optionally on rename.
static void trackColourByNameChecks() {
    using colour_names::colourFor;
    require(colourFor("Kick 2") == 6 && colourFor("SNARE_top") == 2 && colourFor("Hi-hat") == 2 && colourFor("Sub bass") == 4
        && colourFor("Lead Vox") == 3 && colourFor("gtr") == 5 && colourFor("Piano") == 0 && colourFor("Warm pad") == 1
        && colourFor("FX riser") == 7, "each family of names has its colour");
    require(colourFor("Bass drum") == 6, "the first row of the table wins: a bass drum is a drum");
    require(colourFor("Bassoon") == -1 && colourFor("Track 3") == -1 && colourFor({}) == -1, "only whole known words match");

    Rig rig;
    std::function<void(int)> menuResult;
    rig.view.trackMenuLauncher = [&](juce::PopupMenu, std::function<void(int)> done) { menuResult = std::move(done); };
    std::function<void(const juce::String&)> rename;
    rig.view.namePrompt = [&](const juce::String&, const juce::String&, std::function<void(const juce::String&)> done) { rename = std::move(done); };
    const auto& d = rig.controller.document();
    require(rig.controller.renameTrack(0, "Bass") && rig.controller.renameTrack(1, "Vocals"), "two tracks named");
    rig.controller.commit("Baseline");
    const auto baseline = d;
    rig.view.rebuildGrid();
    auto& strip = rig.strip();
    rig.click(centre(strip.nameRect(0)), rightButton);
    menuResult(6);
    require(d.tracks[0].colour == 4 && d.tracks[1].colour == 3 && d.tracks[2].colour == baseline.tracks[2].colour
        && rig.controller.undoLabel() == "Colour tracks by name", "the menu colours every track with a known name");
    require(rig.controller.undo() && sameContent(d, baseline), "one Undo takes all the colours back");

    rig.view.rebuildGrid();
    rig.click(centre(strip.nameRect(2)), leftButton, 2);
    rename("Snare");
    require(d.tracks[2].name == "Snare" && d.tracks[2].colour == 2, "with the option off a rename keeps the colour");
    require(rig.controller.undo(), "restore the name");
    rig.view.rebuildGrid();
    rig.click(centre(strip.nameRect(2)), rightButton);
    menuResult(7);
    require(rig.view.colourOnRename, "the menu turns the option on");
    rig.click(centre(strip.nameRect(2)), leftButton, 2);
    rename("Kick");
    require(d.tracks[2].name == "Kick" && d.tracks[2].colour == 6 && rig.controller.undoLabel() == "Rename track",
        "with the option on a rename also colours the track");
    require(rig.controller.undo() && sameContent(d, baseline), "one Undo takes the name and colour back");
    require(rig.controller.setTrackColour(2, 7), "a colour chosen by hand");
    rig.view.rebuildGrid();
    rig.click(centre(strip.nameRect(2)), leftButton, 2);
    rename("Kick");
    require(d.tracks[2].name == "Kick" && d.tracks[2].colour == 7, "which a rename leaves alone");
}

// REQ-14: with the option off the wheel moves neither a Session knob nor a slider.
static void wheelLockChecks() {
    Rig rig;
    juce::MouseWheelDetails wheel; wheel.deltaX = 0.0f; wheel.deltaY = 0.25f; wheel.isReversed = false; wheel.isSmooth = false; wheel.isInertial = false;
    auto& strip = rig.strip();
    const auto at = centre(strip.volumeRect(1));
    const auto turn = [&] { strip.mouseWheelMove(mouse(strip, at, juce::ModifierKeys()), wheel); };
    ui::StudioLookAndFeel look;
    juce::Slider slider;
    slider.setLookAndFeel(&look);
    slider.setRange(0.0, 1.0);
    slider.setBounds(0, 0, 100, 24);
    const auto turnSlider = [&] { slider.setValue(0.5, juce::dontSendNotification); slider.mouseWheelMove(mouse(slider, {50, 12}, juce::ModifierKeys()), wheel); };

    ui::wheelMovesControls = false;
    slider.sendLookAndFeelChange();
    const float before = rig.engine.tracks[1].snapshot().gain;
    turn(); turnSlider();
    require(rig.engine.tracks[1].snapshot().gain == before && slider.getValue() == 0.5, "locked, the wheel changes nothing");
    ui::wheelMovesControls = true;
    slider.sendLookAndFeelChange();
    turn(); turnSlider();
    require(rig.engine.tracks[1].snapshot().gain > before && slider.getValue() > 0.5, "unlocked, it turns both");
    slider.setLookAndFeel(nullptr);
}

// REQ-13: the track menu opens the track's notes.
static void trackNotesChecks() {
    Rig rig;
    std::function<void(int)> menuResult;
    rig.view.trackMenuLauncher = [&](juce::PopupMenu, std::function<void(int)> done) { menuResult = std::move(done); };
    juce::String shown;
    std::function<void(const juce::String&)> write;
    rig.view.notePrompt = [&](const juce::String&, const juce::String& current, std::function<void(const juce::String&)> done) { shown = current; write = std::move(done); };
    rig.controller.commit("Baseline");
    rig.click(centre(rig.strip().nameRect(1)), rightButton);
    menuResult(8);
    write("Double this part");
    require(rig.controller.document().tracks[1].notes == "Double this part" && rig.controller.undoLabel() == "Edit track notes", "the menu writes notes in one Undo step");
    rig.view.rebuildGrid();
    rig.click(centre(rig.strip().nameRect(1)), rightButton);
    menuResult(8);
    require(shown == "Double this part", "and shows them again");
}

static void midiEnvelopeMenuChecks() {
    auto owned = std::make_unique<Rig>(); auto& rig = *owned;
    rig.fillClip(0, 0);
    rig.controller.selectClip(0, 0);
    std::function<void(int)> choose;
    std::function<void(const juce::String&, const juce::String&, const juce::String&)> apply;
    rig.view.linkMenuLauncher = [&](juce::PopupMenu menu, std::function<void(int)> done) {
        bool velocity = false, cc = false;
        for (juce::PopupMenu::MenuItemIterator it(menu); it.next();) {
            if (it.getItem().itemID == 3340) velocity = it.getItem().isEnabled;
            if (it.getItem().itemID == 3341) cc = it.getItem().isEnabled;
        }
        require(velocity && cc, "MIDI clip menu offers both envelopes");
        choose = std::move(done);
    };
    rig.view.midiEnvelopePrompt = [&](const juce::String&, const juce::String&, const juce::String&, const juce::String&,
        std::function<void(const juce::String&, const juce::String&, const juce::String&)> done) { apply = std::move(done); };
    rig.view.showLinkMenu(); choose(3340);
    require(static_cast<bool>(apply), "velocity menu opens envelope editor");
    apply("0:0.5, 960:1.5", "0", "");
    require(rig.controller.document().clip(0, 0).notes().velocityEnvelope.points.size() == 2
        && rig.controller.undoLabel() == "Edit velocity envelope", "menu applies one undoable envelope edit");
    require(rig.controller.undo() && rig.controller.document().clip(0, 0).notes().velocityEnvelope.points.empty(),
        "one Undo removes the envelope");
    rig.view.showLinkMenu(); choose(3341);
    auto changed = oneNote(); changed.notes[0].pitch = 62;
    alien::test::setNotes(rig.controller, 0, 0, changed); // edit the captured pattern while the editor is open
    apply("0:1", "0", "1");
    require(rig.controller.document().clip(0, 0).notes().ccEnvelope.points.empty(), "a stale MIDI envelope editor refuses");
    rig.view.showLinkMenu(); choose(3341);
    apply("0:1", "0", "120");
    require(rig.controller.document().clip(0, 0).notes().ccEnvelope.points.empty(), "controller 120 is refused");
    rig.view.showLinkMenu(); choose(3341);
    apply("0:1", "0", "11");
    require(rig.controller.document().clip(0, 0).notes().ccController == 11
        && rig.controller.document().clip(0, 0).notes().ccEnvelope.points.size() == 1, "the editor sets the controller");
}

int main() {
    juce::ScopedJuceInitialiser_GUI gui;
    midiEnvelopeMenuChecks();
    trackColourByNameChecks();
    trackPlaylistMenuChecks();
    wheelLockChecks();
    trackNotesChecks();
    controllerMappingChecks();
    captureSceneChecks();
    masterFaderCommandHistory();
    removeAudioCommandButton();
    rackAssignmentCommandMenu();
    allTypeDuplicateMenu();
    moveClipMenuCommands();
    clipboardMenuCommands();
    clearClipCommandButton();
    sampleDropChecks();
    explorerDropChecks();
    sceneMenuCommands();
    midiClipMenuCommands();
    layoutChecks();
    largeGrid();
    wheelEvents();
    launching();
    launchingIsHeard();
    engineStopsOneTrack();
    headerControls();
    muteSoloCommandHistory();
    soundSettingsMenu();
    volumePanCommandHistory();
    lightHitArea();
    knobReadouts();
    selectionAndStructure();
    tooltips();
    followsMixer();
    headerLook();
    notePitchRows();
    noteTimingRows();
    clipEditorChecks();
    spectrogramChecks();
    tileLook();
    sceneAndTrackLook();
    linkMenu();
    sliceSessionAudioMenu();
    rackLaunchMenu();
    savedRackAssignmentMenu();
    snapshots();
    std::cout << "SessionViewTests passed\n";
    return 0;
}
