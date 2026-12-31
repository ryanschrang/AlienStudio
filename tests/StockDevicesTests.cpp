// The groundwork for the new stock devices (docs/NEW_DEVICES_PLAN.md): the shared helpers, the standard panel, and the
// checks of DeviceHarness.h, run on a test-only effect and on every registered device.
#include "StockEffectEditors.h"
#include "devices/DeviceSupport.h"
#include "DeviceHarness.h"
#include "TestInstrument.h"
#include "LeyLinesChecks.h"
#include "VortexChecks.h"
#include "PremonitionChecks.h"
#include "DoppelgangerChecks.h"
#include "AfterglowChecks.h"
#include "WhistlerChecks.h"
#include "WhistlerSkinChecks.h"

using namespace alien;
using stock::Effect;

static void require(bool ok, const juce::String& message) {
    if (!ok) { std::cerr << "FAILED: " << message << '\n'; std::exit(1); }
}

// A small effect that is in no catalogue: a short echo with a gain, a mode and a mute.
namespace {
const stock::Info testInfo{"testdevice", "Test Device", "Only in the tests"};
constexpr std::array<locale::Id, 2> testModes{locale::Id::remoteBack, locale::Id::remoteTiming};
constexpr stock::Control testControls[] = {
    {"level", locale::Id::remoteReturnGain},
    {"mode", locale::Id::remoteOffset, testModes},
    {"mute", locale::Id::remotePing},
};
constexpr stock::DeviceText testText{locale::Id::devResetTip, testControls};

enum class Fault { none, notFinite, late, allocates, endless };

class TestDevice final : public Effect {
public:
    explicit TestDevice(Fault f = Fault::none) : Effect(testInfo, layout()), fault(f) {
        level = source("level"); mode = source("mode"); mute = source("mute");
        if (fault == Fault::late) setLatencySamples(64);
    }
    const stock::DeviceText* deviceText() const noexcept override { return &testText; }
    double getTailLengthSeconds() const override { return 0.5; }
    void prepareToPlay(double sampleRate, int) override {
        rate = sampleRate;
        line.setSize(2, std::max(1, static_cast<int>(sampleRate * 0.01)));
        line.clear();
        position = 0;
        if (fault == Fault::late) setLatencySamples(64);
    }
    void processBlock(juce::AudioBuffer<float>& buffer, juce::MidiBuffer&) override {
        juce::ScopedNoDenormals noDenormals;
        auto* left = buffer.getWritePointer(0);
        auto* right = buffer.getWritePointer(1);
        sanitise(left, right, buffer.getNumSamples());
        if (fault == Fault::allocates) { std::vector<float> scratch(64); left[0] += scratch[0]; }
        const float gain = value(mute) > 0.5 ? 0.0f : static_cast<float>(value(level));
        const float feedback = fault == Fault::endless ? 1.0f : value(mode) > 0.5 ? 0.5f : 0.25f;
        for (int i = 0; i < buffer.getNumSamples(); ++i) {
            for (int c = 0; c < 2; ++c) {
                auto* data = c == 0 ? left : right;
                const float echo = line.getSample(c, position);
                line.setSample(c, position, juce::jlimit(-1.0f, 1.0f, data[i] * 0.5f + echo * feedback));
                data[i] = (data[i] * 0.5f + echo) * gain;
                if (fault == Fault::notFinite) data[i] = std::numeric_limits<float>::quiet_NaN();
            }
            position = (position + 1) % line.getNumSamples();
        }
    }

private:
    static juce::AudioProcessorValueTreeState::ParameterLayout layout() {
        juce::AudioProcessorValueTreeState::ParameterLayout l;
        l.add(stock::floatParameter("level", "Level", {0, 1, 0}, 1, stock::percentFormat()));
        l.add(std::make_unique<juce::AudioParameterChoice>(juce::ParameterID{"mode", 1}, "Mode", juce::StringArray{"One", "Two"}, 0));
        l.add(std::make_unique<juce::AudioParameterBool>(juce::ParameterID{"mute", 1}, "Mute", false));
        return l;
    }
    Fault fault;
    Source level, mode, mute;
    juce::AudioBuffer<float> line;
    int position{};
};

struct Head final : juce::AudioPlayHead {
    PositionInfo info;
    juce::Optional<PositionInfo> getPosition() const override { return info; }
};
} // namespace

static void songTimeChecks() {
    devices::BeatClock clock;
    clock.prepare(48000.0);
    const auto free = clock.advance(nullptr, 24000), next = clock.advance(nullptr, 24000);
    require(!free.playing && free.ppq == 0.0 && free.bpm == 120.0 && std::abs(next.ppq - 1.0) < 1.0e-9, "with no play head, time runs at 120");
    Head head;
    head.info.setBpm(90.0); head.info.setIsPlaying(false);
    const auto stopped = clock.advance(&head, 32000);
    require(!stopped.playing && stopped.bpm == 90.0 && std::abs(stopped.ppq - 2.0) < 1.0e-9, "stopped: runs on at the project tempo");
    head.info.setIsPlaying(true); head.info.setPpqPosition(8.0);
    auto now = clock.advance(&head, 32000);
    require(now.playing && now.ppq == 8.0 && now.jumped, "starting the transport is a jump to the song position");
    head.info.setPpqPosition(9.0);
    now = clock.advance(&head, 32000);
    require(now.ppq == 9.0 && !now.jumped, "playing on is not a jump");
    head.info.setPpqPosition(4.0);
    require(clock.advance(&head, 32000).jumped, "a loop is a jump");
    head.info.setIsPlaying(false);
    now = clock.advance(&head, 32000);
    require(!now.jumped && std::abs(now.ppq - 5.0) < 1.0e-9, "stopping carries on from where it was");
}

static void scaleChecks() {
    constexpr std::uint16_t cMajor = 0x0ab5;   // C D E F G A B
    require(devices::scaleStep(60, 2, cMajor) == 64, "C plus two steps is E");
    require(devices::scaleStep(64, 2, cMajor) == 67, "E plus two steps is G");
    require(devices::scaleStep(60, -1, cMajor) == 59, "C minus one step is B");
    require(devices::scaleStep(60, 7, cMajor) == 72, "seven steps is an octave");
    require(devices::scaleStep(60, 0, cMajor) == 60 && devices::nearestScaleNote(61, cMajor) == 60, "a note outside snaps, ties down");
    require(devices::scaleStep(60, 3, 0) == 63 && devices::inScale(61, 0), "no scale: chromatic");
    require(devices::inScale(-1, cMajor), "notes below zero wrap");
    require(devices::rootAtOrAbove(48, 2) == 50 && devices::rootAtOrAbove(50, 2) == 50, "the root at or above");
}

static void randomAndSmoothingChecks() {
    devices::Random a(devices::seedFrom(60, devices::songTick(4.0))), b(devices::seedFrom(60, devices::songTick(4.0 + 1.0e-9)));
    devices::Random c(devices::seedFrom(61, devices::songTick(4.0)));
    bool same = true, different = false;
    float low = 1.0f, high = 0.0f;
    for (int i = 0; i < 1000; ++i) {
        const float x = a.unit(), y = b.unit(), z = c.unit();
        same = same && x == y;
        different = different || x != z;
        low = std::min(low, x); high = std::max(high, x);
    }
    require(same && different, "one seed, one sequence");
    require(low >= 0.0f && low < 0.05f && high > 0.95f && high < 1.0f, "covers 0 to 1");
    devices::Smoother glide;
    glide.prepare(1000.0, 0.01);
    glide.snap(0.0f); glide.aim(1.0f);
    for (int i = 0; i < 10; ++i) glide.next();
    require(std::abs(glide.value() - 0.632f) < 0.01f, "63 % after its time");
    for (int i = 0; i < 1000; ++i) glide.next();
    require(glide.value() == 1.0f, "arrives exactly");
}

static void harnessChecks() {
    const auto clean = harness::check([] { return std::make_unique<TestDevice>(); });
    for (const auto& failure : clean) std::cerr << "  test device: " << failure << '\n';
    require(clean.empty(), "a sound device passes every check");
    const auto fails = [](Fault fault, const std::string& what) {
        const auto found = harness::check([fault] { return std::make_unique<TestDevice>(fault); });
        require(std::find(found.begin(), found.end(), what) != found.end(), juce::String("the harness reports: ") + what);
    };
    fails(Fault::notFinite, "output is not finite");
    fails(Fault::late, "reports latency");
    fails(Fault::allocates, "allocates in processBlock");
    fails(Fault::endless, "still sounding after its reported tail");
}

static void panelChecks() {
    TestDevice device;
    std::unique_ptr<juce::AudioProcessorEditor> editor(device.createEditor());
    auto* panel = dynamic_cast<stock::DeviceEditor*>(editor.get());
    require(panel != nullptr, "a device with deviceText gets the standard panel");
    require(panel->controlCount() == 3 && panel->knobCount() == 1, "one control per parameter");
    for (std::size_t i = 0; i < panel->controlCount(); ++i) {
        const auto box = panel->getLocalArea(panel->control(i).getParentComponent(), panel->control(i).getBounds());
        require(!box.isEmpty() && panel->getLocalBounds().contains(box), "every control is on the panel");
    }
    auto* menu = dynamic_cast<juce::ComboBox*>(&panel->control(1));
    require(menu != nullptr && menu->getNumItems() == 2 && menu->getItemText(1) == locale::tr(testModes[1]), "choices in the language in use");
    device.parameters.getParameter("mode")->setValue(1.0f);   // as host automation does, telling no listener
    device.parameters.getParameter("mute")->setValue(1.0f);
    panel->refreshFromParameters();
    require(menu->getSelectedItemIndex() == 1 && dynamic_cast<juce::Button&>(panel->control(2)).getToggleState(),
            "the panel follows automation");
}

using testing_instrument::TestSynth;

// Plays `events` (all at the start of the block) into a prepared synth and renders one block.
struct Rig {
    TestSynth synth;
    juce::AudioBuffer<float> buffer{2, 512};
    juce::MidiBuffer midi;
    Rig() {
        synth.setRateAndBufferSizeDetails(48000.0, 512);
        synth.prepareToPlay(48000.0, 512);
    }
    void send(const juce::MidiMessage& message, int at = 0) { midi.addEvent(message, at); }
    void block() { synth.processBlock(buffer, midi); midi.clear(); }
    void blocks(int n) { while (n-- > 0) block(); }
    void on(int note, int channel = 1, int at = 0) { send(juce::MidiMessage::noteOn(channel, note, 1.0f), at); }
    void off(int note, int channel = 1) { send(juce::MidiMessage::noteOff(channel, note)); }
    void cc(int number, int value, int channel = 1) { send(juce::MidiMessage::controllerEvent(channel, number, value)); }
    const TestSynth::Told& voice(int note) {
        const int v = synth.voiceOf(note);
        require(v >= 0, "note " + juce::String(note) + " is sounding");
        return synth.told[static_cast<std::size_t>(v)];
    }
};

static void voiceChecks() {
    Rig r;
    r.on(60, 1, 100);
    r.block();
    require(r.buffer.getMagnitude(0, 100) == 0.0f && r.buffer.getMagnitude(100, 412) > 0.01f, "a note starts where it falls in the block");
    r.off(60); r.blocks(8);
    require(r.synth.activeVoices() == 0 && r.buffer.getMagnitude(0, 512) == 0.0f, "a released voice ends and is freed");
    for (int note : {60, 62, 64, 65}) r.on(note);
    r.block();
    r.on(67); r.block();
    require(r.synth.activeVoices() == 4 && r.synth.voiceOf(60) < 0 && r.voice(67).stolen, "a fifth note takes the oldest voice");
    r.off(64); r.block();
    r.on(69); r.block();
    require(r.synth.voiceOf(64) < 0 && r.synth.voiceOf(62) >= 0, "a released voice goes before a held one");
    r.on(69); r.block();
    require(r.synth.activeVoices() == 4, "the same key again reuses its voice");
}

static void pedalChecks() {
    Rig r;
    r.cc(64, 127); r.on(60); r.block();
    r.off(60); r.blocks(8);
    require(!r.voice(60).releasing && !r.voice(60).note.held, "the pedal holds a released key");
    for (int note : {62, 64, 65}) r.on(note);
    r.block();
    r.on(67); r.block();
    require(r.synth.voiceOf(60) < 0, "a pedal-held voice is taken before a finger-held one");
    r.off(67); r.cc(64, 0); r.block();
    require(r.voice(67).releasing && !r.voice(62).releasing, "lifting the pedal releases what only it held");
    r.cc(64, 127, 1); r.on(70, 3); r.block();
    r.off(70, 3); r.block();
    require(!r.voice(70).releasing, "the master channel's pedal holds every channel");
}

static void expressionChecks() {
    Rig r;
    r.on(60); r.send(juce::MidiMessage::pitchWheel(1, 16383)); r.block();
    require(std::abs(r.voice(60).note.bend - 2.0f) < 0.001f, "bend is two semitones unless told otherwise");
    r.send(juce::MidiMessage::pitchWheel(1, 8192));
    // MPE as the host sends it: a member channel's range of 48 semitones, its bend, pressure and slide, then the note.
    for (const auto& pair : {std::pair{101, 0}, std::pair{100, 0}, std::pair{6, 48}, std::pair{38, 0}, std::pair{101, 127}, std::pair{100, 127}})
        r.cc(pair.first, pair.second, 2);
    r.send(juce::MidiMessage::pitchWheel(2, 8192 + 4096));
    r.send(juce::MidiMessage::channelPressureChange(2, 127));
    r.cc(74, 127, 2);
    r.on(72, 2); r.on(76, 3); r.block();
    require(std::abs(r.voice(72).note.pitch() - 96.0) < 0.001, "an MPE note bends by its channel's range");
    require(r.voice(72).note.pressure == 1.0f && r.voice(72).note.slide == 1.0f, "pressure and slide reach their note");
    require(r.voice(76).note.bend == 0.0f && r.voice(76).note.pressure == 0.0f && r.voice(76).note.slide == 0.0f, "and no other");
    r.send(juce::MidiMessage::pitchWheel(1, 16383)); r.cc(1, 127); r.block();
    require(std::abs(r.voice(76).note.bend - 2.0f) < 0.001f && std::abs(r.voice(72).note.bend - 26.0f) < 0.01f, "the master channel bends every note");
    require(r.voice(76).note.modWheel == 1.0f, "and its mod wheel reaches every note");
    r.off(72, 2); r.block();
    r.send(juce::MidiMessage::pitchWheel(2, 0)); r.block();
    require(std::abs(r.voice(72).note.bend - 26.0f) < 0.01f, "a released note keeps the bend it left with");
    r.send(juce::MidiMessage::aftertouchChange(3, 76, 64)); r.block();
    require(std::abs(r.voice(76).note.pressure - 64.0f / 127.0f) < 0.001f, "key pressure reaches its key");
    r.cc(121, 0, 3); r.cc(121, 0); r.block();
    require(r.voice(76).note.bend == 0.0f && r.voice(76).note.modWheel == 0.0f, "reset all controllers");
}

static void panicChecks() {
    Rig r;
    r.cc(64, 127); r.on(60); r.on(62, 2); r.block();
    r.off(60); r.cc(123, 0); r.cc(123, 0, 2); r.block();
    require(r.voice(60).releasing && r.voice(62).releasing, "all notes off releases held and pedalled notes");
    r.blocks(8);
    require(r.synth.activeVoices() == 0, "no stuck notes");
    r.cc(64, 127); r.on(60); r.on(62, 5); r.block();
    for (int channel = 1; channel <= 16; ++channel) {   // the host's panic
        r.send(juce::MidiMessage::allSoundOff(channel));
        r.send(juce::MidiMessage::allNotesOff(channel));
    }
    r.block();
    require(r.synth.activeVoices() == 0 && r.buffer.getMagnitude(0, 512) == 0.0f, "panic silences at once");
    r.on(60); r.block();
    r.off(60); r.blocks(8);
    require(r.synth.activeVoices() == 0, "and no pedal is left down");
    r.on(60); r.block();
    r.synth.reset();
    require(r.synth.activeVoices() == 0, "reset ends every note");
    const juce::uint8 sysex[] = {0xf0, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 0xf7};
    r.midi.addEvent(sysex, static_cast<int>(sizeof(sysex)), 0);
    r.block();
    require(r.synth.activeVoices() == 0, "system messages are passed over");
}

static void instrumentHostChecks() {
    TestSynth synth;
    require(synth.acceptsMidi() && synth.getTotalNumInputChannels() == 0 && synth.getTotalNumOutputChannels() == 2, "MIDI in, stereo out");
    std::unique_ptr<juce::AudioProcessorEditor> editor(synth.createEditor());
    require(dynamic_cast<stock::DeviceEditor*>(editor.get()) != nullptr, "an instrument gets the standard panel");
    const auto found = harness::check([] { return std::make_unique<TestSynth>(); });
    for (const auto& failure : found) std::cerr << "  test synth: " << failure << '\n';
    require(found.empty(), "the test instrument passes every device check");
}

int main() {
    juce::ScopedJuceInitialiser_GUI juce;
    harness::install();
    songTimeChecks();
    scaleChecks();
    randomAndSmoothingChecks();
    panelChecks();
    harnessChecks();
    voiceChecks();
    pedalChecks();
    expressionChecks();
    panicChecks();
    instrumentHostChecks();
    leylines_checks::run(&require);
    vortex_checks::run(&require);
    premonition_checks::run(&require);
    doppel_checks::run(&require);
    afterglow_checks::run(&require);
    whistler_checks::run(&require);
    whistler_skin_checks::run(&require);
    int checked = 0;
    for (const auto& info : stock::catalog) {   // every registered device with the standard wording
        const auto make = [&info] { return stock::create(info.id); };
        require(make() != nullptr, juce::String("no factory for ") + info.id);
        if (make()->deviceText() == nullptr) continue;
        harness::Budget budget;
        if (juce::String(info.id) == "afterglow") budget.letGo = {"hold"};
        // Two slices of sixteen seconds, stereo, 16 bits: 25 MB at 192 kHz.
        if (juce::String(info.id) == "premonition") budget.bytes = 26 * 1024 * 1024;
        const auto found = harness::check(make, budget);
        for (const auto& failure : found) std::cerr << "  " << info.id << ": " << failure << '\n';
        require(found.empty(), juce::String(info.id) + " passes the device checks");
        ++checked;
    }
    for (const auto& info : stock::instrumentCatalog) {
        const auto make = [&info] { return stock::createInstrument(info.id); };
        require(make() != nullptr, juce::String("no factory for ") + info.id);
        if (make()->deviceText() == nullptr) continue;
        const auto found = harness::check(make);
        for (const auto& failure : found) std::cerr << "  " << info.id << ": " << failure << '\n';
        require(found.empty(), juce::String(info.id) + " passes the device checks");
        ++checked;
    }
    std::cout << "stock device tests passed (" << checked << " registered devices checked)\n";
    return 0;
}
