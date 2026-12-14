#pragma once

#include "DrumPadFx.h"
#include <juce_core/juce_core.h>
#include <optional>

namespace alien {

inline constexpr std::array drumPadInsertTypes{"off", "saturation", "bitCrusher", "mono"};

inline juce::var drumPadInsertsToVar(const DrumPadInsertChain& chain) {
    juce::Array<juce::var> slots;
    for (const auto& slot : chain) {
        const auto type = static_cast<std::size_t>(slot.effect);
        if (type >= drumPadInsertTypes.size()) return {};
        juce::var value(new juce::DynamicObject());
        value.getDynamicObject()->setProperty("type", drumPadInsertTypes[type]);
        value.getDynamicObject()->setProperty("amount", static_cast<int>(slot.amount));
        slots.add(value);
    }
    return juce::var(slots);
}

inline std::optional<DrumPadInsertChain> drumPadInsertsFromVar(const juce::var& value) {
    const auto* slots = value.getArray();
    if (slots == nullptr || slots->size() != static_cast<int>(drumPadInsertCount)) return {};
    DrumPadInsertChain chain;
    for (int i = 0; i < slots->size(); ++i) {
        const auto* slot = (*slots)[i].getDynamicObject();
        if (slot == nullptr) return {};
        const auto& type = slot->getProperty("type");
        const auto& amount = slot->getProperty("amount");
        if (!type.isString() || !amount.isInt() || static_cast<int>(amount) < 0 || static_cast<int>(amount) > 100) return {};
        const auto label = type.toString();
        const auto found = std::find_if(drumPadInsertTypes.begin(), drumPadInsertTypes.end(), [&](const char* name) { return label == name; });
        if (found == drumPadInsertTypes.end()) return {};
        auto& insert = chain[static_cast<std::size_t>(i)];
        insert = {static_cast<DrumPadEffect>(found - drumPadInsertTypes.begin()), static_cast<std::uint8_t>(static_cast<int>(amount))};
        if (!insert.valid()) return {};
    }
    return chain;
}

} // namespace alien
