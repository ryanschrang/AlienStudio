#pragma once
#include <juce_audio_utils/juce_audio_utils.h>
#include <juce_gui_basics/juce_gui_basics.h>
#include "LayoutBreakpoints.h"
#include <array>
#include <optional>
#include <cmath>

// Alien Studio visual system: one set of design tokens, a LookAndFeel that
// draws every stock JUCE control in the studio style, and a small vector
// glyph library so icons stay crisp at any DPI without bundling image files.
namespace alien::ui {

// One swatch set. `colours::` holds the set currently on screen (message thread only). Built-in
// themes and a custom skin copy their values in through applyPalette, then the window repaints.
struct Palette {
    juce::Colour window, surface, raised, control, hover, inset, line, lineStrong;
    juce::Colour text, textDim, textFaint;
    juce::Colour accent, accentInk, warning, danger, mute, solo, lcd, lcdText;
    juce::Colour titleBar, titleBarText, thumb;
};

inline Palette graphitePalette() {
    return {
        juce::Colour(0xff11141a), juce::Colour(0xff191d25), juce::Colour(0xff202530), juce::Colour(0xff29313d),
        juce::Colour(0xff343e4d), juce::Colour(0xff10141b), juce::Colour(0xff2b3340), juce::Colour(0xff495565),
        juce::Colour(0xffeef2f7), juce::Colour(0xffb0bac9), juce::Colour(0xff8994a5),
        juce::Colour(0xff4fe0b6), juce::Colour(0xff06231a), juce::Colour(0xffffb547), juce::Colour(0xffff5d5d),
        juce::Colour(0xffffc94a), juce::Colour(0xff5aa9ff), juce::Colour(0xff0a1411), juce::Colour(0xff8ff5d6),
        juce::Colour(0xff191d25), juce::Colour(0xffeef2f7), juce::Colour(0xfff2f4f6)
    };
}

inline Palette lightPalette() {
    return {
        juce::Colour(0xfff3f0e8), juce::Colour(0xfffbfaf6), juce::Colour(0xffffffff), juce::Colour(0xffe6e1d6),
        juce::Colour(0xffd9d3c6), juce::Colour(0xffece7dc), juce::Colour(0xffd0c9bb), juce::Colour(0xffb7af9f),
        juce::Colour(0xff1c1b19), juce::Colour(0xff5c574e), juce::Colour(0xff706b61),
        juce::Colour(0xff0c7a5c), juce::Colour(0xfff3fffb), juce::Colour(0xff8a5a00), juce::Colour(0xffb42318),
        juce::Colour(0xff8a6a00), juce::Colour(0xff1d4f91), juce::Colour(0xff10241c), juce::Colour(0xff9cf0d4),
        juce::Colour(0xff0310a8), juce::Colour(0xffffffff), juce::Colour(0xff2a2824)
    };
}

inline Palette highContrastPalette() {
    return {
        juce::Colour(0xff000000), juce::Colour(0xff000000), juce::Colour(0xff000000), juce::Colour(0xff000000),
        juce::Colour(0xff1a1a1a), juce::Colour(0xff000000), juce::Colour(0xffffffff), juce::Colour(0xffffffff),
        juce::Colour(0xffffffff), juce::Colour(0xffffffff), juce::Colour(0xffe6e6e6),
        juce::Colour(0xffffe14a), juce::Colour(0xff000000), juce::Colour(0xffffe14a), juce::Colour(0xffff5d5d),
        juce::Colour(0xffffe14a), juce::Colour(0xff8ec8ff), juce::Colour(0xff000000), juce::Colour(0xffffe14a),
        juce::Colour(0xff000000), juce::Colour(0xffffffff), juce::Colour(0xffffffff)
    };
}

inline Palette nebulaPalette() {
    return {
        juce::Colour(0xff0b0d18), juce::Colour(0xff111526), juce::Colour(0xff181e34), juce::Colour(0xff212946),
        juce::Colour(0xff2b365b), juce::Colour(0xff080a13), juce::Colour(0xff263052), juce::Colour(0xff435387),
        juce::Colour(0xffeef4ff), juce::Colour(0xffa9b8d9), juce::Colour(0xff7687ad),
        juce::Colour(0xff00e5ff), juce::Colour(0xff021b22), juce::Colour(0xffffb84d), juce::Colour(0xffff4d6d),
        juce::Colour(0xffffcc4d), juce::Colour(0xffff44ec), juce::Colour(0xff060a14), juce::Colour(0xff6df3ff),
        juce::Colour(0xff0e1224), juce::Colour(0xffeef4ff), juce::Colour(0xffe8f7ff)
    };
}

inline Palette roswellPalette() {
    return {
        juce::Colour(0xff0b100d), juce::Colour(0xff121a15), juce::Colour(0xff19241d), juce::Colour(0xff223127),
        juce::Colour(0xff2c4033), juce::Colour(0xff080c09), juce::Colour(0xff25362b), juce::Colour(0xff3f5c49),
        juce::Colour(0xffebf7ee), juce::Colour(0xffa7c2ae), juce::Colour(0xff76917d),
        juce::Colour(0xff65ff3b), juce::Colour(0xff072104), juce::Colour(0xffffc145), juce::Colour(0xffff5964),
        juce::Colour(0xffffd152), juce::Colour(0xffa678ff), juce::Colour(0xff061108), juce::Colour(0xff8dff6e),
        juce::Colour(0xff0f1712), juce::Colour(0xffebf7ee), juce::Colour(0xffe8fbe9)
    };
}

inline Palette deepSpaceOledPalette() {
    return {
        juce::Colour(0xff050608), juce::Colour(0xff0b0d12), juce::Colour(0xff12161e), juce::Colour(0xff1a202c),
        juce::Colour(0xff242c3c), juce::Colour(0xff020304), juce::Colour(0xff1d2432), juce::Colour(0xff364258),
        juce::Colour(0xffe9eef5), juce::Colour(0xff9ca8ba), juce::Colour(0xff768396),
        juce::Colour(0xff38d9a9), juce::Colour(0xff041c15), juce::Colour(0xfff7b731), juce::Colour(0xffff5252),
        juce::Colour(0xfff5c542), juce::Colour(0xff4dabf7), juce::Colour(0xff030507), juce::Colour(0xff7ef7d4),
        juce::Colour(0xff080a0e), juce::Colour(0xffe9eef5), juce::Colour(0xffdce4ef)
    };
}

inline Palette analog1984Palette() {
    return {
        juce::Colour(0xff171513), juce::Colour(0xff211e1b), juce::Colour(0xff2b2723), juce::Colour(0xff38322d),
        juce::Colour(0xff463f38), juce::Colour(0xff12100e), juce::Colour(0xff3b352f), juce::Colour(0xff5e544a),
        juce::Colour(0xfff5efe6), juce::Colour(0xffc4b8a8), juce::Colour(0xff9a9083),
        juce::Colour(0xffff9f2e), juce::Colour(0xff241200), juce::Colour(0xffffd166), juce::Colour(0xffef476f),
        juce::Colour(0xfff4c44e), juce::Colour(0xff3bc9db), juce::Colour(0xff130f08), juce::Colour(0xffffd073),
        juce::Colour(0xff1e1b18), juce::Colour(0xfff5efe6), juce::Colour(0xffede3d5)
    };
}

inline Palette outrunSynthwavePalette() {
    return {
        juce::Colour(0xff11091c), juce::Colour(0xff190f2a), juce::Colour(0xff23163a), juce::Colour(0xff2f1e4d),
        juce::Colour(0xff3c2762), juce::Colour(0xff0b0513), juce::Colour(0xff352257), juce::Colour(0xff5a3b8c),
        juce::Colour(0xfff9eefc), juce::Colour(0xffc7b0d9), juce::Colour(0xff977eac),
        juce::Colour(0xffff2e97), juce::Colour(0xff240011), juce::Colour(0xffff9e3b), juce::Colour(0xffff4757),
        juce::Colour(0xffffc048), juce::Colour(0xff00f0ff), juce::Colour(0xff0c0517), juce::Colour(0xffff7ac6),
        juce::Colour(0xff160c26), juce::Colour(0xfff9eefc), juce::Colour(0xffffe6f4)
    };
}

// Near-black, lit with the mascot's neon green, magenta and cyan.
inline Palette midnightPalette() {
    return {
        juce::Colour(0xff04050b), juce::Colour(0xff090b15), juce::Colour(0xff0f1220), juce::Colour(0xff171b2d),
        juce::Colour(0xff222842), juce::Colour(0xff010207), juce::Colour(0xff1b2036), juce::Colour(0xff414b75),
        juce::Colour(0xfff0f3ff), juce::Colour(0xffaab3d4), juce::Colour(0xff7d88ae),
        juce::Colour(0xff8cff2e), juce::Colour(0xff0a1f00), juce::Colour(0xffffc145), juce::Colour(0xffff4d6d),
        juce::Colour(0xffffd04d), juce::Colour(0xffff44ec), juce::Colour(0xff020308), juce::Colour(0xff5cf0ff),
        juce::Colour(0xff070812), juce::Colour(0xff5cf0ff), juce::Colour(0xffe6fbff)
    };
}

inline Palette frostStudioPalette() {
    return {
        juce::Colour(0xffdfe4ec), juce::Colour(0xffeef1f6), juce::Colour(0xffffffff), juce::Colour(0xffd5dce6),
        juce::Colour(0xffc6d0de), juce::Colour(0xffe6ebf2), juce::Colour(0xffc2cbd8), juce::Colour(0xff9aa7ba),
        juce::Colour(0xff141923), juce::Colour(0xff4b5565), juce::Colour(0xff5a6475),
        juce::Colour(0xff0077b6), juce::Colour(0xfff2fbff), juce::Colour(0xffb35c00), juce::Colour(0xffc92a2a),
        juce::Colour(0xff9c6500), juce::Colour(0xff5c4dff), juce::Colour(0xff121923), juce::Colour(0xff72efdd),
        juce::Colour(0xff1b2838), juce::Colour(0xffffffff), juce::Colour(0xff243042)
    };
}

namespace colours {
// Neutral graphite surfaces, darkest to lightest. Reassigned when the user picks another theme.
inline juce::Colour window   = graphitePalette().window;
inline juce::Colour surface  = graphitePalette().surface;
inline juce::Colour raised   = graphitePalette().raised;
inline juce::Colour control  = graphitePalette().control;
inline juce::Colour hover    = graphitePalette().hover;
inline juce::Colour inset    = graphitePalette().inset;
inline juce::Colour line     = graphitePalette().line;
inline juce::Colour lineStrong = graphitePalette().lineStrong;
inline juce::Colour text     = graphitePalette().text;
inline juce::Colour textDim  = graphitePalette().textDim;
inline juce::Colour textFaint = graphitePalette().textFaint;
inline juce::Colour accent   = graphitePalette().accent;
inline juce::Colour accentInk = graphitePalette().accentInk;
inline juce::Colour warning  = graphitePalette().warning;
inline juce::Colour danger   = graphitePalette().danger;
inline juce::Colour mute     = graphitePalette().mute;
inline juce::Colour solo     = graphitePalette().solo;
inline juce::Colour lcd      = graphitePalette().lcd;
inline juce::Colour lcdText  = graphitePalette().lcdText;
inline juce::Colour titleBar = graphitePalette().titleBar;
inline juce::Colour titleBarText = graphitePalette().titleBarText;
inline juce::Colour thumb    = graphitePalette().thumb;
} // namespace colours

inline void applyPalette(const Palette& palette) {
    colours::window = palette.window; colours::surface = palette.surface; colours::raised = palette.raised;
    colours::control = palette.control; colours::hover = palette.hover; colours::inset = palette.inset;
    colours::line = palette.line; colours::lineStrong = palette.lineStrong;
    colours::text = palette.text; colours::textDim = palette.textDim; colours::textFaint = palette.textFaint;
    colours::accent = palette.accent; colours::accentInk = palette.accentInk;
    colours::warning = palette.warning; colours::danger = palette.danger;
    colours::mute = palette.mute; colours::solo = palette.solo;
    colours::lcd = palette.lcd; colours::lcdText = palette.lcdText;
    colours::titleBar = palette.titleBar; colours::titleBarText = palette.titleBarText;
    colours::thumb = palette.thumb;
}

// WCAG 2.x relative luminance and contrast ratio of two opaque colours (1.0 to 21.0).
inline double relativeLuminance(juce::Colour c) {
    const auto lin = [](float v) { return v <= 0.03928f ? static_cast<double>(v) / 12.92
                                                         : std::pow((static_cast<double>(v) + 0.055) / 1.055, 2.4); };
    return 0.2126 * lin(c.getFloatRed()) + 0.7152 * lin(c.getFloatGreen()) + 0.0722 * lin(c.getFloatBlue());
}
inline double contrastRatio(juce::Colour a, juce::Colour b) {
    const double la = relativeLuminance(a), lb = relativeLuminance(b);
    return (std::max(la, lb) + 0.05) / (std::min(la, lb) + 0.05);
}

// Shared layout tokens. New and changed UI code reads these instead of literals so the whole app can be
// retuned in one place. Sizes are in logical pixels (the window's UI scale is applied on top).
namespace space { inline constexpr int xs = 4, sm = 8, md = 12, lg = 16, xl = 24; }
namespace radius { inline constexpr float sm = 4.0f, md = 6.0f, lg = 10.0f; }
namespace type {
inline constexpr float caption = 11.0f;   // small uppercase section labels; never smaller than this
inline constexpr float label = 12.5f;     // field and secondary labels
inline constexpr float body = 13.5f;      // buttons, combo boxes, menu items
inline constexpr float title = 15.0f;
}

// REQ-14: off, the mouse wheel leaves faders and knobs alone and scrolls whatever is behind them. Message thread.
inline bool wheelMovesControls = true;

// Stock effect windows open with their Field Station face where they have one. Off, or on the High contrast
// theme, they open with the standard one (prefs::showsStationFaces decides). Message thread.
inline bool stationFaces = false;

// The user's colour for each note name (C to B, all octaves alike); unset keeps a view's own colour. Message thread.
inline std::array<std::optional<juce::Colour>, 12> noteColours{};
inline std::optional<juce::Colour> noteColourFor(int pitch) { return noteColours[static_cast<std::size_t>(((pitch % 12) + 12) % 12)]; }

inline juce::Colour trackColour(int index) {
    static const std::array<juce::Colour, 8> palette{
        juce::Colour(0xff4fe0b6), juce::Colour(0xff9d85ff), juce::Colour(0xffffb547), juce::Colour(0xffff6f9f),
        juce::Colour(0xff5aa9ff), juce::Colour(0xffa6e05a), juce::Colour(0xffff8a5c), juce::Colour(0xff4fd3e0)};
    return palette[static_cast<std::size_t>(((index % 8) + 8) % 8)];
}

inline juce::String sansTypefaceName() {
#if JUCE_WINDOWS
    return "Segoe UI";
#elif JUCE_MAC
    return "Helvetica Neue";
#else
    return "Inter";
#endif
}

inline juce::String monoTypefaceName() {
#if JUCE_WINDOWS
    return "Consolas";
#elif JUCE_MAC
    return "Menlo";
#else
    return "DejaVu Sans Mono";
#endif
}

// Build a juce::String from UTF-8 bytes (write non-ASCII as \x escapes so the
// source stays portable across compilers and code pages).
inline juce::String utf8(const char* bytes) { return juce::String(juce::CharPointer_UTF8(bytes)); }

inline juce::Font font(float height, bool bold = false) {
    return juce::Font(juce::FontOptions(height, bold ? juce::Font::bold : juce::Font::plain));
}

inline juce::Font monoFont(float height, bool bold = false) {
    return juce::Font(juce::FontOptions(monoTypefaceName(), height,
        bold ? juce::Font::bold : juce::Font::plain));
}

// Small uppercase caption used for section labels throughout the UI.
inline void drawCaption(juce::Graphics& g, const juce::String& text, juce::Rectangle<int> area,
                        juce::Colour colour = colours::textFaint,
                        juce::Justification just = juce::Justification::centredLeft) {
    g.setColour(colour);
    auto f = font(type::caption, true);
    f.setExtraKerningFactor(0.06f);
    g.setFont(f);
    g.drawText(text.toUpperCase(), area, just, true);
}

// Card surface with a hairline border, used for grouped panels.
inline void drawCard(juce::Graphics& g, juce::Rectangle<float> r, juce::Colour fill = colours::raised,
                     float radius = 6.0f) {
    g.setColour(fill);
    g.fillRoundedRectangle(r, radius);
    g.setColour(colours::line);
    g.drawRoundedRectangle(r.reduced(0.5f), radius, 1.0f);
}

enum class Glyph { none, play, stop, plus, minus, open, save, collect, devices, edit,
                   waveform, learn, close, chevronDown, undo, redo, newDocument, record, metronome, piano, detach,
                   steps, pianoRoll, session, song, mixer, rack };

inline void drawGlyph(juce::Graphics& g, Glyph glyph, juce::Rectangle<float> r, juce::Colour colour) {
    const float s = juce::jmin(r.getWidth(), r.getHeight());
    r = r.withSizeKeepingCentre(s, s);
    const float x = r.getX(), y = r.getY();
    const float stroke = juce::jmax(1.25f, s * 0.10f);
    const juce::PathStrokeType pen(stroke, juce::PathStrokeType::curved, juce::PathStrokeType::rounded);
    g.setColour(colour);
    juce::Path p;
    switch (glyph) {
    case Glyph::none: return;
    case Glyph::steps:
    case Glyph::pianoRoll:
    case Glyph::session:
    case Glyph::song:
    case Glyph::mixer:
    case Glyph::rack: {
        const auto box = [&](float left, float top, float width, float height) {
            return juce::Rectangle<float>(x + left * s, y + top * s, width * s, height * s);
        };
        const auto point = [&](float left, float top) { return juce::Point<float>(x + left * s, y + top * s); };
        switch (glyph) {
        case Glyph::steps:
            for (int row = 0; row < 2; ++row)
                for (int column = 0; column < 3; ++column) {
                    const auto pad = box(.11f + .29f * column, .24f + .32f * row, .20f, .20f);
                    if ((column + row) % 3 == 0) g.fillRoundedRectangle(pad, .04f * s);
                    else g.drawRoundedRectangle(pad, .04f * s, stroke * .68f);
                }
            break;
        case Glyph::pianoRoll:
            for (int row = 0; row < 3; ++row) {
                g.fillRoundedRectangle(box(.12f, .17f + .27f * row, .11f, .12f), .03f * s);
                g.fillRoundedRectangle(box(.34f + .11f * row, .17f + .27f * row, .43f - .08f * row, .12f), .04f * s);
            }
            break;
        case Glyph::session:
            for (int row = 0; row < 2; ++row)
                for (int column = 0; column < 2; ++column)
                    g.drawRoundedRectangle(box(.15f + .41f * column, .17f + .40f * row, .27f, .26f), .04f * s, stroke * .72f);
            break;
        case Glyph::song:
            for (int row = 0; row < 3; ++row) {
                const float top = .20f + .26f * row;
                g.fillRoundedRectangle(box(row == 1 ? .42f : .11f, top, row == 2 ? .34f : .47f, .11f), .04f * s);
                if (row != 1)
                    g.fillRoundedRectangle(box(row == 0 ? .69f : .56f, top, row == 0 ? .19f : .32f, .11f), .04f * s);
            }
            break;
        case Glyph::mixer: {
            constexpr float handles[]{.62f, .35f, .52f};
            for (int i = 0; i < 3; ++i) {
                const float cx = .22f + .28f * i;
                p.startNewSubPath(point(cx, .13f)); p.lineTo(point(cx, handles[i] - .13f));
                p.startNewSubPath(point(cx, handles[i] + .13f)); p.lineTo(point(cx, .87f));
                g.fillRoundedRectangle(box(cx - .115f, handles[i] - .07f, .23f, .14f), .045f * s);
            }
            g.strokePath(p, pen);
            break;
        }
        case Glyph::rack:
            for (int row = 0; row < 2; ++row) {
                const float top = .19f + .37f * row;
                g.drawRoundedRectangle(box(.11f, top, .78f, .26f), .055f * s, stroke * .72f);
                g.fillEllipse(box(.24f, top + .078f, .104f, .104f));
                g.fillRoundedRectangle(box(.46f, top + .09f, .30f, .08f), .03f * s);
            }
            break;
        default: break;
        }
        return;
    }
    case Glyph::detach:
        p.startNewSubPath(x+s*.8f,y+s*.6f);p.lineTo(x+s*.8f,y+s*.88f);p.lineTo(x+s*.12f,y+s*.88f);
        p.lineTo(x+s*.12f,y+s*.2f);p.lineTo(x+s*.4f,y+s*.2f);
        p.startNewSubPath(x+s*.43f,y+s*.57f);p.lineTo(x+s*.87f,y+s*.13f);
        p.startNewSubPath(x+s*.58f,y+s*.13f);p.lineTo(x+s*.87f,y+s*.13f);p.lineTo(x+s*.87f,y+s*.42f);
        g.strokePath(p,juce::PathStrokeType(stroke*.8f));return;
    case Glyph::piano: {
        // Original five-key keyboard symbol; vector geometry stays crisp at any DPI.
        const auto keys=r.reduced(s*.08f,s*.2f);
        g.drawRoundedRectangle(keys,s*.04f,juce::jmax(1.f,s*.06f));
        const float keyWidth=keys.getWidth()/5.f;
        for(int i=1;i<5;++i)g.drawVerticalLine(juce::roundToInt(keys.getX()+keyWidth*i),keys.getY(),keys.getBottom());
        for(int i:{1,2,4})g.fillRect(keys.getX()+keyWidth*i-keyWidth*.25f,keys.getY(),keyWidth*.5f,keys.getHeight()*.6f);
        return;
    }
    case Glyph::play:
        p.addTriangle(x + s * 0.22f, y + s * 0.12f, x + s * 0.22f, y + s * 0.88f, x + s * 0.88f, y + s * 0.5f);
        g.fillPath(p);
        return;
    case Glyph::stop:
        g.fillRoundedRectangle(r.reduced(s * 0.18f), s * 0.08f);
        return;
    case Glyph::plus:
        p.startNewSubPath(x + s * 0.5f, y + s * 0.18f); p.lineTo(x + s * 0.5f, y + s * 0.82f);
        p.startNewSubPath(x + s * 0.18f, y + s * 0.5f); p.lineTo(x + s * 0.82f, y + s * 0.5f);
        g.strokePath(p, pen);
        return;
    case Glyph::minus:
        p.startNewSubPath(x + s * 0.18f, y + s * 0.5f); p.lineTo(x + s * 0.82f, y + s * 0.5f);
        g.strokePath(p, pen);
        return;
    case Glyph::close:
        p.startNewSubPath(x + s * 0.24f, y + s * 0.24f); p.lineTo(x + s * 0.76f, y + s * 0.76f);
        p.startNewSubPath(x + s * 0.76f, y + s * 0.24f); p.lineTo(x + s * 0.24f, y + s * 0.76f);
        g.strokePath(p, pen);
        return;
    case Glyph::chevronDown:
        p.startNewSubPath(x + s * 0.25f, y + s * 0.38f); p.lineTo(x + s * 0.5f, y + s * 0.64f);
        p.lineTo(x + s * 0.75f, y + s * 0.38f);
        g.strokePath(p, pen);
        return;
    case Glyph::open:
        p.startNewSubPath(x + s * 0.1f, y + s * 0.8f);
        p.lineTo(x + s * 0.1f, y + s * 0.22f); p.lineTo(x + s * 0.38f, y + s * 0.22f);
        p.lineTo(x + s * 0.47f, y + s * 0.32f); p.lineTo(x + s * 0.82f, y + s * 0.32f);
        p.lineTo(x + s * 0.82f, y + s * 0.42f);
        p.startNewSubPath(x + s * 0.1f, y + s * 0.8f);
        p.lineTo(x + s * 0.26f, y + s * 0.46f); p.lineTo(x + s * 0.94f, y + s * 0.46f);
        p.lineTo(x + s * 0.78f, y + s * 0.8f); p.closeSubPath();
        g.strokePath(p, juce::PathStrokeType(stroke * 0.85f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
        return;
    case Glyph::save:
    case Glyph::collect: {
        // A tray with a downward arrow; "collect" adds a second stacked tray.
        p.startNewSubPath(x + s * 0.5f, y + s * 0.12f); p.lineTo(x + s * 0.5f, y + s * 0.6f);
        p.startNewSubPath(x + s * 0.3f, y + s * 0.42f); p.lineTo(x + s * 0.5f, y + s * 0.62f);
        p.lineTo(x + s * 0.7f, y + s * 0.42f);
        p.startNewSubPath(x + s * 0.14f, y + s * 0.62f); p.lineTo(x + s * 0.14f, y + s * 0.84f);
        p.lineTo(x + s * 0.86f, y + s * 0.84f); p.lineTo(x + s * 0.86f, y + s * 0.62f);
        if (glyph == Glyph::collect) {
            p.startNewSubPath(x + s * 0.06f, y + s * 0.72f); p.lineTo(x + s * 0.06f, y + s * 0.94f);
            p.lineTo(x + s * 0.78f, y + s * 0.94f);
        }
        g.strokePath(p, juce::PathStrokeType(stroke * 0.85f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
        return;
    }
    case Glyph::devices: {
        // Three vertical sliders: a device/rack symbol.
        for (int i = 0; i < 3; ++i) {
            const float cx = x + s * (0.22f + 0.28f * static_cast<float>(i));
            p.startNewSubPath(cx, y + s * 0.14f); p.lineTo(cx, y + s * 0.86f);
        }
        g.strokePath(p, juce::PathStrokeType(stroke * 0.7f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
        const float knobs[] = {0.62f, 0.32f, 0.5f};
        for (int i = 0; i < 3; ++i)
            g.fillRoundedRectangle(x + s * (0.22f + 0.28f * static_cast<float>(i)) - s * 0.1f,
                y + s * knobs[i] - s * 0.06f, s * 0.2f, s * 0.12f, s * 0.03f);
        return;
    }
    case Glyph::edit:
        p.startNewSubPath(x + s * 0.18f, y + s * 0.82f); p.lineTo(x + s * 0.24f, y + s * 0.6f);
        p.lineTo(x + s * 0.66f, y + s * 0.18f); p.lineTo(x + s * 0.82f, y + s * 0.34f);
        p.lineTo(x + s * 0.4f, y + s * 0.76f); p.closeSubPath();
        g.strokePath(p, juce::PathStrokeType(stroke * 0.8f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
        return;
    case Glyph::waveform: {
        const float h[] = {0.2f, 0.45f, 0.75f, 0.4f, 0.6f, 0.3f, 0.15f};
        for (int i = 0; i < 7; ++i) {
            const float cx = x + s * (0.14f + 0.12f * static_cast<float>(i));
            p.startNewSubPath(cx, y + s * (0.5f - h[i] * 0.5f));
            p.lineTo(cx, y + s * (0.5f + h[i] * 0.5f));
        }
        g.strokePath(p, juce::PathStrokeType(stroke * 0.75f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
        return;
    }
    case Glyph::undo:
    case Glyph::redo: {
        // A curved arrow; redo is the mirror image of undo.
        const bool flip = glyph == Glyph::redo;
        auto px = [&](float fx) { return flip ? x + s * (1.0f - fx) : x + s * fx; };
        p.startNewSubPath(px(0.22f), y + s * 0.42f);
        p.cubicTo(px(0.40f), y + s * 0.22f, px(0.84f), y + s * 0.26f, px(0.84f), y + s * 0.56f);
        p.cubicTo(px(0.84f), y + s * 0.78f, px(0.62f), y + s * 0.84f, px(0.44f), y + s * 0.80f);
        g.strokePath(p, juce::PathStrokeType(stroke * 0.85f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
        juce::Path head;
        head.addTriangle(px(0.12f), y + s * 0.30f, px(0.38f), y + s * 0.30f, px(0.20f), y + s * 0.56f);
        g.fillPath(head);
        return;
    }
    case Glyph::newDocument:
        p.startNewSubPath(x + s * 0.24f, y + s * 0.10f); p.lineTo(x + s * 0.58f, y + s * 0.10f);
        p.lineTo(x + s * 0.78f, y + s * 0.30f); p.lineTo(x + s * 0.78f, y + s * 0.90f);
        p.lineTo(x + s * 0.24f, y + s * 0.90f); p.closeSubPath();
        p.startNewSubPath(x + s * 0.51f, y + s * 0.42f); p.lineTo(x + s * 0.51f, y + s * 0.74f);
        p.startNewSubPath(x + s * 0.35f, y + s * 0.58f); p.lineTo(x + s * 0.67f, y + s * 0.58f);
        g.strokePath(p, juce::PathStrokeType(stroke * 0.8f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
        return;
    case Glyph::record:
        g.fillEllipse(r.reduced(s * 0.2f));
        return;
    case Glyph::metronome: {
        // A tapering case with a swinging arm.
        p.startNewSubPath(x + s * 0.36f, y + s * 0.12f); p.lineTo(x + s * 0.64f, y + s * 0.12f);
        p.lineTo(x + s * 0.84f, y + s * 0.88f); p.lineTo(x + s * 0.16f, y + s * 0.88f); p.closeSubPath();
        g.strokePath(p, juce::PathStrokeType(stroke * 0.85f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
        juce::Path arm;
        arm.startNewSubPath(x + s * 0.5f, y + s * 0.74f); arm.lineTo(x + s * 0.64f, y + s * 0.3f);
        g.strokePath(arm, pen);
        return;
    }
    case Glyph::learn:
        g.drawEllipse(r.reduced(s * 0.16f), stroke * 0.8f);
        g.fillEllipse(r.reduced(s * 0.36f));
        return;
    }
}

class StudioLookAndFeel final : public juce::LookAndFeel_V4 {
public:
    StudioLookAndFeel() { applyCurrentColours(); }

    // Every slider asks for its layout when it is resized or the look and feel changes, so this reaches them all.
    juce::Slider::SliderLayout getSliderLayout(juce::Slider& slider) override {
        slider.setScrollWheelEnabled(wheelMovesControls);
        return juce::LookAndFeel_V4::getSliderLayout(slider);
    }

    // Copies the current palette into every stock control colour. Call it after applyPalette.
    void applyCurrentColours() {
        using namespace colours;
        setDefaultSansSerifTypefaceName(sansTypefaceName());
        setColour(juce::ResizableWindow::backgroundColourId, window);
        setColour(juce::DocumentWindow::textColourId, text);
        setColour(juce::Label::textColourId, text);
        setColour(juce::TextButton::buttonColourId, control);
        setColour(juce::TextButton::buttonOnColourId, accent);
        setColour(juce::TextButton::textColourOffId, text);
        setColour(juce::TextButton::textColourOnId, accentInk);
        setColour(juce::ToggleButton::textColourId, textDim);
        setColour(juce::ToggleButton::tickColourId, accentInk);
        setColour(juce::ToggleButton::tickDisabledColourId, textFaint);
        setColour(juce::ComboBox::backgroundColourId, control);
        setColour(juce::ComboBox::outlineColourId, lineStrong);
        setColour(juce::ComboBox::textColourId, text);
        setColour(juce::ComboBox::arrowColourId, textDim);
        setColour(juce::ComboBox::focusedOutlineColourId, accent);
        setColour(juce::Slider::trackColourId, accent);
        setColour(juce::Slider::backgroundColourId, inset);
        setColour(juce::Slider::thumbColourId, thumb);
        setColour(juce::Slider::rotarySliderFillColourId, accent);
        setColour(juce::Slider::rotarySliderOutlineColourId, inset);
        setColour(juce::Slider::textBoxTextColourId, text);
        setColour(juce::Slider::textBoxBackgroundColourId, inset);
        setColour(juce::Slider::textBoxOutlineColourId, line);
        setColour(juce::Slider::textBoxHighlightColourId, accent.withAlpha(0.35f));
        setColour(juce::TextEditor::backgroundColourId, inset);
        setColour(juce::TextEditor::textColourId, text);
        setColour(juce::TextEditor::outlineColourId, line);
        setColour(juce::TextEditor::focusedOutlineColourId, accent);
        setColour(juce::TextEditor::highlightColourId, accent.withAlpha(0.35f));
        setColour(juce::CaretComponent::caretColourId, accent);
        setColour(juce::TabbedComponent::backgroundColourId, surface);
        setColour(juce::TabbedComponent::outlineColourId, juce::Colours::transparentBlack);
        setColour(juce::TabbedButtonBar::tabOutlineColourId, line);
        setColour(juce::TabbedButtonBar::frontOutlineColourId, accent);
        setColour(juce::TabbedButtonBar::tabTextColourId, textDim);
        setColour(juce::TabbedButtonBar::frontTextColourId, text);
        setColour(juce::PopupMenu::backgroundColourId, raised);
        setColour(juce::PopupMenu::textColourId, text);
        setColour(juce::PopupMenu::headerTextColourId, textFaint);
        setColour(juce::PopupMenu::highlightedBackgroundColourId, accent.withAlpha(0.18f));
        setColour(juce::PopupMenu::highlightedTextColourId, text);
        setColour(juce::ScrollBar::thumbColourId, hover);
        setColour(juce::ScrollBar::trackColourId, juce::Colours::transparentBlack);
        setColour(juce::TooltipWindow::backgroundColourId, control);
        setColour(juce::TooltipWindow::textColourId, text);
        setColour(juce::TooltipWindow::outlineColourId, lineStrong);
        setColour(juce::AlertWindow::backgroundColourId, raised);
        setColour(juce::AlertWindow::textColourId, text);
        setColour(juce::AlertWindow::outlineColourId, lineStrong);
        setColour(juce::ListBox::backgroundColourId, surface);
        setColour(juce::ListBox::textColourId, text);
        setColour(juce::DirectoryContentsDisplayComponent::highlightColourId, accent.withAlpha(0.25f));
        setColour(juce::DirectoryContentsDisplayComponent::textColourId, text);
        setColour(juce::FileBrowserComponent::currentPathBoxBackgroundColourId, control);
        setColour(juce::FileBrowserComponent::currentPathBoxTextColourId, text);
        setColour(juce::FileBrowserComponent::filenameBoxBackgroundColourId, inset);
        setColour(juce::FileBrowserComponent::filenameBoxTextColourId, text);
        setColour(juce::MidiKeyboardComponent::whiteNoteColourId, juce::Colour(0xffe9ebee));
        setColour(juce::MidiKeyboardComponent::blackNoteColourId, juce::Colour(0xff1a1b1f));
        setColour(juce::MidiKeyboardComponent::keySeparatorLineColourId, juce::Colour(0xff9aa0a8));
        setColour(juce::MidiKeyboardComponent::mouseOverKeyOverlayColourId, accent.withAlpha(0.22f));
        setColour(juce::MidiKeyboardComponent::keyDownOverlayColourId, accent.withAlpha(0.75f));
        setColour(juce::MidiKeyboardComponent::textLabelColourId, juce::Colour(0xff5b6068));
        setColour(juce::MidiKeyboardComponent::shadowColourId, juce::Colour(0x66000000));
        setColour(juce::MidiKeyboardComponent::upDownButtonBackgroundColourId, raised);
        setColour(juce::MidiKeyboardComponent::upDownButtonArrowColourId, textDim);
        setColour(juce::CaretComponent::caretColourId, accent);
    }

    // Buttons ------------------------------------------------------------
    // Optional per-button "style" property: "tab" (segmented view switch),
    // "ghost" (transparent toolbar button) or "accent" (primary action).
    static juce::String styleOf(const juce::Component& c) {
        return c.getProperties().getWithDefault("style", {}).toString();
    }

    juce::Font getTextButtonFont(juce::TextButton& button, int buttonHeight) override {
        const auto style = styleOf(button);
        return font(juce::jmin(type::body, static_cast<float>(buttonHeight) * 0.5f),
            style == "tab" || style == "accent");
    }

    void drawButtonBackground(juce::Graphics& g, juce::Button& button, const juce::Colour&,
                              bool over, bool down) override {
        using namespace colours;
        const auto style = styleOf(button);
        const bool on = button.getToggleState();
        auto bounds = button.getLocalBounds().toFloat().reduced(0.5f);
        const float radius = ui::radius::md + 1.0f;
        const float alpha = button.isEnabled() ? 1.0f : 0.4f;

        if (style == "tab" || style == "ghost") {
            if (on) {
                g.setColour((style == "tab" ? control.interpolatedWith(accent, 0.14f) : hover).withAlpha(alpha));
                g.fillRoundedRectangle(bounds, radius);
                if (style == "tab") {
                    g.setColour(accent.withAlpha(alpha));
                    g.drawRoundedRectangle(bounds.reduced(0.5f), radius, 1.0f);
                }
            } else if (over || down) {
                g.setColour((down ? control : hover).withMultipliedAlpha(alpha));
                g.fillRoundedRectangle(bounds, radius);
            }
        } else {
            auto base = button.findColour(on ? juce::TextButton::buttonOnColourId
                                             : juce::TextButton::buttonColourId);
            if (down) base = base.brighter(0.14f);
            else if (over) base = base.brighter(0.07f);
            base = base.withMultipliedAlpha(alpha);
            g.setColour(base);
            g.fillRoundedRectangle(bounds, radius);
            g.setColour((on ? base.darker(0.2f) : lineStrong).withMultipliedAlpha(alpha));
            g.drawRoundedRectangle(bounds, radius, 1.0f);
        }
        if (button.hasKeyboardFocus(false) && button.isEnabled()) {
            g.setColour(accent.withAlpha(0.75f));
            g.drawRoundedRectangle(button.getLocalBounds().toFloat().reduced(1.0f), radius, 1.2f);
        }
    }

    void drawButtonText(juce::Graphics& g, juce::TextButton& button, bool, bool) override {
        const auto style = styleOf(button);
        const bool on = button.getToggleState();
        auto colour = button.findColour(on ? juce::TextButton::textColourOnId : juce::TextButton::textColourOffId);
        if (style == "tab" || style == "ghost")
            colour = on ? colours::text : colours::textDim;
        g.setColour(colour.withMultipliedAlpha(button.isEnabled() ? 1.0f : 0.45f));
        g.setFont(getTextButtonFont(button, button.getHeight()));
        const int inset = juce::jmin(8, button.getHeight() / 3);
        auto area = button.getLocalBounds().reduced(inset, 0);
        const auto lines = juce::jmax(1, button.getButtonText().length() > 0 ? 2 : 1);
        g.drawFittedText(button.getButtonText(), area, juce::Justification::centred, lines);
    }

    void drawTickBox(juce::Graphics& g, juce::Component& component, float x, float y, float w, float h,
                     bool ticked, bool isEnabled, bool over, bool) override {
        using namespace colours;
        const auto box = juce::Rectangle<float>(x, y, w, h).reduced(1.0f);
        g.setColour(ticked ? accent : (over ? hover : control));
        g.fillRoundedRectangle(box, 3.5f);
        g.setColour(ticked ? accent.darker(0.3f) : lineStrong);
        g.drawRoundedRectangle(box, 3.5f, 1.0f);
        if (ticked) {
            juce::Path tick;
            tick.startNewSubPath(box.getX() + box.getWidth() * 0.24f, box.getCentreY());
            tick.lineTo(box.getX() + box.getWidth() * 0.43f, box.getBottom() - box.getHeight() * 0.27f);
            tick.lineTo(box.getRight() - box.getWidth() * 0.22f, box.getY() + box.getHeight() * 0.27f);
            g.setColour(accentInk.withMultipliedAlpha(isEnabled ? 1.0f : 0.5f));
            g.strokePath(tick, juce::PathStrokeType(1.8f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
        }
        juce::ignoreUnused(component);
    }

    // Combo boxes and menus ---------------------------------------------
    void drawComboBox(juce::Graphics& g, int width, int height, bool isButtonDown,
                      int buttonX, int buttonY, int buttonW, int buttonH, juce::ComboBox& box) override {
        using namespace colours;
        const auto bounds = juce::Rectangle<float>(0.0f, 0.0f, static_cast<float>(width),
                                                   static_cast<float>(height)).reduced(0.5f);
        auto fill = box.findColour(juce::ComboBox::backgroundColourId);
        if (isButtonDown) fill = fill.brighter(0.08f);
        else if (box.isMouseOver(true)) fill = fill.brighter(0.04f);
        g.setColour(fill.withMultipliedAlpha(box.isEnabled() ? 1.0f : 0.5f));
        g.fillRoundedRectangle(bounds, 7.0f);
        g.setColour(box.hasKeyboardFocus(true) ? accent : box.findColour(juce::ComboBox::outlineColourId));
        g.drawRoundedRectangle(bounds, 7.0f, 1.0f);
        drawGlyph(g, Glyph::chevronDown,
                  juce::Rectangle<float>(static_cast<float>(buttonX), static_cast<float>(buttonY),
                                         static_cast<float>(buttonW), static_cast<float>(buttonH))
                      .withSizeKeepingCentre(10.0f, 10.0f),
                  box.findColour(juce::ComboBox::arrowColourId));
    }

    juce::Font getComboBoxFont(juce::ComboBox& box) override {
        return font(juce::jmin(type::body, static_cast<float>(box.getHeight()) * 0.52f));
    }

    void positionComboBoxText(juce::ComboBox& box, juce::Label& label) override {
        label.setBounds(2, 1, box.getWidth() - 22, box.getHeight() - 2);
        label.setFont(getComboBoxFont(box));
    }

    void drawMenuBarItem(juce::Graphics& g, int width, int height, int, const juce::String& itemText,
                         bool isMouseOverItem, bool isMenuOpen, bool, juce::MenuBarComponent&) override {
        using namespace colours;
        const auto bounds = juce::Rectangle<float>(0.0f, 0.0f, static_cast<float>(width), static_cast<float>(height))
                                .reduced(2.0f, 3.0f);
        if (isMenuOpen || isMouseOverItem) {
            g.setColour(accent.withAlpha(isMenuOpen ? 0.24f : 0.14f));
            g.fillRoundedRectangle(bounds, radius::sm);
        }
        g.setColour(isMenuOpen || isMouseOverItem ? text : textDim.interpolatedWith(text, 0.5f));
        g.setFont(font(type::body));
        g.drawFittedText(itemText, 0, 0, width, height, juce::Justification::centred, 1);
    }

    juce::Font getPopupMenuFont() override { return font(type::body + 0.5f); }

    void drawPopupMenuBackground(juce::Graphics& g, int width, int height) override {
        g.fillAll(colours::raised);
        g.setColour(juce::Colours::white.withAlpha(0.04f));
        g.fillRect(1, 1, width - 2, 1);   // faint top highlight lifts the menu off the window
        g.setColour(colours::lineStrong);
        g.drawRect(0, 0, width, height, 1);
    }

    juce::Font getLabelFont(juce::Label& label) override { return label.getFont(); }

    // Sliders ------------------------------------------------------------
    void drawLinearSlider(juce::Graphics& g, int x, int y, int width, int height,
                          float sliderPos, float minSliderPos, float maxSliderPos,
                          juce::Slider::SliderStyle style, juce::Slider& slider) override {
        using namespace colours;
        const float alpha = slider.isEnabled() ? 1.0f : 0.45f;
        if (style == juce::Slider::LinearBarVertical || style == juce::Slider::LinearBar) {
            // LCD-style value field: drag to change, value drawn as large digits.
            const auto r = juce::Rectangle<float>(static_cast<float>(x), static_cast<float>(y),
                                                  static_cast<float>(width), static_cast<float>(height));
            if (slider.isMouseOverOrDragging()) {
                g.setColour(juce::Colours::white.withAlpha(0.05f));
                g.fillRoundedRectangle(r, 3.0f);
            }
            g.setColour(lcdText.withMultipliedAlpha(alpha));
            g.setFont(monoFont(juce::jmin(22.0f, static_cast<float>(height) * 0.72f), true));
            g.drawText(slider.getTextFromValue(slider.getValue()), r, juce::Justification::centred, false);
            return;
        }
        if (style == juce::Slider::LinearVertical) {
            // Console fader: recessed slot and a ribbed cap.
            const auto slot = juce::Rectangle<float>(static_cast<float>(x) + static_cast<float>(width) * 0.5f - 2.5f,
                static_cast<float>(y), 5.0f, static_cast<float>(height));
            g.setColour(inset);
            g.fillRoundedRectangle(slot, 2.5f);
            const auto fillTop = juce::jlimit(slot.getY(), slot.getBottom(), sliderPos);
            g.setColour(slider.findColour(juce::Slider::trackColourId).withMultipliedAlpha(0.55f * alpha));
            g.fillRoundedRectangle(slot.withTop(fillTop), 2.5f);
            auto cap = juce::Rectangle<float>(0.0f, 0.0f, juce::jmin(34.0f, static_cast<float>(width) - 2.0f), 44.0f)
                           .withCentre({slot.getCentreX(), sliderPos});
            g.setColour(juce::Colours::black.withAlpha(0.45f));
            g.fillRoundedRectangle(cap.translated(0.0f, 2.0f), 4.0f);
            const bool capHover = slider.isMouseOverOrDragging() && slider.isEnabled();
            g.setGradientFill(juce::ColourGradient(juce::Colour(capHover ? 0xff585d68 : 0xff4a4e57), 0.0f, cap.getY(),
                                                   juce::Colour(capHover ? 0xff32363d : 0xff2a2d33), 0.0f, cap.getBottom(), false));
            g.fillRoundedRectangle(cap, 4.0f);
            g.setColour(juce::Colours::black.withAlpha(0.6f));
            g.drawRoundedRectangle(cap, 4.0f, 1.0f);
            for (int i = -2; i <= 2; ++i) {
                if (i == 0) continue;
                g.setColour(juce::Colours::black.withAlpha(0.35f));
                g.drawHorizontalLine(static_cast<int>(cap.getCentreY()) + i * 4, cap.getX() + 6.0f, cap.getRight() - 6.0f);
            }
            g.setColour(juce::Colours::white.withAlpha(0.9f * alpha));
            g.fillRect(cap.getX() + 4.0f, cap.getCentreY() - 0.75f, cap.getWidth() - 8.0f, 1.5f);
            return;
        }
        if (style != juce::Slider::LinearHorizontal)
            return juce::LookAndFeel_V4::drawLinearSlider(g, x, y, width, height, sliderPos,
                                                          minSliderPos, maxSliderPos, style, slider);
        auto track = juce::Rectangle<float>(static_cast<float>(x) + 6.0f,
            static_cast<float>(y) + static_cast<float>(height) * 0.5f - 2.0f,
            static_cast<float>(width) - 12.0f, 4.0f);
        g.setColour(inset);
        g.fillRoundedRectangle(track, 2.0f);
        const auto filled = juce::jlimit(0.0f, track.getWidth(), sliderPos - track.getX());
        g.setColour(slider.findColour(juce::Slider::trackColourId).withMultipliedAlpha(alpha));
        g.fillRoundedRectangle(track.withWidth(filled), 2.0f);
        const auto thumb = juce::Rectangle<float>(12.0f, 12.0f).withCentre({sliderPos, track.getCentreY()});
        g.setColour(juce::Colours::black.withAlpha(0.4f));
        g.fillEllipse(thumb.translated(0.0f, 1.0f).expanded(1.0f));
        g.setColour(slider.findColour(juce::Slider::thumbColourId).withMultipliedAlpha(alpha));
        g.fillEllipse(thumb);
        if (slider.hasKeyboardFocus(false)) {
            g.setColour(accent);
            g.drawEllipse(thumb.expanded(2.0f), 1.2f);
        }
    }

    void drawRotarySlider(juce::Graphics& g, int x, int y, int width, int height, float pos,
                          float startAngle, float endAngle, juce::Slider& slider) override {
        using namespace colours;
        const auto bounds = juce::Rectangle<float>(static_cast<float>(x), static_cast<float>(y),
                                                   static_cast<float>(width), static_cast<float>(height)).reduced(3.0f);
        const float radius = juce::jmin(bounds.getWidth(), bounds.getHeight()) * 0.5f;
        const auto centre = bounds.getCentre();
        const float arcRadius = radius - 2.0f;
        const float angle = startAngle + pos * (endAngle - startAngle);
        const bool bipolar = slider.getMinimum() < 0.0 && slider.getMaximum() > 0.0;
        const float originAngle = bipolar ? (startAngle + endAngle) * 0.5f : startAngle;

        juce::Path background;
        background.addCentredArc(centre.x, centre.y, arcRadius, arcRadius, 0.0f, startAngle, endAngle, true);
        const bool hovered = slider.isMouseOverOrDragging() && slider.isEnabled();
        g.setColour(hovered ? inset.interpolatedWith(text, 0.12f) : inset);
        g.strokePath(background, juce::PathStrokeType(3.5f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
        if (std::abs(angle - originAngle) > 0.01f) {
            juce::Path value;
            value.addCentredArc(centre.x, centre.y, arcRadius, arcRadius, 0.0f,
                                juce::jmin(originAngle, angle), juce::jmax(originAngle, angle), true);
            g.setColour(slider.findColour(juce::Slider::rotarySliderFillColourId)
                            .withMultipliedAlpha(slider.isEnabled() ? 1.0f : 0.45f));
            g.strokePath(value, juce::PathStrokeType(3.5f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
        }
        const float knobRadius = arcRadius - 6.0f;
        g.setColour(juce::Colours::black.withAlpha(0.45f));
        g.fillEllipse(juce::Rectangle<float>(knobRadius * 2.0f, knobRadius * 2.0f).withCentre(centre.translated(0.0f, 1.5f)));
        g.setGradientFill(juce::ColourGradient(juce::Colour(hovered ? 0xff4a4e57 : 0xff3d4048), centre.x, centre.y - knobRadius,
                                               juce::Colour(hovered ? 0xff2b2e34 : 0xff24262b), centre.x, centre.y + knobRadius, false));
        g.fillEllipse(juce::Rectangle<float>(knobRadius * 2.0f, knobRadius * 2.0f).withCentre(centre));
        juce::Path pointer;
        pointer.addRoundedRectangle(-1.25f, -knobRadius + 2.0f, 2.5f, knobRadius * 0.55f, 1.0f);
        g.setColour(text);
        g.fillPath(pointer, juce::AffineTransform::rotation(angle).translated(centre));
        if (slider.hasKeyboardFocus(false)) {
            g.setColour(accent.withAlpha(0.7f));
            g.drawEllipse(juce::Rectangle<float>(knobRadius * 2.0f + 3.0f, knobRadius * 2.0f + 3.0f).withCentre(centre), 1.0f);
        }
    }

    juce::Label* createSliderTextBox(juce::Slider& slider) override {
        auto* label = juce::LookAndFeel_V4::createSliderTextBox(slider);
        label->setFont(monoFont(12.0f));
        label->setColour(juce::Label::outlineColourId, colours::line);
        label->setColour(juce::Label::backgroundColourId, colours::inset);
        return label;
    }

    // Scrollbars, tooltips ---------------------------------------------
    void drawScrollbar(juce::Graphics& g, juce::ScrollBar&, int x, int y, int width, int height,
                       bool isVertical, int thumbStart, int thumbSize, bool over, bool down) override {
        juce::Rectangle<float> thumb = isVertical
            ? juce::Rectangle<float>(static_cast<float>(x), static_cast<float>(thumbStart),
                                     static_cast<float>(width), static_cast<float>(thumbSize))
            : juce::Rectangle<float>(static_cast<float>(thumbStart), static_cast<float>(y),
                                     static_cast<float>(thumbSize), static_cast<float>(height));
        thumb = thumb.reduced(isVertical ? 2.5f : 1.0f, isVertical ? 1.0f : 2.5f);
        g.setColour(colours::hover.brighter(down ? 0.3f : over ? 0.18f : 0.0f));
        g.fillRoundedRectangle(thumb, juce::jmin(thumb.getWidth(), thumb.getHeight()) * 0.5f);
    }

    juce::Rectangle<int> getTooltipBounds(const juce::String& tipText, juce::Point<int> screenPos,
                                          juce::Rectangle<int> parentArea) override {
        juce::TextLayout layout;
        layout.createLayout(tooltipText(tipText), 360.0f);
        const int w = static_cast<int>(layout.getWidth() + 20.0f);
        const int h = static_cast<int>(layout.getHeight() + 14.0f);
        return juce::Rectangle<int>(screenPos.x > parentArea.getCentreX() ? screenPos.x - (w + 12) : screenPos.x + 16,
                                    screenPos.y > parentArea.getCentreY() ? screenPos.y - (h + 8) : screenPos.y + 18,
                                    w, h).constrainedWithin(parentArea);
    }

    void drawTooltip(juce::Graphics& g, const juce::String& text, int width, int height) override {
        const auto r = juce::Rectangle<float>(static_cast<float>(width), static_cast<float>(height));
        g.setColour(findColour(juce::TooltipWindow::backgroundColourId));
        g.fillRoundedRectangle(r, 5.0f);
        g.setColour(findColour(juce::TooltipWindow::outlineColourId));
        g.drawRoundedRectangle(r.reduced(0.5f), 5.0f, 1.0f);
        juce::TextLayout layout;
        layout.createLayout(tooltipText(text), 360.0f);
        layout.draw(g, r.reduced(10.0f, 7.0f));
    }

private:
    static juce::AttributedString tooltipText(const juce::String& text) {
        juce::AttributedString s;
        s.setJustification(juce::Justification::centredLeft);
        s.append(text, font(type::label + 0.5f), colours::text);
        return s;
    }
};

} // namespace alien::ui
