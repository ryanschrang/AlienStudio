#pragma once
// Where the new stock devices are registered (docs/NEW_DEVICES_PLAN.md). StockEffects.h includes this once Effect is
// defined; include StockEffects.h, not this file.
//
// To add a device: put it in its own header in this folder and include that here, append one line to stock::catalog
// (never reorder: catalog[n] is used by index), and return it below. A device with a deviceText() needs no editor of
// its own. An instrument derives from Instrument, goes in stock::instrumentCatalog and is returned by the second one.

#include "Instrument.h"

#include "LeyLines.h"
#include "Whistler.h"

namespace alien::stock {
inline std::unique_ptr<Effect> createDevice(const juce::String& id) {
    if (id == catalog[35].id) return std::make_unique<LeyLinesEffect>();
    return {};
}
inline std::unique_ptr<Effect> createDeviceInstrument(const juce::String& id) {
    if (id == instrumentCatalog[1].id) return std::make_unique<Whistler>();
    return {};
}
} // namespace alien::stock
