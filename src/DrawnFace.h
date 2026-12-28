#pragma once
// The layout the later Field Station faces share: a header read-out, a plate of knobs on each side, one picture in the
// middle and switches under it. Each face brings its own picture.
#include "FieldStation.h"

namespace alien::stock::drawn {

inline const juce::Rectangle<float> display{306.0f, 104.0f, 588.0f, 528.0f}, art{318.0f, 116.0f, 564.0f, 448.0f},
    readout{918.0f, 24.0f, 240.0f, 54.0f}, footArea{40.0f, 660.0f, 520.0f, 36.0f},
    leftPlate{18.0f, 98.0f, 270.0f, 542.0f}, rightPlate{912.0f, 98.0f, 270.0f, 542.0f};

// The switches sit in a row along the bottom of the display: `count` of them, this one `i`.
inline juce::Rectangle<float> switchArea(std::size_t i, std::size_t count) {
    const float width = std::min(150.0f, (540.0f - 12.0f * static_cast<float>(count - 1)) / static_cast<float>(count));
    const float row = width * static_cast<float>(count) + 12.0f * static_cast<float>(count - 1);
    return {600.0f - row * 0.5f + (width + 12.0f) * static_cast<float>(i), 574.0f, width, 38.0f};
}

inline void paintStill(juce::Graphics& g, const juce::String& effectName, const juce::String& face, juce::Colour lamp, juce::Colour second,
                       const juce::String& leftHeading, const juce::String& rightHeading) {
    using station::Corners;
    station::paintBody(g, effectName, face, lamp);
    station::paintDisplay(g, display, lamp, second, [] {});
    station::paintPlate(g, station::cut(leftPlate, Corners{10.0f, 22.0f, 22.0f, 10.0f}));
    station::paintPlate(g, station::cut(rightPlate, Corners{22.0f, 10.0f, 10.0f, 22.0f}));
    station::paintHeading(g, leftHeading, 38.0f, 123.0f, 258.0f, lamp);
    station::paintHeading(g, rightHeading, 932.0f, 123.0f, 1156.0f, lamp);
    station::paintReadout(g, readout, 9.0f);
    station::paintHead(g, 56.0f, 678.0f, 0.34f, ui::colours::accent, station::screen());
    for (const auto& [x, y] : std::initializer_list<std::pair<float, float>>{{30.0f, 111.0f}, {276.0f, 121.0f}, {30.0f, 627.0f}, {1170.0f, 111.0f},
                                                                              {924.0f, 121.0f}, {1170.0f, 627.0f}})
        station::paintScrew(g, x, y);
}

} // namespace alien::stock::drawn
