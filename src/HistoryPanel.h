#pragma once
#include "CommandPaletteSearch.h"
#include "DocumentHistory.h"
#include <juce_gui_basics/juce_gui_basics.h>
#include <functional>
#include <vector>

// REQ-26: the undo history as a list: every state of every branch, newest first. Type to search, double-click (or Enter)
// to go to a state, and name the current one to keep it as a snapshot.
namespace alien {
class HistoryPanel : public juce::Component, private juce::ListBoxModel, private juce::Timer {
public:
    std::function<std::vector<DocumentHistory::Row>()> rows;
    std::function<void(std::uint64_t node)> jump;
    std::function<void(const juce::String& name)> name;

    HistoryPanel() {
        for (auto* child : std::initializer_list<juce::Component*>{&filter, &list, &label, &button}) addAndMakeVisible(child);
        filter.setTextToShowWhenEmpty("Search the history", juce::Colours::grey);
        filter.onTextChange = [this] { refresh(); };
        label.setTextToShowWhenEmpty("Snapshot name", juce::Colours::grey);
        button.onClick = [this] { if (name) name(label.getText()); refresh(); };
        label.onReturnKey = button.onClick;
        list.setModel(this);
        list.setRowHeight(22);
        setSize(360, 420);
        startTimerHz(4);
    }
    void refresh() {
        const auto all = rows ? rows() : std::vector<DocumentHistory::Row>{};
        std::vector<palette::Entry> entries;
        for (auto it = all.rbegin(); it != all.rend(); ++it)
            entries.push_back({static_cast<int>(entries.size()), text(*it), {}, {}, true});
        std::vector<DocumentHistory::Row> next;
        for (const auto& match : palette::rank(entries, filter.getText(), static_cast<int>(entries.size())))
            next.push_back(all[all.size() - 1 - static_cast<std::size_t>(match.index)]);
        juce::String now;
        for (const auto& row : next) now << juce::String(row.node) << text(row) << (row.current ? "*" : "") << (row.side ? "~" : "");
        if (now == drawn) return;
        drawn = now;
        shown = std::move(next);
        list.updateContent();
        list.repaint();
    }
    void search(const juce::String& query) { filter.setText(query, false); refresh(); }
    int getNumRows() override { return static_cast<int>(shown.size()); }
    juce::String rowText(int row) const { return text(shown[static_cast<std::size_t>(row)]); }
    void open(int row) {
        if (row >= 0 && row < getNumRows() && jump) jump(shown[static_cast<std::size_t>(row)].node);
        refresh();
    }
    juce::TextEditor& nameEditor() { return label; }
    juce::Button& nameButton() { return button; }
    void resized() override {
        auto area = getLocalBounds().reduced(8);
        filter.setBounds(area.removeFromTop(26));
        area.removeFromTop(6);
        auto bottom = area.removeFromBottom(26);
        button.setBounds(bottom.removeFromRight(130));
        bottom.removeFromRight(6);
        label.setBounds(bottom);
        area.removeFromBottom(6);
        list.setBounds(area);
    }
private:
    static juce::String text(const DocumentHistory::Row& row) {
        const auto what = row.label.isEmpty() ? juce::String("Project opened") : row.label;
        return row.name.isEmpty() ? what : row.name + "  (" + what + ")";
    }
    void paintListBoxItem(int row, juce::Graphics& g, int width, int height, bool selected) override {
        if (row < 0 || row >= getNumRows()) return;
        const auto& entry = shown[static_cast<std::size_t>(row)];
        if (selected) g.fillAll(findColour(juce::TextEditor::highlightColourId));
        g.setColour(findColour(juce::ListBox::textColourId).withMultipliedAlpha(entry.side ? 0.55f : 1.0f));
        g.setFont(juce::FontOptions(14.0f, entry.current ? juce::Font::bold : juce::Font::plain));
        g.drawText((entry.current ? "> " : "  ") + juce::String(entry.side ? "branch: " : "") + text(entry), 4, 0, width - 8, height,
                   juce::Justification::centredLeft);
    }
    void listBoxItemDoubleClicked(int row, const juce::MouseEvent&) override { open(row); }
    void returnKeyPressed(int row) override { open(row); }
    void timerCallback() override { refresh(); }

    juce::TextEditor filter, label;
    juce::ListBox list;
    juce::TextButton button{"Name this state"};
    std::vector<DocumentHistory::Row> shown;
    juce::String drawn{"-"};
};
}
