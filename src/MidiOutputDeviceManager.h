#pragma once
#include "MidiOutputEngine.h"
#include <memory>
#include <string>
#include <vector>

namespace alien {

struct MidiOutputDevice {
    std::string identifier, name;
    bool umpCapable{};
    bool operator==(const MidiOutputDevice&) const = default;
};

class MidiOutputConnection {
public:
    virtual ~MidiOutputConnection() = default;
    virtual bool start() = 0;
    virtual void stop() = 0; // Stops the worker, clears pending messages and sends all-notes-off.
};

class MidiOutputBackend {
public:
    virtual ~MidiOutputBackend() = default;
    virtual std::vector<MidiOutputDevice> available() = 0;
    virtual std::unique_ptr<MidiOutputConnection> open(const std::string&, MidiOutputPipe&) = 0;
};

// Message-thread lifecycle. The output worker is stopped and notes are released
// before a device handle is replaced or destroyed.
class MidiOutputDeviceManager {
public:
    enum class State { off, connected, disconnected, error };
    MidiOutputDeviceManager(MidiOutputBackend& b, MidiOutputPipe& p) : backend(b), pipe(p) {}
    ~MidiOutputDeviceManager() { close(); }

    void selectOff() { close(); wanted.clear(); name.clear(); state = State::off; }
    void selectDevice(const std::string& id, const std::string& fallbackName = {}) {
        close(); wanted = id;
        const auto* device = find(id);
        if (!device) device = findUniqueName(fallbackName);
        name = device ? device->name : fallbackName.empty() ? id : fallbackName;
        state = State::disconnected;
        if (device) connect(device->identifier);
    }
    void refresh(bool retry = false) {
        refresh(backend.available(), retry);
    }
    void refresh(const std::vector<MidiOutputDevice>& available, bool retry = false) {
        devices = available;
        if (wanted.empty()) return;
        const auto* device = find(wanted);
        if (!device) device = findUniqueName(name);
        if (!device) {
            if (connection) close();
            state = State::disconnected;
        } else {
            name = device->name;
            if (retry && connection) close();
            if (!connection && (state == State::disconnected || retry)) connect(device->identifier);
        }
    }

    State getState() const noexcept { return state; }
    const std::vector<MidiOutputDevice>& getDevices() const noexcept { return devices; }
    const std::string& selectedIdentifier() const noexcept { return connected.empty() ? wanted : connected; }
    const std::string& selectedName() const noexcept { return name; }

private:
    const MidiOutputDevice* find(const std::string& id) const {
        for (const auto& d : devices) if (d.identifier == id) return &d;
        return nullptr;
    }
    const MidiOutputDevice* findUniqueName(const std::string& candidate) const {
        if (candidate.empty()) return nullptr;
        const MidiOutputDevice* match = nullptr;
        for (const auto& device : devices) if (device.name == candidate) {
            if (match != nullptr) return nullptr; // Do not guess between same-name ports.
            match = &device;
        }
        return match;
    }
    void close() {
        pipe.setEnabled(false);
        if (connection) { connection->stop(); connection.reset(); }
        connected.clear();
    }
    void connect(const std::string& identifier) {
        auto candidate = backend.open(identifier, pipe);
        if (!candidate) { state = State::error; return; }
        pipe.setEnabled(true);
        if (!candidate->start()) { pipe.setEnabled(false); state = State::error; return; }
        connection = std::move(candidate);
        connected = identifier;
        state = State::connected;
    }

    MidiOutputBackend& backend;
    MidiOutputPipe& pipe;
    std::unique_ptr<MidiOutputConnection> connection;
    std::vector<MidiOutputDevice> devices;
    std::string wanted, connected, name;
    State state{State::off};
};

} // namespace alien
