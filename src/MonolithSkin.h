#pragma once
// Monolith Array: the synth editor's Sound page for additive sounds. Eight standing stones, one for each harmonic the
// sound has, each dragged to its level.
#include "SoundPageSkin.h"

namespace alien::monolith {
namespace station = stock::station;
namespace desk = synthstation;
inline juce::Colour lampColour() { return stock::station::readable(ui::colours::danger, stock::station::plate()); }

class Page final : public soundskin::Page {
public:
    Page() : soundskin::Page({{"addFade", "Harmonic fade"}}, lampColour) {
        static constexpr std::array<const char*, 8> keys{"level0", "level1", "level2", "level3", "level4", "level5", "level6", "level7"};
        for (std::size_t i = 0; i < keys.size(); ++i)
            all.push_back({keys[i], desk::Kind::bar, {}, {stoneX(static_cast<int>(i)), 170.0f, 72.0f, 500.0f}, lampColour});
    }
    juce::String name() const override { return "Monolith Array"; }
    static float stoneX(int index) { return soundskin::bay.getX() + 38.0f + 86.0f * static_cast<float>(index); }

protected:
    juce::Colour colour() const override { return ui::colours::danger; }
    juce::String note() const override { return "Each stone is one harmonic. Drag it to set its level."; }
    void paintPicture(juce::Graphics& g) const override {
        g.setColour(light().withAlpha(0.45f));
        g.fillRect(soundskin::bay.getX() + 24.0f, 674.0f, soundskin::bay.getWidth() - 48.0f, 2.0f);
        for (int i = 0; i < 8; ++i)
            stock::station::write(g, juce::String(i + 1), {stoneX(i), 684.0f, 72.0f, 24.0f}, 19.0f, desk::PartLook::words(), juce::Justification::centred, true, 0.04f);
    }
};
} // namespace alien::monolith
