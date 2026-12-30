#pragma once
// REQ-43: how one Song chord is played. Voicing, inversion and slash bass, with the notes drawn on a keyboard and a
// Hear button. Nothing changes until Apply. Message thread only.
#include "SongChord.h"
#include "StudioTheme.h"
#include <juce_gui_basics/juce_gui_basics.h>
#include <functional>

namespace alien {

class ChordVoicingEditor final : public juce::Component, private juce::Timer {
public:
    std::function<void(const ChordShape&)> onApply;
    std::function<void(int note, float velocity)> onNote;   // velocity 0 releases

    static constexpr int preferredWidth = 360, preferredHeight = 214;

    explicit ChordVoicingEditor(const timeline::SongChord& value) : chord(value), name(timeline::chordText(value)) {
        setName("Chord voicing");
        heading.setFont(ui::font(ui::type::title, true));
        notes.setColour(juce::Label::textColourId, ui::colours::textDim);
        const auto add = [this](juce::ComboBox& box, juce::Label& label, const juce::String& text) {
            label.setText(text, juce::dontSendNotification);
            box.setName("Chord " + text.toLowerCase());
            box.setTitle(text);
            box.onChange = [this] { read(); };
            addAndMakeVisible(label);
            addAndMakeVisible(box);
        };
        add(voicing, voicingLabel, "Voicing");
        add(inversion, inversionLabel, "Inversion");
        add(bass, bassLabel, "Bass note");
        for (int v = 0; v < chordVoicingCount; ++v) voicing.addItem(timeline::chordVoicingName(static_cast<ChordVoicing>(v)), v + 1);
        const int tones = static_cast<int>(chordIntervals(chord.quality).count);
        static constexpr const char* positions[]{"Root position", "1st inversion", "2nd inversion", "3rd inversion", "4th inversion", "5th inversion", "6th inversion"};
        for (int i = 0; i < tones && i < 7; ++i) inversion.addItem(positions[i], i + 1);
        bass.addItem("None", 1);
        for (int pc = 0; pc < 12; ++pc) bass.addItem(timeline::chordRootName(pc), pc + 2);
        voicing.setSelectedId(static_cast<int>(chord.shape.voicing) + 1, juce::dontSendNotification);
        inversion.setSelectedId(juce::jlimit(0, juce::jmax(0, tones - 1), chord.shape.inversion) + 1, juce::dontSendNotification);
        bass.setSelectedId(chord.shape.bass + 2, juce::dontSendNotification);
        hear.setName("Hear chord");
        hear.onClick = [this] { play(); };
        apply.setName("Apply voicing");
        apply.onClick = [this] {
            release();
            if (onApply) onApply(chord.shape);
            if (auto* box = findParentComponentOfClass<juce::CallOutBox>()) box->dismiss();
        };
        for (auto* c : std::initializer_list<juce::Component*>{&heading, &notes, &hear, &apply}) addAndMakeVisible(c);
        setSize(preferredWidth, preferredHeight);
        read();
    }
    ~ChordVoicingEditor() override { release(); }

    const ChordShape& shape() const noexcept { return chord.shape; }
    // The MIDI notes the chord sounds as, lowest first, its root written around middle C.
    ChordPitches pitches() const noexcept { return shapedChord(60 + chord.root, chord.quality, chord.shape); }
    juce::String noteNames() const {
        juce::StringArray out;
        const auto now = pitches();
        for (std::size_t i = 0; i < now.count; ++i) out.add(juce::MidiMessage::getMidiNoteName(now.values[i], true, true, 4));
        return out.joinIntoString("  ");
    }

    void paint(juce::Graphics& g) override {
        // Three octaves from C2 up cover every voicing and slash bass of a chord written around middle C.
        constexpr int low = 36, octaves = 4, whites = octaves * 7;
        const auto area = keyboard.toFloat();
        const float width = area.getWidth() / static_cast<float>(whites);
        const auto now = pitches();
        const auto held = [&](int note) {
            for (std::size_t i = 0; i < now.count; ++i) if (now.values[i] == note) return true;
            return false;
        };
        static constexpr int whiteSteps[]{0, 2, 4, 5, 7, 9, 11};
        for (int i = 0; i < whites; ++i) {
            const int note = low + i / 7 * 12 + whiteSteps[i % 7];
            const juce::Rectangle<float> key(area.getX() + width * static_cast<float>(i), area.getY(), width - 1.0f, area.getHeight());
            g.setColour(held(note) ? ui::colours::accent : juce::Colour(0xffd8dbe0));
            g.fillRect(key);
        }
        for (int i = 0; i < whites; ++i) {
            const int step = i % 7;
            if (step == 2 || step == 6) continue;   // no black key after E or B
            const int note = low + i / 7 * 12 + whiteSteps[step] + 1;
            const juce::Rectangle<float> key(area.getX() + width * static_cast<float>(i + 1) - width * 0.3f, area.getY(), width * 0.6f, area.getHeight() * 0.62f);
            g.setColour(held(note) ? ui::colours::accent.darker(0.2f) : juce::Colour(0xff17191d));
            g.fillRect(key);
        }
    }
    void resized() override {
        auto area = getLocalBounds().reduced(10);
        heading.setBounds(area.removeFromTop(22));
        notes.setBounds(area.removeFromTop(20));
        keyboard = area.removeFromTop(58);
        area.removeFromTop(8);
        auto labels = area.removeFromTop(18), boxes = area.removeFromTop(26);
        const int third = labels.getWidth() / 3;
        for (auto* pair : {&voicingLabel, &inversionLabel, &bassLabel}) pair->setBounds(labels.removeFromLeft(third));
        for (auto* box : {&voicing, &inversion, &bass}) box->setBounds(boxes.removeFromLeft(third).reduced(2, 0));
        area.removeFromTop(8);
        auto buttons = area.removeFromTop(26);
        apply.setBounds(buttons.removeFromRight(90));
        buttons.removeFromRight(8);
        hear.setBounds(buttons.removeFromRight(90));
    }

private:
    void read() {
        chord.shape.voicing = static_cast<ChordVoicing>(juce::jlimit(0, chordVoicingCount - 1, voicing.getSelectedId() - 1));
        chord.shape.inversion = juce::jmax(0, inversion.getSelectedId() - 1);
        chord.shape.bass = juce::jlimit(-1, 11, bass.getSelectedId() - 2);
        name = timeline::chordText(chord);
        heading.setText(juce::String(name), juce::dontSendNotification);
        notes.setText(noteNames(), juce::dontSendNotification);
        repaint();
    }
    void play() {
        release();
        sounding = pitches();
        if (onNote) for (std::size_t i = 0; i < sounding.count; ++i) onNote(sounding.values[i], 0.7f);
        startTimer(900);
    }
    void release() {
        stopTimer();
        if (onNote) for (std::size_t i = 0; i < sounding.count; ++i) onNote(sounding.values[i], 0.0f);
        sounding = {};
    }
    void timerCallback() override { release(); }

    timeline::SongChord chord;
    std::string name;
    ChordPitches sounding;
    juce::Rectangle<int> keyboard;
    juce::Label heading, notes, voicingLabel, inversionLabel, bassLabel;
    juce::ComboBox voicing, inversion, bass;
    juce::TextButton hear{"Hear"}, apply{"Apply"};
};

} // namespace alien
