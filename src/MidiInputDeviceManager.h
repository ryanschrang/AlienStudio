#pragma once
#include "MidiInputEngine.h"
#include <algorithm>
#include <array>
#include <memory>
#include <string>
#include <vector>

namespace alien {
struct MidiInputDevice { std::string identifier, name; bool operator==(const MidiInputDevice&) const = default; };
class MidiInputConnection {
public:
    virtual ~MidiInputConnection() = default;
    virtual void start() = 0;
    virtual void stop() = 0; // Must quiesce callbacks before destruction.
};
class MidiInputBackend {
public:
    virtual ~MidiInputBackend() = default;
    virtual std::vector<MidiInputDevice> available() = 0;
    virtual std::unique_ptr<MidiInputConnection> open(const std::string&, MidiInputPipe&, MidiInputPipe::Token) = 0;
};
// Message-thread lifecycle. Each physical port gets its own queue source and can be
// stopped/reconnected without closing the other ports.
class MidiInputDeviceManager {
public:
    enum class State { off, test, connected, disconnected, error };
    MidiInputDeviceManager(MidiInputBackend& b, MidiInputPipe& p) : backend(b), pipe(p) { refresh(); }
    ~MidiInputDeviceManager() { closeAll(); }
    void selectOff() { closeAll(); enabled.clear(); wanted.clear(); name.clear(); state = State::off; }
    void selectTest() { selectOff(); testToken = pipe.beginSession(0); name = "Test input"; state = State::test; }
    // Backward compatible single-port selection.
    void selectDevice(const std::string& id) {
        selectOff(); wanted = id;
        const auto* device = find(id); name = device ? device->name : id;
        enableDevice(id, true);
    }
    bool enableDevice(const std::string& id, bool on) {
        if (id.empty()) return false;
        auto found = std::find(enabled.begin(), enabled.end(), id);
        if (on && found == enabled.end()) {
            auto free = std::find(enabled.begin(), enabled.end(), std::string{});
            if (free == enabled.end()) {
                if (enabled.size() >= MidiInputPipe::maxSources) return false;
                enabled.push_back(id);
            } else *free = id;
        } else if (!on && found != enabled.end()) {
            const auto slot = static_cast<std::size_t>(std::distance(enabled.begin(), found));
            closeSlot(slot); *found = {};
        }
        if (on) rebuildConnections();
        state = enabledCount() == 0 ? State::off : hasError() ? State::error : connectedCount() == enabledCount() ? State::connected : State::disconnected;
        return true;
    }
    bool isEnabled(const std::string& id) const { return std::find(enabled.begin(), enabled.end(), id) != enabled.end(); }
    bool isConnected(const std::string& id) const noexcept {
        const auto slot = sourceFor(id);
        return slot >= 0 && connections[static_cast<std::size_t>(slot)] != nullptr;
    }
    const std::vector<std::string>& enabledIdentifiers() const noexcept { return enabled; }
    int sourceFor(const std::string& id) const noexcept {
        const auto i = std::find(enabled.begin(), enabled.end(), id);
        return i == enabled.end() ? -1 : static_cast<int>(std::distance(enabled.begin(), i));
    }
    void refresh(bool retry = false) {
        devices = backend.available();
        if (retry) { closeAllConnections(); errors.fill(false); }
        rebuildConnections();
        if (enabledCount() != 0) state = hasError() ? State::error : connectedCount() == enabledCount() ? State::connected : State::disconnected;
        else if (state != State::test) state = State::off;
    }
    bool sendTest(int status, int note, int velocity) noexcept { return state == State::test && pipe.push(testToken, status, note, velocity); }
    State getState() const noexcept { return state; }
    const std::vector<MidiInputDevice>& getDevices() const noexcept { return devices; }
    const std::string& selectedIdentifier() const noexcept { return wanted; }
    const std::string& selectedName() const noexcept { return name; }
private:
    const MidiInputDevice* find(const std::string& id) const {
        for (const auto& d : devices) if (d.identifier == id) return &d;
        return nullptr;
    }
    std::size_t connectedCount() const noexcept { std::size_t n{}; for (const auto& c : connections) if (c) ++n; return n; }
    std::size_t enabledCount() const noexcept { std::size_t n{}; for (const auto& id : enabled) if (!id.empty()) ++n; return n; }
    bool hasError() const noexcept { for (bool error : errors) if (error) return true; return false; }
    void closeSlot(std::size_t slot) {
        if (slot >= connections.size()) return;
        if (connections[slot]) { pipe.endSession(slot); connections[slot]->stop(); connections[slot].reset(); }  // an empty slot may carry a MIDI 2.0 input
        errors[slot] = false;
    }
    void closeAllConnections() { for (std::size_t i = 0; i < connections.size(); ++i) closeSlot(i); }
    void closeAll() { closeAllConnections(); pipe.endSession(0); testToken = 0; }
    void rebuildConnections() {
        for (std::size_t i = 0; i < connections.size(); ++i) {
            const auto id = i < enabled.size() ? enabled[i] : std::string{};
            const bool present = !id.empty() && find(id) != nullptr;
            if (!present) { if (connections[i]) closeSlot(i); errors[i] = false; continue; }
            if (connections[i] || errors[i]) continue;
            const auto token = pipe.beginSession(i);
            auto connection = backend.open(id, pipe, token);
            if (connection) { errors[i] = false; connections[i] = std::move(connection); connections[i]->start(); }
            else { errors[i] = true; pipe.endSession(i); }
        }
    }
    MidiInputBackend& backend;
    MidiInputPipe& pipe;
    std::array<std::unique_ptr<MidiInputConnection>, MidiInputPipe::maxSources> connections{};
    std::array<bool, MidiInputPipe::maxSources> errors{};
    std::vector<MidiInputDevice> devices;
    std::vector<std::string> enabled;
    std::string wanted, name;
    MidiInputPipe::Token testToken{};
    State state{State::off};
};
}
