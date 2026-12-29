#pragma once
#include "presets/StockPresets.h"
#include "PatcherView.h"
#include "MasteringTargets.h"
#include "MasteringSettings.h"
#include "SpectrumView.h"
#include <charconv>
#include <cmath>
#include "PluginBrowser.h"
#include "PluginLibraryView.h"
#include "DeviceCommands.h"
#include "PluginState.h"
#include "UiLocale.h"
#include "SessionCapacity.h"
#include "StockEffects.h"
#include <juce_audio_processors/juce_audio_processors.h>
#include <juce_gui_basics/juce_gui_basics.h>
#include <array>
#include <functional>
#include <vector>

namespace alien {
// What the Scan menu can ask for.
enum class ScanCommand { standardFolders, folder, singleFile, retryFailed, rescanAll, openScanLog, openProblemLog, recheckBlocked, togglePreflight, toggleSandbox, toggleSandboxInstruments,
                         toggleStartupScan };

class PluginPanel final : public juce::Component {
public:
    // Choice ids: stock effects are stockBase + catalog index; scanned VST3 plugins are index + 1.
    static constexpr int stockBase = PluginBrowser::stockBase;
    PluginPanel() {
        for (auto* c:std::array<juce::Component*,17>{&target,&browser,&slot,&liveInput,&scan,&cancelScan,&addInstrument,&addEffect,&open,&bypass,&sidechain,&impulse,&up,&down,&remove,&rename,&status}) addAndMakeVisible(c);
        impulse.setVisible(false);
        cancelScan.setVisible(false);
        // Instrument racks part 2 (T2-02): add the chosen instrument as a layer on the track, and set a layer's keys and level.
        addAndMakeVisible(addMidiEffect); addMidiEffect.setName("Use as MIDI effect");
        addMidiEffect.onClick=[this]{if(onAddMidiEffect)onAddMidiEffect(browser.selectedChoice());};
        addAndMakeVisible(addLayer); addLayer.setName("Add instrument layer");
        addLayer.onClick=[this]{if(onAddLayer)onAddLayer(browser.selectedChoice());};
        addChildComponent(layerKeys); layerKeys.setName("Layer keys and level");
        layerKeys.onClick=[this]{editLayer();};
        addAndMakeVisible(presets); presets.setName("Plugin presets");
        presets.onClick=[this]{if(onPresets && slot.getSelectedId()>0 && selectedLayer()<0)onPresets(slot.getSelectedId()-2);};
        // RACK-01: save the shown rack's effects and macros to a file, or load one in their place.
        addAndMakeVisible(rackPreset); rackPreset.setName("FX rack preset");
        rackPreset.onClick=[this]{if(onRackPreset)onRackPreset();};
        // T2-02: keep the macros' values as named variations, recall one, or randomize the macros that move something.
        addAndMakeVisible(macroVariations); macroVariations.setName("Macro variations");
        macroVariations.onClick=[this]{if(onMacroVariations)onMacroVariations();};
        // Parallel effect chains (ROADMAP 6.3): split the FX slots into chains that all hear the rack's input and sum.
        addAndMakeVisible(parallel); parallel.setName("Parallel effect chains");
        parallel.onClick=[this]{showParallelMenu();};
        // T2-03: offered only while Master FX is the destination.
        addChildComponent(mastering); mastering.setName("Add mastering chain");
        mastering.onClick=[this]{if(onMasteringChain)onMasteringChain();};
        addChildComponent(assistant); assistant.setName("Analyse and master");
        assistant.onClick=[this]{if(onMasteringAssistant)onMasteringAssistant();};
        // T2-03: the Master output's loudness while it plays, on Master FX.
        addChildComponent(loudness); loudness.setName("Master loudness");
        addChildComponent(resetLoudness); resetLoudness.setName("Reset loudness");
        resetLoudness.onClick=[this]{if(onResetLoudness)onResetLoudness();};
        addChildComponent(spectrumDisplay);
        addChildComponent(stereo); stereo.setName("Master stereo");
        setStereo(StereoValues{});
        setLoudness(LiveLoudnessValues{});
        // T2-03: a reference track to compare the mix with, offered on Master FX. Kept for the session.
        addChildComponent(reference); reference.setName("Reference track");
        reference.onClick=[this]{if(onReferenceMenu)onReferenceMenu();};
        addChildComponent(hearReference); hearReference.setName("Hear reference");
        hearReference.setClickingTogglesState(true);
        hearReference.onClick=[this]{if(onReferenceListen)onReferenceListen(hearReference.getToggleState());};
        // T2-03: hear the mix before Master FX at the loudness after them, to judge the chain's sound, not its level.
        addChildComponent(compareMaster); compareMaster.setName("Compare without Master FX");
        compareMaster.setClickingTogglesState(true);
        compareMaster.onClick=[this]{if(onCompareMaster)onCompareMaster(compareMaster.getToggleState());};
        // The assistant's target (T2-03): a loudness and balance for the kind of music. Saved with the project.
        addChildComponent(masteringTarget); masteringTarget.setName("Mastering target");
        for(std::size_t i=0;i<alien::mastering::targets.size();++i){
            const auto& t=alien::mastering::targets[i];
            masteringTarget.addItem(juce::String(t.name)+" ("+juce::String(t.lufs,0)+" LUFS)",static_cast<int>(i)+1);
        }
        masteringTarget.addItem(locale::tr(locale::Id::plgCustomLoudness), editMasteringTargetId);
        // T2-03: the reference track's own loudness and balance, offered once a reference is loaded.
        masteringTarget.addItem(alien::mastering::referenceTargetName, referenceMasteringTargetId);
        masteringTarget.setItemEnabled(referenceMasteringTargetId, false);
        masteringTarget.onChange = [this] {
            const int selected = masteringTarget.getSelectedId();
            if (selected == editMasteringTargetId) {
                masteringTarget.setSelectedId(selectedMasteringTargetId, juce::dontSendNotification);
                editMasteringLoudness();
            } else if (selected > 0) {
                selectedMasteringTargetId = selected;
                auto next = masteringSettings;
                next.target = selected == customMasteringTargetId ? alien::mastering::Settings::customTarget
                    : selected == referenceMasteringTargetId ? alien::mastering::Settings::referenceTrackTarget : selected - 1;
                changeMasteringSettings(next);
                if (onMasteringTargetChanged) onMasteringTargetChanged();
            }
        };
        masteringTarget.setSelectedId(1,juce::dontSendNotification);
        addChildComponent(strengthChoice); strengthChoice.setName("Assistant strength");
        for(std::size_t i=0;i<alien::mastering::strengths.size();++i)
            strengthChoice.addItem(say(locale::Id::plgStrength,alien::mastering::strengths[i].name),static_cast<int>(i)+1);
        strengthChoice.setSelectedId(alien::mastering::defaultStrength+1,juce::dontSendNotification);
        strengthChoice.onChange=[this]{auto next=masteringSettings;next.strength=juce::jmax(0,strengthChoice.getSelectedId()-1);changeMasteringSettings(next);};
        addChildComponent(characterChoice); characterChoice.setName("Compressor character");
        characterChoice.onChange=[this]{auto next=masteringSettings;next.character=juce::jmax(0,characterChoice.getSelectedId()-1);changeMasteringSettings(next);};
        for(std::size_t i=0;i<alien::mastering::chainPresets.size();++i)
            characterChoice.addItem(say(locale::Id::plgCompressor,alien::mastering::chainPresets[i].name),static_cast<int>(i)+1);
        characterChoice.setSelectedId(1,juce::dontSendNotification);
        
        rename.setName("Rename plug-in"); 
        target.setName("Plugin destination track, return or master"); slot.setName("Instrument or FX slot");
        liveInput.setName("Live MIDI destination");
        liveInput.onChange=[this]{
            const int id=liveInput.getSelectedId();
            if(id>=liveRackBase){if(onLiveRackInput)onLiveRackInput(id-liveRackBase);}
            else if(onLiveInput)onLiveInput(id-2);
        };
        target.onChange=[this]{updateAddButtons();resized();if(onTarget)onTarget(target.getSelectedId()-1);};
        scan.onClick=[this]{showScanMenu();}; cancelScan.onClick=[this]{if(onCancelScan)onCancelScan();};
        // PLUGMAN-01: the Plugin Library covers the rest of the panel while it is open.
        addAndMakeVisible(libraryButton); libraryButton.setName("Plugin library");
        libraryButton.setClickingTogglesState(false);
        libraryButton.onClick=[this]{showLibrary(!libraryMode);};
        addChildComponent(library);
        addInstrument.onClick=[this]{if(onAdd)onAdd(true,browser.selectedChoice());};
        // With a layer or one of its FX selected, Add FX adds to that layer's own chain (part 3).
        addEffect.onClick=[this]{
            if(const int layer=selectedLayerGroup();layer>=0){if(onAddLayerEffect)onAddLayerEffect(layer,browser.selectedChoice());return;}
            if(onAdd)onAdd(false,browser.selectedChoice());
        };
        // Double-click or Enter in the browser adds the row where it belongs, if the destination takes it.
        browser.onChoose=[this](int choice,bool instrument){
            if(!(instrument?addInstrument:addEffect).isEnabled()){
                const auto* chosen=browser.selected();
                setStatus(chosen!=nullptr && chosen->blocked?say(locale::Id::plgBlockedPick,chosen->name)
                         :locale::tr(locale::Id::plgFxOnly));
                return;
            }
            if(const int layer=selectedLayerGroup();!instrument && layer>=0){if(onAddLayerEffect)onAddLayerEffect(layer,choice);return;}
            if(onAdd)onAdd(instrument,choice);
        };
        browser.onSelectionChanged=[this]{updateAddButtons();};
        open.onClick=[this]{action(0);}; bypass.onClick=[this]{action(1);}; remove.onClick=[this]{action(2);}; up.onClick=[this]{action(3);}; down.onClick=[this]{action(4);}; rename.onClick=[this]{action(5);};
        sidechain.setName("Sidechain source");
        sidechain.onClick=[this]{showSidechainMenu();};
        impulse.onClick=[this]{showImpulseMenu();};
        slot.onChange=[this]{updateSidechainButton();updateAddButtons();};
        addAndMakeVisible(wetMix); addAndMakeVisible(wetLabel);
        addAndMakeVisible(instrumentOutputs);
        instrumentOutputs.setName("Instrument auxiliary outputs");
        instrumentOutputs.onClick = [this] { if (onInstrumentOutputs) onInstrumentOutputs(instrumentOutputs); };
        status.setName("Plugin status");
        wetMix.setName("Host dry wet mix");
        wetMix.setSliderStyle(juce::Slider::RotaryHorizontalVerticalDrag);
        wetMix.setTextBoxStyle(juce::Slider::TextBoxRight, false, 52, 24);
        wetMix.setRange(0.0, 100.0, 1.0);
        wetMix.setTextValueSuffix("%");
        wetMix.setDoubleClickReturnValue(true, 100.0);
        wetMix.onDragStart = [this] { mixDragging = true; };
        wetMix.onDragEnd = [this] { mixDragging = false; sendWetMix(true); };
        wetMix.onValueChange = [this] { sendWetMix(!mixDragging); };
        // RACK-01: the rack's eight macros. A knob moves the parameters mapped to it; its name opens its menu.
        for(int m=0;m<rackMacroCount;++m){
            auto& knob=macroKnobs[static_cast<std::size_t>(m)]; auto& label=macroNames[static_cast<std::size_t>(m)];
            addAndMakeVisible(knob); addAndMakeVisible(label);
            knob.setSliderStyle(juce::Slider::RotaryHorizontalVerticalDrag); knob.setTextBoxStyle(juce::Slider::TextBoxBelow,false,52,16);
            knob.setRange(0,100,0.1); knob.setNumDecimalPlacesToDisplay(0); knob.setTextValueSuffix(" %");
            knob.setName("Macro "+juce::String(m+1));
            knob.onDragStart=[this,m]{macroGesture="macro-drag-"+juce::String(++nextMacroGesture)+"-"+juce::String(m);};
            knob.onValueChange=[this,m]{if(onMacroValue)onMacroValue(m,macroKnobs[static_cast<std::size_t>(m)].getValue()/100.0,macroGesture);};
            knob.onDragEnd=[this]{macroGesture.clear();};
            label.onClick=[this,m]{if(onMacroMenu)onMacroMenu(m);};
        }
        applyLanguage();
        setStatus(locale::tr(locale::Id::plgIntro));
    }
    // T1-11: the panel's own wordings. The rows of the target and slot lists and the meters are rewritten by their
    // next refresh, so MainComponent refreshes the rack after calling this.
    void applyLanguage() {
        // The first status line, if it is still the one showing.
        if (status.getText() == locale::english(locale::Id::plgIntro) || status.getText() == juce::String::fromUTF8(locale::spanish(locale::Id::plgIntro)))
            setStatus(locale::tr(locale::Id::plgIntro));
        addMidiEffect.setButtonText(locale::tr(locale::Id::plgMidiEffect));
        addLayer.setButtonText(locale::tr(locale::Id::plgAddLayer));
        layerKeys.setButtonText(locale::tr(locale::Id::plgLayerKeys));
        presets.setButtonText(locale::tr(locale::Id::plgPresets));
        rackPreset.setButtonText(locale::tr(locale::Id::plgRackPreset));
        macroVariations.setButtonText(locale::tr(locale::Id::plgVariations));
        parallel.setButtonText(locale::tr(locale::Id::plgChains));
        mastering.setButtonText(locale::tr(locale::Id::plgMasteringChain));
        assistant.setButtonText(locale::tr(locale::Id::plgAssistant));
        resetLoudness.setButtonText(locale::tr(locale::Id::plgReset));
        reference.setButtonText(locale::tr(locale::Id::plgReference));
        hearReference.setButtonText(locale::tr(locale::Id::plgHearReference));
        compareMaster.setButtonText(locale::tr(locale::Id::plgCompare));
        scan.setButtonText(locale::tr(locale::Id::plgScan));
        cancelScan.setButtonText(locale::tr(locale::Id::plgCancelScan));
        addInstrument.setButtonText(locale::tr(locale::Id::plgUseInstrument));
        addEffect.setButtonText(locale::tr(locale::Id::plgAddFx));
        open.setButtonText(locale::tr(locale::Id::plgOpenEditor));
        bypass.setButtonText(locale::tr(locale::Id::plgBypass));
        rename.setButtonText(locale::tr(locale::Id::plgRename));
        up.setButtonText(locale::tr(locale::Id::plgMoveUp));
        down.setButtonText(locale::tr(locale::Id::plgMoveDown));
        remove.setButtonText(locale::tr(locale::Id::plgRemove));
        libraryButton.setButtonText(locale::tr(locale::Id::plgLibrary));
        addMidiEffect.setTooltip(locale::tr(locale::Id::plgMidiEffectTip));
        addLayer.setTooltip(locale::tr(locale::Id::plgAddLayerTip));
        layerKeys.setTooltip(locale::tr(locale::Id::plgLayerKeysTip));
        updatePresetsTooltip();
        rackPreset.setTooltip(locale::tr(locale::Id::plgRackPresetTip));
        macroVariations.setTooltip(locale::tr(locale::Id::plgVariationsTip));
        parallel.setTooltip(locale::tr(locale::Id::plgChainsTip));
        mastering.setTooltip(locale::tr(locale::Id::plgMasteringChainTip));
        assistant.setTooltip(locale::tr(locale::Id::plgAssistantTip));
        resetLoudness.setTooltip(locale::tr(locale::Id::plgResetTip));
        reference.setTooltip(locale::tr(locale::Id::plgReferenceTip));
        hearReference.setTooltip(locale::tr(locale::Id::plgHearReferenceTip));
        compareMaster.setTooltip(locale::tr(locale::Id::plgCompareTip));
        rename.setTooltip(locale::tr(locale::Id::plgRenameTip));
        liveInput.setTooltip(locale::tr(locale::Id::plgLiveInputTip));
        libraryButton.setTooltip(locale::tr(locale::Id::plgLibraryTip));
        wetMix.setTooltip(locale::tr(locale::Id::plgWetTip));
        instrumentOutputs.setTooltip(locale::tr(locale::Id::plgOutputsTip));
        sidechain.setTooltip(locale::tr(locale::Id::plgSidechainTip));
        characterChoice.setTooltip(locale::tr(locale::Id::plgCharacterTip));
        strengthChoice.setTooltip(locale::tr(locale::Id::plgStrengthTip));
        masteringTarget.setTooltip(locale::tr(locale::Id::plgTargetTip));
        loudness.setTooltip(locale::tr(locale::Id::plgLoudnessTip));
        stereo.setTooltip(locale::tr(locale::Id::plgStereoTip));
        sidechain.setButtonText(locale::tr(locale::Id::plgSidechain));
        impulse.setButtonText(locale::tr(locale::Id::plgImpulse));
        instrumentOutputs.setButtonText(locale::tr(locale::Id::plgOutputs));
        wetLabel.setText(locale::tr(locale::Id::plgDryWet), juce::dontSendNotification);
        masteringTarget.changeItemText(editMasteringTargetId, locale::tr(locale::Id::plgCustomLoudness));
        for(std::size_t i=0;i<alien::mastering::strengths.size();++i) strengthChoice.changeItemText(static_cast<int>(i)+1,say(locale::Id::plgStrength,alien::mastering::strengths[i].name));
        for(std::size_t i=0;i<alien::mastering::chainPresets.size();++i) characterChoice.changeItemText(static_cast<int>(i)+1,say(locale::Id::plgCompressor,alien::mastering::chainPresets[i].name));
    }
    // A catalogue wording with %1, %2 and %3 filled in.
    static juce::String say(locale::Id id, const juce::String& a = {}, const juce::String& b = {}, const juce::String& c = {}) {
        return locale::tr(id).replace("%1", a).replace("%2", b).replace("%3", c);
    }
    std::function<void(ScanCommand)> onScanCommand;
    std::function<void()> onCancelScan;
    std::function<void()> onLibraryOpened;   // the Plugin Library was opened: fill it
    // The text to show beside a slot that has a problem (for example "FAILED - switched off"); empty when it is fine.
    // Arguments: destination (a track index, maxSessionTracks for Master FX, or a return's rack index after it) and slot (-1 instrument, 0.. FX).
    std::function<juce::String(int,int)> health;
    std::function<void(int)> onTarget;
    std::function<void(int)> onLiveInput;       // a track index, or -1 for the standalone synth
    std::function<void(int)> onLiveRackInput;   // a Channel Rack channel whose plugin instrument plays live (T1-09)
    static constexpr int liveRackBase=1000;     // destination ids of rack channels (plus the channel)
    // `rackChannels` are the rack channels played by a plugin instrument, with their names; `selectedRack` wins over
    // `selected` when it is one of them.
    void refreshLiveInput(const juce::StringArray& names, int selected,
                          const std::vector<std::pair<int,juce::String>>& rackChannels={}, int selectedRack=-1) {
        liveInput.clear(juce::dontSendNotification);
        liveInput.addItem(locale::tr(locale::Id::plgLiveSynth),1);
        for(int i=0;i<names.size();++i) liveInput.addItem(say(locale::Id::plgLiveTrack,names[i]),i+2);
        bool rackChosen=false;
        for(const auto& [channel,name]:rackChannels) {
            liveInput.addItem(say(locale::Id::plgLiveRack,juce::String(channel+1),name),liveRackBase+channel);
            rackChosen=rackChosen||channel==selectedRack;
        }
        liveInput.setSelectedId(rackChosen?liveRackBase+selectedRack:selected>=0 && selected<names.size()?selected+2:1,juce::dontSendNotification);
    }
    std::function<void(bool,int)> onAdd;
    // Instrument layers (T2-02): add the browser's choice as a layer; remove a layer; set a layer's keys and level
    // (layer, lowest key, highest key, level 0 to 4).
    std::function<void(int)> onAddLayer;
    std::function<void(int)> onAddMidiEffect;
    static constexpr int midiEffectId = 40;
    std::function<void(int)> onRemoveLayer;
    // A layer's keys, level and velocities as the Layer keys dialog sets them.
    struct LayerEdit { int lowKey{0}, highKey{127}; double gain{1.0}; int lowVelocity{1}, highVelocity{127}, transpose{0}; bool operator==(const LayerEdit&) const = default; };
    std::function<void(int,const LayerEdit&)> onLayerSettings;
    // A layer's own FX (part 3): add the browser's choice to layer `l`; remove FX `e` of layer `l`.
    std::function<void(int,int)> onAddLayerEffect;
    std::function<void(int,int)> onRemoveLayerEffect;
    // Tests replace the dialog: they get the layer, its keys and level, and what to call with new ones.
    std::function<void(int,const InstrumentLayer&,std::function<void(const LayerEdit&)>)> layerPrompt;
    // The open editor is asked for layer `l` as slot layerSlot + l (PluginRuntime::layerSlotBase).
    // A layer's FX `e` is opened as slot layerEffectSlot + l * maxLayerEffects + e (PluginRuntime::layerEffectSlotBase).
    static constexpr int layerSlot = 8, layerIdBase = 50, layerEffectSlot = 11, layerEffectIdBase = 60;
    // The layer the slot list has selected, or -1.
    int selectedLayer() const { const int id=slot.getSelectedId(); return id>=layerIdBase && id<layerIdBase+maxInstrumentLayers ? id-layerIdBase : -1; }
    // The layer and effect of a selected layer FX row, or {-1, -1}.
    std::pair<int,int> selectedLayerEffect() const {
        const int id=slot.getSelectedId()-layerEffectIdBase;
        return id>=0 && id<maxInstrumentLayers*maxLayerEffects ? std::pair<int,int>{id/maxLayerEffects,id%maxLayerEffects} : std::pair<int,int>{-1,-1};
    }
    // The layer a selected layer row or layer FX row belongs to, or -1.
    int selectedLayerGroup() const { const int layer=selectedLayer(); return layer>=0 ? layer : selectedLayerEffect().first; }
    juce::Button& addLayerButton() noexcept { return addLayer; }
    juce::Button& layerKeysButton() noexcept { return layerKeys; }
    juce::ComboBox& slotList() noexcept { return slot; }
    // A layer's row: its number, keys, level and plugin.
    static juce::String layerKeyName(int key) { return juce::MidiMessage::getMidiNoteName(key,true,true,3)+" ("+juce::String(key)+")"; }
    // Parallel effect chains: the rack's chain count, selector and each chain's level, pan and mute, and the chain an FX slot is in.
    std::function<void(int,bool,double,int)> onParallelRack;     // chains (0 = serial), selector on, selector 0 to 1, split (0 none, 1 mid/side, 2 frequency)
    std::function<void(int,int,int,double)> onPatcher;   // PARITY-37: op (0 off, 1 on, 2 connect, 3 disconnect), from, to (-1 input, -2 output), level 0 to 4
    std::function<void(int,double,double,bool,double)> onParallelChain;   // chain, level 0 to 4, pan -1 to 1, mute, crossover Hz (0 = unchanged default)
    std::function<void(juce::Component&)> onInstrumentOutputs;
    std::function<void(int,int,std::uint64_t,float,bool)> onEffectMix;
    std::function<void(int,int)> onEffectChain;              // FX slot, chain
    std::function<void(int)> onPostFader;                    // how many of the last FX run after the fader (REQ-27)
    juce::Button& parallelButton() noexcept { return parallel; }
    static constexpr std::array<double,8> crossoverHz{100.0,200.0,400.0,800.0,1600.0,3200.0,6400.0,12000.0};
    juce::String chainName(int chain) const { if(parallelRack.midSide&&chain<2)return chain==0?locale::tr(locale::Id::plgMid):locale::tr(locale::Id::plgSide);
        if(parallelRack.freqSplit){ using I=locale::Id; static constexpr I names[3][4]{{I::plgLow,I::plgHigh,I::plgHigh,I::plgHigh},{I::plgLow,I::plgMid,I::plgHigh,I::plgHigh},{I::plgLow,I::plgLowMid,I::plgHighMid,I::plgHigh}}; return locale::tr(names[std::clamp(parallelRack.chains,2,4)-2][std::clamp(chain,0,3)]); } return juce::String::charToString(static_cast<juce::juce_wchar>('A' + chain)); }
    static constexpr std::array<double,7> chainLevelsDb{-12.0, -6.0, -3.0, 0.0, 3.0, 6.0, 12.0};
    static constexpr std::array<double,5> chainPans{-1.0, -0.5, 0.0, 0.5, 1.0};
    // Menu choice ids: 1 to 4 set 1 (serial) to 4 chains; 10 switches the selector, 11 to 15 put it at 0 to 100%; 20 + c moves the
    // selected FX to chain c; 100 * (c + 1) + 0 to 6 sets chain c's level in dB (above), + 10 to 14 its pan, + 20 mutes it.
    // PARITY-37: the Patcher's items. 50 turns it on or off; 10000 + (from + 1) * 20 + (to + 2) connects or disconnects two
    // nodes (from -1 = input, to -2 = output); 20000 + edge * 10 + k sets an edge's level (k < 7) or removes it (k = 9).
    static juce::String patchNodeName(int node){ return node==patcher::inputNode?locale::tr(locale::Id::plgInput):node==patcher::outputNode?locale::tr(locale::Id::plgOutput):"FX "+juce::String(node+1); }
    juce::PopupMenu patcherMenu() const {
        juce::PopupMenu menu;
        const auto& g=parallelRack.patch;
        const int fx=static_cast<int>(effectChains.size());
        menu.addItem(50,g.on?locale::tr(locale::Id::plgPatcherOn):locale::tr(locale::Id::plgPatcherOff),true,g.on);
        if(!g.on)return menu;
        menu.addItem(51,locale::tr(locale::Id::plgPatcherShow));
        menu.addSeparator();
        for(int from=patcher::inputNode;from<fx;++from){
            juce::PopupMenu to;
            for(int target=0;target<=fx;++target){
                const int node=target==fx?patcher::outputNode:target;
                if(node==from)continue;
                to.addItem(10000+(from+1)*20+(node+2),patchNodeName(node),true,g.find(from,node)>=0);
            }
            menu.addSubMenu(say(locale::Id::plgPatchTo,patchNodeName(from)),to);
        }
        if(g.count>0)menu.addSeparator();
        for(int i=0;i<g.count;++i){
            const auto& e=g.edges[static_cast<std::size_t>(i)];
            juce::PopupMenu edge;
            for(int k=0;k<7;++k)edge.addItem(20000+i*10+k,(chainLevelsDb[static_cast<std::size_t>(k)]>0?"+":"")+juce::String(chainLevelsDb[static_cast<std::size_t>(k)],0)+" dB",true,
                                             std::abs(e.gain-static_cast<float>(std::pow(10.0,chainLevelsDb[static_cast<std::size_t>(k)]/20.0)))<0.01f);
            edge.addSeparator();
            edge.addItem(20000+i*10+9,locale::tr(locale::Id::plgRemove));
            menu.addSubMenu(patchNodeName(e.from)+" > "+patchNodeName(e.to),edge);
        }
        return menu;
    }
    juce::PopupMenu parallelMenu() const {
        juce::PopupMenu menu;
        const auto& p=parallelRack;
        if(p.patch.on)return patcherMenu();
        menu.addItem(1,locale::tr(locale::Id::plgSeries),true,!p.active());
        for(int n=2;n<=maxParallelChains;++n)menu.addItem(n,say(locale::Id::plgNChains,juce::String(n)),true,p.chains==n&&!p.midSide&&!p.freqSplit);
        menu.addItem(40,locale::tr(locale::Id::plgMidSide),true,p.midSide);
        for(int n=2;n<=maxParallelChains;++n)menu.addItem(39+n,say(locale::Id::plgSplit,juce::String(n)),true,p.freqSplit&&p.chains==n);
        if(!p.active()){
            const int fx=selectedEffect();
            menu.addSeparator();
            menu.addSubMenu("Patcher",patcherMenu());
            if(!shownTrack)return menu;
            if(fx>=0||shownPostFader>0)menu.addSeparator();
            if(fx>=0)menu.addItem(30,say(locale::Id::plgPostFrom,juce::String(fx+1)),true,fx==static_cast<int>(effectChains.size())-shownPostFader);
            if(shownPostFader>0)menu.addItem(31,locale::tr(locale::Id::plgAllPre));
            return menu;
        }
        menu.addSeparator();
        if(!p.midSide&&!p.freqSplit)menu.addItem(10,locale::tr(locale::Id::plgSelector),true,p.selectorOn);
        if(p.selectorOn&&!p.midSide&&!p.freqSplit){
            juce::PopupMenu position;
            for(int k=0;k<5;++k)position.addItem(11+k,juce::String(k*25)+"%",true,std::abs(p.selector-static_cast<float>(k)*0.25f)<0.01f);
            menu.addSubMenu(locale::tr(locale::Id::plgSelectorPos),position);
        }
        const int fx=selectedEffect();
        juce::PopupMenu move;
        for(int c=0;c<p.chains;++c)move.addItem(20+c,say(locale::Id::plgChain,chainName(c)),fx>=0,fx>=0&&fx<static_cast<int>(effectChains.size())&&effectChains[static_cast<std::size_t>(fx)]==c);
        menu.addSubMenu(fx>=0?say(locale::Id::plgMoveFx,juce::String(fx+1)):locale::tr(locale::Id::plgMoveSelected),move,fx>=0);
        menu.addSeparator();
        for(int c=0;c<p.chains;++c){
            const auto& m=p.mix[static_cast<std::size_t>(c)];
            juce::PopupMenu chain;
            juce::PopupMenu level;
            for(int k=0;k<7;++k)level.addItem(100*(c+1)+k,(chainLevelsDb[static_cast<std::size_t>(k)]>0?"+":"")+juce::String(chainLevelsDb[static_cast<std::size_t>(k)],0)+" dB",true,
                                              std::abs(m.gain-static_cast<float>(std::pow(10.0,chainLevelsDb[static_cast<std::size_t>(k)]/20.0)))<0.01f);
            chain.addSubMenu(locale::tr(locale::Id::plgLevel),level);
            juce::PopupMenu pan;
            static constexpr locale::Id panNames[]{locale::Id::plgLeft,locale::Id::plgHalfLeft,locale::Id::plgCentre,locale::Id::plgHalfRight,locale::Id::plgRight};
            for(int k=0;k<5;++k)pan.addItem(100*(c+1)+10+k,locale::tr(panNames[k]),true,std::abs(m.pan-static_cast<float>(chainPans[static_cast<std::size_t>(k)]))<0.01f);
            chain.addSubMenu(locale::tr(locale::Id::plgPan),pan);
            chain.addItem(100*(c+1)+20,locale::tr(locale::Id::plgMute),true,m.mute);
            if(p.freqSplit&&c<p.chains-1){
                juce::PopupMenu cross;
                for(int k=0;k<8;++k)cross.addItem(100*(c+1)+30+k,juce::String(crossoverHz[static_cast<std::size_t>(k)]>=1000?juce::String(crossoverHz[static_cast<std::size_t>(k)]/1000.0,1)+" kHz":juce::String(crossoverHz[static_cast<std::size_t>(k)],0)+" Hz"),true,std::abs(p.edge(c)-static_cast<float>(crossoverHz[static_cast<std::size_t>(k)]))<1.0f);
                chain.addSubMenu(locale::tr(locale::Id::plgUpperEdge),cross);
            }
            menu.addSubMenu(say(locale::Id::plgChainRow,chainName(c)+(m.mute?locale::tr(locale::Id::plgMuted):juce::String()),juce::String(chainEffectCount(c))),chain);
        }
        return menu;
    }
    // PARITY-37: the Patcher drawn. The view follows the rack while it is open and edits through onPatcher.
    std::unique_ptr<PatcherPane> makePatcherView() {
        auto pane=std::make_unique<PatcherPane>();
        juce::Component::SafePointer<PluginPanel> safe(this);
        pane->view().onEdit=[safe](int op,int from,int to,double gain){ if(safe&&safe->onPatcher)safe->onPatcher(op,from,to,gain); };
        pane->setGraph(parallelRack.patch,effectNames);
        openPatcher=pane.get();
        return pane;
    }
    void showPatcherView() {
        auto pane=makePatcherView();
        const auto anchor=parallel.getScreenBounds();
        // Leave room on the screen for the call-out box's own edge and arrow.
        if(const auto* display=juce::Desktop::getInstance().getDisplays().getDisplayForRect(anchor))
            pane->setLimit(display->userArea.getWidth()-60,display->userArea.getHeight()-60);
        juce::CallOutBox::launchAsynchronously(std::move(pane),anchor,nullptr);
    }
    void showParallelMenu() {
        juce::Component::SafePointer<PluginPanel> safe(this);
        parallelMenu().showMenuAsync(juce::PopupMenu::Options().withTargetComponent(&parallel),[safe](int choice){ if(safe&&choice)safe->chooseParallel(choice); });
    }
    // What a choice in parallelMenu() does (also called directly by tests).
    void chooseParallel(int id) {
        const auto& p=parallelRack;
        if(id>=1&&id<=maxParallelChains){
            if(onParallelRack)onParallelRack(id==1?0:id,id>=2&&p.selectorOn,id>=2&&p.selectorOn?p.selector:0.0,0);
        } else if(id==51){
            if(p.patch.on)showPatcherView();
        } else if(id==50){
            if(onPatcher)onPatcher(p.patch.on?0:1,patcher::inputNode,patcher::outputNode,1.0);
        } else if(id>=10000&&id<20000){
            const int from=(id-10000)/20-1, to=(id-10000)%20-2;
            if(onPatcher&&p.patch.on)onPatcher(p.patch.find(from,to)>=0?3:2,from,to,1.0);
        } else if(id>=20000&&id<30000){
            const int edge=(id-20000)/10, what=(id-20000)%10;
            if(!onPatcher||!p.patch.on||edge<0||edge>=p.patch.count)return;
            const auto& e=p.patch.edges[static_cast<std::size_t>(edge)];
            if(what==9)onPatcher(3,e.from,e.to,1.0);
            else if(what<7)onPatcher(2,e.from,e.to,std::pow(10.0,chainLevelsDb[static_cast<std::size_t>(what)]/20.0));
        } else if(id==40){
            if(onParallelRack)onParallelRack(2,false,0.0,1);
        } else if(id>=41&&id<=43){
            if(onParallelRack)onParallelRack(id-39,false,0.0,2);
        } else if(id==10){
            if(onParallelRack&&p.active())onParallelRack(p.chains,!p.selectorOn,p.selectorOn?0.0:static_cast<double>(p.selector),0);
        } else if(id>=11&&id<=15){
            if(onParallelRack&&p.active())onParallelRack(p.chains,true,(id-11)*0.25,0);
        } else if(id==30){
            const int fx=selectedEffect();
            if(onPostFader&&shownTrack&&!p.active()&&fx>=0)onPostFader(static_cast<int>(effectChains.size())-fx);
        } else if(id==31){
            if(onPostFader&&shownTrack&&!p.active())onPostFader(0);
        } else if(id>=20&&id<20+maxParallelChains){
            const int fx=selectedEffect();
            if(onEffectChain&&fx>=0)onEffectChain(fx,id-20);
        } else if(id>=100){
            const int chain=id/100-1, what=id%100;
            if(chain<0||chain>=p.chains||!onParallelChain)return;
            auto m=p.mix[static_cast<std::size_t>(chain)];
            double gain=m.gain, pan=m.pan, crossover=m.crossover; bool mute=m.mute;
            if(what<7)gain=std::pow(10.0,chainLevelsDb[static_cast<std::size_t>(what)]/20.0);
            else if(what>=10&&what<15)pan=chainPans[static_cast<std::size_t>(what-10)];
            else if(what==20)mute=!mute;
            else if(what>=30&&what<38&&p.freqSplit&&chain<p.chains-1)crossover=crossoverHz[static_cast<std::size_t>(what-30)];
            else return;
            onParallelChain(chain,gain,pan,mute,crossover);
        }
    }
    // The FX slot the slot list has selected (an index into the rack's effects), or -1 for the instrument, a layer or nothing.
    int selectedEffect() const { const int id=slot.getSelectedId()-2; return id>=0&&id<static_cast<int>(effectChains.size())&&selectedLayerGroup()<0?id:-1; }
    int chainEffectCount(int chain) const { return static_cast<int>(std::count(effectChains.begin(),effectChains.end(),chain)); }
    std::function<void()> onMasteringChain;   // T2-03: add the gentle mastering chain to Master FX
    std::function<void()> onMasteringAssistant;   // FINISH-02: analyse the mix and add a chain set from it
    // T2-03: the Master output's loudness, shown on Master FX, and what Reset asks for.
    struct LiveLoudnessValues { float momentary{-INFINITY}, shortTerm{-INFINITY}, integrated{-INFINITY}; };
    std::function<void()> onResetLoudness;
    static juce::String lufsText(float value) { return std::isfinite(value) ? juce::String(value, 1) : juce::String("--"); }
    void setLoudness(const LiveLoudnessValues& v) {
        loudness.setText(say(locale::Id::plgLoudness,lufsText(v.momentary),lufsText(v.shortTerm),lufsText(v.integrated)),
                         juce::dontSendNotification);
    }
    juce::String loudnessText() const { return loudness.getText(); }
    // T2-03: the Master output's stereo picture (NaN while silent).
    struct StereoValues { float correlation{NAN}, width{NAN}, balanceDb{NAN}; };
    void setStereo(const StereoValues& v) {
        const auto known = [](float x) { return std::isfinite(x); };
        juce::String balance = "--";
        if (known(v.balanceDb)) balance = std::abs(v.balanceDb) < 0.05f ? locale::tr(locale::Id::plgBalanceCentre) : juce::String(std::abs(v.balanceDb), 1) + " dB " + (v.balanceDb > 0.0f ? "L" : "R");
        stereo.setText(say(locale::Id::plgStereo,(known(v.correlation) ? (v.correlation >= 0.0f ? "+" : "") + juce::String(v.correlation, 2) : juce::String("--")),(known(v.width) ? juce::String(juce::roundToInt(v.width * 100.0f)) + "%" : juce::String("--")),balance)
                       + (known(v.correlation) && v.correlation < 0.0f ? locale::tr(locale::Id::plgCancels) : juce::String()),
                       juce::dontSendNotification);
        stereo.setColour(juce::Label::textColourId, known(v.correlation) && v.correlation < 0.0f ? juce::Colours::orange : findColour(juce::Label::textColourId));
    }
    juce::String stereoText() const { return stereo.getText(); }
    // T2-03: the Master spectrum, shown under the loudness on Master FX.
    spectrum::SpectrumView& spectrumView() noexcept { return spectrumDisplay; }
    bool showsMaster() const { return destination()==maxSessionTracks && isShowing(); }
    static constexpr int spectrumHeight=110;
    juce::Button& resetLoudnessButton() noexcept { return resetLoudness; }
    // T2-03: the reference track menu, and switching between hearing the mix (false) and the reference (true).
    std::function<void()> onReferenceMenu;
    std::function<void(bool)> onReferenceListen;
    std::function<void(bool)> onCompareMaster;   // T2-03: compare without Master FX at matched loudness
    juce::Button& compareMasterButton() noexcept { return compareMaster; }
    // What the compare button shows: whether comparing, and the level change it applies.
    void setCompareMaster(bool on, float matchDb) {
        compareMaster.setToggleState(on, juce::dontSendNotification);
        compareMaster.setButtonText(on ? say(locale::Id::plgComparing,(matchDb > 0 ? "+" : "") + juce::String(matchDb, 1)) : locale::tr(locale::Id::plgCompare));
    }
    std::function<void()> onMasteringTargetChanged;   // the reference's matched level follows the target
    juce::Button& referenceButton() noexcept { return reference; }
    juce::Button& hearReferenceButton() noexcept { return hearReference; }
    // What the reference controls show: whether one is loaded, whether it is being heard, and a description of it.
    // The reference's loudness and balance as a mastering target, or nothing when no reference (or a silent one) is
    // loaded. Without one, "Match the reference track" cannot be chosen, and a choice of it falls back to the first target.
    void setReferenceTarget(std::optional<alien::mastering::Target> target) {
        referenceMasteringTarget = std::move(target);
        masteringTarget.setItemEnabled(referenceMasteringTargetId, referenceMasteringTarget.has_value());
        if (referenceMasteringTarget && masteringSettings.target == alien::mastering::Settings::referenceTrackTarget) {
            selectedMasteringTargetId = referenceMasteringTargetId;
            masteringTarget.setSelectedId(referenceMasteringTargetId, juce::dontSendNotification);
        }
        if (!referenceMasteringTarget && (selectedMasteringTargetId == referenceMasteringTargetId || masteringTarget.getSelectedId() == referenceMasteringTargetId)) {
            selectedMasteringTargetId = 1;
            masteringTarget.setSelectedId(1, juce::dontSendNotification);
        }
    }
    // Shows the project's mastering settings. "Match the reference track" is shown once the reference has been read.
    std::function<void(const alien::mastering::Settings&)> onMasteringSettingsChanged;
    void setMasteringSettings(const alien::mastering::Settings& settings) {
        using Settings = alien::mastering::Settings;
        masteringSettings = settings;
        strengthChoice.setSelectedId(settings.strength + 1, juce::dontSendNotification);
        characterChoice.setSelectedId(settings.character + 1, juce::dontSendNotification);
        if (settings.target == Settings::customTarget) showCustomTarget(settings.customLufs, settings.customTilt, settings.customLow);
        selectedMasteringTargetId = settings.target == Settings::customTarget ? customMasteringTargetId
            : settings.target == Settings::referenceTrackTarget ? (referenceMasteringTarget ? referenceMasteringTargetId : 1)
            : settings.target + 1;
        masteringTarget.setSelectedId(selectedMasteringTargetId, juce::dontSendNotification);
    }
    void setReference(bool loaded, bool listening, const juce::String& description) {
        hearReference.setEnabled(loaded);
        hearReference.setToggleState(loaded && listening, juce::dontSendNotification);
        reference.setButtonText(loaded ? locale::tr(locale::Id::plgReferenceLoaded) : locale::tr(locale::Id::plgReference));
        hearReference.setTooltip(loaded ? (listening ? say(locale::Id::plgHearingRef,description) : say(locale::Id::plgHearingMix,description))
                                        : locale::tr(locale::Id::plgLoadRefFirst));
    }
    juce::Component& masteringChainButton() noexcept { return mastering; }
    juce::Component& masteringAssistantButton() noexcept { return assistant; }
    // The chosen assistant target, an index into alien::mastering::targets.
    const alien::mastering::Strength& assistantStrength() const {
        return alien::mastering::strengths[static_cast<std::size_t>(juce::jmax(0,strengthChoice.getSelectedId()-1))];
    }
    const alien::mastering::ChainPreset& assistantCharacter() const {
        return alien::mastering::chainPresets[static_cast<std::size_t>(juce::jmax(0,characterChoice.getSelectedId()-1))];
    }
    alien::mastering::Target masteringAnalysisTarget() const {
        const int selected = masteringTarget.getSelectedId();
        const int targetId = selected == editMasteringTargetId ? selectedMasteringTargetId : selected;
        if (targetId == referenceMasteringTargetId) return referenceMasteringTarget ? *referenceMasteringTarget : alien::mastering::targets.front();
        return targetId == customMasteringTargetId
            ? customMasteringTarget : alien::mastering::targetAt(targetId - 1);
    }
    // Whether a scanned plugin is blocked after crashing while hosted (T1-09); the browser marks it and it cannot be added.
    std::function<bool(const juce::PluginDescription&)> isBlocked;
    PluginBrowser& pluginBrowser() noexcept { return browser; }
    PluginLibraryView& libraryView() noexcept { return library; }
    bool libraryShown() const noexcept { return libraryMode; }
    // Opens or closes the Plugin Library. The controls it covers are hidden (so Tab never reaches them) and
    // come back exactly as they were.
    void showLibrary(bool on){
        if(libraryMode==on)return;
        libraryMode=on;
        if(on){
            hiddenByLibrary.clear();
            for(auto* c:getChildren())
                if(c!=&target&&c!=&scan&&c!=&cancelScan&&c!=&libraryButton&&c!=&library&&c!=&status&&c->isVisible()){hiddenByLibrary.push_back(c);c->setVisible(false);}
        }else{
            for(auto* c:hiddenByLibrary)c->setVisible(true);
            hiddenByLibrary.clear();
        }
        library.setVisible(on);
        libraryButton.setButtonText(on?locale::tr(locale::Id::plgBack):locale::tr(locale::Id::plgLibrary));
        libraryButton.setToggleState(on,juce::dontSendNotification);
        if(!on)updateAddButtons();
        resized();
        if(on){if(onLibraryOpened)onLibraryOpened();library.focusSearch();}
    }
    std::function<void(int,int)> onAction;
    std::function<void(int)> onPresets;   // the slot whose plugin presets to browse (-1 instrument, 0.. FX)
    juce::Component& presetsButton() noexcept { return presets; }
    std::function<void(int,std::uint64_t,bool)> onImpulseResponse;
    // A macro knob moved (macro, value 0 to 1, the drag's coalescing key or empty for a single change), and a
    // macro's name clicked, to open its menu (rename, map parameters).
    std::function<void(int,double,const juce::String&)> onMacroValue;
    std::function<void(int)> onMacroMenu;
    std::function<void()> onRackPreset;   // RACK-01: the FX rack preset menu (save or load)
    juce::Component& rackPresetButton() noexcept { return rackPreset; }
    std::function<void()> onMacroVariations;
    juce::Button& macroVariationsButton() noexcept { return macroVariations; }
    // Whether the effect in (destination, effect index) has a sidechain input; and the choice of key:
    // (effect index, what kind of key, its track, bus or return slot, or -1 for none).
    std::function<bool(int,int)> hasSidechainInput;
    std::function<void(int,KeySource,int)> onSidechain;
    // Menu ids for the keys: Off is 1; then one block of ids per kind of key, by track, bus or return slot.
    static constexpr int keyTrackBase = 2, keyPostBase = 200, keyBusBase = 300, keyReturnBase = 400;
    // Where the shown rack runs in the mix (destinations: tracks, the master, the returns, then the buses).
    RackStage stage() const {
        const int where = destination();
        return where < maxSessionTracks ? RackStage::track : where == maxSessionTracks ? RackStage::master
             : where <= maxSessionTracks + maxReturns ? RackStage::returnTrack : RackStage::bus;
    }
    int destination() const { return target.getSelectedId()-1; }
    // Returns A-D, as in a new project.
    static std::array<juce::String,maxReturns> defaultReturnNames() {
        std::array<juce::String,maxReturns> names;
        for(int r=0;r<defaultReturns;++r)names[static_cast<std::size_t>(r)]="Return "+juce::String::charToString(static_cast<juce::juce_wchar>('A'+r));
        return names;
    }
    // busNames and returnNames: one per slot, empty for a slot that is not in use.
    void refresh(const juce::StringArray& names, const PluginRackState& rack, const juce::KnownPluginList& list,
                 const std::array<juce::String,maxBuses>& busNames = {},
                 const std::array<juce::String,maxReturns>& returnNames = defaultReturnNames()) {
        const int t=target.getSelectedId(); target.clear(juce::dontSendNotification);
        for(int i=0;i<names.size();++i)target.addItem(names[i],i+1);
        // Ids are destination + 1: tracks, then Master FX (maxSessionTracks), then the returns right after it, then the buses.
        constexpr int busFirstId=maxSessionTracks+2+maxReturns;
        for(int b=0;b<maxBuses;++b)if(busNames[static_cast<std::size_t>(b)].isNotEmpty())target.addItem(say(locale::Id::plgBusFx,busNames[static_cast<std::size_t>(b)]),busFirstId+b);
        for(int r=0;r<maxReturns;++r){
            const auto& returnName=returnNames[static_cast<std::size_t>(r)];
            if(returnName.isEmpty())continue;
            const auto letter=juce::String::charToString(static_cast<juce::juce_wchar>('A'+r));
            target.addItem(returnName=="Return "+letter?say(locale::Id::plgReturnFx,returnName):say(locale::Id::plgReturnFxLetter,returnName,letter),maxSessionTracks+2+r);
        }
        target.addItem(locale::tr(locale::Id::plgMasterFx),maxSessionTracks+1);
        target.setSelectedId(t>maxSessionTracks&&target.indexOfItemId(t)>=0?t:t>maxSessionTracks?maxSessionTracks+1:juce::jlimit(1,names.size(),t),juce::dontSendNotification);
        browser.refresh(list,isBlocked);
        const int s=slot.getSelectedId(); slot.clear(juce::dontSendNotification);
        const int where=destination();
        // The master and the returns are effects only: no instrument row.
        const bool bus=where>=maxSessionTracks;
        if(!bus)slot.addItem(say(locale::Id::plgSlotInstrument,name(rack.instrument))+problem(where,-1),1);
        layers=bus?std::vector<InstrumentLayer>{}:rack.layers;
        if(!bus && !rack.midiEffect.empty())
            slot.addItem(say(locale::Id::plgSlotMidi,name(rack.midiEffect.front()))+problem(where,PluginRuntime::midiEffectSlot),midiEffectId);
        for(std::size_t l=0;l<layers.size();++l){
            const auto& layer=layers[l];
            slot.addItem(say(locale::Id::plgSlotLayer,juce::String(static_cast<int>(l+1)),juce::MidiMessage::getMidiNoteName(layer.lowKey,true,true,3),juce::MidiMessage::getMidiNoteName(layer.highKey,true,true,3))
                         +(layer.lowVelocity!=1||layer.highVelocity!=127?say(locale::Id::plgSlotVelocity,juce::String(layer.lowVelocity),juce::String(layer.highVelocity)):juce::String())
                         +(layer.transpose!=0?", "+(layer.transpose>0?juce::String("+"):juce::String())+juce::String(layer.transpose)+" st":juce::String())
                         +say(locale::Id::plgSlotLevel,juce::String(juce::roundToInt(layer.gain*100.0f)))
                         +name(layer.instrument)+problem(where,layerSlot+static_cast<int>(l)),layerIdBase+static_cast<int>(l));
            for(std::size_t e=0;e<layer.effects.size();++e){
                const int index=static_cast<int>(l)*maxLayerEffects+static_cast<int>(e);
                slot.addItem(say(locale::Id::plgSlotLayerFx,juce::String(static_cast<int>(l+1)),juce::String(static_cast<int>(e+1)),name(layer.effects[e]))
                             +problem(where,layerEffectSlot+index),layerEffectIdBase+index);
            }
        }
        parallelRack=rack.parallel; effectChains.clear();
        shownTrack=!bus; shownPostFader=shownTrack?rack.postFader:0;
        mixEffects = rack.effects;
        for(const auto& effect:rack.effects)effectChains.push_back(effect.chain);
        effectNames.clear(); for(const auto& effect:rack.effects)effectNames.add(name(effect));
        if(openPatcher!=nullptr)openPatcher->setGraph(parallelRack.patch,effectNames);
        for(std::size_t i=0;i<rack.effects.size();++i)slot.addItem("FX "+juce::String(static_cast<int>(i+1))+(rack.parallel.active()?" ["+chainName(rack.effects[i].chain)+"]":juce::String())+(static_cast<int>(i)>=static_cast<int>(rack.effects.size())-shownPostFader?locale::tr(locale::Id::plgPostFader):juce::String())+": "+name(rack.effects[i])+problem(where,static_cast<int>(i)),static_cast<int>(i+2));
        // A bus has no instrument row, so its first effect is id 2; a kept id of 1 would match no item.
        const bool keptLayer=(s>=layerIdBase && s<layerIdBase+static_cast<int>(layers.size()))
            || (s>=layerEffectIdBase && slot.indexOfItemId(s)>=0);
        slot.setSelectedId(keptLayer||(s>=(bus?2:1)&&s<=static_cast<int>(rack.effects.size()+1))?s:bus?(rack.effects.empty()?0:2):1,juce::dontSendNotification);
        updateAddButtons();
        trackNames=names; keyBusNames=busNames; keyReturnNames=returnNames;
        keyOf.clear(); for(const auto& effect:rack.effects) keyOf.push_back({effect.sidechainFrom,effect.sidechain});
        noPresetsInstrument = !bus && isStockWithoutPresets(rack.instrument);
        noPresetsEffects.clear();
        for (const auto& effect : rack.effects) noPresetsEffects.push_back(isStockWithoutPresets(effect));
        convolutionSlots.clear();
        for (const auto& effect : rack.effects) {
            juce::PluginDescription description;
            const auto xml = juce::parseXML(effect.descriptionXml);
            const bool convolution = xml && description.loadFromXml(*xml) && stock::isStock(description)
                && description.fileOrIdentifier == stock::catalog[16].id;
            convolutionSlots.push_back(convolution ? effect.instanceId : 0);
        }
        updateSidechainButton();
        refreshMacros(rack.macros.view());
    }
    // The knobs show the rack's macros: a name, its value, and how many parameters it moves.
    void refreshMacros(const RackMacros& macros){
        for(int m=0;m<rackMacroCount;++m){
            const auto& macro=macros[static_cast<std::size_t>(m)];
            auto& knob=macroKnobs[static_cast<std::size_t>(m)]; auto& label=macroNames[static_cast<std::size_t>(m)];
            if(!knob.isMouseButtonDown())knob.setValue(macro.value*100.0,juce::dontSendNotification);
            const int count=static_cast<int>(macro.targets.size());
            label.setButtonText(macroDisplayName(macro,m));
            knob.setTooltip(count==0?locale::tr(locale::Id::plgUnmapped)
                                    :count==1?locale::tr(locale::Id::plgMovesOne):say(locale::Id::plgMovesMany,juce::String(count)));
            label.setTooltip(say(locale::Id::plgMacroTip,macroDisplayName(macro,m)));
            knob.setAlpha(count==0?0.55f:1.0f);
        }
    }
    const juce::Slider& macroKnob(int m) const { return macroKnobs[static_cast<std::size_t>(m)]; }
    juce::Slider& macroKnob(int m) { return macroKnobs[static_cast<std::size_t>(m)]; }
    juce::TextButton& macroName(int m) { return macroNames[static_cast<std::size_t>(m)]; }
    // The menu of keys for the selected effect: Off, then what the mix has made by the time this rack runs.
    // A track's FX hear other tracks before their FX; a bus's FX also tracks after their faders; a return's FX
    // also the buses; the master's FX also the returns.
    void showSidechainMenu(){
        const int index=slot.getSelectedId()-2;
        if(index<0 || index>=static_cast<int>(keyOf.size()))return;
        juce::PopupMenu menu;
        const auto current=keyOf[static_cast<std::size_t>(index)];
        const int where=destination();
        const auto is=[&](KeySource from,int i){return current.second==i && current.first==from;};
        const auto here=stage();
        menu.addItem(1,locale::tr(locale::Id::plgOff),true,current.second<0);
        if(here!=RackStage::track)menu.addSectionHeader(locale::tr(locale::Id::plgKeyPre));
        for(int t=0;t<trackNames.size();++t)if(t!=where)menu.addItem(keyTrackBase+t,say(locale::Id::plgKeyFrom,trackNames[t]),true,is(KeySource::track,t));
        if(keyReady(here,KeySource::trackPostFader)){
            menu.addSectionHeader(locale::tr(locale::Id::plgKeyPost));
            for(int t=0;t<trackNames.size();++t)menu.addItem(keyPostBase+t,say(locale::Id::plgKeyFromPost,trackNames[t]),true,is(KeySource::trackPostFader,t));
        }
        if(keyReady(here,KeySource::bus)){
            bool any=false;
            for(int b=0;b<maxBuses;++b)if(keyBusNames[static_cast<std::size_t>(b)].isNotEmpty()){
                if(!any)menu.addSectionHeader(locale::tr(locale::Id::plgGroupBuses));
                any=true; menu.addItem(keyBusBase+b,say(locale::Id::plgKeyFrom,keyBusNames[static_cast<std::size_t>(b)]),true,is(KeySource::bus,b));
            }
        }
        if(keyReady(here,KeySource::returnTrack)){
            bool any=false;
            for(int r=0;r<maxReturns;++r)if(keyReturnNames[static_cast<std::size_t>(r)].isNotEmpty()){
                if(!any)menu.addSectionHeader(locale::tr(locale::Id::plgReturns));
                any=true; menu.addItem(keyReturnBase+r,say(locale::Id::plgKeyFrom,keyReturnNames[static_cast<std::size_t>(r)]),true,is(KeySource::returnTrack,r));
            }
        }
        juce::Component::SafePointer<PluginPanel> safe(this);
        const auto chosen=[safe,index](int id){
            if(!safe||id<=0||!safe->onSidechain)return;
            if(id==1)safe->onSidechain(index,KeySource::track,-1);
            else if(id>=keyReturnBase)safe->onSidechain(index,KeySource::returnTrack,id-keyReturnBase);
            else if(id>=keyBusBase)safe->onSidechain(index,KeySource::bus,id-keyBusBase);
            else if(id>=keyPostBase)safe->onSidechain(index,KeySource::trackPostFader,id-keyPostBase);
            else safe->onSidechain(index,KeySource::track,id-keyTrackBase);
        };
        if(sidechainMenuLauncher){sidechainMenuLauncher(std::move(menu),chosen);return;}
        menu.showMenuAsync(juce::PopupMenu::Options().withTargetComponent(&sidechain),chosen);
    }
    // Tests replace the popup: they get the menu and the function to call with a choice.
    std::function<void(juce::PopupMenu,std::function<void(int)>)> sidechainMenuLauncher;
    // While a scan runs, Scan is disabled and Cancel is offered.
    void setScanning(bool running){scanning=running;scan.setEnabled(!running);cancelScan.setVisible(running);resized();}
    bool isScanning() const{return scanning;}
    void setPreflightEnabled(bool on){preflightEnabled=on;}
    bool preflightIsEnabled() const{return preflightEnabled;}
    void setSandboxEnabled(bool on){sandboxEnabled=on;}
    bool sandboxIsEnabled() const{return sandboxEnabled;}
    void setSandboxInstrumentsEnabled(bool on){sandboxInstruments=on;}
    bool sandboxInstrumentsIsEnabled() const{return sandboxInstruments;}
    void setStartupScanEnabled(bool on){startupScan=on;}
    bool startupScanIsEnabled() const{return startupScan;}
    // Runs a Scan menu command (the menu items call this; tests do too).
    void perform(ScanCommand command){
        if(command==ScanCommand::togglePreflight)preflightEnabled=!preflightEnabled;
        if(command==ScanCommand::toggleSandbox)sandboxEnabled=!sandboxEnabled;
        if(command==ScanCommand::toggleSandboxInstruments)sandboxInstruments=!sandboxInstruments;
        if(command==ScanCommand::toggleStartupScan)startupScan=!startupScan;
        if(onScanCommand)onScanCommand(command);
    }
    // Plugins blocked after crashing while hosted (T1-09): their names for the Blocked plugins menu, and what
    // allows one again (its index in that list) or every one (-1).
    std::function<juce::StringArray()> blockedPlugins;
    std::function<void(int)> onAllowBlocked;
    // The Blocked plugins submenu: one item per plugin (ids from blockedBase), then Allow all.
    static constexpr int blockedBase=100, allowAllBlocked=99;
    juce::PopupMenu blockedMenu() const {
        juce::PopupMenu menu;
        const auto names=blockedPlugins?blockedPlugins():juce::StringArray();
        if(names.isEmpty()){menu.addItem(allowAllBlocked,locale::tr(locale::Id::plgNoneBlocked),false);return menu;}
        for(int i=0;i<names.size();++i)menu.addItem(blockedBase+i,say(locale::Id::plgAllow,names[i]));
        menu.addSeparator();
        menu.addItem(allowAllBlocked,locale::tr(locale::Id::plgAllowAll));
        return menu;
    }
    // A choice from the Scan menu, by item id (the menu calls this; tests do too).
    void chooseScanItem(int id){
        static constexpr ScanCommand commands[]={ScanCommand::standardFolders,ScanCommand::folder,ScanCommand::singleFile,ScanCommand::retryFailed,ScanCommand::rescanAll,ScanCommand::recheckBlocked,ScanCommand::togglePreflight,ScanCommand::openScanLog,ScanCommand::openProblemLog,ScanCommand::toggleStartupScan,ScanCommand::toggleSandbox,ScanCommand::toggleSandboxInstruments};
        if(id>=1&&id<=12){perform(commands[id-1]);return;}
        if(id==allowAllBlocked){if(onAllowBlocked)onAllowBlocked(-1);return;}
        if(id>=blockedBase&&onAllowBlocked)onAllowBlocked(id-blockedBase);
    }
    void showScanMenu(){
        juce::PopupMenu menu;
        menu.addItem(1,locale::tr(locale::Id::plgScanStandard),!scanning);
        menu.addItem(2,locale::tr(locale::Id::plgScanFolder),!scanning);
        menu.addItem(3,locale::tr(locale::Id::plgScanFile),!scanning);
        menu.addSeparator();
        menu.addItem(4,locale::tr(locale::Id::plgRetry),!scanning);
        menu.addItem(5,locale::tr(locale::Id::plgRescan),!scanning);
        menu.addItem(6,locale::tr(locale::Id::plgRecheck),true);
        menu.addSubMenu(locale::tr(locale::Id::plgBlockedMenu),blockedMenu());
        menu.addSeparator();
        menu.addItem(7,locale::tr(locale::Id::plgPreflight),true,preflightEnabled);
        menu.addItem(11,locale::tr(locale::Id::plgSandbox),true,sandboxEnabled);
        menu.addItem(12,locale::tr(locale::Id::plgSandboxInst),true,sandboxInstruments);
        menu.addItem(10,locale::tr(locale::Id::plgStartupScan),true,startupScan);
        menu.addItem(8,locale::tr(locale::Id::plgScanLog),true);
        menu.addItem(9,locale::tr(locale::Id::plgProblemLog),true);
        juce::Component::SafePointer<PluginPanel> safe(this);
        menu.showMenuAsync(juce::PopupMenu::Options().withTargetComponent(&scan),[safe](int id){if(safe&&id!=0)safe->chooseScanItem(id);});
    }
    void setStatus(const juce::String& text){status.setText(text,juce::dontSendNotification);status.setTooltip(text);}
    void resized() override {
        auto r=getLocalBounds().reduced(20);
        // The browser takes the right-hand side when there is room, otherwise the space under the destination.
        const bool beside=r.getWidth()>=controlsWidth+20+320;
        if(beside){auto right=r.removeFromRight(r.getWidth()-controlsWidth-20);browser.setBounds(right);r.removeFromRight(20);}
        // UISCALE-09: a stacked panel too short for its rows tightens them and puts the help text beside the browser.
        const bool compact=!beside&&getHeight()<ui::breakpoint::pluginPanelCompactHeight;
        const int gapV=compact?6:12, rowH=compact?26:32, comboH=compact?26:30;
        auto row=r.removeFromTop(rowH);
        target.setBounds(row.removeFromLeft(190)); row.removeFromLeft(12); scan.setBounds(row.removeFromLeft(140)); row.removeFromLeft(8); cancelScan.setBounds(row.removeFromLeft(130));
        libraryButton.setBounds(cancelScan.getRight()+8,cancelScan.getY(),juce::jmin(140,juce::jmax(0,getWidth()-20-cancelScan.getRight()-8)),cancelScan.getHeight());
        if(libraryMode){
            auto area=getLocalBounds().reduced(20).withTop(row.getBottom()+12);
            status.setBounds(area.removeFromBottom(46));area.removeFromBottom(8);
            library.setBounds(area);
            return;
        }
        r.removeFromTop(gapV);liveInput.setBounds(r.removeFromTop(comboH));
        if(compact){
            r.removeFromTop(gapV);auto top=r.removeFromTop(juce::jmax(96,r.getHeight()-belowCompactBrowser));
            status.setBounds(top.removeFromRight(juce::jmin(300,top.getWidth()/3)));top.removeFromRight(12);browser.setBounds(top);
        }
        else if(!beside){r.removeFromTop(12);browser.setBounds(r.removeFromTop(juce::jmax(120,r.getHeight()-belowStackedBrowser)));}
        r.removeFromTop(gapV);row=r.removeFromTop(rowH);
        addInstrument.setBounds(row.removeFromLeft(150));row.removeFromLeft(10);addEffect.setBounds(row.removeFromLeft(120));
        row.removeFromLeft(10);addLayer.setBounds(destination()<maxSessionTracks?row.removeFromLeft(130):juce::Rectangle<int>{});
        row.removeFromLeft(10);addMidiEffect.setBounds(destination()<maxSessionTracks?row.removeFromLeft(150):juce::Rectangle<int>{});
        row.removeFromLeft(10);mastering.setBounds(row.removeFromLeft(170));row.removeFromLeft(6);assistant.setBounds(row.removeFromLeft(150));
        row.removeFromLeft(6);masteringTarget.setBounds(row.removeFromLeft(juce::jmin(260,juce::jmax(150,row.getWidth()))));
        r.removeFromTop(compact?gapV:20);row=r.removeFromTop(comboH);presets.setBounds(row.removeFromRight(118));row.removeFromRight(8);
        if(destination()==maxSessionTracks){
            reference.setBounds(row.removeFromRight(150));row.removeFromRight(6);
            hearReference.setBounds(row.removeFromRight(124));row.removeFromRight(8);
            compareMaster.setBounds(row.removeFromRight(150));row.removeFromRight(8);
        }
        slot.setBounds(row);
        r.removeFromTop(gapV);row=r.removeFromTop(rowH);
        for(auto* b:{&open,&bypass,&sidechain,&up,&down,&remove}){b->setBounds(row.removeFromLeft(118));row.removeFromLeft(8);}
        impulse.setBounds(sidechain.getBounds());
        layerKeys.setBounds(up.getBounds());
        r.removeFromTop(4); row = r.removeFromTop(compact?28:34);
        wetLabel.setBounds(row.removeFromLeft(72)); wetMix.setBounds(row.removeFromLeft(104)); row.removeFromLeft(8); rename.setBounds(row.removeFromLeft(118));
        row.removeFromLeft(10);strengthChoice.setBounds(row.removeFromLeft(150));row.removeFromLeft(6);characterChoice.setBounds(row.removeFromLeft(170));
        instrumentOutputs.setBounds(wetLabel.getBounds().withWidth(176));
        r.removeFromTop(compact?gapV:10);row=r.removeFromTop(compact?compactMacroRowHeight:macroRowHeight);
        {
            auto side=row.removeFromRight(112);
            const int third=side.getHeight()/3;
            const int buttonH=juce::jmin(28,juce::jmax(0,third-2));   // never taller than its third: no overlap in a short row
            rackPreset.setBounds(side.removeFromTop(third).withSizeKeepingCentre(112,buttonH));
            macroVariations.setBounds(side.removeFromTop(third).withSizeKeepingCentre(112,buttonH));
            parallel.setBounds(side.withSizeKeepingCentre(112,buttonH));
            row.removeFromRight(6);
        }
        const int macroWidth=juce::jmin(92,row.getWidth()/rackMacroCount);
        for(int m=0;m<rackMacroCount;++m){
            auto cell=row.removeFromLeft(macroWidth).reduced(3,0);
            macroNames[static_cast<std::size_t>(m)].setBounds(cell.removeFromBottom(compact?18:22));
            macroKnobs[static_cast<std::size_t>(m)].setBounds(cell);
        }
        r.removeFromTop(16);
        if(destination()==maxSessionTracks){
            row=r.removeFromTop(24);resetLoudness.setBounds(row.removeFromRight(70));row.removeFromRight(8);loudness.setBounds(row);r.removeFromTop(6);
            stereo.setBounds(r.removeFromTop(22));r.removeFromTop(4);
            spectrumDisplay.setBounds(r.removeFromTop(spectrumHeight));r.removeFromTop(6);
        }
        if(!compact)status.setBounds(r.removeFromTop(110));
    }
private:
    static constexpr int customMasteringTargetId = 100;
    static constexpr int editMasteringTargetId = 101;
public:
    static constexpr int referenceMasteringTargetId = 102;
private:
    std::optional<alien::mastering::Target> referenceMasteringTarget;
    int selectedMasteringTargetId = 1;
    bool hasCustomMasteringTarget = false;
    alien::mastering::Target customMasteringTarget = alien::mastering::targets.front();

    alien::mastering::Settings masteringSettings;
    void changeMasteringSettings(const alien::mastering::Settings& next) {
        if (next == masteringSettings) return;
        masteringSettings = next;
        if (onMasteringSettingsChanged) onMasteringSettingsChanged(next);
    }
    void showCustomTarget(double lufs, double tilt, double low) {
        customMasteringTarget = {"Custom loudness", lufs, tilt, low};
        const auto label = say(locale::Id::plgCustom,juce::String(lufs, 2));
        if (!hasCustomMasteringTarget) masteringTarget.addItem(label, customMasteringTargetId);
        else masteringTarget.changeItemText(customMasteringTargetId, label);
        hasCustomMasteringTarget = true;
    }

    void editMasteringLoudness() {
        auto* dialog = new juce::AlertWindow(locale::tr(locale::Id::plgCustomTitle),
            locale::tr(locale::Id::plgCustomText),
            juce::MessageBoxIconType::NoIcon, this);
        const auto balance = masteringAnalysisTarget();
        dialog->addTextEditor("lufs", juce::String(balance.lufs, 1), locale::tr(locale::Id::plgIntegrated));
        dialog->addButton(locale::tr(locale::Id::plgApply), 1, juce::KeyPress(juce::KeyPress::returnKey));
        dialog->addButton(locale::tr(locale::Id::plgCancel), 0, juce::KeyPress(juce::KeyPress::escapeKey));
        juce::Component::SafePointer<PluginPanel> panel(this);
        juce::Component::SafePointer<juce::AlertWindow> window(dialog);
        dialog->enterModalState(true, juce::ModalCallbackFunction::create([panel, window, balance](int result) {
            if (result != 1 || !panel || !window) return;
            const auto input = window->getTextEditorContents("lufs").trim().toStdString();
            double lufs{};
            const auto parsed = std::from_chars(input.data(), input.data() + input.size(), lufs);
            if (parsed.ec != std::errc{} || parsed.ptr != input.data() + input.size()
                || !std::isfinite(lufs) || lufs < -30.0 || lufs > -6.0) {
                panel->setStatus(locale::tr(locale::Id::plgBadLoudness));
                return;
            }
            panel->showCustomTarget(lufs, balance.tiltDbPerOctave, balance.lowDb);
            panel->selectedMasteringTargetId = customMasteringTargetId;
            panel->masteringTarget.setSelectedId(customMasteringTargetId, juce::dontSendNotification);
            auto next = panel->masteringSettings;
            next.target = alien::mastering::Settings::customTarget;
            next.customLufs = lufs; next.customTilt = balance.tiltDbPerOctave; next.customLow = balance.lowDb;
            panel->changeMasteringSettings(next);
            if (panel->onMasteringTargetChanged) panel->onMasteringTargetChanged();
        }), true);
    }

    juce::String problem(int where,int index) const{if(!health)return {};const auto text=health(where,index);return text.isEmpty()?juce::String():"  ["+text+"]";}
    juce::String name(const PluginState& p) const {
        auto xml=juce::parseXML(p.descriptionXml);
        auto own=xml?xml->getStringAttribute("name"):locale::tr(locale::Id::plgEmpty); if(p.label.isNotEmpty()) own=p.label+" ("+own+")"; auto text=own+(p.bypass?juce::String(" [")+locale::tr(locale::Id::plgBypassed)+"]":juce::String());   /* REQ-16 */
        if(p.sidechain>=0) text+=" ["+say(locale::Id::plgKeyedBy,keyName(p.sidechainFrom,p.sidechain))+"]";
        return text;
    }
    void sendWetMix(bool commit) {
        const auto [layer, layerEffect] = selectedLayerEffect();
        const int effect = layer >= 0 ? layerEffect : selectedEffect();
        if (const auto* state = selectedMixEffect(); state != nullptr && onEffectMix)
            onEffectMix(layer, effect, state->instanceId, static_cast<float>(wetMix.getValue() / 100.0), commit);
    }
    const PluginState* selectedMixEffect() const {
        const auto [layer, effect] = selectedLayerEffect();
        if (layer >= 0) return &layers[static_cast<std::size_t>(layer)].effects[static_cast<std::size_t>(effect)];
        const int index = selectedEffect();
        return index >= 0 && index < static_cast<int>(mixEffects.size()) ? &mixEffects[static_cast<std::size_t>(index)] : nullptr;
    }
    // INST-08: a stock device with no factory presets has nothing behind the Presets button.
    static bool isStockWithoutPresets(const PluginState& device) {
        juce::PluginDescription description;
        const auto xml = juce::parseXML(device.descriptionXml);
        return xml && description.loadFromXml(*xml) && stock::isStock(description)
            && (description.isInstrument || stock_presets::forEffect(description.fileOrIdentifier.toRawUTF8()).empty());
    }
    bool hasNoPresets() const {
        const int id = slot.getSelectedId(), effect = id - 2;
        if (id == 1 && destination() < maxSessionTracks) return noPresetsInstrument;
        return effect >= 0 && effect < static_cast<int>(noPresetsEffects.size()) && noPresetsEffects[static_cast<std::size_t>(effect)];
    }
    void updatePresetsTooltip() {
        presets.setTooltip(locale::tr(hasNoPresets() ? locale::Id::plgNoPresetsTip : locale::Id::plgPresetsTip));
    }
    void updateSidechainButton(){
        // A layer is opened, given keys and a level, or removed; it is not bypassed, moved or keyed.
        const bool layerRow=selectedLayer()>=0, layer=selectedLayerGroup()>=0;
        layerKeys.setVisible(layerRow); up.setVisible(!layerRow); down.setVisible(!layerRow);
        up.setEnabled(!layer); down.setEnabled(!layer);
        bypass.setEnabled(!layer); rename.setEnabled(!layer && !layerRow && selectedLayerEffect().first<0 && slot.getSelectedId()>0);
        const int group=selectedLayerGroup();
        addEffect.setTooltip(group>=0?say(locale::Id::plgAddLayerFx,juce::String(group+1))
                                     :locale::tr(locale::Id::plgAddFxTip));
        const int index=layer?-1:slot.getSelectedId()-2;
        presets.setEnabled(!layer && !hasNoPresets()); updatePresetsTooltip();
        const bool convolution = index >= 0 && index < static_cast<int>(convolutionSlots.size()) && convolutionSlots[index] != 0;
        impulse.setVisible(convolution);
        sidechain.setVisible(!convolution);
        sidechain.setEnabled(index>=0 && hasSidechainInput && hasSidechainInput(destination(),index));
        const auto* effect = selectedMixEffect();
        wetMix.setEnabled(effect != nullptr);
        wetLabel.setEnabled(effect != nullptr);
        const bool instrumentSelected = slot.getSelectedId() == 1 && destination() < maxSessionTracks;
        instrumentOutputs.setVisible(instrumentSelected);
        wetMix.setVisible(!instrumentSelected);
        wetLabel.setVisible(!instrumentSelected);
        if (!mixDragging) wetMix.setValue(effect != nullptr ? 100.0 * effect->wet : 100.0, juce::dontSendNotification);
        keepRackHiddenUnderLibrary();
    }
    // A refresh (adding a folder, a scan finishing) re-shows rack controls such as Outputs... on top of the open
    // Library. Hide again whatever became visible, and remember it so closing the Library restores it.
    void keepRackHiddenUnderLibrary(){
        if(!libraryMode)return;
        for(auto* c:getChildren())
            if(c!=&target&&c!=&scan&&c!=&cancelScan&&c!=&libraryButton&&c!=&library&&c!=&status&&c->isVisible()){
                hiddenByLibrary.push_back(c);c->setVisible(false);
            }
    }
    void showImpulseMenu() {
        const int index = slot.getSelectedId() - 2, where = destination();
        if (index < 0 || index >= static_cast<int>(convolutionSlots.size()) || !convolutionSlots[index]) return;
        const auto instance = convolutionSlots[index];
        juce::PopupMenu menu;
        menu.addItem(1, locale::tr(locale::Id::plgLoadImpulse));
        menu.addItem(2, locale::tr(locale::Id::plgChamber));
        juce::Component::SafePointer<PluginPanel> safe(this);
        menu.showMenuAsync(juce::PopupMenu::Options().withTargetComponent(&impulse), [safe, where, index, instance](int choice) {
            if (safe && choice && safe->destination() == where && safe->onImpulseResponse)
                safe->onImpulseResponse(index, instance, choice == 2);
        });
    }
    void action(int op){
        if(slot.getSelectedId()==midiEffectId){
            if(onAction && (op<3 || op==5))onAction(op,op==0?PluginRuntime::midiEffectSlot:device_edit::midiEffectSlot);
            return;
        }
        if(const int layer=selectedLayer();layer>=0){
            if(op==0&&onAction)onAction(0,layerSlot+layer);
            else if(op==2&&onRemoveLayer)onRemoveLayer(layer);
            return;
        }
        if(const auto [layer,effect]=selectedLayerEffect();layer>=0){
            if(op==0&&onAction)onAction(0,layerEffectSlot+layer*maxLayerEffects+effect);
            else if(op==2&&onRemoveLayerEffect)onRemoveLayerEffect(layer,effect);
            return;
        }
        // Opening an editor names a plugin by its slot number; every other action names the FX by its index.
        if(onAction && slot.getSelectedId()>0){const int at=slot.getSelectedId()-2;onAction(op,op==0?fxSlotCode(at):at);}
    }
public:
    // Opens the keys-and-level dialog for the selected layer (Layer keys...). Keys are MIDI notes 0 to 127; velocities
    // 1 to 127; the level is a percentage, 0 to 400 (+12 dB). Invalid input says why and changes nothing.
    void editLayer(){
        const int layer=selectedLayer();
        if(layer<0||layer>=static_cast<int>(layers.size()))return;
        juce::Component::SafePointer<PluginPanel> safe(this);
        auto apply=[safe,layer](const LayerEdit& e){
            if(!safe)return;
            if(e.lowKey<0||e.highKey>127||e.lowKey>e.highKey){safe->setStatus(locale::tr(locale::Id::plgBadKeys));return;}
            if(e.lowVelocity<1||e.highVelocity>127||e.lowVelocity>e.highVelocity){safe->setStatus(locale::tr(locale::Id::plgBadVelocity));return;}
            if(!(e.gain>=0.0&&e.gain<=InstrumentLayer::maxGain)){safe->setStatus(locale::tr(locale::Id::plgBadLevel));return;}
            if(e.transpose<-InstrumentLayer::maxTranspose||e.transpose>InstrumentLayer::maxTranspose){safe->setStatus(locale::tr(locale::Id::plgBadTranspose));return;}
            if(safe->onLayerSettings)safe->onLayerSettings(layer,e);
        };
        const auto& current=layers[static_cast<std::size_t>(layer)];
        if(layerPrompt){layerPrompt(layer,current,apply);return;}
        auto* dialog=new juce::AlertWindow(say(locale::Id::plgLayerTitle,juce::String(layer+1)),
            locale::tr(locale::Id::plgLayerHelp),
            juce::MessageBoxIconType::NoIcon,this);
        dialog->addTextEditor("low",juce::String(current.lowKey),locale::tr(locale::Id::plgLowKey));
        dialog->addTextEditor("high",juce::String(current.highKey),locale::tr(locale::Id::plgHighKey));
        dialog->addTextEditor("velocityLow",juce::String(current.lowVelocity),locale::tr(locale::Id::plgLowVel));
        dialog->addTextEditor("velocityHigh",juce::String(current.highVelocity),locale::tr(locale::Id::plgHighVel));
        dialog->addTextEditor("level",juce::String(juce::roundToInt(current.gain*100.0f)),locale::tr(locale::Id::plgLevelPercent));
        dialog->addTextEditor("transpose",juce::String(current.transpose),locale::tr(locale::Id::plgTranspose));
        dialog->addButton(locale::tr(locale::Id::plgApply),1,juce::KeyPress(juce::KeyPress::returnKey));
        dialog->addButton(locale::tr(locale::Id::plgCancel),0,juce::KeyPress(juce::KeyPress::escapeKey));
        juce::Component::SafePointer<juce::AlertWindow> window(dialog);
        dialog->enterModalState(true,juce::ModalCallbackFunction::create([window,apply](int result){
            if(result!=1||!window)return;
            const auto whole=[&](const char* field,int& out){
                const auto text=window->getTextEditorContents(field).trim();
                if(text.isEmpty()||!text.containsOnly("0123456789"))return false;
                out=text.getIntValue(); return true;
            };
            int low=0,high=0,level=0,velocityLow=0,velocityHigh=0;
            if(!whole("low",low)||!whole("high",high)||!whole("level",level)||!whole("velocityLow",velocityLow)||!whole("velocityHigh",velocityHigh)){
                apply({-1,-1,1.0,1,127,0});return;
            }
            // Transpose may be negative: an optional minus, then digits.
            const auto shiftText=window->getTextEditorContents("transpose").trim();
            const auto digits=shiftText.startsWithChar('-')||shiftText.startsWithChar('+')?shiftText.substring(1):shiftText;
            if(digits.isEmpty()||!digits.containsOnly("0123456789")){apply({-1,-1,1.0,1,127,0});return;}
            apply({low,high,level/100.0,velocityLow,velocityHigh,(shiftText.startsWithChar('-')?-1:1)*digits.getIntValue()});
        }),true);
    }
private:
    // Use instrument takes an instrument on a track; Add FX takes an effect anywhere. A blocked plugin takes neither.
    void updateAddButtons(){
        const auto* chosen=browser.selected();
        const bool usable=chosen!=nullptr && !chosen->blocked;
        addInstrument.setEnabled(usable && chosen->instrument && destination()<maxSessionTracks);
        addLayer.setEnabled(usable && chosen->instrument && destination()<maxSessionTracks && static_cast<int>(layers.size())<maxInstrumentLayers);
        addLayer.setVisible(destination()<maxSessionTracks);
        const int group=selectedLayerGroup();
        addEffect.setEnabled(usable && !chosen->instrument
            && (group<0 || (group<static_cast<int>(layers.size()) && static_cast<int>(layers[static_cast<std::size_t>(group)].effects.size())<maxLayerEffects)));
        mastering.setVisible(destination()==maxSessionTracks);
        loudness.setVisible(destination()==maxSessionTracks);
        resetLoudness.setVisible(destination()==maxSessionTracks);
        spectrumDisplay.setVisible(destination()==maxSessionTracks);
        stereo.setVisible(destination()==maxSessionTracks);
        reference.setVisible(destination()==maxSessionTracks);
        hearReference.setVisible(destination()==maxSessionTracks);
        compareMaster.setVisible(destination()==maxSessionTracks);
        assistant.setVisible(destination()==maxSessionTracks);
        masteringTarget.setVisible(destination()==maxSessionTracks);
        strengthChoice.setVisible(destination()==maxSessionTracks);
        characterChoice.setVisible(destination()==maxSessionTracks);
        keepRackHiddenUnderLibrary();
    }
    static constexpr int controlsWidth=780;
    // Under a stacked browser: the add row (12+32), slot (20+30), slot buttons (12+32), and a gap (16)
    // with three lines of status (72). The browser grows into everything else.
    static constexpr int macroRowHeight=86;
    static constexpr int belowStackedBrowser=12+32+20+30+12+32+48+macroRowHeight+16+72;
    // The same rows in the compact layout (UISCALE-09): add (6+26), slot (6+26), slot buttons (6+26), dry/wet (4+28), macros (6+64).
    static constexpr int compactMacroRowHeight=64;
    static constexpr int belowCompactBrowser=32+32+32+32+6+compactMacroRowHeight;
    juce::ComboBox target,slot,liveInput,masteringTarget,strengthChoice,characterChoice;
    juce::Label loudness, stereo;
    juce::TextButton resetLoudness;
    spectrum::SpectrumView spectrumDisplay;
    juce::TextButton addLayer,addMidiEffect,layerKeys,reference,hearReference,compareMaster;
    std::vector<InstrumentLayer> layers;   // the shown track's layers
    std::vector<PluginState> mixEffects;
    std::vector<bool> noPresetsEffects;
    bool noPresetsInstrument{};
    juce::TextButton instrumentOutputs;
    juce::Slider wetMix;
    juce::Label wetLabel;
    bool mixDragging{};
    ParallelRack parallelRack;             // the shown rack's parallel chains
    std::vector<int> effectChains;         // the chain of each of the shown rack's FX
    juce::StringArray effectNames;
    juce::Component::SafePointer<PatcherPane> openPatcher;
    bool shownTrack{}; int shownPostFader{};   // REQ-27
    PluginBrowser browser;
    PluginLibraryView library;
    juce::TextButton libraryButton;
    bool libraryMode{false};
    std::vector<juce::Component*> hiddenByLibrary;
    juce::TextButton scan,cancelScan,addInstrument,addEffect,rename,open,bypass,sidechain,impulse,up,down,remove,presets,mastering,assistant,rackPreset,macroVariations,parallel;
    std::vector<std::uint64_t> convolutionSlots;
    std::array<juce::Slider,rackMacroCount> macroKnobs;
    std::array<juce::TextButton,rackMacroCount> macroNames;
    juce::String macroGesture;
    int nextMacroGesture{};
    juce::String keyName(KeySource from,int i) const {
        const auto slotName=[&](const auto& names,const juce::String& fallback){
            const auto& n=names[static_cast<std::size_t>(i)]; return n.isNotEmpty()?n:fallback; };
        switch(from){
        case KeySource::bus: return i<maxBuses?slotName(keyBusNames,locale::tr(locale::Id::plgABus)):locale::tr(locale::Id::plgABus);
        case KeySource::returnTrack: return i<maxReturns?slotName(keyReturnNames,locale::tr(locale::Id::plgAReturn)):locale::tr(locale::Id::plgAReturn);
        case KeySource::trackPostFader:
        case KeySource::track: break;
        }
        const auto track=i<trackNames.size()?trackNames[i]:say(locale::Id::plgTrackN,juce::String(i+1));
        return from==KeySource::trackPostFader?say(locale::Id::plgAfterFader,track):track;
    }
    juce::StringArray trackNames;
    std::array<juce::String,maxBuses> keyBusNames{};
    std::array<juce::String,maxReturns> keyReturnNames{};
    std::vector<std::pair<KeySource,int>> keyOf;   // each effect's key, as last shown
    juce::Label status;
    bool scanning{},preflightEnabled{true},sandboxEnabled{false},sandboxInstruments{false},startupScan{true};
};
}
