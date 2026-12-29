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
    int span{1};                             // panel cells the control takes across
    // A menu entry that says more than its wording and follows the project scale; null shows the wording alone.
    juce::String (*describe)(int choice, std::uint16_t scaleClasses){};
};
struct DeviceText {
    locale::Id tip;                          // what the device does, shown on its panel
    std::span<const Control> controls;       // every parameter, in panel order
    int cellWidth{104};                      // wider where a menu's entries need it
};
} // namespace alien::stock
