#pragma once
#include "LayoutBreakpoints.h"
#include "NoteRepeat.h"
#include "Arpeggiator.h"
#include "StudioWidgets.h"
#include "UiLocale.h"
#include "Branding.h"
#include "MidiRecording.h"
#include "ViewModes.h"
#include "Tuning.h"
#include "TapTempo.h"
#include "TempoCommands.h"
#include <algorithm>
#include <array>
#include <functional>

namespace alien {

// Application top bar: brand, view switch, transport (play + LCD with tempo)
// and project file actions. It only reports intent through callbacks.
// The tempo field. Dragging moves it one BPM per pixel from where it was, and the wheel one BPM per notch (hold Ctrl
// for hundredths of either); right-click types a value. It does both itself: juce::Slider would jump to the value
// under the pointer, which on a field this small is some 40 BPM per pixel, and move 34 BPM per notch.
struct TempoSlider final : juce::Slider {
    using juce::Slider::Slider;
    std::function<void()> onType;
    double snapValue(double value, DragMode mode) override {
        if (mode != notDragging) return pressedValue;   // juce::Slider::mouseDown places the value; a press alone must not change it
        return fine() ? value : std::round(value);
    }
    void mouseDown(const juce::MouseEvent& e) override {
        if (e.mods.isPopupMenu()) { if (onType) onType(); return; }
        pressedValue = reached = getValue();
        lastY = e.position.y;
        wasFine = fine();
        juce::Slider::mouseDown(e);
    }
    void mouseDrag(const juce::MouseEvent& e) override {
        if (!dragging || !isEnabled()) return;
        if (fine() && !wasFine) reached = getValue();   // hundredths start from the whole BPM on show
        wasFine = fine();
        reached = juce::jlimit(getMinimum(), getMaximum(), reached + static_cast<double>(lastY - e.position.y) * (fine() ? 0.01 : 1.0));
        lastY = e.position.y;
        const bool back = std::abs(reached - pressedValue) < 1.0e-6;   // keeps a typed fraction
        setValue(back ? pressedValue : fine() ? reached : std::round(reached), juce::sendNotificationSync);
        // The bar sits at the top of the screen, so a drag up needs more room. Mouse only: a finger or pen does not follow
        // the moved pointer, and the tempo would run away.
        if (e.source.isMouse()) e.source.enableUnboundedMouseMovement(true, true);
    }
    void mouseUp(const juce::MouseEvent& e) override {
        e.source.enableUnboundedMouseMovement(false, true);   // before juce::Slider does, which would always move the pointer back to the field
        juce::Slider::mouseUp(e);
    }
    void mouseWheelMove(const juce::MouseEvent& e, const juce::MouseWheelDetails& wheel) override {
        if (!ui::wheelMovesControls || !isEnabled()) { juce::Component::mouseWheelMove(e, wheel); return; }
        if (e.mods.isAnyMouseButtonDown()) return;
        // Every event counts, also one with the time stamp of the last: juce::Slider skips those, and quick notches can share one.
        const float turned = (std::abs(wheel.deltaX) > std::abs(wheel.deltaY) ? -wheel.deltaX : wheel.deltaY) * (wheel.isReversed ? -1.0f : 1.0f);
        if (turned * partOfNotch < 0.0f || fine() != partIsFine) partOfNotch = 0.0f;   // turning back, or Ctrl changing, starts afresh
        partIsFine = fine();
        partOfNotch += notches(turned, wheel.isSmooth);
        const float whole = std::trunc(partOfNotch + std::copysign(0.001f, partOfNotch));   // twelve twelfths add up to just under one
        partOfNotch -= whole;
        if (whole != 0.0f) setValue(getValue() + static_cast<double>(whole) * (fine() ? 0.01 : 1.0), juce::sendNotificationSync);
    }
    void mouseExit(const juce::MouseEvent& e) override { partOfNotch = 0.0f; juce::Slider::mouseExit(e); }
    // Only between these is it a drag: an Alt+click resets to 120 without starting one.
    void startedDragging() override { dragging = true; }
    void stoppedDragging() override { dragging = false; }
    void modifierKeysChanged(const juce::ModifierKeys&) override {}   // juce::Slider would move the pointer mid-drag when Ctrl is let go
private:
    static bool fine() { return juce::ModifierKeys::currentModifiers.isCommandDown(); }
    // How many notches one wheel event is. A trackpad has none, so 40 pixels of scrolling stand for one.
    static float notches(float turned, bool smooth) {
        if (smooth) return turned * 256.0f / 20.0f;
#if JUCE_WINDOWS
        return turned * 256.0f / 60.0f;   // one event can be part of a notch, or several
#else
        return turned > 0.0f ? 1.0f : turned < 0.0f ? -1.0f : 0.0f;   // one event each; macOS makes them larger the faster the wheel turns
#endif
    }
    double pressedValue = 0.0, reached = 0.0;
    float lastY = 0.0f, partOfNotch = 0.0f;
    bool dragging = false, wasFine = false, partIsFine = false;
};

class TopBar final : public juce::Component {
public:
    static constexpr int height = 92;

    TopBar() {
        namespace col = ui::colours;
        addAndMakeVisible(brandMark);
        addAndMakeVisible(title);
        title.setText("Alien Studio", juce::dontSendNotification);
        title.setFont(ui::font(15.0f, true));
        title.setColour(juce::Label::textColourId, col::text);
        title.setJustificationType(juce::Justification::bottomLeft);
        title.setInterceptsMouseClicks(false, false);
        addAndMakeVisible(brandSubtitle);
        brandSubtitle.setText("PATTERN STUDIO", juce::dontSendNotification);
        brandSubtitle.setFont(ui::font(9.5f, true));
        brandSubtitle.setColour(juce::Label::textColourId, col::accent);
        brandSubtitle.setJustificationType(juce::Justification::topLeft);
        brandSubtitle.setInterceptsMouseClicks(false, false);

        const std::array<const char*, viewCount> viewNames{"Piano Roll", "Session", "Song", "Mixer", "Rack"};
        constexpr std::array viewGlyphs{ui::Glyph::pianoRoll, ui::Glyph::session,
                                       ui::Glyph::song, ui::Glyph::mixer, ui::Glyph::rack};
        for (int i = 0; i < viewCount; ++i) {
            auto& b = viewButtons[static_cast<std::size_t>(i)];
            const juce::String name(viewNames[static_cast<std::size_t>(i)]);
            addAndMakeVisible(b);
            b.setButtonText(name);
            b.setGlyph(viewGlyphs[static_cast<std::size_t>(i)]);
            b.setGlyphAboveText(true);
            b.setName("Show " + name + " view");
            b.getProperties().set("style", "tab");
            b.setRadioGroupId(1001);
            b.setTooltip("Show the " + name + " view");
            b.onClick = [this, i] { if (onViewSelected) onViewSelected(switchViews[static_cast<std::size_t>(i)]); };
        }

        addAndMakeVisible(extraViews);
        // The views without a button of their own. A combo id is the place in moreViews plus one.
        extraViews.addItem("Drums", 1);
        extraViews.addItem("Audio lab", 2); extraViews.addItem("Plugins", 3);
        extraViews.setTextWhenNothingSelected("More...");
        extraViews.onChange = [this] {
            const int chosen = extraViews.getSelectedId();
            if (onViewSelected && chosen > 0 && chosen <= static_cast<int>(moreViews.size())) onViewSelected(moreViews[static_cast<std::size_t>(chosen - 1)]);
        };
        addAndMakeVisible(songMode);
        songMode.setButtonText("Song mode");
        songMode.setName("Song mode");
        songMode.getProperties().set("style", "tab");
        songMode.setClickingTogglesState(true);
        songMode.setTooltip("Song mode on: Play plays the whole Song from any view, so drums, synths and vocals are heard together. "
                            "Off: Play plays the pattern or clips of the view you are in.");
        songMode.setColour(juce::TextButton::buttonOnColourId, col::accent.withAlpha(0.35f));
        songMode.onClick = [this] { if (onSongModeToggled) onSongModeToggled(songMode.getToggleState()); };
        // REQ-39: the Simple / Pro switch. It only changes which controls are shown.
        addAndMakeVisible(simpleButton);
        simpleButton.getProperties().set("style", "tab");
        simpleButton.setClickingTogglesState(true);
        simpleButton.setColour(juce::TextButton::buttonOnColourId, col::accent.withAlpha(0.45f));
        simpleButton.onClick = [this] { if (onSimpleToggled) onSimpleToggled(simpleButton.getToggleState()); };
        applyLanguage();
        addAndMakeVisible(tapTempoButton);
        tapTempoButton.setButtonText("Tap");
        tapTempoButton.setName("Tap tempo");
        tapTempoButton.setTooltip("Tap on the beat; the tempo follows the last eight taps. A pause of two and a half seconds starts over.");
        tapTempoButton.onClick = [this] {
            const double bpm = tapTracker.tap(juce::Time::getMillisecondCounterHiRes());
            if (bpm > 0.0) tempo.setValue(std::round(bpm), juce::sendNotificationSync);
        };
        addAndMakeVisible(nudgeDownButton);
        nudgeDownButton.setButtonText("-");
        nudgeDownButton.setName("Tempo nudge down");
        nudgeDownButton.setTooltip("Slow the tempo by 1 BPM. Hold Shift for 5.");
        nudgeDownButton.onClick = [this] { nudgeTempo(-1); };
        addAndMakeVisible(nudgeUpButton);
        nudgeUpButton.setButtonText("+");
        nudgeUpButton.setName("Tempo nudge up");
        nudgeUpButton.setTooltip("Speed the tempo up by 1 BPM. Hold Shift for 5.");
        nudgeUpButton.onClick = [this] { nudgeTempo(1); };
        addAndMakeVisible(syncSource);
        syncSource.addItem("Sync: Internal", 1);
        syncSource.addItem("Sync: MIDI Clock", 2);
        syncSource.addItem("Sync: Ableton Link", 3);
        syncSource.addItem("Sync: MTC / SMPTE", 4);
        syncSource.addItem("Sync: OSC", 5);
        syncSource.setSelectedId(1, juce::dontSendNotification);
        syncSource.setTooltip("Choose the external transport clock source");
        syncSource.onChange = [this] { if (onSyncSourceChanged) onSyncSourceChanged(syncSource.getSelectedId() - 1); };
        addAndMakeVisible(play);
        play.setButtonText("Play");
        play.setIconOnly(true);
        play.setGlyph(ui::Glyph::play);
        play.setName("Start or stop playback");
        play.setTooltip("Start or stop the current pattern");
        play.setColour(juce::TextButton::buttonColourId, col::control);
        play.setColour(juce::TextButton::buttonOnColourId, col::accent);
        play.setGlyphColour(col::accent);
        play.onClick = [this] { if (onPlayToggled) onPlayToggled(); };

        addAndMakeVisible(record);
        record.setButtonText("Record");
        record.setIconOnly(true);
        record.setGlyph(ui::Glyph::record);
        record.setName("Record MIDI");
        record.setTooltip("Record MIDI into the selected clip. Press again to stop.");
        record.setColour(juce::TextButton::buttonColourId, col::control);
        record.setColour(juce::TextButton::buttonOnColourId, col::danger);
        record.setColour(juce::TextButton::textColourOnId, col::text);
        record.setGlyphColour(col::danger);
        record.onClick = [this] { if (onRecordToggled) onRecordToggled(); };

        addAndMakeVisible(metronome);
        metronome.setButtonText("Metronome");
        metronome.setIconOnly(true);
        metronome.setGlyph(ui::Glyph::metronome);
        metronome.setName("Metronome");
        metronome.setTooltip("Click along with the tempo while playing. The count-in always clicks.");
        metronome.setClickingTogglesState(true);
        metronome.setColour(juce::TextButton::buttonColourId, col::control);
        metronome.setColour(juce::TextButton::buttonOnColourId, col::accent);
        metronome.setColour(juce::TextButton::textColourOnId, col::accentInk);
        metronome.setGlyphColour(col::textDim);
        metronome.onClick = [this] { if (onMetronomeToggled) onMetronomeToggled(metronome.getToggleState()); };

        addAndMakeVisible(recordOptions);
        recordOptions.setButtonText("Recording options");
        recordOptions.setIconOnly(true);
        recordOptions.setGlyph(ui::Glyph::chevronDown);
        recordOptions.setName("Recording options");
        recordOptions.setTooltip("Count-in, metronome volume, overdub or replace, and latency compensation");
        recordOptions.getProperties().set("style", "ghost");
        recordOptions.onClick = [this] { showRecordOptions(); };

        addAndMakeVisible(transportDisplay);
        tempo.setSliderStyle(juce::Slider::LinearBarVertical);
        tempo.setTextBoxStyle(juce::Slider::NoTextBox, false, 0, 0);
        tempo.setRange(alien::tap_tempo::minBpm, alien::tap_tempo::maxBpm, 0.01);
        tempo.textFromValueFunction = [](double value) { return alien::tempo_edit::bpmText(value); };
        tempo.setValue(120, juce::dontSendNotification);
        tempo.onType = [this] { askForTempo(); };
        tempo.setName("Tempo");
        tempo.setTooltip("Tempo in beats per minute. Drag up/down or use the mouse wheel (Ctrl for hundredths); right-click to type it; double-click resets to 120. Range 20 to 999.");
        tempo.setDoubleClickReturnValue(true, 120.0);
        tempo.setColour(juce::Slider::textBoxOutlineColourId, juce::Colours::transparentBlack);
        tempo.onValueChange = [this] { if (onTempoChanged) onTempoChanged(tempo.getValue()); };
        tempo.onDragEnd = [this] { if (onTempoCommitted) onTempoCommitted(); };

        for (auto* b : {&newButton, &openButton, &saveButton, &portableButton, &undoButton, &redoButton}) {
            addAndMakeVisible(b);
            b->getProperties().set("style", "ghost");
        }
        undoButton.setButtonText("Undo");
        undoButton.setGlyph(ui::Glyph::undo);
        undoButton.setIconOnly(true);
        undoButton.setName("Undo");
        undoButton.onClick = [this] { if (onUndo) onUndo(); };
        redoButton.setButtonText("Redo");
        redoButton.setGlyph(ui::Glyph::redo);
        redoButton.setIconOnly(true);
        redoButton.setName("Redo");
        redoButton.onClick = [this] { if (onRedo) onRedo(); };
        setUndoState({}, {});
        newButton.setButtonText("New");
        newButton.setGlyph(ui::Glyph::newDocument);
        newButton.setName("New Alien Studio session");
        newButton.setTooltip("Start a new, empty session (Ctrl+N)");
        newButton.onClick = [this] { if (onNew) onNew(); };
        saveButton.setButtonText("Save");
        saveButton.setGlyph(ui::Glyph::save);
        saveButton.setName("Save Alien Studio session project");
        saveButton.setTooltip("Save the session project (Ctrl+S)");
        saveButton.onClick = [this] { if (onSave) onSave(); };
        portableButton.setButtonText("Save portable");
        portableButton.setGlyph(ui::Glyph::collect);
        portableButton.setName("Save project copy with collected audio");
        portableButton.setTooltip("Save a project file and adjacent media folder; move both together");
        portableButton.onClick = [this] { if (onSavePortable) onSavePortable(); };
        openButton.setButtonText("Open");
        openButton.setGlyph(ui::Glyph::open);
        openButton.setName("Open Alien Studio session project");
        openButton.setTooltip("Open a session project (Ctrl+O)");
        openButton.onClick = [this] { if (onOpen) onOpen(); };
    }

    std::function<void(views::Id)> onViewSelected;   // a view button or a "More..." entry was chosen
    std::function<void()> onRecordToggled;
    std::function<void(bool)> onMetronomeToggled;
    std::function<void(const RecordSettings&)> onRecordSettingsChanged;
    // INTEL-01 Play in key: 0 off, 1 project scale, 2 Song chords. Kept for the session.
    std::function<void(int)> onPlayInKey;
    static constexpr int playInKeyBase = 1100;
    int playInKeyMode() const noexcept { return playInKey; }
    // MIDI-07 Note repeat: the rate index (NoteRepeat::rateBeats, 0 off).
    std::function<void(int)> onNoteRepeat;
    static constexpr int noteRepeatBase = 1200;
    int noteRepeatRate() const noexcept { return noteRepeat; }
    // INTEL-01 arpeggiator: the rate index (NoteRepeat::rateBeats, 0 off), the order (Arpeggiator::Order) and 1-4
    // octaves. Kept for the session.
    std::function<void(int, int, int)> onArpeggiator;
    // MIDI-08: the live input is an MPE controller (per-note bend of 48 semitones, pressure and slide). Kept for the session.
    std::function<void(bool)> onMpe;
    static constexpr int mpeId = 1600;
    bool mpeMode() const noexcept { return mpe; }
    static constexpr int arpRateBase = 1500, arpOrderBase = 1520, arpOctaveBase = 1530;
    int arpeggiatorRate() const noexcept { return arpRate; }
    // Loop recording length in bars (0: until stopped), kept for the session (T2-05).
    std::function<void(int)> onLoopRecordBars;
    static constexpr int loopRecordBase = 900;
    // MIDI-09 Tuning: 0 the standard tuning, 1..N a built-in tuning (tuning::builtIns, 1-based), tuningLoadFile
    // to load a Scala file. The project's tuning is shown with setTuning.
    std::function<void(int)> onTuning;
    // Part 3: tuningLoadMapping loads a Scala keyboard mapping (.kbm) for the current tuning; tuningClearMapping drops it.
    static constexpr int tuningBase = 1300, tuningLoadFile = 1399, tuningLoadMapping = 1398, tuningClearMapping = 1397;
    void setTuning(const ProjectTuning& t) { tuning = t; }
    static constexpr std::array<int, 5> loopRecordChoices{1, 2, 4, 8, 16};
    int loopRecordLength() const noexcept { return loopRecordBars; }
    std::function<void()> onPlayToggled, onTempoCommitted, onNew, onOpen, onSave, onSavePortable, onUndo, onRedo;
    std::function<void(bool)> onSongModeToggled;   // the "Song mode" switch was clicked (true: on)
    std::function<void(double)> onTempoChanged;
    std::function<void(int)> onSyncSourceChanged; // 0 internal, 1 MIDI Clock, 2 Ableton Link, 3 MIDI Time Code

    // Lights the button, or picks the "More..." entry, of the view showing. The empty id: none (the devices are showing).
    void setActiveView(views::Id view) {
        const auto more = std::find(moreViews.begin(), moreViews.end(), view);
        extraViews.setSelectedId(more != moreViews.end() ? static_cast<int>(more - moreViews.begin()) + 1 : 0, juce::dontSendNotification);
        for (std::size_t i = 0; i < viewButtons.size(); ++i)
            viewButtons[i].setToggleState(switchViews[i] == view, juce::dontSendNotification);
    }
    void setSongMode(bool on) { songMode.setToggleState(on, juce::dontSendNotification); }
    void setSyncSource(int source) {
        syncSource.setSelectedId(source + 1, juce::dontSendNotification);
        showAdvanced();
    }
    // REQ-39: Simple hides the clock source and the tempo nudges. A clock source other than Internal stays in view.
    void setSimple(bool on) {
        simple = on;
        simpleButton.setToggleState(on, juce::dontSendNotification);
        showAdvanced();
    }
    void applyLanguage() {
        simpleButton.setButtonText(locale::tr(locale::Id::simpleMode));
        simpleButton.setName("Simple mode");
        simpleButton.setTooltip(locale::tr(locale::Id::simpleModeTip));
    }
    std::function<void(bool)> onSimpleToggled;
    bool isSongMode() const { return songMode.getToggleState(); }

    void setPlaying(bool playing) {
        if (play.getToggleState() == playing) return;
        play.setToggleState(playing, juce::dontSendNotification);
        play.setGlyph(playing ? ui::Glyph::stop : ui::Glyph::play);
        play.setButtonText(playing ? "Stop" : "Play");
    }

    // 0 = idle, 1 = counting in, 2 = recording (RecordControls::Phase).
    void setRecordState(int phase) {
        if (phase == recordPhase) return;
        recordPhase = phase;
        record.setColour(juce::TextButton::buttonOnColourId, phase == RecordControls::countIn ? ui::colours::warning : ui::colours::danger);
        record.setColour(juce::TextButton::textColourOnId, phase == RecordControls::countIn ? ui::colours::accentInk : ui::colours::text);
        record.setToggleState(phase != RecordControls::idle, juce::dontSendNotification);
        record.setTooltip(phase == RecordControls::countIn ? "Counting in. Press to cancel."
                          : phase == RecordControls::recording ? "Recording. Press to stop."
                                                               : "Record MIDI into the selected clip. Press again to stop.");
    }

    void setRecordSettings(const RecordSettings& settings) {
        recordSettings = settings;
        metronome.setToggleState(settings.metronome, juce::dontSendNotification);
    }

    // Shown in the options tooltip so the player can judge the compensation.
    void setOutputLatencyMs(double ms) {
        recordOptions.setTooltip("Count-in, metronome volume, overdub or replace, and latency compensation. Device output latency "
                                 + juce::String(ms, 1) + " ms is compensated automatically.");
    }

    void setPosition(int step, bool running, const juce::String& source, const juce::String& position = {}, const juce::String& meter = "4/4") {
        transportDisplay.setPosition(step, running, source, position, meter);
    }
    // One nudge step is 1 BPM, or 5 with Shift held; the change goes through the same path as a drag.
    void nudgeTempo(int direction) {
        const int step = juce::ModifierKeys::currentModifiers.isShiftDown() ? 5 : 1;
        tempo.setValue(alien::tap_tempo::nudged(tempo.getValue(), direction * step), juce::sendNotificationSync);
    }
    void tapTempo() { tapTempoButton.onClick(); }
    // What the typing box does with its text: false (and no change) unless it is a number from 20 to 999.
    bool typeTempo(const juce::String& typed) {
        const auto text = typed.trim();
        if (text.isEmpty() || !text.containsOnly("0123456789.") || text.indexOfChar('.') != text.lastIndexOfChar('.')) return false;
        const double bpm = text.getDoubleValue();
        if (bpm < alien::tap_tempo::minBpm || bpm > alien::tap_tempo::maxBpm) return false;
        tempo.setValue(alien::tempo_edit::rounded(bpm), juce::sendNotificationSync);
        return true;
    }
    void setTempo(double bpm) { tempo.setValue(bpm, juce::dontSendNotification); }
    bool isTempoDragging() const { return tempo.isMouseButtonDown(); }
    double tempoValue() const { return tempo.getValue(); }
    void openRecordingOptions() { showRecordOptions(); }

    void setBusy(bool busy) {
        record.setEnabled(!busy || recordPhase != RecordControls::idle);
        saveButton.setEnabled(!busy); portableButton.setEnabled(!busy); openButton.setEnabled(!busy);
        newButton.setEnabled(!busy);
    }

    // Empty label: nothing to undo/redo.
    void setUndoState(const juce::String& undoLabel, const juce::String& redoLabel) {
        undoButton.setEnabled(undoLabel.isNotEmpty());
        redoButton.setEnabled(redoLabel.isNotEmpty());
        undoButton.setTooltip(undoLabel.isNotEmpty() ? "Undo " + undoLabel + " (Ctrl+Z)" : juce::String("Nothing to undo"));
        redoButton.setTooltip(redoLabel.isNotEmpty() ? "Redo " + redoLabel + " (Ctrl+Shift+Z)" : juce::String("Nothing to redo"));
    }

    void resized() override {
        extraViews.setBounds(12, 62, 155, 24);
        songMode.setBounds(175, 62, 104, 24);
        simpleButton.setBounds(288, 62, 72, 24);
        int x = 366;   // REQ-39: a hidden control leaves no gap
        if (syncSource.isVisible()) { syncSource.setBounds(x, 62, 150, 24); x += 158; }
        tapTempoButton.setBounds(x, 62, 52, 24);
        nudgeDownButton.setBounds(x + 58, 62, 30, 24);
        nudgeUpButton.setBounds(x + 92, 62, 30, 24);
        auto top = getLocalBounds().withHeight(58).reduced(12, 0);
        // Five view buttons plus the full-size file buttons need about 1440 pixels before the clock is still whole.
        const bool compact = getWidth() < ui::breakpoint::topBarCompactWidth;
        brandMark.setBounds(top.removeFromLeft(36).withSizeKeepingCentre(36, 36));
        top.removeFromLeft(8);
        if (!compact) {
            auto brand = top.removeFromLeft(118);
            title.setBounds(brand.removeFromTop(brand.getHeight() / 2 + 2));
            brandSubtitle.setBounds(brand.translated(1, 0));
        }
        title.setVisible(!compact);
        brandSubtitle.setVisible(!compact);
        top.removeFromLeft(compact ? 4 : 10);

        // The view buttons need room. On a narrow window they are a little tighter, so the transport display keeps
        // about its full width.
        auto widths = compact ? std::array<int, viewCount>{74, 62, 50, 54, 50}
                              : std::array<int, viewCount>{88, 74, 56, 62, 56};
        // Keep the tempo display usable when the window is close to its minimum width.
        if (getWidth() < ui::breakpoint::topBarTightWidth) widths = {70, 58, 50, 50, 50};
        int total = 20;
        for (const int w : widths) total += w;
        auto views = top.removeFromLeft(total).withSizeKeepingCentre(total, 38);
        viewSwitchBounds = views.expanded(4, 4);
        for (std::size_t i = 0; i < viewButtons.size(); ++i) {
            viewButtons[i].setBounds(views.removeFromLeft(widths[i]));
            views.removeFromLeft(4);
        }

        auto files = top.removeFromRight(compact ? 152 : 372);
        for (auto* b : {&portableButton, &saveButton, &openButton, &newButton}) {
            b->setIconOnly(compact);
            const int w = compact ? 34 : (b == &portableButton ? 128 : b == &newButton ? 70 : 76);
            b->setBounds(files.removeFromRight(w).withSizeKeepingCentre(w, 32));
            files.removeFromRight(compact ? 4 : 2);
        }
        top.removeFromRight(6);
        auto history = top.removeFromRight(72);
        redoButton.setBounds(history.removeFromRight(34).withSizeKeepingCentre(34, 32));
        history.removeFromRight(4);
        undoButton.setBounds(history.removeFromRight(34).withSizeKeepingCentre(34, 32));

        // The view switch background extends four pixels beyond its last button.
        top.removeFromLeft(8);
        constexpr int metronomeGap = 6;
        const int recordWidth = 34 + metronomeGap + 20 + 6 + 40 + 6;
        const int transportWidth = recordWidth + 44 + 8 + 300;
        auto transport = top.withSizeKeepingCentre(juce::jmin(top.getWidth(), transportWidth), 44);
        metronome.setBounds(transport.removeFromLeft(34).withSizeKeepingCentre(34, 32));
        transport.removeFromLeft(metronomeGap);
        recordOptions.setBounds(transport.removeFromLeft(20).withSizeKeepingCentre(20, 32));
        transport.removeFromLeft(6);
        record.setBounds(transport.removeFromLeft(40).withSizeKeepingCentre(40, 40));
        transport.removeFromLeft(6);
        play.setBounds(transport.removeFromLeft(44).withSizeKeepingCentre(44, 40));
        transport.removeFromLeft(8);
        transportDisplay.setBounds(transport);
    }

    void paint(juce::Graphics& g) override {
        const auto r = getLocalBounds();
        g.fillAll(ui::colours::surface);
        g.setColour(ui::colours::line);
        g.fillRect(r.getX(), r.getBottom() - 1, r.getWidth(), 1);
        ui::drawCard(g, viewSwitchBounds.toFloat(), ui::colours::inset, 10.0f);
        ui::drawCard(g, songMode.getBounds().toFloat(), ui::colours::inset, 7.0f);
    }

private:
    void showAdvanced() {
        syncSource.setVisible(!simple || syncSource.getSelectedId() > 1);
        nudgeDownButton.setVisible(!simple);
        nudgeUpButton.setVisible(!simple);
        resized();
    }
    bool simple{};
    void askForTempo() {
        auto* window = new juce::AlertWindow("Tempo", "Beats per minute, 20 to 999.", juce::MessageBoxIconType::NoIcon, this);
        window->addTextEditor("bpm", alien::tempo_edit::bpmText(tempo.getValue()));
        window->addButton("OK", 1, juce::KeyPress(juce::KeyPress::returnKey));
        window->addButton("Cancel", 0, juce::KeyPress(juce::KeyPress::escapeKey));
        juce::Component::SafePointer<TopBar> safe(this);
        window->enterModalState(true, juce::ModalCallbackFunction::create([safe, window](int result) {
            if (safe != nullptr && result == 1) safe->typeTempo(window->getTextEditorContents("bpm"));
        }), true);
    }

    void showRecordOptions() {
        namespace rm = recordmenu;
        const auto& current = recordSettings;
        juce::PopupMenu menu;
        // INTEL-01: Play in key snaps live notes to the project's musical context.
        {
            juce::PopupMenu key;
            key.addItem(playInKeyBase + 0, "Off (play notes as they are)", true, playInKey == 0);
            key.addItem(playInKeyBase + 1, "Project scale", true, playInKey == 1);
            key.addItem(playInKeyBase + 2, "Song chords (the project scale outside the Song)", true, playInKey == 2);
            menu.addSubMenu(playInKey == 0 ? juce::String("Play in key") : playInKey == 1 ? juce::String("Play in key: project scale")
                                           : juce::String("Play in key: Song chords"), key, true, nullptr, playInKey != 0);
            // MIDI-07: held live notes repeat on the beat grid.
            juce::PopupMenu repeat;
            for (int r = 0; r < NoteRepeat::rateCount; ++r)
                repeat.addItem(noteRepeatBase + r, r == 0 ? juce::String("Off") : juce::String(NoteRepeat::rateNames[static_cast<std::size_t>(r)]) + " notes", true, noteRepeat == r);
            menu.addSubMenu(noteRepeat == 0 ? juce::String("Note repeat") : "Note repeat: " + juce::String(NoteRepeat::rateNames[static_cast<std::size_t>(noteRepeat)]),
                            repeat, true, nullptr, noteRepeat != 0);
            // INTEL-01: held live keys play one at a time on the beat grid.
            juce::PopupMenu arp;
            for (int r = 0; r < NoteRepeat::rateCount; ++r)
                arp.addItem(arpRateBase + r, r == 0 ? juce::String("Off (play chords as chords)") : juce::String(NoteRepeat::rateNames[static_cast<std::size_t>(r)]) + " notes", true, arpRate == r);
            arp.addSeparator();
            for (int o = 0; o < Arpeggiator::orderCount; ++o)
                arp.addItem(arpOrderBase + o, Arpeggiator::orderNames[static_cast<std::size_t>(o)], true, arpOrder == o);
            arp.addSeparator();
            for (int k = 1; k <= Arpeggiator::maxOctaves; ++k)
                arp.addItem(arpOctaveBase + k, k == 1 ? juce::String("1 octave") : juce::String(k) + " octaves", true, arpOctaves == k);
            menu.addSubMenu(arpRate == 0 ? juce::String("Arpeggiator") : "Arpeggiator: " + juce::String(NoteRepeat::rateNames[static_cast<std::size_t>(arpRate)])
                                + " " + juce::String(Arpeggiator::orderNames[static_cast<std::size_t>(arpOrder)]).toLowerCase(),
                            arp, true, nullptr, arpRate != 0);
            // MIDI-08: per-note expression from an MPE controller.
            menu.addItem(mpeId, "MPE controller (per-note bend, pressure and slide)", true, mpe);
            // MIDI-09: the project's tuning for the built-in synths.
            juce::PopupMenu tunings;
            tunings.addItem(tuningBase, "Standard (12-tone equal, A = 440 Hz)", true, tuning.standard());
            const auto& builtIns = alien::tuning::builtIns();
            // A mapping goes with any scale, so the scale is matched without it.
            const auto sameScale = [this](const ProjectTuning& t) { return t.name == tuning.name && t.cents == tuning.cents; };
            for (std::size_t i = 0; i < builtIns.size(); ++i)
                tunings.addItem(tuningBase + 1 + static_cast<int>(i), juce::String(builtIns[i].name), true, sameScale(builtIns[i]));
            const bool fromFile = !tuning.standard() && std::none_of(builtIns.begin(), builtIns.end(), sameScale);
            tunings.addSeparator();
            if (fromFile) tunings.addItem(tuningBase + 98, juce::String::fromUTF8(tuning.name.c_str(), static_cast<int>(tuning.name.size())), false, true);
            tunings.addItem(tuningLoadFile, "Load a Scala tuning file (.scl)...");
            tunings.addSeparator();   // MIDI-09 part 3
            if (!tuning.mapping.isDefault()) {
                tunings.addItem(tuningBase + 97, "Keyboard mapping: " + juce::String::fromUTF8(tuning.mapping.name.c_str(), static_cast<int>(tuning.mapping.name.size())), false, true);
                tunings.addItem(tuningClearMapping, "Clear keyboard mapping (middle C, linear)");
            }
            tunings.addItem(tuningLoadMapping, "Load a Scala keyboard mapping (.kbm)...");
            menu.addSubMenu(tuning.standard() ? juce::String("Tuning") : "Tuning: " + juce::String::fromUTF8(tuning.name.c_str(), static_cast<int>(tuning.name.size())),
                            tunings, true, nullptr, !tuning.standard());
            menu.addSeparator();
        }
        // Loop recording (T2-05): a Session MIDI take that ends by itself after a length and plays on.
        {
            juce::PopupMenu loop;
            loop.addItem(loopRecordBase, "Off (record until stopped)", true, loopRecordBars == 0);
            for (const int bars : loopRecordChoices)
                loop.addItem(loopRecordBase + bars, juce::String(bars) + (bars == 1 ? " bar" : " bars"), true, loopRecordBars == bars);
            menu.addSubMenu(loopRecordBars > 0 ? "Loop record: " + juce::String(loopRecordBars) + (loopRecordBars == 1 ? " bar" : " bars")
                                               : juce::String("Loop record length"), loop);
            menu.addSeparator();
        }
        menu.addSectionHeader("Count-in");
        for (int bars = 0; bars <= RecordSettings::maxCountInBars; ++bars)
            menu.addItem(rm::countInBase + bars, bars == 0 ? juce::String("Off") : juce::String(bars) + (bars == 1 ? " bar" : " bars"),
                         true, current.countInBars == bars);
        menu.addSectionHeader("Metronome volume");
        const int volume = rm::closestVolumeIndex(current.metronomeVolume);
        for (int i = 0; i < static_cast<int>(rm::volumeLevels.size()); ++i)
            menu.addItem(rm::volumeBase + i, rm::volumeNames[static_cast<std::size_t>(i)], true, i == volume);
        menu.addSectionHeader("Recording over a clip that has notes");
        menu.addItem(rm::overdubId, "Overdub: add to the notes already there", true, !current.replace);
        menu.addItem(rm::replaceId, "Replace: start the clip over", true, current.replace);

        juce::PopupMenu latency;
        bool listed = false;
        for (int i = 0; i < static_cast<int>(rm::latencyChoices.size()); ++i) {
            const int ms = rm::latencyChoices[static_cast<std::size_t>(i)];
            const bool on = ms == current.latencyOffsetMs;
            listed = listed || on;
            latency.addItem(rm::latencyBase + i,
                            ms == 0 ? juce::String("0 ms (device latency only)")
                                    : (ms > 0 ? "+" : "") + juce::String(ms) + " ms" + (ms > 0 ? " (earlier)" : " (later)"),
                            true, on);
        }
        if (!listed) latency.addItem(9000, "Current: " + juce::String(current.latencyOffsetMs) + " ms", false, true);
        latency.addSeparator();
        latency.addItem(rm::nudgeEarlierId, "Nudge earlier by " + juce::String(rm::nudgeMs) + " ms");
        latency.addItem(rm::nudgeLaterId, "Nudge later by " + juce::String(rm::nudgeMs) + " ms");
        menu.addSeparator();
        menu.addSubMenu("Latency compensation (" + (current.latencyOffsetMs > 0 ? juce::String("+") : juce::String())
                        + juce::String(current.latencyOffsetMs) + " ms)", latency);

        // Song-view audio takes: their own offset, because an audio input has its own delay.
        juce::PopupMenu audioLatency;
        bool audioListed = false;
        for (int i = 0; i < static_cast<int>(rm::latencyChoices.size()); ++i) {
            const int ms = rm::latencyChoices[static_cast<std::size_t>(i)];
            const bool on = ms == current.audioLatencyOffsetMs;
            audioListed = audioListed || on;
            audioLatency.addItem(rm::audioLatencyBase + i,
                                 ms == 0 ? juce::String("0 ms (device input and output latency only)")
                                         : (ms > 0 ? "+" : "") + juce::String(ms) + " ms" + (ms > 0 ? " (earlier)" : " (later)"),
                                 true, on);
        }
        if (!audioListed) audioLatency.addItem(9001, "Current: " + juce::String(current.audioLatencyOffsetMs) + " ms", false, true);
        audioLatency.addSeparator();
        audioLatency.addItem(rm::audioNudgeEarlierId, "Nudge earlier by " + juce::String(rm::nudgeMs) + " ms");
        audioLatency.addItem(rm::audioNudgeLaterId, "Nudge later by " + juce::String(rm::nudgeMs) + " ms");
        menu.addSectionHeader("Song view audio takes");
        menu.addItem(rm::punchId, "Punch in/out at the loop range", true, current.punch);
        menu.addSubMenu("Audio input latency (" + (current.audioLatencyOffsetMs > 0 ? juce::String("+") : juce::String())
                        + juce::String(current.audioLatencyOffsetMs) + " ms)", audioLatency);

        juce::Component::SafePointer<TopBar> safe(this);
        menu.showMenuAsync(juce::PopupMenu::Options().withTargetComponent(&recordOptions), [safe](int id) {
            if (safe == nullptr || id <= 0) return;
            if (id >= arpRateBase && id <= arpOctaveBase + Arpeggiator::maxOctaves) {
                if (id < arpRateBase + NoteRepeat::rateCount) safe->arpRate = id - arpRateBase;
                else if (id >= arpOrderBase && id < arpOrderBase + Arpeggiator::orderCount) safe->arpOrder = id - arpOrderBase;
                else if (id > arpOctaveBase) safe->arpOctaves = id - arpOctaveBase;
                else return;
                if (safe->onArpeggiator) safe->onArpeggiator(safe->arpRate, safe->arpOrder, safe->arpOctaves);
                return;
            }
            if (id == mpeId) {
                safe->mpe = !safe->mpe;
                if (safe->onMpe) safe->onMpe(safe->mpe);
                return;
            }
            if (id >= noteRepeatBase && id < noteRepeatBase + NoteRepeat::rateCount) {
                safe->noteRepeat = id - noteRepeatBase;
                if (safe->onNoteRepeat) safe->onNoteRepeat(safe->noteRepeat);
                return;
            }
            if (id == tuningLoadFile || id == tuningLoadMapping || id == tuningClearMapping || (id >= tuningBase && id <= tuningBase + static_cast<int>(alien::tuning::builtIns().size()))) {
                if (safe->onTuning) safe->onTuning(id == tuningLoadFile || id == tuningLoadMapping || id == tuningClearMapping ? id : id - tuningBase);
                return;
            }
            if (id >= playInKeyBase && id <= playInKeyBase + 2) {
                safe->playInKey = id - playInKeyBase;
                if (safe->onPlayInKey) safe->onPlayInKey(safe->playInKey);
                return;
            }
            if (id >= loopRecordBase && id <= loopRecordBase + 16) {
                safe->loopRecordBars = id - loopRecordBase;
                if (safe->onLoopRecordBars) safe->onLoopRecordBars(safe->loopRecordBars);
                return;
            }
            const auto updated = recordmenu::apply(safe->recordSettings, id);
            if (updated == safe->recordSettings) return;
            safe->recordSettings = updated;
            if (safe->onRecordSettingsChanged) safe->onRecordSettingsChanged(updated);
        });
    }

    juce::ComboBox extraViews;
    branding::LogoMark brandMark;
    juce::Label title, brandSubtitle;
    // The tab each view button shows. The Channel Rack was added after the other
    // tabs, so it keeps the last index and the numbers of the rest do not change.
    // The Song is the arrangement tab (index 5); it sits after Session and before Mixer in the view switch.
    static constexpr int viewCount = 5;
    static constexpr std::array<views::Id, viewCount> switchViews{views::pianoRoll, views::session, views::song, views::mixer, views::rack};
    static constexpr std::array<views::Id, 3> moreViews{views::drums, views::audioLab, views::plugins};
    std::array<ui::GlyphButton, viewCount> viewButtons;
    ui::GlyphButton songMode, simpleButton;
    juce::ComboBox syncSource;
    ui::GlyphButton tapTempoButton, nudgeDownButton, nudgeUpButton;
    alien::tap_tempo::Tracker tapTracker;
    ui::GlyphButton play, record, metronome, recordOptions, newButton, openButton, saveButton, portableButton, undoButton, redoButton;
    RecordSettings recordSettings;
    int playInKey{}, noteRepeat{};
    bool mpe{};   // MIDI-08
    int arpRate{}, arpOrder{}, arpOctaves{1};   // INTEL-01
    ProjectTuning tuning;   // MIDI-09: the project's, as last shown
    int loopRecordBars{};
    int recordPhase{RecordControls::idle};
    TempoSlider tempo{juce::Slider::LinearBarVertical, juce::Slider::NoTextBox};
    ui::TransportDisplay transportDisplay{tempo};
    juce::Rectangle<int> viewSwitchBounds;
};

} // namespace alien
