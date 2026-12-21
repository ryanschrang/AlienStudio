#pragma once
#include "CommandEngine.h"
#include "StockEffects.h"
#include "WavExport.h"
#include "MasteringTargets.h"
#include <optional>
#include <initializer_list>
#include <vector>

// T2-03: a gentle mastering chain for Master FX. One action appends Alien EQ, Alien Compressor and
// Alien Limiter, with fixed conservative settings, after whatever the master rack already holds. It is a
// preset, not an assistant: it does not listen to the mix, and every device is an ordinary stock effect
// that can be edited, bypassed, moved or removed afterwards. The chain is three InsertDevice commands in
// one batch, so it is one Undo step and adds no command of its own and nothing to the project format.
namespace alien::mastering {
inline constexpr int devices = 3;
inline constexpr const char* undoLabel = "Add mastering chain";
inline constexpr const char* assistantUndoLabel = "Master from analysis";

struct Setting { const char* id; float value; };

// EQ: trim a little low-mid build-up and add a little air. Everything else stays flat.
inline constexpr std::array<Setting, 6> eqSettings{{
    {stock::eq::m1Freq, 300.0f}, {stock::eq::m1Gain, -1.0f}, {stock::eq::m1Q, 0.7f},
    {stock::eq::highFreq, 10000.0f}, {stock::eq::highGain, 1.0f}, {stock::eq::output, 0.0f}}};
// Compressor: slow, low-ratio glue with no make-up gain, so it never makes the mix louder by itself.
inline constexpr std::array<Setting, 7> compressorSettings{{
    {stock::comp::threshold, -12.0f}, {stock::comp::ratio, 1.5f}, {stock::comp::attack, 30.0f}, {stock::comp::release, 200.0f},
    {stock::comp::knee, 6.0f}, {stock::comp::makeup, 0.0f}, {stock::comp::mix, 1.0f}}};
// Limiter: a safety ceiling only. No input gain, so it works only on peaks above -1 dBTP; true peak is on, so the
// level between samples is held to the ceiling too, as the export's meter reads it.
inline constexpr std::array<Setting, 4> limiterSettings{{
    {stock::limiter::gain, 0.0f}, {stock::limiter::ceiling, -1.0f}, {stock::limiter::release, 150.0f},
    {stock::limiter::truePeak, 1.0f}}};

// A stock effect as a rack records it, with its saved state holding `settings` (other parameters keep
// their defaults). Message thread only: it builds the effect once to write its state.
template <std::size_t Count>
inline PluginState device(const stock::Info& info, const std::array<Setting, Count>& settings) {
    juce::String state;
    if (auto effect = stock::create(info.id)) {
        for (const auto& setting : settings)
        {
            auto* any = effect->parameters.getParameter(setting.id);
            if (auto* parameter = dynamic_cast<juce::AudioParameterFloat*>(any)) *parameter = setting.value;
            else if (auto* toggle = dynamic_cast<juce::AudioParameterBool*>(any)) *toggle = setting.value >= 0.5f;
        }
        juce::MemoryBlock bytes;
        effect->getStateInformation(bytes);
        state = bytes.toBase64Encoding();
    }
    return PluginState(stock::describe(info).createXml()->toString(), state);
}

// EQ, then compressor, then limiter last. Each call makes devices with new identities.
inline std::vector<PluginState> chain(const ChainPreset& preset = chainPresets.front()) {
    const std::array<Setting, 6> eq{{
        {stock::eq::m1Freq, 300.0f}, {stock::eq::m1Gain, preset.lowMidGain}, {stock::eq::m1Q, 0.7f},
        {stock::eq::highFreq, 10000.0f}, {stock::eq::highGain, preset.highGain}, {stock::eq::output, 0.0f}}};
    const std::array<Setting, 7> compressor{{
        {stock::comp::threshold, -12.0f}, {stock::comp::ratio, preset.ratio},
        {stock::comp::attack, preset.attackMs}, {stock::comp::release, preset.releaseMs},
        {stock::comp::knee, 6.0f}, {stock::comp::makeup, 0.0f}, {stock::comp::mix, 1.0f}}};
    return {device(stock::catalog[0], eq), device(stock::catalog[1], compressor), device(stock::catalog[4], limiterSettings)};
}

// ---- The assistant (FINISH-02) ---------------------------------------------------------------------------------
// It listens to the mix before Master FX (a render of the Song with the master rack empty) and sets the same chain
// from what it hears: the EQ's low shelf, low-mid bell and high shelf lean toward a reference balance, and the
// limiter's gain brings the integrated loudness toward a target. Every move is small and bounded, so the result is a
// starting point to adjust by ear, not a finished master.
inline constexpr double defaultTargetLufs = -14.0;
inline constexpr float maxLimiterGainDb = 12.0f;
// The reference balance, per octave relative to 500 Hz to 4 kHz: pink noise tilted down by 1.5 dB per octave, a
// common broad target for finished mixes, read at each band's centre (about 50 Hz, 245 Hz, 1.4 kHz and 10 kHz).
// It is an approximation for a starting point, not a measured genre curve.
inline constexpr std::array<double, SpectralBalance48k::count> referenceBalance{7.3, 3.8, 0.0, -4.2};


struct Suggestion {
    float lowGain{}, lowMidGain{}, highGain{};   // dB on the EQ's low shelf (100 Hz), low-mid bell (300 Hz), high shelf (10 kHz)
    float limiterGain{};                         // dB into the limiter (its ceiling stays -1, now in dBTP)
    double lufs{}, truePeakDb{};                 // what was measured
    std::array<double, SpectralBalance48k::count> balance{};
};
inline float roundToHalf(double db) { return static_cast<float>(std::round(db * 2.0) / 2.0); }
// The settings for a mix with these levels, or nothing when there is nothing to measure (a silent Song).
inline std::optional<Suggestion> suggest(const MasterExportLevels& levels, double targetLufs = defaultTargetLufs,
                                         const std::array<double, SpectralBalance48k::count>& reference = referenceBalance,
                                         const Strength& strength = strengths[defaultStrength]) {
    if (!levels.integratedLufs || !levels.balance) return std::nullopt;
    Suggestion s;
    s.lufs = *levels.integratedLufs;
    s.truePeakDb = levels.truePeak > 0 ? 20.0 * std::log10(levels.truePeak) : -200.0;
    s.balance = *levels.balance;
    // A share of each band's distance from the reference, bounded either way: a lean, never a correction.
    const auto lean = [&](int band) {
        const auto i = static_cast<std::size_t>(band);
        return roundToHalf(std::clamp(strength.eqShare * (reference[i] - s.balance[i]), -strength.maxEqDb, strength.maxEqDb));
    };
    s.lowGain = lean(SpectralBalance48k::low);
    s.lowMidGain = lean(SpectralBalance48k::lowMid);
    s.highGain = lean(SpectralBalance48k::high);
    // Only ever louder: a mix already at or past the target gets no gain, and the limiter only guards its peaks.
    s.limiterGain = roundToHalf(std::clamp(strength.loudnessShare * (targetLufs - s.lufs), 0.0, static_cast<double>(maxLimiterGainDb)));
    return s;
}
// The suggestion toward a target's loudness and balance.
inline std::optional<Suggestion> suggest(const MasterExportLevels& levels, const Target& target, const Strength& strength = strengths[defaultStrength]) {
    return suggest(levels, target.lufs, target.balance(), strength);
}
// The names the assistant gives its devices, in chain order, so that a later run can find and replace them. A device
// the user renames is theirs from then on.
inline constexpr std::array<const char*, devices> assistantLabels{"Mastering EQ", "Mastering compressor", "Mastering limiter"};
inline constexpr std::array<int, devices> catalogIndex{0, 1, 4};   // EQ, compressor, limiter in stock::catalog
inline bool isAssistantDevice(const PluginState& device) {
    for (std::size_t i = 0; i < assistantLabels.size(); ++i)
        if (device.label == assistantLabels[i])
            return device.descriptionXml == stock::describe(stock::catalog[static_cast<std::size_t>(catalogIndex[i])]).createXml()->toString();
    return false;
}
inline bool hasAssistantChain(const ProjectDocument& d) {
    return std::any_of(d.masterPlugins.effects.begin(), d.masterPlugins.effects.end(), isAssistantDevice);
}
// The chain with the suggestion's settings in place of the fixed ones, and the chosen character's compressor.
inline std::vector<PluginState> chain(const Suggestion& s, const ChainPreset& character = chainPresets.front()) {
    const std::array<Setting, 8> eq{{
        {stock::eq::lowFreq, 100.0f}, {stock::eq::lowGain, s.lowGain},
        {stock::eq::m1Freq, 300.0f}, {stock::eq::m1Gain, s.lowMidGain}, {stock::eq::m1Q, 0.7f},
        {stock::eq::highFreq, 10000.0f}, {stock::eq::highGain, s.highGain}, {stock::eq::output, 0.0f}}};
    const std::array<Setting, 4> limiter{{{stock::limiter::gain, s.limiterGain}, {stock::limiter::ceiling, -1.0f}, {stock::limiter::release, 150.0f},
                                          {stock::limiter::truePeak, 1.0f}}};
    const std::array<Setting, 7> compressor{{
        {stock::comp::threshold, -12.0f}, {stock::comp::ratio, character.ratio},
        {stock::comp::attack, character.attackMs}, {stock::comp::release, character.releaseMs},
        {stock::comp::knee, 6.0f}, {stock::comp::makeup, 0.0f}, {stock::comp::mix, 1.0f}}};
    std::vector<PluginState> made{device(stock::catalog[0], eq), device(stock::catalog[1], compressor), device(stock::catalog[4], limiter)};
    for (std::size_t i = 0; i < made.size(); ++i) made[i].label = assistantLabels[i];
    return made;
}
// What the assistant heard and did, in one line for the status bar.
inline juce::String describe(const Suggestion& s, double targetLufs = defaultTargetLufs) {
    const auto db = [](double v) { return (v > 0 ? "+" : "") + juce::String(v, 1) + " dB"; };
    return "Mix measured at " + juce::String(s.lufs, 1) + " LUFS, true peak " + juce::String(s.truePeakDb, 1) + " dBTP. Set the EQ to "
        + db(s.lowGain) + " low, " + db(s.lowMidGain) + " low-mid, " + db(s.highGain) + " high, and the limiter to " + db(s.limiterGain)
        + " toward " + juce::String(targetLufs, 0) + " LUFS with a -1 dBTP true-peak ceiling. A starting point: adjust by ear.";
}
inline juce::String describe(const Suggestion& s, const Target& target) {
    return "Target: " + juce::String(target.name) + ". " + describe(s, target.lufs);
}

// Why the chain cannot go on the master rack as it stands, or nothing. `replaced` counts devices about to be removed.
inline juce::String refusal(const ProjectDocument& d, int replaced = 0) {
    const int free = device_edit::maxEffects - static_cast<int>(d.masterPlugins.effects.size()) + replaced;
    if (free >= devices) return {};
    return "The mastering chain needs three free Master FX slots, and " + juce::String(free == 0 ? "none is" : free == 1 ? "only one is" : "only two are")
        + " free. Remove an effect from Master FX first.";
}

// The assistant's own refusal: its earlier devices make room.
inline juce::String assistantRefusal(const ProjectDocument& d) {
    return refusal(d, static_cast<int>(std::count_if(d.masterPlugins.effects.begin(), d.masterPlugins.effects.end(), isAssistantDevice)));
}

// The chain as commands: appended after the master's existing effects, which keep their slots.
inline std::vector<command::Command> commands(const ProjectDocument& d, std::vector<PluginState> devices = chain()) {
    std::vector<command::Command> list;
    int slot = static_cast<int>(d.masterPlugins.effects.size());
    for (auto& effect : devices) list.push_back(command::InsertDevice{RackStage::master, 0, slot++, std::move(effect)});
    return list;
}

// The assistant's chain as commands: its earlier devices are removed and the new ones take the first one's place.
inline std::vector<command::Command> assistantCommands(const ProjectDocument& d, std::vector<PluginState> devices) {
    std::vector<command::Command> list;
    const auto& effects = d.masterPlugins.effects;
    int slot = -1, removed = 0;
    for (int i = static_cast<int>(effects.size()) - 1; i >= 0; --i)
        if (isAssistantDevice(effects[static_cast<std::size_t>(i)])) {
            list.push_back(command::RemoveDevice{RackStage::master, 0, i});
            slot = i; ++removed;
        }
    if (slot < 0) slot = static_cast<int>(effects.size()) - removed;
    for (auto& effect : devices) list.push_back(command::InsertDevice{RackStage::master, 0, slot++, std::move(effect)});
    return list;
}

// Adds the chain as one Undo step. Like CommandEngine::executeWithPlugins, live plugin state is
// captured only once the edit is known to be accepted, and the racks are rebuilt only if it was made. With a
// suggestion, the chain carries the assistant's settings and replaces the assistant's earlier one.
template <class Capture, class Rebuild>
inline command::Result add(ProjectController& controller, Capture&& capture, Rebuild&& rebuild, const std::optional<Suggestion>& suggestion = std::nullopt,
                           const ChainPreset& preset = chainPresets.front()) {
    const auto refused = [](const juce::String& why) { command::Result r; r.error = why; return r; };
    if (controller.isBusy()) return refused("The project is busy; try again when it has finished.");
    if (!controller.canEditMidiClips()) return refused("Stop recording before changing plugins.");
    const auto why = suggestion ? assistantRefusal(controller.document()) : refusal(controller.document());
    if (why.isNotEmpty()) return refused(why);
    return command::CommandEngine(controller).batchWithPlugins(
        suggestion ? assistantCommands(controller.document(), chain(*suggestion, preset)) : commands(controller.document(), chain(preset)),
        suggestion ? assistantUndoLabel : undoLabel, capture, rebuild);
}
inline command::Result add(ProjectController& controller) { return add(controller, [] {}, [] {}); }
} // namespace alien::mastering
