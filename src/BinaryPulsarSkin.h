#pragma once
// Binary Pulsar: the synth editor's Sound page for two-operator FM. A small star shaking a big one, with rings as wide
// as the Index, over the wave the two make at the start of a note.
#include "SoundPageSkin.h"

namespace alien::binarypulsar {
namespace station = stock::station;
namespace desk = synthstation;
inline juce::Colour lampColour() { return stock::station::readable(ui::colours::solo, stock::station::plate()); }

class Page final : public soundskin::Page {
public:
    Page() : soundskin::Page({{"fmRatio", "Ratio"}, {"fmIndex", "Index"}, {"fmDecay", "FM decay"}}, lampColour) {}
    juce::String name() const override { return "Binary Pulsar"; }

protected:
    juce::Colour colour() const override { return ui::colours::solo; }
    juce::String note() const override { return "The small star shakes the big one. The rings are as wide as the Index."; }
    void paintPicture(juce::Graphics& g) const override {
        const juce::Point<float> centre{soundskin::bay.getCentreX(), 300.0f};
        const float reach = 120.0f + 9.0f * static_cast<float>(juce::jlimit(0.0, 20.0, now.fmIndex));
        for (int i = 0; i < 4; ++i) {
            const float wide = reach * (1.0f - 0.16f * static_cast<float>(i));
            g.setColour(light().withAlpha(0.6f - 0.11f * static_cast<float>(i)));
            g.drawEllipse(juce::Rectangle<float>(2.0f * wide, 0.9f * wide).withCentre(centre), 1.8f);
        }
        juce::Path big;
        big.addEllipse(juce::Rectangle<float>(150.0f, 150.0f).withCentre(centre));
        station::glow(g, big, light(), 0.08f, 26.0f);
        g.setColour(light().withAlpha(0.75f));
        g.fillPath(big);
        juce::Path small;
        small.addEllipse(juce::Rectangle<float>(46.0f, 46.0f).withCentre(centre.translated(reach, 0.0f)));
        station::glow(g, small, stock::station::lit(ui::colours::warning), 0.12f, 20.0f);
        g.setColour(stock::station::lit(ui::colours::warning));
        g.fillPath(small);

        const auto room = juce::Rectangle<float>(soundskin::bay.getX() + 40.0f, 520.0f, soundskin::bay.getWidth() - 80.0f, 180.0f);
        const float ratio = static_cast<float>(now.fmRatio), index = static_cast<float>(now.fmIndex);
        const auto line = trace(room, 1000, [&](float part) {
            const float phase = juce::MathConstants<float>::twoPi * 4.0f * part;
            return std::sin(phase + index * std::sin(phase * ratio));
        });
        g.setColour(juce::Colours::white.withAlpha(0.9f));
        g.strokePath(line, juce::PathStrokeType(2.0f));
    }
};
} // namespace alien::binarypulsar
