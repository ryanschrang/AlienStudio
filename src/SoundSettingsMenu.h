#pragma once
// The "Drum settings" and "String settings" submenus for a Session track (INST-06, INST-05): one list per setting, each
// choice a value relative to the track's preset. `base` is the first menu id: drum settings take base .. base + 599
// and string settings base + 1000 .. base + 1699. `choose` turns a chosen id back into new settings.
#include "SoundSettings.h"
#include <juce_gui_basics/juce_gui_basics.h>
#include <array>
#include <cmath>
#include <optional>
#include <utility>

namespace alien::sound_menu {
inline constexpr int drumReset = 0, drumTune = 100, drumDecay = 200, drumPunch = 300, drumNoise = 400, drumTone = 500;
inline constexpr int stringReset = 1000, stringPosition = 1100, stringBrightness = 1200, stringRing = 1300,
                     stringStiffness = 1400, stringPressure = 1500, stringSpeed = 1600, span = 1700;
inline constexpr std::array<float, 11> tunes{-12.0f, -7.0f, -5.0f, -3.0f, -1.0f, 0.0f, 1.0f, 3.0f, 5.0f, 7.0f, 12.0f};
inline constexpr std::array<float, 7> decays{0.25f, 0.5f, 0.75f, 1.0f, 1.5f, 2.0f, 4.0f};
inline constexpr std::array<float, 5> amounts{0.0f, 0.5f, 1.0f, 1.5f, 2.0f};   // punch and noise
inline constexpr std::array<float, 7> tones{-2.0f, -1.0f, -0.5f, 0.0f, 0.5f, 1.0f, 2.0f};
inline constexpr std::array<float, 7> positions{0.25f, 0.5f, 0.75f, 1.0f, 1.25f, 1.5f, 2.0f};
inline constexpr std::array<float, 7> moves{-0.5f, -0.3f, -0.15f, 0.0f, 0.15f, 0.3f, 0.5f};   // brightness and the bow
inline constexpr std::array<float, 7> rings{0.25f, 0.5f, 0.75f, 1.0f, 1.5f, 2.0f, 4.0f};
inline constexpr std::array<float, 6> stiffnesses{0.0f, 0.0001f, 0.0003f, 0.001f, 0.003f, 0.01f};

namespace detail {
inline juce::String times(float x) { return juce::String(x, x == std::round(x) ? 0 : 2) + "x" + (x == 1.0f ? " (preset)" : ""); }
inline juce::String moved(float x) { return x == 0.0f ? juce::String("0 (preset)") : (x > 0 ? "+" : "") + juce::String(x, 2); }
template <std::size_t N, typename Text>
void list(juce::PopupMenu& menu, int id, const std::array<float, N>& values, float current, bool enabled, Text text) {
    for (std::size_t i = 0; i < N; ++i) menu.addItem(id + static_cast<int>(i), text(values[i]), enabled, current == values[i]);
}
template <std::size_t N>
void pick(int id, int first, const std::array<float, N>& values, float& field) {
    const auto i = static_cast<std::size_t>(id - first);
    if (id >= first && i < N) field = values[i];
}
}

// The drum settings submenu; enabled only when the track plays a drum preset.
inline juce::PopupMenu drumMenu(int base, const DrumSettings& d, bool enabled) {
    juce::PopupMenu menu, tune, decay, punch, noise, tone;
    detail::list(tune, base + drumTune, tunes, d.tune, enabled,
                 [](float x) { return x == 0.0f ? juce::String("0 (preset)") : (x > 0 ? "+" : "") + juce::String(x, 0) + " semitones"; });
    detail::list(decay, base + drumDecay, decays, d.decay, enabled, detail::times);
    detail::list(punch, base + drumPunch, amounts, d.punch, enabled, detail::times);
    detail::list(noise, base + drumNoise, amounts, d.noise, enabled, detail::times);
    detail::list(tone, base + drumTone, tones, d.tone, enabled,
                 [](float x) { return x == 0.0f ? juce::String("0 (preset)") : (x > 0 ? "+" : "") + juce::String(x, x == std::round(x) ? 0 : 1) + " octaves"; });
    menu.addSubMenu("Tune", tune, enabled); menu.addSubMenu("Decay", decay, enabled); menu.addSubMenu("Punch", punch, enabled);
    menu.addSubMenu("Noise", noise, enabled); menu.addSubMenu("Tone", tone, enabled);
    menu.addSeparator();
    menu.addItem(base + drumReset, "Reset to the preset", enabled && !d.isDefault());
    return menu;
}

// The string settings submenu; enabled only when the track plays a string preset. Ring is for plucked strings and the
// bow's pressure and speed for bowed ones.
inline juce::PopupMenu stringMenu(int base, const StringSettings& s, bool enabled, bool bowed) {
    juce::PopupMenu menu, position, brightness, ring, stiffness, pressure, speed;
    detail::list(position, base + stringPosition, positions, s.position, enabled, detail::times);
    detail::list(brightness, base + stringBrightness, moves, s.brightness, enabled, detail::moved);
    detail::list(ring, base + stringRing, rings, s.ring, enabled && !bowed, detail::times);
    detail::list(stiffness, base + stringStiffness, stiffnesses, s.stiffness, enabled,
                 [](float x) { return x == 0.0f ? juce::String("+0 (preset)") : "+" + juce::String(x, 4); });
    detail::list(pressure, base + stringPressure, moves, s.pressure, enabled && bowed, detail::moved);
    detail::list(speed, base + stringSpeed, moves, s.speed, enabled && bowed, detail::moved);
    menu.addSubMenu("Position", position, enabled); menu.addSubMenu("Brightness", brightness, enabled);
    menu.addSubMenu("Ring (plucked)", ring, enabled && !bowed); menu.addSubMenu("Stiffness", stiffness, enabled);
    menu.addSubMenu("Bow pressure", pressure, enabled && bowed); menu.addSubMenu("Bow speed", speed, enabled && bowed);
    menu.addSeparator();
    menu.addItem(base + stringReset, "Reset to the preset", enabled && !s.isDefault());
    return menu;
}

// The drum settings a chosen id gives, or nothing when the id is not a drum setting.
inline std::optional<DrumSettings> chooseDrum(int base, int id, DrumSettings d) {
    const int local = id - base;
    if (local < drumReset || local >= drumTone + static_cast<int>(tones.size())) return std::nullopt;
    if (local == drumReset) return DrumSettings{};
    detail::pick(local, drumTune, tunes, d.tune); detail::pick(local, drumDecay, decays, d.decay);
    detail::pick(local, drumPunch, amounts, d.punch); detail::pick(local, drumNoise, amounts, d.noise);
    detail::pick(local, drumTone, tones, d.tone);
    return d;
}

// The string settings a chosen id gives, or nothing when the id is not a string setting, or is the bow on a plucked
// string or ring on a bowed one (as the menu shows them).
inline std::optional<StringSettings> chooseStrings(int base, int id, StringSettings s, bool bowed) {
    const int local = id - base;
    if (local < stringReset || local >= stringSpeed + static_cast<int>(moves.size())) return std::nullopt;
    if (local == stringReset) return StringSettings{};
    if ((local >= stringPressure && !bowed) || (local >= stringRing && local < stringStiffness && bowed)) return std::nullopt;
    detail::pick(local, stringPosition, positions, s.position); detail::pick(local, stringBrightness, moves, s.brightness);
    detail::pick(local, stringRing, rings, s.ring); detail::pick(local, stringStiffness, stiffnesses, s.stiffness);
    detail::pick(local, stringPressure, moves, s.pressure); detail::pick(local, stringSpeed, moves, s.speed);
    return s;
}
}  // namespace alien::sound_menu
