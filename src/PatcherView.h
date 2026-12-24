#pragma once
#include "PatcherGraph.h"
#include "StudioTheme.h"
#include <juce_gui_basics/juce_gui_basics.h>
#include <algorithm>
#include <cmath>
#include <functional>
#include <vector>

// PARITY-37: the Patcher drawn. The input, each FX and the output are boxes laid out left to right by how deep the
// signal has come; a connection is a cable. Drag from one box to another to connect them, click a cable to choose it,
// Delete removes it and a right-click on it sets its level. Every edit goes out through onEdit (the SetPatcher ops);
// the owner hands the graph back with setGraph. PatcherPane is the view as it is shown: it grows and scrolls.
namespace alien {

class PatcherView final : public juce::Component, private juce::Timer {
public:
    static constexpr int nodeWidth = 112, nodeHeight = 34, columnWidth = 150, rowStep = 46, margin = 14;
    static constexpr std::array<double, 7> levelsDb{-12.0, -6.0, -3.0, 0.0, 3.0, 6.0, 12.0};

    std::function<void(int op, int from, int to, double gain)> onEdit;   // op 2 connect or set the level, 3 disconnect

    PatcherView() {
        setName("Patcher view");
        setHelpText("Drag from one box to another to connect them. Click a cable to choose it, Delete removes it, right-click sets its level.");
        setWantsKeyboardFocus(true);
    }

    // The column of every node, at [0] the input, [1 .. fx] the FX and [fx + 1] the output: one more than the deepest
    // node feeding it, an unfed FX in the first column after the input, and the output after every FX.
    static std::vector<int> columns(const patcher::Graph& graph, int fx) {
        fx = std::clamp(fx, 0, patcher::maxFx);
        std::vector<int> out(static_cast<std::size_t>(fx) + 2, 1);
        out.front() = 0;
        int order[patcher::maxFx]{};
        const int n = graph.order(fx, order);
        for (int k = 0; k < n; ++k)
            for (int i = 0; i < graph.count; ++i) {
                const auto& e = graph.edges[static_cast<std::size_t>(i)];
                if (e.to == order[k] && e.from >= 0 && e.from < fx)
                    out[static_cast<std::size_t>(order[k]) + 1] = std::max(out[static_cast<std::size_t>(order[k]) + 1], out[static_cast<std::size_t>(e.from) + 1] + 1);
            }
        int deepest = 0;
        for (int i = 0; i <= fx; ++i) deepest = std::max(deepest, out[static_cast<std::size_t>(i)]);
        out.back() = deepest + 1;
        return out;
    }

    void setGraph(const patcher::Graph& g, const juce::StringArray& fxNames) {
        graph = g; names = fxNames;
        selected = -1;
        layout();
        repaint();
    }
    int fxCount() const noexcept { return std::min(names.size(), patcher::maxFx); }
    const patcher::Graph& shownGraph() const noexcept { return graph; }
    int selectedEdge() const noexcept { return selected; }
    int preferredWidth() const noexcept { return 2 * margin + (columns(graph, fxCount()).back()) * columnWidth + nodeWidth; }
    int preferredHeight() const noexcept { return 2 * margin + tallest * rowStep; }

    juce::Rectangle<int> nodeBounds(int node) const {
        const int index = node == patcher::inputNode ? 0 : node == patcher::outputNode ? fxCount() + 1 : node + 1;
        return index >= 0 && index < static_cast<int>(boxes.size()) ? boxes[static_cast<std::size_t>(index)] : juce::Rectangle<int>{};
    }
    // Where a cable is drawn; its middle is where it is easiest to click.
    juce::Path cable(int edge) const {
        juce::Path path;
        if (edge < 0 || edge >= graph.count) return path;
        const auto& e = graph.edges[static_cast<std::size_t>(edge)];
        const auto a = nodeBounds(e.from).toFloat(), b = nodeBounds(e.to).toFloat();
        const juce::Point<float> start{a.getRight(), a.getCentreY()}, end{b.getX(), b.getCentreY()};
        const float bend = std::max(30.0f, (end.x - start.x) * 0.5f);
        path.startNewSubPath(start);
        path.cubicTo(start.x + bend, start.y, end.x - bend, end.y, end.x, end.y);
        return path;
    }

    // Where a cable's level is written: just above or below the cable, as near its middle as the boxes leave room.
    juce::Rectangle<float> labelBounds(int edge) const {
        const auto path = cable(edge);
        const float length = path.getLength();
        const auto at = [&](float along, float offset) {
            return juce::Rectangle<float>(56.0f, 14.0f).withCentre(path.getPointAlongPath(length * along).translated(0.0f, offset));
        };
        for (int step = 0; step <= 8; ++step)
            for (const float side : {1.0f, -1.0f})
                for (const float offset : {-9.0f, 9.0f}) {
                    const auto label = at(0.5f + side * 0.05f * static_cast<float>(step), offset);
                    if (std::none_of(boxes.begin(), boxes.end(), [&](const auto& box) { return box.toFloat().intersects(label); })) return label;
                }
        return at(0.5f, -9.0f);
    }

    void paint(juce::Graphics& g) override {
        g.fillAll(ui::colours::surface);
        for (int i = 0; i < graph.count; ++i) {
            const auto path = cable(i);
            g.setColour(i == selected ? ui::colours::accent : ui::colours::textDim);
            g.strokePath(path, juce::PathStrokeType(i == selected ? 2.5f : 1.5f));
        }
        if (dragFrom != none) {
            g.setColour(ui::colours::accent);
            g.drawLine({nodeBounds(dragFrom).toFloat().getCentre(), dragAt}, 1.5f);
        }
        for (int node = patcher::outputNode; node < fxCount(); ++node) {
            const auto box = nodeBounds(node).toFloat();
            g.setColour(ui::colours::raised);
            g.fillRoundedRectangle(box, 5.0f);
            g.setColour(ui::colours::textFaint);
            g.drawRoundedRectangle(box, 5.0f, 1.0f);
            g.setColour(ui::colours::text);
            g.setFont(ui::font(11.5f));
            g.drawText(nodeName(node), box.reduced(6.0f, 2.0f), juce::Justification::centred, true);
        }
        // Last and on their own ground, so nothing hides a level even where the boxes leave no room for it.
        for (int i = 0; i < graph.count; ++i) {
            const auto& e = graph.edges[static_cast<std::size_t>(i)];
            const double db = e.gain > 0.0f ? 20.0 * std::log10(static_cast<double>(e.gain)) : -100.0;
            if (std::abs(db) <= 0.05) continue;
            const auto label = labelBounds(i);
            g.setColour(ui::colours::surface.withAlpha(0.85f));
            g.fillRoundedRectangle(label, 3.0f);
            g.setColour(i == selected ? ui::colours::accent : ui::colours::textDim);
            g.setFont(ui::font(10.5f));
            g.drawText(e.gain > 0.0f ? juce::String(db, 0) + " dB" : juce::String("off"), label, juce::Justification::centred);
        }
    }

    void mouseDown(const juce::MouseEvent& e) override {
        grabKeyboardFocus();
        dragFrom = nodeAt(e.getPosition());
        dragAt = e.position;
        if (dragFrom != none) return;
        selected = edgeAt(e.position);
        repaint();
        if (selected >= 0 && e.mods.isPopupMenu()) showLevelMenu();
    }
    void mouseDrag(const juce::MouseEvent& e) override {
        if (dragFrom == none) return;
        dragAt = e.position;
        scrollAtEdge();
        repaint();
    }
    void mouseUp(const juce::MouseEvent& e) override {
        if (dragFrom == none) return;
        stopTimer();
        int from = dragFrom, to = nodeAt(e.getPosition());
        dragFrom = none;
        repaint();
        if (to == none || to == from) return;
        if (from == patcher::outputNode || to == patcher::inputNode) std::swap(from, to);   // drawn backwards
        if (from != patcher::outputNode && to != patcher::inputNode && graph.find(from, to) < 0 && onEdit) onEdit(2, from, to, 1.0);
    }
    bool keyPressed(const juce::KeyPress& key) override {
        if (key != juce::KeyPress::deleteKey && key != juce::KeyPress::backspaceKey) return false;
        removeSelected();
        return true;
    }
    void removeSelected() {
        if (selected < 0 || selected >= graph.count || !onEdit) return;
        const auto e = graph.edges[static_cast<std::size_t>(selected)];
        onEdit(3, e.from, e.to, 1.0);
    }
    // The choices of a cable's menu: 1 to 7 are levelsDb, 9 removes it.
    void chooseLevel(int id) {
        if (selected < 0 || selected >= graph.count || !onEdit) return;
        const auto e = graph.edges[static_cast<std::size_t>(selected)];
        if (id == 9) onEdit(3, e.from, e.to, 1.0);
        else if (id >= 1 && id <= static_cast<int>(levelsDb.size()))
            onEdit(2, e.from, e.to, std::pow(10.0, levelsDb[static_cast<std::size_t>(id - 1)] / 20.0));
    }

private:
    static constexpr int none = -3;
    patcher::Graph graph;
    juce::StringArray names;
    std::vector<juce::Rectangle<int>> boxes;
    int tallest{1}, selected{-1}, dragFrom{none};
    juce::Point<float> dragAt;

    // A drag near an edge of the viewport scrolls it, and goes on while the pointer rests there. beginDragAutoRepeat would
    // do that for a mouse only: it reads the mouse button itself, and ends a drag made without one (touch, pen, remote).
    void scrollAtEdge() {
        auto* viewport = findParentComponentOfClass<juce::Viewport>();
        if (viewport == nullptr) return;
        const auto at = viewport->getLocalPoint(this, dragAt).roundToInt();
        const auto before = viewport->getViewPosition();
        const bool scrolled = viewport->autoScroll(at.x, at.y, 20, 12);
        dragAt += (viewport->getViewPosition() - before).toFloat();   // the pointer stays where it is on the screen
        if (!scrolled) stopTimer();
        else if (!isTimerRunning()) startTimer(30);
    }
    void timerCallback() override {
        if (dragFrom == none) { stopTimer(); return; }
        scrollAtEdge();
        repaint();
    }
    juce::String nodeName(int node) const {
        return node == patcher::inputNode ? juce::String("Input") : node == patcher::outputNode ? juce::String("Output")
             : "FX " + juce::String(node + 1) + ": " + names[node];
    }
    void layout() {
        const auto column = columns(graph, fxCount());
        std::vector<int> used(static_cast<std::size_t>(column.back()) + 1, 0);
        boxes.clear();
        tallest = 1;
        for (const int c : column) {
            const int row = used[static_cast<std::size_t>(c)]++;
            tallest = std::max(tallest, row + 1);
            boxes.push_back({margin + c * columnWidth, margin + row * rowStep, nodeWidth, nodeHeight});
        }
    }
    int nodeAt(juce::Point<int> p) const {
        for (int node = patcher::outputNode; node < fxCount(); ++node) if (nodeBounds(node).contains(p)) return node;
        return none;
    }
    int edgeAt(juce::Point<float> p) const {
        int found = -1;
        float best = 7.0f;
        for (int i = 0; i < graph.count; ++i) {
            juce::Point<float> nearest;
            cable(i).getNearestPoint(p, nearest);
            if (const float d = nearest.getDistanceFrom(p); d <= best) { best = d; found = i; }
        }
        return found;
    }
    void showLevelMenu() {
        juce::PopupMenu menu;
        const auto gain = graph.edges[static_cast<std::size_t>(selected)].gain;
        for (std::size_t k = 0; k < levelsDb.size(); ++k)
            menu.addItem(static_cast<int>(k) + 1, (levelsDb[k] > 0 ? "+" : "") + juce::String(levelsDb[k], 0) + " dB", true,
                         std::abs(gain - static_cast<float>(std::pow(10.0, levelsDb[k] / 20.0))) < 0.01f);
        menu.addSeparator();
        menu.addItem(9, "Remove");
        juce::Component::SafePointer<PatcherView> safe(this);
        menu.showMenuAsync(juce::PopupMenu::Options().withTargetComponent(this), [safe](int choice) { if (safe && choice) safe->chooseLevel(choice); });
    }
};

// The Patcher view as it is shown, in a call-out box. It is as large as the graph needs up to a limit and scrolls beyond
// that. While it is open it only grows, so removing a cable does not move the boxes away from the mouse; a CallOutBox
// follows the size of what it holds.
class PatcherPane final : public juce::Component {
public:
    static constexpr int minWidth = 340, minHeight = 120, maxWidth = 1100, maxHeight = 620, hintHeight = 20;

    PatcherPane() {
        viewport.setViewedComponent(&content, false);
        viewport.setScrollOnDragMode(juce::Viewport::ScrollOnDragMode::never);   // a drag draws a cable
        addAndMakeVisible(viewport);
    }
    PatcherView& view() noexcept { return content; }
    // The largest size the pane may take, for a screen with less room than maxWidth by maxHeight.
    void setLimit(int width, int height) {
        limitWidth = std::clamp(width, minWidth, maxWidth);
        limitHeight = std::clamp(height, minHeight, maxHeight);
        fit();
    }
    void setGraph(const patcher::Graph& g, const juce::StringArray& fxNames) {
        content.setGraph(g, fxNames);
        fit();
    }
    void paint(juce::Graphics& g) override {
        g.fillAll(ui::colours::surface);
        g.setColour(ui::colours::textFaint);
        g.setFont(ui::font(11.0f));
        g.drawText("Drag to connect. Delete removes the chosen cable.", getLocalBounds().removeFromBottom(hintHeight), juce::Justification::centred);
    }
    void resized() override {
        const auto area = getLocalBounds().withTrimmedBottom(hintHeight);
        viewport.setBounds(area);
        // The view fills the room beside whichever scroll bars it needs.
        const int bar = viewport.getScrollBarThickness(), width = content.preferredWidth(), height = content.preferredHeight();
        bool across = width > area.getWidth();
        const bool down = height > area.getHeight() - (across ? bar : 0);
        across = across || width > area.getWidth() - (down ? bar : 0);
        content.setSize(std::max(width, area.getWidth() - (down ? bar : 0)), std::max(height, area.getHeight() - (across ? bar : 0)));
    }

private:
    PatcherView content;
    juce::Viewport viewport;
    int limitWidth{maxWidth}, limitHeight{maxHeight};

    void fit() {
        const int bar = viewport.getScrollBarThickness(), width = content.preferredWidth(), height = content.preferredHeight() + hintHeight;
        const int wide = width + (height > limitHeight ? bar : 0), high = height + (width > limitWidth ? bar : 0);
        const auto old = getBounds();
        setSize(std::clamp(std::max(wide, getWidth()), minWidth, limitWidth), std::clamp(std::max(high, getHeight()), minHeight, limitHeight));
        if (getBounds() == old) resized();   // the graph may need other scroll bars at the same size
    }
};

} // namespace alien
