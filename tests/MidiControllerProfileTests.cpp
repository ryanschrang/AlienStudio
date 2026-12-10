#include "MidiControllerProfile.h"
#include "LaunchpadX.h"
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

int main(){
    checkLaunchpadX();
    check(recognizeMidiController("MPK mini 3")==MidiControllerFamily::mpkMini,"recognize MPK mini");
    check(recognizeMidiController("Akai MPK mini Plus")==MidiControllerFamily::mpkMiniPlus,"recognize Plus");
    check(recognizeMidiController("MPK mini IV")==MidiControllerFamily::mpkMiniIV,"recognize IV");
    check(recognizeMidiController("USB Keyboard")==MidiControllerFamily::generic,"preserve generic devices");
    MidiControllerProfile profile;
    profile.select(MidiControllerFamily::automatic,"Akai Professional MPK mini 3");
    check(profile.isAkai()&&profile.active()==MidiControllerFamily::mpkMini,"automatic profile activates");
    profile.setPadTarget(0,48);
    check(profile.translate(0x99,36,100)==48&&profile.lastActivity()==MidiActivityKind::pad
        &&profile.lastControl()==0,"editable pad preset translates bank A");
    check(profile.translate(0x89,36,0)==48,"pad note-off uses the same translation");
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
