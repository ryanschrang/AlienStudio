#pragma once
#include <array>
#include <algorithm>
#include <atomic>
#include <cstddef>
#include <cstdint>
#include <cmath>
#include <utility>

namespace alien {
// Audio-thread-owned MIDI gates. Repeated note-ons retrigger; one note-off
// releases the current gate. MIDI channels have independent sustain/ownership.
class MidiNoteState {
public:
    static bool supported(int status, int a, int b) noexcept {
        // All seven MIDI 1.0 channel voice statuses. For two-byte messages, b is padding.
        return status >= 0x80 && status <= 0xef && a >= 0 && a <= 127 && b >= 0 && b <= 127;
    }
    template<class Send> void handle(int status, int a, int b, Send&& send) noexcept {
        if (!supported(status, a, b)) return;
        const auto channel = static_cast<std::size_t>(status & 15);
        const int type = status & 0xf0;
        if (type != 0x80 && type != 0x90 && type != 0xb0) return;
        auto& c = channels[channel];
        if ((status & 0xf0) == 0xb0) {
            if (a == 64) {
                c.sustain = b >= 64;
                if (!c.sustain) for (int n = 0; n < 128; ++n)
                    if (!c.down[static_cast<std::size_t>(n)]) release(channel, n, send);
            } else if (a == 121) {
                c.sustain = false;
                for (int n = 0; n < 128; ++n) if (!c.down[static_cast<std::size_t>(n)]) release(channel, n, send);
            } else if (a == 120 || a == 123) {
                for (int n = 0; n < 128; ++n) {
                    c.down[static_cast<std::size_t>(n)] = false;
                    if (a == 120 || !c.sustain) release(channel, n, send);
                }
                // Negative pitch is a source-local hard silence, used by CC120.
                if (a == 120) { c.sustain = false; send(-1, 0.0f, static_cast<int>(channel) + 1); }
            } else return;
            return;
        }
        const auto note = static_cast<std::size_t>(a);
        if ((status & 0xf0) == 0x90 && b > 0) {
            release(channel, a, send);
            c.down[note] = c.sounding[note] = true;
            masks[note] |= static_cast<std::uint16_t>(1u << channel);
            send(a, static_cast<float>(b) / 127.0f, static_cast<int>(channel) + 1);
        } else {
            c.down[note] = false;
            if (!c.sustain) release(channel, a, send);
        }
    }
    template<class Send> void reset(Send&& send) noexcept {
        for (std::size_t ch = 0; ch < channels.size(); ++ch) {
            for (int n = 0; n < 128; ++n) release(ch, n, send);
            channels[ch] = {};
        }
    }
    std::uint16_t pitchMask(std::size_t note) const noexcept { return note < masks.size() ? masks[note] : 0; }
private:
    template<class Send> void release(std::size_t ch, int note, Send&& send) noexcept {
        const auto n = static_cast<std::size_t>(note);
        if (!channels[ch].sounding[n]) return;
        channels[ch].sounding[n] = false;
        masks[n] &= static_cast<std::uint16_t>(~(1u << ch));
        send(note, 0.0f, static_cast<int>(ch) + 1);
    }
    struct Channel { std::array<bool, 128> down{}, sounding{}; bool sustain{}; };
    std::array<Channel, 16> channels{};
    std::array<std::uint16_t, 128> masks{};
};

// Bounded multiple-producer/single-audio-consumer pipe. Producers make ONE
// nonblocking attempt to claim the write side; contention/full storage requests
// a reset instead of losing a note-off. The audio side never claims this flag,
// waits, allocates, logs, or accesses device handles. Sessions reject late device
// callbacks; revisions discard events queued before a panic/reset.
class MidiInputPipe {
public:
    using Token = std::uint64_t;
    static constexpr std::size_t maxSources = 16;
    struct SystemEvent { Token token{}; std::uint8_t source{}; double timestampMs{}; std::array<std::uint8_t, 16> bytes{}; std::uint8_t size{}; };
    Token beginSession() noexcept {
        return beginSession(0);
    }
    Token beginSession(std::size_t source) noexcept {
        if (source >= maxSources) return 0;
        const auto token = nextToken.fetch_add(1, std::memory_order_acq_rel) + 1;
        activeTokens[source].store(token, std::memory_order_release);
        sourceResetMask.fetch_or(static_cast<std::uint32_t>(1u << source), std::memory_order_acq_rel);
        return token;
    }
    void endSession(std::size_t source) noexcept {
        if (source >= maxSources) return;
        activeTokens[source].store(0, std::memory_order_release);
        sourceResetMask.fetch_or(static_cast<std::uint32_t>(1u << source), std::memory_order_acq_rel);
    }
    void requestReset() noexcept { revision.fetch_add(1, std::memory_order_acq_rel); }
    // arrivalMs is when the message came in, on the engine's millisecond clock; 0 when not known.
    bool push(Token token, int status, int a, int b, double arrivalMs = 0.0) noexcept {
        if (!active(token) || token == 0
            || !MidiNoteState::supported(status, a, b)) return false;
        received.fetch_add(1, std::memory_order_relaxed);
        const auto eventRevision = revision.load(std::memory_order_acquire);
        if (writer.test_and_set(std::memory_order_acquire)) { overflow(); return false; }
        const auto w = write.load(std::memory_order_relaxed);
        const auto next = (w + 1) % events.size();
        if (next == read.load(std::memory_order_acquire)) {
            writer.clear(std::memory_order_release); overflow(); return false;
        }
        events[w] = {token, eventRevision, sourceFor(token), status, a, b, arrivalMs};
        write.store(next, std::memory_order_release);
        writer.clear(std::memory_order_release);
        return true;
    }
    bool pushSystem(Token token, const std::uint8_t* bytes, std::size_t size, double timestampMs) noexcept {
        if (token == 0 || !active(token) || bytes == nullptr
            || !std::isfinite(timestampMs) || size == 0 || size > SystemEvent{}.bytes.size()) return false;
        const auto status = bytes[0];
        const bool realtime = size == 1 && (status == 0xf8 || status == 0xfa || status == 0xfb || status == 0xfc);
        const bool quarterFrame = size == 2 && status == 0xf1 && bytes[1] <= 0x7f;
        const bool fullFrame = size == 10 && status == 0xf0 && bytes[1] == 0x7f && bytes[3] == 1
            && bytes[4] == 1 && bytes[9] == 0xf7 && bytes[2] <= 0x7f && bytes[5] <= 0x7f
            && bytes[6] <= 0x7f && bytes[7] <= 0x7f && bytes[8] <= 0x7f;
        if (!realtime && !quarterFrame && !fullFrame) return false;
        if (systemWriter.test_and_set(std::memory_order_acquire)) { systemOverflows.fetch_add(1, std::memory_order_relaxed); return false; }
        const auto w = systemWrite.load(std::memory_order_relaxed);
        const auto next = (w + 1) % systemEvents.size();
        if (next == systemRead.load(std::memory_order_acquire)) {
            systemWriter.clear(std::memory_order_release);
            systemOverflows.fetch_add(1, std::memory_order_relaxed);
            return false;
        }
        SystemEvent event{token, sourceFor(token), timestampMs, {}, static_cast<std::uint8_t>(size)};
        std::copy_n(bytes, size, event.bytes.begin());
        systemEvents[w] = event;
        systemWrite.store(next, std::memory_order_release);
        systemWriter.clear(std::memory_order_release);
        return true;
    }
    bool popSystem(SystemEvent& event) noexcept {
        for (;;) {
            const auto r = systemRead.load(std::memory_order_relaxed);
            if (r == systemWrite.load(std::memory_order_acquire)) return false;
            const auto candidate = systemEvents[r];
            systemRead.store((r + 1) % systemEvents.size(), std::memory_order_release);
            if (active(candidate.token)) { event = candidate; return true; }
        }
    }
    std::uint64_t systemOverflowCount() const noexcept { return systemOverflows.load(std::memory_order_relaxed); }
    template<class Send> void process(Send&& send) noexcept {
        process(std::forward<Send>(send), [](int, int, int) noexcept {});
    }
    template<class Send, class Control> void process(Send&& send, Control&& control) noexcept {
        process(std::forward<Send>(send), std::forward<Control>(control), [](int, int, bool) noexcept { return false; });
    }
    // `noteTap(channel, note, on)` sees every note-on and note-off before the note state does and returns true to take
    // it (a pad mapped to a controller target): a taken note never sounds, is never held and is not forwarded.
    template<class Send, class Control, class NoteTap> void process(Send&& send, Control&& control, NoteTap&& noteTap) noexcept {
        processRouted([&](int n, float v, int ch, std::uint8_t) noexcept { send(n, v, ch); },
            [&](int ch, int cc, int value, std::uint8_t) noexcept { control(ch, cc, value); }, std::forward<NoteTap>(noteTap));
    }
    template<class Send, class Control> void processRouted(Send&& send, Control&& control) noexcept {
        processRouted(std::forward<Send>(send), std::forward<Control>(control), [](int, int, bool) noexcept { return false; });
    }
    template<class Send, class Control, class NoteTap> void processRouted(Send&& send, Control&& control, NoteTap&& noteTap) noexcept {
        processRoutedWithToken(std::forward<Send>(send),
            [&](int channel, int cc, int value, std::uint8_t source, Token) noexcept { control(channel, cc, value, source); },
            std::forward<NoteTap>(noteTap));
    }
    // A consumer assembling a multi-byte control can use the event's token to distinguish devices reusing a port slot.
    template<class Send, class Control, class NoteTap>
    void processRoutedWithToken(Send&& send, Control&& control, NoteTap&& noteTap) noexcept {
        processRoutedWithToken(std::forward<Send>(send), std::forward<Control>(control),
            std::forward<NoteTap>(noteTap), [](int, int, int, std::uint8_t) noexcept {});
    }
    template<class Send, class Control, class NoteTap, class ChannelVoice>
    void processRoutedWithToken(Send&& send, Control&& control, NoteTap&& noteTap, ChannelVoice&& channelVoice) noexcept {
        auto resetSources = [&]() noexcept {
            currentArrivalMs = 0.0;
            for (std::size_t source = 0; source < states.size(); ++source)
                states[source].reset([&](int n, float v, int ch) noexcept { send(n, v, ch, static_cast<std::uint8_t>(source)); });
        };
        if (synchronize(resetSources)) control(-1, -1, -1, 0, 0); // Device reset, panic or queue overflow.
        const auto resetMask = sourceResetMask.exchange(0, std::memory_order_acq_rel);
        for (std::size_t source = 0; source < states.size(); ++source)
            if ((resetMask & static_cast<std::uint32_t>(1u << source)) != 0)
                states[source].reset([&](int n, float v, int ch) noexcept { send(n, v, ch, static_cast<std::uint8_t>(source)); });
        // Bound consumption even while producers continue to send.
        for (std::size_t i = 0; i < events.size(); ++i) {
            const auto r = read.load(std::memory_order_relaxed);
            if (r == write.load(std::memory_order_acquire)) break;
            const auto e = events[r];
            read.store((r + 1) % events.size(), std::memory_order_release);
            if (active(e.token) && e.revision == appliedRevision
                && e.revision == revision.load(std::memory_order_acquire)) {
                currentArrivalMs = e.arrivalMs;
                if ((e.status & 0xf0) == 0xb0)
                    control(e.status & 15, e.a, e.b, e.source, e.token);
                else if ((e.status & 0xf0) == 0xe0)
                    control(e.status & 15, 128, e.a | (e.b << 7), e.source, e.token);
                else if ((e.status & 0xf0) == 0xd0)
                    control(e.status & 15, 129, e.a, e.source, e.token);   // MIDI-08: channel pressure, 0-127
                const int type = e.status & 0xf0;
                if (type == 0xa0 || type == 0xc0) {
                    channelVoice(e.status, e.a, e.b, e.source);
                    continue;
                }
                const bool noteOn = type == 0x90 && e.b > 0;
                if ((type == 0x80 || type == 0x90) && noteTap(e.status & 15, e.a, noteOn)) {
                    if (noteOn) states[e.source].handle(0x80 | (e.status & 15), e.a, 0,
                        [&](int n, float v, int ch) noexcept { send(n, v, ch, e.source); }); // if it sounded before mapping, release it
                    continue;
                }
                states[e.source].handle(e.status, e.a, e.b,
                    [&](int n, float v, int ch) noexcept { send(n, v, ch, e.source); });
            }
        }
        currentArrivalMs = 0.0;
        if (synchronize(resetSources)) control(-1, -1, -1, 0, 0);
        publish();
    }
    // Inside a process callback: when the message being handled came in, or 0 (not known, or a reset's release).
    double eventArrivalMs() const noexcept { return currentArrivalMs; }
    template<class Send> void resetAudio(Send&& send) noexcept {
        requestReset();
        synchronize([]() noexcept { });
        for (std::size_t source = 0; source < states.size(); ++source)
            states[source].reset([&](int n, float v, int ch) noexcept { send(n, v, ch); });
        publish();
    }
    bool isNoteOn(int note) const noexcept {
        return note >= 0 && note < 128 && published[static_cast<std::size_t>(note)].load(std::memory_order_relaxed) != 0;
    }
    std::uint64_t activity() const noexcept { return received.load(std::memory_order_relaxed); }
    std::uint64_t overflowCount() const noexcept { return overflows.load(std::memory_order_relaxed); }
private:
    void overflow() noexcept { overflows.fetch_add(1, std::memory_order_relaxed); requestReset(); }
    template<class Send> bool synchronize(Send&& send) noexcept {
        const auto latest = revision.load(std::memory_order_acquire);
        if (latest != appliedRevision) { send(); appliedRevision = latest; return true; }
        return false;
    }
    void publish() noexcept {
        for (std::size_t n = 0; n < published.size(); ++n) {
            std::uint16_t mask{};
            for (const auto& sourceState : states) mask |= sourceState.pitchMask(n);
            published[n].store(mask, std::memory_order_relaxed);
        }
    }
    bool active(Token token) const noexcept {
        if (token == 0) return false;
        for (const auto& activeToken : activeTokens) if (activeToken.load(std::memory_order_acquire) == token) return true;
        return false;
    }
    std::uint8_t sourceFor(Token token) const noexcept {
        for (std::size_t i = 0; i < activeTokens.size(); ++i)
            if (activeTokens[i].load(std::memory_order_acquire) == token) return static_cast<std::uint8_t>(i);
        return 0;
    }
    struct Event { Token token{}, revision{}; std::uint8_t source{}; int status{}, a{}, b{}; double arrivalMs{}; };
    std::array<SystemEvent, 256> systemEvents{};
    std::atomic<std::size_t> systemRead{}, systemWrite{};
    std::atomic_flag systemWriter = ATOMIC_FLAG_INIT;
    std::atomic<std::uint64_t> systemOverflows{};
    std::array<Event, 512> events{};
    std::atomic<std::size_t> read{}, write{};
    std::atomic_flag writer = ATOMIC_FLAG_INIT;
    std::array<std::atomic<Token>, maxSources> activeTokens{};
    std::atomic<Token> nextToken{}, revision{1}, received{}, overflows{};
    std::atomic<std::uint32_t> sourceResetMask{};
    std::array<std::atomic<std::uint16_t>, 128> published{};
    std::array<MidiNoteState, maxSources> states{};
    Token appliedRevision{};
    double currentArrivalMs{};   // consumer only
    static_assert(std::atomic<Token>::is_always_lock_free && std::atomic<std::uint16_t>::is_always_lock_free
        && std::atomic<std::size_t>::is_always_lock_free);
};
}
