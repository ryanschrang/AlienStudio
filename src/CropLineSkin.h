#pragma once
// Crop Line: the synth editor's Sound page for string sounds. A string stretched between two marker posts in a field. A
// plucked string is lifted by a beam where Pluck position says; a bowed one has the beam drawn across it.
#include "SoundPageSkin.h"

namespace alien::cropline {
namespace station = stock::station;
namespace desk = synthstation;
inline juce::Colour lampColour() { return stock::station::readable(ui::colours::accent, stock::station::plate()); }

class Page final : public soundskin::Page {
public:
    explicit Page(bool bowedString)
        : soundskin::Page(bowedString ? std::vector<std::pair<const char*, const char*>>{{"stringBowPressure", "Bow pressure"}, {"stringBowSpeed", "Bow speed"}}
                                      : std::vector<std::pair<const char*, const char*>>{{"stringPosition", "Pluck position"}, {"stringStiffness", "Stiffness"},
                                                                                         {"ring", "Ring time"}, {"hardness", "Hardness"}},
                          lampColour),
          bowed(bowedString) {}
    juce::String name() const override { return "Crop Line"; }

protected:
    juce::Colour colour() const override { return ui::colours::accent; }
    juce::String note() const override {
        return bowed ? "The bow beam: wider is more pressure, longer streaks more speed."
                     : "The beam plucks the string where Pluck position says.";
    }
    void paintPicture(juce::Graphics& g) const override {
        const float left = soundskin::bay.getX() + 60.0f, right = soundskin::bay.getRight() - 60.0f, y = 440.0f;
        for (const float x : {left, right}) {
            juce::Path post;
            post.startNewSubPath(x - 14.0f, 600.0f); post.lineTo(x - 14.0f, 310.0f); post.lineTo(x, 290.0f);
            post.lineTo(x + 14.0f, 310.0f); post.lineTo(x + 14.0f, 600.0f);
            g.setColour(light().withAlpha(0.6f));
            g.strokePath(post, juce::PathStrokeType(2.0f));
        }
        const float at = left + (right - left) * static_cast<float>(bowed ? 0.18 : now.stringPosition);
        const auto beam = stock::station::lit(ui::colours::warning);
        if (bowed) {
            const float half = 8.0f + 34.0f * static_cast<float>(now.stringBowPressure);
            g.setColour(beam.withAlpha(0.22f));
            g.fillRect(at - half, 200.0f, 2.0f * half, y - 200.0f + 40.0f);
            const float streak = 30.0f + 260.0f * static_cast<float>(now.stringBowSpeed);
            g.setColour(beam.withAlpha(0.8f));
            for (int i = 0; i < 3; ++i)
                g.fillRect(at - streak * 0.5f, 250.0f + 44.0f * static_cast<float>(i), streak, 3.0f);
        } else {
            g.setColour(beam.withAlpha(0.8f));
            g.fillRect(at - 2.0f, 200.0f, 4.0f, y - 100.0f - 200.0f);
        }
        juce::Path craft;
        craft.addQuadrilateral(at - 22.0f, 180.0f, at + 22.0f, 180.0f, at + 44.0f, 204.0f, at - 44.0f, 204.0f);
        station::glow(g, craft, beam, 0.1f, 18.0f);
        g.setColour(beam);
        g.fillPath(craft);
        for (const float rise : {-100.0f, -60.0f, 60.0f, 100.0f}) {
            juce::Path pulled;
            pulled.startNewSubPath(left, y); pulled.lineTo(at, y + rise * (bowed ? 0.4f : 1.0f)); pulled.lineTo(right, y);
            g.setColour(light().withAlpha(std::abs(rise) > 80.0f ? 0.25f : 0.45f));
            g.strokePath(pulled, juce::PathStrokeType(1.6f));
        }
        juce::Path string;
        string.startNewSubPath(left, y); string.lineTo(right, y);
        glowLine(g, string, juce::Colours::white, 3.0f);
    }

private:
    bool bowed;
};
} // namespace alien::cropline
