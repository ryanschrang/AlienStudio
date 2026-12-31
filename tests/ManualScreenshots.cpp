// Draws the user manual's pictures of the Tools windows, the chord track and the step grid from the real components,
// so that they can be made again after a change without opening the app or an audio device. Not a test: it is left out
// of the default build and of CTest.
//   tools/agent_build.sh build ManualScreenshots
//   build-rel/Release/ManualScreenshots.exe docs/manual/screenshots <AlienDJ library>
#include "AssistantHost.h"
#include "ChordPadsPanel.h"
#include "ChordVoicingEditor.h"
#include "CircleOfFifths.h"
#include "DjModulePanel.h"
#include "NoteEditorView.h"
#include "SessionPlayersPanel.h"
#include "TimelineView.h"
#include <cmath>
#include <cstdlib>
#include <filesystem>
#include <iostream>
#include <memory>
#include <set>
#include <tuple>

using namespace alien;

static void require(bool ok, const juce::String& message) {
    if (!ok) { std::cerr << "FAILED: " << message << '\n'; std::exit(1); }
}
static void pump(int ms) { juce::MessageManager::getInstance()->runDispatchLoopUntil(ms); }

static juce::File folder;
static void save(juce::Component& c, const juce::String& name, float scale = 1.5f, juce::Rectangle<int> area = {}) {
    // The windows' own background, which the dialog around a panel paints in the app.
    const auto picture = c.createComponentSnapshot(area.isEmpty() ? c.getLocalBounds() : area, true, scale);
    juce::Image page(juce::Image::RGB, picture.getWidth(), picture.getHeight(), true, juce::SoftwareImageType());
    {
        juce::Graphics g(page);   // what it draws reaches the page when it is destroyed
        g.fillAll(ui::colours::surface);
        g.drawImageAt(picture, 0, 0);
    }
    std::set<juce::uint32> colours;
    for (int y = 0; y < page.getHeight(); y += 3) for (int x = 0; x < page.getWidth(); x += 3) colours.insert(page.getPixelAt(x, y).getARGB());
    require(colours.size() > 12, name + " shows something");
    const auto file = folder.getChildFile(name + ".png");
    file.deleteFile();
    juce::FileOutputStream out(file);
    require(out.openedOk() && juce::PNGImageFormat().writeImageToStream(page, out), "can write " + file.getFullPathName());
    std::cout << name << ' ' << page.getWidth() << 'x' << page.getHeight() << '\n';
}
static juce::Component* find(juce::Component& parent, const juce::String& name) {
    for (auto* child : parent.getChildren()) {
        if (child->getName() == name) return child;
        if (auto* inside = find(*child, name)) return inside;
    }
    return nullptr;
}
static void click(juce::Component& parent, const juce::String& name) {
    auto* button = dynamic_cast<juce::Button*>(find(parent, name));
    require(button != nullptr && button->isEnabled(), "can click " + name);
    button->triggerClick();
    pump(300);
}
static void choose(juce::Component& parent, const juce::String& name, const juce::String& item) {
    auto* box = dynamic_cast<juce::ComboBox*>(find(parent, name));
    require(box != nullptr, "there is a " + name + " list");
    for (int i = 0; i < box->getNumItems(); ++i)
        if (box->getItemText(i) == item) { box->setSelectedItemIndex(i, juce::sendNotificationSync); return; }
    require(false, name + " offers " + item);
}

static constexpr std::int64_t bar = timeline::ticksPerBar;

// Eight bars in C major with a verse, a chorus and a band, as the manual's examples describe.
static void songPictures(const juce::File& pack) {
    auto engine = std::make_unique<ToneEngine>();
    engine->prepare(48000);
    ProjectController controller(*engine);
    controller.pushDocumentToEngine();
    command::CommandEngine commands(controller);
    ChordShape withB;
    withB.bass = 11;
    require(commands.batch({command::SetProjectScale{0, static_cast<int>(ScaleType::major)}, command::SetSongLoop{0, 8 * bar, true},
                            command::AddSongSection{0, 4 * bar, "Verse", 2}, command::AddSongSection{4 * bar, 8 * bar, "Chorus", 5},
                            command::AddSongChord{0, bar, 0, ChordType::major}, command::AddSongChord{bar, 2 * bar, 7, ChordType::major, timeline::newId(), withB},
                            command::AddSongChord{2 * bar, 3 * bar, 9, ChordType::minor}, command::AddSongChord{3 * bar, 4 * bar, 5, ChordType::major},
                            command::AddSongChord{4 * bar, 5 * bar, 5, ChordType::major}, command::AddSongChord{5 * bar, 6 * bar, 7, ChordType::major},
                            command::AddSongChord{6 * bar, 7 * bar, 0, ChordType::major}, command::AddSongChord{7 * bar, 8 * bar, 9, ChordType::minor}},
                           "Song").ok, "the song's chords");
    {
        auto host = assistant::projectHost(controller, *engine, [] {});
        host.canPlay = [] { return true; };
        host.loadKey = [](assistant::Provider) { return juce::String(); };
        host.saveKey = [](assistant::Provider, const juce::String&) { return true; };
        host.send = [](const assistant::Request&, std::shared_ptr<std::atomic<bool>>, assistant::Answer) {};
        const auto settings = juce::File::createTempFile("assistant.json");
        assistant::Panel panel(std::move(host), settings);
        click(panel, "Colour chord 3");
        click(panel, "Lock chord");
        pump(1800);   // the previewed chord ends
        save(panel, "chord-assistant");
        settings.deleteFile();
    }
    {
        session_player::Panel panel(controller, [] {}, pack);
        for (const char* player : {"Drums", "Bass", "Keys"}) {
            choose(panel, "Player", player);
            choose(panel, "Style", "Rock");
            click(panel, "Add part");
        }
        save(panel, "session-players");
    }
    {
        TimelineView view(controller);
        view.setSize(1180, 560);
        view.refresh();
        view.timelineCanvas().zoomToFit();
        pump(100);
        save(view, "chord-track");
    }
}

static void chordPictures() {
    {
        chord_pads::State state;
        chord_pads::Panel::Host host;
        host.project = [] { return ProjectMusicalScale{true, 0, ScaleType::major}; };
        host.changed = [](const chord_pads::State&) {};
        host.pad = [](int, float) {};
        host.keyDown = [](int) { return false; };
        chord_pads::Panel panel(host, state);
        save(panel, "chord-pads");
    }
    {
        timeline::SongChord chord{1, 0, bar, 0, ChordType::major, {}};
        chord.shape.bass = 4;
        ChordVoicingEditor editor(chord);
        save(editor, "chord-voicing", 2.0f);
    }
    {
        CircleOfFifths circle({true, 0, ScaleType::major});
        save(circle, "circle-of-fifths", 2.0f);
    }
}

static void stepPicture() {
    auto engine = std::make_unique<ToneEngine>();
    engine->prepare(48000);
    ProjectController controller(*engine);
    controller.pushDocumentToEngine();
    command::CommandEngine(controller).execute(command::SetProjectScale{0, static_cast<int>(ScaleType::major)});
    PianoRollEditor roll;
    NoteEditorView view(controller, roll);
    view.setSize(1180, 640);
    PianoRollPattern pattern;
    pattern.loopSteps = 32;
    // The manual's bass line: the root on steps 1, 4 and 7 and the fifth on step 11.
    for (const auto& [step, pitch, velocity] : std::initializer_list<std::tuple<int, int, float>>{{0, 48, 0.93f}, {3, 48, 0.72f}, {6, 48, 0.76f}, {10, 55, 0.82f}}) {
        PianoRollNote note;
        note.pitch = pitch;
        note.startStep = step;
        note.lengthSteps = 1.0;
        note.velocity = velocity;
        note.id = static_cast<std::uint32_t>(pattern.notes.size() + 1);
        pattern.notes.push_back(note);
    }
    roll.setPattern(pattern);
    view.showSteps();
    pump(100);
    save(view, "step-grid", 1.25f);
}

struct SilentDevice final : juce::AudioIODevice {
    SilentDevice() : juce::AudioIODevice("silent", "silent") {}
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

static constexpr int trackBeats = 192;

// A plain track made of a kick, a bass and a chord, with quiet and loud parts, so the decks have something to show.
static juce::File writeTrack(const juce::File& where, const juce::String& name, double bpm, int root) {
    constexpr double rate = 48000.0;
    const int frames = static_cast<int>(trackBeats * 60.0 / bpm * rate);
    juce::AudioBuffer<float> audio(2, frames);
    for (int i = 0; i < frames; ++i) {
        const double seconds = i / rate, beat = seconds * bpm / 60.0, within = (beat - std::floor(beat)) * 60.0 / bpm;
        const int part = static_cast<int>(beat) / 32;
        const float kick = part == 0 || part == 3 ? 0.0f : 0.75f * static_cast<float>(std::sin(2.0 * 3.14159265 * (50.0 * within + 4.0 * (1.0 - std::exp(-30.0 * within)))) * std::exp(-9.0 * within));
        double chord = 0.0;
        const int step = std::array<int, 4>{0, 9, 5, 7}[static_cast<std::size_t>(static_cast<int>(beat) / 8 % 4)];
        const int third = step == 9 ? 3 : 4;
        for (const int tone : {0, third, 7}) chord += std::sin(2.0 * 3.14159265 * 440.0 * std::pow(2.0, (root + step + tone - 69) / 12.0) * seconds);
        const float pad = static_cast<float>(chord) * (part == 3 ? 0.05f : 0.09f);
        audio.setSample(0, i, kick + pad);
        audio.setSample(1, i, kick + pad);
    }
    const auto file = where.getChildFile(name + ".wav");
    std::unique_ptr<juce::OutputStream> stream = file.createOutputStream();
    juce::WavAudioFormat format;
    auto writer = format.createWriterFor(stream, juce::AudioFormatWriterOptions().withSampleRate(rate).withNumChannels(2).withBitsPerSample(16));
    require(writer && writer->writeFromAudioSampleBuffer(audio, 0, frames), "can write a track");
    return file;
}

static void djPicture(const char* library) {
    dj::ModuleLoader module;
    AlienDjHost host{};
    host.structSize = sizeof(host);
    host.abiVersion = ALIEN_DJ_ABI_VERSION;
    host.settingsDirUtf8 = "";
    const auto loaded = module.load(std::filesystem::u8path(library), host);
    require(module.loaded(), "the DJ module loads: " + juce::String(loaded.message));
    CueOutputControls cue;
    dj::DjFxChain fx;
    dj::DjRecorder recorder;
    dj::DjTrackDecoder decoder;
    dj::DjHostAudio audio(module.api(), module.instance(), cue, &fx, &recorder);
    dj::DjPanelServices services{&module, &audio, &decoder};
    services.fx = &fx;
    services.recorder = &recorder;
    dj::DjModulePanel panel(loaded, services);
    SilentDevice device;
    audio.audioDeviceAboutToStart(&device);
    std::vector<float> l(512), r(512);
    float* out[2] = {l.data(), r.data()};
    const auto play = [&](int blocks) { for (int i = 0; i < blocks; ++i) audio.audioDeviceIOCallbackWithContext(nullptr, 0, out, 2, 512, {}); };
    const auto tracks = juce::File::getSpecialLocation(juce::File::tempDirectory).getChildFile("alien-manual-" + juce::Uuid().toString());
    require(tracks.createDirectory().wasOk(), "a folder for the tracks");
    const std::array<juce::File, 2> files{writeTrack(tracks, "Night Signal", 124.0, 57), writeTrack(tracks, "Far Side", 122.0, 60)};
    for (int d = 0; d < 2; ++d) {
        auto* target = dynamic_cast<juce::FileDragAndDropTarget*>(panel.findChildWithID("deck" + juce::String(d)));
        require(target != nullptr, "a deck takes files");
        target->filesDropped({files[static_cast<std::size_t>(d)].getFullPathName()}, 0, 0);
        AlienDjState state{};
        for (int i = 0; i < 400 && !(state.deck[d].bpm > 0); ++i) { pump(50); play(1); module.api().state(module.instance(), &state); }
        require(state.deck[d].bpm > 0, "deck " + juce::String(d) + " has a tempo");
        // Hot cues at the start of three parts, then on into the track.
        const auto at = [](double beat) { return beat / trackBeats; };
        for (int k = 0; k < 3; ++k) {
            panel.send(ALIEN_DJ_CMD_SEEK, d, at(32.0 * (k + (k > 0 ? 1 : 0))));
            play(2);
            panel.send(ALIEN_DJ_CMD_HOT_CUE_SET, d, 0.0, k);
            play(2);
        }
        panel.send(ALIEN_DJ_CMD_SEEK, d, at(d == 0 ? 72.0 : 32.0));
        play(2);
    }
    panel.setSize(1200, 1080);
    pump(400);
    panel.refreshNow();
    save(panel, "dj", 1.5f);
    auto* deck = panel.findChildWithID("deck0");
    auto* sampler = panel.findChildWithID("sampler");
    require(deck != nullptr && sampler != nullptr, "the DJ window has a deck and a sampler");
    save(panel, "dj-deck", 2.0f, deck->getBounds());
    save(panel, "dj-mixer", 1.5f, panel.getLocalBounds().withTop(sampler->getY()));
    audio.audioDeviceStopped();
    tracks.deleteRecursively();
}

int main(int argc, char** argv) {
    if (argc < 3) { std::cerr << "usage: ManualScreenshots <folder> <AlienDJ library>\n"; return 2; }
    juce::ScopedJuceInitialiser_GUI gui;
    folder = juce::File::getCurrentWorkingDirectory().getChildFile(juce::String::fromUTF8(argv[1]));
    require(folder.createDirectory().wasOk(), "the folder exists");
    ui::StudioLookAndFeel look;
    juce::LookAndFeel::setDefaultLookAndFeel(&look);
    songPictures(juce::File(ALIEN_STARTER_PACK_DIR));
    chordPictures();
    stepPicture();
    djPicture(argv[2]);
    juce::LookAndFeel::setDefaultLookAndFeel(nullptr);
    return 0;
}
