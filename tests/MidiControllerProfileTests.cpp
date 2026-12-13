#include "MidiControllerProfile.h"
#include "MidiPadBank.h"
#include "LaunchpadX.h"
#include "MackieControl.h"
#include <vector>
#include <cstdlib>
#include <iostream>
using namespace alien;
static void check(bool value,const char* message){if(!value){std::cerr<<message<<'\n';std::exit(1);}}
static void checkLaunchpadX() {
    using namespace launchpad_x;
    check(isDawPortName("LPX MIDI") && isDawPortName("Launchpad X LPX DAW In")
        && !isDawPortName("MIDIIN2 (LPX MIDI)") && !isDawPortName("MIDIOUT2 (LPX MIDI)")
        && !isDawPortName("Launchpad Mini DAW"), "find the DAW interface without taking the Windows performance port");
    check(dawMode(true) == SysEx{0xf0, 0, 0x20, 0x29, 2, 0x0c, 0x10, 1, 0xf7}
        && dawMode(false)[7] == 0 && sessionLayout[6] == 0, "Launchpad X opens Session mode and restores standalone");
    check(padNumber(0, 0) == 81 && padNumber(7, 7) == 18 && sceneButton(0) == 89, "Launchpad X top-to-bottom pad layout");

    Session session;
    session.resize(9, 10);
    check(session.handle({0x90, 81, 127}) == Action{Action::clip, 0, 0}, "top-left pad launches first clip");
    check(!session.handle({0x90, 81, 0}) && !session.handle({0x80, 81, 64})
        && !session.handle({0x91, 81, 127}), "release or wrong channel does not launch clips");
    check(session.handle({0xb0, 89, 127}) == Action{Action::scene, 0, 0}, "top scene button launches first scene");

    session.handle({0xb0, right, 127});
    session.handle({0xb0, down, 127});
    session.handle({0xb0, right, 127});
    check(session.trackOffset() == 8 && session.sceneOffset() == 8, "banks clamp to last partial page");
    check(session.handle({0x90, 81, 127}) == Action{Action::clip, 8, 8}
        && !session.handle({0x90, 82, 127}) && !session.handle({0x90, 61, 127}), "partial page excludes missing cells");
    check(session.handle({0xb0, 79, 127}) == Action{Action::scene, 0, 9}
        && !session.handle({0xb0, 69, 127}), "scene launches track the scene bank");

    std::vector<Midi> feedback;
    auto state = ClipState::queued;
    const auto render = [&] {
        session.refresh([&](int track, int scene) {
            check(track == 8 && (scene == 8 || scene == 9), "feedback only reads in-bounds clip states");
            return scene == 8 ? state : ClipState::offline;
        }, [&](Midi message) { feedback.push_back(message); });
    };
    render();
    check(feedback.size() == 76 && feedback[0] == Midi{0x90, 81, 13}
        && feedback[1] == Midi{0x90, 82, 0}, "connect publishes queued and empty RGB pad feedback");
    feedback.clear();
    render();
    check(feedback.empty(), "unchanged snapshots send no duplicate MIDI");
    state = ClipState::playing;
    render();
    check(feedback == std::vector<Midi>{{0x90, 81, 21}}, "queue-to-playing sends only the changed LED");
    session.resize(3, 4);
    check(session.trackOffset() == 0 && session.sceneOffset() == 0, "deleting tracks or scenes clamps banks");
    session.reset();
    check(!session.handle({0x90, 81, 127}), "new device session starts clear");
}

static void checkMcuMixer() {
    using namespace mcu;
    check(isPortName("MCU Pro") && isPortName("Mackie Control Universal") && !isPortName("MCU Pro XT")
          && !isPortName("Keyboard") && !isPortName("Mackie Control HUI"), "identify unambiguous MCU main ports");
    constexpr std::array<std::uint8_t, 18> request{0xf0, 0, 0, 0x66, 0x14, 1, 'A', 'B', 'C', 'D', 'E', 'F', 'G', 1, 2, 3, 4, 0xf7};
    const auto reply = connectionReply(request);
    check(reply && *reply == std::array<std::uint8_t, 18>{0xf0, 0, 0, 0x66, 0x14, 2, 'A', 'B', 'C', 'D', 'E', 'F', 'G', 5, 5, 123, 47, 0xf7},
          "reply to a documented MCU connection query");
    auto malformed = request;
    malformed[16] = 0x80;
    check(!connectionReply(malformed) && !connectionReply(deviceQuery), "ignore incomplete and non-MIDI handshake data");
    check(faderMessage(8, 8193) == Midi{0xe8, 1, 64}
          && faderGain(0, 2) == 0 && faderGain(lastPosition, 2) == 2
          && faderPosition(faderGain(8193, 2), 2) == 8193, "14-bit fader bytes and gain mapping round-trip");
    const auto text = lcdText("Long Track");
    check(text == LcdText{'L', 'o', 'n', 'g', ' ', 'T', ' '}
          && lcdMessage(5, true, text) == std::array<std::uint8_t, 15>{0xf0, 0, 0, 0x66, 0x14, 0x12, 91, 'L', 'o', 'n', 'g', ' ', 'T', ' ', 0xf7},
          "position and pad each scribble-strip field");

    Mixer mixer;
    mixer.resize(10);
    std::array<Track, 10> tracks{101, 102, 103, 104, 105, 106, 107, 108, 109, 110};
    const auto resolve = [&tracks](int row) { return tracks[static_cast<std::size_t>(row)]; };
    check(!mixer.handle({0xe0, 1, 64}, resolve), "ignore fader movement from a motor or an untouched control");
    mixer.handle({0x90, touchFirst, 127}, resolve);
    auto first = mixer.handle({0xe0, 1, 64}, resolve);
    check(first && first->kind == Action::fader && first->track == 101 && first->value == 8193 && first->gesture != 0,
          "touch gates a full-resolution fader gesture");
    std::swap(tracks[0], tracks[1]);
    const auto moved = mixer.handle({0xe0, 2, 64}, resolve);
    check(moved && moved->track == 101 && moved->gesture == first->gesture, "a held fader follows the track identity during reordering");
    mixer.handle({0x90, bankRight, 127}, resolve);
    check(mixer.trackOffset() == 0, "banking waits until the track fader is released");
    mixer.handle({0x80, touchFirst, 64}, resolve);
    mixer.handle({0x90, bankRight, 0}, resolve);
    mixer.handle({0x90, bankRight, 127}, resolve);
    check(mixer.trackOffset() == 8 && mixer.handle({0x90, muteFirst, 127}, resolve) == Action{Action::mute, 109}
          && !mixer.handle({0x90, soloFirst + 2, 127}, resolve), "partial banks target only present tracks");
    check(!mixer.handle({0x90, muteFirst, 127}, resolve), "a repeated button press cannot toggle mute twice");
    mixer.handle({0x80, muteFirst, 1}, resolve);
    check(mixer.handle({0x90, muteFirst, 127}, resolve) == Action{Action::mute, 109}, "release allows the next button press");
    check(mixer.handle({0xb0, panFirst, 0x43}, resolve) == Action{Action::pan, 109, -3}
          && !mixer.handle({0xb0, panFirst, 0x40}, resolve), "decode relative pan movements");
    check(mixer.handle({0x90, play, 127}, resolve) == Action{Action::start}
          && mixer.handle({0x90, stop, 127}, resolve) == Action{Action::stop}
          && mixer.handle({0x90, record, 127}, resolve) == Action{Action::record}
          && !mixer.handle({0x90, play, 0}, resolve), "dispatch transport presses and ignore releases");
    mixer.handle({0x90, touchFirst + masterStrip, 127}, resolve);
    const auto master = mixer.handle({0xe8, 127, 127}, resolve);
    check(master && master->kind == Action::master && master->value == lastPosition && master->gesture != first->gesture,
          "the independent master fader carries its own gesture");
    check(!mixer.handle({0xe9, 127, 127}, resolve), "ignore unsupported fader channels");

    ActionBatch batch;
    std::vector<Action> edits;
    const auto apply = [&](const Action& action) { edits.push_back(action); };
    batch.push(*first, apply);
    batch.push(*master, apply);
    batch.push(*moved, apply);
    batch.push(Action{Action::mute, 109}, apply);
    check(edits == std::vector<Action>{*moved, *master, {Action::mute, 109}},
          "a burst applies one move per fader gesture before the next button command");

    std::vector<std::vector<std::uint8_t>> feedback;
    double gain = 1.0;
    Transport transport{true, false, false};
    const auto render = [&] {
        mixer.refresh([&](int row) {
            check(row >= 8 && row < 10, "feedback reads only available bank rows");
            return Strip{resolve(row), "Track " + std::to_string(row + 1), "0.0", gain, 0.0, row == 8, false, row == 8};
        }, 1.0, 4.0, transport, [&](const auto& bytes) { feedback.emplace_back(bytes.begin(), bytes.end()); });
    };
    const auto contains = [&](const auto& bytes) {
        return std::find(feedback.begin(), feedback.end(), std::vector<std::uint8_t>(bytes.begin(), bytes.end())) != feedback.end();
    };
    render();
    check(contains(faderMessage(0, faderPosition(1.0, 2.0))) && contains(faderMessage(7, 0))
          && !contains(faderMessage(8, faderPosition(1.0, 4.0)))
          && contains(lcdMessage(0, false, lcdText("Track 9"))) && contains(led(muteFirst, true)) && contains(led(play, true)),
          "connect publishes motor positions, names and lamps, without moving the held master");
    feedback.clear();
    render();
    check(feedback.empty(), "steady state produces no repeating feedback");
    mixer.handle({0x90, touchFirst, 127}, resolve);
    gain = 0.5;
    render();
    check(feedback.size() == 1 && contains(faderMessage(1, faderPosition(0.5, 2.0))),
          "external gain changes update the other motor while the touched strip stays under the user");
    feedback.clear();
    mixer.handle({0x90, touchFirst, 0}, resolve);
    mixer.handle({0x90, touchFirst + masterStrip, 0}, resolve);
    transport = {false, false, true};
    render();
    check(contains(faderMessage(0, faderPosition(0.5, 2.0))) && contains(faderMessage(8, faderPosition(1.0, 4.0)))
          && contains(led(play, false)) && contains(led(record, true)), "release resynchronizes motors and count-in lights Record");
    mixer.reset();
    mixer.resize(10);
    check(mixer.trackOffset() == 0 && !mixer.handle({0xe0, 0, 64}, resolve), "reconnect clears bank and held gestures");
}

static void checkMidiPadBank() {
    using Bank = MidiPadBank;
    Bank bank;
    Bank::HeldNotes notes;
    bank.applyLayout(Bank::Layout::apcMiniMk2);
    check(bank.press(0, 56) == Bank::forward, "an inactive pad bank preserves normal input");
    bank.setMode(Bank::Mode::drums);
    check(notes.route(bank, 0, 56, true).current == 0 && bank.takeHits() == 1, "APC Mini MK2 triggers the first pad");
    bank.applyLayout(Bank::Layout::mpd218);
    check(notes.route(bank, 0, 56, false).current == 0, "a held pad releases through its old mapping");
    check(bank.press(9, 36) == 0 && bank.press(0, 36) == Bank::forward,
        "MPD218 channel-10 notes match without capturing the same note on channel 1");

    bank.setMode(Bank::Mode::clips);
    bank.applyLayout(Bank::Layout::launchpad);
    check(notes.route(bank, 0, 82, true).current == Bank::consume && bank.takeClip() == 1,
        "a Launchpad Programmer pad queues its clip and suppresses note playback");
    check(notes.route(bank, 0, 82, false).current == Bank::consume && bank.takeClip() == -1,
        "pad release does not launch a second clip");
    bank.learn(3);
    check(notes.route(bank, 5, 70, true).current == Bank::consume && bank.takeLearned(),
        "learn consumes one press and reads it once on the message thread");
    check(bank.binding(3) == 5 * 128 + 70 && bank.takeClip() == -1, "learn saves both channel and note without firing the pad");
    check(notes.route(bank, 5, 70, false).current == Bank::consume, "the learn note does not leak on release");
    bank.setBinding(4, bank.binding(3));
    check(bank.binding(3) == Bank::unmapped && bank.press(5, 70) == Bank::consume && bank.takeClip() == 4,
        "a newly assigned pad takes over an existing mapping");
    check(bank.press(0, 128) == Bank::forward, "invalid MIDI data cannot index the pad bank");

    Bank mpk;
    mpk.setMode(Bank::Mode::clips);
    check(mpk.press(9, 36, 100, true) == Bank::consume && mpk.takeClip() == 0, "MPK performance pad launches without manual setup");
    check(mpk.press(0, 36, 100, true) == Bank::forward && mpk.press(9, 36, 100, false) == Bank::forward,
        "MPK defaults leave its keybed and other ports alone");
    check(mpk.press(9, 44, 100, true) == Bank::forward, "bank B is outside an eight-pad layout");
    mpk.setCount(16);
    check(mpk.press(9, 44, 100, true) == Bank::consume && mpk.takeClip() == 8, "16-pad layout uses MPK bank B");
    mpk.setBinding(0, Bank::unmapped);
    check(mpk.press(9, 36, 100, true) == Bank::forward, "explicit Unmap disables the automatic pad");
    mpk.applyLayout(Bank::Layout::mpkMini);
    check(mpk.press(9, 51, 88) == Bank::consume && mpk.takeClip() == 15, "the named preset maps the final bank B pad");
    mpk.setMode(Bank::Mode::synth);
    check(notes.route(mpk, 9, 36, true, 73).current == Bank::consume
        && notes.route(mpk, 9, 36, false).current == Bank::consume
        && mpk.takeSynth(0) == 73 && mpk.takeSynth(0) == 0, "a fast hardware tap preserves instrument audition velocity once");
    check(mpk.press(9, 39, 80) == Bank::consume, "synth pad is queued");
    mpk.setMode(Bank::Mode::clips);
    check(mpk.takeSynth(3) == 0, "mode change clears a pending synth audition");
    mpk.setCount(4);
    check(mpk.press(9, 40) == Bank::forward && mpk.binding(4) >= 0, "smaller layouts hide pads without erasing bindings");
    check(Bank::sceneBankStart(1, 16) == 16 && Bank::synthNote(15) == 75, "bank pages and instrument pitches");
}

int main(){
    checkLaunchpadX();
    checkMcuMixer();
    checkMidiPadBank();
    check(recognizeMidiController("MPK mini 3")==MidiControllerFamily::mpkMini,"recognize MPK mini");
    check(recognizeMidiController("Akai MPK mini Plus")==MidiControllerFamily::mpkMiniPlus,"recognize Plus");
    check(recognizeMidiController("MPK mini IV")==MidiControllerFamily::mpkMiniIV,"recognize IV");
    check(recognizeMidiController("MPK mini VI")==MidiControllerFamily::mpkMiniIV,"recognize the alternate matching name");
    check(isMpkPerformancePort("MPK mini IV") && !isMpkPerformancePort("MIDIIN2 (MPK mini IV)")
       && !isMpkPerformancePort("MPK mini IV DAW Port") && !isMpkPerformancePort("MPK mini IV Plugin Port"),
       "prefer the performance port over the Windows auxiliary endpoints");
    check(recognizeMidiController("USB Keyboard")==MidiControllerFamily::generic,"preserve generic devices");
    MidiControllerProfile profile;
    profile.select(MidiControllerFamily::automatic,"Akai Professional MPK mini 3");
    check(profile.isAkai()&&profile.active()==MidiControllerFamily::mpkMini,"automatic profile activates");
    profile.setPadTarget(0,48);
    check(profile.translate(0x99,36,100)==48&&profile.lastActivity()==MidiActivityKind::pad
        &&profile.lastControl()==0,"editable pad preset translates bank A");
    check(profile.translate(0x89,36,0)==48,"pad note-off uses the same translation");
    check(profile.translate(0xa9,36,72)==48,"pad poly pressure uses the same translated pitch as its note");
    profile.setKnobTarget(0,21);
    check(profile.translate(0xb0,70,93)==21&&profile.lastActivity()==MidiActivityKind::knob,
        "editable knob preset translates CC");
    check(profile.translate(0xb0,1,64)==1&&profile.lastActivity()==MidiActivityKind::modulation,
        "modulation remains expression");
    check(profile.translate(0xe0,0,64)==0&&profile.lastActivity()==MidiActivityKind::pitchBend
        &&profile.lastControl()==8192,"pitch gesture is reported at 14-bit resolution");
    profile.select(MidiControllerFamily::generic,"Akai MPK mini");
    check(profile.translate(0x90,36,127)==36&&profile.lastActivity()==MidiActivityKind::key,
        "generic override bypasses MPK remapping");
    profile.resetMappings();
    check(profile.padTarget(0)==36&&profile.padTarget(15)==51
        &&profile.knobTarget(0)==70&&profile.knobTarget(7)==77,"reset restores common MPK defaults");
    std::cout<<"MIDI controller profile tests passed\n";
}
