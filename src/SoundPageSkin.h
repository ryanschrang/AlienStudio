#pragma once
// The shape shared by the synth editor's Sound pages for the kinds of sound that have a picture of their own: the
// settings that shape the wave on the left, the envelope and filter on the right, and the picture between them. The
// header's Voice page (MothershipSkin.h) has every control the sounds share.
#include "MothershipSkin.h"
#include <utility>
#include <vector>

namespace alien::soundskin {
namespace desk = synthstation;
namespace station = stock::station;

inline const juce::Rectangle<float> bay{306.0f, 98.0f, 748.0f, 666.0f};

class Page : public desk::Page {
public:
    const std::vector<desk::Part>& parts() const override { return all; }
    juce::Colour lamp() const override { return station::readable(colour(), station::plate()); }

    void paintStill(juce::Graphics& g) const override {
        const auto light = lamp();
        desk::paintPanel(g, {22.0f, 98.0f, 268.0f, 666.0f}, "Shape", light, 274.0f);
        desk::paintPanel(g, {1070.0f, 98.0f, 268.0f, 666.0f}, "Envelope", light, 1322.0f);
        const auto window = station::cut(bay, 26.0f);
        g.setColour(station::screen());
        g.fillPath(window);
        g.setColour(light.withAlpha(0.7f));
        g.strokePath(window, juce::PathStrokeType(2.0f));
        station::write(g, note(), {320.0f, 792.0f, 720.0f, 30.0f}, 18.0f, ui::colours::textDim, juce::Justification::centred, false, 0.06f);
    }
    void paintLive(juce::Graphics& g) const override {
        juce::Graphics::ScopedSaveState state(g);
        g.reduceClipRegion(station::cut(bay, 26.0f));
        paintPicture(g);
    }
    void follow(desk::Desk& on, const Patch& patch) override {
        now = patch;
        on.redraw(bay);
    }

protected:
    // The colour of this sound, the line under the picture, and the picture, from `now`.
    virtual juce::Colour colour() const = 0;
    virtual juce::String note() const = 0;
    virtual void paintPicture(juce::Graphics&) const = 0;
    juce::Colour light() const { return station::lit(colour()); }

    // `shape` are the knobs that make this kind of sound, down the left side.
    Page(std::vector<std::pair<const char*, const char*>> shape, juce::Colour (*knobLamp)()) {
        using desk::Kind;
        const float step = shape.size() > 3 ? 150.0f : 196.0f, height = shape.size() > 3 ? 138.0f : 156.0f;
        for (std::size_t i = 0; i < shape.size(); ++i)
            all.push_back({shape[i].first, Kind::knob, shape[i].second, {56.0f, 152.0f + step * static_cast<float>(i), 200.0f, height}, knobLamp});
        const std::array<std::pair<const char*, const char*>, 6> right{{{"attack", "Attack"}, {"decay", "Decay"}, {"sustain", "Sustain"},
                                                                       {"release", "Release"}, {"cutoff", "Cutoff"}, {"resonance", "Resonance"}}};
        for (std::size_t i = 0; i < right.size(); ++i)
            all.push_back({right[i].first, Kind::knob, right[i].second,
                           {1082.0f + 126.0f * static_cast<float>(i % 2), 160.0f + 196.0f * static_cast<float>(i / 2), 118.0f, 156.0f}, knobLamp});
    }

    // A line through `height(part)`, `part` going from 0 to 1 across the area and the height from -1 to 1.
    template <typename Height> static juce::Path trace(juce::Rectangle<float> area, int steps, Height&& height) {
        juce::Path line;
        for (int i = 0; i <= steps; ++i) {
            const float part = static_cast<float>(i) / static_cast<float>(steps);
            const juce::Point<float> at{area.getX() + area.getWidth() * part, area.getCentreY() - area.getHeight() * 0.5f * static_cast<float>(height(part))};
            if (i == 0) line.startNewSubPath(at); else line.lineTo(at);
        }
        return line;
    }
    static void glowLine(juce::Graphics& g, const juce::Path& line, juce::Colour with, float width) {
        station::glow(g, line, with, 0.06f, 12.0f);
        g.setColour(with);
        g.strokePath(line, juce::PathStrokeType(width, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
    }

    std::vector<desk::Part> all;
    Patch now{};
};
} // namespace alien::soundskin
