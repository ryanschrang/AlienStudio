#pragma once

// Named layout breakpoints (UISCALE-06): the window sizes at which the shell changes its layout, and the
// smallest window it is laid out for. Logical pixels; the UI scale is applied on top, so at 150% the same
// physical window has two thirds of this logical area. Part of the theme (StudioTheme.h includes this file);
// kept free of JUCE so WindowLayout.h and tests can read it on its own.
// tests/WorkspaceLayoutTests.cpp lays every workspace view out at the minimum window.
namespace alien::ui::breakpoint {

// The main window is never made smaller than this, and never larger than the maximum.
inline constexpr int minWindowWidth = 960, minWindowHeight = 650;
inline constexpr int maxWindowWidth = 3840, maxWindowHeight = 2160;
// A workspace view detached into its own window keeps the main window's width limits but may be this short.
inline constexpr int minPanelHeight = 360;

// A main window shorter than this shows the short keyboard dock.
inline constexpr int compactHeight = 760;

// A top bar narrower than topBarCompactWidth hides the product name and tightens the view buttons;
// narrower than topBarTightWidth it tightens them again so the tempo display stays usable.
inline constexpr int topBarCompactWidth = 1440, topBarTightWidth = 1180;

// The FX dock below the editor takes what is left once the editor has editorMinHeightAboveFxDock,
// up to fxDockMaxHeight.
inline constexpr int editorMinHeightAboveFxDock = 140, fxDockMaxHeight = 208;

} // namespace alien::ui::breakpoint
