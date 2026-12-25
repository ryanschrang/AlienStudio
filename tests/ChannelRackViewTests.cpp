// The Channel Rack screen driven through its real mouse handlers: geometry,
// paint and erase strokes, mute/solo, knobs, menus, rename, the graph editor,
// pattern commands, scrolling, the top-bar button, what the painted pattern
// sounds like, and screenshots. No audio device or window is needed: pop-up
// menus and the rename box go through test seams.
#include "AudioFileWrite.h"
#include "ChannelRackView.h"

namespace rack_cmd = alien::command;
#include "SampleDrag.h"
#include "RackChannelNotes.h"
#include "TopBar.h"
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
using namespace alien::rack;

static const juce::ModifierKeys leftButton(juce::ModifierKeys::leftButtonModifier);
static const juce::ModifierKeys rightButton(juce::ModifierKeys::rightButtonModifier);

static juce::MouseEvent mouse(juce::Component& c, juce::Point<int> p, juce::ModifierKeys mods = leftButton, int clicks = 1, bool dragged = false) {
    const auto now = juce::Time::getCurrentTime();
    const auto pf = p.toFloat();
    return juce::MouseEvent(juce::Desktop::getInstance().getMainMouseSource(), pf, mods, 1.0f, 0.0f, 0.0f, 0.0f, 0.0f, &c, &c, now, pf, now, clicks, dragged);
}

// Button::triggerClick() posts a message; running the message loop delivers it.
static void clickButton(juce::Button& button) {
    button.triggerClick();
    juce::MessageManager::getInstance()->runDispatchLoopUntil(30);
}

struct Rig {
    ToneEngine engine;
    ProjectController controller{engine};
    ChannelRackView view{controller};
    ChannelRackGrid& grid{view.rackGrid()};
    ChannelRackGraph& graph{view.graphEditor()};
    std::array<float, 256> left{}, right{};

    explicit Rig(int width = 1180, int height = 640) {
        engine.prepare(48000);
        controller.pushDocumentToEngine();
        view.setSize(width, height);
        view.refresh();
    }
    const Project& rack() const { return controller.channelRack(); }
    const Step& step(int channel, int index) const {
        return rack().pattern(rack().selectedPattern).steps[static_cast<std::size_t>(channel)][static_cast<std::size_t>(index)];
    }
    int onCount(int channel) const { int n = 0; for (int s = 0; s < 64; ++s) n += step(channel, s).on ? 1 : 0; return n; }
    int totalOn() const { int n = 0; for (int c = 0; c < rack().channelCount; ++c) n += onCount(c); return n; }
    juce::Point<int> cellCentre(int row, int s) const { return grid.cellBounds(row, s).getCentre(); }
    void press(juce::Component& c, juce::Point<int> p, juce::ModifierKeys mods = leftButton, int clicks = 1) {
        c.mouseDown(mouse(c, p, mods, clicks)); c.mouseUp(mouse(c, p, mods, clicks));
    }
    void click(juce::Point<int> p, juce::ModifierKeys mods = leftButton, int clicks = 1) { press(grid, p, mods, clicks); }
    void stroke(juce::Point<int> from, std::initializer_list<juce::Point<int>> via, juce::ModifierKeys mods = leftButton) {
        grid.mouseDown(mouse(grid, from, mods));
        juce::Point<int> last = from;
        for (const auto& p : via) { grid.mouseDrag(mouse(grid, p, mods, 1, true)); last = p; }
        grid.mouseUp(mouse(grid, last, mods));
    }
    // Runs the audio callback and returns the loudest sample.
    float render(int samples) {
        float peak = 0.0f;
        while (samples > 0) {
            const int count = std::min(samples, static_cast<int>(left.size()));
            float* outputs[]{left.data(), nullptr, right.data()};
            engine.audioDeviceIOCallbackWithContext(nullptr, 0, outputs, 3, count, {});
            for (int i = 0; i < count; ++i) peak = std::max(peak, std::abs(left[static_cast<std::size_t>(i)]));
            samples -= count;
        }
        return peak;
    }
};

// ---- menus ------------------------------------------------------------------------
struct MenuEntry { int id; bool enabled; bool ticked; juce::String text; };
static std::vector<MenuEntry> entries(const juce::PopupMenu& menu) {
    std::vector<MenuEntry> out;
    juce::PopupMenu::MenuItemIterator it(menu, true);
    while (it.next()) {
        const auto& item = it.getItem();
        if (item.itemID != 0 && !item.isSeparator) out.push_back({item.itemID, item.isEnabled, item.isTicked, item.text});
    }
    return out;
}
static const MenuEntry* entry(const std::vector<MenuEntry>& list, int id) {
    for (const auto& e : list) if (e.id == id) return &e;
    return nullptr;
}
struct ShownMenu {
    bool shown{};
    juce::PopupMenu menu;
    juce::Rectangle<int> area;
    std::function<void(int)> done;
    void reset() { shown = false; done = nullptr; menu = juce::PopupMenu(); }
};

static juce::ScrollBar* verticalBarOf(juce::Component& view) {
    for (auto* child : view.getChildren())
        if (auto* bar = dynamic_cast<juce::ScrollBar*>(child); bar != nullptr && bar->isVertical()) return bar;
    return nullptr;
}

static juce::ScrollBar* horizontalBarOf(juce::Component& view) {
    for (auto* child : view.getChildren())
        if (auto* bar = dynamic_cast<juce::ScrollBar*>(child); bar != nullptr && !bar->isVertical()) return bar;
    return nullptr;
}

// ---- geometry ---------------------------------------------------------------------
static void geometryChecks() {
    Rig rig;
    auto& g = rig.grid;
    const int channels = rig.rack().channelCount;
    require(channels == 4, "the starting rack has four channels");
    const int cell = std::min(ChannelRackGrid::maxCell, (1180 - ChannelRackGrid::defaultHeaderWidth) / 16);
    require(g.getWidth() == 1180 && g.cellWidth() == cell && g.contentWidth() == cell * 16 && g.maxScroll() == 0 && g.maxScrollY() == 0,
            "16 steps and 4 channels fit without scrolling");
    // Rows tile the grid without overlap, and every header control sits inside the header.
    for (int row = 0; row < channels; ++row) {
        const auto bounds = g.rowBounds(row);
        require(row == 0 || bounds.getY() == g.rowBounds(row - 1).getBottom(), "rows are contiguous");
        const std::array<juce::Rectangle<int>, 7> parts{g.muteRect(row), g.nameRect(row), g.panRect(row), g.volumeRect(row), g.soloRect(row), g.routeRect(row), g.lampRect(row)};
        for (std::size_t i = 0; i < parts.size(); ++i) {
            require(juce::Rectangle<int>(0, bounds.getY(), ChannelRackGrid::defaultHeaderWidth, bounds.getHeight()).contains(parts[i]),
                    "header controls stay inside the header and their row");
            for (std::size_t j = i + 1; j < parts.size(); ++j) require(!parts[i].intersects(parts[j]), "header controls never overlap");
        }
        // Left to right as in FL Studio's rack: the light, pan, volume, the name button, solo, output, and the selection lamp.
        require(g.muteRect(row).getRight() <= g.panRect(row).getX() && g.panRect(row).getRight() <= g.volumeRect(row).getX()
                && g.volumeRect(row).getRight() <= g.nameRect(row).getX() && g.nameRect(row).getRight() <= g.soloRect(row).getX()
                && g.soloRect(row).getRight() <= g.routeRect(row).getX() && g.routeRect(row).getRight() <= g.lampRect(row).getX()
                && g.lampRect(row).getRight() < ChannelRackGrid::defaultHeaderWidth, "the header reads like FL's rack, left to right");
        for (int s = 0; s < 16; ++s) {
            require(g.cellBounds(row, s).getX() >= ChannelRackGrid::defaultHeaderWidth && g.stepAtX(g.cellBounds(row, s).getCentreX()) == s
                    && g.rowAt(g.cellBounds(row, s).getCentreY()) == row, "every cell maps back to itself");
        }
    }
    require(g.rowAt(g.rowBounds(channels).getY() + 4) == -1, "below the last channel is empty");
    require(g.rowAt(3) == -1, "the ruler is not a row");
    require(g.stepAtX(10) == -1 && g.stepAtX(ChannelRackGrid::defaultHeaderWidth - 1) == -1, "the header is not a step");
    require(g.stepAtX(ChannelRackGrid::defaultHeaderWidth) == 0 && g.stepAtX(ChannelRackGrid::defaultHeaderWidth + cell * 16 - 1) == 15
            && g.stepAtX(ChannelRackGrid::defaultHeaderWidth + cell * 16) == -1, "the steps end where the pattern ends");

    // A wide window does not stretch 16 steps into long bars: the buttons stop growing and the rest is empty rack.
    {
        Rig wide(1700, 640);
        require(wide.grid.cellWidth() == ChannelRackGrid::maxCell && wide.grid.contentWidth() == 16 * ChannelRackGrid::maxCell
                && wide.grid.stepAtX(ChannelRackGrid::defaultHeaderWidth + 16 * ChannelRackGrid::maxCell) == -1 && wide.grid.cellWidth() <= 48,
                "step buttons stop growing in a very wide window");
    }

    // The graph lines up with the grid and sits below it.
    require(rig.graph.getX() == 0 && rig.graph.plot().getX() == ChannelRackGrid::defaultHeaderWidth && rig.graph.getWidth() == g.getWidth(), "the graph editor spans the grid's columns");
    require(rig.graph.getY() >= g.getBottom() && rig.graph.getBottom() <= rig.view.getHeight(), "the graph sits below the grid");
    require(verticalBarOf(rig.view) != nullptr && !verticalBarOf(rig.view)->isVisible(), "four channels need no vertical scroll bar");

    // 64 steps in a narrow window scroll sideways; cells never get narrower than 15 px.
    Rig narrow(900, 600);
    rack_cmd::CommandEngine(narrow.controller).batch({rack_cmd::SetRackPatternLength{(narrow.controller).channelRack().selectedPattern, 64}}, "Length").changed;
    narrow.view.refresh();
    auto& n = narrow.grid;
    require(n.length() == 64 && n.cellWidth() == ChannelRackGrid::minCell && n.contentWidth() == 64 * 15, "64 steps use the minimum cell width");
    require(n.maxScroll() == 64 * 15 - (900 - ChannelRackGrid::defaultHeaderWidth), "and scroll by the amount that does not fit");
    require(n.stepAtX(ChannelRackGrid::defaultHeaderWidth + 3) == 0, "unscrolled, the first column is step 1");
    int scrolled = -1;
    n.onScrolled = [&](int x) { scrolled = x; };
    n.setScrollPosition(300);
    require(scrolled == 300 && n.scrollPosition() == 300 && n.stepAtX(ChannelRackGrid::defaultHeaderWidth + 3) == 20
            && n.cellBounds(0, 20).getX() == ChannelRackGrid::defaultHeaderWidth, "scrolling shifts the columns and reports it");
    n.setScrollPosition(99999);
    require(n.scrollPosition() == n.maxScroll() && n.stepAtX(899) == 63, "scrolling stops at the end");
    n.setScrollPosition(-5);
    require(n.scrollPosition() == 0, "and at the start");
    juce::MouseWheelDetails sideways{}; sideways.deltaX = -0.5f;
    n.mouseWheelMove(mouse(n, {600, 100}), sideways);
    require(n.scrollPosition() == 200, "the wheel scrolls sideways");
    n.setScrollPosition(n.maxScroll());
    rack_cmd::CommandEngine(narrow.controller).batch({rack_cmd::SetRackPatternLength{(narrow.controller).channelRack().selectedPattern, 16}}, "Length").changed;
    narrow.view.refresh();
    require(n.maxScroll() == 0 && n.scrollPosition() == 0, "shortening the pattern scrolls back to the start");

    // 32 steps in a roomy window: no scroll.
    Rig mid(1180, 600);
    rack_cmd::CommandEngine(mid.controller).batch({rack_cmd::SetRackPatternLength{(mid.controller).channelRack().selectedPattern, 32}}, "Length").changed;
    mid.view.refresh();
    require(mid.grid.cellWidth() == (1180 - ChannelRackGrid::defaultHeaderWidth) / 32 && mid.grid.maxScroll() == 0, "32 steps fit in a wide window");
    std::cout << "PASS: rack grid geometry, hit mapping and sideways scrolling\n";
}

// The scroll bar under the grid mirrors the grid's own scroll position (and the reverse).
static void scrollBarFollowsGrid() {
    Rig rig(900, 600);
    rack_cmd::CommandEngine(rig.controller).batch({rack_cmd::SetRackPatternLength{(rig.controller).channelRack().selectedPattern, 64}}, "Length").changed;
    rig.view.refresh();
    auto* bar = horizontalBarOf(rig.view);
    require(bar != nullptr && bar->getCurrentRangeStart() == 0.0 && rig.grid.maxScroll() > 300, "a 64-step pattern in a narrow window has a scroll bar at the start");
    rig.grid.setScrollPosition(300);
    require(bar->getCurrentRangeStart() == 300.0, "scrolling the grid moves the scroll bar with it");
    juce::MouseWheelDetails sideways{}; sideways.deltaX = 0.25f;
    rig.grid.mouseWheelMove(mouse(rig.grid, {600, 100}), sideways);
    require(rig.grid.scrollPosition() == 200 && bar->getCurrentRangeStart() == 200.0, "so does the wheel");
    bar->setCurrentRangeStart(120.0);
    juce::MessageManager::getInstance()->runDispatchLoopUntil(100);
    require(rig.grid.scrollPosition() == 120, "and dragging the bar scrolls the grid");
    std::cout << "PASS: the horizontal scroll bar and the grid agree\n";
}

// The selected channel keeps pointing at the same channel as others come and go.
static void selectionFollowsChannelEdits() {
    Rig rig;
    auto& g = rig.grid;
    for (int i = 0; i < 2; ++i) g.addChannelWithSound("cowbell");
    require(rig.rack().channelCount == 6 && g.selectedChannel() == 5, "a new channel is selected");
    g.selectChannel(4);
    rack_cmd::CommandEngine(rig.controller).batch({rack_cmd::RenameRackChannel{4, "Mine"}}, "Name").changed;
    g.runChannelCommand(1, ChannelRackGrid::cmdDelete);
    require(rig.rack().channelCount == 5 && g.selectedChannel() == 3 && rig.rack().info[3].name == "Mine",
            "deleting a channel above the selected one keeps the same channel selected");
    g.runChannelCommand(4, ChannelRackGrid::cmdDelete);
    require(g.selectedChannel() == 3 && rig.rack().info[3].name == "Mine", "deleting one below it changes nothing");
    g.runChannelCommand(3, ChannelRackGrid::cmdDelete);
    require(rig.rack().channelCount == 3 && g.selectedChannel() == 2, "deleting the selected channel keeps a valid selection");
    g.runChannelCommand(0, ChannelRackGrid::cmdDelete);
    require(g.selectedChannel() == 1, "and deleting the first channel shifts it down with its neighbours");

    // After the rack shrinks behind the view's back (undo), the selection is pulled back inside it.
    Rig undo;
    undo.grid.addChannelWithSound("cowbell");
    undo.grid.addChannelWithSound("cowbell");
    require(undo.grid.selectedChannel() == 5, "the newest channel is selected");
    require(undo.controller.undo() && undo.controller.undo() && undo.rack().channelCount == 4, "undoing both additions");
    undo.view.refresh();
    require(undo.grid.selectedChannel() == 3, "the selection moves to the last channel that is left");
    std::cout << "PASS: the selection follows deleted and undone channels\n";
}

static void tallRackScrolls() {
    Rig rig(1180, 560);
    auto& g = rig.grid;
    for (int i = 0; i < 12; ++i) g.addChannelWithSound("cowbell");
    require(rig.rack().channelCount == 16, "sixteen channels");
    require(g.maxScrollY() > 40 && g.rowHeight() == ChannelRackGrid::minRow, "sixteen channels do not fit a 560 px window: the rows scroll");
    require(g.getBottom() <= rig.graph.getY() && rig.graph.getBottom() <= rig.view.getHeight(), "and the graph does not overlap the grid");
    auto* bar = verticalBarOf(rig.view);
    require(bar != nullptr && bar->isVisible() && bar->getX() == g.getRight() && bar->getBottom() <= g.getBottom() && bar->getY() >= g.getY() + ChannelRackGrid::rulerHeight,
            "a vertical scroll bar appears beside the rows");
    // Adding the last channel scrolled it into view.
    require(g.selectedChannel() == 15 && g.rowBounds(15).getBottom() <= g.getHeight() && g.rowBounds(15).getY() >= ChannelRackGrid::rulerHeight,
            "a new channel is scrolled into view");
    require(g.scrollPositionY() == g.maxScrollY() && static_cast<int>(bar->getCurrentRangeStart()) == g.scrollPositionY(), "at the bottom, and the bar agrees");
    // Clicks land on the row they show, wherever it has scrolled to.
    rig.click(rig.cellCentre(15, 3));
    require(rig.step(15, 3).on && rig.totalOn() == 1, "a click on the last row paints the last channel");
    require(g.rowAt(rig.cellCentre(15, 3).y) == 15 && g.rowAt(ChannelRackGrid::rulerHeight + 1) == g.scrollPositionY() / g.rowHeight(), "rows map through the scroll");
    // The wheel scrolls the rows.
    int movedTo = -1;
    g.onScrolledY = [&](int y) { movedTo = y; };
    juce::MouseWheelDetails up{}; up.deltaY = 0.05f;
    const int before = g.scrollPositionY();
    g.mouseWheelMove(mouse(g, {700, 100}), up);
    require(g.scrollPositionY() == before - 20 && movedTo == g.scrollPositionY(), "the wheel scrolls the rows");
    g.setScrollPositionY(-100);
    require(g.scrollPositionY() == 0 && g.rowBounds(0).getY() == ChannelRackGrid::rulerHeight, "and stops at the top");
    g.setScrollPositionY(100000);
    require(g.scrollPositionY() == g.maxScrollY(), "and at the bottom");
    g.scrollRowIntoView(0);
    require(g.scrollPositionY() == 0 && g.rowBounds(0).getY() == ChannelRackGrid::rulerHeight, "scrolling a row into view brings it to the top");
    g.scrollRowIntoView(4);
    require(g.scrollPositionY() == 0, "a row that is already visible does not move the view");
    g.scrollRowIntoView(15);
    require(g.scrollPositionY() == g.maxScrollY() && g.rowBounds(15).getBottom() <= g.getHeight(), "a row below the view scrolls up just far enough");
    g.setScrollPositionY(0);
    g.scrollRowIntoView(14);                           // below the view, but not the last row
    require(g.scrollPositionY() == 15 * g.rowHeight() - g.visibleRowsHeight() && g.rowBounds(14).getBottom() == g.getHeight(),
            "a row below the view scrolls just far enough to show it at the bottom edge, not all the way to the top");
    g.setScrollPositionY(100);
    g.scrollRowIntoView(3);
    require(g.scrollPositionY() == 3 * g.rowHeight() && g.rowBounds(3).getY() == ChannelRackGrid::rulerHeight, "a row above the view scrolls down to it");
    g.setScrollPositionY(0);
    // Dragging the scroll bar moves the rows.
    bar->setCurrentRangeStart(0.0);
    juce::MessageManager::getInstance()->runDispatchLoopUntil(100);
    require(g.scrollPositionY() == 0, "dragging the scroll bar scrolls the rows");
    // A drag across the scrolled rows paints the cells it crosses.
    rack_cmd::CommandEngine(rig.controller).batch({rack_cmd::ClearRackPattern{(rig.controller).channelRack().selectedPattern}}, "Clear").changed;
    g.setScrollPositionY(g.maxScrollY());
    rig.stroke(rig.cellCentre(13, 2), {rig.cellCentre(15, 2)});
    require(rig.step(13, 2).on && rig.step(14, 2).on && rig.step(15, 2).on && rig.totalOn() == 3, "a vertical drag works on scrolled rows");
    // The ruler stays inert while the rows scroll under it.
    const auto frozen = rig.rack();
    rig.click({ChannelRackGrid::defaultHeaderWidth + 40, 5});
    require(rig.rack() == frozen, "clicking the ruler changes nothing");
    // Removing channels takes the scrolling away again.
    for (int i = 0; i < 12; ++i) g.runChannelCommand(g.selectedChannel(), ChannelRackGrid::cmdDelete);
    rig.view.refresh();
    require(rig.rack().channelCount == 4 && g.maxScrollY() == 0 && g.scrollPositionY() == 0 && !bar->isVisible(), "with few channels the scrolling goes away");
    // A full rack of 64: the last row scrolls into view, and the selection is wider than 32 bits.
    while (rig.rack().channelCount < maxChannels) g.addChannelWithSound("cowbell");
    rig.view.refresh();
    require(rig.rack().channelCount == 64 && g.selectedChannel() == 63 && g.rowBounds(63).getBottom() <= g.getHeight() && bar->isVisible(),
            "64 channels fit the rack and the last one is scrolled into view");
    g.selectAllChannels();
    require(g.selectedChannels().size() == 64 && g.isChannelSelected(63), "every one of 64 channels can be selected");
    g.selectChannel(40);
    g.toggleChannelSelection(63);
    require(g.selectedChannels() == std::vector<int>{40, 63} && g.selectedChannel() == 63, "Ctrl-click selects channels past the 32nd");
    // (Renamed first: swapping two identical channels would change nothing, and is not an edit.)
    rack_cmd::CommandEngine(rig.controller).batch({rack_cmd::RenameRackChannel{40, "Forty"},
            rack_cmd::RenameRackChannel{63, "Last"}}, "Rename").changed;
    g.runChannelCommand(63, ChannelRackGrid::cmdMoveUp);
    require(g.selectedChannels() == std::vector<int>{39, 62} && rig.rack().info[62].name == "Last" && rig.rack().info[39].name == "Forty",
            "moving channels past the 32nd keeps the selection with them");
    std::cout << "PASS: 16 and 64 channels scroll vertically\n";
}

// ---- painting ---------------------------------------------------------------------
static void paintAndEraseStrokes() {
    Rig rig;
    auto& g = rig.grid;
    // A click paints one step and selects its channel.
    rig.click(rig.cellCentre(1, 4));
    require(rig.step(1, 4).on && rig.onCount(1) == 1 && g.selectedChannel() == 1, "a click paints a step and selects the channel");
    require(rig.controller.undoLabel() == "Add steps", "and is one undo step");
    rig.click(rig.cellCentre(1, 4));
    require(!rig.step(1, 4).on && rig.controller.undoLabel() == "Remove steps", "a second click erases it");

    // A drag paints every cell between press and release, as one undo step.
    rig.stroke(rig.cellCentre(0, 2), {rig.cellCentre(0, 5), rig.cellCentre(0, 9)});
    bool run = true;
    for (int s = 0; s < 16; ++s) run = run && (rig.step(0, s).on == (s >= 2 && s <= 9));
    require(run && rig.onCount(0) == 8, "dragging paints steps 3 to 10 and nothing else");
    require(rig.controller.undo() && rig.onCount(0) == 0 && !rig.step(1, 4).on, "the whole stroke undoes together");
    require(rig.controller.redo() && rig.onCount(0) == 8, "and redoes together");

    // A fast drag that skips cells still leaves no gaps.
    rig.stroke(rig.cellCentre(2, 0), {rig.cellCentre(2, 15)});
    require(rig.onCount(2) == 16, "a jump across the row paints all 16 steps");

    // Starting on a painted step erases while dragging, and only touches what the stroke passes.
    rig.stroke(rig.cellCentre(0, 5), {rig.cellCentre(0, 7)});
    require(!rig.step(0, 5).on && !rig.step(0, 6).on && !rig.step(0, 7).on && rig.step(0, 4).on && rig.step(0, 8).on,
            "pressing a painted step erases along the drag");
    // Dragging back over cells does not undo the stroke's own work.
    rig.stroke(rig.cellCentre(3, 0), {rig.cellCentre(3, 6), rig.cellCentre(3, 2)});
    require(rig.step(3, 0).on && rig.step(3, 6).on && rig.step(3, 2).on && rig.onCount(3) == 7, "a stroke that turns back keeps what it painted");

    // A drag across rows paints each row it crosses.
    rig.stroke(rig.cellCentre(0, 12), {rig.cellCentre(3, 12)});
    require(rig.step(0, 12).on && rig.step(1, 12).on && rig.step(2, 12).on && rig.step(3, 12).on, "vertical drags paint the cells they pass");

    // Right button always erases, even from an empty cell, and only along its path.
    const int others = rig.onCount(0) + rig.onCount(1) + rig.onCount(3);
    rig.stroke(rig.cellCentre(2, 0), {rig.cellCentre(2, 15)}, rightButton);
    require(rig.onCount(2) == 0 && rig.onCount(0) + rig.onCount(1) + rig.onCount(3) == others, "right-drag erases a whole row and leaves the others");
    rig.click(rig.cellCentre(2, 9), rightButton);
    require(!rig.step(2, 9).on, "a right-click on an empty step does not paint");
    rig.click(rig.cellCentre(3, 0), rightButton);
    require(!rig.step(3, 0).on, "a right-click on a painted step erases it");

    // Dragging beyond the edges stays on the grid.
    rig.stroke(rig.cellCentre(1, 14), {{g.getWidth() + 80, rig.cellCentre(1, 14).y}});
    require(rig.step(1, 14).on && rig.step(1, 15).on, "dragging past the right edge reaches the last step");
    bool hiddenOff = true;
    for (int s = 16; s < 64; ++s) hiddenOff = hiddenOff && !rig.step(1, s).on;
    require(hiddenOff, "...and never paints steps beyond the pattern's length");
    rig.stroke(rig.cellCentre(1, 1), {{5, rig.cellCentre(1, 1).y}});
    require(rig.step(1, 0).on, "dragging into the header reaches the first step");
    rig.stroke(rig.cellCentre(2, 3), {{rig.cellCentre(2, 3).x, g.getHeight() + 200}});
    require(rig.step(2, 3).on && rig.step(3, 3).on && rig.rack().channelCount == 4, "dragging below the rack stops at the last channel");

    // Presses on the ruler, the empty area and the right margin do nothing.
    const auto snapshot = rig.rack();
    rig.click({ChannelRackGrid::defaultHeaderWidth + 30, 5});
    rig.click({ChannelRackGrid::defaultHeaderWidth + 30, g.rowBounds(3).getBottom() + 3});
    rig.click({g.getWidth() - 2, rig.cellCentre(0, 0).y});
    require(rig.rack() == snapshot, "clicks outside the cells change nothing");

    // Painting previews the sound of the channel at the step's velocity.
    NoteQueue::Event event{};
    while (rig.engine.rackAuditions.pop(event)) {}
    rig.click(rig.cellCentre(0, 14));
    require(rig.engine.rackAuditions.pop(event) && event.note == 0 && event.velocity > 0.0f, "painting a step plays the channel");
    while (rig.engine.rackAuditions.pop(event)) {}
    rig.click(rig.cellCentre(0, 14));      // erasing is silent
    require(!rig.engine.rackAuditions.pop(event), "erasing a step makes no sound");
    std::cout << "PASS: paint, erase and drag strokes\n";
}

// ---- the channel header -------------------------------------------------------------
static void headerControls() {
    Rig rig;
    auto& g = rig.grid;
    auto centre = [](juce::Rectangle<int> r) { return r.getCentre(); };
    int structure = 0, selection = 0;
    g.onStructureChanged = [&] { ++structure; };
    g.onSelectionChanged = [&] { ++selection; };

    // Mute light: left click mutes, right click solos.
    rig.click(centre(g.muteRect(1)));
    require(rig.rack().channels[1].mute && !rig.rack().audible(1) && rig.rack().audible(0) && g.selectedChannel() == 1 && selection == 1,
            "the light mutes the channel (and selects it)");
    rig.click(centre(g.muteRect(1)));
    require(!rig.rack().channels[1].mute, "and unmutes it");
    rig.click(centre(g.muteRect(2)), rightButton);
    require(rig.rack().channels[2].solo && !rig.rack().audible(0) && rig.rack().audible(2), "right-clicking the light solos");
    rig.click(centre(g.soloRect(2)));
    require(!rig.rack().channels[2].solo && rig.rack().audible(0), "the S chip toggles solo");
    rig.click(centre(g.soloRect(3)));
    require(rig.rack().channels[3].solo && !rig.rack().audible(2), "the S chip solos another channel");
    rig.click(centre(g.soloRect(3)));
    require(rig.rack().audible(0) && rig.rack().audible(2) && rig.rack().audible(3), "and un-solos it");

    // Name: a click selects and previews.
    NoteQueue::Event event{};
    while (rig.engine.rackAuditions.pop(event)) {}
    rig.click(centre(g.nameRect(2)));
    require(g.selectedChannel() == 2 && rig.engine.rackAuditions.pop(event) && event.note == 2 && event.velocity > 0.0f, "clicking a name selects it and plays it");
    // The lamp beside the steps selects its channel but, unlike the name button, does not play it.
    while (rig.engine.rackAuditions.pop(event)) {}
    rig.click(centre(g.lampRect(3)));
    require(g.selectedChannel() == 3 && !rig.engine.rackAuditions.pop(event), "clicking the selection lamp selects the channel without playing it");
    rig.click(centre(g.nameRect(2)));
    require(g.selectedChannel() == 2, "test setup: channel 2 selected again");

    // What the tooltips say (the name button no longer has room to show what plays).
    {
        auto tip = [&](juce::Point<int> p) { g.mouseMove(mouse(g, p)); return g.getTooltip(); };
        require(tip(centre(g.nameRect(0))).containsIgnoreCase("built-in drum") && tip(centre(g.nameRect(0))).containsIgnoreCase("click to hear"),
                "the name button's tooltip says what plays and how to hear it");
        {   // A channel that plays a sample file says which file.
            const auto file = juce::File::getSpecialLocation(juce::File::tempDirectory).getNonexistentChildFile("rack-look-sample", ".wav");
            auto clip = std::make_shared<alien::SessionAudioClip>();
            clip->sampleRate = 8000; clip->channels = 1; clip->frames = 800;
            clip->left.assign(800, 0.3f); clip->buildWaveform();
            const std::atomic<bool> cancel{false};
            juce::String error;
            require(alien::writeClipWav(file, *clip, cancel, error), "test setup: a sample file can be written");
            alien::command::loadRackSample(rig.controller, file, 1);
            const auto path = file.getFullPathName().toStdString();
            for (int i = 0; i < 600 && rig.controller.channelRack().info[1].sample != path; ++i)
                juce::MessageManager::getInstance()->runDispatchLoopUntil(10);
            require(rig.controller.channelRack().info[1].sample == path && !rig.controller.rackChannelOffline(1), "test setup: the sample loaded");
            rig.view.refresh();
            require(tip(centre(g.nameRect(1))).contains(file.getFileName()), "a sample channel's tooltip names the file");
            file.deleteFile();
        }
        {   // A sample the project names but cannot find (the red name) says so, as the old second line did.
            Rig lost;
            require([&] {
                // Explicit offline-file snapshot, separate from user edit commands.
                auto snapshot = (lost.controller).document();
                auto fixtureRack = snapshot.channelRack;
                if (!fixtureRack.addChannel("Boom", "C:/missing/boom.wav")) return false;
                if (!snapshot.setRack(std::move(fixtureRack))) return false;
                (lost.controller).revertTo(snapshot);
                return true;
            }(), "prepare explicit offline rack snapshot");
            lost.view.refresh();
            lost.grid.mouseMove(mouse(lost.grid, centre(lost.grid.nameRect(4))));
            const auto lostTip = lost.grid.getTooltip();
            require(lostTip.containsIgnoreCase("missing") && lostTip.contains("boom.wav"), "a missing sample's tooltip says the file is missing");
        }
        require(tip(centre(g.lampRect(0))).containsIgnoreCase("selected channel"), "the lamp's tooltip says what it is");
        require(tip(centre(g.panRect(0))).containsIgnoreCase("pan") && tip(centre(g.volumeRect(0))).containsIgnoreCase("volume"), "the knobs say what they are");
    }

    // Volume knob: dragging up raises it; the whole drag is one undo step.
    const float start = rig.rack().channels[0].volume;
    const auto knob = centre(g.volumeRect(0));
    g.mouseDown(mouse(g, knob));
    g.mouseDrag(mouse(g, {knob.x, knob.y - 10}, leftButton, 1, true));
    g.mouseDrag(mouse(g, {knob.x, knob.y - 30}, leftButton, 1, true));
    g.mouseUp(mouse(g, {knob.x, knob.y - 30}));
    require(rig.rack().channels[0].volume > start + 0.1f && rig.rack().channels[0].volume <= 1.0f, "dragging up raises the volume");
    require(rig.controller.undoLabel() == "Change channel volume", "and is labelled for the undo menu");
    require(rig.controller.undo() && rig.rack().channels[0].volume == start, "a whole drag is one undo step");
    g.mouseDown(mouse(g, knob));
    g.mouseDrag(mouse(g, {knob.x, knob.y + 300}, leftButton, 1, true));
    g.mouseUp(mouse(g, knob));
    require(rig.rack().channels[0].volume == 0.0f, "dragging down stops at silence");
    g.mouseDown(mouse(g, knob));
    g.mouseDrag(mouse(g, {knob.x, knob.y - 5000}, leftButton, 1, true));
    g.mouseUp(mouse(g, knob));
    require(rig.rack().channels[0].volume == 1.0f, "and dragging up stops at the top");
    rig.press(g, knob, leftButton, 2);
    require(rig.rack().channels[0].volume == defaultChannelVolume, "double-click resets the volume");
    // Shift gives a finer drag.
    const juce::ModifierKeys shift(juce::ModifierKeys::leftButtonModifier | juce::ModifierKeys::shiftModifier);
    g.mouseDown(mouse(g, knob, shift));
    g.mouseDrag(mouse(g, {knob.x, knob.y - 20}, shift, 1, true));
    g.mouseUp(mouse(g, knob, shift));
    require(rig.rack().channels[0].volume > defaultChannelVolume && rig.rack().channels[0].volume < defaultChannelVolume + 0.06f, "shift-drag is a fine adjustment");
    rig.press(g, knob, leftButton, 2);

    // Pan knob: dragging up pans right and snaps to centre near zero; double-click centres.
    const auto pan = centre(g.panRect(1));
    g.mouseDown(mouse(g, pan));
    g.mouseDrag(mouse(g, {pan.x, pan.y - 1}, leftButton, 1, true));
    require(rig.rack().channels[1].pan == 0.0f, "a tiny pan move snaps to the centre");
    g.mouseDrag(mouse(g, {pan.x, pan.y - 30}, leftButton, 1, true));
    g.mouseUp(mouse(g, {pan.x, pan.y - 30}));
    require(rig.rack().channels[1].pan > 0.3f, "dragging up pans right");
    g.mouseDown(mouse(g, pan));
    g.mouseDrag(mouse(g, {pan.x, pan.y + 400}, leftButton, 1, true));
    g.mouseUp(mouse(g, pan));
    require(rig.rack().channels[1].pan == -1.0f, "and dragging down pans hard left");
    rig.press(g, pan, leftButton, 2);
    require(rig.rack().channels[1].pan == 0.0f, "double-click centres the pan");

    // Wheel on a knob.
    juce::MouseWheelDetails wheel{}; wheel.deltaY = 0.5f;
    g.mouseWheelMove(mouse(g, centre(g.volumeRect(3))), wheel);
    require(rig.rack().channels[3].volume > defaultChannelVolume, "the wheel turns a volume knob up");
    wheel.deltaY = -0.5f;
    g.mouseWheelMove(mouse(g, centre(g.panRect(3))), wheel);
    require(rig.rack().channels[3].pan < 0.0f, "and a pan knob left");

    // The channel menu: what it offers and every command.
    const auto menuTexts = entries(g.channelMenu(0));
    for (const int id : {ChannelRackGrid::cmdRename, ChannelRackGrid::cmdMute, ChannelRackGrid::cmdSolo, ChannelRackGrid::cmdClearSteps, ChannelRackGrid::cmdMoveUp,
                         ChannelRackGrid::cmdMoveDown, ChannelRackGrid::cmdDelete, ChannelRackGrid::cmdSilent, ChannelRackGrid::cmdLoadSample,
                         ChannelRackGrid::outputMaster, ChannelRackGrid::chokeNone})
        require(entry(menuTexts, id) != nullptr, "the channel menu offers every command");
    for (std::size_t i = 0; i < builtinSounds.size(); ++i) require(entry(menuTexts, ChannelRackGrid::builtinBase + static_cast<int>(i)) != nullptr, "and every built-in sound");
    for (int t = 0; t < rig.controller.document().trackCount(); ++t) require(entry(menuTexts, ChannelRackGrid::outputBase + t) != nullptr, "and every Session track");
    for (int group = 0; group < maxChokeGroup; ++group) require(entry(menuTexts, ChannelRackGrid::chokeBase + group) != nullptr, "and every choke group");
    require(!entry(menuTexts, ChannelRackGrid::cmdMoveUp)->enabled && entry(menuTexts, ChannelRackGrid::cmdMoveDown)->enabled, "the first channel cannot move up");
    require(!entry(entries(g.channelMenu(3)), ChannelRackGrid::cmdMoveDown)->enabled, "and the last cannot move down");
    require(entry(menuTexts, ChannelRackGrid::builtinBase)->ticked && entry(menuTexts, ChannelRackGrid::outputMaster)->ticked && entry(menuTexts, ChannelRackGrid::chokeNone)->ticked,
            "the menu ticks the current sound, output and choke group");
    require(entries(g.channelMenu(99)).empty() && entries(g.outputMenu(-1)).empty(), "there is no menu for a missing channel");

    ShownMenu shown;
    g.menuLauncher = [&](juce::PopupMenu menu, juce::Rectangle<int> area, std::function<void(int)> done) {
        shown.shown = true; shown.menu = std::move(menu); shown.area = area; shown.done = std::move(done);
    };
    rig.click(centre(g.nameRect(1)), rightButton);
    require(shown.shown && shown.area == g.nameRect(1) && g.selectedChannel() == 1 && entry(entries(shown.menu), ChannelRackGrid::cmdRename) != nullptr,
            "right-clicking a name opens the channel menu beside it");
    shown.done(ChannelRackGrid::cmdMute);
    require(rig.rack().channels[1].mute, "choosing Mute mutes the channel");
    shown.reset();
    rig.click(centre(g.panRect(2)), rightButton);
    require(shown.shown && shown.area == g.nameRect(2), "right-clicking a knob opens the menu too");
    const auto before = rig.rack();
    shown.done(0);
    require(rig.rack() == before, "dismissing the menu changes nothing");
    shown.reset();
    rig.click(centre(g.routeRect(2)));
    const auto routeEntries = entries(shown.menu);
    require(shown.shown && shown.area == g.routeRect(2) && entry(routeEntries, ChannelRackGrid::outputMaster) != nullptr && entry(routeEntries, ChannelRackGrid::outputMaster)->ticked
            && entry(routeEntries, ChannelRackGrid::cmdRename) == nullptr, "the M chip opens a short menu of outputs");
    shown.done(ChannelRackGrid::outputBase + 1);
    require(rig.rack().channels[2].output == 1, "choosing a track routes the channel to it");
    shown.reset();
    rig.click(centre(g.routeRect(2)));
    require(entry(entries(shown.menu), ChannelRackGrid::outputBase + 1)->ticked, "and the menu ticks it next time");
    shown.reset();
    g.menuLauncher = nullptr;

    // Rename: double-click a name asks for a new one.
    juce::String asked, current;
    juce::String reply = "Boom";
    g.nameRequester = [&](const juce::String& title, const juce::String& now, std::function<void(const juce::String&)> done) {
        asked = title; current = now; done(reply);
    };
    rig.press(g, centre(g.nameRect(0)), leftButton, 2);
    require(asked == "Rename channel" && current == "Kick" && rig.rack().info[0].name == "Boom", "double-clicking a name renames the channel");
    require(rig.controller.undoLabel() == "Rename channel" && rig.controller.undo() && rig.rack().info[0].name == "Kick", "and it can be undone");
    const int structureBefore = structure;
    reply = "   ";
    g.runChannelCommand(0, ChannelRackGrid::cmdRename);
    require(rig.rack().info[0].name == "Kick", "a blank name is refused");
    reply = "  Spaced out  ";
    g.runChannelCommand(0, ChannelRackGrid::cmdRename);
    require(rig.rack().info[0].name == "Spaced out" && structure > structureBefore, "names are trimmed and the screen is told");
    g.nameRequester = [&](const juce::String&, const juce::String&, std::function<void(const juce::String&)>) { /* cancelled */ };
    const auto beforeCancel = rig.rack();
    g.runChannelCommand(0, ChannelRackGrid::cmdRename);
    require(rig.rack() == beforeCancel, "cancelling the rename changes nothing");
    g.nameRequester = nullptr;

    // The rest of the menu commands.
    g.runChannelCommand(0, ChannelRackGrid::cmdMute);
    require(rig.rack().channels[0].mute, "menu: mute");
    g.runChannelCommand(0, ChannelRackGrid::cmdMute);
    g.runChannelCommand(1, ChannelRackGrid::cmdSolo);
    require(rig.rack().channels[1].solo, "menu: solo");
    g.runChannelCommand(1, ChannelRackGrid::cmdSolo);
    g.runChannelCommand(0, ChannelRackGrid::builtinBase + 5);
    require(rig.rack().info[0].sample == "builtin:tom" && rig.rack().info[0].name == "Tom", "menu: choose a built-in sound (renames the channel)");
    while (rig.engine.rackAuditions.pop(event)) {}
    g.runChannelCommand(0, ChannelRackGrid::builtinBase + 1);
    require(rig.engine.rackAuditions.pop(event) && event.note == 0, "and the new sound is played");
    g.runChannelCommand(0, ChannelRackGrid::cmdSilent);
    require(rig.rack().info[0].sample.empty(), "menu: silent");
    g.runChannelCommand(1, ChannelRackGrid::outputBase + 2);
    require(rig.rack().channels[1].output == 2, "menu: route to track 3");
    g.runChannelCommand(1, ChannelRackGrid::outputMaster);
    require(rig.rack().channels[1].output == masterOutput, "menu: route to master");
    g.runChannelCommand(2, ChannelRackGrid::chokeBase + 2);
    require(rig.rack().channels[2].chokeGroup == 3, "menu: choke group 3");
    g.runChannelCommand(2, ChannelRackGrid::chokeNone);
    require(rig.rack().channels[2].chokeGroup == 0, "menu: no choke group");
    g.runChannelCommand(99, ChannelRackGrid::cmdDelete);
    g.runChannelCommand(-1, ChannelRackGrid::cmdMute);
    require(rig.rack().channelCount == 4, "commands for a missing channel do nothing");
    rig.click(rig.cellCentre(3, 0));
    g.runChannelCommand(3, ChannelRackGrid::cmdClearSteps);
    require(rig.onCount(3) == 0, "menu: clear the channel's steps");
    const auto nameOf = [&](int c) { return rig.rack().info[static_cast<std::size_t>(c)].name; };
    const auto first = nameOf(0), second = nameOf(1);
    g.runChannelCommand(0, ChannelRackGrid::cmdMoveDown);
    require(nameOf(0) == second && nameOf(1) == first && g.selectedChannel() == 1, "menu: move down (selection follows)");
    g.runChannelCommand(1, ChannelRackGrid::cmdMoveUp);
    require(nameOf(0) == first && g.selectedChannel() == 0, "menu: move up");
    g.runChannelCommand(0, ChannelRackGrid::cmdMoveUp);
    require(nameOf(0) == first && g.selectedChannel() == 0, "moving the first channel up does nothing");
    rig.click(rig.cellCentre(2, 5));
    g.runChannelCommand(3, ChannelRackGrid::cmdDelete);
    require(rig.rack().channelCount == 3 && g.selectedChannel() <= 2, "menu: delete a channel");
    g.runChannelCommand(0, ChannelRackGrid::cmdDelete);
    require(rig.rack().channelCount == 2 && g.selectedChannel() <= 1, "menu: delete the first channel (selection stays valid)");
    require(rig.controller.undo() && rig.rack().channelCount == 3, "deleting is undoable");
    g.addChannelWithSound("cowbell");
    require(rig.rack().channelCount == 4 && rig.rack().info[3].sample == "builtin:cowbell" && rig.rack().info[3].name == "Cowbell" && g.selectedChannel() == 3,
            "adding a drum channel selects it");
    g.addChannelWithSound("no such sound");
    require(rig.rack().channelCount == 4, "an unknown sound adds nothing");
    for (int i = 0; i < maxChannels + 4; ++i) g.addChannelWithSound("kick");
    require(rig.rack().channelCount == maxChannels, "the rack stops at 64 channels");
    require(rig.controller.undo() && rig.rack().channelCount == maxChannels - 1, "each add is undoable");
    std::cout << "PASS: mute/solo lights, knobs, name clicks, menus and rename\n";
}

// ---- graph editor ----------------------------------------------------------------------
static void graphProjectScale() {
    Rig rig; auto& c = rig.controller; auto& graph = rig.graph; auto& grid = rig.grid;
    require([&] {
        std::vector<rack_cmd::Command> edits;
        const int pattern = c.channelRack().selectedPattern;
        for (int channel : {0, 1}) for (int step : {0, 4, 8}) {
            edits.emplace_back(rack_cmd::SetRackStep{pattern, channel, step, true});
            edits.emplace_back(rack_cmd::SetRackStepValue{pattern, channel, step, "velocity", 100});
            edits.emplace_back(rack_cmd::SetRackStepValue{pattern, channel, step, "pitch", 1});
        }
        return rack_cmd::CommandEngine(c).batch(edits, "Prepare scale steps").changed;
    }(), "prepare pitch graph steps");
    graph.setField(StepField::pitch); grid.selectChannel(0);
    juce::Button* follow = nullptr;
    for (int i = 0; i < graph.getNumChildComponents(); ++i) if (graph.getChildComponent(i)->getName() == "Follow project scale in rack pitch graph") follow = dynamic_cast<juce::Button*>(graph.getChildComponent(i));
    require(follow && follow->isEnabled() && graph.getLocalBounds().contains(follow->getBounds()) && !follow->getToggleState(), "pitch graph exposes opt-in project scale control");
    const auto beforeToggle = c.undoLabel(); clickButton(*follow);
    require(c.undoLabel() == beforeToggle && rig.step(0, 0).pitch == 1, "enabling graph snapping changes no saved pitches or history");
    require(graph.setValue(0, 3, "undefined") && rig.step(0, 0).pitch == 3, "undefined project context falls back to chromatic input"); c.undo();
    require(alien::command::setProjectScale(c, 0, ScaleType::major, c.document().identityScope), "define C major");
    const auto point = [&](int step, int value) { return juce::Point<int>{grid.stepLeft(step) + grid.cellWidth() / 2, graph.yForValue(value)}; };
    graph.mouseDown(mouse(graph, point(0, 1))); graph.mouseDrag(mouse(graph, point(8, 5), leftButton, 1, true)); graph.mouseUp(mouse(graph, point(8, 5)));
    require(rig.step(0, 0).pitch == 0 && rig.step(0, 4).pitch == 2 && rig.step(0, 8).pitch == 5 && !rig.step(0, 1).on, "graph stroke snaps each interpolated active step, preserving off steps");
    c.undo(); require(rig.step(0, 0).pitch == 1 && rig.step(0, 4).pitch == 1 && rig.step(0, 8).pitch == 1, "one Undo restores complete snapped stroke");
    c.redo(); require(rig.step(0, 4).pitch == 2, "Redo restores snapped values");
    require(alien::command::setProjectScale(c, 1, ScaleType::naturalMinor, c.document().identityScope), "change to C sharp minor");
    require(graph.setValue(0, -24, "low edge") && rig.step(0, 0).pitch == -23, "UI graph lower edge stays within scale");
    require(graph.setValue(4, 24, "high edge") && rig.step(0, 4).pitch == 23, "UI graph upper edge stays within scale");
    graph.mouseDown(mouse(graph, point(4, 10), rightButton)); graph.mouseUp(mouse(graph, point(4, 10)));
    require(rig.step(0, 4).pitch == 0, "right-click retains neutral chromatic reset");
    clickButton(*follow); require(graph.setValue(0, 0, "chromatic override") && rig.step(0, 0).pitch == 0, "disabled scale option permits chromatic pitch values");
    clickButton(*follow); require(rig.step(0, 0).pitch == 0, "reenabling does not rewrite existing out-of-scale pitch");
    require(graph.setValue(0, -24, "restore snapped edge"), "restore pitch edge for lane checks");
    graph.setField(StepField::pan); require(!follow->isEnabled(), "scale control is disabled for unrelated graph lanes");
    require(graph.setValue(0, 41, "pan unchanged") && rig.step(0, 0).pan == 41 && rig.step(0, 0).pitch == -23, "other graph values are not quantised or retuned");
    graph.setField(StepField::pitch);
    graph.mouseDown(mouse(graph, point(0, 3)));
    require(alien::command::setProjectScale(c, 9, ScaleType::naturalMinor, c.document().identityScope), "change shared scale during graph stroke");
    const auto beforeScaleDrag = rig.step(0, 8).pitch; graph.mouseDrag(mouse(graph, point(8, 12), leftButton, 1, true));
    require(rig.step(0, 8).pitch == beforeScaleDrag, "changed scale cancels old pitch gesture"); graph.mouseUp(mouse(graph, point(8, 12)));
    graph.mouseDown(mouse(graph, point(0, 3)));
    require(rack_cmd::CommandEngine(c).batch({rack_cmd::MoveRackChannel{0, (0) + (1)}}, "Move channel").changed, "move channel during graph stroke");
    const auto beforeMove = c.channelRack(); graph.mouseDrag(mouse(graph, point(8, 12), leftButton, 1, true));
    require(c.channelRack() == beforeMove, "row/lane changes refuse remaining old stroke"); graph.mouseUp(mouse(graph, point(8, 12)));
    graph.mouseDown(mouse(graph, point(0, 3))); c.newProject();
    require(rack_cmd::CommandEngine(c).batch({rack_cmd::SetRackStep{(c).channelRack().selectedPattern, 0, 8, true}}, "Prepare replacement steps").changed, "replacement has an editable target for stale-drag check");
    const auto fresh = c.channelRack(); graph.mouseDrag(mouse(graph, point(8, 12), leftButton, 1, true)); graph.mouseUp(mouse(graph, point(8, 12)));
    require(c.channelRack() == fresh, "replacement project refuses stale graph stroke");
    graph.mouseDown(mouse(graph, point(8, 3)));
    require(rack_cmd::CommandEngine(c).batch({rack_cmd::SetRackStepValue{(c).channelRack().selectedPattern, 0, 8, alien::rack_pattern::fieldName(StepField::pitch), 2}}, "External pattern edit").changed, "change pattern content during stroke");
    graph.mouseDrag(mouse(graph, point(8, 12), leftButton, 1, true)); graph.mouseUp(mouse(graph, point(8, 12)));
    require(rig.step(0, 8).pitch == 2, "external pattern revision cancels old stroke");
}

static void graphEditor() {
    Rig rig;
    auto& g = rig.grid;
    auto& graph = rig.graph;
    for (int s : {0, 4, 8, 12}) rig.click(rig.cellCentre(0, s));
    g.selectChannel(0);
    const auto plot = graph.plot();
    const auto xOf = [&](int s) { return g.stepLeft(s) + g.cellWidth() / 2; };
    require(plot.getX() == ChannelRackGrid::defaultHeaderWidth && graph.field() == StepField::velocity, "the graph lines up with the grid and starts on velocity");
    require(graph.valueAtY(plot.getY()) == 127 && graph.valueAtY(plot.getBottom()) == 1 && graph.valueAtY(plot.getCentreY()) > 55 && graph.valueAtY(plot.getCentreY()) < 72,
            "velocity runs 1 to 127 top to bottom");
    for (int y = plot.getY(); y < plot.getBottom(); ++y) require(graph.valueAtY(y) >= graph.valueAtY(y + 1), "higher on screen means a higher value");
    require(graph.valueAtY(-500) == 127 && graph.valueAtY(5000) == 1, "positions beyond the plot clamp to the ends");

    auto press = [&](juce::Point<int> p, juce::ModifierKeys mods = leftButton) { graph.mouseDown(mouse(graph, p, mods)); };
    auto drag = [&](juce::Point<int> p) { graph.mouseDrag(mouse(graph, p, leftButton, 1, true)); };
    auto release = [&](juce::Point<int> p) { graph.mouseUp(mouse(graph, p)); };

    // Click on a bar sets its velocity; the other bars are unchanged.
    press({xOf(4), plot.getY() + plot.getHeight() / 4});
    release({xOf(4), plot.getY() + plot.getHeight() / 4});
    const int v = rig.step(0, 4).velocity;
    require(v > 85 && v < 105 && rig.step(0, 0).velocity == defaultVelocity && rig.step(0, 8).velocity == defaultVelocity, "a click sets one step's velocity");
    // Drag across: a line from the first value to the last, steps in between interpolated, off steps untouched.
    press({xOf(0), plot.getY() + 4});
    drag({xOf(12), plot.getBottom() - 4});
    release({xOf(12), plot.getBottom() - 4});
    require(rig.step(0, 0).velocity >= 120 && rig.step(0, 12).velocity <= 8 && rig.step(0, 4).velocity > rig.step(0, 8).velocity && rig.step(0, 8).velocity > rig.step(0, 12).velocity,
            "dragging draws a line through the steps it crosses");
    require(rig.step(0, 5).velocity == defaultVelocity && !rig.step(0, 5).on, "steps that are off keep their values");
    require(rig.controller.undoLabel() == "Edit step velocity", "labelled for the undo menu");
    const auto drawn = rig.step(0, 8).velocity;
    require(rig.controller.undo() && rig.step(0, 8).velocity != drawn && rig.step(0, 4).velocity == v && rig.step(0, 0).velocity == defaultVelocity,
            "a whole drawing stroke undoes in one step");
    require(rig.controller.redo() && rig.step(0, 8).velocity == drawn, "and redoes in one step");
    // Dragging right to left works too.
    press({xOf(12), plot.getY() + 4});
    drag({xOf(0), plot.getBottom() - 4});
    release({xOf(0), plot.getBottom() - 4});
    require(rig.step(0, 12).velocity >= 120 && rig.step(0, 0).velocity <= 8 && rig.step(0, 4).velocity < rig.step(0, 8).velocity, "and in the other direction");
    // Right click resets to the default, and never draws while dragging.
    press({xOf(0), plot.getCentreY()}, rightButton);
    graph.mouseDrag(mouse(graph, {xOf(8), plot.getY()}, rightButton, 1, true));
    release({xOf(8), plot.getY()});
    require(rig.step(0, 0).velocity == defaultVelocity && rig.step(0, 8).velocity != 127, "right-click resets a bar and a right-drag draws nothing");

    // Pan: centre snaps to zero, extremes reach +-63.
    graph.setField(StepField::pan);
    press({xOf(8), plot.getY()}); release({xOf(8), plot.getY()});
    require(rig.step(0, 8).pan == 63, "pan: top is hard right");
    press({xOf(8), plot.getBottom()}); release({xOf(8), plot.getBottom()});
    require(rig.step(0, 8).pan == -63, "pan: bottom is hard left");
    press({xOf(8), plot.getCentreY() + 1}); release({xOf(8), plot.getCentreY() + 1});
    require(rig.step(0, 8).pan == 0, "pan: the middle snaps to centre");
    // Pitch.
    graph.setField(StepField::pitch);
    press({xOf(12), plot.getY()}); release({xOf(12), plot.getY()});
    require(rig.step(0, 12).pitch == 24, "pitch: top is +24 semitones");
    press({xOf(12), graph.yForValue(-7)}); release({xOf(12), graph.yForValue(-7)});
    require(rig.step(0, 12).pitch == -7, "pitch: a bar lands on the semitone it was drawn at");
    // Probability.
    graph.setField(StepField::probability);
    press({xOf(4), graph.yForValue(40)}); release({xOf(4), graph.yForValue(40)});
    require(rig.step(0, 4).probability == 40, "chance: a bar is a percentage");
    press({xOf(4), plot.getY() + 1}, rightButton); release({xOf(4), plot.getY() + 1});
    require(rig.step(0, 4).probability == 100, "chance: right-click restores 100%");
    // Gate, nudge and ratchet: the top of the plot is a full gate, a whole step of nudge and four hits.
    graph.setField(StepField::gate);
    press({xOf(4), graph.yForValue(30)}); release({xOf(4), graph.yForValue(30)});
    require(rig.step(0, 4).gate == 30, "gate: a bar is a percent of the step");
    press({xOf(4), plot.getY() + 1}, rightButton); release({xOf(4), plot.getY() + 1});
    require(rig.step(0, 4).gate == fullGate, "gate: right-click plays the whole sample again");
    graph.setField(StepField::nudge);
    press({xOf(4), plot.getY()}); release({xOf(4), plot.getY()});
    require(rig.step(0, 4).nudge == maxNudge, "nudge: the top is a whole step late");
    press({xOf(4), plot.getBottom()}); release({xOf(4), plot.getBottom()});
    require(rig.step(0, 4).nudge == 0, "nudge: the bottom is on the grid");
    graph.setField(StepField::ratchet);
    press({xOf(4), graph.yForValue(3)}); release({xOf(4), graph.yForValue(3)});
    require(rig.step(0, 4).ratchet == 3, "ratchet: three hits");
    press({xOf(4), plot.getY() - 10}); release({xOf(4), plot.getY() - 10});
    require(rig.step(0, 4).ratchet == maxRatchet, "ratchet: at most four hits");
    press({xOf(4), plot.getY() + 1}, rightButton); release({xOf(4), plot.getY() + 1});
    require(rig.step(0, 4).ratchet == 1 && rig.step(0, 4).gate == fullGate && rig.step(0, 4).probability == 100,
            "ratchet: right-click restores one hit and leaves the other lanes alone");
    for (const auto field : {StepField::velocity, StepField::pan, StepField::pitch, StepField::probability,
                             StepField::gate, StepField::nudge, StepField::ratchet, StepField::condition}) {
        graph.setField(field);
        for (const int value : {fieldMinimum(field), fieldDefault(field), fieldMaximum(field)})
            require(graph.yForValue(value) >= plot.getY() && graph.yForValue(value) <= plot.getBottom(), "values map inside the plot");
        require(graph.yForValue(fieldMaximum(field)) < graph.yForValue(fieldMinimum(field)), "and higher values sit higher");
    }
    // Off steps and the area left of the grid are not editable.
    const auto frozen = rig.rack();
    press({xOf(2), plot.getCentreY()}); release({xOf(2), plot.getCentreY()});
    press({20, plot.getCentreY()}); release({20, plot.getCentreY()});
    require(rig.rack() == frozen, "off steps and the header do not respond");
    // Choosing another channel edits that channel.
    rig.click(rig.cellCentre(1, 2));
    graph.setField(StepField::velocity);
    press({xOf(2), plot.getY() + 4}); release({xOf(2), plot.getY() + 4});
    require(rig.step(1, 2).velocity >= 120 && rig.step(0, 2).velocity == defaultVelocity, "the graph edits the selected channel");
    // The tab buttons switch what the graph draws.
    int tabs = 0;
    for (auto* child : graph.getChildren())
        if (auto* b = dynamic_cast<juce::TextButton*>(child); b && b->getName().startsWith("Graph shows ")) { ++tabs; clickButton(*b); }
    require(tabs == 8 && graph.field() == StepField::condition, "eight tabs choose velocity, pan, pitch, chance, gate, nudge, ratchet or condition");
    press({xOf(2), graph.yForValue(11)}); release({xOf(2), graph.yForValue(11)});   // channel 1 is selected now
    require(rig.step(1, 2).condition == 11, "condition: the top bar plays on every pass but the first");
    press({xOf(2), plot.getY() + 1}, rightButton); release({xOf(2), plot.getY() + 1});
    require(rig.step(1, 2).condition == 0, "condition: right-click plays on every pass again");
    for (auto* child : graph.getChildren())
        if (auto* b = dynamic_cast<juce::TextButton*>(child))
            require(b->getRight() <= ChannelRackGrid::defaultHeaderWidth && b->getBottom() < 90, "the tabs fit beside the plot, above the help text");
    std::cout << "PASS: graph editor draws velocity, pan, pitch, chance, gate, nudge and ratchet\n";
}

// ---- pattern bank and toolbar ----------------------------------------------------------
static void createPatternCommandHistory() {
    Rig rig; auto& c = rig.controller; c.markAsNewBaseline(); const auto before = c.document();
    rig.view.patternCommand(ChannelRackView::newPattern);
    require(c.channelRack().patternCount == before.channelRack.patternCount + 1 && c.undoLabel() == "New pattern", "rack New pattern uses named command");
    require(c.undo() && !c.canUndo() && sameContent(before,c.document()), "rack New pattern has exactly one Undo step");
    const auto redo = c.redoLabel(); c.setExternalBusy(true); rig.view.patternCommand(ChannelRackView::newPattern); c.setExternalBusy(false);
    require(sameContent(before,c.document()) && c.redoLabel() == redo, "busy rack New pattern preserves document and redo");
    rig.engine.recording.phase.store(RecordControls::countIn); rig.view.patternCommand(ChannelRackView::newPattern);
    require(sameContent(before,c.document()), "rack New pattern refuses during count-in"); rig.engine.recording.phase.store(RecordControls::idle);
}

static void patternBankAndToolbar() {
    Rig rig;
    auto& v = rig.view;
    int titles = 0;
    v.onTitleChanged = [&] { ++titles; };
    rig.click(rig.cellCentre(0, 0));
    v.patternCommand(ChannelRackView::clonePattern);
    require(rig.rack().patternCount == 2 && rig.rack().selectedPattern == 1 && rig.step(0, 0).on && titles > 0, "clone copies the pattern and selects the copy");
    rig.click(rig.cellCentre(0, 1));
    require(rig.step(0, 1).on && !rig.rack().pattern(0).steps[0][1].on, "editing the clone leaves the original alone");
    v.patternCommand(ChannelRackView::newPattern);
    require(rig.rack().patternCount == 3 && rig.onCount(0) == 0 && rig.rack().selectedPattern == 2, "a new pattern is empty");
    rig.click(rig.cellCentre(2, 3));
    v.patternCommand(ChannelRackView::clearPattern);
    require(rig.onCount(2) == 0 && rig.totalOn() == 0, "clear empties the pattern");
    rig.controller.undo();
    require(rig.onCount(2) == 1, "and clearing can be undone");
    {   // PARITY-28: Split by channel adds one pattern for each channel that plays, and is offered only when two or more do.
        const int patterns = rig.rack().patternCount;
        rig.click(rig.cellCentre(0, 0)); rig.click(rig.cellCentre(2, 1));
        v.patternCommand(ChannelRackView::splitPattern);
        require(rig.rack().patternCount == patterns + 2 && rig.rack().selectedPattern == 2 && rig.rack().pattern(patterns).steps[0][0].on
                    && !rig.rack().pattern(patterns).steps[2][1].on && rig.rack().pattern(patterns + 1).steps[2][1].on,
                "Split by channel makes a pattern for the kick and one for the hat");
        require(rig.controller.undo() && rig.rack().patternCount == patterns, "and is one Undo");
        v.patternCommand(ChannelRackView::clearPattern);
        rig.click(rig.cellCentre(0, 0));
        v.patternCommand(ChannelRackView::splitPattern);
        require(rig.rack().patternCount == patterns && v.hintText().contains("Only one channel"), "one playing channel has nothing to split, and says so");
        rig.click(rig.cellCentre(2, 1));   // two channels play again
        const auto regionsBefore = rig.controller.document().timeline.regions.size();
        v.patternCommand(ChannelRackView::splitPatternToSongId);
        require(rig.rack().patternCount == patterns + 2 && rig.controller.document().timeline.regions.size() == regionsBefore + 2,
                "Split by channel and place on Song adds the patterns and puts each on a rack lane");
        require(rig.controller.undo() && rig.rack().patternCount == patterns && rig.controller.document().timeline.regions.size() == regionsBefore, "in one Undo");
        rig.controller.undo();   // the extra click
        for (int undone = 0; undone < 4; ++undone) rig.controller.undo();   // the clear, the click and the first two clicks
        require(rig.onCount(2) == 1 && rig.onCount(0) == 0 && rig.rack().patternCount == patterns, "the pattern is as it was");
    }
    rig.controller.selectRackPattern(0);
    v.refresh();
    require(rig.step(0, 0).on && !rig.step(0, 1).on, "selecting a pattern shows its steps");

    // Rename goes through the same dialog seam as channels.
    rig.grid.nameRequester = [&](const juce::String& title, const juce::String& current, std::function<void(const juce::String&)> done) {
        require(title == "Rename pattern" && current == "Pattern 1", "the pattern dialog starts with the pattern's name");
        done("Groove A");
    };
    v.patternCommand(ChannelRackView::renamePattern);
    rig.grid.nameRequester = nullptr;
    require(rig.rack().patternNames[0] == "Groove A" && v.subtitle().contains("Groove A"), "renaming a pattern shows in the subtitle");

    v.patternCommand(ChannelRackView::deletePattern);
    require(rig.rack().patternCount == 2, "delete removes the selected pattern");
    while (rig.rack().patternCount > 1) v.patternCommand(ChannelRackView::deletePattern);
    v.patternCommand(ChannelRackView::deletePattern);
    require(rig.rack().patternCount == 1 && v.hintText().contains("at least one pattern"), "deleting the last pattern is refused and says why");
    v.patternCommand(ChannelRackView::deletePattern);
    require(rig.rack().patternCount == 1, "the last pattern cannot be deleted");
    require(!entry(entries(v.patternMenu()), ChannelRackView::deletePattern)->enabled, "and its menu entry is greyed out");
    require(v.subtitle().contains("Pattern") && v.subtitle().contains("16 steps") && v.subtitle().contains("swing 0%"), "the subtitle describes the pattern");
    rack_cmd::CommandEngine(rig.controller).batch({rack_cmd::SetRackSwing{0.5f}}, "Swing").changed;
    require(v.subtitle().contains("swing 50%"), "and the swing");

    // Toolbar widgets reflect and edit the document.
    juce::Slider* swing = nullptr;
    juce::ComboBox *length = nullptr, *patterns = nullptr;
    juce::TextButton *newButton = nullptr, *menuButton = nullptr, *addButton = nullptr;
    for (auto* child : v.getChildren()) {
        if (auto* s = dynamic_cast<juce::Slider*>(child)) swing = s;
        if (auto* b = dynamic_cast<juce::ComboBox*>(child)) { if (b->getName() == "Pattern length") length = b; if (b->getName() == "Pattern") patterns = b; }
        if (auto* b = dynamic_cast<juce::TextButton*>(child)) {
            if (b->getName() == "New pattern") newButton = b;
            if (b->getName() == "Pattern menu") menuButton = b;
            if (b->getName() == "Add channel") addButton = b;
        }
    }
    require(swing && length && patterns && newButton && menuButton && addButton, "the toolbar has its widgets");
    v.refresh();
    require(swing->getValue() == 50.0, "the swing slider shows the swing");
    swing->setValue(25.0, juce::sendNotificationSync);
    require(std::abs(rig.rack().swing - 0.25f) < 1e-6f, "moving the swing slider edits the rack");
    swing->setValue(30.0, juce::sendNotificationSync);
    swing->setValue(35.0, juce::sendNotificationSync);
    require(rig.controller.undoLabel() == "Change swing" && rig.controller.undo() && std::abs(rig.rack().swing - 0.5f) < 1e-6f, "a swing drag is one undo step");
    v.refresh();
    require(swing->getValue() == 50.0, "and the slider follows undo");
    swing->setValue(0.0, juce::sendNotificationSync);

    require(length->getSelectedId() == 16, "the length box shows 16 steps");
    length->setSelectedId(32, juce::sendNotificationSync);
    require(rig.rack().pattern(rig.rack().selectedPattern).length == 32 && rig.grid.length() == 32, "choosing 32 steps lengthens the pattern");
    length->setSelectedId(64, juce::sendNotificationSync);
    require(rig.grid.length() == 64, "and 64");
    length->setSelectedId(128, juce::sendNotificationSync);
    require(rig.grid.length() == 128 && rig.grid.contentWidth() == 128 * rig.grid.cellWidth() && rig.grid.maxScroll() > 0, "and 128 steps, which scroll sideways");
    rig.grid.setScrollPosition(rig.grid.maxScroll());
    require(rig.grid.stepAtX(rig.grid.cellBounds(0, 127).getCentreX()) == 127, "the last of 128 steps can be reached");
    rig.grid.setScrollPosition(0);
    length->setSelectedId(16, juce::sendNotificationSync);
    require(rig.grid.length() == 16, "and back to 16");

    clickButton(*newButton);
    require(rig.rack().patternCount == 2 && patterns->getNumItems() == 2 && patterns->getSelectedId() == 2, "the + button adds a pattern and the chooser lists it");
    const auto labelBefore = rig.controller.undoLabel();
    patterns->setSelectedId(1, juce::sendNotificationSync);
    require(rig.rack().selectedPattern == 0, "choosing a pattern selects it");
    require(rig.controller.undoLabel() == labelBefore, "choosing a pattern is a view change, not an undo step");

    // The "..." and "+ Channel" menus.
    ShownMenu shown;
    v.menuLauncher = [&](juce::PopupMenu menu, std::function<void(int)> done) { shown.shown = true; shown.menu = std::move(menu); shown.done = std::move(done); };
    clickButton(*menuButton);
    auto items = entries(shown.menu);
    require(shown.shown && entry(items, ChannelRackView::deletePattern)->enabled, "the pattern menu offers its commands");
    for (const int id : {ChannelRackView::newPattern, ChannelRackView::clonePattern, ChannelRackView::renamePattern, ChannelRackView::clearPattern,
                         ChannelRackView::importGroovePattern})
        require(entry(items, id) != nullptr, "including new, clone, rename, clear and import drum groove");
    shown.done(ChannelRackView::newPattern);
    require(rig.rack().patternCount == 3, "and runs the one chosen");
    shown.reset();
    clickButton(*addButton);
    items = entries(shown.menu);
    require(shown.shown && items.size() == builtinSounds.size() + alien::presets.size() + 1, "the + Channel menu lists drums, synth presets and a sampler");
    for (std::size_t i = 0; i < builtinSounds.size(); ++i)
        require(entry(items, ChannelRackView::addSoundBase + static_cast<int>(i))->text == builtinSounds[i].name, "in the order of the built-in sounds");
    shown.done(ChannelRackView::addSoundBase + 6);
    require(rig.rack().channelCount == 5 && rig.rack().info[4].sample == "builtin:rim" && rig.grid.selectedChannel() == 4, "choosing a drum adds it as a new channel");
    shown.done(0);
    require(rig.rack().channelCount == 5, "dismissing it adds nothing");
    while (rig.rack().channelCount < maxChannels) v.addChannelCommand(ChannelRackView::addSoundBase);
    require(rig.rack().channelCount == maxChannels && !addButton->isEnabled(), "the + Channel button turns off when the rack is full");
    require(!entry(entries(v.addChannelMenu()), ChannelRackView::addSampler)->enabled, "and so does the sampler entry");
    v.addChannelCommand(ChannelRackView::addSoundBase + 99);
    v.addChannelCommand(0);
    require(rig.rack().channelCount == maxChannels, "unknown commands do nothing");
    v.menuLauncher = nullptr;
    std::cout << "PASS: pattern bank, length, swing and the toolbar\n";
}

// ---- top bar -----------------------------------------------------------------------
static void topBarButton() {
    TopBar bar;
    bar.setSize(1400, TopBar::height);
    alien::views::Id chosen;
    bar.onViewSelected = [&](alien::views::Id view) { chosen = view; };
    std::vector<juce::TextButton*> views;
    for (auto* child : bar.getChildren())
        if (auto* b = dynamic_cast<juce::TextButton*>(child); b != nullptr && b->getName().startsWith("Show ")) views.push_back(b);
    require(views.size() == 6, "the top bar has six view buttons (the Song joined them)");
    juce::TextButton* rackButton = nullptr;
    for (auto* b : views) if (b->getName() == "Show Rack view") rackButton = b;
    require(rackButton != nullptr, "one of them is the Rack");
    for (auto* b : views) {
        require(b->getRight() <= bar.getWidth() && b->getWidth() >= 50 && b->getHeight() > 16, "every view button fits on the bar");
        for (auto* other : views) if (other != b) require(!b->getBounds().intersects(other->getBounds()), "and none overlap");
    }
    clickButton(*rackButton);
    require(chosen == alien::views::rack, "it opens the Channel Rack view");
    const std::array<std::pair<const char*, alien::views::Id>, 5> others{{{"Show Steps view", alien::views::steps}, {"Show Piano Roll view", alien::views::pianoRoll},
        {"Show Session view", alien::views::session}, {"Show Song view", alien::views::song}, {"Show Mixer view", alien::views::mixer}}};
    for (const auto& [name, view] : others)
        for (auto* b : views) if (b->getName() == name) { clickButton(*b); require(chosen == view, "the older view buttons keep their views"); }
    bar.setActiveView(alien::views::rack);
    require(rackButton->getToggleState(), "the button lights while the rack is shown");
    bar.setActiveView(alien::views::drums);
    require(!rackButton->getToggleState(), "and goes out for other views");
    bar.setActiveView(alien::views::steps);
    for (auto* b : views) require(b->getToggleState() == (b->getName() == "Show Steps view"), "only the shown view is lit");
    std::cout << "PASS: top-bar Rack button\n";
}

// ---- what you paint is what you hear ----------------------------------------------------
static void paintedPatternPlays() {
    Rig rig;
    rig.engine.patternMode.store(3);
    rig.engine.bpm.store(120);
    auto settle = [&] { rig.engine.playing.store(false); rig.render(60000); };    // lets previews and tails die away
    settle();
    require(rig.render(2048) == 0.0f, "nothing sounds before anything is painted");
    rig.click(rig.cellCentre(0, 0));                     // kick on step 1
    settle();
    rig.engine.playing.store(true);
    require(rig.render(2048) > 0.05f, "a step painted with the mouse plays when the transport runs");
    require(rig.engine.rackStep.load() == 0, "and the engine reports the step it is on");
    rig.render(6000 * 4);
    require(rig.engine.rackStep.load() >= 4, "the step display advances");
    settle();
    rig.click(rig.cellCentre(0, 0));                     // erase it again
    settle();
    rig.engine.playing.store(true);
    require(rig.render(24000) == 0.0f, "erasing the step silences it");
    settle();
    rig.click(rig.cellCentre(0, 0));
    settle();
    rig.click(rig.grid.muteRect(0).getCentre());         // mute light
    settle();
    rig.engine.playing.store(true);
    require(rig.render(24000) == 0.0f, "a muted channel is silent");
    settle();
    rig.click(rig.grid.muteRect(0).getCentre());
    rig.click(rig.grid.soloRect(1).getCentre());         // solo another channel
    settle();
    rig.engine.playing.store(true);
    require(rig.render(24000) == 0.0f, "soloing another channel silences this one");
    settle();
    rig.click(rig.grid.soloRect(1).getCentre());
    settle();
    rig.engine.playing.store(true);
    require(rig.render(2048) > 0.05f, "and everything returns when the solo is released");
    // A volume of zero is silent too.
    settle();
    const auto knob = rig.grid.volumeRect(0).getCentre();
    rig.grid.mouseDown(mouse(rig.grid, knob));
    rig.grid.mouseDrag(mouse(rig.grid, {knob.x, knob.y + 400}, leftButton, 1, true));
    rig.grid.mouseUp(mouse(rig.grid, knob));
    settle();
    rig.engine.playing.store(true);
    require(rig.render(24000) < 1e-4f, "a channel turned all the way down is silent");
    // Playhead repaint plumbing.
    rig.view.setPlayhead(7);
    rig.view.setPlayhead(7);
    rig.view.setPlayhead(-1);
    std::cout << "PASS: painted patterns are heard\n";
}

// ---- screenshots ----------------------------------------------------------------------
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
static void snapshots() {
    ui::StudioLookAndFeel look;
    juce::LookAndFeel::setDefaultLookAndFeel(&look);
    const char* directory = std::getenv("ALIEN_SNAPSHOT_DIR");
    {
        Rig rig(1180, 480); rig.view.addChannelCommand(ChannelRackView::addSynthBase + 9);
        PianoRollPattern notes; notes.loopSteps = 16;
        for (const int root : {48, 53, 55, 48}) {
            const double start = static_cast<double>(notes.notes.size() / 3) * 4;
            notes.add(root, start, 3.75); notes.add(root + 4, start, 3.75); notes.add(root + 7, start, 3.75);
        }
        require(alien::command::CommandEngine(rig.controller).execute(alien::command::SetRackChannelNotes{0, 4, std::make_shared<const PianoRollPattern>(notes)}).changed,
            "synth screenshot notes use the command");
        rig.view.refresh(); rig.grid.selectChannel(4);
        writePng(rig.view.createComponentSnapshot(rig.view.getLocalBounds(), true, 1.0f), directory, "rack-synth-channel.png");
    }
    {
        Rig rig(1180, 480);
        PianoRollPattern notes; notes.loopSteps = 16;
        for (int root : {48, 53, 55, 48}) {
            const double start = static_cast<double>(notes.notes.size() / 3) * 4;
            notes.add(root, start, 3.75); notes.add(root + 4, start, 3.75); notes.add(root + 7, start, 3.75);
        }
        require(alien::command::CommandEngine(rig.controller).execute(alien::command::SetRackChannelNotes{0, 1, std::make_shared<const PianoRollPattern>(notes)}).changed,
            "melodic screenshot notes use the command");
        rack_cmd::CommandEngine(rig.controller).batch({rack_cmd::SetRackStep{0, 0, 0, true},
                rack_cmd::SetRackStep{0, 0, 4, true},
                rack_cmd::SetRackStep{0, 0, 8, true},
                rack_cmd::SetRackStep{0, 0, 12, true}}, "Fixture drums").changed;
        rig.view.refresh(); rig.grid.selectChannel(1);
        const auto image = rig.view.createComponentSnapshot(rig.view.getLocalBounds(), true, 1.0f);
        require(hasDetail(image), "melodic rack preview draws");
        writePng(image, directory, "rack-melodic-notes.png");
    }
    for (const int length : {16, 32, 64}) {
        Rig rig(length == 64 ? 1000 : 1280, 720);
        [&] {
            if (!rack_cmd::CommandEngine(rig.controller).execute(rack_cmd::AddRackChannel{"tom"}).ok) return false;
            // The offline channel is a deliberate document fixture, never a file import.
            auto snapshot = rig.controller.document(); auto fixtureRack = snapshot.channelRack;
            if (!fixtureRack.addChannel("My sample", "C:/missing/boom.wav") || !snapshot.setRack(std::move(fixtureRack))) return false;
            rig.controller.revertTo(snapshot);
            std::vector<rack_cmd::Command> edits{rack_cmd::SetRackPatternLength{0, length}};
            for (int s = 0; s < length; s += 4) edits.emplace_back(rack_cmd::SetRackStep{0, 0, s, true});
            for (int s = 4; s < length; s += 8) {
                edits.emplace_back(rack_cmd::SetRackStep{0, 1, s, true});
                edits.emplace_back(rack_cmd::SetRackStepValue{0, 1, s, "velocity", 60 + (s * 7) % 60});
            }
            for (int s = 0; s < length; s += 2) {
                edits.emplace_back(rack_cmd::SetRackStep{0, 2, s, true});
                edits.emplace_back(rack_cmd::SetRackStepValue{0, 2, s, "velocity", 40 + (s * 13) % 87});
            }
            edits.insert(edits.end(), {rack_cmd::SetRackStep{0, 3, 6, true}, rack_cmd::SetRackStepValue{0, 3, 6, "pan", -50},
                rack_cmd::SetRackStepValue{0, 3, 6, "pitch", 5}, rack_cmd::SetRackStep{0, 4, 2, true},
                rack_cmd::SetRackStepValue{0, 4, 2, "probability", 50}, rack_cmd::SetRackStep{0, 5, 3, true},
                rack_cmd::SetRackStep{0, 5, 11, true}, rack_cmd::SetRackChannelMute{1, true}, rack_cmd::SetRackChannelOutput{1, 2},
                rack_cmd::SetRackChannelPan{1, .4}, rack_cmd::SetRackChannelVolume{2, .5}});
            return rack_cmd::CommandEngine(rig.controller).batch(edits, "Busy").changed;
        }();
        rig.view.refresh();
        rig.grid.selectChannel(2);
        rig.view.setPlayhead(length == 16 ? 5 : 3);
        const auto image = rig.view.createComponentSnapshot(rig.view.getLocalBounds(), true, 1.0f);
        require(image.getWidth() == rig.view.getWidth() && image.getHeight() == rig.view.getHeight(), "snapshot has the view's size");
        require(hasDetail(image), "the rack draws real content");
        writePng(image, directory, "rack-" + juce::String(length) + ".png");
    }
    {   // Default window, graph tabs, and the full rack with its scroll bar.
        Rig rig(1180, 640);
        for (int s : {0, 3, 4, 8, 10, 12}) rig.click(rig.cellCentre(0, s));
        rig.grid.selectChannel(0);
        for (const auto field : {StepField::velocity, StepField::pan, StepField::pitch, StepField::probability}) {
            rig.graph.setField(field);
            const auto image = rig.view.createComponentSnapshot(rig.view.getLocalBounds(), true, 1.0f);
            require(hasDetail(image), "every graph tab draws");
            if (field != StepField::pan) writePng(image, directory, "rack-graph-" + juce::String(static_cast<int>(field)) + ".png");
        }
        for (int i = 0; i < 12; ++i) rig.grid.addChannelWithSound(builtinSounds[static_cast<std::size_t>(i % 8)].id);
        for (int s = 0; s < 16; s += 3) for (int row = 0; row < 16; row += 5) rig.click(rig.cellCentre(row, s));
        rig.grid.setScrollPositionY(rig.grid.maxScrollY());
        const auto tall = rig.view.createComponentSnapshot(rig.view.getLocalBounds(), true, 1.0f);
        require(hasDetail(tall), "a full rack draws");
        writePng(tall, directory, "rack-16-channels.png");
        TopBar bar; bar.setSize(1180, TopBar::height); bar.setActiveView(alien::views::rack);
        writePng(bar.createComponentSnapshot(bar.getLocalBounds(), true, 1.0f), directory, "topbar.png");
    }
    juce::LookAndFeel::setDefaultLookAndFeel(nullptr);
    std::cout << "PASS: rack screens render\n";
}


// ---- what the rack looks like -----------------------------------------------------------
// Pixel checks on a real snapshot: the properties that make it read as FL Studio's rack, with Alien's colours.
static void lookChecks() {
    ui::StudioLookAndFeel look;
    juce::LookAndFeel::setDefaultLookAndFeel(&look);
    {
        Rig rig(1180, 640);
        auto& g = rig.grid;
        rack_cmd::CommandEngine(rig.controller).batch({rack_cmd::ClearRackPattern{(rig.controller).channelRack().selectedPattern}}, "Empty").changed;
        rig.view.refresh();
        rig.click(rig.cellCentre(0, 0));                 // channel 0, first step: lit
        rig.click(rig.cellCentre(2, 0));                 // channel 2, first step: lit ...
        rig.click(g.muteRect(2).getCentre());            // ... and the channel muted (this also selects it)
        rack_cmd::CommandEngine(rig.controller).batch({rack_cmd::SetRackChannelVolume{3, 0.0},
                rack_cmd::SetRackChannelVolume{1, 1.0}}, "Volumes").changed;
        rig.view.refresh();
        g.selectChannel(1);
        const auto image = rig.view.createComponentSnapshot(rig.view.getLocalBounds(), true, 1.0f);
        const auto origin = g.getPosition();
        auto at = [&](juce::Point<int> p) { return image.getPixelAt(origin.x + p.x, origin.y + p.y); };
        // The same trimming the grid paints with.
        auto button = [&](int row, int step) {
            return g.cellBounds(row, step).toFloat().withTrimmedLeft(step % 4 == 0 ? 3.5f : 1.5f).withTrimmedRight(1.5f).reduced(0.0f, 3.5f);
        };
        const auto cool = at(button(3, 1).getCentre().toInt()), warm = at(button(3, 5).getCentre().toInt());
        require(cool.getBlue() > cool.getRed() && warm.getRed() > warm.getBlue(), "steps are in groups of four, the second group tinted warm");
        const auto warmAgain = at(button(3, 13).getCentre().toInt()), coolAgain = at(button(3, 9).getCentre().toInt());
        require(warmAgain.getRed() > warmAgain.getBlue() && coolAgain.getBlue() > coolAgain.getRed(), "and so is every other group after it");
        const auto lit = at(button(0, 0).getCentre().toInt());
        require(lit.getGreen() > 150 && lit.getGreen() > lit.getRed() + 40 && lit.getBrightness() > cool.getBrightness() + 0.3f, "a lit step glows in the channel's own colour");
        // A lit step glows (the gap above it is tinted, the gap above an unlit step is not); one in a channel that will not sound is greyed.
        auto above = [&](juce::Rectangle<float> r) { return at({static_cast<int>(r.getCentreX()), static_cast<int>(r.getY()) - 2}); };
        require(above(button(0, 0)).getGreen() > above(button(0, 2)).getGreen() + 10, "a lit step glows");
        const auto litMuted = at(button(2, 0).getCentre().toInt());
        require(lit.getSaturation() > 0.45f && litMuted.getSaturation() < 0.3f, "a lit step in a channel that will not sound is greyed");
        // Raised: lighter along the top than along the bottom.
        const auto rect = button(3, 1);
        const auto top = at({static_cast<int>(rect.getCentreX()), static_cast<int>(rect.getY()) + 3});
        const auto bottom = at({static_cast<int>(rect.getCentreX()), static_cast<int>(rect.getBottom()) - 4});
        require(top.getBrightness() > bottom.getBrightness(), "step buttons are raised: lighter at the top than at the bottom");
        // The selection lamp, the channel light and the grip on the name button.
        require(at(g.lampRect(1).getCentre()).getGreen() > 150 && at(g.lampRect(3).getCentre()).getBrightness() < 0.2f, "the lamp is lit for the selected channel only");
        require(at(g.muteRect(0).getCentre()).getGreen() > 150 && at(g.muteRect(2).getCentre()).getBrightness() < 0.3f, "a channel's light is lit when it sounds and dark when it is muted");
        // A muted channel's light is ringed in the mute colour; the knobs have a pointer (pan at centre points straight up).
        const auto ring = at({g.muteRect(2).getCentreX() + 8, g.muteRect(2).getCentreY()});
        require(ring.getRed() > 200 && ring.getGreen() > 150 && ring.getBlue() < 130 && at({g.muteRect(0).getCentreX() + 8, g.muteRect(0).getCentreY()}).getBrightness() < 0.3f,
                "a muted channel's light is ringed, an audible one is not");
        // The pointer follows the value: volume at zero points to the lower left (7 o'clock), at full to the lower right (5 o'clock).
        const auto low = g.volumeRect(3).getCentre(), high = g.volumeRect(1).getCentre();
        require(at({low.x - 4, low.y + 3}).getBrightness() > 0.7f && at({low.x + 3, low.y + 3}).getBrightness() < 0.5f
                && at({high.x + 3, high.y + 3}).getBrightness() > 0.7f && at({high.x - 4, high.y + 3}).getBrightness() < 0.5f, "a knob's pointer follows its value");
        const auto panCentre = g.panRect(0).getCentre();
        require(at({panCentre.x - 1, panCentre.y - 5}).getBrightness() > 0.8f && at({panCentre.x - 8, panCentre.y - 5}).getBrightness() < 0.5f, "a knob has a pointer: pan at centre points straight up");
        const auto name = g.nameRect(0);
        int stripes = 0;
        bool inside = false;
        for (int x = name.getRight() - 17; x < name.getRight() - 1; ++x) {
            const bool dark = at({x, name.getCentreY()}).getBrightness() < 0.2f;
            if (dark && !inside) ++stripes;
            inside = dark;
        }
        require(stripes == 4, "the name button has its grip lines at the right end");
        require(at({name.getX() + 20, name.getY() + 2}).getBrightness() > at({name.getX() + 20, name.getBottom() - 3}).getBrightness(), "and is raised like the steps");
        // The playhead brightens the step it is on.
        rig.view.setPlayhead(1);
        const auto played = rig.view.createComponentSnapshot(rig.view.getLocalBounds(), true, 1.0f);
        auto atPlayed = [&](juce::Point<int> p) { return played.getPixelAt(origin.x + p.x, origin.y + p.y); };
        require(atPlayed(button(3, 1).getCentre().toInt()).getBrightness() > atPlayed(button(3, 2).getCentre().toInt()).getBrightness() + 0.02f, "the playhead brightens its step");
    }
    juce::LookAndFeel::setDefaultLookAndFeel(nullptr);
    std::cout << "PASS: the rack looks like FL Studio's\n";
}

static void rowToolCommands() {
    Rig rig;
    using Grid = ChannelRackGrid;
    rig.grid.runChannelCommand(0, Grid::cmdFill4);
    require(rig.step(0, 0).on && rig.step(0, 4).on && !rig.step(0, 1).on, "fill menu edits selected pattern");
    require(rig.controller.undo() && !rig.step(0, 0).on, "one fill command is one undo step");
    require(rig.controller.redo() && rig.step(0, 4).on, "redo restores fill");
    rig.grid.runChannelCommand(0, Grid::cmdCopyRow);
    rig.grid.runChannelCommand(1, Grid::cmdPasteRow);
    require(rig.step(1, 4).on && rig.controller.undo() && !rig.step(1, 4).on, "paste is undoable");
    rig.grid.runChannelCommand(0, Grid::cmdRotateRight);
    require(rig.step(0, 1).on && !rig.step(0, 0).on, "rotate command moves steps");
    rig.grid.runChannelCommand(0, Grid::cmdDuplicate);
    require(rig.rack().channelCount == 5 && rig.step(1, 1).on, "duplicate command copies row and adds channel");
    require(rig.controller.undo() && rig.rack().channelCount == 4, "duplicate undoes as one edit");
}

// A channel opened in the piano roll: its steps become notes and edited notes become steps again.
static void channelPianoRollChecks() {
    using rack::channelRootPitch;
    Rig rig;
    auto& c = rig.controller;
    // Steps -> notes.
    rack_cmd::CommandEngine(c).batch({rack_cmd::SetRackStep{c.channelRack().selectedPattern, 1, 0, true},
            rack_cmd::SetRackStepValue{c.channelRack().selectedPattern, 1, 0, "velocity", 90},
            rack_cmd::SetRackStepValue{c.channelRack().selectedPattern, 1, 0, "pan", 10},
            rack_cmd::SetRackStepValue{c.channelRack().selectedPattern, 1, 0, "pitch", 0},
            rack_cmd::SetRackStepValue{c.channelRack().selectedPattern, 1, 0, "probability", 100},
            rack_cmd::SetRackStep{c.channelRack().selectedPattern, 1, 4, true},
            rack_cmd::SetRackStepValue{c.channelRack().selectedPattern, 1, 4, "velocity", 127},
            rack_cmd::SetRackStepValue{c.channelRack().selectedPattern, 1, 4, "pan", 0},
            rack_cmd::SetRackStepValue{c.channelRack().selectedPattern, 1, 4, "pitch", 7},
            rack_cmd::SetRackStepValue{c.channelRack().selectedPattern, 1, 4, "probability", 50},
            rack_cmd::SetRackStep{c.channelRack().selectedPattern, 1, 15, true},
            rack_cmd::SetRackStepValue{c.channelRack().selectedPattern, 1, 15, "velocity", 20},
            rack_cmd::SetRackStepValue{c.channelRack().selectedPattern, 1, 15, "pan", -5},
            rack_cmd::SetRackStepValue{c.channelRack().selectedPattern, 1, 15, "pitch", -24},
            rack_cmd::SetRackStepValue{c.channelRack().selectedPattern, 1, 15, "probability", 100}}, "Fixture").changed;
    const auto& pattern = rig.rack().pattern(rig.rack().selectedPattern);
    auto notes = rack::channelNotes(pattern, 1);
    require(notes.notes.size() == 3 && notes.loopSteps == pattern.length, "each lit step is a note, over the pattern's length");
    require(notes.notes[0].startStep == 0.0 && notes.notes[0].lengthSteps == 1.0 && notes.notes[0].pitch == channelRootPitch,
            "a step is a one-step note; pitch 0 is middle C");
    require(notes.notes[1].pitch == channelRootPitch + 7 && std::abs(notes.notes[1].velocity - 1.0f) < 1.0e-6f
            && std::abs(notes.notes[1].probability - 0.5f) < 1.0e-6f, "the step's pitch, velocity and chance carry over");
    require(notes.notes[2].pitch == channelRootPitch - 24 && notes.notes[2].startStep == 15.0, "down to two octaves below");

    // Notes -> steps.
    rack::ChannelNotesFit fit;
    auto row = rack::stepsFromNotes(notes, pattern, 1, &fit);
    require(row == pattern.steps[1] && !fit.moved && !fit.merged && !fit.clamped, "unchanged notes give back the same steps");
    notes.add(channelRootPitch + 3, 8.4, 2.0, 0.5f);
    notes.add(channelRootPitch + 30, 9.0, 1.0);
    notes.add(channelRootPitch, 70.0, 1.0);
    row = rack::stepsFromNotes(notes, pattern, 1, &fit);
    require(row[8].on && row[8].pitch == 3 && row[8].velocity == 64 && fit.moved, "an off-grid, longer note lands on its nearest step");
    require(row[9].on && row[9].pitch == 24 && fit.clamped, "a note above the range is held at its top");
    require(row[0].pan == 10 && row[15].pan == -5, "steps keep their pan");
    notes.add(channelRootPitch - 2, 0.0, 1.0, 0.3f);
    row = rack::stepsFromNotes(notes, pattern, 1, &fit);
    require(row[0].pitch == -2 && row[0].velocity == 38 && fit.merged, "of two notes on a step the last one placed wins");
    PianoRollPattern empty; empty.loopSteps = pattern.length;
    rack_cmd::CommandEngine(c).batch({rack_cmd::SetRackStep{(c).channelRack().selectedPattern, 1, 40, true},
            rack_cmd::SetRackStepValue{(c).channelRack().selectedPattern, 1, 40, "velocity", alien::rack::defaultVelocity},
            rack_cmd::SetRackStepValue{(c).channelRack().selectedPattern, 1, 40, "pan", 0},
            rack_cmd::SetRackStepValue{(c).channelRack().selectedPattern, 1, 40, "pitch", 0},
            rack_cmd::SetRackStepValue{(c).channelRack().selectedPattern, 1, 40, "probability", 100},
            rack_cmd::SetRackStepValue{(c).channelRack().selectedPattern, 1, 40, "gate", alien::rack::fullGate},
            rack_cmd::SetRackStepValue{(c).channelRack().selectedPattern, 1, 40, "nudge", 0},
            rack_cmd::SetRackStepValue{(c).channelRack().selectedPattern, 1, 40, "ratchet", 1}}, "Hidden step").changed;
    row = rack::stepsFromNotes(empty, rig.rack().pattern(rig.rack().selectedPattern), 1);
    require(!row[0].on && !row[4].on && !row[15].on && row[40].on, "removing every note clears the pattern's steps but not hidden ones");

    // Through the same command path as the piano roll: one undo step per gesture key.
    alien::command::CommandEngine commands(c);
    const auto setNotes = [&](int patternIndex, int channel, const PianoRollPattern& sequence, const juce::String& key = {}) {
        return commands.execute(alien::command::SetRackChannelNotes{patternIndex, channel, std::make_shared<const PianoRollPattern>(sequence)}, key, true);
    };
    auto edited = rack::channelNotes(rig.rack().pattern(rig.rack().selectedPattern), 1);
    edited.add(channelRootPitch + 5, 2.0, 1.0);
    require(setNotes(rig.rack().selectedPattern, 1, edited, "gesture-1").changed && rig.rack().isNoteChannel(0, 1) && rack::channelNotes(rig.rack().pattern(0), 1).notes.size() == edited.notes.size(),
            "the command stores the channel note sequence");
    edited.add(channelRootPitch + 1, 3.0, 1.0);
    require(setNotes(rig.rack().selectedPattern, 1, edited, "gesture-1").changed && rack::channelNotes(rig.rack().pattern(0), 1).notes.size() == edited.notes.size(), "a second change in the same gesture");
    require(c.undoLabel() == "Edit channel notes" && c.undo() && !rig.rack().isNoteChannel(0, 1) && !rig.step(1, 2).on && !rig.step(1, 3).on, "one gesture is one undo step");
    const auto unchanged = setNotes(rig.rack().selectedPattern, 1, rack::channelNotes(rig.rack().pattern(rig.rack().selectedPattern), 1));
    require(unchanged.ok && !unchanged.changed && c.canRedo(), "unchanged notes are accepted without losing redo");
    require(!setNotes(rig.rack().selectedPattern, 99, edited).ok && !setNotes(99, 1, edited).ok, "invalid targets are refused");

    auto melodic = rack::channelNotes(rig.rack().pattern(0), 1);
    melodic.add(36, 0.25, 8); melodic.add(60, 0.25, 4); melodic.add(67, 0.25, 6);
    require(setNotes(0, 1, melodic, "chord").changed && rack::Pattern::sameNotes(rack::channelNotes(rig.rack().pattern(0), 1), melodic), "command preserves long overlapping chords");
    int openedMelody = -1;
    rig.grid.onOpenPianoRoll = [&](int channel) { openedMelody = channel; };
    const auto saved = rig.rack();
    rig.grid.beginStroke(1, 0, false);
    require(openedMelody == 1 && rig.rack() == saved, "clicking melodic row opens piano roll without rewriting notes");
    rig.grid.onOpenPianoRoll = {};
    require(c.undo() && !rig.rack().isNoteChannel(0, 1) && c.redo() && rig.rack().isNoteChannel(0, 1), "melodic mode and notes undo and redo together");

    // Auditions can carry a pitch; a plain channel number still auditions at the step's pitch 0.
    require(ToneEngine::rackAuditionEvent(3) == 3 && ToneEngine::rackAuditionEvent(15, -24) == (15 | (1 << 8))
            && ToneEngine::rackAuditionEvent(0, 24) == (49 << 8), "audition events pack the channel and pitch");
    rig.render(4096);
    c.previewRackChannel(0, 1.0f, 12);
    require(rig.render(4096) > 0.01f, "a pitched preview sounds");
    rig.render(48000);
    rig.engine.rackAuditions.push(0, 1.0f);
    require(rig.render(4096) > 0.01f, "a plain channel preview still sounds");

    // The rack's menu command and Ctrl+P.
    auto& g = rig.grid;
    require(!entry(entries(g.channelMenu(2)), ChannelRackGrid::cmdPianoRoll)->enabled, "without a piano roll to open, the item is disabled");
    int opened = -1;
    g.onOpenPianoRoll = [&](int channel) { opened = channel; };
    require(entry(entries(g.channelMenu(2)), ChannelRackGrid::cmdPianoRoll)->enabled, "Open in piano roll is in the channel menu");
    g.runChannelCommand(2, ChannelRackGrid::cmdPianoRoll);
    require(opened == 2 && g.selectedChannel() == 2, "it opens that channel and selects it");
    g.selectChannel(3);
    require(g.keyPressed(juce::KeyPress('p', juce::ModifierKeys::commandModifier, 0)) && opened == 3, "Ctrl+P opens the selected channel");
    std::cout << "PASS: channel piano roll\n";
}

// Several channels selected at once: Ctrl/Shift-click and Ctrl+A choose them, and the header controls and
// channel commands of any of them act on all of them as one undo step.
static void multiSelectChecks() {
    Rig rig;
    auto& g = rig.grid;
    using Grid = ChannelRackGrid;
    const juce::ModifierKeys ctrl(juce::ModifierKeys::leftButtonModifier | juce::ModifierKeys::commandModifier);
    const juce::ModifierKeys shift(juce::ModifierKeys::leftButtonModifier | juce::ModifierKeys::shiftModifier);
    auto name = [&](int row) { return g.nameRect(row).getCentre(); };
    auto selection = [&] { return g.selectedChannels(); };
    require(selection() == std::vector<int>{0} && g.selectedChannel() == 0, "one channel is selected to begin with");

    rig.click(name(2), ctrl);
    require(selection() == std::vector<int>({0, 2}) && g.selectedChannel() == 2, "Ctrl-click adds a channel and shows it in the graph editor");
    rig.click(name(2), ctrl);
    require(selection() == std::vector<int>{0} && g.selectedChannel() == 0, "Ctrl-click again takes it out");
    rig.click(name(0), ctrl);
    require(selection() == std::vector<int>{0}, "the last selected channel stays selected");
    rig.click(name(3), shift);
    require(selection() == std::vector<int>({0, 1, 2, 3}) && g.selectedChannel() == 3, "Shift-click selects a range");
    rig.click(name(1));
    require(selection() == std::vector<int>{1}, "a plain click selects only that channel");
    rig.click(g.lampRect(3).getCentre(), ctrl);
    require(selection() == std::vector<int>({1, 3}), "Ctrl-click on the lamp works too");
    rig.click(rig.cellCentre(1, 0));
    require(selection() == std::vector<int>({1, 3}) && g.selectedChannel() == 1 && rig.step(1, 0).on,
            "painting a step of a selected channel keeps the selection");
    rig.click(rig.cellCentre(1, 0));

    // Mute and solo: all selected channels take the clicked one's new state, as one undo step.
    rack_cmd::CommandEngine(rig.controller).batch({rack_cmd::SetRackChannelMute{3, true}}, "Mute 3").changed;
    rig.click(g.muteRect(1).getCentre());
    require(rig.rack().channels[1].mute && rig.rack().channels[3].mute && !rig.rack().channels[0].mute, "mute acts on every selected channel");
    require(rig.controller.undoLabel() == "Mute channels" && rig.controller.undo() && !rig.rack().channels[1].mute && rig.rack().channels[3].mute,
            "and is one undo step");
    rig.click(g.soloRect(3).getCentre());
    require(rig.rack().channels[1].solo && rig.rack().channels[3].solo && selection() == std::vector<int>({1, 3}), "solo too, keeping the selection");
    rig.controller.undo();
    rig.click(g.muteRect(0).getCentre());
    require(rig.rack().channels[0].mute && !rig.rack().channels[1].mute && selection() == std::vector<int>{0},
            "the light of an unselected channel acts on that channel only and selects it");
    rig.controller.undo();

    // Knobs move together by the same amount, each within its own range.
    g.selectChannel(1); g.toggleChannelSelection(2);
    rack_cmd::CommandEngine(rig.controller).batch({rack_cmd::SetRackChannelVolume{1, .5},
            rack_cmd::SetRackChannelVolume{2, .9}}, "Set volumes").changed;
    const auto knob = g.volumeRect(1).getCentre();
    g.mouseDown(mouse(g, knob));
    g.mouseDrag(mouse(g, knob.translated(0, -30), leftButton, 1, true));
    g.mouseUp(mouse(g, knob.translated(0, -30)));
    require(std::abs(rig.rack().channels[1].volume - 0.68f) < 1.0e-4f && rig.rack().channels[2].volume == 1.0f,
            "dragging a selected channel's knob turns every selected one by the same amount, each stopping at its limit");
    require(rig.rack().channels[0].volume == rack::defaultChannelVolume, "an unselected channel is untouched");
    require(rig.controller.undo() && rig.rack().channels[1].volume == 0.5f && rig.rack().channels[2].volume == 0.9f, "one knob drag is one undo step");
    rack_cmd::CommandEngine(rig.controller).batch({rack_cmd::SetRackChannelPan{1, .5},
            rack_cmd::SetRackChannelPan{2, -.3}}, "Pan").changed;
    g.mouseDown(mouse(g, g.panRect(2).getCentre(), leftButton, 2));
    require(rig.rack().channels[1].pan == 0.0f && rig.rack().channels[2].pan == 0.0f, "double-click resets the knob on every selected channel");

    // Channel commands.
    g.selectChannel(0); g.toggleChannelSelection(2);
    g.runChannelCommand(2, Grid::cmdFill4);
    require(rig.step(0, 4).on && rig.step(2, 4).on && !rig.step(1, 4).on, "pattern tools fill every selected channel");
    require(rig.controller.undo() && !rig.step(0, 4).on && !rig.step(2, 4).on, "in one undo step");
    g.runChannelCommand(0, Grid::outputBase);
    require(rig.rack().channels[0].output == 0 && rig.rack().channels[2].output == 0 && rig.rack().channels[1].output == rack::masterOutput,
            "routing sends every selected channel");
    rig.controller.undo();
    const auto names = std::vector<std::string>{rig.rack().info[0].name, rig.rack().info[1].name, rig.rack().info[2].name, rig.rack().info[3].name};
    g.runChannelCommand(0, Grid::cmdMoveDown);
    require(rig.rack().info[1].name == names[0] && rig.rack().info[3].name == names[2] && rig.rack().info[0].name == names[1],
            "the selected channels move down together");
    require(selection() == std::vector<int>({1, 3}) && g.selectedChannel() == 1, "and stay selected");
    require(!entry(entries(g.channelMenu(1)), Grid::cmdMoveDown)->enabled, "they cannot move past the end");
    require(rig.controller.undo() && rig.rack().info[0].name == names[0], "moving is one undo step");
    g.selectChannel(0); g.toggleChannelSelection(2);
    const auto menu = entries(g.channelMenu(2));
    require(entry(menu, Grid::cmdDelete)->text == "Delete 2 channels" && entry(menu, Grid::cmdDuplicate)->text == "Duplicate 2 channels",
            "the menu says how many channels a command acts on");
    g.runChannelCommand(2, Grid::cmdDuplicate);
    require(rig.rack().channelCount == 6 && rig.rack().info[1].name == names[0] + " copy" && rig.rack().info[4].name == names[2] + " copy",
            "duplicating puts each copy under its original");
    require(selection() == std::vector<int>({1, 4}), "and selects the copies");
    rig.controller.undo();
    g.refresh();
    g.selectChannel(0); g.toggleChannelSelection(2);
    g.runChannelCommand(0, Grid::cmdDelete);
    require(rig.rack().channelCount == 2 && rig.rack().info[0].name == names[1] && rig.rack().info[1].name == names[3],
            "deleting removes every selected channel");
    require(selection() == std::vector<int>{0}, "and selects the channel in the first one's place");
    require(rig.controller.undoLabel() == "Delete channels" && rig.controller.undo() && rig.rack().channelCount == 4, "in one undo step");
    g.refresh();

    // A channel outside the selection acts alone.
    g.selectChannel(0); g.toggleChannelSelection(1);
    g.runChannelCommand(3, Grid::cmdClearSteps);
    require(selection() == std::vector<int>({0, 1}), "a command on another channel leaves the selection alone");

    // Ctrl+A, and undo shrinking the rack.
    require(g.keyPressed(juce::KeyPress('a', juce::ModifierKeys::commandModifier, 0)) && selection() == std::vector<int>({0, 1, 2, 3}),
            "Ctrl+A selects every channel");
    rack_cmd::CommandEngine(rig.controller).batch({rack_cmd::RemoveRackChannel{3},
            rack_cmd::RemoveRackChannel{2}}, "Remove").changed;
    g.refresh();
    require(selection() == std::vector<int>({0, 1}), "channels that are gone leave the selection");
    std::cout << "PASS: several channels selected at once\n";
}

// The name column's right edge can be dragged to resize it (double-click fits the longest name). The controls after
// the name, the steps, the graph editor and the scroll bar all move with it; the width is saved, not an undo step.
static void nameColumnChecks() {
    Rig rig;
    auto& g = rig.grid;
    const int rowY = g.rowBounds(1).getCentreY();
    auto edge = [&] { return juce::Point<int>(g.nameRect(0).getRight(), rowY); };
    auto childNamed = [](juce::Component& parent, const juce::String& name) -> juce::Component* {
        for (auto* child : parent.getChildren()) if (child->getName() == name) return child;
        return nullptr;
    };
    // Everything after the name sits where the column ends, and the steps start after it.
    auto followsColumn = [&] {
        const int header = g.headerWidth();
        bool ok = header == g.nameRect(0).getRight() + ChannelRackGrid::headerAfterName;
        for (int row = 0; row < rig.rack().channelCount; ++row)
            ok = ok && g.nameRect(row).getRight() <= g.soloRect(row).getX() && g.soloRect(row).getRight() <= g.routeRect(row).getX()
                 && g.routeRect(row).getRight() <= g.lampRect(row).getX() && g.lampRect(row).getRight() < header;
        const auto* button = childNamed(rig.graph, "Graph shows Chance");
        return ok && g.cellBounds(0, 0).getX() == header && g.stepAtX(header - 1) == -1 && g.stepAtX(header) == 0
            && rig.graph.plot().getX() == header && button != nullptr && button->getRight() <= header
            && horizontalBarOf(rig.view)->getX() == g.getX() + header;
    };

    require(g.nameWidth() == rack::defaultNameColumn && g.headerWidth() == ChannelRackGrid::defaultHeaderWidth && followsColumn(),
            "the name column starts at its default width");
    require(g.onNameEdge(edge()) && g.onNameEdge({edge().x - ChannelRackGrid::nameEdgeGrab, rowY}) && g.onNameEdge({edge().x, 5}),
            "the column's edge can be grabbed on any row and on the ruler");
    require(!g.onNameEdge({edge().x + ChannelRackGrid::nameEdgeGrab + 1, rowY}) && !g.onNameEdge({edge().x, g.rowBounds(rig.rack().channelCount).getY() + 8}),
            "but not beside it or below the last channel");
    g.mouseMove(mouse(g, edge()));
    require(g.getTooltip().contains("resize the name column"), "hovering the edge says what it does");

    // Dragging the edge.
    const int stepsOn = rig.totalOn();
    rig.stroke(edge(), {{edge().x + 30, rowY}, {edge().x + 60, rowY + 9}});
    require(g.nameWidth() == rack::defaultNameColumn + 60 && rig.rack().nameColumnWidth == rack::defaultNameColumn + 60,
            "dragging the edge right widens the column");
    require(followsColumn(), "solo, output, the lamp, the steps, the graph editor and the scroll bar move with it");
    require(!rig.controller.canUndo() && rig.totalOn() == stepsOn && g.selectedChannel() == 0, "resizing is not an edit, paints nothing and selects nothing");
    rig.stroke(edge(), {{edge().x - 1000, rowY}});
    require(g.nameWidth() == rack::minNameColumn && followsColumn(), "it stops at the narrowest width");
    rig.stroke(edge(), {{edge().x + 1000, rowY}});
    require(g.nameWidth() == rack::maxNameColumn && followsColumn(), "and at the widest");
    rig.stroke({edge().x, 5}, {{edge().x - 100, 5}});
    require(g.nameWidth() == rack::maxNameColumn - 100, "the edge can be dragged from the ruler too");
    bool menuShown = false;
    g.menuLauncher = [&](juce::PopupMenu, juce::Rectangle<int>, std::function<void(int)>) { menuShown = true; };
    rig.click(edge(), rightButton);
    require(g.nameWidth() == rack::maxNameColumn - 100 && menuShown, "a right-click on the edge does not resize: it opens the channel menu");

    // Double-click: as wide as the longest name needs.
    const std::string longName = "A very long channel name indeed";
    rack_cmd::CommandEngine(rig.controller).batch({rack_cmd::RenameRackChannel{2, longName}}, "Rename").changed;
    rig.view.refresh();
    rig.click(edge(), leftButton, 2);
    const float needed = juce::GlyphArrangement::getStringWidth(ui::font(13.0f, true), juce::String(longName));
    require(g.nameWidth() == g.fittedNameWidth() && g.nameWidth() - 28 >= needed && g.nameWidth() - 28 < needed + 8 && followsColumn(),
            "double-clicking the edge fits the longest name");
    rack_cmd::CommandEngine(rig.controller).batch({rack_cmd::RenameRackChannel{2, "Hat"}}, "Rename").changed;
    rig.view.refresh();
    rig.click(edge(), leftButton, 2);
    require(g.nameWidth() < rack::defaultNameColumn && g.nameWidth() >= rack::minNameColumn, "and shrinks it when the names are short");

    // A project that opens with another width lays the view out again.
    rig.controller.setRackNameColumnWidth(250);
    rig.view.refresh();
    require(g.nameWidth() == 250 && followsColumn(), "a width set in the project (opening a file) is laid out on refresh");
    rig.controller.newProject();
    rig.view.refresh();
    require(g.nameWidth() == rack::defaultNameColumn && followsColumn(), "a new project starts at the default width");
    std::cout << "PASS: resizable name column\n";
}

// T1-09: a channel's Sound menu lists the scanned VST3 instruments; choosing one is the owner's job, and a plugin
// channel offers its instrument editor.
static void pluginInstrumentMenu() {
    Rig rig;
    auto& grid = rig.grid;
    int chosen = -1, chosenRow = -1, opened = -1;
    grid.pluginInstruments = [] { return juce::StringArray{"Pad", "Bass"}; };
    grid.onChoosePlugin = [&](int row, int index) { chosenRow = row; chosen = index; };
    grid.onOpenPluginEditor = [&](int row) { opened = row; };
    auto menu = entries(grid.channelMenu(1));
    require(entry(menu, ChannelRackGrid::pluginBase)->text == "Pad" && entry(menu, ChannelRackGrid::pluginBase + 1)->text == "Bass"
            && entry(menu, ChannelRackGrid::cmdPluginEditor) == nullptr, "the Sound menu lists every VST3 instrument");
    grid.runChannelCommand(1, ChannelRackGrid::pluginBase + 1);
    require(chosenRow == 1 && chosen == 1, "choosing one asks the owner to load it on that channel");
    juce::PluginDescription d; d.name = "Bass"; d.pluginFormatName = "VST3"; d.fileOrIdentifier = "bass"; d.isInstrument = true;
    require(alien::command::CommandEngine(rig.controller).execute(alien::command::SetRackChannelPlugin{1, d.createXml()->toString(), d.name}).changed,
        "the owner gives the channel the instrument through a command");
    menu = entries(grid.channelMenu(1));
    require(entry(menu, ChannelRackGrid::pluginBase + 1)->ticked && !entry(menu, ChannelRackGrid::cmdSilent)->ticked
            && entry(menu, ChannelRackGrid::cmdPluginEditor) != nullptr, "its instrument is ticked, and its editor is offered");
    grid.runChannelCommand(1, ChannelRackGrid::cmdPluginEditor);
    require(opened == 1, "Open instrument editor asks the owner to open it");
    int macros = -1;
    grid.onOpenChannelMacros = [&](int row) { macros = row; };
    require(entry(entries(grid.channelMenu(1)), ChannelRackGrid::cmdChannelMacros) != nullptr
            && entry(entries(grid.channelMenu(0)), ChannelRackGrid::cmdChannelMacros) == nullptr, "a plugin channel offers its macros");
    grid.runChannelCommand(1, ChannelRackGrid::cmdChannelMacros);
    require(macros == 1, "Macros... asks the owner to show them");
    {   // REQ-29: the eight knobs of a plugin channel.
        alien::ChannelMacroPanel panel;
        alien::PluginRackState state;
        state.macros[2].name = "Bright"; state.macros[2].value = 0.5f;
        bool there = true;
        panel.state = [&]() -> std::optional<alien::PluginRackState> { if (!there) return std::nullopt; return state; };
        int turned = -1, menuFor = -1; double to = -1; bool gone = false;
        panel.onValue = [&](int m, double v, const juce::String&) { turned = m; to = v; };
        panel.onMenu = [&](int m, juce::Component&) { menuFor = m; };
        panel.onGone = [&] { gone = true; };
        panel.refresh();
        require(panel.nameButton(2).getButtonText() == "Bright" && std::abs(panel.knob(2).getValue() - 50.0) < 0.01, "the knobs show the channel's macros");
        panel.knob(3).setValue(25.0, juce::sendNotificationSync);
        require(turned == 3 && std::abs(to - 0.25) < 1e-6, "turning a knob reports it");
        panel.nameButton(4).onClick();
        require(menuFor == 4, "a name opens that macro's menu");
        there = false;
        panel.refresh();
        require(gone, "and the panel closes when the channel loses its plugin");
    }
    grid.pluginInstruments = [] { return juce::StringArray{}; };
    require(!entry(entries(grid.channelMenu(0)), ChannelRackGrid::pluginBase - 1)->enabled, "with none scanned, the menu says how to find them");
    std::puts("PASS: VST3 instruments in the channel menu");
}

// ---- slicing a sample channel into channels (T2-01) --------------------------------
static void sliceMenuChecks() {
    Rig rig;
    auto& grid = rig.grid;
    auto& c = rig.controller;
    juce::String said;
    c.onImportStatus = [&](const juce::String& text, const juce::String&) { said = text; };
    const auto wait = [&] {
        for (int i = 0; i < 600 && c.isBusy(); ++i) juce::MessageManager::getInstance()->runDispatchLoopUntil(10);
        require(!c.isBusy(), "the attack search finishes");
    };
    const auto clipOf = [](std::initializer_list<int> hits) {
        auto clip = std::make_shared<SessionAudioClip>();
        clip->sampleRate = 8000; clip->channels = 1; clip->frames = 8000; clip->left.resize(8000);
        for (const int f : hits) clip->left[static_cast<std::size_t>(f)] = .8f;
        clip->buildWaveform();
        return clip;
    };
    const auto none = [](const std::vector<std::int64_t>&) {};
    const auto temp = juce::File::getSpecialLocation(juce::File::tempDirectory);
    const auto hits = clipOf({400, 2000, 4000, 6400});
    require(command::loadDecodedRackSample(c, temp.getChildFile("rack attack hits.wav"), 1, hits).changed, "a decoded sample on channel 2");
    const int count = rig.rack().channelCount;
    const auto is = [&](int channel, std::int64_t start, std::int64_t end) {
        const auto& info = rig.rack().info[static_cast<std::size_t>(channel)];
        return info.sliceStart == start && info.sliceEnd == end;
    };

    auto menu = entries(grid.channelMenu(1));
    require(entry(menu, ChannelRackGrid::cmdSliceAttacks)->enabled && entry(menu, ChannelRackGrid::cmdSlice4)->enabled
            && entry(menu, ChannelRackGrid::cmdSliceAttacks)->text.startsWith("At attacks"), "a sample channel offers slicing at attacks and in equal parts");
    menu = entries(grid.channelMenu(0));
    require(!entry(menu, ChannelRackGrid::cmdSliceAttacks)->enabled && !entry(menu, ChannelRackGrid::cmdSlice4)->enabled, "a built-in sound has nothing to slice");
    require(!c.findRackAttacks(0, none) && !c.findRackAttacks(99, none) && !c.findRackAttacks(1, nullptr) && !c.isBusy(), "only a sample channel is searched");

    // Equal slices from the menu: one Undo step, the first new channel selected.
    grid.runChannelCommand(1, ChannelRackGrid::cmdSlice4);
    require(rig.rack().channelCount == count + 4 && is(2, 0, 2000) && is(5, 6000, 8000) && grid.selectedChannel() == 2 && c.undoLabel() == "Slice channel",
            "menu: four equal slices");
    require(c.undo() && rig.rack().channelCount == count, "and they undo together");

    // At attacks: the search runs on a worker and changes nothing until it is back.
    const auto before = c.document();
    grid.runChannelCommand(1, ChannelRackGrid::cmdSliceAttacks);
    require(c.isBusy() && sameContent(before, c.document()), "the attack search starts without changing the project");
    require(!c.findRackAttacks(1, none), "a second search waits for the first");
    wait();
    require(rig.rack().channelCount == count + 4 && is(2, 0, 2000) && is(3, 2000, 4000) && is(4, 4000, 6400) && is(5, 6400, 8000),
            "menu: a channel per attack, the first keeping the lead-in and the last the tail");
    require(is(1, 0, 0) && rig.rack().info[2].name == rig.rack().info[1].name + " 1" && grid.selectedChannel() == 2 && c.undoLabel() == "Slice channel"
            && said.contains("Found 4 slices"), "the sliced channel stays, the first slice is selected and the status says what was found");
    require(c.rackChannelAudio(4) != nullptr && c.rackChannelAudio(4)->frames == 2400 && c.rackChannelAudio(4)->sliceSource.get() == hits.get()
            && rig.engine.rackSamples[4].load() == c.rackChannelAudio(4), "the slices share the decoded audio and reach the engine");
    require(c.undo() && sameContent(before, c.document()), "one Undo takes every attack slice away");
    require(c.redo() && rig.rack().channelCount == count + 4, "Redo brings them back");

    // A slice is searched inside its own frames, and its edges are still the file's frames.
    require(c.undo() && command::CommandEngine(c).execute(command::SliceRackChannel{1, {0, 2000, 8000}}).changed && is(3, 2000, 8000), "a slice from frame 2000 on");
    grid.runChannelCommand(3, ChannelRackGrid::cmdSliceAttacks); wait();
    require(rig.rack().channelCount == count + 5 && is(4, 2000, 4000) && is(5, 4000, 6400) && is(6, 6400, 8000), "attacks inside a slice map to the file's frames");
    require(c.undo() && c.undo() && rig.rack().channelCount == count, "back to the unsliced rack");

    // No useful attacks: nothing changes and no Undo step is made.
    require(command::loadDecodedRackSample(c, temp.getChildFile("rack attack silence.wav"), 2, clipOf({})).changed, "a silent sample on channel 3");
    const auto quiet = c.document(); const auto label = c.undoLabel();
    grid.runChannelCommand(2, ChannelRackGrid::cmdSliceAttacks); wait();
    require(sameContent(quiet, c.document()) && c.undoLabel() == label && said.contains("No useful attack"), "silence leaves the rack and history alone and says so");

    // Refused while recording or busy; a result for a changed project is dropped.
    rig.engine.recording.phase.store(RecordControls::countIn);
    require(!c.findRackAttacks(1, none), "count-in refuses the search");
    rig.engine.recording.phase.store(RecordControls::idle);
    c.setExternalBusy(true);
    require(!c.findRackAttacks(1, none), "a busy project refuses the search");
    c.setExternalBusy(false);
    bool handed = false;
    require(c.findRackAttacks(1, [&](const std::vector<std::int64_t>&) { handed = true; }), "a search to go stale");
    rig.engine.recording.phase.store(RecordControls::countIn); wait();
    rig.engine.recording.phase.store(RecordControls::idle);
    require(!handed && said.contains("discarded") && sameContent(quiet, c.document()), "recording starting meanwhile drops the result");
    require(c.findRackAttacks(1, [&](const std::vector<std::int64_t>&) { handed = true; }), "a search for the old project");
    c.newProject(); wait();
    juce::MessageManager::getInstance()->runDispatchLoopUntil(100);
    require(!handed, "a new project is never handed the old project's slices");

    // The rack's room limits the slices: with two channels free, the strongest boundary makes two.
    require(command::loadDecodedRackSample(c, temp.getChildFile("rack attack hits.wav"), 1, hits).changed, "the sample again");
    while (rig.rack().channelCount < maxChannels - 2) grid.addChannelWithSound("kick");
    grid.runChannelCommand(1, ChannelRackGrid::cmdSliceAttacks); wait();
    require(rig.rack().channelCount == maxChannels && is(2, 0, 2000) && is(3, 2000, 8000), "two free channels take two slices");
    require(!entry(entries(grid.channelMenu(1)), ChannelRackGrid::cmdSliceAttacks)->enabled && !c.findRackAttacks(1, none), "a full rack offers no slicing");
    // Quick slice at attacks (T2-01): a Session clip or Song source becomes a sampler, then a channel per attack.
    {
        Rig fresh;
        auto& k = fresh.controller;
        const auto settle = [&] {
            for (int i = 0; i < 600 && k.isBusy(); ++i) juce::MessageManager::getInstance()->runDispatchLoopUntil(10);
            require(!k.isBusy(), "the attack search finishes");
        };
        const auto path = temp.getChildFile("quick attack hits.wav");
        require(command::loadDecodedRackSample(k, path, 1, hits).changed, "a decoded sample to share");
        SessionClip source;
        source.audio = hits; source.audioFilePath = path.getFullPathName();
        const auto first = k.document().channelRack.channelCount;
        const auto result = command::quickSliceAtAttacks(k, source);
        require(result.ok && result.changed, "quick sample runs");
        require(k.document().channelRack.channelCount == first + 1 && k.undoLabel() == "Quick sample", "the sampler is added at once");
        require(k.isBusy(), "the attack search starts");
        settle();
        require(k.document().channelRack.channelCount == first + 1 + 4 && k.undoLabel() == "Quick slice at attacks",
                "a channel per attack follows, as a second Undo step");
        require(k.undo() && k.document().channelRack.channelCount == first + 1 && k.undo() && k.document().channelRack.channelCount == first,
                "two Undo steps remove them");
        SessionClip streamed; streamed.audioFilePath = "C:/tones/none.wav";
        require(!command::quickSliceAtAttacks(k, streamed).ok && k.document().channelRack.channelCount == first, "audio that is not decoded is refused");
    }
    std::puts("PASS: slicing a sample channel at attacks and in equal parts");
}

// ---- several files on one channel's keys (T2-01) ------------------------------------
static void multisampleMenuChecks() {
    Rig rig;
    auto& grid = rig.grid;
    auto& c = rig.controller;
    juce::String said;
    c.onImportStatus = [&](const juce::String& text, const juce::String&) { said = text; };
    const auto folder = juce::File::getSpecialLocation(juce::File::tempDirectory).getNonexistentChildFile("alien multisample menu", "");
    require(folder.createDirectory().wasOk(), "test setup: a folder");
    std::vector<juce::File> files;
    for (const char* name : {"Bell_A4.wav", "Bell_A2.wav", "Bell_A3.wav"}) {
        auto clip = std::make_shared<SessionAudioClip>();
        clip->sampleRate = 8000; clip->channels = 1; clip->frames = 400; clip->left.assign(400, .3f);
        clip->buildWaveform();
        std::atomic<bool> cancel{false}; juce::String error;
        files.push_back(folder.getChildFile(name));
        require(alien::writeClipWav(files.back(), *clip, cancel, error), "test setup: a sample file can be written");
    }
    const auto menu = entries(grid.channelMenu(0));
    require(entry(menu, ChannelRackGrid::cmdLoadMultisample) != nullptr && entry(menu, ChannelRackGrid::cmdLoadMultisample)->enabled,
            "the Sound menu offers a multisample from files");
    std::function<void(std::vector<juce::File>)> answer;
    grid.multisampleChooser = [&](std::function<void(std::vector<juce::File>)> picked) { answer = std::move(picked); };
    grid.runChannelCommand(0, ChannelRackGrid::cmdLoadMultisample);
    require(answer != nullptr, "it asks for files");
    answer(files);
    for (int i = 0; i < 600 && c.isBusy(); ++i) juce::MessageManager::getInstance()->runDispatchLoopUntil(10);
    const auto& info = rig.rack().info[0];
    require(!c.isBusy() && info.name == "Bell" && info.hasZones() && info.zones->size() == 3 && info.sample == files[1].getFullPathName().toStdString()
            && (*info.zones)[1].root == 57 && (*info.zones)[2].file == files[0].getFullPathName().toStdString() && c.undoLabel() == "Load multisample",
            "menu: the files go on the channel's keys by their notes, as one Undo step");
    require(said.contains("3 files on keys") && said.contains("note its name"), "and the status says how they were laid out");
    require(c.rackChannelAudio(0) != nullptr && c.rackChannelAudio(0)->keyZones->size() == 3, "the channel plays the three files");
    answer = nullptr;
    grid.runChannelCommand(0, ChannelRackGrid::cmdLoadMultisample);
    answer({files[0]});
    require(!c.isBusy() && said.contains("2 to 16") && rig.rack().info[0].zones->size() == 3, "one file is refused with the reason, and nothing changes");
    grid.multisampleChooser = nullptr;
    folder.deleteRecursively();
    std::puts("PASS: several sample files on one channel's keys");
}

// ---- slices of a sample on one channel's keys (T2-01) -------------------------------
static void keysMenuChecks() {
    Rig rig;
    auto& grid = rig.grid;
    auto& c = rig.controller;
    juce::String said;
    c.onImportStatus = [&](const juce::String& text, const juce::String&) { said = text; };
    const auto wait = [&] {
        for (int i = 0; i < 600 && c.isBusy(); ++i) juce::MessageManager::getInstance()->runDispatchLoopUntil(10);
        require(!c.isBusy(), "the attack search finishes");
    };
    auto hits = std::make_shared<SessionAudioClip>();
    hits->sampleRate = 8000; hits->channels = 1; hits->frames = 8000; hits->left.resize(8000);
    for (const int f : {400, 2000, 4000, 6400}) hits->left[static_cast<std::size_t>(f)] = .8f;
    hits->buildWaveform();
    require(command::loadDecodedRackSample(c, juce::File::getSpecialLocation(juce::File::tempDirectory).getChildFile("rack key hits.wav"), 1, hits).changed,
            "a decoded sample on channel 2");
    const int count = rig.rack().channelCount;
    const auto zones = [&] { return rig.rack().info[1].zones; };

    auto menu = entries(grid.channelMenu(1));
    require(entry(menu, ChannelRackGrid::cmdKeys4)->enabled && entry(menu, ChannelRackGrid::cmdKeysAttacks)->enabled && !entry(menu, ChannelRackGrid::cmdKeysClear)->enabled
            && entry(menu, ChannelRackGrid::cmdKeysClear)->ticked, "a sample channel offers slices on keys, and plays whole until then");
    menu = entries(grid.channelMenu(0));
    require(!entry(menu, ChannelRackGrid::cmdKeys4)->enabled && !entry(menu, ChannelRackGrid::cmdKeysAttacks)->enabled, "a built-in sound has no slices to put on keys");

    grid.runChannelCommand(1, ChannelRackGrid::cmdKeys8);
    require(rig.rack().channelCount == count && zones() != nullptr && zones()->size() == 8 && (*zones())[7] == KeyZone{7000, 8000, 67, 67, 67}
            && c.undoLabel() == "Slices on keys", "menu: eight equal slices on keys from C5, on the same channel");
    menu = entries(grid.channelMenu(1));
    require(entry(menu, ChannelRackGrid::cmdKeysClear)->enabled && !entry(menu, ChannelRackGrid::cmdKeysClear)->ticked && entry(menu, ChannelRackGrid::cmdSlice4)->enabled,
            "the whole sample can be chosen again, and the channel can still be sliced to channels");
    grid.runChannelCommand(1, ChannelRackGrid::cmdKeysClear);
    require(!rig.rack().info[1].hasZones() && c.undo() && zones()->size() == 8 && c.undo() && !rig.rack().info[1].hasZones(), "menu: the whole sample again; each is one Undo step");

    // At attacks: found on a worker, then put on keys. A full rack still has room, as no channel is added.
    while (rig.rack().channelCount < maxChannels) grid.addChannelWithSound("kick");
    const auto before = c.document();
    grid.runChannelCommand(1, ChannelRackGrid::cmdKeysAttacks);
    require(c.isBusy() && sameContent(before, c.document()), "the attack search starts without changing the project");
    wait();
    require(zones() != nullptr && zones()->size() == 4 && (*zones())[0] == KeyZone{0, 2000, 60, 60, 60} && (*zones())[2] == KeyZone{4000, 6400, 62, 62, 62}
            && (*zones())[3].end == 8000 && rig.rack().channelCount == maxChannels && said.contains("Found 4 slices") && c.undoLabel() == "Slices on keys",
            "menu: a key per attack, even in a full rack");
    const auto* map = c.rackChannelAudio(1);
    require(map != nullptr && map->keyZones != nullptr && (*map->keyZones)[1].clip->frames == 2000 && (*map->keyZones)[1].clip->sliceSource.get() == hits.get()
            && rig.engine.rackSamples[1].load() == map, "the engine plays the key map, sharing the decoded audio");
    require(c.undo() && sameContent(before, c.document()), "one Undo takes the keys away");

    // The sample is still searched when the channel already has slices on keys.
    grid.runChannelCommand(1, ChannelRackGrid::cmdKeys4);
    grid.runChannelCommand(1, ChannelRackGrid::cmdKeysAttacks); wait();
    require(zones()->size() == 4 && (*zones())[1].start == 2000, "attacks replace equal slices on the keys");
    std::puts("PASS: slices of a sample on one channel's keys");
}

static void starterPackMenu() {
    Rig rig;
    auto& grid = rig.grid;
    grid.starterFolder = juce::File(juce::String(ALIEN_STARTER_PACK_DIR));
    const auto samples = alien::starterPack::drumSamples(grid.starterFolder);
    require(!samples.empty(), "the source Starter Pack has drums");
    auto menu = entries(grid.channelMenu(1));
    int kick = -1;
    for (std::size_t i = 0; i < samples.size(); ++i) {
        const auto* item = entry(menu, ChannelRackGrid::starterBase + static_cast<int>(i));
        require(item != nullptr && item->enabled && !item->ticked && item->text == samples[i].file.getFileNameWithoutExtension(),
                "Sound > Starter Pack lists every drum sample by name");
        if (samples[i].category == "Kicks" && kick < 0) kick = static_cast<int>(i);
    }
    require(kick >= 0, "the pack has a kick");
    grid.runChannelCommand(1, ChannelRackGrid::starterBase + kick);
    const auto path = samples[static_cast<std::size_t>(kick)].file.getFullPathName().toStdString();
    for (int i = 0; i < 500 && rig.rack().info[1].sample != path; ++i) juce::MessageManager::getInstance()->runDispatchLoopUntil(10);
    require(rig.rack().info[1].sample == path && rig.rack().info[1].name == samples[static_cast<std::size_t>(kick)].file.getFileNameWithoutExtension().toStdString(),
            "choosing one loads it on that channel and names the channel after it");
    require(entry(entries(grid.channelMenu(1)), ChannelRackGrid::starterBase + kick)->ticked, "the loaded sample is ticked");
    require(rig.controller.undo() && rig.rack().info[1].sample != path, "loading it is one undoable edit");
    grid.runChannelCommand(1, ChannelRackGrid::starterBase + 100000);
    grid.starterFolder = grid.starterFolder.getChildFile("missing");
    menu = entries(grid.channelMenu(1));
    require(entry(menu, ChannelRackGrid::starterBase) == nullptr && !entry(menu, ChannelRackGrid::starterBase - 1)->enabled,
            "without the pack, the menu says it is missing");
    std::puts("PASS: Starter Pack drums in the channel menu");
}

static void synthChannelChecks() {
    Rig rig;
    auto& view = rig.view; auto& grid = rig.grid;
    const auto items = entries(view.addChannelMenu());
    for (int preset = 0; preset < alien::presetCount; ++preset)
        require(entry(items, ChannelRackView::addSynthBase + preset) && entry(items, ChannelRackView::addSynthBase + preset)->text == alien::presetNames[static_cast<std::size_t>(preset)], "all built-in synth sounds are discoverable");
    int opened = -1; grid.onOpenPianoRoll = [&](int channel) { opened = channel; };
    view.addChannelCommand(ChannelRackView::addSynthBase + 9);
    require(rig.rack().channelCount == 5 && rig.rack().channels[4].instrumentPreset == 9 && rig.rack().info[4].sample.empty()
            && rig.rack().isNoteChannel(0, 4) && grid.selectedChannel() == 4 && opened == 4, "adding a synth selects it and opens its empty piano roll");
    require(rig.controller.undo() && rig.rack().channelCount == 4 && rig.controller.redo() && rig.rack().channels[4].instrumentPreset == 9, "adding an instrument is a single undoable edit");
    view.refresh();
    const auto menu = entries(grid.channelMenu(4));
    require(entry(menu, ChannelRackGrid::synthBase + 9)->ticked && !entry(menu, ChannelRackGrid::cmdSilent)->ticked, "synth preset is checked and does not appear silent");
    grid.runChannelCommand(4, ChannelRackGrid::synthBase + 5);
    require(rig.rack().channels[4].instrumentPreset == 5 && rig.rack().isNoteChannel(0, 4), "changing presets keeps the note sequence");
    grid.runChannelCommand(4, ChannelRackGrid::builtinBase);
    require(!rig.rack().channels[4].isSynth() && rig.rack().info[4].sample == "builtin:kick", "choosing a drum switches the instrument source back to samples");
    // Drum settings (INST-06 part 3): offered on drum-synth channels only, each choice one Undo step.
    {
        const auto sampleMenu = entries(grid.channelMenu(4));   // keep the list alive while the pointer is read
        const auto* tune = entry(sampleMenu, ChannelRackGrid::drumTune + 10);
        require(tune != nullptr && !tune->enabled, "a sample channel has no drum settings");
        grid.runChannelCommand(4, ChannelRackGrid::synthBase + 22);   // Drum Kick
        const auto drum = [&] { return rig.rack().channels[4].drum; };
        auto shown = entries(grid.channelMenu(4));
        require(entry(shown, ChannelRackGrid::drumTune + 5)->enabled && entry(shown, ChannelRackGrid::drumTune + 5)->ticked
                && entry(shown, ChannelRackGrid::drumDecay + 3)->ticked && !entry(shown, ChannelRackGrid::cmdResetDrum)->enabled,
                "a drum-synth channel offers its settings, at the preset's own");
        grid.runChannelCommand(4, ChannelRackGrid::drumTune + 10);   // +12 semitones
        grid.runChannelCommand(4, ChannelRackGrid::drumDecay + 0);   // a quarter
        grid.runChannelCommand(4, ChannelRackGrid::drumNoise + 0);   // no noise
        grid.runChannelCommand(4, ChannelRackGrid::drumTone + 6);    // +2 octaves
        grid.runChannelCommand(4, ChannelRackGrid::drumPunch + 4);   // twice the punch
        require(drum().tune == 12.0f && drum().decay == 0.25f && drum().noise == 0.0f && drum().tone == 2.0f && drum().punch == 2.0f
                && rig.controller.undoLabel() == "Change drum settings", "each list sets its setting");
        shown = entries(grid.channelMenu(4));
        require(entry(shown, ChannelRackGrid::drumTune + 10)->ticked && !entry(shown, ChannelRackGrid::drumTune + 5)->ticked
                && entry(shown, ChannelRackGrid::cmdResetDrum)->enabled, "the menu ticks the chosen values");
        require(rig.controller.undo() && drum().punch == 1.0f && drum().tone == 2.0f, "each choice is undone on its own");
        grid.runChannelCommand(4, ChannelRackGrid::cmdResetDrum);
        require(drum().isDefault() && rig.controller.undoLabel() == "Reset drum settings", "Reset to the preset");
        require(rig.controller.undo() && drum().tune == 12.0f, "and Undo brings them back");
        grid.runChannelCommand(4, ChannelRackGrid::synthBase + 9);   // Organ
        require(!entry(entries(grid.channelMenu(4)), ChannelRackGrid::drumTune + 10)->enabled && drum().tune == 12.0f,
                "a synth that is not a drum offers none, and keeps them for when it is a drum again");
        grid.runChannelCommand(4, ChannelRackGrid::drumTune + 0);
        require(drum().tune == 12.0f, "a drum setting chosen on a channel that is not a drum changes nothing");
    }
    // String settings (INST-05 part 6): offered on string channels only; ring for plucked strings, the bow for bowed.
    {
        const auto strings = [&] { return rig.rack().channels[4].strings; };
        const auto organMenu = entries(grid.channelMenu(4));   // Organ: not a string
        require(!entry(organMenu, ChannelRackGrid::stringPosition + 3)->enabled, "a synth that is not a string has no string settings");
        grid.runChannelCommand(4, ChannelRackGrid::stringPosition + 0);
        require(strings().isDefault(), "a string setting chosen on a channel that is not a string changes nothing");
        grid.runChannelCommand(4, ChannelRackGrid::synthBase + 32);   // Nylon Guitar: plucked
        auto shown = entries(grid.channelMenu(4));
        require(entry(shown, ChannelRackGrid::stringPosition + 3)->enabled && entry(shown, ChannelRackGrid::stringPosition + 3)->ticked
                && entry(shown, ChannelRackGrid::stringRing + 3)->enabled && entry(shown, ChannelRackGrid::stringStiffness + 0)->ticked
                && !entry(shown, ChannelRackGrid::stringPressure + 3)->enabled && !entry(shown, ChannelRackGrid::cmdResetStrings)->enabled,
                "a plucked string offers its settings at the preset's own, without the bow");
        grid.runChannelCommand(4, ChannelRackGrid::stringPosition + 1);     // half
        grid.runChannelCommand(4, ChannelRackGrid::stringBrightness + 6);   // +0.5
        grid.runChannelCommand(4, ChannelRackGrid::stringRing + 6);         // four times
        grid.runChannelCommand(4, ChannelRackGrid::stringStiffness + 3);    // +0.001
        require(strings().position == 0.5f && strings().brightness == 0.5f && strings().ring == 4.0f && strings().stiffness == 0.001f
                && rig.controller.undoLabel() == "Change string settings", "each list sets its setting");
        shown = entries(grid.channelMenu(4));
        require(entry(shown, ChannelRackGrid::stringPosition + 1)->ticked && !entry(shown, ChannelRackGrid::stringPosition + 3)->ticked
                && entry(shown, ChannelRackGrid::cmdResetStrings)->enabled, "the menu ticks the chosen values");
        require(rig.controller.undo() && strings().stiffness == 0.0f && strings().ring == 4.0f, "each choice is undone on its own");
        grid.runChannelCommand(4, ChannelRackGrid::stringPressure + 6);
        require(strings().pressure == 0.0f, "a plucked string's bow cannot be set");
        grid.runChannelCommand(4, ChannelRackGrid::synthBase + 35);   // Bowed Cello
        shown = entries(grid.channelMenu(4));
        require(entry(shown, ChannelRackGrid::stringPressure + 3)->enabled && entry(shown, ChannelRackGrid::stringSpeed + 3)->enabled
                && !entry(shown, ChannelRackGrid::stringRing + 3)->enabled && strings().position == 0.5f,
                "a bowed string offers the bow instead of ring, and keeps the other settings");
        grid.runChannelCommand(4, ChannelRackGrid::stringPressure + 5);   // +0.3
        grid.runChannelCommand(4, ChannelRackGrid::stringSpeed + 0);      // -0.5
        require(strings().pressure == 0.3f && strings().speed == -0.5f, "the bow's pressure and speed are set");
        grid.runChannelCommand(4, ChannelRackGrid::cmdResetStrings);
        require(strings().isDefault() && rig.controller.undoLabel() == "Reset string settings", "Reset to the preset");
        require(rig.controller.undo() && strings().speed == -0.5f, "and Undo brings them back");
    }
    grid.onOpenPianoRoll = {};
}

static void deferredTrackIdentityRename() {
    auto rig = std::make_unique<Rig>();
    std::function<void(const juce::String&)> finish;
    rig->grid.nameRequester = [&](const auto&, const auto&, auto done) { finish = std::move(done); };
    const auto id = rig->controller.document().trackId(TrackRole::rack, 0);
    rig->grid.runChannelCommand(0, ChannelRackGrid::cmdRename);
    require(static_cast<bool>(finish), "rename callback captured");
    require(rack_cmd::CommandEngine(rig->controller).batch({rack_cmd::MoveRackChannel{0, (0) + (1)}}, "Move").changed, "move channel while rename waits");
    finish("Moved identity");
    require(rig->controller.document().trackId(TrackRole::rack, 1) == id && rig->rack().info[1].name == "Moved identity"
        && rig->rack().info[0].name != "Moved identity", "deferred rename follows identity across row reorder");
    rig->grid.runChannelCommand(1, ChannelRackGrid::cmdRename);
    require(rack_cmd::CommandEngine(rig->controller).batch({rack_cmd::RemoveRackChannel{1}}, "Delete").changed, "delete rename target");
    finish("Deleted target");
    require(rig->rack().info[1].name != "Deleted target", "deferred rename cannot edit replacement row");
    rig->grid.runChannelCommand(0, ChannelRackGrid::cmdRename);
    rig->controller.newProject(); finish("Other project");
    require(rig->rack().info[0].name != "Other project", "project-scoped ids cannot alias a new document");
    std::cout << "PASS: deferred rack rename resolves persistent identity and document scope\n";
}

// Pattern menu > Import groove from Starter Pack: a new pattern on the matching channels, one undo step.
// A drum groove from Explorer imports as one from the sample browser does; several files import nothing.
static void explorerGrooveDrop() {
    Rig rig;
    rig.view.starterFolder = juce::File(juce::String(ALIEN_STARTER_PACK_DIR));
    std::vector<alien::starterPack::MidiClip> grooves;
    for (const auto& clip : alien::starterPack::midiClips(rig.view.starterFolder)) if (clip.isDrumGroove()) grooves.push_back(clip);
    require(!grooves.empty(), "the Starter Pack has a drum groove");
    const juce::StringArray one{grooves[0].file.getFullPathName()};
    const juce::StringArray both{grooves[0].file.getFullPathName(), grooves[0].file.getFullPathName()};
    require(rig.view.isInterestedInFileDrag(one) && !rig.view.isInterestedInFileDrag({"C:\\kick.wav"}), "the rack takes MIDI files, not audio");
    rig.view.fileDragEnter(both, 10, 10);
    require(!rig.view.isGrooveDropTarget(), "several files mark nothing");
    const int before = rig.rack().patternCount;
    rig.view.filesDropped(both, 10, 10);
    require(rig.rack().patternCount == before && rig.view.hintText() == alien::filedrop::oneFileMessage, "several files import nothing and say why");
    rig.view.fileDragEnter(one, 10, 10);
    require(rig.view.isGrooveDropTarget(), "one file marks the rack");
    rig.view.fileDragExit(one);
    require(!rig.view.isGrooveDropTarget(), "leaving clears the mark");
    rig.view.fileDragEnter(one, 10, 10);
    rig.view.filesDropped(one, 10, 10);
    require(!rig.view.isGrooveDropTarget() && rig.rack().patternCount > before, "a drop imports the groove as a new pattern");
    std::puts("PASS: a drum groove from Explorer imports into the rack");
}

static void starterGrooveImport() {
    Rig rig;
    rig.view.starterFolder = juce::File(juce::String(ALIEN_STARTER_PACK_DIR));
    std::vector<alien::starterPack::MidiClip> grooves;
    for (const auto& clip : alien::starterPack::midiClips(rig.view.starterFolder)) if (clip.isDrumGroove()) grooves.push_back(clip);
    require(!grooves.empty(), "the source Starter Pack has drum grooves");
    const auto menu = entries(rig.view.patternMenu());
    int funk = -1;
    for (std::size_t i = 0; i < grooves.size(); ++i) {
        const auto* item = entry(menu, ChannelRackView::starterGrooveBase + static_cast<int>(i));
        require(item != nullptr && item->enabled && item->text == grooves[i].file.getFileNameWithoutExtension(), "the pattern menu lists every groove");
        if (grooves[i].file.getFileName().startsWith("Funk")) funk = static_cast<int>(i);
    }
    require(funk >= 0 && entry(menu, ChannelRackView::importGroovePattern) != nullptr, "with Funk, and a file import item");
    const auto* exportEmpty = entry(menu, ChannelRackView::exportMidiPattern);
    require(exportEmpty != nullptr && !exportEmpty->enabled, "Export MIDI pattern... is disabled when the pattern is empty");
    const auto before = rig.rack().pattern(0);
    rig.view.patternCommand(ChannelRackView::starterGrooveBase + funk);
    const auto& p = rig.rack();
    require(p.patternCount == 2 && p.selectedPattern == 1 && p.patternNames[1] == "Funk 80 BPM" && p.pattern(1).length == 64,
            "the groove becomes a new, selected four-bar pattern named after it");
    require(p.pattern(0) == before, "the pattern that was open is untouched");
    require(rig.onCount(0) > 4 && rig.onCount(3) > 4 && rig.onCount(2) > 8, "kick, snare and hat hits land on the Kick, Snare and Hat channels");
    require(rig.controller.undoLabel() == "Import drum groove" && rig.view.hintText().contains("Funk 80 BPM"), "the hint says what was imported");
    const auto* exportFull = entry(entries(rig.view.patternMenu()), ChannelRackView::exportMidiPattern);
    require(exportFull != nullptr && exportFull->enabled, "Export MIDI pattern... is enabled when the pattern has notes");
    const auto exportedRackMidi = juce::File::getSpecialLocation(juce::File::tempDirectory)
        .getNonexistentChildFile("RackExportCheck", ".mid", false);
    require(rig.view.exportMidiPatternFile(exportedRackMidi) && exportedRackMidi.existsAsFile()
            && rig.view.hintText().contains("Exported"), "ChannelRackView::exportMidiPatternFile writes .mid and updates hint");
    exportedRackMidi.deleteFile();
    require(rig.controller.undo() && rig.rack().patternCount == 1 && rig.rack().channelCount == 4, "and the import is one undo step, added channels included");
    rig.view.patternCommand(ChannelRackView::starterGrooveBase + 100000);
    require(rig.rack().patternCount == 1, "a stale menu id does nothing");
    // A chord progression has no drum-channel notes: refused, with a reason.
    const auto chords = alien::starterPack::midiClips(rig.view.starterFolder).front();
    require(!chords.isDrumGroove() && !rig.view.importGroove(chords.file) && rig.rack().patternCount == 1
            && rig.view.hintText().contains("channel 10"), "a file with no drum notes is refused");
    rig.view.starterFolder = rig.view.starterFolder.getChildFile("missing");
    require(!entry(entries(rig.view.patternMenu()), ChannelRackView::starterGrooveBase - 1)->enabled, "without the pack, the menu says it is missing");
    std::puts("PASS: Starter Pack drum grooves import into the Channel Rack");
}

// A MIDI clip dragged from the sample browser onto the rack imports as a groove, one undo step.
static void grooveDrop() {
    Rig rig;
    rig.view.setSize(1100, 600);
    const juce::File pack(juce::String(ALIEN_STARTER_PACK_DIR));
    juce::File funk;
    for (const auto& clip : alien::starterPack::midiClips(pack)) if (clip.file.getFileName().startsWith("Funk")) funk = clip.file;
    require(funk.existsAsFile(), "the source Starter Pack has the Funk groove");
    juce::Component source;
    using Details = juce::DragAndDropTarget::SourceDetails;
    const Details drag(alien::mididrag::encode(funk), &source, rig.view.getLocalBounds().getCentre());
    require(rig.view.isInterestedInDragSource(drag), "the rack takes a dragged MIDI clip");
    require(!rig.view.isInterestedInDragSource(Details(alien::sampledrag::encode(juce::File("C:/kick.wav")), &source, {})), "but not a sample drag");
    rig.view.itemDragEnter(drag);
    require(rig.view.isGrooveDropTarget(), "it highlights while a clip is over it");
    rig.view.itemDragExit(drag);
    require(!rig.view.isGrooveDropTarget(), "and stops when it leaves");
    rig.view.itemDragEnter(drag);
    rig.view.itemDropped(drag);
    require(!rig.view.isGrooveDropTarget() && rig.rack().patternCount == 2 && rig.rack().patternNames[1] == "Funk 80 BPM"
            && rig.controller.undoLabel() == "Import drum groove", "dropping imports the groove as a new pattern");
    require(rig.controller.undo() && rig.rack().patternCount == 1, "one undo takes it back out");
    // A chord progression is refused with a reason, as from the menu.
    const auto chords = alien::starterPack::midiClips(pack).front().file;
    rig.view.itemDropped(Details(alien::mididrag::encode(chords), &source, {}));
    require(rig.rack().patternCount == 1 && rig.view.hintText().contains("channel 10"), "a dropped clip with no drum notes is refused");
    std::puts("PASS: a MIDI clip dropped on the Channel Rack imports as a drum groove");
}

// ---- the key zone editor (T2-01) ----------------------------------------------------
static void zoneEditorChecks() {
    Rig rig;
    auto& grid = rig.grid;
    auto& c = rig.controller;
    auto clip = std::make_shared<SessionAudioClip>();
    clip->sampleRate = 8000; clip->channels = 1; clip->frames = 4000; clip->left.resize(4000);
    for (std::size_t frame = 0; frame < clip->left.size(); ++frame)
        clip->left[frame] = 0.3f * static_cast<float>(std::sin(juce::MathConstants<double>::twoPi * 200.0 * frame / clip->sampleRate));
    clip->buildWaveform();
    require(command::loadDecodedRackSample(c, juce::File::getSpecialLocation(juce::File::tempDirectory).getChildFile("rack zone editor.wav"), 1, clip).changed,
            "a decoded sample on channel 2");
    // Sample shape (PARITY-28): the channel menu reverses, trims, tunes, shapes and filters the sample, each choice one Undo step.
    {
        const auto shape = [&] { return rig.rack().channels[1].shape; };
        auto shown = entries(grid.channelMenu(1));
        require(entry(shown, ChannelRackGrid::cmdShapeReverse)->enabled && !entry(shown, ChannelRackGrid::cmdShapeReverse)->ticked
                && entry(shown, ChannelRackGrid::shapeStart + 0)->ticked && entry(shown, ChannelRackGrid::shapeFine + 4)->ticked
                && !entry(shown, ChannelRackGrid::cmdShapeReset)->enabled, "a sample channel offers its shape, at the default");
        require(!entry(entries(grid.channelMenu(0)), ChannelRackGrid::cmdShapeReverse)->enabled, "a channel without a sample file has no shape");
        grid.runChannelCommand(1, ChannelRackGrid::cmdShapeReverse);
        require(shape().reverse && c.undoLabel() == "Change sample shape", "Reverse turns it on");
        grid.runChannelCommand(1, ChannelRackGrid::shapeStart + 4);    // 50%
        grid.runChannelCommand(1, ChannelRackGrid::shapeFine + 6);     // +25 cents
        grid.runChannelCommand(1, ChannelRackGrid::shapeAttack + 3);   // 20 ms: also turns the envelope on
        grid.runChannelCommand(1, ChannelRackGrid::shapeSustain + 2);  // 50%
        grid.runChannelCommand(1, ChannelRackGrid::cmdShapeFilterHigh);
        grid.runChannelCommand(1, ChannelRackGrid::shapeCutoff + 3);   // 1 kHz
        require(shape().start == 0.5f && shape().fineCents == 25.0f && shape().envelope && shape().attackMs == 20.0f && shape().sustain == 0.5f
                && shape().filter == rack::SampleShape::filterHighPass && shape().cutoff == 1000.0f, "the submenus set each part of the shape");
        shown = entries(grid.channelMenu(1));
        require(entry(shown, ChannelRackGrid::shapeStart + 4)->ticked && entry(shown, ChannelRackGrid::cmdShapeFilterHigh)->ticked
                && entry(shown, ChannelRackGrid::cmdShapeEnvelope)->ticked && entry(shown, ChannelRackGrid::cmdShapeReset)->enabled, "the menu ticks the chosen values");
        grid.runChannelCommand(1, ChannelRackGrid::cmdShapeReset);
        require(shape().isDefault() && c.undoLabel() == "Reset sample shape", "Reset puts the sample back as it was");
        require(c.undo() && shape().cutoff == 1000.0f, "and Undo brings the shape back");
        grid.runChannelCommand(1, ChannelRackGrid::cmdGranular);   // granular and resynthesis read the sample their own way
        require(!entry(entries(grid.channelMenu(1)), ChannelRackGrid::cmdShapeReverse)->enabled, "a granular channel offers no sample shape");
        require(c.undo(), "granular turned off again");
        grid.runChannelCommand(1, ChannelRackGrid::cmdShapeReset);   // leave the channel as it was
        require(shape().isDefault(), "the shape is back at the default");
    }
    // Loop points (format 82): the Sample shape menu loops the sample between points, each choice one Undo step.
    {
        const auto shape = [&] { return rig.rack().channels[1].shape; };
        grid.runChannelCommand(1, ChannelRackGrid::cmdShapeLoop);
        require(shape().loop && !shape().pingPong && shape().loopStart == 0.0f && shape().loopEnd == 1.0f && c.undoLabel() == "Change sample shape", "Loop while held turns the loop on");
        grid.runChannelCommand(1, ChannelRackGrid::shapeLoopStart + 2);    // 25%
        grid.runChannelCommand(1, ChannelRackGrid::shapeLoopEnd + 2);      // 75%
        grid.runChannelCommand(1, ChannelRackGrid::shapeCrossfade + 2);    // 20 ms
        require(shape().loopStart == 0.25f && shape().loopEnd == 0.75f && shape().crossfadeMs == 20.0f, "the submenus set the loop's points and seam");
        const auto shown = entries(grid.channelMenu(1));
        require(entry(shown, ChannelRackGrid::cmdShapeLoop)->ticked && entry(shown, ChannelRackGrid::shapeLoopStart + 2)->ticked && entry(shown, ChannelRackGrid::shapeCrossfade + 2)->ticked,
                "the menu ticks the loop");
        grid.runChannelCommand(1, ChannelRackGrid::shapeLoopStart + 4);    // 75%: not before the end, so the end moves to 100%
        require(shape().loopStart == 0.75f && shape().loopEnd == 1.0f, "a start past the end moves the end out");
        grid.runChannelCommand(1, ChannelRackGrid::cmdShapePingPong);
        require(shape().pingPong && shape().crossfadeMs == 0.0f, "back and forth drops the seam crossfade");
        grid.runChannelCommand(1, ChannelRackGrid::cmdShapeReverse);
        require(shape().reverse && !shape().loop && !shape().pingPong, "Reverse turns the loop off");
        grid.runChannelCommand(1, ChannelRackGrid::cmdShapeReset);
        require(shape().isDefault(), "Reset clears the loop too");
    }
    // Granular (T2-01): the channel menu turns it on and picks its settings, each one Undo step.
    {
        const auto granular = [&] { return rig.rack().channels[1].granular; };
        const auto shown = entries(grid.channelMenu(1));   // kept: entry() points into it
        const auto* toggle = entry(shown, ChannelRackGrid::cmdGranular);
        require(toggle != nullptr && toggle->enabled && !toggle->ticked, "a sample channel offers granular, off");
        grid.runChannelCommand(1, ChannelRackGrid::cmdGranular);
        require(granular().on && c.undoLabel() == "Change granular" && entry(entries(grid.channelMenu(1)), ChannelRackGrid::cmdGranular)->ticked, "Play as grains turns it on");
        grid.runChannelCommand(1, ChannelRackGrid::granularLength + 5);
        grid.runChannelCommand(1, ChannelRackGrid::granularPosition + 5);
        require(granular().grainMs == 320.0f && granular().position == 0.5f && entry(entries(grid.channelMenu(1)), ChannelRackGrid::granularLength + 5)->ticked,
                "the submenus set a grain length and a position, ticked in the menu");
        require(c.undo() && c.undo() && c.undo() && !granular().on && granular().grainMs == 80.0f, "each choice is undone on its own");
        require(!entry(entries(grid.channelMenu(0)), ChannelRackGrid::cmdGranular)->enabled, "a channel without a sample file has no grains to play");

        grid.runChannelCommand(1, ChannelRackGrid::granularPosition + 5);
        const auto beforePreset = granular();
        std::function<void(const juce::String&)> enterPosition;
        grid.nameRequester = [&](const auto&, const auto&, auto done) { enterPosition = std::move(done); };
        require(entry(entries(grid.channelMenu(1)), ChannelRackGrid::cmdCustomGrainPosition)->enabled,
                "the sample position menu offers custom entry");
        grid.runChannelCommand(1, ChannelRackGrid::cmdCustomGrainPosition);
        require(enterPosition != nullptr, "custom position prompts for a percentage");
        enterPosition("37.5");
        auto expectedPosition = beforePreset;
        expectedPosition.position = 0.375f;
        require(granular() == expectedPosition && c.undoLabel() == "Set grain position", "decimal entry sets only the grain position");
        require(c.undo() && granular() == beforePreset, "one Undo restores the previous position");
        grid.runChannelCommand(1, ChannelRackGrid::cmdCustomGrainPosition);
        enterPosition("12.5.1");
        require(granular() == beforePreset && c.canRedo(), "invalid syntax preserves settings and Redo");
        const auto lengthMenu = entries(grid.channelMenu(1));
        const auto* customLength = entry(lengthMenu, ChannelRackGrid::cmdCustomGrainLength);
        require(customLength && customLength->enabled, "the grain length menu offers custom entry");
        grid.runChannelCommand(1, ChannelRackGrid::cmdCustomGrainLength);
        enterPosition("125.5");
        auto expectedLength = beforePreset;
        expectedLength.grainMs = 125.5f;
        require(granular() == expectedLength && c.undoLabel() == "Set grain length", "decimal entry sets the exact grain length");
        require(c.undo() && granular() == beforePreset, "one Undo restores the previous grain length");
        grid.runChannelCommand(1, ChannelRackGrid::cmdCustomGrainLength);
        enterPosition("500.1");
        require(granular() == beforePreset && c.canRedo(), "an out-of-range grain length preserves settings and Redo");
        const auto customMenu = entries(grid.channelMenu(1));
        const auto* customDensity = entry(customMenu, ChannelRackGrid::cmdCustomGrainDensity);
        const auto* customSpray = entry(customMenu, ChannelRackGrid::cmdCustomGrainSpray);
        require(customDensity && customDensity->enabled && customSpray && customSpray->enabled,
            "a sample channel offers custom density and spray");
        grid.runChannelCommand(1, ChannelRackGrid::cmdCustomGrainDensity);
        enterPosition("17.5");
        auto expectedDensity = beforePreset;
        expectedDensity.density = 17.5f;
        require(granular() == expectedDensity && c.undoLabel() == "Set grain density", "density accepts decimal grains per second");
        grid.runChannelCommand(1, ChannelRackGrid::cmdCustomGrainSpray);
        enterPosition("37.5");
        auto expectedSpray = expectedDensity;
        expectedSpray.spray = 0.375f;
        require(granular() == expectedSpray && c.undoLabel() == "Set grain spray", "spray converts decimal percentages");
        require(c.undo() && granular() == expectedDensity && c.undo() && granular() == beforePreset,
            "each custom setting is one Undo step");
        grid.nameRequester = nullptr;
        const int softCloud = ChannelRackGrid::granularPreset + 1;
        const auto presetItems = entries(grid.channelMenu(1));
        const auto* preset = entry(presetItems, softCloud);
        require(preset && preset->enabled && !preset->ticked, "the sample menu offers Soft cloud");
        grid.runChannelCommand(1, softCloud);
        require(granular() == alien::rack::Granular{true, 0.5f, 160.0f, 20.0f, 0.25f}
            && c.undoLabel() == "Apply granular preset", "one preset sets the grain controls and keeps the position");
        const auto appliedItems = entries(grid.channelMenu(1));
        const auto* applied = entry(appliedItems, softCloud);
        require(applied && applied->ticked, "the menu ticks the applied preset");
        require(c.undo() && granular() == beforePreset, "Undo restores the previous granular settings");

        grid.runChannelCommand(1, ChannelRackGrid::granularPosition + 10);
        grid.runChannelCommand(1, ChannelRackGrid::granularLength);
        grid.runChannelCommand(1, ChannelRackGrid::granularDensity);
        grid.runChannelCommand(1, ChannelRackGrid::granularSpray + 6);
        require(granular() == alien::rack::Granular{true, 1.0f, 10.0f, 1.0f, 1.0f},
            "the grain menus reach the supported endpoints");
        grid.runChannelCommand(1, ChannelRackGrid::cmdGranular);
        const auto beforeReset = granular();
        grid.runChannelCommand(1, ChannelRackGrid::cmdResetGranular);
        require(granular().isDefault() && c.undoLabel() == "Reset grain controls",
            "one reset restores default values and keeps granular disabled");
        const auto defaultsMenu = entries(grid.channelMenu(1));
        const auto* reset = entry(defaultsMenu, ChannelRackGrid::cmdResetGranular);
        require(reset && !reset->enabled, "reset is disabled at defaults");
        require(c.undo() && granular() == beforeReset, "one Undo restores the edited settings and playback mode");

        const auto noSampleItems = entries(grid.channelMenu(0));
        const auto* noSample = entry(noSampleItems, softCloud);
        require(noSample && !noSample->enabled, "preset is disabled without a sample");
        grid.runChannelCommand(0, softCloud);
        require(!rig.rack().channels[0].granular.on, "an old menu command cannot apply a preset without a sample");
    }
    // Resynthesis (T2-01): measured first (on a worker), then turned on and off from the menu, one Undo step each.
    {
        const auto resynthesis = [&] { return rig.rack().channels[1].resynthesis; };
        const auto unmeasured = entries(grid.channelMenu(1));   // kept: entry() points into it
        const auto* toggle = entry(unmeasured, ChannelRackGrid::cmdResynth);
        require(toggle != nullptr && !toggle->enabled && !toggle->ticked, "before it is measured, resynthesis cannot be turned on");
        require(entry(entries(grid.channelMenu(1)), ChannelRackGrid::resynthMeasure + 5)->enabled, "a sample channel can be measured");
        require(!entry(entries(grid.channelMenu(0)), ChannelRackGrid::resynthMeasure + 5)->enabled, "a channel without a sample file cannot");
        const auto* custom = entry(unmeasured, ChannelRackGrid::cmdMeasureCustom);
        require(custom && custom->enabled, "resynthesis offers a custom position for a sample");
        grid.nameRequester = [&](const auto&, const auto&, auto done) { done("37.5"); };
        grid.runChannelCommand(1, ChannelRackGrid::cmdMeasureCustom);
        grid.nameRequester = nullptr;
        for (int i = 0; i < 600 && c.isBusy(); ++i)
            juce::MessageManager::getInstance()->runDispatchLoopUntil(10);
        require(resynthesis().on && resynthesis().position() == 0.375f
            && std::abs(resynthesis().fundamental() - 200.0f) < 2.0f && c.undoLabel() == "Resynthesize channel",
            "a custom decimal position measures the sample and enables resynthesis");
        require(c.undo() && resynthesis().isDefault(), "one Undo restores the unmeasured channel");
        alien::resynthesis::Analysis found; found.fundamental = 110.0; found.partials[0] = 0.5f;
        require(rack_cmd::CommandEngine(c).execute(rack_cmd::resynthesisOf(1, 0.5, found)).changed && resynthesis().on, "a measurement turns it on");
        const auto measured = entries(grid.channelMenu(1));
        const auto* on = entry(measured, ChannelRackGrid::cmdResynth);
        require(on && on->enabled && on->ticked && on->text.contains("110.0 Hz") && entry(entries(grid.channelMenu(1)), ChannelRackGrid::resynthMeasure + 5)->ticked,
                "the menu shows it on, with its pitch and where it was measured");
        grid.runChannelCommand(1, ChannelRackGrid::cmdResynth);
        require(!resynthesis().on && resynthesis().fundamental() == 110.0f && c.undoLabel() == "Change resynthesis", "Play as resynthesis turns it off, keeping the measurement");
        grid.runChannelCommand(1, ChannelRackGrid::cmdResynth);
        require(resynthesis().on, "and on again without measuring");
        const auto savedMeasurement = resynthesis();
        const auto measuredMenu = entries(grid.channelMenu(1));
        const auto* clear = entry(measuredMenu, ChannelRackGrid::cmdClearResynth);
        require(clear && clear->enabled, "a measured sample offers Clear measurement");
        grid.runChannelCommand(1, ChannelRackGrid::cmdClearResynth);
        require(resynthesis().isDefault() && c.undoLabel() == "Clear resynthesis measurement",
            "clearing removes the measured pitch and partials and switches resynthesis off");
        const auto clearedMenu = entries(grid.channelMenu(1));
        const auto* cleared = entry(clearedMenu, ChannelRackGrid::cmdClearResynth);
        require(cleared && !cleared->enabled, "an unmeasured sample disables Clear measurement");
        require(c.undo() && resynthesis() == savedMeasurement, "one Undo restores the measurement and playback setting");
        const auto previousGrains = rig.rack().channels[1].granular;
        const auto positionMenu = entries(grid.channelMenu(1));
        const auto* measureGrain = entry(positionMenu, ChannelRackGrid::cmdMeasureAtGrain);
        require(measureGrain && measureGrain->enabled
            && measureGrain->text.contains(juce::String(previousGrains.position * 100.0f, 1) + "%"),
            "resynthesis offers the current grain position");
        const auto noSampleMenu = entries(grid.channelMenu(0));
        const auto* noSampleMeasure = entry(noSampleMenu, ChannelRackGrid::cmdMeasureAtGrain);
        require(noSampleMeasure && !noSampleMeasure->enabled, "measurement needs a file sample");
        const auto* usePosition = entry(positionMenu, ChannelRackGrid::cmdGrainFromMeasurement);
        require(usePosition && usePosition->enabled, "a measured sample offers its position for granular playback");
        grid.runChannelCommand(1, ChannelRackGrid::cmdGrainFromMeasurement);
        auto expectedGrains = previousGrains;
        expectedGrains.on = true;
        expectedGrains.position = savedMeasurement.position();
        require(rig.rack().channels[1].granular == expectedGrains && resynthesis().measured() && !resynthesis().on,
            "granular playback uses the measured position and keeps its other controls");
        require(c.undo() && rig.rack().channels[1].granular == previousGrains && resynthesis() == savedMeasurement,
            "one Undo restores the previous playback mode and grain controls");
        require(c.undo() && c.undo() && c.undo() && !resynthesis().measured(), "each step is undone on its own");
    }
    // Layer channels (T2-02): ticking channels in the Layer menu makes this channel play them, one Undo step each.
    {
        grid.runChannelCommand(0, ChannelRackGrid::layerBase + 1);
        require(rig.rack().layerRows(0) == 2u && c.undoLabel() == "Change layer" && entry(entries(grid.channelMenu(0)), ChannelRackGrid::layerBase + 1)->ticked,
                "ticking a channel adds it to the layer");
        require(entry(entries(grid.channelMenu(0)), ChannelRackGrid::layerBase) == nullptr, "a channel is not offered as its own layer");
        require(!entry(entries(grid.channelMenu(1)), ChannelRackGrid::layerBase + 0)->enabled, "a member cannot become a layer of its own");
        grid.runChannelCommand(0, ChannelRackGrid::cmdLayerClear);
        require(rig.rack().layerRows(0) == 0u && !rig.rack().info[0].isLayer(), "no layer: the channel plays its own sound again");
        require(c.undo() && c.undo() && rig.rack().layerRows(0) == 0u, "each change is undone on its own");
    }
    std::unique_ptr<KeyZoneEditor> editor;
    grid.zoneEditorLauncher = [&](std::unique_ptr<KeyZoneEditor> shown, juce::Rectangle<int>) { editor = std::move(shown); };
    require(!entry(entries(grid.channelMenu(1)), ChannelRackGrid::cmdEditZones)->enabled && !entry(entries(grid.channelMenu(0)), ChannelRackGrid::cmdEditZones)->enabled,
            "a channel without key zones has none to edit");
    grid.runChannelCommand(1, ChannelRackGrid::cmdEditZones);
    require(editor == nullptr, "and opens no editor");
    grid.runChannelCommand(1, ChannelRackGrid::cmdKeys4);
    require(entry(entries(grid.channelMenu(1)), ChannelRackGrid::cmdEditZones)->enabled, "slices on keys can be edited");
    grid.runChannelCommand(1, ChannelRackGrid::cmdEditZones);
    require(editor != nullptr && editor->channel() == 1 && editor->zoneCount() == 4 && editor->zoneName(1).contains("Slice, frames 1000 to 2000")
            && editor->lowBox(1).getSelectedId() == 62 && editor->highBox(1).getSelectedId() == 62 && editor->rootBox(1).getSelectedId() == 62
            && editor->lowBox(1).getText() == "C#4" && editor->removeButton(3).isVisible() && !editor->removeButton(4).isVisible(),
            "the editor lists each zone with its slice, keys and root");
    const auto zones = [&] { return rig.rack().info[1].zones; };

    // A key picker that would overlap the next zone is refused, says why, and goes back.
    const auto before = c.document();
    editor->highBox(1).setSelectedId(63, juce::sendNotificationSync);
    require(sameContent(before, c.document()) && editor->message().contains("would overlap zone 3") && editor->highBox(1).getSelectedId() == 62,
            "an overlap is refused with a clear message, and the picker shows the zone's key again");
    // A root picker gives the zone a new root, as one Undo step.
    editor->rootBox(0).setSelectedId(49, juce::sendNotificationSync);
    require((*zones())[0].root == 48 && (*zones())[0].low == 60 && c.undoLabel() == "Edit key zone" && editor->message().isEmpty(), "picker: a new root, one Undo step");
    // Remove takes the zone away; the next zone's keys can then reach into the gap.
    editor->removeButton(2).onClick();
    require(zones()->size() == 3 && editor->zoneCount() == 3 && (*zones())[2].low == 63 && c.undoLabel() == "Remove key zone" && !editor->removeButton(3).isVisible(),
            "Remove takes the zone away as one Undo step");
    editor->highBox(1).setSelectedId(63, juce::sendNotificationSync);
    require((*zones())[1].high == 62 && (*zones())[1].low == 61, "picker: the zone takes the freed key");
    require(editor->setZone(1, 61, 61, 61) && c.undo(), "setZone runs the same command");
    // Frames... (T2-01): the part of the file a zone plays, through the same command, keeping its keys and root.
    require(editor->framesButton(0).isVisible() && editor->framesButton(0).getRight() < editor->removeButton(0).getX()
            && editor->removeButton(0).getRight() <= editor->getWidth(), "each zone has a Frames button beside Remove");
    require(editor->setFrames(1, 1200, 1800) && (*zones())[1].start == 1200 && (*zones())[1].end == 1800 && (*zones())[1].low == 61
            && c.undoLabel() == "Edit key zone" && editor->zoneName(1).contains("frames 1200 to 1800"), "Frames sets a zone's frames as one Undo step");
    require(!editor->setFrames(1, 1800, 1200) && editor->message().contains("end frame must be after") && (*zones())[1].start == 1200, "backwards frames are refused");
    require(editor->fileFrames(1) == 4000 && !editor->setFrames(1, 1000, 4001) && editor->message().contains("has 4000 frames") && (*zones())[1].end == 1800,
            "frames past the end of the file are refused, so the channel keeps playing");
    require(KeyZoneEditor::parseFrames("100 - 2000") == std::pair<std::int64_t, std::int64_t>{100, 2000} && KeyZoneEditor::parseFrames("ALL") == std::pair<std::int64_t, std::int64_t>{0, 0}
            && !KeyZoneEditor::parseFrames("100").has_value() && !KeyZoneEditor::parseFrames("-5-10").has_value() && !KeyZoneEditor::parseFrames("a-b").has_value(),
            "the frames text is start-end or all");
    require(c.undo(), "undo the frames");
    require(c.undo() && c.undo() && c.undo() && zones()->size() == 4 && (*zones())[0].root == 60, "each edit is undone on its own");
    editor->refresh();
    require(editor->zoneCount() == 4 && editor->highBox(1).getSelectedId() == 62 && editor->rootBox(0).getSelectedId() == 61, "the editor follows Undo");
    // Removing every zone leaves the sample on every key.
    for (int z = 3; z >= 0; --z) editor->removeButton(z).onClick();
    require(zones() == nullptr && editor->zoneCount() == 0 && !editor->removeButton(0).isVisible() && c.rackChannelAudio(1)->keyZones == nullptr,
            "with every zone removed the whole sample plays on every key");
    editor.reset();
    grid.zoneEditorLauncher = nullptr;
    std::puts("PASS: the key zone editor");
}

// ---- step cursor, step drags, ranges, pitch lane (PROD-01) --------------------------
static void stepEditingChecks() {
    const juce::ModifierKeys shiftDrag(juce::ModifierKeys::leftButtonModifier | juce::ModifierKeys::shiftModifier);
    const juce::ModifierKeys altDrag(juce::ModifierKeys::leftButtonModifier | juce::ModifierKeys::altModifier);
    const juce::ModifierKeys ctrlDrag(juce::ModifierKeys::leftButtonModifier | juce::ModifierKeys::ctrlModifier);
    const juce::ModifierKeys shift(juce::ModifierKeys::shiftModifier), ctrl(juce::ModifierKeys::ctrlModifier);
    Rig rig;
    auto& g = rig.grid;
    auto& c = rig.controller;
    const auto key = [&](int code, juce::ModifierKeys mods = {}) { return g.keyPressed(juce::KeyPress(code, mods, 0)); };

    // Keyboard: arrows move, Enter toggles, Shift+Up/Down changes pitch, Delete erases.
    g.selectChannel(0);
    require(key(juce::KeyPress::rightKey) && key(juce::KeyPress::rightKey) && g.cursorStep() == 2, "arrows move the step cursor");
    require(key(juce::KeyPress::returnKey) && rig.step(0, 2).on && c.undoLabel() == "Add steps", "Enter turns the step on");
    require(key(juce::KeyPress::upKey, shift) && rig.step(0, 2).pitch == 1, "Shift+Up raises the step");
    require(key(juce::KeyPress::downKey, shift) && key(juce::KeyPress::downKey, shift) && rig.step(0, 2).pitch == -1, "Shift+Down lowers it");
    require(c.undo() && rig.step(0, 2).pitch == 0, "each key press is its own undo step");
    require(key(juce::KeyPress::downKey) && g.selectedChannel() == 1 && key(juce::KeyPress::upKey) && g.selectedChannel() == 0, "Up and Down move between channels");
    require(key(juce::KeyPress::returnKey) && !rig.step(0, 2).on, "Enter turns it off again");
    for (int i = 0; i < 40; ++i) key(juce::KeyPress::rightKey);
    require(g.cursorStep() == 15, "the cursor stops at the last step");
    require(!key(juce::KeyPress::spaceKey), "other keys pass through");

    // Shift-drag changes pitch and Alt-drag velocity; one undo step per drag.
    rig.click(rig.cellCentre(0, 4));
    const auto from = rig.cellCentre(0, 4);
    const int up = 3 * ChannelRackGrid::pixelsPerSemitone;
    rig.stroke(from, {from.translated(0, -up / 3), from.translated(0, -up)}, shiftDrag);
    require(rig.step(0, 4).on && rig.step(0, 4).pitch == 3 && c.undoLabel() == "Change step pitch", "Shift-drag up raises the pitch");
    require(c.undo() && rig.step(0, 4).pitch == 0 && rig.step(0, 4).on, "one Undo per drag");
    const int velocity = rig.step(0, 4).velocity;
    rig.stroke(from, {from.translated(0, 10), from.translated(0, 40)}, altDrag);
    require(rig.step(0, 4).velocity == velocity - 40, "Alt-drag down lowers the velocity by a step a pixel");
    require(c.undo() && rig.step(0, 4).velocity == velocity, "one Undo per velocity drag");
    rig.stroke(rig.cellCentre(0, 7), {rig.cellCentre(0, 7).translated(0, -40)}, shiftDrag);
    require(!rig.step(0, 7).on, "Shift-drag on an off step draws nothing");

    // Ctrl-drag selects; copy, paste and nudge act on the range.
    g.selectChannel(1);
    rig.click(rig.cellCentre(1, 0));
    rig.click(rig.cellCentre(1, 1));
    rig.stroke(rig.cellCentre(1, 0), {rig.cellCentre(1, 1)}, ctrlDrag);
    require(g.hasRange() && g.rangeStart() == 0 && g.rangeEnd() == 1 && rig.step(1, 0).on && rig.step(1, 1).on, "Ctrl-drag selects without painting");
    require(key('C', ctrl), "copy the range");
    for (int i = 0; i < 7; ++i) key(juce::KeyPress::rightKey);
    require(!g.hasRange() && g.cursorStep() == 8, "a plain arrow drops the range");
    require(key('V', ctrl) && rig.step(1, 8).on && rig.step(1, 9).on && !rig.step(1, 10).on && c.undoLabel() == "Paste steps", "paste at the cursor");
    require(g.rangeStart() == 8 && g.rangeEnd() == 9, "the pasted steps are selected");
    require(key(juce::KeyPress::rightKey, ctrl) && !rig.step(1, 8).on && rig.step(1, 9).on && rig.step(1, 10).on && g.rangeStart() == 9, "Ctrl+Right moves the range");
    require(c.undo() && rig.step(1, 8).on && !rig.step(1, 10).on, "one Undo per move");
    // A move swaps the step it passes over to the other side of the range.
    rig.click(rig.cellCentre(1, 4));
    rig.stroke(rig.cellCentre(1, 5), {rig.cellCentre(1, 5)}, ctrlDrag);
    require(key(juce::KeyPress::leftKey, ctrl) && !rig.step(1, 4).on && rig.step(1, 5).on, "the step a move passes over swaps to the other side");
    require(c.undo(), "undo the swap");
    // Shift+arrows extend from the keyboard; Shift+Up moves every selected step; Delete clears them.
    key(juce::KeyPress::escapeKey);
    rig.click(rig.cellCentre(1, 0));
    rig.click(rig.cellCentre(1, 0));
    require(rig.step(1, 0).on && key(juce::KeyPress::rightKey, shift) && g.rangeStart() == 0 && g.rangeEnd() == 1, "Shift+Right extends");
    require(key(juce::KeyPress::upKey, shift) && rig.step(1, 0).pitch == 1 && rig.step(1, 1).pitch == 1, "pitch moves the whole range");
    require(c.undo() && rig.step(1, 0).pitch == 0 && rig.step(1, 1).pitch == 0, "as one undo step");
    require(key(juce::KeyPress::deleteKey) && !rig.step(1, 0).on && !rig.step(1, 1).on && rig.step(1, 8).on, "Delete clears the range only");
    // The row copy still works, and replaces the range on the clipboard.
    key(juce::KeyPress::escapeKey);
    require(key('C', ctrl), "copy the row");
    g.selectChannel(2);
    require(key('V', ctrl) && rig.step(2, 8).on && rig.step(2, 9).on, "Ctrl+V pastes the copied row");

    // A range over two channels copies and pastes both.
    g.selectChannel(1);
    rig.stroke(rig.cellCentre(1, 8), {rig.cellCentre(1, 9), rig.cellCentre(2, 9)}, ctrlDrag);
    require(g.isChannelSelected(1) && g.isChannelSelected(2) && g.rangeStart() == 8 && g.rangeEnd() == 9, "Ctrl-drag over rows selects them");
    require(key('C', ctrl), "copy two rows");
    g.selectChannel(2);
    require(!rig.step(2, 0).on && !rig.step(3, 0).on, "the targets start empty");
    key(juce::KeyPress::escapeKey);
    for (int i = 0; i < 20; ++i) key(juce::KeyPress::leftKey);
    require(key('V', ctrl) && rig.step(2, 0).on && rig.step(2, 1).on && rig.step(3, 0).on && rig.step(3, 1).on, "they paste from the selected channel down");

    // Scale snap follows the graph editor's Scale button.
    require(alien::command::setProjectScale(c, 0, ScaleType::major, c.document().identityScope), "define C major");
    g.setSnapPitchToKey(true);
    g.selectChannel(0);
    rig.click(rig.cellCentre(0, 12));
    require(key(juce::KeyPress::upKey, shift) && rig.step(0, 12).pitch == 2, "Shift+Up goes to the next note of the key");
}

static void pitchLaneChecks() {
    Rig rig;
    auto& graph = rig.graph;
    const int fitted = graph.getHeight();
    require(fitted == ChannelRackView::roomyGraph, "with room to spare the graph editor is taller");
    rig.view.setGraphHeight(400);
    require(graph.getHeight() > fitted && rig.grid.getBottom() <= graph.getY()
            && rig.grid.getHeight() >= ChannelRackGrid::rulerHeight + 4 * ChannelRackGrid::minRow, "dragging it taller leaves four rows");
    rig.view.setGraphHeight(10);
    require(graph.getHeight() == ChannelRackView::minGraph, "and it cannot be dragged away");
    rig.view.setGraphHeight(0);
    require(graph.getHeight() == fitted, "reset fits the window again");

    graph.setField(StepField::pitch);
    require(ChannelRackGraph::pitchName(0) == "C4" && ChannelRackGraph::pitchName(12) == "C5" && ChannelRackGraph::pitchName(-12) == "C3", "octave names");
    Step step; step.pitch = 3;
    require(graph.valueText(step) == "+3 (D#4)", "the readout names the note");
    for (int i = 0; i < graph.getNumChildComponents(); ++i)
        require(graph.getChildComponent(i)->getRight() <= graph.plot().getX() - ChannelRackGraph::pitchLabelWidth,
                "the tabs leave the label column free");
}

int main() {
    juce::ScopedJuceInitialiser_GUI gui;
    stepEditingChecks();
    pitchLaneChecks();
    starterGrooveImport();
    explorerGrooveDrop();
    grooveDrop();
    deferredTrackIdentityRename();
    synthChannelChecks();
    pluginInstrumentMenu();
    sliceMenuChecks();
    keysMenuChecks();
    zoneEditorChecks();
    multisampleMenuChecks();
    starterPackMenu();
    nameColumnChecks();
    channelPianoRollChecks();
    multiSelectChecks();
    lookChecks();
    rowToolCommands();
    geometryChecks();
    scrollBarFollowsGrid();
    selectionFollowsChannelEdits();
    tallRackScrolls();
    paintAndEraseStrokes();
    headerControls();
    graphProjectScale();
    graphEditor();
    createPatternCommandHistory();
    patternBankAndToolbar();
    topBarButton();
    paintedPatternPlays();
    snapshots();
    std::cout << "ChannelRackViewTests passed\n";
    return 0;
}
