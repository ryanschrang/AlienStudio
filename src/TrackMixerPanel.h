#pragma once
#include <set>
#include "presets/PresetNames.h"
#include <juce_gui_basics/juce_gui_basics.h>
#include "TrackLoad.h"
#include "TrackMixer.h"
#include "ProjectController.h"
#include "CommandEngine.h"
#include "StudioWidgets.h"
#include "OutputRoutingView.h"
#include "TrackSidechainView.h"
#include "SynthEngine.h"
#include "CueOutput.h"
#include "Talkback.h"
#include "MidiControllerMappings.h"
#include "UiLocale.h"
#include <array>
#include <cmath>
#include <functional>
#include <memory>
#include <map>
#include <vector>

namespace alien {

// Fader text helpers shared by the track strips and the master strip. Faders store a
// percentage of unity (100 = 0 dB); the display and text entry use dB.
namespace mixer_text {
// T1-11: a catalogue wording with %1 and %2 filled in.
inline juce::String say(locale::Id id, const juce::String& a = {}, const juce::String& b = {}, const juce::String& c = {}) {
    return locale::tr(id).replace("%1", a).replace("%2", b).replace("%3", c);
}
inline juce::String gainToText(double percent) {
    if (percent <= 0.0) return "-inf dB";
    const double db = 20.0 * std::log10(percent / 100.0);
    return (db > 0.05 ? "+" : "") + juce::String(db, 1) + " dB";
}
inline double textToGain(const juce::String& text, double maxPercent) {
    const auto t = text.trim().toLowerCase();
    if (t.startsWith("-inf")) return 0.0;
    if (t.endsWith("%")) return juce::jlimit(0.0, maxPercent, t.dropLastCharacters(1).getDoubleValue());
    const double db = t.upToFirstOccurrenceOf("db", false, true).trim().getDoubleValue();
    return juce::jlimit(0.0, maxPercent, 100.0 * std::pow(10.0, db / 20.0));
}
inline juce::String returnLetter(int r) { return juce::String::charToString(static_cast<juce::juce_wchar>('A' + r)); }
} // namespace mixer_text

// One console channel strip: instrument, pan knob, mute/solo, fader with dB
// scale, peak meter and coloured name plate. Track mix commands own their
// history.
// The VCA fader menu on a track or bus strip: item 1 is none, then VCA 1 to maxVcas (ROADMAP 7.2).
inline void fillVcaBox(juce::ComboBox& box, int current) {
    box.clear(juce::dontSendNotification);
    box.addItem(locale::tr(locale::Id::mixNoVca), 1);
    for (int v = 0; v < maxVcas; ++v) box.addItem("VCA " + juce::String(v + 1), v + 2);
    box.setSelectedId(current >= 0 && current < maxVcas ? current + 2 : 1, juce::dontSendNotification);
    box.setTooltip(locale::tr(locale::Id::mixVcaTip));
}

class MixerChannelStrip final : public juce::Component {
public:
    MixerChannelStrip(ProjectController& projectController, int trackIndex, TrackControls& trackControls)
        : controller(projectController), track(trackIndex), owner(controller.document().tracks[static_cast<std::size_t>(track)].id),
          controls(trackControls) {
        for (auto* c : std::array<juce::Component*, 17>{&title, &loadLabel, &preset, &gainLabel, &gain, &panMode, &pan,
                                                        &splitLeft, &splitRight, &widthLabel, &width,
                                                        &delay, &delayUnit, &polarity, &mute, &solo, &meter})
            addAndMakeVisible(c);
        title.setFont(ui::font(13.0f, true));
        title.setJustificationType(juce::Justification::centred);
        title.setColour(juce::Label::textColourId, ui::colours::accentInk);
        title.setInterceptsMouseClicks(false, false);
        for (std::size_t p = 0; p < presetNames.size(); ++p) preset.addItem(preset_names::synthName(static_cast<int>(p)), static_cast<int>(p) + 1);
        preset.addItem("Drum kit", 100);
        preset.onChange = [this] {
            // A refused change (a busy project) puts the box back on the track's sound.
            const bool drumKit = preset.getSelectedId() == 100;
            executeMix(command::SetTrackSound{track, drumKit ? 0 : preset.getSelectedId() - 1, drumKit});
        };

        gain.setSliderStyle(juce::Slider::LinearVertical);
        gain.setRange(0, 200, 1);
        gain.setSkewFactorFromMidPoint(50.0);
        loadLabel.setFont(ui::font(10.0f));
        loadLabel.setJustificationType(juce::Justification::centred);
        loadLabel.setColour(juce::Label::textColourId, ui::colours::textDim);
        loadLabel.setInterceptsMouseClicks(true, false);
        loadLabel.addMouseListener(this, false);
        for (auto* c : {static_cast<juce::Component*>(&gain), static_cast<juce::Component*>(&pan), static_cast<juce::Component*>(&mute), static_cast<juce::Component*>(&solo)})
            c->addMouseListener(this, false);   // REQ-23
        updateLoad();
        gain.setDoubleClickReturnValue(true, 100.0);
        gain.textFromValueFunction = [](double v) { return mixer_text::gainToText(v); };
        gain.valueFromTextFunction = [](const juce::String& t) { return mixer_text::textToGain(t, 200.0); };
        gain.onDragStart = [this] { beginMixGesture(false); };
        gain.onValueChange = [this] { mixValue(false); };
        gain.onDragEnd = [this] { gainGesture.clear(); };
        gain.setTextBoxStyle(juce::Slider::TextBoxBelow, false, 64, 20);

        panMode.setClickingTogglesState(true);
        panMode.onClick = [this] { splitPanValue({}); };
        pan.setSliderStyle(juce::Slider::RotaryHorizontalVerticalDrag);
        pan.setRange(-100, 100, 1);
        pan.setDoubleClickReturnValue(true, 0.0);
        pan.textFromValueFunction = [](double v) {
            const int p = juce::roundToInt(v);
            return p == 0 ? juce::String("C") : (p < 0 ? "L" : "R") + juce::String(std::abs(p));
        };
        pan.valueFromTextFunction = [](const juce::String& t) {
            const auto s = t.trim().toUpperCase();
            if (s.startsWith("L")) return -std::abs(s.substring(1).getDoubleValue());
            if (s.startsWith("R")) return std::abs(s.substring(1).getDoubleValue());
            return s == "C" ? 0.0 : s.getDoubleValue();
        };
        pan.onDragStart = [this] { beginMixGesture(true); };
        pan.onValueChange = [this] { mixValue(true); };
        pan.onDragEnd = [this] { panGesture.clear(); };
        pan.setTextBoxStyle(juce::Slider::TextBoxBelow, false, 48, 18);

        for (auto* knob : {&splitLeft, &splitRight}) {
            knob->setSliderStyle(juce::Slider::RotaryHorizontalVerticalDrag);
            knob->setRange(-100, 100, 1);
            knob->setTextBoxStyle(juce::Slider::TextBoxBelow, false, 28, 18);
            knob->textFromValueFunction = pan.textFromValueFunction;
            knob->valueFromTextFunction = pan.valueFromTextFunction;
            knob->onDragStart = [this] { splitPanGesture = "mixer-split-pan-drag-" + juce::String(++nextMixGesture); };
            knob->onValueChange = [this] { splitPanValue(splitPanGesture); };
            knob->onDragEnd = [this] { splitPanGesture.clear(); };
            knob->setVisible(false);
        }
        splitLeft.setDoubleClickReturnValue(true, -100);
        splitRight.setDoubleClickReturnValue(true, 100);

        width.setSliderStyle(juce::Slider::RotaryHorizontalVerticalDrag);
        width.setRange(0, 200, 1);
        width.setTextValueSuffix("%");
        width.setTextBoxStyle(juce::Slider::TextBoxBelow, false, 40, 18);
        width.setDoubleClickReturnValue(true, 100);
        width.onDragStart = [this] { widthGesture = "mixer-width-drag-" + juce::String(++nextMixGesture); };
        width.onValueChange = [this] { stereoValue(widthGesture); };
        width.onDragEnd = [this] { widthGesture.clear(); };
        polarity.setButtonText(juce::String::fromUTF8("\xc3\x98"));
        polarity.setClickingTogglesState(true);
        polarity.onClick = [this] { stereoValue({}); };

        delay.setSliderStyle(juce::Slider::LinearBar);
        delay.setRange(-maxTrackDelayMs, maxTrackDelayMs, 0.01);
        delay.setDoubleClickReturnValue(true, 0.0);
        delay.textFromValueFunction = [this](double v) {
            if (delayInSamples) return juce::String(juce::roundToInt(v * 0.001 * rate())) + " smp";
            return juce::String(v, 2) + " ms";
        };
        delay.valueFromTextFunction = [this](const juce::String& t) {
            const auto number = t.retainCharacters("-+.0123456789").getDoubleValue();
            const bool samples = t.containsIgnoreCase("smp") || t.containsIgnoreCase("sample") || (delayInSamples && !t.containsIgnoreCase("ms"));
            return samples ? number * 1000.0 / rate() : number;
        };
        delay.onDragStart = [this] { delayGesture = "mixer-delay-drag-" + juce::String(++nextMixGesture); };
        delay.onValueChange = [this] { delayValue(delayGesture); };
        delay.onDragEnd = [this] { delayGesture.clear(); };
        delayUnit.setButtonText("ms");
        delayUnit.setClickingTogglesState(true);
        delayUnit.onClick = [this] {
            delayInSamples = delayUnit.getToggleState();
            delayUnit.setButtonText(delayInSamples ? "smp" : "ms");
            delay.updateText();
        };

        for (auto* label : {&gainLabel, &widthLabel}) {
            label->setFont(ui::font(10.0f, true));
            label->setColour(juce::Label::textColourId, ui::colours::textFaint);
            label->setJustificationType(juce::Justification::centred);
        }
        mute.setButtonText("M"); solo.setButtonText("S");
        mute.setColour(juce::TextButton::buttonOnColourId, ui::colours::mute);
        solo.setColour(juce::TextButton::buttonOnColourId, ui::colours::solo);
        mute.setColour(juce::TextButton::textColourOnId, ui::colours::accentInk);
        solo.setColour(juce::TextButton::textColourOnId, juce::Colour(0xff06162a));
        mute.setClickingTogglesState(true); solo.setClickingTogglesState(true);
        mute.onClick = [this] { executeMix(command::SetTrackMute{track, mute.getToggleState()}); };
        solo.onClick = [this] { executeMix(command::SetTrackSolo{track, solo.getToggleState()}); };

        // One knob per return track (off to 0 dB) and, under it, its pre/post switch.
        sendsLabel.setFont(ui::font(10.0f, true));
        sendsLabel.setColour(juce::Label::textColourId, ui::colours::textFaint);
        sendsLabel.setJustificationType(juce::Justification::centred);
        addAndMakeVisible(sendsLabel);
        for (std::size_t r = 0; r < sends.size(); ++r) {
            auto& knob = sends[r];
            addAndMakeVisible(knob);
            knob.setSliderStyle(juce::Slider::RotaryHorizontalVerticalDrag);
            knob.setTextBoxStyle(juce::Slider::NoTextBox, false, 0, 0);
            knob.setRange(0, 100, 0); // Retain exact graph-entered send percentages when refreshing.
            knob.setSkewFactorFromMidPoint(25.0);
            knob.setDoubleClickReturnValue(true, 0.0);
            knob.textFromValueFunction = [](double v) { return mixer_text::gainToText(v); };
            knob.onDragStart = [this] { sendGesture = "mixer-send-drag-" + juce::String(++nextMixGesture); };
            knob.onValueChange = [this, r] { executeMix(command::SetTrackSend{track, static_cast<int>(r), sends[r].getValue() / 100.0}, sendGesture); };
            knob.onDragEnd = [this] { sendGesture.clear(); };
            auto& mode = sendModes[r];
            addAndMakeVisible(mode);
            mode.setButtonText(mixer_text::returnLetter(static_cast<int>(r)));
            mode.setClickingTogglesState(true);
            mode.setColour(juce::TextButton::buttonOnColourId, ui::colours::accent);
            mode.setColour(juce::TextButton::textColourOnId, ui::colours::accentInk);
            mode.onClick = [this, r] { executeMix(command::SetTrackSendMode{track, static_cast<int>(r), sendModes[r].getToggleState()}); };
            updateSendTooltip(static_cast<int>(r));
            knob.setVisible(returnNames[r].isNotEmpty());
            mode.setVisible(returnNames[r].isNotEmpty());
        }

        // Post-fader destination: Master, a group bus, or a physical pair.
        outputLabel.setFont(ui::font(10.0f, true));
        outputLabel.setColour(juce::Label::textColourId, ui::colours::textFaint);
        outputLabel.setJustificationType(juce::Justification::centred);
        addAndMakeVisible(outputLabel);
        addAndMakeVisible(output);
        addAndMakeVisible(vcaBox);
        fillVcaBox(vcaBox, -1);
        vcaBox.onChange = [this] { if (onVcaChosen && vcaBox.getSelectedId() > 0) onVcaChosen(vcaBox.getSelectedId() - 2); };
        output.onChange = [this] {
            if (onOutputChosen && output.getSelectedId() > 0) onOutputChosen(trackOutputFromMenuId(output.getSelectedId()));
        };
        applyLanguage();
    }

    // T1-11: every fixed wording of the strip, again after a language change. What refreshSettings() and
    // setOutputs() write follows on the next refresh.
    void applyLanguage() {
        using Id = locale::Id;
        const auto tr = [](Id id) { return locale::tr(id); };
        preset.setTooltip(tr(Id::mixPresetTip));
        for (int p = 0; p < presetCount; ++p) preset.changeItemText(p + 1, preset_names::synthName(p));
        preset.changeItemText(100, tr(Id::mixDrumKit));
        preset.setSelectedId(preset.getSelectedId(), juce::dontSendNotification);
        gainLabel.setText(tr(Id::mixVolume), juce::dontSendNotification);
        gain.setTooltip(tr(Id::mixTrackVolumeTip));
        loadLabel.setTooltip(tr(Id::mixLoadTip));
        panMode.setButtonText(tr(panMode.getToggleState() ? Id::mixSplitLR : Id::mixBalance));
        panMode.setTooltip(tr(Id::mixPanModeTip));
        pan.setTooltip(tr(Id::mixBalanceTip));
        splitLeft.setTooltip(tr(Id::mixSplitLeftTip));
        splitRight.setTooltip(tr(Id::mixSplitRightTip));
        widthLabel.setText(tr(Id::mixWidth), juce::dontSendNotification);
        width.setTooltip(tr(Id::mixWidthTip));
        polarity.setTooltip(tr(Id::mixPolarityTip));
        delay.setTooltip(tr(Id::mixDelayTip));
        delayUnit.setTooltip(tr(Id::mixDelayUnitTip));
        mute.setTooltip(tr(Id::mixMute));
        solo.setTooltip(tr(Id::mixSolo));
        sendsLabel.setText(tr(Id::mixSends), juce::dontSendNotification);
        outputLabel.setText(tr(Id::mixOutput), juce::dontSendNotification);
        output.setTooltip(tr(Id::mixOutputTip));
        cueButton.setTooltip(tr(Id::mixCueTip));
        crossfade.setTooltip(tr(Id::mixCrossfadeTip));
        if (crossfade.getNumItems() > 0) {
            const int chosen = crossfade.getSelectedId();
            crossfade.changeItemText(1, tr(Id::mixCrossfadeOff));
            crossfade.setSelectedId(chosen, juce::dontSendNotification);
        }
        for (std::size_t r = 0; r < sends.size(); ++r) updateSendTooltip(static_cast<int>(r));
    }

    std::function<void()> onMixCommandExecuted;

    // REQ-39: Simple hides delay, phase, VCA and output, each only while it is at its default.
    void setSimple(bool on) {
        if (simple == on) return;
        simple = on;
        resized();
    }

    // Called with the project destination when the user picks an output.
    std::function<void(int)> onOutputChosen;
    std::function<void(int)> onVcaChosen;   // a VCA fader number, or -1 for none (ROADMAP 7.2)
    void setVca(int vca) { fillVcaBox(vcaBox, vca); }
    void configureCue(bool cued, std::function<void(bool)> changed) {
        addAndMakeVisible(cueButton);
        cueButton.setButtonText("Cue");
        cueButton.setClickingTogglesState(true);
        cueButton.setToggleState(cued, juce::dontSendNotification);
        cueButton.setTooltip(locale::tr(locale::Id::mixCueTip));
        cueButton.onClick = [this, changed = std::move(changed)] { changed(cueButton.getToggleState()); };
    }
    juce::ComboBox& vcaChoice() { return vcaBox; }
    // busNames: one per bus slot, empty for a slot not in use.
    void setOutputs(const std::array<juce::String, maxBuses>& busNames, int current,
                    std::uint64_t activeOutputs = 0) {
        output.clear(juce::dontSendNotification);
        output.addItem("Master", 1);
        for (int b = 0; b < maxBuses; ++b)
            if (busNames[static_cast<std::size_t>(b)].isNotEmpty()) output.addItem(busNames[static_cast<std::size_t>(b)], b + 2);
        for (int pair = 2; pair < physicalOutputLimit - 1; pair += 2) {
            const bool available = hardwareCallbackChannel(activeOutputs, pair) >= 0;
            if (!available && current != -pair) continue;
            const int menuId = trackOutputMenuId(-pair);
            output.addItem(available ? hardwareOutputName(pair) : mixer_text::say(locale::Id::mixOutputUnavailable, hardwareOutputName(pair)), menuId);
            output.setItemEnabled(menuId, available);
        }
        const int selected = trackOutputMenuId(current);
        output.setSelectedId(output.indexOfItemId(selected) >= 0 ? selected : 1, juce::dontSendNotification);
    }

    // returnNames: one per return slot, empty for a slot not in use. Only the existing returns get a knob.
    void setReturns(const std::array<juce::String, maxReturns>& names) {
        if (names == returnNames) return;
        returnNames = names;
        for (std::size_t r = 0; r < sends.size(); ++r) {
            sends[r].setVisible(names[r].isNotEmpty());
            sendModes[r].setVisible(names[r].isNotEmpty());
            updateSendTooltip(static_cast<int>(r));
        }
        resized();
    }

    void setTrack(const juce::String& name, juce::Colour newColour) {

        colour = newColour;
        title.setText(name, juce::dontSendNotification);
        preset.setName(name + " instrument");
        output.setName(name + " output");

        gain.setName(name + " volume");
        pan.setName(name + " balance");
        panMode.setName(name + " pan mode");
        splitLeft.setName(name + " left channel pan");
        splitRight.setName(name + " right channel pan");
        width.setName(name + " stereo width");
        delay.setName(name + " delay");
        delayUnit.setName(name + " delay unit");
        polarity.setName(name + " invert polarity");
        cueButton.setName(name + " pre-fader cue");
        mute.setName(name + " mute");
        solo.setName(name + " solo");
        for (std::size_t r = 0; r < sends.size(); ++r) {
            sends[r].setName(name + " send " + mixer_text::returnLetter(static_cast<int>(r)));
            sendModes[r].setName(name + " send " + mixer_text::returnLetter(static_cast<int>(r)) + " pre-fader");
            sends[r].setColour(juce::Slider::rotarySliderFillColourId, colour);
        }
        gain.setColour(juce::Slider::trackColourId, colour);
        for (auto* knob : {&pan, &splitLeft, &splitRight})
            knob->setColour(juce::Slider::rotarySliderFillColourId, colour);
        width.setColour(juce::Slider::rotarySliderFillColourId, colour);
        repaint();
    }

    // The Song view, a controller or OSC can mute or solo a track too.
    void refreshMuteSolo() {
        const auto s = controls.snapshot();
        mute.setToggleState(s.mute, juce::dontSendNotification);
        solo.setToggleState(s.solo, juce::dontSendNotification);
    }

    void refreshSettings() {
        const auto s = controls.snapshot();
        preset.setSelectedId(s.instrument == 1 ? 100 : s.preset + 1, juce::dontSendNotification);
        preset.setEnabled(!s.frozen());
        gain.setValue(s.gain * 100, juce::dontSendNotification);
        pan.setValue(s.pan * 100, juce::dontSendNotification);
        const bool relayout = splitLeft.isVisible() != s.splitPan.enabled;
        panMode.setToggleState(s.splitPan.enabled, juce::dontSendNotification);
        panMode.setButtonText(locale::tr(s.splitPan.enabled ? locale::Id::mixSplitLR : locale::Id::mixBalance));
        pan.setVisible(!s.splitPan.enabled);
        splitLeft.setVisible(s.splitPan.enabled);
        splitRight.setVisible(s.splitPan.enabled);
        splitLeft.setValue(s.splitPan.left * 100, juce::dontSendNotification);
        splitRight.setValue(s.splitPan.right * 100, juce::dontSendNotification);
        if (relayout) resized();
        width.setValue(s.stereoWidth * 100, juce::dontSendNotification);
        delay.setValue(s.delayMs, juce::dontSendNotification);
        polarity.setToggleState(s.invertPolarity, juce::dontSendNotification);
        refreshMuteSolo();
        for (std::size_t r = 0; r < sends.size(); ++r) {
            sends[r].setValue(s.send[r] * 100, juce::dontSendNotification);
            sendModes[r].setToggleState(s.sendPre[r], juce::dontSendNotification);
            updateSendTooltip(static_cast<int>(r));
        }
        gain.updateText();
        pan.updateText();
        if (simple && advancedShown() != laidOut) resized();
    }

    // REQ-17: "CPU 3%  12 ms" above the volume fader; hidden while the track has no plugins.
    std::function<double(int)> latencyMs;
    std::function<double()> sampleRate;   // the device's rate, for showing the delay in samples
    // REQ-22: click the readout to list what each plugin of the track costs, dearest first.
    std::function<std::vector<track_load::PluginCost>(int)> pluginCosts;
    // REQ-23: the pointer entered or left this strip's volume, pan, mute or solo (hover-to-map MIDI).
    std::function<void(controller_map::Kind, bool)> onHover;
    void mouseEnter(const juce::MouseEvent& e) override { hoverChanged(e, true); }
    void mouseExit(const juce::MouseEvent& e) override { hoverChanged(e, false); }
    void hoverChanged(const juce::MouseEvent& e, bool inside) {
        if (!onHover) return;
        using K = controller_map::Kind;
        if (e.eventComponent == &gain) onHover(K::trackVolume, inside);
        else if (e.eventComponent == &pan) onHover(K::trackPan, inside);
        else if (e.eventComponent == &mute) onHover(K::trackMute, inside);
        else if (e.eventComponent == &solo) onHover(K::trackSolo, inside);
    }
    void mouseUp(const juce::MouseEvent& e) override {
        if (e.eventComponent != &loadLabel || e.mouseWasDraggedSinceMouseDown() || !pluginCosts) return;
        juce::PopupMenu menu;
        menu.addSectionHeader(locale::tr(locale::Id::mixCpuByPlugin));
        const auto costs = pluginCosts(track);
        if (costs.empty()) menu.addItem(1, locale::tr(locale::Id::mixNoPlugin), false);
        for (const auto& cost : costs) menu.addItem(1, track_load::costLine(cost), false);
        menu.showMenuAsync(juce::PopupMenu::Options{}.withTargetComponent(&loadLabel));
    }
    void updateLoad() {
        const auto& tracks = controller.document().tracks;
        const bool any = track >= 0 && track < static_cast<int>(tracks.size()) && [&] {
            const auto& rack = tracks[static_cast<std::size_t>(track)].plugins;
            return !rack.effects.empty() || !rack.midiEffect.empty() || rack.instrument.descriptionXml.isNotEmpty();
        }();
        if (loadLabel.isVisible() != any) { loadLabel.setVisible(any); resized(); }   // a compact strip gives the line back to the fader
        if (any) loadLabel.setText(track_load::text(controls.load.load(std::memory_order_relaxed), latencyMs ? latencyMs(track) : 0.0), juce::dontSendNotification);
    }
    void tick() { meter.setPeak(controls.peak.load()); updateLoad(); }

    // UISCALE-09: a strip too short for its full stack of rows drops the three captions (their controls
    // keep their tooltips), tightens the rows and gaps, and gives the height it saves to the fader and meter.
    // If the fader still has less than compactMinFaderHeight, the strip hides its track-delay row and then its
    // VCA box: both are set once and left, and both return when the window is made taller.
    void resized() override {
        const bool compact = getHeight() < ui::breakpoint::mixerStripCompactHeight;
        if (layoutRows(compact, true, true) >= compactMinFaderHeight || !compact) return;
        if (layoutRows(true, false, true) >= compactMinFaderHeight) return;
        layoutRows(true, false, false);
    }
    static constexpr int compactMinFaderHeight = 88;
    // Lays the strip out and returns the height the fader got.
    int layoutRows(bool compact, bool showDelay, bool showVca) {
        laidOut = advancedShown();
        const auto [wantsDelay, wantsPolarity, wantsVca, wantsOutput] = laidOut;
        showDelay = showDelay && wantsDelay;
        showVca = showVca && wantsVca;
        for (auto* caption : {&outputLabel, &sendsLabel, &gainLabel}) caption->setVisible(!compact);
        outputLabel.setVisible(!compact && wantsOutput); output.setVisible(wantsOutput); polarity.setVisible(wantsPolarity);
        vcaBox.setVisible(showVca); delay.setVisible(showDelay); delayUnit.setVisible(showDelay);
        auto r = getLocalBounds().reduced(8, compact ? 4 : 8);
        title.setBounds(r.removeFromBottom(compact ? 22 : 26));
        r.removeFromBottom(compact ? 4 : 8);
        preset.setBounds(r.removeFromTop(compact ? 22 : 26));
        if (crossfade.isVisible()) crossfade.setBounds(r.removeFromTop(22));
        r.removeFromTop(compact ? 2 : 4);
        if (wantsOutput) {
            if (!compact) outputLabel.setBounds(r.removeFromTop(12));
            output.setBounds(r.removeFromTop(compact ? 22 : 24));
        }
        if (showVca) { r.removeFromTop(2); vcaBox.setBounds(r.removeFromTop(22)); }
        r.removeFromTop(compact ? 4 : 6);
        if (!compact) sendsLabel.setBounds(r.removeFromTop(12));

        // Up to four sends to a row, in slot order; more returns add a row.
        int shown = 0;
        for (const auto& n : returnNames) shown += n.isNotEmpty() ? 1 : 0;
        const int perRow = juce::jmin(sendsPerRow, juce::jmax(1, shown));
        const int cell = r.getWidth() / perRow;
        juce::Rectangle<int> knobs, modes;
        int column = perRow;
        for (std::size_t i = 0; i < sends.size(); ++i) {
            if (returnNames[i].isEmpty()) continue;
            if (column == perRow) { knobs = r.removeFromTop(28); modes = r.removeFromTop(16); column = 0; }
            sends[i].setBounds(knobs.removeFromLeft(cell).withSizeKeepingCentre(juce::jmin(cell, 28), 28));
            sendModes[i].setBounds(modes.removeFromLeft(cell).withSizeKeepingCentre(juce::jmin(cell - 2, 24), 16));
            ++column;
        }
        if (shown == 0) r.removeFromTop(compact ? 0 : 44);
        r.removeFromTop(compact ? 4 : 6);
        auto labels = r.removeFromTop(18);
        const bool split = panMode.getToggleState();
        const int panWidth = split ? labels.getWidth() * 3 / 5 : labels.getWidth() / 2;
        panMode.setBounds(labels.removeFromLeft(panWidth).reduced(2, 0));
        widthLabel.setBounds(labels);
        auto knobsRow = r.removeFromTop(compact ? 44 : 58);
        auto panArea = knobsRow.removeFromLeft(panWidth);
        pan.setBounds(panArea);
        splitLeft.setBounds(panArea.removeFromLeft(panArea.getWidth() / 2));
        splitRight.setBounds(panArea);
        width.setBounds(knobsRow);
        if (showDelay) {
            r.removeFromTop(compact ? 2 : 4);
            auto delayRow = r.removeFromTop(20);
            delayUnit.setBounds(delayRow.removeFromRight(34));
            delay.setBounds(delayRow.withTrimmedRight(2));
        }
        r.removeFromTop(compact ? 4 : 6);
        auto buttons = r.removeFromTop(compact ? 22 : 24);
        if (wantsPolarity) { polarity.setBounds(buttons.removeFromLeft(26)); buttons.removeFromLeft(4); }
        if (cueButton.isVisible()) {
            cueButton.setBounds(buttons.removeFromRight(30));
            buttons.removeFromRight(4);
        }
        mute.setBounds(buttons.removeFromLeft((buttons.getWidth() - 4) / 2));
        buttons.removeFromLeft(4);
        solo.setBounds(buttons);
        r.removeFromTop(compact ? 4 : 6);
        // The CPU read-out keeps its line in the full strip so the fader does not move when a plugin is added.
        if (!compact || loadLabel.isVisible()) { loadLabel.setBounds(r.removeFromTop(14)); r.removeFromTop(4); }
        if (!compact) { gainLabel.setBounds(r.removeFromTop(12)); r.removeFromTop(4); }
        const int faderW = 40, meterW = 6;
        auto area = r.withSizeKeepingCentre(faderW + 26 + meterW * 2 + 2, r.getHeight());
        gain.setBounds(area.removeFromLeft(faderW));
        scaleBounds = area.removeFromLeft(26);
        meter.setBounds(area.withTrimmedBottom(22).withSizeKeepingCentre(meterW * 2 + 2, area.getHeight() - 22));
        return r.getHeight();
    }

    void paint(juce::Graphics& g) override {
        ui::drawCard(g, getLocalBounds().toFloat(), ui::colours::raised, 6.0f);
        g.setColour(colour);
        g.fillRoundedRectangle(title.getBounds().toFloat(), 4.0f);
        g.setFont(ui::font(9.5f));
        int lastY = -100;   // UISCALE-09: beside a short fader, a mark that would touch the one above it is left out
        for (const auto db : {6.0, 0.0, -6.0, -12.0, -24.0, -48.0}) {
            const double pct = 100.0 * std::pow(10.0, db / 20.0);
            if (pct > gain.getMaximum()) continue;
            const int y = gain.getY() + juce::roundToInt(gain.getPositionOfValue(pct));
            if (y - lastY < 11) continue;
            lastY = y;
            g.setColour(db == 0.0 ? ui::colours::textDim : ui::colours::textFaint);
            g.drawText(db > 0 ? "+" + juce::String(static_cast<int>(db)) : juce::String(static_cast<int>(db)),
                       scaleBounds.getX(), y - 6, scaleBounds.getWidth(), 12, juce::Justification::centred);
        }
    }

    // Geometry and controls shared with the tests.
    juce::Slider& sendKnob(int r) { return sends[static_cast<std::size_t>(r)]; }
    const juce::Label& loadReadout() const { return loadLabel; }   // REQ-17
    juce::TextButton& sendMode(int r) { return sendModes[static_cast<std::size_t>(r)]; }
    void configureCrossfade(CrossfadeSide side, std::function<void(CrossfadeSide)> changed) {
        addAndMakeVisible(crossfade);
        crossfade.setName("Track crossfader assignment");
        crossfade.setTooltip(locale::tr(locale::Id::mixCrossfadeTip));
        crossfade.clear(juce::dontSendNotification);
        crossfade.addItem(locale::tr(locale::Id::mixCrossfadeOff), 1);
        crossfade.addItem("XF: A", 2);
        crossfade.addItem("XF: B", 3);
        setCrossfade(side);
        crossfade.onChange = [this, changed = std::move(changed)] {
            const int id = crossfade.getSelectedId();
            if (id >= 1 && id <= 3) changed(static_cast<CrossfadeSide>(id - 1));
        };
    }
    void setCrossfade(CrossfadeSide side) {
        if (crossfade.isVisible())
            crossfade.setSelectedId(static_cast<int>(side) + 1, juce::dontSendNotification);
    }
    juce::ComboBox& outputBox() { return output; }


private:
    bool ownsTrack() const {
        const auto& d = controller.document();
        return track >= 0 && track < d.trackCount() && d.tracks[static_cast<std::size_t>(track)].id == owner;
    }
    void stereoValue(const juce::String& gesture) {
        if (!ownsTrack()) { widthGesture.clear(); return; }
        const bool changed = controller.editTrackStereo(track, static_cast<float>(width.getValue() / 100),
                                                        polarity.getToggleState(), gesture);
        refreshSettings();
        if (changed && onMixCommandExecuted) onMixCommandExecuted();
    }
    double rate() const { const auto value = sampleRate ? sampleRate() : 0.0; return value >= 8000.0 ? value : 48000.0; }
    void delayValue(const juce::String& gesture) {
        if (!ownsTrack()) { delayGesture.clear(); return; }
        const bool changed = controller.editTrackDelay(track, static_cast<float>(delay.getValue()), gesture);
        refreshSettings();
        if (changed && onMixCommandExecuted) onMixCommandExecuted();
    }
    void splitPanValue(const juce::String& gesture) {
        if (!ownsTrack()) { splitPanGesture.clear(); return; }
        const SplitPanSettings settings{static_cast<float>(splitLeft.getValue() / 100),
                                        static_cast<float>(splitRight.getValue() / 100), panMode.getToggleState()};
        const bool changed = controller.editTrackSplitPan(track, settings, gesture);
        refreshSettings();
        if (changed && onMixCommandExecuted) onMixCommandExecuted();
    }
    void beginMixGesture(bool isPan) {
        (isPan ? panGesture : gainGesture) = "mixer-drag-" + juce::String(++nextMixGesture);
    }
    void mixValue(bool isPan) {
        const auto& key = isPan ? panGesture : gainGesture;
        const command::Command edit = isPan ? command::Command{command::SetTrackPan{track, pan.getValue() / 100.0}}
                                            : command::Command{command::SetTrackVolume{track, gain.getValue() / 100.0}};
        executeMix(edit, key);
    }
    void executeMix(const command::Command& edit, const juce::String& key = {}) {
        if (!ownsTrack()) { gainGesture.clear(); panGesture.clear(); sendGesture.clear(); return; }
        const auto result = command::CommandEngine(controller).execute(edit, key, key.isNotEmpty());
        refreshSettings();
        if (result.ok && result.changed && onMixCommandExecuted) onMixCommandExecuted();
    }
    ProjectController& controller;
    int track;
    std::uint32_t owner;
    juce::String gainGesture, panGesture, sendGesture, widthGesture, splitPanGesture, delayGesture;
    bool delayInSamples{};
    inline static juce::uint64 nextMixGesture{}; // message thread, unique across rebuilt strips
    void updateSendTooltip(int r) {
        const auto i = static_cast<std::size_t>(r);
        const auto letter = mixer_text::returnLetter(r);
        const auto destination = returnNames[i].isNotEmpty() && returnNames[i] != defaultReturnName(r)
            ? mixer_text::say(locale::Id::mixReturnDestination, returnNames[i], letter) : mixer_text::say(locale::Id::mixReturnLetter, letter);
        const bool pre = sendModes[i].getToggleState();
        sends[i].setTooltip(mixer_text::say(locale::Id::mixSendTip, destination,
            sends[i].getValue() <= 0 ? locale::tr(locale::Id::mixOff) : mixer_text::gainToText(sends[i].getValue()),
            locale::tr(pre ? locale::Id::mixPreFader : locale::Id::mixPostFader)));
        sendModes[i].setTooltip(mixer_text::say(pre ? locale::Id::mixSendPreTip : locale::Id::mixSendPostTip, letter));
    }

    // REQ-39: delay, phase, VCA, output. A delay being dragged stays until it is let go.
    std::array<bool, 4> advancedShown() const {
        if (!simple) return {true, true, true, true};
        return {delay.getValue() != 0.0 || delay.isMouseButtonDown(), polarity.getToggleState(),
                vcaBox.getSelectedId() > 1, output.getSelectedId() > 1};
    }
    bool simple{};
    std::array<bool, 4> laidOut{true, true, true, true};
    TrackControls& controls;
    juce::Label title, gainLabel, widthLabel, sendsLabel, outputLabel, loadLabel;
    juce::ComboBox preset, output, crossfade, vcaBox;

    juce::Slider gain, pan, splitLeft, splitRight, width, delay;
    juce::TextButton delayUnit;
    static constexpr int sendsPerRow = 4;
    std::array<juce::Slider, maxReturns> sends;
    std::array<juce::TextButton, maxReturns> sendModes;
    std::array<juce::String, maxReturns> returnNames = [] {
        std::array<juce::String, maxReturns> names;
        for (int r = 0; r < defaultReturns; ++r) names[static_cast<std::size_t>(r)] = defaultReturnName(r);
        return names;
    }();
    juce::TextButton mute, solo, polarity, panMode, cueButton;
    ui::LevelMeter meter;
    juce::Rectangle<int> scaleBounds;
    juce::Colour colour{ui::colours::accent};
};

// What a return or bus strip does with an edit: runs the named command and shows the result.
// A drag gets a key of its own, so it is one undo step however long it takes, and remembers the
// slot's occupant: a value arriving after the project or the occupant changed is refused. Other
// edits (typed values, the wheel) use the caller's timed key.
class SlotStripEditor {
public:
    SlotStripEditor(ProjectController& projectController, TrackRole trackRole, int slotIndex, std::function<void()> refreshStrip, std::function<void()> commandExecuted)
        : controller(projectController), role(trackRole), slot(slotIndex), refresh(std::move(refreshStrip)), executed(std::move(commandExecuted)) {}

    void beginDrag() {
        const auto& d = controller.document();
        gesture = "mixer-slot-drag-" + juce::String(++nextGesture);
        scope = d.identityScope;
        owner = d.trackId(role, slot);
    }
    void endDrag() { gesture.clear(); }
    void edit(const command::Command& command, const juce::String& timedKey = {}) {
        const bool dragging = gesture.isNotEmpty();
        const auto& d = controller.document();
        if (dragging && (scope != d.identityScope || owner != d.trackId(role, slot))) { refresh(); return; }
        const auto result = command::CommandEngine(controller).execute(command, dragging ? gesture : timedKey, dragging);
        refresh();
        if (result.ok && result.changed && executed) executed();
    }

private:
    ProjectController& controller;
    TrackRole role;
    int slot;
    std::function<void()> refresh, executed;
    juce::String gesture;
    std::uint32_t scope{};
    TrackId owner{};
    inline static juce::uint64 nextGesture{}; // message thread, unique across rebuilt strips
};

// A return track's strip: its level (the same range as a track fader), pan, mute and meter.
// What the tracks send arrives here, through the return's FX (chosen in Plugins as
// "Return A FX" and so on), and goes on to the master. Its name button opens a menu to rename
// or remove it; the slot letter above the pan knob matches the send buttons on the tracks.
class ReturnChannelStrip final : public juce::Component {
public:
    ReturnChannelStrip(ProjectController& projectController, int returnIndex, ReturnControls& returnControls, std::function<void()> commandExecuted)
        : index(returnIndex), controls(returnControls), editor(projectController, TrackRole::returnTrack, returnIndex, [this] { refreshSettings(); }, std::move(commandExecuted)) {
        for (auto* c : std::array<juce::Component*, 8>{&title, &slotLabel, &panLabel, &pan, &mute, &gainLabel, &gain, &meter}) addAndMakeVisible(c);
        const auto letter = mixer_text::returnLetter(index);
        title.setColour(juce::TextButton::buttonColourId, ui::colours::accent.withAlpha(0.75f));
        title.setColour(juce::TextButton::textColourOffId, ui::colours::accentInk);
        title.onClick = [this] { if (onMenu) onMenu(); };
        slotLabel.setFont(ui::font(10.0f, true));
        slotLabel.setColour(juce::Label::textColourId, ui::colours::accent);
        slotLabel.setJustificationType(juce::Justification::centred);
        for (auto* label : {&gainLabel, &panLabel}) {
            label->setFont(ui::font(10.0f, true));
            label->setColour(juce::Label::textColourId, ui::colours::textFaint);
            label->setJustificationType(juce::Justification::centred);
        }
        pan.setName("Return " + letter + " balance");
        pan.setSliderStyle(juce::Slider::RotaryHorizontalVerticalDrag);
        pan.setRange(-100, 100, 1);
        pan.setDoubleClickReturnValue(true, 0.0);
        pan.setTextBoxStyle(juce::Slider::NoTextBox, false, 0, 0);
        pan.setColour(juce::Slider::rotarySliderFillColourId, ui::colours::accent);
        pan.onDragStart = [this] { editor.beginDrag(); };
        pan.onValueChange = [this] { editor.edit(command::SetReturnPan{index, pan.getValue() / 100.0}, "return-pan-" + juce::String(index)); };
        pan.onDragEnd = [this] { editor.endDrag(); };
        mute.setName("Return " + letter + " mute");
        mute.setButtonText("M");
        mute.setClickingTogglesState(true);
        mute.setColour(juce::TextButton::buttonOnColourId, ui::colours::mute);
        mute.setColour(juce::TextButton::textColourOnId, ui::colours::accentInk);
        mute.onClick = [this] { editor.edit(command::SetReturnMute{index, mute.getToggleState()}); };
        gain.setName("Return " + letter + " volume");
        gain.setSliderStyle(juce::Slider::LinearVertical);
        gain.setRange(0, 200, 1);
        gain.setSkewFactorFromMidPoint(50.0);
        gain.setDoubleClickReturnValue(true, 100.0);
        gain.textFromValueFunction = [](double v) { return mixer_text::gainToText(v); };
        gain.valueFromTextFunction = [](const juce::String& t) { return mixer_text::textToGain(t, 200.0); };
        gain.onDragStart = [this] { editor.beginDrag(); };
        gain.onValueChange = [this] { editor.edit(command::SetReturnVolume{index, gain.getValue() / 100.0}, "return-volume-" + juce::String(index)); };
        gain.onDragEnd = [this] { editor.endDrag(); };
        gain.setTextBoxStyle(juce::Slider::TextBoxBelow, false, 60, 20);
        gain.setColour(juce::Slider::trackColourId, ui::colours::accent);
        setReturnName(defaultReturnName(index));
        applyLanguage();
    }

    void applyLanguage() {
        const auto letter = mixer_text::returnLetter(index);
        slotLabel.setText(mixer_text::say(locale::Id::mixSendLabel, letter), juce::dontSendNotification);
        panLabel.setText(locale::tr(locale::Id::mixPan), juce::dontSendNotification);
        gainLabel.setText(locale::tr(locale::Id::mixVolume), juce::dontSendNotification);
        pan.setTooltip(mixer_text::say(locale::Id::mixReturnBalanceTip, letter));
        mute.setTooltip(mixer_text::say(locale::Id::mixReturnMuteTip, letter));
        gain.setTooltip(mixer_text::say(locale::Id::mixReturnVolumeTip, letter));
        title.setTooltip(mixer_text::say(locale::Id::mixReturnNameTip, title.getButtonText(), letter));
    }

    std::function<void()> onMenu;   // the name button: rename or remove

    void setReturnName(const juce::String& name) {
        title.setButtonText(name);
        title.setTooltip(mixer_text::say(locale::Id::mixReturnNameTip, name, mixer_text::returnLetter(index)));
    }
    void refreshSettings() {
        const auto s = controls.snapshot();
        gain.setValue(s.gain * 100, juce::dontSendNotification);
        pan.setValue(s.pan * 100, juce::dontSendNotification);
        mute.setToggleState(s.mute, juce::dontSendNotification);
        gain.updateText();
    }
    void tick() { meter.setPeak(controls.peak.load()); }

    void resized() override {
        auto r = getLocalBounds().reduced(6, 8);
        title.setBounds(r.removeFromBottom(26));
        r.removeFromBottom(8);
        slotLabel.setBounds(r.removeFromTop(12));
        r.removeFromTop(2);
        panLabel.setBounds(r.removeFromTop(12));
        pan.setBounds(r.removeFromTop(44).withSizeKeepingCentre(44, 44));
        r.removeFromTop(6);
        mute.setBounds(r.removeFromTop(24).withSizeKeepingCentre(juce::jmin(r.getWidth(), 48), 24));
        r.removeFromTop(10);
        gainLabel.setBounds(r.removeFromTop(12));
        r.removeFromTop(4);
        const int faderW = 34, meterW = 6;
        auto area = r.withSizeKeepingCentre(faderW + 8 + meterW * 2 + 2, r.getHeight());
        gain.setBounds(area.removeFromLeft(faderW));
        area.removeFromLeft(8);
        meter.setBounds(area.withTrimmedBottom(22).withSizeKeepingCentre(meterW * 2 + 2, area.getHeight() - 22));
    }

    void paint(juce::Graphics& g) override { ui::drawCard(g, getLocalBounds().toFloat(), ui::colours::raised, 6.0f); }

    // For the tests.
    juce::TextButton& nameButton() { return title; }
    juce::Slider& volume() { return gain; }
    juce::Slider& balance() { return pan; }
    juce::TextButton& muteButton() { return mute; }

private:
    int index;
    ReturnControls& controls;
    SlotStripEditor editor;
    juce::TextButton title;
    juce::Label slotLabel, panLabel, gainLabel;
    juce::Slider pan, gain;
    juce::TextButton mute;
    ui::LevelMeter meter;
};

// A group bus's strip: the tracks whose output is this bus arrive here after their faders, go
// through its FX (chosen in Plugins as "<name> FX (bus)"), this strip, and on to the master.
// Its name button opens a menu to rename or delete it.
class BusChannelStrip final : public juce::Component {
public:
    BusChannelStrip(ProjectController& projectController, int busIndex, BusControls& busControls, std::function<void()> commandExecuted)
        : index(busIndex), controls(busControls), editor(projectController, TrackRole::bus, busIndex, [this] { refreshSettings(); }, std::move(commandExecuted)) {
        for (auto* c : std::array<juce::Component*, 10>{&title, &panLabel, &pan, &mute, &solo, &gainLabel, &gain, &meter, &output, &vcaBox}) addAndMakeVisible(c);
        fillVcaBox(vcaBox, -1);
        vcaBox.onChange = [this] { if (onVcaChosen && vcaBox.getSelectedId() > 0) onVcaChosen(vcaBox.getSelectedId() - 2); };
        title.setColour(juce::TextButton::buttonColourId, ui::colours::accent.withAlpha(0.45f));
        title.setColour(juce::TextButton::textColourOffId, ui::colours::accentInk);
        title.onClick = [this] { if (onMenu) onMenu(); };
        output.onChange = [this] { if (onOutputChosen && output.getSelectedId() > 0) onOutputChosen(output.getSelectedId() - 2); };   // item 1 is the master (-1), then bus slot + 2
        for (auto* label : {&gainLabel, &panLabel}) {
            label->setFont(ui::font(10.0f, true));
            label->setColour(juce::Label::textColourId, ui::colours::textFaint);
            label->setJustificationType(juce::Justification::centred);
        }
        pan.setSliderStyle(juce::Slider::RotaryHorizontalVerticalDrag);
        pan.setRange(-100, 100, 1);
        pan.setDoubleClickReturnValue(true, 0.0);
        pan.setTextBoxStyle(juce::Slider::NoTextBox, false, 0, 0);
        pan.setColour(juce::Slider::rotarySliderFillColourId, ui::colours::accent);
        pan.onDragStart = [this] { editor.beginDrag(); };
        pan.onValueChange = [this] { editor.edit(command::SetBusPan{index, pan.getValue() / 100.0}, "bus-pan-" + juce::String(index)); };
        pan.onDragEnd = [this] { editor.endDrag(); };
        mute.setButtonText("M"); solo.setButtonText("S");
        mute.setClickingTogglesState(true); solo.setClickingTogglesState(true);
        mute.setColour(juce::TextButton::buttonOnColourId, ui::colours::mute);
        mute.setColour(juce::TextButton::textColourOnId, ui::colours::accentInk);
        solo.setColour(juce::TextButton::buttonOnColourId, ui::colours::solo);
        solo.setColour(juce::TextButton::textColourOnId, juce::Colour(0xff06162a));
        mute.onClick = [this] { editor.edit(command::SetBusMute{index, mute.getToggleState()}); };
        solo.onClick = [this] { editor.edit(command::SetBusSolo{index, solo.getToggleState()}); };
        gain.setSliderStyle(juce::Slider::LinearVertical);
        gain.setRange(0, 200, 1);
        gain.setSkewFactorFromMidPoint(50.0);
        gain.setDoubleClickReturnValue(true, 100.0);
        gain.textFromValueFunction = [](double v) { return mixer_text::gainToText(v); };
        gain.valueFromTextFunction = [](const juce::String& t) { return mixer_text::textToGain(t, 200.0); };
        gain.onDragStart = [this] { editor.beginDrag(); };
        gain.onValueChange = [this] { editor.edit(command::SetBusVolume{index, gain.getValue() / 100.0}, "bus-volume-" + juce::String(index)); };
        gain.onDragEnd = [this] { editor.endDrag(); };
        gain.setTextBoxStyle(juce::Slider::TextBoxBelow, false, 60, 20);
        gain.setColour(juce::Slider::trackColourId, ui::colours::accent);
        applyLanguage();
    }

    void applyLanguage() {
        panLabel.setText(locale::tr(locale::Id::mixPan), juce::dontSendNotification);
        gainLabel.setText(locale::tr(locale::Id::mixVolume), juce::dontSendNotification);
        output.setTooltip(locale::tr(locale::Id::mixBusOutputTip));
        if (title.getButtonText().isNotEmpty()) setBusName(title.getButtonText());
    }

    std::function<void()> onMenu;   // the name button: rename or delete
    void setSimple(bool on) {   // REQ-39: hides the output and VCA choices while they are at their defaults
        if (simple == on) return;
        simple = on;
        resized();
    }
    std::function<void(int)> onOutputChosen;   // the master (-1) or another bus slot (ROADMAP 7.2)
    std::function<void(int)> onVcaChosen;      // a VCA fader number, or -1 for none
    void setVca(int vca) { fillVcaBox(vcaBox, vca); }
    juce::ComboBox& vcaChoice() { return vcaBox; }

    // Lists the master and every other bus; one that would loop back into this bus is shown but cannot be picked.
    void setRouting(const std::array<juce::String, maxBuses>& names, const bus_routing::Outputs& outputs) {
        output.clear(juce::dontSendNotification);
        output.addItem("Master", 1);
        for (int b = 0; b < maxBuses; ++b) {
            if (b == index || names[static_cast<std::size_t>(b)].isEmpty()) continue;
            output.addItem(names[static_cast<std::size_t>(b)], b + 2);
            output.setItemEnabled(b + 2, !bus_routing::wouldCycle(outputs, index, b));
        }
        const int selected = outputs[static_cast<std::size_t>(index)] + 2;
        output.setSelectedId(output.indexOfItemId(selected) >= 0 ? selected : 1, juce::dontSendNotification);
    }
    juce::ComboBox& outputBox() { return output; }

    void setBusName(const juce::String& name) {
        title.setButtonText(name);
        title.setTooltip(mixer_text::say(locale::Id::mixBusNameTip, name));
        pan.setName(name + " balance"); pan.setTooltip(mixer_text::say(locale::Id::mixNameBalanceTip, name));
        mute.setName(name + " mute"); mute.setTooltip(mixer_text::say(locale::Id::mixNameMuteTip, name));
        solo.setName(name + " solo"); solo.setTooltip(mixer_text::say(locale::Id::mixNameSoloTip, name));
        gain.setName(name + " volume"); gain.setTooltip(mixer_text::say(locale::Id::mixNameVolumeTip, name));
    }
    void refreshSettings() {
        const auto s = controls.snapshot();
        gain.setValue(s.gain * 100, juce::dontSendNotification);
        pan.setValue(s.pan * 100, juce::dontSendNotification);
        mute.setToggleState(s.mute, juce::dontSendNotification);
        solo.setToggleState(s.solo, juce::dontSendNotification);
        gain.updateText();
        if (simple && (output.isVisible() != (output.getSelectedId() > 1) || vcaBox.isVisible() != (vcaBox.getSelectedId() > 1))) resized();
    }
    void tick() { meter.setPeak(controls.peak.load()); }

    void resized() override {
        auto r = getLocalBounds().reduced(6, 8);
        title.setBounds(r.removeFromBottom(26));
        r.removeFromBottom(4);
        output.setVisible(!simple || output.getSelectedId() > 1);
        vcaBox.setVisible(!simple || vcaBox.getSelectedId() > 1);
        if (output.isVisible()) { output.setBounds(r.removeFromBottom(24)); r.removeFromBottom(2); }
        if (vcaBox.isVisible()) vcaBox.setBounds(r.removeFromBottom(22));
        r.removeFromBottom(8);
        panLabel.setBounds(r.removeFromTop(12));
        pan.setBounds(r.removeFromTop(44).withSizeKeepingCentre(44, 44));
        r.removeFromTop(6);
        auto ms = r.removeFromTop(24);
        mute.setBounds(ms.removeFromLeft(ms.getWidth() / 2 - 2));
        ms.removeFromLeft(4);
        solo.setBounds(ms);
        r.removeFromTop(10);
        gainLabel.setBounds(r.removeFromTop(12));
        r.removeFromTop(4);
        const int faderW = 34, meterW = 6;
        auto area = r.withSizeKeepingCentre(faderW + 8 + meterW * 2 + 2, r.getHeight());
        gain.setBounds(area.removeFromLeft(faderW));
        area.removeFromLeft(8);
        meter.setBounds(area.withTrimmedBottom(22).withSizeKeepingCentre(meterW * 2 + 2, area.getHeight() - 22));
    }

    void paint(juce::Graphics& g) override { ui::drawCard(g, getLocalBounds().toFloat(), ui::colours::raised, 6.0f); }

    // For the tests.
    juce::Slider& volume() { return gain; }
    juce::Slider& balance() { return pan; }
    juce::TextButton& muteButton() { return mute; }
    juce::TextButton& soloButton() { return solo; }
    juce::TextButton& nameButton() { return title; }

private:
    int index;
    BusControls& controls;
    SlotStripEditor editor;
    juce::TextButton title, mute, solo;
    juce::Label panLabel, gainLabel;
    juce::ComboBox output;   // where the bus goes: the master or another bus
    juce::ComboBox vcaBox;   // the VCA fader the bus follows
    bool simple{};
    juce::Slider pan, gain;
    ui::LevelMeter meter;
};

// A VCA fader's strip (ROADMAP 7.2): a level (0 to +6 dB) and a mute for every track and bus assigned to it. It makes
// no sound of its own, so it has no meter and no pan. It is shown once something follows it.
class VcaChannelStrip final : public juce::Component {
public:
    VcaChannelStrip(ProjectController& projectController, int vcaIndex, std::function<void()> commandExecuted)
        : controller(projectController), index(vcaIndex),
          editor(projectController, TrackRole::master, 0, [this] { refreshSettings(); }, std::move(commandExecuted)) {
        for (auto* c : std::array<juce::Component*, 4>{&title, &mute, &gain, &gainLabel}) addAndMakeVisible(c);
        title.setText("VCA " + juce::String(index + 1), juce::dontSendNotification);
        title.setFont(ui::font(13.0f, true));
        title.setJustificationType(juce::Justification::centred);
        title.setColour(juce::Label::textColourId, ui::colours::accentInk);
        gainLabel.setText("VCA", juce::dontSendNotification);
        gainLabel.setFont(ui::font(10.0f, true));
        gainLabel.setColour(juce::Label::textColourId, ui::colours::textFaint);
        gainLabel.setJustificationType(juce::Justification::centred);
        mute.setButtonText("M");
        mute.setClickingTogglesState(true);
        mute.setColour(juce::TextButton::buttonOnColourId, ui::colours::mute);
        mute.setColour(juce::TextButton::textColourOnId, ui::colours::accentInk);
        mute.onClick = [this] { send(); };
        gain.setSliderStyle(juce::Slider::LinearVertical);
        gain.setRange(0, 200, 1);
        gain.setSkewFactorFromMidPoint(50.0);
        gain.setDoubleClickReturnValue(true, 100.0);
        gain.textFromValueFunction = [](double v) { return mixer_text::gainToText(v); };
        gain.valueFromTextFunction = [](const juce::String& t) { return mixer_text::textToGain(t, 200.0); };
        gain.setName("VCA " + juce::String(index + 1) + " level");
        gain.onDragStart = [this] { editor.beginDrag(); };
        gain.onValueChange = [this] { if (!refreshing) send(); };
        gain.onDragEnd = [this] { editor.endDrag(); };
        gain.setTextBoxStyle(juce::Slider::TextBoxBelow, false, 60, 20);
        gain.setColour(juce::Slider::trackColourId, ui::colours::accent);
        applyLanguage();
    }
    void applyLanguage() {
        mute.setTooltip(mixer_text::say(locale::Id::mixVcaMuteTip, juce::String(index + 1)));
        gain.setTooltip(mixer_text::say(locale::Id::mixVcaLevelTip, juce::String(index + 1)));
    }
    void refreshSettings() {
        const auto& v = controller.document().vcas[static_cast<std::size_t>(index)];
        refreshing = true;
        gain.setValue(v.gain * 100, juce::dontSendNotification);
        mute.setToggleState(v.mute, juce::dontSendNotification);
        gain.updateText();
        refreshing = false;
    }
    void resized() override {
        auto r = getLocalBounds().reduced(6, 8);
        title.setBounds(r.removeFromBottom(26));
        r.removeFromBottom(4);
        mute.setBounds(r.removeFromTop(24));
        r.removeFromTop(10);
        gainLabel.setBounds(r.removeFromTop(12));
        r.removeFromTop(4);
        gain.setBounds(r.withSizeKeepingCentre(60, r.getHeight()));
    }
    void paint(juce::Graphics& g) override { ui::drawCard(g, getLocalBounds().toFloat(), ui::colours::raised, 6.0f); }
    // For the tests.
    juce::Slider& level() { return gain; }
    juce::TextButton& muteButton() { return mute; }

private:
    void send() { editor.edit(command::SetVca{index, gain.getValue() / 100.0, mute.getToggleState()}, "vca-" + juce::String(index)); }
    ProjectController& controller;
    int index;
    SlotStripEditor editor;
    juce::Label title, gainLabel;
    juce::TextButton mute;
    juce::Slider gain;
    bool refreshing{};
};

// The master channel: one fader for the whole mix (-inf to +12 dB) and an output
// meter. The meter reads before the output soft clipper, so its red clip light
// shows when the mix is hot enough to be bent by it.
// Momentary hold button for talkback (press = engage, release = clear).
class TalkbackHoldButton final : public juce::TextButton {
public:
    std::function<void(bool)> onHold;
    std::function<void()> onMenu;
    void mouseDown(const juce::MouseEvent& e) override {
        if (e.mods.isPopupMenu()) {
            if (onMenu) onMenu();
            return;
        }
        juce::TextButton::mouseDown(e);
        if (onHold) onHold(true);
    }
    void mouseUp(const juce::MouseEvent& e) override {
        if (e.mods.isPopupMenu()) return;
        juce::TextButton::mouseUp(e);
        if (onHold) onHold(false);
    }
};

class MasterChannelStrip final : public juce::Component {
public:
    MasterChannelStrip(ProjectController& projectController, MasterControls& masterControls,
                       std::function<void()> commandCallback, CueOutputControls* cue,
                       TalkbackControls* talkbackControls = nullptr,
                       std::function<int()> inputCount = {},
                       std::function<void()> talkbackPrefsChanged = {})
        : controller(projectController), controls(masterControls), commandExecuted(std::move(commandCallback)),
          cueControls(cue), talkback(talkbackControls), availableInputs(std::move(inputCount)),
          onTalkbackPrefsChanged(std::move(talkbackPrefsChanged)) {
        if (cueControls != nullptr) {
            cueLabel.setFont(ui::font(10.0f, true));
            cueLabel.setJustificationType(juce::Justification::centred);
            addAndMakeVisible(cueLabel);
            addAndMakeVisible(cueSelector);
            cueSelector.setName("Cue output");
            cueSelector.onChange = [this] {
                const int id = cueSelector.getSelectedId();
                if (id == 0) return;
                const int selected = id == 1 ? cueOnMain : id == 2 ? cueMuted : id - 3;
                if (selected < 0 || hardwareCallbackChannel(cueControls->activeChannels.load(), selected) >= 0)
                    cueControls->target.store(selected);
                refreshCueOutput();
            };
            refreshCueOutput();
            dimSelector.setName("Solo dim");
            for (int i = 0; i < 4; ++i) dimSelector.addItem(soloDimLabel(i), i + 1);
            const float dim = cueControls->soloDim.load();
            dimSelector.setSelectedId(dim <= 0.0f ? 1 : dim > 0.2f ? 2 : dim > 0.09f ? 3 : 4, juce::dontSendNotification);
            dimSelector.onChange = [this] {
                constexpr float decibels[]{-100.0f, -12.0f, -18.0f, -24.0f};
                const int id = dimSelector.getSelectedId();
                if (id >= 1 && id <= 4) cueControls->soloDim.store(juce::Decibels::decibelsToGain(decibels[id - 1], -100.0f));
            };
            addAndMakeVisible(dimSelector);
            struct Key { juce::TextButton& button; const char* name; std::atomic<bool>& flag; };
            for (const auto& key : {Key{monoKey, "Monitor mono", cueControls->monitorMono},
                                    Key{dimKey, "Monitor dim", cueControls->monitorDim},
                                    Key{muteKey, "Monitor mute", cueControls->monitorMute}}) {
                key.button.setName(key.name);
                key.button.setColour(juce::TextButton::buttonColourId, ui::colours::control);
                key.button.setColour(juce::TextButton::buttonOnColourId, ui::colours::warning);
                key.button.setColour(juce::TextButton::textColourOnId, ui::colours::accentInk);
                key.button.setClickingTogglesState(true);
                key.button.setToggleState(key.flag.load(), juce::dontSendNotification);
                key.button.onClick = [button = &key.button, flag = &key.flag] { flag->store(button->getToggleState()); };
                addAndMakeVisible(key.button);
            }
            altKey.setButtonText("Alt");
            altKey.setName("Alternate speakers");
            altKey.setColour(juce::TextButton::buttonColourId, ui::colours::control);
            altKey.setColour(juce::TextButton::buttonOnColourId, ui::colours::warning);
            altKey.setColour(juce::TextButton::textColourOnId, ui::colours::accentInk);
            altKey.setClickingTogglesState(true);
            altKey.onClick = [this] { cueControls->altSpeakers.store(altKey.getToggleState()); refreshAltSpeakers(); };
            altSelector.setName("Alternate speaker outputs");
            altSelector.onChange = [this] {
                const int id = altSelector.getSelectedId();
                if (id == 0) return;
                cueControls->altPair.store(id - 1);
                refreshAltSpeakers();
                if (onAltSpeakersChosen) onAltSpeakersChosen(id - 1);
            };
            addChildComponent(altKey);
            addChildComponent(altSelector);
            refreshAltSpeakers();
        }
        if (talkback != nullptr) {
            talkbackButton.setButtonText("TB");
            talkbackButton.setName("Talkback");
            talkbackButton.setColour(juce::TextButton::buttonColourId, ui::colours::control);
            talkbackButton.setColour(juce::TextButton::buttonOnColourId, ui::colours::warning);
            talkbackButton.setColour(juce::TextButton::textColourOnId, ui::colours::accentInk);
            talkbackButton.setClickingTogglesState(false);
            talkbackButton.onHold = [this](bool on) {
                const int inputs = availableInputs ? availableInputs() : 0;
                const bool refused = !talkback->setEngaged(on, inputs) && on;
                talkbackButton.setTooltip(locale::tr(refused ? locale::Id::mixTalkbackNoInput : locale::Id::mixTalkbackTip));
                talkbackButton.setToggleState(talkback->engaged.load(), juce::dontSendNotification);
            };
            talkbackButton.onMenu = [this] { showTalkbackMenu(); };
            addAndMakeVisible(talkbackButton);
            talkbackDim.setName("Talkback dim");
            constexpr float dimChoices[]{-12.0f, -18.0f, -20.0f, -24.0f, -30.0f};
            for (int i = 0; i < 5; ++i)
                talkbackDim.addItem(mixer_text::say(locale::Id::mixTalkbackDimItem, juce::String(static_cast<int>(dimChoices[i]))), i + 1);
            refreshTalkbackDim();
            talkbackDim.onChange = [this] {
                constexpr float dimChoices[]{-12.0f, -18.0f, -20.0f, -24.0f, -30.0f};
                const int id = talkbackDim.getSelectedId();
                if (id < 1 || id > 5 || talkback == nullptr) return;
                talkback->setDimDb(dimChoices[id - 1]);
                if (onTalkbackPrefsChanged) onTalkbackPrefsChanged();
            };
            addAndMakeVisible(talkbackDim);
        }
        for (auto* c : std::array<juce::Component*, 4>{&title, &gainLabel, &gain, &meter}) addAndMakeVisible(c);
        title.setFont(ui::font(13.0f, true));
        title.setJustificationType(juce::Justification::centred);
        title.setColour(juce::Label::textColourId, ui::colours::accentInk);
        title.setInterceptsMouseClicks(false, false);
        gainLabel.setFont(ui::font(10.0f, true));
        gainLabel.setColour(juce::Label::textColourId, ui::colours::textFaint);
        gainLabel.setJustificationType(juce::Justification::centred);
        gain.setName("Master volume");
        gain.setSliderStyle(juce::Slider::LinearVertical);
        gain.setRange(0, maxMasterGain * 100.0, 1);
        gain.setSkewFactorFromMidPoint(50.0);
        gain.setDoubleClickReturnValue(true, 100.0);
        gain.textFromValueFunction = [](double v) { return mixer_text::gainToText(v); };
        gain.valueFromTextFunction = [](const juce::String& t) { return mixer_text::textToGain(t, maxMasterGain * 100.0); };
        gain.onDragStart = [this] {
            dragging=true; gestureScope=controller.document().identityScope;
            gesture="master-drag-"+juce::String(++nextGesture);
        };
        gain.onValueChange = [this] {
            if(dragging && gestureScope!=controller.document().identityScope){refreshSettings();return;}
            const auto result=command::CommandEngine(controller).execute(command::SetMasterVolume{gain.getValue()/100.0},dragging?gesture:juce::String("master-volume"),dragging);
            refreshSettings();
            if(result.ok && result.changed && commandExecuted)commandExecuted();
        };
        gain.onDragEnd = [this] { dragging=false;gesture.clear(); };
        gain.setTextBoxStyle(juce::Slider::TextBoxBelow, false, 64, 20);
        gain.setColour(juce::Slider::trackColourId, ui::colours::accent);
        applyLanguage();
    }

    void applyLanguage() {
        using Id = locale::Id;
        const auto tr = [](Id id) { return locale::tr(id); };
        title.setText(tr(Id::mixMaster), juce::dontSendNotification);
        gainLabel.setText(tr(Id::mixVolume), juce::dontSendNotification);
        gain.setTooltip(tr(Id::mixMasterVolumeTip));
        if (cueControls != nullptr) {
            cueLabel.setText(tr(Id::mixCueOutput), juce::dontSendNotification);
            cueSelector.setTooltip(tr(Id::mixCueSelectorTip));
            cueSelector.setTextWhenNothingSelected(tr(Id::mixUnavailable));
            dimSelector.setTooltip(tr(Id::mixDimTip));
            const int chosen = dimSelector.getSelectedId();
            for (int i = 0; i < 4; ++i) dimSelector.changeItemText(i + 1, soloDimLabel(i));
            dimSelector.setSelectedId(chosen, juce::dontSendNotification);
            monoKey.setButtonText(tr(Id::mixMonoKey));
            monoKey.setTooltip(tr(Id::mixMonoTip));
            dimKey.setButtonText(tr(Id::mixDimKey));
            dimKey.setTooltip(tr(Id::mixDimKeyTip));
            muteKey.setButtonText(tr(Id::mixMuteKey));
            muteKey.setTooltip(tr(Id::mixMuteKeyTip));
            altKey.setTooltip(tr(Id::mixAltTip));
            altSelector.setTooltip(tr(Id::mixAltSelectorTip));
            altSelector.setTextWhenNothingSelected(tr(Id::mixSpeakersB));
            // The output lists are rebuilt so their items read in the new language.
            cueSelector.clear(juce::dontSendNotification);
            shownAltPair = noAltSpeakers - 1;
            refreshCueOutput();
            refreshAltSpeakers();
        }
        if (talkback != nullptr) {
            talkbackButton.setTooltip(tr(Id::mixTalkbackTip));
            talkbackDim.setTooltip(tr(Id::mixTalkbackDimTip));
            constexpr float dimChoices[]{-12.0f, -18.0f, -20.0f, -24.0f, -30.0f};
            const int chosen = talkbackDim.getSelectedId();
            for (int i = 0; i < 5; ++i)
                talkbackDim.changeItemText(i + 1, mixer_text::say(Id::mixTalkbackDimItem, juce::String(static_cast<int>(dimChoices[i]))));
            talkbackDim.setSelectedId(chosen, juce::dontSendNotification);
        }
    }

    static juce::String soloDimLabel(int i) {
        constexpr const char* depths[]{"", "-12", "-18", "-24"};
        return i == 0 ? locale::tr(locale::Id::mixSoloMute) : mixer_text::say(locale::Id::mixSoloDb, depths[i]);
    }

    void refreshSettings() {
        gain.setValue(controls.gain.load() * 100, juce::dontSendNotification);
        gain.updateText();
        refreshTalkbackDim();
    }
    void tick() {
        meter.setPeak(controls.peak.load());
        refreshCueOutput();
        refreshAltSpeakers();
        if (talkback != nullptr) {
            talkbackButton.setToggleState(talkback->engaged.load(), juce::dontSendNotification);
            tickTalkbackLearn();
        }
    }

    void resized() override {
        auto r = getLocalBounds().reduced(8, 8);
        title.setBounds(r.removeFromBottom(26));
        r.removeFromBottom(8);
        if (cueControls != nullptr) {
            cueSelector.setBounds(r.removeFromBottom(24));
            cueLabel.setBounds(r.removeFromBottom(14));
            r.removeFromBottom(4);
            dimSelector.setBounds(r.removeFromBottom(24));
            r.removeFromBottom(4);
            auto keys = r.removeFromBottom(24);
            const int keyWidth = keys.getWidth() / 3;
            monoKey.setBounds(keys.removeFromLeft(keyWidth).reduced(1, 0));
            dimKey.setBounds(keys.removeFromLeft(keyWidth).reduced(1, 0));
            muteKey.setBounds(keys.reduced(1, 0));
            r.removeFromBottom(4);
            if (altKey.isVisible()) {
                auto speakers = r.removeFromBottom(24);
                altKey.setBounds(speakers.removeFromLeft(36));
                speakers.removeFromLeft(4);
                altSelector.setBounds(speakers);
                r.removeFromBottom(4);
            }
        }
        if (talkback != nullptr) {
            auto row = r.removeFromBottom(24);
            talkbackButton.setBounds(row.removeFromLeft(36));
            row.removeFromLeft(4);
            talkbackDim.setBounds(row);
            r.removeFromBottom(4);
        }
        gainLabel.setBounds(r.removeFromTop(12));
        r.removeFromTop(4);
        const int faderW = 40, meterW = 6;
        auto area = r.withSizeKeepingCentre(faderW + 26 + meterW * 2 + 2, r.getHeight());
        gain.setBounds(area.removeFromLeft(faderW));
        scaleBounds = area.removeFromLeft(26);
        meter.setBounds(area.withTrimmedBottom(22).withSizeKeepingCentre(meterW * 2 + 2, area.getHeight() - 22));
    }

    void paint(juce::Graphics& g) override {
        ui::drawCard(g, getLocalBounds().toFloat(), ui::colours::raised, 6.0f);
        g.setColour(ui::colours::accent);
        g.fillRoundedRectangle(title.getBounds().toFloat(), 4.0f);
        g.setFont(ui::font(9.5f));
        for (const auto db : {12.0, 6.0, 0.0, -6.0, -12.0, -24.0, -48.0}) {
            const double pct = 100.0 * std::pow(10.0, db / 20.0);
            if (pct > gain.getMaximum()) continue;
            const int y = gain.getY() + juce::roundToInt(gain.getPositionOfValue(pct));
            g.setColour(db == 0.0 ? ui::colours::textDim : ui::colours::textFaint);
            g.drawText(db > 0 ? "+" + juce::String(static_cast<int>(db)) : juce::String(static_cast<int>(db)),
                       scaleBounds.getX(), y - 6, scaleBounds.getWidth(), 12, juce::Justification::centred);
        }
    }

    // For tests and MIDI-learn wiring from MainComponent.
    TalkbackHoldButton& talkbackHold() { return talkbackButton; }
    juce::ComboBox& talkbackDimBox() { return talkbackDim; }
    bool talkbackLearning() const { return learningTalkback; }
    void beginTalkbackLearn(MidiControllerMappings* mappings) {
        learnMappings = mappings;
        learningTalkback = mappings != nullptr;
        if (mappings != nullptr) mappings->beginLearn(MidiControllerMappings::Learn::any);
        talkbackButton.setButtonText(learningTalkback ? "…" : "TB");
    }
    void cancelTalkbackLearn() {
        if (learnMappings != nullptr) learnMappings->cancelLearn();
        learningTalkback = false;
        learnMappings = nullptr;
        talkbackButton.setButtonText("TB");
    }

private:
    ProjectController& controller;
    MasterControls& controls;
    std::function<void()> commandExecuted;
    CueOutputControls* cueControls{};
    TalkbackControls* talkback{};
    std::function<int()> availableInputs;
    std::function<void()> onTalkbackPrefsChanged;
    juce::Label cueLabel;
    juce::ComboBox cueSelector, dimSelector, talkbackDim;
    juce::ComboBox altSelector;
    juce::TextButton monoKey, dimKey, muteKey, altKey;
    TalkbackHoldButton talkbackButton;
    std::uint64_t shownOutputs{}, shownAltOutputs{};
    int shownCueTarget{}, shownAltPair{noAltSpeakers};
    bool learningTalkback{};
    MidiControllerMappings* learnMappings{};

    void refreshCueOutput() {
        if (cueControls == nullptr) return;
        const auto outputs = cueControls->activeChannels.load();
        const int target = cueControls->target.load();
        if (outputs == shownOutputs && target == shownCueTarget && cueSelector.getNumItems() > 0) return;
        shownOutputs = outputs;
        shownCueTarget = target;
        cueSelector.clear(juce::dontSendNotification);
        cueSelector.addItem(locale::tr(locale::Id::mixMainOutput), 1);
        cueSelector.addItem(locale::tr(locale::Id::mixOutOff), 2);
        for (int pair = 2; pair < physicalOutputLimit - 1; pair += 2)
            if (hardwareCallbackChannel(outputs, pair) >= 0)
                cueSelector.addItem(mixer_text::say(locale::Id::mixOutPair, juce::String(pair + 1), juce::String(pair + 2)), pair + 3);
        const int id = target == cueOnMain ? 1 : target == cueMuted ? 2 : target + 3;
        cueSelector.setSelectedId(id, juce::dontSendNotification);
    }

    // The Alt row is there while the device has a second pair open. With the chosen pair gone the engine is back on the
    // main speakers, so the key goes off too, and stays off when the pair returns.
    void refreshAltSpeakers() {
        if (cueControls == nullptr) return;
        const auto outputs = cueControls->activeChannels.load();
        const int pair = cueControls->altPair.load();
        const bool available = hardwareCallbackChannel(outputs, pair) >= 0;
        if (!available && cueControls->altSpeakers.load()) cueControls->altSpeakers.store(false);
        altKey.setToggleState(cueControls->altSpeakers.load(), juce::dontSendNotification);
        altKey.setEnabled(available);
        if (outputs == shownAltOutputs && pair == shownAltPair) return;
        shownAltOutputs = outputs; shownAltPair = pair;
        altSelector.clear(juce::dontSendNotification);
        for (int first = 2; first < physicalOutputLimit - 1; first += 2)
            if (hardwareCallbackChannel(outputs, first) >= 0)
                altSelector.addItem(mixer_text::say(locale::Id::mixOutPair, juce::String(first + 1), juce::String(first + 2)), first + 1);
        altSelector.setSelectedId(available ? pair + 1 : 0, juce::dontSendNotification);
        const bool any = altSelector.getNumItems() > 0;
        if (any != altKey.isVisible()) { altKey.setVisible(any); altSelector.setVisible(any); resized(); }
    }

    void refreshTalkbackDim() {
        if (talkback == nullptr || talkbackDim.getNumItems() == 0) return;
        const float gain = talkback->dimGain.load();
        const float db = gain > 1.0e-6f ? 20.0f * std::log10(gain) : talkbackMinDimDb;
        constexpr float choices[]{-12.0f, -18.0f, -20.0f, -24.0f, -30.0f};
        int best = 3; // -20 default
        float bestDistance = std::abs(db - choices[2]);
        for (int i = 0; i < 5; ++i) {
            const float distance = std::abs(db - choices[i]);
            if (distance < bestDistance) { best = i + 1; bestDistance = distance; }
        }
        talkbackDim.setSelectedId(best, juce::dontSendNotification);
    }

    void showTalkbackMenu() {
        if (talkback == nullptr) return;
        juce::PopupMenu menu;
        const bool bound = talkback->midiSource.load() >= 0;
        menu.addItem(1, locale::tr(learningTalkback ? locale::Id::mixCancelLearn : locale::Id::mixMidiLearn), true, learningTalkback);
        menu.addItem(2, locale::tr(locale::Id::mixClearMidi), bound);
        menu.showMenuAsync(juce::PopupMenu::Options().withTargetComponent(&talkbackButton),
            [this](int result) {
                if (result == 1) {
                    if (learningTalkback) cancelTalkbackLearn();
                    else if (onTalkbackLearnRequest) onTalkbackLearnRequest();
                } else if (result == 2) {
                    talkback->midiChannel.store(-1);
                    talkback->midiControl.store(-1);
                    talkback->midiSource.store(-1);
                    cancelTalkbackLearn();
                    if (onTalkbackPrefsChanged) onTalkbackPrefsChanged();
                }
            });
    }

    void tickTalkbackLearn() {
        if (!learningTalkback || learnMappings == nullptr) return;
        const int code = learnMappings->takeLearned();
        if (code < 0) return;
        const bool note = code >= controller_map::noteCodeBase;
        const int local = note ? code - controller_map::noteCodeBase : code;
        talkback->midiChannel.store(local / 128);
        talkback->midiControl.store(local % 128);
        talkback->midiSource.store(note ? 1 : 0);
        learningTalkback = false;
        learnMappings = nullptr;
        talkbackButton.setButtonText("TB");
        if (onTalkbackPrefsChanged) onTalkbackPrefsChanged();
    }

public:
    std::function<void()> onTalkbackLearnRequest;
    std::function<void(int)> onAltSpeakersChosen;   // the pair to remember on this machine

private:
    bool dragging{};
    std::uint32_t gestureScope{};
    juce::String gesture;
    inline static juce::uint64 nextGesture{};
    juce::Label title, gainLabel;
    juce::Slider gain;
    ui::LevelMeter meter;
    juce::Rectangle<int> scaleBounds;
};

// Console-style mixer: one strip per Session track, scrolling horizontally
// when there are more tracks than fit. Stored values are unchanged (gain
// 0..200 %, pan -100..100); only the presentation is in dB / L-C-R.
class TrackMixerPanel final : public juce::Component, public ProjectChangeListener, private juce::Timer {
public:
    TrackMixerPanel(ProjectController& projectController,
                    FixedHeapArray<TrackControls, ToneEngine::sessionTracks>& engineControls,
                    std::array<ReturnControls, maxReturns>& engineReturnControls,
                    MasterControls& masterControls,
                    std::array<BusControls, maxBuses>& engineBusControls,
                    std::atomic<float>* liveCrossfade = nullptr, CueOutputControls* cue = nullptr,
                    TalkbackControls* talkbackControls = nullptr,
                    std::function<int()> inputCount = {},
                    std::function<void()> talkbackPrefsChanged = {})
        : controller(projectController), controls(engineControls), returnControls(engineReturnControls), busControls(engineBusControls), crossfadePosition(liveCrossfade), outputControls(cue),

          masterStrip(projectController, masterControls, [this] { if (onMasterCommandExecuted) onMasterCommandExecuted(); },
                      cue, talkbackControls, std::move(inputCount), std::move(talkbackPrefsChanged)),
          routingGraph(projectController), sidechainGraph(projectController) {
        masterStrip.onTalkbackLearnRequest = [this] {
            if (onTalkbackLearnRequest) onTalkbackLearnRequest();
            else masterStrip.beginTalkbackLearn(nullptr);
        };
        if (crossfadePosition) {
            addAndMakeVisible(crossfadeLabel);
            addAndMakeVisible(crossfadeA);
            crossfadeA.setText("A", juce::dontSendNotification);
            addAndMakeVisible(crossfadeB);
            crossfadeB.setText("B", juce::dontSendNotification);
            addAndMakeVisible(crossfader);
            crossfader.setName("Session crossfader");
            crossfader.setRange(-1, 1, 0.01);
            crossfader.setSliderStyle(juce::Slider::LinearHorizontal);
            crossfader.setTextBoxStyle(juce::Slider::NoTextBox, false, 0, 0);
            crossfader.setDoubleClickReturnValue(true, 0);
            crossfader.onDragStart = [this] {
                crossfadeGesture = "crossfader-drag-" + juce::String(++nextCrossfadeGesture);
            };
            crossfader.onDragEnd = [this] { crossfadeGesture.clear(); };
            crossfader.onValueChange = [this] {
                const auto position = static_cast<float>(crossfader.getValue());
                if (!controller.editCrossfadePosition(position, crossfadeGesture))
                    crossfader.setValue(controller.document().crossfadePosition, juce::dontSendNotification);
            };
        }
        addAndMakeVisible(masterStrip);
        addAndMakeVisible(help);
        help.setColour(juce::Label::textColourId, ui::colours::textFaint);
        help.setFont(ui::font(12.5f));
        addAndMakeVisible(addBusButton);
        addBusButton.onClick = [this] { addBus(); };
        addAndMakeVisible(addReturnButton);
        addReturnButton.onClick = [this] { addReturn(); };
        addAndMakeVisible(hoverMapButton);
        hoverMapButton.setClickingTogglesState(true);
        hoverMapButton.onClick = [this] { if (onHoverMapToggled) onHoverMapToggled(hoverMapButton.getToggleState()); };
        addChildComponent(hoverMapLabel);
        hoverMapLabel.setJustificationType(juce::Justification::centredRight);
        hoverMapLabel.setColour(juce::Label::textColourId, ui::colours::textDim);
        addAndMakeVisible(routingButton);
        routingButton.onClick = [this] { showRouting(!routingShown); };
        addChildComponent(routingModeButton);
        routingModeButton.onClick = [this] { showSendRouting(!routingGraph.showsSends()); };
        addChildComponent(sidechainButton);
        sidechainButton.onClick = [this] { showSidechains(!sidechainsShown); };
        addChildComponent(sidechainViewport);
        sidechainViewport.setViewedComponent(&sidechainGraph,false);
        sidechainViewport.setScrollBarsShown(true,true);
        addChildComponent(routingViewport);
        routingViewport.setViewedComponent(&routingGraph, false);
        routingViewport.setScrollBarsShown(true, true);
        routingGraph.onOutputRequested = [this](int track, int bus) { return chooseOutput(track, bus); };
        routingGraph.onSendRequested = [this](int track, int r, double level) { return chooseSend(track, r, level); };
        routingGraph.onSendModeRequested = [this](int track, int r, bool pre) { return chooseSendMode(track, r, pre); };

        addAndMakeVisible(viewport);
        viewport.onScrolled = [this] { if (virtualStrips) placeStrips(); };
        viewport.setViewedComponent(&content, false);
        viewport.setScrollBarsShown(false, true);
        viewport.setScrollBarThickness(10);
        rebuild();
        applyLanguage();
        controller.addChangeListener(this);
        startTimerHz(20);   // UISCALE-07: the panel's own tick (meters, load, the hardware outputs)
    }
    ~TrackMixerPanel() override { stopTimer(); controller.removeChangeListener(this); }

    // T1-11: the panel's own wording and every strip's, again after a language change.
    void applyLanguage() {
        using Id = locale::Id;
        const auto tr = [](Id id) { return locale::tr(id); };
        crossfadeLabel.setText(tr(Id::mixCrossfader), juce::dontSendNotification);
        crossfader.setTooltip(tr(Id::mixCrossfaderTip));
        addBusButton.setButtonText(tr(Id::mixAddBus));
        addBusButton.setTooltip(tr(Id::mixAddBusTip));
        addReturnButton.setButtonText(tr(Id::mixAddReturn));
        addReturnButton.setTooltip(tr(Id::mixAddReturnTip));
        hoverMapButton.setButtonText(tr(Id::mixMapMidi));
        hoverMapButton.setTooltip(tr(Id::mixMapMidiTip));
        routingButton.setTooltip(tr(Id::mixRoutingTip));
        routingModeButton.setButtonText(tr(routingGraph.showsSends() ? Id::mixShowOutputs : Id::mixShowSends));
        masterStrip.applyLanguage();
        for (auto& strip : strips) if (strip) strip->applyLanguage();
        for (auto& [slot, strip] : returnStrips) strip->applyLanguage();
        for (auto& [slot, strip] : busStrips) strip->applyLanguage();
        for (auto& [v, strip] : vcaStrips) strip->applyLanguage();
        applyHeaderText();
        refreshSettings();   // the menus and read-outs that a refresh writes
    }

    // UISCALE-07: the project changed. The strips are recreated when another project was loaded or when the
    // tracks are no longer the ones the strips were made for (added, removed, reordered). A renamed or
    // recoloured track, and anything undo or redo put back, is re-read in place, so a strip is never destroyed
    // under the pointer. An edit made on a strip is not answered here: the strip already shows it.
    void projectChanged(ChangeSet changes) override {
        if (changes.has(Change::projectLoaded) || builtTracks != trackIds()) { rebuild(); return; }
        const bool put = changes.has(Change::restored) && changes.any(Change::mixer | Change::devices | Change::settings);
        if (put || changes.has(Change::tracks)) refreshSettings();
        else if (changes.has(Change::mixer))
            for (auto& strip : strips) if (strip) strip->refreshMuteSolo();
    }
    // True when the strips were recreated for the latest notification; a caller about to rebuild can skip it.
    bool builtForLatestChange() const noexcept { return builtAt == controller.changeSerial(); }

    // Called whenever a strip control changes the engine. "committed" is true
    // for discrete changes and at the end of a fader/knob drag.
    std::function<void(int)> onTrackMixCommandExecuted;
    std::function<void(controller_map::Kind, int, bool)> onTrackControlHover;   // REQ-23: kind, track, pointer inside
    std::function<void(bool)> onHoverMapToggled;   // REQ-23: the Map MIDI button
    void setHoverMapStatus(const juce::String& text) { hoverMapLabel.setText(text, juce::dontSendNotification); resized(); }
    bool hoverMapOn() const { return hoverMapButton.getToggleState(); }
    void setHoverMap(bool on) { hoverMapButton.setToggleState(on, juce::dontSendNotification); }
    std::function<std::vector<track_load::PluginCost>(int)> trackPluginCosts;   // REQ-22
    std::function<double()> deviceSampleRate;
    std::function<double(int)> trackLatencyMs;   // REQ-17: the milliseconds a track's plugins delay it (the owner knows the rate)
    // Master edits are already committed by CommandEngine; refresh only.
    std::function<void()> onMasterCommandExecuted;
    // Talkback MIDI Learn: owner supplies the engine's MidiControllerMappings.
    std::function<void()> onTalkbackLearnRequest;
    void beginTalkbackLearn(MidiControllerMappings* mappings) { masterStrip.beginTalkbackLearn(mappings); }
    void cancelTalkbackLearn() { masterStrip.cancelTalkbackLearn(); }
    MasterChannelStrip& master() { return masterStrip; }
    // A return or bus strip's volume, pan, mute or solo changed. The command owns the undo step.
    std::function<void()> onStripCommandExecuted;
    // A track's output changed. The command owns the undo step; the host only follows.
    std::function<void()> onTrackOutputCommandExecuted;
    std::function<void()> beforeBusDeleted;      // the owner can capture the bus's plugin state first
    std::function<void()> beforeReturnDeleted;   // the same, before a return is removed
    // A return was added, renamed or removed. The command owns the undo step; the host only
    // follows (plugin racks and the automation editor's list of sends).
    std::function<void()> onReturnCommandExecuted;
    std::function<void()> onBusCommandExecuted;   // the same, for a bus

    // LIVE-04: with more tracks than this, a strip is made when it first scrolls into view.
    static constexpr int eagerStrips = 64;
    void setEagerStripLimit(int limit) { eagerStripLimit = limit; rebuild(); }
    int madeStripCount() const {
        int made = 0;
        for (const auto& strip : strips) made += strip != nullptr ? 1 : 0;
        return made;
    }
    juce::Viewport& stripViewport() { return viewport; }

private:
    MixerChannelStrip& makeStrip(int t) {
        const auto& d = controller.document();
        auto strip = std::make_unique<MixerChannelStrip>(controller, t, controls[static_cast<std::size_t>(t)]);
        strip->latencyMs = [this](int index) { return trackLatencyMs ? trackLatencyMs(index) : 0.0; };
        strip->sampleRate = [this] { return deviceSampleRate ? deviceSampleRate() : 0.0; };
        strip->pluginCosts = [this](int index) { return trackPluginCosts ? trackPluginCosts(index) : std::vector<track_load::PluginCost>{}; };
        strip->onHover = [this, t](controller_map::Kind kind, bool inside) { if (onTrackControlHover) onTrackControlHover(kind, t, inside); };
        strip->onMixCommandExecuted = [this, t] { if (onTrackMixCommandExecuted) onTrackMixCommandExecuted(t); };
        strip->onOutputChosen = [this, t](int output) { chooseOutput(t, output); };
        strip->onVcaChosen = [this, t](int vca) { chooseVca(false, t, vca); };
        if (outputControls) {
            const auto id = d.tracks[static_cast<std::size_t>(t)].id;
            strip->configureCue(cueTrackIds.contains(id), [this, id, scope = d.identityScope](bool cued) {
                if (controller.document().identityScope != scope) return;
                if (cued) cueTrackIds.insert(id);
                else cueTrackIds.erase(id);
                publishTrackCue();
            });
        }
        if (crossfadePosition) {
            const auto id = d.tracks[static_cast<std::size_t>(t)].id;
            const auto scope = d.identityScope;
            const auto side = d.tracks[static_cast<std::size_t>(t)].settings.crossfade;
            strip->configureCrossfade(side, [this, id, scope](CrossfadeSide value) {
                const auto& current = controller.document();
                if (scope != current.identityScope) return;
                for (std::size_t i = 0; i < current.tracks.size(); ++i) {
                    if (current.tracks[i].id != id) continue;
                    controller.editTrackCrossfade(static_cast<int>(i), value);
                    if (onTrackMixCommandExecuted) onTrackMixCommandExecuted(static_cast<int>(i));
                    return;
                }
            });
        }
        strip->setSimple(simple);
        content.addAndMakeVisible(*strip);
        auto& slot = strips[static_cast<std::size_t>(t)];
        slot = std::move(strip);
        return *slot;
    }

    // The names a strip's output and send menus list, then everything else it reads from the project.
    void refreshStrip(int t) {
        const auto& d = controller.document();
        std::array<juce::String, maxBuses> busNames;
        for (std::size_t b = 0; b < busNames.size(); ++b) if (d.buses[b].used) busNames[b] = d.buses[b].name;
        std::array<juce::String, maxReturns> returnNames;
        for (std::size_t r = 0; r < returnNames.size(); ++r) if (d.returns[r].used) returnNames[r] = d.returns[r].name;
        auto& strip = *strips[static_cast<std::size_t>(t)];
        const auto& track = d.tracks[static_cast<std::size_t>(t)];
        strip.setTrack(track.name, ui::trackColour(track.colour));
        strip.setOutputs(busNames, track.settings.output, activeHardwareOutputs);
        strip.setVca(track.settings.vca);
        strip.setReturns(returnNames);
        strip.setCrossfade(track.settings.crossfade);
        strip.refreshSettings();
    }

    // Places the strips in their columns. A virtual panel also makes the ones that scrolled into view.
    void placeStrips() {
        const auto view = viewport.getViewArea();
        const int count = std::min(static_cast<int>(strips.size()), controller.document().trackCount());
        int column = 0;
        for (int t = 0; t < count; ++t) {
            const bool hide = trackStripHidden(t);
            const int x = column * (stripWidth + gap);
            if (!hide) ++column;
            auto* strip = strips[static_cast<std::size_t>(t)].get();
            if (strip == nullptr) {
                if (hide || x + stripWidth * 2 < view.getX() || x > view.getRight() + stripWidth) continue;
                strip = &makeStrip(t);
                refreshStrip(t);
            }
            strip->setVisible(!hide);
            if (!hide) strip->setBounds(x, 0, stripWidth, content.getHeight());
        }
    }

public:
    // Recreate strips after tracks are added, removed or reordered.
    void rebuild() {
        builtAt = controller.changeSerial();
        builtTracks = trackIds();
        strips.clear();
        const auto& d = controller.document();
        if (cueScope != d.identityScope) {
            cueScope = d.identityScope;
            cueTrackIds.clear();
        }
        std::erase_if(cueTrackIds, [&d](auto id) {
            return std::none_of(d.tracks.begin(), d.tracks.end(), [id](const auto& track) { return track.id == id; });
        });
        if (crossfadePosition) {
            if (crossfadeScope != d.identityScope) {
                crossfadeScope = d.identityScope;
                crossfadeGesture.clear();
            }
            crossfader.setValue(d.crossfadePosition, juce::dontSendNotification);
            crossfadePosition->store(d.crossfadePosition, std::memory_order_relaxed);
        }
        const int count = std::min(d.trackCount(), static_cast<int>(controls.size()));
        strips.resize(static_cast<std::size_t>(count));
        if (crossfadePosition)
            for (int t = 0; t < count; ++t)
                controls[static_cast<std::size_t>(t)].crossfadeSide.store(d.tracks[static_cast<std::size_t>(t)].settings.crossfade, std::memory_order_relaxed);
        virtualStrips = count > eagerStripLimit;
        if (!virtualStrips)
            for (int t = 0; t < count; ++t) makeStrip(t);
        publishTrackCue();
        rebuildBuses();
        rebuildReturns();
        refreshSettings();
        resized();
    }

    void refreshSettings() {
        masterStrip.refreshSettings();
        activeHardwareOutputs = outputControls != nullptr ? outputControls->activeChannels.load() : 0;
        routingGraph.setHardwareOutputs(activeHardwareOutputs);
        const auto& d = controller.document();
        {   // A folder collapsed or expanded (or an undo of that) re-lays the strips.
            std::vector<bool> folded;
            for (int t = 0; t < static_cast<int>(strips.size()); ++t) folded.push_back(trackStripHidden(t));
            if (folded != shownFolded) { shownFolded = std::move(folded); resized(); }
        }
        // A strip that came or went (an undo, a loaded project) is rebuilt first.
        std::vector<int> used;
        for (int r = 0; r < maxReturns; ++r) if (d.returns[static_cast<std::size_t>(r)].used) used.push_back(r);
        std::vector<int> shown;
        for (const auto& [slot, strip] : returnStrips) shown.push_back(slot);
        if (used != shown) { rebuildReturns(); resized(); }
        std::vector<int> usedBuses;
        for (int b = 0; b < maxBuses; ++b) if (d.buses[static_cast<std::size_t>(b)].used) usedBuses.push_back(b);
        std::vector<int> shownBuses;
        for (const auto& [slot, strip] : busStrips) shownBuses.push_back(slot);
        if (usedBuses != shownBuses) { rebuildBuses(); resized(); }
        for (auto& [slot, strip] : returnStrips) {
            strip->setReturnName(d.returns[static_cast<std::size_t>(slot)].name);
            strip->refreshSettings();
        }
        std::array<juce::String, maxBuses> busNames;
        for (std::size_t b = 0; b < busNames.size(); ++b) if (d.buses[b].used) busNames[b] = d.buses[b].name;
        std::array<juce::String, maxReturns> returnNames;
        for (std::size_t r = 0; r < returnNames.size(); ++r) if (d.returns[r].used) returnNames[r] = d.returns[r].name;
        if (crossfadePosition)
            crossfader.setValue(d.crossfadePosition, juce::dontSendNotification);
        for (std::size_t t = 0; t < strips.size() && t < d.tracks.size(); ++t)
            if (strips[t] != nullptr) refreshStrip(static_cast<int>(t));
        for (auto& [slot, strip] : busStrips) {
            strip->setBusName(d.buses[static_cast<std::size_t>(slot)].name);
            strip->setRouting(busNames, bus_edit::outputs(d));
            strip->setVca(d.buses[static_cast<std::size_t>(slot)].settings.vca);
            strip->refreshSettings();
        }
        {   // A VCA fader's strip is there while a track or a bus follows it.
            std::vector<int> usedVcas;
            for (int v = 0; v < maxVcas; ++v) {
                bool followed = false;
                for (const auto& track : d.tracks) followed = followed || track.settings.vca == v;
                for (const auto& bus : d.buses) followed = followed || (bus.used && bus.settings.vca == v);
                if (followed) usedVcas.push_back(v);
            }
            std::vector<int> shownVcas;
            for (const auto& [v, strip] : vcaStrips) shownVcas.push_back(v);
            if (usedVcas != shownVcas) { rebuildVcas(usedVcas); resized(); }
            for (auto& [v, strip] : vcaStrips) strip->refreshSettings();
        }
        addBusButton.setEnabled(busStrips.size() < static_cast<std::size_t>(maxBuses));
        addReturnButton.setEnabled(returnStrips.size() < static_cast<std::size_t>(maxReturns));
        if (routingShown && !sidechainsShown) { routingGraph.refresh(); resized(); }
        if (routingShown && sidechainsShown) { sidechainGraph.refresh(); resized(); }
    }

    void tick() {
        if (outputControls != nullptr && outputControls->activeChannels.load() != activeHardwareOutputs)
            refreshSettings();
        if (!isShowing()) return;
        if (routingShown && sidechainsShown) {
            const int height = sidechainGraph.contentHeight(); sidechainGraph.refresh();
            if (height != sidechainGraph.contentHeight()) resized();
        }
        for (auto& strip : strips) if (strip) strip->tick();
        for (auto& [slot, strip] : busStrips) strip->tick();
        for (auto& [slot, strip] : returnStrips) strip->tick();
        masterStrip.tick();
    }

    // Routing edits, from the strips' menus (and the tests). Each returns false when nothing changed.
    int addBus() {
        const int b = bus_edit::firstFreeSlot(controller.document());
        return executeStructureCommand(command::CreateBus{}, onBusCommandExecuted) ? b : -1;
    }
    bool renameBus(int b, const juce::String& name) { return executeStructureCommand(command::RenameBus{b, name}, onBusCommandExecuted); }
    bool deleteBus(int b) {
        // Plugin state is captured only for a deletion the command will accept.
        const command::Command remove = command::DeleteBus{b};
        if (controller.isBusy() || !controller.canEditMidiClips() || command::refusal(controller.document(), remove).isNotEmpty()) return false;
        if (beforeBusDeleted) beforeBusDeleted();
        return executeStructureCommand(remove, onBusCommandExecuted);
    }
    int addReturn() {
        const int r = return_edit::firstFreeSlot(controller.document());
        return executeStructureCommand(command::CreateReturn{}, onReturnCommandExecuted) ? r : -1;
    }
    bool renameReturn(int r, const juce::String& name) { return executeStructureCommand(command::RenameReturn{r, name}, onReturnCommandExecuted); }
    bool deleteReturn(int r) {
        // Plugin state is captured only for a removal the command will accept.
        const command::Command remove = command::DeleteReturn{r};
        if (controller.isBusy() || !controller.canEditMidiClips() || command::refusal(controller.document(), remove).isNotEmpty()) return false;
        if (beforeReturnDeleted) beforeReturnDeleted();
        return executeStructureCommand(remove, onReturnCommandExecuted);
    }
    bool chooseBusOutput(int bus, int output) {
        const auto result = command::CommandEngine(controller).execute(command::SetBusOutput{bus, output});
        refreshSettings();   // a refused choice (a loop) puts the menu back on the output the bus still has
        if (!result.ok || !result.changed) return false;
        if (onStripCommandExecuted) onStripCommandExecuted();
        return true;
    }
    // Puts a track or a bus on a VCA fader (-1: off one), as one undo step; a refused choice puts the menu back.
    bool chooseVca(bool bus, int index, int vca) {
        const auto result = command::CommandEngine(controller).execute(command::SetMemberVca{bus, index, vca});
        refreshSettings();
        if (!result.ok || !result.changed) return false;
        if (onStripCommandExecuted) onStripCommandExecuted();
        return true;
    }
    bool chooseOutput(int track, int output) {
        const auto result = command::CommandEngine(controller).execute(command::SetTrackOutput{track, output});
        // A refused choice puts the menu back on the output the track still has.
        refreshSettings();
        if (!result.ok || !result.changed) return false;
        if (onTrackOutputCommandExecuted) onTrackOutputCommandExecuted();
        return true;
    }
    void showRouting(bool shown) {
        routingShown = shown;
        routingToggled = true;
        applyHeaderText();
        if (sidechainsShown) sidechainGraph.refresh(); else routingGraph.refresh();
        resized();
    }
    void showSidechains(bool shown) { sidechainsShown = shown; showRouting(true); }
    void applyHeaderText() {
        using Id = locale::Id;
        const auto tr = [](Id id) { return locale::tr(id); };
        routingButton.setButtonText(tr(routingShown ? Id::mixStrips : Id::mixRouting));
        sidechainButton.setButtonText(tr(sidechainsShown ? Id::mixShowRouting : Id::mixSidechains));
        help.setText(tr(routingShown ? (sidechainsShown ? Id::mixHelpSidechains
                                        : routingGraph.showsSends() ? Id::mixHelpSends : Id::mixHelpOutputs)
                                     : routingToggled ? Id::mixHelpStrips : Id::mixHelp), juce::dontSendNotification);
        help.setTooltip(help.getText());   // a narrow panel clips the line
    }
    TrackSidechainView& trackSidechainView() { return sidechainGraph; }
    // REQ-39: Simple hides each strip's advanced controls and the Routing view.
    void setSimple(bool on) {
        simple = on;
        for (auto& strip : strips) if (strip) strip->setSimple(on);
        for (auto& [slot, strip] : busStrips) strip->setSimple(on);
        routingButton.setVisible(!on);
        if (on && routingShown) showRouting(false);
        else resized();
    }
    bool chooseSend(int track, int r, double level) {
        const auto result = command::CommandEngine(controller).execute(command::SetTrackSend{track, r, level});
        refreshSettings();
        if (!result.ok || !result.changed) return false;
        if (onTrackMixCommandExecuted) onTrackMixCommandExecuted(track);
        return true;
    }
    bool chooseSendMode(int track, int r, bool pre) {
        const auto result = command::CommandEngine(controller).execute(command::SetTrackSendMode{track, r, pre});
        refreshSettings();
        if (!result.ok || !result.changed) return false;
        if (onTrackMixCommandExecuted) onTrackMixCommandExecuted(track);
        return true;
    }
    void showSendRouting(bool shown) {
        sidechainsShown = false;
        routingGraph.showSends(shown);
        routingModeButton.setButtonText(locale::tr(shown ? locale::Id::mixShowOutputs : locale::Id::mixShowSends));
        showRouting(true);
    }
    juce::TextButton& routingModeControl() { return routingModeButton; }
    OutputRoutingView& outputRoutingView() { return routingGraph; }
    juce::TextButton& routingControl() { return routingButton; }


    void resized() override {
        // UISCALE-09: a short panel puts the crossfader in the header row (the help line gives way) and
        // trims its margins, so the strips get the height.
        const bool compact = getHeight() < ui::breakpoint::mixerPanelCompactHeight;
        auto area = getLocalBounds().reduced(16, compact ? 6 : 12);
        auto header = area.removeFromTop(22);
        if (routingButton.isVisible()) { routingButton.setBounds(header.removeFromRight(80)); header.removeFromRight(gap); }
        hoverMapButton.setBounds(header.removeFromRight(90));
        header.removeFromRight(gap);
        hoverMapLabel.setVisible(hoverMapOn() && hoverMapLabel.getText().isNotEmpty());
        if (hoverMapLabel.isVisible()) { hoverMapLabel.setBounds(header.removeFromRight(juce::jmin(320, header.getWidth() / 2))); header.removeFromRight(gap); }
        sidechainButton.setVisible(routingShown);
        if (routingShown) { sidechainButton.setBounds(header.removeFromRight(100)); header.removeFromRight(gap); }
        routingModeButton.setVisible(routingShown && !sidechainsShown);
        if (routingModeButton.isVisible()) { routingModeButton.setBounds(header.removeFromRight(100)); header.removeFromRight(gap); }
        addBusButton.setVisible(!routingShown || (!sidechainsShown && !routingGraph.showsSends()));
        if (addBusButton.isVisible()) { addBusButton.setBounds(header.removeFromRight(90)); header.removeFromRight(gap); }
        addReturnButton.setVisible(!routingShown || (!sidechainsShown && routingGraph.showsSends()));
        if (addReturnButton.isVisible()) {
            addReturnButton.setBounds(header.removeFromRight(100));
            header.removeFromRight(gap);
        }
        crossfader.setVisible(crossfadePosition && !routingShown);
        for (auto* label : {&crossfadeLabel, &crossfadeA, &crossfadeB})
            label->setVisible(crossfader.isVisible());
        if (crossfader.isVisible() && compact) {
            auto row = header.removeFromLeft(juce::jmin(342, header.getWidth()));
            header.removeFromLeft(gap);
            crossfadeLabel.setVisible(row.getWidth() >= 242);   // the name goes first when the row is narrow
            if (crossfadeLabel.isVisible()) crossfadeLabel.setBounds(row.removeFromLeft(82));
            crossfadeA.setBounds(row.removeFromLeft(20));
            crossfadeB.setBounds(row.removeFromRight(20));
            crossfader.setBounds(row);
        } else if (crossfader.isVisible()) {
            auto row = area.removeFromTop(26);
            crossfadeLabel.setBounds(row.removeFromLeft(82));
            crossfadeA.setBounds(row.removeFromLeft(20));
            crossfader.setBounds(row.removeFromLeft(220));
            crossfadeB.setBounds(row.removeFromLeft(20));
        }
        help.setVisible(!compact || header.getWidth() >= 120);
        help.setBounds(header);
        area.removeFromTop(compact ? 6 : 10);
        viewport.setVisible(!routingShown); masterStrip.setVisible(!routingShown);
        for (auto& [slot, strip] : busStrips) strip->setVisible(!routingShown);
        for (auto& [slot, strip] : vcaStrips) strip->setVisible(!routingShown);
        for (auto& [slot, strip] : returnStrips) strip->setVisible(!routingShown);
        routingViewport.setVisible(routingShown && !sidechainsShown);
        routingGraph.setVisible(routingShown && !sidechainsShown);
        sidechainViewport.setVisible(routingShown && sidechainsShown);
        sidechainGraph.setVisible(routingShown && sidechainsShown);
        if (routingShown) {
            if (sidechainsShown) {
                sidechainViewport.setBounds(area);
                sidechainGraph.setSize(juce::jmax(720,area.getWidth()-16),juce::jmax(area.getHeight()-16,sidechainGraph.contentHeight()));
                return;
            }
            routingViewport.setBounds(area);
            routingGraph.setSize(juce::jmax(720, area.getWidth() - 16), juce::jmax(area.getHeight() - 16, routingGraph.contentHeight()));
            return;
        }

        masterStrip.setBounds(area.removeFromRight(minStripWidth));
        area.removeFromRight(gap);
        // The returns stay in view beside the master, narrower when there are many of them.
        if (!returnStrips.empty()) {
            const int count = static_cast<int>(returnStrips.size());
            const int width = juce::jlimit(minReturnStripWidth, returnStripWidth, (area.getWidth() * 2 / 5 - (count - 1) * 4) / count);
            for (auto it = returnStrips.rbegin(); it != returnStrips.rend(); ++it) {
                it->second->setBounds(area.removeFromRight(width));
                area.removeFromRight(std::next(it) == returnStrips.rend() ? gap * 2 : 4);
            }
        }
        viewport.setBounds(area);
        // The group buses scroll with the tracks, after them.
        const int busWidth = (busStrips.empty() ? 0 : gap * 2 + static_cast<int>(busStrips.size()) * (returnStripWidth + 4) - 4)
            + (vcaStrips.empty() ? 0 : gap * 2 + static_cast<int>(vcaStrips.size()) * (returnStripWidth + 4) - 4);
        // PARITY-32: a track hidden by a collapsed folder has no strip (it still plays); the folder's first member stays.
        int visibleStrips = 0;
        for (std::size_t i = 0; i < strips.size(); ++i)
            if (!trackStripHidden(static_cast<int>(i))) ++visibleStrips;
        const int count = juce::jmax(1, visibleStrips);
        stripWidth = juce::jlimit(minStripWidth, 168, (area.getWidth() - busWidth - (count - 1) * gap) / count);
        const int tracksWidth = count * stripWidth + (count - 1) * gap;
        const int contentWidth = tracksWidth + busWidth;
        const int height = area.getHeight() - (contentWidth > area.getWidth() ? 12 : 0);
        content.setSize(contentWidth, height);
        placeStrips();
        int x = tracksWidth + gap * 2;
        for (auto& [slot, strip] : busStrips) { strip->setBounds(x, 0, returnStripWidth, height); x += returnStripWidth + 4; }
        if (!vcaStrips.empty()) x += gap * 2 - 4;
        for (auto& [slot, strip] : vcaStrips) { strip->setBounds(x, 0, returnStripWidth, height); x += returnStripWidth + 4; }
    }


    void paint(juce::Graphics& g) override { g.fillAll(ui::colours::surface); }

    // True when the track's strip is folded away by a collapsed track folder (PARITY-32).
    bool trackStripHidden(int t) const {
        const auto& d = controller.document();
        return !d.trackFolders.empty() && t >= 0 && t < d.trackCount() && d.trackFolders.hidden(d.trackId(TrackRole::session, t));
    }

    // For the tests.
    MixerChannelStrip* trackStrip(int t) {
        if (t < 0 || t >= static_cast<int>(strips.size())) return nullptr;
        if (strips[static_cast<std::size_t>(t)] == nullptr && t < controller.document().trackCount()) {
            makeStrip(t);
            refreshStrip(t);
            placeStrips();
        }
        return strips[static_cast<std::size_t>(t)].get();
    }
    ReturnChannelStrip* returnStrip(int r) {
        for (auto& [slot, strip] : returnStrips) if (slot == r) return strip.get();
        return nullptr;
    }
    int returnStripCount() const noexcept { return static_cast<int>(returnStrips.size()); }
    juce::TextButton& addReturnControl() { return addReturnButton; }
    BusChannelStrip* busStrip(int b) {
        for (auto& [slot, strip] : busStrips) if (slot == b) return strip.get();
        return nullptr;
    }
    int trackStripCount() const noexcept { return static_cast<int>(strips.size()); }
    int busStripCount() const noexcept { return static_cast<int>(busStrips.size()); }
    int vcaStripCount() const noexcept { return static_cast<int>(vcaStrips.size()); }
    VcaChannelStrip* vcaStrip(int v) { for (auto& [n, strip] : vcaStrips) if (n == v) return strip.get(); return nullptr; }
    juce::TextButton& addBusControl() { return addBusButton; }

private:
    static constexpr int gap = 10, minStripWidth = 118, returnStripWidth = 84, minReturnStripWidth = 64;
    void timerCallback() override { tick(); }   // tick() itself does the on-screen-only work only while showing
    std::vector<std::uint32_t> trackIds() const {
        std::vector<std::uint32_t> ids;
        for (const auto& track : controller.document().tracks) ids.push_back(track.id);
        return ids;
    }
    std::uint64_t builtAt{};   // controller.changeSerial() when the strips were last recreated
    std::vector<std::uint32_t> builtTracks;   // the tracks the strips were made for, in order

    void publishTrackCue() {
        if (!outputControls) return;
        TrackMask mask;
        const auto& tracks = controller.document().tracks;
        for (std::size_t i = 0; i < tracks.size() && i < mask.size(); ++i)
            if (cueTrackIds.contains(tracks[i].id)) mask.set(i);
        outputControls->pflTracks.store(mask, std::memory_order_relaxed);
    }

    void rebuildReturns() {
        returnStrips.clear();
        const auto& d = controller.document();
        for (int r = 0; r < maxReturns; ++r) {
            if (!d.returns[static_cast<std::size_t>(r)].used) continue;
            auto strip = std::make_unique<ReturnChannelStrip>(controller, r, returnControls[static_cast<std::size_t>(r)],
                [this] { if (onStripCommandExecuted) onStripCommandExecuted(); });
            strip->onMenu = [this, r] { showReturnMenu(r); };
            addAndMakeVisible(*strip);
            returnStrips.emplace_back(r, std::move(strip));
        }
    }
    // Adding, renaming or removing a return or bus. The command owns the undo step.
    bool executeStructureCommand(const command::Command& edit, const std::function<void()>& executed) {
        const auto result = command::CommandEngine(controller).execute(edit);
        if (!result.ok || !result.changed) return false;
        rebuildBuses();
        rebuildReturns();
        refreshSettings();
        resized();
        if (executed) executed();
        return true;
    }
    void showReturnMenu(int r) {
        auto* strip = returnStrip(r);
        if (strip == nullptr) return;
        juce::PopupMenu menu;
        menu.addItem(1, locale::tr(locale::Id::mixRename));
        menu.addItem(2, locale::tr(locale::Id::mixRemoveReturn));
        juce::Component::SafePointer<TrackMixerPanel> safe(this);
        menu.showMenuAsync(juce::PopupMenu::Options().withTargetComponent(strip), [safe, r](int result) {
            if (safe == nullptr) return;
            if (result == 2) safe->deleteReturn(r);
            else if (result == 1) safe->askReturnName(r);
        });
    }
    void askReturnName(int r) {
        if (r < 0 || r >= maxReturns || !controller.document().returns[static_cast<std::size_t>(r)].used) return;
        auto* window = new juce::AlertWindow(locale::tr(locale::Id::mixRenameReturn), {}, juce::MessageBoxIconType::NoIcon, this);
        window->addTextEditor("name", controller.document().returns[static_cast<std::size_t>(r)].name);
        window->addButton(locale::tr(locale::Id::mixRenameButton), 1, juce::KeyPress(juce::KeyPress::returnKey));
        window->addButton(locale::tr(locale::Id::mixCancel), 0, juce::KeyPress(juce::KeyPress::escapeKey));
        juce::Component::SafePointer<TrackMixerPanel> safe(this);
        window->enterModalState(true, juce::ModalCallbackFunction::create(
            [safe, window, r](int result) {
                if (safe != nullptr && result == 1) safe->renameReturn(r, window->getTextEditorContents("name"));
            }), true);
    }

    void rebuildVcas(const std::vector<int>& used) {
        vcaStrips.clear();
        for (const int v : used) {
            auto strip = std::make_unique<VcaChannelStrip>(controller, v, [this] { if (onStripCommandExecuted) onStripCommandExecuted(); });
            content.addAndMakeVisible(*strip);
            vcaStrips.emplace_back(v, std::move(strip));
        }
    }
    void rebuildBuses() {
        busStrips.clear();
        const auto& d = controller.document();
        for (int b = 0; b < maxBuses; ++b) {
            if (!d.buses[static_cast<std::size_t>(b)].used) continue;
            auto strip = std::make_unique<BusChannelStrip>(controller, b, busControls[static_cast<std::size_t>(b)],
                [this] { if (onStripCommandExecuted) onStripCommandExecuted(); });
            strip->onMenu = [this, b] { showBusMenu(b); };
            strip->onOutputChosen = [this, b](int output) { chooseBusOutput(b, output); };
            strip->onVcaChosen = [this, b](int vca) { chooseVca(true, b, vca); };
            content.addAndMakeVisible(*strip);
            strip->setSimple(simple);
            busStrips.emplace_back(b, std::move(strip));
        }
    }
    void showBusMenu(int b) {
        auto* strip = busStrip(b);
        if (strip == nullptr) return;
        juce::PopupMenu menu;
        menu.addItem(1, locale::tr(locale::Id::mixRename));
        menu.addItem(2, locale::tr(locale::Id::mixDeleteBus));
        juce::Component::SafePointer<TrackMixerPanel> safe(this);
        menu.showMenuAsync(juce::PopupMenu::Options().withTargetComponent(strip), [safe, b](int result) {
            if (safe == nullptr) return;
            if (result == 2) safe->deleteBus(b);
            else if (result == 1) safe->askBusName(b);
        });
    }
    void askBusName(int b) {
        if (b < 0 || b >= maxBuses || !controller.document().buses[static_cast<std::size_t>(b)].used) return;
        auto* window = new juce::AlertWindow(locale::tr(locale::Id::mixRenameBus), {}, juce::MessageBoxIconType::NoIcon, this);
        window->addTextEditor("name", controller.document().buses[static_cast<std::size_t>(b)].name);
        window->addButton(locale::tr(locale::Id::mixRenameButton), 1, juce::KeyPress(juce::KeyPress::returnKey));
        window->addButton(locale::tr(locale::Id::mixCancel), 0, juce::KeyPress(juce::KeyPress::escapeKey));
        juce::Component::SafePointer<TrackMixerPanel> safe(this);
        window->enterModalState(true, juce::ModalCallbackFunction::create(
            [safe, window, b](int result) {
                if (safe != nullptr && result == 1) safe->renameBus(b, window->getTextEditorContents("name"));
            }), true);
    }

    ProjectController& controller;
    FixedHeapArray<TrackControls, ToneEngine::sessionTracks>& controls;
    std::array<ReturnControls, maxReturns>& returnControls;
    std::array<BusControls, maxBuses>& busControls;

    std::atomic<float>* crossfadePosition{};
    CueOutputControls* outputControls{};
    std::set<std::uint32_t> cueTrackIds;
    std::uint32_t cueScope{};
    std::uint64_t activeHardwareOutputs{};
    std::uint32_t crossfadeScope{};
    juce::String crossfadeGesture;
    int nextCrossfadeGesture{};
    juce::Slider crossfader;
    juce::Label crossfadeLabel, crossfadeA, crossfadeB;
    MasterChannelStrip masterStrip;
    OutputRoutingView routingGraph;
    TrackSidechainView sidechainGraph;
    juce::Viewport routingViewport;
    juce::Viewport sidechainViewport;
    juce::TextButton routingButton, routingModeButton, sidechainButton, hoverMapButton;
    bool simple{};   // REQ-39
    juce::Label hoverMapLabel;
    bool routingShown{}, sidechainsShown{}, routingToggled{};
    std::vector<std::pair<int, std::unique_ptr<ReturnChannelStrip>>> returnStrips;   // (slot, strip), in slot order
    juce::Label help;
    juce::TextButton addBusButton, addReturnButton;
    struct StripViewport final : juce::Viewport {
        std::function<void()> onScrolled;
        void visibleAreaChanged(const juce::Rectangle<int>&) override { if (onScrolled) onScrolled(); }
    };
    StripViewport viewport;
    int stripWidth{minStripWidth};
    bool virtualStrips{};
    int eagerStripLimit{eagerStrips};
    juce::Component content;
    std::vector<std::unique_ptr<MixerChannelStrip>> strips;
    std::vector<bool> shownFolded;   // which strips the last layout folded away
    std::vector<std::pair<int, std::unique_ptr<BusChannelStrip>>> busStrips;   // (slot, strip), in slot order
    std::vector<std::pair<int, std::unique_ptr<VcaChannelStrip>>> vcaStrips;   // (VCA number, strip) for each VCA something follows
};


} // namespace alien
