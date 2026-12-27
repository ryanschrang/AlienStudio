#pragma once
// Field Station: the optional look for stock effect windows (Appearance). This file holds what every face
// shares: the metal frame and plates, the lit screens, the knobs, the badge and the lettering. All of it is
// drawn as vectors from the current theme's colours, so a face follows the theme and stays crisp at any size.
#include "StudioTheme.h"
#include <juce_gui_basics/juce_gui_basics.h>

namespace alien::stock::station {

// ---- Size: a face is drawn on a board and scaled as one piece ----------------------
struct Board {
    static constexpr float width = 1200.0f, height = 720.0f, smallestScale = 0.6f;
    float scale{1.0f};
    // The scale that leaves room on `screen` for the host's title bar and MIDI Learn bar.
    static float scaleFor(juce::Rectangle<int> screen) {
        return juce::jlimit(smallestScale, 1.0f, juce::jmin(static_cast<float>(screen.getWidth() - 16) / width,
                                                            static_cast<float>(screen.getHeight() - 68) / height));
    }
    static juce::Point<int> sizeFor(float scale) { return {static_cast<int>(width * scale), static_cast<int>(height * scale)}; }
    static juce::Rectangle<int> screenArea() {
        const auto* display = juce::Desktop::getInstance().getDisplays().getPrimaryDisplay();
        return display != nullptr ? display->userArea : juce::Rectangle<int>(0, 0, 1920, 1040);
    }
    static Board fit(juce::Rectangle<int> window) { return {static_cast<float>(window.getWidth()) / width}; }
    juce::AffineTransform transform() const { return juce::AffineTransform::scale(scale); }
    juce::Rectangle<int> place(float x, float y, float w, float h) const {
        return juce::Rectangle<float>(x * scale, y * scale, w * scale, h * scale).toNearestInt();
    }
};

// ---- Colour ------------------------------------------------------------------------
inline bool darkTheme() { return ui::colours::window.getPerceivedBrightness() < 0.5f; }
inline juce::Colour mixed(juce::Colour from, juce::Colour to, float amount) { return from.interpolatedWith(to, amount); }
inline juce::Colour plate() { return mixed(ui::colours::surface, ui::colours::hover, darkTheme() ? 0.3f : 0.2f); }
// The screens stay dark on light themes too, as the app's own LCDs do.
inline juce::Colour screen() { return mixed(darkTheme() ? ui::colours::window : ui::colours::lcd, juce::Colours::black, 0.45f); }
// Moves a colour away from what is behind it until lettering in it is readable (4.5:1).
inline juce::Colour readable(juce::Colour colour, juce::Colour behind) {
    const auto away = ui::relativeLuminance(behind) < 0.18 ? juce::Colours::white : juce::Colours::black;
    for (int i = 0; i < 24 && ui::contrastRatio(colour, behind) < 4.5; ++i) colour = mixed(colour, away, 0.12f);
    return colour;
}
// A colour as lamp light or lettering on a screen. Light themes use deep colours, which need lifting to look lit.
inline juce::Colour lit(juce::Colour colour) { return readable(darkTheme() ? colour : colour.withMultipliedBrightness(1.6f), screen()); }
inline juce::Colour groove() { return juce::Colours::black.withAlpha(darkTheme() ? 0.6f : 0.35f); }
inline juce::Colour sheen(float alpha) { return juce::Colours::white.withAlpha(darkTheme() ? alpha : juce::jmin(1.0f, alpha * 3.0f)); }

// ---- Lettering -----------------------------------------------------------------------
inline juce::Font lettering(float height, bool bold = false, float spacing = 0.08f) {
#if JUCE_WINDOWS
    static const juce::String face{"Bahnschrift"};
#else
    static const juce::String face = ui::sansTypefaceName();
#endif
    return juce::Font(juce::FontOptions(face, juce::jmax(ui::type::caption, height), bold ? juce::Font::bold : juce::Font::plain))
        .withExtraKerningFactor(spacing);
}
inline void write(juce::Graphics& g, const juce::String& text, juce::Rectangle<float> area, float height, juce::Colour colour,
                  juce::Justification where = juce::Justification::centred, bool bold = false, float spacing = 0.08f) {
    g.setColour(colour);
    g.setFont(lettering(height, bold, spacing));
    g.drawText(text, area, where, false);
}
// Capitals for the panel's lettering. String::toUpperCase leaves accented letters small where the C library does,
// so the ones Spanish has are raised here.
inline juce::String capitals(const juce::String& text) {
    static const auto small = juce::String::fromUTF8("\xc3\xa1\xc3\xa9\xc3\xad\xc3\xb3\xc3\xba\xc3\xbc\xc3\xb1"), large = juce::String::fromUTF8("\xc3\x81\xc3\x89\xc3\x8d\xc3\x93\xc3\x9a\xc3\x9c\xc3\x91");
    auto raised = text.toUpperCase();
    for (int i = 0; i < small.length(); ++i) raised = raised.replaceCharacter(small[i], large[i]);
    return raised;
}
// "–24" with a dash as its minus sign (the panel font has no real one), and never "–0".
inline juce::String decibels(double db, int places) {
    const auto digits = places > 0 ? juce::String(std::abs(db), places) : juce::String(juce::roundToInt(std::abs(db)));   // String(x, 0) would keep every decimal
    return (db < 0.0 && digits.getDoubleValue() > 0.0 ? ui::utf8("\xe2\x80\x93") : juce::String()) + digits;
}

// ---- Shapes and light -----------------------------------------------------------------
struct Corners { float topLeft, topRight, bottomRight, bottomLeft; };
inline juce::Path cut(juce::Rectangle<float> r, Corners c) {
    juce::Path p;
    p.startNewSubPath(r.getX() + c.topLeft, r.getY());
    p.lineTo(r.getRight() - c.topRight, r.getY());
    p.lineTo(r.getRight(), r.getY() + c.topRight);
    p.lineTo(r.getRight(), r.getBottom() - c.bottomRight);
    p.lineTo(r.getRight() - c.bottomRight, r.getBottom());
    p.lineTo(r.getX() + c.bottomLeft, r.getBottom());
    p.lineTo(r.getX(), r.getBottom() - c.bottomLeft);
    p.lineTo(r.getX(), r.getY() + c.topLeft);
    p.closeSubPath();
    return p;
}
inline juce::Path cut(juce::Rectangle<float> r, float c) { return cut(r, Corners{c, c, c, c}); }

// A soft glow without a blur filter: wide faint strokes under narrow ones.
inline void glow(juce::Graphics& g, const juce::Path& p, const juce::FillType& fill, float strength, float reach = 24.0f) {
    for (float width = reach; width > reach * 0.15f; width *= 0.76f) {
        g.setFillType(fill);
        g.setOpacity(strength);
        g.strokePath(p, juce::PathStrokeType(width, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
    }
}
inline void shade(juce::Graphics& g, const juce::Path& p, juce::Colour top, juce::Colour low) {
    const auto r = p.getBounds();
    g.setGradientFill(juce::ColourGradient(top, 0.0f, r.getY(), low, 0.0f, r.getBottom(), false));
    g.fillPath(p);
}
// Two lamps: the effect's colour from the left, the theme's accent from the right. `middle` is what is left between.
inline juce::ColourGradient twoLamps(juce::Rectangle<float> r, juce::Colour left, juce::Colour right, float middle) {
    juce::ColourGradient light(left, r.getX(), 0.0f, right, r.getRight(), 0.0f, false);
    light.addColour(0.38, left.withAlpha(middle));
    light.addColour(0.62, right.withAlpha(middle));
    return light;
}

// ---- Metal ---------------------------------------------------------------------------
inline void paintPlate(juce::Graphics& g, const juce::Path& p, juce::Colour top, juce::Colour low) {
    g.setColour(groove());
    g.fillPath(p, juce::AffineTransform::translation(0.0f, 3.0f));
    shade(g, p, top, low);
    g.setColour(juce::Colours::black.withAlpha(darkTheme() ? 1.0f : 0.45f));
    g.strokePath(p, juce::PathStrokeType(2.0f));
    const auto r = p.getBounds();
    juce::ColourGradient bevel(sheen(0.26f), 0.0f, r.getY(), sheen(0.07f), 0.0f, r.getBottom(), false);
    bevel.addColour(0.25, sheen(0.05f));
    g.setGradientFill(bevel);
    g.strokePath(p, juce::PathStrokeType(1.4f));
}
inline void paintPlate(juce::Graphics& g, const juce::Path& p) { paintPlate(g, p, plate(), mixed(ui::colours::surface, juce::Colours::black, darkTheme() ? 0.2f : 0.04f)); }

inline void paintScrew(juce::Graphics& g, float x, float y) {
    const auto disc = [&](float r) { return juce::Rectangle<float>(2.0f * r, 2.0f * r).withCentre({x, y}); };
    g.setColour(groove());
    g.fillEllipse(disc(7.0f));
    g.setGradientFill(juce::ColourGradient(ui::colours::lineStrong, x - 2.0f, y - 3.0f, mixed(ui::colours::surface, juce::Colours::black, 0.35f), x + 3.0f, y + 5.0f, true));
    g.fillEllipse(disc(5.5f));
    g.setColour(juce::Colours::black.withAlpha(0.75f));
    g.drawLine(x - 2.8f, y - 2.0f, x + 2.8f, y + 2.0f, 1.8f);
}

inline void paintHead(juce::Graphics& g, float x, float y, float size, juce::Colour skin, juce::Colour eyes) {
    static const auto head = juce::Drawable::parseSVGPath("M0 -40C26 -40 40 -22 40 -2C40 18 20 36 8 44C3 47 -3 47 -8 44C-20 36 -40 18 -40 -2C-40 -22 -26 -40 0 -40Z");
    static const auto eye = juce::Drawable::parseSVGPath("M-32 -4C-20 -10 -6 0 -5 16C-20 18 -32 8 -32 -4ZM32 -4C20 -10 6 0 5 16C20 18 32 8 32 -4Z");
    const auto at = juce::AffineTransform::scale(size).translated(x, y);
    g.setColour(skin);
    g.fillPath(head, at);
    g.setColour(eyes);
    g.fillPath(eye, at);
}

// What every header holds: the badge, and the name in raised letters round `middle` with a rule each side of the face's name.
inline void paintNameplate(juce::Graphics& g, const juce::String& effectName, const juce::String& faceName, juce::Colour lamp, float middle = 600.0f) {
    using namespace ui::colours;
    juce::Path badge;
    badge.addPolygon({68.0f, 51.5f}, 6, 35.0f);
    glow(g, badge, accent, 0.05f, 16.0f);
    g.setColour(screen());
    g.fillPath(badge);
    g.setColour(mixed(lineStrong, accent, 0.5f));
    g.strokePath(badge, juce::PathStrokeType(2.0f));
    paintHead(g, 68.0f, 50.0f, 0.5f, readable(accent, screen()), screen());

    juce::GlyphArrangement title;
    title.addLineOfText(lettering(39.0f, true, 0.07f), effectName.toUpperCase(), 0.0f, 0.0f);
    const auto box = title.getBoundingBox(0, -1, true);
    juce::Path letters;
    title.createPath(letters);
    letters.applyTransform(juce::AffineTransform::scale(juce::jmin(1.2f, 560.0f / box.getWidth()), 1.0f)
                               .translated(middle - box.getCentreX() * juce::jmin(1.2f, 560.0f / box.getWidth()), 56.0f));
    if (darkTheme()) glow(g, letters, lamp, 0.03f, 18.0f);
    g.setColour(text);
    g.fillPath(letters);
    const auto side = juce::GlyphArrangement::getStringWidth(lettering(17.0f, false, 0.24f), faceName.toUpperCase()) * 0.5f + 18.0f;
    g.setColour(readable(lamp, plate()).withAlpha(0.8f));
    g.fillRect(middle - side - 68.0f, 72.0f, 68.0f, 2.0f);
    g.fillRect(middle + side, 72.0f, 68.0f, 2.0f);
}
// The whole metal body: frame, header with badge and title, and the emblem at the foot.
inline void paintBody(juce::Graphics& g, const juce::String& effectName, const juce::String& faceName, juce::Colour lamp) {
    using namespace ui::colours;
    const auto black = juce::Colours::black;
    const float depth = darkTheme() ? 0.38f : 0.14f;
    g.fillAll(mixed(window, black, darkTheme() ? 0.7f : 0.3f));
    paintPlate(g, cut({4.0f, 4.0f, 1192.0f, 712.0f}, 30.0f), mixed(surface, hover, 0.1f), mixed(surface, black, depth));
    paintPlate(g, cut({16.0f, 14.0f, 1168.0f, 74.0f}, Corners{24.0f, 24.0f, 12.0f, 12.0f}));

    paintNameplate(g, effectName, faceName, lamp);

    for (const float s : {-1.0f, 1.0f})
        for (int i = 0; i < 4; ++i) {
            const float inner = 36.0f, outer = 110.0f - 9.0f * static_cast<float>(i), y = 663.0f + 9.0f * static_cast<float>(i);
            const float x = s > 0 ? 600.0f + inner : 600.0f - outer;
            g.setColour(groove());
            g.fillRect(x, y - 2.0f, outer - inner, 4.0f);
            g.setColour(sheen(0.08f));
            g.fillRect(x, y + 2.0f, outer - inner, 1.0f);
        }
    g.setColour(inset);
    g.fillEllipse(575.0f, 652.0f, 50.0f, 50.0f);
    g.setColour(lineStrong);
    g.drawEllipse(575.0f, 652.0f, 50.0f, 50.0f, 2.0f);
    paintHead(g, 600.0f, 676.0f, 0.36f, textDim, inset);
    paintScrew(g, 1160.0f, 690.0f);
}
// Words with a value straight after them in the lamp's colour.
inline void paintHeadline(juce::Graphics& g, juce::Rectangle<float> area, float s, juce::Colour lamp, const juce::String& words, const juce::String& value) {
    write(g, words, area, 18.0f * s, ui::colours::text, juce::Justification::centredLeft, false, 0.1f);
    const float used = juce::GlyphArrangement::getStringWidth(lettering(18.0f * s, false, 0.1f), words) + 12.0f * s;
    write(g, value, area.withTrimmedLeft(used), 19.0f * s, readable(lamp, plate()), juce::Justification::centredLeft, true, 0.02f);
}
inline void paintHeading(juce::Graphics& g, const juce::String& text, float x, float y, float ruleRight, juce::Colour lamp) {
    const auto colour = readable(lamp, plate());
    write(g, capitals(text), {x, y - 10.0f, 200.0f, 20.0f}, 17.0f, colour, juce::Justification::centredLeft, false, 0.1f);
    const float from = x + juce::GlyphArrangement::getStringWidth(lettering(17.0f, false, 0.1f), capitals(text)) + 14.0f;
    g.setColour(colour.withAlpha(0.35f));
    if (ruleRight > from) g.fillRect(from, y - 0.75f, ruleRight - from, 1.5f);
}

// The words every face has, in window coordinates: the maker, what kind of thing this is, the face's name, and a
// line at the foot that ends in a live value. A face with translated lettering passes `kind` in the language in use.
inline void paintWords(juce::Graphics& g, const Board& board, const juce::String& faceName, juce::Colour lamp, const juce::String& note, const juce::String& value,
                       const juce::String& kind = "Stock effect") {
    const float s = board.scale;
    const auto at = [&](float x, float y, float w, float h) { return juce::Rectangle<float>(x, y, w, h) * s; };
    const auto left = juce::Justification::centredLeft;
    write(g, "ALIEN STUDIO", at(116.0f, 30.0f, 220.0f, 22.0f), 19.0f * s, ui::colours::text, left, false, 0.12f);
    write(g, capitals(kind), at(116.0f, 52.0f, 220.0f, 18.0f), 15.0f * s, ui::colours::textDim, left, false, 0.12f);
    write(g, faceName.toUpperCase(), at(450.0f, 63.0f, 300.0f, 20.0f), 17.0f * s, readable(lamp, plate()), juce::Justification::centred, false, 0.24f);
    paintHeadline(g, at(82.0f, 666.0f, 410.0f, 24.0f), s, lamp, capitals(note), value);
}

// ---- Screens -----------------------------------------------------------------------------
// A small recessed read-out.
inline void paintReadout(juce::Graphics& g, juce::Rectangle<float> r, float corner = 10.0f) {
    const auto p = cut(r, corner);
    g.setColour(sheen(0.08f));
    g.strokePath(p, juce::PathStrokeType(3.0f), juce::AffineTransform::translation(0.0f, 1.0f));
    g.setColour(mixed(ui::colours::lcd, screen(), 0.3f));
    g.fillPath(p);
    g.setColour(ui::colours::lineStrong.withAlpha(0.8f));
    g.strokePath(p, juce::PathStrokeType(1.4f));
}
// The shine on a display's glass and the light round its edge, over whatever is behind it.
inline void paintGlass(juce::Graphics& g, juce::Rectangle<float> r, juce::Colour left, juce::Colour right) {
    const auto glassArea = r.reduced(8.0f);
    const auto glass = cut(glassArea, 22.0f);
    g.setGradientFill(juce::ColourGradient(juce::Colours::white.withAlpha(0.07f), glassArea.getX(), glassArea.getY(),
                                           juce::Colours::transparentWhite, glassArea.getX() + 130.0f, glassArea.getY() + 190.0f, false));
    g.fillPath(glass);
    g.setGradientFill(twoLamps(glassArea, left, right, 0.25f));
    g.strokePath(glass, juce::PathStrokeType(2.0f));
    for (const bool onLeft : {true, false})
        for (const bool atTop : {true, false}) {
            const float x = onLeft ? glassArea.getX() + 8.0f : glassArea.getRight() - 8.0f, dx = onLeft ? 1.0f : -1.0f;
            const float y = atTop ? glassArea.getY() + 8.0f : glassArea.getBottom() - 8.0f, dy = atTop ? 1.0f : -1.0f;
            juce::Path mark;
            mark.startNewSubPath(x, y + 32.0f * dy);
            mark.lineTo(x, y + 18.0f * dy);
            mark.lineTo(x + 18.0f * dx, y);
            mark.lineTo(x + 34.0f * dx, y);
            g.setColour(onLeft ? left : right);
            g.strokePath(mark, juce::PathStrokeType(4.0f));
        }
}
// The main display: a deep bezel lit by both lamps. `picture` paints what is behind the glass, clipped to it.
template <typename Paint>
void paintDisplay(juce::Graphics& g, juce::Rectangle<float> r, juce::Colour left, juce::Colour right, Paint&& picture) {
    g.setColour(groove());
    g.fillPath(cut(r.expanded(10.0f, 8.0f), 30.0f));
    paintPlate(g, cut(r, 26.0f));
    const auto glassArea = r.reduced(8.0f);
    const auto glass = cut(glassArea, 22.0f);
    glow(g, glass, juce::FillType(twoLamps(glassArea, left, right, 0.25f)), 0.07f, 18.0f);
    g.setColour(screen());
    g.fillPath(glass);
    {
        juce::Graphics::ScopedSaveState state(g);
        g.reduceClipRegion(glass);
        picture();
    }
    paintGlass(g, r, left, right);
}

// ---- Knobs ---------------------------------------------------------------------------------
// A turned metal cap with a lit ring and tick marks, the control's name under it and its value under that.
class KnobLook : public juce::LookAndFeel_V4 {
public:
    juce::Slider::SliderLayout getSliderLayout(juce::Slider& slider) override {
        slider.setScrollWheelEnabled(ui::wheelMovesControls);
        return juce::LookAndFeel_V4::getSliderLayout(slider);
    }
    // A control whose own name is too long for the metal shows its "caption" property instead.
    static juce::String nameOf(const juce::Slider& slider) { return slider.getProperties().getWithDefault("caption", slider.getName()).toString(); }
    // The ring's colour: grey for a control marked "asleep", which works but changes nothing as things are set.
    static juce::Colour lampOf(const juce::Slider& slider) {
        return slider.getProperties()["asleep"] ? ui::colours::textFaint : slider.findColour(juce::Slider::rotarySliderFillColourId);
    }
    static juce::Colour valueColour(const juce::Slider& slider) { return readable(lampOf(slider), plate()); }
    // The height of the lettering for a control's name, for a dial and name drawn in this much room.
    static float nameSize(float width, float height) { return juce::jmin(juce::jmax(14.0f, height * 0.17f) * 0.86f, width * 0.15f); }
    void drawRotarySlider(juce::Graphics& g, int x, int y, int width, int height, float position, float from, float to, juce::Slider& slider) override {
        auto area = juce::Rectangle<int>(x, y, width, height).toFloat();
        const float nameHeight = juce::jmax(14.0f, area.getHeight() * 0.17f);
        const auto name = area.removeFromBottom(nameHeight);
        const float outer = juce::jmin(area.getWidth(), area.getHeight()) * 0.5f, unit = outer / 60.0f;   // drawn for a 120 px dial
        const auto centre = area.getCentre();
        const auto lamp = lampOf(slider).withMultipliedAlpha(slider.isEnabled() ? 1.0f : 0.4f);
        const float angle = from + position * (to - from);
        const bool twoWay = slider.getMinimum() < 0.0 && slider.getMaximum() > 0.0;
        const float start = twoWay ? (from + to) * 0.5f : from, low = juce::jmin(start, angle), high = juce::jmax(start, angle);
        const auto disc = [&](float r, float drop = 0.0f) { return juce::Rectangle<float>(2.0f * r, 2.0f * r).withCentre(centre.translated(0.0f, drop)); };
        const bool lit = slider.isEnabled() && (slider.isMouseOverOrDragging() || slider.hasKeyboardFocus(true));

        for (int i = 0; i <= 27; ++i) {
            const float a = from + (to - from) * static_cast<float>(i) / 27.0f;
            g.setColour(a >= low - 0.01f && a <= high + 0.01f ? lamp : ui::colours::lineStrong);
            g.drawLine({centre.getPointOnCircumference(53.0f * unit, a), centre.getPointOnCircumference((i % 9 ? 57.0f : 60.0f) * unit, a)}, juce::jmax(1.0f, 1.8f * unit));
        }
        const auto arc = [&](float a, float b) { juce::Path p; p.addCentredArc(centre.x, centre.y, 47.0f * unit, 47.0f * unit, 0.0f, a, b, true); return p; };
        g.setColour(groove());
        g.strokePath(arc(from, to), juce::PathStrokeType(5.0f * unit));
        if (high - low > 0.01f) {
            glow(g, arc(low, high), lamp, lit ? 0.16f : 0.09f, 13.0f * unit);
            g.setColour(lamp);
            g.strokePath(arc(low, high), juce::PathStrokeType(juce::jmax(2.0f, 4.0f * unit)));
        }

        for (int i = 0; i < 4; ++i) { g.setColour(juce::Colours::black.withAlpha(0.14f)); g.fillEllipse(disc((36.0f + 2.0f * static_cast<float>(i)) * unit, 6.0f * unit)); }
        const auto dark = juce::Colour(0xff14171d), light = juce::Colour(0xff4a5361);   // a knob is dark metal on every theme, as in the app's own
        g.setGradientFill(juce::ColourGradient(light.darker(0.25f), centre.x, centre.y - 38.0f * unit, juce::Colour(0xff0d1016), centre.x, centre.y + 38.0f * unit, false));
        g.fillEllipse(disc(38.0f * unit));
        g.setColour(juce::Colours::black.withAlpha(0.55f));
        for (int i = 0; i < 36; ++i) {
            const float a = juce::MathConstants<float>::twoPi * static_cast<float>(i) / 36.0f;
            g.drawLine({centre.getPointOnCircumference(33.0f * unit, a), centre.getPointOnCircumference(37.0f * unit, a)}, 1.8f * unit);
        }
        for (int i = 0; i < 64; ++i) {   // light on turned metal: four bright and four dark sectors
            const float a = juce::MathConstants<float>::twoPi * static_cast<float>(i) / 64.0f, step = juce::MathConstants<float>::twoPi / 64.0f;
            juce::Path wedge;
            wedge.addPieSegment(disc(31.0f * unit), a, a + step * 1.3f, 0.0f);
            g.setColour(mixed(dark, light, (0.5f + 0.5f * std::cos(4.0f * a - 0.7f)) * (lit ? 1.0f : 0.8f)));
            g.fillPath(wedge);
        }
        g.setColour(juce::Colour(0xff6a7687).withAlpha(0.8f));
        g.drawEllipse(disc(31.0f * unit), juce::jmax(1.0f, 1.2f * unit));
        juce::Path pointer;
        pointer.addRoundedRectangle(-2.0f * unit, -34.0f * unit, 4.0f * unit, 17.0f * unit, 2.0f * unit);
        pointer.applyTransform(juce::AffineTransform::rotation(angle).translated(centre));
        const auto tip = readable(mixed(lamp.withAlpha(1.0f), juce::Colours::white, 0.35f), dark);
        glow(g, pointer, tip, 0.12f, 8.0f * unit);
        g.setColour(tip);
        g.fillPath(pointer);
        if (slider.hasKeyboardFocus(true)) {
            g.setColour(ui::colours::accent);
            g.drawEllipse(disc(41.0f * unit), 1.5f);
        }
        write(g, capitals(nameOf(slider)), name.expanded(8.0f, 0.0f), nameSize(static_cast<float>(width), static_cast<float>(height)),
              slider.isEnabled() ? ui::colours::text : ui::colours::textFaint, juce::Justification::centred, false, 0.08f);
    }
    juce::Label* createSliderTextBox(juce::Slider& slider) override {
        return dressValue(juce::LookAndFeel_V4::createSliderTextBox(slider), slider);
    }
    static juce::Label* dressValue(juce::Label* label, juce::Slider& slider) {
        label->setFont(lettering(static_cast<float>(slider.getTextBoxHeight()) * 0.92f, true, 0.02f));
        label->setColour(juce::Label::textColourId, valueColour(slider));
        label->setColour(juce::Label::backgroundColourId, juce::Colours::transparentBlack);
        label->setColour(juce::Label::outlineColourId, juce::Colours::transparentBlack);
        label->setColour(juce::TextEditor::textColourId, ui::colours::text);
        label->setColour(juce::TextEditor::backgroundColourId, ui::colours::inset);
        label->setColour(juce::TextEditor::highlightColourId, ui::colours::accent.withAlpha(0.35f));
        label->setColour(juce::TextEditor::highlightedTextColourId, ui::colours::text);
        label->setColour(juce::Label::outlineWhenEditingColourId, ui::colours::accent);
        return label;
    }
};

// ---- The still picture ------------------------------------------------------------------------
// Kept as an image, so meters can move 30 times a second without the frame being drawn again. It is redrawn
// when the size, the display's pixel scale or the theme changes. `paint` draws in board coordinates.
class Picture {
public:
    template <typename Paint>
    void draw(juce::Graphics& g, juce::Rectangle<int> area, const Board& board, Paint&& paint) {
        const float pixels = juce::jmax(1.0f, g.getInternalContext().getPhysicalPixelScaleFactor());
        const auto now = theme();
        if (!image.isValid() || area != drawnArea || pixels != drawnPixels || now != drawnTheme) {
            image = juce::Image(juce::Image::RGB, juce::jmax(1, juce::roundToInt(static_cast<float>(area.getWidth()) * pixels)),
                                juce::jmax(1, juce::roundToInt(static_cast<float>(area.getHeight()) * pixels)), true);
            juce::Graphics into(image);
            into.addTransform(board.transform().scaled(pixels));
            paint(into);
            drawnArea = area; drawnPixels = pixels; drawnTheme = now;
        }
        g.drawImage(image, area.toFloat());
    }
    void redrawNext() { image = {}; }   // for a picture that something else changes too
private:
    static std::array<juce::Colour, 16> theme() {
        using namespace ui::colours;
        return {window, surface, raised, control, hover, inset, line, lineStrong, text, textDim, accent, warning, danger, lcd, lcdText, textFaint};
    }
    juce::Image image;
    juce::Rectangle<int> drawnArea;
    float drawnPixels{};
    std::array<juce::Colour, 16> drawnTheme{};
};

} // namespace alien::stock::station
