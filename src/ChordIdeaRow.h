#pragma once
// INTEL-01: one progression in the chord assistant's window: its name, a play button, a button for each chord and Add to
// song. It draws and reports clicks; the window owns the chords and what a click does.
#include "ChordIdeas.h"
#include "StudioTheme.h"
#include <juce_gui_basics/juce_gui_basics.h>
#include <functional>
#include <vector>

namespace alien::assistant {

class IdeaRow final : public juce::Component {
public:
    std::function<void(int index)> onChord;
    std::function<void()> onPlay, onAdd;

    // The buttons are named after the row, as in "Safe chord 1".
    explicit IdeaRow(const juce::String& rowName) {
        setName(rowName);
        title.setText(rowName, juce::dontSendNotification);
        title.setFont(ui::font(ui::type::title, true));
        play.setName(rowName + " play");
        add.setName(rowName + " add");
        play.setTitle("Play the " + rowName + " chords");
        add.setTitle("Add the " + rowName + " chords to the song");
        play.onClick = [this] { if (onPlay) onPlay(); };
        add.onClick = [this] { if (onAdd) onAdd(); };
        for (auto* c : std::initializer_list<juce::Component*>{&title, &play, &add}) addAndMakeVisible(c);
    }

    static constexpr int perLine = 8;
    static int linesFor(std::size_t chords) { return juce::jmax(1, (static_cast<int>(chords) + perLine - 1) / perLine); }

    void setHeading(const juce::String& text) { title.setText(text, juce::dontSendNotification); }
    void setHelp(const juce::String& text) { title.setTooltip(text); }
    void setColour(juce::Colour c) { colour = c; title.setColour(juce::Label::textColourId, c); repaint(); }
    void setChords(const std::vector<music::IdeaChord>& chords, int startBar) {
        while (cells.size() > static_cast<int>(chords.size())) cells.removeLast();
        while (cells.size() < static_cast<int>(chords.size())) {
            const int index = cells.size();
            auto* cell = cells.add(new Cell(*this));
            cell->setName(getName() + " chord " + juce::String(index + 1));
            cell->onClick = [this, index] { if (onChord) onChord(index); };
            addAndMakeVisible(cell);
        }
        for (int i = 0; i < cells.size(); ++i) cells[i]->show(chords[static_cast<std::size_t>(i)], startBar);
        resized();
    }
    void setState(int selected, int sounding, bool playing, bool canPlay) {
        for (int i = 0; i < cells.size(); ++i) cells[i]->setState(i == selected, i == sounding);
        play.setButtonText(playing ? "Stop" : "Play");
        play.setEnabled(playing || (canPlay && !cells.isEmpty()));
        add.setEnabled(!cells.isEmpty());
    }

    void paint(juce::Graphics& g) override {
        const auto box = getLocalBounds().toFloat().reduced(0.5f);
        g.setGradientFill(juce::ColourGradient::vertical(ui::colours::raised, box.getY(), ui::colours::surface, box.getBottom()));
        g.fillRoundedRectangle(box, ui::radius::md);
        g.setColour(ui::colours::line);
        g.drawRoundedRectangle(box, ui::radius::md, 1.0f);
        g.setColour(colour);
        g.fillRoundedRectangle(box.withWidth(3.0f).reduced(0.0f, 6.0f), 1.5f);
    }
    void resized() override {
        auto area = getLocalBounds().reduced(8, 5);
        const auto middle = [](juce::Rectangle<int> r) { return r.withSizeKeepingCentre(r.getWidth(), 28); };
        title.setBounds(middle(area.removeFromLeft(66)));
        play.setBounds(middle(area.removeFromLeft(54)));
        area.removeFromLeft(8);
        add.setBounds(middle(area.removeFromRight(94)));
        area.removeFromRight(8);
        const int lines = linesFor(static_cast<std::size_t>(cells.size())), across = juce::jlimit(4, perLine, cells.size());
        const int height = area.getHeight() / lines;
        for (int i = 0; i < cells.size(); ++i) {
            const int column = i % perLine, left = area.getWidth() * column / across, right = area.getWidth() * (column + 1) / across;
            cells[i]->setBounds(area.getX() + left, area.getY() + i / perLine * height, right - left - 4, height - 2);
        }
    }

private:
    class Cell final : public juce::Button {
    public:
        explicit Cell(const IdeaRow& r) : juce::Button({}), row(r) {}
        void show(const music::IdeaChord& chord, int startBar) {
            symbol = music::chordSymbol(chord.root, chord.quality);
            if (chord.passRoot >= 0) symbol << " > " << juce::String(music::chordSymbol(chord.passRoot, chord.passQuality));
            const int first = startBar + chord.bar - 1;
            bars = juce::String(first) + (chord.bars > 1 ? "-" + juce::String(first + chord.bars - 1) : juce::String());
            locked = chord.locked;
            setTitle(juce::String(timeline::chordRootName(chord.root)) + " " + timeline::chordQualityName(chord.quality) + ", bar " + bars
                     + (chord.passRoot >= 0 ? juce::String(", then ") + timeline::chordRootName(chord.passRoot) + " " + timeline::chordQualityName(chord.passQuality) : juce::String())
                     + (locked ? ", locked" : ""));
            repaint();
        }
        void setState(bool isSelected, bool isSounding) {
            if (selected == isSelected && sounding == isSounding) return;
            selected = isSelected; sounding = isSounding;
            repaint();
        }
        void paintButton(juce::Graphics& g, bool over, bool down) override {
            using namespace ui::colours;
            const auto box = getLocalBounds().toFloat().reduced(1.5f);
            auto fill = sounding ? row.colour.interpolatedWith(control, 0.25f) : over ? hover : control;
            if (down) fill = fill.brighter(0.1f);
            g.setGradientFill(juce::ColourGradient::vertical(fill.brighter(0.08f), box.getY(), fill.darker(0.12f), box.getBottom()));
            g.fillRoundedRectangle(box, ui::radius::sm);
            g.setColour(selected || hasKeyboardFocus(false) ? row.colour : lineStrong);
            g.drawRoundedRectangle(box, ui::radius::sm, selected ? 2.0f : 1.0f);
            const auto ink = sounding ? accentInk : ui::colours::text;
            auto area = getLocalBounds().reduced(6, 3);
            auto top = area.removeFromTop(12);
            g.setColour(sounding ? ink : textDim);
            g.setFont(ui::font(ui::type::caption));
            g.drawText(bars, top, juce::Justification::centredLeft, false);
            if (locked) drawLock(g, top.removeFromRight(9).toFloat(), sounding ? ink : row.colour);
            g.setColour(ink);
            g.setFont(ui::font(ui::type::title, true));
            g.drawFittedText(symbol, area, juce::Justification::centred, 1, 0.6f);
        }
    private:
        static void drawLock(juce::Graphics& g, juce::Rectangle<float> r, juce::Colour c) {
            r = r.withSizeKeepingCentre(8.0f, 10.0f);
            g.setColour(c);
            g.fillRoundedRectangle(r.withTrimmedTop(4.5f), 1.0f);
            g.drawRoundedRectangle(r.getX() + 1.7f, r.getY() + 0.7f, r.getWidth() - 3.4f, 6.5f, 2.3f, 1.3f);
        }
        const IdeaRow& row;
        juce::String symbol, bars;
        bool locked{}, selected{}, sounding{};
    };

    juce::Colour colour{ui::colours::accent};
    juce::Label title;
    juce::TextButton play{"Play"}, add{"Add to song"};
    juce::OwnedArray<Cell> cells;
};

} // namespace alien::assistant
