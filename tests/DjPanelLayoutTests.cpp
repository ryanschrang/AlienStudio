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

// Enough of a device to start the DJ audio without hardware.
struct FakeDevice final : juce::AudioIODevice {
    FakeDevice() : juce::AudioIODevice("fake", "fake") {}
    juce::StringArray getOutputChannelNames() override { return {"L", "R"}; }
    juce::StringArray getInputChannelNames() override { return {}; }
    juce::Array<double> getAvailableSampleRates() override { return {48000.0}; }
    juce::Array<int> getAvailableBufferSizes() override { return {512}; }
    int getDefaultBufferSize() override { return 512; }
    juce::String open(const juce::BigInteger&, const juce::BigInteger&, double, int) override { return {}; }
    void close() override {}
    bool isOpen() override { return true; }
    void start(juce::AudioIODeviceCallback*) override {}
    void stop() override {}
    bool isPlaying() override { return true; }
    juce::String getLastError() override { return {}; }
    int getCurrentBufferSizeSamples() override { return 512; }
    double getCurrentSampleRate() override { return 48000.0; }
    int getCurrentBitDepth() override { return 24; }
    juce::BigInteger getActiveOutputChannels() const override { return 3; }
    juce::BigInteger getActiveInputChannels() const override { return 0; }
    int getOutputLatencyInSamples() override { return 0; }
    int getInputLatencyInSamples() override { return 0; }
};

// A file dropped on pad 1 has to end up on the pad, with the real decoder, module and panel.
static void checkSampleLoads(alien::dj::DjModulePanel& panel, alien::dj::DjHostAudio& audio) {
    FakeDevice device;
    audio.audioDeviceAboutToStart(&device);
    juce::TemporaryFile wav(".wav");
    {
        std::unique_ptr<juce::OutputStream> stream = wav.getFile().createOutputStream();
        juce::WavAudioFormat format;
        auto writer = format.createWriterFor(stream, juce::AudioFormatWriterOptions().withSampleRate(44100.0).withNumChannels(2).withBitsPerSample(16));
        juce::AudioBuffer<float> tone(2, 44100);
        for (int c = 0; c < 2; ++c) for (int i = 0; i < 44100; ++i) tone.setSample(c, i, 0.5f * std::sin(0.05f * static_cast<float>(i)));
        check(writer && writer->writeFromAudioSampleBuffer(tone, 0, 44100), "could not write the test sample");
    }
    auto* strip = panel.findChildWithID("sampler");
    juce::TextButton* pad = nullptr;
    for (auto* child : strip->getChildren())
        if (auto* b = dynamic_cast<juce::TextButton*>(child); b && b->getButtonText() == "1  +") pad = b;
    auto* target = dynamic_cast<juce::FileDragAndDropTarget*>(pad);
    check(target != nullptr, "sample pad 1 takes no files");
    if (!target) return;
    target->filesDropped(juce::StringArray{wav.getFile().getFullPathName()}, 0, 0);
    std::vector<float> l(512), r(512);
    float* out[2] = {l.data(), r.data()};
    for (int i = 0; i < 100 && pad->getButtonText() == "1  +"; ++i) {
        juce::MessageManager::getInstance()->runDispatchLoopUntil(50);
        audio.audioDeviceIOCallbackWithContext(nullptr, 0, out, 2, 512, {});
    }
    check(pad->getButtonText() == wav.getFile().getFileNameWithoutExtension(), "pad 1 after loading says '" + pad->getButtonText() + "'");
    pad->onClick();
    float peak = 0.0f;
    for (int i = 0; i < 4; ++i) { audio.audioDeviceIOCallbackWithContext(nullptr, 0, out, 2, 512, {}); for (float v : l) peak = std::max(peak, std::abs(v)); }
    check(peak > 0.1f, "pad 1 played nothing, peak " + juce::String(peak));

    // A file the pads refuse: the pad itself says why, then goes back.
    juce::TemporaryFile tooLong(".wav"), broken(".wav");
    {
        std::unique_ptr<juce::OutputStream> stream = tooLong.getFile().createOutputStream();
        juce::WavAudioFormat format;
        auto writer = format.createWriterFor(stream, juce::AudioFormatWriterOptions().withSampleRate(8000.0).withNumChannels(1).withBitsPerSample(16));
        juce::AudioBuffer<float> silence(1, 61 * 8000);
        silence.clear();
        check(writer && writer->writeFromAudioSampleBuffer(silence, 0, silence.getNumSamples()), "could not write the long sample");
    }
    broken.getFile().replaceWithText("not audio");
    juce::TextButton* second = nullptr;
    for (auto* child : strip->getChildren())
        if (auto* b = dynamic_cast<juce::TextButton*>(child); b && b->getButtonText() == "2  +") second = b;
    check(second != nullptr, "no sample pad 2");
    if (!second) return;
    const auto dropped = [&](const juce::File& file) {
        dynamic_cast<juce::FileDragAndDropTarget*>(second)->filesDropped(juce::StringArray{file.getFullPathName()}, 0, 0);
        for (int i = 0; i < 100 && second->getButtonText() == "2  +"; ++i) juce::MessageManager::getInstance()->runDispatchLoopUntil(50);
        juce::MessageManager::getInstance()->runDispatchLoopUntil(200);   // the panel's refresh must not wipe it
        return second->getButtonText();
    };
    const auto longText = dropped(tooLong.getFile());
    check(longText == "Over 1 minute", "a 61 s file on a pad says '" + longText + "'");
    juce::MessageManager::getInstance()->runDispatchLoopUntil(4500);
    check(second->getButtonText() == "2  +", "the refusal stays on the pad: '" + second->getButtonText() + "'");
    const auto brokenText = dropped(broken.getFile());
    check(brokenText == "Can't load", "an unreadable file on a pad says '" + brokenText + "'");
    audio.audioDeviceStopped();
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
    checkSampleLoads(panel, audio);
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
