#pragma once
#include "DeviceWiring.h"
#include "StudioTheme.h"
#include <juce_gui_basics/juce_gui_basics.h>
#include <functional>
#include <memory>
#include <optional>
#include <vector>

// EXT-01: the patch view of Plug Studio. In, the blocks and Out are boxes laid out left to right by how far they are from
// In; wires are curves between them. Drag from one box to another to wire them; click a box for its menu; click a wire to
// pick it, then Delete takes it away. The view only shows and asks: the studio model makes the changes.
namespace alien {

class PlugStudioPatch final : public juce::Component {
public:
    static constexpr int boxWidth = 118, boxHeight = 36, columnGap = 44, rowGap = 14, margin = 10;

    std::function<void(int from, int to)> onConnect;
    std::function<void(int node, juce::Component& anchor)> onMenu;
    std::function<void(int from, int to)> onDisconnect;
    std::function<void()> onSelect;

    PlugStudioPatch() {
        setWantsKeyboardFocus(true);
        setTitle("Wiring");
    }

    // `blocks` are the names of the blocks in the device's own order; `off` says which are switched off.
    void show(const juce::StringArray& blocks, const std::vector<bool>& off, std::vector<stock::wiring::Wire> wiring) {
        wires = std::move(wiring);
        const int count = blocks.size();
        std::vector<int> column(static_cast<std::size_t>(count), 1);
        for (const int b : stock::wiring::order(wires, count))
            for (const auto& w : wires)
                if (w.to == b && w.from >= 0) column[static_cast<std::size_t>(b)] = std::max(column[static_cast<std::size_t>(b)], column[static_cast<std::size_t>(w.from)] + 1);
        const int last = count == 0 ? 1 : *std::max_element(column.begin(), column.end()) + 1;
        std::vector<int> used(static_cast<std::size_t>(last) + 1, 0);
        boxes.clear();
        const auto add = [&](int node, const juce::String& text, int x, bool dim) {
            auto box = std::make_unique<Box>(*this, node);
            box->setButtonText(text);
            box->setTitle(node < 0 ? text : "Block " + text);
            box->setTooltip(node == stock::wiring::input ? "Drag from here to a block to feed it"
                                                         : "Drag to another box to wire them; click for this box's menu");
            if (dim) box->setColour(juce::TextButton::textColourOffId, ui::colours::textFaint);
            const int row = used[static_cast<std::size_t>(x)]++;
            box->setBounds(margin + x * (boxWidth + columnGap), margin + row * (boxHeight + rowGap), boxWidth, boxHeight);
            addAndMakeVisible(box.get());
            boxes.push_back(std::move(box));
        };
        add(stock::wiring::input, "In", 0, false);
        for (int b = 0; b < count; ++b)
            add(b, juce::String(b + 1) + ". " + blocks[b], column[static_cast<std::size_t>(b)], off[static_cast<std::size_t>(b)]);
        add(stock::wiring::output, "Out", last, false);
        const int rows = *std::max_element(used.begin(), used.end());
        content = {margin * 2 + (last + 1) * boxWidth + last * columnGap, margin * 2 + rows * (boxHeight + rowGap)};
        if (selected && !find(selected->first, selected->second)) selected.reset();
        fit();
        repaint();
        if (onSelect) onSelect();
    }
    // At least as large as the viewport it scrolls in, and as large as what it draws.
    void fit(juce::Rectangle<int> visible = {}) {
        if (!visible.isEmpty()) smallest = {visible.getWidth(), visible.getHeight()};
        setSize(std::max(content.x, smallest.x), std::max(content.y, smallest.y));
    }
    // The wire picked by a click, if any.
    std::optional<std::pair<int, int>> picked() const { return selected; }
    float pickedLevel() const {
        if (selected)
            if (const auto* w = find(selected->first, selected->second)) return w->level;
        return 1.0f;
    }
    void pick(int from, int to) {
        if (find(from, to)) selected = std::pair<int, int>{from, to};
        else selected.reset();
        repaint();
        if (onSelect) onSelect();
    }
    // The box of a node (a block, wiring::input or wiring::output), or null.
    juce::Button* box(int node) {
        for (auto& b : boxes)
            if (b->node == node) return b.get();
        return nullptr;
    }

    void paint(juce::Graphics& g) override {
        for (const auto& w : wires) {
            const bool chosen = selected && selected->first == w.from && selected->second == w.to;
            g.setColour(chosen ? ui::colours::accent : ui::colours::textDim);
            const auto path = curve(w.from, w.to);
            g.strokePath(path, juce::PathStrokeType(chosen ? 3.0f : 1.8f));
            if (w.level != 1.0f && !path.isEmpty()) {
                const auto middle = path.getPointAlongPath(path.getLength() * 0.5f);
                g.setFont(ui::font(ui::type::caption));
                g.drawText(levelText(w.level), juce::Rectangle<float>(64.0f, 14.0f).withCentre(middle.translated(0.0f, -9.0f)),
                           juce::Justification::centred);
            }
        }
        if (dragFrom) {
            g.setColour(ui::colours::accent);
            g.drawLine(juce::Line<float>(box(*dragFrom)->getBounds().getCentre().toFloat(), dragTo), 2.0f);
        }
    }
    static juce::String levelText(float level) {
        return level <= 0.0f ? juce::String("silent") : juce::String(juce::Decibels::gainToDecibels(level), 1) + " dB";
    }
    void mouseDown(const juce::MouseEvent& e) override {
        grabKeyboardFocus();
        selected.reset();
        float best = 7.0f;   // how near a click has to be
        for (const auto& w : wires) {
            juce::Point<float> nearest;
            const auto path = curve(w.from, w.to);
            path.getNearestPoint(e.position, nearest);
            if (const float distance = nearest.getDistanceFrom(e.position); distance < best) {
                best = distance;
                selected = std::pair<int, int>{w.from, w.to};
            }
        }
        repaint();
        if (onSelect) onSelect();
    }
    bool keyPressed(const juce::KeyPress& key) override {
        if ((key != juce::KeyPress::deleteKey && key != juce::KeyPress::backspaceKey) || !selected || !onDisconnect) return false;
        const auto gone = *selected;
        selected.reset();
        onDisconnect(gone.first, gone.second);
        return true;
    }

private:
    struct Box final : juce::TextButton {
        Box(PlugStudioPatch& owner, int id) : view(owner), node(id) {}
        void mouseDrag(const juce::MouseEvent& e) override {
            juce::TextButton::mouseDrag(e);
            if (e.getDistanceFromDragStart() < 6) return;
            view.dragFrom = node;
            view.dragTo = e.getEventRelativeTo(&view).position;
            view.repaint();
        }
        void mouseUp(const juce::MouseEvent& e) override {
            const bool dragged = view.dragFrom.has_value();
            const auto at = e.getEventRelativeTo(&view).getPosition();
            juce::TextButton::mouseUp(e);
            if (!dragged) return;
            view.dragFrom.reset();
            view.repaint();
            view.dropped(node, at);
        }
        void clicked() override {
            if (view.dragFrom.has_value() || !view.onMenu) return;   // a drag that ends on its own box is not a click
            view.onMenu(node, *this);
        }
        PlugStudioPatch& view;
        const int node;
    };

    // A drag from `node` let go at `at`. Out only takes and In only gives, whichever way the drag went.
    void dropped(int node, juce::Point<int> at) {
        for (auto& other : boxes) {
            if (other->node == node || !other->getBounds().contains(at)) continue;
            int from = node, to = other->node;
            if (from == stock::wiring::output || to == stock::wiring::input) std::swap(from, to);
            if (from == stock::wiring::output || to == stock::wiring::input || !onConnect) return;
            // Later: connecting rebuilds the boxes, and one of them is handling this mouse event.
            juce::Component::SafePointer<PlugStudioPatch> safe(this);
            juce::MessageManager::callAsync([safe, from, to] { if (safe != nullptr && safe->onConnect) safe->onConnect(from, to); });
            return;
        }
    }
    const stock::wiring::Wire* find(int from, int to) const {
        for (const auto& w : wires)
            if (w.from == from && w.to == to) return &w;
        return nullptr;
    }
    juce::Path curve(int from, int to) {
        juce::Path path;
        const auto *a = box(from), *b = box(to);
        if (a == nullptr || b == nullptr) return path;
        const auto start = juce::Point<int>(a->getRight(), a->getBounds().getCentreY()).toFloat();
        const auto end = juce::Point<int>(b->getX(), b->getBounds().getCentreY()).toFloat();
        const float bend = std::max(20.0f, (end.x - start.x) * 0.5f);
        path.startNewSubPath(start);
        // A wire that skips a column sags, so it does not run under the boxes between.
        const float sag = end.x - start.x > columnGap + 1 && std::abs(end.y - start.y) < 1.0f ? boxHeight * 0.9f : 0.0f;
        path.cubicTo(start.translated(bend, sag), end.translated(-bend, sag), end);
        return path;
    }

    std::vector<stock::wiring::Wire> wires;
    std::vector<std::unique_ptr<Box>> boxes;
    std::optional<std::pair<int, int>> selected;
    std::optional<int> dragFrom;
    juce::Point<float> dragTo;
    juce::Point<int> content{0, 0}, smallest{0, 0};
};

}  // namespace alien
