#pragma once
// The "Sound / Voice" switch in the header of the synth editor's Field Station window (Desk in FieldStationSynth.h).
#include "SynthSkinTests.h"

namespace synthskin {
// A small Sound page: two controls that the Voice page has too, dressed in another way, and one of them asleep.
class SwitchTestPage final : public desk::Page {
public:
    juce::String name() const override { return "Test page"; }
    juce::Colour lamp() const override { return ship::mainLamp(); }
    const std::vector<desk::Part>& parts() const override {
        static const std::vector<desk::Part> all{{"cutoff", desk::Kind::knob, "Filter", {60.0f, 200.0f, 116.0f, 126.0f}, ship::volumeLamp},
                                                 {"attack", desk::Kind::knob, "Start", {260.0f, 200.0f, 116.0f, 126.0f}, ship::mainLamp}};
        return all;
    }
    void paintStill(juce::Graphics&) const override {}
    void paintLive(juce::Graphics&) const override {}
    void follow(desk::Desk& on, const Patch&) override { on.sleep("attack", true); }
};

static void pageSwitchChecks() {
    namespace locale = alien::locale;
    alien::ui::StudioLookAndFeel look;
    juce::LookAndFeel::setDefaultLookAndFeel(&look);
    alien::ui::stationFaces = true;
    {
        int auditions = 0;
        alien::SynthPatchEditor editor(factory(firstOf(Waveform::saw)), [&](Patch, bool) { ++auditions; }, {}, {});
        editor.setSize(1360, 860);
        auto& face = *editor.desk();
        const auto has = [&](const char* name) { return controlsOf(editor).count(name) == 1; };
        const auto knob = [&](const char* name) -> juce::Slider& { return dynamic_cast<juce::Slider&>(*controlsOf(editor).at(name)); };
        const auto tab = [&](const char* name) -> juce::TextButton& { return dynamic_cast<juce::TextButton&>(*controlsOf(editor).at(name)); };
        const auto press = [&](const char* name) { clickButton(tab(name)); };
        const auto picture = [&] { return editor.createComponentSnapshot(editor.getLocalBounds(), true, 1.0f); };
        const auto differs = [](const juce::Image& a, const juce::Image& b, juce::Rectangle<int> r) {
            for (int y = r.getY(); y < r.getBottom(); ++y) for (int x = r.getX(); x < r.getRight(); ++x) if (a.getPixelAt(x, y) != b.getPixelAt(x, y)) return true;
            return false;
        };
        const auto whole = controlsOf(editor);
        require(!has("Sound") && !has("Voice"), "a sound with one page has no page switch");

        face.show(std::make_unique<SwitchTestPage>(), std::make_unique<ship::Page>("OPERATOR FM"));
        require(has("Sound") && has("Voice") && face.pageShown() == 0, "a sound with two pages has the switch and opens on its own page");
        require(tab("Sound").getToggleState() && !tab("Voice").getToggleState() && tab("Sound").getRadioGroupId() != 0, "the switch says which page is shown");
        require(tab("Sound").getTooltip().isNotEmpty() && tab("Voice").getTooltip().isNotEmpty(), "and what each page is for");
        require(controlsOf(editor).size() == 7, "its page shows its own controls, the foot and the switch");
        layoutChecks(editor);
        const auto title = juce::Rectangle<int>(505, 20, 350, 64);
        const auto sound = picture();
        const double cutoff = knob("Cutoff (Hz)").getValue();
        require(station::KnobLook::nameOf(knob("Cutoff (Hz)")) == "Filter" && station::KnobLook::lampOf(knob("Attack (s)")) == alien::ui::colours::textFaint, "a page names and lights its controls");
        const auto words = tab("Sound").getBounds().getUnion(tab("Voice").getBounds());
        require(!words.intersects(juce::Rectangle<int>(116, 14, 160, 74)) && !words.intersects(title), "the switch is clear of the names beside it");

        press("Voice");
        require(face.pageShown() == 1 && tab("Voice").getToggleState() && !tab("Sound").getToggleState(), "a press turns to the other page");
        auto voice = controlsOf(editor);
        for (const auto& [name, control] : whole) require(voice.count(name) == 1 && voice[name] == control, "which has every control the Mothership has, and the same ones");
        require(voice.size() == whole.size() + 2, "and no others but the switch");
        require(station::KnobLook::nameOf(knob("Cutoff (Hz)")) == "Cutoff" && station::KnobLook::lampOf(knob("Attack (s)")) == ship::volumeLamp(),
                "a control takes the look of the page it is on, and is only asleep where that page says so");
        layoutChecks(editor);
        const auto other = picture();
        require(differs(sound, other, title), "the header names the page");

        knob("Cutoff (Hz)").setValue(1234.0, juce::sendNotificationSync);
        require(auditions == 1, "turning a page plays nothing; turning a knob does");
        press("Voice");
        require(face.pageShown() == 1, "a second press of the same half changes nothing");
        press("Sound");
        require(face.pageShown() == 0 && controlsOf(editor).size() == 7 && std::abs(knob("Cutoff (Hz)").getValue() - 1234.0) < 0.5 && cutoff != 1234.0, "and back, with the settings kept");
        require(station::KnobLook::nameOf(knob("Cutoff (Hz)")) == "Filter" && station::KnobLook::lampOf(knob("Attack (s)")) == alien::ui::colours::textFaint && auditions == 1, "in the first page's look");

        face.show(std::make_unique<ship::Page>());
        require(!has("Sound") && controlsOf(editor).size() == whole.size(), "a page on its own takes the switch away again");

        // Mothership says which sound it is the Voice page of.
        require(ship::Page().soundShown(Waveform::sine) == "SINE" && ship::Page().soundShown(Waveform::saw) == "SAW" && ship::Page().soundShown(Waveform::square) == "SQUARE", "on its own it names the wave");
        for (const char* name : {"OPERATOR FM", "WAVETABLE", "STRUCK"}) {
            const ship::Page page(name);
            const auto at = page.soundWords();
            require(page.soundShown(Waveform::operators) == name, "as a Voice page it names the sound it was given");
            require(juce::GlyphArrangement::getStringWidth(station::lettering(at.soundSize, true, 0.1f), name) <= at.sound.getWidth()
                        && juce::GlyphArrangement::getStringWidth(station::lettering(at.layerSize), "SQUARE LAYER") <= at.layer.getWidth() && !at.sound.intersects(at.layer),
                    "in full, clear of the layer's name");
        }

        // The words follow the language.
        locale::setLanguage(locale::Language::spanish);
        face.show(std::make_unique<SwitchTestPage>(), std::make_unique<ship::Page>("OPERATOR FM"));
        require(has("Sonido") && has("Voz"), "the switch is translated");
        for (const char* name : {"Sonido", "Voz"})
            require(juce::GlyphArrangement::getStringWidth(station::lettering(static_cast<float>(tab(name).getHeight()) * 0.42f, true, 0.04f), name) < static_cast<float>(tab(name).getWidth() - 10), "and fits");
        locale::setLanguage(locale::Language::english);

        if (const char* directory = std::getenv("ALIEN_SNAPSHOT_DIR")) {
            juce::File(directory).createDirectory();
            for (int i = 0; i < 2; ++i)
                for (const bool light : {false, true}) {
                    alien::ui::applyPalette(light ? alien::ui::frostStudioPalette() : alien::ui::graphitePalette());
                    look.applyCurrentColours();
                    face.show(std::make_unique<SwitchTestPage>(), std::make_unique<ship::Page>("OPERATOR FM"));
                    face.turnTo(i);
                    juce::FileOutputStream out(juce::File(directory).getChildFile("switch-" + juce::String(i) + (light ? "-frost" : "") + ".png"));
                    out.setPosition(0); out.truncate();
                    juce::PNGImageFormat().writeImageToStream(picture(), out);
                }
            alien::ui::applyPalette(alien::ui::graphitePalette());
        }
    }
    alien::ui::stationFaces = false;
    juce::LookAndFeel::setDefaultLookAndFeel(nullptr);
    std::cout << "PASS: the synth window's Sound / Voice switch turns between two pages and keeps every setting\n";
}
} // namespace synthskin
