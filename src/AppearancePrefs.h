#pragma once
#include "UiLocale.h"
#include "StudioTheme.h"
#include <array>
#include <cmath>
#include <optional>

// Theme name, UI scale and UI language. Stored beside the keymap, not in the project. Message thread only.
namespace alien::prefs {

inline constexpr const char* appearanceFormat = "AlienStudioAppearance";
inline constexpr const char* themeFormat = "AlienStudioTheme";

enum class ThemeId {
    graphite,
    nebula,
    roswell,
    deepSpaceOled,
    analog1984,
    outrunSynthwave,
    frostStudio, midnight,
    light,
    highContrast,
    custom
};

struct ThemeOption {
    ThemeId id;
    const char* key;
    const char* label;
};

inline constexpr std::array<ThemeOption, 10> builtinThemes{{
    {ThemeId::graphite, "graphite", "Graphite (dark)"},
    {ThemeId::midnight, "midnight", "Midnight (dark)"},
    {ThemeId::nebula, "nebula", "Nebula Cyan-Magenta"},
    {ThemeId::roswell, "roswell", "Roswell Bio-Lab"},
    {ThemeId::deepSpaceOled, "deepSpaceOled", "Deep Space OLED"},
    {ThemeId::analog1984, "analog1984", "Analog Hardware 1984"},
    {ThemeId::outrunSynthwave, "outrunSynthwave", "Outrun Synthwave"},
    {ThemeId::frostStudio, "frostStudio", "Frost Studio"},
    {ThemeId::light, "light", "Light"},
    {ThemeId::highContrast, "highContrast", "High contrast"}
}};

inline constexpr std::array<float, 6> uiScales{{0.75f, 1.0f, 1.25f, 1.5f, 1.75f, 2.0f}};

inline float snapUiScale(float value) {
    float best = uiScales[0];
    float distance = std::abs(value - best);
    for (float scale : uiScales) {
        const float next = std::abs(value - scale);
        if (next < distance) { best = scale; distance = next; }
    }
    return best;
}

inline juce::String scaleLabel(float scale) {
    return juce::String(juce::roundToInt(scale * 100.0f)) + "%";
}

inline juce::String themeId(ThemeId theme) {
    if (theme == ThemeId::custom) return "custom";
    for (const auto& option : builtinThemes)
        if (option.id == theme) return option.key;
    return "graphite";
}

inline ThemeId themeFromId(const juce::String& id) {
    if (id == "custom") return ThemeId::custom;
    for (const auto& option : builtinThemes)
        if (id == option.key) return option.id;
    return ThemeId::graphite;
}

inline juce::String themeLabel(ThemeId theme) {
    if (theme == ThemeId::custom) return "Custom skin";
    for (const auto& option : builtinThemes)
        if (option.id == theme) return option.label;
    return "Graphite (dark)";
}

struct Appearance {
    ThemeId theme{ThemeId::graphite};
    juce::String customPath;
    float scale{1.0f};
    locale::Language language{locale::Language::english};
    bool wheelMovesControls{true};   // REQ-14
    bool tabbedPluginEditors{false};   // REQ-15
    bool stationFaces{false};   // stock effects with a Field Station face open with it
    bool simple{false};   // REQ-39: Simple mode hides advanced controls; the sound and the project do not change
    std::array<std::optional<juce::Colour>, 12> noteColours{};   // C to B; unset keeps the default
};

inline juce::File appearanceFile() {
    return juce::File::getSpecialLocation(juce::File::userApplicationDataDirectory)
        .getChildFile("Alien Studio").getChildFile("Appearance.json");
}

inline std::optional<juce::Colour> colourFromHex(juce::String text) {
    text = text.trim();
    if (text.startsWithChar('#')) text = text.substring(1);
    if (text.length() == 6) text = "ff" + text;
    if (text.length() != 8) return std::nullopt;
    for (auto character : text)
        if (juce::CharacterFunctions::getHexDigitValue(character) < 0) return std::nullopt;
    return juce::Colour(static_cast<juce::uint32>(text.getHexValue64()));
}

inline juce::String colourToHex(juce::Colour colour) {
    const auto rgb = static_cast<unsigned int>(colour.getARGB() & 0x00ffffffu);
    return "#" + juce::String::toHexString(static_cast<int>(rgb)).paddedLeft('0', 6).toLowerCase();
}

inline juce::var paletteToThemeVar(const ui::Palette& palette) {
    auto* root = new juce::DynamicObject();
    root->setProperty("format", themeFormat);
    root->setProperty("version", 1);
    root->setProperty("window", colourToHex(palette.window));
    root->setProperty("surface", colourToHex(palette.surface));
    root->setProperty("raised", colourToHex(palette.raised));
    root->setProperty("control", colourToHex(palette.control));
    root->setProperty("hover", colourToHex(palette.hover));
    root->setProperty("inset", colourToHex(palette.inset));
    root->setProperty("line", colourToHex(palette.line));
    root->setProperty("lineStrong", colourToHex(palette.lineStrong));
    root->setProperty("text", colourToHex(palette.text));
    root->setProperty("textDim", colourToHex(palette.textDim));
    root->setProperty("textFaint", colourToHex(palette.textFaint));
    root->setProperty("accent", colourToHex(palette.accent));
    root->setProperty("accentInk", colourToHex(palette.accentInk));
    root->setProperty("warning", colourToHex(palette.warning));
    root->setProperty("danger", colourToHex(palette.danger));
    root->setProperty("mute", colourToHex(palette.mute));
    root->setProperty("solo", colourToHex(palette.solo));
    root->setProperty("lcd", colourToHex(palette.lcd));
    root->setProperty("lcdText", colourToHex(palette.lcdText));
    root->setProperty("titleBar", colourToHex(palette.titleBar));
    root->setProperty("titleBarText", colourToHex(palette.titleBarText));
    root->setProperty("thumb", colourToHex(palette.thumb));
    return juce::var(root);
}

inline bool saveThemeFile(const ui::Palette& palette, const juce::File& file) {
    file.getParentDirectory().createDirectory();
    return file.replaceWithText(juce::JSON::toString(paletteToThemeVar(palette)));
}

// A custom skin starts from Graphite. Named colours replace one swatch each. A bad file is refused.
inline std::optional<ui::Palette> paletteFromThemeVar(const juce::var& parsed) {
    if (!parsed.isObject()) return std::nullopt;
    if (parsed["format"].toString() != themeFormat || static_cast<int>(parsed["version"]) != 1) return std::nullopt;
    auto palette = ui::graphitePalette();
    auto take = [&](const char* name, juce::Colour& slot) {
        if (!parsed.hasProperty(name)) return true;
        const auto colour = colourFromHex(parsed[name].toString());
        if (!colour) return false;
        slot = *colour;
        return true;
    };
    if (!take("window", palette.window) || !take("surface", palette.surface) || !take("raised", palette.raised)
        || !take("control", palette.control) || !take("hover", palette.hover) || !take("inset", palette.inset)
        || !take("line", palette.line) || !take("lineStrong", palette.lineStrong)
        || !take("text", palette.text) || !take("textDim", palette.textDim) || !take("textFaint", palette.textFaint)
        || !take("accent", palette.accent) || !take("accentInk", palette.accentInk)
        || !take("warning", palette.warning) || !take("danger", palette.danger)
        || !take("mute", palette.mute) || !take("solo", palette.solo)
        || !take("lcd", palette.lcd) || !take("lcdText", palette.lcdText)
        || !take("titleBar", palette.titleBar) || !take("titleBarText", palette.titleBarText)
        || !take("thumb", palette.thumb))
        return std::nullopt;
    return palette;
}

inline std::optional<ui::Palette> paletteFromThemeFile(const juce::File& file) {
    if (!file.existsAsFile() || file.getSize() <= 0 || file.getSize() > 64 * 1024) return std::nullopt;
    return paletteFromThemeVar(juce::JSON::parse(file));
}

struct ResolvedTheme {
    ui::Palette palette{ui::graphitePalette()};
    bool usedFallback{false};
};

inline ResolvedTheme resolveTheme(const Appearance& appearance) {
    switch (appearance.theme) {
        case ThemeId::midnight: return {ui::midnightPalette(), false};
        case ThemeId::nebula: return {ui::nebulaPalette(), false};
        case ThemeId::roswell: return {ui::roswellPalette(), false};
        case ThemeId::deepSpaceOled: return {ui::deepSpaceOledPalette(), false};
        case ThemeId::analog1984: return {ui::analog1984Palette(), false};
        case ThemeId::outrunSynthwave: return {ui::outrunSynthwavePalette(), false};
        case ThemeId::frostStudio: return {ui::frostStudioPalette(), false};
        case ThemeId::light: return {ui::lightPalette(), false};
        case ThemeId::highContrast: return {ui::highContrastPalette(), false};
        case ThemeId::custom: {
            if (auto palette = paletteFromThemeFile(juce::File(appearance.customPath)))
                return {*palette, false};
            return {ui::graphitePalette(), true};
        }
        case ThemeId::graphite: break;
    }
    return {ui::graphitePalette(), false};
}

// High contrast always keeps the standard windows.
inline bool showsStationFaces(const Appearance& appearance) { return appearance.stationFaces && appearance.theme != ThemeId::highContrast; }

inline juce::var toVar(const Appearance& appearance) {
    auto* root = new juce::DynamicObject();
    root->setProperty("format", appearanceFormat);
    root->setProperty("version", 1);
    root->setProperty("theme", themeId(appearance.theme));
    root->setProperty("customTheme", appearance.customPath);
    root->setProperty("scale", snapUiScale(appearance.scale));
    root->setProperty("language", locale::languageId(appearance.language));
    root->setProperty("wheelMovesControls", appearance.wheelMovesControls);
    root->setProperty("tabbedPluginEditors", appearance.tabbedPluginEditors);
    root->setProperty("stationFaces", appearance.stationFaces);
    root->setProperty("simple", appearance.simple);
    juce::Array<juce::var> noteColours;   // C to B; an empty string keeps the default
    for (const auto& colour : appearance.noteColours) noteColours.add(colour ? colourToHex(*colour) : juce::String());
    root->setProperty("noteColours", noteColours);
    return juce::var(root);
}

inline bool saveAppearance(const Appearance& appearance, const juce::File& file) {
    file.getParentDirectory().createDirectory();
    return file.replaceWithText(juce::JSON::toString(toVar(appearance)));
}

inline Appearance loadAppearance(const juce::File& file, bool* ok = nullptr) {
    const auto stock = [&](bool good) {
        if (ok != nullptr) *ok = good;
        return Appearance{};
    };
    if (!file.existsAsFile()) return stock(true);
    if (file.getSize() > 64 * 1024) return stock(false);
    const auto parsed = juce::JSON::parse(file);
    if (!parsed.isObject()) return stock(false);
    if (parsed["format"].toString() != appearanceFormat || static_cast<int>(parsed["version"]) != 1) return stock(false);
    Appearance appearance;
    appearance.theme = themeFromId(parsed["theme"].toString());
    appearance.customPath = parsed["customTheme"].toString();
    if (!parsed.hasProperty("scale")) appearance.scale = 1.0f;
    else {
        const auto scale = static_cast<double>(parsed["scale"]);
        if (!std::isfinite(scale)) return stock(false);
        appearance.scale = snapUiScale(static_cast<float>(scale));
    }
    if (parsed.hasProperty("language"))
        appearance.language = locale::languageFromId(parsed["language"].toString());
    if (parsed.hasProperty("tabbedPluginEditors")) appearance.tabbedPluginEditors = static_cast<bool>(parsed["tabbedPluginEditors"]);
    if (parsed.hasProperty("stationFaces")) appearance.stationFaces = static_cast<bool>(parsed["stationFaces"]);
    if (parsed.hasProperty("simple")) appearance.simple = static_cast<bool>(parsed["simple"]);
    if (parsed.hasProperty("wheelMovesControls")) appearance.wheelMovesControls = static_cast<bool>(parsed["wheelMovesControls"]);
    if (const auto* colours = parsed["noteColours"].getArray())
        for (int i = 0; i < juce::jmin(colours->size(), static_cast<int>(appearance.noteColours.size())); ++i)
            appearance.noteColours[static_cast<std::size_t>(i)] = colourFromHex(colours->getReference(i).toString());
    if (ok != nullptr) *ok = true;
    return appearance;
}

} // namespace alien::prefs
