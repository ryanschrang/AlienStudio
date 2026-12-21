// PARITY-19: OSC message validation (pure), settings load/save, listen loopback, feedback send, and clock sync
// packets on 127.0.0.1. Not tested here: a real OSC app, a firewall, or driving a project; the app applies each
// accepted Action through the Command Engine (or SyncCommand when Sync: OSC is selected) and ticks feedback from
// the message-thread timer.
#include "ExternalSyncEngine.h"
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

struct CapturedFeedback {
    std::string address;
    float value{};
};

class FeedbackCapture final : private juce::OSCReceiver::Listener<juce::OSCReceiver::MessageLoopCallback> {
public:
    std::vector<CapturedFeedback> got;
    bool start(int port) {
        stop();
        if (!OscSettings::validPort(port) || !receiver.connect(port)) return false;
        receiver.addListener(this);
        listening = true;
        return true;
    }
    void stop() {
        if (!listening) return;
        receiver.removeListener(this);
        receiver.disconnect();
        listening = false;
    }
    ~FeedbackCapture() override { stop(); }
private:
    void oscMessageReceived(const juce::OSCMessage& message) override {
        float value = 0.0f;
        if (message.size() > 0) {
            if (message[0].isFloat32()) value = message[0].getFloat32();
            else if (message[0].isInt32()) value = static_cast<float>(message[0].getInt32());
        }
        got.push_back({message.getAddressPattern().toString().toStdString(), value});
    }
    void oscBundleReceived(const juce::OSCBundle&) override {}
    juce::OSCReceiver receiver;
    bool listening{false};
};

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
    check(parse("/track/2/solo", one, 4) == Action{Kind::trackSolo, 1, 1.0} && parse("/track/2/solo", zero, 4) == Action{Kind::trackSolo, 1, 0.0}, "solo on and off");
    check(parse("/master/volume", {num(1.0)}, 4) == Action{Kind::masterVolume, -1, 2.0}, "master volume");

    check(!parse("/track/0/volume", one, 4) && !parse("/track/5/volume", one, 4) && !parse("/track/99999/volume", one, 4), "a track that does not exist is refused");
    check(!parse("/track/-1/volume", one, 4) && !parse("/track/1x/volume", one, 4) && !parse("/track//volume", one, 4) && !parse("/track/ 1/volume", one, 4), "a malformed track number is refused");
    check(!parse("/track/1/volume", none, 4) && !parse("/track/1/volume", {num(1), num(2)}, 4), "wrong argument count is refused");
    check(!parse("/track/1/volume", {Argument{false, 0}}, 4), "a non-numeric argument is refused");
    check(!parse("/track/1/volume", {num(std::numeric_limits<double>::quiet_NaN())}, 4) && !parse("/tempo", {num(std::numeric_limits<double>::infinity())}, 4), "NaN and infinity are refused");
    check(!parse("", none, 4) && !parse("transport/play", none, 4) && !parse("/", none, 4) && !parse("/transport/", none, 4) && !parse("//transport/play", none, 4), "malformed addresses are refused");
    check(!parse("/transport/record", none, 4) && !parse("/mixer/1/volume", one, 4) && !parse("/track/1/volume/extra", one, 4), "anything off the whitelist is refused");
    check(!parse("/" + std::string(70, 'a'), none, 4), "an over-long address is refused");
    check(!parse("/track/1/volume", one, 0), "no tracks, nothing to move");

    check(parseClock("/transport/play", none) == ClockAction{ClockKind::start, 0.0}, "clock play");
    check(parseClock("/transport/stop", none) == ClockAction{ClockKind::stop, 0.0}, "clock stop");
    check(parseClock("/tempo", {num(128.4)}) == ClockAction{ClockKind::tempo, 128.0}, "clock tempo rounds");
    check(parseClock("/beat", {num(3.25)}) == ClockAction{ClockKind::beat, 3.25}, "clock beat");
    check(parseClock("/alien/transport/tempo", {num(100)}) == ClockAction{ClockKind::tempo, 100.0}, "alien tempo alias");
    check(parseClock("/alien/transport/beat", {num(1.5)}) == ClockAction{ClockKind::beat, 1.5}, "alien beat alias");
    check(parseClock("/alien/transport/play", one) == ClockAction{ClockKind::start, 0.0}, "alien play alias");
    check(!parseClock("/tempo", none) && !parseClock("/tempo", {num(19)}) && !parseClock("/beat", {num(-1)}),
          "malformed clock tempo/beat refused");
    check(!parseClock("/beat", {num(std::numeric_limits<double>::quiet_NaN())})
          && !parseClock("/tempo", {num(std::numeric_limits<double>::infinity())}), "clock refuses NaN/inf");
    check(!parseClock("/transport/record", none) && !parseClock("/alien/transport/position", {num(1)}),
          "clock whitelist rejects unknown addresses");
    check(!parseClock("/track/1/mute", one), "mixer messages are not clock");

    check(playingFeedback(true) == Feedback{"/transport/playing", 1.0f} && playingFeedback(false) == Feedback{"/transport/playing", 0.0f}, "playing feedback");
    check(tempoFeedback(128.4) == Feedback{"/tempo", 128.0f} && !tempoFeedback(19) && !tempoFeedback(1000), "tempo feedback");
    check(trackMuteFeedback(0, true, 4) == Feedback{"/track/1/mute", 1.0f} && trackSoloFeedback(2, false, 4) == Feedback{"/track/3/solo", 0.0f}, "mute/solo feedback addresses");
    check(!trackMuteFeedback(-1, true, 4) && !trackSoloFeedback(4, true, 4), "mute/solo feedback refuses a missing track");

    {   // PARITY-19: feedback is mirrored on the user's own addresses that map to what is reported.
        const AddressMap map{{"/go", "/transport/play"}, {"/halt", "/transport/stop"}, {"/bpm", "/tempo"}, {"/m1", "/track/1/mute"}, {"/fader", "/track/1/volume"}};
        check(feedbackMessages(map, playingFeedback(true)) == std::vector<Feedback>{{"/transport/playing", 1.0f}, {"/go", 1.0f}, {"/halt", 0.0f}},
              "playing lights the mapped play button and darkens the stop button");
        check(feedbackMessages(map, {"/tempo", 128.0f}) == std::vector<Feedback>{{"/tempo", 128.0f}, {"/bpm", 128.0f}}, "tempo is mirrored");
        check(feedbackMessages(map, {"/track/1/mute", 1.0f}) == std::vector<Feedback>{{"/track/1/mute", 1.0f}, {"/m1", 1.0f}}, "mute is mirrored");
        check(feedbackMessages(map, {"/track/2/solo", 0.0f}) == std::vector<Feedback>{{"/track/2/solo", 0.0f}}, "an unmapped report goes out once");
    }
    check(!OscSettings::validPort(80) && !OscSettings::validPort(1023) && OscSettings::validPort(1024) && OscSettings::validPort(65535) && !OscSettings::validPort(65536), "port validation");
    check(OscSettings::validHost("127.0.0.1") && OscSettings::validHost("localhost") && !OscSettings::validHost("") && !OscSettings::validHost("bad host"), "host validation");

    check(!loadOscSettings(juce::File::getSpecialLocation(juce::File::tempDirectory).getChildFile("alien-no-such-osc.xml")).enabled, "a missing settings file means off");
    {
        const auto file = juce::File::getSpecialLocation(juce::File::tempDirectory).getNonexistentChildFile("alien-osc", ".xml");
        check(file.replaceWithText("<OSC enabled=\"1\" port=\"9123\"/>"), "write settings");
        check(loadOscSettings(file) == OscSettings{true, 9123, false, "127.0.0.1", 9001, true}, "settings load defaults feedback off and clock follow on");
        check(file.replaceWithText("<OSC enabled=\"1\" port=\"80\"/>"), "write bad port");
        check(loadOscSettings(file) == OscSettings{true, 9000, false, "127.0.0.1", 9001, true}, "a port below 1024 falls back to the default");
        check(file.replaceWithText("<OSC enabled=\"1\" port=\"9123\" clockFollow=\"0\"/>"), "write clock follow off");
        check(loadOscSettings(file) == OscSettings{true, 9123, false, "127.0.0.1", 9001, false}, "clockFollow=0 disables follow");
        check(file.replaceWithText("not xml") && !loadOscSettings(file).enabled, "unreadable settings mean off");
        OscSettings saved{true, 9333, true, "127.0.0.1", 9444, false};
        check(saveOscSettings(file, saved), "save settings");
        check(loadOscSettings(file) == saved, "round-trip save/load including feedback and clock follow");
        check(!saveOscSettings(file, OscSettings{true, 80, false, "127.0.0.1", 9001, true}), "save refuses a bad listen port");
        check(!saveOscSettings(file, OscSettings{true, 9000, true, "", 9001, true}), "save refuses an empty feedback host");
        check(!saveOscSettings(file, OscSettings{true, 9000, true, "127.0.0.1", 22, true}), "save refuses a bad feedback port");
        // Custom address maps round-trip; a refused mapping in the file is skipped and the rest still load.
        OscSettings mapped{true, 9333, false, "127.0.0.1", 9001, true, {{"/fader1", "/track/2/volume"}, {"/go", "/transport/play"}}};
        check(saveOscSettings(file, mapped) && loadOscSettings(file) == mapped, "custom address maps round-trip");
        OscSettings badMap = mapped;
        badMap.addressMap.push_back({"/fader1", "/tempo"});
        check(!saveOscSettings(file, badMap), "save refuses a repeated custom address");
        check(file.replaceWithText("<OSC enabled=\"1\" port=\"9123\"><Map from=\"/tempo\" to=\"/transport/stop\"/><Map from=\"/x\" to=\"/nope\"/>"
                                   "<Map from=\"/ok\" to=\"/master/volume\"/></OSC>"), "write a file with refused maps");
        check(loadOscSettings(file).addressMap == AddressMap{{"/ok", "/master/volume"}}, "refused maps in the file are skipped, the rest load");
        file.deleteFile();
    }
    {   // Custom address maps: what a mapping may be, and how the Settings text is read.
        check(validCustomAddress("/fader1") && validCustomAddress("/my-desk/knob_2.a") && !validCustomAddress("fader")
              && !validCustomAddress("/a//b") && !validCustomAddress("/fader*") && !validCustomAddress("/a b") && !validCustomAddress("/" + std::string(70, 'a')),
              "a custom address is a plain OSC address with no pattern characters");
        check(validTarget("/transport/play") && validTarget("/tempo") && validTarget("/track/12/mute") && validTarget("/master/volume")
              && validTarget("/beat") && validTarget("/alien/transport/stop") && !validTarget("/track/0/mute") && !validTarget("/nope") && !validTarget("/track/1"),
              "a target is any built-in address, clock ones included");
        check(checkMapping({}, {"/go", "/transport/play"}) == MappingError::none, "a good mapping");
        check(checkMapping({}, {"/tempo", "/transport/play"}) == MappingError::badFrom, "a built-in address cannot be remapped");
        check(checkMapping({}, {"/go", "/go/now"}) == MappingError::badTo, "an unknown target is refused");
        check(checkMapping({{"/go", "/tempo"}}, {"/go", "/transport/play"}) == MappingError::duplicateFrom, "one address maps once");
        AddressMap full;
        for (std::size_t i = 0; i < maxMappings; ++i) full.push_back({"/m" + std::to_string(i), "/transport/play"});
        check(checkMapping(full, {"/extra", "/transport/play"}) == MappingError::tooMany, "at most 64 mappings");
        int line = 0; MappingError error{};
        const auto map = parseMapText("\n  /go   /transport/play\r\n\n/fader1\t/track/1/volume\n", line, error);
        check(map && *map == AddressMap{{"/go", "/transport/play"}, {"/fader1", "/track/1/volume"}} && line == 0, "map text: blank lines, spaces, tabs and CRLF");
        check(map && parseMapText(mapText(*map), line, error) == map, "map text round-trips");
        check(!parseMapText("/go /transport/play\n/half\n", line, error) && line == 2 && error == MappingError::badTo, "a line without a target names its line");
        check(!parseMapText("/a /tempo\n/b /tempo extra\n", line, error) && line == 2, "a line with three words is refused");
        check(!parseMapText("/a /tempo\n/a /beat", line, error) && line == 2 && error == MappingError::duplicateFrom, "a repeat is refused");
        check(parseMapText("", line, error) == AddressMap{}, "empty text is an empty map");
        const AddressMap m{{"/fader1", "/track/2/volume"}};
        check(resolve(m, "/fader1") == "/track/2/volume" && resolve(m, "/tempo") == "/tempo" && resolve(m, "/fader") == "/fader", "resolve rewrites only an exact match");
        check(parse(resolve(m, "/fader1"), {num(0.25)}, 4) == Action{Kind::trackVolume, 1, 0.5} && !parse(resolve(m, "/fader1"), {num(0.25)}, 1),
              "a mapped address is refused like its target (a missing track)");
    }

    // The real socket path: an OSCSender on loopback reaches the receiver, and a refused message does not.
    juce::ScopedJuceInitialiser_GUI initialiser;
    OscRemote remote;
    std::vector<Action> got;
    std::vector<ClockAction> clocks;
    ExternalSyncMailbox<16> mailbox;
    const auto generation = mailbox.advanceGeneration();
    remote.trackCount = [] { return 4; };
    remote.onAction = [&](const Action& a) { got.push_back(a); };
    remote.onClock = [&](const ClockAction& c) {
        clocks.push_back(c);
        SyncCommand command{generation, SyncSource::osc, SyncAction::stop, 0.0, 120.0, 0, 1.0};
        switch (c.kind) {
        case ClockKind::start: command.action = SyncAction::start; break;
        case ClockKind::stop: command.action = SyncAction::stop; break;
        case ClockKind::tempo: command.action = SyncAction::setTempo; command.tempo = c.value; break;
        case ClockKind::beat: command.action = SyncAction::setBeatPhase; command.position = c.value; break;
        }
        mailbox.publish(command);
    };
    check(!remote.start(80), "a privileged port is refused");
    int port = 0;
    // Windows can reserve whole blocks of ports (Hyper-V does on CI runners), so try several separate ranges.
    for (const int base : {49210, 37210, 23210, 13210, 9210})
        for (int candidate = base; candidate < base + 40 && port == 0; ++candidate) if (remote.start(candidate)) port = candidate;
    check(port != 0 && remote.isListening() && remote.port() == port, "the receiver binds a free port");
    juce::OSCSender sender;
    check(sender.connect("127.0.0.1", port), "sender connects");
    check(sender.send(juce::OSCMessage("/track/2/volume", 0.25f)) && sender.send(juce::OSCMessage("/bogus", 1.0f)) && sender.send(juce::OSCMessage("/tempo", 140))
          && sender.send(juce::OSCMessage("/track/9/mute", 1)) && sender.send(juce::OSCMessage("/track/1/solo", 1.0f)) && sendBundle(sender), "send");
    for (int i = 0; i < 100 && got.size() < 4; ++i) juce::MessageManager::getInstance()->runDispatchLoopUntil(20);
    check(got.size() == 4, "exactly the four valid messages arrive (the unknown address and the missing track are dropped)");
    check(got[0] == Action{Kind::trackVolume, 1, 0.5} && got[1] == Action{Kind::tempo, -1, 140}
          && got[2] == Action{Kind::trackSolo, 0, 1.0} && got[3].kind == Kind::play, "they arrive as the right actions, in order, a bundle included");
    check(clocks.size() == 2 && clocks[0] == ClockAction{ClockKind::tempo, 140.0} && clocks[1].kind == ClockKind::start,
          "tempo and play also arrive as clock actions");
    {
        SyncCommand read{};
        check(mailbox.consume(read) && read.source == SyncSource::osc && read.action == SyncAction::setTempo
              && read.tempo == 140.0, "clock tempo publishes SyncCommand");
        check(mailbox.consume(read) && read.action == SyncAction::start, "clock play publishes SyncCommand");
        check(!mailbox.consume(read), "mailbox drained after clock publishes");
    }
    // Dedicated clock packets (beat + alien aliases) and a refused malformed tempo.
    clocks.clear();
    check(sender.send(juce::OSCMessage("/beat", 4.0f))
          && sender.send(juce::OSCMessage("/alien/transport/tempo", 96.0f))
          && sender.send(juce::OSCMessage("/tempo", 19.0f))
          && sender.send(juce::OSCMessage("/alien/transport/stop")), "send clock packets");
    for (int i = 0; i < 100 && clocks.size() < 3; ++i) juce::MessageManager::getInstance()->runDispatchLoopUntil(20);
    check(clocks.size() == 3, "three valid clock packets arrive; out-of-range tempo is dropped");
    check(clocks[0] == ClockAction{ClockKind::beat, 4.0} && clocks[1] == ClockAction{ClockKind::tempo, 96.0}
          && clocks[2].kind == ClockKind::stop, "beat, alien tempo, and stop clock actions");
    {
        SyncCommand read{};
        check(mailbox.consume(read) && read.action == SyncAction::setBeatPhase && read.position == 4.0, "beat → setBeatPhase");
        check(mailbox.consume(read) && read.action == SyncAction::setTempo && read.tempo == 96.0, "alien tempo → setTempo");
        check(mailbox.consume(read) && read.action == SyncAction::stop, "alien stop → stop");
    }
    // A custom address reaches the receiver as its built-in action and clock action; the built-in one still works.
    got.clear(); clocks.clear();
    remote.addressMap = {{"/fader1", "/track/3/pan"}, {"/go", "/transport/play"}};
    check(sender.send(juce::OSCMessage("/fader1", -0.5f)) && sender.send(juce::OSCMessage("/go", 1)) && sender.send(juce::OSCMessage("/fader2", 0.5f))
          && sender.send(juce::OSCMessage("/master/volume", 0.5f)), "send custom addresses");
    for (int i = 0; i < 100 && got.size() < 3; ++i) juce::MessageManager::getInstance()->runDispatchLoopUntil(20);
    check(got.size() == 3 && got[0] == Action{Kind::trackPan, 2, -0.5} && got[1].kind == Kind::play && got[2] == Action{Kind::masterVolume, -1, 1.0},
          "mapped addresses arrive as their targets and an unmapped unknown one is dropped");
    check(clocks.size() == 1 && clocks[0].kind == ClockKind::start, "a mapped play is also a clock start");
    while (true) { SyncCommand drain{}; if (!mailbox.consume(drain)) break; }
    remote.addressMap.clear();
    remote.stop();
    check(!remote.isListening(), "stopped");
    got.clear();
    clocks.clear();
    sender.send(juce::OSCMessage("/transport/stop"));
    for (int i = 0; i < 10; ++i) juce::MessageManager::getInstance()->runDispatchLoopUntil(20);
    check(got.empty() && clocks.empty(), "nothing arrives once it is stopped");

    // Feedback send: OscFeedback reaches a loopback receiver; bad ports/hosts are refused.
    OscFeedback feedback;
    check(!feedback.connect("127.0.0.1", 80), "feedback refuses a privileged port");
    check(!feedback.connect("bad host", 9001), "feedback refuses a host with spaces");
    FeedbackCapture capture;
    int feedbackPort = 0;
    for (const int base : {49310, 37310, 23310, 13310, 9310})
        for (int candidate = base; candidate < base + 40 && feedbackPort == 0; ++candidate)
            if (capture.start(candidate)) feedbackPort = candidate;
    check(feedbackPort != 0, "feedback capture binds a free port");
    check(feedback.connect("127.0.0.1", feedbackPort) && feedback.isConnected(), "feedback sender connects");
    check(feedback.send(playingFeedback(true)) && feedback.send(*tempoFeedback(120))
          && feedback.send(*trackMuteFeedback(0, true, 4)) && feedback.send(*trackSoloFeedback(1, false, 4)), "feedback send");
    for (int i = 0; i < 100 && capture.got.size() < 4; ++i) juce::MessageManager::getInstance()->runDispatchLoopUntil(20);
    check(capture.got.size() == 4, "four feedback messages arrive");
    check(capture.got[0].address == "/transport/playing" && capture.got[0].value == 1.0f, "playing feedback arrives");
    check(capture.got[1].address == "/tempo" && capture.got[1].value == 120.0f, "tempo feedback arrives");
    check(capture.got[2].address == "/track/1/mute" && capture.got[2].value == 1.0f, "mute feedback arrives");
    check(capture.got[3].address == "/track/2/solo" && capture.got[3].value == 0.0f, "solo feedback arrives");
    feedback.disconnect();
    check(!feedback.isConnected(), "feedback disconnected");
    capture.got.clear();
    feedback.send(playingFeedback(false));
    for (int i = 0; i < 10; ++i) juce::MessageManager::getInstance()->runDispatchLoopUntil(20);
    check(capture.got.empty(), "nothing is sent once feedback is disconnected");
    capture.stop();

    std::cout << "PASS: OSC control validation, settings, listen loopback, feedback send and clock sync\n";
}
