#pragma once
// Beacon: the synth editor's Sound page for pulse sounds. A signal lamp over a row of pulses, lit for as long as each
// pulse is high, with a fainter line at the narrowest that PWM takes it.
#include "SoundPageSkin.h"

namespace alien::beacon {
namespace station = stock::station;
namespace desk = synthstation;
inline juce::Colour lampColour() { return stock::station::readable(ui::colours::warning, stock::station::plate()); }

class Page final : public soundskin::Page {
public:
    Page() : soundskin::Page({{"pulseWidth", "Width"}, {"pwmDepth", "PWM depth"}, {"pwmRate", "PWM rate"}}, lampColour) {}
    juce::String name() const override { return "Beacon"; }
    // The narrowest the pulse gets while PWM moves it, as SynthEngine has it.
    static double narrowest(double width, double depth) { return juce::jlimit(0.05, 0.5, width - depth * (width - 0.05)); }

protected:
    juce::Colour colour() const override { return ui::colours::warning; }
    juce::String note() const override { return "The lamp is lit while the pulse is high. Faint: the narrowest PWM goes."; }
    void paintPicture(juce::Graphics& g) const override {
        const auto area = soundskin::bay.reduced(44.0f, 0.0f);
        const float each = area.getWidth() / 3.0f, high = 340.0f, low = 610.0f;
        const auto wave = [&](float width) {
            juce::Path line;
            line.startNewSubPath(area.getX(), high);
            for (int i = 0; i < 3; ++i) {
                const float x = area.getX() + each * static_cast<float>(i);
                line.lineTo(x + each * width, high); line.lineTo(x + each * width, low);
                line.lineTo(x + each, low); line.lineTo(x + each, high);
            }
            return line;
        };
        const float width = static_cast<float>(now.pulseWidth), least = static_cast<float>(narrowest(now.pulseWidth, now.pwmDepth));
        g.setColour(light().withAlpha(0.32f));
        g.strokePath(wave(least), juce::PathStrokeType(2.0f));
        glowLine(g, wave(width), light(), 5.0f);
        for (int i = 0; i < 3; ++i) {
            const float x = area.getX() + each * (static_cast<float>(i) + width * 0.5f);
            juce::Path beam;
            beam.addQuadrilateral(x - 12.0f, 190.0f, x + 12.0f, 190.0f, x + each * width * 0.5f, high - 8.0f, x - each * width * 0.5f, high - 8.0f);
            g.setColour(light().withAlpha(0.14f));
            g.fillPath(beam);
            juce::Path lamp;
            lamp.addEllipse(x - 16.0f, 160.0f, 32.0f, 32.0f);
            station::glow(g, lamp, light(), 0.14f, 22.0f);
            g.setColour(light());
            g.fillPath(lamp);
        }
    }

};
} // namespace alien::beacon
