#pragma once
// The localised wording of a new stock device. A device returns one from Effect::deviceText; the standard panel
// (DeviceEditor.h) is built from it. Device names and host parameter names stay English and never change.
#include "../UiLocale.h"
#include <span>

namespace alien::stock {
struct Control {
    const char* parameter;
    locale::Id label;
    std::span<const locale::Id> choices{};   // one per value of a choice parameter, in its order
};
struct DeviceText {
    locale::Id tip;                          // what the device does, shown on its panel
    std::span<const Control> controls;       // every parameter, in panel order
};
} // namespace alien::stock
