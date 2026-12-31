#pragma once
// INST-08: the shape of one factory preset of a stock effect. The tables are in the *Presets.h files beside this one and
// are put together in StockPresets.h. A preset lists plain values (Hz, dB, ms, 0..1, a choice index, 0/1); every sound
// parameter it does not list goes back to the effect's default.
#include "../UiLocale.h"
#include <array>
#include <span>

namespace alien::stock_presets {
struct Value {
    const char* parameter;
    float value;
};
struct Preset {
    const char* effect;           // the stock effect's id (stock::catalog)
    const char* id;               // stable within the effect, never translated
    locale::Id name, tip;
    std::span<const Value> values;
};
} // namespace alien::stock_presets
