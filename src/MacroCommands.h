#pragma once
#include "SidechainCommands.h"
#include <optional>

// Pure document edits for a plugin rack's eight macros (RACK-01, T2-02). The controller and command Preview share
// them, so what Preview predicts is what the live edit does. They change only the document: the host then sets the
// mapped parameters of the loaded plugins from the macros (PluginHost::applyMacros).
namespace alien::macro_edit {
enum class Kind { value, rename, map, unmap, storeVariation, removeVariation, renameVariation, lfo, follower, envelope, shaper, formula };
struct Edit {
    Kind kind{Kind::value};
    RackStage stage{RackStage::track};
    int rack{-1};          // a track, return slot or bus slot; 0 for the master
    int macro{-1};         // 0 to 7
    double value{};        // value: 0 to 1
    juce::String name;     // rename: empty gives the macro its default name again
    MacroTarget target;    // map: the parameter and its range; unmap: the parameter (its range is ignored)
    int variation{-1};     // update, rename or remove: which, from 0 (storeVariation keeps the macros' values under `name`)
    MacroLfo lfo;          // lfo: the macro's new LFO settings
    MacroFollower follower;   // follower: the new settings (its source is set from followerTrack)
    int followerTrack{-1}; // follower: the Session track listened to; -1 keeps the one it has
    MacroEnvelope envelope;   // envelope: the new settings (its source is set from followerTrack)
    MacroShaper shaper;       // shaper: the new settings
    MacroFormula formula;     // formula: the new expression
};

// How many macros have their envelope follower on, in every rack.
inline int followersOn(const ProjectDocument& d) {
    int count = 0;
    const auto add = [&](RackStage stage, int index) {
        if (const auto* rack = sidechain_edit::macroRackOf(d, stage, index))
            for (const auto& m : rack->macros.view()) count += m.follower.on;
    };
    for (int t = 0; t < d.trackCount(); ++t) add(RackStage::track, t);
    for (int r = 0; r < maxReturns; ++r) add(RackStage::returnTrack, r);
    for (int b = 0; b < maxBuses; ++b) add(RackStage::bus, b);
    for (int c = 0; c < d.channelRack.channelCount; ++c) add(RackStage::channel, c);
    add(RackStage::master, 0);
    return count;
}

// The same for note envelopes.
inline int envelopesOn(const ProjectDocument& d) {
    int count = 0;
    const auto add = [&](RackStage stage, int index) {
        if (const auto* rack = sidechain_edit::macroRackOf(d, stage, index))
            for (const auto& m : rack->macros.view()) count += m.envelope.on;
    };
    for (int t = 0; t < d.trackCount(); ++t) add(RackStage::track, t);
    for (int r = 0; r < maxReturns; ++r) add(RackStage::returnTrack, r);
    for (int b = 0; b < maxBuses; ++b) add(RackStage::bus, b);
    for (int c = 0; c < d.channelRack.channelCount; ++c) add(RackStage::channel, c);
    add(RackStage::master, 0);
    return count;
}

inline juce::String refusal(const ProjectDocument& d, const Edit& e) {
    const auto* rack = sidechain_edit::macroRackOf(d, e.stage, e.rack);
    if (rack == nullptr) return "There is no plugin rack " + juce::String(e.rack) + " of that kind.";
    if (e.stage == RackStage::track && d.tracks[static_cast<std::size_t>(e.rack)].settings.frozen()) return "Unfreeze the track before changing its macros.";
    if ((e.kind == Kind::storeVariation && e.variation == -1) || e.kind == Kind::renameVariation) {
        const auto name = e.name.trim();
        if (name.isEmpty() || name.length() > maxMacroNameChars) return "A variation needs a name of 1 to " + juce::String(maxMacroNameChars) + " characters.";
    }
    if (e.kind == Kind::storeVariation && e.variation == -1) {
        if (rack->macroVariations.size() >= static_cast<std::size_t>(maxMacroVariations))
            return "A rack keeps at most " + juce::String(maxMacroVariations) + " variations; remove one first.";
        return {};
    }
    if (e.kind == Kind::removeVariation || e.kind == Kind::storeVariation || e.kind == Kind::renameVariation) {
        if (e.variation < 0 || e.variation >= static_cast<int>(rack->macroVariations.size())) return "That rack has no variation " + juce::String(e.variation + 1) + ".";
        return {};
    }
    if (e.macro < 0 || e.macro >= rackMacroCount) return "Macros are numbered 0 to " + juce::String(rackMacroCount - 1) + ".";
    const auto& macro = rack->macros[static_cast<std::size_t>(e.macro)];
    switch (e.kind) {
    case Kind::value:
        if (!std::isfinite(e.value) || e.value < 0 || e.value > 1) return "A macro's value must be a finite number from 0 to 1.";
        break;
    case Kind::rename:
        if (e.name.trim().length() > maxMacroNameChars) return "A macro name holds at most " + juce::String(maxMacroNameChars) + " characters.";
        break;
    case Kind::map: {
        if (!rack->hasDevice(e.target.instance)) return "That device is not in this rack.";
        if (!e.target.valid()) return "A macro target needs a parameter ID and a range from 0 to 1.";
        const auto same = [&](const MacroTarget& t) { return t.instance == e.target.instance && t.parameterId == e.target.parameterId; };
        for (int m = 0; m < rackMacroCount; ++m)
            if (m != e.macro && std::any_of(rack->macros[static_cast<std::size_t>(m)].targets.begin(), rack->macros[static_cast<std::size_t>(m)].targets.end(), same))
                return "That parameter already follows " + macroDisplayName(rack->macros[static_cast<std::size_t>(m)], m) + ".";
        if (std::none_of(macro.targets.begin(), macro.targets.end(), same) && macro.targets.size() >= static_cast<std::size_t>(maxMacroTargets))
            return "A macro moves at most " + juce::String(maxMacroTargets) + " parameters.";
        break;
    }
    case Kind::lfo:
        if (!e.lfo.valid()) return "An LFO needs a shape 0 to " + juce::String(lfoShapeCount - 1) + ", a division 0 to " + juce::String(lfoDivisionCount - 1) + ", a rate of " + juce::String(minLfoRate) + " to " + juce::String(maxLfoRate) + " Hz (" + juce::String(maxFastLfoRate) + " Hz at audio rate, free-running), and a depth and phase from 0 to 1.";
        break;
    case Kind::follower: {
        auto f = e.follower;
        const bool followsReturn = e.followerTrack >= returnFollowBase && e.followerTrack < returnFollowBase + maxReturns;
        const bool hasTrack = (e.followerTrack >= 0 && e.followerTrack < d.trackCount()) || followsReturn || e.followerTrack == masterFollow;
        if (!hasTrack && e.followerTrack != -1) return "There is no track " + juce::String(e.followerTrack) + " to follow.";
        f.source = hasTrack || macro.follower.source != 0 ? 1 : 0;
        if (!f.valid())
            return f.on && f.source == 0 ? juce::String("An envelope follower needs a track to follow.")
                : "An envelope follower needs an attack of " + juce::String(MacroFollower::minAttackMs) + " to " + juce::String(MacroFollower::maxAttackMs) + " ms, a release of "
                    + juce::String(MacroFollower::minReleaseMs) + " to " + juce::String(MacroFollower::maxReleaseMs) + " ms, a depth from -1 to 1 and a gain of "
                    + juce::String(MacroFollower::minGain) + " to " + juce::String(MacroFollower::maxGain) + ", a curve from -1 to 1 and a threshold from 0 to " + juce::String(MacroFollower::maxThreshold) + ".";
        if (f.on && !macro.follower.on && followersOn(d) >= maxMacroFollowers)
            return "A project runs at most " + juce::String(maxMacroFollowers) + " envelope followers; turn one off first.";
        break;
    }
    case Kind::envelope: {
        auto v = e.envelope;
        const bool hasTrack = e.followerTrack >= 0 && e.followerTrack < d.trackCount();
        if (!hasTrack && e.followerTrack != -1) return "There is no track " + juce::String(e.followerTrack) + " to take notes from.";
        v.source = hasTrack || macro.envelope.source != 0 ? 1 : 0;
        if (!v.valid())
            return v.on && v.source == 0 ? juce::String("A note envelope needs a track to take notes from.")
                : "A note envelope needs an attack and decay of 1 to 5000 ms, a sustain from 0 to 1, a release of 1 to 10000 ms and a depth from -1 to 1.";
        if (v.on && !macro.envelope.on && envelopesOn(d) >= maxMacroEnvelopes)
            return "A project runs at most " + juce::String(maxMacroEnvelopes) + " note envelopes; turn one off first.";
        break;
    }
    case Kind::shaper:
        if (!e.shaper.valid())
            return "A Shaper needs 2 to 16 steps, each from -1 to 1, a division, and a depth, smoothing and phase from 0 to 1.";
        break;
    case Kind::formula: {
        std::string why;
        if (e.formula.text.empty() || static_cast<int>(e.formula.text.size()) > maxFormulaChars) return "A formula is 1 to " + juce::String(maxFormulaChars) + " characters.";
        if (!MacroFormula::compile(e.formula.text, &why).ok) return juce::String(why);
        break;
    }
    case Kind::unmap:
        if (std::none_of(macro.targets.begin(), macro.targets.end(), [&](const MacroTarget& t) { return t.instance == e.target.instance && t.parameterId == e.target.parameterId; }))
            return macroDisplayName(macro, e.macro) + " does not move that parameter.";
        break;
    }
    return {};
}

// Changes `d` (an edit that changes nothing is accepted), or says why it cannot.
inline juce::String apply(ProjectDocument& d, const Edit& e) {
    if (const auto why = refusal(d, e); why.isNotEmpty()) return why;
    auto& rack = *sidechain_edit::macroRackOf(d, e.stage, e.rack);
    if (e.kind == Kind::storeVariation) {
        MacroVariation v;
        v.name = e.variation == -1 ? e.name.trim() : rack.macroVariations[static_cast<std::size_t>(e.variation)].name;
        for (int m = 0; m < rackMacroCount; ++m) v.values[static_cast<std::size_t>(m)] = std::as_const(rack.macros)[static_cast<std::size_t>(m)].value;
        if (e.variation == -1) rack.macroVariations.push_back(std::move(v));
        else rack.macroVariations[static_cast<std::size_t>(e.variation)] = std::move(v);
        return {};
    }
    if (e.kind == Kind::removeVariation) { rack.macroVariations.erase(rack.macroVariations.begin() + e.variation); return {}; }
    if (e.kind == Kind::renameVariation) { rack.macroVariations[static_cast<std::size_t>(e.variation)].name = e.name.trim(); return {}; }
    auto& macro = rack.macros[static_cast<std::size_t>(e.macro)];
    const auto same = [&](const MacroTarget& t) { return t.instance == e.target.instance && t.parameterId == e.target.parameterId; };
    switch (e.kind) {
    case Kind::value: macro.value = static_cast<float>(e.value); break;
    case Kind::rename: macro.name = e.name.trim(); break;
    case Kind::map:
        if (const auto found = std::find_if(macro.targets.begin(), macro.targets.end(), same); found != macro.targets.end()) *found = e.target;
        else macro.targets.push_back(e.target);
        break;
    case Kind::unmap: std::erase_if(macro.targets, same); break;
    case Kind::lfo: macro.lfo = e.lfo; break;
    case Kind::follower: {
        auto f = e.follower;
        if (e.followerTrack >= 0 && e.followerTrack < d.trackCount()) f.source = d.trackId(TrackRole::session, e.followerTrack).value;
        else if (e.followerTrack >= returnFollowBase && e.followerTrack < returnFollowBase + maxReturns) f.source = d.trackId(TrackRole::returnTrack, e.followerTrack - returnFollowBase).value;
        else if (e.followerTrack == masterFollow) f.source = d.trackId(TrackRole::master, 0).value;
        else f.source = macro.follower.source;
        macro.follower = f;
        break;
    }
    case Kind::envelope: {
        auto v = e.envelope;
        v.source = e.followerTrack >= 0 ? d.trackId(TrackRole::session, e.followerTrack).value : macro.envelope.source;
        macro.envelope = v;
        break;
    }
    case Kind::shaper: macro.shaper = e.shaper; break;
    case Kind::formula: macro.formula = e.formula; break;
    case Kind::storeVariation: case Kind::removeVariation: case Kind::renameVariation: break;   // handled above
    }
    return {};
}
// The values recalling variation `index` gives the eight macros (as SetRackMacro commands make them), or nothing.
inline std::optional<std::array<float, rackMacroCount>> variationValues(const PluginRackState& rack, int index) {
    if (index < 0 || index >= static_cast<int>(rack.macroVariations.size())) return std::nullopt;
    return rack.macroVariations[static_cast<std::size_t>(index)].values;
}
// New values for the macros that move something, at random from `seed` (the same seed gives the same values, so the
// result can be previewed and repeated); macros that move nothing keep theirs.
inline std::array<float, rackMacroCount> randomValues(const PluginRackState& rack, std::uint32_t seed) {
    std::array<float, rackMacroCount> values{};
    std::uint32_t state = seed != 0 ? seed : 0x9E3779B9u;
    for (int m = 0; m < rackMacroCount; ++m) {
        state ^= state << 13; state ^= state >> 17; state ^= state << 5;
        const auto& macro = std::as_const(rack.macros)[static_cast<std::size_t>(m)];
        values[static_cast<std::size_t>(m)] = macro.targets.empty() ? macro.value
            : std::round(static_cast<float>(state % 1001u) / 10.0f) / 100.0f;   // whole percent steps, like the knobs
    }
    return values;
}
} // namespace alien::macro_edit
