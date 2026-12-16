// PARITY-19 slice 1: OSC message validation (pure) and the real socket path on 127.0.0.1. Not tested here: a real
// OSC app, a firewall, or driving a project; the app applies each accepted Action through the Command Engine.
#include "OscControl.h"
#include "OscRemote.h"
#include <cstdlib>
#include <iostream>
#include <limits>
using namespace alien;
using namespace alien::osc_control;
// Exit rather than throw: an uncaught exception leaves a Debug build waiting in the abort handler until ctest times out.
static void check(bool ok, const char* message) { if (!ok) { std::cerr << "FAILED: " << message << std::endl; std::exit(1); } }
static Argument num(double v) { return {true, v}; }

static bool sendBundle(juce::OSCSender& sender) {
    juce::OSCBundle bundle;
    bundle.addElement(juce::OSCMessage("/transport/play"));
    return sender.send(bundle);
}

int main() {
    const std::vector<Argument> none, one{num(1)}, zero{num(0)};
    check(parse("/transport/play", none, 4) == Action{Kind::play, -1, 0}, "play with no argument");
    check(parse("/transport/play", one, 4) == Action{Kind::play, -1, 0}, "play on a button press");
    check(!parse("/transport/play", zero, 4), "a button release does nothing");
    check(parse("/transport/stop", none, 4) == Action{Kind::stop, -1, 0}, "stop");
    check(parse("/tempo", {num(128.4)}, 4) == Action{Kind::tempo, -1, 128}, "tempo rounds to a whole BPM");
    check(parse("/tempo", {num(20)}, 4) && parse("/tempo", {num(999)}, 4), "tempo limits are allowed");
    check(!parse("/tempo", {num(19)}, 4) && !parse("/tempo", {num(1000)}, 4) && !parse("/tempo", none, 4), "tempo out of range or missing is refused");
    check(parse("/track/1/volume", {num(0.5)}, 4) == Action{Kind::trackVolume, 0, 1.0}, "0.5 is unity gain on track 1");
    check(parse("/track/4/volume", {num(2.0)}, 4) == Action{Kind::trackVolume, 3, 2.0}, "a fader above 1 clamps to gain 2");
    check(parse("/track/2/volume", {num(-3)}, 4) == Action{Kind::trackVolume, 1, 0.0}, "a fader below 0 clamps to silence");
    check(parse("/track/3/pan", {num(-5)}, 4) == Action{Kind::trackPan, 2, -1.0} && parse("/track/3/pan", {num(0.25)}, 4) == Action{Kind::trackPan, 2, 0.25}, "pan clamps to -1..1");
    check(parse("/track/1/mute", one, 4) == Action{Kind::trackMute, 0, 1.0} && parse("/track/1/mute", zero, 4) == Action{Kind::trackMute, 0, 0.0}, "mute on and off");
    check(parse("/master/volume", {num(1.0)}, 4) == Action{Kind::masterVolume, -1, 2.0}, "master volume");

    check(!parse("/track/0/volume", one, 4) && !parse("/track/5/volume", one, 4) && !parse("/track/99999/volume", one, 4), "a track that does not exist is refused");
    check(!parse("/track/-1/volume", one, 4) && !parse("/track/1x/volume", one, 4) && !parse("/track//volume", one, 4) && !parse("/track/ 1/volume", one, 4), "a malformed track number is refused");
    check(!parse("/track/1/volume", none, 4) && !parse("/track/1/volume", {num(1), num(2)}, 4), "wrong argument count is refused");
    check(!parse("/track/1/volume", {Argument{false, 0}}, 4), "a non-numeric argument is refused");
    check(!parse("/track/1/volume", {num(std::numeric_limits<double>::quiet_NaN())}, 4) && !parse("/tempo", {num(std::numeric_limits<double>::infinity())}, 4), "NaN and infinity are refused");
    check(!parse("", none, 4) && !parse("transport/play", none, 4) && !parse("/", none, 4) && !parse("/transport/", none, 4) && !parse("//transport/play", none, 4), "malformed addresses are refused");
    check(!parse("/transport/record", none, 4) && !parse("/mixer/1/volume", one, 4) && !parse("/track/1/solo", one, 4) && !parse("/track/1/volume/extra", one, 4), "anything off the whitelist is refused");
    check(!parse("/" + std::string(70, 'a'), none, 4), "an over-long address is refused");
    check(!parse("/track/1/volume", one, 0), "no tracks, nothing to move");

    check(!loadOscSettings(juce::File::getSpecialLocation(juce::File::tempDirectory).getChildFile("alien-no-such-osc.xml")).enabled, "a missing settings file means off");
    {
        const auto file = juce::File::getSpecialLocation(juce::File::tempDirectory).getNonexistentChildFile("alien-osc", ".xml");
        check(file.replaceWithText("<OSC enabled=\"1\" port=\"9123\"/>"), "write settings");
        check(loadOscSettings(file) == OscSettings{true, 9123}, "settings load");
        check(file.replaceWithText("<OSC enabled=\"1\" port=\"80\"/>"), "write bad port");
        check(loadOscSettings(file) == OscSettings{true, 9000}, "a port below 1024 falls back to the default");
        check(file.replaceWithText("not xml") && !loadOscSettings(file).enabled, "unreadable settings mean off");
        file.deleteFile();
    }

    // The real socket path: an OSCSender on loopback reaches the receiver, and a refused message does not.
    juce::ScopedJuceInitialiser_GUI initialiser;
    OscRemote remote;
    std::vector<Action> got;
    remote.trackCount = [] { return 4; };
    remote.onAction = [&](const Action& a) { got.push_back(a); };
    check(!remote.start(80), "a privileged port is refused");
    int port = 0;
    // Windows can reserve whole blocks of ports (Hyper-V does on CI runners), so try several separate ranges.
    for (const int base : {49210, 37210, 23210, 13210, 9210})
        for (int candidate = base; candidate < base + 40 && port == 0; ++candidate) if (remote.start(candidate)) port = candidate;
    check(port != 0 && remote.isListening() && remote.port() == port, "the receiver binds a free port");
    juce::OSCSender sender;
    check(sender.connect("127.0.0.1", port), "sender connects");
    check(sender.send(juce::OSCMessage("/track/2/volume", 0.25f)) && sender.send(juce::OSCMessage("/bogus", 1.0f)) && sender.send(juce::OSCMessage("/tempo", 140))
          && sender.send(juce::OSCMessage("/track/9/mute", 1)) && sendBundle(sender), "send");
    for (int i = 0; i < 100 && got.size() < 3; ++i) juce::MessageManager::getInstance()->runDispatchLoopUntil(20);
    check(got.size() == 3, "exactly the three valid messages arrive (the unknown address and the missing track are dropped)");
    check(got[0] == Action{Kind::trackVolume, 1, 0.5} && got[1] == Action{Kind::tempo, -1, 140} && got[2].kind == Kind::play, "they arrive as the right actions, in order, a bundle included");
    remote.stop();
    check(!remote.isListening(), "stopped");
    got.clear();
    sender.send(juce::OSCMessage("/transport/stop"));
    for (int i = 0; i < 10; ++i) juce::MessageManager::getInstance()->runDispatchLoopUntil(20);
    check(got.empty(), "nothing arrives once it is stopped");
    std::cout << "PASS: OSC control validation, settings and loopback delivery\n";
}
