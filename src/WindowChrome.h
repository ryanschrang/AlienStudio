#pragma once
#include "StudioTheme.h"
#include <juce_gui_basics/juce_gui_basics.h>

#if JUCE_WINDOWS
 #ifndef NOMINMAX
  #define NOMINMAX
 #endif
 #ifndef WIN32_LEAN_AND_MEAN
  #define WIN32_LEAN_AND_MEAN
 #endif
 #include <windows.h>
 #include <dwmapi.h>
 #pragma comment(lib, "dwmapi.lib")
 // windows.h defines `small` (rpcndr.h); keep it from breaking any file that includes this header.
 #ifdef small
  #undef small
 #endif
#endif

// Paints the native title bar of an Alien Studio window in the logo blue.
// Windows 11 (build 22000+) honours the DWM caption, text and border colours;
// older Windows ignores them and keeps the system title bar.
namespace alien::ui {
inline void applyBrandTitleBar([[maybe_unused]] juce::Component& window) {
   #if JUCE_WINDOWS
    auto* peer = window.getPeer();
    if (peer == nullptr) return;
    const auto hwnd = static_cast<HWND>(peer->getNativeHandle());
    if (hwnd == nullptr) return;
    const auto colourRef = [](juce::Colour c) -> COLORREF { return RGB(c.getRed(), c.getGreen(), c.getBlue()); };
    // DWMWA_BORDER_COLOR, DWMWA_CAPTION_COLOR and DWMWA_TEXT_COLOR; numbered so
    // the code builds against SDKs that predate the names.
    const COLORREF caption = colourRef(colours::titleBar), text = colourRef(colours::titleBarText);
    DwmSetWindowAttribute(hwnd, 34, &caption, sizeof(caption));
    DwmSetWindowAttribute(hwnd, 35, &caption, sizeof(caption));
    DwmSetWindowAttribute(hwnd, 36, &text, sizeof(text));
   #endif
}

// A dialog is its own native window, so it needs the colours applied when it opens;
// theme changes afterwards are handled by MainComponent::applyUserAppearance.
inline juce::DialogWindow* launchThemedDialog(juce::DialogWindow::LaunchOptions& options) {
    auto* window = options.launchAsync();
    if (window != nullptr) applyBrandTitleBar(*window);
    return window;
}

// Moves a window so that its native frame, title bar included, is on the screen. JUCE places a dialog before
// Windows adds the title bar above it. In a window too large for the screen the title bar comes first.
inline void keepFrameOnScreen(juce::Component& window) {
    const auto* peer = window.getPeer();
    const auto frame = peer != nullptr ? peer->getFrameSizeIfPresent() : juce::ComponentPeer::OptionalBorderSize{};
    if (!frame) return;
    const auto room = frame->subtractedFrom(window.getParentMonitorArea());
    window.setTopLeftPosition(juce::jmax(room.getX(), juce::jmin(window.getX(), room.getRight() - window.getWidth())),
                              juce::jmax(room.getY(), juce::jmin(window.getY(), room.getBottom() - window.getHeight())));
}
} // namespace alien::ui
