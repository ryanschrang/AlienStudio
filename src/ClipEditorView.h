#pragma once
// REQ-38: one place to sequence. The clip editor shows the open clip as Notes (the piano roll) or as Steps (quick
// sixteenth-step entry over the same notes). A project that still holds a one-bar step loop, from the old Steps
// page, offers it as a second thing to step-edit; it plays on its own through the built-in synth, as it always did.
#include "PianoRollEditor.h"
#include "StepSequencerView.h"
#include "UiLocale.h"
#include <algorithm>
#include <cmath>

namespace alien {

// The open clip's notes, sixteen steps (one bar of sixteenths) at a time.
class ClipStepSource final : public StepSource {
public:
    explicit ClipStepSource(PianoRollEditor& pianoRoll) : editor(pianoRoll) {}
    static constexpr int stepsPerBar = StepNoteGrid::stepCount;
    int bars() const { return std::max(1, (editor.getPattern().loopSteps + stepsPerBar - 1) / stepsPerBar); }
    int bar() const { return std::clamp(shown, 0, bars() - 1); }
    void setBar(int index) { shown = std::clamp(index, 0, bars() - 1); }

    int editableSteps() const override { return std::clamp(editor.getPattern().loopSteps - bar() * stepsPerBar, 1, stepsPerBar); }
    std::vector<StepNote> notes(int step) const override {
        std::vector<StepNote> found;
        for (const auto& n : editor.getPattern().notes)
            if (startsOn(n, step)) found.push_back({n.pitch, velocityOf(n.velocity), n.lengthSteps});
        std::sort(found.begin(), found.end(), [](const StepNote& a, const StepNote& b) { return a.pitch < b.pitch; });
        return found;
    }
    // A step with one note moves it; an empty step, or one holding a chord, gains a note.
    bool draw(int step, int pitch, const juce::String&) override {
        return editor.editSteps([&](PianoRollPattern& pattern) {
            const auto there = idsOn(pattern, step);
            for (const auto id : there)
                if (pattern.find(id)->pitch == pitch) return false;
            if (there.size() == 1) return pattern.move(there.front(), pitch, pattern.find(there.front())->startStep);
            return pattern.add(pitch, start(step), 1.0, StepNoteGrid::defaultVelocity / 127.0f) != 0;
        });
    }
    bool erase(int step, const juce::String&) override {
        return editor.editSteps([&](PianoRollPattern& pattern) {
            bool changed = false;
            for (const auto id : idsOn(pattern, step)) changed = pattern.erase(id) || changed;
            return changed;
        });
    }
    bool eraseNote(int step, int pitch, const juce::String&) override {
        return editor.editSteps([&](PianoRollPattern& pattern) {
            bool changed = false;
            for (const auto id : idsOn(pattern, step))
                if (pattern.find(id)->pitch == pitch) changed = pattern.erase(id) || changed;
            return changed;
        });
    }
    bool transpose(int step, int from, int to, const juce::String&) override {
        return editor.editSteps([&](PianoRollPattern& pattern) {
            std::uint32_t moving = 0;
            for (const auto id : idsOn(pattern, step)) {
                const int pitch = pattern.find(id)->pitch;
                if (pitch == to) return false;   // the step already plays it
                if (pitch == from) moving = id;
            }
            return moving != 0 && pattern.move(moving, to, pattern.find(moving)->startStep);
        });
    }
    bool setVelocity(int step, int velocity, const juce::String&) override {
        return editor.editSteps([&](PianoRollPattern& pattern) {
            bool changed = false;
            for (const auto id : idsOn(pattern, step))
                if (velocityOf(pattern.find(id)->velocity) != velocity) changed = pattern.setVelocity(id, velocity / 127.0f) || changed;
            return changed;
        });
    }
    void endGesture() override { editor.endStepEdit(); }

private:
    static int velocityOf(float velocity) { return std::clamp(juce::roundToInt(velocity * 127.0f), 1, 127); }
    double start(int step) const { return bar() * stepsPerBar + step; }
    bool startsOn(const PianoRollNote& n, int step) const { return n.startStep >= start(step) && n.startStep < start(step) + 1.0; }
    std::vector<std::uint32_t> idsOn(const PianoRollPattern& pattern, int step) const {
        std::vector<std::uint32_t> ids;
        for (const auto& n : pattern.notes)
            if (startsOn(n, step)) ids.push_back(n.id);
        return ids;
    }
    PianoRollEditor& editor;
    int shown{};
};

class ClipEditorView final : public juce::Component, public ProjectChangeListener {
public:
    static constexpr int headerHeight = 34;

    std::function<void()> onTargetChanged;   // what plays, and the editor title, may have changed

    ClipEditorView(ProjectController& projectController, PianoRollEditor& editor)
        : controller(projectController), pianoRoll(editor), steps(projectController), clip(editor) {
        setName("Clip editor");
        for (auto* button : {&notesButton, &stepsButton, &clipButton, &loopButton}) {
            addAndMakeVisible(*button);
            button->setColour(juce::TextButton::buttonOnColourId, ui::colours::accent);
            button->setColour(juce::TextButton::textColourOnId, ui::colours::accentInk);
        }
        notesButton.onClick = [this] { showNotes(); };
        stepsButton.onClick = [this] { showSteps(); };
        clipButton.onClick = [this] { editLoop(false); };
        loopButton.onClick = [this] { editLoop(true); };
        previousBar.setButtonText("<");
        nextBar.setButtonText(">");
        previousBar.onClick = [this] { showBar(clip.bar() - 1); };
        nextBar.onClick = [this] { showBar(clip.bar() + 1); };
        addAndMakeVisible(previousBar);
        addAndMakeVisible(nextBar);
        addAndMakeVisible(barLabel);
        barLabel.setJustificationType(juce::Justification::centred);
        addAndMakeVisible(loopHint);
        loopHint.setFont(ui::font(ui::type::caption));
        loopHint.setColour(juce::Label::textColourId, ui::colours::warning);
        loopHint.setMinimumHorizontalScale(0.7f);
        addAndMakeVisible(pianoRoll);
        addChildComponent(steps);
        pianoRoll.onPatternChanged = [this] { if (stepsShown && !loopTarget) refreshClip(); };
        pianoRoll.onPlayheadChanged = [this](double step) { followPlayhead(step); };
        steps.noteGrid().setSource(&clip);
        applyLanguage();
        update();
        controller.addChangeListener(this);
    }
    ~ClipEditorView() override {
        controller.removeChangeListener(this);
        pianoRoll.onPatternChanged = nullptr;
        pianoRoll.onPlayheadChanged = nullptr;
    }

    StepSequencerView& stepView() noexcept { return steps; }
    bool showsSteps() const noexcept { return stepsShown; }
    // True while the step grid shows the project's step loop, which the engine then plays in place of the clip.
    bool editsLoop() const noexcept { return stepsShown && loopTarget; }
    bool hasLoop() const {
        const auto& on = controller.document().steps.on;
        return std::any_of(on.begin(), on.end(), [](bool b) { return b; });
    }
    int shownBar() const { return clip.bar(); }

    void showNotes() { show(false, false); }
    void showSteps() { show(true, loopTarget && hasLoop()); }
    void editLoop(bool loop) { show(true, loop); }
    // A clip was opened from elsewhere: it is what gets edited, from its first bar.
    void showClip() {
        clip.setBar(0);
        show(stepsShown, false);
    }
    void showBar(int index) {
        clip.setBar(index);
        steps.noteGrid().setPlayhead(-1);
        refreshClip();
    }

    void projectChanged(ChangeSet changes) override {
        if (changes.has(Change::projectLoaded)) { loopTarget = false; clip.setBar(0); apply(); }
        else if (changes.any(Change::steps)) update();
    }

    void applyLanguage() {
        using L = locale::Id;
        notesButton.setButtonText(locale::tr(L::clipEditorNotes));
        notesButton.setTooltip(locale::tr(L::clipEditorNotesTip));
        stepsButton.setButtonText(locale::tr(L::clipEditorSteps));
        stepsButton.setTooltip(locale::tr(L::clipEditorStepsTip));
        clipButton.setButtonText(locale::tr(L::stepsThisClip));
        loopButton.setButtonText(locale::tr(L::stepsLoop));
        loopButton.setTooltip(locale::tr(L::stepsLoopHint));
        loopHint.setText(locale::tr(L::stepsLoopHint), juce::dontSendNotification);
        loopHint.setTooltip(locale::tr(L::stepsLoopHint));
        previousBar.setTooltip(locale::tr(L::stepsPreviousBar));
        nextBar.setTooltip(locale::tr(L::stepsNextBar));
        update();
    }

    void resized() override {
        auto r = getLocalBounds();
        auto header = r.removeFromTop(headerHeight).reduced(20, 4);
        notesButton.setBounds(header.removeFromLeft(84));
        stepsButton.setBounds(header.removeFromLeft(84));
        header.removeFromLeft(24);
        if (clipButton.isVisible()) {
            clipButton.setBounds(header.removeFromLeft(108));
            loopButton.setBounds(header.removeFromLeft(108));
            header.removeFromLeft(24);
        }
        if (previousBar.isVisible()) {
            previousBar.setBounds(header.removeFromLeft(30));
            barLabel.setBounds(header.removeFromLeft(110));
            nextBar.setBounds(header.removeFromLeft(30));
        }
        loopHint.setBounds(header);
        pianoRoll.setBounds(r);
        steps.setBounds(r);
    }

    void paint(juce::Graphics& g) override { g.fillAll(ui::colours::surface); }

private:
    void show(bool asSteps, bool loop) {
        if (asSteps == stepsShown && loop == loopTarget) { refreshClip(); return; }
        pianoRoll.releaseAudition();
        stepsShown = asSteps;
        loopTarget = loop;
        apply();
        if (onTargetChanged) onTargetChanged();
    }
    void apply() {
        steps.noteGrid().setSource(loopTarget ? nullptr : &clip);
        steps.noteGrid().setPlayhead(-1);
        pianoRoll.setVisible(!stepsShown);
        steps.setVisible(stepsShown);
        update();
        if (stepsShown) steps.refresh();
    }
    void refreshClip() {
        update();
        if (stepsShown && !loopTarget) steps.refresh();
    }
    // Which header controls show, and their state.
    void update() {
        notesButton.setToggleState(!stepsShown, juce::dontSendNotification);
        stepsButton.setToggleState(stepsShown, juce::dontSendNotification);
        const bool targets = stepsShown && (hasLoop() || loopTarget);
        clipButton.setVisible(targets);
        loopButton.setVisible(targets);
        clipButton.setToggleState(!loopTarget, juce::dontSendNotification);
        loopButton.setToggleState(loopTarget, juce::dontSendNotification);
        const bool paged = stepsShown && !loopTarget && clip.bars() > 1;
        previousBar.setVisible(paged);
        barLabel.setVisible(paged);
        nextBar.setVisible(paged);
        previousBar.setEnabled(clip.bar() > 0);
        nextBar.setEnabled(clip.bar() + 1 < clip.bars());
        barLabel.setText(locale::tr(locale::Id::stepsBar) + " " + juce::String(clip.bar() + 1) + " / " + juce::String(clip.bars()),
                         juce::dontSendNotification);
        loopHint.setVisible(editsLoop());
        resized();
    }
    void followPlayhead(double rollStep) {
        if (!stepsShown || loopTarget) return;
        const int step = rollStep < 0 || !std::isfinite(rollStep) ? -1 : static_cast<int>(rollStep) - clip.bar() * ClipStepSource::stepsPerBar;
        steps.noteGrid().setPlayhead(step >= 0 && step < ClipStepSource::stepsPerBar ? step : -1);
    }

    ProjectController& controller;
    PianoRollEditor& pianoRoll;
    StepSequencerView steps;
    ClipStepSource clip;
    juce::TextButton notesButton, stepsButton, clipButton, loopButton, previousBar, nextBar;
    juce::Label barLabel, loopHint;
    bool stepsShown{}, loopTarget{};
};

} // namespace alien
