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
    query("pad"); require(browser.resultCount() == 8, "category tags find soft pad, strings, the wavetable sweep pad, the additive glass pad, the MPE breath and morph pads, and the PWM and unison pads");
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
    }
    require(patchFile.deleteFile(), "removes preset fixture");
    browser.onPatchAudition = {};
    browser.onApplyUser = {};

    // Clear callbacks before referenced local counters leave scope.
    browser.onStop = {}; browser.onAudition = {}; browser.onApply = {};
    std::cout << "PASS: factory preset search, stable filtered IDs, explicit apply, empty states and audition controls\n";
}

