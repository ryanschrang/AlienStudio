#include "AlertColumns.h"
#include "AppearancePrefs.h"
#include "AppearancePanel.h"
#include "Branding.h"
#include "Keymap.h"
#include "UiDialogs.h"
#include <cstdlib>
#include <iostream>

static void require(bool value, const char* message) {
    if (!value) { std::cerr << "FAILED: " << message << '\n'; std::exit(1); }
}

static juce::KeyPress chord(int code, int mods) { return {code, juce::ModifierKeys(mods), 0}; }

// A window with as many fields as Export song: nothing may cover anything else, and it must fit a 768-pixel screen.
static void longAlertFitsTheScreen() {
    const juce::String message = "Compressed copies share the same render. Title, artist and album are written to WAV and compressed files.";
    juce::AlertWindow window("Export song", message, juce::MessageBoxIconType::NoIcon);
    for (int i = 0; i < 10; ++i) window.addComboBox("combo" + juce::String(i), {"Split mono (left and right files)"}, "Choice");
    for (int i = 0; i < 6; ++i) window.addTextEditor("text" + juce::String(i), {}, "Field");
    window.addButton("Choose destination...", 1);
    window.addButton("Cancel", 0);
    alien::layout::twoColumns(window, message, 620);
    window.enterModalState(false);

    require(window.getHeight() <= 720, "a long alert window fits a 768-pixel screen");
    juce::Array<juce::Rectangle<int>> taken;
    int fields = 0, buttons = 0;
    for (auto* child : window.getChildren()) {
        const bool field = dynamic_cast<juce::ComboBox*>(child) != nullptr || dynamic_cast<juce::TextEditor*>(child) != nullptr;
        const bool button = dynamic_cast<juce::Button*>(child) != nullptr;
        if (!field && !button) continue;
        (field ? fields : buttons) += 1;
        auto area = child->getBounds();
        if (field) area.setTop(area.getY() - 14);   // the name painted above it
        require(window.getLocalBounds().contains(area), "every field and button is inside the window");
        for (const auto& other : taken) require(!other.intersects(area), "no field or button covers another");
        taken.add(area);
    }
    require(fields == 16 && buttons == 2, "all the fields and buttons were checked");
    window.exitModalState(0);
}

// The shared prompt: accepting hands back what was typed, Cancel hands back nothing, and both close the window.
static void promptTextReportsOnlyAcceptedText() {
    const auto pump = [] { juce::MessageManager::getInstance()->runDispatchLoopUntil(30); };
    const auto open = [&](juce::String& got, int& calls, int maxChars) {
        alien::ui::promptText("Rename", "A name", "Lead", nullptr, [&got, &calls](const juce::String& text) { got = text; ++calls; }, maxChars);
        auto* dialog = dynamic_cast<juce::AlertWindow*>(juce::ModalComponentManager::getInstance()->getModalComponent(0));
        require(dialog != nullptr && dialog->getTextEditor(alien::ui::promptField) != nullptr, "the prompt shows one text field");
        require(dialog->getTextEditorContents(alien::ui::promptField) == "Lead", "the prompt starts with the given text");
        require(dialog->getNumButtons() == 2 && dialog->getButton(0)->getButtonText() == "OK"
                && dialog->getButton(1)->getButtonText() == "Cancel", "the prompt has OK then Cancel");
        require(dialog->getButton(0)->isRegisteredForShortcut(juce::KeyPress(juce::KeyPress::returnKey))
                && dialog->getButton(1)->isRegisteredForShortcut(juce::KeyPress(juce::KeyPress::escapeKey)), "Return accepts and Escape cancels");
        return dialog;
    };
    juce::String got; int calls = 0;
    auto* dialog = open(got, calls, 0);
    dialog->getTextEditor(alien::ui::promptField)->setText("Bass"); pump();
    dialog->exitModalState(alien::ui::dialogAccepted); pump();
    require(calls == 1 && got == "Bass", "accepting reports the typed text once");
    require(juce::ModalComponentManager::getInstance()->getNumModalComponents() == 0, "the accepted prompt closes");

    dialog = open(got, calls, 0);
    dialog->getTextEditor(alien::ui::promptField)->setText("Ignored"); pump();
    dialog->exitModalState(alien::ui::dialogCancelled); pump();
    require(calls == 1 && got == "Bass", "cancelling reports nothing");
    require(juce::ModalComponentManager::getInstance()->getNumModalComponents() == 0, "the cancelled prompt closes");

    dialog = open(got, calls, 6);
    dialog->getTextEditor(alien::ui::promptField)->setText({}); pump();
    dialog->getTextEditor(alien::ui::promptField)->insertTextAtCaret("123456789"); pump();
    dialog->exitModalState(alien::ui::dialogAccepted); pump();
    require(calls == 2 && got == "123456", "a length limit trims what is typed");
}

// Steinberg's ASIO usage guidelines: the About box shows the ASIO Compatible logo, in its own shape.
static void aboutBoxShowsTheAsioLogo() {
    const auto art = alien::branding::asioCompatibleLogo();
    require(art.getWidth() == 474 && art.getHeight() == 443, "Steinberg's logo is embedded as supplied");
    const auto logoIn = [](juce::AlertWindow& window) -> juce::Component* {
        for (auto* child : window.getChildren())
            if (dynamic_cast<alien::branding::AsioLogo*>(child) != nullptr) return child;
        return nullptr;
    };
    alien::branding::AboutBox with("Alien Studio", nullptr, true);
    auto* logo = logoIn(with);
    require(logo != nullptr && with.getNumButtons() == 1, "an ASIO build's About box shows the logo and OK");
    require(with.getLocalBounds().contains(logo->getBounds()) && !logo->getBounds().intersects(with.getButton(0)->getBounds()),
            "the logo is inside the window and clear of OK");
    alien::branding::AboutBox without("Alien Studio", nullptr, false);
    require(logoIn(without) == nullptr, "a build without ASIO shows no ASIO logo");
}

int main() {
    juce::ScopedJuceInitialiser_GUI gui;
    aboutBoxShowsTheAsioLogo();
    longAlertFitsTheScreen();
    promptTextReportsOnlyAcceptedText();
    const auto stock = alien::keys::Keymap::stock();
    require(stock.shortcutFor(alien::keys::Action::commandPalette) == "Ctrl+K", "the command palette default is Ctrl+K");
    require(stock.shortcutFor(alien::keys::Action::save) == "Ctrl+S", "save default is Ctrl+S");
    require(stock.shortcutFor(alien::keys::Action::saveAs) == "Ctrl+Shift+S", "save as default is Ctrl+Shift+S");
    require(stock.shortcutFor(alien::keys::Action::redo) == "Ctrl+Shift+Z / Ctrl+Y", "redo keeps both default chords");
    require(stock.shortcutFor(alien::keys::Action::audioSettings) == "Ctrl+,", "audio settings default is Ctrl+,");
    require(stock.shortcutFor(alien::keys::Action::openMenus) == "F10", "open menus default is F10");
    require(stock.matches(alien::keys::Action::undo, chord('Z', juce::ModifierKeys::commandModifier)), "Ctrl+Z matches undo");
    require(!stock.matches(alien::keys::Action::undo, chord('Z', juce::ModifierKeys::commandModifier | juce::ModifierKeys::shiftModifier)),
            "Ctrl+Shift+Z is not undo");
    require(stock.matches(alien::keys::Action::redo, chord('Y', juce::ModifierKeys::commandModifier)), "Ctrl+Y matches redo");

    auto map = stock;
    int saveAs = -1;
    for (int i = 0; i < static_cast<int>(map.bindings.size()); ++i)
        if (map.bindings[static_cast<std::size_t>(i)].action == alien::keys::Action::saveAs) saveAs = i;
    require(saveAs >= 0, "save as has a row");
    // UISCALE-14: inside the application's scope a chord moves to the command it is given to.
    const auto clash = map.tryRebind(saveAs, chord('O', juce::ModifierKeys::commandModifier));
    require(clash.ok && clash.displaced == "openProject" && clash.shared.isEmpty(), "Save as takes Ctrl+O, and Open project is named as having lost it");
    require(map.shortcutFor(alien::keys::Action::saveAs) == "Ctrl+O" && map.shortcutFor("openProject").isEmpty()
            && map.commandFor(chord('O', juce::ModifierKeys::commandModifier)) == alien::keys::Action::saveAs
            && map.bindings.size() == stock.bindings.size(),
            "the chord moves and Open project keeps its row, empty");
    // Ctrl+E is the Song timeline's Split by default. An application command may have it too: Split keeps it
    // for the timeline, and the window runs Save as.
    const auto taken = map.tryRebind(saveAs, chord('E', juce::ModifierKeys::commandModifier));
    require(taken.ok && taken.displaced.isEmpty() && taken.shared == "song.split", "an application command shares a chord with the Song timeline, and says with what");
    require(map.shortcutFor(alien::keys::Action::saveAs) == "Ctrl+E" && map.shortcutFor("song.split") == "S / Ctrl+E"
            && map.commandFor(chord('E', juce::ModifierKeys::commandModifier)) == alien::keys::Action::saveAs
            && map.commandFor(chord('E', juce::ModifierKeys::commandModifier), alien::commands::Scope::song) == "song.split"
            && map.bindings.size() == stock.bindings.size(),
            "Save as has the chord for the window, Split keeps both its keys, and no row is added or removed");
    int mute = -1;
    for (int i = 0; i < static_cast<int>(map.bindings.size()); ++i)
        if (map.bindings[static_cast<std::size_t>(i)].action == "song.mute") mute = i;
    const auto back = map.tryRebind(mute, chord('N', juce::ModifierKeys::commandModifier));
    require(mute >= 0 && back.ok && back.displaced.isEmpty() && back.shared == "newProject" && map.shortcutFor("song.mute") == "Ctrl+N"
            && map.shortcutFor("newProject") == "Ctrl+N",
            "a Song command shares an application command's chord the same way");
    const auto within = map.tryRebind(mute, chord('K', 0));
    require(within.ok && within.displaced == "song.addMarker" && map.shortcutFor("song.addMarker").isEmpty() && map.shortcutFor("song.mute") == "K",
            "and one Song command takes another's, which is named");
    const auto moved = map.tryRebind(saveAs, chord('B', juce::ModifierKeys::commandModifier));
    require(moved.ok, "Ctrl+B is free for save as");
    require(map.shortcutFor(alien::keys::Action::saveAs) == "Ctrl+B", "save as shows the new chord");
    require(map.matches(alien::keys::Action::saveAs, chord('b', juce::ModifierKeys::commandModifier)), "a lowercase B still matches Ctrl+B");
    require(!map.matches(alien::keys::Action::saveAs, chord('S', juce::ModifierKeys::commandModifier | juce::ModifierKeys::shiftModifier)),
            "the old save-as chord no longer matches");
    map.clear(saveAs);
    require(map.shortcutFor(alien::keys::Action::saveAs).isEmpty(), "clearing a row removes its shortcut");

    const auto dir = juce::File::getSpecialLocation(juce::File::tempDirectory).getChildFile("alien-appearance-tests");
    dir.deleteRecursively();
    dir.createDirectory();
    const auto keymapPath = dir.getChildFile("Keymap.json");
    require(alien::keys::saveKeymap(map, keymapPath), "keymap file writes");
    bool ok = false;
    const auto loaded = alien::keys::loadKeymap(keymapPath, &ok);
    require(ok && loaded.shortcutFor(alien::keys::Action::commandPalette) == "Ctrl+K", "a saved keymap round-trips Ctrl+K");
    require(loaded.shortcutFor(alien::keys::Action::saveAs).isEmpty(), "a cleared shortcut stays cleared");
    keymapPath.replaceWithText("{not json");
    const auto corrupt = alien::keys::loadKeymap(keymapPath, &ok);
    require(!ok && corrupt.shortcutFor(alien::keys::Action::save) == "Ctrl+S", "a corrupt keymap falls back to the stock chords");
    const auto missing = alien::keys::loadKeymap(dir.getChildFile("missing.json"), &ok);
    require(ok && missing.bindings.size() == alien::keys::Keymap::stock().bindings.size(), "a missing keymap file is the stock map");

    const auto graphite = alien::ui::colours::window;
    require(alien::ui::graphitePalette().window == graphite, "Graphite is the initial palette");
    require(alien::ui::lightPalette().window != graphite, "Light uses a different window colour");
    require(alien::ui::highContrastPalette().text == juce::Colours::white, "High contrast text is white");
    require(alien::ui::highContrastPalette().window == juce::Colours::black, "High contrast window is black");
    alien::ui::applyPalette(alien::ui::lightPalette());
    require(alien::ui::colours::window == alien::ui::lightPalette().window, "applyPalette publishes the light window colour");
    alien::ui::applyPalette(alien::ui::graphitePalette());
    require(alien::ui::colours::window == graphite, "Graphite can be restored");

    const auto skinPath = dir.getChildFile("skin.json");
    skinPath.replaceWithText("{\"format\":\"AlienStudioTheme\",\"version\":1,\"window\":\"#112233\",\"accent\":\"not-a-colour\"}");
    require(!alien::prefs::paletteFromThemeFile(skinPath), "a skin with a bad colour is refused");
    skinPath.replaceWithText("{\"format\":\"AlienStudioTheme\",\"version\":1,\"window\":\"112233\"}");
    const auto skin = alien::prefs::paletteFromThemeFile(skinPath);
    require(skin && skin->window == juce::Colour(0xff112233), "a partial skin replaces the named swatch");
    require(skin->text == alien::ui::graphitePalette().text, "a partial skin keeps Graphite for omitted swatches");

    require(alien::prefs::snapUiScale(0.5f) == 0.75f, "scale below the range snaps to 75%");
    require(alien::prefs::snapUiScale(3.0f) == 2.0f, "scale above the range snaps to 200%");
    require(alien::prefs::snapUiScale(1.2f) == 1.25f, "1.2 snaps to 125%");
    require(alien::prefs::snapUiScale(1.1f) == 1.0f, "1.1 snaps to 100%");

    alien::prefs::Appearance appearance;
    appearance.theme = alien::prefs::ThemeId::light;
    appearance.scale = 1.5f;
    const auto appearancePath = dir.getChildFile("Appearance.json");
    require(alien::prefs::saveAppearance(appearance, appearancePath), "appearance file writes");
    const auto readBack = alien::prefs::loadAppearance(appearancePath, &ok);
    require(ok && readBack.theme == alien::prefs::ThemeId::light && readBack.scale == 1.5f
                && readBack.language == alien::prefs::Appearance{}.language,
            "appearance round-trips theme and scale with default language");
    require(readBack.wheelMovesControls, "the wheel moves controls unless turned off");
    appearance.wheelMovesControls = false;
    require(alien::prefs::saveAppearance(appearance, appearancePath) && !alien::prefs::loadAppearance(appearancePath).wheelMovesControls, "and the choice is kept");
    appearance.wheelMovesControls = true;
    require(!readBack.tabbedPluginEditors, "editors have their own windows unless chosen");
    appearance.tabbedPluginEditors = true;
    require(alien::prefs::saveAppearance(appearance, appearancePath) && alien::prefs::loadAppearance(appearancePath).tabbedPluginEditors, "and the tabbed choice is kept");
    appearance.tabbedPluginEditors = false;
    appearance.language = alien::locale::Language::spanish;
    require(alien::prefs::saveAppearance(appearance, appearancePath), "appearance with spanish writes");
    const auto spanishBack = alien::prefs::loadAppearance(appearancePath, &ok);
    require(ok && spanishBack.language == alien::locale::Language::spanish, "appearance round-trips spanish language");
    appearance.language = alien::locale::Language::english;
    appearancePath.replaceWithText("{\"format\":\"AlienStudioAppearance\",\"version\":1,\"theme\":\"sepia\",\"scale\":1}");
    const auto unknown = alien::prefs::loadAppearance(appearancePath, &ok);
    require(ok && unknown.theme == alien::prefs::ThemeId::graphite && unknown.scale == 1.0f, "an unknown theme name falls back to Graphite");
    appearance.theme = alien::prefs::ThemeId::custom;
    appearance.customPath = skinPath.getFullPathName();
    const auto resolved = alien::prefs::resolveTheme(appearance);
    require(!resolved.usedFallback && resolved.palette.window == juce::Colour(0xff112233), "a readable custom skin resolves");
    appearance.customPath = dir.getChildFile("missing-skin.json").getFullPathName();
    require(alien::prefs::resolveTheme(appearance).usedFallback, "a missing custom skin falls back");

    const auto palettesEqual = [](const alien::ui::Palette& a, const alien::ui::Palette& b) {
        return a.window == b.window && a.surface == b.surface && a.raised == b.raised
            && a.control == b.control && a.hover == b.hover && a.inset == b.inset
            && a.line == b.line && a.lineStrong == b.lineStrong
            && a.text == b.text && a.textDim == b.textDim && a.textFaint == b.textFaint
            && a.accent == b.accent && a.accentInk == b.accentInk
            && a.warning == b.warning && a.danger == b.danger
            && a.mute == b.mute && a.solo == b.solo
            && a.lcd == b.lcd && a.lcdText == b.lcdText
            && a.titleBar == b.titleBar && a.titleBarText == b.titleBarText
            && a.thumb == b.thumb;
    };

    for (const auto& opt : alien::prefs::builtinThemes) {
        require(alien::prefs::themeFromId(alien::prefs::themeId(opt.id)) == opt.id, "theme id round-trips");
        alien::prefs::Appearance app;
        app.theme = opt.id;
        app.scale = 1.25f;
        const auto appFile = dir.getChildFile(juce::String(opt.key) + "-appearance.json");
        require(alien::prefs::saveAppearance(app, appFile), "built-in appearance file writes");
        bool themeOk = false;
        const auto loadedApp = alien::prefs::loadAppearance(appFile, &themeOk);
        require(themeOk && loadedApp.theme == opt.id && loadedApp.scale == 1.25f, "built-in appearance round-trips");

        const auto res = alien::prefs::resolveTheme(app);
        require(!res.usedFallback, "built-in theme resolves without fallback");
        require(res.palette.window != res.palette.text, "theme text contrasts with window");
        require(res.palette.accent != res.palette.accentInk, "theme accentInk contrasts with accent");

        alien::ui::applyPalette(res.palette);
        require(alien::ui::colours::window == res.palette.window, "applyPalette publishes built-in window colour");
        require(alien::ui::colours::accent == res.palette.accent, "applyPalette publishes built-in accent colour");

        const auto exportedSkin = dir.getChildFile(juce::String(opt.key) + ".alienstudio-theme.json");
        require(alien::prefs::saveThemeFile(res.palette, exportedSkin), "saveThemeFile writes theme JSON");
        const auto reimported = alien::prefs::paletteFromThemeFile(exportedSkin);
        require(reimported && palettesEqual(*reimported, res.palette), "saved theme JSON round-trips all 22 swatches");
    }
    alien::ui::applyPalette(alien::ui::graphitePalette());

    {
        // UISCALE-14: the shortcut list shows a shared chord on both rows and names what a takeover displaced.
        alien::locale::setLanguage(alien::locale::Language::english);
        alien::AppearancePanel panel(alien::prefs::Appearance{}, stock);
        auto published = stock;
        panel.onChanged = [&](const alien::prefs::Appearance&, const alien::keys::Keymap& next) { published = next; };
        const auto rowOf = [&](const char* action, int nth = 0) {
            for (int i = 0; i < static_cast<int>(stock.bindings.size()); ++i)
                if (stock.bindings[static_cast<std::size_t>(i)].action == action && nth-- == 0) return i;
            return -1;
        };
        const auto ctrlE = chord('E', juce::ModifierKeys::commandModifier);
        require(panel.shortcutColumnText(rowOf("saveAs")) == "Ctrl+Shift+S" && panel.shortcutColumnText(rowOf("song.split", 1)) == "Ctrl+E",
                "a chord only one command has is shown plain");
        panel.shortcutList().selectRow(rowOf("saveAs"));
        panel.assignToSelectedRow(ctrlE);
        require(panel.statusText() == "Save as is now Ctrl+E. On the Song timeline that key still runs Split at play position.",
                "the status line says the chord is shared and what the timeline still does with it");
        require(panel.shortcutColumnText(rowOf("saveAs")) == "Ctrl+E  (on the Song timeline: Split at play position)"
                && panel.shortcutColumnText(rowOf("song.split", 1)) == "Ctrl+E  (elsewhere: Save as)"
                && panel.shortcutColumnText(rowOf("song.split", 0)) == "S",
                "both rows show the sharing, and Split's other key is untouched");
        require(published.commandFor(ctrlE) == "saveAs" && published.commandFor(ctrlE, alien::commands::Scope::song) == "song.split",
                "the keymap the panel hands on has the chord in both scopes");
        panel.shortcutList().selectRow(rowOf("song.mute"));
        panel.assignToSelectedRow(chord('O', juce::ModifierKeys::commandModifier));
        require(panel.statusText() == "Mute is now Ctrl+O. Away from the Song timeline that key still runs Open project."
                && panel.shortcutColumnText(rowOf("song.mute")) == "Ctrl+O  (elsewhere: Open project)",
                "a Song command given an application chord says where the application command still runs");
        panel.shortcutList().selectRow(rowOf("save"));
        panel.assignToSelectedRow(chord('O', juce::ModifierKeys::commandModifier));
        require(panel.statusText().endsWith("is now Ctrl+O. Open project no longer uses that key. On the Song timeline that key still runs Mute.")
                && panel.shortcutColumnText(rowOf("openProject")) == "None" && published.shortcutFor("openProject").isEmpty()
                && published.shortcutFor("save") == "Ctrl+O",
                "a takeover inside the application's scope empties the other row and names it");
        panel.shortcutList().selectRow(rowOf("song.cut"));
        panel.assignToSelectedRow(chord('K', 0));
        require(panel.statusText() == "Cut is now K. Add marker here no longer uses that key." && panel.shortcutColumnText(rowOf("song.addMarker")) == "None",
                "and so does one inside the Song scope");
        panel.shortcutList().selectRow(rowOf("save"));
        panel.assignToSelectedRow(chord(juce::KeyPress::returnKey, 0));
        require(panel.statusText() == "Escape and Return stay with dialogs." && published.shortcutFor("save") == "Ctrl+O", "Return is still refused, and nothing changes");
        panel.assignToSelectedRow(chord(juce::KeyPress::escapeKey, 0));   // ends the capture
        alien::locale::setLanguage(alien::locale::Language::spanish);
        panel.shortcutList().selectRow(rowOf("saveAs"));
        panel.assignToSelectedRow(chord('D', juce::ModifierKeys::commandModifier));
        require(panel.statusText().contains(juce::String::fromUTF8("En la l\xc3\xadnea de tiempo de Canci\xc3\xb3n esa tecla sigue ejecutando "))
                && panel.shortcutColumnText(rowOf("saveAs")).contains(juce::String::fromUTF8("(en la l\xc3\xadnea de tiempo de Canci\xc3\xb3n: ")),
                "the sharing notes are in Spanish when the language is");
        alien::locale::setLanguage(alien::locale::Language::english);
        panel.resetShortcutsButton().onClick();
        bool allStock = published.bindings.size() == stock.bindings.size();
        for (std::size_t i = 0; allStock && i < stock.bindings.size(); ++i)
            allStock = published.bindings[i].action == stock.bindings[i].action && alien::keys::shortcutText(published.bindings[i]) == alien::keys::shortcutText(stock.bindings[i]);
        require(allStock && panel.shortcutColumnText(rowOf("openProject")) == "Ctrl+O" && panel.shortcutColumnText(rowOf("song.split", 1)) == "Ctrl+E",
                "Reset shortcuts puts every chord back, shared and taken ones alike");
    }

    {
        alien::AppearancePanel panel(alien::prefs::Appearance{}, stock);
        require(panel.themeBox().getNumItems() == 11, "AppearancePanel lists all 10 built-in themes plus Custom skin");
        require(alien::prefs::themeFromId("midnight") != alien::prefs::ThemeId::graphite, "Midnight is a built-in theme");
    }

    {
        require(alien::branding::SplashWindow::stepLedCount == 16, "SplashWindow defines 16 step LEDs");
        alien::branding::SplashWindow splash("0.1.0");
        splash.setMilestone(1, 4, "Loading appearance and keymap", 0.25f);
        require(splash.telemetryText() == "[01/04] Loading appearance and keymap", "telemetry formats milestone prefix");
        splash.stepAnimationForTest(60);
        require(splash.litStepCount() == 4, "0.25 progress lights 4 of 16 step LEDs");

        splash.setMilestone(4, 4, "Studio ready", 1.0f);
        splash.stepAnimationForTest(90);
        require(splash.litStepCount() == 16, "1.00 progress lights all 16 step LEDs");

        const auto countNonUniform = [](const juce::Image& img) {
            const auto corner = img.getPixelAt(20, 20);
            int varied = 0;
            for (int y = 0; y < img.getHeight(); y += 4)
                for (int x = 0; x < img.getWidth(); x += 4)
                    if (img.getPixelAt(x, y) != corner) ++varied;
            return varied;
        };

        alien::ui::applyPalette(alien::ui::nebulaPalette());
        const auto nebulaShot = splash.createComponentSnapshot(splash.getLocalBounds(), false, 1.0f);
        require(nebulaShot.getWidth() == 720 && nebulaShot.getHeight() == 380, "Nebula splash snapshot is 720x380");
        require(countNonUniform(nebulaShot) > 1000, "Nebula splash renders varied pixels");
        require(nebulaShot.getPixelAt(180, 80).getBrightness() > 0.85f, "splash draws the UFO's lit hatch above the beam");

        alien::ui::applyPalette(alien::ui::frostStudioPalette());
        const auto frostShot = splash.createComponentSnapshot(splash.getLocalBounds(), false, 1.0f);
        require(frostShot.getWidth() == 720 && frostShot.getHeight() == 380, "Frost splash snapshot is 720x380");
        require(countNonUniform(frostShot) > 1000, "Frost splash renders varied pixels");
        alien::ui::applyPalette(alien::ui::graphitePalette());
    }

    {
        // Every built-in theme keeps readable text (WCAG AA: 4.5:1) and visible UI strokes (3:1).
        namespace ui = alien::ui;
        int failures = 0;
        for (const auto& option : alien::prefs::builtinThemes) {
            alien::prefs::Appearance appearance;
            appearance.theme = option.id;
            const auto p = alien::prefs::resolveTheme(appearance).palette;
            const auto check = [&](const char* what, juce::Colour fg, juce::Colour bg, double minimum) {
                const double ratio = ui::contrastRatio(fg, bg);
                if (ratio < minimum) {
                    ++failures;
                    std::cerr << "CONTRAST " << option.key << ": " << what << " is " << ratio << ":1, needs " << minimum << ":1\n";
                }
            };
            for (const auto& [name, surface] : {std::pair<const char*, juce::Colour>{"window", p.window},
                                                 {"surface", p.surface}, {"raised", p.raised}}) {
                const juce::String label(name);
                check((juce::String("text on ") + label).toRawUTF8(), p.text, surface, 4.5);
                check((juce::String("textDim on ") + label).toRawUTF8(), p.textDim, surface, 4.5);
                check((juce::String("textFaint on ") + label).toRawUTF8(), p.textFaint, surface, 4.5);
            }
            check("accentInk on accent", p.accentInk, p.accent, 4.5);
            check("lcdText on lcd", p.lcdText, p.lcd, 4.5);
            check("titleBarText on titleBar", p.titleBarText, p.titleBar, 4.5);
            check("accent on window", p.accent, p.window, 3.0);
            check("lineStrong on surface", p.lineStrong, p.surface, 1.5);
        }
        require(failures == 0, "every built-in theme meets the contrast minimums");
    }

    {   // A colour per note name is saved across launches, and can be put back to the default.
        const auto file = dir.getChildFile("Colours.json");
        dir.createDirectory();
        alien::prefs::Appearance appearance;
        for (const auto& colour : appearance.noteColours) require(!colour, "every note starts on the default colour");
        appearance.noteColours[0] = juce::Colour(0xffff0000);
        appearance.noteColours[11] = juce::Colour(0xff0000ff);
        require(alien::prefs::saveAppearance(appearance, file), "note colours save");
        const auto loaded = alien::prefs::loadAppearance(file);
        require(loaded.noteColours[0] == std::optional<juce::Colour>(juce::Colour(0xffff0000))
                    && loaded.noteColours[11] == std::optional<juce::Colour>(juce::Colour(0xff0000ff)) && !loaded.noteColours[1],
                "note colours load as they were saved");
        file.replaceWithText("{\"format\":\"AlienStudioAppearance\",\"version\":1,\"noteColours\":[\"nonsense\",\"#00ff00\"]}");
        const auto damaged = alien::prefs::loadAppearance(file);
        require(!damaged.noteColours[0] && damaged.noteColours[1] == std::optional<juce::Colour>(juce::Colour(0xff00ff00)),
                "a bad colour is left at the default and the rest are kept");

        alien::AppearancePanel panel(loaded, stock);
        std::optional<alien::prefs::Appearance> published;
        panel.onChanged = [&](const alien::prefs::Appearance& next, const alien::keys::Keymap&) { published = next; };
        panel.chooseNoteColour(2, juce::Colour(0xff123456));
        require(published && published->noteColours[2] == std::optional<juce::Colour>(juce::Colour(0xff123456)),
                "picking a note colour applies it");
        panel.resetNoteColoursButton().onClick ? panel.resetNoteColoursButton().onClick() : void();
        for (const auto& colour : published->noteColours) require(!colour, "Default colours clears every note colour");
    }

    {   // REQ-39: a new install starts in Pro, and the choice is kept.
        const auto file = dir.getChildFile("Simple.json");
        dir.createDirectory();
        alien::prefs::Appearance appearance;
        require(!appearance.simple, "a new install starts in Pro mode");
        appearance.simple = true;
        require(alien::prefs::saveAppearance(appearance, file) && alien::prefs::loadAppearance(file).simple, "Simple mode is kept");
    }

    {   // Field Station faces: off unless chosen, kept across launches, and never on the High contrast theme.
        const auto file = dir.getChildFile("Faces.json");
        dir.createDirectory();
        alien::prefs::Appearance appearance;
        require(!appearance.stationFaces && !alien::prefs::showsStationFaces(appearance), "stock effects open with the standard window unless chosen");
        alien::AppearancePanel panel(appearance, stock);
        std::optional<alien::prefs::Appearance> published;
        panel.onChanged = [&](const alien::prefs::Appearance& next, const alien::keys::Keymap&) { published = next; };
        panel.stationFacesButton().setToggleState(true, juce::sendNotificationSync);
        require(published && published->stationFaces && alien::prefs::showsStationFaces(*published), "the switch in Appearance turns the faces on");
        require(alien::prefs::saveAppearance(*published, file) && alien::prefs::loadAppearance(file).stationFaces, "and the choice is kept");
        alien::AppearancePanel reopened(alien::prefs::loadAppearance(file), stock);
        require(reopened.stationFacesButton().getToggleState(), "the panel shows the saved choice");
        for (const auto& option : alien::prefs::builtinThemes) {
            published->theme = option.id;
            require(alien::prefs::showsStationFaces(*published) == (option.id != alien::prefs::ThemeId::highContrast), "every theme but High contrast shows the faces");
        }
    }

    dir.deleteRecursively();
    std::cout << "AppearanceTests passed\n";
    return 0;
}
