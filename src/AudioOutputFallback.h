#pragma once
// Startup fallback for the audio output. When the default output cannot be opened (a Bluetooth speaker that is
// switched off but still the Windows default, a device another program holds), try the other output devices in a
// sensible order instead of starting with no audio. Pure ordering and selection only, so it is testable without a
// sound card; MainComponent supplies the real device lists and the open call.
#include <cstddef>
#include <string>
#include <vector>

namespace alien::audio_fallback {

struct Candidate { std::string type, device; };
struct TypeDevices { std::string type; std::vector<std::string> devices; };

// Every device once, the current driver type first and the rest in their given order, the device that already
// failed (and empty names) left out. ASIO drivers are never tried: each takes its hardware over, so the
// replacement for a failed one is a Windows audio device.
inline std::vector<Candidate> candidates(const std::string& currentType, const std::string& failedDevice, const std::vector<TypeDevices>& types) {
    std::vector<Candidate> result;
    auto add = [&](const TypeDevices& group) {
        if (group.type == "ASIO") return;
        for (const auto& name : group.devices) {
            if (name.empty() || (group.type == currentType && name == failedDevice)) continue;
            bool seen = false;
            for (const auto& existing : result) seen = seen || (existing.type == group.type && existing.device == name);
            if (!seen) result.push_back({group.type, name});
        }
    };
    for (const auto& group : types) if (group.type == currentType) add(group);
    for (const auto& group : types) if (group.type != currentType) add(group);
    return result;
}

// Calls open(candidate) in order; open returns an empty string on success. Returns the index of the first
// candidate that opened, or -1 when none did. Stops at the first success.
template<class Open>
int openFirstWorking(const std::vector<Candidate>& list, Open&& open) {
    for (std::size_t i = 0; i < list.size(); ++i)
        if (open(list[i]).empty()) return static_cast<int>(i);
    return -1;
}

}
