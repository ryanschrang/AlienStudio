#pragma once
#include "ProjectController.h"
#include "presets/PresetNames.h"
#include "StepNoteGrid.h"
#include "StudioWidgets.h"
#include "SynthEngine.h"

namespace alien {

// Step entry: a hint line, Snap to key and the note grid with its scroll bar. ClipEditorView hosts it.
class StepSequencerView final : public juce::Component, public ProjectChangeListener, private juce::ScrollBar::Listener {
public:
    explicit StepSequencerView(ProjectController& projectController) : controller(projectController) {
        namespace col = ui::colours;
        addAndMakeVisible(stepHelp);
        stepHelp.setText("Drag to draw notes, right-drag to erase. Shift-drag changes pitch, Alt-drag velocity. Arrows and Enter work too.",
                         juce::dontSendNotification);
        stepHelp.setFont(ui::font(12.5f));
        stepHelp.setColour(juce::Label::textColourId, col::textFaint);
        stepHelp.setMinimumHorizontalScale(0.8f);
        addAndMakeVisible(snapButton);
        snapButton.setButtonText("Snap to key");
        snapButton.setName("Snap step notes to the project key");
        snapButton.setClickingTogglesState(true);
        snapButton.setToggleState(true, juce::dontSendNotification);
        snapButton.setColour(juce::TextButton::buttonOnColourId, col::accent);
        snapButton.setColour(juce::TextButton::textColourOnId, col::accentInk);
        snapButton.onClick = [this] { grid.setSnap(snapButton.getToggleState()); };
        addAndMakeVisible(grid);
        addAndMakeVisible(scrollBar);
        scrollBar.setRangeLimits(0.0, 128.0, juce::dontSendNotification);
        scrollBar.setAutoHide(false);
        scrollBar.addListener(this);
        grid.onScrolled = [this] { syncScrollBar(); };
        refresh();
        controller.addChangeListener(this);
    }
    ~StepSequencerView() override { controller.removeChangeListener(this); scrollBar.removeListener(this); }

    // UISCALE-07: re-read after another project is loaded, or after undo or redo put back the steps, the
    // project key (Snap to key) or the sound. An edit drawn in the grid is not answered here: the grid
    // already shows it.
    void projectChanged(ChangeSet changes) override {
        const bool put = changes.has(Change::restored) && changes.any(Change::steps | Change::settings | Change::devices);
        if (put || changes.has(Change::projectLoaded)) refresh();
    }

    StepNoteGrid& noteGrid() noexcept { return grid; }

    // Re-read everything from the document.
    void refresh() {
        const bool keyed = controller.document().musicalScale.defined;
        snapButton.setEnabled(keyed);
        snapButton.setTooltip(keyed ? "Keep new and moved notes in the project key set in Piano Roll > Scale"
                                    : "Set a project key in Piano Roll > Scale to snap notes to it");
        grid.refresh();
        repaint();
    }
    void visibilityChanged() override { if (isShowing()) refresh(); }

    void setPlayhead(int step) { grid.setPlayhead(step); }

    juce::String subtitle() const {
        return juce::String(juce::CharPointer_UTF8("16 steps  \xc2\xb7  1/16 notes  \xc2\xb7  ")) + presetName();
    }

    void resized() override {
        auto r = getLocalBounds().reduced(20, 16);
        auto top = r.removeFromTop(26);
        snapButton.setBounds(top.removeFromRight(110));
        top.removeFromRight(12);
        stepHelp.setBounds(top);
        r.removeFromTop(10);
        auto bar = r.removeFromRight(12);
        grid.setBounds(r);
        scrollBar.setBounds(bar.withTrimmedTop(StepNoteGrid::rulerHeight).withTrimmedBottom(StepNoteGrid::laneHeight + StepNoteGrid::laneGap));
        syncScrollBar();
    }

    void paint(juce::Graphics& g) override { g.fillAll(ui::colours::surface); }

private:
    juce::String presetName() const {
        const int index = juce::jlimit(0, static_cast<int>(presetNames.size()) - 1, controller.document().livePreset);
        return preset_names::synthName(index);
    }
    // The bar runs top-down, so its start counts from the highest note.
    void syncScrollBar() {
        const int rows = grid.visiblePitches();
        scrollBar.setCurrentRange(128 - grid.lowestPitch() - rows, rows, juce::dontSendNotification);
    }
    void scrollBarMoved(juce::ScrollBar*, double start) override {
        grid.setLowestPitch(128 - juce::roundToInt(start) - grid.visiblePitches());
    }

    ProjectController& controller;
    juce::Label stepHelp;
    juce::TextButton snapButton;
    StepNoteGrid grid{controller};
    juce::ScrollBar scrollBar{true};
};

} // namespace alien
