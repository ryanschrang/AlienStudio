#pragma once
// PARITY-23: the Ctrl+K command palette overlay. A rounded panel near the top-centre of this component's bounds
// holds a search box above ranked result rows (label, dimmed group, right-aligned shortcut). While open the
// component should fill its parent: it swallows every click, and one outside the panel dismisses it. Disabled
// rows are painted dimmed and can never be selected or chosen. Message thread only; no audio-thread code.
#include <juce_gui_basics/juce_gui_basics.h>
#include "CommandPaletteSearch.h"
#include "StudioTheme.h"
#include <algorithm>
#include <functional>
#include <iterator>
#include <utility>
#include <vector>

namespace alien {

class CommandPalette : public juce::Component, private juce::TextEditor::Listener {
public:
    CommandPalette() {
        setVisible(false);
        setInterceptsMouseClicks(true, true);
        editor.setOwner(this);
        editor.setMultiLine(false);
        editor.setReturnKeyStartsNewLine(false);
        editor.setScrollbarsShown(false);
        editor.setTextToShowWhenEmpty("Type a command...", ui::colours::textFaint);
        editor.setFont(ui::font(16.0f));
        editor.setColour(juce::TextEditor::backgroundColourId, ui::colours::inset);
        editor.setColour(juce::TextEditor::textColourId, ui::colours::text);
        editor.setColour(juce::TextEditor::highlightColourId, ui::colours::accent.withAlpha(0.35f));
        editor.setColour(juce::TextEditor::highlightedTextColourId, ui::colours::text);
        editor.setColour(juce::TextEditor::outlineColourId, ui::colours::line);
        editor.setColour(juce::TextEditor::focusedOutlineColourId, ui::colours::accent);
        editor.setColour(juce::CaretComponent::caretColourId, ui::colours::accent);
        editor.addListener(this);
        addAndMakeVisible(editor);
    }

    void setEntries(std::vector<palette::Entry> newEntries) {
        entries = std::move(newEntries);
        refresh();
    }

    // UISCALE-05: the rows come from the command registry, so a command is never listed here by hand. Rows that
    // are not commands (presets, plugins, recent projects) follow in `more`.
    void setCommands(const commands::Registry& registry,
                     const std::function<juce::String(const juce::String&)>& shortcutFor = {},
                     std::vector<palette::Entry> more = {}) {
        auto rows = palette::entriesFor(registry, shortcutFor);
        rows.insert(rows.end(), std::make_move_iterator(more.begin()), std::make_move_iterator(more.end()));
        setEntries(std::move(rows));
    }

    void open() {
        wasOpen = true;
        query = {};
        editor.setText({}, juce::dontSendNotification);
        firstRow = 0;
        refresh();
        setVisible(true);
        toFront(false);
        resized();
        editor.grabKeyboardFocus();
    }

    // Hides the palette; onDismiss fires only when it was open (also when a row was chosen, so the host can
    // hand focus back the same way for every way of closing).
    void close() {
        if (!wasOpen) return;
        wasOpen = false;
        setVisible(false);
        if (onDismiss) onDismiss();
    }

    bool isOpen() const noexcept { return wasOpen; }

    void setQuery(const juce::String& text) {
        query = text;
        if (editor.getText() != text) editor.setText(text, juce::dontSendNotification);
        firstRow = 0;
        refresh();
    }

    const std::vector<palette::Match>& results() const noexcept { return matches; }
    int selectedRow() const noexcept { return selected; }

    bool handleKey(const juce::KeyPress& key) {
        if (key == juce::KeyPress::escapeKey) { close(); return true; }
        if (key == juce::KeyPress::downKey) { move(+1); return true; }
        if (key == juce::KeyPress::upKey) { move(-1); return true; }
        if (key == juce::KeyPress::returnKey) { chooseRow(selected); return true; }
        return false;
    }

    juce::String rowText(int row) const {
        return isRow(row) ? entryAt(row).label : juce::String();
    }

    // Extra, for tests and hosts: the editor, and where a row is drawn in this component's coordinates.
    juce::TextEditor& getEditor() noexcept { return editor; }
    juce::Rectangle<int> rowBounds(int row) const {
        const auto rows = rowArea();
        const int visible = row - firstRow;
        if (visible < 0 || visible >= maxVisibleRows) return {};
        return { rows.getX(), rows.getY() + visible * rowHeight, rows.getWidth(), rowHeight };
    }

    std::function<void(int id)> onChoose;
    std::function<void()> onDismiss;

    // While open, every point of this component belongs to it so clicks outside the panel can dismiss.
    bool hitTest(int, int) override { return wasOpen; }

    void paint(juce::Graphics& g) override {
        using namespace ui::colours;
        g.fillAll(window.withAlpha(0.45f));
        const auto panel = panelBounds().toFloat();
        g.setColour(juce::Colours::transparentBlack.overlaidWith(inset.withAlpha(0.5f)));
        g.fillRoundedRectangle(panel.translated(0.0f, 4.0f).expanded(2.0f), 12.0f);
        g.setColour(raised);
        g.fillRoundedRectangle(panel, 10.0f);
        g.setColour(lineStrong);
        g.drawRoundedRectangle(panel.reduced(0.5f), 10.0f, 1.0f);

        const int shown = visibleRowCount();
        if (matches.empty()) {
            g.setColour(textDim);
            g.setFont(ui::font(14.0f));
            g.drawText("No matching commands", rowArea().withHeight(rowHeight).reduced(12, 0),
                       juce::Justification::centredLeft);
            return;
        }
        for (int i = 0; i < shown; ++i) {
            const int row = firstRow + i;
            const auto& e = entryAt(row);
            const auto r = rowBounds(row);
            const float fade = e.enabled ? 1.0f : 0.4f;
            if (row == selected) {
                g.setColour(accent.withAlpha(0.22f));
                g.fillRoundedRectangle(r.toFloat().reduced(4.0f, 1.0f), 6.0f);
            }
            auto inner = r.reduced(14, 0);
            const int shortcutW = e.shortcut.isEmpty() ? 0 : 110;
            g.setColour(textFaint.withMultipliedAlpha(fade));
            g.setFont(ui::font(13.0f));
            g.drawText(e.shortcut, inner.removeFromRight(shortcutW), juce::Justification::centredRight);
            const int groupW = juce::jmin(190, inner.getWidth() / 2);
            g.setColour(textDim.withMultipliedAlpha(fade));
            g.drawText(e.group, inner.removeFromRight(groupW), juce::Justification::centredRight, true);
            g.setColour(text.withMultipliedAlpha(fade));
            g.setFont(ui::font(15.0f));
            g.drawText(e.label, inner, juce::Justification::centredLeft, true);
        }
    }

    void resized() override {
        const auto panel = panelBounds();
        editor.setBounds(panel.getX() + padding, panel.getY() + padding, panel.getWidth() - 2 * padding, editorHeight);
    }

    void mouseDown(const juce::MouseEvent& e) override {
        if (!wasOpen) return;
        const auto p = e.getPosition();
        if (!panelBounds().contains(p)) { close(); return; }
        for (int i = 0; i < visibleRowCount(); ++i)
            if (rowBounds(firstRow + i).contains(p)) { chooseRow(firstRow + i); return; }
    }

    void mouseWheelMove(const juce::MouseEvent&, const juce::MouseWheelDetails& w) override {
        const int maxFirst = juce::jmax(0, (int) matches.size() - maxVisibleRows);
        firstRow = juce::jlimit(0, maxFirst, firstRow + (w.deltaY > 0 ? -1 : 1));
        repaint();
    }

private:
    // The editor eats Up/Down/Return/Escape before a TextEditor would, so they reach handleKey.
    struct Editor : juce::TextEditor {
        void setOwner(CommandPalette* p) { owner = p; }
        bool keyPressed(const juce::KeyPress& k) override {
            if (owner != nullptr && owner->handleKey(k)) return true;
            return juce::TextEditor::keyPressed(k);
        }
        CommandPalette* owner{nullptr};
    };

    static constexpr int rowHeight = 30, editorHeight = 36, padding = 8, maxVisibleRows = 10;

    void textEditorTextChanged(juce::TextEditor&) override { setQuery(editor.getText()); }
    void textEditorReturnKeyPressed(juce::TextEditor&) override {}
    void textEditorEscapeKeyPressed(juce::TextEditor&) override {}

    bool isRow(int row) const { return row >= 0 && row < (int) matches.size(); }
    const palette::Entry& entryAt(int row) const { return entries[(size_t) matches[(size_t) row].index]; }
    bool enabledRow(int row) const { return isRow(row) && entryAt(row).enabled; }
    int visibleRowCount() const { return juce::jmin((int) matches.size(), maxVisibleRows); }

    juce::Rectangle<int> panelBounds() const {
        const int w = juce::jmin(560, getWidth() - 40);
        const int h = padding + editorHeight + padding + juce::jmax(1, visibleRowCount()) * rowHeight + padding;
        return { (getWidth() - w) / 2, juce::jmax(20, getHeight() / 8), w, h };
    }
    juce::Rectangle<int> rowArea() const {
        const auto p = panelBounds();
        return { p.getX(), p.getY() + padding + editorHeight + padding, p.getWidth(), rowHeight * maxVisibleRows };
    }

    void refresh() {
        matches = palette::rank(entries, query, 1000);
        selected = -1;
        for (int i = 0; i < (int) matches.size(); ++i)
            if (enabledRow(i)) { selected = i; break; }
        firstRow = 0;
        scrollToSelection();
        resized();
        repaint();
    }

    void scrollToSelection() {
        if (selected < 0) return;
        if (selected < firstRow) firstRow = selected;
        if (selected >= firstRow + maxVisibleRows) firstRow = selected - maxVisibleRows + 1;
    }

    void move(int direction) {
        const int n = (int) matches.size();
        if (n == 0) return;
        int row = selected;
        for (int step = 0; step < n; ++step) {
            row = row < 0 ? (direction > 0 ? 0 : n - 1) : (row + direction + n) % n;
            if (enabledRow(row)) { selected = row; scrollToSelection(); repaint(); return; }
        }
    }

    void chooseRow(int row) {
        if (!wasOpen || !enabledRow(row)) return;
        const int id = entryAt(row).id;
        close();
        if (onChoose) onChoose(id);
    }

    std::vector<palette::Entry> entries;
    std::vector<palette::Match> matches;
    juce::String query;
    int selected{-1}, firstRow{0};
    bool wasOpen{false};
    Editor editor;
};

} // namespace alien
