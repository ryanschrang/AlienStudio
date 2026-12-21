// DJ-07: the DJ window's controls are where they should be. Builds the real panel against the real module and
// checks that every control of a deck is a child of that deck, inside it, and overlapping none of its siblings,
// at the design size and larger. (A deck's EQ sliders once ended up on the window instead of the deck.)
#include "DjModulePanel.h"
#include <iostream>

static int failures = 0;
static void check(bool ok, const juce::String& message) { if (!ok) { std::cerr << "FAILED: " << message << '\n'; ++failures; } }

static juce::String describe(juce::Component& c) {
    juce::String text = c.getName();
    if (auto* b = dynamic_cast<juce::Button*>(&c)) text = "button " + b->getButtonText();
    else if (auto* l = dynamic_cast<juce::Label*>(&c)) text = "label " + l->getText();
    else if (dynamic_cast<juce::Slider*>(&c)) text = "slider";
    return text + " " + c.getBounds().toString();
}

static void checkChildren(juce::Component& parent, const juce::String& where) {
    for (int i = 0; i < parent.getNumChildComponents(); ++i) {
        auto* a = parent.getChildComponent(i);
        if (!a->isVisible()) continue;
        check(!a->getBounds().isEmpty() && parent.getLocalBounds().contains(a->getBounds()), where + ": outside or empty: " + describe(*a));
        for (int j = i + 1; j < parent.getNumChildComponents(); ++j) {
            auto* b = parent.getChildComponent(j);
            check(!b->isVisible() || !a->getBounds().intersects(b->getBounds()), where + ": " + describe(*a) + " overlaps " + describe(*b));
        }
    }
}

static int sliders(juce::Component& parent) {
    int n = 0;
    for (auto* c : parent.getChildren()) if (dynamic_cast<juce::Slider*>(c)) ++n;
    return n;
}

int main(int argc, char** argv) {
    if (argc < 2) { std::cerr << "usage: DjPanelLayoutTests <AlienDJ library>\n"; return 2; }
    juce::ScopedJuceInitialiser_GUI gui;
    alien::dj::ModuleLoader module;
    AlienDjHost host{};
    host.structSize = sizeof(host);
    host.abiVersion = ALIEN_DJ_ABI_VERSION;
    host.settingsDirUtf8 = "";
    const auto loaded = module.load(std::filesystem::u8path(argv[1]), host);
    if (!module.loaded()) { std::cerr << "FAILED: module: " << loaded.message << '\n'; return 1; }

    alien::CueOutputControls cue;
    alien::dj::DjFxChain fx;
    alien::dj::DjRecorder recorder;
    alien::dj::DjTrackDecoder decoder;
    alien::dj::DjHostAudio audio(module.api(), module.instance(), cue, &fx, &recorder);
    alien::dj::DjPanelServices services{&module, &audio, &decoder};
    services.fx = &fx;
    services.recorder = &recorder;
    alien::dj::DjModulePanel panel(loaded, services);

    for (const auto size : {juce::Point<int>{panel.getWidth(), panel.getHeight()}, juce::Point<int>{1700, 1200}}) {
        panel.setSize(size.x, size.y);
        const auto at = juce::String(size.x) + "x" + juce::String(size.y);
        checkChildren(panel, "window " + at);
        check(sliders(panel) == 4, "window " + at + ": crossfader, master, headphone level and mix only, found " + juce::String(sliders(panel)));
        if (auto* strip = panel.findChildWithID("sampler")) {
            checkChildren(*strip, "sampler " + at);
            check(sliders(*strip) == 1, "sampler: one level slider");
        } else check(false, "no sampler");
        for (const char* id : {"deck0", "deck1"}) {
            auto* deck = panel.findChildWithID(id);
            check(deck != nullptr, juce::String("no ") + id);
            if (!deck) continue;
            checkChildren(*deck, juce::String(id) + " " + at);
            // Tempo, volume, gain, three EQ bands, filter and three effect dry/wet.
            check(sliders(*deck) == 10, juce::String(id) + ": expected 10 sliders, found " + juce::String(sliders(*deck)));
        }
    }
    if (argc > 2) {   // optional: save a picture of the window, to look at it without the app
        alien::ui::StudioLookAndFeel look;
        panel.setLookAndFeel(&look);
        panel.setSize(1200, 1080);
        juce::File out(juce::File::getCurrentWorkingDirectory().getChildFile(argv[2]));
        out.deleteFile();
        juce::FileOutputStream stream(out);
        juce::PNGImageFormat().writeImageToStream(panel.createComponentSnapshot(panel.getLocalBounds()), stream);
        panel.setLookAndFeel(nullptr);
    }
    if (failures == 0) std::cout << "DjPanelLayoutTests passed\n";
    return failures == 0 ? 0 : 1;
}
