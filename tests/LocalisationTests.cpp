#include "AppearancePanel.h"
#include "AppearancePrefs.h"
#include "ApplicationToolbar.h"
#include "Keymap.h"
#include "UiLocale.h"
#include <cstdlib>
#include <iostream>

static void require(bool value, const char* message) {
    if (!value) { std::cerr << "FAILED: " << message << '\n'; std::exit(1); }
}

int main() {
    juce::ScopedJuceInitialiser_GUI gui;

    require(alien::locale::languageId(alien::locale::Language::english) == "en", "english language id is en");
    require(alien::locale::languageId(alien::locale::Language::spanish) == "es", "spanish language id is es");
    require(alien::locale::languageFromId("es") == alien::locale::Language::spanish, "es maps to spanish");
    require(alien::locale::languageFromId("nope") == alien::locale::Language::english, "unknown language falls back to english");

    alien::locale::setLanguage(alien::locale::Language::english);
    require(alien::locale::tr(alien::locale::Id::menuFile) == "File", "english File menu");
    require(alien::locale::tr(alien::locale::Id::newProject) == "New project", "english New project");
    require(alien::keys::actionLabel(alien::keys::Action::save) == "Save", "english save action label");

    alien::locale::setLanguage(alien::locale::Language::spanish);
    require(alien::locale::tr(alien::locale::Id::menuFile) == juce::String::fromUTF8("Archivo"), "spanish File menu");
    require(alien::locale::tr(alien::locale::Id::menuEdit) == juce::String::fromUTF8("Edición"), "spanish Edit menu");
    require(alien::locale::tr(alien::locale::Id::newProject) == "Nuevo proyecto", "spanish New project");
    require(alien::locale::tr(alien::locale::Id::appearanceLanguage) == "Idioma", "spanish Language label");
    require(alien::keys::actionLabel(alien::keys::Action::save) == "Guardar", "spanish save action label");
    require(alien::keys::actionLabel(alien::keys::Action::undo) == "Deshacer", "spanish undo action label");

    {
        alien::ApplicationToolbar toolbar;
        require(toolbar.getMenuBarNames() == juce::StringArray{
                    juce::String::fromUTF8("Archivo"), juce::String::fromUTF8("Edición"), "Vista",
                    "Transporte", "Opciones", "Ayuda", "Herramientas"},
                "spanish menu bar names");
        const auto fileMenu = toolbar.getMenuForIndex(0, {});
        bool found = false;
        for (juce::PopupMenu::MenuItemIterator it(fileMenu, false); it.next();) {
            if (it.getItem().itemID == alien::ApplicationToolbar::newProject) {
                found = it.getItem().text == "Nuevo proyecto";
                break;
            }
        }
        require(found, "spanish File > New project label");
    }

    const auto dir = juce::File::getSpecialLocation(juce::File::tempDirectory).getChildFile("alien-locale-tests");
    dir.deleteRecursively();
    dir.createDirectory();
    alien::prefs::Appearance appearance;
    appearance.language = alien::locale::Language::spanish;
    appearance.theme = alien::prefs::ThemeId::light;
    appearance.scale = 1.25f;
    const auto path = dir.getChildFile("Appearance.json");
    require(alien::prefs::saveAppearance(appearance, path), "appearance with language writes");
    bool ok = false;
    const auto loaded = alien::prefs::loadAppearance(path, &ok);
    require(ok && loaded.language == alien::locale::Language::spanish && loaded.theme == alien::prefs::ThemeId::light
                && loaded.scale == 1.25f,
            "appearance round-trips language with theme and scale");

    path.replaceWithText("{\"format\":\"AlienStudioAppearance\",\"version\":1,\"theme\":\"graphite\",\"scale\":1}");
    const auto legacy = alien::prefs::loadAppearance(path, &ok);
    require(ok && legacy.language == alien::locale::Language::english, "missing language key defaults to english");

    path.replaceWithText("{\"format\":\"AlienStudioAppearance\",\"version\":1,\"theme\":\"graphite\",\"scale\":1,\"language\":\"xx\"}");
    const auto unknown = alien::prefs::loadAppearance(path, &ok);
    require(ok && unknown.language == alien::locale::Language::english, "unknown language key defaults to english");

    {
        alien::locale::setLanguage(alien::locale::Language::english);
        alien::prefs::Appearance englishAppearance;
        alien::AppearancePanel panel(englishAppearance, alien::keys::Keymap::stock());
        require(panel.languageBox().getNumItems() == 2, "AppearancePanel lists English and Español");
        require(panel.themeBox().getNumItems() == static_cast<int>(alien::prefs::builtinThemes.size()) + 1, "AppearancePanel still lists themes plus custom skin");
    }

    // Every catalogue id must resolve in both languages (Spanish may fall back to English).
    for (int i = 0; i < static_cast<int>(alien::locale::Id::count); ++i) {
        const auto id = static_cast<alien::locale::Id>(i);
        alien::locale::setLanguage(alien::locale::Language::english);
        require(alien::locale::tr(id).isNotEmpty(), "english catalogue has no empty string");
        alien::locale::setLanguage(alien::locale::Language::spanish);
        require(alien::locale::tr(id).isNotEmpty(), "spanish catalogue has no empty string");
    }

    alien::locale::setLanguage(alien::locale::Language::english);
    dir.deleteRecursively();
    std::cout << "LocalisationTests passed\n";
    return 0;
}
