#pragma once
// Formation: the synth editor's Sound page for unison sounds. Seven craft for the seven detuned saws, further apart
// the more they are detuned, over their seven waves.
#include "SoundPageSkin.h"

namespace alien::formation {
namespace station = stock::station;
namespace desk = synthstation;
inline juce::Colour lampColour() { return stock::station::readable(ui::colours::accent, stock::station::plate()); }

class Page final : public soundskin::Page {
public:
    Page() : soundskin::Page({{"unisonDetune", "Detune"}}, lampColour) {}
    juce::String name() const override { return "Formation"; }

protected:
    juce::Colour colour() const override { return ui::colours::accent; }
    juce::String note() const override { return "One craft for each of the seven voices. The fleet spreads as Detune goes up."; }
    void paintPicture(juce::Graphics& g) const override {
        const float spread = static_cast<float>(juce::jlimit(0.0, 1.0, now.unisonDetune / 50.0));
        const float middle = soundskin::bay.getCentreX();
        const auto waves = juce::Rectangle<float>(soundskin::bay.getX() + 40.0f, 480.0f, soundskin::bay.getWidth() - 80.0f, 200.0f);
        for (const double offset : unison::spread) {
            const float at = static_cast<float>(offset), away = std::abs(at);
            const float cycles = 9.0f * (1.0f + at * spread * 0.12f);
            const auto line = trace(waves, 420, [&](float part) { return std::sin(juce::MathConstants<float>::twoPi * cycles * part); });
            g.setColour(light().withAlpha(1.0f - 0.55f * away));
            g.strokePath(line, juce::PathStrokeType(1.6f));

            const juce::Point<float> ship{middle + at * (150.0f + 190.0f * spread), 190.0f + away * 190.0f};
            juce::Path craft;
            craft.addEllipse(juce::Rectangle<float>(58.0f, 17.0f).withCentre(ship));
            craft.addCentredArc(ship.x, ship.y - 5.0f, 14.0f, 12.0f, 0.0f, -juce::MathConstants<float>::halfPi, juce::MathConstants<float>::halfPi, true);
            station::glow(g, craft, light(), 0.08f * (1.0f - 0.6f * away), 14.0f);
            g.setColour(light().withAlpha(1.0f - 0.45f * away));
            g.strokePath(craft, juce::PathStrokeType(2.4f));
        }
    }
};
} // namespace alien::formation
