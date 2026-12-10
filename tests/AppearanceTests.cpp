#include "AppearancePrefs.h"
#include "Keymap.h"
#include <cstdlib>
#include <iostream>

static void require(bool value, const char* message) {
    if (!value) { std::cerr << "FAILED: " << message << '\n'; std::exit(1); }
}

static juce::KeyPress chord(int code, int mods) { return {code, juce::ModifierKeys(mods), 0}; }

int main() {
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
    const auto clash = map.tryRebind(saveAs, chord('O', juce::ModifierKeys::commandModifier));
    require(!clash.ok && clash.message.contains("Open project"), "a chord already used by Open project is refused");
    require(map.shortcutFor(alien::keys::Action::saveAs) == "Ctrl+Shift+S", "a refused rebind leaves the old chord");
    const auto moved = map.tryRebind(saveAs, chord('E', juce::ModifierKeys::commandModifier));
    require(moved.ok, "Ctrl+E is free for save as");
    require(map.shortcutFor(alien::keys::Action::saveAs) == "Ctrl+E", "save as shows the new chord");
    require(map.matches(alien::keys::Action::saveAs, chord('e', juce::ModifierKeys::commandModifier)), "a lowercase E still matches Ctrl+E");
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
    require(ok && readBack.theme == alien::prefs::ThemeId::light && readBack.scale == 1.5f, "appearance round-trips theme and scale");
    appearancePath.replaceWithText("{\"format\":\"AlienStudioAppearance\",\"version\":1,\"theme\":\"sepia\",\"scale\":1}");
    const auto unknown = alien::prefs::loadAppearance(appearancePath, &ok);
    require(ok && unknown.theme == alien::prefs::ThemeId::graphite && unknown.scale == 1.0f, "an unknown theme name falls back to Graphite");
    appearance.theme = alien::prefs::ThemeId::custom;
    appearance.customPath = skinPath.getFullPathName();
    const auto resolved = alien::prefs::resolveTheme(appearance);
    require(!resolved.usedFallback && resolved.palette.window == juce::Colour(0xff112233), "a readable custom skin resolves");
    appearance.customPath = dir.getChildFile("missing-skin.json").getFullPathName();
    require(alien::prefs::resolveTheme(appearance).usedFallback, "a missing custom skin falls back");

    dir.deleteRecursively();
    std::cout << "AppearanceTests passed\n";
    return 0;
}
