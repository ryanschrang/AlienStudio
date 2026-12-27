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

// UISCALE-09: views that reflow when the minimum window leaves them too little room.
// A mixer channel strip shorter than this drops its captions and tightens its rows, so the fader and meter
// keep a usable height (the full stack of rows alone is 378 px).
inline constexpr int mixerStripCompactHeight = 520;
// A mixer panel shorter than this puts the crossfader in its header row and trims its margins.
inline constexpr int mixerPanelCompactHeight = 600;
// A plug-in panel shorter than this, with the browser stacked above the rack controls, tightens its rows and
// puts the help text beside the browser (the full stacked layout needs this height to show everything).
inline constexpr int pluginPanelCompactHeight = 606;
// A song view narrower than this moves the position read-out above the toolbar buttons and narrows the
// snap and length controls, so the read-out and the Export button stay whole.
inline constexpr int songToolbarCompactWidth = 1180;

} // namespace alien::ui::breakpoint
