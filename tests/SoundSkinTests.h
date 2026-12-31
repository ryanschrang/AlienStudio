#pragma once
// The synth editor's Sound pages that share one shape (SoundPageSkin.h). Each comes with the Voice page, and the two
// together have every control of the standard window.
#include "SynthSkinTests.h"

namespace synthskin {
static void soundSkinChecks(Waveform wave, const char* snapshot) {
    namespace ui = alien::ui;
    ui::StudioLookAndFeel look;
    juce::LookAndFeel::setDefaultLookAndFeel(&look);
    const auto pages = [](alien::SynthPatchEditor& editor) {
        auto all = controlsOf(editor);
        editor.desk()->turnTo(1);
        for (const auto& one : controlsOf(editor)) all.insert(one);
        editor.desk()->turnTo(0);
        return all;
    };
    int found = 0;
    for (int index = 0; index < alien::presetCount; ++index) {
        if (alien::presets[static_cast<std::size_t>(index)].waveform != wave) continue;
        ui::stationFaces = false;
        alien::SynthPatchEditor standard(factory(index), {}, {}, {});
        ui::stationFaces = true;
        alien::SynthPatchEditor skinned(factory(index), {}, {}, {});
        require(standard.desk() == nullptr && skinned.desk() != nullptr && skinned.desk()->pageShown() == 0, "the sound opens on its own page when Field Station is on");
        const auto before = controlsOf(standard);
        auto after = pages(skinned);
        require(after.size() == before.size() + 2, "the two pages have every control of the standard window, and the switch");
        for (const auto& [name, control] : before) {
            require(after.count(name) == 1, "under the same name");
            if (auto* slider = dynamic_cast<juce::Slider*>(control)) {
                auto& other = dynamic_cast<juce::Slider&>(*after[name]);
                require(other.getMinimum() == slider->getMinimum() && other.getMaximum() == slider->getMaximum() && other.getValue() == slider->getValue()
                            && other.getSkewFactor() == slider->getSkewFactor() && other.getTooltip() == slider->getTooltip(), "a knob keeps its range, curve, value and tooltip");
            }
        }
        if (found++ > 0) continue;
        layoutChecks(skinned);
        skinned.desk()->turnTo(1);
        layoutChecks(skinned);
        skinned.desk()->turnTo(0);
        const auto folder = juce::SystemStats::getEnvironmentVariable("ALIEN_SNAPSHOT_DIR", {});
        if (folder.isNotEmpty()) {
            const auto file = juce::File(folder).getChildFile(juce::String(snapshot) + "-graphite.png");
            file.deleteFile();
            juce::FileOutputStream out(file);
            juce::PNGImageFormat().writeImageToStream(skinned.createComponentSnapshot(skinned.getLocalBounds(), true, 1.0f), out);
        }
    }
    require(found > 0, "there is a factory sound of this kind");
    ui::stationFaces = false;
    juce::LookAndFeel::setDefaultLookAndFeel(nullptr);
}
} // namespace synthskin
