#pragma once
// The clip editor's step grid: sixteen sixteenth steps drawn on pitch rows beside a keyboard, with a velocity lane
// below. It edits a StepSource: the open clip's notes (ClipEditorView.h) or the project's one-bar step loop, where
// every edit is a SetStepOn, SetStepPitch or SetStepVelocity command. A drag is one Undo step.
#include "AccessibleCanvas.h"
#include "CommandEngine.h"
#include "NoteLabel.h"
#include "PianoRollScale.h"
#include "ProjectController.h"
#include "StudioWidgets.h"
#include <cmath>
#include <functional>
#include <vector>

namespace alien {

struct StepNote { int pitch{}; int velocity{}; double length{1.0}; };   // velocity 1-127, length in steps

// What the step grid shows and edits. `step` is 0-15. A gesture is one drag or key press; it ends with endGesture.
class StepSource {
public:
    virtual ~StepSource() = default;
    virtual int editableSteps() const { return 16; }   // fewer where the clip's loop ends inside the bar
    virtual std::vector<StepNote> notes(int step) const = 0;   // the notes starting on the step, lowest first
    virtual bool draw(int step, int pitch, const juce::String& gesture) = 0;
    virtual bool erase(int step, const juce::String& gesture) = 0;   // every note starting on the step
    virtual bool eraseNote(int step, int pitch, const juce::String& gesture) = 0;
    virtual bool transpose(int step, int from, int to, const juce::String& gesture) = 0;
    virtual bool setVelocity(int step, int velocity, const juce::String& gesture) = 0;
    virtual void endGesture() {}
};

// The project's step loop: at most one note on each of its sixteen steps.
class StepLoopSource final : public StepSource {
public:
    explicit StepLoopSource(ProjectController& projectController) : controller(projectController) {}
    std::vector<StepNote> notes(int step) const override {
        const auto i = static_cast<std::size_t>(step);
        const auto& steps = controller.document().steps;
        if (!steps.on[i]) return {};
        return {{steps.pitch[i], steps.velocity[i], 1.0}};
    }
    bool draw(int step, int pitch, const juce::String& gesture) override {
        return apply({command::Command{command::SetStepPitch{step, pitch}}, command::Command{command::SetStepOn{step, true}}}, "Draw notes", gesture);
    }
    bool erase(int step, const juce::String& gesture) override { return apply({command::Command{command::SetStepOn{step, false}}}, "Erase notes", gesture); }
    bool eraseNote(int step, int, const juce::String& gesture) override { return erase(step, gesture); }
    bool transpose(int step, int, int to, const juce::String& gesture) override {
        return apply({command::Command{command::SetStepPitch{step, to}}}, "Change step pitch", gesture);
    }
    // Steps that are off have no velocity to see, so they are left alone.
    bool setVelocity(int step, int velocity, const juce::String& gesture) override {
        if (!controller.document().steps.on[static_cast<std::size_t>(step)]) return false;
        return apply({command::Command{command::SetStepVelocity{step, velocity}}}, "Change step velocity", gesture);
    }

private:
    // Commands of one stroke merge into one Undo step; a key press stands alone.
    bool apply(const std::vector<command::Command>& commands, const juce::String& label, const juce::String& gesture) {
        return command::CommandEngine(controller).batch(commands, label, gesture, gesture.startsWith("step-stroke-")).changed;
    }
    ProjectController& controller;
};

class StepNoteGrid final : public juce::Component, public juce::TooltipClient, public ui::AccessibleCanvas, private juce::Timer {
public:
    static constexpr int stepCount = 16, keyWidth = 56, rulerHeight = 20, laneHeight = 84, laneGap = 8;
    static constexpr int minRow = 14, maxRow = 22, defaultVelocity = 102;

    std::function<void(int pitch, float velocity)> onAudition;   // velocity 0 releases the note
    std::function<void()> onScrolled;                            // the visible pitches changed

    explicit StepNoteGrid(ProjectController& projectController) : controller(projectController), loopSource(projectController) {
        setName("Step note grid");
        describeCanvas(*this, "Step note grid", "Arrows move the cursor, Enter adds or removes a note, Shift with Up or Down changes its pitch.");
        setWantsKeyboardFocus(true);
    }

    // ---- geometry (public so the view and the tests share it) ---------------------
    // nullptr goes back to the project's step loop.
    void setSource(StepSource* replacement) {
        auto* next = replacement != nullptr ? replacement : &loopSource;
        if (next == source) return;
        cancelGesture();
        source = next;
        refresh();
        showNotes();
    }
    bool editsLoop() const noexcept { return source == &loopSource; }

    int visiblePitches() const { return juce::jlimit(1, 128, noteAreaHeight() / rowHeight()); }
    int lowestPitch() const noexcept { return lowest; }
    void setLowestPitch(int pitch) {
        pitch = juce::jlimit(0, 128 - visiblePitches(), pitch);
        if (pitch == lowest) return;
        lowest = pitch;
        repaint();
        if (onScrolled) onScrolled();
    }
    juce::Rectangle<int> cellBounds(int step, int pitch) const {
        return {stepLeft(step), rulerHeight + (lowest + visiblePitches() - 1 - pitch) * rowHeight(), stepWidth(), rowHeight()};
    }
    juce::Rectangle<int> velocityBounds(int step) const { return {stepLeft(step), getHeight() - laneHeight, stepWidth(), laneHeight}; }
    juce::Rectangle<int> keyBounds(int pitch) const { return cellBounds(0, pitch).withX(0).withWidth(keyWidth); }

    int cursorStep() const noexcept { return cursor; }
    int cursorPitch() const noexcept { return cursorRow; }
    bool snapsToKey() const noexcept { return snap; }
    void setSnap(bool shouldSnap) { snap = shouldSnap; repaint(); }

    void setPlayhead(int step) {
        if (step == playhead) return;
        const int previous = playhead;
        playhead = step;
        // Only the column the playhead left and the one it entered change.
        for (const int s : {previous, playhead})
            if (s >= 0 && s < stepCount) repaint(stepLeft(s), 0, stepWidth() + 1, getHeight());
    }

    // Re-reads the document. Scrolls to the notes when none of them is in view.
    void refresh() {
        cursor = juce::jlimit(0, editableSteps() - 1, cursor);
        if (drag == Drag::none && !anyNoteVisible()) showNotes();
        describeCursor();
        repaint();
    }

    void resized() override {
        lowest = juce::jlimit(0, 128 - visiblePitches(), lowest);
        if (!positioned && noteAreaHeight() >= rowHeight()) {
            positioned = true;
            showNotes();
        }
        if (onScrolled) onScrolled();
    }

    // ---- painting ----------------------------------------------------------------
    void paint(juce::Graphics& g) override {
        namespace col = ui::colours;
        const auto& key = controller.document().musicalScale;
        const int rows = visiblePitches(), rowH = rowHeight(), width = stepWidth();
        const int bottom = rulerHeight + rows * rowH, right = stepLeft(stepCount);
        g.fillAll(col::surface);

        for (int pitch = lowest; pitch < lowest + rows; ++pitch) {
            const auto row = cellBounds(0, pitch).withRight(right);
            g.setColour(isBlackKey(pitch) ? col::inset : col::raised);
            g.fillRect(row);
            if (key.defined && isPitchInScale(pitch, scaleSettings())) {
                g.setColour(col::accent.withAlpha(pitch % 12 == key.rootPitchClass ? 0.16f : 0.07f));
                g.fillRect(row);
            }
            g.setColour(pitch % 12 == 0 ? col::lineStrong : col::line.withAlpha(0.5f));
            g.fillRect(row.getX(), row.getBottom() - 1, row.getWidth(), 1);

            const auto keyRect = keyBounds(pitch);
            const bool black = isBlackKey(pitch), sounding = pitch == held;
            g.setColour(sounding ? col::accent : black ? col::inset : col::text.withAlpha(0.88f));
            g.fillRect(keyRect.withTrimmedBottom(1).withWidth(black ? keyWidth * 2 / 3 : keyWidth - 2));
            if (pitch % 12 == 0) {
                g.setColour(sounding ? col::accentInk : col::surface);
                g.setFont(ui::font(11.0f, true));
                g.drawText(noteName(pitch), keyRect.withTrimmedRight(6), juce::Justification::centredRight, false);
            }
        }

        for (int s = 0; s <= stepCount; ++s) {
            g.setColour(s % 4 == 0 ? col::lineStrong : col::line);
            g.fillRect(stepLeft(s), rulerHeight, 1, bottom - rulerHeight);
        }
        g.setFont(ui::monoFont(11.0f));
        for (int s = 0; s < stepCount; ++s) {
            const juce::Rectangle<int> header(stepLeft(s), 0, width, rulerHeight - 4);
            g.setColour(s % 4 == 0 ? col::textDim : col::textFaint);
            g.drawText(juce::String(s + 1), header, juce::Justification::centred, false);
            if (s == playhead) {
                g.setColour(col::warning);
                g.fillRect(stepLeft(s) + 1, rulerHeight - 4, width - 1, 3);
                g.setColour(col::warning.withAlpha(0.10f));
                g.fillRect(stepLeft(s), rulerHeight, width, bottom - rulerHeight);
            }
        }

        {
            juce::Graphics::ScopedSaveState state(g);
            g.reduceClipRegion(keyWidth, rulerHeight, right - keyWidth, bottom - rulerHeight);
            for (int s = 0; s < editableSteps(); ++s) {
                for (const auto& n : source->notes(s)) {
                    const int span = juce::jlimit(1, stepCount - s, static_cast<int>(std::ceil(n.length - 1e-9)));
                    const auto note = cellBounds(s, n.pitch).withWidth(width * span).toFloat().reduced(1.5f, 1.0f);
                    const auto chosen = ui::noteColourFor(n.pitch);
                    const auto fill = chosen.value_or(col::accent);
                    g.setColour(fill.withAlpha(0.45f + 0.55f * static_cast<float>(n.velocity) / 127.0f));
                    g.fillRoundedRectangle(note, 3.0f);
                    g.setColour(fill);
                    g.drawRoundedRectangle(note, 3.0f, 1.0f);
                    bool followed = false;
                    if (s + span < stepCount)
                        for (const auto& next : source->notes(s + span)) followed = followed || next.pitch == n.pitch;
                    const float freeRight = static_cast<float>(followed ? stepLeft(s + span) : right);
                    if (const auto label = layoutNoteLabel(note, freeRight, noteName(n.pitch)))
                        drawNoteLabel(g, *label, !label->inside ? col::text : chosen ? noteInk(fill) : col::accentInk);
                }
            }
            // Steps past the end of the clip's loop.
            if (editableSteps() < stepCount) {
                g.setColour(col::surface.withAlpha(0.75f));
                g.fillRect(stepLeft(editableSteps()) + 1, rulerHeight, right - stepLeft(editableSteps()) - 1, bottom - rulerHeight);
            }
            if (hasKeyboardFocus(true)) {
                g.setColour(col::text);
                g.drawRoundedRectangle(cellBounds(cursor, cursorRow).toFloat().reduced(0.5f), 3.0f, 1.6f);
            }
        }

        const int laneTop = getHeight() - laneHeight;
        g.setColour(col::inset);
        g.fillRect(keyWidth, laneTop, right - keyWidth, laneHeight);
        ui::drawCaption(g, "Vel", juce::Rectangle<int>(20, laneTop, keyWidth - 22, 16));
        for (int s = 0; s < stepCount; ++s) {
            const auto lane = velocityBounds(s);
            g.setColour(s % 4 == 0 ? col::lineStrong : col::line);
            g.fillRect(lane.getX(), laneTop, 1, laneHeight);
            const auto there = s < editableSteps() ? source->notes(s) : std::vector<StepNote>{};
            if (there.empty()) continue;
            const int velocity = there.front().velocity;
            const int height = juce::jmax(2, juce::roundToInt((laneHeight - 2) * velocity / 127.0));
            g.setColour(col::accent.withAlpha(0.75f));
            g.fillRect(lane.getX() + 4, lane.getBottom() - height, lane.getWidth() - 7, height);
            if (s == hoverStep) {
                g.setColour(col::text);
                g.setFont(ui::monoFont(11.0f, true));
                g.drawText(juce::String(velocity), lane.withHeight(16), juce::Justification::centred, false);
            }
        }
    }

    // ---- mouse -------------------------------------------------------------------
    void mouseDown(const juce::MouseEvent& e) override {
        grabKeyboardFocus();
        stopTimer();
        release();
        drag = Drag::none;
        const auto point = e.getPosition();
        const bool erase = e.mods.isPopupMenu();
        strokeKey = "step-stroke-" + juce::String(++strokeCounter);
        if (point.x < keyWidth) {
            if (inNoteArea(point) && !erase) { drag = Drag::keys; hear(pitchAtY(point.y), defaultVelocity); }
            return;
        }
        const int step = stepAtX(point.x);
        if (step >= editableSteps()) return;
        if (point.y >= getHeight() - laneHeight) {
            lastStep = step;
            if (erase) { drag = Drag::resetVelocity; setVelocity(step, defaultVelocity); return; }
            drag = Drag::lane;
            lastValue = velocityAtY(point.y);
            setVelocity(step, lastValue);
            return;
        }
        if (!inNoteArea(point)) return;
        const int pitch = snapped(pitchAtY(point.y));
        cursor = step;
        cursorRow = pitch;
        describeCursor();
        startY = point.y;
        lastStep = step;
        lastValue = pitch;
        if (erase) { drag = Drag::erase; eraseStep(step); return; }
        const auto there = source->notes(step);
        if (e.mods.isShiftDown() || e.mods.isAltDown()) {
            if (there.empty()) return;
            const auto note = noteAt(there, pitchAtY(point.y));
            drag = e.mods.isShiftDown() ? Drag::transpose : Drag::velocity;
            startValue = drag == Drag::transpose ? note.pitch : note.velocity;
            dragPitch = note.pitch;
            if (drag == Drag::transpose) hear(note.pitch, note.velocity);
            return;
        }
        if (hasNote(there, pitch)) { drag = Drag::erase; source->eraseNote(step, pitch, strokeKey); repaint(); return; }
        drag = Drag::draw;
        drawNote(step, pitch);
        hear(pitch, velocityOf(step, pitch));
        repaint();
    }

    void mouseDrag(const juce::MouseEvent& e) override {
        const auto point = e.getPosition();
        const int step = juce::jmin(stepAtX(point.x), editableSteps() - 1);
        hoverStep = step;
        switch (drag) {
        case Drag::none: return;
        case Drag::keys: hear(pitchAtY(point.y), defaultVelocity); break;
        case Drag::draw: {
            const int pitch = snapped(pitchAtY(point.y));
            walk(step, pitch, [this](int s, int value) { drawNote(s, snapped(value)); });
            cursor = step;
            cursorRow = pitch;
            hear(pitch, velocityOf(step, pitch));
            break;
        }
        case Drag::erase: walk(step, 0, [this](int s, int) { eraseStep(s); }); break;
        case Drag::resetVelocity: walk(step, 0, [this](int s, int) { setVelocity(s, defaultVelocity); }); break;
        case Drag::lane: walk(step, velocityAtY(point.y), [this](int s, int value) { setVelocity(s, value); }); break;
        case Drag::velocity:
            hoverStep = lastStep;
            setVelocity(lastStep, juce::jlimit(1, 127, startValue - (point.y - startY)));
            break;
        case Drag::transpose: {
            const int moved = juce::roundToInt(static_cast<double>(startY - point.y) / rowHeight());
            const int pitch = snapped(juce::jlimit(0, 127, startValue + moved), moved > 0 ? 1 : moved < 0 ? -1 : 0);
            if (pitch != dragPitch && source->transpose(lastStep, dragPitch, pitch, strokeKey)) dragPitch = pitch;
            cursorRow = dragPitch;
            hear(dragPitch, velocityOf(lastStep, dragPitch));
            break;
        }
        }
        describeCursor();
        repaint();
    }

    void mouseUp(const juce::MouseEvent&) override {
        cancelGesture();
        release();
        repaint();
    }
    void mouseMove(const juce::MouseEvent& e) override {
        hover = e.getPosition();
        const int step = hover.x >= keyWidth ? stepAtX(hover.x) : -1;
        if (step != hoverStep) { hoverStep = step; repaint(); }
    }
    void mouseExit(const juce::MouseEvent&) override {
        hover = {-1, -1};
        hoverStep = -1;
        repaint();
    }
    void mouseWheelMove(const juce::MouseEvent&, const juce::MouseWheelDetails& wheel) override {
        if (wheel.deltaY == 0.0f) return;
        int rows = juce::roundToInt(wheel.deltaY * 8.0f);
        if (rows == 0) rows = wheel.deltaY > 0.0f ? 1 : -1;
        setLowestPitch(lowest + rows);
        summaryMayHaveChanged(*this);
    }

    // ---- screen readers (UISCALE-03) -----------------------------------------------
    std::unique_ptr<juce::AccessibilityHandler> createAccessibilityHandler() override { return makeCanvasHandler(*this); }
    // "Step 3, C4, plays E4 at velocity 102" or "Step 3, C4, off": the cursor and what its step plays.
    juce::String accessibleSummary() const override {
        const auto there = source->notes(cursor);
        return "Step " + juce::String(cursor + 1) + ", " + noteName(cursorRow) + ", "
             + (there.empty() ? juce::String("off") : "plays " + describeNotes(there));
    }
    juce::String accessibleTransientDetail() const override {
        return playhead >= 0 && playhead < stepCount ? "Playing step " + juce::String(playhead + 1) : juce::String();
    }

    // ---- keyboard ----------------------------------------------------------------
    bool keyPressed(const juce::KeyPress& key) override {
        const auto mods = key.getModifiers();
        if (mods.isCommandDown() || mods.isAltDown()) return false;
        const int code = key.getKeyCode();
        const auto there = source->notes(cursor);
        if (code == juce::KeyPress::leftKey || code == juce::KeyPress::rightKey) {
            cursor = juce::jlimit(0, editableSteps() - 1, cursor + (code == juce::KeyPress::leftKey ? -1 : 1));
        } else if (code == juce::KeyPress::upKey || code == juce::KeyPress::downKey) {
            const int direction = code == juce::KeyPress::upKey ? 1 : -1;
            if (mods.isShiftDown() && !there.empty()) {
                const auto note = noteAt(there, cursorRow);
                const int pitch = snapped(juce::jlimit(0, 127, note.pitch + direction), direction);
                if (pitch != note.pitch && source->transpose(cursor, note.pitch, pitch, "step-key-" + juce::String(cursor))) {
                    pulse(pitch, note.velocity);
                    cursorRow = pitch;
                } else cursorRow = note.pitch;
                source->endGesture();
            } else {
                cursorRow = snapped(juce::jlimit(0, 127, cursorRow + direction), direction);
                pulse(cursorRow, defaultVelocity);
            }
        } else if (code == juce::KeyPress::pageUpKey || code == juce::KeyPress::pageDownKey) {
            cursorRow = snapped(juce::jlimit(0, 127, cursorRow + (code == juce::KeyPress::pageUpKey ? 12 : -12)));
        } else if (code == juce::KeyPress::returnKey) {
            if (hasNote(there, cursorRow)) source->eraseNote(cursor, cursorRow, {});
            else {
                const int pitch = snapped(cursorRow);
                if (source->draw(cursor, pitch, {})) pulse(pitch, velocityOf(cursor, pitch));
            }
            source->endGesture();
        } else if (code == juce::KeyPress::deleteKey || code == juce::KeyPress::backspaceKey) {
            source->erase(cursor, {});
            source->endGesture();
        } else {
            return false;
        }
        showCursor();
        describeCursor();
        repaint();
        return true;
    }

    void focusGained(FocusChangeType) override { repaint(); }
    void focusLost(FocusChangeType) override { stopTimer(); release(); repaint(); }
    void visibilityChanged() override { if (!isVisible()) { stopTimer(); release(); cancelGesture(); } }

    juce::String getTooltip() override {
        if (hover.x < 0) return {};
        if (hover.x < keyWidth) return "Click a key to hear it; the wheel scrolls the notes";
        if (hover.y >= getHeight() - laneHeight) return "Drag to draw velocities; right-click resets one";
        const int step = stepAtX(hover.x);
        if (step >= editableSteps()) return "Past the end of the clip's loop";
        const auto there = source->notes(step);
        if (inNoteArea(hover) && hasNote(there, pitchAtY(hover.y))) {
            const auto note = noteAt(there, pitchAtY(hover.y));
            return "Step " + juce::String(step + 1) + ": " + noteName(note.pitch) + ", velocity " + juce::String(note.velocity)
                   + ". Click to erase, Shift-drag for pitch, Alt-drag for velocity.";
        }
        return "Drag to draw notes, right-drag to erase. Shift-drag changes pitch, Alt-drag velocity.";
    }

private:
    enum class Drag { none, keys, draw, erase, transpose, velocity, lane, resetVelocity };

    static juce::String noteName(int pitch) { return juce::MidiMessage::getMidiNoteName(pitch, true, true, 4); }
    static bool isBlackKey(int pitch) { return juce::MidiMessage::isMidiNoteBlack(pitch); }

    int noteAreaHeight() const { return juce::jmax(0, getHeight() - rulerHeight - laneGap - laneHeight); }
    int rowHeight() const { return juce::jlimit(minRow, maxRow, noteAreaHeight() / 25); }
    int stepWidth() const { return juce::jmax(1, (getWidth() - keyWidth - 1) / stepCount); }
    int stepLeft(int step) const { return keyWidth + step * stepWidth(); }
    int stepAtX(int x) const { return juce::jlimit(0, stepCount - 1, (x - keyWidth) / stepWidth()); }
    bool inNoteArea(juce::Point<int> p) const { return p.y >= rulerHeight && p.y < rulerHeight + visiblePitches() * rowHeight(); }
    int pitchAtY(int y) const {
        return juce::jlimit(0, 127, lowest + visiblePitches() - 1 - static_cast<int>(std::floor(static_cast<double>(y - rulerHeight) / rowHeight())));
    }
    int velocityAtY(int y) const {
        const double t = 1.0 - juce::jlimit(0.0, 1.0, static_cast<double>(y - (getHeight() - laneHeight)) / laneHeight);
        return 1 + juce::roundToInt(t * 126.0);
    }

    ScaleSettings scaleSettings() const {
        const auto& key = controller.document().musicalScale;
        return {key.rootPitchClass, key.type, false, true};
    }
    // The pitch a pointer or key lands on: the nearest note of the project key while Snap to key is on.
    int snapped(int pitch, int direction = 0) const {
        if (!snap || !controller.document().musicalScale.defined) return pitch;
        return snapPitchToScale(pitch, scaleSettings(), direction);
    }

    int editableSteps() const { return juce::jlimit(1, stepCount, source->editableSteps()); }
    static bool hasNote(const std::vector<StepNote>& notes, int pitch) {
        for (const auto& n : notes) if (n.pitch == pitch) return true;
        return false;
    }
    // The note on that row, or the step's lowest one. `notes` is not empty.
    static StepNote noteAt(const std::vector<StepNote>& notes, int pitch) {
        for (const auto& n : notes) if (n.pitch == pitch) return n;
        return notes.front();
    }
    int velocityOf(int step, int pitch) const {
        const auto there = source->notes(step);
        return there.empty() ? defaultVelocity : noteAt(there, pitch).velocity;
    }
    static juce::String describeNotes(const std::vector<StepNote>& notes) {
        juce::String text;
        for (const auto& n : notes) text << (text.isEmpty() ? "" : ", ") << noteName(n.pitch) << " at velocity " << n.velocity;
        return text;
    }
    void drawNote(int step, int pitch) { source->draw(step, pitch, strokeKey); }
    void eraseStep(int step) { source->erase(step, strokeKey); }
    void setVelocity(int step, int velocity) { source->setVelocity(step, velocity, strokeKey); }
    void cancelGesture() {
        if (drag != Drag::none && drag != Drag::keys) source->endGesture();
        drag = Drag::none;
    }

    // Every step from the last one to `step`, with the value running in a straight line, so a quick drag leaves no gaps.
    template <class Visit>
    void walk(int step, int value, Visit&& visit) {
        const int count = std::abs(step - lastStep);
        if (count == 0) visit(step, value);
        for (int n = 1; n <= count; ++n)
            visit(lastStep + (step > lastStep ? n : -n), lastValue + juce::roundToInt(static_cast<double>(value - lastValue) * n / count));
        lastStep = step;
        lastValue = value;
    }

    void hear(int pitch, int velocity) {
        if (pitch == held) return;
        release();
        held = pitch;
        if (onAudition) onAudition(pitch, static_cast<float>(velocity) / 127.0f);
        repaint();
    }
    // A short note for a key press, which has no release of its own.
    void pulse(int pitch, int velocity) {
        release();
        hear(pitch, velocity);
        startTimer(180);
    }
    void release() {
        const int note = held;
        held = -1;
        if (note >= 0 && onAudition) onAudition(note, 0.0f);
        if (note >= 0) repaint();
    }
    void timerCallback() override { stopTimer(); release(); }

    bool anyNoteVisible() const {
        bool any = false;
        for (int i = 0; i < editableSteps(); ++i)
            for (const auto& n : source->notes(i)) {
                any = true;
                if (n.pitch >= lowest && n.pitch < lowest + visiblePitches()) return true;
            }
        return !any;
    }
    // Centres the notes and puts the cursor on the first one.
    void showNotes() {
        int low = 127, high = 0, first = -1, firstPitch = 0;
        for (int i = 0; i < editableSteps(); ++i)
            for (const auto& n : source->notes(i)) {
                if (first < 0) { first = i; firstPitch = n.pitch; }
                low = juce::jmin(low, n.pitch);
                high = juce::jmax(high, n.pitch);
            }
        cursor = juce::jmax(0, first);
        // An empty step loop keeps its stored pitch; an empty clip starts at middle C.
        cursorRow = first >= 0 ? firstPitch : editsLoop() ? controller.document().steps.pitch[0] : 60;
        const int middle = first < 0 ? cursorRow : (low + high) / 2;
        setLowestPitch(middle - visiblePitches() / 2);
    }
    void showCursor() {
        if (cursorRow < lowest) setLowestPitch(cursorRow);
        else if (cursorRow >= lowest + visiblePitches()) setLowestPitch(cursorRow - visiblePitches() + 1);
    }
    void describeCursor() {
        const auto there = source->notes(cursor);
        setDescription("Step " + juce::String(cursor + 1) + ", " + noteName(cursorRow) + ". "
                       + (there.empty() ? juce::String("Off") : "Plays " + describeNotes(there))
                       + ". Arrows move, Enter adds or removes, Shift with Up or Down changes pitch.");
        summaryMayHaveChanged(*this);
    }

    ProjectController& controller;
    StepLoopSource loopSource;
    StepSource* source{&loopSource};
    Drag drag{Drag::none};
    juce::String strokeKey;
    juce::Point<int> hover{-1, -1};
    int strokeCounter{}, lastStep{}, lastValue{}, startY{}, startValue{}, dragPitch{};
    int lowest{45}, cursor{}, cursorRow{57}, playhead{-1}, hoverStep{-1}, held{-1};
    bool snap{true}, positioned{};
};

} // namespace alien
