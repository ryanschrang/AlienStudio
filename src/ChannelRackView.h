#pragma once
#include "AccessibleCanvas.h"
#include "presets/PresetNames.h"
#include "ChannelMacroPanel.h"
// The Channel Rack screen: one row per sound, a grid of steps for the selected
// pattern, and a graph editor for velocity, pan, pitch and probability. It is
// modelled on FL Studio's rack, in layout and in look: a light, two small knobs
// (pan, volume) and a raised name button with a grip on every row, a small
// "selected" lamp, and raised step buttons in groups of four that light up in
// the channel's colour. Click or drag to paint steps, right-drag to erase, click
// a name to hear it.
// Changes go through controller operations and named commands, so undo, saving and the
// audio engine need nothing from this file.
#include "AudioImportFormats.h"
#include "ExternalFileDrop.h"
#include "MidiClipDrag.h"
#include "MidiClipExport.h"
#include "ProjectController.h"
#include "CommandEngine.h"
#include "KeyZoneEditor.h"
#include "RackGrooveImport.h"
#include "RackScale.h"
#include "StarterPack.h"
#include "StudioWidgets.h"
#include <functional>
#include <optional>

namespace alien {

class ChannelRackGrid final : public juce::Component, public juce::TooltipClient, public ui::AccessibleCanvas {
public:
    static constexpr int rulerHeight = 20, minCell = 15, maxCell = 44, minRow = 28, maxRow = 38;
    // Where the header's parts are centred (x) or start (nameLeft), in pixels from the left edge. The name column
    // can be resized (drag its right edge), so the parts after it move with it and the steps start after them.
    static constexpr int ledX = 17, panX = 48, volumeX = 82, nameLeft = 104;
    static constexpr int soloAfterName = 16, routeAfterName = 44, lampAfterName = 71, headerAfterName = 86;
    static constexpr int defaultHeaderWidth = nameLeft + rack::defaultNameColumn + headerAfterName;   // 308
    // The edge that resizes the name column takes clicks this many pixels either side of it.
    static constexpr int nameEdgeGrab = 3;
    // How far Shift-drag moves the pointer for one semitone (Alt-drag changes velocity by one a pixel).
    static constexpr int pixelsPerSemitone = 8;

    explicit ChannelRackGrid(ProjectController& projectController) : controller(projectController) {
        setName("Channel rack grid");
        describeCanvas(*this, "Channel rack grid", "Arrows move the step cursor, Enter toggles a step, Shift with Up or Down changes its pitch.");
        setWantsKeyboardFocus(true);
    }

    std::function<void()> onSelectionChanged;    // another channel was selected
    std::function<void()> onStructureChanged;    // channels were added, removed or moved
    std::function<void(const juce::String&)> onMessage;
    std::function<void(int)> onScrolled;         // horizontal scroll position changed
    std::function<void(int)> onScrolledY;        // vertical scroll position changed
    std::function<void(int)> onOpenPianoRoll;    // "Open in piano roll" was chosen for a channel
    // VST3 instruments a channel can be played by (T1-09): their names, then what gives channel `row` the one
    // at `index` in that list, and what opens a channel's instrument editor.
    std::function<juce::StringArray()> pluginInstruments;
    std::function<void(int row, int index)> onChoosePlugin;
    std::function<void(int row)> onOpenPluginEditor;
    std::function<void(int row)> onOpenChannelMacros;   // REQ-29
    std::function<void()> onLayoutChanged;       // the name column was resized, so the steps start elsewhere
    // How pop-up menus and the rename box are shown. Left empty they use JUCE's
    // real windows; the tests set them to capture what would be shown and to
    // answer for the user (a real window needs a display).
    std::function<void(juce::PopupMenu, juce::Rectangle<int>, std::function<void(int)>)> menuLauncher;
    std::function<void(const juce::String&, const juce::String&, std::function<void(const juce::String&)>)> nameRequester;
    // How the key zone editor is shown: left empty, in a call-out next to the channel's name; tests take the panel.
    std::function<void(std::unique_ptr<KeyZoneEditor>, juce::Rectangle<int>)> zoneEditorLauncher;

    // ---- screen readers (UISCALE-03) -------------------------------------------
    std::unique_ptr<juce::AccessibilityHandler> createAccessibilityHandler() override { return makeCanvasHandler(*this); }
    // "Kick, 2 channels selected, step 5, on": the channel shown, how many are selected, and the cursor's step.
    juce::String accessibleSummary() const override {
        if (!project().validChannel(selected)) return "No channel selected";
        auto text = juce::String::fromUTF8(project().info[static_cast<std::size_t>(selected)].name.c_str());
        if (const auto count = static_cast<int>(selectedChannels().size()); count > 1) text += ", " + juce::String(count) + " channels selected";
        if (cursor >= 0 && cursor < length()) {
            text += ", step " + juce::String(cursor + 1);
            if (ranged) text += ", steps " + juce::String(rangeStart() + 1) + " to " + juce::String(rangeEnd() + 1) + " selected";
            text += stepOf(selected, cursor).on ? ", on" : ", off";
        }
        return text;
    }
    juce::String accessibleTransientDetail() const override {
        return playhead >= 0 ? "Playing step " + juce::String(playhead + 1) : juce::String();
    }

    // ---- state ---------------------------------------------------------------
    // The selected channel is the one the graph editor shows. Several channels can be selected as in FL Studio
    // (Ctrl-click adds or removes one, Shift-click a range, Ctrl+A all); the selected channel is always one of
    // them, and the channel commands, knobs, mute and solo of any of them act on all of them as one undo step.
    // The selection belongs to the view, not the project.
    int selectedChannel() const noexcept { return selected; }
    void selectChannel(int channel) {
        const int next = clampRow(channel);
        const auto mask = bit(next);
        if (next == selected && marked == mask) return;
        selected = anchor = next; marked = mask; repaint();
        selectionChanged();
    }
    // Shows `channel` in the graph editor, keeping the selection when it is part of it (a click on a step or a knob).
    void focusChannel(int channel) {
        if (!isChannelSelected(channel)) { selectChannel(channel); return; }
        if (channel == selected) return;
        selected = channel; repaint();
        selectionChanged();
    }
    bool isChannelSelected(int row) const noexcept { return row >= 0 && row < project().channelCount && (marked & bit(row)) != 0; }
    std::vector<int> selectedChannels() const {
        std::vector<int> rows;
        for (int r = 0; r < project().channelCount; ++r) if (marked & bit(r)) rows.push_back(r);
        return rows;
    }
    // Ctrl-click: adds a channel to the selection (it becomes the one shown) or takes it out (unless it is the last).
    void toggleChannelSelection(int channel) {
        if (!project().validChannel(channel)) return;
        if (isChannelSelected(channel)) {
            if (marked == bit(channel)) { anchor = channel; return; }
            marked &= ~bit(channel);
            if (selected == channel) selected = selectedChannels().front();
        } else { marked |= bit(channel); selected = channel; }
        anchor = channel; repaint();
        selectionChanged();
    }
    // Shift-click: every channel from the last one clicked to this one.
    void extendSelection(int channel) {
        if (!project().validChannel(channel)) return;
        const int from = clampRow(anchor);
        marked = 0;
        for (int r = juce::jmin(from, channel); r <= juce::jmax(from, channel); ++r) marked |= bit(r);
        selected = channel; repaint();
        selectionChanged();
    }
    void selectAllChannels() {
        if (project().channelCount == 0) return;
        marked = 0;
        for (int r = 0; r < project().channelCount; ++r) marked |= bit(r);
        repaint();
        selectionChanged();
    }
    // Called after the document changed behind the view's back (undo, open, new).
    void refresh() {
        selected = clampRow(selected);
        anchor = clampRow(anchor);
        marked &= project().channelCount >= 64 ? ~std::uint64_t{0} : (std::uint64_t{1} << project().channelCount) - 1u;
        marked |= bit(selected);
        scrollX = juce::jlimit(0, maxScroll(), scrollX);
        scrollY = juce::jlimit(0, maxScrollY(), scrollY);
        cursor = juce::jlimit(0, length() - 1, cursor);
        rangeAnchor = juce::jlimit(0, length() - 1, rangeAnchor);
        describeCursor();
        repaint();
    }

    // ---- step cursor and range (PROD-01) ---------------------------------------
    // The cursor is a step of the selected channel. A range runs from its anchor to the cursor, on every selected channel.
    int cursorStep() const noexcept { return cursor; }
    bool hasRange() const noexcept { return ranged; }
    int rangeStart() const noexcept { return ranged ? juce::jmin(cursor, rangeAnchor) : cursor; }
    int rangeEnd() const noexcept { return ranged ? juce::jmax(cursor, rangeAnchor) : cursor; }
    void clearRange() {
        if (!ranged) return;
        ranged = false;
        repaint();
    }
    // Pitch drags and keys land on notes of the project key while this is on (the graph editor's Scale button).
    void setSnapPitchToKey(bool shouldSnap) noexcept { snapPitch = shouldSnap; }
    void copyRange() {
        stepClipboard.clear();
        for (const int row : stepRows()) {
            const auto& steps = project().pattern(project().selectedPattern).steps[static_cast<std::size_t>(row)];
            stepClipboard.emplace_back(steps.begin() + rangeStart(), steps.begin() + rangeEnd() + 1);
        }
        pasteIsRange = !stepClipboard.empty();
    }
    // Pastes at the cursor step. Rows copied from several channels go to as many channels from the selected one down.
    void pasteRange() {
        if (stepClipboard.empty() || controller.isBusy()) return;
        auto rows = stepRows();
        if (rows.size() == 1 && stepClipboard.size() > 1)
            for (int row = rows.front() + 1; row < project().channelCount && rows.size() < stepClipboard.size(); ++row)
                if (!project().isNoteChannel(project().selectedPattern, row)) rows.push_back(row);
        const int at = rangeStart();
        int pasted = 0;
        std::vector<command::Command> commands;
        for (std::size_t i = 0; i < rows.size(); ++i) {
            const auto& source = stepClipboard[i % stepClipboard.size()];
            auto steps = project().pattern(project().selectedPattern).steps[static_cast<std::size_t>(rows[i])];
            const int count = juce::jmin(static_cast<int>(source.size()), rowLength(rows[i]) - at);
            if (count <= 0) continue;
            std::copy_n(source.begin(), count, steps.begin() + at);
            pasted = juce::jmax(pasted, count);
            addPaste(commands, rows[i], steps);
        }
        if (pasted == 0) return;
        runCommands(commands, "Paste steps");
        ranged = pasted > 1;
        rangeAnchor = at;
        cursor = at + pasted - 1;
        showCursor();
    }
    // Moves the range (or the cursor step) one step left or right. The step it moves over takes its old place,
    // so nothing is lost. Not the Nudge lane, which shifts when a step plays.
    void moveRange(int delta) {
        const int low = rangeStart(), high = rangeEnd();
        if (controller.isBusy() || low + delta < 0) return;
        const auto rows = stepRows();
        if (rows.empty()) return;
        for (const int row : rows) if (high + delta >= rowLength(row)) return;
        std::vector<command::Command> commands;
        for (const int row : rows) {
            auto steps = project().pattern(project().selectedPattern).steps[static_cast<std::size_t>(row)];
            const auto first = steps.begin();
            if (delta > 0) std::rotate(first + low, first + high + 1, first + high + 2);
            else std::rotate(first + low - 1, first + low, first + high + 1);
            addPaste(commands, row, steps);
        }
        runCommands(commands, "Move steps");
        cursor += delta;
        if (ranged) rangeAnchor += delta;
        showCursor();
    }
    void setPlayhead(int step) {
        if (step == playhead) return;
        const int before = playhead;
        playhead = step;
        repaintColumn(before); repaintColumn(step);
    }
    int scrollPosition() const noexcept { return scrollX; }
    void setScrollPosition(int x) {
        x = juce::jlimit(0, maxScroll(), x);
        if (x == scrollX) return;
        scrollX = x; repaint();
        if (onScrolled) onScrolled(scrollX);
    }

    int scrollPositionY() const noexcept { return scrollY; }
    void setScrollPositionY(int y) {
        y = juce::jlimit(0, maxScrollY(), y);
        if (y == scrollY) return;
        scrollY = y; repaint();
        if (onScrolledY) onScrolledY(scrollY);
    }
    // Brings a row fully into view (after adding or selecting a channel far down the rack).
    void scrollRowIntoView(int row) {
        const int top = row * rowHeight(), bottom = top + rowHeight(), visible = visibleRowsHeight();
        if (top < scrollY) setScrollPositionY(top);
        else if (bottom > scrollY + visible) setScrollPositionY(bottom - visible);
    }

    // ---- geometry (public so the graph editor and the tests share it) ------------
    const rack::Project& project() const noexcept { return controller.channelRack(); }
    int length() const { return project().pattern(project().selectedPattern).length; }
    // PROD-04: the steps a row plays before it loops (the pattern's length unless the row has its own).
    int rowLength(int row) const { return project().pattern(project().selectedPattern).rowLength(row); }
    // The row lengths the menu offers below a pattern of `len` steps.
    static std::vector<int> rowLengthChoices(int len) {
        std::vector<int> out;
        for (int n = 2; n < std::min(len, 17); ++n) out.push_back(n);
        for (const int n : {24, 32, 48, 64, 96}) if (n < len) out.push_back(n);
        return out;
    }
    int nameWidth() const noexcept { return project().nameColumnWidth; }
    int nameRight() const noexcept { return nameLeft + nameWidth(); }
    int soloX() const noexcept { return nameRight() + soloAfterName; }
    int routeX() const noexcept { return nameRight() + routeAfterName; }
    int lampX() const noexcept { return nameRight() + lampAfterName; }
    // Where the steps start: everything left of this is the channel header.
    int headerWidth() const noexcept { return nameRight() + headerAfterName; }
    int stepAreaWidth() const noexcept { return juce::jmax(0, getWidth() - headerWidth()); }
    int cellWidth() const { return juce::jlimit(minCell, maxCell, stepAreaWidth() / juce::jmax(1, length())); }
    int contentWidth() const { return cellWidth() * length(); }
    int maxScroll() const { return juce::jmax(0, contentWidth() - stepAreaWidth()); }
    int rowHeight() const {
        const int rows = juce::jmax(4, project().channelCount);
        return juce::jlimit(minRow, maxRow, (getHeight() - rulerHeight) / rows);
    }
    // The rows scroll under the ruler when 16 channels do not fit the window.
    int visibleRowsHeight() const noexcept { return juce::jmax(0, getHeight() - rulerHeight); }
    int contentHeight() const { return project().channelCount * rowHeight(); }
    int maxScrollY() const { return juce::jmax(0, contentHeight() - visibleRowsHeight()); }
    juce::Rectangle<int> rowBounds(int row) const { return {0, rulerHeight + row * rowHeight() - scrollY, getWidth(), rowHeight()}; }
    juce::Rectangle<int> cellBounds(int row, int step) const {
        return {headerWidth() + step * cellWidth() - scrollX, rulerHeight + row * rowHeight() - scrollY, cellWidth(), rowHeight()};
    }
    // Where a step starts and how wide it is, in this component's coordinates.
    int stepLeft(int step) const { return headerWidth() + step * cellWidth() - scrollX; }
    // The header, left to right as in FL Studio's rack: the light (mute), pan and volume knobs, the channel's name
    // button, solo and output, and the lamp that shows which channel is selected.
    juce::Rectangle<int> muteRect(int row) const { return juce::Rectangle<int>(0, 0, 16, 16).withCentre({ledX, rowBounds(row).getCentreY()}); }
    juce::Rectangle<int> nameRect(int row) const { auto r = rowBounds(row); return {nameLeft, r.getY() + 3, nameWidth(), r.getHeight() - 6}; }
    juce::Rectangle<int> panRect(int row) const { return knobRect(row, panX); }
    juce::Rectangle<int> volumeRect(int row) const { return knobRect(row, volumeX); }
    juce::Rectangle<int> soloRect(int row) const { auto r = rowBounds(row); return juce::Rectangle<int>(0, 0, 24, 18).withCentre({soloX(), r.getCentreY()}); }
    juce::Rectangle<int> routeRect(int row) const { auto r = rowBounds(row); return juce::Rectangle<int>(0, 0, 28, 18).withCentre({routeX(), r.getCentreY()}); }
    juce::Rectangle<int> lampRect(int row) const { return juce::Rectangle<int>(0, 0, 8, 20).withCentre({lampX(), rowBounds(row).getCentreY()}); }
    // The strip along the name column's right edge, from the ruler down past the last row, that resizes the column.
    bool onNameEdge(juce::Point<int> p) const {
        const int rowsBottom = juce::jmin(getHeight(), rulerHeight + contentHeight() - scrollY);
        return std::abs(p.x - nameRight()) <= nameEdgeGrab && p.y >= 0 && p.y < juce::jmax(rulerHeight, rowsBottom);
    }
    // Wide enough for the longest channel name (with the button's padding and grip), within the allowed range.
    int fittedNameWidth() const {
        const auto font = ui::font(13.0f, true);
        float widest = 0.0f;
        for (int r = 0; r < project().channelCount; ++r) {
            const auto& name = project().info[static_cast<std::size_t>(r)].name;
            widest = juce::jmax(widest, juce::GlyphArrangement::getStringWidth(font, juce::String::fromUTF8(name.c_str(), static_cast<int>(name.size()))));
        }
        return juce::jlimit(rack::minNameColumn, rack::maxNameColumn, static_cast<int>(std::ceil(widest)) + 8 + 20 + 4);
    }
    // Resizes the name column (clamped); the steps move to make room. Not an undo step.
    bool setNameColumnWidth(int width) {
        if (!controller.setRackNameColumnWidth(width)) return false;
        scrollX = juce::jlimit(0, maxScroll(), scrollX);
        repaint();
        if (onLayoutChanged) onLayoutChanged();
        return true;
    }
    int rowAt(int y) const {
        if (y < rulerHeight) return -1;
        const int row = (y - rulerHeight + scrollY) / rowHeight();
        return row < project().channelCount ? row : -1;
    }
    // The step under x, or -1 (outside the pattern).
    int stepAtX(int x) const {
        if (x < headerWidth()) return -1;
        const int step = (x - headerWidth() + scrollX) / cellWidth();
        return step < length() ? step : -1;
    }

    // ---- editing (the mouse handlers call these; tests may too) -------------------
    bool setStep(int row, int step, bool on, const juce::String& key) {
        if (step >= rowLength(row)) return false;   // PROD-04: past the row's own length, the steps are not played
        return runCommands({command::SetRackStep{project().selectedPattern, row, step, on}}, on ? "Add steps" : "Remove steps", key);
    }
    // Commands as one undo step. A gesture's later steps stay quiet: one refusal is enough to say.
    bool runCommands(const std::vector<command::Command>& commands, const juce::String& label, const juce::String& key = {}) {
        if (commands.empty()) return false;
        const auto result = command::CommandEngine(controller).batch(commands, label, key);
        if (!result.ok && key.isEmpty() && onMessage) onMessage(result.error);
        return result.changed;
    }
    template <class Make>
    bool runForRows(const std::vector<int>& rows, const juce::String& label, Make&& make, const juce::String& key = {}) {
        std::vector<command::Command> commands;
        for (const int row : rows) commands.push_back(make(row));
        return runCommands(commands, label, key);
    }
    // The channels an edit of `row` applies to: the whole selection when `row` is part of it, else just `row`.
    std::vector<int> targetsOf(int row) const {
        if (isChannelSelected(row)) return selectedChannels();
        return project().validChannel(row) ? std::vector<int>{row} : std::vector<int>{};
    }
    // Every target takes the clicked channel's new state, so a mixed selection ends up all muted (or all not).
    void toggleMute(int row) {
        if (!project().validChannel(row)) return;
        const bool on = !project().channels[static_cast<std::size_t>(row)].mute;
        const auto rows = targetsOf(row);
        runForRows(rows, plural("Mute channel", rows), [on](int r) { return command::SetRackChannelMute{r, on}; }); repaint();
    }
    void toggleSolo(int row) {
        if (!project().validChannel(row)) return;
        const bool on = !project().channels[static_cast<std::size_t>(row)].solo;
        const auto rows = targetsOf(row);
        runForRows(rows, plural("Solo channel", rows), [on](int r) { return command::SetRackChannelSolo{r, on}; }); repaint();
    }
    static juce::String plural(const juce::String& label, const std::vector<int>& rows) {
        return rows.size() > 1 ? label + "s" : label;
    }
    void preview(int row, float velocity = 1.0f, int pitch = 0) { controller.previewRackChannel(row, velocity, pitch); }
    bool sampleOffline(int row) const { return controller.rackChannelOffline(row); }

    // A paint stroke: press on a cell, drag across others. Everything painted in
    // one stroke is a single undo step. A press on an "on" cell erases, on an
    // "off" cell paints; right-button strokes always erase.
    void beginStroke(int row, int step, bool eraseOnly) {
        if (!project().validStep(project().selectedPattern, row, step) || step >= length()) return;
        if (step >= rowLength(row) && !project().isNoteChannel(project().selectedPattern, row)) return;
        if (project().isNoteChannel(project().selectedPattern, row)) {
            focusChannel(row);
            if (onOpenPianoRoll) onOpenPianoRoll(row);
            return;
        }
        strokeKey = "rack-stroke-" + juce::String(++strokeCounter);
        paintValue = eraseOnly ? false : !project().pattern(project().selectedPattern).steps[static_cast<std::size_t>(row)][static_cast<std::size_t>(step)].on;
        drag = Drag::steps; lastRow = row; lastStep = step;
        focusChannel(row);
        setStep(row, step, paintValue, strokeKey);
        if (paintValue) preview(row, velocityOf(row, step), stepOf(row, step).pitch);
        repaintCell(row, step);
    }
    void continueStroke(int row, int step) {
        if (drag != Drag::steps || project().channelCount == 0) return;
        row = juce::jlimit(0, juce::jmax(0, project().channelCount - 1), row);
        step = juce::jlimit(0, length() - 1, step);
        // Walk the straight line from the last cell so a fast drag leaves no gaps.
        const int dr = row - lastRow, ds = step - lastStep;
        const int n = juce::jmax(std::abs(dr), std::abs(ds));
        for (int i = 1; i <= n; ++i) {
            const int r = lastRow + (dr * i + (dr >= 0 ? n / 2 : -n / 2)) / n;
            const int s = lastStep + (ds * i + (ds >= 0 ? n / 2 : -n / 2)) / n;
            if (setStep(r, s, paintValue, strokeKey)) repaintCell(r, s);
        }
        lastRow = row; lastStep = step;
    }
    void endStroke() { if (drag == Drag::steps) drag = Drag::none; }

    // ---- menus ---------------------------------------------------------------
    enum MenuId { cmdRename = 1, cmdMute, cmdSolo, cmdClearSteps, cmdMoveUp, cmdMoveDown, cmdDelete, cmdSilent, cmdLoadSample,
                  cmdDuplicate = 100, cmdCopyRow, cmdPasteRow, cmdFill2, cmdFill4, cmdFill8,
                  cmdRotateLeft, cmdRotateRight, cmdReverseRow, cmdRepeat4, cmdRepeat8, cmdRepeat16, cmdPianoRoll,
                  synthBase = 200, builtinBase = 20, outputMaster = 60000, outputBase = 60001, chokeNone = 380, chokeBase = 381,
                  cmdSlice4 = 170, cmdSlice8, cmdSlice16, cmdSliceAttacks, cmdKeys4, cmdKeys8, cmdKeys16, cmdKeysAttacks, cmdKeysClear, cmdLoadMultisample = 185, cmdEditZones = 186, cmdPluginEditor = 190, cmdChannelMacros = 191, pluginBase = 1000, granularBase = 40000, layerBase = 41000, cmdLayerClear = 41999, resynthBase = 42000, rowLengthBase = 43000, rowRateBase = 43500, drumBase = 44000, stringBase = 45000, shapeBase = 46000, soundFontBase = 47000, starterBase = 50000 };
    // One id per Session track, so the output block must clear the synth presets before it and the choke block after it.
    static_assert(starterBase + 10000 <= outputMaster && synthBase + alien::presetCount <= chokeNone && chokeBase + rack::maxChokeGroup < pluginBase,
                  "menu ids for output tracks and choke groups must not overlap other ids");
    // Resynthesis (T2-01): the toggle, then "measure at" each of the granular positions.
    static constexpr int cmdResynth = resynthBase, cmdClearResynth = resynthBase + 1,
                         cmdMeasureAtGrain = resynthBase + 2, cmdMeasureCustom = resynthBase + 3, resynthMeasure = resynthBase + 100;
    // Granular (T2-01): the toggle, then one block of ids per setting, each choosing an entry of its list.
    static constexpr int cmdGranular = granularBase, granularPosition = granularBase + 100, granularLength = granularBase + 200,
                         granularDensity = granularBase + 300, granularSpray = granularBase + 400, granularPreset = granularBase + 500;
    static constexpr int cmdResetGranular = granularBase + 1, cmdGrainFromMeasurement = granularBase + 2,
                         cmdCustomGrainPosition = granularBase + 3, cmdCustomGrainLength = granularBase + 4,
                         cmdCustomGrainDensity = granularBase + 5, cmdCustomGrainSpray = granularBase + 6;
    static constexpr std::array<float, 11> granularPositions{0.0f, 0.1f, 0.2f, 0.3f, 0.4f, 0.5f, 0.6f, 0.7f, 0.8f, 0.9f, 1.0f};
    static constexpr std::array<float, 7> granularLengths{rack::Granular::minGrainMs, 20.0f, 40.0f, 80.0f, 160.0f, 320.0f, 500.0f};
    static constexpr std::array<float, 7> granularDensities{rack::Granular::minDensity, 5.0f, 10.0f, 20.0f, 40.0f, 80.0f, 100.0f};
    static constexpr std::array<float, 7> granularSprays{0.0f, 0.02f, 0.05f, 0.1f, 0.25f, 0.5f, 1.0f};

    // Sample shape (PARITY-28): toggles and the filter kind, then one block of ids per setting, each choosing an entry of its list.
    static constexpr int cmdShapeReverse = shapeBase, cmdShapeEnvelope = shapeBase + 1, cmdShapeReset = shapeBase + 2,
                         cmdShapeFilterOff = shapeBase + 3, cmdShapeFilterLow = shapeBase + 4, cmdShapeFilterHigh = shapeBase + 5,
                         shapeStart = shapeBase + 100, shapeFine = shapeBase + 200, shapeAttack = shapeBase + 300, shapeHold = shapeBase + 400,
                         shapeDecay = shapeBase + 500, shapeSustain = shapeBase + 600, shapeRelease = shapeBase + 700, shapeCutoff = shapeBase + 800;
    // Loop points (format 82): ids shapeBase + 6 and 7 toggle looping and ping-pong; the lists pick the loop's start, end and seam crossfade.
    static constexpr int cmdShapeLoop = shapeBase + 6, cmdShapePingPong = shapeBase + 7, shapeLoopStart = shapeBase + 20, shapeLoopEnd = shapeBase + 30, shapeCrossfade = shapeBase + 40;
    static constexpr std::array<float, 5> shapeLoopStarts{0.0f, 0.1f, 0.25f, 0.5f, 0.75f}, shapeLoopEnds{0.25f, 0.5f, 0.75f, 0.9f, 1.0f};
    static constexpr std::array<float, 5> shapeCrossfades{0.0f, 5.0f, 20.0f, 50.0f, 100.0f};
    static constexpr std::array<float, 6> shapeStarts{0.0f, 0.05f, 0.1f, 0.25f, 0.5f, 0.75f};
    static constexpr std::array<float, 9> shapeFines{-100.0f, -50.0f, -25.0f, -10.0f, 0.0f, 10.0f, 25.0f, 50.0f, 100.0f};
    static constexpr std::array<float, 7> shapeAttacks{0.0f, 1.0f, 5.0f, 20.0f, 100.0f, 500.0f, 2000.0f};
    static constexpr std::array<float, 6> shapeHolds{0.0f, 10.0f, 50.0f, 200.0f, 1000.0f, 3000.0f};
    static constexpr std::array<float, 7> shapeDecays{5.0f, 20.0f, 100.0f, 200.0f, 500.0f, 2000.0f, 5000.0f};
    static constexpr std::array<float, 6> shapeSustains{0.0f, 0.25f, 0.5f, 0.75f, 0.9f, 1.0f};
    static constexpr std::array<float, 7> shapeReleases{5.0f, 15.0f, 30.0f, 100.0f, 300.0f, 1000.0f, 3000.0f};
    static constexpr std::array<float, 8> shapeCutoffs{100.0f, 250.0f, 500.0f, 1000.0f, 2500.0f, 5000.0f, 10000.0f, 20000.0f};

    static constexpr int maxShownPresets = 2000;   // a SoundFont has at most a few hundred; the menu ids stop short of the starter ones
    // Drum settings (INST-06): Reset, then one block of ids per setting, each choosing an entry of its list.
    static constexpr int cmdResetDrum = drumBase, drumTune = drumBase + 100, drumDecay = drumBase + 200, drumPunch = drumBase + 300,
                         drumNoise = drumBase + 400, drumTone = drumBase + 500;
    static constexpr std::array<float, 11> drumTunes{-12.0f, -7.0f, -5.0f, -3.0f, -1.0f, 0.0f, 1.0f, 3.0f, 5.0f, 7.0f, 12.0f};
    static constexpr std::array<float, 7> drumDecays{0.25f, 0.5f, 0.75f, 1.0f, 1.5f, 2.0f, 4.0f};
    static constexpr std::array<float, 5> drumPunches{0.0f, 0.5f, 1.0f, 1.5f, 2.0f};
    static constexpr std::array<float, 5> drumNoises{0.0f, 0.5f, 1.0f, 1.5f, 2.0f};
    static constexpr std::array<float, 7> drumTones{-2.0f, -1.0f, -0.5f, 0.0f, 0.5f, 1.0f, 2.0f};
    // String settings (INST-05 part 6): Reset, then one block of ids per setting, each choosing an entry of its list.
    static constexpr int cmdResetStrings = stringBase, stringPosition = stringBase + 100, stringBrightness = stringBase + 200,
                         stringRing = stringBase + 300, stringStiffness = stringBase + 400, stringPressure = stringBase + 500,
                         stringSpeed = stringBase + 600;
    static constexpr std::array<float, 7> stringPositions{0.25f, 0.5f, 0.75f, 1.0f, 1.25f, 1.5f, 2.0f};
    static constexpr std::array<float, 7> stringBrightnesses{-0.5f, -0.3f, -0.15f, 0.0f, 0.15f, 0.3f, 0.5f};
    static constexpr std::array<float, 7> stringRings{0.25f, 0.5f, 0.75f, 1.0f, 1.5f, 2.0f, 4.0f};
    static constexpr std::array<float, 6> stringStiffnesses{0.0f, 0.0001f, 0.0003f, 0.001f, 0.003f, 0.01f};
    static constexpr std::array<float, 7> stringBows{-0.5f, -0.3f, -0.15f, 0.0f, 0.15f, 0.3f, 0.5f};
    static bool playsString(const rack::Channel& c) {
        return c.isSynth() && alien::presets[static_cast<std::size_t>(c.instrumentPreset)].waveform == alien::Waveform::string;
    }
    static bool bowsString(const rack::Channel& c) {
        return playsString(c) && alien::presets[static_cast<std::size_t>(c.instrumentPreset)].stringBow != 0;
    }
    static bool playsDrum(const rack::Channel& c) {
        return c.isSynth() && alien::presets[static_cast<std::size_t>(c.instrumentPreset)].waveform == alien::Waveform::drum;
    }

    struct GranularPreset { const char* name; float grainMs, density, spray; };
    static constexpr std::array<GranularPreset, 3> granularPresets{{
        {"Tight grains", 40.0f, 40.0f, 0.02f},
        {"Soft cloud", 160.0f, 20.0f, 0.25f},
        {"Scattered grains", 80.0f, 10.0f, 0.5f},
    }};

    // The name in a plugin channel's saved description (what the instrument list shows).
    static juce::String pluginName(const rack::ChannelInfo& info) {
        const auto xml = juce::parseXML(juce::String::fromUTF8(info.pluginDescription().c_str()));
        return xml != nullptr ? xml->getStringAttribute("name") : juce::String();
    }
    juce::PopupMenu channelMenu(int row) const {
        juce::PopupMenu menu;
        if (!project().validChannel(row)) return menu;
        const auto& channel = project().channels[static_cast<std::size_t>(row)];
        const auto& info = project().info[static_cast<std::size_t>(row)];
        menu.addItem(cmdPianoRoll, "Open in piano roll", onOpenPianoRoll != nullptr);
        if (info.hasPlugin()) menu.addItem(cmdPluginEditor, "Open instrument editor", onOpenPluginEditor != nullptr);
        if (info.hasPlugin()) menu.addItem(cmdChannelMacros, "Macros...", onOpenChannelMacros != nullptr);
        menu.addItem(cmdRename, "Rename...");
        menu.addSeparator();
        juce::PopupMenu sound;
        for (std::size_t i = 0; i < rack::builtinSounds.size(); ++i)
            sound.addItem(builtinBase + static_cast<int>(i), rack::builtinSounds[i].name, true, info.sample == std::string("builtin:") + rack::builtinSounds[i].id);
        juce::PopupMenu synths;
        for (int preset = 0; preset < alien::presetCount; ++preset)
            synths.addItem(synthBase + preset, alien::preset_names::synthName(preset), true, channel.instrumentPreset == preset && !channel.customPatch.value);
        sound.addSubMenu("Built-in synth", synths);
        juce::PopupMenu instruments;
        const auto names = pluginInstruments ? pluginInstruments() : juce::StringArray();
        for (int i = 0; i < names.size(); ++i)
            instruments.addItem(pluginBase + i, names[i], onChoosePlugin != nullptr, info.hasPlugin() && pluginName(info) == names[i]);
        if (names.isEmpty()) instruments.addItem(pluginBase - 1, "No scanned instruments found (Plugins > Scan plugins)", false);
        sound.addSubMenu("VST3 instrument", instruments);
        sound.addSubMenu("Starter Pack", starterMenu(info));
        sound.addSeparator();
        sound.addItem(cmdLoadSample, "Load sample file...");
        sound.addItem(cmdLoadMultisample, "Multisample from files...");   // several files on this channel's keys (T2-01)
        sound.addItem(cmdSilent, "Silent (no sound)", true, info.sample.empty() && !channel.isInstrument());
        menu.addSubMenu("Sound", sound);
        // Slices of the sample (or of this channel's slice) at its attacks or in equal parts, each a new channel
        // playing its part (T2-01).
        juce::PopupMenu slices;
        const bool sliceable = info.isFile() && !channel.isInstrument() && controller.rackChannelAudio(row) != nullptr;
        slices.addItem(cmdSliceAttacks, "At attacks (up to " + juce::String(rack_channel::maxSlices) + " channels)",
                       sliceable && project().channelCount + 2 <= rack::maxChannels);
        slices.addSeparator();
        for (const int count : {4, 8, 16})
            slices.addItem(count == 4 ? cmdSlice4 : count == 8 ? cmdSlice8 : cmdSlice16, "Into " + juce::String(count) + " channels",
                           sliceable && project().channelCount + count <= rack::maxChannels);
        menu.addSubMenu(info.wholeSample() ? "Slice sample" : "Slice this slice", slices, sliceable);
        // The same slices kept on this channel, one per key from C5 up, to play from the piano roll or a step's pitch.
        juce::PopupMenu keys;
        keys.addItem(cmdKeysAttacks, "At attacks (up to " + juce::String(rack::maxKeyZones) + " keys)", sliceable);
        keys.addSeparator();
        for (const int count : {4, 8, 16})
            keys.addItem(count == 4 ? cmdKeys4 : count == 8 ? cmdKeys8 : cmdKeys16, juce::String(count) + " equal slices", sliceable);
        keys.addSeparator();
        keys.addItem(cmdKeysClear, "Play the whole sample on every key", info.hasZones(), !info.hasZones() && sliceable);
        menu.addSubMenu("Slices on keys", keys, sliceable || info.hasZones(), nullptr, info.hasZones());
        menu.addItem(cmdEditZones, "Edit key zones...", info.hasZones());   // each zone's keys and root, or remove it (T2-01)
        // Granular playback (T2-01): grains from around a position in the sample while a note is held.
        {
            const auto& g = channel.granular;
            const bool canGrain = info.isFile() && !channel.isInstrument();
            juce::PopupMenu grains, presets, position, length, density, spray;
            grains.addItem(cmdGranular, "Play as grains", canGrain, g.on);
            for (std::size_t i = 0; i < granularPresets.size(); ++i) {
                const auto& preset = granularPresets[i];
                const bool matches = g.on && g.grainMs == preset.grainMs && g.density == preset.density && g.spray == preset.spray;
                presets.addItem(granularPreset + static_cast<int>(i), preset.name, canGrain, matches);
            }
            grains.addSubMenu("Presets", presets, canGrain);
            rack::Granular defaults;
            defaults.on = g.on;
            grains.addItem(cmdResetGranular, "Reset grain controls", canGrain && g != defaults);
            for (std::size_t i = 0; i < granularPositions.size(); ++i)
                position.addItem(granularPosition + static_cast<int>(i), juce::String(juce::roundToInt(granularPositions[i] * 100.0f)) + "%", true, g.position == granularPositions[i]);
            for (std::size_t i = 0; i < granularLengths.size(); ++i)
                length.addItem(granularLength + static_cast<int>(i), juce::String(granularLengths[i], 0) + " ms", true, g.grainMs == granularLengths[i]);
            for (std::size_t i = 0; i < granularDensities.size(); ++i)
                density.addItem(granularDensity + static_cast<int>(i), juce::String(granularDensities[i], 0) + " a second", true, g.density == granularDensities[i]);
            for (std::size_t i = 0; i < granularSprays.size(); ++i)
                spray.addItem(granularSpray + static_cast<int>(i), juce::String(juce::roundToInt(granularSprays[i] * 100.0f)) + "%", true, g.spray == granularSprays[i]);
            grains.addSeparator();
            position.addSeparator();
            position.addItem(cmdCustomGrainPosition, "Custom position (" + juce::String(g.position * 100.0, 3) + "%)...", canGrain);
            position.addItem(cmdGrainFromMeasurement, "Use resynthesis position",
                             canGrain && channel.resynthesis.measured(),
                             g.on && channel.resynthesis.measured() && g.position == channel.resynthesis.position());
            grains.addSubMenu("Position in sample", position, canGrain);
            length.addSeparator();
            length.addItem(cmdCustomGrainLength, "Custom length (" + juce::String(g.grainMs, 3) + " ms)...", canGrain);
            grains.addSubMenu("Grain length", length, canGrain);
            density.addSeparator();
            density.addItem(cmdCustomGrainDensity, "Custom density (" + juce::String(g.density, 3) + " per second)...", canGrain);
            grains.addSubMenu("Grains a second", density, canGrain);
            spray.addSeparator();
            spray.addItem(cmdCustomGrainSpray, "Custom spray (" + juce::String(g.spray * 100.0, 3) + "%)...", canGrain);
            grains.addSubMenu("Spray", spray, canGrain);
            menu.addSubMenu("Granular", grains, canGrain, nullptr, g.on);
            // Resynthesis (T2-01): the sample's pitch and harmonics, measured at a position, played as sine waves.
            const auto& rs = channel.resynthesis;
            juce::PopupMenu resynth, measure;
            resynth.addItem(cmdResynth, rs.measured() ? "Play as resynthesis (" + juce::String(rs.fundamental(), 1) + " Hz)" : juce::String("Play as resynthesis"),
                            canGrain && rs.measured(), rs.on);
            for (std::size_t i = 0; i < granularPositions.size(); ++i)
                measure.addItem(resynthMeasure + static_cast<int>(i), juce::String(juce::roundToInt(granularPositions[i] * 100.0f)) + "%", canGrain,
                                rs.measured() && rs.position() == granularPositions[i]);
            measure.addSeparator();
            measure.addItem(cmdMeasureCustom, "Custom position...", canGrain);
            resynth.addSubMenu("Measure at", measure, canGrain);
            resynth.addItem(cmdMeasureAtGrain,
                            "Measure at grain position (" + juce::String(g.position * 100.0f, 1) + "%)", canGrain);
            resynth.addItem(cmdClearResynth, "Clear measurement", canGrain && rs.measured());
            menu.addSubMenu("Resynthesis", resynth, canGrain, nullptr, rs.on);
        }
        // Sample shape (PARITY-28): where the sample starts, reverse, fine tune, an AHDSR volume envelope and a filter.
        {
            const auto& sh = channel.shape;
            const bool canShape = info.isFile() && !channel.isInstrument() && !channel.granular.on && !channel.resynthesis.on;
            juce::PopupMenu shape, start, fine, envelope, attack, hold, decay, sustain, release, filter, cutoff;
            const auto ms = [](float x) { return x >= 1000.0f ? juce::String(x / 1000.0f, x == std::round(x / 1000.0f) * 1000.0f ? 0 : 1) + " s" : juce::String(x, 0) + " ms"; };
            const auto percent = [](float x) { return juce::String(juce::roundToInt(x * 100.0f)) + "%"; };
            for (std::size_t i = 0; i < shapeStarts.size(); ++i) start.addItem(shapeStart + static_cast<int>(i), shapeStarts[i] == 0.0f ? juce::String("0% (whole sample)") : percent(shapeStarts[i]) + " in", canShape, sh.start == shapeStarts[i]);
            for (std::size_t i = 0; i < shapeFines.size(); ++i)
                fine.addItem(shapeFine + static_cast<int>(i), shapeFines[i] == 0.0f ? juce::String("0 (in tune)") : (shapeFines[i] > 0 ? "+" : "") + juce::String(shapeFines[i], 0) + " cents", canShape, sh.fineCents == shapeFines[i]);
            for (std::size_t i = 0; i < shapeAttacks.size(); ++i) attack.addItem(shapeAttack + static_cast<int>(i), ms(shapeAttacks[i]), canShape, sh.attackMs == shapeAttacks[i]);
            for (std::size_t i = 0; i < shapeHolds.size(); ++i) hold.addItem(shapeHold + static_cast<int>(i), ms(shapeHolds[i]), canShape, sh.holdMs == shapeHolds[i]);
            for (std::size_t i = 0; i < shapeDecays.size(); ++i) decay.addItem(shapeDecay + static_cast<int>(i), ms(shapeDecays[i]), canShape, sh.decayMs == shapeDecays[i]);
            for (std::size_t i = 0; i < shapeSustains.size(); ++i) sustain.addItem(shapeSustain + static_cast<int>(i), percent(shapeSustains[i]), canShape, sh.sustain == shapeSustains[i]);
            for (std::size_t i = 0; i < shapeReleases.size(); ++i) release.addItem(shapeRelease + static_cast<int>(i), ms(shapeReleases[i]), canShape, sh.releaseMs == shapeReleases[i]);
            for (std::size_t i = 0; i < shapeCutoffs.size(); ++i)
                cutoff.addItem(shapeCutoff + static_cast<int>(i), shapeCutoffs[i] >= 1000.0f ? juce::String(shapeCutoffs[i] / 1000.0f, shapeCutoffs[i] == std::round(shapeCutoffs[i] / 1000.0f) * 1000.0f ? 0 : 1) + " kHz" : juce::String(shapeCutoffs[i], 0) + " Hz", canShape, sh.cutoff == shapeCutoffs[i]);
            envelope.addItem(cmdShapeEnvelope, "Use the envelope", canShape, sh.envelope);
            envelope.addSubMenu("Attack", attack, canShape); envelope.addSubMenu("Hold", hold, canShape); envelope.addSubMenu("Decay", decay, canShape);
            envelope.addSubMenu("Sustain", sustain, canShape); envelope.addSubMenu("Release", release, canShape);
            filter.addItem(cmdShapeFilterOff, "Off", canShape, sh.filter == rack::SampleShape::filterOff);
            filter.addItem(cmdShapeFilterLow, "Low-pass", canShape, sh.filter == rack::SampleShape::filterLowPass);
            filter.addItem(cmdShapeFilterHigh, "High-pass", canShape, sh.filter == rack::SampleShape::filterHighPass);
            filter.addSeparator();
            filter.addSubMenu("Cutoff", cutoff, canShape);
            shape.addItem(cmdShapeReverse, "Reverse", canShape, sh.reverse);
            {
                juce::PopupMenu loop, loopFrom, loopTo, seam;
                for (std::size_t i = 0; i < shapeLoopStarts.size(); ++i) loopFrom.addItem(shapeLoopStart + static_cast<int>(i), percent(shapeLoopStarts[i]) + " in", canShape, sh.loopStart == shapeLoopStarts[i]);
                for (std::size_t i = 0; i < shapeLoopEnds.size(); ++i) loopTo.addItem(shapeLoopEnd + static_cast<int>(i), percent(shapeLoopEnds[i]) + " in", canShape, sh.loopEnd == shapeLoopEnds[i]);
                for (std::size_t i = 0; i < shapeCrossfades.size(); ++i)
                    seam.addItem(shapeCrossfade + static_cast<int>(i), shapeCrossfades[i] == 0.0f ? juce::String("None") : juce::String(shapeCrossfades[i], 0) + " ms", canShape, sh.crossfadeMs == shapeCrossfades[i]);
                loop.addItem(cmdShapeLoop, "Loop while held", canShape, sh.loop);
                loop.addItem(cmdShapePingPong, "Back and forth", canShape, sh.loop && sh.pingPong);
                loop.addSubMenu("Loop start", loopFrom, canShape); loop.addSubMenu("Loop end", loopTo, canShape); loop.addSubMenu("Seam crossfade", seam, canShape && !sh.pingPong);
                shape.addSubMenu("Loop points", loop, canShape, nullptr, sh.loop);
            }
            shape.addSubMenu("Sample start", start, canShape);
            shape.addSubMenu("Fine tune", fine, canShape);
            shape.addSubMenu("Volume envelope", envelope, canShape, nullptr, sh.envelope);
            shape.addSubMenu("Filter", filter, canShape, nullptr, sh.filter != rack::SampleShape::filterOff);
            shape.addSeparator();
            shape.addItem(cmdShapeReset, "Reset sample shape", canShape && !sh.isDefault());
            menu.addSubMenu("Sample shape", shape, canShape, nullptr, !sh.isDefault());
        }
        // Drum settings (INST-06): a drum-synth channel's tune, decay, punch, noise and tone, relative to its preset.
        {
            const auto& d = channel.drum;
            const bool canDrum = playsDrum(channel);
            juce::PopupMenu drum, tune, decay, punch, noise, tone;
            const auto times = [](float x) { return juce::String(x, x == std::round(x) ? 0 : 2) + "x" + (x == 1.0f ? " (preset)" : ""); };
            for (std::size_t i = 0; i < drumTunes.size(); ++i) {
                const float x = drumTunes[i];
                tune.addItem(drumTune + static_cast<int>(i), x == 0.0f ? juce::String("0 (preset)") : (x > 0 ? "+" : "") + juce::String(x, 0) + " semitones",
                             canDrum, d.tune == x);
            }
            for (std::size_t i = 0; i < drumDecays.size(); ++i) decay.addItem(drumDecay + static_cast<int>(i), times(drumDecays[i]), canDrum, d.decay == drumDecays[i]);
            for (std::size_t i = 0; i < drumPunches.size(); ++i) punch.addItem(drumPunch + static_cast<int>(i), times(drumPunches[i]), canDrum, d.punch == drumPunches[i]);
            for (std::size_t i = 0; i < drumNoises.size(); ++i) noise.addItem(drumNoise + static_cast<int>(i), times(drumNoises[i]), canDrum, d.noise == drumNoises[i]);
            for (std::size_t i = 0; i < drumTones.size(); ++i) {
                const float x = drumTones[i];
                tone.addItem(drumTone + static_cast<int>(i), x == 0.0f ? juce::String("0 (preset)") : (x > 0 ? "+" : "") + juce::String(x, x == std::round(x) ? 0 : 1) + " octaves",
                             canDrum, d.tone == x);
            }
            drum.addSubMenu("Tune", tune, canDrum);
            drum.addSubMenu("Decay", decay, canDrum);
            drum.addSubMenu("Punch", punch, canDrum);
            drum.addSubMenu("Noise", noise, canDrum);
            drum.addSubMenu("Tone", tone, canDrum);
            drum.addSeparator();
            drum.addItem(cmdResetDrum, "Reset to the preset", canDrum && !d.isDefault());
            menu.addSubMenu("Drum settings", drum, canDrum, nullptr, canDrum && !d.isDefault());
        }
        // String settings (INST-05 part 6): a string channel's position, brightness, ring, stiffness and bow, relative
        // to its preset. Ring is for plucked strings and the bow's pressure and speed for bowed ones.
        {
            const auto& s = channel.strings;
            const bool canString = playsString(channel), bowed = bowsString(channel);
            juce::PopupMenu strings, position, brightness, ring, stiffness, pressure, speed;
            const auto times = [](float x) { return juce::String(x, x == std::round(x) ? 0 : 2) + "x" + (x == 1.0f ? " (preset)" : ""); };
            const auto moved = [](float x) { return x == 0.0f ? juce::String("0 (preset)") : (x > 0 ? "+" : "") + juce::String(x, 2); };
            for (std::size_t i = 0; i < stringPositions.size(); ++i)
                position.addItem(stringPosition + static_cast<int>(i), times(stringPositions[i]), canString, s.position == stringPositions[i]);
            for (std::size_t i = 0; i < stringBrightnesses.size(); ++i)
                brightness.addItem(stringBrightness + static_cast<int>(i), moved(stringBrightnesses[i]), canString, s.brightness == stringBrightnesses[i]);
            for (std::size_t i = 0; i < stringRings.size(); ++i)
                ring.addItem(stringRing + static_cast<int>(i), times(stringRings[i]), canString && !bowed, s.ring == stringRings[i]);
            for (std::size_t i = 0; i < stringStiffnesses.size(); ++i) {
                const float x = stringStiffnesses[i];
                stiffness.addItem(stringStiffness + static_cast<int>(i), x == 0.0f ? juce::String("+0 (preset)") : "+" + juce::String(x, 4),
                                  canString, s.stiffness == x);
            }
            for (std::size_t i = 0; i < stringBows.size(); ++i) {
                pressure.addItem(stringPressure + static_cast<int>(i), moved(stringBows[i]), bowed, s.pressure == stringBows[i]);
                speed.addItem(stringSpeed + static_cast<int>(i), moved(stringBows[i]), bowed, s.speed == stringBows[i]);
            }
            strings.addSubMenu("Position", position, canString);
            strings.addSubMenu("Brightness", brightness, canString);
            strings.addSubMenu("Ring (plucked)", ring, canString && !bowed);
            strings.addSubMenu("Stiffness", stiffness, canString);
            strings.addSubMenu("Bow pressure", pressure, bowed);
            strings.addSubMenu("Bow speed", speed, bowed);
            strings.addSeparator();
            strings.addItem(cmdResetStrings, "Reset to the preset", canString && !s.isDefault());
            menu.addSubMenu("String settings", strings, canString, nullptr, canString && !s.isDefault());
        }
        // SoundFont (T2-02): a channel playing an .sf2 chooses which of its presets to play.
        if (const auto font = controller.rackSoundFont(info)) {
            juce::PopupMenu presets;
            const auto& list = font->presets;
            for (std::size_t i = 0; i < list.size() && i < static_cast<std::size_t>(maxShownPresets); ++i)
                presets.addItem(soundFontBase + static_cast<int>(i), juce::String(list[i].name) + "  (" + juce::String(list[i].bank) + ":" + juce::String(list[i].program) + ")", true, info.soundFontPreset == static_cast<int>(i));
            menu.addSubMenu("SoundFont preset", presets);
        }
        // Layer (T2-02): this channel's notes play the ticked channels together instead of a sound of its own.
        {
            const auto members = project().layerRows(row);
            const bool inOther = project().inLayer(row);
            juce::PopupMenu layer;
            for (int c = 0; c < project().channelCount; ++c) {
                if (c == row) continue;
                const bool member = ((members >> c) & 1u) != 0;
                layer.addItem(layerBase + c, juce::String(c + 1) + ". " + juce::String::fromUTF8(project().info[static_cast<std::size_t>(c)].name.c_str()),
                              !inOther && !project().info[static_cast<std::size_t>(c)].isLayer(), member);
            }
            layer.addSeparator();
            layer.addItem(cmdLayerClear, "Play this channel's own sound (no layer)", project().info[static_cast<std::size_t>(row)].isLayer());
            menu.addSubMenu("Layer channels", layer, !inOther, nullptr, members != 0);
        }
        juce::PopupMenu output;
        output.addItem(outputMaster, "Master", true, channel.output == rack::masterOutput);
        const auto& doc = controller.document();
        for (int t = 0; t < doc.trackCount(); ++t)
            output.addItem(outputBase + t, "Track " + juce::String(t + 1) + " - " + doc.tracks[static_cast<std::size_t>(t)].name, true, channel.output == t);
        menu.addSubMenu("Output", output);
        juce::PopupMenu choke;
        choke.addItem(chokeNone, "None", true, channel.chokeGroup == 0);
        for (int g = 1; g <= rack::maxChokeGroup; ++g) choke.addItem(chokeBase + g - 1, "Group " + juce::String(g), true, channel.chokeGroup == g);
        menu.addSubMenu("Choke group (cuts other sounds in the group)", choke);
        menu.addSeparator();
        const auto rows = targetsOf(row);
        const int n = static_cast<int>(rows.size());
        menu.addItem(cmdMute, "Mute", true, channel.mute);
        menu.addItem(cmdSolo, "Solo", true, channel.solo);
        menu.addItem(cmdDuplicate, n > 1 ? "Duplicate " + juce::String(n) + " channels" : juce::String("Duplicate channel"),
                     project().channelCount + n <= rack::maxChannels);
        const bool stepsOnly = std::none_of(rows.begin(), rows.end(), [&](int r) { return project().isNoteChannel(project().selectedPattern, r); });
        menu.addItem(cmdCopyRow, "Copy steps", stepsOnly); menu.addItem(cmdPasteRow, "Paste steps", stepsOnly && rowClipboard.has_value());
        juce::PopupMenu tools;
        tools.addItem(cmdFill2, "Fill every 2 steps"); tools.addItem(cmdFill4, "Fill every 4 steps"); tools.addItem(cmdFill8, "Fill every 8 steps");
        tools.addSeparator(); tools.addItem(cmdRotateLeft, "Rotate left"); tools.addItem(cmdRotateRight, "Rotate right");
        tools.addItem(cmdReverseRow, "Reverse steps");
        tools.addItem(cmdRepeat4, "Repeat first 4 steps"); tools.addItem(cmdRepeat8, "Repeat first 8 steps");
        tools.addItem(cmdRepeat16, "Repeat first 16 steps", length() > 16);
        menu.addSubMenu("Pattern tools", tools, stepsOnly);
        {   // PROD-04: the row loops on its own length inside the pattern.
            juce::PopupMenu lengths;
            const int own = rowLength(row);
            lengths.addItem(rowLengthBase, "Whole pattern (" + juce::String(length()) + " steps)", true, own == length());
            for (const int n : rowLengthChoices(length())) lengths.addItem(rowLengthBase + n, juce::String(n) + " steps", true, own == n);
            if (own < length() && own > 16 && own % 8 != 0) lengths.addItem(rowLengthBase + own, juce::String(own) + " steps", true, true);
            menu.addSubMenu(own < length() ? "Row length: " + juce::String(own) + " steps" : juce::String("Row length"), lengths, stepsOnly);
            juce::PopupMenu rates;
            const int rate = project().rowRate(project().selectedPattern, row);
            for (const int r : {3, 1, 0, 2, 4})   // slowest to fastest
                rates.addItem(rowRateBase + r, r == 0 ? juce::String("1x (the pattern's rate)") : juce::String(rack::rowRateNames[static_cast<std::size_t>(r)]), true, rate == r);
            menu.addSubMenu(rate != 0 ? "Row rate: " + juce::String(rack::rowRateNames[static_cast<std::size_t>(rate)]) : juce::String("Row rate"), rates, stepsOnly);
        }
        menu.addItem(cmdClearSteps, n > 1 ? "Clear notes and steps of " + juce::String(n) + " channels" : juce::String("Clear this channel (notes and steps)"));
        menu.addSeparator();
        menu.addItem(cmdMoveUp, "Move up", rows.front() > 0);
        menu.addItem(cmdMoveDown, "Move down", rows.back() + 1 < project().channelCount);
        menu.addItem(cmdDelete, n > 1 ? "Delete " + juce::String(n) + " channels" : juce::String("Delete channel"), project().channelCount > 0);
        return menu;
    }
    juce::PopupMenu outputMenu(int row) const {
        juce::PopupMenu menu;
        if (!project().validChannel(row)) return menu;
        const auto& channel = project().channels[static_cast<std::size_t>(row)];
        menu.addSectionHeader("Send this channel to");
        menu.addItem(outputMaster, "Master", true, channel.output == rack::masterOutput);
        const auto& doc = controller.document();
        for (int t = 0; t < doc.trackCount(); ++t)
            menu.addItem(outputBase + t, "Track " + juce::String(t + 1) + " - " + doc.tracks[static_cast<std::size_t>(t)].name, true, channel.output == t);
        return menu;
    }
    void showChannelMenu(int row) { launchMenu(channelMenu(row), nameRect(row), row); }
    void showOutputMenu(int row) { launchMenu(outputMenu(row), routeRect(row), row); }
    // Runs a command of `row`'s menu. When `row` is one of several selected channels the command acts on all of
    // them as one undo step, except Rename, Load sample and Copy steps, which only make sense for one.
    void runChannelCommand(int row, int id) {
        if (!project().validChannel(row)) return;
        if (id == cmdPianoRoll) { selectChannel(row); if (onOpenPianoRoll) onOpenPianoRoll(row); return; }
        const auto rows = targetsOf(row);
        if (id == cmdCopyRow && project().isNoteChannel(project().selectedPattern, row)) return;
        if (id == cmdCopyRow) { rowClipboard = project().pattern(project().selectedPattern).steps[static_cast<std::size_t>(row)]; pasteIsRange = false; return; }
        if (id == cmdPasteRow && rowClipboard) {
            runForRows(rows, "Paste steps", [pattern = project().selectedPattern, copied = std::make_shared<const rack::Project::StepRow>(*rowClipboard)](int r) {
                return command::PasteRackSteps{pattern, r, copied}; });
            changed(); return;
        }
        if (id == cmdDuplicate) {
            // From the bottom up, so each copy lands under its original; the copies become the selection.
            const int n = static_cast<int>(rows.size());
            if (project().channelCount + n > rack::maxChannels) return;
            std::vector<command::Command> copies;
            for (auto r = rows.rbegin(); r != rows.rend(); ++r) copies.push_back(command::DuplicateRackChannel{*r});
            const bool done = runCommands(copies, plural("Duplicate channel", rows));
            if (done) {
                marked = 0;
                for (int i = 0; i < n; ++i) marked |= bit(rows[static_cast<std::size_t>(i)] + i + 1);
                const auto at = std::find(rows.begin(), rows.end(), row) - rows.begin();
                selected = anchor = row + static_cast<int>(at) + 1;
            }
            changed(); return;
        }
        if (id == cmdSliceAttacks) {
            // The search runs on a worker; the slices arrive later, if the channel is still what was searched.
            juce::Component::SafePointer<ChannelRackGrid> safe(this);
            controller.findRackAttacks(row, [safe, row](const std::vector<std::int64_t>& bounds) {
                if (safe == nullptr) return;
                if (safe->runCommands({command::SliceRackChannel{row, bounds}}, "Slice channel")) safe->selectChannel(row + 1);
                safe->changed();
            });
            return;
        }
        if (id == cmdKeysAttacks) {
            juce::Component::SafePointer<ChannelRackGrid> safe(this);
            controller.findRackAttacks(row, [safe, row](const std::vector<std::int64_t>& bounds) {
                if (safe == nullptr) return;
                safe->runCommands({command::SetRackChannelKeySlices{row, bounds}}, "Slices on keys");
                safe->changed();
            }, false);
            return;
        }
        if (id == cmdLayerClear || (id >= layerBase && id < layerBase + rack::maxChannels)) {
            std::vector<int> members;
            const auto rows = project().layerRows(row);
            for (int c = 0; c < project().channelCount; ++c) if (((rows >> c) & 1u) != 0) members.push_back(c);
            if (id != cmdLayerClear) {
                const int c = id - layerBase;
                if (const auto found = std::find(members.begin(), members.end(), c); found != members.end()) members.erase(found);
                else members.insert(std::upper_bound(members.begin(), members.end(), c), c);
            } else members.clear();
            if (runCommands({command::SetRackChannelLayers{row, std::move(members)}}, "Change layer")) changed();
            return;
        }
        if (id == cmdClearResynth) {
            const auto index = static_cast<std::size_t>(row);
            const auto& channel = project().channels[index];
            if (project().info[index].isFile() && !channel.isInstrument() && channel.resynthesis.measured()
                && runCommands({command::SetRackChannelResynthesis{row}}, "Clear resynthesis measurement")) changed();
            return;
        }
        if (id == cmdResynth) {
            auto rs = project().channels[static_cast<std::size_t>(row)].resynthesis;
            std::vector<double> partials;
            for (int k = 0; k < rack::Resynthesis::maxPartials; ++k) partials.push_back(rs.partial(k));
            if (runCommands({command::SetRackChannelResynthesis{row, !rs.on, rs.position(), rs.fundamental(), std::move(partials)}}, "Change resynthesis")) changed();
            return;
        }
        if (id == cmdMeasureCustom) {
            askForSampleValue(row, SampleValue::resynthesisPosition);
            return;
        }
        if (id == cmdMeasureAtGrain || (id >= resynthMeasure && id < resynthMeasure + static_cast<int>(granularPositions.size()))) {
            const double position = id == cmdMeasureAtGrain
                ? project().channels[static_cast<std::size_t>(row)].granular.position
                : granularPositions[static_cast<std::size_t>(id - resynthMeasure)];
            measureResynthesis(row, position);
            return;
        }
        if (id >= rowRateBase && id < rowRateBase + rack::rowRateCount) {   // PROD-04
            const int rate = id - rowRateBase;
            runForRows(rows, "Set row rate", [rate, pattern = project().selectedPattern](int r) -> command::Command {
                return command::SetRackRowRate{pattern, r, rate}; });
            changed(); return;
        }
        if (id >= rowLengthBase && id <= rowLengthBase + rack::maxSteps) {   // PROD-04
            const int steps = id - rowLengthBase;
            runForRows(rows, steps == 0 ? "Row follows the pattern" : "Set row length", [steps, pattern = project().selectedPattern](int r) -> command::Command {
                return command::SetRackRowLength{pattern, r, steps}; });
            changed(); return;
        }
        if (id >= shapeBase && id < shapeBase + 900) {   // PARITY-28
            const auto& channel = project().channels[static_cast<std::size_t>(row)];
            if (!project().info[static_cast<std::size_t>(row)].isFile() || channel.isInstrument()) return;
            auto sh = channel.shape;
            if (id == cmdShapeReset) sh = rack::SampleShape{};
            if (id == cmdShapeReverse) { sh.reverse = !sh.reverse; if (sh.reverse) { sh.loop = false; sh.pingPong = false; sh.crossfadeMs = 0.0f; } }
            if (id == cmdShapeLoop) { sh.loop = !sh.loop; if (sh.loop) sh.reverse = false; else { sh.pingPong = false; sh.crossfadeMs = 0.0f; } }
            if (id == cmdShapePingPong) { sh.pingPong = !(sh.loop && sh.pingPong); sh.loop = true; sh.reverse = false; if (sh.pingPong) sh.crossfadeMs = 0.0f; }
            const auto turnsLoopOn = [&] { sh.loop = true; sh.reverse = false; };
            if (id >= shapeLoopStart && id < shapeLoopStart + static_cast<int>(shapeLoopStarts.size())) {
                sh.loopStart = shapeLoopStarts[static_cast<std::size_t>(id - shapeLoopStart)]; turnsLoopOn();
                if (sh.loopEnd - sh.loopStart < rack::SampleShape::minLoopSpan) sh.loopEnd = 1.0f;
            }
            if (id >= shapeLoopEnd && id < shapeLoopEnd + static_cast<int>(shapeLoopEnds.size())) {
                sh.loopEnd = shapeLoopEnds[static_cast<std::size_t>(id - shapeLoopEnd)]; turnsLoopOn();
                if (sh.loopEnd - sh.loopStart < rack::SampleShape::minLoopSpan) sh.loopStart = 0.0f;
            }
            if (id >= shapeCrossfade && id < shapeCrossfade + static_cast<int>(shapeCrossfades.size())) {
                sh.crossfadeMs = shapeCrossfades[static_cast<std::size_t>(id - shapeCrossfade)];
                if (sh.crossfadeMs > 0.0f) { turnsLoopOn(); sh.pingPong = false; }
            }
            if (id == cmdShapeEnvelope) sh.envelope = !sh.envelope;
            if (id == cmdShapeFilterOff) sh.filter = rack::SampleShape::filterOff;
            if (id == cmdShapeFilterLow) sh.filter = rack::SampleShape::filterLowPass;
            if (id == cmdShapeFilterHigh) sh.filter = rack::SampleShape::filterHighPass;
            const auto pick = [&](int base, const auto& list, float& field, bool turnsEnvelopeOn = false) {
                const auto i = static_cast<std::size_t>(id - base);
                if (id >= base && i < list.size()) { field = list[i]; if (turnsEnvelopeOn) sh.envelope = true; }
            };
            pick(shapeStart, shapeStarts, sh.start);
            pick(shapeFine, shapeFines, sh.fineCents);
            pick(shapeAttack, shapeAttacks, sh.attackMs, true);
            pick(shapeHold, shapeHolds, sh.holdMs, true);
            pick(shapeDecay, shapeDecays, sh.decayMs, true);
            pick(shapeSustain, shapeSustains, sh.sustain, true);
            pick(shapeRelease, shapeReleases, sh.releaseMs, true);
            if (id >= shapeCutoff && id < shapeCutoff + static_cast<int>(shapeCutoffs.size())) {
                sh.cutoff = shapeCutoffs[static_cast<std::size_t>(id - shapeCutoff)];
                if (sh.filter == rack::SampleShape::filterOff) sh.filter = rack::SampleShape::filterLowPass;
            }
            if (runCommands({command::SetRackChannelSampleShape{row, sh.start, sh.reverse, sh.fineCents, sh.envelope, sh.attackMs, sh.holdMs, sh.decayMs,
                                                                 sh.sustain, sh.releaseMs, static_cast<int>(sh.filter), sh.cutoff, sh.loop, sh.pingPong, sh.loopStart, sh.loopEnd, sh.crossfadeMs}},
                            id == cmdShapeReset ? "Reset sample shape" : "Change sample shape")) changed();
            return;
        }
        if (id >= drumBase && id < drumBase + 600) {   // INST-06
            const auto& channel = project().channels[static_cast<std::size_t>(row)];
            if (!playsDrum(channel)) return;
            auto d = channel.drum;
            if (id == cmdResetDrum) d = rack::Drum{};
            const auto pick = [&](int base, const auto& list, float& field) {
                const auto i = static_cast<std::size_t>(id - base);
                if (id >= base && i < list.size()) field = list[i];
            };
            pick(drumTune, drumTunes, d.tune);
            pick(drumDecay, drumDecays, d.decay);
            pick(drumPunch, drumPunches, d.punch);
            pick(drumNoise, drumNoises, d.noise);
            pick(drumTone, drumTones, d.tone);
            if (runCommands({command::SetRackChannelDrum{row, d.tune, d.decay, d.punch, d.noise, d.tone}},
                            id == cmdResetDrum ? "Reset drum settings" : "Change drum settings")) changed();
            return;
        }
        if (id >= soundFontBase && id < soundFontBase + maxShownPresets) {   // T2-02
            if (runCommands({command::SetRackChannelSoundFontPreset{row, id - soundFontBase}}, "Choose SoundFont preset")) changed();
            return;
        }
        if (id >= stringBase && id < stringBase + 700) {   // INST-05 part 6
            const auto& channel = project().channels[static_cast<std::size_t>(row)];
            if (!playsString(channel)) return;
            // As the menu shows them: the bow only on a bowed string, ring only on a plucked one.
            const bool bowChoice = id >= stringPressure, ringChoice = id >= stringRing && id < stringStiffness;
            if ((bowChoice && !bowsString(channel)) || (ringChoice && bowsString(channel))) return;
            auto s = channel.strings;
            if (id == cmdResetStrings) s = rack::Strings{};
            const auto pick = [&](int base, const auto& list, float& field) {
                const auto i = static_cast<std::size_t>(id - base);
                if (id >= base && i < list.size()) field = list[i];
            };
            pick(stringPosition, stringPositions, s.position);
            pick(stringBrightness, stringBrightnesses, s.brightness);
            pick(stringRing, stringRings, s.ring);
            pick(stringStiffness, stringStiffnesses, s.stiffness);
            pick(stringPressure, stringBows, s.pressure);
            pick(stringSpeed, stringBows, s.speed);
            if (runCommands({command::SetRackChannelStrings{row, s.position, s.brightness, s.ring, s.stiffness, s.pressure, s.speed}},
                            id == cmdResetStrings ? "Reset string settings" : "Change string settings")) changed();
            return;
        }
        if (id >= granularPreset && id < granularPreset + static_cast<int>(granularPresets.size())) {
            const auto index = static_cast<std::size_t>(row);
            const auto& channel = project().channels[index];
            if (!project().info[index].isFile() || channel.isInstrument()) return;
            const auto& preset = granularPresets[static_cast<std::size_t>(id - granularPreset)];
            if (runCommands({command::SetRackChannelGranular{row, true, channel.granular.position,
                              preset.grainMs, preset.density, preset.spray}}, "Apply granular preset")) changed();
            return;
        }
        if (id >= granularBase && id < granularPreset) {
            const auto index = static_cast<std::size_t>(row);
            const auto& channel = project().channels[index];
            if (!project().info[index].isFile() || channel.isInstrument()) return;
            auto g = channel.granular;
            switch (id) {
                case cmdCustomGrainPosition: askForSampleValue(row, SampleValue::grainPosition); return;
                case cmdCustomGrainLength: askForSampleValue(row, SampleValue::grainLength); return;
                case cmdCustomGrainDensity: askForSampleValue(row, SampleValue::grainDensity); return;
                case cmdCustomGrainSpray: askForSampleValue(row, SampleValue::grainSpray); return;
                default: break;
            }
            if (id == cmdResetGranular) {
                rack::Granular defaults;
                defaults.on = g.on;
                if (runCommands({command::SetRackChannelGranular{row, defaults.on, defaults.position,
                                  defaults.grainMs, defaults.density, defaults.spray}}, "Reset grain controls")) changed();
                return;
            }
            const auto pick = [&](int base, const auto& list, float& field) {
                const auto i = static_cast<std::size_t>(id - base);
                if (id >= base && i < list.size()) { field = list[i]; g.on = true; }
            };
            if (id == cmdGrainFromMeasurement) {
                if (!channel.resynthesis.measured()) return;
                g.position = channel.resynthesis.position();
                g.on = true;
            }
            if (id == cmdGranular) g.on = !g.on;
            pick(granularPosition, granularPositions, g.position);
            pick(granularLength, granularLengths, g.grainMs);
            pick(granularDensity, granularDensities, g.density);
            pick(granularSpray, granularSprays, g.spray);
            if (runCommands({command::SetRackChannelGranular{row, g.on, g.position, g.grainMs, g.density, g.spray}}, "Change granular")) changed();
            return;
        }
        if (id == cmdEditZones) {
            if (!project().info[static_cast<std::size_t>(row)].hasZones()) return;
            auto editor = std::make_unique<KeyZoneEditor>(controller, row);
            juce::Component::SafePointer<ChannelRackGrid> safe(this);
            editor->onChanged = [safe] { if (safe != nullptr) safe->changed(); };
            if (zoneEditorLauncher) { zoneEditorLauncher(std::move(editor), nameRect(row)); return; }
            juce::CallOutBox::launchAsynchronously(std::move(editor), localAreaToGlobal(nameRect(row)), nullptr);
            return;
        }
        if (id == cmdKeys4 || id == cmdKeys8 || id == cmdKeys16 || id == cmdKeysClear) {
            const int count = id == cmdKeys4 ? 4 : id == cmdKeys8 ? 8 : 16;
            const auto& info = project().info[static_cast<std::size_t>(row)];
            const auto* clip = controller.rackChannelAudio(row);
            std::vector<std::int64_t> bounds;
            if (id != cmdKeysClear) {
                if (clip == nullptr) return;
                const std::int64_t start = info.wholeSample() ? 0 : info.sliceStart;
                bounds = rack_channel::equalSlices(start, info.wholeSample() ? static_cast<std::int64_t>(clip->frames) : info.sliceEnd, count);
            }
            runCommands({command::SetRackChannelKeySlices{row, bounds}}, "Slices on keys");
            changed(); return;
        }
        if (id == cmdSlice4 || id == cmdSlice8 || id == cmdSlice16) {
            const int count = id == cmdSlice4 ? 4 : id == cmdSlice8 ? 8 : 16;
            const auto& info = project().info[static_cast<std::size_t>(row)];
            const auto* clip = controller.rackChannelAudio(row);
            if (clip == nullptr) return;
            const std::int64_t start = info.wholeSample() ? 0 : info.sliceStart;
            const std::int64_t end = info.wholeSample() ? static_cast<std::int64_t>(clip->frames) : info.sliceEnd;
            if (runCommands({command::SliceRackChannel{row, rack_channel::equalSlices(start, end, count)}}, "Slice channel")) selectChannel(row + 1);
            changed(); return;
        }
        if (id >= cmdFill2 && id <= cmdRepeat16) {
            runForRows(rows, "Edit channel steps", [id, pattern = project().selectedPattern](int r) -> command::Command {
                if (id == cmdFill2 || id == cmdFill4 || id == cmdFill8) return command::FillRackSteps{pattern, r, id == cmdFill2 ? 2 : id == cmdFill4 ? 4 : 8};
                if (id == cmdRotateLeft || id == cmdRotateRight) return command::RotateRackSteps{pattern, r, id == cmdRotateLeft ? -1 : 1};
                if (id == cmdReverseRow) return command::ReverseRackSteps{pattern, r};
                return command::RepeatRackSteps{pattern, r, id == cmdRepeat4 ? 4 : id == cmdRepeat8 ? 8 : 16};
            }); changed(); return;
        }
        if (id == cmdRename) {
            const auto track = controller.document().trackId(TrackRole::rack, row);
            const auto scope = controller.document().identityScope;
            askForName("Rename channel", project().info[static_cast<std::size_t>(row)].name,
                                       [this, track, scope](const juce::String& name) {
                                           const auto& d = controller.document();
                                           if (d.identityScope != scope) return;
                                           const int row = d.trackSlot(track, TrackRole::rack);
                                           if (row < 0) return;
                                           runCommands({command::RenameRackChannel{row, name}}, "Rename channel");
                                           repaint(); if (onStructureChanged) onStructureChanged(); });
        } else if (id == cmdMute) toggleMute(row);
        else if (id == cmdSolo) toggleSolo(row);
        else if (id == cmdClearSteps) {
            runForRows(rows, plural("Clear channel", rows), [pattern = project().selectedPattern](int r) { return command::ClearRackSteps{pattern, r}; }); repaint();
        } else if (id == cmdMoveUp || id == cmdMoveDown) {
            // The selected channels move together, keeping their order and the gaps between them.
            const int delta = id == cmdMoveUp ? -1 : 1;
            if ((delta < 0 && rows.front() == 0) || (delta > 0 && rows.back() + 1 >= project().channelCount)) return;
            std::vector<command::Command> moves;
            if (delta < 0) { for (const int r : rows) moves.push_back(command::MoveRackChannel{r, r - 1}); }
            else for (auto r = rows.rbegin(); r != rows.rend(); ++r) moves.push_back(command::MoveRackChannel{*r, *r + 1});
            const bool done = runCommands(moves, plural("Move channel", rows));
            if (done && isChannelSelected(row)) {
                marked = delta < 0 ? marked >> 1 : marked << 1;
                selected = row + delta; anchor = clampRow(anchor + delta);
            } else if (done) selectChannel(row + delta);
            changed();
        } else if (id == cmdDelete) {
            std::vector<command::Command> removals;
            for (auto r = rows.rbegin(); r != rows.rend(); ++r) removals.push_back(command::RemoveRackChannel{*r});
            const bool done = runCommands(removals, plural("Delete channel", rows));
            if (done) {
                // Deleting another channel keeps the selected one; deleting the selection selects the channel
                // that took the place of the first one deleted.
                const bool other = rows.size() == 1 && rows.front() != selected;
                const int next = other ? selected - (rows.front() < selected ? 1 : 0) : rows.front();
                selected = -1; marked = 0;
                selectChannel(next);
            }
            changed();
        } else if (id == cmdSilent) { runForRows(rows, plural("Silence channel", rows), [](int r) { return command::SilenceRackChannel{r}; }); changed(); }
        else if (id == cmdLoadSample) chooseSample(row);
        else if (id == cmdLoadMultisample) chooseMultisample(row);
        else if (id == cmdPluginEditor) { if (onOpenPluginEditor) onOpenPluginEditor(row); }
        else if (id == cmdChannelMacros) { if (onOpenChannelMacros) onOpenChannelMacros(row); }
        else if (id >= starterBase && id < outputMaster) {
            const auto index = static_cast<std::size_t>(id - starterBase);
            if (index < starterSamples.size()) command::loadRackSample(controller, starterSamples[index].file, row);
        }
        else if (id >= pluginBase && id < granularBase) { if (onChoosePlugin) onChoosePlugin(row, id - pluginBase); changed(); }
        else if (id >= synthBase && id < synthBase + alien::presetCount) {
            const int preset = id - synthBase;
            runForRows(rows, "Change channel instrument", [preset](int r) { return command::SetRackChannelSynth{r, preset}; });
            changed(); preview(row);
        }
        else if (id >= builtinBase && id < builtinBase + static_cast<int>(rack::builtinSounds.size())) {
            const auto& sound = rack::builtinSounds[static_cast<std::size_t>(id - builtinBase)];
            runForRows(rows, rows.size() == 1 ? "Change channel sound" : "Change channel sounds", [&sound](int r) { return command::SetRackChannelSound{r, sound.id}; });
            changed(); preview(row);
        } else if (id == outputMaster || (id >= outputBase && id < outputBase + rack::maxOutputTrack + 1)) {
            const int output = id == outputMaster ? rack::masterOutput : id - outputBase;
            runForRows(rows, plural("Route channel", rows), [output](int r) { return command::SetRackChannelOutput{r, output}; });
            repaint();
        } else if (id == chokeNone || (id >= chokeBase && id < chokeBase + rack::maxChokeGroup)) {
            const int group = id == chokeNone ? 0 : id - chokeBase + 1;
            runForRows(rows, "Change choke group", [group](int r) { return command::SetRackChannelChoke{r, group}; });
            repaint();
        }
    }
    void addChannelWithSound(const juce::String& soundId) {
        if (project().channelCount >= rack::maxChannels) return;
        const auto* name = rack::builtinDisplayName(soundId.toStdString());
        if (name == nullptr) return;
        if (runCommands({command::AddRackChannel{soundId}}, "Add channel")) {
            selected = anchor = project().channelCount - 1; marked = bit(selected);
            preview(selected);
        }
        changed();
    }
    void addSynthChannel(int preset) {
        if (project().channelCount >= rack::maxChannels || preset < 0 || preset >= alien::presetCount) return;
        if (runCommands({command::AddRackSynthChannel{preset}}, "Add synth channel")) {
            selected = anchor = project().channelCount - 1; marked = bit(selected);
            changed();
            if (onOpenPianoRoll) onOpenPianoRoll(selected);
        }
    }
    void addChannelWithFile() {
        if (project().channelCount >= rack::maxChannels) return;
        if (runCommands({command::AddRackChannel{}}, "Add channel")) {
            selected = anchor = project().channelCount - 1; marked = bit(selected);
            changed();
            chooseSample(selected);
        }
    }
    // Sound > Starter Pack: the samples that ship with Alien Studio, one submenu per category.
    // The list is read when the menu is built, so a pack added or removed while running is noticed.
    juce::PopupMenu starterMenu(const rack::ChannelInfo& info) const {
        starterSamples = starterPack::drumSamples(starterFolder);
        juce::PopupMenu menu, category;
        juce::String current;
        for (std::size_t i = 0; i < starterSamples.size(); ++i) {
            const auto& sample = starterSamples[i];
            if (sample.category != current) {
                if (current.isNotEmpty()) menu.addSubMenu(current, category);
                category = {}; current = sample.category;
            }
            category.addItem(starterBase + static_cast<int>(i), sample.file.getFileNameWithoutExtension(), true,
                             info.sample == sample.file.getFullPathName().toStdString());
        }
        if (current.isNotEmpty()) menu.addSubMenu(current, category);
        if (starterSamples.empty()) menu.addItem(starterBase - 1, "Starter Pack not found next to Alien Studio", false);
        return menu;
    }
    // Where the Starter Pack is; tests point it at the source folder.
    juce::File starterFolder = starterPack::folder();
    void chooseSample(int row) {
        const auto drums = starterFolder.getChildFile("Drums");
        chooser = std::make_unique<juce::FileChooser>("Load a sample or SoundFont into this channel", drums.isDirectory() ? drums : juce::File{}, soundFontWildcard());
        juce::Component::SafePointer<ChannelRackGrid> safe(this);
        chooser->launchAsync(juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles,
            [safe, row](const juce::FileChooser& result) {
                if (safe != nullptr && result.getResult().existsAsFile()) command::loadRackSample(safe->controller, result.getResult(), row);
            });
    }
    // Tests answer the file chooser through this; it gets the files the person picked.
    std::function<void(std::function<void(std::vector<juce::File>)>)> multisampleChooser;
    void chooseMultisample(int row) {
        juce::Component::SafePointer<ChannelRackGrid> safe(this);
        auto picked = [safe, row](std::vector<juce::File> files) {
            if (safe != nullptr && !files.empty()) command::loadRackMultisample(safe->controller, std::move(files), row);
        };
        if (multisampleChooser) { multisampleChooser(std::move(picked)); return; }
        chooser = std::make_unique<juce::FileChooser>("Choose 2 to " + juce::String(rack::maxKeyZones)
            + " samples for this channel's keys (names with a note, like Piano_C4, set each file's key)", juce::File{}, audio_import::wildcard);
        chooser->launchAsync(juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles | juce::FileBrowserComponent::canSelectMultipleItems,
            [picked](const juce::FileChooser& result) {
                std::vector<juce::File> files;
                for (const auto& file : result.getResults()) if (file.existsAsFile()) files.push_back(file);
                picked(std::move(files));
            });
    }
    void measureResynthesis(int row, double position) {
        // The controller validates the sample again after the worker finishes.
        juce::Component::SafePointer<ChannelRackGrid> safe(this);
        controller.measureRackResynthesis(row, position, [safe, row, position](const resynthesis::Analysis& found) {
            if (safe == nullptr) return;
            safe->runCommands({command::resynthesisOf(row, position, found)}, "Resynthesize channel");
            safe->changed();
        });
    }

    enum class SampleValue { grainPosition, grainLength, grainDensity, grainSpray, resynthesisPosition };

    void askForSampleValue(int row, SampleValue setting) {
        const auto& document = controller.document();
        const auto track = document.trackId(TrackRole::rack, row);
        const auto index = static_cast<std::size_t>(row);
        const auto expected = project().info[index];
        const auto& channel = project().channels[index];
        if (!expected.isFile() || channel.isInstrument()) return;
        const bool measure = setting == SampleValue::resynthesisPosition;
        auto grainField = &rack::Granular::position;
        double scale = 100.0, minimum = 0.0, maximum = 100.0;
        juce::String unit = " percent";
        juce::String label = measure ? "Resynthesis position" : "Grain position";
        switch (setting) {
            case SampleValue::grainLength:
                grainField = &rack::Granular::grainMs;
                scale = 1.0;
                minimum = rack::Granular::minGrainMs;
                maximum = rack::Granular::maxGrainMs;
                unit = " ms";
                label = "Grain length";
                break;
            case SampleValue::grainDensity:
                grainField = &rack::Granular::density;
                scale = 1.0;
                minimum = rack::Granular::minDensity;
                maximum = rack::Granular::maxDensity;
                unit = " grains per second";
                label = "Grain density";
                break;
            case SampleValue::grainSpray:
                grainField = &rack::Granular::spray;
                label = "Grain spray";
                break;
            case SampleValue::grainPosition:
            case SampleValue::resynthesisPosition:
                break;
        }
        const auto previousMeasurement = channel.resynthesis;
        const auto current = measure && previousMeasurement.measured() ? previousMeasurement.position() : channel.granular.*grainField;
        const juce::String range = juce::String(minimum, 0) + " to " + juce::String(maximum, 0) + unit;
        const juce::String initialText(current * scale, 4);
        juce::Component::SafePointer<ChannelRackGrid> safe(this);
        askForName(label + " (" + range + ")", initialText,
            [safe, track, scope = document.identityScope, expected, current, initialText, measure, previousMeasurement,
             grainField, scale, minimum, maximum, range, label](const juce::String& text) {
                if (safe == nullptr) return;
                const auto& document = safe->controller.document();
                if (scope != document.identityScope) return;
                const int row = document.trackSlot(track, TrackRole::rack);
                if (row < 0) return;
                const auto index = static_cast<std::size_t>(row);
                const auto& channel = safe->project().channels[index];
                if (safe->project().info[index] != expected || channel.isInstrument()) return;

                const auto input = text.trim();
                const double value = input.getDoubleValue();
                if (!input.containsAnyOf("0123456789") || !input.containsOnly("0123456789.")
                    || input.indexOfChar('.') != input.lastIndexOfChar('.') || !(value >= minimum && value <= maximum)) {
                    if (safe->onMessage) safe->onMessage("Enter a value from " + range + ".");
                    return;
                }
                const double settingValue = input == initialText ? current : value / scale;
                if (measure) {
                    if (channel.resynthesis == previousMeasurement) safe->measureResynthesis(row, settingValue);
                    return;
                }
                auto grain = channel.granular;
                if (grain.*grainField != current) return;
                grain.*grainField = static_cast<float>(settingValue);
                if (safe->runCommands({command::SetRackChannelGranular{row, true, grain.position,
                                      grain.grainMs, grain.density, grain.spray}}, "Set " + label.toLowerCase())) safe->changed();
            });
    }

    void askForName(const juce::String& title, const juce::String& current, std::function<void(const juce::String&)> done) {
        if (nameRequester) { nameRequester(title, current, std::move(done)); return; }
        auto* window = new juce::AlertWindow(title, "", juce::MessageBoxIconType::NoIcon, this);
        window->addTextEditor("name", current);
        window->addButton("OK", 1, juce::KeyPress(juce::KeyPress::returnKey));
        window->addButton("Cancel", 0, juce::KeyPress(juce::KeyPress::escapeKey));
        juce::Component::SafePointer<ChannelRackGrid> safe(this);
        window->enterModalState(true, juce::ModalCallbackFunction::create([safe, window, done = std::move(done)](int result) {
            // The window still exists while its callback runs; the grid may not.
            if (safe != nullptr && result == 1) done(window->getTextEditorContents("name").trim());
        }), true);
    }

    // ---- painting ------------------------------------------------------------------
    void paint(juce::Graphics& g) override {
        namespace col = ui::colours;
        g.fillAll(col::surface);
        const auto& p = project();
        const auto& pattern = p.pattern(p.selectedPattern);
        const int cell = cellWidth(), rows = p.channelCount, rh = rowHeight();
        const int len = pattern.length;

        // Persistent column labels make the compact channel controls discoverable.
        g.setColour(col::textDim); g.setFont(ui::font(9.0f, true));
        g.drawText("CHANNEL", nameLeft, 0, nameWidth(), rulerHeight, juce::Justification::centred);
        g.drawText("PAN", panX - 14, 0, 28, rulerHeight, juce::Justification::centred);
        g.drawText("VOL", volumeX - 14, 0, 28, rulerHeight, juce::Justification::centred);
        g.drawText("SOLO", soloX() - 18, 0, 36, rulerHeight, juce::Justification::centred);
        g.drawText("OUT", routeX() - 14, 0, 28, rulerHeight, juce::Justification::centred);
        // Ruler: a number at every beat, a stronger line at every bar.
        g.setColour(col::raised);
        g.fillRect(juce::Rectangle<int>(headerWidth(), 0, getWidth() - headerWidth(), rulerHeight));
        {
            juce::Graphics::ScopedSaveState state(g);
            g.reduceClipRegion(headerWidth(), 0, getWidth() - headerWidth(), getHeight());
            g.setFont(ui::monoFont(10.5f));
            for (int s = 0; s < len; ++s) {
                const int x = stepLeft(s);
                if (x + cell < headerWidth() || x > getWidth()) continue;
                if (s % 4 == 0) {
                    g.setColour(s % 16 == 0 ? col::textDim : col::textFaint);
                    g.drawText(juce::String(s / 4 + 1), x + 3, 0, cell * 4 - 3, rulerHeight, juce::Justification::centredLeft, false);
                }
                if (s == playhead) { g.setColour(col::warning.withAlpha(0.9f)); g.fillRect(x + 1, rulerHeight - 3, cell - 2, 3); }
            }
        }
        // Rows (scrolled; the ruler stays put).
        juce::Graphics::ScopedSaveState rowsState(g);
        g.reduceClipRegion(0, rulerHeight, getWidth(), juce::jmax(0, getHeight() - rulerHeight));
        for (int row = 0; row < rows; ++row) {
            const auto bounds = rowBounds(row);
            if (bounds.getBottom() <= rulerHeight || bounds.getY() >= getHeight()) continue;
            const auto& channel = p.channels[static_cast<std::size_t>(row)];
            const bool audible = p.audible(row);
            const auto colour = ui::trackColour(row);
            g.setColour(row == selected ? col::raised : isChannelSelected(row) ? col::raised.withAlpha(0.7f)
                                                       : (row % 2 == 0 ? col::surface : col::raised.withAlpha(0.35f)));
            g.fillRect(bounds);
            if (row == selected) { g.setColour(colour); g.fillRect(0, bounds.getY(), 3, bounds.getHeight()); }
            g.setColour(col::line);
            g.drawHorizontalLine(bounds.getBottom() - 1, 0.0f, static_cast<float>(getWidth()));
            paintHeader(g, row, channel, audible, colour);
            juce::Graphics::ScopedSaveState state(g);
            g.reduceClipRegion(headerWidth(), bounds.getY(), getWidth() - headerWidth(), rh);
            if (const auto& sequence = pattern.notes[static_cast<std::size_t>(row)]) {
                int low = 127, high = 0;
                for (std::size_t n = 0; n < sequence->notes.size(); ++n) { low = std::min(low, sequence->notes[n].pitch); high = std::max(high, sequence->notes[n].pitch); }
                for (std::size_t n = 0; n < sequence->notes.size(); ++n) {
                    const auto& note = sequence->notes[n];
                    g.setColour(ui::noteColourFor(note.pitch).value_or(colour).withAlpha(audible ? 0.9f : 0.35f));
                    const float x = static_cast<float>(stepLeft(0) + note.startStep * cellWidth());
                    const float y = static_cast<float>(bounds.getBottom() - 6)
                        - static_cast<float>(note.pitch - low) / static_cast<float>(std::max(1, high - low)) * static_cast<float>(rh - 14);
                    g.fillRoundedRectangle(x, y, std::max(2.0f, static_cast<float>(note.lengthSteps * cellWidth()) - 1), 3.0f, 1.0f);
                }
                g.setColour(colour.withAlpha(audible ? 0.9f : 0.35f));
                if (sequence->notes.size() == 0) g.drawText("Piano roll (empty) - click to edit", bounds.withTrimmedLeft(headerWidth() + 8), juce::Justification::centredLeft);
                continue;
            }
            // PROD-04: a shorter row shows its loop again, faded, past its end; its own playhead wraps with it.
            const int own = std::max(1, pattern.rowLength(row));
            const auto rate = static_cast<std::size_t>(pattern.rowRate(row));
            const int rowHead = playhead < 0 ? -1 : ((playhead / rack::rowRateDown[rate]) * rack::rowRateUp[rate]) % own;
            for (int s = 0; s < len; ++s) {
                const auto r = cellBounds(row, s);
                if (r.getRight() < headerWidth() || r.getX() > getWidth()) continue;
                paintCell(g, r.toFloat().withTrimmedLeft(s % 4 == 0 ? 3.5f : 1.5f).withTrimmedRight(1.5f).reduced(0.0f, 3.5f), pattern.steps[static_cast<std::size_t>(row)][static_cast<std::size_t>(s % own)],
                          s, colour, audible, s < own && rowHead == s);
                if (s >= own) { g.setColour(col::surface.withAlpha(0.62f)); g.fillRect(r); }
            }
            if (own < len) {
                g.setColour(colour.withAlpha(0.9f));
                g.fillRect(stepLeft(own) - 1, bounds.getY() + 3, 2, rh - 6);
            }
        }
        if (rows == 0) {
            g.setColour(col::textFaint);
            g.setFont(ui::font(14.0f));
            g.drawText("This rack has no channels. Use + Channel to add one.", getLocalBounds().withTrimmedTop(rulerHeight), juce::Justification::centred);
        }
        // The selected range, and the cursor while the keyboard is here.
        if (rows > 0 && (ranged || hasKeyboardFocus(true))) {
            juce::Graphics::ScopedSaveState state(g);
            g.reduceClipRegion(headerWidth(), rulerHeight, stepAreaWidth(), visibleRowsHeight());
            if (ranged)
                for (const int row : selectedChannels()) {
                    const auto area = cellBounds(row, rangeStart()).getUnion(cellBounds(row, rangeEnd())).toFloat().reduced(1.0f);
                    g.setColour(col::accent.withAlpha(0.18f));
                    g.fillRoundedRectangle(area, 4.0f);
                    g.setColour(col::accent);
                    g.drawRoundedRectangle(area, 4.0f, 1.0f);
                }
            if (hasKeyboardFocus(true)) {
                g.setColour(col::text);
                g.drawRoundedRectangle(cellBounds(selected, cursor).toFloat().reduced(1.0f), 4.0f, 1.6f);
            }
        }
        // The pattern ends here: gap past the last step is the rack's background.
        g.setColour(col::line);
        g.drawVerticalLine(headerWidth() - 1, static_cast<float>(rulerHeight), static_cast<float>(getHeight()));
        if (drag == Drag::knob) paintKnobReadout(g);
    }

    bool keyPressed(const juce::KeyPress& key) override {
        const auto mods = key.getModifiers();
        if (mods.isAltDown()) return false;
        const auto code = key.getKeyCode();
        if (!mods.isCommandDown()) return stepKey(code, mods.isShiftDown());
        if (code == juce::KeyPress::leftKey || code == juce::KeyPress::rightKey) { moveRange(code == juce::KeyPress::leftKey ? -1 : 1); return true; }
        if (code == 'C' || code == 'c') {
            if (ranged) copyRange();
            else runChannelCommand(selected, cmdCopyRow);
            return true;
        }
        if (code == 'V' || code == 'v') {
            if (pasteIsRange) pasteRange();
            else runChannelCommand(selected, cmdPasteRow);
            return true;
        }
        if (code == 'D' || code == 'd') { runChannelCommand(selected, cmdDuplicate); return true; }
        if (code == 'P' || code == 'p') { runChannelCommand(selected, cmdPianoRoll); return true; }
        if (code == 'A' || code == 'a') { selectAllChannels(); return true; }
        return false;
    }

    void mouseDown(const juce::MouseEvent& e) override {
        grabKeyboardFocus();
        const auto point = e.getPosition();
        drag = Drag::none;
        if (onNameEdge(point) && !e.mods.isPopupMenu()) {
            if (e.getNumberOfClicks() >= 2) { setNameColumnWidth(fittedNameWidth()); return; }
            drag = Drag::nameColumn; nameStartWidth = nameWidth(); nameStartX = point.x;
            return;
        }
        const int row = rowAt(point.y);
        if (row < 0) return;
        if (point.x < headerWidth()) {
            // Ctrl-click and Shift-click on the name or the lamp change which channels are selected.
            const bool selecting = nameRect(row).contains(point) || lampRect(row).expanded(3).contains(point);
            if (selecting && !e.mods.isPopupMenu() && e.mods.isCommandDown()) { toggleChannelSelection(row); return; }
            if (selecting && !e.mods.isPopupMenu() && e.mods.isShiftDown()) { extendSelection(row); return; }
            // The controls of a selected channel act on the whole selection, so they keep it.
            const bool control = muteRect(row).expanded(4).contains(point) || soloRect(row).contains(point) || routeRect(row).contains(point)
                || panRect(row).contains(point) || volumeRect(row).contains(point) || e.mods.isPopupMenu();
            if (control) focusChannel(row); else selectChannel(row);
            if (muteRect(row).expanded(4).contains(point)) { if (e.mods.isPopupMenu()) toggleSolo(row); else toggleMute(row); return; }
            if (soloRect(row).contains(point)) { toggleSolo(row); return; }
            if (routeRect(row).contains(point)) { showOutputMenu(row); return; }
            if (panRect(row).contains(point) || volumeRect(row).contains(point)) {
                const bool pan = panRect(row).contains(point);
                if (e.getNumberOfClicks() >= 2) { resetKnob(row, pan); return; }
                if (e.mods.isPopupMenu()) { showChannelMenu(row); return; }
                beginKnob(row, pan, point.y);
                return;
            }
            if (e.mods.isPopupMenu()) { showChannelMenu(row); return; }
            if (e.getNumberOfClicks() >= 2) { runChannelCommand(row, cmdRename); return; }
            if (nameRect(row).contains(point)) preview(row);
            return;
        }
        const int step = stepAtX(point.x);
        if (step < 0) return;
        const bool noteRow = project().isNoteChannel(project().selectedPattern, row);
        const bool modified = e.mods.isCommandDown() || e.mods.isShiftDown() || e.mods.isAltDown();
        if (modified && !noteRow && !e.mods.isPopupMenu()) {
            if (e.mods.isCommandDown()) {   // Ctrl-drag selects a range of steps
                focusChannel(row);
                cursor = rangeAnchor = step;
                ranged = true;
                drag = Drag::range; lastRow = rangeRow = row;
            } else {   // Shift-drag changes pitch, Alt-drag velocity, of a step that is on
                if (step >= rowLength(row) || !stepOf(row, step).on) return;
                focusChannel(row);
                clearRange();
                cursor = step;
                drag = e.mods.isShiftDown() ? Drag::pitch : Drag::velocity;
                strokeKey = "rack-stroke-" + juce::String(++strokeCounter);
                lastRow = row; lastStep = step; dragStartY = point.y;
                const auto& value = stepOf(row, step);
                dragStartValue = drag == Drag::pitch ? value.pitch : value.velocity;
                if (drag == Drag::pitch) preview(row, value.velocity / 127.0f, value.pitch);
            }
            describeCursor();
            repaint();
            return;
        }
        clearRange();
        cursor = step;
        beginStroke(row, step, e.mods.isPopupMenu());
        describeCursor();
    }
    void mouseDrag(const juce::MouseEvent& e) override {
        if (drag == Drag::range) {
            const auto point = e.getPosition();
            cursor = juce::jlimit(0, length() - 1, (juce::jmax(headerWidth(), point.x) - headerWidth() + scrollX) / cellWidth());
            const int row = clampRow(point.y < rulerHeight ? 0 : (point.y - rulerHeight + scrollY) / rowHeight());
            if (row != lastRow) {
                lastRow = row;
                anchor = rangeRow;
                extendSelection(row);
            }
            describeCursor();
            repaint();
        } else if (drag == Drag::pitch || drag == Drag::velocity) {
            dragStepValue(e.getPosition().y);
        } else if (drag == Drag::steps) {
            const auto point = e.getPosition();
            const int row = point.y < rulerHeight ? 0 : (point.y - rulerHeight + scrollY) / rowHeight();
            int step = (point.x - headerWidth() + scrollX) / cellWidth();
            if (point.x < headerWidth()) step = 0;
            continueStroke(row, step);
        } else if (drag == Drag::knob) {
            dragKnob(e.getPosition().y, e.mods.isShiftDown());
        } else if (drag == Drag::nameColumn) {
            setNameColumnWidth(nameStartWidth + e.getPosition().x - nameStartX);
        }
    }
    void mouseUp(const juce::MouseEvent&) override {
        if (drag == Drag::knob) repaint();
        if (drag == Drag::velocity) {   // heard once, at the level it was left at
            const auto& value = stepOf(lastRow, lastStep);
            preview(lastRow, value.velocity / 127.0f, value.pitch);
        }
        drag = Drag::none;
    }
    void mouseMove(const juce::MouseEvent& e) override {
        hover = e.getPosition();
        setMouseCursor(onNameEdge(hover) ? juce::MouseCursor::LeftRightResizeCursor : juce::MouseCursor::NormalCursor);
    }
    void mouseExit(const juce::MouseEvent&) override { hover = {-1, -1}; }
    void mouseWheelMove(const juce::MouseEvent& e, const juce::MouseWheelDetails& wheel) override {
        const int row = rowAt(e.getPosition().y);
        if (ui::wheelMovesControls && row >= 0 && e.getPosition().x < headerWidth() && (panRect(row).contains(e.getPosition()) || volumeRect(row).contains(e.getPosition()))) {
            const bool pan = panRect(row).contains(e.getPosition());
            nudgeKnob(row, pan, wheel.deltaY * (pan ? 0.4f : 0.25f));
            return;
        }
        const float amount = wheel.deltaX != 0.0f ? wheel.deltaX : (e.mods.isShiftDown() ? wheel.deltaY : 0.0f);
        if (amount != 0.0f && maxScroll() > 0) setScrollPosition(scrollX - static_cast<int>(amount * 400.0f));
        else if (amount == 0.0f && wheel.deltaY != 0.0f && maxScrollY() > 0) setScrollPositionY(scrollY - static_cast<int>(wheel.deltaY * 400.0f));
        else juce::Component::mouseWheelMove(e, wheel);
    }
    void resized() override {
        scrollX = juce::jlimit(0, maxScroll(), scrollX);
        scrollY = juce::jlimit(0, maxScrollY(), scrollY);
    }

    juce::String getTooltip() override {
        const int row = rowAt(hover.y);
        if (onNameEdge(hover)) return "Drag to resize the name column; double-click to fit the longest name";
        if (row < 0) return hover.y >= 0 && hover.y < rulerHeight && hover.x >= headerWidth() ? juce::String("Step numbers: one per beat") : juce::String();
        if (hover.x >= headerWidth()) {
            if (project().isNoteChannel(project().selectedPattern, row)) return "Piano-roll notes: click to edit lengths, chords and timing. Clear channel returns this row to steps.";
            const int step = stepAtX(hover.x);
            if (step < 0) return {};
            const auto& s = project().pattern(project().selectedPattern).steps[static_cast<std::size_t>(row)][static_cast<std::size_t>(step)];
            return s.on ? "Step " + juce::String(step + 1) + ": velocity " + juce::String(s.velocity) + ", pan " + panText(s.pan)
                          + ", pitch " + juce::String(s.pitch) + ", chance " + juce::String(s.probability) + "%"
                          + (s.condition != 0 ? ", plays " + juce::String(rack::conditionNames[static_cast<std::size_t>(std::min<int>(s.condition, rack::conditionCount - 1))])
                                              : juce::String()) + ". Shift-drag for pitch, Alt-drag for velocity, Ctrl-drag to select, right-drag to erase."
                        : "Click or drag to paint steps, right-drag to erase, Ctrl-drag to select";
        }
        if (muteRect(row).expanded(4).contains(hover)) return "Mute (left click) or solo (right click) this channel";
        if (soloRect(row).contains(hover)) return "Solo this channel";
        if (routeRect(row).contains(hover)) return "Output: click to send this channel to the master or to a Session track";
        if (panRect(row).contains(hover)) return "Channel pan: drag up or down, double-click to centre";
        if (volumeRect(row).contains(hover)) return "Channel volume: drag up or down, double-click to reset";
        if (lampRect(row).expanded(3).contains(hover))
            return "Lit for the selected channels. Ctrl-click to add or remove one, Shift-click for a range, Ctrl+A for all; the graph editor edits the one marked in the row's colour";
        if (sampleOffline(row)) return "The sample file " + sampleFileName(row) + " is missing. Use Relink audio on the Session tab, or right-click to load another.";
        return soundDescription(row) + ". Click to hear and select this sound, Ctrl-click or Shift-click to select several. Double-click to rename, right-click for more.";
    }

private:
    enum class Drag { none, steps, knob, nameColumn, range, pitch, velocity };

    const rack::Step& stepOf(int row, int step) const {
        return project().pattern(project().selectedPattern).steps[static_cast<std::size_t>(row)][static_cast<std::size_t>(step)];
    }
    // The selected channels that have steps to edit (not piano-roll rows).
    std::vector<int> stepRows() const {
        std::vector<int> rows;
        for (const int row : selectedChannels())
            if (!project().isNoteChannel(project().selectedPattern, row)) rows.push_back(row);
        return rows;
    }
    void addPaste(std::vector<command::Command>& commands, int row, const rack::Project::StepRow& steps) const {
        if (steps != project().pattern(project().selectedPattern).steps[static_cast<std::size_t>(row)])
            commands.push_back(command::PasteRackSteps{project().selectedPattern, row, std::make_shared<const rack::Project::StepRow>(steps)});
    }
    // `value` moved onto the project key while snapping is on; `direction` is the way it was being moved.
    int snappedPitch(int value, int direction) const {
        value = juce::jlimit(rack::fieldMinimum(rack::StepField::pitch), rack::fieldMaximum(rack::StepField::pitch), value);
        const auto& key = controller.document().musicalScale;
        if (!snapPitch || !key.defined) return value;
        const ScaleSettings scale{key.rootPitchClass, key.type, false, true};
        return rack::snapStepPitchToScale(snapPitchToScale(rack::stepPitchBaseNote + value, scale, direction) - rack::stepPitchBaseNote, key);
    }
    command::Command setValue(int row, int step, rack::StepField field, int value) const {
        return command::SetRackStepValue{project().selectedPattern, row, step, rack_pattern::fieldName(field), value};
    }
    void dragStepValue(int y) {
        if (!project().validStep(project().selectedPattern, lastRow, lastStep) || !stepOf(lastRow, lastStep).on) return;
        const bool pitch = drag == Drag::pitch;
        const auto field = pitch ? rack::StepField::pitch : rack::StepField::velocity;
        const int moved = pitch ? juce::roundToInt(static_cast<double>(dragStartY - y) / pixelsPerSemitone) : dragStartY - y;
        const int value = pitch ? snappedPitch(dragStartValue + moved, moved > 0 ? 1 : moved < 0 ? -1 : 0)
                                : juce::jlimit(1, 127, dragStartValue + moved);
        if (value == rack::getField(stepOf(lastRow, lastStep), field)) return;
        if (!runCommands({setValue(lastRow, lastStep, field, value)}, pitch ? "Change step pitch" : "Change step velocity", strokeKey)) return;
        if (pitch) preview(lastRow, stepOf(lastRow, lastStep).velocity / 127.0f, value);
        describeCursor();
        repaintCell(lastRow, lastStep);
    }

    // Arrows move the cursor (Shift+Left/Right selects), Enter toggles, Shift+Up/Down changes pitch.
    bool stepKey(int code, bool shift) {
        if (project().channelCount == 0) return false;
        const bool left = code == juce::KeyPress::leftKey, up = code == juce::KeyPress::upKey;
        if (left || code == juce::KeyPress::rightKey) {
            if (shift && !ranged) { rangeAnchor = cursor; ranged = true; }
            else if (!shift) ranged = false;
            cursor = juce::jlimit(0, length() - 1, cursor + (left ? -1 : 1));
        } else if (up || code == juce::KeyPress::downKey) {
            if (shift) shiftPitch(up ? 1 : -1);
            else { ranged = false; selectChannel(selected + (up ? -1 : 1)); }
        } else if (code == juce::KeyPress::returnKey) {
            toggleCursorStep();
        } else if (code == juce::KeyPress::deleteKey || code == juce::KeyPress::backspaceKey) {
            eraseRange();
        } else if (code == juce::KeyPress::escapeKey && ranged) {
            ranged = false;
        } else {
            return false;
        }
        showCursor();
        return true;
    }
    void shiftPitch(int direction) {
        std::vector<command::Command> commands;
        int heard = -1, heardPitch = 0;
        for (const int row : ranged ? stepRows() : std::vector<int>{selected}) {
            if (project().isNoteChannel(project().selectedPattern, row)) continue;
            for (int s = rangeStart(); s <= juce::jmin(rangeEnd(), rowLength(row) - 1); ++s) {
                const auto& step = stepOf(row, s);
                if (!step.on) continue;
                const int pitch = snappedPitch(step.pitch + direction, direction);
                if (pitch == step.pitch) continue;
                commands.push_back(setValue(row, s, rack::StepField::pitch, pitch));
                if (heard < 0 || row == selected) { heard = row; heardPitch = pitch; }
            }
        }
        if (runCommands(commands, "Change step pitch") && heard >= 0) preview(heard, 1.0f, heardPitch);
    }
    void toggleCursorStep() {
        if (project().isNoteChannel(project().selectedPattern, selected)) {
            if (onOpenPianoRoll) onOpenPianoRoll(selected);
            return;
        }
        if (cursor >= rowLength(selected)) return;
        ranged = false;
        const bool on = !stepOf(selected, cursor).on;
        if (runCommands({command::SetRackStep{project().selectedPattern, selected, cursor, on}}, on ? "Add steps" : "Remove steps") && on)
            preview(selected, velocityOf(selected, cursor), stepOf(selected, cursor).pitch);
    }
    void eraseRange() {
        std::vector<command::Command> commands;
        for (const int row : ranged ? stepRows() : std::vector<int>{selected}) {
            if (project().isNoteChannel(project().selectedPattern, row)) continue;
            for (int s = rangeStart(); s <= juce::jmin(rangeEnd(), rowLength(row) - 1); ++s)
                if (stepOf(row, s).on) commands.push_back(command::SetRackStep{project().selectedPattern, row, s, false});
        }
        runCommands(commands, "Remove steps");
    }
    void showCursor() {
        scrollRowIntoView(selected);
        const int left = cursor * cellWidth();
        if (left < scrollX) setScrollPosition(left);
        else if (left + cellWidth() > scrollX + stepAreaWidth()) setScrollPosition(left + cellWidth() - stepAreaWidth());
        describeCursor();
        repaint();
    }
    void describeCursor() {
        if (!project().validChannel(selected) || cursor >= length()) { setDescription({}); summaryMayHaveChanged(*this); return; }
        const auto& step = stepOf(selected, cursor);
        setDescription(juce::String::fromUTF8(project().info[static_cast<std::size_t>(selected)].name.c_str()) + ", step " + juce::String(cursor + 1)
                       + (ranged ? ", steps " + juce::String(rangeStart() + 1) + " to " + juce::String(rangeEnd() + 1) + " selected" : juce::String())
                       + ". " + (step.on ? "On, velocity " + juce::String(step.velocity) + ", pitch " + juce::String(step.pitch) : juce::String("Off"))
                       + ". Arrows move, Enter toggles, Shift with Up or Down changes pitch.");
        summaryMayHaveChanged(*this);
    }
    // Tells the screen reader, then the owner.
    void selectionChanged() { summaryMayHaveChanged(*this); if (onSelectionChanged) onSelectionChanged(); }
    void focusGained(FocusChangeType) override { repaint(); }
    void focusLost(FocusChangeType) override { repaint(); }

    // Shows `menu` next to `area` and runs the chosen command on `row`.
    void launchMenu(juce::PopupMenu menu, juce::Rectangle<int> area, int row) {
        juce::Component::SafePointer<ChannelRackGrid> safe(this);
        std::function<void(int)> done = [safe, row](int id) { if (safe != nullptr && id != 0) safe->runChannelCommand(row, id); };
        if (menuLauncher) { menuLauncher(std::move(menu), area, std::move(done)); return; }
        menu.showMenuAsync(juce::PopupMenu::Options().withTargetScreenArea(localAreaToGlobal(area)), std::move(done));
    }

    juce::Rectangle<int> knobRect(int row, int centreX) const {
        return juce::Rectangle<int>(0, 0, 28, 28).withCentre({centreX, rowBounds(row).getCentreY()});
    }
    static juce::String panText(int pan) { return pan == 0 ? juce::String("centre") : (pan < 0 ? "L" : "R") + juce::String(std::abs(pan)); }
    float velocityOf(int row, int step) const {
        return project().pattern(project().selectedPattern).steps[static_cast<std::size_t>(row)][static_cast<std::size_t>(step)].velocity / 127.0f;
    }
    void changed() {
        repaint();
        if (onStructureChanged) onStructureChanged();
        selectionChanged();
        scrollRowIntoView(selected);
    }
    void repaintCell(int row, int step) { repaint(cellBounds(row, step).expanded(1)); }
    void repaintColumn(int step) {
        if (step < 0 || step >= length()) return;
        const auto r = cellBounds(0, step);
        repaint(r.getX(), 0, r.getWidth(), getHeight());
    }

    // A raised, bevelled button face: light on top, dark at the bottom, a bright edge along the top and a dark outline.
    static void paintRaised(juce::Graphics& g, juce::Rectangle<float> r, juce::Colour face, float radius, float lift = 0.22f, float sink = 0.30f) {
        g.setGradientFill(juce::ColourGradient(face.brighter(lift), r.getX(), r.getY(), face.darker(sink), r.getX(), r.getBottom(), false));
        g.fillRoundedRectangle(r, radius);
        g.setColour(juce::Colours::white.withAlpha(0.13f));
        g.drawLine(r.getX() + radius, r.getY() + 1.0f, r.getRight() - radius, r.getY() + 1.0f, 1.0f);
        g.setColour(juce::Colours::black.withAlpha(0.22f));
        g.drawLine(r.getX() + radius, r.getBottom() - 1.5f, r.getRight() - radius, r.getBottom() - 1.5f, 1.0f);
        g.setColour(juce::Colours::black.withAlpha(0.65f));
        g.drawRoundedRectangle(r, radius, 1.0f);
    }

    // One step button. Off: a raised dark button, the second and fourth group of four tinted warm as in FL. On: the
    // channel's colour, dimmer for a softer hit, with a glow. The playhead brightens the button it is on.
    void paintCell(juce::Graphics& g, juce::Rectangle<float> r, const rack::Step& step, int index, juce::Colour colour,
                   bool audible, bool current) const {
        namespace col = ui::colours;
        const bool alternate = (index / 4) % 2 == 1;
        constexpr float radius = 3.0f;
        juce::Colour face = step.on ? colour.interpolatedWith(juce::Colour(0xff101114), 0.62f * (1.0f - static_cast<float>(step.velocity) / 127.0f))
                                    : juce::Colour(alternate ? 0xff3e3230 : 0xff353940);
        if (step.on && !audible) face = face.withMultipliedSaturation(0.2f).withMultipliedBrightness(0.7f);
        if (current) face = face.brighter(step.on ? 0.3f : 0.18f);
        if (step.on && audible) {
            for (int i = 3; i >= 1; --i) {
                g.setColour(face.withAlpha(0.07f));
                g.fillRoundedRectangle(r.expanded(static_cast<float>(i) * 1.1f), radius + static_cast<float>(i));
            }
        }
        paintRaised(g, r, face, radius, step.on ? 0.38f : 0.18f, step.on ? 0.22f : 0.34f);
        if (!step.on) return;
        // Marks for anything that is not the default, so a glance shows what was drawn.
        const auto ink = col::accentInk.withAlpha(0.85f);
        if (step.probability < 100) { g.setColour(col::warning); g.fillEllipse(r.getRight() - 7.0f, r.getY() + 2.0f, 4.5f, 4.5f); }
        if (step.condition != 0) { g.setColour(ink); g.drawEllipse(r.getX() + 2.5f, r.getY() + 2.5f, 4.5f, 4.5f, 1.2f); }   // PROD-04
        if (step.pitch != 0) { g.setColour(ink); g.fillRect(r.getX() + 3.0f, step.pitch > 0 ? r.getY() + 3.0f : r.getBottom() - 5.0f, 5.0f, 2.0f); }
        if (step.pan != 0) {
            g.setColour(ink);
            const float half = r.getWidth() * 0.5f, tick = juce::jmax(2.0f, std::abs(static_cast<float>(step.pan)) / 63.0f * (half - 3.0f));
            g.fillRect(step.pan < 0 ? r.getCentreX() - tick : r.getCentreX(), r.getBottom() - 4.0f, tick, 2.0f);
        }
    }

    juce::String soundDescription(int row) const {
        const auto& info = project().info[static_cast<std::size_t>(row)];
        const auto name = juce::String::fromUTF8(info.name.c_str(), static_cast<int>(info.name.size()));
        if (project().channels[static_cast<std::size_t>(row)].isSynth()) return name + " (built-in synth)";
        if (info.hasPlugin()) return name + " (" + pluginName(info) + ", VST3 instrument)";
        if (info.sample.empty()) return name + " (no sound)";
        if (info.isBuiltin()) return name + " (built-in drum)";
        return name + " (" + sampleFileName(row) + ")";
    }

    juce::String sampleFileName(int row) const {
        const auto& info = project().info[static_cast<std::size_t>(row)];
        return juce::File(juce::String::fromUTF8(info.sample.c_str(), static_cast<int>(info.sample.size()))).getFileName();
    }

    void paintHeader(juce::Graphics& g, int row, const rack::Channel& channel, bool audible, juce::Colour colour) const {
        namespace col = ui::colours;
        const auto& info = project().info[static_cast<std::size_t>(row)];
        const bool isSelected = isChannelSelected(row);
        // The light: lit when the channel will sound, ringed when it is muted.
        const auto led = muteRect(row).toFloat().withSizeKeepingCentre(10.0f, 10.0f);
        g.setColour(col::inset);
        g.fillEllipse(led.expanded(1.5f));
        g.setColour(juce::Colours::black.withAlpha(0.6f));
        g.drawEllipse(led.expanded(1.5f), 1.0f);
        if (audible) {
            g.setColour(colour.withAlpha(0.13f)); g.fillEllipse(led.expanded(4.5f));
            g.setColour(colour.withAlpha(0.20f)); g.fillEllipse(led.expanded(2.5f));
            g.setGradientFill(juce::ColourGradient(colour.brighter(0.55f), led.getCentreX() - 2.0f, led.getY(), colour.darker(0.25f), led.getCentreX(), led.getBottom(), false));
            g.fillEllipse(led);
            g.setColour(juce::Colours::white.withAlpha(0.55f));
            g.fillEllipse(led.getX() + 2.2f, led.getY() + 1.4f, 3.2f, 2.2f);
        } else {
            g.setColour(col::lineStrong.darker(0.4f));
            g.fillEllipse(led);
        }
        if (channel.mute) { g.setColour(col::mute.withAlpha(0.9f)); g.drawEllipse(led.expanded(3.5f), 1.4f); }
        paintKnob(g, panRect(row).toFloat(), channel.pan, true, colour, audible);
        paintKnob(g, volumeRect(row).toFloat(), channel.volume, false, colour, audible);
        // The channel's button: its name, with a grip at the right end. A sample that cannot be found shows in red.
        const auto name = nameRect(row).toFloat();
        const bool offline = sampleOffline(row);
        paintRaised(g, name, isSelected ? juce::Colour(0xff4d535d) : juce::Colour(0xff3f444c), 3.0f);
        for (int i = 0; i < 4; ++i) {
            const float x = name.getRight() - 15.0f + static_cast<float>(i) * 3.0f;
            g.setColour(juce::Colours::black.withAlpha(0.55f));
            g.fillRect(x, name.getY() + 4.0f, 1.0f, name.getHeight() - 8.0f);
            g.setColour(juce::Colours::white.withAlpha(0.10f));
            g.fillRect(x + 1.0f, name.getY() + 4.0f, 1.0f, name.getHeight() - 8.0f);
        }
        g.setColour(offline ? col::danger : (audible ? col::text : col::textDim));
        g.setFont(ui::font(13.0f, true));
        g.drawText(juce::String::fromUTF8(info.name.c_str(), static_cast<int>(info.name.size())),
                   name.toNearestInt().withTrimmedLeft(8).withTrimmedRight(20), juce::Justification::centred, true);
        // Solo and output.
        auto chip = [&](juce::Rectangle<float> r, juce::Colour face, juce::Colour ink, const juce::String& text) {
            paintRaised(g, r, face, 3.0f);
            g.setColour(ink);
            g.setFont(ui::font(10.5f, true));
            g.drawText(text, r.toNearestInt(), juce::Justification::centred);
        };
        chip(soloRect(row).toFloat(), channel.solo ? col::solo : juce::Colour(0xff353940), channel.solo ? col::accentInk : col::textDim, "S");
        chip(routeRect(row).toFloat(), juce::Colour(0xff353940), channel.output == rack::masterOutput ? col::textDim : ui::trackColour(channel.output),
             channel.output == rack::masterOutput ? juce::String("M") : "T" + juce::String(channel.output + 1));
        // The lamp beside the steps: lit for the selected channel (the one the graph editor shows).
        const auto lamp = lampRect(row).toFloat();
        if (isSelected) { g.setColour(col::accent.withAlpha(0.16f)); g.fillRoundedRectangle(lamp.expanded(2.5f), 6.0f); }
        g.setColour(col::inset);
        g.fillRoundedRectangle(lamp, 3.5f);
        g.setColour(isSelected ? col::accent : col::lineStrong);
        g.drawRoundedRectangle(lamp.reduced(0.5f), 3.5f, 1.0f);
        if (isSelected) {
            g.setGradientFill(juce::ColourGradient(col::accent.brighter(0.3f), lamp.getX(), lamp.getY(), col::accent.darker(0.2f), lamp.getX(), lamp.getBottom(), false));
            g.fillRoundedRectangle(lamp.reduced(2.5f), 1.8f);
        }
    }

    // A small round knob like FL's: shaded like a rounded cap, with a pointer. Same sweep and meaning as before
    // (7 o'clock to 5 o'clock; pan is centred at 12 o'clock).
    static void paintKnob(juce::Graphics& g, juce::Rectangle<float> r, float value, bool bipolar, juce::Colour colour, bool audible) {
        namespace col = ui::colours;
        const float start = juce::MathConstants<float>::pi * 1.25f, range = juce::MathConstants<float>::pi * 1.5f;
        const auto cap = r.withSizeKeepingCentre(20.0f, 20.0f);
        const auto centre = cap.getCentre();
        const float amount = bipolar ? (value + 1.0f) * 0.5f : value;
        g.setColour(juce::Colours::black.withAlpha(0.35f));
        g.fillEllipse(cap.translated(0.0f, 1.5f));
        g.setGradientFill(juce::ColourGradient(juce::Colour(audible ? 0xff646b75 : 0xff4d525a), centre.x - 4.0f, centre.y - 6.0f,
                                               juce::Colour(0xff22252a), centre.x + 5.0f, centre.y + 9.0f, true));
        g.fillEllipse(cap);
        g.setColour(juce::Colours::black.withAlpha(0.7f));
        g.drawEllipse(cap, 1.0f);
        g.setColour(juce::Colours::white.withAlpha(0.10f));
        g.drawEllipse(cap.reduced(1.3f), 0.8f);
        const float angle = start + range * amount;
        const float dx = std::sin(angle), dy = -std::cos(angle);
        g.setColour(audible ? col::text : col::textFaint);
        g.drawLine(centre.x + dx * 2.5f, centre.y + dy * 2.5f, centre.x + dx * 8.2f, centre.y + dy * 8.2f, 2.0f);
        // A dot in the channel's colour where the pointer ends shows at a glance that a knob is off its default.
        const bool movedFromDefault = bipolar ? std::abs(value) > 0.02f : std::abs(value - rack::defaultChannelVolume) > 0.01f;
        if (movedFromDefault && audible) { g.setColour(colour); g.fillEllipse(centre.x + dx * 8.2f - 1.6f, centre.y + dy * 8.2f - 1.6f, 3.2f, 3.2f); }
    }

    // Knobs ----------------------------------------------------------------------
    // A knob of a selected channel turns that knob on every selected channel by the same amount, so their
    // balance is kept (each stops at its own end of the range).
public:
    void beginKnob(int row, bool pan, int y) {
        drag = Drag::knob; knobRow = row; knobPan = pan; knobStartY = y;
        knobStarts.clear();
        for (const int r : targetsOf(row)) {
            const auto& c = project().channels[static_cast<std::size_t>(r)];
            knobStarts.emplace_back(r, pan ? c.pan : c.volume);
        }
        knobKey = "rack-knob-" + juce::String(++strokeCounter);
    }
    void dragKnob(int y, bool fine) {
        const float scale = (fine ? 0.0015f : 0.006f) * (knobPan ? 2.0f : 1.0f);
        moveKnobs(knobStarts, knobPan, static_cast<float>(knobStartY - y) * scale, knobKey);
    }
private:
    static float knobValue(bool pan, float value) {
        return pan ? juce::jlimit(-1.0f, 1.0f, std::abs(value) < 0.02f ? 0.0f : value) : juce::jlimit(0.0f, 1.0f, value);
    }
    // Each (channel, start value) moves by `delta`, as one undo step (merged with others of the same key).
    void moveKnobs(const std::vector<std::pair<int, float>>& starts, bool pan, float delta, const juce::String& key) {
        std::vector<int> rows;
        for (const auto& s : starts) rows.push_back(s.first);
        std::vector<command::Command> moves;
        for (const auto& s : starts) {
            const double value = knobValue(pan, s.second + delta);
            moves.push_back(pan ? command::Command{command::SetRackChannelPan{s.first, value}} : command::Command{command::SetRackChannelVolume{s.first, value}});
        }
        runCommands(moves, plural(pan ? "Change channel pan" : "Change channel volume", rows), key);
        repaint(juce::Rectangle<int>(0, 0, headerWidth(), getHeight()));
    }
    void nudgeKnob(int row, bool pan, float delta) {
        std::vector<std::pair<int, float>> starts;
        for (const int r : targetsOf(row)) {
            const auto& c = project().channels[static_cast<std::size_t>(r)];
            starts.emplace_back(r, pan ? c.pan : c.volume);
        }
        moveKnobs(starts, pan, delta, "rack-knob-wheel-" + juce::String(row) + (pan ? "p" : "v"));
    }
    void resetKnob(int row, bool pan) {
        const auto rows = targetsOf(row);
        runForRows(rows, plural(pan ? "Change channel pan" : "Change channel volume", rows), [pan](int r) {
            return pan ? command::Command{command::SetRackChannelPan{r, 0.0}} : command::Command{command::SetRackChannelVolume{r, rack::defaultChannelVolume}};
        });
        repaint(juce::Rectangle<int>(0, 0, headerWidth(), getHeight()));
    }
    void paintKnobReadout(juce::Graphics& g) const {
        if (!project().validChannel(knobRow)) return;
        const auto& c = project().channels[static_cast<std::size_t>(knobRow)];
        const juce::String text = knobPan ? "Pan " + (std::abs(c.pan) < 0.005f ? juce::String("centre") : (c.pan < 0 ? "L " : "R ") + juce::String(juce::roundToInt(std::abs(c.pan) * 100)))
                                          : "Volume " + juce::String(juce::roundToInt(c.volume / rack::defaultChannelVolume * 100.0f)) + "%";
        const auto anchor = knobPan ? panRect(knobRow) : volumeRect(knobRow);
        const auto box = juce::Rectangle<int>(96, 20).withCentre({anchor.getCentreX(), anchor.getY() - 12}).constrainedWithin(getLocalBounds());
        g.setColour(ui::colours::inset.withAlpha(0.95f));
        g.fillRoundedRectangle(box.toFloat(), 4.0f);
        g.setColour(ui::colours::text);
        g.setFont(ui::font(12.0f, true));
        g.drawText(text, box, juce::Justification::centred);
    }

    static_assert(rack::maxChannels <= 64, "the selection is a 64-bit mask");
    static std::uint64_t bit(int row) noexcept { return row >= 0 && row < 64 ? std::uint64_t{1} << static_cast<unsigned>(row) : 0u; }
    int clampRow(int row) const noexcept { return project().channelCount > 0 ? juce::jlimit(0, project().channelCount - 1, row) : 0; }

    std::optional<rack::Project::StepRow> rowClipboard;
    std::vector<std::vector<rack::Step>> stepClipboard;   // the copied range, one list per channel
    int cursor{}, rangeAnchor{}, rangeRow{}, dragStartY{}, dragStartValue{};
    bool ranged{}, snapPitch{}, pasteIsRange{};
    ProjectController& controller;
    int selected{}, anchor{}, playhead{-1}, scrollX{}, scrollY{};
    std::uint64_t marked{1};   // the selected channels, one bit per row; always includes `selected`
    std::vector<std::pair<int, float>> knobStarts;   // each knob target and its value when the drag began
    Drag drag{Drag::none};
    bool paintValue{};
    int lastRow{}, lastStep{}, knobRow{}, knobStartY{}, nameStartWidth{}, nameStartX{};
    bool knobPan{};

    std::uint32_t strokeCounter{};
    juce::String strokeKey, knobKey;
    juce::Point<int> hover{-1, -1};
    std::unique_ptr<juce::FileChooser> chooser;
    mutable std::vector<starterPack::DrumSample> starterSamples;   // what the last channel menu offered
};

// Draws one property of every step of the selected channel as bars lined up
// under the grid's columns (FL's graph editor). Only steps that are on can be
// edited; drag across bars to draw, right-click a bar to reset it.
class ChannelRackGraph final : public juce::Component {
public:
    ChannelRackGraph(ProjectController& projectController, ChannelRackGrid& rackGrid) : controller(projectController), grid(rackGrid) {
        setName("Step graph editor");
        const char* names[]{"Velocity", "Pan", "Pitch", "Chance", "Gate", "Nudge", "Ratchet", "Cond"};
        static_assert(std::size(names) == rack::stepFieldCount);
        for (int i = 0; i < rack::stepFieldCount; ++i) {
            auto& button = fieldButtons[static_cast<std::size_t>(i)];
            addAndMakeVisible(button);
            button.setButtonText(names[i]);
            button.setName(juce::String("Graph shows ") + names[i]);
            button.setClickingTogglesState(true);
            button.setRadioGroupId(2002);
            button.setColour(juce::TextButton::buttonOnColourId, ui::colours::accent);
            button.setColour(juce::TextButton::textColourOnId, ui::colours::accentInk);
            button.setTooltip(fieldTooltip(static_cast<rack::StepField>(i)));
            button.onClick = [this, i] { setField(static_cast<rack::StepField>(i)); };
        }
        fieldButtons[0].setToggleState(true, juce::dontSendNotification);
        addAndMakeVisible(scaleSnap); scaleSnap.setButtonText("Scale");
        scaleSnap.setName("Follow project scale in rack pitch graph"); scaleSnap.setClickingTogglesState(true);
        scaleSnap.setTooltip("Snap newly drawn pitch values to the project scale set in Piano Roll > Scale. Undefined key means chromatic. Right-click still resets to zero.");
        scaleSnap.setColour(juce::TextButton::buttonOnColourId, ui::colours::accent);
        scaleSnap.setEnabled(false);
        scaleSnap.onClick = [this] { cancelGesture(); grid.setSnapPitchToKey(scaleSnap.getToggleState()); repaint(); };
    }
    // The column left of the plot where the Pitch lane names its octave lines.
    static constexpr int pitchLabelWidth = 40;

    rack::StepField field() const noexcept { return currentField; }
    void setField(rack::StepField f) {
        cancelGesture(); currentField = f; scaleSnap.setEnabled(f == rack::StepField::pitch);
        fieldButtons[static_cast<std::size_t>(f)].setToggleState(true, juce::dontSendNotification);
        repaint();
    }

    // Geometry shared with the tests.
    juce::Rectangle<int> plot() const { return {grid.headerWidth(), 8, getWidth() - grid.headerWidth(), getHeight() - 16}; }
    int valueAtY(int y) const {
        const auto area = plot();
        const double t = 1.0 - juce::jlimit(0.0, 1.0, static_cast<double>(y - area.getY()) / juce::jmax(1, area.getHeight()));
        const int low = rack::fieldMinimum(currentField), high = rack::fieldMaximum(currentField);
        int value = low + juce::roundToInt(t * (high - low));
        if (currentField == rack::StepField::pan && std::abs(value) <= 2) value = 0;   // a little room to land on centre
        return value;
    }
    int yForValue(int value) const {
        const auto area = plot();
        const int low = rack::fieldMinimum(currentField), high = rack::fieldMaximum(currentField);
        return area.getBottom() - juce::roundToInt(static_cast<double>(value - low) / (high - low) * area.getHeight());
    }
    // Draws or erases nothing: sets one property of one step. Steps that are off are left alone.
    bool setValue(int step, int value, const juce::String& key, bool snapPitch = true) {
        if (controller.isBusy()) return false;
        if (gestureActive && !validGesture()) { gestureBlocked = true; return false; }
        const int channel = grid.selectedChannel();
        const auto field = currentField;
        const auto& p = controller.channelRack();
        if (!p.validStep(p.selectedPattern, channel, step) || step >= grid.length()) return false;
        if (!p.pattern(p.selectedPattern).steps[static_cast<std::size_t>(channel)][static_cast<std::size_t>(step)].on) return false;
        if (field == rack::StepField::pitch && snapPitch && scaleSnap.getToggleState())
            value = rack::snapStepPitchToScale(value, controller.document().musicalScale);
        value = std::clamp(value, rack::fieldMinimum(field), rack::fieldMaximum(field));
        const bool changed = command::CommandEngine(controller).batch({command::SetRackStepValue{p.selectedPattern, channel, step, rack_pattern::fieldName(field), value}},
                                                                      "Edit step " + juce::String(fieldLabel()), key).changed;
        if (gestureActive && changed) gestureContent = controller.channelRack().patterns[static_cast<std::size_t>(gesturePattern)];
        return changed;
    }

    void resized() override {
        const int w = grid.headerWidth() - 20 - pitchLabelWidth;
        const int bw = (w - 3 * 4) / 4;
        for (int i = 0; i < rack::stepFieldCount; ++i)
            fieldButtons[static_cast<std::size_t>(i)].setBounds(10 + (i % 4) * (bw + 4), 32 + (i / 4) * 28, bw, 24);
        scaleSnap.setBounds(10 + 3 * (bw + 4), 4, bw, 22);   // on the caption row: the eighth tab took its place
    }

    // What a step's value in the shown lane means, as the hover readout says it.
    juce::String valueText(const rack::Step& step) const {
        const int v = rack::getField(step, currentField);
        switch (currentField) {
        case rack::StepField::probability: return juce::String(v) + "%";
        case rack::StepField::gate: return v >= rack::fullGate ? juce::String("full") : juce::String(v) + (step.ratchet > 1 ? "% of each hit" : "% of the step");
        case rack::StepField::nudge: return v == 0 ? juce::String("on the grid") : juce::String(v) + "% of a step late";
        case rack::StepField::ratchet: return v == 1 ? juce::String("1 hit") : juce::String(v) + " hits";
        case rack::StepField::condition: return juce::String(rack::conditionNames[static_cast<std::size_t>(std::clamp(v, 0, rack::conditionCount - 1))]);
        case rack::StepField::pitch: return juce::String(v > 0 ? "+" : "") + juce::String(v) + " (" + pitchName(v) + ")";
        default: return juce::String(v);
        }
    }
    // The note a step pitch plays, taking the channel's own sound as C4.
    static juce::String pitchName(int offset) {
        return juce::MidiMessage::getMidiNoteName(rack::stepPitchBaseNote + offset, true, true, 4);
    }

    void paint(juce::Graphics& g) override {
        namespace col = ui::colours;
        g.fillAll(col::window);
        const auto& p = controller.channelRack();
        const int channel = grid.selectedChannel();
        ui::drawCaption(g, "Graph editor", juce::Rectangle<int>(10, 8, 120, 18));
        if (p.validChannel(channel)) {
            g.setColour(col::textDim);
            g.setFont(ui::font(12.0f));
            const auto& info = p.info[static_cast<std::size_t>(channel)];
            const int buttonWidth = (grid.headerWidth() - 20 - pitchLabelWidth - 3 * 4) / 4;   // stops short of the Scale button (see resized)
            g.drawText(juce::String::fromUTF8(info.name.c_str(), static_cast<int>(info.name.size())),
                       juce::Rectangle<int>(110, 8, juce::jmax(0, 3 * (buttonWidth + 4) - 106), 18), juce::Justification::centredRight, true);
        }
        g.setColour(col::textFaint);
        g.setFont(ui::font(10.5f));
        g.drawFittedText(currentField == rack::StepField::pitch && scaleSnap.getToggleState()
            ? (controller.document().musicalScale.defined ? "New pitches follow project scale. Right-click resets to zero."
                                                       : "No project scale defined: pitch drawing is chromatic.")
            : "Drag across a row of bars to draw. Right-click a bar to reset it.", juce::Rectangle<int>(10, 90, grid.headerWidth() - 20 - pitchLabelWidth, 40), juce::Justification::topLeft, 3);
        const auto area = plot();
        g.setColour(col::surface);
        g.fillRect(area);
        if (!p.validChannel(channel)) return;
        const auto& pattern = p.pattern(p.selectedPattern);
        if (p.isNoteChannel(p.selectedPattern, channel)) {
            g.setColour(col::textDim);
            g.drawText("This row uses piano-roll notes. Open Piano Roll to edit velocity, pitch and chance.", area.reduced(12), juce::Justification::centredLeft, true);
            return;
        }
        const int len = pattern.length, cell = grid.cellWidth();
        if (currentField == rack::StepField::pitch) {   // the octave lines' notes, left of the plot
            g.setColour(col::textDim);
            g.setFont(ui::monoFont(9.5f));
            for (int v = -24; v <= 24; v += 12)
                g.drawText(pitchName(v), juce::Rectangle<int>(area.getX() - pitchLabelWidth, yForValue(v) - 6, pitchLabelWidth - 4, 12),
                           juce::Justification::centredRight, false);
        }
        juce::Graphics::ScopedSaveState state(g);
        g.reduceClipRegion(area);
        const bool bipolar = currentField == rack::StepField::pan || currentField == rack::StepField::pitch;
        const int zeroY = yForValue(bipolar ? 0 : rack::fieldMinimum(currentField));
        g.setColour(col::line);
        g.drawHorizontalLine(zeroY, static_cast<float>(area.getX()), static_cast<float>(area.getRight()));
        if (currentField == rack::StepField::pitch) {
            // A line each octave, and each semitone once the editor is tall enough to tell them apart.
            const bool semitones = area.getHeight() >= 48 * 3;
            for (int v = -24; v <= 24; ++v) {
                if (v % 12 != 0 && !semitones) continue;
                g.setColour(v % 12 == 0 ? col::lineStrong : col::line.withAlpha(0.45f));
                g.drawHorizontalLine(yForValue(v), static_cast<float>(area.getX()), static_cast<float>(area.getRight()));
            }
        }
        for (int s = 0; s < len; ++s) {
            const int x = grid.stepLeft(s);
            if (x + cell < area.getX() || x > area.getRight()) continue;
            const auto& step = pattern.steps[static_cast<std::size_t>(channel)][static_cast<std::size_t>(s)];
            if ((s / 4) % 2 == 1) { g.setColour(col::raised.withAlpha(0.5f)); g.fillRect(x, area.getY(), cell, area.getHeight()); }
            if (!step.on) { g.setColour(col::line); g.fillRect(x + cell / 2 - 1, zeroY - 1, 2, 2); continue; }
            const int y = yForValue(rack::getField(step, currentField));
            g.setColour(ui::trackColour(channel).withAlpha(s == hoverStep ? 1.0f : 0.85f));
            g.fillRoundedRectangle(juce::Rectangle<float>(static_cast<float>(x + 3), static_cast<float>(juce::jmin(y, zeroY)), static_cast<float>(cell - 6), static_cast<float>(juce::jmax(2, std::abs(zeroY - y)))), 2.0f);
            g.setColour(col::text);
            g.fillRect(x + 3, y - 1, cell - 6, 2);
        }
        if (hoverStep >= 0 && hoverStep < len) {
            const auto& step = pattern.steps[static_cast<std::size_t>(channel)][static_cast<std::size_t>(hoverStep)];
            if (step.on) {
                g.setColour(col::text);
                g.setFont(ui::monoFont(12.0f, true));
                g.drawText(juce::String(fieldLabel()) + " " + valueText(step), area.withHeight(18).reduced(6, 0), juce::Justification::centredRight);
            }
        }
    }

    void mouseDown(const juce::MouseEvent& e) override {
        beginGesture();
        stroke = "rack-graph-" + juce::String(++strokeCounter);
        lastStep = -1;
        if (e.mods.isPopupMenu()) {
            const int step = grid.stepAtX(e.x);
            if (step >= 0) { setValue(step, rack::fieldDefault(currentField), stroke, false); repaint(); }
            lastStep = -2;   // a right-click never draws
            return;
        }
        draw(e);
    }
    void mouseDrag(const juce::MouseEvent& e) override { if (gestureActive && lastStep != -2) draw(e); }
    void mouseUp(const juce::MouseEvent&) override { cancelGesture(); }
    void mouseMove(const juce::MouseEvent& e) override { setHover(grid.stepAtX(e.x)); }
    void mouseExit(const juce::MouseEvent&) override { setHover(-1); }

private:
    void cancelGesture() { gestureActive = false; lastStep = -1; gestureContent.reset(); }
    void beginGesture() {
        gestureActive = true; gestureBlocked = false;
        const auto& p = controller.channelRack(); const int channel = grid.selectedChannel();
        gestureScope = controller.document().identityScope; gesturePattern = p.selectedPattern; gestureChannel = channel;
        gestureScale = controller.document().musicalScale; gestureFollow = scaleSnap.getToggleState(); gestureField = currentField;
        gestureBlocked = !p.validChannel(channel) || !p.validPattern(gesturePattern);
        if (!gestureBlocked) {
            gestureLane = p.lanes[static_cast<std::size_t>(channel)]; gestureClip = p.clips[static_cast<std::size_t>(gesturePattern)];
            gestureContent = p.patterns[static_cast<std::size_t>(gesturePattern)];
        }
    }
    bool validGesture() const {
        const auto& p = controller.channelRack();
        return !gestureBlocked && gestureScope == controller.document().identityScope && gestureField == currentField
            && gestureChannel == grid.selectedChannel() && p.validChannel(gestureChannel) && gesturePattern == p.selectedPattern
            && p.validPattern(gesturePattern) && p.lanes[static_cast<std::size_t>(gestureChannel)] == gestureLane
            && p.clips[static_cast<std::size_t>(gesturePattern)] == gestureClip
            && p.patterns[static_cast<std::size_t>(gesturePattern)] == gestureContent
            && gestureFollow == scaleSnap.getToggleState()
            && !(currentField == rack::StepField::pitch && gestureFollow && gestureScale != controller.document().musicalScale);
    }
    const char* fieldLabel() const {
        static const char* names[]{"velocity", "pan", "pitch", "chance", "gate", "nudge", "ratchet", "condition"};
        return names[static_cast<int>(currentField)];
    }
    static juce::String fieldTooltip(rack::StepField f) {
        switch (f) {
        case rack::StepField::velocity: return "Draw each step's velocity";
        case rack::StepField::pan: return "Draw each step's pan";
        case rack::StepField::pitch: return "Draw each step's pitch, in semitones";
        case rack::StepField::probability: return "Draw each step's chance of playing";
        case rack::StepField::gate: return "Draw how long each step sounds: the top plays the whole sample, lower cuts it off sooner";
        case rack::StepField::nudge: return "Draw how late each step plays, up to one step after the grid";
        case rack::StepField::ratchet: return "Draw how many times each step plays (1 to 4 hits inside the step)";
        case rack::StepField::condition: return "Draw which passes of the pattern each step plays on: every pass, 1:2 to 4:4 (the A-th of every B), only the first, or all but the first";
        }
        return {};
    }
    void setHover(int step) { if (hoverStep != step) { hoverStep = step; repaint(); } }
    void draw(const juce::MouseEvent& e) {
        const int step = grid.stepAtX(e.x);
        if (step < 0) return;
        setHover(step);
        const int value = valueAtY(e.y);
        // Fill the steps between the last one and this one so a quick drag draws a line.
        const int from = lastStep >= 0 ? lastStep : step;
        const int dir = step >= from ? 1 : -1;
        for (int s = from; s != step + dir; s += dir) {
            const double t = step == from ? 1.0 : static_cast<double>(s - from) / (step - from);
            const int v = lastStep >= 0 ? juce::roundToInt(lastValue + (value - lastValue) * t) : value;
            setValue(s, v, stroke);
        }
        lastStep = step; lastValue = value;
        repaint();
    }

    ProjectController& controller;
    ChannelRackGrid& grid;
    std::array<juce::TextButton, rack::stepFieldCount> fieldButtons;
    juce::TextButton scaleSnap;
    bool gestureActive{}, gestureBlocked{}, gestureFollow{};
    std::uint32_t gestureScope{};
    int gesturePattern{}, gestureChannel{};
    std::uint64_t gestureLane{}, gestureClip{};
    rack::StepField gestureField{rack::StepField::velocity};
    ProjectMusicalScale gestureScale;
    std::shared_ptr<const rack::Pattern> gestureContent;
    rack::StepField currentField{rack::StepField::velocity};
    int hoverStep{-1}, lastStep{-1}, lastValue{};
    std::uint32_t strokeCounter{};
    juce::String stroke;
};

// The strip above the graph editor that is dragged to make it taller or shorter.
class ChannelRackGraphResizer final : public juce::Component, public juce::SettableTooltipClient {
public:
    ChannelRackGraphResizer() {
        setName("Graph editor height");
        setTooltip("Drag to make the graph editor taller or shorter; double-click to reset");
        setMouseCursor(juce::MouseCursor::UpDownResizeCursor);
    }
    std::function<void()> onStart, onReset;
    std::function<void(int up)> onDrag;   // how far the pointer has moved up since it was pressed
    void paint(juce::Graphics& g) override {
        g.setColour(isMouseOverOrDragging() ? ui::colours::accent : ui::colours::lineStrong);
        g.fillRoundedRectangle(getLocalBounds().toFloat().withSizeKeepingCentre(48.0f, 2.0f), 1.0f);
    }
    void mouseEnter(const juce::MouseEvent&) override { repaint(); }
    void mouseExit(const juce::MouseEvent&) override { repaint(); }
    void mouseDown(const juce::MouseEvent& e) override {
        startY = e.getScreenY();
        if (e.getNumberOfClicks() >= 2) { if (onReset) onReset(); }
        else if (onStart) onStart();
    }
    void mouseDrag(const juce::MouseEvent& e) override { if (onDrag) onDrag(startY - e.getScreenY()); }

private:
    int startY{};
};

// The whole screen: pattern and swing controls on top, the rack, then the graph.
class ChannelRackView final : public juce::Component, public juce::DragAndDropTarget, public juce::FileDragAndDropTarget,
                              public ProjectChangeListener, private juce::ScrollBar::Listener {
public:
    static constexpr int toolbarHeight = 52, scrollBarHeight = 12, verticalBarWidth = 12, resizerHeight = 6;
    // The graph editor's height: its range, what it takes on its own when there is room, and how far it can be dragged.
    static constexpr int minGraph = 90, roomyGraph = 220, maxGraph = 420;

    explicit ChannelRackView(ProjectController& projectController)
        : controller(projectController), grid(projectController), graph(projectController, grid), scrollBar(false), verticalBar(true) {
        namespace col = ui::colours;
        setName("Channel rack");
        addAndMakeVisible(grid); addAndMakeVisible(graph); addAndMakeVisible(scrollBar); addChildComponent(verticalBar);
        scrollBar.addListener(this); verticalBar.addListener(this);
        grid.onLayoutChanged = [this] { resized(); };
        addAndMakeVisible(graphResizer);
        graphResizer.onStart = [this] { resizeStart = graph.getHeight(); };
        graphResizer.onDrag = [this](int up) { setGraphHeight(resizeStart + up); };
        graphResizer.onReset = [this] { setGraphHeight(0); };
        scrollBar.setAutoHide(true);
        verticalBar.setAutoHide(false);
        for (auto* label : {&patternLabel, &lengthLabel, &swingLabel}) {
            addAndMakeVisible(label);
            label->setFont(ui::font(10.5f, true));
            label->setColour(juce::Label::textColourId, col::textFaint);
        }
        patternLabel.setText("PATTERN", juce::dontSendNotification);
        lengthLabel.setText("STEPS", juce::dontSendNotification);
        swingLabel.setText("SWING", juce::dontSendNotification);
        addAndMakeVisible(patternBox); patternBox.setName("Pattern");
        patternBox.setTooltip("Choose the pattern to edit. While playing, use Session > Rack clips to launch a different clip.");
        patternBox.onChange = [this] {
            if (updating) return;
            controller.selectRackPattern(patternBox.getSelectedId() - 1);
            refresh();
        };
        for (auto* button : {&newPatternButton, &patternMenuButton, &addChannelButton}) addAndMakeVisible(button);
        newPatternButton.setButtonText("+"); newPatternButton.setName("New pattern"); newPatternButton.setTooltip("Add an empty pattern");
        newPatternButton.onClick = [this] { patternCommand(newPattern); };
        patternMenuButton.setButtonText("..."); patternMenuButton.setName("Pattern menu"); patternMenuButton.setTooltip("Clone, rename, clear or delete this pattern");
        patternMenuButton.onClick = [this] {
            showMenu(patternMenu(), patternMenuButton, [this](int id) { patternCommand(id); });
        };
        addChannelButton.setButtonText("+ Channel"); addChannelButton.setName("Add channel"); addChannelButton.setTooltip("Add a drum channel or a sampler");
        addChannelButton.onClick = [this] {
            showMenu(addChannelMenu(), addChannelButton, [this](int id) { addChannelCommand(id); });
        };
        addAndMakeVisible(lengthBox); lengthBox.setName("Pattern length");
        lengthBox.setTooltip("Number of sixteenth-note steps in this pattern");
        lengthBox.addItem("16 steps (1 bar)", 16); lengthBox.addItem("32 steps (2 bars)", 32); lengthBox.addItem("64 steps (4 bars)", 64);
        lengthBox.addItem("128 steps (8 bars)", 128);
        lengthBox.onChange = [this] {
            if (updating) return;
            const int length = lengthBox.getSelectedId();
            const auto result = command::CommandEngine(controller).execute(command::SetRackPatternLength{controller.channelRack().selectedPattern, length});
            refresh();
            hint.setText(result.changed ? juce::String("Pattern length changed.") : result.error, juce::dontSendNotification);
        };
        addAndMakeVisible(swing); swing.setName("Swing");
        swing.setTooltip("Delays every second sixteenth. 0% is straight; higher is more shuffled. Applies to all patterns.");
        swing.setRange(0.0, 100.0, 1.0);
        swing.setTextValueSuffix("%");
        swing.setTextBoxStyle(juce::Slider::TextBoxRight, false, 52, 24);
        swing.setDoubleClickReturnValue(true, 0.0);
        swing.onValueChange = [this] {
            if (updating) return;
            command::CommandEngine(controller).batch({command::SetRackSwing{swing.getValue() / 100.0}}, "Change swing", "rack-swing");
            if (onTitleChanged) onTitleChanged();
        };
        addAndMakeVisible(hint);
        hint.setText("Drag to paint, right-drag to erase. Shift-drag a step for pitch, Alt-drag for velocity, Ctrl-drag to select. Arrows and Enter edit from the keyboard.",
                     juce::dontSendNotification);
        hint.setFont(ui::font(12.0f));
        hint.setColour(juce::Label::textColourId, col::textFaint);
        hint.setJustificationType(juce::Justification::centredLeft);
        grid.onSelectionChanged = [this] { graph.repaint(); };
        grid.onStructureChanged = [this] { refresh(); };
        grid.onScrolled = [this](int x) { scrollBar.setCurrentRangeStart(x); graph.repaint(); };
        grid.onScrolledY = [this](int y) { verticalBar.setCurrentRangeStart(y); };
        refresh();
        controller.addChangeListener(this);
    }
    ~ChannelRackView() override { controller.removeChangeListener(this); scrollBar.removeListener(this); verticalBar.removeListener(this); }

    // UISCALE-07: re-read after another project is loaded, or after undo or redo put back something the rack
    // shows. An edit made in the rack is not answered here: the rack refreshes itself after its own edits.
    void projectChanged(ChangeSet changes) override {
        const bool put = changes.has(Change::restored)
            && changes.any(Change::rack | Change::devices | Change::tracks | Change::mixer | Change::settings | Change::tempo);
        if (put || changes.has(Change::projectLoaded)) refresh();
    }

    std::function<void()> onTitleChanged;
    // Like ChannelRackGrid::menuLauncher: lets the tests answer for the user.
    std::function<void(juce::PopupMenu, std::function<void(int)>)> menuLauncher;

    // The "..." menu next to the pattern chooser, and the "+ Channel" menu.
    enum AddChannelId { addSampler = 99, addSoundBase = 100, addSynthBase = 200 };
    juce::PopupMenu patternMenu() const {
        juce::PopupMenu menu;
        menu.addItem(newPattern, "New pattern", controller.canEditMidiClips() && command::refusal(controller.document(), command::CreateRackPattern{}).isEmpty());
        menu.addItem(clonePattern, "Clone pattern");
        menu.addItem(splitPatternToSongId, "Split by channel and place on Song",
                     controller.canEditMidiClips() && command::splitPatternToSong(controller.document(), controller.channelRack().selectedPattern).error.isEmpty());
        menu.addItem(splitPattern, "Split by channel",
                     controller.canEditMidiClips() && command::refusal(controller.document(), command::SplitRackPatternByChannel{controller.channelRack().selectedPattern}).isEmpty());
        menu.addItem(renamePattern, "Rename pattern...");
        menu.addSeparator();
        menu.addItem(importGroovePattern, "Import drum groove...");
        menu.addSubMenu("Import groove from Starter Pack", starterGrooveMenu());
        menu.addItem(exportMidiPattern, "Export MIDI pattern...",
                     !controller.channelRack().pattern(controller.channelRack().selectedPattern).empty());
        menu.addSeparator();
        menu.addItem(clearPattern, "Clear pattern");
        const bool used = controller.rackPatternInUse(controller.channelRack().selectedPattern);
        menu.addItem(deletePattern, used ? "Delete pattern (clear Session/Song uses first)" : "Delete pattern",
                     controller.channelRack().patternCount > 1 && !used);
        return menu;
    }
    juce::PopupMenu addChannelMenu() const {
        juce::PopupMenu menu;
        for (std::size_t i = 0; i < rack::builtinSounds.size(); ++i) menu.addItem(addSoundBase + static_cast<int>(i), rack::builtinSounds[i].name);
        juce::PopupMenu synths;
        for (int preset = 0; preset < alien::presetCount; ++preset)
            synths.addItem(addSynthBase + preset, alien::preset_names::synthName(preset), controller.channelRack().channelCount < rack::maxChannels);
        menu.addSubMenu("Built-in synth", synths);
        menu.addSeparator();
        menu.addItem(addSampler, "Sampler (load a file)...", controller.channelRack().channelCount < rack::maxChannels);
        return menu;
    }
    void addChannelCommand(int id) {
        if (id == addSampler) grid.addChannelWithFile();
        else if (id >= addSynthBase && id < addSynthBase + alien::presetCount) grid.addSynthChannel(id - addSynthBase);
        else if (id >= addSoundBase && id < addSoundBase + static_cast<int>(rack::builtinSounds.size()))
            grid.addChannelWithSound(rack::builtinSounds[static_cast<std::size_t>(id - addSoundBase)].id);
    }

    ChannelRackGrid& rackGrid() noexcept { return grid; }
    ChannelRackGraph& graphEditor() noexcept { return graph; }
    // Makes the graph editor `height` pixels tall as far as the window allows; 0 goes back to fitting the window.
    void setGraphHeight(int height) {
        userGraphHeight = height <= 0 ? 0 : juce::jlimit(minGraph, maxGraph, height);
        resized();
    }

    juce::String subtitle() const {
        const auto& p = controller.channelRack();
        const auto dot = juce::String(juce::CharPointer_UTF8("  \xc2\xb7  "));
        return juce::String::fromUTF8(p.patternNames[static_cast<std::size_t>(p.selectedPattern)].c_str()) + dot
             + juce::String(p.pattern(p.selectedPattern).length) + " steps" + dot + "swing " + juce::String(juce::roundToInt(p.swing * 100.0f)) + "%";
    }

    void setPlayhead(int step) { grid.setPlayhead(step); graph.repaint(); }

    // Re-read the document (after undo, open, new project, or an edit made here).
    void refresh() {
        const auto& p = controller.channelRack();
        updating = true;
        juce::StringArray names;
        for (int i = 0; i < p.patternCount; ++i)
            names.add(juce::String(i + 1) + "  " + juce::String::fromUTF8(p.patternNames[static_cast<std::size_t>(i)].c_str()));
        if (names != patternNames) {   // not while the user is choosing from the list
            patternNames = names;
            patternBox.clear(juce::dontSendNotification);
            for (int i = 0; i < names.size(); ++i) patternBox.addItem(names[i], i + 1);
        }
        patternBox.setSelectedId(p.selectedPattern + 1, juce::dontSendNotification);
        lengthBox.setSelectedId(p.pattern(p.selectedPattern).length, juce::dontSendNotification);
        swing.setValue(p.swing * 100.0, juce::dontSendNotification);
        addChannelButton.setEnabled(p.channelCount < rack::maxChannels);
        updating = false;
        // The rows (and the graph below them) share the height, and the name column sets where the steps start.
        if (p.channelCount != laidOutChannels || p.nameColumnWidth != laidOutNameWidth) resized();
        grid.refresh();
        layoutScroll();
        graph.repaint();
        repaint();
        if (onTitleChanged) onTitleChanged();
    }

    // Pattern commands, shared by the buttons, the menu and the tests.
    enum PatternCommand { newPattern = 1, clonePattern, renamePattern, clearPattern, deletePattern, importGroovePattern,
                          exportMidiPattern, splitPattern, splitPatternToSongId, starterGrooveBase = 1000 };
    void patternCommand(int id) {
        const int current = controller.channelRack().selectedPattern;
        const auto run = [this](const command::Command& edit) {
            if (const auto result = command::CommandEngine(controller).execute(edit); !result.ok) hint.setText(result.error, juce::dontSendNotification);
        };
        if (id == newPattern) command::CommandEngine(controller).execute(command::CreateRackPattern{});
        else if (id == clonePattern) run(command::CloneRackPattern{current});
        else if (id == splitPattern) run(command::SplitRackPatternByChannel{current});
        else if (id == splitPatternToSongId) {
            const auto plan = command::splitPatternToSong(controller.document(), current);
            if (plan.error.isNotEmpty()) hint.setText(plan.error, juce::dontSendNotification);
            else if (const auto result = command::CommandEngine(controller).batch(plan.commands, "Split pattern onto the Song"); !result.ok) hint.setText(result.error, juce::dontSendNotification);
        }
        else if (id == clearPattern) run(command::ClearRackPattern{current});
        else if (id == deletePattern) run(command::DeleteRackPattern{current});
        else if (id == importGroovePattern) { chooseGroove(); return; }
        else if (id == exportMidiPattern) { chooseMidiPatternExport(); return; }
        else if (id >= starterGrooveBase) {
            const auto index = static_cast<std::size_t>(id - starterGrooveBase);
            if (index < starterGrooves.size()) importGroove(starterGrooves[index].file);
            return;
        }
        else if (id == renamePattern) {
            const auto name = juce::String::fromUTF8(controller.channelRack().patternNames[static_cast<std::size_t>(current)].c_str());
            grid.askForName("Rename pattern", name, [this, current](const juce::String& text) {
                if (const auto result = command::CommandEngine(controller).execute(command::RenameRackPattern{current, text}); !result.ok) hint.setText(result.error, juce::dontSendNotification);
                refresh();
            });
            return;
        }
        refresh();
    }

    bool exportMidiPatternFile(const juce::File& file) {
        const auto target = midi_export::ensureMidiExtension(file);
        const auto meter = controller.timeline().meterMap().meterAtBar(0);
        const auto result = midi_export::exportRackPatternToFile(
            target, controller.channelRack(), controller.channelRack().selectedPattern,
            static_cast<double>(controller.document().bpm), meter.numerator, meter.denominator);
        hint.setText(midi_export::describeExport(result, target), juce::dontSendNotification);
        return result.ok;
    }

    // Imports a General MIDI drum groove as a new pattern (RackGrooveImport.h): one undo step, and the hint line
    // says which channels it played on. False when nothing was imported.
    bool importGroove(const juce::File& file) {
        const auto clip = midi_import::read(file);
        const auto name = file.getFileNameWithoutExtension();
        rack_groove::Report report;
        juce::String message;
        bool done = false;
        if (!clip.ok()) message = "No changes: " + clip.error;
        else {
            // The import is deterministic, so a trial on a copy gives the report for the hint line.
            auto trial = controller.channelRack();
            rack_groove::importGroove(trial, clip, name.toStdString(), &report);
            const auto result = command::CommandEngine(controller).execute(command::ImportRackGroove{std::make_shared<const midi_import::ImportedClip>(clip), name});
            done = result.changed;
            message = done ? rack_groove::describe(controller.channelRack(), report, name, clip) : "No changes: " + result.error;
        }
        refresh();
        hint.setText(message, juce::dontSendNotification);
        return done;
    }
    juce::String hintText() const { return hint.getText(); }
    // A MIDI clip dragged from the sample browser (MidiClipDrag.h) imports as a drum groove wherever it is dropped.
    bool isInterestedInDragSource(const SourceDetails& details) override { return mididrag::decode(details.description) != juce::File{}; }
    void itemDragEnter(const SourceDetails&) override { grooveDropping = true; repaint(); }
    void itemDragExit(const SourceDetails&) override { grooveDropping = false; repaint(); }
    void itemDropped(const SourceDetails& details) override {
        itemDragExit(details);
        if (const auto file = mididrag::decode(details.description); file != juce::File{}) importGroove(file);
    }
    // A file dragged in from Explorer takes the same route as one from the sample browser.
    bool isInterestedInFileDrag(const juce::StringArray& files) override { return filedrop::anyMidi(files); }
    void fileDragEnter(const juce::StringArray& files, int, int) override { if (files.size() == 1) { grooveDropping = true; repaint(); } }
    void fileDragExit(const juce::StringArray&) override { grooveDropping = false; repaint(); }
    void filesDropped(const juce::StringArray& files, int x, int y) override {
        if (files.size() != 1) { grooveDropping = false; repaint(); hint.setText(filedrop::oneFileMessage, juce::dontSendNotification); return; }
        itemDropped(filedrop::details(filedrop::midiPayload(files), x, y));
    }
    bool isGrooveDropTarget() const noexcept { return grooveDropping; }
    void paintOverChildren(juce::Graphics& g) override {
        if (!grooveDropping) return;
        g.setColour(ui::colours::accent);
        g.drawRoundedRectangle(getLocalBounds().toFloat().reduced(2), 4, 2);
    }
    // Where the Starter Pack is; tests point it at the source folder.
    juce::File starterFolder = starterPack::folder();

    void paint(juce::Graphics& g) override { g.fillAll(ui::colours::surface); }

    void resized() override {
        auto r = getLocalBounds();
        auto bar = r.removeFromTop(toolbarHeight).reduced(14, 8);
        auto column = [&](juce::Label& label, int width) {
            auto c = bar.removeFromLeft(width);
            label.setBounds(c.removeFromTop(14));
            return c;
        };
        auto pattern = column(patternLabel, 220);
        patternBox.setBounds(pattern.removeFromLeft(142));
        pattern.removeFromLeft(4);
        newPatternButton.setBounds(pattern.removeFromLeft(34));
        pattern.removeFromLeft(4);
        patternMenuButton.setBounds(pattern.removeFromLeft(34));
        bar.removeFromLeft(14);
        lengthBox.setBounds(column(lengthLabel, 150));
        bar.removeFromLeft(14);
        swing.setBounds(column(swingLabel, 220));
        addChannelButton.setBounds(bar.removeFromRight(110).withTrimmedTop(14));
        hint.setBounds(r.removeFromBottom(24).reduced(14, 0));
        laidOutChannels = controller.channelRack().channelCount;
        laidOutNameWidth = controller.channelRack().nameColumnWidth;
        const int rows = juce::jmax(4, laidOutChannels);
        const int wanted = ChannelRackGrid::rulerHeight + rows * ChannelRackGrid::minRow;
        // Dragged taller, the editor takes room from the rows (they scroll), but leaves four of them.
        const int room = r.getHeight() - scrollBarHeight - resizerHeight;
        const int most = juce::jlimit(minGraph, maxGraph, room - (ChannelRackGrid::rulerHeight + 4 * ChannelRackGrid::minRow));
        const int graphHeight = userGraphHeight > 0 ? juce::jmin(userGraphHeight, most)
                                                    : juce::jlimit(minGraph, roomyGraph, room - wanted);
        graph.setBounds(r.removeFromBottom(graphHeight));
        graphResizer.setBounds(r.removeFromBottom(resizerHeight));
        auto bar2 = r.removeFromBottom(scrollBarHeight);
        // More channels than the window has room for: the rows scroll.
        const bool scrolls = ChannelRackGrid::rulerHeight + laidOutChannels * ChannelRackGrid::minRow > r.getHeight();
        scrollBar.setBounds(bar2.withTrimmedLeft(grid.headerWidth()).withTrimmedRight(scrolls ? verticalBarWidth : 0));
        verticalBar.setVisible(scrolls);
        if (scrolls) verticalBar.setBounds(r.removeFromRight(verticalBarWidth).withTrimmedTop(ChannelRackGrid::rulerHeight));
        grid.setBounds(r);
        graph.resized();   // its buttons fill the header, which may have changed width without the graph changing size
        graph.repaint();
        layoutScroll();
    }

private:
    juce::PopupMenu starterGrooveMenu() const {
        starterGrooves.clear();
        for (const auto& clip : starterPack::midiClips(starterFolder)) if (clip.isDrumGroove()) starterGrooves.push_back(clip);
        juce::PopupMenu menu;
        for (std::size_t i = 0; i < starterGrooves.size(); ++i)
            menu.addItem(starterGrooveBase + static_cast<int>(i), starterGrooves[i].file.getFileNameWithoutExtension());
        if (starterGrooves.empty()) menu.addItem(starterGrooveBase - 1, "Starter Pack not found next to Alien Studio", false);
        return menu;
    }
    void chooseGroove() {
        const auto grooves = starterFolder.getChildFile("MIDI").getChildFile("Drum Grooves");
        grooveChooser = std::make_unique<juce::FileChooser>("Import a drum groove as a new pattern", grooves.isDirectory() ? grooves : juce::File{}, "*.mid;*.midi");
        juce::Component::SafePointer<ChannelRackView> safe(this);
        grooveChooser->launchAsync(juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles,
            [safe](const juce::FileChooser& chooser) {
                if (safe != nullptr && chooser.getResult().existsAsFile()) safe->importGroove(chooser.getResult());
            });
    }
    void chooseMidiPatternExport() {
        const auto& rack = controller.channelRack();
        if (rack.pattern(rack.selectedPattern).empty()) {
            hint.setText("This pattern has no notes to export.", juce::dontSendNotification);
            return;
        }
        const auto& rawName = rack.patternNames[static_cast<std::size_t>(rack.selectedPattern)];
        auto stem = juce::File::createLegalFileName(juce::String::fromUTF8(rawName.c_str(), static_cast<int>(rawName.size())).trim())
            .trimCharactersAtStart(". ").trimCharactersAtEnd(". ");
        if (stem.isEmpty()) stem = "Pattern";
        const auto suggested = juce::File::getSpecialLocation(juce::File::userDocumentsDirectory).getChildFile(stem + ".mid");
        grooveChooser = std::make_unique<juce::FileChooser>("Export MIDI pattern", suggested, "*.mid");
        juce::Component::SafePointer<ChannelRackView> safe(this);
        grooveChooser->launchAsync(juce::FileBrowserComponent::saveMode | juce::FileBrowserComponent::canSelectFiles
                                   | juce::FileBrowserComponent::warnAboutOverwriting,
            [safe](const juce::FileChooser& chooser) {
                if (safe != nullptr && chooser.getResult() != juce::File{})
                    safe->exportMidiPatternFile(chooser.getResult());
            });
    }
    void showMenu(juce::PopupMenu menu, juce::Component& target, std::function<void(int)> chosen) {
        juce::Component::SafePointer<ChannelRackView> safe(this);
        std::function<void(int)> done = [safe, chosen = std::move(chosen)](int id) { if (safe != nullptr && id != 0) chosen(id); };
        if (menuLauncher) { menuLauncher(std::move(menu), std::move(done)); return; }
        menu.showMenuAsync(juce::PopupMenu::Options().withTargetComponent(&target), std::move(done));
    }
    void layoutScroll() {
        const int visible = grid.stepAreaWidth(), total = grid.contentWidth();
        scrollBar.setRangeLimits(0.0, static_cast<double>(juce::jmax(total, visible)));
        scrollBar.setCurrentRange(grid.scrollPosition(), visible);
        const int shown = grid.visibleRowsHeight();
        verticalBar.setRangeLimits(0.0, static_cast<double>(juce::jmax(grid.contentHeight(), shown)));
        verticalBar.setCurrentRange(grid.scrollPositionY(), shown);
    }
    void scrollBarMoved(juce::ScrollBar* bar, double start) override {
        if (bar == &verticalBar) { grid.setScrollPositionY(static_cast<int>(start)); return; }
        grid.setScrollPosition(static_cast<int>(start));
        graph.repaint();
    }

    ProjectController& controller;
    ChannelRackGrid grid;
    ChannelRackGraph graph;
    juce::ScrollBar scrollBar, verticalBar;
    ChannelRackGraphResizer graphResizer;
    int userGraphHeight{}, resizeStart{};
    int laidOutChannels{-1}, laidOutNameWidth{-1};
    juce::Label patternLabel, lengthLabel, swingLabel, hint;
    mutable std::vector<starterPack::MidiClip> starterGrooves;   // what the last Starter Pack groove menu offered
    bool grooveDropping{};   // a MIDI clip is being dragged over the rack
    std::unique_ptr<juce::FileChooser> grooveChooser;
    juce::ComboBox patternBox, lengthBox;
    juce::StringArray patternNames;
    juce::TextButton newPatternButton, patternMenuButton, addChannelButton;
    juce::Slider swing{juce::Slider::LinearHorizontal, juce::Slider::TextBoxRight};
    bool updating{};
};

} // namespace alien
