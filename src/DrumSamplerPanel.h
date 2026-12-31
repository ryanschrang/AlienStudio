#pragma once
#include <juce_gui_basics/juce_gui_basics.h>
#include "AudioImportFormats.h"
#include "DrumKits.h"
#include "DrumSampler.h"
#include "DrumSliceWaveform.h"
#include "SessionCapacity.h"
#include "UiLocale.h"
#include <functional>

namespace alien {
class DrumSamplerPanel final : public juce::Component {
public:
    DrumSamplerPanel() : filter(audio_import::wildcard, "*", "Audio samples"),
        browser(juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles,
            juce::File{}, &filter, nullptr) {
        for (auto* c : std::array<juce::Component*, 21>{&track, &pad, &bankBox, &kit, &load, &clear, &audition, &slice, &autoSlice, &waveform, &sound,
            &route, &status, &browser, &startLabel, &endLabel, &startFrame, &endFrame, &applySlice, &wholeSample, &sourceLength}) addAndMakeVisible(c);
        for (int i = 0; i < 4; ++i) track.addItem("Track " + juce::String(i + 1), i + 1);
        for (int i = 0; i < drumPadCount; ++i) pad.addItem("Pad " + juce::String(i + 1)
            + " / MIDI " + juce::String(drumNoteForPad(i)), i + 1);
        for (int b = 0; b < drumBankCount; ++b) bankBox.addItem("Pads " + juce::String(b * drumBankSize + 1) + " to " + juce::String((b + 1) * drumBankSize), b + 1);
        bankBox.setSelectedId(1, juce::dontSendNotification); bankBox.setName("Drum pad bank");
        bankBox.setTooltip("A kit has 128 pads in eight banks of 16. Pad n plays MIDI note 36 + n - 1, and the last 36 pads wrap to notes 0 to 35.");
        bankBox.onChange = [this] { showBank(bankBox.getSelectedId() - 1); };
        track.setSelectedId(1); pad.setSelectedId(1);
        track.setName("Drum kit track"); pad.setName("Drum pad to load");
        track.onChange = [this] { refresh(); }; pad.onChange = [this] { showBank((pad.getSelectedId() - 1) / drumBankSize); };
        kit.setName("Load drum kit");
        kit.onClick = [this] { if (!editingBusy) showKitMenu(); };
        applyLanguage();
        load.setButtonText("Load selected file"); clear.setButtonText("Clear pad");
        audition.setButtonText("Play pad");
        sound.setButtonText("Pad sound..."); sound.setName("Drum pad sound");
        sound.setTooltip("This pad's level, balance, pitch, reverse, envelope, filter and choke group. Pads in one choke group cut each other off.");
        sound.onClick = [this] { showSoundMenu(); };
        slice.setButtonText("Slice to 8 pads"); slice.setName("Slice sample to 8 pads");
        slice.setTooltip("Split the selected range into equal slices on pads 1 to 8 and clear pads 9 to 16. Later banks and pad sound settings stay. Undo restores the kit.");
        slice.onClick = [this] { if (onSlice) onSlice(track.getSelectedId() - 1, pad.getSelectedId() - 1); };
        autoSlice.setButtonText("Auto slice"); autoSlice.setName("Auto slice sample at attacks");
        autoSlice.setTooltip("Find up to eight slices at attacks in this range (one minute maximum). Replace pads 1 to 16, clearing unused pads. Later banks stay. Undo restores the kit. No useful attacks leaves it unchanged.");
        autoSlice.onClick = [this] { if (!editingBusy && onAutoSlice) onAutoSlice(editingTarget); };
        startLabel.setText("Start frame", juce::dontSendNotification);
        endLabel.setText("End (exclusive)", juce::dontSendNotification);
        startFrame.setName("Slice start frame"); endFrame.setName("Slice end frame");
        startFrame.setInputRestrictions(16); endFrame.setInputRestrictions(16);
        startFrame.setTooltip("First source frame to play, starting at zero.");
        endFrame.setTooltip("First source frame not played; up to the original sample length.");
        applySlice.setButtonText("Apply range"); applySlice.setName("Apply drum slice range");
        wholeSample.setButtonText("Whole sample"); wholeSample.setName("Restore whole drum sample");
        applySlice.onClick = [this] {
            const auto start = startFrame.getText().trim(), end = endFrame.getText().trim();
            if (start.isEmpty() || end.isEmpty() || start.length() > 9 || end.length() > 9
                || !start.containsOnly("0123456789") || !end.containsOnly("0123456789")) {
                setStatus("Enter whole source-frame numbers for Start and End."); return;
            }
            if (end.getIntValue() <= start.getIntValue()) {
                setStatus("Start must be before the exclusive End frame."); return;
            }
            applyRange({start.getIntValue(), end.getIntValue()});
        };
        wholeSample.onClick = [this] { applyRange({}); };
        load.onClick = [this] { if (onLoad && browser.getSelectedFile(0).existsAsFile())
            onLoad(track.getSelectedId() - 1, pad.getSelectedId() - 1, browser.getSelectedFile(0)); };
        clear.onClick = [this] { if (onClear) onClear(track.getSelectedId() - 1, pad.getSelectedId() - 1); };
        audition.setName("Play selected drum pad");
        audition.setTooltip("Press to play the selected pad. Release to end a Gate pad.");
        bindAudition(audition, drumBankSize);
        route.addItem("MIDI input: Live synth", 1);
        for (int i = 0; i < 4; ++i) route.addItem("MIDI input: Drum track " + juce::String(i + 1), i + 2);
        route.setSelectedId(1); route.setName("MIDI drum routing");
        route.onChange = [this] { if (onRoute) onRoute(route.getSelectedId() - 2); };
        for (int i = 0; i < drumBankSize; ++i) {
            auto& button = pads[static_cast<std::size_t>(i)];
            addAndMakeVisible(button);
            button.setName("Audition drum pad " + juce::String(i + 1));
            bindAudition(button, i);
        }
        setStatus("Hold to audition. Gate pads fade out on release or end at the sample boundary. Pads 3/4 start in a choke group.");
        refresh();
    }
    std::function<void(int,int,const juce::File&)> onLoad;
    std::function<void(int,int)> onLoadKit;   // track, index in drum_kits::kits
    void applyLanguage() {
        kit.setButtonText(locale::tr(locale::Id::drumKitButton));
        kit.setTooltip(locale::tr(locale::Id::drumKitButtonTip));
    }
    std::function<void(int,int)> onClear, onHit, onRelease, onSlice;
    std::function<void(int)> onRoute;
    std::function<void(int, int, const DrumPadSettings&)> onPadSound;
    std::function<void(int, int)> onPadPlugins;
    std::function<bool(const DrumSliceTarget&, DrumSlice)> onApplySlice;
    std::function<void(const DrumSliceTarget&)> onAutoSlice;
    void releaseAuditions() {
        for (auto& held : heldAuditions) releaseAudition(held);
    }
    void visibilityChanged() override { if (!isShowing()) releaseAuditions(); }
    void setSliceTargets(const std::array<std::array<DrumSliceTarget, drumPadCount>, maxSessionTracks>& value) { targets = value; refreshSliceEditor(); }
    void setPaths(const std::array<std::array<juce::String, drumPadCount>, maxSessionTracks>& paths,
                  const std::array<std::array<DrumSlice, drumPadCount>, maxSessionTracks>& ranges = {}) { names = paths; slices = ranges; refresh(); }
    void setPadSounds(const std::array<DrumPadBank, maxSessionTracks>& value) { sounds = value; }
    // The menu's choices, as the settings they would make from `current`; also used by tests.
    static DrumPadSettings choose(DrumPadSettings s, int pad, int id) {
        const auto pick = [&](int base, const auto& list, auto& field) { const auto i = id - base; if (i >= 0 && i < static_cast<int>(list.size())) field = static_cast<std::remove_reference_t<decltype(field)>>(list[static_cast<std::size_t>(i)]); };
        if (id == cmdReset) return DrumPadSettings::initial(pad);
        if (id == cmdReverse) s.reverse = !s.reverse;
        if (id == cmdGate) s.gate = !s.gate;
        if (id == cmdKeepLength) s.keepLength = !s.keepLength;
        pick(stretchBase, stretches, s.stretch);
        if (id >= cmdFilter && id <= cmdFilter + 2) s.filter = id - cmdFilter;
        pick(volumeBase, volumes, s.volume); pick(panBase, pans, s.pan); pick(tuneBase, tunes, s.tune); pick(attackBase, attacks, s.attackMs);
        pick(decayBase, decays, s.decayMs); pick(sustainBase, sustains, s.sustain); pick(releaseBase, releases, s.releaseMs);
        if (id >= cutoffBase && id < cutoffBase + static_cast<int>(cutoffs.size())) { s.cutoff = cutoffs[static_cast<std::size_t>(id - cutoffBase)]; if (s.filter == DrumPadSettings::filterOff) s.filter = DrumPadSettings::filterLowPass; }
        if (id >= chokeBase && id <= chokeBase + DrumPadSettings::maxChokeGroup) s.choke = id - chokeBase;
        if (id >= layerBase && id <= layerBase + drumPadCount) s.layerOf = id - layerBase;
        if (id >= sendBase && id < sendBase + DrumPadSettings::sendCount * 10) {
            const auto level = static_cast<std::size_t>((id - sendBase) % 10);
            if (level < sendLevels.size()) s.send[static_cast<std::size_t>((id - sendBase) / 10)] = sendLevels[level];
        }
        if (id >= outputBase && id <= outputBase + DrumPadSettings::maxOutput) s.output = id - outputBase;
        const int insertId = id - insertBase;
        if (insertId >= 0 && insertId < static_cast<int>(drumPadInsertCount) * insertStride) {
            auto& slot = s.inserts[static_cast<std::size_t>(insertId / insertStride)];
            const int choice = insertId % insertStride;
            if (choice == 0) slot = {};
            else if (choice <= insertChoices) {
                const auto effect = static_cast<DrumPadEffect>(1 + (choice - 1) / static_cast<int>(insertAmounts.size()));
                const auto amount = insertAmounts[static_cast<std::size_t>(choice - 1) % insertAmounts.size()];
                slot = {effect, amount};
            }
        }
        if (id >= velMinBase && id < velMinBase + static_cast<int>(velLows.size())) { s.velMin = velLows[static_cast<std::size_t>(id - velMinBase)]; s.velMax = std::max(s.velMax, s.velMin); }
        if (id >= velMaxBase && id < velMaxBase + static_cast<int>(velHighs.size())) { s.velMax = velHighs[static_cast<std::size_t>(id - velMaxBase)]; s.velMin = std::min(s.velMin, s.velMax); }
        return s;
    }
    juce::PopupMenu soundMenu(const DrumPadSettings& s, int padNumber = 0, int ownTrack = 0) const {
        juce::PopupMenu menu, volume, panMenu, tune, attack, decay, sustain, release, filterMenu, cutoff, choke, layer, layerPad, velLow, velHigh;
        const auto fill = [](juce::PopupMenu& m, int base, const auto& list, float now, const juce::String& unit, float scale = 1.0f) {
            for (std::size_t i = 0; i < list.size(); ++i) m.addItem(base + static_cast<int>(i), juce::String(static_cast<float>(list[i]) * scale, 0) + unit, true, static_cast<float>(list[i]) == now);
        };
        fill(volume, volumeBase, volumes, s.volume, "%", 100.0f); fill(tune, tuneBase, tunes, s.tune, " semitones");
        for (std::size_t i = 0; i < pans.size(); ++i) panMenu.addItem(panBase + static_cast<int>(i), pans[i] == 0.0f ? juce::String("Centre") : juce::String(std::abs(pans[i]) * 100.0f, 0) + (pans[i] < 0 ? "% left" : "% right"), true, s.pan == pans[i]);
        fill(attack, attackBase, attacks, s.attackMs, " ms"); fill(decay, decayBase, decays, s.decayMs, " ms"); fill(sustain, sustainBase, sustains, s.sustain, "%", 100.0f);
        fill(release, releaseBase, releases, s.releaseMs, " ms"); fill(cutoff, cutoffBase, cutoffs, s.cutoff, " Hz");
        filterMenu.addItem(cmdFilter, "Off", true, s.filter == 0); filterMenu.addItem(cmdFilter + 1, "Low-pass", true, s.filter == 1); filterMenu.addItem(cmdFilter + 2, "High-pass", true, s.filter == 2);
        filterMenu.addSeparator(); filterMenu.addSubMenu("Cutoff", cutoff);
        choke.addItem(chokeBase, "None", true, s.choke == 0);
        for (int g = 1; g <= DrumPadSettings::maxChokeGroup; ++g) choke.addItem(chokeBase + g, "Group " + juce::String(g), true, s.choke == g);
        layerPad.addItem(layerBase, "Plays on its own key", true, s.layerOf == 0);
        {   // 128 pads, one submenu per bank of 16
            std::array<juce::PopupMenu, drumBankCount> banks;
            for (int q = 1; q <= drumPadCount; ++q) banks[static_cast<std::size_t>((q - 1) / drumBankSize)].addItem(layerBase + q, "Layer of pad " + juce::String(q), q != padNumber, s.layerOf == q);
            for (int b = 0; b < drumBankCount; ++b) layerPad.addSubMenu("Pads " + juce::String(b * drumBankSize + 1) + " to " + juce::String((b + 1) * drumBankSize), banks[static_cast<std::size_t>(b)]);
        }
        for (std::size_t i = 0; i < velLows.size(); ++i) velLow.addItem(velMinBase + static_cast<int>(i), juce::String(velLows[i]), true, s.velMin == velLows[i]);
        for (std::size_t i = 0; i < velHighs.size(); ++i) velHigh.addItem(velMaxBase + static_cast<int>(i), juce::String(velHighs[i]), true, s.velMax == velHighs[i]);
        layer.addSubMenu("Layer of", layerPad); layer.addSubMenu("Plays from velocity", velLow); layer.addSubMenu("Plays up to velocity", velHigh);
        juce::PopupMenu stretchMenu;
        fill(stretchMenu, stretchBase, stretches, s.stretch, "%", 100.0f);
        tune.addSeparator(); tune.addItem(cmdKeepLength, "Keep length when tuning", true, s.keepLength);
        menu.addSubMenu("Level", volume); menu.addSubMenu("Balance", panMenu); menu.addSubMenu("Pitch", tune);
        menu.addSubMenu("Stretch length", stretchMenu);
        menu.addItem(cmdReverse, "Reverse", true, s.reverse);
        menu.addItem(cmdGate, "Gate (fade out when released early)", true, s.gate);
        menu.addSubMenu("Attack", attack); menu.addSubMenu("Decay", decay); menu.addSubMenu("Sustain", sustain); menu.addSubMenu("Release / choke fade-out", release);
        menu.addSubMenu("Filter", filterMenu); menu.addSubMenu("Choke group", choke);
        menu.addSubMenu("Velocity layers / round robin", layer);
        juce::PopupMenu inserts;
        for (std::size_t i = 0; i < s.inserts.size(); ++i) {
            juce::PopupMenu slot;
            const auto& current = s.inserts[i];
            const int base = insertBase + static_cast<int>(i) * insertStride;
            slot.addItem(base, "Off", true, current.effect == DrumPadEffect::off);
            for (std::size_t type = 1; type < insertLabels.size(); ++type) {
                juce::PopupMenu amounts;
                for (std::size_t amount = 0; amount < insertAmounts.size(); ++amount) {
                    const int id = base + 1 + static_cast<int>((type - 1) * insertAmounts.size() + amount);
                    amounts.addItem(id, juce::String(static_cast<int>(insertAmounts[amount])) + "%", true,
                        current.effect == static_cast<DrumPadEffect>(type) && current.amount == insertAmounts[amount]);
                }
                slot.addSubMenu(insertLabels[type], amounts);
            }
            auto label = "Slot " + juce::String(static_cast<int>(i + 1)) + " / " + insertLabels[static_cast<std::size_t>(current.effect)];
            if (current.effect != DrumPadEffect::off) label += " " + juce::String(static_cast<int>(current.amount)) + "%";
            inserts.addSubMenu(label, slot);
        }
        inserts.addSeparator();
        inserts.addItem(cmdPadPlugins, "VST3 effects...", static_cast<bool>(onPadPlugins));
        menu.addSubMenu("Insert FX", inserts);
        {   // sends to the returns, and an output on another track
            juce::PopupMenu sends, outputs;
            for (int k = 0; k < DrumPadSettings::sendCount; ++k) {
                juce::PopupMenu one;
                for (std::size_t i = 0; i < sendLevels.size(); ++i)
                    one.addItem(sendBase + k * 10 + static_cast<int>(i), juce::String(static_cast<int>(sendLevels[i] * 100.0f)) + "%", true, s.send[static_cast<std::size_t>(k)] == sendLevels[i]);
                sends.addSubMenu("Return " + juce::String::charToString(static_cast<juce::juce_wchar>('A' + k)), one);
            }
            outputs.addItem(outputBase, "This track", true, s.output == 0);
            for (int n = 1; n <= std::min(track.getNumItems(), DrumPadSettings::maxOutput); ++n)
                outputs.addItem(outputBase + n, track.getItemText(n - 1), n != ownTrack, s.output == n);
            menu.addSubMenu("Send to return", sends); menu.addSubMenu("Output", outputs);
        }
        menu.addSeparator(); menu.addItem(cmdReset, "Reset pad sound");
        return menu;
    }
    void setTrackNames(const juce::StringArray& labels) {
        const int selection = track.getSelectedId();
        const int inputRoute = route.getSelectedId();
        track.clear(juce::dontSendNotification); route.clear(juce::dontSendNotification);
        route.addItem("MIDI input: Live synth", 1);
        for (int i = 0; i < labels.size(); ++i) { track.addItem(labels[i], i + 1); route.addItem("MIDI input: " + labels[i], i + 2); }
        track.setSelectedId(juce::jlimit(1, labels.size(), selection), juce::dontSendNotification);
        route.setSelectedId(juce::jlimit(1, labels.size() + 1, inputRoute), juce::dontSendNotification);
        refresh();
    }
    void setLiveInput(int destination) { route.setSelectedId(destination+2,juce::dontSendNotification); }
    void setStatus(const juce::String& text) { status.setText(text, juce::dontSendNotification); status.setTooltip(text); }
    void setBusy(bool busy) { editingBusy = busy; kit.setEnabled(!busy); load.setEnabled(!busy); clear.setEnabled(!busy); slice.setEnabled(!busy); updateSliceEnabled(); }
    void resized() override {
        const int w = getWidth();
        track.setBounds(12, 8, 110, 28); pad.setBounds(130, 8, 170, 28);
        sound.setBounds(278, 40, 100, 26); kit.setBounds(386, 40, 100, 26);
        load.setBounds(308, 8, 145, 28); clear.setBounds(461, 8, 95, 28);
        audition.setBounds(564, 8, 95, 28); route.setBounds(667, 8, w - 679, 28);
        slice.setBounds(12, 40, 140, 26); autoSlice.setBounds(160, 40, 110, 26); status.setBounds(494, 40, std::max(0, w - 506), 26);
        startLabel.setBounds(12, 72, 82, 26); startFrame.setBounds(96, 72, 96, 26);
        endLabel.setBounds(202, 72, 120, 26); endFrame.setBounds(324, 72, 96, 26);
        applySlice.setBounds(432, 72, 110, 26); wholeSample.setBounds(550, 72, 125, 26);
        sourceLength.setBounds(683, 72, w - 695, 26);
        browser.setBounds(12, 108, w / 2 - 20, getHeight() - 120);
        auto padArea = juce::Rectangle<int>(w / 2 + 8, 108, std::max(0, w - w / 2 - 20), std::max(0, getHeight() - 120));
        bankBox.setBounds(padArea.removeFromTop(std::min(26, padArea.getHeight())));
        padArea.removeFromTop(std::min(6, padArea.getHeight()));
        waveform.setBounds(padArea.removeFromTop(std::min(96, padArea.getHeight() / 3)));
        padArea.removeFromTop(std::min(10, padArea.getHeight()));
        const int padWidth = padArea.getWidth() / 4;
        const int padRowHeight = std::min(85, padArea.getHeight() / 4);
        for (int i = 0; i < drumBankSize; ++i)
            pads[static_cast<std::size_t>(i)].setBounds(padArea.getX() + (i % 4) * padWidth,
                padArea.getY() + (i / 4) * padRowHeight, std::max(0, padWidth - 6), std::max(0, padRowHeight - 10));
    }
private:
    struct HeldAudition { int track{-1}, pad{-1}; };
    void releaseAudition(HeldAudition& held) {
        const auto previous = held;
        held = {};
        if (previous.track >= 0 && onRelease) onRelease(previous.track, previous.pad);
    }
    void bindAudition(juce::TextButton& button, int slot) {
        // Trigger on press and keep the button down when the pointer drags outside.
        // The release must address the original track and pad even if selection changes.
        button.setTriggeredOnMouseDown(true);
        button.onStateChange = [this, &button, slot] {
            auto& held = heldAuditions[static_cast<std::size_t>(slot)];
            if (!button.isDown()) { releaseAudition(held); return; }
            if (held.track >= 0 || !onHit) return;
            const int t = track.getSelectedId() - 1;
            const int p = slot == drumBankSize ? pad.getSelectedId() - 1 : bankPage * drumBankSize + slot;
            if (t < 0 || p < 0) return;
            held = {t, p};
            if (slot != drumBankSize) {
                pad.setSelectedId(p + 1, juce::dontSendNotification);
                refreshSliceEditor();
            }
            onHit(t, p);
        };
    }
    std::array<HeldAudition, drumBankSize + 1> heldAuditions{};
    static constexpr int cmdReverse = 10, cmdReset = 11, cmdGate = 12, cmdPadPlugins = 13, cmdFilter = 20, volumeBase = 100, panBase = 200, tuneBase = 300, attackBase = 400, decayBase = 500,
                         sustainBase = 600, releaseBase = 700, cutoffBase = 800, chokeBase = 900, layerBase = 2000, velMinBase = 1100, velMaxBase = 1200, sendBase = 3000, outputBase = 3200;
    static constexpr int insertBase = 4000, insertStride = 16;
    static constexpr int cmdKeepLength = 14, stretchBase = 5000;
    static constexpr std::array<float, 5> stretches{0.5f, 0.75f, 1.0f, 1.5f, 2.0f};
    static constexpr std::array<std::uint8_t, 4> insertAmounts{25, 50, 75, 100};
    static constexpr std::array insertLabels{"Off", "Saturation", "Bit Crusher", "Mono Blend"};
    static constexpr int insertChoices = static_cast<int>((insertLabels.size() - 1) * insertAmounts.size());
    static_assert(insertChoices < insertStride);
    static constexpr std::array<float, 5> sendLevels{0.0f, 0.25f, 0.5f, 0.75f, 1.0f};
    static constexpr std::array<int, 8> velLows{1, 16, 32, 48, 64, 80, 96, 112}, velHighs{15, 31, 47, 63, 79, 95, 111, 127};
    static constexpr std::array<float, 8> volumes{0.0f, 0.25f, 0.5f, 0.75f, 1.0f, 1.25f, 1.5f, 2.0f};
    static constexpr std::array<float, 5> pans{-1.0f, -0.5f, 0.0f, 0.5f, 1.0f};
    static constexpr std::array<float, 9> tunes{-12.0f, -7.0f, -5.0f, -2.0f, 0.0f, 2.0f, 5.0f, 7.0f, 12.0f};
    static constexpr std::array<float, 7> attacks{0.0f, 2.0f, 5.0f, 10.0f, 50.0f, 200.0f, 500.0f};
    static constexpr std::array<float, 6> decays{50.0f, 100.0f, 200.0f, 500.0f, 1000.0f, 2000.0f};
    static constexpr std::array<float, 5> sustains{0.0f, 0.25f, 0.5f, 0.75f, 1.0f};
    static constexpr std::array<float, 5> releases{0.0f, 5.0f, 20.0f, 50.0f, 200.0f};
    static constexpr std::array<float, 8> cutoffs{100.0f, 250.0f, 500.0f, 1000.0f, 2500.0f, 5000.0f, 10000.0f, 20000.0f};
    void showKitMenu() {
        juce::PopupMenu menu;
        for (std::size_t i = 0; i < drum_kits::kits.size(); ++i) menu.addItem(static_cast<int>(i) + 1, locale::tr(drum_kits::kits[i].name));
        const int t = std::max(0, track.getSelectedId() - 1);
        menu.showMenuAsync(juce::PopupMenu::Options().withTargetComponent(&kit), [safe = juce::Component::SafePointer<DrumSamplerPanel>(this), t](int id) {
            if (id > 0 && safe != nullptr && !safe->editingBusy && safe->onLoadKit) safe->onLoadKit(t, id - 1);
        });
    }
    void showSoundMenu() {
        const int t = std::max(0, track.getSelectedId() - 1), p = std::max(0, pad.getSelectedId() - 1);
        if (editingBusy) return;
        soundMenu(sounds[static_cast<std::size_t>(t)][static_cast<std::size_t>(p)], p + 1, t + 1).showMenuAsync(juce::PopupMenu::Options().withTargetComponent(&sound),
            [this, t, p](int id) {
                if (id == 0) return;
                if (id == cmdPadPlugins) { if (onPadPlugins) onPadPlugins(t, p); return; }
                const auto next = choose(sounds[static_cast<std::size_t>(t)][static_cast<std::size_t>(p)], p, id);
                if (onPadSound) onPadSound(t, p, next);
            });
    }
    void updateSliceEnabled() {
        const bool enabled = !editingBusy && editingTarget.asset && !editingTarget.frozen && !editingTarget.asset->streamed();
        for (auto* c : std::array<juce::Component*, 4>{&startFrame, &endFrame, &applySlice, &wholeSample}) c->setEnabled(enabled);
        autoSlice.setEnabled(enabled);
    }
    void refreshSliceEditor() {
        const auto t = static_cast<std::size_t>(std::max(0, track.getSelectedId() - 1));
        const auto p = static_cast<std::size_t>(std::max(0, pad.getSelectedId() - 1));
        const auto& next = targets[t][p]; const auto range = slices[t][p];
        if (!hasShownTarget || next != editingTarget || range != shownRange) {
            editingTarget = next; shownRange = range; hasShownTarget = true;
            waveform.setAsset(next.asset);
            const auto asset = next.asset;
            const auto source = asset && asset->sliceSource ? asset->sliceSource : asset;
            const int frames = source ? static_cast<int>(source->frames) : 0;
            startFrame.setText(juce::String(range.start), false);
            endFrame.setText(juce::String(range.whole() ? frames : range.end), false);
            sourceLength.setText(source ? "Source: " + juce::String(frames) + " frames" : "Source offline or empty", juce::dontSendNotification);
        }
        updateSliceEnabled();
    }
    void applyRange(DrumSlice range) {
        if (editingBusy || !editingTarget.asset || editingTarget.frozen) return;
        const auto target = editingTarget;
        if (!onApplySlice || !onApplySlice(target, range))
            setStatus("Slice unchanged. Check Start < End within the source, or refresh if the sample changed.");
    }
    void refresh() {
        const auto t = static_cast<std::size_t>(std::max(0, track.getSelectedId() - 1));
        for (int slot = 0; slot < drumBankSize; ++slot) {
            const int i = bankPage * drumBankSize + slot;
            const auto& path = names[t][static_cast<std::size_t>(i)];
            auto& button = pads[static_cast<std::size_t>(slot)];
            const auto title = "Pad " + juce::String(i + 1) + " / " + juce::String(drumNoteForPad(i));
            const auto file = path.isEmpty() ? juce::String("Empty") : juce::File(path).getFileName();
            const auto range = slices[t][i];
            button.setButtonText(title + "\n" + file);
            button.setTooltip(title + "\n" + file
                + (range.whole() ? juce::String{} : "\nFrames " + juce::String(range.start) + "-" + juce::String(range.end)));
        }
        refreshSliceEditor();
    }
    juce::WildcardFileFilter filter;
    juce::FileBrowserComponent browser;
    void showBank(int page) {
        bankPage = juce::jlimit(0, drumBankCount - 1, page);
        bankBox.setSelectedId(bankPage + 1, juce::dontSendNotification);
        const int selected = pad.getSelectedId() - 1;
        if (selected < 0 || selected / drumBankSize != bankPage)
            pad.setSelectedId(bankPage * drumBankSize + 1, juce::dontSendNotification);
        refresh();
    }
    int bankPage{};
    juce::ComboBox track, pad, route, bankBox;
    juce::TextButton load, clear, audition, slice, autoSlice, sound, kit;
    juce::Label status, startLabel, endLabel, sourceLength;
    juce::TextEditor startFrame, endFrame;
    juce::TextButton applySlice, wholeSample;
    DrumSliceWaveform waveform;
    std::array<std::array<DrumSliceTarget, drumPadCount>, maxSessionTracks> targets{};
    DrumSliceTarget editingTarget;
    DrumSlice shownRange;
    bool hasShownTarget{}, editingBusy{};
    std::array<juce::TextButton, drumBankSize> pads;
    std::array<std::array<juce::String, drumPadCount>, maxSessionTracks> names{};
    std::array<std::array<DrumSlice, drumPadCount>, maxSessionTracks> slices{};
    std::array<DrumPadBank, maxSessionTracks> sounds{};
};
} // namespace alien
