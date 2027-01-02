#pragma once
// MIDI-10 / PARITY-41 residual: live MIDI 1.0 -> UMP output.
// Encodes MIDI 1.0 channel-voice and system-realtime messages as Universal MIDI Packet words, either as MIDI 1.0
// channel-voice packets (one word) or upgraded to MIDI 2.0 channel-voice packets (two words) with the spec's
// min-center-max scaling, and defines the output backend contract: a fixture backend for CI, and a Windows backend
// that opens endpoints through the Windows MIDI Services bridge and refuses cleanly without one.
// Wired into the MIDI Out panel for UMP-capable targets (or MIDI 2.0 opt-in); MIDI 1.0 ports keep the JUCE path.
// Out of scope: SysEx over UMP, MIDI-CI, per-note controllers, jitter-reduction timestamps.
#include "Midi2UmpInput.h"
#include "MidiOutputEngine.h"
#include <array>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace alien::midi2 {

enum class UmpMode : std::uint8_t { midi1, midi2 };

inline constexpr std::string_view umpOutputIdPrefix = "ump:";

inline bool isUmpOutputId(std::string_view id) noexcept {
    return id.size() > umpOutputIdPrefix.size()
        && id.compare(0, umpOutputIdPrefix.size(), umpOutputIdPrefix) == 0;
}

inline std::string makeUmpOutputId(std::string_view endpointId) {
    std::string out;
    out.reserve(umpOutputIdPrefix.size() + endpointId.size());
    out.append(umpOutputIdPrefix);
    out.append(endpointId);
    return out;
}

inline std::string_view stripUmpOutputId(std::string_view id) noexcept {
    return isUmpOutputId(id) ? id.substr(umpOutputIdPrefix.size()) : id;
}

inline const char* availabilityMessageOut(Availability a) noexcept {
    switch (a) {
    case Availability::ready: return windowsMidiServices ? "MIDI 2.0 output ready (Microsoft preview Windows MIDI Services API)" : "MIDI 2.0 output ready";
    case Availability::osNotSupported: return windowsMidiServices ? "UMP output requires Windows MIDI Services" : "MIDI 2.0 output is not available here";
    case Availability::serviceUnavailable: return windowsMidiServices ? "Windows MIDI Services not detected" : "MIDI 2.0 is not available on this system";
    case Availability::sdkRuntimeUnavailable:
        return windowsMidiServices
            ? "Windows MIDI Services is not available to this copy of Alien Studio; MIDI 1.0 ports still work"
            : "MIDI 2.0 is not available on this system; MIDI 1.0 ports still work";
    case Availability::noEndpoint: return "No UMP-capable MIDI output endpoint";
    case Availability::openFailed: return "Could not open UMP MIDI output endpoint";
    case Availability::refused: return "UMP output refused";
    }
    return "UMP output unavailable";
}

struct UmpPacketOut {
    std::array<std::uint32_t, 2> words{};
    std::uint8_t count{};
    explicit operator bool() const noexcept { return count != 0; }
};

// Scale an unsigned value up by the MIDI 2.0 min-center-max rule: zero stays zero, the centre stays the centre,
// the top stays the top, and the low bits of the result repeat the value's own bits.
inline constexpr std::uint32_t scaleUp(std::uint32_t value, int sourceBits, int destinationBits) noexcept {
    const int scaleBits = destinationBits - sourceBits;
    std::uint64_t shifted = static_cast<std::uint64_t>(value) << scaleBits;
    if (value <= (1u << (sourceBits - 1))) return static_cast<std::uint32_t>(shifted);
    const int repeatBits = sourceBits - 1;
    std::uint64_t repeat = value & ((1u << repeatBits) - 1u);
    repeat = scaleBits > repeatBits ? repeat << (scaleBits - repeatBits) : repeat >> (repeatBits - scaleBits);
    while (repeat != 0) { shifted |= repeat; repeat >>= repeatBits; }
    return static_cast<std::uint32_t>(shifted);
}

// One MIDI 1.0 message as UMP words. Nothing (count 0) for a status or data byte that is not valid MIDI 1.0, and for
// system messages other than the real-time ones (SysEx and common messages are a later slice).
// In `midi2` mode, a program change stays a MIDI 1.0 packet: the program layout in the existing UMP input is
// not yet checked against the specification, so no bank-aware packet is written here.
inline UmpPacketOut encode(int status, int data1, int data2, std::uint8_t group = 0, UmpMode mode = UmpMode::midi1) noexcept {
    UmpPacketOut out;
    if (status < 0x80 || status > 0xff) return out;
    if (status >= 0xf0) {
        if (status != 0xf8 && status != 0xfa && status != 0xfb && status != 0xfc && status != 0xfe && status != 0xff) return out;
        out.words[0] = systemWord(group, static_cast<std::uint8_t>(status)); out.count = 1;
        return out;
    }
    const int type = status & 0xf0;
    const bool oneData = type == 0xc0 || type == 0xd0;
    if (data1 < 0 || data1 > 127 || data2 < 0 || data2 > 127) return out;
    const auto s = static_cast<std::uint8_t>(status);
    const auto channel = static_cast<std::uint8_t>(status & 0x0f);
    const auto d1 = static_cast<std::uint8_t>(data1);
    const auto d2 = static_cast<std::uint8_t>(oneData ? 0 : data2);
    if (mode == UmpMode::midi1 || type == 0xc0) {
        out.words[0] = midi1Word(group, s, d1, d2); out.count = 1;
        return out;
    }
    out.count = 2;
    switch (type) {
    case 0x80: out.words = {midi2Word0(group, 0x8, channel, d1, 0), scaleUp(d2, 7, 16) << 16}; break;
    case 0x90:   // a MIDI 1.0 note-on with velocity 0 is a note-off
        if (d2 == 0) out.words = {midi2Word0(group, 0x8, channel, d1, 0), 0};
        else out.words = {midi2Word0(group, 0x9, channel, d1, 0), scaleUp(d2, 7, 16) << 16};
        break;
    case 0xa0: out.words = {midi2Word0(group, 0xa, channel, d1, 0), scaleUp(d2, 7, 32)}; break;
    case 0xb0: out.words = {midi2Word0(group, 0xb, channel, d1, 0), scaleUp(d2, 7, 32)}; break;
    case 0xd0: out.words = {midi2Word0(group, 0xd, channel, 0, 0), scaleUp(d1, 7, 32)}; break;
    case 0xe0: out.words = {midi2Word0(group, 0xe, channel, 0, 0), scaleUp(static_cast<std::uint32_t>(d1 | (d2 << 7)), 14, 32)}; break;
    default: out = {}; break;
    }
    return out;
}

// Encode one MIDI 1.0 message (channel-voice or supported realtime) and send it.
// Stack-only; SysEx / MTC / other multi-byte system messages are refused in this slice.
inline bool sendMidi1Bytes(UmpOutputConnection& out, const std::uint8_t* bytes, std::size_t size,
                           UmpMode mode = UmpMode::midi1, std::uint8_t group = 0) noexcept {
    if (bytes == nullptr || size == 0 || size > 3) return false;
    const int status = bytes[0];
    const int data1 = size >= 2 ? bytes[1] : 0;
    const int data2 = size >= 3 ? bytes[2] : 0;
    if (size == 1) {
        if (status < 0xf8) return false;
    } else if (status < 0x80 || status > 0xef) {
        return false;
    }
    const auto packet = encode(status, data1, data2, group, mode);
    if (!packet) return false;
    return out.send(packet.words.data(), packet.count);
}

// Drain completed MIDI Out pipe events into a UMP connection (message/worker thread).
// Skips events that cannot be encoded; never allocates.
inline std::size_t drainPipeToUmp(MidiOutputPipe& pipe, UmpOutputConnection& out,
                                  UmpMode mode = UmpMode::midi1, std::uint8_t group = 0) noexcept {
    std::size_t sent = 0;
    MidiOutputPipe::Event event;
    while (pipe.popCompleted(event)) {
        if (sendMidi1Bytes(out, event.bytes.data(), event.size, mode, group)) ++sent;
    }
    return sent;
}

class UmpOutputBackend {
public:
    virtual ~UmpOutputBackend() = default;
    virtual Availability probe() = 0;
    virtual std::vector<UmpEndpoint> available() = 0;
    virtual std::unique_ptr<UmpOutputConnection> open(const std::string& id) = 0;
    virtual Availability lastRefuse() const noexcept { return Availability::refused; }
};

// Whether `words` is exactly a run of complete, valid UMP packets.
inline bool wholePackets(const std::uint32_t* words, std::size_t count) noexcept {
    if (words == nullptr || count == 0) return false;
    std::size_t i = 0;
    while (i < count) {
        Packet packet{};
        if (!parse(words + i, count - i, packet)) return false;
        if (packet.kind == Kind::reserved || packet.kind == Kind::none) return false;
        i += packet.wordCount;
    }
    return i == count;
}

// CI / unit-test backend: open succeeds for a listed endpoint, and every packet sent is kept for the test to read.
class FixtureUmpOutputBackend final : public UmpOutputBackend {
public:
    class Connection final : public UmpOutputConnection {
    public:
        explicit Connection(std::vector<std::uint32_t>& sink) : sent(sink) {}
        bool send(const std::uint32_t* words, std::size_t count) override {
            if (closed || !wholePackets(words, count)) return false;
            sent.insert(sent.end(), words, words + count);
            return true;
        }
        void close() override { closed = true; }
        bool isClosed() const noexcept { return closed; }
    private:
        std::vector<std::uint32_t>& sent;
        bool closed{};
    };

    void setEndpoints(std::vector<UmpEndpoint> list) { endpoints = std::move(list); refuse = Availability::ready; }
    Availability probe() override { refuse = Availability::ready; return Availability::ready; }
    std::vector<UmpEndpoint> available() override { return endpoints; }
    std::unique_ptr<UmpOutputConnection> open(const std::string& id) override {
        for (const auto& endpoint : endpoints) {
            if (endpoint.identifier != id) continue;
            if (!endpoint.umpCapable) { refuse = Availability::refused; return {}; }
            refuse = Availability::ready;
            return std::make_unique<Connection>(words);
        }
        refuse = Availability::noEndpoint;
        return {};
    }
    Availability lastRefuse() const noexcept override { return refuse; }
    const std::vector<std::uint32_t>& sentWords() const noexcept { return words; }

private:
    std::vector<UmpEndpoint> endpoints;
    std::vector<std::uint32_t> words;
    Availability refuse{Availability::ready};
};

// Windows MIDI Services output. It shares the input backend's probe (same service, same condition) and opens
// endpoints through the same bridge; without one it refuses.
class WindowsUmpOutputBackend final : public UmpOutputBackend {
public:
    Availability probe() override { refuse = probing.probe(); return refuse; }
    std::vector<UmpEndpoint> available() override {
        auto result = probing.available();
        std::erase_if(result, [](const UmpEndpoint& e) { return !e.canSend; });
        return result;
    }
    std::unique_ptr<UmpOutputConnection> open(const std::string& id) override {
        const auto availability = probe();
        if (availability != Availability::ready) { refuse = availability; return {}; }
        auto* sdk = probing.sdk();
        if (sdk == nullptr) { refuse = Availability::sdkRuntimeUnavailable; return {}; }
        auto connection = sdk->openOutput(id);
        refuse = connection ? Availability::ready : sdk->lastRefuse();
        if (!connection && refuse == Availability::ready) refuse = Availability::openFailed;
        return connection;
    }
    Availability lastRefuse() const noexcept override { return refuse; }
    void setSdk(WindowsMidiServicesSdk* sdk) noexcept { probing.setSdk(sdk); }
    void setProbeOverride(Availability forced) noexcept { probing.setProbeOverride(forced); }
    void clearProbeOverride() noexcept { probing.clearProbeOverride(); }
    void invalidateProbe() noexcept { probing.invalidateProbe(); }

private:
    WindowsUmpInputBackend probing;
    Availability refuse{Availability::ready};
};

} // namespace alien::midi2
