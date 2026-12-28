#pragma once
// Landing Lock: Pitch Correct's Field Station picture. The rungs are the notes it may land on; the red trace is the
// voice and the white one is where it lands. Original vector artwork.
#include "DrawnFace.h"
#include "PianoRollScale.h"
#include "UiLocale.h"

namespace alien::stock::landinglock {

inline constexpr int points = 90;
struct Trace { std::array<float, points> heard{}, landing{}; };   // MIDI notes, 0 for none; newest last
inline void push(Trace& t, float heard, float landing) {
    std::move(t.heard.begin() + 1, t.heard.end(), t.heard.begin());
    std::move(t.landing.begin() + 1, t.landing.end(), t.landing.begin());
    t.heard.back() = heard; t.landing.back() = landing;
}
inline juce::Colour green() { return station::lit(ui::colours::accent); }
// The pitch classes it may land on (bit 0 is C) for a key and scale, or the project's when those are in use.
inline std::uint16_t classes(int key, int scale, std::uint16_t project) {
    if ((project & 0x0fff) != 0) return static_cast<std::uint16_t>(project & 0x0fff);
    std::uint16_t mask = scaleMask(static_cast<ScaleType>(juce::jlimit(0, 9, scale))), out = 0;
    if (mask == 0) mask = 0x0fff;
    for (int i = 0; i < 12; ++i) if ((mask >> i) & 1u) out |= static_cast<std::uint16_t>(1u << ((i + key) % 12));
    return out;
}
inline juce::String noteName(float midi) {
    static const char* names[] = {"C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B"};
    return midi > 0.0f ? juce::String(names[((juce::roundToInt(midi) % 12) + 12) % 12]) : juce::String("-");
}

inline void paint(juce::Graphics& g, const Trace& trace, std::uint16_t allowed) {
    // Twelve rows, C at the bottom; a note sits on its class's row whatever its octave.
    const auto y = [](float midi) {
        const float cls = midi - 12.0f * std::floor((midi + 0.5f) / 12.0f);
        return 534.0f - 33.0f * cls;
    };
    for (int i = 0; i < 12; ++i) {
        const bool on = (allowed >> i) & 1u;
        const float row = 534.0f - 33.0f * static_cast<float>(i);
        station::write(g, noteName(static_cast<float>(60 + i)), {330.0f, row - 9.0f, 34.0f, 18.0f}, 14.0f, on ? green() : ui::colours::textDim.withAlpha(0.45f),
                       juce::Justification::centredLeft, true);
        g.setColour(on ? green().withAlpha(0.45f) : ui::colours::lineStrong.withAlpha(0.25f));
        g.fillRect(370.0f, row - 1.0f, 500.0f, on ? 2.0f : 1.0f);
    }
    for (int which = 0; which < 2; ++which) {
        const auto& notes = which == 0 ? trace.heard : trace.landing;
        juce::Path path;
        float last = 0.0f;
        for (int i = 0; i < points; ++i) {
            const float note = notes[static_cast<std::size_t>(i)], x = 372.0f + 5.5f * static_cast<float>(i);
            if (note > 0.0f) {
                if (last > 0.0f && std::abs(y(note) - y(last)) < 200.0f) path.lineTo(x, y(note));
                else path.startNewSubPath(x, y(note));
                path.lineTo(x + 2.0f, y(note));
            }
            last = note;
        }
        g.setColour(which == 0 ? station::lit(juce::Colour(0xffe8605a)) : ui::colours::text);
        g.strokePath(path, juce::PathStrokeType(which == 0 ? 2.0f : 3.0f));
    }
    if (const float now = trace.landing.back(); now > 0.0f) {   // the lander over the note it is landing on
        juce::Path craft;
        craft.addPolygon({868.0f, y(now)}, 4, 1.0f);
        g.setColour(station::lit(ui::colours::warning));
        g.fillRoundedRectangle(856.0f, y(now) - 9.0f, 24.0f, 10.0f, 4.0f);
        g.fillEllipse(862.0f, y(now) - 14.0f, 12.0f, 10.0f);
    }
}

} // namespace alien::stock::landinglock
