#pragma once
// Control messages for out-of-process plugin hosting (roadmap 8.2 part 2 / B7).
//
// Audio stays on the audio rings (SandboxTransport.h). These frames ride the event rings:
// the host loads and prepares a VST3 in the worker; the worker answers Ok or Error.
// getState / state let the host keep a recent copy of the plugin state so a replacement worker can be
// restored after a crash (part 5). MIDI for instruments travels in the audio frame (part 3); parameter
// automation and editors are later parts.
#include "SandboxTransport.h"
#include <algorithm>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

namespace alien::sandbox::proto {

enum class Msg : std::uint32_t {
    load = 1,       // host -> worker: VST3 description XML + optional state
    prepare = 2,    // host -> worker: sample rate + block size
    getState = 3,   // host -> worker: send the plugin's current state (answered with state, or error)
    araDocument = 4,   // host -> worker: the ARA document of the slot's track (AraWire.h), answered ok or error
    araNotes = 6,      // host -> worker: u32 ARA region; answered with a state frame of ara::Note, or error
    showEditor = 5,    // host -> worker: open the plug-in window; u32 = the ARA region to select (0: none)
    ok = 100,       // worker -> host (optional PrepareInfo after prepare)
    error = 101,    // worker -> host: utf-8 reason
    state = 102,    // worker -> host: the plugin state as base64 utf-8
};

#pragma pack(push, 1)
struct Envelope {
    std::uint32_t type{0};
    std::uint32_t bytes{0};   // payload size that follows
};
#pragma pack(pop)
static_assert(sizeof(Envelope) == 8, "event envelope is two uint32 fields");

inline bool encode(Msg type, const void* payload, std::uint32_t payloadBytes, std::vector<std::uint8_t>& out) {
    out.resize(sizeof(Envelope) + payloadBytes);
    Envelope env{static_cast<std::uint32_t>(type), payloadBytes};
    std::memcpy(out.data(), &env, sizeof env);
    if (payloadBytes > 0 && payload != nullptr)
        std::memcpy(out.data() + sizeof env, payload, payloadBytes);
    return true;
}

inline bool decode(const void* frame, std::uint32_t frameBytes, Msg& type, const std::uint8_t*& payload, std::uint32_t& payloadBytes) noexcept {
    if (frame == nullptr || frameBytes < sizeof(Envelope)) return false;
    Envelope env{};
    std::memcpy(&env, frame, sizeof env);
    if (sizeof(Envelope) + static_cast<std::size_t>(env.bytes) != frameBytes) return false;
    type = static_cast<Msg>(env.type);
    payloadBytes = env.bytes;
    payload = env.bytes == 0 ? nullptr : static_cast<const std::uint8_t*>(frame) + sizeof env;
    return true;
}

// Load payload: uint32 xmlBytes, xml utf-8, uint32 stateBytes, state utf-8 (base64), uint8 instrument (0/1), uint8 ARA (0/1).
inline std::vector<std::uint8_t> makeLoadPayload(const std::string& descriptionXml, const std::string& stateBase64, bool instrument, bool ara = false) {
    std::vector<std::uint8_t> payload;
    const auto appendU32 = [&](std::uint32_t v) {
        const auto at = payload.size();
        payload.resize(at + 4);
        std::memcpy(payload.data() + at, &v, 4);
    };
    appendU32(static_cast<std::uint32_t>(descriptionXml.size()));
    const auto xmlAt = payload.size();
    payload.resize(xmlAt + descriptionXml.size());
    if (!descriptionXml.empty())
        std::memcpy(payload.data() + xmlAt, descriptionXml.data(), descriptionXml.size());
    appendU32(static_cast<std::uint32_t>(stateBase64.size()));
    const auto stateAt = payload.size();
    payload.resize(stateAt + stateBase64.size());
    if (!stateBase64.empty())
        std::memcpy(payload.data() + stateAt, stateBase64.data(), stateBase64.size());
    payload.push_back(instrument ? 1 : 0);
    payload.push_back(ara ? 1 : 0);
    return payload;
}

inline bool parseLoadPayload(const std::uint8_t* data, std::uint32_t bytes,
                             std::string& descriptionXml, std::string& stateBase64, bool& instrument, bool* ara = nullptr) {
    if (data == nullptr || bytes < 9) return false;
    std::uint32_t xmlLen = 0, stateLen = 0;
    std::memcpy(&xmlLen, data, 4);
    if (static_cast<std::size_t>(8 + xmlLen) > bytes) return false;
    descriptionXml.assign(reinterpret_cast<const char*>(data + 4), xmlLen);
    std::memcpy(&stateLen, data + 4 + xmlLen, 4);
    if (static_cast<std::size_t>(9 + xmlLen + stateLen) > bytes) return false;
    stateBase64.assign(reinterpret_cast<const char*>(data + 8 + xmlLen), stateLen);
    instrument = data[8 + xmlLen + stateLen] != 0;
    if (ara != nullptr) *ara = static_cast<std::size_t>(9 + xmlLen + stateLen) < bytes && data[9 + xmlLen + stateLen] != 0;
    return true;
}

#pragma pack(push, 1)
struct PreparePayload {
    double sampleRate{44100.0};
    std::int32_t blockSize{512};
};
struct PrepareInfo {
    std::int32_t latencySamples{0};
    float tailSeconds{0.0f};
};
#pragma pack(pop)

// The host's playhead for one block. It rides in the audio frame ahead of the block's MIDI.
struct Transport {
    enum : std::uint32_t { present = 1, playing = 2, recording = 4, looping = 8, hasLoop = 16,
                           hasTempo = 32, hasPpq = 64, hasBarStart = 128, hasMeter = 256 };
    std::int64_t samples{};
    double tempo{}, ppq{}, barStart{}, loopStart{}, loopEnd{};
    std::int32_t numerator{}, denominator{};
    std::uint32_t flags{}, reserved{};
};
static_assert(sizeof(Transport) == 64, "the transport block has one layout on both sides");

// MIDI rides in the audio frame (SandboxTransport.h), after the samples, so a block's events reach the worker
// with that block and keep their sample positions. Each event: uint32 sample offset, uint16 length, bytes.
// No JUCE and no allocation: the audio thread writes into a buffer sized when the plugin was loaded.
constexpr std::uint32_t midiEventHeaderBytes = 6;

struct MidiWriter {
    std::uint8_t* data{nullptr};
    std::uint32_t capacity{0}, used{0};
    // False when the event does not fit (the caller counts it and decides what to carry over).
    bool add(std::uint32_t sampleOffset, const std::uint8_t* bytes, std::uint32_t length) noexcept {
        if (data == nullptr || length == 0 || length > 0xffffu || capacity - used < midiEventHeaderBytes + length || used > capacity) return false;
        const std::uint16_t len16 = static_cast<std::uint16_t>(length);
        std::memcpy(data + used, &sampleOffset, 4);
        std::memcpy(data + used + 4, &len16, 2);
        std::memcpy(data + used + midiEventHeaderBytes, bytes, length);
        used += midiEventHeaderBytes + length;
        return true;
    }
};

// Calls fn(sampleOffset, bytes, length) for every well-formed event; stops at the first malformed one.
template <typename Fn>
inline void forEachMidiEvent(const std::uint8_t* data, std::uint32_t bytes, Fn&& fn) {
    std::uint32_t at = 0;
    while (data != nullptr && bytes - at >= midiEventHeaderBytes && at <= bytes) {
        std::uint32_t offset = 0;
        std::uint16_t length = 0;
        std::memcpy(&offset, data + at, 4);
        std::memcpy(&length, data + at + 4, 2);
        if (length == 0 || bytes - at - midiEventHeaderBytes < length) return;
        fn(offset, data + at + midiEventHeaderBytes, static_cast<std::uint32_t>(length));
        at += midiEventHeaderBytes + length;
    }
}

// Live supervisors: beat them while a load/prepare wait blocks the message thread so sibling
// workers do not think the host died (their orphan timeout is short).
namespace detail {
struct KeepAlive {
    std::mutex mutex;
    std::vector<Sandbox*> live;
};
inline KeepAlive& keepAlive() {
    static KeepAlive state;
    return state;
}
} // namespace detail

inline void registerSandbox(Sandbox* sandbox) {
    if (sandbox == nullptr) return;
    auto& state = detail::keepAlive();
    std::lock_guard<std::mutex> lock(state.mutex);
    if (std::find(state.live.begin(), state.live.end(), sandbox) == state.live.end())
        state.live.push_back(sandbox);
}

inline void unregisterSandbox(Sandbox* sandbox) {
    auto& state = detail::keepAlive();
    std::lock_guard<std::mutex> lock(state.mutex);
    state.live.erase(std::remove(state.live.begin(), state.live.end(), sandbox), state.live.end());
}

inline void beatAllSandboxes() {
    auto& state = detail::keepAlive();
    std::lock_guard<std::mutex> lock(state.mutex);
    for (auto* sandbox : state.live)
        if (sandbox != nullptr && sandbox->hostPort() != nullptr)
            sandbox->hostPort()->beat();
}

inline bool push(Sandbox& sandbox, Msg type, const void* payload, std::uint32_t payloadBytes) {
    std::vector<std::uint8_t> frame;
    encode(type, payload, payloadBytes, frame);
    return sandbox.tryPushHostEvent(frame.data(), static_cast<std::uint32_t>(frame.size()));
}

inline bool pushLoad(Sandbox& sandbox, const std::string& descriptionXml, const std::string& stateBase64, bool instrument, bool ara = false) {
    const auto payload = makeLoadPayload(descriptionXml, stateBase64, instrument, ara);
    return push(sandbox, Msg::load, payload.data(), static_cast<std::uint32_t>(payload.size()));
}

inline bool pushPrepare(Sandbox& sandbox, double sampleRate, int blockSize) {
    PreparePayload p{sampleRate, blockSize};
    return push(sandbox, Msg::prepare, &p, static_cast<std::uint32_t>(sizeof p));
}

struct Reply {
    bool ok{false};
    std::string error;
    PrepareInfo info{};
    bool hasState{false};
    std::string state;   // base64, set when the worker answered getState
};

inline bool pushGetState(Sandbox& sandbox) { return push(sandbox, Msg::getState, nullptr, 0); }

// Non-blocking. Reads at most the replies already queued. Returns true once a terminal reply was read into
// `reply`. With wantState the caller waits for a state (or an error): a late ok from an earlier request is
// skipped. Without it a late state frame is skipped, so an abandoned getState cannot answer a later load.
inline bool tryReadReply(Sandbox& sandbox, std::vector<std::uint8_t>& frame, Reply& reply, bool wantState) {
    if (frame.empty()) frame.resize(sandbox.sharedChannel() ? sandbox.sharedChannel()->header().eventCapacity : 16 * 1024);
    for (int guard = 0; guard < 64; ++guard) {
        std::uint32_t size = 0;
        if (!sandbox.tryPopWorkerEvent(frame.data(), static_cast<std::uint32_t>(frame.size()), size) || size == 0) return false;
        Msg type{};
        const std::uint8_t* payload = nullptr;
        std::uint32_t payloadBytes = 0;
        if (!decode(frame.data(), size, type, payload, payloadBytes)) continue;
        if (type == Msg::error) {
            reply.error.assign(reinterpret_cast<const char*>(payload), payloadBytes);
            if (reply.error.empty()) reply.error = "worker reported an error";
            return true;
        }
        if (wantState && type == Msg::state) {
            reply.ok = true;
            reply.hasState = true;
            reply.state.assign(reinterpret_cast<const char*>(payload), payloadBytes);
            return true;
        }
        if (!wantState && type == Msg::ok) {
            reply.ok = true;
            if (payloadBytes >= sizeof(PrepareInfo) && payload != nullptr)
                std::memcpy(&reply.info, payload, sizeof(PrepareInfo));
            return true;
        }
    }
    return false;
}

// Spins on the worker event ring until Ok/Error (or State/Error with wantState) or the deadline.
// Message thread only. Beats every registered sandbox so a long load cannot orphan siblings.
inline Reply waitReply(Sandbox& sandbox, std::int64_t waitMicros, bool wantState = false) {
    Reply reply;
    std::vector<std::uint8_t> frame;
    const std::int64_t deadline = nowMicros() + waitMicros;
    while (nowMicros() < deadline) {
        beatAllSandboxes();
        sandbox.poll(Sandbox::nowMillis(), false);
        if (tryReadReply(sandbox, frame, reply, wantState)) return reply;
        std::this_thread::sleep_for(std::chrono::milliseconds(1));
    }
    reply.error = "timed out waiting for the plugin worker";
    return reply;
}

} // namespace alien::sandbox::proto
