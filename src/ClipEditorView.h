#pragma once
// PARITY-39: the audio clip editor, one window for one Session audio clip: its waveform, a selection dragged over it,
// and cut, fade, gain, reverse and normalise (ClipEdit.h) on that selection, or on the whole clip when nothing is
// selected. The edits run on a copy, on a worker thread; the clip itself is not touched. Save hands the result to the
// owner, which makes a new clip of it. The mouse wheel zooms at the pointer; a sideways wheel (or Shift) scrolls.
#include "ClipEdit.h"
#include <juce_gui_basics/juce_gui_basics.h>
#include <functional>

namespace alien {

class ClipEditorView : public juce::Component {
public:
    explicit ClipEditorView(std::shared_ptr<const SessionAudioClip> input) : source(std::move(input)), shown(source) {
        for (auto* b : buttons()) addAndMakeVisible(*b);
        cut.setTooltip("Remove the selection and join what is left");
        fadeIn.setTooltip("Fade the selection in from silence");
        fadeOut.setTooltip("Fade the selection out to silence");
        gain.setTooltip("Apply the gain set on the slider to the selection");
        normalise.setTooltip("Raise or lower the selection so its highest sample is at -1 dBFS");
        cut.onClick = [this] { if (hasSelection()) add(clip_edit::Kind::cut); else say("Drag over the waveform to choose what to cut."); };
        fadeIn.onClick = [this] { add(clip_edit::Kind::fadeIn); };
        fadeOut.onClick = [this] { add(clip_edit::Kind::fadeOut); };
        gain.onClick = [this] { add(clip_edit::Kind::gain, gainDb.getValue()); };
        reverse.onClick = [this] { add(clip_edit::Kind::reverse); };
        normalise.onClick = [this] { add(clip_edit::Kind::normalise, normaliseDb); };
        undo.onClick = [this] {
            if (working_ || edits.empty()) return;
            auto next = edits; next.pop_back();
            render(std::move(next));
        };
        save.onClick = [this] { saveClip(); };
        gainDb.setSliderStyle(juce::Slider::LinearHorizontal);
        gainDb.setTextBoxStyle(juce::Slider::TextBoxRight, false, 70, 22);
        gainDb.setRange(-clip_edit::maxGainDb, clip_edit::maxGainDb, 0.1);
        gainDb.setValue(0.0, juce::dontSendNotification);
        gainDb.setDoubleClickReturnValue(true, 0.0);
        gainDb.setTextValueSuffix(" dB");
        gainDb.setName("Gain");
        addAndMakeVisible(gainDb);
        addAndMakeVisible(status);
        setSize(920, 420);
        viewLength = frames();
        showSelection();
        enable();
    }
    ~ClipEditorView() override { pool.removeAllJobs(true, 30000); }

    // Places the edited audio; returns why it could not, or nothing when it did (the window then closes).
    std::function<juce::String(std::shared_ptr<SessionAudioClip>)> onSave;

    const std::shared_ptr<const SessionAudioClip>& working() const noexcept { return shown; }
    bool busy() const noexcept { return working_; }
    std::size_t selectionStart() const noexcept { return selectedFrom; }
    std::size_t selectionEnd() const noexcept { return selectedTo; }
    void select(std::size_t from, std::size_t to) {
        selectedFrom = std::min(std::min(from, to), frames());
        selectedTo = std::min(std::max(from, to), frames());
        showSelection();
        repaint();
    }
    juce::Rectangle<int> waveArea() const { return getLocalBounds().reduced(8).withTrimmedTop(34).withTrimmedBottom(34); }

    juce::TextButton cut{"Cut"}, fadeIn{"Fade in"}, fadeOut{"Fade out"}, gain{"Apply gain"}, reverse{"Reverse"}, normalise{"Normalise"},
                     undo{"Undo edit"}, save{"Save as new clip"};
    juce::Slider gainDb;

    void resized() override {
        auto area = getLocalBounds().reduced(8);
        auto row = area.removeFromTop(28);
        const auto place = [&row](juce::Component& c, int width) { c.setBounds(row.removeFromLeft(width)); row.removeFromLeft(4); };
        place(cut, 56); place(fadeIn, 70); place(fadeOut, 76); place(reverse, 72); place(normalise, 86);
        save.setBounds(row.removeFromRight(130)); row.removeFromRight(4); undo.setBounds(row.removeFromRight(84));
        auto bottom = area.removeFromBottom(28);
        gain.setBounds(bottom.removeFromRight(100)); bottom.removeFromRight(4);
        gainDb.setBounds(bottom.removeFromRight(340));
        status.setBounds(bottom);
    }
    void paint(juce::Graphics& g) override {
        g.fillAll(getLookAndFeel().findColour(juce::ResizableWindow::backgroundColourId));
        const auto area = waveArea();
        g.setColour(juce::Colours::black.withAlpha(0.35f));
        g.fillRect(area);
        if (hasSelection()) {
            const int left = xAt(selectedFrom), right = xAt(selectedTo);
            g.setColour(juce::Colours::white.withAlpha(0.18f));
            g.fillRect(juce::Rectangle<int>::leftTopRightBottom(left, area.getY(), std::max(right, left + 1), area.getBottom()).getIntersection(area));
        }
        const int lanes = shown->channels, height = area.getHeight() / lanes;
        g.setColour(juce::Colours::lightgreen);
        for (int c = 0; c < lanes; ++c) {
            const float middle = static_cast<float>(area.getY() + c * height) + 0.5f * static_cast<float>(height), half = 0.48f * static_cast<float>(height);
            for (int x = 0; x < area.getWidth(); ++x) {
                const auto from = frameAt(area.getX() + x), to = std::min(frames(), std::max(from + 1, frameAt(area.getX() + x + 1)));
                if (from >= to) continue;
                float low = 1.0f, high = -1.0f;
                for (auto i = from; i < to; ++i) { const float s = shown->sampleAt(c, i); low = std::min(low, s); high = std::max(high, s); }
                g.drawVerticalLine(area.getX() + x, middle - half * std::clamp(high, -1.0f, 1.0f), middle - half * std::clamp(low, -1.0f, 1.0f) + 1.0f);
            }
        }
    }
    void mouseDown(const juce::MouseEvent& e) override {
        if (!waveArea().contains(e.getPosition())) return;
        anchor = frameAt(e.x);
        dragging = true;
        select(anchor, anchor);
    }
    void mouseDrag(const juce::MouseEvent& e) override { if (dragging) select(anchor, frameAt(e.x)); }
    void mouseUp(const juce::MouseEvent&) override { dragging = false; }
    void mouseWheelMove(const juce::MouseEvent& e, const juce::MouseWheelDetails& wheel) override {
        if (!waveArea().contains(e.getPosition())) return;
        const bool sideways = e.mods.isShiftDown() || std::abs(wheel.deltaX) > std::abs(wheel.deltaY);
        const auto at = frameAt(e.x);
        const double where = static_cast<double>(e.x - waveArea().getX()) / std::max(1, waveArea().getWidth());
        if (sideways) {
            const double delta = std::abs(wheel.deltaX) > std::abs(wheel.deltaY) ? wheel.deltaX : wheel.deltaY;
            scrollTo(static_cast<double>(viewFrom) - delta * static_cast<double>(viewLength));
        } else {
            const double length = static_cast<double>(viewLength) * std::pow(0.5, static_cast<double>(wheel.deltaY) * 2.0);
            viewLength = static_cast<std::size_t>(std::clamp(length, static_cast<double>(std::min<std::size_t>(64, frames())), static_cast<double>(frames())));
            scrollTo(static_cast<double>(at) - where * static_cast<double>(viewLength));
        }
        repaint();
    }

private:
    static constexpr double normaliseDb = -1.0;

    std::array<juce::TextButton*, 8> buttons() noexcept { return {&cut, &fadeIn, &fadeOut, &gain, &reverse, &normalise, &undo, &save}; }
    std::size_t frames() const noexcept { return shown->frames; }
    bool hasSelection() const noexcept { return selectedTo > selectedFrom; }
    std::size_t frameAt(int x) const noexcept {
        const auto area = waveArea();
        const double where = std::clamp(static_cast<double>(x - area.getX()) / std::max(1, area.getWidth()), 0.0, 1.0);
        return std::min(frames(), viewFrom + static_cast<std::size_t>(std::llround(where * static_cast<double>(viewLength))));
    }
    int xAt(std::size_t frame) const noexcept {
        const auto area = waveArea();
        return area.getX() + juce::roundToInt((static_cast<double>(frame) - static_cast<double>(viewFrom)) / static_cast<double>(std::max<std::size_t>(1, viewLength)) * area.getWidth());
    }
    void scrollTo(double from) noexcept {
        viewFrom = static_cast<std::size_t>(std::clamp(from, 0.0, static_cast<double>(frames() - viewLength)));
    }
    void say(const juce::String& text) { status.setText(text, juce::dontSendNotification); }
    void showSelection() {
        const double rate = shown->sampleRate;
        const auto seconds = [rate](std::size_t f) { return juce::String(static_cast<double>(f) / rate, 3) + " s"; };
        say(hasSelection() ? "Selected " + seconds(selectedFrom) + " to " + seconds(selectedTo) + " of " + seconds(frames())
                           : "Nothing selected: edits change the whole clip (" + seconds(frames()) + ").");
    }
    void enable() {
        for (auto* b : buttons()) b->setEnabled(!working_);
        undo.setEnabled(!working_ && !edits.empty());
        save.setEnabled(!working_ && !edits.empty());
    }
    void add(clip_edit::Kind kind, double db = 0.0) {
        if (working_) return;
        auto next = edits;
        next.push_back({kind, hasSelection() ? selectedFrom : 0, hasSelection() ? selectedTo : frames(), db});
        render(std::move(next));
    }
    void render(std::vector<clip_edit::Edit> next) {
        if (next.empty()) { rendered = {}; finish(source, std::move(next)); return; }
        working_ = true;
        enable();
        say("Rendering...");
        juce::Component::SafePointer<ClipEditorView> safe(this);
        pool.addJob([safe, input = source, next = std::move(next)]() mutable {
            auto result = clip_edit::apply(*input, next);
            juce::MessageManager::callAsync([safe, result = std::move(result), next = std::move(next)]() mutable {
                if (safe == nullptr) return;
                safe->working_ = false;
                if (!result) {
                    safe->enable();
                    safe->say("That edit cannot be made: silence cannot be normalised, and the whole clip cannot be cut away.");
                    return;
                }
                safe->rendered = result;
                safe->finish(std::move(result), std::move(next));
            });
        });
    }
    void finish(std::shared_ptr<const SessionAudioClip> audio, std::vector<clip_edit::Edit> next) {
        const bool lengthChanged = audio->frames != shown->frames;
        shown = std::move(audio);
        edits = std::move(next);
        if (lengthChanged) { selectedFrom = selectedTo = 0; viewFrom = 0; viewLength = frames(); }
        enable();
        showSelection();
        repaint();
    }
    void saveClip() {
        if (working_ || !rendered || !onSave) return;
        const auto error = onSave(rendered);
        if (error.isNotEmpty()) { say(error); return; }
        if (auto* window = findParentComponentOfClass<juce::DialogWindow>()) window->exitModalState(0);
    }

    std::shared_ptr<const SessionAudioClip> source, shown;
    std::shared_ptr<SessionAudioClip> rendered;   // `shown` when there are edits
    std::vector<clip_edit::Edit> edits;
    std::size_t selectedFrom{}, selectedTo{}, anchor{}, viewFrom{}, viewLength{};
    bool working_{}, dragging{};
    juce::Label status;
    juce::ThreadPool pool{1};   // last: its job ends before the members it posts back to go
};

} // namespace alien
