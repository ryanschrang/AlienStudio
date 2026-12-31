#pragma once
// Signal Return: the Delay's Field Station picture. A dish sends a ping; each dot is one repeat, smaller and fainter
// by the feedback, and with ping-pong the repeats swap sides. Original vector artwork.
#include "DrawnFace.h"
#include "UiLocale.h"

namespace alien::stock::signalreturn {

inline constexpr int mostEchoes = 8;
inline juce::Colour teal() { return station::lit(ui::colours::accent); }
inline juce::Colour violet() { return station::lit(juce::Colour(0xff9a7bf0)); }
// How loud each repeat is, the first at 1. Repeats under one twentieth are not drawn.
inline std::vector<float> echoes(double feedback) {
    std::vector<float> levels{1.0f};
    for (float level = static_cast<float>(feedback); level > 0.05f && static_cast<int>(levels.size()) < mostEchoes; level *= static_cast<float>(feedback))
        levels.push_back(level);
    return levels;
}

inline void paint(juce::Graphics& g, double feedback, bool pingPong) {
    using namespace ui::colours;
    station::write(g, station::capitals(locale::tr(locale::Id::delayCaption)), {330.0f, 140.0f, 540.0f, 24.0f}, 17.0f, text, juce::Justification::centred);
    const juce::Point<float> dish(366.0f, 350.0f);
    g.setColour(text);
    g.drawEllipse(juce::Rectangle<float>(70.0f, 70.0f).withCentre(dish), 2.4f);
    for (const auto& d : {juce::Point<float>(-14, -8), juce::Point<float>(8, -16), juce::Point<float>(10, 12)})
        g.drawEllipse(juce::Rectangle<float>(12.0f, 12.0f).withCentre(dish + d), 1.8f);
    const auto levels = echoes(feedback);
    auto from = dish;
    for (std::size_t i = 0; i < levels.size(); ++i) {
        const bool low = pingPong && i % 2 == 1;
        const juce::Point<float> at(440.0f + 58.0f * static_cast<float>(i), pingPong ? (low ? 440.0f : 262.0f) : 350.0f);
        const auto colour = (low ? violet() : teal()).withAlpha(0.3f + 0.7f * levels[i]);
        g.setColour(colour.withMultipliedAlpha(0.55f));
        g.drawLine({from, at}, 1.5f);
        const float size = 10.0f + 14.0f * levels[i];
        g.setColour(colour);
        g.fillEllipse(juce::Rectangle<float>(size, size).withCentre(at));
        juce::Path arc;
        arc.addCentredArc(at.x, at.y, size * 0.9f + 8.0f, size * 0.9f + 8.0f, 0.0f, -1.05f, 1.05f, true);
        g.strokePath(arc, juce::PathStrokeType(3.0f));
        from = at;
    }
}

} // namespace alien::stock::signalreturn
