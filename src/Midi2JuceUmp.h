#pragma once
// MIDI-10: the app's bridge to Windows MIDI Services, through JUCE's UMP layer. JUCE talks to the service only when
// the build links the Windows.Devices.Midi2 package (ALIEN_WINDOWS_MIDI_SERVICES) and the PC has the service; in
// every other case its backend is not `wms`, the probe says so, and the MIDI 1.0 ports are used as before.
// Message thread, except the input callback.
#include "Midi2UmpOutput.h"
#include <juce_audio_devices/juce_audio_devices.h>
#include <memory>
#include <optional>
#include <string>
#include <utility>
#include <vector>

namespace alien::midi2 {

class JuceUmpSdk final : public WindowsMidiServicesSdk {
    class Input final : public UmpInputConnection, private juce::ump::Consumer {
    public:
        Input(juce::ump::Session s, juce::ump::Input i, MidiInputPipe& p, MidiInputPipe::Token t, SysexCollector::Sink sink)
            : session(std::move(s)), input(std::move(i)), pipe(p), token(t), sysex(std::move(sink)) {}
        ~Input() override { stop(); }
        void start() override {
            if (!started) { started = true; input.addConsumer(*this); }
        }
        void stop() override {
            if (started) { started = false; input.removeConsumer(*this); }
        }

    private:
        void consume(juce::ump::Iterator begin, juce::ump::Iterator end, double time) override {
            const double stamp = arrivalMs(time, juce::Time::getMillisecondCounterHiRes());
            for (auto it = begin; it != end; ++it) {
                const auto view = *it;
                sysex.feed(view.data(), view.size());
                feedPipe(pipe, token, view.data(), view.size(), stamp);
            }
        }

        juce::ump::Session session;
        juce::ump::Input input;
        MidiInputPipe& pipe;
        const MidiInputPipe::Token token;
        SysexCollector sysex;
        bool started{};
    };

    class Output final : public UmpOutputConnection {
    public:
        Output(juce::ump::Session s, juce::ump::Output o) : session(std::move(s)), output(std::move(o)) {}
        bool send(const std::uint32_t* words, std::size_t count) override {
            if (!wholePackets(words, count) || !output.isAlive()) return false;
            return output.send(juce::ump::Iterator(words, count), juce::ump::Iterator(words + count, 0));
        }
        void close() override { output = {}; }

    private:
        juce::ump::Session session;
        juce::ump::Output output;
    };

public:
    Availability probe() override {
        auto* endpoints = juce::ump::Endpoints::getInstance();
        refuse = endpoints != nullptr && endpoints->getBackend() == juce::ump::Backend::wms
            ? Availability::ready : Availability::sdkRuntimeUnavailable;
        return refuse;
    }

    std::vector<UmpEndpoint> enumerate() override {
        std::vector<UmpEndpoint> result;
        if (probe() != Availability::ready) return result;
        auto* endpoints = juce::ump::Endpoints::getInstance();
        for (const auto& id : endpoints->getEndpoints()) {
            const auto endpoint = endpoints->getEndpoint(id);
            if (!endpoint) continue;
            UmpEndpoint item;
            item.identifier = identifierOf(id);
            item.name = endpoint->getName().toStdString();
            item.umpCapable = endpoint->getProtocol() == juce::ump::PacketProtocol::MIDI_2_0;
            item.canReceive = id.src.isNotEmpty();
            item.canSend = id.dst.isNotEmpty();
            result.push_back(std::move(item));
        }
        return result;
    }

    std::unique_ptr<UmpInputConnection> openEndpoint(const std::string& id, MidiInputPipe& pipe,
                                                     MidiInputPipe::Token token) override {
        if (probe() != Availability::ready) return {};
        const auto endpoint = find(id);
        auto session = juce::ump::Endpoints::getInstance()->makeSession("Alien Studio MIDI 2.0 input");
        if (!endpoint || !session.isAlive()) return refused(endpoint ? Availability::openFailed : Availability::noEndpoint);
        auto input = session.connectInput(*endpoint, juce::ump::PacketProtocol::MIDI_2_0);
        if (!input.isAlive()) return refused(Availability::openFailed);
        return std::make_unique<Input>(std::move(session), std::move(input), pipe, token, sysexSink);
    }

    std::unique_ptr<UmpOutputConnection> openOutput(const std::string& id) override {
        if (probe() != Availability::ready) return {};
        const auto endpoint = find(id);
        auto session = juce::ump::Endpoints::getInstance()->makeSession("Alien Studio MIDI 2.0 output");
        if (!endpoint || !session.isAlive()) {
            refuse = endpoint ? Availability::openFailed : Availability::noEndpoint;
            return {};
        }
        auto output = session.connectOutput(*endpoint);
        if (!output.isAlive()) { refuse = Availability::openFailed; return {}; }
        return std::make_unique<Output>(std::move(session), std::move(output));
    }

    void setSysexSink(SysexCollector::Sink sink) override { sysexSink = std::move(sink); }
    Availability lastRefuse() const noexcept override { return refuse; }

private:
    static std::string identifierOf(const juce::ump::EndpointId& id) {
        return (id.dst.isNotEmpty() ? id.dst : id.src).toStdString();
    }
    static std::optional<juce::ump::EndpointId> find(const std::string& identifier) {
        for (const auto& id : juce::ump::Endpoints::getInstance()->getEndpoints())
            if (identifierOf(id) == identifier) return id;
        return {};
    }
    std::unique_ptr<UmpInputConnection> refused(Availability why) {
        refuse = why;
        return {};
    }

    SysexCollector::Sink sysexSink;
    Availability refuse{Availability::sdkRuntimeUnavailable};
};

} // namespace alien::midi2
