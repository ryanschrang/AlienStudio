#include "MidiControllerProfile.h"
#include "MidiPadBank.h"
#include "LaunchpadX.h"
#include "Push2.h"
#include "MackieControl.h"
#include "MackieHui.h"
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

static void checkPush2() {
    using namespace push2;
    check(isUserPortName("MIDIIN2 (Ableton Push 2)") && isUserPortName("MIDIOUT2 (Ableton Push 2) 1")
        && isUserPortName("Ableton Push 2 User Port") && !isUserPortName("Ableton Push 2")
        && !isUserPortName("Ableton Push 2 Live Port") && !isUserPortName("MIDIIN2 (LPX MIDI)"),
        "find the Push 2 User port without taking the Live port");
    check(userMode(true) == SysEx{0xf0, 0, 0x21, 0x1d, 1, 1, 0x0a, 1, 0xf7} && userMode(false)[7] == 0,
          "Push 2 enters User mode and returns to Live mode");
    check(toSession({0x90, 36, 100}) == Midi{0x90, 11, 100} && toSession({0x90, 99, 1}) == Midi{0x90, 88, 1},
          "bottom-left and top-right pads");
    check(toSession({0xb0, 43, 127}) == Midi{0xb0, 89, 127} && toSession({0xb0, 36, 127}) == Midi{0xb0, 19, 127},
          "scene buttons run top to bottom");
    check(toSession({0xb0, 44, 127}) == Midi{0xb0, launchpad_x::left, 127}
        && toSession({0xb0, 45, 127}) == Midi{0xb0, launchpad_x::right, 127}
        && toSession({0xb0, 46, 127}) == Midi{0xb0, launchpad_x::up, 127}
        && toSession({0xb0, 47, 127}) == Midi{0xb0, launchpad_x::down, 127}, "arrows bank the grid");
    check(!toSession({0x90, 0, 127}) && !toSession({0x90, 100, 127}) && !toSession({0x80, 36, 64})
        && !toSession({0x91, 36, 127}) && !toSession({0xb0, 71, 1}) && !toSession({0xb0, 35, 127})
        && !toSession({0xb0, 89, 127}), "touches, releases, encoders and other buttons do nothing");

    check(toDevice({0x90, 81, 45}) == Midi{0x90, 92, 125} && toDevice({0x90, 11, 21}) == Midi{0x90, 36, 126}
        && toDevice({0x90, 88, 13}) == Midi{0x99, 99, 126} && toDevice({0x90, 11, 5}) == Midi{0x90, 36, 127}
        && toDevice({0x90, 11, 0}) == Midi{0x90, 36, 0}, "pad colours: ready, playing, queued pulse, offline, empty");
    check(toDevice({0xb0, 89, 1}) == Midi{0xb0, 43, 124} && toDevice({0xb0, 19, 0}) == Midi{0xb0, 36, 0}
        && toDevice({0xb0, launchpad_x::up, 1}) == Midi{0xb0, 46, 16}
        && toDevice({0xb0, launchpad_x::left, 0}) == Midi{0xb0, 44, 0}, "scene and arrow buttons light dimly");

    launchpad_x::Session session;
    session.resize(9, 9);
    session.handle(*toSession({0xb0, 45, 127}));
    check(session.handle(*toSession({0x90, 92, 127})) == launchpad_x::Action{launchpad_x::Action::clip, 8, 0},
          "the top-left pad launches the banked clip");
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

    Bank flkey;
    flkey.setMode(Bank::Mode::drums);
    flkey.setCount(16);
    flkey.applyLayout(Bank::Layout::flkey2Mini);
    Bank::HeldNotes flkeyHeld;
    for (int pad = 0; pad < 16; ++pad) {
        const int note = 84 + pad;
        const auto press = flkeyHeld.route(flkey, 9, note, true, 110);
        check(press.current == pad && press.pitch == 36 + pad
            && flkeyHeld.pressurePitch(9, note, note) == 36 + pad
            && flkeyHeld.route(flkey, 9, note, false).pitch == 36 + pad,
            "FLkey layout routes every pad, pressure and note-off to its drum sample");
        check(flkey.press(0, note) == Bank::forward, "FLkey layout leaves keyboard channel 1 alone");
    }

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

    Bank mpd;
    mpd.setCount(16);
    mpd.setMode(Bank::Mode::drums);
    Bank::HeldNotes mpdNotes;
    for (int pad = 0; pad < 16; ++pad) {
        auto on = mpdNotes.route(mpd, 9, 36 + pad, true, 91, true);
        auto off = mpdNotes.route(mpd, 9, 36 + pad, false, 0, true);
        check(on.current == pad && on.pitch == 36 + pad && off.pitch == on.pitch, "MPD bank A auto maps all 16 notes and releases");
    }
    auto customPress = mpdNotes.route(mpd, 9, 36, true, 100, true, 72);
    check(customPress.pitch == 72 && mpdNotes.route(mpd, 9, 36, false, 0, true, 73).pitch == 72,
        "automatic drum mapping honors the profile target and its matching release");
    mpd.applyLayout(Bank::Layout::mpd218);
    check(mpdNotes.route(mpd, 9, 36, true, 100, true, 72).pitch == 36,
        "explicit pad bank layout takes priority over a profile target");
    mpdNotes.route(mpd, 9, 36, false, 0, true, 72);
    check(mpd.binding(15) == 9 * 128 + 51, "MPD layout binds the full 16-pad bank");
    for (int note = 52; note <= 83; ++note) {
        auto on = mpdNotes.route(mpd, 9, note, true, 100, true);
        auto off = mpdNotes.route(mpd, 9, note, false, 0, true);
        check(on.current == Bank::forward && on.pitch == note && off.pitch == note, "MPD banks B and C reach distinct Drum Sampler pads");
    }
    auto on = mpdNotes.route(mpd, 9, 52, true, 100, true, 77);
    check(on.pitch == 77 && mpdNotes.pressurePitch(9, 52, 78) == 77, "MPD remapped note and aftertouch follow the held pitch");
    auto rehit = mpdNotes.route(mpd, 9, 52, true, 100, true, 78);
    check(rehit.releasePitch == 77 && rehit.pitch == 78, "remapping a held pad releases its original pitch before retrigger");
    auto off = mpdNotes.route(mpd, 9, 52, false, 0, true, 79);
    check(off.pitch == 78, "a pad's release retains the translated pitch despite an edit");
    mpd.setMode(Bank::Mode::clips);
    check(mpdNotes.route(mpd, 9, 51, true, 95, true).pitch == -1 && mpd.takeClip() == 15
        && mpdNotes.pressurePitch(9, 51, 51) == -1, "MPD clip launches consume note and pressure for all 16 pads");
}

static void checkHuiMixer() {
    using mcu::Action;
    using mcu::Midi;
    check(hui::isPortName("Mackie HUI", false) && hui::isPortName("Baby HUI", false)
          && !hui::isPortName("MCU Pro", false), "HUI discovery distinguishes the Mackie profiles");
    check(hui::isPortName("MIDIIN2 (FLkey 2 37 MIDI)", true) && hui::isPortName("MIDIOUT2 (FLkey 2 49 MIDI)", true)
          && hui::isPortName("FLkey 2 37 DAW In", true) && !hui::isPortName("FLkey 2 37 MIDI", true)
          && !hui::isPortName("FLkey 37 DAW", true), "FLkey 2 discovery leaves the keyboard port and original FLkey alone");

    check(hui::isPortName("MIDIIN2 (FLkey Mini MK2 MIDI)", true)
        && hui::isPortName("MIDIOUT2 (FLkey Mini MK2 MIDI)", true)
        && hui::isPortName("MIDI OUT 2 (FLkey 2 Mini 25)", true)
        && hui::isPortName("FLkey Mini MK2 25 DAW In", true)
        && hui::isPortName("FLkey 2 Mini 25 DAW Out", true)
        && !hui::isPortName("FLkey Mini MK2 25 MIDI In", true)
        && !hui::isPortName("FLkey Mini MK1 DAW In", true),
        "HUI discovery supports the Mini MK2 Windows aliases");
    mcu::Mixer mixer;
    mixer.resize(10);
    hui::Input input;
    std::array<mcu::Track, 10> tracks{101, 102, 103, 104, 105, 106, 107, 108, 109, 110};
    const auto resolve = [&tracks](int row) { return tracks[static_cast<std::size_t>(row)]; };
    const auto packet = [&](int cc, int value, bool flkey = false) {
        return input.handle({0xb0, static_cast<std::uint8_t>(cc), static_cast<std::uint8_t>(value)}, mixer, resolve, flkey);
    };
    const auto button = [&](int zone, int port, bool pressed = true) {
        check(!packet(0x0f, zone), "a HUI zone selector is incomplete on its own");
        return packet(0x2f, port | (pressed ? 0x40 : 0));
    };

    check(!packet(0x2f, 0x42) && !packet(0x20, 1), "orphaned HUI bytes never trigger a control");
    check(!packet(0x0f, 0) && !input.handle(hui::pingReply, mixer, resolve, false)
          && packet(0x2f, 0x42) == Action{Action::mute, 101}, "keepalive replies do not interrupt a switch pair");
    check(!button(0, 2) && !button(0, 2, false) && button(0, 2) == Action{Action::mute, 101},
          "HUI mute toggles on an actual press only");
    check(button(1, 3) == Action{Action::solo, 102} && button(2, 1) == Action{Action::select, 103},
          "HUI solo and select address the right channel strips");
    check(button(hui::transportZone, 3) == Action{Action::stop} && button(hui::transportZone, 4) == Action{Action::start}
          && button(hui::transportZone, 5) == Action{Action::record}, "HUI transport dispatches Stop, Play and Record");

    check(!packet(0, 64) && !packet(0x20, 1), "native HUI ignores untouched motor-fader echoes");
    check(!button(0, 0) && !packet(0, 64), "touch begins a native fader gesture without changing its value");
    const auto fader = packet(0x20, 1);
    check(fader && fader->kind == Action::fader && fader->track == 101 && fader->value == 8193 && fader->gesture != 0,
          "native HUI resolves both fader bytes and the touched track");
    std::swap(tracks[0], tracks[1]);
    check(!packet(0, 65), "wait for the next low byte");
    const auto continued = packet(0x20, 2);
    check(continued && continued->track == 101 && continued->gesture == fader->gesture,
          "a held fader stays attached to the original track when tracks move");
    check(!button(0, 0, false) && !packet(0, 67) && !button(hui::bankZone, 3) && mixer.trackOffset() == 8
          && !packet(0x20, 1), "changing banks discards a partial position from the previous bank");
    check(!packet(0, 64, true), "FLkey waits for its low byte");
    const auto flkey = packet(0x20, 5, true);
    check(flkey && flkey->track == 109 && flkey->value == 8197, "FLkey can move a non-touch fader on the current bank");
    check(!packet(2, 64, true) && !packet(0x22, 0, true), "a partial bank ignores a missing strip");

    check(packet(0x40, 0x43) == Action{Action::pan, 109, 3}
          && packet(0x40, 0x03) == Action{Action::pan, 109, -3}, "HUI pan preserves its clockwise and counter-clockwise signs");
    check(!button(hui::encoderZone, 7) && !packet(0x40, 0x41), "send mode does not misroute encoder input to pan");
    check(!button(hui::encoderZone, 2) && packet(0x40, 0x41) == Action{Action::pan, 109, 1}, "Pan restores encoder control");

    std::vector<Midi> output;
    const auto send = [&](Midi bytes) { output.push_back(bytes); };
    hui::feedback(mcu::faderMessage(0, 8193), true, true, send);
    hui::feedback(mcu::led(mcu::muteFirst + 2, true), true, true, send);
    hui::feedback(mcu::led(mcu::record, false), true, true, send);
    hui::feedback({0xb0, mcu::ringFirst, 6}, true, true, send);
    const std::vector<Midi> expected{{0xb0, 0, 64}, {0xb0, 0x20, 1}, {0xb0, 0x0c, 2}, {0xb0, 0x2c, 0x42},
        {0xb0, 0x0c, hui::transportZone}, {0xb0, 0x2c, 5}, {0xb0, 0x10, 6}};
    check(output == expected && hui::ping == Midi{0x90, 0, 0}, "outgoing HUI faders, lamps, pan ring and keepalive use HUI bytes");
    hui::feedback(mcu::faderMessage(0, 8193), false, true, send);
    hui::feedback({0xb0, mcu::ringFirst, 6}, true, false, send);
    check(output == expected, "FLkey skips motor commands and encoders in another mode skip pan-ring feedback");
}

int main(){
    checkLaunchpadX();
    checkPush2();
    checkMcuMixer();
    checkHuiMixer();
    checkMidiPadBank();
    check(recognizeMidiController("MPK mini 3")==MidiControllerFamily::mpkMini,"recognize MPK mini");
    check(recognizeMidiController("Akai MPK mini Plus")==MidiControllerFamily::mpkMiniPlus,"recognize Plus");
    check(recognizeMidiController("MPK mini IV")==MidiControllerFamily::mpkMiniIV,"recognize IV");
    check(recognizeMidiController("MPK mini VI")==MidiControllerFamily::mpkMiniIV,
          "recognize informal VI port names as Mini IV");
    check(midiControllerFamilyName(MidiControllerFamily::mpkMiniIV) == std::string("Akai MPK mini IV"),
          "display name is MPK mini IV, not VI");
    check(isMpkPerformancePort("MPK mini IV") && !isMpkPerformancePort("MIDIIN2 (MPK mini IV)")
       && !isMpkPerformancePort("MPK mini IV DAW Port") && !isMpkPerformancePort("MPK mini IV Plugin Port"),
       "prefer the performance port over the Windows auxiliary endpoints");
    check(recognizeMidiController("USB Keyboard")==MidiControllerFamily::generic,"preserve generic devices");
    check(recognizeMidiController("Akai Professional MPD218") == MidiControllerFamily::mpd218
        && isMpd218Port("MPD 218 MIDI 1") && isMpd218Port("MPD-218") && !isMpd218Port("MPD226"),
        "recognize MPD218 Windows port names");
    check(isFlkey2MiniPerformancePort("FLkey Mini MK2 25 MIDI In")
        && isFlkey2MiniPerformancePort("FLkey 2 Mini MIDI")
        && !isFlkey2MiniPerformancePort("MIDIIN2 (FLkey Mini MK2 MIDI)")
        && !isFlkey2MiniPerformancePort("MIDI IN 2 (FLkey 2 Mini 25)")
        && !isFlkey2MiniPerformancePort("FLkey Mini MK2 25 DAW In")
        && !isFlkey2MiniPerformancePort("FLkey Mini MK1 MIDI"),
        "FLkey Mini MK2 distinguishes performance and DAW endpoints");
    MidiControllerProfile flkey;
    flkey.select(MidiControllerFamily::automatic, "FLkey Mini MK2 MIDI");
    check(flkey.active() == MidiControllerFamily::flkey2Mini && !flkey.isAkai()
        && flkey.numPads() == 0 && flkey.numKnobs() == 0,
        "FLkey has a named performance profile without fixed custom assignments");
    flkey.select(MidiControllerFamily::mpkMiniIV, "MPK mini IV");
    flkey.setPadTarget(0, 45);
    flkey.setKnobTarget(0, 100);
    check(flkey.translateForDevice(MidiControllerFamily::flkey2Mini, 0x90, 36, 92) == 36
        && flkey.translateForDevice(MidiControllerFamily::flkey2Mini, 0xb0, 24, 65) == 24
        && flkey.translateForDevice(MidiControllerFamily::flkey2Mini, 0xa9, 84, 77) == 84
        && flkey.translateForDevice(MidiControllerFamily::flkey2Mini, 0x89, 84, 0) == 84,
        "FLkey keyboard, encoders, pressure and release preserve their original MIDI");
    flkey.select(MidiControllerFamily::flkey2Mini, "FLkey Mini MK2 MIDI");
    check(flkey.translateForDevice(MidiControllerFamily::mpkMiniIV, 0x99, 36, 92) == 45
        && flkey.translateForDevice(MidiControllerFamily::mpkMiniIV, 0xb0, 24, 40) == 100
        && flkey.translate(0xb0, 64, 127) == 64 && flkey.lastActivity() == MidiActivityKind::sustain,
        "FLkey selection preserves other controller mappings and sustain");
    MidiControllerProfile mpd;
    mpd.select(MidiControllerFamily::automatic, "MPD218");
    check(mpd.isAkai() && mpd.numPads() == 48 && mpd.numKnobs() == 18, "MPD editor exposes three pad and control banks");
    for (int pad = 0; pad < 48; ++pad) {
        const int note = 36 + pad;
        check(mpd.padTarget(pad) == note && mpd.translate(0x99, note, 92) == note
            && mpd.lastActivity() == MidiActivityKind::pad && mpd.lastControl() == pad
            && mpd.translate(0x89, note, 0) == note, "each MPD pad preserves note, velocity and release");
    }
    for (int knob = 0; knob < 18; ++knob) {
        const int cc = MidiControllerProfile::mpdKnobCcs[knob];
        check(mpd.knobTarget(knob) == cc && mpd.translate(0xb0, cc, 97) == cc
            && mpd.lastActivity() == MidiActivityKind::knob && mpd.lastControl() == knob, "MPD control-bank knobs preserve their factory CCs");
    }
    mpd.setPadTarget(47, 100); mpd.setKnobTarget(17, 91);
    check(mpd.translate(0xa9, 83, 72) == 100 && mpd.translate(0x89, 83, 0) == 100
        && mpd.translate(0xb0, 27, 31) == 91, "MPD bank C assignments translate pressure, release and knobs");
    check(mpd.translate(0x90, 83, 100) == 83 && mpd.translate(0xb9, 27, 31) == 27, "nonfactory channels pass through for MIDI Learn");
    mpd.select(MidiControllerFamily::automatic, "MPK mini IV");
    mpd.setPadTarget(0, 48);
    check(mpd.translateForDevice(MidiControllerFamily::mpd218, 0x99, 83, 70) == 100
        && mpd.translateForDevice(MidiControllerFamily::mpkMiniIV, 0x99, 36, 70) == 48
        && mpd.translateForDevice(MidiControllerFamily::mpd218, 0x99, 36, 70) == 36,
        "connected MPK and MPD ports retain independent pad mappings");
    mpd.select(MidiControllerFamily::mpd218, "MPK mini IV");
    check(mpd.translateForDevice(MidiControllerFamily::mpkMiniIV, 0x99, 36, 70) == 48,
        "editing the MPD profile does not apply it to a recognized MPK");
    mpd.resetMappings();
    check(mpd.padTarget(47) == 83 && mpd.knobTarget(17) == 27 && mpd.padTarget(48) == -1,
        "MPD reset restores every bank");
    MidiControllerProfile profile;
    profile.select(MidiControllerFamily::automatic,"Akai Professional MPK mini 3");
    check(profile.isAkai()&&profile.active()==MidiControllerFamily::mpkMini,"automatic profile activates");
    check(profile.knobTarget(0)==70&&profile.knobTarget(7)==77,"older mini knobs stay on CC 70-77");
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
    profile.select(MidiControllerFamily::automatic,"MPK mini IV");
    check(profile.active()==MidiControllerFamily::mpkMiniIV
        &&profile.knobTarget(0)==24&&profile.knobTarget(7)==31,
        "Automatic Mini IV applies DAW-program knob CCs 24-31");
    check(profile.translate(0xb0,24,40)==24&&profile.lastActivity()==MidiActivityKind::knob
        &&profile.lastControl()==0,"Mini IV knob 1 listens on CC 24");
    check(profile.translate(0xb0,70,40)==70&&profile.lastControl()==70,
        "classic CC 70 is not treated as Mini IV knob 1");
    check(profile.padTarget(0)==48,"family knob defaults leave custom pad targets alone");
    profile.select(MidiControllerFamily::mpkMiniPlus,"MPK mini IV");
    check(profile.knobTarget(0)==70&&profile.knobTarget(7)==77,"Plus profile keeps CC 70-77");
    profile.select(MidiControllerFamily::generic,"Akai MPK mini");
    check(profile.translate(0x90,36,127)==36&&profile.lastActivity()==MidiActivityKind::key,
        "generic override bypasses MPK remapping");
    profile.resetMappings();
    check(profile.padTarget(0)==36&&profile.padTarget(15)==51
        &&profile.knobTarget(0)==70&&profile.knobTarget(7)==77,"reset restores common MPK defaults");
    profile.select(MidiControllerFamily::mpkMiniIV,"");
    profile.resetMappings();
    check(profile.padTarget(0)==36&&profile.padTarget(15)==51
        &&profile.knobTarget(0)==24&&profile.knobTarget(7)==31,"Reset map on Mini IV restores CC 24-31");
    std::cout<<"MIDI controller profile tests passed\n";
}
