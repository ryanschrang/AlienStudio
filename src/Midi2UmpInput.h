#pragma once
// MIDI-10 / PARITY-41 residual: device UMP → live MIDI 1.0 input pipe.
// Feeds Universal MIDI Packet words through midi2::route into MidiInputPipe.
// Fixture backend covers CI without hardware. Windows backend probes for
// Windows MIDI Services; opens a real App SDK endpoint when the SDK bridge is
// linked or injected, and refuses cleanly otherwise.
// Out of scope: SysEx librarian, MIDI-CI, high-res plugin delivery, UMP output.
#include "Midi2Ump.h"
#include "MidiInputEngine.h"
#include <array>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <string>
#include <utility>
#include <vector>

#if defined(_WIN32)
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <objbase.h>
// Windows RPC headers define small as a macro; JUCE uses it as an enum name.
#ifdef small
#undef small
#endif
#endif

namespace alien::midi2 {

enum class Availability : std::uint8_t {
    ready = 0,
    osNotSupported,
    serviceUnavailable,
    sdkRuntimeUnavailable,
    noEndpoint,
    openFailed,
    refused
};

inline const char* availabilityMessage(Availability a) noexcept {
    switch (a) {
    case Availability::ready: return "UMP input ready";
    case Availability::osNotSupported: return "UMP input requires Windows MIDI Services";
    case Availability::serviceUnavailable: return "Windows MIDI Services not detected";
    case Availability::sdkRuntimeUnavailable:
        return "Windows MIDI Services App SDK runtime not linked; UMP device open deferred";
    case Availability::noEndpoint: return "No UMP-capable MIDI endpoint";
    case Availability::openFailed: return "Could not open UMP MIDI endpoint";
    case Availability::refused: return "UMP input refused";
    }
    return "UMP input unavailable";
}

// Downscale a UMP word stream into the existing MIDI 1.0 live pipe.
// Channel-voice → MidiInputPipe::push; selected system realtime → pushSystem.
// Incomplete trailing packets are left for the caller (returns words consumed).
inline std::size_t feedPipe(MidiInputPipe& pipe, MidiInputPipe::Token token,
                            const std::uint32_t* words, std::size_t count,
                            double timestampMs = 0.0) noexcept {
    if (words == nullptr || count == 0 || token == 0) return 0;
    std::size_t i = 0;
    while (i < count) {
        Packet packet{};
        if (!parse(words + i, count - i, packet)) {
            const auto need = wordCount(messageTypeOf(words[i]));
            if (count - i < need) break; // truncated — wait for more words
            i += need;                   // skip complete but rejected packet
            continue;
        }
        routeMidi1(packet, [&](int status, int a, int b) noexcept {
            if (status == 0xf8 || status == 0xfa || status == 0xfb || status == 0xfc) {
                const std::uint8_t byte = static_cast<std::uint8_t>(status);
                pipe.pushSystem(token, &byte, 1, timestampMs);
                return;
            }
            pipe.push(token, status, a, b, timestampMs);
        });
        i += packet.wordCount;
    }
    return i;
}

struct UmpEndpoint {
    std::string identifier;
    std::string name;
    bool umpCapable{true};
    bool operator==(const UmpEndpoint&) const = default;
};

class UmpInputConnection {
public:
    virtual ~UmpInputConnection() = default;
    virtual void start() = 0;
    virtual void stop() = 0;
};

class UmpInputBackend {
public:
    virtual ~UmpInputBackend() = default;
    virtual Availability probe() = 0;
    virtual std::vector<UmpEndpoint> available() = 0;
    virtual std::unique_ptr<UmpInputConnection> open(const std::string& id, MidiInputPipe&, MidiInputPipe::Token) = 0;
    virtual Availability lastRefuse() const noexcept { return Availability::refused; }
};

// Optional Windows MIDI Services App SDK surface used by WindowsUmpInputBackend.
// Production builds link the WinRT projection (ALIEN_HAVE_WINDOWS_MIDI_SERVICES);
// tests inject StubWindowsMidiServicesSdk without hardware.
class WindowsMidiServicesSdk {
public:
    virtual ~WindowsMidiServicesSdk() = default;
    virtual Availability probe() = 0;
    virtual std::vector<UmpEndpoint> enumerate() = 0;
    virtual std::unique_ptr<UmpInputConnection> openEndpoint(const std::string& id, MidiInputPipe&,
                                                             MidiInputPipe::Token) = 0;
    virtual Availability lastRefuse() const noexcept = 0;
};

#if defined(ALIEN_HAVE_WINDOWS_MIDI_SERVICES) && defined(_WIN32)
std::unique_ptr<WindowsMidiServicesSdk> makeWindowsMidiServicesAppSdk();
#endif

// Message-thread lifecycle for UMP endpoints writing into a shared MidiInputPipe.
class UmpInputDeviceManager {
public:
    enum class State { off, connected, disconnected, error, unavailable };
    UmpInputDeviceManager(UmpInputBackend& b, MidiInputPipe& p) : backend(b), pipe(p) { refresh(); }
    ~UmpInputDeviceManager() { close(); }
    Availability probe() { return backend.probe(); }
    void selectOff() { close(); wanted.clear(); name.clear(); state = State::off; }
    bool selectEndpoint(const std::string& id) {
        if (id.empty()) { selectOff(); return false; }
        const auto availability = backend.probe();
        if (availability != Availability::ready) {
            close();
            wanted = id;
            name = id;
            state = State::unavailable;
            refuse = availability;
            return false;
        }
        close();
        wanted = id;
        const auto* ep = find(id);
        name = ep ? ep->name : id;
        if (ep == nullptr) {
            state = State::disconnected;
            refuse = Availability::noEndpoint;
            return false;
        }
        const auto token = pipe.beginSession(slot);
        auto connection = backend.open(id, pipe, token);
        if (!connection) {
            pipe.endSession(slot);
            state = State::error;
            refuse = backend.lastRefuse();
            if (refuse == Availability::ready) refuse = Availability::openFailed;
            return false;
        }
        connection_ = std::move(connection);
        connection_->start();
        state = State::connected;
        refuse = Availability::ready;
        return true;
    }
    void refresh(bool retry = false) {
        endpoints = backend.available();
        if (retry && connection_) {
            connection_->stop();
            connection_.reset();
            pipe.endSession(slot);
        }
        if (wanted.empty()) {
            if (state != State::unavailable) state = State::off;
            return;
        }
        if (find(wanted) == nullptr) {
            if (connection_) {
                connection_->stop();
                connection_.reset();
                pipe.endSession(slot);
            }
            state = State::disconnected;
            refuse = Availability::noEndpoint;
            return;
        }
        if (!connection_) selectEndpoint(wanted);
    }
    State getState() const noexcept { return state; }
    Availability refuseReason() const noexcept { return refuse; }
    const std::vector<UmpEndpoint>& getEndpoints() const noexcept { return endpoints; }
    const std::string& selectedIdentifier() const noexcept { return wanted; }
    const std::string& selectedName() const noexcept { return name; }
    bool isConnected() const noexcept { return connection_ != nullptr; }

private:
    const UmpEndpoint* find(const std::string& id) const {
        for (const auto& e : endpoints) if (e.identifier == id) return &e;
        return nullptr;
    }
    void close() {
        if (connection_) {
            connection_->stop();
            connection_.reset();
        }
        pipe.endSession(slot);
        refuse = Availability::ready;
    }

    UmpInputBackend& backend;
    MidiInputPipe& pipe;
    static constexpr std::size_t slot = 0;
    std::unique_ptr<UmpInputConnection> connection_;
    std::vector<UmpEndpoint> endpoints;
    std::string wanted, name;
    State state{State::off};
    Availability refuse{Availability::ready};
};

// CI / unit-test backend: open succeeds; caller injects UMP words (no hardware).
class FixtureUmpInputBackend final : public UmpInputBackend {
public:
    class Connection final : public UmpInputConnection {
    public:
        Connection(MidiInputPipe& p, MidiInputPipe::Token t) : pipe(p), token(t) {}
        void start() override { started = true; }
        void stop() override { started = false; }
        // Returns words consumed (incomplete trailing UMP stays in carry).
        std::size_t inject(const std::uint32_t* words, std::size_t count, double timestampMs = 0.0) noexcept {
            if (!started || words == nullptr || count == 0) return 0;
            std::size_t offset = 0;
            if (carryCount > 0) {
                while (offset < count && carryCount < carry.size())
                    carry[carryCount++] = words[offset++];
                const auto used = feedPipe(pipe, token, carry.data(), carryCount, timestampMs);
                if (used < carryCount) {
                    const auto remain = carryCount - used;
                    for (std::size_t i = 0; i < remain; ++i) carry[i] = carry[used + i];
                    carryCount = remain;
                } else {
                    carryCount = 0;
                }
            }
            if (offset >= count) return count;
            const auto used = feedPipe(pipe, token, words + offset, count - offset, timestampMs);
            const auto leftover = (count - offset) - used;
            if (leftover > 0 && leftover <= carry.size()) {
                for (std::size_t i = 0; i < leftover; ++i) carry[i] = words[offset + used + i];
                carryCount = leftover;
            }
            return offset + used;
        }
        std::size_t pendingWords() const noexcept { return carryCount; }

    private:
        MidiInputPipe& pipe;
        MidiInputPipe::Token token;
        bool started{};
        std::array<std::uint32_t, 4> carry{};
        std::size_t carryCount{};
    };

    void setEndpoints(std::vector<UmpEndpoint> list) {
        endpoints = std::move(list);
        refuse = Availability::ready;
    }
    Availability probe() override {
        refuse = Availability::ready;
        return Availability::ready;
    }
    std::vector<UmpEndpoint> available() override { return endpoints; }
    std::unique_ptr<UmpInputConnection> open(const std::string& id, MidiInputPipe& pipe, MidiInputPipe::Token token) override {
        for (const auto& e : endpoints) {
            if (e.identifier != id) continue;
            if (!e.umpCapable) {
                refuse = Availability::refused;
                return {};
            }
            auto connection = std::make_unique<Connection>(pipe, token);
            last = connection.get();
            refuse = Availability::ready;
            return connection;
        }
        refuse = Availability::noEndpoint;
        last = nullptr;
        return {};
    }
    Availability lastRefuse() const noexcept override { return refuse; }
    Connection* lastConnection() const noexcept { return last; }

private:
    std::vector<UmpEndpoint> endpoints;
    Availability refuse{Availability::ready};
    Connection* last{};
};

// CI stub for the App SDK surface: enumerate/open without Windows or hardware.
class StubWindowsMidiServicesSdk final : public WindowsMidiServicesSdk {
public:
    class Connection final : public UmpInputConnection {
    public:
        Connection(MidiInputPipe& p, MidiInputPipe::Token t) : pipe(p), token(t) {}
        void start() override { started = true; }
        void stop() override { started = false; }
        std::size_t inject(const std::uint32_t* words, std::size_t count, double timestampMs = 0.0) noexcept {
            if (!started || words == nullptr || count == 0) return 0;
            return feedPipe(pipe, token, words, count, timestampMs);
        }

    private:
        MidiInputPipe& pipe;
        MidiInputPipe::Token token;
        bool started{};
    };

    void setEndpoints(std::vector<UmpEndpoint> list) {
        endpoints = std::move(list);
        refuse = Availability::ready;
    }
    void setProbeResult(Availability value) noexcept { probeResult = value; }
    void setOpenFail(bool fail) noexcept { forceOpenFail = fail; }

    Availability probe() override {
        refuse = probeResult;
        return refuse;
    }
    std::vector<UmpEndpoint> enumerate() override {
        if (probe() != Availability::ready) return {};
        return endpoints;
    }
    std::unique_ptr<UmpInputConnection> openEndpoint(const std::string& id, MidiInputPipe& pipe,
                                                     MidiInputPipe::Token token) override {
        if (probe() != Availability::ready) return {};
        if (forceOpenFail) {
            refuse = Availability::openFailed;
            last = nullptr;
            return {};
        }
        for (const auto& e : endpoints) {
            if (e.identifier != id) continue;
            if (!e.umpCapable) {
                refuse = Availability::refused;
                last = nullptr;
                return {};
            }
            auto connection = std::make_unique<Connection>(pipe, token);
            last = connection.get();
            refuse = Availability::ready;
            return connection;
        }
        refuse = Availability::noEndpoint;
        last = nullptr;
        return {};
    }
    Availability lastRefuse() const noexcept override { return refuse; }
    Connection* lastConnection() const noexcept { return last; }

private:
    std::vector<UmpEndpoint> endpoints;
    Availability probeResult{Availability::ready};
    Availability refuse{Availability::ready};
    bool forceOpenFail{};
    Connection* last{};
};

// Probe Windows MIDI Services (COM placeholder) and open via App SDK when linked
// or when a test injects WindowsMidiServicesSdk. Without an SDK, open refuses.
class WindowsUmpInputBackend final : public UmpInputBackend {
public:
    Availability probe() override {
        if (overrideProbe) {
            refuse = probeOverride;
            cached = true;
            return refuse;
        }
        if (cached) return refuse;
        if (auto* sdk = resolveSdk()) {
            refuse = sdk->probe();
            cached = true;
            return refuse;
        }
#if !defined(_WIN32)
        refuse = Availability::osNotSupported;
#else
        if (!servicePresent()) {
            refuse = Availability::serviceUnavailable;
        } else {
            // Service bits may be present, but this build does not link the App SDK
            // projection needed to open UMP endpoints. Refuse open cleanly.
            refuse = Availability::sdkRuntimeUnavailable;
        }
#endif
        cached = true;
        return refuse;
    }
    std::vector<UmpEndpoint> available() override {
        if (probe() != Availability::ready) return {};
        if (auto* sdk = resolveSdk()) return sdk->enumerate();
        return {};
    }
    std::unique_ptr<UmpInputConnection> open(const std::string& id, MidiInputPipe& pipe,
                                             MidiInputPipe::Token token) override {
        const auto availability = probe();
        if (availability != Availability::ready) {
            refuse = availability;
            return {};
        }
        if (auto* sdk = resolveSdk()) {
            auto connection = sdk->openEndpoint(id, pipe, token);
            refuse = connection ? Availability::ready : sdk->lastRefuse();
            if (!connection && refuse == Availability::ready) refuse = Availability::openFailed;
            return connection;
        }
        refuse = Availability::sdkRuntimeUnavailable;
        return {};
    }
    Availability lastRefuse() const noexcept override { return refuse; }

    // Inject an App SDK bridge (tests) or clear to use the linked WinRT default.
    void setSdk(WindowsMidiServicesSdk* sdk) noexcept {
        injectedSdk = sdk;
        cached = false;
    }
    WindowsMidiServicesSdk* sdk() const noexcept { return resolveSdk(); }

    // Test hook: force a probe result without touching COM (non-Windows CI).
    void setProbeOverride(Availability forced) noexcept {
        overrideProbe = true;
        probeOverride = forced;
        cached = false;
    }
    void clearProbeOverride() noexcept {
        overrideProbe = false;
        cached = false;
    }
    void invalidateProbe() noexcept { cached = false; }

private:
    WindowsMidiServicesSdk* resolveSdk() const noexcept {
        if (injectedSdk != nullptr) return injectedSdk;
#if defined(ALIEN_HAVE_WINDOWS_MIDI_SERVICES) && defined(_WIN32)
        if (!ownedSdk) ownedSdk = makeWindowsMidiServicesAppSdk();
        return ownedSdk.get();
#else
        return nullptr;
#endif
    }
#if defined(_WIN32)
    bool servicePresent() {
        // microsoft/MIDI detectmidi sample: activate MidiSrvTransport placeholder.
        struct __declspec(uuid("2BA15E4E-5417-4A66-85B8-2B2260EFBC84")) MidiSrvTransportPlaceholder : ::IUnknown {};
        const HRESULT init = CoInitializeEx(nullptr, COINIT_MULTITHREADED);
        const bool needUninit = SUCCEEDED(init);
        IUnknown* unknown = nullptr;
        const HRESULT hr = CoCreateInstance(__uuidof(MidiSrvTransportPlaceholder), nullptr,
                                            CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&unknown));
        if (unknown != nullptr) unknown->Release();
        if (needUninit) CoUninitialize();
        return hr != REGDB_E_CLASSNOTREG && SUCCEEDED(hr);
    }
#else
    static bool servicePresent() { return false; }
#endif

    Availability refuse{Availability::osNotSupported};
    bool cached{};
    bool overrideProbe{};
    Availability probeOverride{Availability::osNotSupported};
    WindowsMidiServicesSdk* injectedSdk{};
#if defined(ALIEN_HAVE_WINDOWS_MIDI_SERVICES) && defined(_WIN32)
    mutable std::unique_ptr<WindowsMidiServicesSdk> ownedSdk;
#endif
};

} // namespace alien::midi2

#if defined(ALIEN_HAVE_WINDOWS_MIDI_SERVICES) && defined(_WIN32)
#include "WindowsMidiServicesAppSdk.h"
#endif
