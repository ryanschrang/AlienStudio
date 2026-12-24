#pragma once
#include "DrumPadFx.h"
#include "MacroFollower.h"
#include "MacroEnvelope.h"
#include "MacroFormula.h"
#include "MacroShaper.h"
#include "MacroLfo.h"
#include "PatcherGraph.h"
#include "SessionCapacity.h"
#include <juce_core/juce_core.h>
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <memory>
#include <utility>
#include <vector>

namespace alien {
// Per-plugin limit on saved state, in base64 characters (about 18 MiB of binary
// data). Sampler-style plugins can embed megabytes of data; the whole project
// file must still stay under the 128 MiB limit enforced when saving.
inline constexpr int maxPluginStateChars = 24 * 1024 * 1024;
// The stock Looper saves its loops in its state, so it has more room (about 48 MiB of binary data).
inline constexpr int maxLooperStateChars = 64 * 1024 * 1024;
inline int maxStateCharsFor(const juce::String& descriptionXml) {
    const auto xml = juce::parseXML(descriptionXml);
    return xml && xml->getStringAttribute("format") == "AlienStock" && xml->getStringAttribute("file") == "looper"
        ? maxLooperStateChars : maxPluginStateChars;
}
// The description is only read for a state over the usual cap.
inline bool stateFits(const juce::String& descriptionXml, const juce::String& stateBase64) {
    return stateBase64.length() <= maxPluginStateChars || stateBase64.length() <= maxStateCharsFor(descriptionXml);
}

// What keys an effect's sidechain input (MIX-04): a Session track before its own FX, a track after its
// fader and pan (what it sends on to its bus or the master), a group bus's output or a return's output.
enum class KeySource : std::uint8_t { track, trackPostFader, bus, returnTrack };
// Where in the mix a rack runs. Each block runs the tracks' FX, then the faders, then the buses' FX,
// then the returns' FX, then the master's, so a key is ready only for the stages after it is made.
// `channel` is a Channel Rack plugin channel (REQ-29): it has macros only, no effects or sidechains.
enum class RackStage { track, bus, returnTrack, master, channel };
inline bool keyReady(RackStage stage, KeySource from) noexcept {
    switch (stage) {
    case RackStage::track: return from == KeySource::track;
    case RackStage::bus: return from == KeySource::track || from == KeySource::trackPostFader;
    case RackStage::returnTrack: return from != KeySource::returnTrack;
    case RackStage::master: return true;
    case RackStage::channel: return false;
    }
    return false;
}
// How many keys of a kind there can be (the index is a track, a bus slot or a return slot).
inline int keySlots(KeySource from) noexcept {
    return from == KeySource::bus ? maxBuses : from == KeySource::returnTrack ? maxReturns : maxSessionTracks;
}
inline const char* keySourceName(KeySource from) noexcept {
    switch (from) {
    case KeySource::track: return "track";
    case KeySource::trackPostFader: return "post";
    case KeySource::bus: return "bus";
    case KeySource::returnTrack: return "return";
    }
    return "track";
}

// Parallel effect chains (ROADMAP 6.3, format 81): a rack's FX slots are split into up to four chains that all hear the
// rack's input and are mixed back together. Each FX slot belongs to one chain (PluginState::chain); inside a chain the
// slots run in slot order. A chain with no FX is the dry path. The chains wait for the slowest one, so they sum in time.
inline constexpr int maxParallelChains = 4;
// REQ-16: a name the user gave one plugin in a rack; empty means the plugin's own name.
inline constexpr int maxPluginLabelChars = 64;
struct PluginState {
    juce::String descriptionXml, stateBase64;
    bool bypass{};
    std::uint64_t instanceId{};
    // An effect with a sidechain input: the index of what keys it (see sidechainFrom), or -1 for none
    // (the effect hears only its own input).
    int sidechain{-1};
    KeySource sidechainFrom{KeySource::track};   // a track before its FX unless saved otherwise (format 25)
    float wet{1.0f}; // host mix, separate from the processor state
    juce::String label;   // REQ-16
    int chain{0};   // an FX slot's parallel chain (format 81): 0 on everything but an effect of a rack with parallel chains
    PluginState() = default;
    PluginState(juce::String description, juce::String state, bool bypassed = false)
        : descriptionXml(std::move(description)), stateBase64(std::move(state)), bypass(bypassed) {
        if (descriptionXml.isNotEmpty())
            do { instanceId = static_cast<std::uint64_t>(juce::Random::getSystemRandom().nextInt64()); } while (instanceId == 0);
    }
    bool operator==(const PluginState&) const = default;
    bool valid() const {
        return (descriptionXml.isEmpty() ? instanceId == 0 && sidechain == -1 : instanceId != 0) && sidechain >= -1 && sidechain < keySlots(sidechainFrom)
            && (sidechain >= 0 || sidechainFrom == KeySource::track) && chain >= 0 && chain < maxParallelChains
            && std::isfinite(wet) && wet >= 0.0f && wet <= 1.0f
            && label.length() <= maxPluginLabelChars && !label.containsAnyOf("\r\n\t") && (label.isEmpty() || descriptionXml.isNotEmpty())
            && descriptionXml.length() <= 65536 && stateFits(descriptionXml, stateBase64)
            && (descriptionXml.isEmpty() ? stateBase64.isEmpty() : juce::parseXML(descriptionXml) != nullptr);
    }
};
inline juce::String pluginDisplayName(const PluginState& p) {
    if (p.label.isNotEmpty()) return p.label;
    if (auto xml = juce::parseXML(p.descriptionXml)) {
        const auto name = xml->getStringAttribute("name");
        if (name.isNotEmpty()) return name;
    }
    return "an unnamed plugin";
}
// A rack macro (RACK-01, T2-02, format 40): one knob that moves parameters of the rack's devices together. Each
// target is a device in the same rack, by identity, and one of its parameters by persistent ID; the macro's value 0
// to 1 sets that parameter to `from` + value x (`to` - `from`), in the parameter's own 0 to 1 range, so a target
// can also run backwards. A target whose device has left the rack does nothing.
inline constexpr int rackMacroCount = 8, maxMacroTargets = 16, maxMacroNameChars = 32, maxParameterIdChars = 256;
struct MacroTarget {
    std::uint64_t instance{};
    juce::String parameterId;
    float from{0}, to{1};
    bool operator==(const MacroTarget&) const = default;
    bool valid() const {
        return instance != 0 && parameterId.isNotEmpty() && parameterId.length() <= maxParameterIdChars
            && std::isfinite(from) && std::isfinite(to) && from >= 0 && from <= 1 && to >= 0 && to <= 1;
    }
    float valueAt(float macro) const noexcept { return from + std::clamp(macro, 0.0f, 1.0f) * (to - from); }
};
struct RackMacro {
    juce::String name;   // empty: "Macro N"
    float value{};
    std::vector<MacroTarget> targets;
    MacroFollower follower;   // PARITY-34 part 2, format 105: also moves the value with a track's level
    MacroEnvelope envelope;   // REQ-29, format 138: also moves the value with each note on a track
    MacroLfo lfo;   // PARITY-34 part 1, format 104: moves the value around the knob while the audio runs
    MacroShaper shaper;     // PARITY-34, format 155: a drawn row of steps that repeats with the tempo
    MacroFormula formula;   // PARITY-34, format 155: an expression that bends the finished value
    bool operator==(const RackMacro&) const = default;
    bool isDefault() const { return name.isEmpty() && value == 0 && targets.empty() && lfo.isDefault() && follower.isDefault() && envelope.isDefault() && shaper.isDefault() && formula.isDefault(); }
    bool valid() const {
        if (name.length() > maxMacroNameChars || !std::isfinite(value) || value < 0 || value > 1 || !lfo.valid() || !follower.valid() || !envelope.valid() || !shaper.valid() || !formula.valid()
            || targets.size() > static_cast<std::size_t>(maxMacroTargets)) return false;
        for (std::size_t i = 0; i < targets.size(); ++i) {
            if (!targets[i].valid()) return false;
            for (std::size_t j = 0; j < i; ++j)
                if (targets[j].instance == targets[i].instance && targets[j].parameterId == targets[i].parameterId) return false;
        }
        return true;
    }
};
inline juce::String macroDisplayName(const RackMacro& macro, int index) { return macro.name.isNotEmpty() ? macro.name : "Macro " + juce::String(index + 1); }
using RackMacros = std::array<RackMacro, rackMacroCount>;
// A rack's eight macros, kept off the rack itself until one is touched: a project copies its racks often (Preview,
// Undo), and a Debug build's 1 MB stack holds several projects at once. Reads of untouched macros see defaults;
// writing makes the rack its own copy first, so copies never share an edit. Message thread only.
class RackMacroSet {
public:
    const RackMacro& operator[](std::size_t i) const { return view()[i]; }
    RackMacro& operator[](std::size_t i) { return own()[i]; }
    const RackMacros& view() const { return macros ? *macros : none(); }
    RackMacros::const_iterator begin() const { return view().begin(); }
    RackMacros::const_iterator end() const { return view().end(); }
    RackMacros::iterator begin() { return own().begin(); }
    RackMacros::iterator end() { return own().end(); }
    bool touched() const { return std::any_of(begin(), end(), [](const RackMacro& m) { return !m.isDefault(); }); }
    bool operator==(const RackMacroSet& o) const { return view() == o.view(); }
    bool operator==(const RackMacros& o) const { return view() == o; }
private:
    RackMacros& own() {
        if (!macros) macros = std::make_shared<RackMacros>();
        else if (macros.use_count() > 1) macros = std::make_shared<RackMacros>(*macros);
        return *macros;
    }
    static const RackMacros& none() { static const RackMacros defaults{}; return defaults; }
    std::shared_ptr<RackMacros> macros;
};

// A macro variation (RACK-01, T2-02, format 48): the eight macro values of a rack, kept under a name so the rack's
// sound can be stored and recalled (and the recall undone). A rack keeps at most 32 (eight before format 103).
inline constexpr int maxMacroVariations = 8;
struct MacroVariation {
    juce::String name;
    std::array<float, rackMacroCount> values{};
    bool operator==(const MacroVariation&) const = default;
    bool valid() const {
        if (name.isEmpty() || name.length() > maxMacroNameChars) return false;
        return std::all_of(values.begin(), values.end(), [](float v) { return std::isfinite(v) && v >= 0.0f && v <= 1.0f; });
    }
};

inline constexpr int maxInstrumentLayers = 3;
inline constexpr int maxLayerEffects = 4;
// A rack holds up to 32 FX (format 103; 8 before). An FX is bound and reported by a slot number: 0 to 7 for the first
// eight, the layers and their FX after those (8 to 22), then 23 to 46 for FX 9 to 32, so no number an older project used
// changes. fxSlotCode() is that number for an FX index.
inline constexpr int baseEffectSlots = 8, maxEffectSlots = 32;
inline constexpr int extraEffectSlotBase = baseEffectSlots + maxInstrumentLayers + maxInstrumentLayers * maxLayerEffects;
inline constexpr int fxSlotCode(int effect) noexcept { return effect < baseEffectSlots ? effect : extraEffectSlotBase + effect - baseEffectSlots; }
// One more instrument on a track (instrument racks part 2, format 44): it plays the track's notes from lowKey to
// highKey and is mixed in with the track's instrument at `gain`, before the track's FX. Its own effects (part 3) run
// on it alone, in order, before it is mixed in; they take no sidechain key. It plays only notes struck from lowVelocity
// to highVelocity (format 45), so layers can split a track by how hard it is played, and plays each note `transpose`
// semitones away (format 45; -24 to +24), for example an octave above the track's instrument.
struct InstrumentLayer {
    PluginState instrument;
    int lowKey{0}, highKey{127};
    float gain{1.0f};
    std::vector<PluginState> effects;
    int lowVelocity{1}, highVelocity{127};
    int transpose{0};
    static constexpr int maxTranspose = 24;
    static constexpr float maxGain = 4.0f;   // +12 dB
    bool operator==(const InstrumentLayer&) const = default;
    bool plays(int key) const noexcept { return key >= lowKey && key <= highKey; }
    bool has(std::uint64_t instance) const {
        return instance != 0 && (instrument.instanceId == instance
            || std::any_of(effects.begin(), effects.end(), [instance](const PluginState& e) { return e.instanceId == instance; }));
    }
    bool valid() const {
        if (effects.size() > static_cast<std::size_t>(maxLayerEffects)) return false;
        for (const auto& e : effects) if (!e.valid() || e.descriptionXml.isEmpty() || e.sidechain != -1 || e.chain != 0) return false;
        return instrument.valid() && !instrument.descriptionXml.isEmpty() && instrument.sidechain == -1 && instrument.chain == 0
            && lowKey >= 0 && highKey <= 127 && lowKey <= highKey && std::isfinite(gain) && gain >= 0.0f && gain <= maxGain
            && lowVelocity >= 1 && highVelocity <= 127 && lowVelocity <= highVelocity && transpose >= -maxTranspose && transpose <= maxTranspose;
    }
};

// One chain's place in the mix: level (0 to +12 dB), pan (-1 left to +1 right, equal-power) and mute.
struct ChainMix {
    float gain{1.0f}, pan{0.0f};
    bool mute{false};
    float crossover{0.0f};   // PARITY-37 (format 153): in a frequency split, the edge above this chain's band in Hz; 0 = the default
    static constexpr float maxGain = 4.0f;
    bool operator==(const ChainMix&) const = default;
    bool isDefault() const { return *this == ChainMix{}; }
    bool valid() const { return std::isfinite(gain) && gain >= 0.0f && gain <= maxGain && std::isfinite(pan) && pan >= -1.0f && pan <= 1.0f
        && std::isfinite(crossover) && (crossover == 0.0f || (crossover >= 20.0f && crossover <= 20000.0f)); }
};
// A rack's parallel section. `chains` is 0 for an ordinary serial rack, else 2 to 4. With the selector on, the chains
// are crossfaded by `selector` (0 = chain 1 alone ... 1 = the last chain alone, a triangular window between), on top of
// each chain's own level, so one knob moves between sounds the way an Ableton chain selector does.
struct ParallelRack {
    int chains{0};
    std::array<ChainMix, maxParallelChains> mix{};
    bool selectorOn{false};
    float selector{0.0f};
    patcher::Graph patch;   // PARITY-37 (format 154): the Patcher; when on, the rack has no parallel chains
    bool freqSplit{false};   // PARITY-37 (format 153): 2 to 4 chains, each hearing one band of a Linkwitz-Riley split; edges in ChainMix::crossover
    bool midSide{false};   // PARITY-37 (format 152): two chains, the first hearing the mid (L+R)/2 and the second the side (L-R)/2
    bool operator==(const ParallelRack&) const = default;
    bool active() const noexcept { return chains >= 2; }
    // Parallel chains or a Patcher graph: the FX are not simply one after the other, and no FX runs after the fader.
    bool routed() const noexcept { return chains >= 2 || patch.on; }
    bool isDefault() const { return *this == ParallelRack{}; }
    bool valid() const {
        if (chains != 0 && (chains < 2 || chains > maxParallelChains)) return false;
        if (!std::isfinite(selector) || selector < 0.0f || selector > 1.0f) return false;
        for (int c = 0; c < maxParallelChains; ++c) {
            const auto& m = mix[static_cast<std::size_t>(c)];
            if (!m.valid() || (c >= chains && !m.isDefault())) return false;
        }
        if (patch.on && (chains != 0 || midSide || freqSplit)) return false;
        if (midSide && (chains != 2 || selectorOn || freqSplit)) return false;
        if (freqSplit) {
            if (chains < 2 || selectorOn || mix[static_cast<std::size_t>(chains - 1)].crossover != 0.0f) return false;
            for (int c = 1; c < chains - 1; ++c) if (!(edge(c) > edge(c - 1))) return false;
        } else {
            for (const auto& m : mix) if (m.crossover != 0.0f) return false;
        }
        return chains >= 2 || (!selectorOn && selector == 0.0f);
    }
    // The edge above band `c` of a frequency split in Hz: its own, or a default that rises with the band.
    float edge(int c) const noexcept {
        const float own = mix[static_cast<std::size_t>(c)].crossover;
        if (own > 0.0f) return own;
        static constexpr float defaults[3][3]{{500.0f, 0.0f, 0.0f}, {200.0f, 2500.0f, 0.0f}, {150.0f, 1000.0f, 6000.0f}};
        return defaults[std::clamp(chains, 2, 4) - 2][std::clamp(c, 0, 2)];
    }
    // How loud chain `c` is from the selector alone: 1 on the chain, falling to 0 a whole chain away.
    float selectorWeight(int c) const noexcept {
        if (!selectorOn || chains < 2) return 1.0f;
        const float position = selector * static_cast<float>(chains - 1);
        return std::max(0.0f, 1.0f - std::abs(position - static_cast<float>(c)));
    }
    // What chain `c` is multiplied by before it is panned: its level and selector weight, 0 when muted.
    float level(int c) const noexcept {
        const auto& m = mix[static_cast<std::size_t>(c)];
        return m.mute ? 0.0f : m.gain * selectorWeight(c);
    }
    // Balance pan: the side being panned away from is turned down, so the centre keeps unity gain.
    static void panGains(float pan, float& left, float& right) noexcept {
        pan = std::clamp(pan, -1.0f, 1.0f);
        left = pan > 0.0f ? 1.0f - pan : 1.0f; right = pan < 0.0f ? 1.0f + pan : 1.0f;
    }
};

struct PadPluginSlot {
    int pad{}, slot{};
    PluginState plugin;
    bool operator==(const PadPluginSlot&) const = default;
    bool valid() const {
        return pad >= 0 && pad < drumPadCount && slot >= 0 && slot < static_cast<int>(drumPadInsertCount)
            && plugin.sidechain == -1 && plugin.chain == 0 && validEffect();
    }
private:
    bool validEffect() const {
        if (plugin.descriptionXml.isEmpty() || !plugin.valid()) return false;
        const auto xml = juce::parseXML(plugin.descriptionXml);
        return xml && xml->hasTagName("PLUGIN") && xml->getStringAttribute("format") == "VST3" && !xml->getBoolAttribute("isInstrument");
    }
};

struct PluginRackState {
    PluginState instrument;
    std::vector<PluginState> effects;
    RackMacroSet macros;
    std::vector<InstrumentLayer> layers;   // a track's extra instruments; empty on the master, returns and buses
    std::vector<MacroVariation> macroVariations;   // stored macro values (format 48), oldest first
    ParallelRack parallel;   // the FX slots' parallel chains (format 81); chains == 0 is the ordinary serial rack
    int postFader{};   // REQ-27, format 137: how many of the last FX run after the fader; tracks only, serial racks only
    std::vector<PadPluginSlot> padInserts; // Session tracks only
    // REQ-02: at most one third-party MIDI effect ahead of the track's plugin instrument (empty or one; tracks only).
    std::vector<PluginState> midiEffect;
    bool operator==(const PluginRackState&) const = default;
    bool hasDevice(std::uint64_t instance) const {
        if (instance == 0) return false;
        if (instrument.instanceId == instance) return true;
        if (std::any_of(layers.begin(), layers.end(), [instance](const InstrumentLayer& l) { return l.has(instance); })) return true;
        return std::any_of(effects.begin(), effects.end(), [instance](const PluginState& e) { return e.instanceId == instance; });
    }
    // The macros' targets on devices no longer in the rack go (after a device is removed or replaced).
    bool dropStaleMacroTargets() {
        const auto& current = std::as_const(macros);
        if (std::none_of(current.begin(), current.end(), [this](const RackMacro& m) {
                return std::any_of(m.targets.begin(), m.targets.end(), [this](const MacroTarget& t) { return !hasDevice(t.instance); }); }))
            return false;   // nothing to drop: an untouched rack stays without a copy of its own
        bool changed = false;
        for (auto& macro : macros)
            changed = std::erase_if(macro.targets, [this](const MacroTarget& t) { return !hasDevice(t.instance); }) > 0 || changed;
        return changed;
    }
    // The same rack without its macros: what the plugin host loads (macros are applied to the loaded plugins after).
    PluginRackState devicesOnly() const { auto copy = *this; copy.macros = {}; return copy; }
    PluginRackState devicesForReload() const {
        auto copy = devicesOnly();
        for (auto& effect : copy.effects) effect.wet = 1.0f;
        for (auto& layer : copy.layers) for (auto& effect : layer.effects) effect.wet = 1.0f;
        return copy;
    }
    bool valid() const {
        if (!instrument.valid() || effects.size() > static_cast<std::size_t>(maxEffectSlots) || layers.size() > static_cast<std::size_t>(maxInstrumentLayers)) return false;
        if (!parallel.valid() || instrument.chain != 0) return false;
        if (postFader < 0 || postFader > static_cast<int>(effects.size()) || (postFader != 0 && parallel.routed())) return false;
        if (!parallel.patch.valid(static_cast<int>(effects.size()))) return false;
        if (midiEffect.size() > 1) return false;
        for (const auto& midi : midiEffect)
            if (midi.descriptionXml.isEmpty() || !midi.valid() || midi.sidechain != -1 || midi.chain != 0) return false;
        std::array<std::array<bool, drumPadInsertCount>, drumPadCount> seenPads{};
        if (padInserts.size() > drumPadCount * drumPadInsertCount) return false;
        for (const auto& pad : padInserts) {
            if (!pad.valid()) return false;
            auto& seen = seenPads[static_cast<std::size_t>(pad.pad)][static_cast<std::size_t>(pad.slot)];
            if (seen) return false;
            seen = true;
        }
        for (const auto& effect : effects)
            if (!effect.valid() || effect.descriptionXml.isEmpty() || effect.chain >= std::max(1, parallel.chains)) return false;
        for (const auto& layer : layers) if (!layer.valid()) return false;
        for (int m = 0; m < rackMacroCount; ++m) {
            const auto& macro = macros[static_cast<std::size_t>(m)];
            if (!macro.valid()) return false;
            // One parameter follows one macro at most, so two knobs never fight over it.
            for (int n = 0; n < m; ++n)
                for (const auto& a : macros[static_cast<std::size_t>(n)].targets)
                    for (const auto& b : macro.targets) if (a.instance == b.instance && a.parameterId == b.parameterId) return false;
        }
        if (macroVariations.size() > static_cast<std::size_t>(maxMacroVariations)) return false;
        return std::all_of(macroVariations.begin(), macroVariations.end(), [](const MacroVariation& v) { return v.valid(); });
    }
};
// Name of the first plugin in the rack whose saved state exceeds the limit, or
// an empty string when every state fits. Lets save errors point at the culprit.
inline juce::String oversizedPluginName(const PluginRackState& rack) {
    if (!stateFits(rack.instrument.descriptionXml, rack.instrument.stateBase64)) return pluginDisplayName(rack.instrument);
    for (const auto& midi : rack.midiEffect)
        if (!stateFits(midi.descriptionXml, midi.stateBase64)) return pluginDisplayName(midi);
    for (const auto& effect : rack.effects)
        if (!stateFits(effect.descriptionXml, effect.stateBase64)) return pluginDisplayName(effect);
    for (const auto& pad : rack.padInserts)
        if (!stateFits(pad.plugin.descriptionXml, pad.plugin.stateBase64)) return pluginDisplayName(pad.plugin);
    return {};
}
// The four return tracks' FX racks (effects only, like the master's).
using ReturnRacks = std::array<PluginRackState, maxReturns>;
// The group buses' FX racks (effects only), one per bus slot whether or not the bus exists.
using BusRacks = std::array<PluginRackState, maxBuses>;

// Hex strings preserve all 64 bits through JSON implementations that use doubles.
inline juce::String instanceIdString(std::uint64_t id) {
    return juce::String::toHexString(static_cast<juce::int64>(id)).paddedLeft('0', 16);
}
inline bool parseInstanceId(const juce::var& value, std::uint64_t& id) {
    if (!value.isString()) return false;
    const auto text = value.toString();
    if (text.length() != 16 || !text.containsOnly("0123456789abcdefABCDEF")) return false;
    id = static_cast<std::uint64_t>(text.getHexValue64()); return true;
}
inline juce::var pluginToVar(const PluginState& p) {
    auto value = juce::var(new juce::DynamicObject()); auto* o = value.getDynamicObject();
    o->setProperty("description", p.descriptionXml); o->setProperty("state", p.stateBase64); o->setProperty("bypass", p.bypass);
    o->setProperty("instance", instanceIdString(p.instanceId));
    if (p.sidechain >= 0) o->setProperty("sidechain", p.sidechain);
    if (p.sidechain >= 0 && p.sidechainFrom != KeySource::track) o->setProperty("sidechainFrom", keySourceName(p.sidechainFrom));
    if (p.wet != 1.0f) o->setProperty("hostWet", p.wet);
    if (p.chain != 0) o->setProperty("chain", p.chain);   // format 81
    if (p.label.isNotEmpty()) o->setProperty("label", p.label);   // format 122
    return value;
}
inline juce::var rackToVar(const PluginRackState& rack) {
    auto value = juce::var(new juce::DynamicObject()); auto* o = value.getDynamicObject();
    o->setProperty("instrument", pluginToVar(rack.instrument));
    if (!rack.padInserts.empty()) {
        juce::Array<juce::var> pads;
        for (const auto& entry : rack.padInserts) {
            auto value = pluginToVar(entry.plugin);
            auto* item = value.getDynamicObject();
            item->setProperty("pad", entry.pad);
            item->setProperty("slot", entry.slot);
            pads.add(std::move(value));
        }
        o->setProperty("padInserts", juce::var(pads));
    }
    juce::Array<juce::var> fx; for (const auto& p : rack.effects) fx.add(pluginToVar(p));
    o->setProperty("effects", juce::var(fx));
    if (!rack.midiEffect.empty()) o->setProperty("midiEffect", pluginToVar(rack.midiEffect.front()));   // format 116
    // Format 44: written only when the track has layers.
    if (!rack.layers.empty()) {
        juce::Array<juce::var> layers;
        for (const auto& l : rack.layers) {
            auto layer = pluginToVar(l.instrument); auto* lo = layer.getDynamicObject();
            lo->setProperty("low", l.lowKey); lo->setProperty("high", l.highKey); lo->setProperty("gain", static_cast<double>(l.gain));
            if (l.lowVelocity != 1 || l.highVelocity != 127) {   // format 45: written only when not every velocity
                lo->setProperty("velocityLow", l.lowVelocity); lo->setProperty("velocityHigh", l.highVelocity);
            }
            if (l.transpose != 0) lo->setProperty("transpose", l.transpose);   // format 45
            if (!l.effects.empty()) {   // written only when the layer has effects of its own
                juce::Array<juce::var> fx; for (const auto& e : l.effects) fx.add(pluginToVar(e));
                lo->setProperty("effects", fx);
            }
            layers.add(layer);
        }
        o->setProperty("layers", layers);
    }
    if (rack.postFader != 0) o->setProperty("postFader", rack.postFader);   // format 137
    // Format 81: written only when the rack has parallel chains.
    const auto chainsOnly = [&] { auto c = rack.parallel; c.patch = {}; return c; }();
    if (!chainsOnly.isDefault()) {
        auto par = juce::var(new juce::DynamicObject()); auto* po = par.getDynamicObject();
        po->setProperty("chains", rack.parallel.chains);
        juce::Array<juce::var> mix;
        for (int c = 0; c < rack.parallel.chains; ++c) {
            const auto& m = rack.parallel.mix[static_cast<std::size_t>(c)];
            auto entry = juce::var(new juce::DynamicObject()); auto* eo = entry.getDynamicObject();
            eo->setProperty("gain", static_cast<double>(m.gain)); eo->setProperty("pan", static_cast<double>(m.pan)); eo->setProperty("mute", m.mute);
            if (m.crossover > 0.0f) eo->setProperty("crossover", static_cast<double>(m.crossover));   // format 153
            mix.add(entry);
        }
        po->setProperty("mix", mix);
        if (rack.parallel.selectorOn) { po->setProperty("selector", static_cast<double>(rack.parallel.selector)); }
        if (rack.parallel.midSide) po->setProperty("midSide", true);   // format 152
        if (rack.parallel.freqSplit) po->setProperty("freqSplit", true);   // format 153
        o->setProperty("parallel", par);
    }
    if (rack.parallel.patch.on) {   // format 154: the Patcher's edges (an empty list is a Patcher with nothing connected)
        juce::Array<juce::var> edges;
        for (int i = 0; i < rack.parallel.patch.count; ++i) {
            const auto& e = rack.parallel.patch.edges[static_cast<std::size_t>(i)];
            auto entry = juce::var(new juce::DynamicObject()); auto* eo = entry.getDynamicObject();
            eo->setProperty("from", e.from); eo->setProperty("to", e.to); eo->setProperty("gain", static_cast<double>(e.gain));
            edges.add(entry);
        }
        o->setProperty("patcher", edges);
    }
    // Format 40: written only when a macro is named, moved or mapped.
    if (rack.macros.touched()) {
        juce::Array<juce::var> macros;
        for (const auto& m : rack.macros.view()) {
            auto macro = juce::var(new juce::DynamicObject()); auto* mo = macro.getDynamicObject();
            if (m.name.isNotEmpty()) mo->setProperty("name", m.name);
            mo->setProperty("value", static_cast<double>(m.value));
            juce::Array<juce::var> targets;
            for (const auto& t : m.targets) {
                auto target = juce::var(new juce::DynamicObject()); auto* to = target.getDynamicObject();
                to->setProperty("instance", instanceIdString(t.instance)); to->setProperty("parameter", t.parameterId);
                to->setProperty("from", static_cast<double>(t.from)); to->setProperty("to", static_cast<double>(t.to));
                targets.add(target);
            }
            mo->setProperty("targets", targets);
            if (!m.lfo.isDefault()) {   // format 104
                auto lfo = juce::var(new juce::DynamicObject()); auto* lo = lfo.getDynamicObject();
                lo->setProperty("on", m.lfo.on); lo->setProperty("shape", m.lfo.shape); lo->setProperty("sync", m.lfo.sync);
                lo->setProperty("rate", static_cast<double>(m.lfo.rate)); lo->setProperty("division", m.lfo.division);
                lo->setProperty("depth", static_cast<double>(m.lfo.depth)); lo->setProperty("phase", static_cast<double>(m.lfo.phase));
                if (m.lfo.fast) lo->setProperty("fast", true);   // format 161
                mo->setProperty("lfo", lfo);
            }
            if (!m.follower.isDefault()) {   // format 105
                auto follower = juce::var(new juce::DynamicObject()); auto* fo = follower.getDynamicObject();
                fo->setProperty("on", m.follower.on); fo->setProperty("source", instanceIdString(m.follower.source));
                fo->setProperty("attackMs", static_cast<double>(m.follower.attackMs)); fo->setProperty("releaseMs", static_cast<double>(m.follower.releaseMs));
                fo->setProperty("depth", static_cast<double>(m.follower.depth)); fo->setProperty("gain", static_cast<double>(m.follower.gain));
                fo->setProperty("curve", static_cast<double>(m.follower.curve)); fo->setProperty("threshold", static_cast<double>(m.follower.threshold));   // format 107
                mo->setProperty("follower", follower);
            }
            if (!m.envelope.isDefault()) {   // format 138
                auto envelope = juce::var(new juce::DynamicObject()); auto* eo = envelope.getDynamicObject();
                eo->setProperty("on", m.envelope.on); eo->setProperty("source", instanceIdString(m.envelope.source));
                eo->setProperty("attackMs", static_cast<double>(m.envelope.attackMs)); eo->setProperty("decayMs", static_cast<double>(m.envelope.decayMs));
                eo->setProperty("sustain", static_cast<double>(m.envelope.sustain)); eo->setProperty("releaseMs", static_cast<double>(m.envelope.releaseMs));
                eo->setProperty("depth", static_cast<double>(m.envelope.depth));
                mo->setProperty("envelope", envelope);
            }
            if (!m.shaper.isDefault()) {   // format 155
                auto shaper = juce::var(new juce::DynamicObject()); auto* so = shaper.getDynamicObject();
                so->setProperty("on", m.shaper.on); so->setProperty("count", m.shaper.count); so->setProperty("division", m.shaper.division);
                so->setProperty("depth", static_cast<double>(m.shaper.depth)); so->setProperty("smooth", static_cast<double>(m.shaper.smooth));
                so->setProperty("phase", static_cast<double>(m.shaper.phase));
                juce::Array<juce::var> steps;
                for (const auto v : m.shaper.steps) steps.add(static_cast<double>(v));
                so->setProperty("steps", steps);
                mo->setProperty("shaper", shaper);
            }
            if (!m.formula.isDefault()) {   // format 155
                auto formula = juce::var(new juce::DynamicObject()); auto* fo = formula.getDynamicObject();
                fo->setProperty("on", m.formula.on); fo->setProperty("text", juce::String(m.formula.text));
                mo->setProperty("formula", formula);
            }
            macros.add(macro);
        }
        o->setProperty("macros", macros);
    }
    // Format 48: written only when the rack keeps a variation.
    if (!rack.macroVariations.empty()) {
        juce::Array<juce::var> variations;
        for (const auto& v : rack.macroVariations) {
            auto variation = juce::var(new juce::DynamicObject());
            variation.getDynamicObject()->setProperty("name", v.name);
            juce::Array<juce::var> values;
            for (const float x : v.values) values.add(static_cast<double>(x));
            variation.getDynamicObject()->setProperty("values", values);
            variations.add(variation);
        }
        o->setProperty("macroVariations", variations);
    }
    return value;
}
inline bool pluginFromVar(const juce::var& value, PluginState& p) {
    const auto* o = value.getDynamicObject(); if (!o) return false;
    auto d = o->getProperty("description"), s = o->getProperty("state"), b = o->getProperty("bypass");
    if (!d.isString() || !s.isString() || !b.isBool()) return false;
    PluginState parsed{d.toString(), s.toString(), static_cast<bool>(b)};
    // Legacy states acquire an identity once, on load. Copies and undo preserve it.
    if (o->hasProperty("instance") && !parseInstanceId(o->getProperty("instance"), parsed.instanceId)) return false;
    // Absent before project format 21: no sidechain.
    if (o->hasProperty("sidechain")) {
        if (!o->getProperty("sidechain").isInt()) return false;
        parsed.sidechain = static_cast<int>(o->getProperty("sidechain"));
    }
    // Absent before format 25: a track before its FX.
    if (o->hasProperty("sidechainFrom")) {
        const auto from = o->getProperty("sidechainFrom").toString();
        if (!o->getProperty("sidechainFrom").isString() || parsed.sidechain < 0) return false;
        if (from == "post") parsed.sidechainFrom = KeySource::trackPostFader;
        else if (from == "bus") parsed.sidechainFrom = KeySource::bus;
        else if (from == "return") parsed.sidechainFrom = KeySource::returnTrack;
        else if (from != "track") return false;
    }
    if (o->hasProperty("hostWet")) {
        const auto mix = o->getProperty("hostWet");
        if (!mix.isDouble() && !mix.isInt() && !mix.isInt64()) return false;
        const double wet = static_cast<double>(mix);
        if (!std::isfinite(wet) || wet < 0.0 || wet > 1.0) return false;
        parsed.wet = static_cast<float>(wet);
    }
    if (o->hasProperty("chain")) {   // format 81: absent on a serial effect
        if (!o->getProperty("chain").isInt()) return false;
        parsed.chain = static_cast<int>(o->getProperty("chain"));
    }
    if (o->hasProperty("label")) {   // format 122: absent on a plugin with its own name
        if (!o->getProperty("label").isString()) return false;
        parsed.label = o->getProperty("label").toString();
    }
    if (!parsed.valid()) return false;
    p = std::move(parsed); return true;
}
inline bool rackFromVar(const juce::var& value, PluginRackState& rack) {
    const auto* o = value.getDynamicObject(); if (!o || !pluginFromVar(o->getProperty("instrument"), rack.instrument)) return false;
    rack.postFader = 0;
    if (o->hasProperty("postFader")) {   // the rack's valid() checks the range once its FX are read
        if (!o->getProperty("postFader").isInt()) return false;
        rack.postFader = static_cast<int>(o->getProperty("postFader"));
    }
    rack.padInserts.clear();
    if (o->hasProperty("padInserts")) {
        const auto* pads = o->getProperty("padInserts").getArray();
        if (pads == nullptr || pads->size() > drumPadCount * static_cast<int>(drumPadInsertCount)) return false;
        for (const auto& value : *pads) {
            const auto* item = value.getDynamicObject();
            PadPluginSlot entry;
            if (item == nullptr || !item->getProperty("pad").isInt() || !item->getProperty("slot").isInt()
                || !pluginFromVar(value, entry.plugin)) return false;
            entry.pad = static_cast<int>(item->getProperty("pad"));
            entry.slot = static_cast<int>(item->getProperty("slot"));
            if (!entry.valid()) return false;
            rack.padInserts.push_back(std::move(entry));
        }
    }
    rack.midiEffect.clear();
    if (o->hasProperty("midiEffect")) {
        PluginState midi;
        if (!pluginFromVar(o->getProperty("midiEffect"), midi) || midi.descriptionXml.isEmpty()) return false;
        rack.midiEffect.push_back(std::move(midi));
    }
    const auto effects = o->getProperty("effects"); const auto* list = effects.getArray();
    if (!list || list->size() > static_cast<std::size_t>(maxEffectSlots)) return false;
    for (const auto& v : *list) { PluginState p; if (!pluginFromVar(v,p)) return false; rack.effects.push_back(std::move(p)); }
    if (o->hasProperty("layers")) {   // absent before format 44, and on a rack without layers
        const auto* saved = o->getProperty("layers").getArray();
        if (!saved || saved->isEmpty() || saved->size() > maxInstrumentLayers) return false;
        for (const auto& v : *saved) {
            const auto* lo = v.getDynamicObject();
            InstrumentLayer layer;
            if (!lo || !pluginFromVar(v, layer.instrument)) return false;
            const auto low = lo->getProperty("low"), high = lo->getProperty("high"), gain = lo->getProperty("gain");
            if (!low.isInt() || !high.isInt() || !(gain.isDouble() || gain.isInt())) return false;
            layer.lowKey = static_cast<int>(low); layer.highKey = static_cast<int>(high); layer.gain = static_cast<float>(static_cast<double>(gain));
            if (lo->hasProperty("velocityLow") || lo->hasProperty("velocityHigh")) {
                const auto vl = lo->getProperty("velocityLow"), vh = lo->getProperty("velocityHigh");
                if (!vl.isInt() || !vh.isInt()) return false;
                layer.lowVelocity = static_cast<int>(vl); layer.highVelocity = static_cast<int>(vh);
            }
            if (lo->hasProperty("transpose")) {
                const auto t = lo->getProperty("transpose");
                if (!t.isInt()) return false;
                layer.transpose = static_cast<int>(t);
            }
            if (lo->hasProperty("effects")) {
                const auto* fx = lo->getProperty("effects").getArray();
                if (!fx || fx->isEmpty() || fx->size() > maxLayerEffects) return false;
                for (const auto& e : *fx) { PluginState effect; if (!pluginFromVar(e, effect)) return false; layer.effects.push_back(std::move(effect)); }
            }
            if (!layer.valid()) return false;
            rack.layers.push_back(std::move(layer));
        }
    }
    if (o->hasProperty("patcher")) {   // absent before format 154, and when the Patcher is off
        const auto* edges = o->getProperty("patcher").getArray();
        if (!edges || edges->size() > patcher::maxEdges) return false;
        rack.parallel.patch.on = true;
        for (const auto& value : *edges) {
            const auto* eo = value.getDynamicObject();
            if (!eo || !eo->getProperty("from").isInt() || !eo->getProperty("to").isInt()) return false;
            const auto gain = eo->getProperty("gain");
            if (!(gain.isDouble() || gain.isInt() || gain.isInt64())) return false;
            rack.parallel.patch.edges[static_cast<std::size_t>(rack.parallel.patch.count++)] = {static_cast<int>(eo->getProperty("from")), static_cast<int>(eo->getProperty("to")), static_cast<float>(static_cast<double>(gain))};
        }
    }
    if (o->hasProperty("parallel")) {   // absent before format 81, and on a serial rack
        const auto* po = o->getProperty("parallel").getDynamicObject();
        if (!po || !po->getProperty("chains").isInt()) return false;
        const auto* mix = po->getProperty("mix").getArray();
        rack.parallel.chains = static_cast<int>(po->getProperty("chains"));
        if (!mix || rack.parallel.chains < 2 || rack.parallel.chains > maxParallelChains || mix->size() != rack.parallel.chains) return false;
        const auto number = [](const juce::var& v, float& out) {
            if (!(v.isDouble() || v.isInt() || v.isInt64())) return false;
            out = static_cast<float>(static_cast<double>(v)); return true;
        };
        for (int c = 0; c < rack.parallel.chains; ++c) {
            const auto* eo = (*mix)[c].getDynamicObject();
            auto& m = rack.parallel.mix[static_cast<std::size_t>(c)];
            if (!eo || !number(eo->getProperty("gain"), m.gain) || !number(eo->getProperty("pan"), m.pan) || !eo->getProperty("mute").isBool()) return false;
            m.mute = static_cast<bool>(eo->getProperty("mute"));
            if (eo->hasProperty("crossover") && !number(eo->getProperty("crossover"), m.crossover)) return false;
        }
        if (po->hasProperty("selector")) {
            if (!number(po->getProperty("selector"), rack.parallel.selector)) return false;
            rack.parallel.selectorOn = true;
        }
        if (po->hasProperty("freqSplit")) {
            if (!po->getProperty("freqSplit").isBool()) return false;
            rack.parallel.freqSplit = static_cast<bool>(po->getProperty("freqSplit"));
        }
        if (po->hasProperty("midSide")) {
            if (!po->getProperty("midSide").isBool()) return false;
            rack.parallel.midSide = static_cast<bool>(po->getProperty("midSide"));
        }
    }
    if (o->hasProperty("macros")) {   // absent before format 40, and when every macro is untouched
        const auto* saved = o->getProperty("macros").getArray();
        if (!saved || saved->size() != rackMacroCount) return false;
        const auto number = [](const juce::var& v, float& out) {
            if (!(v.isDouble() || v.isInt() || v.isInt64())) return false;
            out = static_cast<float>(static_cast<double>(v)); return true;
        };
        for (int m = 0; m < rackMacroCount; ++m) {
            const auto* mo = (*saved)[m].getDynamicObject();
            if (!mo) return false;
            auto& macro = rack.macros[static_cast<std::size_t>(m)];
            if (mo->hasProperty("name")) {
                if (!mo->getProperty("name").isString()) return false;
                macro.name = mo->getProperty("name").toString();
            }
            if (!number(mo->getProperty("value"), macro.value)) return false;
            const auto* targets = mo->getProperty("targets").getArray();
            if (!targets) return false;
            for (const auto& tv : *targets) {
                const auto* to = tv.getDynamicObject();
                MacroTarget t;
                if (!to || !parseInstanceId(to->getProperty("instance"), t.instance) || !to->getProperty("parameter").isString()
                    || !number(to->getProperty("from"), t.from) || !number(to->getProperty("to"), t.to)) return false;
                t.parameterId = to->getProperty("parameter").toString();
                macro.targets.push_back(std::move(t));
            }
            if (mo->hasProperty("lfo")) {   // format 104
                const auto* lo = mo->getProperty("lfo").getDynamicObject();
                if (!lo || !lo->getProperty("on").isBool() || !lo->getProperty("sync").isBool() || !lo->getProperty("shape").isInt()
                    || !lo->getProperty("division").isInt()) return false;
                auto& l = macro.lfo;
                l.on = static_cast<bool>(lo->getProperty("on")); l.sync = static_cast<bool>(lo->getProperty("sync"));
                l.shape = static_cast<int>(lo->getProperty("shape")); l.division = static_cast<int>(lo->getProperty("division"));
                if (lo->hasProperty("fast")) {   // format 161
                    if (!lo->getProperty("fast").isBool()) return false;
                    l.fast = static_cast<bool>(lo->getProperty("fast"));
                }
                if (!number(lo->getProperty("rate"), l.rate) || !number(lo->getProperty("depth"), l.depth) || !number(lo->getProperty("phase"), l.phase)
                    || !l.valid()) return false;
            }
            if (mo->hasProperty("shaper")) {   // format 155
                const auto* so = mo->getProperty("shaper").getDynamicObject();
                if (!so || !so->getProperty("on").isBool() || !so->getProperty("count").isInt() || !so->getProperty("division").isInt()) return false;
                auto& sh = macro.shaper;
                sh.on = static_cast<bool>(so->getProperty("on")); sh.count = static_cast<int>(so->getProperty("count"));
                sh.division = static_cast<int>(so->getProperty("division"));
                const auto* steps = so->getProperty("steps").getArray();
                if (!steps || steps->size() != maxShaperSteps) return false;
                for (int i = 0; i < maxShaperSteps; ++i)
                    if (!number((*steps)[i], sh.steps[static_cast<std::size_t>(i)])) return false;
                if (!number(so->getProperty("depth"), sh.depth) || !number(so->getProperty("smooth"), sh.smooth)
                    || !number(so->getProperty("phase"), sh.phase) || !sh.valid()) return false;
            }
            if (mo->hasProperty("formula")) {   // format 155
                const auto* fo = mo->getProperty("formula").getDynamicObject();
                if (!fo || !fo->getProperty("on").isBool() || !fo->getProperty("text").isString()) return false;
                macro.formula.on = static_cast<bool>(fo->getProperty("on"));
                macro.formula.text = fo->getProperty("text").toString().toStdString();
                if (!macro.formula.valid()) return false;
            }
            if (mo->hasProperty("envelope")) {   // format 138
                const auto* eo = mo->getProperty("envelope").getDynamicObject();
                if (!eo || !eo->getProperty("on").isBool()) return false;
                auto& e = macro.envelope;
                e.on = static_cast<bool>(eo->getProperty("on"));
                if (!parseInstanceId(eo->getProperty("source"), e.source) || !number(eo->getProperty("attackMs"), e.attackMs)
                    || !number(eo->getProperty("decayMs"), e.decayMs) || !number(eo->getProperty("sustain"), e.sustain)
                    || !number(eo->getProperty("releaseMs"), e.releaseMs) || !number(eo->getProperty("depth"), e.depth) || !e.valid()) return false;
            }
            if (mo->hasProperty("follower")) {   // format 105
                const auto* fo = mo->getProperty("follower").getDynamicObject();
                if (!fo || !fo->getProperty("on").isBool()) return false;
                auto& f = macro.follower;
                f.on = static_cast<bool>(fo->getProperty("on"));
                if (!parseInstanceId(fo->getProperty("source"), f.source) || !number(fo->getProperty("attackMs"), f.attackMs)
                    || !number(fo->getProperty("releaseMs"), f.releaseMs) || !number(fo->getProperty("depth"), f.depth)
                    || !number(fo->getProperty("gain"), f.gain)) return false;
                if (fo->hasProperty("curve") && !number(fo->getProperty("curve"), f.curve)) return false;   // format 107
                if (fo->hasProperty("threshold") && !number(fo->getProperty("threshold"), f.threshold)) return false;
                if (!f.valid()) return false;
            }
        }
    }
    if (o->hasProperty("macroVariations")) {   // format 48
        const auto* saved = o->getProperty("macroVariations").getArray();
        if (!saved || saved->size() > maxMacroVariations) return false;
        for (const auto& entry : *saved) {
            const auto* vo = entry.getDynamicObject();
            const auto* values = vo != nullptr ? vo->getProperty("values").getArray() : nullptr;
            if (!vo || !vo->getProperty("name").isString() || !values || values->size() != rackMacroCount) return false;
            MacroVariation v; v.name = vo->getProperty("name").toString();
            for (int m = 0; m < rackMacroCount; ++m) {
                const auto& x = (*values)[m];
                if (!(x.isDouble() || x.isInt() || x.isInt64())) return false;
                v.values[static_cast<std::size_t>(m)] = static_cast<float>(static_cast<double>(x));
            }
            rack.macroVariations.push_back(std::move(v));
        }
    }
    return rack.valid();
}
}
