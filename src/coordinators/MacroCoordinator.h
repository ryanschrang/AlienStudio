#pragma once
#include <juce_gui_basics/juce_gui_basics.h>
#include "../ChannelMacroPanel.h"
#include "../CommandEngine.h"
#include "../MacroCommands.h"
#include "../MacroModulate.h"
#include "../PluginHost.h"
#include "../PluginPanel.h"
#include "../ProjectController.h"
#include "../SidechainCommands.h"
#include "../StudioTheme.h"
#include "../UiDialogs.h"
#include "../WindowChrome.h"
#include <array>
#include <cstdint>
#include <functional>
#include <optional>
#include <utility>
#include <vector>

namespace alien {

// UISCALE-08: the rack macros' actions, moved out of MainComponent.h: turning a macro knob, the menu of one macro (the
// parameters it moves, its LFO, envelope follower, note envelope, Shaper and formula), the macro variations menu, and
// the window with a Channel Rack channel's eight knobs (REQ-29). Every edit is a command, so each is one Undo step.
// It owns only that window; the racks are the project's and the running values the plug-in host's.
class MacroCoordinator final {
public:
    struct Host {
        std::function<bool()> projectBusy;                             // a save, import or export is running
        std::function<int()> pluginTarget;                             // the rack the Plugins page shows, as the plug-in host numbers it
        std::function<std::pair<RackStage, int>()> pluginRackAddress;  // the same rack, as commands name it
        std::function<void(bool all)> applyMacros;                     // send the project's macro values to the running plug-ins
        std::function<void()> refreshPlugins;                          // the Plugins page and the FX dock rebuild
        std::function<void(const juce::String&)> status;               // one line on the status bar
        juce::Component* dialogParent{};                               // text prompts are centred on it
    };

    MacroCoordinator(ProjectController& projectController, PluginHost& host_, PluginPanel& panel)
        : controller(projectController), pluginHost(host_), pluginPanel(panel) {}
    ~MacroCoordinator() { closeWindows(); masterReference.clear(); }

    Host host;

    // Closes the channel macro window, whose timer reads the project.
    void closeWindows() { if (channelMacroWindow != nullptr) delete channelMacroWindow.getComponent(); }
    bool channelMacrosOpen() const noexcept { return channelMacroWindow != nullptr; }

    void setMacro(int macro, double value, const juce::String& gesture) {
        if (projectBusy() || controller.isBusy()) return;
        const auto [stage, rack] = host.pluginRackAddress();
        const auto result = alien::command::CommandEngine(controller).execute(alien::command::SetRackMacro{stage, rack, macro, value}, gesture, gesture.isNotEmpty());
        if (!result.ok) pluginPanel.setStatus(result.error);
        host.applyMacros(false);
        if (!result.ok) host.refreshPlugins();
    }
    void runMacroCommands(const std::vector<alien::command::Command>& commands, const juce::String& label) {
        if (projectBusy() || controller.isBusy()) return;
        const auto result = alien::command::CommandEngine(controller).batch(commands, label);
        if (!result.ok) pluginPanel.setStatus(result.error);
        host.applyMacros(false);
        host.refreshPlugins();
    }
    // T2-02: macro variations. Store the macros' values under a name, recall one (a batch of SetRackMacro, one Undo
    // step), forget one, or randomize the macros that move something.
    void showMacroVariationsMenu() {
        if (projectBusy() || controller.isBusy()) return;
        const auto [stage, rack] = host.pluginRackAddress();
        const auto* state = alien::sidechain_edit::rackOf(controller.document(), stage, rack);
        if (state == nullptr) return;
        const auto variations = state->macroVariations;
        const bool anyMapped = std::any_of(state->macros.begin(), state->macros.end(), [](const alien::RackMacro& m) { return !m.targets.empty(); });
        juce::PopupMenu menu, remove, update, rename;
        menu.addItem(1, "Keep the macros as a variation...", variations.size() < static_cast<std::size_t>(alien::maxMacroVariations));
        if (!variations.empty()) {
            menu.addSeparator();
            for (std::size_t i = 0; i < variations.size(); ++i) {
                const bool current = std::equal(variations[i].values.begin(), variations[i].values.end(), state->macros.begin(),
                                                [](float v, const alien::RackMacro& m) { return v == m.value; });
                menu.addItem(100 + static_cast<int>(i), "Recall \"" + variations[i].name + "\"", true, current);
                remove.addItem(200 + static_cast<int>(i), variations[i].name);
                update.addItem(300 + static_cast<int>(i), variations[i].name, !current);
                rename.addItem(400 + static_cast<int>(i), variations[i].name);
            }
            menu.addSubMenu("Update variation with current values", update);
            menu.addSubMenu("Rename variation...", rename);
            menu.addSubMenu("Forget a variation", remove);
        }
        menu.addSeparator();
        menu.addItem(2, "Randomize the macros that move something", anyMapped);
        const int where = host.pluginTarget();
        // REQ-29: modulate the parameter last moved in a plug-in's window, on a macro picked for it.
        auto touched = pluginHost.lastTouchedParameter();
        if (touched) {
            const auto choices = pluginHost.parameterChoices(where, touched->first.instance);
            if (std::none_of(choices.begin(), choices.end(), [&](const auto& c) { return c.target.parameterId == touched->first.parameterId; })) touched.reset();
        }
        if (touched) {
            juce::PopupMenu modulate, follow;
            modulate.addItem(600, "With an LFO");
            const auto& document = controller.document();
            for (int t = 0; t < document.trackCount(); ++t) follow.addItem(700 + t, document.tracks[static_cast<std::size_t>(t)].name);
            for (int r = 0; r < alien::maxReturns; ++r) follow.addItem(700 + alien::maxSessionTracks + r, "Return " + juce::String(r + 1));
            follow.addItem(700 + alien::maxSessionTracks + alien::maxReturns, "Master");
            modulate.addSubMenu("With a follower of", follow);
            juce::PopupMenu envelope;
            for (int t = 0; t < document.trackCount(); ++t) envelope.addItem(9200 + t, document.tracks[static_cast<std::size_t>(t)].name);
            modulate.addSubMenu("With a note envelope from", envelope);
            menu.addSubMenu("Modulate " + touched->second + " (last touched)", modulate);
        } else
            menu.addItem(3, "Modulate a parameter (move one in a plug-in window first)", false);
        const auto role = stage == alien::RackStage::track ? alien::TrackRole::session
            : stage == alien::RackStage::bus ? alien::TrackRole::bus
            : stage == alien::RackStage::returnTrack ? alien::TrackRole::returnTrack : alien::TrackRole::master;
        const auto owner = controller.document().trackId(role, rack);
        juce::WeakReference<MacroCoordinator> safe(this);
        menu.showMenuAsync(juce::PopupMenu::Options().withTargetComponent(&pluginPanel.macroVariationsButton()),
            [safe, stage, rack, where, role, owner, scope = controller.document().identityScope, variations, touched](int id) {
            if (safe == nullptr || id == 0 || safe->host.pluginTarget() != where) return;
            namespace cmd = alien::command;
            if (id >= 600 && touched) {
                const auto* macros = alien::sidechain_edit::rackOf(safe->controller.document(), stage, rack);
                if (macros == nullptr) return;
                const auto instance = touched->first.instance;
                const auto parameter = juce::String(touched->first.parameterId);
                auto picked = alien::macro_modulate::macroFor(stage, rack, macros->macros.view(), instance, parameter);
                if (picked.macro < 0) {
                    juce::NativeMessageBox::showMessageBoxAsync(juce::MessageBoxIconType::InfoIcon, "No free macro",
                        "All eight macros of this rack already move something. Stop one from moving first.");
                    return;
                }
                const auto& macro = macros->macros.view()[static_cast<std::size_t>(picked.macro)];
                const float now = safe->pluginHost.parameterValue(where, instance, parameter);
                const int slot = id - 700;
                const auto rest = id >= 9200
                    ? alien::macro_modulate::envelopeOnParameter(stage, rack, picked.macro, macro.targets, macro.envelope, id - 9200, instance, parameter, now)
                    : id == 600
                    ? alien::macro_modulate::lfoOnParameter(stage, rack, picked.macro, macro.targets, macro.lfo, instance, parameter, now)
                    : alien::macro_modulate::followerOnParameter(stage, rack, picked.macro, macro.targets, macro.follower,
                          slot < alien::maxSessionTracks ? slot
                              : slot < alien::maxSessionTracks + alien::maxReturns ? alien::returnFollowBase + slot - alien::maxSessionTracks : alien::masterFollow,
                          instance, parameter, now);
                picked.release.insert(picked.release.end(), rest.begin(), rest.end());
                safe->runMacroCommands(picked.release, "Modulate a parameter");
                return;
            }
            if (id == 1) {
                alien::ui::promptText("Keep macro variation", "", "Variation " + juce::String(static_cast<int>(variations.size()) + 1), safe->host.dialogParent,
                    [safe, stage, rack](const juce::String& name) {
                        if (safe != nullptr) safe->runMacroCommands({cmd::StoreMacroVariation{stage, rack, name}}, "Store macro variation");
                    });
                return;
            }
            const auto* state = alien::sidechain_edit::rackOf(safe->controller.document(), stage, rack);
            if (state == nullptr) return;
            const auto setAll = [&](const std::array<float, alien::rackMacroCount>& values, const juce::String& label) {
                std::vector<cmd::Command> edits;
                for (int m = 0; m < alien::rackMacroCount; ++m) edits.push_back(cmd::SetRackMacro{stage, rack, m, values[static_cast<std::size_t>(m)]});
                safe->runMacroCommands(edits, label);
            };
            if (id >= 400) {
                const int slot = id - 400;
                if (safe->controller.document().identityScope != scope || safe->controller.document().trackId(role, rack) != owner
                    || static_cast<std::size_t>(slot) >= variations.size() || state->macroVariations != variations) return;
                alien::ui::promptText("Rename macro variation", "", variations[static_cast<std::size_t>(slot)].name, safe->host.dialogParent,
                    [safe, stage, rack, where, role, owner, scope, variations, slot](const juce::String& name) {
                    if (safe == nullptr || safe->host.pluginTarget() != where) return;
                    const auto& doc = safe->controller.document();
                    const auto* current = alien::sidechain_edit::rackOf(doc, stage, rack);
                    if (doc.identityScope != scope || doc.trackId(role, rack) != owner || current == nullptr
                        || current->macroVariations != variations) return;
                    safe->runMacroCommands({cmd::RenameMacroVariation{stage, rack, slot, name}}, "Rename macro variation");
                });
            }
            else if (id >= 300) {
                const auto slot = static_cast<std::size_t>(id - 300);
                if (safe->controller.document().identityScope != scope || slot >= variations.size()
                    || state->macroVariations != variations) return;
                safe->runMacroCommands({cmd::StoreMacroVariation{stage, rack, {}, id - 300}}, "Update macro variation");
            }
            else if (id >= 200) safe->runMacroCommands({cmd::RemoveMacroVariation{stage, rack, id - 200}}, "Remove macro variation");
            else if (id >= 100) { if (const auto values = alien::macro_edit::variationValues(*state, id - 100)) setAll(*values, "Recall macro variation"); }
            else if (id == 2) setAll(alien::macro_edit::randomValues(*state, static_cast<std::uint32_t>(juce::Random::getSystemRandom().nextInt())), "Randomize macros");
        });
    }
    // A macro's menu: rename it, and choose the rack's parameters it moves (each over its whole range, or reversed).
    // The first parameter a macro takes keeps its sound: the macro starts at that parameter's current value.
    static constexpr int followerIdBase = 100000;   // REQ-29: menu ids from here name a follower source and a parameter
    // A macro of the Plugins panel's rack, or of a Channel Rack plugin channel (REQ-29).
    struct MacroPlace {
        alien::RackStage stage{};
        int rack{};
        int where{};               // the plugin host's rack number
        std::uint64_t owner{};     // a channel: its identity, so a menu answered late cannot hit another one
        juce::Component* anchor{};
    };
    bool macroPlaceStands(const MacroPlace& place) {
        if (place.stage != alien::RackStage::channel) return host.pluginTarget() == place.where;
        return controller.document().trackId(alien::TrackRole::rack, place.rack).value == place.owner;
    }
    void showMacroMenu(int macro) {
        const auto [stage, rack] = host.pluginRackAddress();
        showMacroMenu(macro, {stage, rack, host.pluginTarget(), 0, &pluginPanel.macroName(macro)});
    }
    void showMacroMenu(int macro, const MacroPlace& place) {
        const auto stage = place.stage;
        const int rack = place.rack, where = place.where;
        const auto* state = alien::sidechain_edit::macroRackOf(controller.document(), stage, rack);
        if (state == nullptr || macro < 0 || macro >= alien::rackMacroCount) return;
        const auto current = state->macros[static_cast<std::size_t>(macro)];
        const auto choices = stage == alien::RackStage::channel
            ? pluginHost.parameterChoices(alien::PluginRuntime::channelBase + alien::PluginRuntime::maxRackChannels, state->instrument.instanceId)
            : pluginHost.parameterChoices(where);
        const auto mappedHere = [&](const alien::automation::ParameterTarget& t) {
            return std::find_if(current.targets.begin(), current.targets.end(), [&](const alien::MacroTarget& m) {
                return m.instance == t.instance && m.parameterId.toStdString() == t.parameterId; });
        };
        juce::PopupMenu menu, map, plugin;
        menu.addItem(1, "Rename...");
        juce::String pluginName;
        for (std::size_t i = 0; i < choices.size(); ++i) {
            if (choices[i].plugin != pluginName) {
                if (pluginName.isNotEmpty()) map.addSubMenu(pluginName, plugin);
                plugin = {}; pluginName = choices[i].plugin;
            }
            plugin.addItem(1000 + static_cast<int>(i), choices[i].parameter, true, mappedHere(choices[i].target) != current.targets.end());
        }
        if (pluginName.isNotEmpty()) map.addSubMenu(pluginName, plugin);
        if (choices.empty()) map.addItem(-1, "No loaded plugin in this rack has automatable parameters", false);
        menu.addSubMenu("Move a parameter", map);
        {   // PARITY-34 part 6 and REQ-29: the macro's LFO or envelope follower retargeted to one parameter in a single step
            const auto parameterMenu = [&](int baseId) {
                juce::PopupMenu all, one;
                juce::String name;
                for (std::size_t i = 0; i < choices.size(); ++i) {
                    if (choices[i].plugin != name) {
                        if (name.isNotEmpty()) all.addSubMenu(name, one);
                        one = {}; name = choices[i].plugin;
                    }
                    one.addItem(baseId + static_cast<int>(i), choices[i].parameter);
                }
                if (name.isNotEmpty()) all.addSubMenu(name, one);
                return all;
            };
            if (!choices.empty()) {
                menu.addSubMenu("Move one parameter with the LFO", parameterMenu(6000));
                juce::PopupMenu sources;
                const auto& document = controller.document();
                for (int t = 0; t < document.trackCount(); ++t)
                    sources.addSubMenu("Following " + document.tracks[static_cast<std::size_t>(t)].name, parameterMenu(followerIdBase * (1 + t)));
                for (int r = 0; r < alien::maxReturns; ++r)
                    sources.addSubMenu("Following Return " + juce::String(r + 1), parameterMenu(followerIdBase * (1 + alien::maxSessionTracks + r)));
                sources.addSubMenu("Following Master", parameterMenu(followerIdBase * (1 + alien::maxSessionTracks + alien::maxReturns)));
                menu.addSubMenu("Move one parameter with a follower", sources);
            }
        }
        if (!current.targets.empty()) {
            juce::PopupMenu reverse, stop;
            for (std::size_t i = 0; i < current.targets.size(); ++i) {
                const auto& t = current.targets[i];
                juce::String label = t.parameterId;
                for (const auto& c : choices) if (c.target.instance == t.instance && c.target.parameterId == t.parameterId.toStdString()) label = c.plugin + ": " + c.parameter;
                reverse.addItem(3000 + static_cast<int>(i), label, true, t.from > t.to);
                stop.addItem(4000 + static_cast<int>(i), label);
            }
            menu.addSubMenu("Reverse a parameter's range", reverse);
            menu.addSubMenu("Stop moving", stop);
        }
        {   // PARITY-34 part 1: an LFO that moves the macro around the knob while the audio runs
            static constexpr const char* shapeNames[alien::lfoShapeCount] = {"Sine", "Triangle", "Saw", "Square", "Random"};
            static constexpr const char* divisionNames[alien::lfoDivisionCount] = {"1/16 note", "1/8 note", "1/4 note", "1/2 note", "1 bar", "2 bars", "4 bars", "8 bars"};
            static constexpr float rates[] = {0.1f, 0.25f, 0.5f, 1.0f, 2.0f, 4.0f, 8.0f, 50.0f, 100.0f, 200.0f, 500.0f, 1000.0f};
            static constexpr float depths[] = {0.1f, 0.25f, 0.5f, 0.75f, 1.0f};
            const auto& lfo = current.lfo;
            juce::PopupMenu lfoMenu, shape, rate, depth;
            lfoMenu.addItem(10, "On", true, lfo.on);
            for (int s = 0; s < alien::lfoShapeCount; ++s) shape.addItem(20 + s, shapeNames[s], true, lfo.shape == s);
            lfoMenu.addSubMenu("Shape", shape);
            lfoMenu.addItem(30, "Synced to the tempo", true, lfo.sync);
            lfoMenu.addItem(31, "Audio rate", true, lfo.fast && !lfo.sync);
            if (lfo.sync) for (int d = 0; d < alien::lfoDivisionCount; ++d) rate.addItem(40 + d, divisionNames[d], true, lfo.division == d);
            else for (int r = 0; r < (lfo.fast ? 12 : 7); ++r) rate.addItem(60 + r, juce::String(rates[r]) + " Hz", true, std::abs(lfo.rate - rates[r]) < 0.001f);
            lfoMenu.addSubMenu(lfo.sync ? "Cycle length" : "Rate", rate);
            for (int d = 0; d < 5; ++d) depth.addItem(80 + d, juce::String(juce::roundToInt(depths[d] * 100.0f)) + "%", true, std::abs(lfo.depth - depths[d]) < 0.001f);
            lfoMenu.addSubMenu("Depth", depth);
            menu.addSubMenu(lfo.on ? "LFO (on)" : "LFO", lfoMenu);
        }
        {   // PARITY-34 part 2: an envelope follower that moves the macro with a track's level
            static constexpr float attacks[] = {1.0f, 5.0f, 20.0f, 100.0f}, releases[] = {50.0f, 150.0f, 500.0f, 2000.0f};
            static constexpr float depths[] = {-1.0f, -0.5f, 0.25f, 0.5f, 1.0f}, gains[] = {0.5f, 1.0f, 2.0f, 4.0f};
            const auto& f = current.follower;
            const auto& document = controller.document();
            const auto sourceSlot = document.trackSlot(alien::TrackId{f.source}, alien::TrackRole::session);
            juce::PopupMenu follow, source, attack, release, depth, gain;
            follow.addItem(100, "On", f.source != 0 || document.trackCount() > 0, f.on);
            for (int t = 0; t < document.trackCount(); ++t) source.addItem(110 + t, document.tracks[static_cast<std::size_t>(t)].name, true, t == sourceSlot);
            follow.addSubMenu("Follow track", source);
            {   // PARITY-34 part 5: a return track or the master can be followed too.
                juce::PopupMenu busSource;
                for (int r = 0; r < alien::maxReturns; ++r)
                    busSource.addItem(5000 + r, "Return " + juce::String(r + 1), true, document.trackSlot(alien::TrackId{f.source}, alien::TrackRole::returnTrack) == r);
                busSource.addItem(5100, "Master", true, document.trackSlot(alien::TrackId{f.source}, alien::TrackRole::master) == 0);
                follow.addSubMenu("Follow return or master", busSource);
            }
            for (int i = 0; i < 4; ++i) attack.addItem(150 + i, juce::String(attacks[i]) + " ms", true, std::abs(f.attackMs - attacks[i]) < 0.01f);
            follow.addSubMenu("Attack", attack);
            for (int i = 0; i < 4; ++i) release.addItem(160 + i, juce::String(releases[i]) + " ms", true, std::abs(f.releaseMs - releases[i]) < 0.01f);
            follow.addSubMenu("Release", release);
            for (int i = 0; i < 5; ++i) depth.addItem(170 + i, juce::String(juce::roundToInt(depths[i] * 100.0f)) + "%", true, std::abs(f.depth - depths[i]) < 0.001f);
            follow.addSubMenu("Depth (negative moves it down)", depth);
            for (int i = 0; i < 4; ++i) gain.addItem(180 + i, "x" + juce::String(gains[i]), true, std::abs(f.gain - gains[i]) < 0.001f);
            follow.addSubMenu("Sensitivity", gain);
            // PARITY-34 part 4: the response curve and threshold (format 107) get an on-screen control.
            juce::PopupMenu curve, threshold;
            for (int i = 0; i < 5; ++i) curve.addItem(190 + i, alien::followerCurveNames[i], true, std::abs(f.curve - alien::followerCurves[i]) < 0.001f);
            follow.addSubMenu("Response curve", curve);
            for (int i = 0; i < 5; ++i) threshold.addItem(195 + i, alien::followerThresholdNames[i], true, std::abs(f.threshold - alien::followerThresholds[i]) < 0.001f);
            follow.addSubMenu("Threshold (ignore quiet levels)", threshold);
            menu.addSubMenu(f.on ? "Envelope follower (on)" : "Envelope follower", follow);
        }
        {   // REQ-29: a note envelope, started by the notes of a track (ids 9000 to 9199)
            static constexpr float attacks[] = {1.0f, 10.0f, 100.0f, 500.0f}, decays[] = {50.0f, 200.0f, 500.0f, 2000.0f}, releases[] = {50.0f, 300.0f, 1000.0f, 3000.0f};
            static constexpr float sustains[] = {0.0f, 0.25f, 0.5f, 0.75f, 1.0f}, depths[] = {-1.0f, -0.5f, 0.25f, 0.5f, 1.0f};
            const auto& v = current.envelope;
            const auto& document = controller.document();
            const auto sourceSlot = document.trackSlot(alien::TrackId{v.source}, alien::TrackRole::session);
            juce::PopupMenu envelope, source, attack, decay, sustain, release, depth;
            envelope.addItem(9000, "On", v.source != 0 || document.trackCount() > 0, v.on);
            for (int t = 0; t < document.trackCount(); ++t) source.addItem(9100 + t, document.tracks[static_cast<std::size_t>(t)].name, true, t == sourceSlot);
            envelope.addSubMenu("Notes from track", source);
            for (int i = 0; i < 4; ++i) attack.addItem(9010 + i, juce::String(attacks[i]) + " ms", true, std::abs(v.attackMs - attacks[i]) < 0.01f);
            envelope.addSubMenu("Attack", attack);
            for (int i = 0; i < 4; ++i) decay.addItem(9020 + i, juce::String(decays[i]) + " ms", true, std::abs(v.decayMs - decays[i]) < 0.01f);
            envelope.addSubMenu("Decay", decay);
            for (int i = 0; i < 5; ++i) sustain.addItem(9030 + i, juce::String(juce::roundToInt(sustains[i] * 100.0f)) + "%", true, std::abs(v.sustain - sustains[i]) < 0.001f);
            envelope.addSubMenu("Sustain", sustain);
            for (int i = 0; i < 4; ++i) release.addItem(9040 + i, juce::String(releases[i]) + " ms", true, std::abs(v.releaseMs - releases[i]) < 0.01f);
            envelope.addSubMenu("Release", release);
            for (int i = 0; i < 5; ++i) depth.addItem(9050 + i, juce::String(juce::roundToInt(depths[i] * 100.0f)) + "%", true, std::abs(v.depth - depths[i]) < 0.001f);
            envelope.addSubMenu("Depth (negative moves it down)", depth);
            menu.addSubMenu(v.on ? "Note envelope (on)" : "Note envelope", envelope);
        }
        {   // PARITY-34 (format 155): the Shaper, a drawn row of steps that repeats with the tempo (ids 9300 to 9399)
            const auto& sh = current.shaper;
            juce::PopupMenu shaper, pattern, division, depth, smooth;
            shaper.addItem(9300, "On", true, sh.on);
            for (int i = 0; i < alien::shaperPatternCount; ++i) pattern.addItem(9310 + i, alien::shaperPatterns[i].name);
            shaper.addSubMenu("Pattern", pattern);
            for (int i = 0; i < alien::lfoDivisionCount; ++i) division.addItem(9330 + i, alien::shaperDivisionNames[i], true, sh.division == i);
            shaper.addSubMenu("One pass lasts", division);
            for (int i = 0; i < 5; ++i) depth.addItem(9340 + i, juce::String(juce::roundToInt(alien::shaperDepths[i] * 100.0f)) + "%", true, std::abs(sh.depth - alien::shaperDepths[i]) < 0.001f);
            shaper.addSubMenu("Depth", depth);
            for (int i = 0; i < 3; ++i) smooth.addItem(9350 + i, juce::String(juce::roundToInt(alien::shaperSmooths[i] * 100.0f)) + "%", true, std::abs(sh.smooth - alien::shaperSmooths[i]) < 0.001f);
            shaper.addSubMenu("Smoothing", smooth);
            menu.addSubMenu(sh.on ? "Shaper (on)" : "Shaper", shaper);
        }
        {   // PARITY-34 (format 155): the formula remapper (ids 9400 to 9499)
            const auto& fm = current.formula;
            juce::PopupMenu formula;
            formula.addItem(9400, "On", true, fm.on);
            for (int i = 0; i < alien::formulaPresetCount; ++i) formula.addItem(9410 + i, juce::String(alien::formulaPresets[i].name) + "   " + alien::formulaPresets[i].text, true, fm.text == alien::formulaPresets[i].text);
            formula.addItem(9490, "Write a formula...");
            menu.addSubMenu(fm.on ? "Formula (on)" : "Formula", formula);
        }
        juce::WeakReference<MacroCoordinator> safe(this);
        menu.showMenuAsync(juce::PopupMenu::Options().withTargetComponent(place.anchor),
            [safe, macro, stage, rack, where, choices, current, place](int id) {
            if (safe == nullptr || id == 0 || !safe->macroPlaceStands(place)) return;
            namespace cmd = alien::command;
            if (id >= followerIdBase) {   // REQ-29: id = followerIdBase * (1 + source) + parameter
                const int slot = id / followerIdBase - 1;
                const auto& choice = choices[static_cast<std::size_t>(id % followerIdBase)];
                const int source = slot < alien::maxSessionTracks ? slot
                    : slot < alien::maxSessionTracks + alien::maxReturns ? alien::returnFollowBase + slot - alien::maxSessionTracks : alien::masterFollow;
                const auto parameter = juce::String(choice.target.parameterId);
                const float now = safe->pluginHost.parameterValue(where, choice.target.instance, parameter);
                safe->runMacroCommands(alien::macro_modulate::followerOnParameter(stage, rack, macro, current.targets, current.follower, source,
                                                                                  choice.target.instance, parameter, now), "Move a parameter with a follower");
                return;
            }
            if (id >= 5000 && id <= 5100) {
                auto f = current.follower;
                const int track = id == 5100 ? alien::masterFollow : alien::returnFollowBase + (id - 5000);
                safe->runMacroCommands({cmd::SetMacroFollower{stage, rack, macro, true, track, f.attackMs, f.releaseMs, f.depth, f.gain, f.curve, f.threshold}}, "Change macro follower");
                return;
            }
            if (id >= 100 && id < 200) {
                static constexpr float attacks[] = {1.0f, 5.0f, 20.0f, 100.0f}, releases[] = {50.0f, 150.0f, 500.0f, 2000.0f};
                static constexpr float depths[] = {-1.0f, -0.5f, 0.25f, 0.5f, 1.0f}, gains[] = {0.5f, 1.0f, 2.0f, 4.0f};
                auto f = current.follower;
                int track = -1;
                if (id == 100) f.on = !f.on;
                else if (id >= 110 && id < 150) { track = id - 110; f.on = true; }
                else if (id >= 150 && id < 160) f.attackMs = attacks[id - 150];
                else if (id >= 160 && id < 170) f.releaseMs = releases[id - 160];
                else if (id >= 170 && id < 180) { f.depth = depths[id - 170]; f.on = true; }
                else if (id >= 180 && id < 184) f.gain = gains[id - 180];
                else if (id >= 190 && id < 195) f.curve = alien::followerCurves[id - 190];
                else if (id >= 195 && id < 200) f.threshold = alien::followerThresholds[id - 195];
                safe->runMacroCommands({cmd::SetMacroFollower{stage, rack, macro, f.on, track, f.attackMs, f.releaseMs, f.depth, f.gain, f.curve, f.threshold}}, "Change macro follower");
                return;
            }
            if (id >= 10 && id < 100) {
                static constexpr float rates[] = {0.1f, 0.25f, 0.5f, 1.0f, 2.0f, 4.0f, 8.0f, 50.0f, 100.0f, 200.0f, 500.0f, 1000.0f};
                static constexpr float depths[] = {0.1f, 0.25f, 0.5f, 0.75f, 1.0f};
                auto lfo = current.lfo;
                if (id == 10) lfo.on = !lfo.on;
                else if (id >= 20 && id < 30) { lfo.shape = id - 20; lfo.on = true; }
                else if (id == 30) lfo.sync = !lfo.sync;
                else if (id == 31) { lfo.fast = lfo.sync || !lfo.fast; lfo.sync = false; lfo.on = lfo.on || lfo.fast; }
                else if (id >= 40 && id < 60) { lfo.division = id - 40; lfo.sync = true; }
                else if (id >= 60 && id < 80) { lfo.rate = rates[id - 60]; lfo.sync = false; }
                else if (id >= 80 && id < 90) { lfo.depth = depths[id - 80]; lfo.on = true; }
                lfo.rate = std::min(lfo.rate, lfo.highestRate());   // leaving audio rate brings a fast rate back in range
                safe->runMacroCommands({cmd::SetMacroLfo{stage, rack, macro, lfo.on, lfo.shape, lfo.sync, lfo.rate, lfo.division, lfo.depth, lfo.phase, lfo.fast}}, "Change macro LFO");
                return;
            }
            if (id == 1) {
                alien::ui::promptText("Rename macro", "", current.name, safe->host.dialogParent, [safe, macro, stage, rack](const juce::String& name) {
                    if (safe != nullptr) safe->runMacroCommands({cmd::RenameRackMacro{stage, rack, macro, name}}, "Rename macro");
                });
                return;
            }
            if (id >= 9300 && id < 9400) {   // PARITY-34 (format 155): the Shaper
                auto sh = current.shaper;
                if (id == 9300) sh.on = !sh.on;
                else if (id >= 9310 && id < 9330) { sh.steps = {}; sh.count = alien::shaperPatterns[id - 9310].count; for (int i = 0; i < sh.count; ++i) sh.steps[static_cast<std::size_t>(i)] = alien::shaperPatterns[id - 9310].steps[i]; sh.on = true; }
                else if (id >= 9330 && id < 9340) sh.division = id - 9330;
                else if (id >= 9340 && id < 9350) { sh.depth = alien::shaperDepths[id - 9340]; sh.on = true; }
                else if (id >= 9350 && id < 9360) sh.smooth = alien::shaperSmooths[id - 9350];
                juce::StringArray steps;
                for (int i = 0; i < sh.count; ++i) steps.add(juce::String(sh.steps[static_cast<std::size_t>(i)], 3));
                safe->runMacroCommands({cmd::SetMacroShaper{stage, rack, macro, sh.on, steps.joinIntoString(","), sh.division, sh.depth, sh.smooth, sh.phase}}, "Change macro Shaper");
                return;
            }
            if (id >= 9400 && id < 9500) {   // PARITY-34 (format 155): the formula remapper
                auto fm = current.formula;
                if (id == 9490) {
                    alien::ui::promptText("Macro formula", "Use x (the macro's value), t (beats), s (seconds), pi, e, + - * / ^, sin cos abs sqrt floor fract exp log min max pow clamp. Example: abs(sin(t*pi/2))*x",
                        juce::String(fm.text), safe->host.dialogParent, [safe, macro, stage, rack](const juce::String& text) {
                            if (safe != nullptr) safe->runMacroCommands({cmd::SetMacroFormula{stage, rack, macro, true, text}}, "Change macro formula");
                        });
                    return;
                }
                if (id == 9400) fm.on = !fm.on;
                else if (id >= 9410 && id < 9410 + alien::formulaPresetCount) { fm.text = alien::formulaPresets[id - 9410].text; fm.on = true; }
                safe->runMacroCommands({cmd::SetMacroFormula{stage, rack, macro, fm.on, juce::String(fm.text)}}, "Change macro formula");
                return;
            }
            if (id >= 9000 && id < 9200) {   // REQ-29
                static constexpr float attacks[] = {1.0f, 10.0f, 100.0f, 500.0f}, decays[] = {50.0f, 200.0f, 500.0f, 2000.0f}, releases[] = {50.0f, 300.0f, 1000.0f, 3000.0f};
                static constexpr float sustains[] = {0.0f, 0.25f, 0.5f, 0.75f, 1.0f}, depths[] = {-1.0f, -0.5f, 0.25f, 0.5f, 1.0f};
                auto v = current.envelope;
                int track = -1;
                if (id == 9000) {
                    v.on = !v.on;
                    if (v.on && v.source == 0) track = 0;
                }
                else if (id >= 9100) { track = id - 9100; v.on = true; }
                else if (id >= 9050) { v.depth = depths[id - 9050]; }
                else if (id >= 9040) v.releaseMs = releases[id - 9040];
                else if (id >= 9030) v.sustain = sustains[id - 9030];
                else if (id >= 9020) v.decayMs = decays[id - 9020];
                else if (id >= 9010) v.attackMs = attacks[id - 9010];
                safe->runMacroCommands({cmd::SetMacroEnvelope{stage, rack, macro, v.on, track, v.attackMs, v.decayMs, v.sustain, v.releaseMs, v.depth}}, "Change macro envelope");
                return;
            }
            if (id >= 6000) {   // PARITY-34 part 6
                const auto& choice = choices[static_cast<std::size_t>(id - 6000)];
                const auto parameter = juce::String(choice.target.parameterId);
                const float now = safe->pluginHost.parameterValue(where, choice.target.instance, parameter);
                safe->runMacroCommands(alien::macro_modulate::lfoOnParameter(stage, rack, macro, current.targets, current.lfo, choice.target.instance, parameter, now), "Move a parameter with the LFO");
                return;
            }
            if (id >= 4000) {
                const auto& t = current.targets[static_cast<std::size_t>(id - 4000)];
                safe->runMacroCommands({cmd::UnmapRackMacro{stage, rack, macro, t.instance, t.parameterId}}, "Unmap macro");
            } else if (id >= 3000) {
                const auto& t = current.targets[static_cast<std::size_t>(id - 3000)];
                safe->runMacroCommands({cmd::MapRackMacro{stage, rack, macro, t.instance, t.parameterId, t.to, t.from}}, "Map macro");
            } else if (id >= 1000) {
                const auto& choice = choices[static_cast<std::size_t>(id - 1000)];
                const auto parameter = juce::String(choice.target.parameterId);
                const bool mapped = std::any_of(current.targets.begin(), current.targets.end(), [&](const alien::MacroTarget& m) {
                    return m.instance == choice.target.instance && m.parameterId == parameter; });
                if (mapped) { safe->runMacroCommands({cmd::UnmapRackMacro{stage, rack, macro, choice.target.instance, parameter}}, "Unmap macro"); return; }
                std::vector<cmd::Command> edits{cmd::MapRackMacro{stage, rack, macro, choice.target.instance, parameter, 0, 1}};
                const float now = safe->pluginHost.parameterValue(where, choice.target.instance, parameter);
                if (current.targets.empty() && now >= 0) edits.push_back(cmd::SetRackMacro{stage, rack, macro, now});
                safe->runMacroCommands(edits, "Map macro");
            }
        });
    }

    // REQ-29: the eight knobs of a plugin channel, in a window of their own.
    void showChannelMacros(int channel) {
        if (channelMacroWindow != nullptr) delete channelMacroWindow.getComponent();
        const auto owner = controller.document().trackId(alien::TrackRole::rack, channel).value;
        const juce::WeakReference<MacroCoordinator> safe(this);
        auto panel = std::make_unique<alien::ChannelMacroPanel>();
        auto* view = panel.get();
        view->state = [safe, channel, owner]() -> std::optional<alien::PluginRackState> {
            if (safe == nullptr || safe->controller.document().trackId(alien::TrackRole::rack, channel).value != owner) return std::nullopt;
            const auto* rack = alien::sidechain_edit::macroRackOf(safe->controller.document(), alien::RackStage::channel, channel);
            if (rack == nullptr) return std::nullopt;
            return *rack;
        };
        view->onValue = [safe, channel](int macro, double value, const juce::String& gesture) {
            if (safe == nullptr || safe->projectBusy() || safe->controller.isBusy()) return;
            const auto result = alien::command::CommandEngine(safe->controller).execute(
                alien::command::SetRackMacro{alien::RackStage::channel, channel, macro, value}, gesture, gesture.isNotEmpty());
            if (!result.ok) safe->host.status(result.error);
            safe->host.applyMacros(false);
        };
        view->onMenu = [safe, channel, owner](int macro, juce::Component& anchor) {
            if (safe != nullptr) safe->showMacroMenu(macro, {alien::RackStage::channel, channel, alien::PluginRuntime::channelBase + channel, owner, &anchor});
        };
        view->refresh();
        juce::DialogWindow::LaunchOptions options;
        options.dialogTitle = "Channel " + juce::String(channel + 1) + " macros";
        options.dialogBackgroundColour = alien::ui::colours::window;
        options.content.setOwned(panel.release());
        options.useNativeTitleBar = true;
        options.resizable = false;
        channelMacroWindow = alien::ui::launchThemedDialog(options);
        view->onGone = [window = channelMacroWindow] { if (window != nullptr) window->exitModalState(0); };
    }

private:
    bool projectBusy() const { return host.projectBusy && host.projectBusy(); }

    ProjectController& controller;
    PluginHost& pluginHost;
    PluginPanel& pluginPanel;
    juce::Component::SafePointer<juce::DialogWindow> channelMacroWindow;
    JUCE_DECLARE_WEAK_REFERENCEABLE(MacroCoordinator)
};

}  // namespace alien
