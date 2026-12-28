// The Plugins panel: what it shows next to a slot that has a problem, the scan buttons, and the Scan menu's commands.
// Driven through the real buttons and callbacks. The pop-up menu itself needs a window and is not shown here.
#include "PluginPanel.h"
#include "FxDock.h"
#include "CompactWorkspace.h"
#include <algorithm>
#include <tuple>
#include <iostream>
#include <vector>

using namespace alien;

static int failures = 0;
static void check(bool ok, const juce::String& message) { if (!ok) { std::cerr << "FAILED: " << message << '\n'; ++failures; } }

static juce::TextButton* button(juce::Component& panel, const juce::String& text) {
    for (auto* c : panel.getChildren()) if (auto* b = dynamic_cast<juce::TextButton*>(c); b != nullptr && b->getButtonText() == text) return b;
    return nullptr;
}
static std::vector<juce::ComboBox*> combos(juce::Component& panel) {
    std::vector<juce::ComboBox*> out; for (auto* c : panel.getChildren()) if (auto* b = dynamic_cast<juce::ComboBox*>(c)) out.push_back(b); return out;
}
static PluginState vst3(const juce::String& name, bool bypass = false) {
    juce::PluginDescription d; d.name = name; d.pluginFormatName = "VST3"; d.fileOrIdentifier = "C:/VST3/" + name + ".vst3";
    return {d.createXml()->toString(), {}, bypass};
}
static juce::StringArray slotTexts(juce::ComboBox& box) { juce::StringArray t; for (int i = 0; i < box.getNumItems(); ++i) t.add(box.getItemText(i)); return t; }

static juce::String statusText(juce::Component& panel) {
    juce::String text; for (auto* c : panel.getChildren()) if (auto* l = dynamic_cast<juce::Label*>(c); l != nullptr && l->getName() == "Plugin status") text = l->getText(); return text;
}
static juce::PluginDescription described(const juce::String& name, const juce::String& maker, const juce::String& category, bool instrument) {
    juce::PluginDescription d; d.name = name; d.manufacturerName = maker; d.category = category; d.isInstrument = instrument;
    d.pluginFormatName = "VST3"; d.fileOrIdentifier = "C:/VST3/" + name + ".vst3"; d.uniqueId = d.deprecatedUid = name.hashCode();
    return d;
}

// T1-10: the plugin browser lists stock effects and scanned plugins, searches and filters them, keeps
// choice ids stable for the add path, marks blocked plugins, and adds only what the destination takes.
static void fxDockTests() {
    constexpr int master = maxSessionTracks;
    FxDock dock;
    juce::Component editor, devices;
    CompactWorkspace workspace(editor, devices, &dock);
    workspace.setSize(960, 600);
    const int fullHeight = editor.getHeight();
    check(!dock.isVisible(), "FX dock starts collapsed");
    workspace.showFxDock(true);
    check(dock.isVisible() && editor.isVisible() && editor.getHeight() < fullHeight,
        "FX dock and editor occupy separate visible areas");
    check(!dock.getBounds().intersects(editor.getBounds()), "dock does not cover the editor");
    workspace.showDevices(true);
    check(devices.isVisible() && dock.isVisible(), "FX dock remains available with device workspace");
    workspace.showDevices(false);

    auto control = [](juce::Component& parent, const juce::String& name) -> juce::Component* {
        const auto find = [&](auto&& self, juce::Component& node) -> juce::Component* {
            if (node.getName() == name) return &node;
            for (auto* child : node.getChildren())
                if (auto* result = self(self, *child)) return result;
            return nullptr;
        };
        return find(find, parent);
    };
    dock.setDestinations({{-1, "Selected track: Track 1"}, {master, "Master FX"}});
    int destinationChanges = 0;
    dock.onDestination = [&] { ++destinationChanges; };
    auto* picker = dynamic_cast<juce::ComboBox*>(control(dock, "FX dock destination"));
    check(picker && dock.requestedDestination() == -1, "dock follows the selected track by default");
    picker->setSelectedId(master + 2, juce::sendNotificationSync);
    check(dock.requestedDestination() == master && destinationChanges == 1, "dock selects the master rack");

    FxDock::Effect eq, reverb;
    eq.name = "Alien EQ"; eq.instance = 11; eq.slot = 0; eq.editable = true; eq.wet = 0.5f;
    eq.parameters[0] = {"freq", "Frequency", "100 Hz", 0.25f, true};
    eq.canMoveLater = true;
    reverb.name = "Room Reverb"; reverb.instance = 12; reverb.slot = 1; reverb.editable = true;
    reverb.bypass = true; reverb.canMoveEarlier = true;
    dock.setRack(master, {eq, reverb}, true, "2 effects / Series");
    auto* first = control(dock, "FX Alien EQ");
    auto* second = control(dock, "FX Room Reverb");
    check(first && second && first->getRight() < second->getX(), "effects appear as ordered, separate cards");
    auto* bypass = dynamic_cast<juce::TextButton*>(control(dock, "Bypass Room Reverb"));
    auto* mix = dynamic_cast<juce::Slider*>(control(dock, "Dry/wet Alien EQ"));
    auto* knob = dynamic_cast<juce::Slider*>(control(dock, "Alien EQ Frequency"));
    check(bypass && mix && knob && bypass->getButtonText() == "Off" && mix->getValue() == 50.0,
        "cards show bypass and saved dry/wet values");
    std::tuple<int, int, std::uint64_t, FxDock::Action> action{};
    dock.onAction = [&](int where, int slot, std::uint64_t instance, FxDock::Action op) { action = {where, slot, instance, op}; };
    bypass->onClick();
    check(action == std::tuple{master, 1, std::uint64_t{12}, FxDock::Action::bypass}, "bypass targets the displayed instance");
    std::vector<bool> commits;
    dock.onMix = [&](int where, int slot, std::uint64_t instance, float wet, bool commit) {
        check(where == master && slot == 0 && instance == 11 && std::abs(wet - 0.75f) < 0.001f,
            "mix reports destination, slot, instance and live value");
        commits.push_back(commit);
    };
    mix->onDragStart();
    mix->setValue(75, juce::sendNotificationSync);
    mix->onDragEnd();
    check(commits == std::vector<bool>{false, true}, "one mix gesture previews then commits once");
    bool adjusted = false;
    dock.onParameter = [&](int where, std::uint64_t instance, const juce::String& id, float value) {
        adjusted = where == master && instance == 11 && id == "freq" && std::abs(value - 0.6f) < 0.001f;
    };
    knob->setValue(0.6, juce::sendNotificationSync);
    check(adjusted, "stock parameter knob edits the correct parameter");
    dock.updateReadings([](std::uint64_t, const juce::String&) -> std::optional<FxDock::Reading> {
        return FxDock::Reading{0.4f, "200 Hz"};
    });
    check(std::abs(knob->getValue() - 0.4) < 0.001, "live parameter reading updates the knob");
    eq.wet = 0.75f;
    dock.setRack(master, {eq, reverb}, true, "2 effects / Series");
    check(control(dock, "FX Alien EQ") == first && mix->getValue() == 75.0, "mix refresh keeps the card and controls alive");

    bool canceled = false;
    dock.onCancelMix = [&](int where, int slot, std::uint64_t instance) { canceled = where == master && slot == 0 && instance == 11; };
    mix->onDragStart();
    dock.setRack(0, {}, true, "0 effects");
    check(canceled && !control(dock, "FX Alien EQ") && dock.displayedDestination() == 0,
        "switching racks cancels a held gesture and removes the previous cards");
    workspace.showFxDock(false);
    check(!dock.isVisible() && editor.getHeight() == fullHeight, "closing the FX dock restores the editor size");
}

static void browserTests() {
    juce::KnownPluginList known;
    // Added out of name order; the browser sorts by name, but choice ids follow the known list.
    for (const auto& d : {described("Zeta Verb", "Acme Audio", "Fx|Reverb", false), described("Mono Bass", "Synth Co", "Instrument|Synth", true),
                          described("Crashy Comp", "Flaky Ltd", "Fx|Dynamics", false)})
        known.addType(d);
    const auto types = known.getTypes();
    const auto idOf = [&](const juce::String& name) { for (int i = 0; i < types.size(); ++i) if (types[i].name == name) return i + 1; return 0; };
    const auto blocked = [](const juce::PluginDescription& d) { return d.name == "Crashy Comp"; };

    auto rows = PluginBrowser::entriesFor(known, blocked);
    check(rows.size() == stock::catalog.size() + stock::instrumentCatalog.size() + 3, "one row per stock effect, per stock instrument and per scanned plugin");
    check(rows[0].stock && rows[0].choice == PluginBrowser::stockBase && rows[0].name == stock::catalog[0].name, "stock effects come first, with their stock ids");
    const auto& firstPlugin = rows[stock::catalog.size() + stock::instrumentCatalog.size()];
    check(firstPlugin.name == "Crashy Comp" && firstPlugin.choice == idOf("Crashy Comp") && firstPlugin.blocked, "plugins are sorted by name, keep their list ids and show blocks");
    check(firstPlugin.category == "Fx / Dynamics", "VST3 category paths read as words: " + firstPlugin.category);
    check(PluginBrowser::matching(rows, "bass synth", PluginBrowser::Kind::all).size() == 1, "every search word must match (name and category)");
    check(PluginBrowser::matching(rows, "ACME", PluginBrowser::Kind::all).size() == 1, "search ignores case and matches the maker");
    check(PluginBrowser::matching(rows, "", PluginBrowser::Kind::instruments).size() == 1 + stock::instrumentCatalog.size(), "the Instruments filter shows only instruments");
    check(PluginBrowser::matching(rows, "", PluginBrowser::Kind::effects).size() == stock::catalog.size() + 2, "the Effects filter shows stock and scanned effects");
    check(PluginBrowser::matching(rows, "stock", PluginBrowser::Kind::all).size() == stock::catalog.size() + stock::instrumentCatalog.size(), "searching for stock finds the stock effects and instruments");
    check(PluginBrowser::matching(rows, "no such plugin", PluginBrowser::Kind::all).empty(), "a search can match nothing");

    PluginPanel panel; panel.setSize(1400, 640); panel.isBlocked = blocked;
    std::vector<std::pair<bool, int>> added; panel.onAdd = [&](bool instrument, int choice) { added.push_back({instrument, choice}); };
    PluginRackState rack; panel.refresh({"Track 1"}, rack, known);
    auto& browser = panel.pluginBrowser();
    auto* useInstrument = button(panel, "Use instrument"); auto* addFx = button(panel, "Add FX");
    check(useInstrument != nullptr && addFx != nullptr, "the add buttons exist");
    check(browser.selectedChoice() == PluginBrowser::stockBase && addFx->isEnabled() && !useInstrument->isEnabled(),
          "a new panel selects the first stock effect: Add FX on, Use instrument off");
    check(browser.getRight() <= panel.getWidth() && browser.getX() > button(panel, "Remove")->getRight() && browser.getHeight() > 300,
          "on a wide panel the browser sits beside the controls with room to browse");

    browser.setQuery("bass");
    check(browser.resultCount() == 1 && browser.selectedChoice() == idOf("Mono Bass") && useInstrument->isEnabled() && !addFx->isEnabled(),
          "searching selects the match; an instrument enables Use instrument only");
    useInstrument->onClick();
    check(added.size() == 1 && added[0] == std::make_pair(true, idOf("Mono Bass")), "Use instrument adds the selected plugin's id");
    browser.choose();
    check(added.size() == 2 && added[1] == std::make_pair(true, idOf("Mono Bass")), "double-click or Enter adds an instrument to the instrument slot");

    panel.refresh({"Track 1"}, rack, known);
    check(browser.selectedChoice() == idOf("Mono Bass") && browser.resultCount() == 1, "a refresh keeps the search and the selection");

    // Master FX takes no instrument: the button is off and double-click does nothing.
    combos(panel)[0]->setSelectedId(maxSessionTracks + 1, juce::dontSendNotification); combos(panel)[0]->onChange();
    check(!useInstrument->isEnabled(), "Use instrument is off for Master FX");
    browser.choose(); check(added.size() == 2, "an instrument is not added to an effects-only rack");
    check(statusText(panel).contains("effects only"), "and the status says why: " + statusText(panel));
    combos(panel)[0]->setSelectedId(1, juce::dontSendNotification); combos(panel)[0]->onChange();

    browser.setQuery("crashy");
    check(browser.selectedChoice() == idOf("Crashy Comp") && !addFx->isEnabled() && !useInstrument->isEnabled(), "a blocked plugin cannot be added");
    browser.choose(); check(added.size() == 2, "not even by double-click");
    check(statusText(panel).contains("Crashy Comp is blocked"), "and the status says it is blocked: " + statusText(panel));
    juce::ListBox* results = nullptr;
    for (auto* c : browser.getChildren()) if (auto* l = dynamic_cast<juce::ListBox*>(c)) results = l;
    check(results != nullptr && results->getModel() != nullptr && results->getModel()->getNameForRow(0) == "Crashy Comp, blocked, Flaky Ltd",
          "screen readers hear the plugin, its kind and maker rather than a row number");

    browser.setQuery("verb"); browser.setKind(PluginBrowser::Kind::effects);
    const std::vector<juce::String> expectedVerbs{"Alien Reverb", "Alien Convolution Reverb", "Zeta Verb"};
    std::vector<juce::String> matchedVerbs;
    for (int index : PluginBrowser::matching(rows, "verb", PluginBrowser::Kind::effects))
        matchedVerbs.push_back(rows[static_cast<std::size_t>(index)].name);
    check(matchedVerbs == expectedVerbs, "verb search includes both stock reverbs and the scanned reverb in stable order");
    check(browser.resultCount() == static_cast<int>(expectedVerbs.size()), "search and the Effects filter show all three reverb matches");
    browser.setKind(PluginBrowser::Kind::instruments);
    check(browser.resultCount() == 0 && browser.selected() == nullptr && !addFx->isEnabled() && !useInstrument->isEnabled(), "nothing listed, nothing to add");
    check(browser.select(idOf("Zeta Verb")) && browser.selectedChoice() == idOf("Zeta Verb") && addFx->isEnabled(), "select() clears a filter that hides the plugin");
    addFx->onClick();
    check(added.size() == 3 && added[2] == std::make_pair(false, idOf("Zeta Verb")), "Add FX adds the selected effect's id");

    // Narrow panels stack the browser under the destination instead.
    PluginPanel narrow; narrow.setSize(900, 700); narrow.refresh({"Track 1"}, rack, known);
    check(narrow.pluginBrowser().getWidth() > 0 && narrow.pluginBrowser().getRight() <= narrow.getWidth()
          && narrow.pluginBrowser().getBottom() < button(narrow, "Use instrument")->getY(), "a narrow panel shows the browser above the add buttons");
    // The rack's macro knobs (RACK-01) sit under the slot buttons, in order.
    check(narrow.macroKnob(0).getY() > button(narrow, "Remove")->getBottom() && narrow.macroKnob(7).getRight() <= narrow.getWidth()
          && narrow.macroKnob(0).getRight() <= narrow.macroKnob(1).getX() && narrow.macroName(0).getY() >= narrow.macroKnob(0).getBottom(),
          "the eight macro knobs sit under the slot buttons, each over its name");
    // The stacked browser takes the spare height, leaving three lines of status under the macros.
    const int spare = narrow.getHeight() - 20 - (narrow.macroName(0).getBottom() + 16);
    check(spare >= 72 && spare < 80 && narrow.pluginBrowser().getHeight() > 200,
          "a tall narrow panel grows the browser, not the empty space below the status (" + juce::String(spare) + " px left, list "
          + juce::String(narrow.pluginBrowser().getHeight()) + " px)");

    // The knobs show the rack's macros, and say what they do.
    auto withMacros = rack;
    withMacros.macros[1].name = "Tone"; withMacros.macros[1].value = 0.4f; withMacros.macros[1].targets = {{7, "cutoff"}, {7, "mix"}};
    std::vector<std::pair<int, double>> moved; std::vector<juce::String> gestures; int menu = -1;
    narrow.onMacroValue = [&](int m, double v, const juce::String& gesture) { moved.push_back({m, v}); gestures.push_back(gesture); };
    narrow.onMacroMenu = [&](int m) { menu = m; };
    narrow.refresh({"Track 1"}, withMacros, known);
    check(moved.empty() && std::abs(narrow.macroKnob(1).getValue() - 40.0) < 1e-6 && narrow.macroName(1).getButtonText() == "Tone"
          && narrow.macroName(0).getButtonText() == "Macro 1" && narrow.macroKnob(1).getTooltip().contains("2 parameters")
          && narrow.macroKnob(0).getTooltip().contains("Not mapped"), "the knobs show each macro's name, value and targets, without calling back");
    narrow.macroKnob(1).setValue(75.0, juce::sendNotificationSync);
    check(moved.size() == 1 && moved[0].first == 1 && std::abs(moved[0].second - 0.75) < 1e-9 && gestures[0].isEmpty(), "moving a knob reports its macro and value");
    narrow.macroName(1).onClick();
    check(menu == 1, "a macro's name opens its menu");
}

#include "PluginPresetTests.h"

// Instrument racks part 2 (T2-02): a track's layers are rows of their own; Add as layer adds the chosen instrument; a
// layer opens, is given keys and a level, or is removed; it is not bypassed, moved, keyed or browsed for presets.
static void layerPanelTests() {
    juce::KnownPluginList known;
    known.addType(described("Pad Synth", "Synth Co", "Instrument|Synth", true));
    known.addType(described("Space Verb", "Acme Audio", "Fx|Reverb", false));
    PluginPanel panel; panel.setSize(1400, 640);
    std::vector<int> addedLayers, removedLayers; std::vector<std::pair<int, int>> actions;
    std::vector<std::pair<int, PluginPanel::LayerEdit>> settings;
    panel.onAddLayer = [&](int choice) { addedLayers.push_back(choice); };
    panel.onRemoveLayer = [&](int layer) { removedLayers.push_back(layer); };
    panel.onAction = [&](int op, int slot) { actions.push_back({op, slot}); };
    panel.onLayerSettings = [&](int layer, const PluginPanel::LayerEdit& e) { settings.push_back({layer, e}); };
    PluginRackState rack;
    rack.instrument = vst3("Lead");
    rack.layers = {InstrumentLayer{vst3("Pad"), 48, 72, 0.5f}};
    rack.effects = {vst3("Echo")};
    panel.refresh({"Track 1"}, rack, known);
    auto& slots = panel.slotList();
    const auto texts = slotTexts(slots);
    check(texts.size() == 3 && texts[0].startsWith("Instrument: Lead") && texts[1] == "Layer 1 (keys C2 to C4, level 50%): Pad" && texts[2].startsWith("FX 1: Echo"),
          "the layer has its own row with its keys and level, between the instrument and the FX: " + texts.joinIntoString(" | "));

    auto& browser = panel.pluginBrowser(); auto& add = panel.addLayerButton();
    browser.setQuery("pad");
    check(add.isVisible() && add.isEnabled(), "Add as layer is offered for an instrument on a track");
    add.onClick();
    check(addedLayers.size() == 1 && addedLayers[0] == browser.selectedChoice(), "Add as layer asks for the chosen instrument");
    browser.setQuery("space");
    check(!add.isEnabled(), "an effect cannot be added as a layer");
    browser.setQuery("pad");
    combos(panel)[0]->setSelectedId(maxSessionTracks + 1, juce::dontSendNotification); combos(panel)[0]->onChange();
    check(!add.isVisible() && !add.isEnabled(), "Master FX has no layers");
    combos(panel)[0]->setSelectedId(1, juce::dontSendNotification); combos(panel)[0]->onChange();
    panel.refresh({"Track 1"}, rack, known);

    // Selecting the layer: open, keys, remove; no bypass, move, sidechain or presets.
    slots.setSelectedId(PluginPanel::layerIdBase, juce::dontSendNotification); slots.onChange();
    check(panel.selectedLayer() == 0 && panel.layerKeysButton().isVisible() && !button(panel, "Move FX up")->isVisible()
          && !button(panel, "Bypass / enable")->isEnabled() && !panel.presetsButton().isEnabled() && !button(panel, "Sidechain...")->isEnabled(),
          "a selected layer offers its own controls only");
    button(panel, "Open editor")->onClick();
    button(panel, "Bypass / enable")->onClick();
    button(panel, "Remove")->onClick();
    check(actions.size() == 1 && actions[0] == std::make_pair(0, PluginPanel::layerSlot) && removedLayers == std::vector<int>{0},
          "Open editor opens the layer's slot and Remove removes the layer; bypass does nothing");
    panel.refresh({"Track 1"}, rack, known);
    check(panel.selectedLayer() == 0, "a refresh keeps the layer selected");

    // Layer keys...: the dialog's answer, checked before it is sent.
    std::function<void(const PluginPanel::LayerEdit&)> answer; InstrumentLayer shown;
    panel.layerPrompt = [&](int, const InstrumentLayer& current, std::function<void(const PluginPanel::LayerEdit&)> apply) { shown = current; answer = std::move(apply); };
    panel.layerKeysButton().onClick();
    check(answer != nullptr && shown.lowKey == 48 && shown.highKey == 72, "Layer keys... shows the layer's keys");
    answer({36, 60, 1.5, 64, 127, 12});
    check(settings.size() == 1 && settings[0].first == 0 && settings[0].second == PluginPanel::LayerEdit{36, 60, 1.5, 64, 127, 12},
          "valid keys, level and velocities are sent for the layer");
    answer({70, 60, 1.0, 1, 127}); answer({0, 127, 1.0, 90, 40}); answer({0, 127, 1.0, 1, 127, 30}); answer({0, 127, 5.0, 1, 127});
    check(settings.size() == 1 && statusText(panel).contains("level"), "a backwards range, backwards velocities or too high a level is refused with a reason");
    rack.layers[0].lowVelocity = 64; rack.layers[0].transpose = 12;
    panel.refresh({"Track 1"}, rack, known);
    check(slotTexts(slots)[1] == "Layer 1 (keys C2 to C4, velocity 64 to 127, +12 st, level 50%): Pad",
          "a layer row shows its velocities and transpose when they are not the defaults: " + slotTexts(slots)[1]);
    rack.layers[0].lowVelocity = 1; rack.layers[0].transpose = 0;
    panel.refresh({"Track 1"}, rack, known);

    // Part 3: a layer's own FX are rows under it; with the layer selected, Add FX adds to its chain.
    std::vector<std::pair<int, int>> layerFxAdded, layerFxRemoved;
    panel.onAddLayerEffect = [&](int layer, int choice) { layerFxAdded.push_back({layer, choice}); };
    panel.onRemoveLayerEffect = [&](int layer, int effect) { layerFxRemoved.push_back({layer, effect}); };
    rack.layers[0].effects = {vst3("Layer Echo")};
    panel.refresh({"Track 1"}, rack, known);
    const auto withFx = slotTexts(slots);
    check(withFx.size() == 4 && withFx[2].trim() == "Layer 1 FX 1: Layer Echo" && withFx[3].startsWith("FX 1: Echo"),
          "a layer's FX are listed under it, before the track's FX: " + withFx.joinIntoString(" | "));
    browser.setQuery("space");
    slots.setSelectedId(PluginPanel::layerIdBase, juce::dontSendNotification); slots.onChange();
    auto* addFx = button(panel, "Add FX");
    check(addFx->isEnabled() && addFx->getTooltip().contains("layer 1"), "with a layer selected, Add FX offers its own chain");
    addFx->onClick();
    check(layerFxAdded.size() == 1 && layerFxAdded[0].first == 0 && layerFxAdded[0].second == browser.selectedChoice(), "Add FX adds to the selected layer");
    slots.setSelectedId(PluginPanel::layerEffectIdBase, juce::dontSendNotification); slots.onChange();
    actions.clear();
    button(panel, "Open editor")->onClick(); button(panel, "Remove")->onClick();
    check(actions.size() == 1 && actions[0] == std::make_pair(0, PluginPanel::layerEffectSlot) && layerFxRemoved == std::vector<std::pair<int, int>>{{0, 0}}
          && !button(panel, "Bypass / enable")->isEnabled() && !button(panel, "Move FX up")->isEnabled(),
          "a layer FX row opens and removes that FX, and is not bypassed or moved");
    addFx->onClick();
    check(layerFxAdded.size() == 2 && layerFxAdded[1].first == 0, "with a layer FX selected, Add FX adds to the same layer");
    rack.layers[0].effects = {vst3("A"), vst3("B"), vst3("C"), vst3("D")};
    panel.refresh({"Track 1"}, rack, known);
    slots.setSelectedId(PluginPanel::layerIdBase, juce::dontSendNotification); slots.onChange();
    check(!addFx->isEnabled(), "a layer with four FX takes no more");
    slots.setSelectedId(1, juce::dontSendNotification); slots.onChange();
    check(addFx->isEnabled() && !addFx->getTooltip().contains("layer"), "with the instrument selected, Add FX adds to the track again");
    browser.setQuery("pad");

    // T2-03: Master FX shows the Master output's loudness, with Reset.
    {
        int resets = 0; panel.onResetLoudness = [&] { ++resets; };
        combos(panel)[0]->setSelectedId(maxSessionTracks + 1, juce::dontSendNotification); combos(panel)[0]->onChange();
        panel.setLoudness({-12.34f, -13.0f, -INFINITY});
        check(panel.resetLoudnessButton().isVisible() && panel.loudnessText() == "Loudness   M -12.3   S -13.0   I -- LUFS", "Master FX shows the loudness: " + panel.loudnessText());
        check(panel.spectrumView().isVisible() && panel.spectrumView().getHeight() == PluginPanel::spectrumHeight, "Master FX shows the spectrum");
        panel.setStereo({-0.25f, 0.6f, -3.0f});
        check(panel.stereoText() == "Stereo   correlation -0.25   width 60%   balance 3.0 dB R   (cancels in mono)", "the stereo row warns of mono cancellation: " + panel.stereoText());
        {
            spectrum::Bands mix{{100.0f, 1000.0f}, {-20.0f, -30.0f}}, reference{{100.0f, 1000.0f}, {-18.0f, -33.0f}};
            panel.spectrumView().setAverages(mix, reference);
            check(panel.spectrumView().mixAverageShown().db == mix.db && panel.spectrumView().referenceAverageShown().db == reference.db,
                  "the spectrum keeps the mix and reference averages to draw");
            int spectrumResets = 0;
            auto& spectrumView = panel.spectrumView();
            spectrumView.onResetMixAverage = [&] { ++spectrumResets; };
            auto* resetMix = button(spectrumView, "Reset mix average");
            check(resetMix != nullptr && resetMix->isVisible() && !resetMix->getBounds().isEmpty(),
                  "the Master spectrum offers a mix average reset");
            check(spectrumView.bandReadoutAt(-1).isEmpty(), "the spectrum has no readout outside its plot");
            spectrumView.setSpectrum(mix);
            const int bandX = juce::roundToInt(spectrumView.xFor(800.0f));
            check(spectrumView.bandReadoutAt(bandX) == "1000 Hz   Live -30.0 dB   Mix -30.0 dB   Reference -33.0 dB\nMix - reference +3.0 dB",
                  "the readout reports the nearest band on the log scale for all visible traces");
            const int lowBandX = juce::roundToInt(spectrumView.xFor(100.0f));
            check(spectrumView.bandReadoutAt(lowBandX).endsWith("\nMix - reference -2.0 dB"),
                  "a quieter mix band shows a negative difference");
            spectrumView.setAverages(mix, mix);
            check(spectrumView.bandReadoutAt(bandX).endsWith("\nMix - reference 0.0 dB"), "equal averages show zero difference");
            spectrumView.setAverages(mix, {{100.0f, 1000.0f}, {-20.0f, -29.99f}});
            check(spectrumView.bandReadoutAt(bandX).endsWith("\nMix - reference 0.0 dB"), "rounded zero has no minus sign");
            for (const auto& unavailable : std::vector<spectrum::Bands>{{}, {{100.0f}, {-18.0f}},
                     {{100.0f, 1000.0f}, {-18.0f}}, {{100.0f, 1000.0f}, {-18.0f, spectrum::floorDb}}}) {
                spectrumView.setAverages(mix, unavailable);
                check(!spectrumView.bandReadoutAt(bandX).contains("Mix - reference"),
                      "missing, unmatched, incomplete and floor-clamped reference bands have no difference");
                spectrumView.setAverages(unavailable, reference);
                check(!spectrumView.bandReadoutAt(bandX).contains("Mix - reference"),
                      "an unavailable mix band also has no difference");
            }
            spectrumView.setAverages(mix, reference);
            if (resetMix != nullptr) resetMix->onClick();
            check(spectrumResets == 1 && resets == 0 && spectrumView.mixAverageShown().db.empty()
                  && spectrumView.referenceAverageShown().db == reference.db && spectrumView.displayed().db == mix.db,
                  "reset clears only the mix average and requests a fresh measurement");
            check(!spectrumView.bandReadoutAt(bandX).contains("Mix - reference"), "reset removes the stale difference");
            spectrumView.onResetMixAverage = {};
            spectrumView.setAverages(mix, reference);
            auto* liveSpectrum = button(spectrumView, "Live spectrum");
            check(liveSpectrum != nullptr && liveSpectrum->isVisible() && liveSpectrum->getToggleState(),
                  "the Master spectrum shows the live trace by default");
            if (liveSpectrum != nullptr) {
                const auto sampleCurvePixel = [&] {
                    juce::Image image(juce::Image::ARGB, spectrumView.getWidth(), spectrumView.getHeight(), true);
                    {
                        juce::Graphics graphics(image);
                        spectrumView.paint(graphics);
                    }
                    return image.getPixelAt(juce::roundToInt(spectrumView.xFor(500.0f)),
                                            juce::roundToInt(spectrumView.yFor(-70.0f)));
                };
                const auto withLive = sampleCurvePixel();
                liveSpectrum->setToggleState(false, juce::sendNotificationSync);
                check(spectrumView.bandReadoutAt(bandX) == "1000 Hz   Mix -30.0 dB   Reference -33.0 dB\nMix - reference +3.0 dB",
                      "the readout omits the hidden live trace");
                check(sampleCurvePixel() != withLive && spectrumView.mixAverageShown().db == mix.db
                    && spectrumView.referenceAverageShown().db == reference.db,
                    "hiding the live trace removes its fill and preserves both averages");
                liveSpectrum->setToggleState(true, juce::sendNotificationSync);
                check(sampleCurvePixel() == withLive, "showing the live trace restores its fill");
            }
            auto* peakHold = button(spectrumView, "Peak hold");
            check(peakHold != nullptr && !peakHold->getToggleState(), "peak hold is off by default");
            if (peakHold != nullptr && liveSpectrum != nullptr) {
                peakHold->setToggleState(true, juce::sendNotificationSync);
                spectrumView.setSpectrum({mix.frequency, {-40.0f, -45.0f}});
                check(spectrumView.bandReadoutAt(bandX).contains("Peak -45.0 dB"),
                      "the hold starts with a new frame and ignores the previous smoothed live level");
                spectrumView.setSpectrum({mix.frequency, {-50.0f, -10.0f}});
                spectrumView.setSpectrum({mix.frequency, {-60.0f, -25.0f}});
                check(spectrumView.bandReadoutAt(bandX).contains("Peak -10.0 dB")
                      && spectrumView.bandReadoutAt(lowBandX).contains("Peak -40.0 dB"),
                      "each band keeps its own highest observed frame");
                liveSpectrum->setToggleState(false, juce::sendNotificationSync);
                check(spectrumView.bandReadoutAt(bandX).contains("Peak -10.0 dB"),
                      "the held peak is independently visible with the live trace hidden");
                peakHold->setToggleState(false, juce::sendNotificationSync);
                check(!spectrumView.bandReadoutAt(bandX).contains("Peak"), "switching off hides the held peak");
                peakHold->setToggleState(true, juce::sendNotificationSync);
                spectrumView.setSpectrum({mix.frequency, {-55.0f, -65.0f}});
                check(spectrumView.bandReadoutAt(bandX).contains("Peak -65.0 dB"), "re-enabling starts a fresh hold");
                spectrumView.clear();
                check(!spectrumView.bandReadoutAt(bandX).contains("Peak"), "clearing the live spectrum also clears the hold");
            }
        }
        panel.setStereo({});
        check(panel.stereoText() == "Stereo   correlation --   width --   balance --", "a silent Master shows no stereo values: " + panel.stereoText());
        panel.resetLoudnessButton().onClick();
        check(resets == 1, "Reset asks for the integrated loudness to start again");
        combos(panel)[0]->setSelectedId(1, juce::dontSendNotification); combos(panel)[0]->onChange();
        check(!panel.resetLoudnessButton().isVisible() && !panel.spectrumView().isVisible(), "a track does not show the Master loudness or spectrum");
        panel.refresh({"Track 1"}, rack, known);
    }

    // Three layers: Add as layer is off.
    rack.layers.push_back({vst3("Two"), 0, 127, 1.0f}); rack.layers.push_back({vst3("Three"), 0, 127, 1.0f});
    panel.refresh({"Track 1"}, rack, known);
    check(!add.isEnabled(), "a track with three layers takes no more");
}

static void slotMixChecks() {
    PluginPanel panel;
    PluginRackState rack;
    rack.effects.push_back(vst3("Test effect"));
    rack.effects[0].wet = 0.35f;
    juce::KnownPluginList known;
    panel.refresh({"Track 1"}, rack, known);
    juce::Slider* knob = nullptr;
    for (auto* child : panel.getChildren())
        if (child->getName() == "Host dry wet mix") knob = dynamic_cast<juce::Slider*>(child);
    check(knob != nullptr && !knob->isEnabled(), "the instrument does not expose the FX mix knob");
    auto* outputs = button(panel, "Outputs...");
    check(outputs != nullptr && outputs->isVisible(), "the instrument exposes its output menu");
    bool opened = false;
    panel.onInstrumentOutputs = [&](juce::Component&) { opened = true; };
    if (outputs != nullptr) outputs->onClick();
    check(opened, "the Outputs button asks the owner to open routing");
    if (knob == nullptr) return;
    panel.slotList().setSelectedId(2, juce::sendNotificationSync);
    check(knob->isEnabled() && knob->getValue() == 35.0, "show the selected effect host mix");
    bool changed = false;
    panel.onEffectMix = [&](int layer, int effect, std::uint64_t instance, float wet, bool commit) {
        changed = layer == -1 && effect == 0 && instance == rack.effects[0].instanceId && wet == 0.62f && commit;
    };
    knob->setValue(62.0, juce::sendNotificationSync);
    check(changed, "commit the knob value for the selected effect identity");
}
// PARITY-37: the Patcher view in its call-out box: it grows with the graph, scrolls when it may not grow further, and
// no box hides a cable's level.
static void patcherPaneTests() {
    namespace pg = alien::patcher;
    const auto shows = [](PatcherPane& pane, int node) {
        auto& view = pane.view();
        const auto box = view.nodeBounds(node);
        const auto* frame = view.getParentComponent();
        return !box.isEmpty() && frame->getLocalBounds().contains(frame->getLocalArea(&view, box))
            && pane.getLocalBounds().contains(pane.getLocalArea(&view, box));
    };
    juce::KnownPluginList known;
    {
        PluginPanel panel; panel.setSize(900, 700);
        PluginRackState rack;
        rack.effects = {vst3("One"), vst3("Two"), vst3("Three")};
        pg::Graph graph; graph.on = true;
        for (int fx = 0; fx < 3; ++fx) { graph.connect(pg::inputNode, fx, 1.0f, 3); graph.connect(fx, pg::outputNode, 1.0f, 3); }
        rack.parallel.patch = graph;
        panel.refresh({"Track 1"}, rack, known);
        auto pane = panel.makePatcherView();
        juce::Component screen; screen.setSize(1600, 900);
        juce::CallOutBox box(*pane, {780, 20, 40, 20}, &screen);
        const int before = box.getWidth();
        check(shows(*pane, pg::outputNode), "the view opens with Output in sight");
        rack.parallel.patch.connect(0, 2, 1.0f, 3);
        panel.refresh({"Track 1"}, rack, known);
        check(shows(*pane, pg::outputNode), "a cable that adds a column leaves Output in sight");
        check(box.getWidth() >= before + PatcherView::columnWidth && box.getLocalBounds().contains(pane->getBounds()), "the call-out box grows with the view");
        const auto grown = pane->getBounds();
        rack.parallel.patch.disconnect(0, 2);
        panel.refresh({"Track 1"}, rack, known);
        check(pane->getBounds() == grown, "removing a cable does not make the open view jump");
    }
    {
        PluginPanel panel; panel.setSize(900, 700);
        PluginRackState rack;
        for (int fx = 0; fx < 6; ++fx) rack.effects.push_back(vst3("Effect " + juce::String(fx + 1)));
        rack.parallel.patch = pg::Graph::serial(6);
        panel.refresh({"Track 1"}, rack, known);
        auto pane = panel.makePatcherView();
        auto& view = pane->view();
        check(pane->getWidth() <= 1100 && shows(*pane, pg::inputNode) && !shows(*pane, pg::outputNode), "six FX in series are wider than the view may be");
        auto* viewport = view.findParentComponentOfClass<juce::Viewport>();
        check(viewport != nullptr && viewport->isHorizontalScrollBarShown(), "a view that is too wide has a scroll bar");
        if (viewport != nullptr) {
            check(!viewport->canScrollVertically(), "the horizontal bar does not cost the height a second bar");
            viewport->setViewPosition(view.getWidth(), 0);
            check(shows(*pane, pg::outputNode), "scrolling reaches Output");
            // Dragging a cable to the edge scrolls too, so the ends of a long chain can be connected.
            viewport->setViewPosition(0, 0);
            const auto now = juce::Time::getCurrentTime();
            const auto event = [&](juce::Point<int> at) {
                const auto p = at.toFloat();
                return juce::MouseEvent(juce::Desktop::getInstance().getMainMouseSource(), p, juce::ModifierKeys(juce::ModifierKeys::leftButtonModifier),
                                        1.0f, 0.0f, 0.0f, 0.0f, 0.0f, &view, &view, now, p, now, 1, true);
            };
            int from = 9, to = 9;
            panel.onPatcher = [&](int, int a, int b, double) { from = a; to = b; };
            view.mouseDown(event(view.nodeBounds(pg::inputNode).getCentre()));
            for (int i = 0; i < 500 && !shows(*pane, pg::outputNode); ++i)
                view.mouseDrag(event(view.getLocalPoint(viewport, juce::Point<int>(viewport->getWidth() - 3, 30))));
            check(shows(*pane, pg::outputNode), "dragging a cable to the edge scrolls the view");
            view.mouseUp(event(view.nodeBounds(pg::outputNode).getCentre()));
            check(from == pg::inputNode && to == pg::outputNode, "a cable reaches a box that was out of sight");
            // One move to the edge, then the pointer rests: no further events come, as with a still mouse, pen or finger.
            const auto turn = [](int ms) { juce::MessageManager::getInstance()->runDispatchLoopUntil(ms); };
            viewport->setViewPosition(0, 0);
            view.mouseDown(event(view.nodeBounds(pg::inputNode).getCentre()));
            view.mouseDrag(event(view.getLocalPoint(viewport, juce::Point<int>(viewport->getWidth() - 3, 30))));
            for (int i = 0; i < 100 && !shows(*pane, pg::outputNode); ++i) turn(20);
            check(shows(*pane, pg::outputNode), "a drag that rests at the edge keeps scrolling");
            view.mouseUp(event({5, 5}));
            viewport->setViewPosition(0, 0);
            turn(150);
            check(viewport->getViewPositionX() == 0, "scrolling ends with the drag");
        }
        pane->setLimit(600, 400);
        check(pane->getWidth() <= 600 && pane->getHeight() <= 400, "a small screen keeps the view smaller");
    }
    {
        // Input > FX 1 > FX 3 > Output and Input > FX 2 > Output: the last cable passes under FX 3.
        PatcherView view;
        pg::Graph graph; graph.on = true;
        graph.connect(pg::inputNode, 0, 1.0f, 3); graph.connect(0, 2, 1.0f, 3); graph.connect(2, pg::outputNode, 1.0f, 3);
        graph.connect(pg::inputNode, 1, 1.0f, 3); graph.connect(1, pg::outputNode, 0.501187f, 3);
        view.setGraph(graph, {"One", "Two", "Three"});
        const auto label = view.labelBounds(graph.find(1, pg::outputNode));
        bool covered = label.isEmpty();
        for (int node = pg::outputNode; node < 3; ++node) covered = covered || view.nodeBounds(node).toFloat().intersects(label);
        check(!covered, "no box covers a cable's level");
    }
}
int main() {
    juce::ScopedJuceInitialiser_GUI juceInit;
    pluginPresetTests();
    layerPanelTests();
    {   // T1-11: the plug-in panel in Spanish.
        namespace loc = alien::locale;
        loc::setLanguage(loc::Language::spanish);
        {
            PluginPanel panel; panel.setSize(900, 700);
            const auto shows = [&](const juce::String& text) {
                for (auto* child : panel.getChildren())
                    if (auto* button = dynamic_cast<juce::TextButton*>(child); button && button->getButtonText() == text) return true;
                return false;
            };
            check(shows("Usar instrumento") && shows("Buscar plugins...") && shows("Quitar"), "the panel's buttons are in Spanish");
            juce::KnownPluginList known;
            PluginRackState rack;
            rack.effects = {vst3("Dry")};
            panel.refresh({"Track 1"}, rack, known);
            check(panel.slotList().getItemText(0).startsWith("Instrumento: "), "the slot list is in Spanish");
            check(panel.blockedMenu().getNumItems() == 1, "the blocked menu still has its one item");
            loc::setLanguage(loc::Language::english);
            panel.applyLanguage();
            check(shows("Use instrument") && shows("Scan plugins..."), "switching back puts the buttons into English");
        }
    }
    {
        // PARITY-37: the Patcher drawn. Columns follow the signal; drags, Delete and a cable's choices send SetPatcher ops.
        namespace pg = alien::patcher;
        auto branched = pg::Graph::serial(3);
        branched.disconnect(0, 1); branched.connect(pg::inputNode, 1, 1.0f, 3);
        check(PatcherView::columns(branched, 3) == std::vector<int>({0, 1, 1, 2, 3}), "parallel FX share a column and the output comes last");
        PluginPanel panel; panel.setSize(900, 700);
        juce::KnownPluginList known;
        PluginRackState rack;
        rack.effects = {vst3("Dry"), vst3("Saturator"), vst3("High pass")};
        rack.parallel.patch = pg::Graph::serial(3);
        panel.refresh({"Track 1"}, rack, known);
        int calls = 0, lastOp = -1, lastFrom = 9, lastTo = 9; double lastGain = 0;
        panel.onPatcher = [&](int op, int from, int to, double gain) { ++calls; lastOp = op; lastFrom = from; lastTo = to; lastGain = gain; };
        auto pane = panel.makePatcherView();
        auto* view = &pane->view();
        check(view->fxCount() == 3 && view->shownGraph() == rack.parallel.patch && view->getWidth() > 300, "the view shows the rack's graph");
        const auto event = [&](juce::Point<float> at, juce::ModifierKeys mods) {
            const auto now = juce::Time::getCurrentTime();
            return juce::MouseEvent(juce::Desktop::getInstance().getMainMouseSource(), at, mods, 1.0f, 0.0f, 0.0f, 0.0f, 0.0f, view, view, now, at, now, 1, false);
        };
        const juce::ModifierKeys left{juce::ModifierKeys::leftButtonModifier};
        const auto drag = [&](int from, int to) {
            const auto a = view->nodeBounds(from).getCentre().toFloat(), b = view->nodeBounds(to).getCentre().toFloat();
            view->mouseDown(event(a, left)); view->mouseDrag(event(b, left)); view->mouseUp(event(b, left));
        };
        drag(pg::inputNode, 2);
        check(calls == 1 && lastOp == 2 && lastFrom == pg::inputNode && lastTo == 2 && lastGain == 1.0, "dragging from one box to another connects them");
        drag(pg::outputNode, 0);
        check(calls == 2 && lastOp == 2 && lastFrom == 0 && lastTo == pg::outputNode, "a cable drawn backwards still runs forwards");
        drag(pg::inputNode, 0);
        check(calls == 2, "dragging over an existing connection does nothing");
        const auto first = view->cable(0);
        view->mouseDown(event(first.getPointAlongPath(first.getLength() * 0.5f), left));
        check(view->selectedEdge() == 0, "a click on a cable chooses it");
        check(view->keyPressed(juce::KeyPress(juce::KeyPress::deleteKey)) && calls == 3 && lastOp == 3 && lastFrom == pg::inputNode && lastTo == 0, "Delete removes it");
        view->chooseLevel(3);
        check(calls == 4 && lastOp == 2 && std::abs(lastGain - std::pow(10.0, -3.0 / 20.0)) < 1e-9, "a cable's level choice sets it");
        rack.parallel.patch.disconnect(pg::inputNode, 0);
        panel.refresh({"Track 1"}, rack, known);
        check(view->shownGraph() == rack.parallel.patch && view->selectedEdge() == -1, "the open view follows the rack");
    }
    patcherPaneTests();
    {
        PluginPanel responsePanel; responsePanel.setSize(900, 500);
        juce::KnownPluginList known;
        PluginRackState effects;
        effects.effects = {{stock::describe(stock::catalog[16]).createXml()->toString(), {}}, vst3("Other")};
        responsePanel.refresh({"Track 1"}, effects, known);
        auto* impulse = button(responsePanel, juce::String::fromUTF8("Impulse response…"));
        auto* sidechain = button(responsePanel, "Sidechain...");
        auto* selection = combos(responsePanel)[1];
        selection->setSelectedId(2, juce::dontSendNotification); selection->onChange();
        check(impulse && impulse->isVisible() && impulse->getWidth() > 0 && sidechain && !sidechain->isVisible(),
              "selected convolution slot shows its response control");
        selection->setSelectedId(3, juce::dontSendNotification); selection->onChange();
        check(impulse && !impulse->isVisible() && sidechain && sidechain->isVisible(),
              "other effects show the ordinary sidechain control");
    }
    {
        // Parallel effect chains (ROADMAP 6.3): the Chains... button's menu, and the FX rows that show their chain.
        PluginPanel chainPanel; chainPanel.setSize(900, 700);
        juce::KnownPluginList known;
        PluginRackState rack;
        rack.effects = {vst3("Dry"), vst3("Saturator"), vst3("High pass")};
        chainPanel.refresh({"Track 1"}, rack, known);
        auto* chains = button(chainPanel, "Chains...");
        check(chains && chains->isVisible() && chains->getWidth() > 0, "the rack has a Chains... button");
        check(slotTexts(*combos(chainPanel)[1])[1] == "FX 1: Dry", "a serial rack's rows show no chain");
        int rackCalls = 0, chainCalls = 0, moves = 0, lastChains = -1, lastChain = -1, lastSlot = -1, lastTo = -1; bool lastOn = false, lastMute = false; double lastGain = 0, lastPan = 0, lastSel = -1;
        chainPanel.onParallelRack = [&](int n, bool on, double sel, int) { ++rackCalls; lastChains = n; lastOn = on; lastSel = sel; };
        chainPanel.onParallelChain = [&](int c, double g, double p, bool m, double) { ++chainCalls; lastChain = c; lastGain = g; lastPan = p; lastMute = m; };
        chainPanel.onEffectChain = [&](int slot, int to) { ++moves; lastSlot = slot; lastTo = to; };
        check(chainPanel.parallelMenu().getNumItems() == 9, "a serial rack's menu offers series, 2 to 4 chains, a mid/side split, 2 to 4 band splits and the Patcher only");
        chainPanel.chooseParallel(2);
        check(rackCalls == 1 && lastChains == 2 && !lastOn, "choosing two chains asks for two chains, no selector");
        chainPanel.chooseParallel(10); chainPanel.chooseParallel(101); chainPanel.chooseParallel(20);
        check(rackCalls == 1 && chainCalls == 0 && moves == 0, "chain choices do nothing while the rack is serial");

        // REQ-27: the same menu puts the selected FX and those after it behind the fader.
        int postCount = -1;
        chainPanel.onPostFader = [&](int count) { postCount = count; };
        auto* row = combos(chainPanel)[1];
        row->setSelectedId(3, juce::dontSendNotification);
        chainPanel.chooseParallel(30);
        check(postCount == 2, "FX 2 and after go after the fader");
        rack.postFader = 2;
        chainPanel.refresh({"Track 1"}, rack, known);
        const auto postRows = slotTexts(*combos(chainPanel)[1]);
        check(postRows[1] == "FX 1: Dry" && postRows[2] == "FX 2 (post-fader): Saturator" && postRows[3] == "FX 3 (post-fader): High pass",
              "post-fader rows say so: " + postRows.joinIntoString("|"));
        chainPanel.chooseParallel(31);
        check(postCount == 0, "and they can all go back before the fader");
        rack.postFader = 0;

        rack.parallel.chains = 2; rack.effects[1].chain = 1; rack.effects[2].chain = 1;
        chainPanel.refresh({"Track 1"}, rack, known);
        const auto rows = slotTexts(*combos(chainPanel)[1]);
        check(rows[1] == "FX 1 [A]: Dry" && rows[2] == "FX 2 [B]: Saturator" && rows[3] == "FX 3 [B]: High pass", "each FX row shows its chain: " + rows.joinIntoString("|"));
        check(chainPanel.parallelMenu().getNumItems() > 4, "a parallel rack's menu adds the selector, moves and each chain");
        chainPanel.chooseParallel(1);
        check(rackCalls == 2 && lastChains == 0, "choosing series turns the chains off");
        chainPanel.chooseParallel(3);
        check(lastChains == 3, "choosing three chains asks for three");
        chainPanel.chooseParallel(10);
        check(lastChains == 2 && lastOn && lastSel == 0.0, "the selector switches on at 0%");
        chainPanel.chooseParallel(13);
        check(lastChains == 2 && lastOn && lastSel == 0.5, "a selector position is 0.25 steps");
        auto* list = combos(chainPanel)[1];
        list->setSelectedId(3, juce::dontSendNotification); list->onChange();   // FX 2
        chainPanel.chooseParallel(20);
        check(moves == 1 && lastSlot == 1 && lastTo == 0, "moving the selected FX to chain A names its slot and chain");
        list->setSelectedId(1, juce::dontSendNotification); list->onChange();   // the instrument
        chainPanel.chooseParallel(21);
        check(moves == 1, "an instrument row cannot be moved to a chain");
        chainPanel.chooseParallel(100 + 3);   // chain A level 0 dB
        check(chainCalls == 1 && lastChain == 0 && std::abs(lastGain - 1.0) < 1e-9 && lastPan == 0.0 && !lastMute, "a level choice keeps the pan and mute");
        chainPanel.chooseParallel(200 + 6);   // chain B +12 dB
        check(lastChain == 1 && std::abs(lastGain - std::pow(10.0, 12.0 / 20.0)) < 1e-9, "chain B's level is +12 dB");
        chainPanel.chooseParallel(200 + 14);  // chain B right
        check(lastChain == 1 && lastPan == 1.0 && !lastMute, "chain B's pan is right");
        chainPanel.chooseParallel(200 + 20);
        check(lastChain == 1 && lastMute, "a mute choice mutes the chain");
        chainPanel.chooseParallel(300 + 3);
        check(chainCalls == 4, "a chain the rack does not have is ignored");
    }
    {
        // T2-03: the mastering chain is offered on Master FX only, and its button asks the host for it.
        PluginPanel masterPanel; masterPanel.setSize(900, 500);
        juce::KnownPluginList known; int asked = 0;
        masterPanel.onMasteringChain = [&] { ++asked; };
        masterPanel.refresh({"Track 1", "Track 2"}, {}, known);
        auto* chain = button(masterPanel, "Add mastering chain");
        auto* destination = combos(masterPanel)[0];
        check(chain != nullptr && !chain->isVisible() && &masterPanel.masteringChainButton() == chain, "a track's rack does not offer the mastering chain");
        // RACK-01: every rack offers its FX rack preset menu, beside the macros.
        int presetMenus = 0;
        masterPanel.onRackPreset = [&] { ++presetMenus; };
        auto* rackPreset = button(masterPanel, "Rack preset...");
        check(rackPreset != nullptr && rackPreset->isVisible() && rackPreset->getWidth() > 0 && &masterPanel.rackPresetButton() == rackPreset
              && rackPreset->getRight() <= masterPanel.getWidth() && !rackPreset->getBounds().intersects(masterPanel.macroKnob(alien::rackMacroCount - 1).getBounds()),
              "a track's rack offers its FX rack preset menu beside the macros");
        if (rackPreset != nullptr) rackPreset->onClick();
        check(presetMenus == 1, "the button asks for the preset menu once");
        destination->setSelectedId(maxSessionTracks + 1, juce::dontSendNotification); destination->onChange();
        check(masterPanel.stage() == RackStage::master && chain != nullptr && chain->isVisible() && chain->getWidth() > 0, "Master FX offers the mastering chain");
        if (chain != nullptr) chain->onClick();
        check(asked == 1, "the button asks for the chain once");
        masterPanel.refresh({"Track 1", "Track 2"}, {}, known);
        check(chain != nullptr && chain->isVisible(), "a refresh keeps it on Master FX");
        // The assistant's target (T2-03): one entry per target, the default first, shown beside the assistant.
        auto* chooser = combos(masterPanel)[3];
        check(chooser->getName() == "Mastering target" && chooser->isVisible() && chooser->getWidth() > 0
              && chooser->getNumItems() == static_cast<int>(alien::mastering::targets.size()) + 2 && masterPanel.masteringAnalysisTarget().lufs == -14.0
              && chooser->getItemText(0).contains("-14 LUFS"), "Master FX offers the assistant's targets, the balanced one first");
        chooser->setSelectedId(3, juce::dontSendNotification);
        check(masterPanel.masteringAnalysisTarget().lufs == -10.0, "the chosen target is what the assistant uses");
        // How hard the assistant pushes and how its compressor behaves; today's behaviour first chosen.
        {
            auto* strength = combos(masterPanel)[4]; auto* character = combos(masterPanel)[5];
            check(strength->getName() == "Assistant strength" && strength->isVisible() && strength->getWidth() > 0 && strength->getNumItems() == 3
                  && masterPanel.assistantStrength().maxEqDb == 2.0, "Master FX offers the assistant's strength, Normal chosen");
            check(character->getName() == "Compressor character" && character->isVisible() && character->getWidth() > 0 && character->getNumItems() == 3
                  && juce::String(masterPanel.assistantCharacter().name) == "Gentle", "and the compressor's character, Gentle chosen");
            strength->setSelectedId(3, juce::dontSendNotification); character->setSelectedId(3, juce::dontSendNotification);
            check(masterPanel.assistantStrength().maxEqDb == 3.0 && juce::String(masterPanel.assistantCharacter().name) == "Punch", "the choices are what the assistant uses");
            masterPanel.setSize(820, masterPanel.getHeight());
            check(strength->getRight() <= masterPanel.getWidth() && character->getRight() <= masterPanel.getWidth(), "both fit in a narrow window");
        }
        {   // T2-03: the panel shows the project's settings and reports each change.
            std::vector<alien::mastering::Settings> changes;
            masterPanel.onMasteringSettingsChanged = [&](const alien::mastering::Settings& s) { changes.push_back(s); };
            alien::mastering::Settings saved;
            saved.target = alien::mastering::Settings::customTarget; saved.customLufs = -12.5; saved.strength = 0; saved.character = 1;
            masterPanel.setMasteringSettings(saved);
            check(changes.empty() && masterPanel.masteringAnalysisTarget().lufs == -12.5 && masterPanel.assistantStrength().maxEqDb == 1.0
                  && juce::String(masterPanel.assistantCharacter().name) == "Transparent", "the project's settings are shown, and showing them changes nothing");
            combos(masterPanel)[4]->setSelectedId(3, juce::sendNotificationSync);
            check(changes.size() == 1 && changes.back().strength == 2 && changes.back().customLufs == -12.5, "a choice reports the settings with that change");
            saved.target = alien::mastering::Settings::referenceTrackTarget;
            masterPanel.setMasteringSettings(saved);
            check(masterPanel.masteringAnalysisTarget().lufs == -14.0, "Match the reference track waits for the reference");
            masterPanel.setReferenceTarget(alien::mastering::referenceTarget(-8.0, {0.0, 0.0, 0.0, 0.0}));
            check(masterPanel.masteringAnalysisTarget().lufs == -8.0, "and is chosen again once it has been read");
            masterPanel.setReferenceTarget(std::nullopt);
            masterPanel.onMasteringSettingsChanged = {};
            masterPanel.setMasteringSettings({});
        }
        // Compare without FX (T2-03): on Master FX, a toggle that reports its state and shows the level change.
        {
            auto& compare = masterPanel.compareMasterButton();
            bool comparing = false; masterPanel.onCompareMaster = [&](bool on) { comparing = on; };
            check(compare.isVisible() && compare.getWidth() > 0 && compare.getButtonText() == "Compare without FX", "Master FX offers Compare without FX");
            compare.triggerClick(); juce::MessageManager::getInstance()->runDispatchLoopUntil(20);
            check(comparing && compare.getToggleState(), "clicking it compares");
            masterPanel.setCompareMaster(true, -4.5f);
            check(compare.getButtonText() == "Comparing (-4.5 dB)", "and it shows the level change: " + compare.getButtonText());
            masterPanel.setCompareMaster(false, 0.0f);
            check(!compare.getToggleState() && compare.getButtonText() == "Compare without FX", "and its end");
        }
        // Match the reference track (T2-03): offered only while a reference is loaded; it is the reference's loudness and balance.
        constexpr int matchId = PluginPanel::referenceMasteringTargetId;
        check(!chooser->isItemEnabled(matchId), "without a reference, its loudness and balance cannot be chosen");
        masterPanel.setReferenceTarget(alien::mastering::referenceTarget(-8.5, {4.0, 2.0, 0.0, -6.0}));
        check(chooser->isItemEnabled(matchId), "with one, they can");
        chooser->setSelectedId(matchId);
        const auto matched = masterPanel.masteringAnalysisTarget();
        check(matched.lufs == -8.5 && matched.balance()[0] == 4.0 && matched.balance()[3] == -6.0 && juce::String(matched.name) == "Match the reference track",
              "choosing it gives the assistant the reference's own loudness and balance");
        masterPanel.setReferenceTarget(std::nullopt);
        check(!chooser->isItemEnabled(matchId) && chooser->getSelectedId() == 1 && masterPanel.masteringAnalysisTarget().lufs == -14.0,
              "removing the reference falls back to the first target");
        destination->setSelectedId(maxSessionTracks + 2, juce::dontSendNotification); destination->onChange();
        check(chain != nullptr && !chain->isVisible() && !chooser->isVisible() && !masterPanel.compareMasterButton().isVisible(), "a return's rack does not offer it");
    }
    PluginPanel panel; panel.setSize(900, 400);
    auto boxes = combos(panel);
    check(boxes.size() == 6 && !boxes[3]->isVisible() && !boxes[4]->isVisible() && !boxes[5]->isVisible(),
          "the panel has a destination, a slot and a live MIDI chooser beside its plugin browser, and hidden mastering choosers");
    auto& slot = *boxes[1];
    const juce::StringArray tracks{"Track 1", "Track 2"};
    int liveRoute=-99;
    panel.onLiveInput=[&](int value){liveRoute=value;};
    panel.refreshLiveInput(tracks,1);
    check(boxes[2]->getSelectedId()==3 && liveRoute==-99,"route refresh is silent and preserves track");
    boxes[2]->setSelectedId(2,juce::dontSendNotification); boxes[2]->onChange();
    check(liveRoute==0,"live input selects track zero");
    boxes[2]->setSelectedId(1,juce::dontSendNotification); boxes[2]->onChange();
    check(liveRoute==-1,"live input returns to standalone synth");
    // Channel Rack instruments as live MIDI destinations (T1-09).
    int liveRack=-99;
    panel.onLiveRackInput=[&](int channel){liveRack=channel;};
    panel.refreshLiveInput(tracks,0,{{0,"Keys"},{3,"Pad"}},3);
    check(boxes[2]->getNumItems()==5 && boxes[2]->getItemText(4)=="Live MIDI: Channel Rack 4: Pad","rack instruments are listed after the tracks");
    check(boxes[2]->getSelectedId()==PluginPanel::liveRackBase+3 && liveRack==-99,"the chosen rack instrument is shown, silently");
    boxes[2]->setSelectedId(PluginPanel::liveRackBase,juce::dontSendNotification); boxes[2]->onChange();
    check(liveRack==0 && liveRoute==-1,"choosing a rack instrument reports its channel, not a track");
    panel.refreshLiveInput(tracks,1,{{0,"Keys"}},3);
    check(boxes[2]->getSelectedId()==3,"a rack choice that is no longer listed shows the track route");
    PluginRackState rack; rack.instrument = vst3("Big Synth"); rack.effects = {vst3("Verb"), vst3("Comp", true), vst3("Delay")};
    juce::KnownPluginList list;

    // Slot labels carry the health note.
    std::vector<std::pair<int, int>> asked;
    panel.health = [&](int where, int index) -> juce::String {
        asked.push_back({where, index});
        if (index == -1) return "NOT LOADED - blocked by the safety check";
        if (index == 0) return "FAILED - switched off";
        if (index == 2) return "editor crashed";
        return {};
    };
    panel.refresh(tracks, rack, list);
    auto texts = slotTexts(slot);
    check(texts.size() == 4, "one row for the instrument and one for each effect (" + juce::String(texts.size()) + ")");
    check(texts[0] == "Instrument: Big Synth  [NOT LOADED - blocked by the safety check]", "a plugin that was not loaded says so and why: " + texts[0]);
    check(texts[1] == "FX 1: Verb  [FAILED - switched off]", "a failed plugin says so: " + texts[1]);
    check(texts[2] == "FX 2: Comp [bypassed]", "a healthy plugin has no note: " + texts[2]);
    check(texts[3] == "FX 3: Delay  [editor crashed]", "an editor failure is shown: " + texts[3]);
    check(std::find(asked.begin(), asked.end(), std::make_pair(0, -1)) != asked.end() && std::find(asked.begin(), asked.end(), std::make_pair(0, 2)) != asked.end(),
          "the panel asks about the selected destination and each slot, instrument as -1");
    // Master FX has effects only, and its health is asked for under the master index.
    asked.clear();
    panel.refresh(tracks, rack, list);
    boxes[0]->setSelectedId(maxSessionTracks + 1, juce::dontSendNotification);
    panel.refresh(tracks, rack, list);
    texts = slotTexts(slot);
    check(texts.size() == 3 && texts[0].startsWith("FX 1:"), "Master FX has no instrument row");
    check(std::find(asked.begin(), asked.end(), std::make_pair(maxSessionTracks, 0)) != asked.end(), "and is asked about under the master index");
    boxes[0]->setSelectedId(1, juce::dontSendNotification);
    // No health callback: labels are plain.
    panel.health = nullptr; panel.refresh(tracks, rack, list);
    check(slotTexts(slot)[1] == "FX 1: Verb", "without a health source the labels are unchanged");

    // The slot buttons report what is selected; failures do not stop the buttons working.
    std::vector<std::pair<int, int>> actions;
    panel.onAction = [&](int op, int index) { actions.push_back({op, index}); };
    slot.setSelectedId(3, juce::dontSendNotification);            // FX 2
    for (const auto* name : {"Open editor", "Bypass / enable", "Remove", "Move FX up", "Move FX down"}) { auto* b = button(panel, name); check(b != nullptr, juce::String("button exists: ") + name); if (b && b->onClick) b->onClick(); }
    check(actions.size() == 5 && actions[0] == std::make_pair(0, 1) && actions[1] == std::make_pair(1, 1) && actions[2] == std::make_pair(2, 1) && actions[3] == std::make_pair(3, 1) && actions[4] == std::make_pair(4, 1),
          "Open editor, Bypass, Remove, Up and Down each report the selected slot");

    // Scanning: Scan is disabled, Cancel appears and works.
    auto* scanButton = button(panel, "Scan plugins..."); auto* cancelButton = button(panel, "Cancel scan");
    check(scanButton && cancelButton && scanButton->isEnabled() && !cancelButton->isVisible() && !panel.isScanning(), "before a scan: Scan is available and Cancel is hidden");
    int cancels = 0; panel.onCancelScan = [&] { ++cancels; };
    panel.setScanning(true);
    check(panel.isScanning() && !scanButton->isEnabled() && cancelButton->isVisible(), "during a scan: Scan is disabled and Cancel is shown");
    cancelButton->onClick();
    check(cancels == 1, "Cancel asks for the scan to stop");
    panel.setScanning(false);
    check(!panel.isScanning() && scanButton->isEnabled() && !cancelButton->isVisible(), "after the scan the panel goes back");
    check(cancelButton->getBounds().getWidth() > 0 && cancelButton->getRight() <= panel.getWidth(), "the Cancel button has room beside Scan");

    // Scan menu commands reach the owner, and the preflight toggle flips.
    std::vector<ScanCommand> received; panel.onScanCommand = [&](ScanCommand c) { received.push_back(c); };
    const ScanCommand all[] = {ScanCommand::standardFolders, ScanCommand::folder, ScanCommand::singleFile, ScanCommand::retryFailed, ScanCommand::rescanAll, ScanCommand::openScanLog, ScanCommand::openProblemLog, ScanCommand::recheckBlocked};
    for (auto c : all) panel.perform(c);
    check(received.size() == 8 && received[0] == ScanCommand::standardFolders && received[7] == ScanCommand::recheckBlocked, "every command is passed on");
    check(panel.preflightIsEnabled(), "the safety check starts switched on");
    panel.perform(ScanCommand::togglePreflight);
    check(!panel.preflightIsEnabled() && received.back() == ScanCommand::togglePreflight, "the toggle switches it off and tells the owner");
    panel.perform(ScanCommand::togglePreflight);
    check(panel.preflightIsEnabled(), "and back on");
    panel.setPreflightEnabled(false); check(!panel.preflightIsEnabled(), "the owner can set it too");

    slotMixChecks();
    browserTests();
    fxDockTests();
    if (failures != 0) { std::cerr << failures << " check(s) failed\n"; return 1; }
    std::cout << "PASS: the Plugins panel shows slot problems, scan progress, commands and its plugin browser\n";
    return 0;
}
