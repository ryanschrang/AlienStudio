#pragma once
#include "DiagnosticLog.h"
#include "AraWire.h"
#include "PluginRuntime.h"
#include "PluginScan.h"
#include "PluginPresets.h"
#include "PluginVersions.h"
#include "PluginState.h"
#include "ParameterAutomation.h"
#include "SandboxPlugin.h"
#include "StockEffectEditors.h"
#include "PluginEditorTabs.h"
#include "WindowChrome.h"
#include <juce_gui_extra/juce_gui_extra.h>
#include <functional>
#include <map>
#include <optional>
#include <set>

namespace alien {
// Stock effects are recreated from their identifier, with no plugin scan or file.
inline std::unique_ptr<juce::AudioProcessor> instantiateStock(
    const juce::PluginDescription& description, const PluginState& state, bool instrument, juce::String& error) {
    if (instrument != description.isInstrument) {
        error = instrument ? "Stock effects go in FX slots, not the instrument slot"
                           : description.name + " goes in a track's instrument slot, not an FX slot";
        return {};
    }
    auto effect = instrument ? stock::createInstrument(description.fileOrIdentifier) : stock::create(description.fileOrIdentifier);
    if (!effect) { error="Unknown stock effect \""+description.fileOrIdentifier+"\" (saved by a newer Alien Studio?)"; return {}; }
    if (state.stateBase64.isNotEmpty()) {
        juce::MemoryBlock bytes;
        if (!bytes.fromBase64Encoding(state.stateBase64)) { error="Invalid plugin state data"; return {}; }
        effect->setStateInformation(bytes.getData(),static_cast<int>(bytes.getSize()));
    }
    error.clear(); return effect;
}
// Creates the plugin object. A function, so tests can stand in for the real hosted-format loader.
using PluginFactory = std::function<std::unique_ptr<juce::AudioProcessor>(const juce::PluginDescription&, double rate, int blockSize, juce::String& error)>;
// REQ-02: loads a plugin for a track's MIDI effect slot. It must say it is a MIDI effect or makes MIDI; its buses are
// left as they are. A crash or exception leaves it unloaded (the instance is then abandoned, as instantiatePlugin does).
inline std::unique_ptr<juce::AudioProcessor> instantiateMidiEffect(const PluginState& state, double rate, juce::String& error,
                                                                   const PluginFactory& factory, fault::Fault* faultOut) {
    juce::PluginDescription description;
    const auto xml = juce::parseXML(state.descriptionXml);
    if (!xml || !description.loadFromXml(*xml) || description.isInstrument) { error = "Invalid MIDI effect description"; return {}; }
    struct Attempt { juce::AudioProcessor* plugin{}; juce::String error; bool accepted{}; } attempt;
    fault::Fault fault;
    const bool completed = fault::guarded([&] {
        auto created = factory(description, rate, PluginRuntime::blockSize, attempt.error);
        attempt.plugin = created.release();
        if (attempt.plugin == nullptr) return;
        if (!attempt.plugin->isMidiEffect() && !attempt.plugin->producesMidi()) { attempt.error = "This plugin makes no MIDI, so it cannot be a MIDI effect"; return; }
        juce::MemoryBlock bytes;
        if (state.stateBase64.isNotEmpty()) {
            if (!bytes.fromBase64Encoding(state.stateBase64)) { attempt.error = "Invalid plugin state data"; return; }
            attempt.plugin->setStateInformation(bytes.getData(), static_cast<int>(bytes.getSize()));
        }
        attempt.accepted = true;
    }, fault);
    if (faultOut != nullptr) *faultOut = fault;
    if (!completed) { error = "The plugin crashed while loading"; return {}; }
    std::unique_ptr<juce::AudioProcessor> plugin(attempt.plugin);
    if (!attempt.accepted) { error = attempt.error.isNotEmpty() ? attempt.error : juce::String("The plugin could not be loaded"); return {}; }
    return plugin;
}
inline std::unique_ptr<juce::AudioProcessor> createHostedInstance(const juce::PluginDescription& description, double rate, int blockSize, juce::String& error) {
    juce::AudioPluginFormatManager formats; addHostingFormats(formats);
    return formats.createPluginInstance(description,rate,blockSize,error);
}
// Historical name kept for call sites and tests; same as createHostedInstance.
inline std::unique_ptr<juce::AudioProcessor> createVst3Instance(const juce::PluginDescription& description, double rate, int blockSize, juce::String& error) {
    return createHostedInstance(description, rate, blockSize, error);
}
namespace detail {
// Everything here runs code that belongs to the plugin, so the caller wraps it in a FaultGuard.
// The channels the runtime can run (PluginRuntime::process): an instrument with a stereo output (and an input it
// cannot switch off, fed silence), or an effect with a mono or stereo input and output (a mono one runs on L+R).
// An instrument that keeps more outputs than it lets the host switch off (BFD Player keeps all 32) is run with all of
// them and heard on its first two, up to PluginRuntime::maxPluginChannels.
inline bool supportedChannels(int inputs, int outputs, bool instrument) noexcept {
    if (instrument) return outputs >= 2 && outputs <= PluginRuntime::maxPluginChannels && inputs >= 0 && inputs <= PluginRuntime::maxPluginChannels;
    return (outputs == 1 || outputs == 2) && (inputs == 1 || inputs == 2);
}
inline constexpr const char* unsupportedLayout =
    "Alien Studio hosts instruments with a stereo output and effects with a mono or stereo input and output; this plugin offers none of these";
// True when the plugin accepted one of the host's layouts and its saved state. Extra buses (sidechains, more outputs)
// are switched off. Instruments try no input, then a stereo input they cannot switch off (BFD Player); effects try
// stereo, then mono in and out, then mono in and stereo out (a mono-only effect).
inline bool configureVst3(juce::AudioProcessor& plugin, const PluginState& state, bool instrument, juce::String& error,
                          bool keepAux = false) {
    plugin.enableAllBuses();
    const auto original = plugin.getBusesLayout();
    const auto accepts = [&](const juce::AudioChannelSet& in, const juce::AudioChannelSet& out) {
        auto layout = original;
        for (int i=1;i<layout.inputBuses.size();++i) layout.inputBuses.getReference(i)=juce::AudioChannelSet::disabled();
        for (int i=1;i<layout.outputBuses.size();++i) layout.outputBuses.getReference(i)=juce::AudioChannelSet::disabled();
        if (!layout.inputBuses.isEmpty()) layout.inputBuses.getReference(0)=in;
        if (!layout.outputBuses.isEmpty()) layout.outputBuses.getReference(0)=out;
        return plugin.setBusesLayout(layout) && supportedChannels(plugin.getTotalNumInputChannels(), plugin.getTotalNumOutputChannels(), instrument);
    };
    const auto withAux = [&](const juce::AudioChannelSet& input) {
        auto layout = original;
        for (int i = 0; i < layout.inputBuses.size(); ++i)
            layout.inputBuses.getReference(i) = i == 0 ? input : juce::AudioChannelSet::disabled();
        if (layout.outputBuses.size() < 2) return false;
        layout.outputBuses.getReference(0) = juce::AudioChannelSet::stereo();
        int channels = 2;
        for (int i = 1; i < layout.outputBuses.size(); ++i) {
            auto& bus = layout.outputBuses.getReference(i);
            if (bus.size() > 2 || channels + bus.size() > PluginRuntime::maxPluginChannels)
                bus = juce::AudioChannelSet::disabled();
            channels += bus.size();
        }
        return channels > 2 && plugin.setBusesLayout(layout)
            && supportedChannels(plugin.getTotalNumInputChannels(), plugin.getTotalNumOutputChannels(), true);
    };
    // Last, an instrument as it comes, if its main output is stereo: some refuse any change to their buses.
    const auto asItIs = [&] {
        return original.getMainOutputChannelSet() == juce::AudioChannelSet::stereo() && plugin.setBusesLayout(original)
            && supportedChannels(plugin.getTotalNumInputChannels(), plugin.getTotalNumOutputChannels(), true);
    };
    const auto stereo = juce::AudioChannelSet::stereo(), mono = juce::AudioChannelSet::mono(), none = juce::AudioChannelSet::disabled();
    // Steinberg's multi-output instruments (HALion Sonic, Groove Agent SE) write into outputs that are switched off,
    // for which JUCE passes no memory, so they crash: they keep their outputs on and are heard on the first two.
    const auto* hosted = dynamic_cast<const juce::AudioPluginInstance*>(&plugin);
    const bool needsOutputs = instrument && ! keepAux && hosted && hosted->getPluginDescription().manufacturerName.startsWith("Steinberg");
    const bool accepted = instrument ? ((keepAux || needsOutputs) && (withAux(none) || withAux(stereo)))
                                        || accepts(none, stereo) || accepts(stereo, stereo) || asItIs()
                                     : accepts(stereo, stereo) || accepts(mono, mono) || accepts(mono, stereo);
    if (!accepted) { error=unsupportedLayout; return false; }
    juce::MemoryBlock bytes;
    if (state.stateBase64.isNotEmpty()) {
        if (!bytes.fromBase64Encoding(state.stateBase64)) { error="Invalid plugin state data"; return false; }
        // A slot that was an ARA insert also holds ARA data (PARITY-38), which only the sandbox reads.
        const auto own = ara::unpackSlotState(static_cast<const std::uint8_t*>(bytes.getData()), bytes.getSize()).plugin;
        plugin.setStateInformation(own.data(),static_cast<int>(own.size()));
    }
    if (!supportedChannels(plugin.getTotalNumInputChannels(), plugin.getTotalNumOutputChannels(), instrument)) { error="Plugin state requested an unsupported bus layout"; return false; }
    if (plugin.getLatencySamples() > PluginRuntime::maxDelay) { error="Plugin latency exceeds the 96,000-sample host limit"; return false; }
    return true;
}
} // namespace detail
// A plugin that crashes or throws while loading is reported and left unloaded; the saved
// description and state stay in the project. `faultOut`, if given, receives what went wrong.
inline std::unique_ptr<juce::AudioProcessor> instantiatePlugin(
    const PluginState& state, bool instrument, double rate, juce::String& error,
    const PluginFactory& factory = &createVst3Instance, fault::Fault* faultOut = nullptr, bool keepAux = false) {
    juce::PluginDescription description;
    auto xml = juce::parseXML(state.descriptionXml);
    if (xml && description.loadFromXml(*xml) && stock::isStock(description)) return instantiateStock(description,state,instrument,error);
    if (!xml || !description.loadFromXml(*xml) || !isHostedPluginFormat(description.pluginFormatName)) {
        error = "Invalid hosted plugin description";
        return {};
    }
    if (description.isInstrument != instrument) { error="Choose an instrument for the instrument slot, or an effect for FX"; return {}; }
    // From here on the plugin's code is running. The instance is held as a plain pointer: if it
    // faults half way through, no destructor may run on it.
    struct Attempt { juce::AudioProcessor* plugin{}; juce::String error; bool accepted{}; } attempt;
    fault::Fault fault;
    const bool completed = fault::guarded([&] {
        auto created = factory(description,rate,PluginRuntime::blockSize,attempt.error);
        if (!created) return;
        attempt.plugin = created.release();
        attempt.accepted = detail::configureVst3(*attempt.plugin,state,instrument,attempt.error,keepAux);
    },fault);
    const auto name = description.name.isNotEmpty() ? description.name : juce::String("This plugin");
    if (!completed) {
        if (attempt.plugin != nullptr) { std::unique_ptr<juce::AudioProcessor> parked(attempt.plugin); PluginRuntime::quarantine(parked); }
        error = name + " crashed while loading (" + juce::String(fault::describe(fault)) + "), so it was not loaded. Its saved settings are kept.";
        if (faultOut != nullptr) *faultOut = fault;
        return {};
    }
    if (attempt.plugin == nullptr) { error = attempt.error.isNotEmpty() ? attempt.error : name + " could not be created"; return {}; }
    if (!attempt.accepted) {
        error = attempt.error;
        fault::Fault ignored;
        juce::AudioProcessor* const rejected = attempt.plugin;
        if (!fault::guarded([&]{ delete rejected; },ignored)) error += " (and it crashed while being unloaded)";
        return {};
    }
    error.clear(); return std::unique_ptr<juce::AudioProcessor>(attempt.plugin);
}

// Prepares a preset on an isolated instance. The playing processor is never changed.
// All plugin calls, including cleanup, are guarded; a failed instance is quarantined.
inline juce::String preparePluginPreset(const PluginState& source, bool instrument,
    const plugin_presets::Preset& preset, double rate, juce::String& state,
    const PluginFactory& factory = &createVst3Instance) {
    state.clear();
    juce::String why;
    auto plugin = instantiatePlugin(source, instrument, rate, why, factory);
    if (!plugin) return why;
    juce::MemoryBlock bytes;
    fault::Fault fault;
    const bool completed = fault::guarded([&] {
        plugin->setRateAndBufferSizeDetails(rate, PluginRuntime::blockSize);
        plugin->prepareToPlay(rate, PluginRuntime::blockSize);
        why = plugin_presets::load(*plugin, preset);
        if (why.isNotEmpty()) return;
        if (!detail::supportedChannels(plugin->getTotalNumInputChannels(), plugin->getTotalNumOutputChannels(), instrument)
            || plugin->getLatencySamples() > PluginRuntime::maxDelay) {
            why = "The preset requests an unsupported channel layout or latency.";
            return;
        }
        plugin->getStateInformation(bytes);
    }, fault);
    if (!completed) {
        PluginRuntime::quarantine(plugin);
        return "The plugin failed while preparing the preset (" + juce::String(fault::describe(fault)) + "). Its previous sound is kept.";
    }
    if (!fault::guarded([&] { plugin->releaseResources(); }, fault)) {
        PluginRuntime::quarantine(plugin);
        return "The plugin failed while releasing the preset preview. Its previous sound is kept.";
    }
    auto* raw = plugin.release();
    if (!fault::guarded([&] { delete raw; }, fault))
        return "The plugin failed while closing the preset preview. Its previous sound is kept.";
    if (why.isNotEmpty()) return why;
    if (bytes.getSize() > static_cast<std::size_t>(maxStateCharsFor(source.descriptionXml) / 4 * 3))
        return "The preset exceeds the saved plugin state limit.";
    state = bytes.toBase64Encoding();
    return {};
}

class PluginHost : private juce::AudioProcessorListener {
public:
    // logFile: where problems are written (empty = nowhere). factory: how VST3 plugins are made.
    explicit PluginHost(PluginRuntime& engineRuntime, juce::File logFile = {}, PluginFactory pluginFactory = &createVst3Instance)
        : runtime(engineRuntime), log(std::move(logFile)), factory(std::move(pluginFactory)) {}
    ~PluginHost() { closeEditors(); clearListeners(); }
    // Message thread: called with a readable description whenever a plugin is found to have failed.
    std::function<void(const juce::String&)> onProblem;
    std::function<void(const automation::ParameterTarget&)> onParameterTouched;
    // REQ-07: the other track racks a hand-turned parameter on `rack` is also set on.
    std::function<std::vector<int>(int rack)> linkedRacks;
    // Message thread: called from poll() with what latencyProblems() found (T1-04 D13). Unset, poll() leaves
    // them for whoever calls latencyProblems() (an export does, after its render).
    std::function<void(const juce::String&)> onLatencyProblem;
    // Message thread: asked before a VST3 plugin is loaded into the session. An empty answer means go ahead;
    // anything else is the reason it must not be (the slot stays in the project with its saved settings).
    std::function<juce::String(const juce::PluginDescription&)> preflight;
    // Message thread: the next restore leaves every plugin that is not a stock one unloaded, for a project opened
    // with plugins off. Its slot keeps the saved state, as a missing plugin's does.
    bool externalPluginsOff{};
    // Message thread: a plugin crashed while being hosted (while loading, preparing, processing, saving its
    // state, answering a query or with its editor). Given its saved description and what happened; answers
    // true if the plugin is now blocked from loading again, which the report then says.
    std::function<bool(const juce::String& descriptionXml, const juce::String& why)> onCrash;

    struct EditorWindow final : juce::DocumentWindow {
        explicit EditorWindow(const juce::String& title) : juce::DocumentWindow(title,juce::Colour(0xff17181c),juce::DocumentWindow::closeButton) { setUsingNativeTitleBar(true); }
        void visibilityChanged() override { DocumentWindow::visibilityChanged(); ui::applyBrandTitleBar(*this); }
        void closeButtonPressed() override { setVisible(false); }
    };
    // Direct MIDI learn from a plug-in's own window: the owner (MainComponent) holds the learn state; each window's
    // bar only asks for it and shows it. `instance` is the persistent instance ID of the window's plug-in.
    struct LearnHooks {
        std::function<void(std::uint64_t instance)> arm;           // Learn pressed (arms this plug-in's parameters only)
        std::function<void()> cancel;                              // Learn pressed again, or the window closed
        std::function<void(std::uint64_t instance)> clear;         // clear the mapping of this plug-in's last-touched parameter
        std::function<bool(std::uint64_t instance)> armed;
        std::function<bool(std::uint64_t instance)> canClear;
        std::function<juce::String(std::uint64_t instance)> status;
    };
    LearnHooks learnHooks;
    // B7 / roadmap 8.2 part 2: when true and sandboxWorker exists, third-party VST3 *effects* load in
    // AlienPluginWorker (out-of-process). Instruments and stock devices stay in-process. Off by default.
    bool sandboxEnabled{false};
    // Part 3: the same for third-party VST3 *instruments*. Only the main stereo output is used; an instrument with aux
    // outputs keeps them only in-process. Off by default; needs sandboxWorker too.
    bool sandboxInstruments{false};
    juce::File sandboxWorker;   // AlienPluginWorker beside the app; empty = defaultSandboxWorkerExecutable()
    // A plug-in's editor under a slim bar: MIDI Learn, Clear, and what is mapped. The editor keeps its own size and
    // gesture handling; the bar only shows the owner's state.
    struct EditorFrame final : juce::Component, private juce::Timer, private juce::ComponentListener {
        static constexpr int barHeight = 28;
        EditorFrame(juce::AudioProcessorEditor* editorToHold, LearnHooks& learnHooksToUse, std::function<std::uint64_t()> instanceOfEditor)
            : editor(editorToHold), hooks(learnHooksToUse), instanceOf(std::move(instanceOfEditor)) {
            addAndMakeVisible(editor);
            editor->addComponentListener(this);
            addAndMakeVisible(learn); addAndMakeVisible(clear); addAndMakeVisible(status);
            learn.setButtonText("MIDI Learn");
            learn.setName("Plug-in MIDI Learn");
            learn.setTooltip("Press, touch a control in this plug-in, then move a knob or fader on your MIDI controller to link them");
            learn.setColour(juce::TextButton::buttonOnColourId, juce::Colour(0xffe0a030));
            learn.onClick = [this] {
                const auto id = instanceOf();
                if (hooks.armed && hooks.armed(id)) { if (hooks.cancel) hooks.cancel(); }
                else if (hooks.arm && id != 0) hooks.arm(id);
                refresh();
            };
            clear.setButtonText("Clear");
            clear.setName("Clear plug-in MIDI mapping");
            clear.setTooltip("Remove the MIDI control linked to the control you touched last in this plug-in");
            clear.onClick = [this] { if (hooks.clear) hooks.clear(instanceOf()); refresh(); };
            status.setFont(juce::FontOptions(12.0f));
            status.setColour(juce::Label::textColourId, juce::Colour(0xffc8cad2));
            status.setMinimumHorizontalScale(0.8f);
            setSize(editor->getWidth(), editor->getHeight() + barHeight);
            refresh();
        }
        // The frame owns the editor: destroying the frame closes the plug-in's editor with it.
        ~EditorFrame() override { editor->removeComponentListener(this); delete editor; }
        void resized() override {
            auto area = getLocalBounds();
            auto bar = area.removeFromTop(barHeight).reduced(4, 2);
            learn.setBounds(bar.removeFromLeft(92));
            bar.removeFromLeft(4);
            clear.setBounds(bar.removeFromLeft(56));
            bar.removeFromLeft(8);
            status.setBounds(bar);
            if (editor->getBounds() != area) editor->setBounds(area);
        }
        void paint(juce::Graphics& g) override { g.fillAll(juce::Colour(0xff17181c)); }
        void visibilityChanged() override {
            if (isShowing()) startTimerHz(10);
            else { stopTimer(); if (hooks.armed && hooks.cancel && hooks.armed(instanceOf())) hooks.cancel(); }
        }
        void parentHierarchyChanged() override { visibilityChanged(); }
    private:
        void timerCallback() override { refresh(); }
        void componentMovedOrResized(juce::Component&, bool, bool wasResized) override {
            if (wasResized && editor->getWidth() > 0 && editor->getBounds() != getLocalBounds().withTrimmedTop(barHeight))
                setSize(editor->getWidth(), editor->getHeight() + barHeight);   // the plug-in resized its own editor
        }
        void refresh() {
            const auto id = instanceOf();
            const bool armed = hooks.armed && hooks.armed(id);
            learn.setToggleState(armed, juce::dontSendNotification);
            learn.setButtonText(armed ? "Cancel" : "MIDI Learn");
            learn.setEnabled(id != 0 && hooks.arm != nullptr);
            clear.setEnabled(!armed && hooks.canClear && hooks.canClear(id));
            const auto text = hooks.status ? hooks.status(id) : juce::String();
            if (status.getText() != text) status.setText(text, juce::dontSendNotification);
        }
        juce::AudioProcessorEditor* editor;   // this frame's child, deleted with it
        LearnHooks& hooks;
        std::function<std::uint64_t()> instanceOf;
        juce::TextButton learn, clear;
        juce::Label status;
    };
    // Caller detaches audio first. Missing/unsupported instances stay as saved
    // placeholders; never silently substitute another sound or erase state.
    // A plugin that crashes while loading is a placeholder too; the others still load.
    juce::String restore(const std::vector<PluginRackState>& tracks, const PluginRackState& master, double rate) {
        return restore(tracks, master, ReturnRacks{}, rate);
    }
    juce::String restore(const std::vector<PluginRackState>& tracks, const PluginRackState& master, const ReturnRacks& returns, double rate) {
        return restore(tracks, master, returns, BusRacks{}, rate);
    }
    // `keepUnchanged` (REQ-09): a rack already running exactly what is asked for, its plugins' live settings
    // included, is left loaded, so editing one rack does not rebuild every plugin in the project.
    juce::String restore(const std::vector<PluginRackState>& tracks, const PluginRackState& master, const ReturnRacks& returns,
                         const BusRacks& buses, double rate, bool keepUnchanged = false) {
        // Attribute queued processing faults to the processors that are still
        // installed, before any address can name a replacement.
        juce::String previous;
        drain(previous);
        if (previous.isNotEmpty() && onProblem) onProblem(previous);
        closeEditors();
        const PluginRackState empty;
        const auto wanted=[&](int t) -> const PluginRackState& {
            return PluginRuntime::isBus(t)?buses[static_cast<std::size_t>(t-PluginRuntime::busBase)]
                  :PluginRuntime::isReturn(t)?returns[static_cast<std::size_t>(t-PluginRuntime::returnBase)]
                  :t==maxSessionTracks?master:t<static_cast<int>(tracks.size())?tracks[static_cast<std::size_t>(t)]:empty;
        };
        std::array<bool,PluginRuntime::rackCount> keep{};
        if (keepUnchanged && rate==installedRate)
            for (int t=0;t<PluginRuntime::rackCount;++t) keep[static_cast<std::size_t>(t)]=running(t,wanted(t));
        if (std::none_of(keep.begin(),keep.end(),[](bool k){return k;})) { clearListeners(); runtime.clearPadChains(); }
        for (auto& edit:edits) edit.second.held=false;
        installedRate=rate;
        for (int t=0;t<PluginRuntime::rackCount;++t) if (keep[static_cast<std::size_t>(t)]) refreshNames(t,wanted(t).devicesForReload());

        juce::String errors;
        std::erase_if(loadProblems,[&](const auto& problem){
            const int rack=problem.first.first;
            return rack<0 || rack>=PluginRuntime::rackCount || !keep[static_cast<std::size_t>(rack)];
        });
        for (int t=0;t<PluginRuntime::rackCount;++t) {
            if (keep[static_cast<std::size_t>(t)]) continue;
            auto& rack=runtime.racks[static_cast<std::size_t>(t)];
            unlisten(rack);
            if (t < maxSessionTracks) {
                for (auto& pad : runtime.padChains)
                    if ((pad->address-PluginRuntime::padBase)/drumPadCount==t)
                        for (auto& slot : pad->slots) if (slot.processor) slot.processor->removeListener(this);
                runtime.clearPadChains(t);
            }
            installed[static_cast<std::size_t>(t)]=wanted(t).devicesForReload();
            runtime.destroy(rack.instrument,t,-1);
            runtime.destroy(rack.midiEffect,t,PluginRuntime::midiEffectSlot);
            for (int i=0;i<static_cast<int>(rack.effects.size());++i) runtime.destroy(rack.effects[static_cast<std::size_t>(i)],t,PluginRuntime::fxSlot(i));
            for (int l=0;l<maxInstrumentLayers;++l) runtime.destroy(rack.layers[static_cast<std::size_t>(l)],t,PluginRuntime::layerSlotBase+l);
            destroyLayerEffects(rack,t);
            rack={};
            const auto& state=wanted(t);
            if (t < maxSessionTracks) for (const auto& entry : state.padInserts) {
                if (!entry.valid()) continue;
                const int address = PluginRuntime::padAddress(t, entry.pad);
                auto& chain = runtime.ensurePadChain(address);
                loadSlot(chain.slots[static_cast<std::size_t>(entry.slot)], entry.plugin, false, rate, errors, address, entry.slot);
            }
            // Only Session tracks have an instrument; the master, the returns and the buses are effects only.

            rack.instrumentAssigned = t < maxSessionTracks && !state.instrument.descriptionXml.isEmpty();
            if (t < maxSessionTracks && !state.midiEffect.empty())
                loadSlot(rack.midiEffect,state.midiEffect.front(),false,rate,errors,t,PluginRuntime::midiEffectSlot);
            if (t < maxSessionTracks) loadSlot(rack.instrument,state.instrument,true,rate,errors,t,-1);
            // A track's instrument layers (instrument racks part 2): each a slot of its own, with its keys and level.
            rack.layerCount = t < maxSessionTracks ? juce::jmin(static_cast<int>(state.layers.size()),maxInstrumentLayers) : 0;
            for (int l=0;l<rack.layerCount;++l) {
                const auto& layer=state.layers[static_cast<std::size_t>(l)];
                rack.layerSettings[static_cast<std::size_t>(l)]={layer.lowKey,layer.highKey,layer.gain,layer.lowVelocity,layer.highVelocity,layer.transpose};
                loadSlot(rack.layers[static_cast<std::size_t>(l)],layer.instrument,true,rate,errors,t,PluginRuntime::layerSlotBase+l);
                // Its own FX (part 3), in order.
                rack.layerEffectCount[static_cast<std::size_t>(l)]=juce::jmin(static_cast<int>(layer.effects.size()),maxLayerEffects);
                for (int e=0;e<rack.layerEffectCount[static_cast<std::size_t>(l)];++e)
                    loadSlot(rack.layerEffects[static_cast<std::size_t>(l)][static_cast<std::size_t>(e)],layer.effects[static_cast<std::size_t>(e)],false,rate,errors,t,PluginRuntime::layerEffectSlot(l,e));
            }
            rack.effectCount=juce::jmin(static_cast<int>(state.effects.size()),static_cast<int>(rack.effects.size()));
            for (int i=0;i<rack.effectCount;++i) loadSlot(rack.effects[static_cast<std::size_t>(i)],state.effects[static_cast<std::size_t>(i)],false,rate,errors,t,PluginRuntime::fxSlot(i));
            int latency = rack.instrument.processor ? rack.instrument.processor->getLatencySamples() : 0;
            for (int l=0;l<rack.layerCount;++l) {
                int path=0;
                if (const auto& layer=rack.layers[static_cast<std::size_t>(l)]; layer.processor) path=layer.processor->getLatencySamples();
                for (int e=0;e<rack.layerEffectCount[static_cast<std::size_t>(l)];++e)
                    if (const auto& fx=rack.layerEffects[static_cast<std::size_t>(l)][static_cast<std::size_t>(e)]; fx.processor) path+=fx.processor->getLatencySamples();
                latency=std::max(latency,path);
            }
            // Parallel chains (ROADMAP 6.3): the slots keep their places, each tagged with its chain; the chains wait for the slowest.
            rack.parallel=state.parallel;
            if (t < maxSessionTracks) runtime.setPostFader(static_cast<std::size_t>(t), state.postFader);
            for (int i=0;i<rack.effectCount;++i) rack.effectChain[static_cast<std::size_t>(i)]=static_cast<std::uint8_t>(state.effects[static_cast<std::size_t>(i)].chain);
            {
                std::array<int,maxParallelChains> path{};
                for (int i=0;i<rack.effectCount;++i)
                    if (rack.effects[static_cast<std::size_t>(i)].processor) path[rack.parallel.active()?rack.effectChain[static_cast<std::size_t>(i)]:0] += rack.effects[static_cast<std::size_t>(i)].processor->getLatencySamples();
                latency += *std::max_element(path.begin(),path.end());
            }
            if (latency > PluginRuntime::maxDelay) {
                errors += "Rack latency exceeds 96,000 samples; processors left unloaded\n";
                if (rack.instrument.processor) rack.instrument.processor->removeListener(this);
                if (rack.midiEffect.processor) rack.midiEffect.processor->removeListener(this);
                for (auto& slot:rack.effects) if(slot.processor) slot.processor->removeListener(this);
                for (auto& slot:rack.layers) if(slot.processor) slot.processor->removeListener(this);
                for (auto& chain:rack.layerEffects) for (auto& slot:chain) if(slot.processor) slot.processor->removeListener(this);
                runtime.destroy(rack.instrument,t,-1);
                runtime.destroy(rack.midiEffect,t,PluginRuntime::midiEffectSlot);
                for (int i=0;i<static_cast<int>(rack.effects.size());++i) runtime.destroy(rack.effects[static_cast<std::size_t>(i)],t,PluginRuntime::fxSlot(i));
                for (int l=0;l<maxInstrumentLayers;++l) runtime.destroy(rack.layers[static_cast<std::size_t>(l)],t,PluginRuntime::layerSlotBase+l);
                destroyLayerEffects(rack,t);
            }
        }
        brokenEditors.clear();   // those processors are gone (or parked), and their addresses may be reused
        // Automation finds its parameters through these (the callback is detached, as for the slots).
        runtime.parameterBindings = parameterBindings();
        automation::sortBindings(runtime.parameterBindings);
        runtime.reserveAlignment(true);   // the alignment lines fit exactly this set of plugins (T1-04 D)
        drain(errors);           // a plugin that failed while preparing is part of this restore's result
        return errors;
    }
    // What the automation editor offers for one rack: every automatable parameter with a persistent ID, by
    // plugin. Message thread; the calls into the plugins are contained.
    // `rack` is a mixer rack (a track, the master, a return or a bus), or channelRackChoices for every Channel Rack
    // channel's plugin instrument (T1-09), one submenu per channel.
    struct ParameterChoice { automation::ParameterTarget target; juce::String plugin, parameter; };
    static constexpr int channelRackChoices = PluginRuntime::channelBase + PluginRuntime::maxRackChannels;
    std::vector<ParameterChoice> parameterChoices(int rack, std::uint64_t onlyInstance = 0, std::size_t limit = 0, bool withBypass = false) {
        std::vector<ParameterChoice> choices;
        if ((rack < 0 || rack >= PluginRuntime::rackCount) && rack != channelRackChoices) return choices;
        auto collect = [&](PluginRuntime::Slot& slot, int index, int at = -1) {
            if (!slot.processor || slot.faulted.get() || slot.instanceId == 0
                || (onlyInstance != 0 && slot.instanceId != onlyInstance)) return;
            const auto plugin = (at >= 0 ? "Channel " + juce::String(at + 1) + ": "
                                 : index < 0 ? juce::String("Instrument: ")
                                 : PluginRuntime::isLayerSlot(index) ? "Layer " + juce::String(index - PluginRuntime::layerSlotBase + 1) + ": "
                                 : PluginRuntime::isLayerEffectSlot(index) ? "Layer " + juce::String((index - PluginRuntime::layerEffectSlotBase) / maxLayerEffects + 1)
                                     + " FX " + juce::String((index - PluginRuntime::layerEffectSlotBase) % maxLayerEffects + 1) + ": "
                                 : "FX " + juce::String(PluginRuntime::fxIndex(index) + 1) + ": ") + slot.name;
            std::vector<ParameterChoice> found;
            fault::Fault fault;
            if (withBypass) found.push_back({{slot.instanceId, automation::bypassParameterId}, plugin, "Bypass"});   // PARITY-33
            if (!fault::guarded([&] {
                for (auto* p : slot.processor->getParameters()) {
                    auto* hosted = dynamic_cast<juce::HostedAudioProcessorParameter*>(p);
                    if (hosted == nullptr || !hosted->isAutomatable()) continue;
                    automation::ParameterTarget target{slot.instanceId, hosted->getParameterID().toStdString()};
                    if (target.valid()) found.push_back({std::move(target), plugin, hosted->getName(64)});
                    if (limit != 0 && found.size() >= limit) break;
                }
            }, fault)) { runtime.markFaulted(slot, at >= 0 ? PluginRuntime::channelBase + at : rack, index, PluginPhase::query, fault); return; }
            choices.insert(choices.end(), std::make_move_iterator(found.begin()), std::make_move_iterator(found.end()));
        };
        if (rack == channelRackChoices) {
            for (int c = 0; c < PluginRuntime::maxRackChannels; ++c) collect(runtime.rackChannels[static_cast<std::size_t>(c)], -1, c);
            return choices;
        }
        auto& r = runtime.racks[static_cast<std::size_t>(rack)];
        collect(r.instrument, -1);
        for (int l = 0; l < r.layerCount; ++l) {
            collect(r.layers[static_cast<std::size_t>(l)], PluginRuntime::layerSlotBase + l);
            for (int e = 0; e < r.layerEffectCount[static_cast<std::size_t>(l)]; ++e)
                collect(r.layerEffects[static_cast<std::size_t>(l)][static_cast<std::size_t>(e)], PluginRuntime::layerEffectSlot(l, e));
        }
        for (int i = 0; i < r.effectCount; ++i) collect(r.effects[static_cast<std::size_t>(i)], PluginRuntime::fxSlot(i));
        return choices;
    }
    // Sets every macro target of `state` (RACK-01) on rack `rack`'s loaded plugins: each mapped parameter to its place
    // in the target's range for the macro's value. A device or parameter that is not loaded is skipped. Message
    // thread; the calls into the plugins are contained. Answers how many parameters were set.
    int applyMacros(int rack, const PluginRackState& state) {
        const int channel = rack - PluginRuntime::channelBase;   // REQ-29: a plugin channel's instrument
        const bool isChannel = channel >= 0 && channel < PluginRuntime::maxRackChannels;
        if (!isChannel && (rack < 0 || rack >= PluginRuntime::rackCount)) return 0;
        int set = 0;
        auto apply = [&](PluginRuntime::Slot& slot, int index) {
            if (!slot.processor || slot.faulted.get() || slot.instanceId == 0) return;
            fault::Fault fault;
            if (!fault::guarded([&] {
                for (const auto& macro : state.macros)
                    for (const auto& target : macro.targets) {
                        if (target.instance != slot.instanceId) continue;
                        for (auto* p : slot.processor->getParameters()) {
                            auto* hosted = dynamic_cast<juce::HostedAudioProcessorParameter*>(p);
                            if (hosted == nullptr || hosted->getParameterID() != target.parameterId) continue;
                            hosted->setValueNotifyingHost(target.valueAt(macro.value));
                            ++set;
                            break;
                        }
                    }
            }, fault)) runtime.markFaulted(slot, rack, index, PluginPhase::automation, fault);
        };
        if (isChannel) { apply(runtime.rackChannels[static_cast<std::size_t>(channel)], -1); return set; }
        auto& r = runtime.racks[static_cast<std::size_t>(rack)];
        apply(r.instrument, -1);
        for (int l = 0; l < r.layerCount; ++l) {
            apply(r.layers[static_cast<std::size_t>(l)], PluginRuntime::layerSlotBase + l);
            for (int e = 0; e < r.layerEffectCount[static_cast<std::size_t>(l)]; ++e)
                apply(r.layerEffects[static_cast<std::size_t>(l)][static_cast<std::size_t>(e)], PluginRuntime::layerEffectSlot(l, e));
        }
        for (int i = 0; i < r.effectCount; ++i) apply(r.effects[static_cast<std::size_t>(i)], PluginRuntime::fxSlot(i));
        return set;
    }
    // The current value (0 to 1) of a loaded device's parameter, for a new macro target's range. -1 when not loaded.
    float parameterValue(int rack, std::uint64_t instance, const juce::String& parameterId) {
        const int channel = rack - PluginRuntime::channelBase;
        const bool isChannel = channel >= 0 && channel < PluginRuntime::maxRackChannels;
        if ((!isChannel && (rack < 0 || rack >= PluginRuntime::rackCount)) || instance == 0) return -1;
        auto& r = runtime.racks[static_cast<std::size_t>(isChannel ? 0 : rack)];
        float value = -1;
        auto read = [&](PluginRuntime::Slot& slot, int index) {
            if (!slot.processor || slot.faulted.get() || slot.instanceId != instance) return;
            fault::Fault fault;
            if (!fault::guarded([&] {
                for (auto* p : slot.processor->getParameters())
                    if (auto* hosted = dynamic_cast<juce::HostedAudioProcessorParameter*>(p); hosted != nullptr && hosted->getParameterID() == parameterId) value = p->getValue();
            }, fault)) runtime.markFaulted(slot, rack, index, PluginPhase::query, fault);
        };
        if (isChannel) { read(runtime.rackChannels[static_cast<std::size_t>(channel)], -1); return value; }
        read(r.instrument, -1);
        for (int l = 0; l < r.layerCount; ++l) {
            read(r.layers[static_cast<std::size_t>(l)], PluginRuntime::layerSlotBase + l);
            for (int e = 0; e < r.layerEffectCount[static_cast<std::size_t>(l)]; ++e)
                read(r.layerEffects[static_cast<std::size_t>(l)][static_cast<std::size_t>(e)], PluginRuntime::layerEffectSlot(l, e));
        }
        for (int i = 0; i < r.effectCount; ++i) read(r.effects[static_cast<std::size_t>(i)], PluginRuntime::fxSlot(i));
        return value;
    }
    // A compact editor control reads the current normalized value and the processor's
    // own display string. Both calls use the same guarded lifetime/identity path.
    struct ParameterReading { float value{}; juce::String text; };
    std::optional<ParameterReading> parameterReading(const automation::ParameterTarget& target) {
        const auto found = findInstance(target.instance);
        if (!found || found->slot->faulted.get()) return std::nullopt;
        const auto id = juce::String::fromUTF8(target.parameterId.c_str());
        std::optional<ParameterReading> reading;
        fault::Fault fault;
        if (!fault::guarded([&] {
            for (auto* p : found->slot->processor->getParameters())
                if (auto* hosted = dynamic_cast<juce::HostedAudioProcessorParameter*>(p); hosted && hosted->getParameterID() == id) {
                    const auto value = p->getValue();
                    if (std::isfinite(value)) reading = ParameterReading{value, p->getText(value, 20)};
                    break;
                }
        }, fault)) { runtime.markFaulted(*found->slot, found->rack, found->index, PluginPhase::query, fault); return std::nullopt; }
        return reading;
    }
    // P0 WS-5: what the person is doing to a loaded plugin's parameter, found by identity anywhere (a mixer rack's slot
    // or a Channel Rack channel's instrument), for recording its lane; nothing when the plugin or parameter is not
    // loaded. Message thread; the call into the plugin is contained.
    std::optional<automation::ParameterTouch> parameterTouch(const automation::ParameterTarget& target) {
        const auto found = findInstance(target.instance);
        if (!found) return std::nullopt;
        const auto id = juce::String(target.parameterId);
        std::optional<automation::ParameterTouch> touch;
        fault::Fault fault;
        if (!fault::guarded([&] {
            for (auto* p : found->slot->processor->getParameters())
                if (auto* hosted = dynamic_cast<juce::HostedAudioProcessorParameter*>(p); hosted != nullptr && hosted->getParameterID() == id) {
                    touch = automation::ParameterTouch{p->getValue()};
                    break;
                }
        }, fault)) { runtime.markFaulted(*found->slot, found->rack, found->index, PluginPhase::query, fault); return std::nullopt; }
        if (!touch) return std::nullopt;
        if (const auto edit = edits.find({target.instance, target.parameterId}); edit != edits.end()) {
            touch->edited = edit->second.edited;
            touch->moves = edit->second.moves;
            touch->held = edit->second.held;
        }
        return touch;
    }
    // P0 WS-3 part 3: a MIDI control sets a loaded plugin's parameter (0 to 1), found by identity anywhere, as the
    // plugin's own window would: inside a change gesture, so a lane being recorded hears it like a person's edit.
    // False when the plugin or parameter is not loaded. Message thread; the call into the plugin is contained.
    bool setParameterFromControl(const automation::ParameterTarget& target, float value) {
        const auto found = findInstance(target.instance);
        if (!found || !std::isfinite(value)) return false;
        const auto id = juce::String::fromUTF8(target.parameterId.c_str());
        bool set = false;
        const juce::ScopedValueSetter<bool> quiet(controlling, true);
        fault::Fault fault;
        if (!fault::guarded([&] {
            for (auto* p : found->slot->processor->getParameters())
                if (auto* hosted = dynamic_cast<juce::HostedAudioProcessorParameter*>(p); hosted != nullptr && hosted->getParameterID() == id) {
                    p->beginChangeGesture();
                    p->setValueNotifyingHost(juce::jlimit(0.0f, 1.0f, value));
                    p->endChangeGesture();
                    set = true;
                    break;
                }
        }, fault)) { runtime.markFaulted(*found->slot, found->rack, found->index, PluginPhase::query, fault); return false; }
        return set;
    }
    // The parameter last touched in a plugin's own window (a change gesture begun there, never one a MIDI control
    // made), with "Plugin: Parameter" for a menu; nothing when none was, or its plugin is no longer loaded.
    std::optional<std::pair<automation::ParameterTarget, juce::String>> lastTouchedParameter() {
        if (!lastTouched) return std::nullopt;
        const auto found = findInstance(lastTouched->instance);
        if (!found) return std::nullopt;
        const auto id = juce::String::fromUTF8(lastTouched->parameterId.c_str());
        std::optional<std::pair<automation::ParameterTarget, juce::String>> result;
        fault::Fault fault;
        if (!fault::guarded([&] {
            for (auto* p : found->slot->processor->getParameters())
                if (auto* hosted = dynamic_cast<juce::HostedAudioProcessorParameter*>(p); hosted != nullptr && hosted->getParameterID() == id) {
                    result = std::pair{*lastTouched, found->slot->processor->getName() + ": " + p->getName(48)};
                    break;
                }
        }, fault)) { runtime.markFaulted(*found->slot, found->rack, found->index, PluginPhase::query, fault); return std::nullopt; }
        return result;
    }
    // The places besides the tracks whose plugins the automation editor offers (T1-09), by rack number for
    // parameterChoices, with a name: the master, each return and group bus in use, and the Channel Rack.
    template <class Document>
    static std::vector<std::pair<int, juce::String>> automationTargets(const Document& d) {
        std::vector<std::pair<int, juce::String>> targets{{PluginRuntime::masterIndex, "Master"}};
        for (int r = 0; r < maxReturns; ++r)
            if (const auto& ret = d.returns[static_cast<std::size_t>(r)]; ret.used) targets.push_back({PluginRuntime::returnIndex(r), ret.name});
        for (int b = 0; b < maxBuses; ++b)
            if (const auto& bus = d.buses[static_cast<std::size_t>(b)]; bus.used)
                targets.push_back({PluginRuntime::busIndex(b), bus.name.isNotEmpty() ? bus.name : "Bus " + juce::String(b + 1)});
        targets.push_back({channelRackChoices, "Channel Rack"});
        // PARITY-33: each channel by itself, for its volume, pan and mute lanes.
        for (int c = 0; c < d.channelRack.channelCount; ++c)
            targets.push_back({PluginRuntime::channelBase + c, "Channel " + juce::String(c + 1) + ": "
                + juce::String::fromUTF8(d.channelRack.info[static_cast<std::size_t>(c)].name.c_str())});
        return targets;
    }
    // Message thread only; callers detach audio, as for restore/snapshot. Never
    // invent an index-based ID for plugins without persistent parameter IDs.
    std::vector<automation::ParameterBinding> parameterBindings() {
        std::vector<automation::ParameterBinding> bindings;
        runtime.bypassBindings.clear();
        auto collect = [&](PluginRuntime::Slot& slot, int rack, int index) {
            if (!slot.processor || slot.faulted.get() || slot.instanceId == 0) return;
            runtime.bypassBindings.push_back({slot.instanceId, automation::bypassParameterId, rack, index, 0});
            fault::Fault fault;
            std::vector<automation::ParameterBinding> found;
            if (!fault::guarded([&] {
                const auto& parameters = slot.processor->getParameters();
                for (int i = 0; i < parameters.size(); ++i) {
                    auto* p = dynamic_cast<juce::HostedAudioProcessorParameter*>(parameters[i]);
                    if (!p || !p->isAutomatable()) continue;
                    auto id = p->getParameterID().toStdString();
                    if (automation::ParameterTarget{slot.instanceId, id}.valid())
                        found.push_back({slot.instanceId, std::move(id), rack, index, i});
                }
            }, fault)) { runtime.markFaulted(slot, rack, index, PluginPhase::query, fault); return; }
            bindings.insert(bindings.end(), std::make_move_iterator(found.begin()), std::make_move_iterator(found.end()));
        };
        for (int r = 0; r < PluginRuntime::rackCount; ++r) {
            auto& rack = runtime.racks[static_cast<std::size_t>(r)];
            collect(rack.instrument, r, -1);
            for (int l = 0; l < rack.layerCount; ++l) {
                collect(rack.layers[static_cast<std::size_t>(l)], r, PluginRuntime::layerSlotBase + l);
                for (int e = 0; e < rack.layerEffectCount[static_cast<std::size_t>(l)]; ++e)
                    collect(rack.layerEffects[static_cast<std::size_t>(l)][static_cast<std::size_t>(e)], r, PluginRuntime::layerEffectSlot(l, e));
            }
            for (int i = 0; i < rack.effectCount; ++i) collect(rack.effects[static_cast<std::size_t>(i)], r, PluginRuntime::fxSlot(i));
        }
        for (int c = 0; c < PluginRuntime::maxRackChannels; ++c)
            collect(runtime.rackChannels[static_cast<std::size_t>(c)], PluginRuntime::channelBase + c, -1);
        automation::sortBindings(runtime.bypassBindings);
        return bindings;
    }
    // The Channel Rack's plugin instruments (T1-09), by channel: loaded like a track's instrument (the safety
    // check, the blocklist and crash containment all apply). Callers detach audio, as for restore.
    juce::String restoreRackChannels(const std::vector<PluginState>& channels, double rate) {
        juce::String errors;
        for (int c=0;c<PluginRuntime::maxRackChannels;++c) {
            auto& slot=runtime.rackChannels[static_cast<std::size_t>(c)];
            if (slot.processor) slot.processor->removeListener(this);
            runtime.destroy(slot,PluginRuntime::channelBase+c,-1);
            slot={};
            loadProblems.erase({PluginRuntime::channelBase+c,-1});
            if (c<static_cast<int>(channels.size())) loadSlot(slot,channels[static_cast<std::size_t>(c)],true,rate,errors,PluginRuntime::channelBase+c,-1);
        }
        // The rack's instruments can be automated too, so automation looks them up again.
        runtime.parameterBindings = parameterBindings();
        automation::sortBindings(runtime.parameterBindings);
        runtime.reserveAlignment(true);
        drain(errors);
        return errors;
    }
    // The state of each loaded rack-channel instrument that is working, by instance identity (a failed one keeps
    // what was saved before it failed). Callers detach audio.
    std::vector<std::pair<std::uint64_t,juce::String>> rackChannelStates() {
        std::vector<std::pair<std::uint64_t,juce::String>> states;
        for (int c=0;c<PluginRuntime::maxRackChannels;++c) {
            auto& slot=runtime.rackChannels[static_cast<std::size_t>(c)];
            if (!slot.processor || slot.faulted.get() || slot.instanceId==0) continue;
            juce::MemoryBlock bytes; fault::Fault fault;
            if (!fault::guarded([&]{ slot.processor->getStateInformation(bytes); },fault)) { runtime.markFaulted(slot,PluginRuntime::channelBase+c,-1,PluginPhase::saveState,fault); continue; }
            states.emplace_back(slot.instanceId,bytes.toBase64Encoding());
        }
        return states;
    }
    // Copies each plugin's state into the rack states. A plugin that has failed keeps the state
    // saved before the failure: asking a broken plugin for its state would only break it more.
    void snapshot(std::vector<PluginRackState>& tracks, PluginRackState& master) { ReturnRacks unused; snapshot(tracks, master, unused); }
    void snapshot(std::vector<PluginRackState>& tracks, PluginRackState& master, ReturnRacks& returns) { BusRacks unused; snapshot(tracks, master, returns, unused); }
    void snapshot(std::vector<PluginRackState>& tracks, PluginRackState& master, ReturnRacks& returns, BusRacks& buses) {
        for (int t=0;t<PluginRuntime::rackCount;++t) {
            if (t<maxSessionTracks && t>=static_cast<int>(tracks.size())) continue;
            auto& state=PluginRuntime::isBus(t)?buses[static_cast<std::size_t>(t-PluginRuntime::busBase)]
                       :PluginRuntime::isReturn(t)?returns[static_cast<std::size_t>(t-PluginRuntime::returnBase)]

                       :t==maxSessionTracks?master:tracks[static_cast<std::size_t>(t)];
            auto& rack=runtime.racks[static_cast<std::size_t>(t)];
            if (t < maxSessionTracks) for (auto& entry : state.padInserts) {
                const int address = PluginRuntime::padAddress(t, entry.pad);
                if (auto* live = slotAt(address, entry.slot)) capture(*live, entry.plugin, address, entry.slot);
            }
            capture(rack.instrument,state.instrument,t,-1);
            if (!state.midiEffect.empty()) capture(rack.midiEffect,state.midiEffect.front(),t,PluginRuntime::midiEffectSlot);
            for (std::size_t l=0;l<state.layers.size() && l<static_cast<std::size_t>(rack.layerCount);++l) {
                capture(rack.layers[l],state.layers[l].instrument,t,PluginRuntime::layerSlotBase+static_cast<int>(l));
                auto& fx=state.layers[l].effects;
                for (std::size_t e=0;e<fx.size() && e<static_cast<std::size_t>(rack.layerEffectCount[l]);++e)
                    capture(rack.layerEffects[l][e],fx[e],t,PluginRuntime::layerEffectSlot(static_cast<int>(l),static_cast<int>(e)));
            }
            for (std::size_t i=0;i<state.effects.size() && i<rack.effects.size();++i) capture(rack.effects[i],state.effects[i],t,PluginRuntime::fxSlot(static_cast<int>(i)));
        }
    }
    // A keyed effect gets its second input bus switched on in stereo (a stock compressor or gate, or a
    // VST3 effect with a sidechain input). An effect without one, or one that refuses, stays unkeyed.
    static void applySidechain(PluginRuntime::Slot& slot,const PluginState& state,int index) {
        slot.keyIndex=-1; slot.keyFrom=KeySource::track;
        if (index<0 || index==PluginRuntime::midiEffectSlot || PluginRuntime::isLayerSlot(index) || PluginRuntime::isLayerEffectSlot(index) || !slot.processor || slot.processor->getBusCount(true)<2) return;
        auto layout=slot.processor->getBusesLayout();
        layout.inputBuses.getReference(1)=state.sidechain>=0?juce::AudioChannelSet::stereo():juce::AudioChannelSet::disabled();
        if (slot.processor->setBusesLayout(layout) && state.sidechain>=0) { slot.keyIndex=state.sidechain; slot.keyFrom=state.sidechainFrom; }
    }
    // Whether the effect in this slot has a sidechain input to key.
    bool hasSidechainInput(int rack,int index) const {
        if (rack<0 || rack>=PluginRuntime::rackCount || index<0 || index>=static_cast<int>(runtime.racks[0].effects.size())) return false;
        const auto& slot=runtime.racks[static_cast<std::size_t>(rack)].effects[static_cast<std::size_t>(index)];
        return slot.processor && slot.processor->getBusCount(true)>=2;
    }
    // The notes the ARA plug-in in this slot has for a Song clip; `problem` says why there are none to read.
    std::vector<ara::Note> araNotes(int track,int slot,std::uint32_t region,juce::String& problem) {
        auto* found=slotAt(track,slot);
        auto* sandboxed=found!=nullptr?dynamic_cast<SandboxedPlugin*>(found->processor.get()):nullptr;
        if (sandboxed==nullptr) { problem="No ARA plug-in is ready on this track."; return {}; }
        return sandboxed->araNotes(region,problem);
    }
    // Opens (or raises) a plugin's editor. Returns an empty string on success, otherwise a message
    // for the user; the failure is also logged. An editor that crashes while opening is contained.
    // A Channel Rack channel's instrument is rack PluginRuntime::channelBase + channel, slot -1.
    juce::String openEditor(int track,int slot,std::uint32_t araRegion=0) {
        auto* found=slotAt(track,slot);
        if (found==nullptr) return {};
        auto& entry=*found;
        auto* processor=entry.processor.get();
        // Say why nothing opens: a silent button looks broken.
        if (!processor) return entry.name.isNotEmpty() ? slotLabel(entry,track,slot)+" is not loaded, so it has no editor to open."
                                                       : juce::String("There is no plugin in this slot to open. Choose one in the browser above and add it.");
        const auto label=slotLabel(entry,track,slot);
        if (entry.faulted.get()) return report("warn",label+" has failed and is switched off, so its editor cannot be opened. Remove it, or reload the plugins, to try it again.");
        if (auto* sandboxed=dynamic_cast<SandboxedPlugin*>(processor)) {   // its window belongs to the worker
            juce::String error;
            return sandboxed->showEditor(araRegion,error) ? juce::String() : report("error",label+": "+error);
        }
        if (brokenEditors.count(processor)!=0) return report("warn",label+"'s editor crashed earlier in this session and is not opened again. Restart Alien Studio to try it again.");
        // One editor per processor. Closing hides it; rack restore destroys it
        // before the processor, avoiding editor/instance lifetime races.
        for (auto& e:editors) if (e.first==processor) { e.second->setVisible(true); e.second->toFront(true); return {}; }
        if (auto* tabs=editorTabs(); tabs!=nullptr && tabs->select(processor)) { tabWindow->setVisible(true); tabWindow->toFront(true); return {}; }
        const bool tabbed=tabbedEditors;
        auto window=tabbed?nullptr:std::make_unique<EditorWindow>(processor->getName());
        juce::AudioProcessorEditor* editor=nullptr; fault::Fault fault;
        const bool created=fault::guarded([&]{
            editor=processor->createEditorAndMakeActive();
            if (editor==nullptr) editor=new juce::GenericAudioProcessorEditor(*processor);
        },fault);
        if (!created) { brokenEditors.insert(processor); return report("error",label+" failed while opening its editor ("+juce::String(fault::describe(fault))+"). Its audio is still running, but save your work: the plugin may be unstable."); }
        if (editor==nullptr) return report("error",label+" did not provide an editor.");
        const bool shown=fault::guarded([&]{
            std::unique_ptr<juce::Component> content;
            if (PluginRuntime::isPad(track)) content.reset(editor);
            else content=std::make_unique<EditorFrame>(editor, learnHooks, [this, processor]() -> std::uint64_t {
                const auto found = findSlot(processor);
                return found && found->slot ? found->slot->instanceId : 0;
            });
            if (tabbed) {
                showInTab(processor,label,std::move(content));
            } else {
                window->setContentOwned(content.release(), true);
                window->setResizable(editor->isResizable(), false);
                window->centreWithSize(window->getWidth(),window->getHeight()); window->setVisible(true);
            }
        },fault);
        if (!shown) {
            brokenEditors.insert(processor);
            // Half-built and attached to the plugin: leaving it alone is the only safe option.
            if (window) window.release();
            else if (auto* tabs=editorTabs(); tabs!=nullptr) tabs->take(tabs->indexOf(processor)).release();
            return report("error",label+" failed while showing its editor ("+juce::String(fault::describe(fault))+"). Its audio is still running, but save your work: the plugin may be unstable.");
        }
        if (window) editors.emplace_back(processor,std::move(window));
        return {};
    }
    // The tracks whose first FX slot is a working, unbypassed ARA insert.
    struct AraInsert { int track{}; SandboxedPlugin* plugin{}; std::uint64_t instance{}; };
    std::vector<AraInsert> araInserts() {
        std::vector<AraInsert> found;
        for (int t = 0; t < maxSessionTracks; ++t)
            for (auto& slot : runtime.racks[static_cast<std::size_t>(t)].effects) {
                auto* plugin = dynamic_cast<SandboxedPlugin*>(slot.processor.get());
                if (plugin != nullptr && plugin->isAra() && !slot.bypass && !slot.faulted.get() && !plugin->hasFailed())
                    found.push_back({t, plugin, slot.instanceId});
                break;   // only the first slot
            }
        return found;
    }

    // Message thread, from the UI timer: reports any plugin the audio thread has switched off.
    void poll() {
        // Hardware devices: take up a finished latency ping or a changed offset before the lines are sized.
        // Sandboxed slots: run the worker watchdog; a dead or stalled worker is restarted and restored (up to 3 times a minute).
        juce::String tooLate;
        const auto collect = [this, &tooLate](PluginRuntime::Slot& slot, int rack, int index) {
            if (!slot.processor || slot.faulted.get()) return;
            if (auto* device = dynamic_cast<stock::ExternalLink*>(slot.processor.get())) device->collectPing();
            if (auto* sandboxed = dynamic_cast<SandboxedPlugin*>(slot.processor.get())) {
                if (sandboxed->service() && !slot.faulted.get()) {
                    fault::Fault fault;
                    fault.kind = fault::Kind::cppException;
                    runtime.markFaulted(slot, rack, index, PluginPhase::process, fault);
                    log.write("fault", slot.name + " (" + where(rack, index) + "): sandboxed plugin worker died or stalled");
                }
                if (sandboxed->takeLateNotice() && !slot.faulted.get())
                    tooLate += report("warn", slotLabel(slot, rack, index) + " could not keep up with the audio in its separate process ("
                        + juce::String(sandboxed->lateBlocks()) + " late blocks), so it is bypassed and the rest keeps playing. "
                        + "A larger audio buffer gives it more time; switch it off and on to try it again.") + "\n";
            }
        };
        for (int r = 0; r < PluginRuntime::rackCount; ++r) {
            auto& rack = runtime.racks[static_cast<std::size_t>(r)];
            collect(rack.instrument, r, -1);
            for (std::size_t i = 0; i < rack.effects.size(); ++i) collect(rack.effects[i], r, PluginRuntime::fxSlot(static_cast<int>(i)));
            for (int l = 0; l < maxInstrumentLayers; ++l)
                for (int e = 0; e < maxLayerEffects; ++e)
                    collect(rack.layerEffects[static_cast<std::size_t>(l)][static_cast<std::size_t>(e)],
                            r, PluginRuntime::layerEffectSlot(l, e));
        }
        for (int c = 0; c < PluginRuntime::maxRackChannels; ++c)
            collect(runtime.rackChannels[static_cast<std::size_t>(c)], PluginRuntime::channelBase + c, -1);
        for (auto& pad : runtime.padChains)
            if (pad != nullptr)
                for (std::size_t i = 0; i < pad->slots.size(); ++i)
                    collect(pad->slots[i], pad->address, static_cast<int>(i));
        // A plugin may report more latency while playing than when it was loaded: grow the alignment
        // stages that are now too short (allocated here, adopted by the callback; T1-04 D).
        runtime.reserveAlignment();
        juce::String text=tooLate; drain(text);
        if (text.isNotEmpty() && onProblem) onProblem(text.trim());
        if (onLatencyProblem) {
            juce::String latency; latencyProblems(latency);
            if (latency.isNotEmpty()) onLatencyProblem(latency.trim());
        }
    }
    // Message thread, from poll() (T1-04 D13). Appends what the user should hear about plugin latency since the
    // last poll: blocks in which the tracks were out of step because a plugin's latency grew while playing (the
    // alignment lines caught up at this poll), and each chain whose plugins now report more latency than
    // maxDelay, which cannot be lined up at all. A chain is named once, until it is back within the limit.
    void latencyProblems(juce::String& text) {
        if (const auto shortfalls = runtime.alignmentShortfalls(); shortfalls != reportedShortfalls) {
            reportedShortfalls = shortfalls;
            text += report("warning", "A plugin's latency grew while playing, so the tracks were out of step for a moment "
                                      "until they were lined up again.") + "\n";
        }
        const auto check = [&](int rack, bool& named) {
            const auto latency = runtime.reportedLatency(rack);
            if (latency <= PluginRuntime::maxDelay) { named = false; return; }
            if (named) return;
            named = true;
            text += report("warning", latencyLimitText(place(rack), latency)) + "\n";
        };
        for (int r = 0; r < PluginRuntime::rackCount; ++r) check(r, overLimit[static_cast<std::size_t>(r)]);
        for (int c = 0; c < PluginRuntime::maxRackChannels; ++c)
            check(PluginRuntime::channelBase + c, overLimitChannels[static_cast<std::size_t>(c)]);
    }
    // T1-04 D18. Message thread, once an offline render (a freeze) has finished with this host: the plugins that
    // failed during it and the chains past the latency limit, as text for the user (each empty when there is
    // nothing). The callbacks are left as they were; a failure is reported once, as by poll().
    struct RenderReport { juce::String failures, latency; };
    RenderReport renderReport() {
        RenderReport out;
        auto problem = std::move(onProblem);
        auto late = std::move(onLatencyProblem);
        onProblem = [&out](const juce::String& text) { out.failures += text + "\n"; };
        onLatencyProblem = nullptr;
        poll();
        onProblem = std::move(problem);
        onLatencyProblem = std::move(late);
        latencyProblems(out.latency);
        out.failures = out.failures.trim();
        out.latency = out.latency.trim();
        return out;
    }
    // What a finished freeze render means for the track (D18). A plugin that failed while rendering was switched
    // off, so the frozen audio would be missing its sound: the freeze stops and the track is left as it was. A
    // chain past the latency limit, or notes the render had no room for (D10, D11), still freeze, with a warning.
    struct FreezeOutcome { bool install{}; juce::String status; };
    static FreezeOutcome freezeOutcome(const RenderReport& report, const juce::String& droppedNotes) {
        if (report.failures.isNotEmpty())
            return {false, "Freeze stopped: a plugin failed while the track was rendering, so the frozen audio would be missing "
                           "its sound. Original track unchanged.\n" + report.failures};
        juce::String status = "Track frozen. Fader, pan, sends and automation remain live; right-click the track header to unfreeze.";
        if (droppedNotes.isNotEmpty()) status += "  WARNING: " + droppedNotes + "; the frozen audio is missing them.";
        if (report.latency.isNotEmpty()) status += "  WARNING: " + report.latency.replace("\n", " ");
        return {true, status};
    }
    // "The plugins on track 2 report 120,000 samples of latency, ..." (place as where() names it).
    static juce::String latencyLimitText(const juce::String& place, std::int64_t latency) {
        const auto count = [](std::int64_t n) {
            juce::String digits(n), out;
            for (int i = 0; i < digits.length(); ++i) { if (i > 0 && (digits.length() - i) % 3 == 0) out << ","; out << digits[i]; }
            return out;
        };
        return "The plugins on " + place + " report " + count(latency) + " samples of latency, more than the "
             + count(PluginRuntime::maxDelay) + " that can be lined up, so " + place + " plays " + count(latency - PluginRuntime::maxDelay)
             + " samples late. Bypass or remove a high-latency plugin there.";
    }
    // Empty when the slot is fine, otherwise a short description for the plugin panel.
    juce::String health(int track,int slot) const {
        const auto* found=const_cast<PluginHost*>(this)->slotAt(track,slot);
        if (found==nullptr) return {};
        const auto& entry=*found;
        if (!entry.processor) {
            const auto found=loadProblems.find({track,slot});
            return found!=loadProblems.end() ? "NOT LOADED - "+found->second : juce::String();
        }
        if (entry.faulted.get()) return "FAILED - switched off";
        if (const auto* sandboxed=dynamic_cast<const SandboxedPlugin*>(entry.processor.get()); sandboxed!=nullptr && sandboxed->bypassedAsLate()) return "TOO SLOW - bypassed";
        if (brokenEditors.count(entry.processor.get())!=0) return "editor crashed";
        return {};
    }
    // Message thread. The presets of the VST3 plugin in a slot: its programs (when it has more than one), then its
    // .vstpreset files from `roots` and its bundle. Empty on success, otherwise a message for the user. `instanceOut`
    // gets the slot's instance id, for loadPreset.
    juce::String presets(int rack,int slot,plugin_presets::Found& out,std::uint64_t& instanceOut,
                         const juce::Array<juce::File>& roots=plugin_presets::standardRoots()) {
        out={}; instanceOut=0;
        auto* found=slotAt(rack,slot);
        if (found==nullptr || !found->processor) return "There is no plugin in that slot.";
        auto& entry=*found;
        const auto label=slotLabel(entry,rack,slot);
        if (entry.faulted.get()) return report("warn",label+" has failed and is switched off, so its presets cannot be loaded.");
        auto* instance=dynamic_cast<juce::AudioPluginInstance*>(entry.processor.get());
        if (instance==nullptr) return "Alien Studio's stock effects have no plugin presets.";
        juce::PluginDescription description; std::vector<plugin_presets::Preset> programs; fault::Fault fault;
        if (!fault::guarded([&]{ description=instance->getPluginDescription(); programs=plugin_presets::programs(*instance); },fault)) {
            runtime.markFaulted(entry,rack,slot,PluginPhase::query,fault);
            return report("error",label+" failed while listing its presets ("+juce::String(fault::describe(fault))+") and is switched off. Save your work: the plugin may be unstable.");
        }
        auto files=plugin_presets::findFiles(description.manufacturerName,description.name,roots,juce::File(description.fileOrIdentifier));
        out.presets=std::move(programs);
        out.presets.insert(out.presets.end(),files.presets.begin(),files.presets.end());
        out.truncated=files.truncated;
        instanceOut=entry.instanceId;
        return {};
    }
    // REQ-31: the version of a saved plugin on this computer. A plugin running in this process says it itself; one in
    // the sandbox, or not loaded, has the version its last scan found. Message thread.
    plugin_versions::Installed installedVersion(std::uint64_t instance, const juce::String& descriptionXml, const juce::KnownPluginList& known) {
        if (instance == 0) return {};
        auto found = findInstance(instance);
        const auto match = [&](PluginRuntime::Slot& slot, int rack, int index) {
            if (!found && slot.processor && !slot.faulted.get() && slot.instanceId == instance) found = Found{&slot, rack, index};
        };
        for (int t = 0; t < PluginRuntime::rackCount && !found; ++t) match(runtime.racks[static_cast<std::size_t>(t)].midiEffect, t, PluginRuntime::midiEffectSlot);
        for (auto& pad : runtime.padChains) for (std::size_t i = 0; i < pad->slots.size(); ++i) match(pad->slots[i], pad->address, static_cast<int>(i));
        if (!found) return {plugin_versions::listedVersion(known, descriptionXml), false};
        juce::String version;
        if (auto* hosted = dynamic_cast<juce::AudioPluginInstance*>(found->slot->processor.get())) {
            fault::Fault fault;
            if (!fault::guarded([&] { version = hosted->getPluginDescription().version; }, fault)) {
                runtime.markFaulted(*found->slot, found->rack, found->index, PluginPhase::query, fault);
                return {};
            }
        }
        return {version.isNotEmpty() ? version : plugin_versions::listedVersion(known, descriptionXml), true};
    }
    // REQ-30: what another program needs to load this plugin: its class ID (VST3) or plugin id (CLAP) and a preset
    // of its current sound. False when the plugin is not loaded in this process or has failed. Message thread.
    bool exportIdentity(std::uint64_t instance, juce::String& format, juce::String& id, juce::MemoryBlock& preset) {
        const auto found = findInstance(instance);
        if (!found) return false;
        auto* processor = found->slot->processor.get();
        fault::Fault fault;
        bool described = false;
        const bool completed = fault::guarded([&] {
#if ALIEN_PLUGINHOST_CLAP
            if (auto* clap = dynamic_cast<clap::Instance*>(processor)) {
                format = "CLAP";
                id = clap->pluginId();
                clap->getStateInformation(preset);
                described = id.isNotEmpty();
                return;
            }
#endif
            if (auto* hosted = dynamic_cast<juce::AudioPluginInstance*>(processor)) {
                const auto* vst3 = hosted->getVST3Client();
                auto data = vst3 != nullptr ? vst3->getPreset() : juce::MemoryBlock{};
                if (data.getSize() < 48) return;
                format = "VST3";
                id = juce::String::fromUTF8(static_cast<const char*>(data.getData()) + 8, 32);
                preset = std::move(data);
                described = true;
            }
        }, fault);
        if (!completed) runtime.markFaulted(*found->slot, found->rack, found->index, PluginPhase::saveState, fault);
        return completed && described;
    }
    // The plugin loaded in a slot, or none.
    const juce::AudioProcessor* processorAt(int rack,int slot) { const auto* found=slotAt(rack,slot); return found!=nullptr?found->processor.get():nullptr; }
    // With the callback detached: capture the current sound.
    // No listener notification, document write or live preset load occurs here.
    juce::String capturePresetSource(int rack, int slot, const PluginState& saved, PluginState& before) {
        auto* entry = slotAt(rack, slot);
        if (!entry || !entry->processor || entry->instanceId != saved.instanceId)
            return "That plugin is no longer available. Open its presets again.";
        if (entry->faulted.get()) return "The plugin has failed and is switched off.";
        juce::MemoryBlock bytes;
        fault::Fault fault;
        if (!fault::guarded([&] { entry->processor->getStateInformation(bytes); }, fault)) {
            runtime.markFaulted(*entry, rack, slot, PluginPhase::saveState, fault);
            return "The plugin failed while capturing its previous sound.";
        }
        if (bytes.getSize() > static_cast<std::size_t>(maxStateCharsFor(saved.descriptionXml) / 4 * 3))
            return "The current plugin state exceeds the saved state limit.";
        before = saved;
        before.stateBase64 = bytes.toBase64Encoding();
        return {};
    }
    // The live callback may run while this isolated instance is prepared.
    juce::String preparePreset(const PluginState& source, bool instrument,
        const plugin_presets::Preset& preset, double rate, juce::String& state) {
        return preparePluginPreset(source, instrument, preset, rate, state, factory);
    }
    // Message thread. Loads a preset from presets() into the slot, if it still holds that plugin instance. Like a change
    // made in the plugin's own window, it marks the plugins changed (so the project saves the new state) and is not an
    // Undo step. A plugin that crashes while loading it is switched off. Empty on success, otherwise why not.
    juce::String loadPreset(int rack,int slot,std::uint64_t instance,const plugin_presets::Preset& preset) {
        auto* found=slotAt(rack,slot);
        if (found==nullptr || !found->processor || found->instanceId!=instance) return "That plugin is no longer in the slot. Open its presets again.";
        auto& entry=*found;
        const auto label=slotLabel(entry,rack,slot);
        if (entry.faulted.get()) return report("warn",label+" has failed and is switched off, so its presets cannot be loaded.");
        juce::String why; fault::Fault fault;
        if (!fault::guarded([&]{ why=plugin_presets::load(*entry.processor,preset); },fault)) {
            runtime.markFaulted(entry,rack,slot,PluginPhase::load,fault);
            return report("error",label+" failed while loading the preset \""+preset.name+"\" ("+juce::String(fault::describe(fault))+") and is switched off. Save your work: the plugin may be unstable.");
        }
        if (why.isNotEmpty()) return report("warn",label+": "+why);
        changed.store(true);
        log.write("info",label+" loaded the preset \""+preset.name+"\".");
        return {};
    }
    // Message thread, with the device callback detached, before an offline snapshot.
    void closeEditorWindows() { closeEditors(); }
    // REQ-15: editors opened while this is set share one tabbed window.
    bool tabbedEditors{false};
    PluginEditorTabs* editorTabs() const { return tabWindow ? dynamic_cast<PluginEditorTabs*>(tabWindow->getContentComponent()) : nullptr; }
    const DiagnosticLog& diagnosticLog() const noexcept { return log; }
    std::atomic<bool> changed{};
private:
    void showInTab(const juce::AudioProcessor* processor,const juce::String& title,std::unique_ptr<juce::Component> content) {
        if (!tabWindow) {
            tabWindow=std::make_unique<EditorWindow>("Plug-in editors");
            auto tabs=std::make_unique<PluginEditorTabs>();
            tabs->onCloseTab=[this](const void* key) {
                // Later, not inside the click: closing the last tab destroys the window the button is in.
                juce::MessageManager::callAsync([this, alive=std::weak_ptr<bool>(lifetime), key] { if (!alive.expired()) closeEditorTab(key); });
            };
            tabWindow->setContentOwned(tabs.release(), true);
        }
        editorTabs()->add(processor,title,std::move(content));
        if (!tabWindow->isVisible()) tabWindow->centreWithSize(tabWindow->getWidth(),tabWindow->getHeight());
        tabWindow->setVisible(true); tabWindow->toFront(true);
    }
    void destroyEditor(const juce::AudioProcessor* processor,std::unique_ptr<juce::Component>& content) {
        fault::Fault fault;
        if (!fault::guarded([&]{ content.reset(); },fault)) {
            if (const auto found=findSlot(processor)) runtime.markFaulted(*found->slot,found->rack,found->index,PluginPhase::editor,fault);
            brokenEditors.insert(processor);
        }
    }
public:
    // Closes one tab of the tabbed window, and the window with its last tab.
    void closeEditorTab(const void* key) {
        auto* tabs=editorTabs();
        if (tabs==nullptr) return;
        const int index=tabs->indexOf(key);
        if (index<0) return;
        auto content=tabs->take(index);
        destroyEditor(static_cast<const juce::AudioProcessor*>(key),content);
        if (tabs->size()==0) tabWindow.reset();
    }
private:
    void closeEditors() {
        if (auto* tabs=editorTabs(); tabs!=nullptr) {
            while (tabs->size()>0) {
                const auto* processor=static_cast<const juce::AudioProcessor*>(tabs->keyAt(tabs->size()-1));
                auto content=tabs->take(tabs->size()-1);
                destroyEditor(processor,content);
            }
        }
        tabWindow.reset();
        for (auto& e:editors) {
            fault::Fault fault;
            if (!fault::guarded([&]{ e.second.reset(); },fault)) {
                // The editor's destructor crashed inside the plugin, so the plugin can no longer be trusted.
                if (const auto found=findSlot(e.first)) runtime.markFaulted(*found->slot,found->rack,found->index,PluginPhase::editor,fault);
                brokenEditors.insert(e.first);
            }
        }
        editors.clear();
    }
    struct Found { PluginRuntime::Slot* slot; int rack; int index; };
    // A mixer rack's instrument (-1) or effect, or a Channel Rack channel's instrument (channelBase + channel, -1).
    PluginRuntime::Slot* slotAt(int rack,int slot) {
        if (auto* pad = runtime.padChain(rack))
            return slot >= 0 && slot < static_cast<int>(pad->slots.size()) ? &pad->slots[static_cast<std::size_t>(slot)] : nullptr;
        if (PluginRuntime::isRackChannel(rack)) return slot==-1 ? &runtime.rackChannels[static_cast<std::size_t>(rack-PluginRuntime::channelBase)] : nullptr;
        if (rack<0 || rack>=PluginRuntime::rackCount) return nullptr;
        auto& r=runtime.racks[static_cast<std::size_t>(rack)];
        if (slot == PluginRuntime::midiEffectSlot) return &r.midiEffect;
        if (PluginRuntime::isLayerSlot(slot) || PluginRuntime::isLayerEffectSlot(slot) || PluginRuntime::isExtraEffectSlot(slot)) return &r.slotAt(slot);
        if (slot<-1 || slot>=PluginRuntime::baseEffectSlots) return nullptr;
        return slot<0 ? &r.instrument : &r.effects[static_cast<std::size_t>(slot)];
    }
    std::optional<Found> findSlot(const juce::AudioProcessor* processor) {
        if (processor == nullptr) return std::nullopt;
        for (auto& pad : runtime.padChains)
            for (std::size_t i = 0; i < pad->slots.size(); ++i)
                if (pad->slots[i].processor.get() == processor) return Found{&pad->slots[i], pad->address, static_cast<int>(i)};
        for (int c=0;c<PluginRuntime::maxRackChannels;++c)
            if (runtime.rackChannels[static_cast<std::size_t>(c)].processor.get()==processor) return Found{&runtime.rackChannels[static_cast<std::size_t>(c)],PluginRuntime::channelBase+c,-1};
        for (int t=0;t<PluginRuntime::rackCount;++t) {
            auto& rack=runtime.racks[static_cast<std::size_t>(t)];
            if (rack.instrument.processor.get()==processor) return Found{&rack.instrument,t,-1};
            if (rack.midiEffect.processor.get()==processor) return Found{&rack.midiEffect,t,PluginRuntime::midiEffectSlot};
            for (int l=0;l<maxInstrumentLayers;++l)
                if (rack.layers[static_cast<std::size_t>(l)].processor.get()==processor) return Found{&rack.layers[static_cast<std::size_t>(l)],t,PluginRuntime::layerSlotBase+l};
            for (int l=0;l<maxInstrumentLayers;++l) for (int e=0;e<maxLayerEffects;++e)
                if (auto& fx=rack.layerEffects[static_cast<std::size_t>(l)][static_cast<std::size_t>(e)]; fx.processor.get()==processor) return Found{&fx,t,PluginRuntime::layerEffectSlot(l,e)};
            for (int i=0;i<static_cast<int>(rack.effects.size());++i)
                if (rack.effects[static_cast<std::size_t>(i)].processor.get()==processor) return Found{&rack.effects[static_cast<std::size_t>(i)],t,PluginRuntime::fxSlot(i)};
        }
        return std::nullopt;
    }
    static juce::String where(int rack,int index) {
        if (PluginRuntime::isPad(rack)) {
            const int address = rack - PluginRuntime::padBase;
            return "track " + juce::String(address / drumPadCount + 1) + " pad " + juce::String(address % drumPadCount + 1)
                + " FX " + juce::String(index + 1);
        }
        if (PluginRuntime::isRackChannel(rack)) return place(rack);
        if (index==PluginRuntime::midiEffectSlot) return place(rack)+" MIDI effect";
        if (PluginRuntime::isLayerSlot(index)) return place(rack)+" layer "+juce::String(index-PluginRuntime::layerSlotBase+1);
        if (PluginRuntime::isLayerEffectSlot(index)) return place(rack)+" layer "+juce::String((index-PluginRuntime::layerEffectSlotBase)/maxLayerEffects+1)
            +" FX "+juce::String((index-PluginRuntime::layerEffectSlotBase)%maxLayerEffects+1);
        return place(rack)+(index<0?(rack<0?"":" instrument"):" FX "+juce::String(PluginRuntime::fxIndex(index)+1));
    }
    // The chain itself: "track 2", "master", "return A", "bus 1" or "Channel Rack channel 3".
    static juce::String place(int rack) {
        if (PluginRuntime::isRackChannel(rack)) return "Channel Rack channel "+juce::String(rack-PluginRuntime::channelBase+1);
        return rack<0 ? juce::String("unknown location") : rack==PluginRuntime::masterIndex ? juce::String("master")
            : PluginRuntime::isReturn(rack) ? "return "+juce::String::charToString(static_cast<juce::juce_wchar>('A'+rack-PluginRuntime::returnBase))
            : PluginRuntime::isBus(rack) ? "bus "+juce::String(rack-PluginRuntime::busBase+1)

            : "track "+juce::String(rack+1);
    }
    static juce::String slotLabel(const PluginRuntime::Slot& slot,int rack,int index) {
        const auto name=slot.name.isNotEmpty()?slot.name:slot.processor?slot.processor->getName():juce::String("A plugin");
        return name+" ("+where(rack,index)+")";
    }
    juce::String report(const juce::String& level,const juce::String& message) { log.write(level,message); return message; }
    static juce::String blockedNote(const juce::String& name) {
        return name+" is blocked from loading again until it is updated; Scan plugins > Blocked plugins allows it again.";
    }
    // Turns queued runtime faults into text, appends it to `text`, and logs each one.
    void drain(juce::String& text) {
        PluginFault f;
        while (runtime.faults.pop(f)) {
            const PluginRuntime::Slot* slot=slotAt(f.rack,f.slot);
            const auto name=slot && slot->name.isNotEmpty()?slot->name:juce::String("A plugin");
            juce::String line=name+" ("+where(f.rack,f.slot)+") "+juce::String(describe(f))+". ";
            if (f.phase==PluginPhase::process || f.phase==PluginPhase::prepare || f.phase==PluginPhase::query || f.phase==PluginPhase::automation)
                line += f.slot<0 ? "It was switched off and its track is silent. "
                      : PluginRuntime::isLayerSlot(f.slot) ? "It was switched off and that layer is silent. " : "It was switched off and audio now bypasses it. ";
            // A crash (not invalid audio) can block the plugin from loading again.
            const bool blocked=!f.nonFiniteOutput && slot!=nullptr && onCrash && onCrash(slot->description,"it "+juce::String(describe(f)));
            line += blocked ? "Its saved settings are kept. "+blockedNote(name)
                            : juce::String("Its saved settings are kept; remove it or reload the plugins to try again.");
            const auto moduleName=juce::String(fault::moduleContaining(f.fault.instruction));
            if (moduleName.isNotEmpty() && !line.contains(moduleName)) line += " [module "+moduleName+"]";
            log.write("fault",line);
            text += line+"\n";
        }
        const auto dropped=runtime.faults.droppedCount();
        if (dropped!=reportedDrops) { log.write("warn",juce::String(static_cast<int>(dropped-reportedDrops))+" further plugin fault report(s) were dropped because too many arrived at once."); reportedDrops=dropped; }
    }
    void unlisten(PluginRuntime::Rack& rack) {
        if(rack.instrument.processor) rack.instrument.processor->removeListener(this);
        if(rack.midiEffect.processor) rack.midiEffect.processor->removeListener(this);
        for(auto& slot:rack.effects) if(slot.processor) slot.processor->removeListener(this);
        for(auto& slot:rack.layers) if(slot.processor) slot.processor->removeListener(this);
        for(auto& chain:rack.layerEffects) for(auto& slot:chain) if(slot.processor) slot.processor->removeListener(this);
    }
    // REQ-09: whether rack `t` is already running `state`. The plugins' live settings are read and compared, so a
    // change the project has since dropped (an Undo) still loads again. A rack with a load problem or a fault is
    // never kept, and a plugin that does not save the same bytes twice is simply loaded again.
    bool running(int t, const PluginRackState& state) {
        const auto wanted=state.devicesForReload();
        if (withoutSettings(installed[static_cast<std::size_t>(t)])!=withoutSettings(wanted)) return false;
        for (const auto& problem : loadProblems) if (problem.first.first==t) return false;
        auto live=wanted;
        auto& rack=runtime.racks[static_cast<std::size_t>(t)];
        bool whole=true;
        const auto read=[&](PluginRuntime::Slot* slot, PluginState& device, int address, int index) {
            if (device.descriptionXml.isEmpty()) return;
            if (slot==nullptr || !slot->processor || slot->faulted.get()) { whole=false; return; }
            capture(*slot,device,address,index);
        };
        if (t < maxSessionTracks) for (auto& entry : live.padInserts) {
            const int address=PluginRuntime::padAddress(t,entry.pad);
            read(slotAt(address,entry.slot),entry.plugin,address,entry.slot);
        }
        read(&rack.instrument,live.instrument,t,-1);
        if (!live.midiEffect.empty()) read(&rack.midiEffect,live.midiEffect.front(),t,PluginRuntime::midiEffectSlot);
        for (std::size_t l=0;l<live.layers.size() && l<static_cast<std::size_t>(maxInstrumentLayers);++l) {
            read(&rack.layers[l],live.layers[l].instrument,t,PluginRuntime::layerSlotBase+static_cast<int>(l));
            auto& fx=live.layers[l].effects;
            for (std::size_t e=0;e<fx.size() && e<static_cast<std::size_t>(maxLayerEffects);++e)
                read(&rack.layerEffects[l][e],fx[e],t,PluginRuntime::layerEffectSlot(static_cast<int>(l),static_cast<int>(e)));
        }
        for (std::size_t i=0;i<live.effects.size() && i<rack.effects.size();++i) read(&rack.effects[i],live.effects[i],t,PluginRuntime::fxSlot(static_cast<int>(i)));
        return whole && live==wanted;
    }
    // A rack that stays loaded takes the names the project now gives its plugins (REQ-16).
    void refreshNames(int t,const PluginRackState& state) {
        auto& rack=runtime.racks[static_cast<std::size_t>(t)];
        const auto name=[](PluginRuntime::Slot& slot,const PluginState& device) { if (slot.processor && device.descriptionXml.isNotEmpty()) slot.name=pluginDisplayName(device); };
        name(rack.instrument,state.instrument);
        if (!state.midiEffect.empty()) name(rack.midiEffect,state.midiEffect.front());
        for (std::size_t l=0;l<state.layers.size() && l<static_cast<std::size_t>(maxInstrumentLayers);++l) {
            name(rack.layers[l],state.layers[l].instrument);
            for (std::size_t e=0;e<state.layers[l].effects.size() && e<static_cast<std::size_t>(maxLayerEffects);++e) name(rack.layerEffects[l][e],state.layers[l].effects[e]);
        }
        for (std::size_t i=0;i<state.effects.size() && i<rack.effects.size();++i) name(rack.effects[i],state.effects[i]);
    }
    static PluginRackState withoutSettings(PluginRackState rack) {
        const auto clear=[](PluginState& device) { device.stateBase64={}; device.label={}; };   // a name change does not reload a plugin (REQ-16)
        clear(rack.instrument);
        for (auto& e : rack.effects) clear(e);
        for (auto& layer : rack.layers) { clear(layer.instrument); for (auto& e : layer.effects) clear(e); }
        for (auto& pad : rack.padInserts) clear(pad.plugin);
        for (auto& midi : rack.midiEffect) clear(midi);
        return rack;
    }
    void clearListeners() {
        for (auto& rack:runtime.racks) {
            if(rack.instrument.processor) rack.instrument.processor->removeListener(this);
            if(rack.midiEffect.processor) rack.midiEffect.processor->removeListener(this);
            for(auto& slot:rack.effects) if(slot.processor) slot.processor->removeListener(this);
            for(auto& slot:rack.layers) if(slot.processor) slot.processor->removeListener(this);
            for(auto& chain:rack.layerEffects) for(auto& slot:chain) if(slot.processor) slot.processor->removeListener(this);
        }
        for(auto& slot:runtime.rackChannels) if(slot.processor) slot.processor->removeListener(this);
        for (auto& pad : runtime.padChains)
            for (auto& slot : pad->slots) if (slot.processor) slot.processor->removeListener(this);
        // No gesture can end now: a control held while its plugin was unloaded is let go.
        for (auto& edit:edits) edit.second.held=false;
    }
    void destroyLayerEffects(PluginRuntime::Rack& rack,int t) {
        for (int l=0;l<maxInstrumentLayers;++l) for (int e=0;e<maxLayerEffects;++e)
            runtime.destroy(rack.layerEffects[static_cast<std::size_t>(l)][static_cast<std::size_t>(e)],t,PluginRuntime::layerEffectSlot(l,e));
    }
    void loadSlot(PluginRuntime::Slot& slot,const PluginState& state,bool instrument,double rate,juce::String& errors,int rack,int index) {
        if(state.descriptionXml.isEmpty()) return;
        slot.name=pluginDisplayName(state);
        slot.description=state.descriptionXml;
        slot.instanceId=state.instanceId;
        slot.wet.set(state.wet);
        juce::String error; fault::Fault fault;
        if (externalPluginsOff)
            if (auto xml=juce::parseXML(state.descriptionXml); xml) {
                juce::PluginDescription description;
                if (description.loadFromXml(*xml) && !stock::isStock(description)) {
                    slot.bypass=state.bypass;
                    errors+=slot.name+" is switched off\n"; loadProblems[{rack,index}]="switched off";
                    return;
                }
            }
        if (PluginRuntime::isLayerSlot(index) || rack>=maxSessionTracks)
            if (auto xml=juce::parseXML(state.descriptionXml); xml) {
                juce::PluginDescription description;
                if (description.loadFromXml(*xml) && stock::isStockInstrument(description)) {
                    errors+=description.name+" goes in a track's instrument slot, not "
                           +(PluginRuntime::isLayerSlot(index) ? juce::String("an instrument layer") : rack>=PluginRuntime::channelBase ? juce::String("a Channel Rack channel") : juce::String("an FX slot"))+juce::String("\n");
                    loadProblems[{rack,index}]="not allowed here";
                    return;
                }
            }
        if (preflight) {
            juce::PluginDescription description;
            if (auto xml=juce::parseXML(state.descriptionXml); xml && description.loadFromXml(*xml) && description.pluginFormatName=="VST3") {
                const auto refused=preflight(description);
                if (refused.isNotEmpty()) {
                    slot.bypass=state.bypass;
                    errors+=refused+"\n"; loadProblems[{rack,index}]="blocked by the safety check";
                    log.write("fault",slot.name+" ("+where(rack,index)+"): "+refused);
                    return;
                }
            }
        }
        const bool keepAux = instrument && index == -1 && rack >= 0 && rack < maxSessionTracks;
        const auto worker = sandboxWorker.existsAsFile() ? sandboxWorker : defaultSandboxWorkerExecutable();
        if (index==PluginRuntime::midiEffectSlot) {   // REQ-02: in this process only; it need have no audio at all
            slot.processor=instantiateMidiEffect(state,rate,error,factory,&fault);
            slot.bypass=state.bypass;
        }
        bool usedSandbox = index==PluginRuntime::midiEffectSlot;
        // An ARA plug-in in a track's first FX slot renders that track's audio clips. That only happens in the worker,
        // so it goes there whatever the sandbox option says: loading it here would drop its saved edits (PARITY-38).
        juce::PluginDescription hosted;
        const bool araInsert = !instrument && rack >= 0 && rack < maxSessionTracks && index == PluginRuntime::fxSlot(0)
            && [&] { auto xml = juce::parseXML(state.descriptionXml); return xml && hosted.loadFromXml(*xml) && hosted.hasARAExtension; }();
        if (index!=PluginRuntime::midiEffectSlot && (araInsert || (instrument ? sandboxInstruments : sandboxEnabled))) {
            juce::PluginDescription description;
            if (auto xml = juce::parseXML(state.descriptionXml); xml && description.loadFromXml(*xml)
                && description.pluginFormatName == "VST3" && !stock::isStock(description)) {
                usedSandbox = true;
                if (!worker.existsAsFile())
                    error = "Out-of-process plugins are enabled, but AlienPluginWorker was not found beside the app";
                else
                    slot.processor = instantiateSandboxedPlugin(state, instrument, rate, worker, error, araInsert);
            }
        }
        if (!usedSandbox)
            slot.processor=instantiatePlugin(state,instrument,rate,error,factory,&fault,keepAux);
        slot.bypass=state.bypass;
        if (!slot.processor) {
            errors+=error+"\n";
            loadProblems[{rack,index}]=fault.occurred()?"crashed while loading":"could not be loaded";
            log.write(fault.occurred()?"fault":"warn",slot.name+" ("+where(rack,index)+"): "+error);
            if (fault.occurred() && onCrash && onCrash(state.descriptionXml,"it crashed while loading: "+juce::String(fault::describe(fault))))
                errors+=blockedNote(slot.name)+"\n";
            return;
        }
        if (!PluginRuntime::isPad(rack)) applySidechain(slot,state,index);
        runtime.prepareSlot(slot,rack,index);
        // The saved state is what later reports are compared with: asking the plugin for one here would run its
        // saving code at every load, and switch off a plugin that only fails when saving.
        if (!slot.knownState.fromBase64Encoding(state.stateBase64)) slot.knownState.reset();
        slot.processor->addListener(this);
    }
    // False when the plugin crashed saving its state; it is then switched off.
    bool readState(PluginRuntime::Slot& slot,int rack,int index,juce::MemoryBlock& bytes) {
        if (!slot.processor || slot.faulted.get()) return false;
        fault::Fault fault;
        if (fault::guarded([&]{ slot.processor->getStateInformation(bytes); },fault)) return true;
        runtime.markFaulted(slot,rack,index,PluginPhase::saveState,fault);
        return false;
    }
    // A plugin's report that its program or parameter list changed says nothing by itself: a VST3 one arrives for
    // any restart the plugin asks for, and some ask every time they are prepared, which Save does (T1-09). It is an
    // edit only if the state the project would save is different. When that cannot be told, it counts.
    bool stateDiffers(juce::AudioProcessor* processor) {
        if (!juce::MessageManager::existsAndIsCurrentThread()) return true;
        const auto found=findSlot(processor);
        juce::MemoryBlock bytes;
        if (!found || !readState(*found->slot,found->rack,found->index,bytes)) return true;
        if (bytes==found->slot->knownState) return false;
        found->slot->knownState=std::move(bytes);
        return true;
    }
    void capture(PluginRuntime::Slot& slot,PluginState& state,int rack,int index) {
        if (!slot.processor || slot.faulted.get()) return;
        juce::MemoryBlock bytes;
        if (!readState(slot,rack,index,bytes)) return;
        slot.knownState=bytes;
        // T1-04 D21: an unchanged state keeps the string it already has. juce::String copies share
        // their text, so every undo step and autosave that copies the document shares this one
        // buffer, instead of holding its own copy of every plugin's state.
        auto encoded=bytes.toBase64Encoding();
        if (encoded!=state.stateBase64) state.stateBase64=std::move(encoded);
    }
    void audioProcessorParameterChanged(juce::AudioProcessor* processor,int index,float value) override {
        // A read-only value moving off the message thread is the plugin's own output, such as a meter, not an edit.
        if (!juce::MessageManager::existsAndIsCurrentThread()) {
            const auto& all=processor->getParameters();
            if (index>=0 && index<all.size() && !all.getUnchecked(index)->isAutomatable()) return;
        }
        changed.store(true);
        noteEdit(processor,index,&value,0);
    }
    void audioProcessorParameterChangeGestureBegin(juce::AudioProcessor* processor,int index) override { noteEdit(processor,index,nullptr,1); }
    void audioProcessorParameterChangeGestureEnd(juce::AudioProcessor* processor,int index) override { noteEdit(processor,index,nullptr,-1); }
    // P0 WS-5: a person's edit from a plugin's own window: a gesture beginning or ending, or a value set inside one.
    // Only the message thread's are heard (a plugin's window runs there; a value a plugin reports while it processes
    // arrives on the audio thread and is not a person's), and a value set outside a gesture is not counted.
    void noteEdit(juce::AudioProcessor* processor,int index,const float* value,int gesture) {
        if (!juce::MessageManager::existsAndIsCurrentThread()) return;
        const auto found=findSlot(processor);
        if (!found || PluginRuntime::isPad(found->rack) || found->slot->instanceId==0 || found->index==PluginRuntime::midiEffectSlot) return;
        const auto& parameters=processor->getParameters();
        if (index<0 || index>=parameters.size()) return;
        auto* hosted=dynamic_cast<juce::HostedAudioProcessorParameter*>(parameters.getUnchecked(index));
        if (hosted==nullptr) return;
        const std::pair<std::uint64_t,std::string> key{found->slot->instanceId,hosted->getParameterID().toStdString()};
        auto at=edits.find(key);
        if (gesture > 0) {
            if (at == edits.end()) at = edits.emplace(key, Edit{}).first;
            at->second.held = true;
            if (!controlling) {
                lastTouched = automation::ParameterTarget{key.first, key.second};
                if (onParameterTouched) onParameterTouched(*lastTouched);
            }
        }
        if (at==edits.end()) return;
        if (gesture<0) at->second.held=false;
        if (value!=nullptr && at->second.held) {
            at->second.edited=*value; ++at->second.moves;
            if (!controlling) mirrorToLinked(*found, key.second, *value);
        }
    }
    // REQ-07: the same plugin in the same place on each linked track takes the value. The peer reports the change
    // without a gesture, so it is not passed on again.
    void mirrorToLinked(const Found& source, const std::string& parameterId, float value) {
        if (!linkedRacks || source.rack < 0 || source.rack >= maxSessionTracks) return;
        for (const int rack : linkedRacks(source.rack)) {
            if (rack == source.rack || rack < 0 || rack >= maxSessionTracks) continue;
            auto& slot = runtime.racks[static_cast<std::size_t>(rack)].slotAt(source.index);
            if (!slot.processor || slot.faulted.get() || slot.description != source.slot->description) continue;
            for (auto* p : slot.processor->getParameters())
                if (auto* hosted = dynamic_cast<juce::HostedAudioProcessorParameter*>(p); hosted && hosted->getParameterID().toStdString() == parameterId) {
                    hosted->setValueNotifyingHost(value);
                    break;
                }
        }
    }
    // A loaded slot by its instance identity: a Channel Rack channel's instrument or any mixer rack's slot.
    std::optional<Found> findInstance(std::uint64_t instance) {
        if (instance==0) return std::nullopt;
        for (int c=0;c<PluginRuntime::maxRackChannels;++c)
            if (auto& slot=runtime.rackChannels[static_cast<std::size_t>(c)]; slot.processor && !slot.faulted.get() && slot.instanceId==instance)
                return Found{&slot,PluginRuntime::channelBase+c,-1};
        for (int t=0;t<PluginRuntime::rackCount;++t) {
            auto& rack=runtime.racks[static_cast<std::size_t>(t)];
            const auto match=[&](PluginRuntime::Slot& slot) { return slot.processor && !slot.faulted.get() && slot.instanceId==instance; };
            if (match(rack.instrument)) return Found{&rack.instrument,t,-1};
            for (int l=0;l<rack.layerCount;++l) {
                if (auto& layer=rack.layers[static_cast<std::size_t>(l)]; match(layer)) return Found{&layer,t,PluginRuntime::layerSlotBase+l};
                for (int e=0;e<rack.layerEffectCount[static_cast<std::size_t>(l)];++e)
                    if (auto& fx=rack.layerEffects[static_cast<std::size_t>(l)][static_cast<std::size_t>(e)]; match(fx)) return Found{&fx,t,PluginRuntime::layerEffectSlot(l,e)};
            }
            for (int i=0;i<rack.effectCount;++i)
                if (auto& fx=rack.effects[static_cast<std::size_t>(i)]; match(fx)) return Found{&fx,t,PluginRuntime::fxSlot(i)};
        }
        return std::nullopt;
    }
    void audioProcessorChanged(juce::AudioProcessor* processor,const juce::AudioProcessorListener::ChangeDetails& details) override {
        if (details.nonParameterStateChanged || ((details.parameterInfoChanged || details.programChanged) && stateDiffers(processor))) changed.store(true);
    }
    PluginRuntime& runtime;
    std::uint32_t reportedShortfalls{runtime.alignmentShortfalls()};   // D13: alignment shortfalls already reported
    std::array<bool, PluginRuntime::rackCount> overLimit{};               // D13: chains already named as past maxDelay
    std::array<bool, PluginRuntime::maxRackChannels> overLimitChannels{};
    DiagnosticLog log;
    PluginFactory factory;
    std::vector<std::pair<juce::AudioProcessor*,std::unique_ptr<EditorWindow>>> editors;
    std::set<const juce::AudioProcessor*> brokenEditors;   // editors that crashed: never reopened this session
    std::unique_ptr<EditorWindow> tabWindow;               // REQ-15: null until a tabbed editor opens
    std::shared_ptr<bool> lifetime=std::make_shared<bool>(true);
    std::array<PluginRackState,PluginRuntime::rackCount> installed{};   // what each rack was last loaded from
    double installedRate{};
    std::map<std::pair<int,int>,juce::String> loadProblems;   // (rack, slot) -> why nothing is loaded there
    // P0 WS-5: the person's edits from plugins' windows, by (instance, parameter ID). Kept across reloads, so a lane
    // being recorded never sees its count of moves go back.
    struct Edit { float edited{}; std::uint64_t moves{}; bool held{}; };
    std::map<std::pair<std::uint64_t,std::string>,Edit> edits;
    std::optional<automation::ParameterTarget> lastTouched;   // P0 WS-3 part 3: for the MIDI map chooser
    bool controlling{false};                                  // a MIDI control is setting a parameter: not a touch
    std::uint32_t reportedDrops{0};
};
}
