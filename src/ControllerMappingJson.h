#pragma once
#include "ControllerMapping.h"
#include <juce_core/juce_core.h>

namespace alien::controller_map {

inline void writeOptions(juce::DynamicObject& mapping, const ControlOptions& options) {
    if (options == ControlOptions{}) return;
    auto* object = new juce::DynamicObject();
    object->setProperty("mode", controlModeName(options.mode));
    object->setProperty("min", options.minimum);
    object->setProperty("max", options.maximum);
    object->setProperty("invert", options.inverted);
    if (options.pickup) object->setProperty("pickup", true);
    mapping.setProperty("options", juce::var(object));
}

inline std::optional<ControlOptions> readOptions(const juce::DynamicObject& mapping) {
    if (!mapping.hasProperty("options")) return ControlOptions{};
    const auto* object = mapping.getProperty("options").getDynamicObject();
    if (object == nullptr) return std::nullopt;
    ControlOptions options;
    if (object->hasProperty("mode")) {
        const auto& value = object->getProperty("mode");
        const auto mode = value.isString() ? controlModeNamed(value.toString()) : std::nullopt;
        if (!mode) return std::nullopt;
        options.mode = *mode;
    }
    const auto readNumber = [&](const char* key, double& number) {
        if (!object->hasProperty(key)) return true;
        const auto& value = object->getProperty(key);
        if (!value.isDouble() && !value.isInt() && !value.isInt64()) return false;
        number = static_cast<double>(value);
        return std::isfinite(number);
    };
    if (!readNumber("min", options.minimum) || !readNumber("max", options.maximum)) return std::nullopt;
    const auto readFlag = [object](const char* key, bool& flag) {
        if (!object->hasProperty(key)) return true;
        const auto& value = object->getProperty(key);
        if (!value.isBool()) return false;
        flag = static_cast<bool>(value);
        return true;
    };
    if (!readFlag("invert", options.inverted) || !readFlag("pickup", options.pickup)) return std::nullopt;
    return options;
}

} // namespace alien::controller_map
