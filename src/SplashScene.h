#pragma once
#include "StudioTheme.h"
#include <cmath>

// Splash artwork: the mascot, headphones on, floating up a tractor beam into a UFO.
// All vector drawing in the 720x380 splash card's coordinates. The neon colours are the
// theme's accent and solo; the alien, hoodie and saucer keep their own colours.
namespace alien::branding::scene {

inline juce::ColourGradient shaded(juce::uint32 light, juce::uint32 mid, juce::uint32 dark,
                                   juce::Point<float> centre, float radius) {
    juce::ColourGradient g(juce::Colour(light), centre.x, centre.y,
                           juce::Colour(dark), centre.x + radius, centre.y, true);
    g.addColour(0.55, juce::Colour(mid));
    return g;
}

inline void glowEllipse(juce::Graphics& g, juce::Point<float> c, float rx, float ry,
                        juce::Colour colour, float alpha) {
    const juce::Graphics::ScopedSaveState save(g);
    g.addTransform(juce::AffineTransform::scale(1.0f, ry / rx, c.x, c.y));
    g.setGradientFill(juce::ColourGradient(colour.withAlpha(alpha), c.x, c.y,
                                           colour.withAlpha(0.0f), c.x + rx, c.y, true));
    g.fillEllipse(c.x - rx, c.y - rx, rx * 2.0f, rx * 2.0f);
}

inline juce::PathStrokeType roundStroke(float width) {
    return {width, juce::PathStrokeType::curved, juce::PathStrokeType::rounded};
}

inline void strokeLimb(juce::Graphics& g, float x1, float y1, float cx, float cy, float x2, float y2,
                       juce::Colour colour) {
    juce::Path limb;
    limb.startNewSubPath(x1, y1);
    limb.quadraticTo(cx, cy, x2, y2);
    g.setColour(colour);
    g.strokePath(limb, roundStroke(15.0f));
}

inline void drawBeam(juce::Graphics& g, float seconds) {
    const auto neon = ui::colours::accent;
    const float pulse = 0.85f + 0.15f * std::sin(seconds * 3.0f);

    juce::Path halo;
    halo.addQuadrilateral(136.0f, 80.0f, 224.0f, 80.0f, 320.0f, 366.0f, 40.0f, 366.0f);
    g.setColour(neon.withAlpha(0.12f * pulse));
    g.fillPath(halo);

    juce::Path beam;
    beam.addQuadrilateral(148.0f, 80.0f, 212.0f, 80.0f, 298.0f, 366.0f, 62.0f, 366.0f);
    juce::ColourGradient light(neon.brighter(0.9f).withAlpha(0.85f * pulse), 180.0f, 80.0f,
                               ui::colours::solo.withAlpha(0.06f), 180.0f, 366.0f, false);
    light.addColour(0.45, neon.withAlpha(0.34f * pulse));
    g.setGradientFill(light);
    g.fillPath(beam);
    glowEllipse(g, {180.0f, 356.0f}, 130.0f, 16.0f, neon, 0.45f);

    // Motes drawn up the beam, narrowing towards the hatch.
    for (int i = 0; i < 14; ++i) {
        const float fi = static_cast<float>(i);
        const float t = std::fmod(seconds * (0.24f + 0.05f * static_cast<float>(i % 4)) + fi * 0.137f, 1.0f);
        const float x = 180.0f + (static_cast<float>((i * 47) % 140) - 70.0f) * (1.0f - 0.65f * t);
        const float y = 355.0f - 270.0f * t;
        const float r = 1.0f + static_cast<float>(i % 3);
        g.setColour((i % 2 == 0 ? neon : juce::Colours::white).withAlpha(std::sin(t * juce::MathConstants<float>::pi)));
        g.fillEllipse(x - r, y - r, r * 2.0f, r * 2.0f);
    }
}

inline void drawSaucer(juce::Graphics& g, float seconds) {
    const auto neon = ui::colours::accent;
    const auto rim = ui::colours::solo;
    glowEllipse(g, {180.0f, 62.0f}, 128.0f, 40.0f, rim, 0.55f);

    juce::Path dome;
    dome.startNewSubPath(142.0f, 56.0f);
    dome.cubicTo(142.0f, 14.0f, 218.0f, 14.0f, 218.0f, 56.0f);
    dome.closeSubPath();
    g.setGradientFill(shaded(0xfff2ffff, 0xff35d6ff, 0xff3b2a9a, {166.0f, 32.0f}, 62.0f));
    g.fillPath(dome);
    juce::Path shine;
    shine.startNewSubPath(154.0f, 38.0f);
    shine.quadraticTo(162.0f, 25.0f, 178.0f, 23.0f);
    g.setColour(juce::Colours::white.withAlpha(0.85f));
    g.strokePath(shine, roundStroke(3.5f));

    juce::Path hull;
    hull.startNewSubPath(82.0f, 62.0f);
    hull.quadraticTo(110.0f, 44.0f, 180.0f, 44.0f);
    hull.quadraticTo(250.0f, 44.0f, 278.0f, 62.0f);
    hull.quadraticTo(250.0f, 82.0f, 180.0f, 84.0f);
    hull.quadraticTo(110.0f, 82.0f, 82.0f, 62.0f);
    hull.closeSubPath();
    juce::ColourGradient metal(juce::Colour(0xff8fa0d8), 180.0f, 44.0f,
                               juce::Colour(0xff141433), 180.0f, 84.0f, false);
    metal.addColour(0.4, juce::Colour(0xff3a3f74));
    g.setGradientFill(metal);
    g.fillPath(hull);
    g.setGradientFill(juce::ColourGradient(neon, 82.0f, 44.0f, rim, 278.0f, 84.0f, false));
    g.strokePath(hull, juce::PathStrokeType(2.5f));
    g.setColour(juce::Colour(0xffcfd8ff).withAlpha(0.5f));
    g.drawEllipse(130.0f, 46.0f, 100.0f, 16.0f, 1.0f);

    // Lit hatch the beam pours out of.
    glowEllipse(g, {180.0f, 80.0f}, 58.0f, 18.0f, neon, 0.95f);
    g.setColour(juce::Colour(0xffeaffff));
    g.fillEllipse(142.0f, 72.0f, 76.0f, 16.0f);

    static constexpr float drop[] = {2.0f, 7.0f, 10.0f, 11.0f, 10.0f, 7.0f, 2.0f};
    for (int i = 0; i < 7; ++i) {
        const float fi = static_cast<float>(i);
        const float x = 108.0f + fi * 24.0f;
        const float y = 62.0f + drop[i];
        const float lit = 0.3f + 0.7f * (0.5f + 0.5f * std::sin(seconds * 6.0f - fi * 0.9f));
        const auto colour = i % 2 == 0 ? neon : rim;
        glowEllipse(g, {x, y}, 10.0f, 10.0f, colour, lit);
        g.setColour(colour.brighter(1.2f).withAlpha(lit));
        g.fillEllipse(x - 4.0f, y - 4.0f, 8.0f, 8.0f);
    }
}

inline void drawBody(juce::Graphics& g) {
    const auto neon = ui::colours::accent;
    const auto sleeve = juce::Colour(0xff1a1f35);
    const auto skin = juce::Colour(0xff6fdc1f);

    strokeLimb(g, -15.0f, 90.0f, -24.0f, 108.0f, -36.0f, 120.0f, sleeve);
    strokeLimb(g, 15.0f, 90.0f, 23.0f, 110.0f, 13.0f, 128.0f, sleeve);
    juce::Path shoes;
    shoes.startNewSubPath(-43.0f, 127.0f);
    shoes.lineTo(-30.0f, 117.0f);
    shoes.startNewSubPath(6.0f, 134.0f);
    shoes.lineTo(21.0f, 130.0f);
    g.setColour(juce::Colour(0xfff2f6ff));
    g.strokePath(shoes, roundStroke(12.0f));

    juce::Path hoodie;
    hoodie.startNewSubPath(-29.0f, 34.0f);
    hoodie.quadraticTo(0.0f, 20.0f, 29.0f, 34.0f);
    hoodie.quadraticTo(36.0f, 60.0f, 33.0f, 88.0f);
    hoodie.quadraticTo(0.0f, 100.0f, -33.0f, 88.0f);
    hoodie.quadraticTo(-36.0f, 60.0f, -29.0f, 34.0f);
    hoodie.closeSubPath();
    g.setGradientFill(juce::ColourGradient(juce::Colour(0xff2b3150), 0.0f, 24.0f,
                                           juce::Colour(0xff0a0c18), 0.0f, 96.0f, false));
    g.fillPath(hoodie);
    g.setColour(neon);
    g.strokePath(hoodie, juce::PathStrokeType(2.0f));
    juce::Path collar;
    collar.startNewSubPath(-22.0f, 30.0f);
    collar.quadraticTo(0.0f, 52.0f, 22.0f, 30.0f);
    g.strokePath(collar, roundStroke(3.0f));
    g.drawEllipse(11.0f, 56.0f, 12.0f, 12.0f, 1.5f);
    g.setColour(juce::Colour(0xff6d7bb0));
    g.drawLine(0.0f, 44.0f, 0.0f, 92.0f, 2.0f);

    strokeLimb(g, -27.0f, 42.0f, -62.0f, 52.0f, -80.0f, 30.0f, sleeve);
    strokeLimb(g, 27.0f, 42.0f, 56.0f, 46.0f, 63.0f, 74.0f, sleeve);
    g.setColour(skin);
    g.fillEllipse(-90.5f, 17.5f, 17.0f, 17.0f);
    g.fillEllipse(56.5f, 71.5f, 17.0f, 17.0f);
}

inline void drawEye(juce::Graphics& g, float x, float degrees) {
    const juce::Graphics::ScopedSaveState save(g);
    g.addTransform(juce::AffineTransform::rotation(juce::degreesToRadians(degrees)).translated(x, -8.0f));
    g.setGradientFill(shaded(0xffc45cff, 0xff3a0f86, 0xff07021c, {1.6f, 10.0f}, 30.0f));
    g.fillEllipse(-16.0f, -21.0f, 32.0f, 42.0f);
    g.setColour(juce::Colour(0xff0a0420));
    g.drawEllipse(-16.0f, -21.0f, 32.0f, 42.0f, 2.0f);
    g.setColour(juce::Colours::white);
    g.fillEllipse(-9.9f, -13.4f, 10.8f, 10.8f);
    g.setColour(juce::Colours::white.withAlpha(0.85f));
    g.fillEllipse(2.4f, 4.6f, 5.4f, 5.4f);
}

inline void drawHead(juce::Graphics& g) {
    juce::Path head;
    head.startNewSubPath(0.0f, -68.0f);
    head.cubicTo(40.0f, -68.0f, 62.0f, -44.0f, 59.0f, -14.0f);
    head.cubicTo(55.0f, 14.0f, 24.0f, 38.0f, 0.0f, 38.0f);
    head.cubicTo(-24.0f, 38.0f, -55.0f, 14.0f, -59.0f, -14.0f);
    head.cubicTo(-62.0f, -44.0f, -40.0f, -68.0f, 0.0f, -68.0f);
    head.closeSubPath();
    g.setGradientFill(shaded(0xfff4ff9a, 0xff86f51e, 0xff1f9a18, {-18.0f, -44.0f}, 96.0f));
    g.fillPath(head);

    juce::Path shine;
    shine.startNewSubPath(-36.0f, -48.0f);
    shine.quadraticTo(-18.0f, -62.0f, 6.0f, -60.0f);
    g.setColour(juce::Colours::white.withAlpha(0.55f));
    g.strokePath(shine, roundStroke(7.0f));

    drawEye(g, -24.0f, -22.0f);
    drawEye(g, 24.0f, 22.0f);

    juce::Path brows;
    brows.startNewSubPath(-36.0f, -36.0f);
    brows.quadraticTo(-28.0f, -42.0f, -19.0f, -39.0f);
    brows.startNewSubPath(19.0f, -39.0f);
    brows.quadraticTo(28.0f, -42.0f, 36.0f, -36.0f);
    g.setColour(juce::Colour(0xff14501a));
    g.strokePath(brows, roundStroke(3.0f));

    juce::Path mouth;
    mouth.startNewSubPath(-13.0f, 17.0f);
    mouth.quadraticTo(0.0f, 16.0f, 13.0f, 17.0f);
    mouth.quadraticTo(9.0f, 33.0f, 0.0f, 33.0f);
    mouth.quadraticTo(-9.0f, 33.0f, -13.0f, 17.0f);
    mouth.closeSubPath();
    g.setColour(juce::Colour(0xff4a0f2a));
    g.fillPath(mouth);
    g.setColour(juce::Colour(0xffff6b8a));
    g.fillEllipse(-6.0f, 24.5f, 12.0f, 7.0f);
}

inline void drawHeadphones(juce::Graphics& g) {
    const auto neon = ui::colours::accent;
    const auto trim = ui::colours::solo;

    juce::Path band;
    band.startNewSubPath(-60.0f, -10.0f);
    band.cubicTo(-60.0f, -88.0f, 60.0f, -88.0f, 60.0f, -10.0f);
    g.setGradientFill(juce::ColourGradient(juce::Colour(0xff8a5cc0), 0.0f, -70.0f,
                                           juce::Colour(0xff120e22), 0.0f, -10.0f, false));
    g.strokePath(band, roundStroke(14.0f));
    juce::Path piping;
    piping.startNewSubPath(-58.0f, -24.0f);
    piping.cubicTo(-52.0f, -83.0f, 52.0f, -83.0f, 58.0f, -24.0f);
    g.setColour(trim);
    g.strokePath(piping, roundStroke(2.0f));

    for (const float x : {-60.0f, 60.0f}) {
        const juce::Rectangle<float> cup(x - 13.0f, -33.0f, 26.0f, 46.0f);
        glowEllipse(g, {x, -10.0f}, 28.0f, 40.0f, trim, 0.8f);
        g.setGradientFill(shaded(0xff6a5a96, 0xff231c3c, 0xff0c0a18, {x - 4.0f, -22.0f}, 36.0f));
        g.fillRoundedRectangle(cup, 13.0f);
        g.setColour(trim);
        g.drawRoundedRectangle(cup, 13.0f, 2.5f);
        g.setColour(juce::Colour(0xff0d0b1c));
        g.fillEllipse(x - 9.0f, -19.0f, 18.0f, 18.0f);
        g.setColour(neon);
        g.drawEllipse(x - 9.0f, -19.0f, 18.0f, 18.0f, 2.0f);
        juce::Path badge; // tiny alien head
        badge.startNewSubPath(x, -5.0f);
        badge.cubicTo(x - 3.0f, -7.0f, x - 6.0f, -11.0f, x - 5.0f, -13.0f);
        badge.cubicTo(x - 4.0f, -16.0f, x + 4.0f, -16.0f, x + 5.0f, -13.0f);
        badge.cubicTo(x + 6.0f, -11.0f, x + 3.0f, -7.0f, x, -5.0f);
        badge.closeSubPath();
        g.fillPath(badge);
    }
}

// The whole scene at `seconds` of animation time. The bob rate (1.75 rad/s) divides the
// splash clock's wrap period exactly, so the float never jumps.
inline void draw(juce::Graphics& g, float seconds) {
    drawBeam(g, seconds);
    drawSaucer(g, seconds);

    const juce::Graphics::ScopedSaveState save(g);
    const float bob = 10.0f * std::sin(seconds * 1.75f);
    g.addTransform(juce::AffineTransform::rotation(juce::degreesToRadians(-9.0f)).translated(180.0f, 206.0f + bob));
    drawBody(g);
    drawHead(g);
    drawHeadphones(g);
}

} // namespace alien::branding::scene
