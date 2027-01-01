#pragma once
// PARITY-09: a MIDI FX chain as a JSON list of {id, kind, on, params}, shared by the project file (format 78) and
// chain presets. Each device saves only the numbers its kind has. midiFxFromVar refuses an unknown kind, the wrong
// number of params, a number out of range, too many devices or two devices with one id, and leaves `out` alone then.
#include "MidiFx.h"
#include <algorithm>
#include <juce_core/juce_core.h>

namespace alien {

inline juce::var midiFxToVar(const midifx::ChainSettings& chain) {
    juce::Array<juce::var> devices;
    for (int i = 0; i < chain.count; ++i) {
        const auto& d = chain.devices[static_cast<std::size_t>(i)];
        auto* object = new juce::DynamicObject();
        object->setProperty("id", static_cast<int>(d.id));
        object->setProperty("kind", juce::String(midifx::info(d.kind).id));
        object->setProperty("on", d.enabled);
        juce::Array<juce::var> params;
        // A Chord device that plays a fixed shape writes the two numbers it always has, so older chain files stay alike.
        int count = midifx::info(d.kind).params;
        if (d.kind == midifx::Kind::chord && std::all_of(d.param.begin() + 2, d.param.end(), [](float v) { return v == 0.0f; })) count = 2;
        for (int p = 0; p < count; ++p) params.add(static_cast<double>(d.param[static_cast<std::size_t>(p)]));
        object->setProperty("params", params);
        devices.add(juce::var(object));
    }
    return juce::var(devices);
}

inline bool midiFxFromVar(const juce::var& value, midifx::ChainSettings& out) {
    const auto* list = value.getArray();
    if (list == nullptr || list->size() > midifx::maxDevices) return false;
    midifx::ChainSettings chain;
    for (const auto& item : *list) {
        const auto* object = item.getDynamicObject();
        if (object == nullptr) return false;
        const auto kindName = object->getProperty("kind");
        const auto on = object->getProperty("on");
        const auto paramsValue = object->getProperty("params");
        const auto* params = paramsValue.getArray();
        midifx::Kind kind{};
        if (!kindName.isString() || !on.isBool() || params == nullptr
            || !midifx::kindFromId(kindName.toString().toRawUTF8(), kind)
            || (params->size() != midifx::info(kind).params && !(kind == midifx::Kind::chord && params->size() == 2))) return false;
        auto device = midifx::Device::make(kind);
        device.enabled = static_cast<bool>(on);
        for (int p = 0; p < params->size(); ++p) {
            const auto& number = (*params)[p];
            if (!number.isInt() && !number.isDouble()) return false;
            device.param[static_cast<std::size_t>(p)] = static_cast<float>(static_cast<double>(number));
        }
        if (!chain.add(device)) return false;   // add() checks every number is in range, and numbers the device
        if (object->hasProperty("id")) {        // automation lanes name a device by this id
            const auto& id = object->getProperty("id");
            if (!id.isInt() || static_cast<int>(id) < 1 || static_cast<int>(id) > 65535) return false;
            chain.devices[static_cast<std::size_t>(chain.count - 1)].id = static_cast<std::uint16_t>(static_cast<int>(id));
        }
    }
    if (!chain.valid()) return false;   // two devices with one id, say
    out = chain;
    return true;
}


} // namespace alien
