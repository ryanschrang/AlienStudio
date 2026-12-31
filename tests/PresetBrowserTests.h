#pragma once
#include "PresetBrowser.h"
#include "TypingPianoRouter.h"
#include <set>

static void presetBrowserChecks() {
    alien::PresetBrowser browser; browser.setSize(500, 220);
    juce::TextEditor* search = nullptr; juce::ListBox* list = nullptr;
    juce::Button* audition = nullptr; juce::Button* stop = nullptr; juce::Button* apply = nullptr;
    for (auto* child : browser.getChildren()) {
        if (child->getName() == "Factory preset search") search = dynamic_cast<juce::TextEditor*>(child);
        if (child->getName() == "Factory preset results") list = dynamic_cast<juce::ListBox*>(child);
        if (child->getName() == "Audition factory preset") audition = dynamic_cast<juce::Button*>(child);
        if (child->getName() == "Stop preset audition") stop = dynamic_cast<juce::Button*>(child);
        if (child->getName() == "Use factory preset") apply = dynamic_cast<juce::Button*>(child);
    }
    require(search && list && audition && stop && apply, "browser exposes searchable list and explicit audition/stop/apply controls");
    int previewed = -1, applied = -1, stops = 0, applies = 0;
    browser.onAudition = [&](int id) { previewed = id; };
    browser.onApply = [&](int id) { applied = id; ++applies; browser.setCurrentPreset(id); };
    browser.onStop = [&] { ++stops; };
    const auto query = [&](const char* text) { search->setText(text, false); search->onTextChange(); };
    require(browser.resultCount() == alien::presetCount && browser.selectedPreset() == 0 && !apply->isEnabled(), "factory list starts complete without reapplying current preset");
    query("  BaSS   square  ");
    require(browser.resultCount() == 1 && browser.selectedPreset() == 1, "case-insensitive multi-term search matches name and sound type with stable preset identity");
    clickButton(*audition); require(previewed == 1 && applied == -1 && applies == 0, "audition does not apply a preset");
    search->onReturnKey(); require(previewed == 1 && applies == 0, "search Return auditions rather than mutating the project");
    clickButton(*apply); require(applied == 1 && applies == 1 && !apply->isEnabled(), "Use preset explicitly applies once and identifies the current sound");
    query("pad"); require(browser.resultCount() == 9, "category tags find soft pad, strings, the wavetable sweep pad, the additive glass pad, the MPE breath and morph pads, and the PWM, unison and trance gate pads");
    list->selectRow(1); require(browser.selectedPreset() == 6, "filtered row resolves original factory index");
    browser.setApplyEnabled(false); require(!apply->isEnabled() && audition->isEnabled(), "busy state blocks applying while independent preview remains available");
    browser.setApplyEnabled(true); clickButton(*apply); require(applied == 6 && applies == 2, "apply uses filtered factory identity");
    const auto previousStops = stops; query("nothing matches this");
    require(browser.resultCount() == 0 && browser.selectedPreset() == -1 && !apply->isEnabled() && !audition->isEnabled() && stops > previousStops,
        "empty search stops preview and disables actions instead of using a stale row");
    query(""); require(browser.resultCount() == alien::presetCount, "clearing search restores complete list");
    clickButton(*stop); search->onEscapeKey(); require(stops > previousStops + 1, "Stop and Escape cancel preview");
    for (int width : {360, 500, 800}) {
        browser.setSize(width, 200);
        for (auto* child : browser.getChildren()) require(browser.getLocalBounds().contains(child->getBounds()), "browser controls fit compact and wide sizes");
    }
    juce::Component root; root.setSize(600, 300); root.addAndMakeVisible(browser); root.addToDesktop(0); root.setVisible(true);
    juce::MidiKeyboardState notes; std::set<int> held;
    {
        TypingPianoRouter router(root, notes, [&](int key) { return held.count(key) != 0; });
        root.getPeer()->handleFocusGain(); search->grabKeyboardFocus();
        juce::MessageManager::getInstance()->runDispatchLoopUntil(20);
        held.insert('A'); root.getPeer()->handleKeyPress(juce::KeyPress('a', {}, 'a'));
        require(search->getText().containsIgnoreCase("a") && !notes.isNoteOn(2, 60), "typing into preset search enters text without playing the typing piano");
        held.clear(); root.getPeer()->handleKeyUpOrDown(false);
    }
    root.removeChildComponent(&browser); root.removeFromDesktop();
    // INST-06 / INST-05: Settings... offers the live synth's drum or string settings for its current sound.
    {
        juce::Button* settings = nullptr;
        for (auto* child : browser.getChildren()) if (child->getName() == "Live synth sound settings") settings = dynamic_cast<juce::Button*>(child);
        require(settings != nullptr, "the browser has a sound settings button");
        std::vector<std::pair<int, juce::String>> items; std::vector<juce::String> headings; std::function<void(int)> chosen;
        browser.menuLauncher = [&](juce::PopupMenu menu, std::function<void(int)> done) {
            items.clear(); headings.clear();
            juce::PopupMenu::MenuItemIterator it(menu, true);
            while (it.next()) {
                const auto& item = it.getItem();
                if (item.subMenu != nullptr) headings.push_back(item.text);
                else if (item.itemID != 0 && item.isEnabled) items.emplace_back(item.itemID, item.text);
            }
            chosen = std::move(done);
        };
        const auto idOf = [&](const juce::String& text) { for (const auto& [id, t] : items) if (t == text) return id; return 0; };
        const auto has = [&](const juce::String& text) { return std::find(headings.begin(), headings.end(), text) != headings.end(); };
        alien::DrumSettings drum; alien::StringSettings strings; int drumCalls = 0, stringCalls = 0;
        browser.onDrumSettings = [&](const alien::DrumSettings& d) { drum = d; ++drumCalls; };
        browser.onStringSettings = [&](const alien::StringSettings& s) { strings = s; ++stringCalls; };
        browser.setCurrentPreset(9);   // Organ
        require(!settings->isEnabled(), "a sound that is not a drum or a string has no settings");
        browser.setCurrentPreset(22);  // Drum Kick
        require(settings->isEnabled(), "a drum sound has settings");
        clickButton(*settings);
        require(has("Tune") && idOf("+7 semitones") != 0, "the drum settings are offered");
        chosen(idOf("+7 semitones"));
        require(drumCalls == 1 && drum.tune == 7.0f && stringCalls == 0, "a choice reports the new drum settings");
        browser.setSoundSettings(drum, {});
        clickButton(*settings);
        require(idOf("Reset to the preset") != 0, "changed settings can be reset");
        chosen(0);
        require(drumCalls == 1, "dismissing the menu changes nothing");
        browser.setCurrentPreset(35);  // Bowed Cello
        clickButton(*settings);
        require(has("Bow pressure") && idOf("+0.30") != 0, "a bowed string offers its bow");
        chosen(idOf("+0.30"));
        require(stringCalls == 1 && strings.brightness == 0.3f, "a choice reports the new string settings");
        browser.setApplyEnabled(false);
        require(!settings->isEnabled(), "a busy project blocks sound settings");
        browser.setApplyEnabled(true);
        browser.menuLauncher = {}; browser.onDrumSettings = {}; browser.onStringSettings = {};
    }
    const auto patchFile = juce::File::getSpecialLocation(juce::File::tempDirectory)
        .getNonexistentChildFile("alien-synth-preset-test", ".json", false);
    alien::user_synth::Preset custom{"Saved test saw", 0, alien::presets[0]};
    custom.patch.cutoff = 725;
    custom.patch.attack = 0.234;
    require(alien::user_synth::save(patchFile, {custom}), "writes a named patch");
    const auto reopened = alien::user_synth::load(patchFile);
    require(reopened && reopened->size() == 1 && reopened->front().patch.attack == custom.patch.attack,
            "loads exact editable values with the original factory waveform");
    alien::user_synth::Preset wavetable{"User sweep", 15, alien::presets[15]};
    wavetable.patch.wtSweep = -0.375;
    wavetable.patch.wtTime = 1.725;
    require(alien::user_synth::save(patchFile, {custom, wavetable}), "writes engine-specific controls");
    const auto withSweep = alien::user_synth::load(patchFile);
    require(withSweep && withSweep->size() == 2 && withSweep->back().patch.wtSweep == wavetable.patch.wtSweep
            && withSweep->back().patch.wtTime == wavetable.patch.wtTime, "round trips the wavetable sweep");
    auto legacy = juce::JSON::parse(patchFile);
    auto* legacyFields = legacy.getArray()->getReference(1).getDynamicObject();
    for (std::size_t i = alien::user_synth::requiredControlCount; i < alien::user_synth::controls.size(); ++i)
        legacyFields->removeProperty(alien::user_synth::controls[i].key);
    require(patchFile.replaceWithText(juce::JSON::toString(legacy)), "writes legacy preset fixture");
    const auto oldPresets = alien::user_synth::load(patchFile);
    require(oldPresets && oldPresets->size() == 2 && oldPresets->back().patch.wtSweep == alien::presets[15].wtSweep
            && oldPresets->back().patch.wtTime == alien::presets[15].wtTime, "older patches inherit missing controls");
    {   // INST-04: an additive patch's eight harmonic levels are editable, saved and loaded.
        alien::user_synth::Preset organ{"User organ", 28, alien::presets[28]};
        organ.patch.addLevels = {1.0f, 0.0f, 0.625f, 0.0f, 0.25f, 0.0f, 0.0f, 0.125f};
        require(alien::user_synth::save(patchFile, {custom, organ}), "writes an additive patch");
        const auto both = alien::user_synth::load(patchFile);
        require(both && both->size() == 2 && both->back().patch.addLevels == organ.patch.addLevels, "round trips the harmonic levels");
        auto fixture = juce::JSON::parse(patchFile);
        require(!fixture.getArray()->getReference(0).hasProperty(alien::user_synth::levelsKey) && fixture.getArray()->getReference(1).hasProperty(alien::user_synth::levelsKey),
                "only additive patches carry levels");
        auto* organFields = fixture.getArray()->getReference(1).getDynamicObject();
        organFields->removeProperty(alien::user_synth::levelsKey);
        require(patchFile.replaceWithText(juce::JSON::toString(fixture)), "writes a file without levels");
        const auto inherited = alien::user_synth::load(patchFile);
        require(inherited && inherited->back().patch.addLevels == alien::presets[28].addLevels, "a patch without levels keeps the factory ones");
        juce::Array<juce::var> seven, tooLoud;
        for (int i = 0; i < 7; ++i) seven.add(0.5);
        for (int i = 0; i < 8; ++i) tooLoud.add(i == 3 ? 2.0 : 0.5);
        organFields->setProperty(alien::user_synth::levelsKey, seven);
        require(patchFile.replaceWithText(juce::JSON::toString(fixture)) && !alien::user_synth::load(patchFile), "seven levels are refused");
        organFields->setProperty(alien::user_synth::levelsKey, tooLoud);
        require(patchFile.replaceWithText(juce::JSON::toString(fixture)) && !alien::user_synth::load(patchFile), "a level over 1 is refused");
        const auto var = alien::user_synth::toVar(28, organ.patch);
        const auto back = alien::user_synth::fromVar(var);
        require(back && back->patch.addLevels == organ.patch.addLevels && !alien::user_synth::sameEditable(organ.patch, alien::presets[28]), "project JSON carries the levels, and they count as an edit");
        // The editor shows a drawbar per harmonic for an additive patch and none for a saw.
        const auto slider = [](alien::SynthPatchEditor& editor, const juce::String& name) -> juce::Slider* {
            for (auto* child : editor.getChildren()) if (auto* s = dynamic_cast<juce::Slider*>(child); s && s->getName() == name) return s;
            return nullptr;
        };
        alien::Patch heard{}; bool retriggered = false; alien::user_synth::Preset saved;
        alien::SynthPatchEditor editor(organ, [&](alien::Patch patch, bool retrigger) { heard = patch; retriggered = retrigger; },
                                       [&](alien::user_synth::Preset preset) { saved = std::move(preset); return true; }, {});
        auto* second = slider(editor, "Harmonic 2 level");
        require(second != nullptr && slider(editor, "Harmonic 8 level") != nullptr && std::abs(slider(editor, "Harmonic 3 level")->getValue() - 0.625) < 1e-9, "a slider per harmonic, at the patch's levels");
        if (second) second->setValue(0.5, juce::sendNotificationSync);
        require(heard.addLevels[1] == 0.5f && retriggered, "moving a drawbar auditions the new levels");
        for (auto* child : editor.getChildren())
            if (auto* button = dynamic_cast<juce::Button*>(child); button && button->getButtonText() == "Save preset") clickButton(*button);
        require(saved.name == "User organ" && saved.patch.addLevels[1] == 0.5f, "Save keeps the edited levels");
        alien::SynthPatchEditor sawEditor(custom, {}, {}, {});
        require(slider(sawEditor, "Harmonic 1 level") == nullptr, "a saw has no harmonic sliders");
        require(alien::user_synth::save(patchFile, {custom, wavetable}), "restores the fixture for the browser checks");
    }
    {   // INST-04: an operator FM patch's routing and each operator are editable, auditioned and saved.
        int base = 0;
        while (alien::presets[static_cast<std::size_t>(base)].waveform != alien::Waveform::operators) ++base;
        alien::user_synth::Preset tines{"User tines", base, alien::presets[static_cast<std::size_t>(base)]};
        tines.patch.fmAlgorithm = 10;
        tines.patch.fmOps[2] = {3.0, 5.0, 0.5, 0.25, 0.75, 0.5, 1.25};
        require(alien::user_synth::save(patchFile, {tines}), "writes an operator patch");
        const auto loaded = alien::user_synth::load(patchFile);
        require(loaded && loaded->front().patch.fmOps == tines.patch.fmOps && loaded->front().patch.fmAlgorithm == 10, "round trips the operators");
        auto other = tines.patch; other.fmOps[5].release += 0.5;
        require(!alien::user_synth::sameEditable(other, tines.patch), "an operator change is an edit");
        alien::Patch heard{}; alien::user_synth::Preset kept;
        alien::SynthPatchEditor editor(tines, [&](alien::Patch patch, bool) { heard = patch; },
                                       [&](alien::user_synth::Preset preset) { kept = std::move(preset); return true; }, {});
        const auto named = [&](const juce::String& name) -> juce::Component* {
            for (auto* child : editor.getChildren()) if (child->getName() == name) return child;
            return nullptr;
        };
        auto* operatorBox = dynamic_cast<juce::ComboBox*>(named("FM operator"));
        auto* routing = dynamic_cast<juce::ComboBox*>(named("Routing"));
        auto* ratio = dynamic_cast<juce::Slider*>(named("Operator ratio"));
        auto* level = dynamic_cast<juce::Slider*>(named("Operator level"));
        require(operatorBox && routing && ratio && level && operatorBox->getNumItems() == 6 && named("Operator release (s)"),
                "an operator patch shows the routing and the operator controls");
        operatorBox->setSelectedId(3, juce::sendNotificationSync);
        require(std::abs(ratio->getValue() - 3.0) < 1e-9 && std::abs(level->getValue() - 0.5) < 1e-9, "shows the chosen operator");
        level->setValue(0.875, juce::sendNotificationSync);
        require(heard.fmOps[2].level == 0.875 && heard.fmOps[0].level == tines.patch.fmOps[0].level, "edits only that operator");
        operatorBox->setSelectedId(6, juce::sendNotificationSync);
        routing->setSelectedId(1, juce::sendNotificationSync);
        require(heard.fmAlgorithm == 0 && operatorBox->getNumItems() == 4 && operatorBox->getSelectedId() == 4,
                "a 4-operator routing offers four operators");
        for (auto* child : editor.getChildren())
            if (auto* button = dynamic_cast<juce::Button*>(child); button && button->getButtonText() == "Save preset") clickButton(*button);
        require(kept.patch.fmOps[2].level == 0.875 && kept.patch.fmAlgorithm == 0, "Save keeps the operators");
        require(alien::user_synth::save(patchFile, {custom, wavetable}), "restores the fixture for the browser checks");
    }
    {   // INST-04: a two-operator FM patch's ratio, index and decay are editable, auditioned, saved and loaded; other patches show none.
        int fmBase = 0;
        while (alien::presets[static_cast<std::size_t>(fmBase)].waveform != alien::Waveform::fm) ++fmBase;
        alien::user_synth::Preset bell{"User bell", fmBase, alien::presets[static_cast<std::size_t>(fmBase)]};
        bell.patch.fmRatio = 3.5; bell.patch.fmIndex = 7.25; bell.patch.fmDecay = 1.5;
        alien::user_synth::Preset saw{"Saw", 0, alien::presets[0]};
        require(alien::user_synth::save(patchFile, {saw, bell}), "writes an FM patch");
        const auto both = alien::user_synth::load(patchFile);
        require(both && both->size() == 2 && both->back().patch.fmRatio == 3.5 && both->back().patch.fmIndex == 7.25 && both->back().patch.fmDecay == 1.5,
                "round trips the FM ratio, index and decay");
        const auto var = alien::user_synth::toVar(fmBase, bell.patch);
        const auto back = alien::user_synth::fromVar(var);
        require(back && back->patch.fmIndex == 7.25 && !alien::user_synth::sameEditable(bell.patch, alien::presets[static_cast<std::size_t>(fmBase)]),
                "project JSON carries the FM settings, and they count as an edit");
        const auto slider = [](alien::SynthPatchEditor& editor, const juce::String& name) -> juce::Slider* {
            for (auto* child : editor.getChildren()) if (auto* s = dynamic_cast<juce::Slider*>(child); s && s->getName() == name) return s;
            return nullptr;
        };
        alien::Patch heard{}; bool retriggered = false; alien::user_synth::Preset savedBell;
        alien::SynthPatchEditor editor(bell, [&](alien::Patch patch, bool retrigger) { heard = patch; retriggered = retrigger; },
                                       [&](alien::user_synth::Preset preset) { savedBell = std::move(preset); return true; }, {});
        auto* ratio = slider(editor, "FM ratio");
        auto* index = slider(editor, "FM index");
        auto* decay = slider(editor, "FM decay (s)");
        require(ratio && index && decay && std::abs(ratio->getValue() - 3.5) < 1e-9 && std::abs(index->getValue() - 7.25) < 1e-9,
                "an FM patch shows ratio, index and decay at its values");
        if (index) index->setValue(12.0, juce::sendNotificationSync);
        require(heard.fmIndex == 12.0 && !retriggered, "moving the index auditions it");
        if (decay) decay->setValue(0.25, juce::sendNotificationSync);
        require(heard.fmDecay == 0.25 && retriggered, "moving the decay retriggers the audition note");
        for (auto* child : editor.getChildren())
            if (auto* button = dynamic_cast<juce::Button*>(child); button && button->getButtonText() == "Save preset") clickButton(*button);
        require(savedBell.name == "User bell" && savedBell.patch.fmIndex == 12.0 && savedBell.patch.fmDecay == 0.25 && savedBell.patch.fmRatio == 3.5, "Save keeps the edited FM settings");
        alien::SynthPatchEditor sawEditor(saw, {}, {}, {});
        require(slider(sawEditor, "FM ratio") == nullptr && slider(sawEditor, "FM index") == nullptr, "a saw has no FM sliders");
        require(alien::user_synth::save(patchFile, {custom, wavetable}), "restores the fixture for the browser checks");
    }
    {   // INST-05: a modal patch's struck material is editable, saved and loaded; other patches carry none.
        int modalBase = 0;
        while (alien::presets[static_cast<std::size_t>(modalBase)].waveform != alien::Waveform::modal) ++modalBase;
        alien::user_synth::Preset bar{"User bar", modalBase, alien::presets[static_cast<std::size_t>(modalBase)]};
        bar.patch.material = 2;   // Glass
        alien::user_synth::Preset saw{"Saw", 0, alien::presets[0]};
        require(alien::user_synth::save(patchFile, {saw, bar}), "writes a modal patch");
        const auto both = alien::user_synth::load(patchFile);
        require(both && both->size() == 2 && both->back().patch.material == 2, "round trips the material");
        auto fixture = juce::JSON::parse(patchFile);
        require(!fixture.getArray()->getReference(0).hasProperty("material") && fixture.getArray()->getReference(1).hasProperty("material"), "only modal patches carry a material");
        auto* barFields = fixture.getArray()->getReference(1).getDynamicObject();
        barFields->removeProperty("material");
        require(patchFile.replaceWithText(juce::JSON::toString(fixture)), "writes a file without a material");
        const auto inherited = alien::user_synth::load(patchFile);
        require(inherited && inherited->back().patch.material == alien::presets[static_cast<std::size_t>(modalBase)].material, "an older file keeps the factory material");
        barFields->setProperty("material", 4);
        require(patchFile.replaceWithText(juce::JSON::toString(fixture)) && !alien::user_synth::load(patchFile), "a material out of range is refused");
        barFields->setProperty("material", 1.5);
        require(patchFile.replaceWithText(juce::JSON::toString(fixture)) && !alien::user_synth::load(patchFile), "a fractional material is refused");
        const auto back = alien::user_synth::fromVar(alien::user_synth::toVar(modalBase, bar.patch));
        require(back && back->patch.material == 2 && !alien::user_synth::sameEditable(bar.patch, alien::presets[static_cast<std::size_t>(modalBase)]), "project JSON carries the material, and it counts as an edit");
        const auto comboBox = [](alien::SynthPatchEditor& editor, const juce::String& name) -> juce::ComboBox* {
            for (auto* child : editor.getChildren()) if (auto* c = dynamic_cast<juce::ComboBox*>(child); c && c->getName() == name) return c;
            return nullptr;
        };
        alien::Patch heard{}; bool retriggered = false; alien::user_synth::Preset saved;
        alien::SynthPatchEditor editor(bar, [&](alien::Patch patch, bool retrigger) { heard = patch; retriggered = retrigger; },
                                       [&](alien::user_synth::Preset preset) { saved = std::move(preset); return true; }, {});
        auto* material = comboBox(editor, "Material");
        require(material != nullptr && material->getNumItems() == alien::modal::materialCount && material->getSelectedId() == 3 && material->getItemText(0) == "Wooden bar" && material->getItemText(3) == "Membrane",
                "the editor offers the four materials, set to the patch's");
        if (material) material->setSelectedId(4, juce::sendNotificationSync);
        require(heard.material == 3 && retriggered, "choosing a material auditions it");
        for (auto* child : editor.getChildren())
            if (auto* button = dynamic_cast<juce::Button*>(child); button && button->getButtonText() == "Save preset") clickButton(*button);
        require(saved.name == "User bar" && saved.patch.material == 3, "Save keeps the chosen material");
        alien::SynthPatchEditor sawEditor(saw, {}, {}, {});
        require(comboBox(sawEditor, "Material") == nullptr, "a saw has no material choice");
        require(alien::user_synth::save(patchFile, {custom, wavetable}), "restores the fixture for the browser checks");
    }
    {   // PARITY-15: filter settings are saved once changed, and a patch without them writes none.
        alien::user_synth::Preset shaped{"Shaped", 0, alien::presets[0]};
        shaped.patch.resonance = 0.75; shaped.patch.filterEnv = 2.5; shaped.patch.filterRelease = 0.125;
        alien::user_synth::Preset untouched{"Plain", 0, alien::presets[0]};
        require(alien::user_synth::save(patchFile, {untouched, shaped}), "writes a filtered patch");
        const auto both = alien::user_synth::load(patchFile);
        require(both && both->size() == 2 && both->back().patch.resonance == 0.75 && both->back().patch.filterEnv == 2.5
                && both->back().patch.filterRelease == 0.125 && both->front().patch.filterEnv == 0.0, "round trips the filter settings");
        require(!alien::user_synth::toVar(0, untouched.patch).hasProperty("resonance")
                && alien::user_synth::toVar(0, shaped.patch).hasProperty("resonance")
                && !alien::user_synth::sameEditable(untouched.patch, shaped.patch), "only a changed filter is written, and it counts as an edit");
        require(alien::user_synth::save(patchFile, {custom, wavetable}), "restores the fixture for the browser checks");
    }
    {   // PARITY-15: the LFOs and matrix are edited in the synth editor, saved and loaded.
        alien::user_synth::Preset moving{"Moving", 0, alien::presets[0]};
        alien::Patch heard{}; alien::user_synth::Preset saved;
        alien::SynthPatchEditor editor(moving, [&](alien::Patch patch, bool) { heard = patch; },
                                       [&](alien::user_synth::Preset preset) { saved = std::move(preset); return true; }, {});
        const auto named = [&](const juce::String& name) -> juce::Component* {
            for (auto* child : editor.getChildren()) if (child->getName() == name) return child;
            return nullptr;
        };
        auto* source = dynamic_cast<juce::ComboBox*>(named("Mod 1 source"));
        auto* target = dynamic_cast<juce::ComboBox*>(named("Mod 1 target"));
        auto* amount = dynamic_cast<juce::Slider*>(named("Mod 1 amount"));
        require(source != nullptr && target != nullptr && amount != nullptr && named("LFO 1 shape") != nullptr && named("LFO 2 rate (Hz)") != nullptr,
                "the editor shows the LFOs and matrix");
        if (source && target && amount) {
            source->setSelectedId(2, juce::sendNotificationSync);
            target->setSelectedId(3, juce::sendNotificationSync);
            amount->setValue(0.5, juce::sendNotificationSync);
            require(heard.modSource1 == 1 && heard.modTarget1 == 2 && heard.modAmount1 == 0.5, "a matrix slot auditions");
            require(!source->getBounds().isEmpty() && !source->getBounds().intersects(target->getBounds())
                    && !target->getBounds().intersects(amount->getBounds()), "a matrix slot lies on one row");
        }
        for (auto* child : editor.getChildren())
            if (auto* button = dynamic_cast<juce::Button*>(child); button && button->getButtonText() == "Save preset") clickButton(*button);
        require(alien::user_synth::save(patchFile, {saved}), "writes a modulated patch");
        const auto loaded = alien::user_synth::load(patchFile);
        require(loaded && loaded->size() == 1 && loaded->front().patch.modSource1 == 1 && loaded->front().patch.modAmount1 == 0.5, "round trips the matrix");
        require(!alien::user_synth::toVar(0, alien::presets[0]).hasProperty("modSource1")
                && alien::user_synth::toVar(0, heard).hasProperty("modSource1"), "only a changed matrix is written");
        require(alien::user_synth::save(patchFile, {custom, wavetable}), "restores the fixture for the browser checks");
    }
    {   // INST-09: a patch's second layer (wave, pitch, detune, mix, pressure) is editable, saved and loaded.
        int layered = 0;
        while (alien::presets[static_cast<std::size_t>(layered)].layerWave == 0) ++layered;
        alien::user_synth::Preset wide{"User layer", layered, alien::presets[static_cast<std::size_t>(layered)]};
        wide.patch.layerWave = 3; wide.patch.layerSemitones = 7.5; wide.patch.layerDetune = -12.25; wide.patch.layerMix = 0.625; wide.patch.layerPressure = -0.5;
        alien::user_synth::Preset plain{"Plain", 0, alien::presets[0]};
        require(alien::user_synth::save(patchFile, {plain, wide}), "writes a layered patch");
        const auto both = alien::user_synth::load(patchFile);
        require(both && both->size() == 2 && both->back().patch.layerWave == 3 && both->back().patch.layerSemitones == 7.5 && both->back().patch.layerDetune == -12.25
                && both->back().patch.layerMix == 0.625 && both->back().patch.layerPressure == -0.5, "round trips the layer settings");
        auto fixture = juce::JSON::parse(patchFile);
        auto* wideFields = fixture.getArray()->getReference(1).getDynamicObject();
        for (const char* key : {"layerWave", "layerSemitones", "layerDetune", "layerMix", "layerPressure"}) wideFields->removeProperty(key);
        require(patchFile.replaceWithText(juce::JSON::toString(fixture)), "writes a file without layer settings");
        const auto inherited = alien::user_synth::load(patchFile);
        const auto& factory = alien::presets[static_cast<std::size_t>(layered)];
        require(inherited && inherited->back().patch.layerWave == factory.layerWave && inherited->back().patch.layerMix == factory.layerMix, "an older file keeps the factory layer");
        wideFields->setProperty("layerWave", 4);
        require(patchFile.replaceWithText(juce::JSON::toString(fixture)) && !alien::user_synth::load(patchFile), "a layer wave out of range is refused");
        wideFields->removeProperty("layerWave"); wideFields->setProperty("layerMix", 1.5);
        require(patchFile.replaceWithText(juce::JSON::toString(fixture)) && !alien::user_synth::load(patchFile), "a layer mix over 1 is refused");
        const auto back = alien::user_synth::fromVar(alien::user_synth::toVar(layered, wide.patch));
        require(back && back->patch.layerWave == 3 && back->patch.layerSemitones == 7.5 && !alien::user_synth::sameEditable(wide.patch, factory), "project JSON carries the layer, and it counts as an edit");
        const auto named = [](alien::SynthPatchEditor& editor, const juce::String& name) -> juce::Component* {
            for (auto* child : editor.getChildren()) if (child->getName() == name) return child;
            return nullptr;
        };
        alien::Patch heard{}; bool retriggered = false; alien::user_synth::Preset saved;
        alien::SynthPatchEditor editor(wide, [&](alien::Patch patch, bool retrigger) { heard = patch; retriggered = retrigger; },
                                       [&](alien::user_synth::Preset preset) { saved = std::move(preset); return true; }, {});
        auto* wave = dynamic_cast<juce::ComboBox*>(named(editor, "Layer wave"));
        auto* mix = dynamic_cast<juce::Slider*>(named(editor, "Layer mix"));
        require(wave != nullptr && mix != nullptr && dynamic_cast<juce::Slider*>(named(editor, "Layer pitch (semitones)")) != nullptr && dynamic_cast<juce::Slider*>(named(editor, "Layer detune (cents)")) != nullptr
                && dynamic_cast<juce::Slider*>(named(editor, "Layer pressure")) != nullptr, "the editor shows the layer wave, pitch, detune, mix and pressure");
        require(wave && mix && wave->getNumItems() == 4 && wave->getSelectedId() == 4 && wave->getItemText(0) == "Off" && std::abs(mix->getValue() - 0.625) < 1e-9, "set to the patch's layer");
        if (wave) wave->setSelectedId(2, juce::sendNotificationSync);
        require(heard.layerWave == 1 && retriggered, "choosing a layer wave auditions it");
        if (mix) mix->setValue(0.25, juce::sendNotificationSync);
        require(heard.layerMix == 0.25, "moving the layer mix auditions it");
        for (auto* child : editor.getChildren())
            if (auto* button = dynamic_cast<juce::Button*>(child); button && button->getButtonText() == "Save preset") clickButton(*button);
        require(saved.name == "User layer" && saved.patch.layerWave == 1 && saved.patch.layerMix == 0.25 && saved.patch.layerSemitones == 7.5, "Save keeps the edited layer");
        require(alien::user_synth::save(patchFile, {custom, wavetable}), "restores the fixture for the browser checks");
    }
    {   // INST-03 part 2: a user wavetable is saved with its patch, imported from a WAV file, drawn and played.
        namespace wt = alien::wavetable;
        wt::Harmonics shape{}; shape[0] = 1.0f; shape[2] = 0.5f; shape[wt::userHarmonics + 1] = 0.25f;
        const int slot = wt::userTables().add(shape, 2);
        alien::user_synth::Preset sweep{"User table", 15, alien::presets[15]};
        sweep.patch.wtUser = slot;
        require(slot != 0 && alien::user_synth::valid(sweep) && alien::user_synth::usesTable(sweep.patch), "a patch can use a user table");
        require(alien::user_synth::save(patchFile, {sweep}), "writes a user wavetable patch");
        auto fixture = juce::JSON::parse(patchFile);
        require(fixture.getArray()->getReference(0).hasProperty(alien::user_synth::tableKey), "the table is saved inside the patch");
        const auto loaded = alien::user_synth::load(patchFile);
        require(loaded && loaded->size() == 1 && loaded->front().patch.wtUser == slot, "the same table comes back on the same slot");
        require(!alien::user_synth::sameEditable(sweep.patch, alien::presets[15]), "a user table counts as an edit");
        const auto var = alien::user_synth::toVar(15, sweep.patch);
        const auto back = alien::user_synth::fromVar(var);
        require(back && back->patch.wtUser == slot, "project JSON carries the table");
        alien::user_synth::Preset plain{"Plain", 15, alien::presets[15]};
        require(!alien::user_synth::toVar(15, plain.patch).hasProperty(alien::user_synth::tableKey), "a built-in table writes nothing");
        auto* fields = fixture.getArray()->getReference(0).getDynamicObject();
        fields->removeProperty(alien::user_synth::tableKey);
        require(patchFile.replaceWithText(juce::JSON::toString(fixture)), "writes a file without a table");
        const auto without = alien::user_synth::load(patchFile);
        require(without && without->front().patch.wtUser == 0, "a patch without a table plays the built-in one");
        const auto badVar = [&](auto change) {
            auto copy = alien::user_synth::toVar(15, sweep.patch);
            change(*copy.getProperty(alien::user_synth::tableKey, {}).getArray());
            return alien::user_synth::fromVar(copy).has_value();
        };
        require(!badVar([](juce::Array<juce::var>& frames) { frames.getReference(0).getArray()->removeLast(); }), "63 harmonics are refused");
        require(!badVar([](juce::Array<juce::var>& frames) { frames.getReference(0).getArray()->set(4, 1.5); }), "a level over 1 is refused");
        require(!badVar([](juce::Array<juce::var>& frames) { frames.clear(); }), "no frames are refused");
        require(!badVar([](juce::Array<juce::var>& frames) { while (frames.size() < 9) frames.add(frames[0]); }), "nine frames are refused");

        // Importing: a single cycle with a 1/n spectrum, then four 2048-sample cycles that add the third harmonic.
        const auto wavFile = juce::File::getSpecialLocation(juce::File::tempDirectory).getChildFile("alien-wavetable-test.wav");
        auto writeWav = [&](const std::vector<float>& samples) {
            wavFile.deleteFile();
            juce::WavAudioFormat format;
            std::unique_ptr<juce::AudioFormatWriter> writer(format.createWriterFor(wavFile.createOutputStream().release(), 44100.0, 1, 16, {}, 0));
            juce::AudioBuffer<float> buffer(1, static_cast<int>(samples.size()));
            for (std::size_t i = 0; i < samples.size(); ++i) buffer.setSample(0, static_cast<int>(i), samples[i]);
            require(writer && writer->writeFromAudioSampleBuffer(buffer, 0, buffer.getNumSamples()), "writes a test WAV");
        };
        std::vector<float> saw(600);
        for (std::size_t i = 0; i < saw.size(); ++i) saw[i] = static_cast<float>(1.0 - 2.0 * static_cast<double>(i) / static_cast<double>(saw.size())) * 0.5f;
        const auto analysed = alien::wavetable_import::analyse(saw);
        require(analysed.ok() && analysed.frames == 1 && analysed.harmonics[0] == 1.0f
                && std::abs(analysed.harmonics[1] - 0.5f) < 0.02f && std::abs(analysed.harmonics[3] - 0.25f) < 0.02f,
                "a single saw cycle reads as harmonics at 1/n");
        require(!alien::wavetable_import::analyse(std::vector<float>(10, 0.5f)).ok() && !alien::wavetable_import::analyse(std::vector<float>(5000, 0.0f)).ok(),
                "a file that is too short or silent is refused");
        std::vector<float> frames4(4 * wt::size);
        for (int k = 0; k < 4; ++k)
            for (int i = 0; i < wt::size; ++i)
                frames4[static_cast<std::size_t>(k * wt::size + i)] = static_cast<float>(0.4 * std::sin(6.283185307179586 * i / wt::size) + 0.4 * k / 3.0 * std::sin(6.283185307179586 * 3 * i / wt::size));
        const auto four = alien::wavetable_import::analyse(frames4);
        require(four.ok() && four.frames == 4 && four.harmonics[2] < 0.01f && std::abs(four.harmonics[3 * wt::userHarmonics + 2] - 1.0f) < 0.01f
                && std::abs(four.harmonics[1 * wt::userHarmonics + 2] - 1.0f / 3.0f) < 0.01f, "whole 2048-sample cycles become frames");

        alien::Patch heard{}; bool retriggered = false; alien::user_synth::Preset saved;
        const auto button = [](alien::SynthPatchEditor& editor, const juce::String& name) -> juce::Button* {
            for (auto* child : editor.getChildren()) if (auto* b = dynamic_cast<juce::Button*>(child); b && b->getName() == name) return b;
            return nullptr;
        };
        alien::SynthPatchEditor editor(plain, [&](alien::Patch patch, bool retrigger) { heard = patch; retriggered = retrigger; },
                                       [&](alien::user_synth::Preset preset) { saved = std::move(preset); return true; }, {});
        require(button(editor, "Import wavetable") != nullptr && button(editor, "Built-in wavetable") != nullptr, "a wavetable patch has the import controls");
        writeWav(frames4);
        require(editor.importWavetable(wavFile).isEmpty() && heard.wtUser != 0 && retriggered && editor.wavetableFrames() == 4, "importing a WAV auditions the new table");
        const auto* imported = wt::userTables().get(heard.wtUser);
        require(imported != nullptr && imported->frames == 4 && std::abs(imported->harmonics[3 * wt::userHarmonics + 2] - 1.0f) < 0.01f, "the imported table is on the patch");
        const int importedSlot = heard.wtUser;
        require(editor.importWavetable(juce::File{}).isNotEmpty() && heard.wtUser == importedSlot, "a missing file is refused and changes nothing");
        editor.harmonicBars().set(7, 0.75f);
        editor.harmonicBars().onEdited();
        require(heard.wtUser != importedSlot && wt::userTables().get(heard.wtUser)->harmonics[7] == 0.75f, "drawing a harmonic makes a new table and auditions it");
        clickButton(*button(editor, "Add wavetable frame"));
        require(editor.wavetableFrames() == 5 && wt::userTables().get(heard.wtUser)->frames == 5, "Add frame copies the frame shown");
        clickButton(*button(editor, "Remove wavetable frame"));
        require(editor.wavetableFrames() == 4, "Remove frame takes it out again");
        for (auto* child : editor.getChildren())
            if (auto* b = dynamic_cast<juce::Button*>(child); b && b->getButtonText() == "Save preset") clickButton(*b);
        require(saved.patch.wtUser == heard.wtUser, "Save keeps the table");
        clickButton(*button(editor, "Built-in wavetable"));
        require(heard.wtUser == 0, "Built-in goes back to the built-in table");
        alien::SynthPatchEditor fmEditor(custom, {}, {}, {});
        require(button(fmEditor, "Import wavetable") == nullptr, "only a wavetable patch can import");
        wavFile.deleteFile();
        require(alien::user_synth::save(patchFile, {custom, wavetable}), "restores the fixture for the browser checks");
    }
    browser.setUserPatchFile(patchFile);
    query("saved test");
    require(browser.resultCount() == 1, "user patches appear in search and can be auditioned");
    double auditionCutoff = 0.0;
    alien::user_synth::Preset appliedUser{};
    int userApplies = 0;
    browser.onPatchAudition = [&](alien::Patch patch, bool retrigger) { if (retrigger) auditionCutoff = patch.cutoff; };
    browser.onApplyUser = [&](alien::user_synth::Preset preset) { appliedUser = std::move(preset); ++userApplies; browser.setCurrentUserPatch(appliedUser); };
    require(apply->isEnabled(), "Use preset is available for a saved user patch");
    clickButton(*audition);
    require(auditionCutoff == custom.patch.cutoff, "browser auditions the stored user patch");
    clickButton(*apply);
    require(userApplies == 1 && appliedUser.name == custom.name && appliedUser.patch.cutoff == custom.patch.cutoff
            && !apply->isEnabled(), "Use preset applies a user patch once and marks it current");
   
    {   // INST-08 part 2: starred sounds come first, can be shown alone, are searched as "fav" and are remembered.
        const auto favouriteFile = juce::File::getSpecialLocation(juce::File::tempDirectory).getChildFile("alien-favourites-test.json");
        favouriteFile.deleteFile();
        const auto named = [&](const char* name) -> juce::Button* {
            for (auto* child : browser.getChildren()) if (auto* b = dynamic_cast<juce::Button*>(child); b && b->getName() == name) return b;
            return nullptr;
        };
        auto* star = named("Favourite preset"); auto* only = named("Show favourite presets only");
        require(star != nullptr && only != nullptr, "the browser has Favourite and Favourites controls");
        browser.setFavouritesFile(favouriteFile);
        query("");
        const int total = browser.resultCount();
        list->selectRow(4);
        const int fourth = browser.selectedPreset();
        clickButton(*star);
        require(browser.isFavourite(fourth) && browser.selectedPreset() == fourth && list->getSelectedRow() == 0 && browser.resultCount() == total,
                "starring keeps the selection and moves the sound to the top");
        require(star->getButtonText() == "Unstar" && favouriteFile.existsAsFile(), "the button offers to unstar and the star is saved");
        list->selectRow(5);
        const int fifth = browser.selectedPreset();
        clickButton(*star);
        require(browser.isFavourite(fifth) && !browser.isFavourite(0), "a second sound can be starred");
        query("fav");
        require(browser.resultCount() == 2, "searching fav finds the starred sounds");
        query("");
        clickButton(*only);
        require(browser.favouritesOnlyShown() && browser.resultCount() == 2, "Favourites shows only the starred sounds");
        clickButton(*only);
        require(browser.resultCount() == total, "turning Favourites off shows every sound again");
        {   // a saved patch can be starred too; a second browser reads the file back
            list->selectRow(browser.resultCount() - 1);
            const int user = browser.selectedPreset();
            require(user >= alien::presetCount, "the last row is a saved patch");
            clickButton(*star);
            alien::PresetBrowser again; again.setUserPatchFile(patchFile); again.setFavouritesFile(favouriteFile);
            require(again.isFavourite(fourth) && again.isFavourite(fifth) && again.isFavourite(user) && !again.isFavourite(0), "stars are remembered by the next browser");
        }
        clickButton(*star);   // the saved patch is still selected: unstar it
        require(!browser.isFavourite(browser.selectedPreset()) || browser.selectedPreset() < alien::presetCount, "a saved patch can be unstarred");
        require(favouriteFile.replaceWithText("not json"), "writes a damaged favourites file");
        alien::PresetBrowser damaged; damaged.setFavouritesFile(favouriteFile);
        require(!damaged.isFavourite(fourth), "a damaged favourites file means no stars");
        favouriteFile.deleteFile();
        browser.setFavouritesFile(juce::File{});

        // INST-08: a saved patch can be renamed, tagged and deleted; factory sounds cannot.
        browser.setFavouritesFile(favouriteFile);
        auto* manage = named("Manage the selected saved patch");
        require(manage != nullptr, "the browser has a Manage button");
        query(""); list->selectRow(0);
        require(!manage->isEnabled(), "a factory sound has nothing to manage");
        const auto stored = [&](const juce::String& name) {
            const auto all = alien::user_synth::load(patchFile);
            require(all.has_value(), "the patch file stays readable");
            for (const auto& saved : *all) if (saved.name == name) return std::optional<alien::user_synth::Preset>(saved);
            return std::optional<alien::user_synth::Preset>{};
        };
        std::vector<int> offered; std::function<void(int)> choose; juce::String prompted, answer;
        browser.menuLauncher = [&](juce::PopupMenu menu, std::function<void(int)> done) {
            offered.clear();
            juce::PopupMenu::MenuItemIterator it(menu, true);
            while (it.next()) if (it.getItem().itemID != 0 && it.getItem().subMenu == nullptr) offered.push_back(it.getItem().itemID);
            choose = std::move(done);
        };
        browser.textPrompt = [&](const juce::String&, const juce::String& initial, std::function<void(const juce::String&)> accept) { prompted = initial; accept(answer); };
        const auto pick = [&](int item) { clickButton(*manage); require(offered == std::vector<int>({1, 2, 3}), "Manage offers rename, tags and delete"); choose(item); };
        const auto oldName = custom.name;
        const auto before = alien::user_synth::load(patchFile)->size();
        query("saved test");
        require(browser.resultCount() == 1 && manage->isEnabled(), "a saved patch can be managed");
        clickButton(*star);
        answer = "  Night swarm "; pick(1);
        require(prompted == oldName && !stored(oldName) && stored("Night swarm") && stored("Night swarm")->patch.cutoff == custom.patch.cutoff,
                "renaming keeps the sound under the new name");
        query("night swarm");
        require(browser.resultCount() == 1 && browser.isFavourite(browser.selectedPreset()), "its star goes with it");
        answer = "   "; pick(1);
        require(stored("Night swarm").has_value(), "a patch keeps its name when the new one is empty");
        for (const auto& saved : *alien::user_synth::load(patchFile)) if (saved.name != "Night swarm") { answer = saved.name.toUpperCase(); break; }
        pick(1);
        require(stored("Night swarm").has_value() && alien::user_synth::load(patchFile)->size() == before, "a name another patch has is refused");
        answer = "evening zither"; pick(2);
        query("zither");
        require(browser.resultCount() == 1 && stored("Night swarm")->tags == "evening zither", "tags are saved and searched");
        clickButton(*manage);
        const auto late = choose;
        pick(3);
        query("night swarm");
        require(browser.resultCount() == 0 && !stored("Night swarm") && alien::user_synth::load(patchFile)->size() == before - 1, "deleting removes that patch only");
        late(3);
        require(alien::user_synth::load(patchFile)->size() == before - 1, "a menu left open from before does nothing");
        browser.menuLauncher = {}; browser.textPrompt = {};
        favouriteFile.deleteFile();
        browser.setFavouritesFile(juce::File{});
    }
    require(patchFile.deleteFile(), "removes preset fixture");
    browser.onPatchAudition = {};
    browser.onApplyUser = {};

    // Clear callbacks before referenced local counters leave scope.
    browser.onStop = {}; browser.onAudition = {}; browser.onApply = {};
    std::cout << "PASS: factory preset search, stable filtered IDs, explicit apply, empty states and audition controls\n";
}

