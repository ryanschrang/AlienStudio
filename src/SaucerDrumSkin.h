#pragma once
// Saucer Skin: the synth editor's Sound page for drum sounds. The hull of a saucer is the drum head, struck by a stick,
// with the hit's fade under it from the Decay.
#include "SoundPageSkin.h"

namespace alien::saucerdrum {
namespace station = stock::station;
namespace desk = synthstation;
inline juce::Colour lampColour() { return stock::station::readable(ui::colours::danger, stock::station::plate()); }

class Page final : public soundskin::Page {
public:
    Page() : soundskin::Page({{"fxDrive", "Drive"}, {"fxCrush", "Bit crush"}}, lampColour) {}
    juce::String name() const override { return "Saucer Skin"; }

protected:
    juce::Colour colour() const override { return ui::colours::danger; }
    juce::String note() const override { return "The hull is the drum head. The trace below fades as long as Decay says."; }
    void paintPicture(juce::Graphics& g) const override {
        const juce::Point<float> centre{soundskin::bay.getCentreX(), 330.0f};
        for (int i = 5; i > 0; --i) {
            const float wide = 58.0f * static_cast<float>(i);
            g.setColour(light().withAlpha(0.95f - 0.14f * static_cast<float>(i)));
            g.drawEllipse(juce::Rectangle<float>(2.0f * wide, 0.9f * wide).withCentre(centre), 3.0f);
        }
        juce::Path struck;
        struck.addEllipse(juce::Rectangle<float>(52.0f, 24.0f).withCentre(centre));
        const auto warm = stock::station::lit(ui::colours::warning);
        station::glow(g, struck, warm, 0.14f, 20.0f);
        g.setColour(warm);
        g.fillPath(struck);
        g.setColour(juce::Colours::white.withAlpha(0.9f));
        g.drawLine({centre.x - 130.0f, 140.0f, centre.x - 8.0f, centre.y - 6.0f}, 9.0f);

        const auto room = juce::Rectangle<float>(soundskin::bay.getX() + 40.0f, 540.0f, soundskin::bay.getWidth() - 80.0f, 170.0f);
        const float fade = 0.06f + 0.5f * static_cast<float>(juce::jlimit(0.0, 1.0, std::sqrt(now.decay / 4.0)));
        glowLine(g, trace(room, 700, [&](float part) { return std::exp(-part / fade) * std::sin(juce::MathConstants<float>::twoPi * 16.0f * part); }),
                 stock::station::lit(ui::colours::accent), 2.4f);
    }
};
} // namespace alien::saucerdrum
