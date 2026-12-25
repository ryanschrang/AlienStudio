#pragma once
// Blurry Evidence: the Bit Crusher's Field Station face. A clear night photo of a visit, crushed the way the effect crushes
// sound: Bits is how many shades it has, Reduction how big its blocks are, and Mix blends it with the clear one.
// Original vector artwork.
#include "FieldStation.h"
#include "StockDsp.h"

namespace alien::stock::blurryevidence {

using Settings = dsp::BitCrusher::Settings;   // bits, samples each one is held for, and mix (0..1)
// As the effect takes them: the first two are whole numbers.
inline Settings whole(const Settings& s) { return {std::round(std::clamp(s.bits, 4.0, 24.0)), std::round(std::clamp(s.reduction, 1.0, 32.0)), std::clamp(s.mix, 0.0, 1.0)}; }
inline bool same(const Settings& a, const Settings& b) { return a.bits == b.bits && a.reduction == b.reduction && a.mix == b.mix; }

// ---- The wave: two turns of a test tone, and what the effect makes of it --------------------------
struct Wave {
    static constexpr int samples = 256;
    std::array<float, samples> in{}, out{};
    explicit Wave(const Settings& s) {
        for (int i = 0; i < samples; ++i) in[static_cast<std::size_t>(i)] = 0.9f * std::sin(juce::MathConstants<float>::twoPi * static_cast<float>(i) / 128.0f);
        out = in;
        auto right = in;
        dsp::BitCrusher effect;
        effect.prepare(48000.0);
        effect.process(out.data(), right.data(), samples, s);
    }
};

// ---- The figures -----------------------------------------------------------------------------------
inline int levels(int bits) { return 1 << bits; }
inline juce::String grouped(int number) {   // 65,536
    auto digits = juce::String(number);
    for (int at = digits.length() - 3; at > 0; at -= 3) digits = digits.substring(0, at) + "," + digits.substring(at);
    return digits;
}
inline juce::String levelText(int bits) {
    const double millions = levels(bits) / 1.0e6;
    return millions < 1.0 ? grouped(levels(bits)) : juce::String(millions, millions < 9.95 ? 2 : 1) + " M";
}
inline double keptPerSecond(double sampleRate, double reduction) { return sampleRate / reduction; }
inline juce::String keptText(double sampleRate, double reduction) {
    return sampleRate > 0.0 ? grouped(juce::roundToInt(keptPerSecond(sampleRate, reduction))) + " samples/s" : "1 in " + juce::String(juce::roundToInt(reduction)) + " samples";
}

// ---- Places on the board ------------------------------------------------------------------------------
inline const juce::Rectangle<float> display{28.0f, 104.0f, 720.0f, 534.0f}, photo = display.reduced(8.0f), waveDisplay{776.0f, 104.0f, 396.0f, 172.0f}, plot{800.0f, 150.0f, 348.0f, 104.0f},
    readout{972.0f, 24.0f, 186.0f, 54.0f}, levelWordArea{983.0f, 40.0f, 75.0f, 22.0f}, levelArea{1059.0f, 28.0f, 91.0f, 46.0f}, hintArea{950.0f, 532.0f, 214.0f, 78.0f},
    exhibitTag{66.0f, 134.0f, 136.0f, 32.0f}, captionTag{66.0f, 552.0f, 402.0f, 58.0f};
inline constexpr float levelSize = 25.0f, wordSize = 15.0f, hintSize = 16.5f, captionSize = 16.0f, nameWidth = 84.0f;
inline constexpr std::array<const char*, 3> hint{"Fewer bits, fewer greys.", "More reduction,", "bigger blocks."};
inline constexpr const char* exhibit = "EXHIBIT 4-B";
inline constexpr std::array<const char*, 2> witness{"Witness, a Mr. ", ", says it was much"};
inline constexpr const char* witnessGoesOn = "clearer in person.";
inline const juce::String note{"The camera catches"};

// ---- Colour --------------------------------------------------------------------------------------------
inline juce::Colour lamp() { return station::readable(ui::colours::accent, station::plate()); }
inline juce::Colour light() { return station::lit(ui::colours::accent); }
inline juce::Colour ink() { return station::mixed(juce::Colours::white, light(), 0.12f); }   // the words on the tags
inline juce::Colour cool() { return station::lit(ui::colours::solo); }
// A shade of the photo, 0 (black) to 1 (white), printed in the theme's colour.
inline juce::Colour tint(float shade) {
    const auto middle = station::mixed(station::screen(), light(), 0.5f);
    return shade < 0.5f ? station::mixed(station::mixed(station::screen(), juce::Colours::black, 0.35f), middle, 2.0f * shade)
                        : station::mixed(middle, station::mixed(light(), juce::Colours::white, 0.88f), 2.0f * shade - 1.0f);
}

// ---- The scene: a photo in shades of grey, drawn 704 dots wide and 518 high ------------------------------
inline constexpr float dotsWide = 704.0f, dotsHigh = 518.0f;
inline const juce::Point<float> craft{352.0f, 166.0f};
inline juce::Colour grey(float shade, float alpha = 1.0f) { return juce::Colour::greyLevel(shade).withAlpha(alpha); }

inline void paintLandscape(juce::Graphics& g) {
    g.setGradientFill(juce::ColourGradient(grey(0.15f), 0.0f, 0.0f, grey(0.40f), 0.0f, 410.0f, false));
    g.fillAll();
    juce::Random random(47);
    for (int i = 0; i < 120; ++i) {
        const float x = random.nextFloat() * dotsWide, y = random.nextFloat() * 300.0f, r = 0.6f + 1.1f * random.nextFloat();
        g.setColour(grey(1.0f, 0.25f + 0.65f * random.nextFloat()));
        g.fillEllipse(juce::Rectangle<float>(2.0f * r, 2.0f * r).withCentre({x, y}));
    }
    for (float half = 1.0f; half > 0.6f; half -= 0.04f) {   // the beam, soft at its edges
        juce::Path beam;
        beam.addQuadrilateral(craft.x - 50.0f * half, craft.y + 14.0f, craft.x + 50.0f * half, craft.y + 14.0f, craft.x + 148.0f * half, 440.0f, craft.x - 148.0f * half, 440.0f);
        g.setGradientFill(juce::ColourGradient(grey(0.95f, 0.10f), 0.0f, craft.y, grey(0.95f, 0.045f), 0.0f, 430.0f, false));
        g.fillPath(beam);
    }
    juce::Path hill;
    hill.startNewSubPath(0.0f, 372.0f);
    hill.cubicTo(110.0f, 358.0f, 210.0f, 414.0f, 352.0f, 420.0f);
    hill.cubicTo(480.0f, 424.0f, 590.0f, 376.0f, dotsWide, 366.0f);
    hill.lineTo(dotsWide, dotsHigh);
    hill.lineTo(0.0f, dotsHigh);
    hill.closeSubPath();
    g.setGradientFill(juce::ColourGradient(grey(0.10f), 0.0f, 370.0f, grey(0.03f), 0.0f, dotsHigh, false));
    g.fillPath(hill);
    {   // where the beam meets the field
        juce::Graphics::ScopedSaveState state(g);
        g.reduceClipRegion(hill);
        g.setGradientFill(juce::ColourGradient(grey(0.62f), craft.x, 418.0f, grey(0.62f, 0.0f), craft.x + 150.0f, 418.0f, true));
        g.addTransform(juce::AffineTransform::scale(1.0f, 0.22f, craft.x, 418.0f));
        g.fillEllipse(juce::Rectangle<float>(300.0f, 300.0f).withCentre({craft.x, 418.0f}));
    }
    // A wood on the right, and on the left the line to the farm.
    g.setColour(grey(0.05f));
    for (float x = 548.0f; x < 720.0f; x += 9.0f + 9.0f * random.nextFloat()) {
        const float foot = 392.0f - 0.10f * (x - 548.0f), height = 24.0f + 40.0f * random.nextFloat() + 0.12f * (x - 548.0f);
        for (int tier = 0; tier < 3; ++tier) {
            const float top = foot - height * (1.0f - 0.24f * static_cast<float>(tier)), wide = height * (0.13f + 0.06f * static_cast<float>(tier));
            juce::Path branch;
            branch.addTriangle(x, top, x - wide, top + 0.5f * height, x + wide, top + 0.5f * height);
            g.fillPath(branch);
        }
        g.fillRect(x - 1.5f, foot - 0.3f * height, 3.0f, 0.3f * height + 14.0f);
    }
    const auto wire = [&](juce::Point<float> from, juce::Point<float> to, float sag) {
        juce::Path p;
        p.startNewSubPath(from);
        p.quadraticTo((from + to) * 0.5f + juce::Point<float>(0.0f, sag), to);
        g.strokePath(p, juce::PathStrokeType(1.3f));
    };
    for (const auto& [y, half] : {std::pair{236.0f, 38.0f}, std::pair{272.0f, 28.0f}}) {   // the wires pass under the cow
        g.fillRect(105.0f - half, y, 2.0f * half, 6.0f);
        for (const float side : {-1.0f, 1.0f}) {
            const juce::Point<float> knob(105.0f + side * (half - 4.0f), y - 6.0f);
            g.fillRect(knob.x - 2.0f, knob.y, 4.0f, 7.0f);
            if (side < 0.0f) wire(knob, {-40.0f, y + 10.0f}, 8.0f);
            else wire(knob, {600.0f, 372.0f + 0.25f * (y - 236.0f)}, 120.0f);
        }
    }
    g.fillRect(101.0f, 222.0f, 8.0f, 160.0f);
}

// Taken up by its middle, and not pleased.
inline void paintCow(juce::Graphics& g, juce::Point<float> middle) {
    juce::Graphics::ScopedSaveState state(g);
    g.addTransform(juce::AffineTransform::rotation(-0.30f).translated(middle));
    juce::Path cow, spots, tail;
    cow.addRoundedRectangle(-23.0f, -11.0f, 44.0f, 22.0f, 9.0f);
    cow.addQuadrilateral(-22.0f, -8.0f, -13.0f, -10.0f, -28.0f, -20.0f, -34.0f, -14.0f);   // neck
    cow.addEllipse(-46.0f, -23.0f, 20.0f, 11.0f);
    cow.addTriangle(-32.0f, -22.0f, -28.0f, -30.0f, -27.0f, -20.0f);                        // horn and ear
    cow.addEllipse(-29.0f, -20.0f, 9.0f, 4.5f);
    for (const auto& [x, lean] : {std::pair{-18.0f, -5.0f}, std::pair{-11.0f, 2.0f}, std::pair{10.0f, -1.0f}, std::pair{16.0f, 6.0f}})
        cow.addQuadrilateral(x - 2.4f, 6.0f, x + 2.4f, 6.0f, x + lean + 1.8f, 27.0f, x + lean - 1.8f, 27.0f);
    cow.addEllipse(2.0f, 7.0f, 10.0f, 7.0f);
    cow.setUsingNonZeroWinding(true);
    tail.startNewSubPath(20.0f, -7.0f);
    tail.cubicTo(32.0f, -12.0f, 30.0f, 4.0f, 38.0f, -2.0f);
    g.setColour(grey(0.08f));
    g.strokePath(cow, juce::PathStrokeType(2.4f));   // the outline is under the fill, so only its outer half shows
    g.setColour(grey(0.93f));
    g.fillPath(cow);
    g.strokePath(tail, juce::PathStrokeType(2.0f));
    spots.addEllipse(-14.0f, -10.0f, 13.0f, 10.0f);
    spots.addEllipse(5.0f, -6.0f, 12.0f, 11.0f);
    spots.addEllipse(-45.0f, -19.0f, 6.0f, 6.0f);
    g.setColour(grey(0.08f));
    g.fillPath(spots);
    g.fillEllipse(-35.5f, -20.5f, 2.6f, 2.6f);
}

inline void paintCraft(juce::Graphics& g) {
    juce::Graphics::ScopedSaveState state(g);
    g.addTransform(juce::AffineTransform::rotation(-0.06f).translated(craft));
    juce::Path hull, dome, seam;
    hull.startNewSubPath(-174.0f, 4.0f);
    hull.cubicTo(-92.0f, -36.0f, 92.0f, -36.0f, 174.0f, 4.0f);
    hull.cubicTo(96.0f, 34.0f, -96.0f, 34.0f, -174.0f, 4.0f);
    dome.addCentredArc(0.0f, -18.0f, 70.0f, 66.0f, 0.0f, -juce::MathConstants<float>::halfPi, juce::MathConstants<float>::halfPi, true);
    dome.closeSubPath();
    station::glow(g, hull, grey(1.0f), 0.022f, 54.0f);
    g.setGradientFill(juce::ColourGradient(grey(0.66f), -26.0f, -58.0f, grey(0.40f), 60.0f, -12.0f, true));
    g.fillPath(dome);
    {   // somebody is in, and waves
        juce::Graphics::ScopedSaveState inside(g);
        g.reduceClipRegion(dome);
        g.setColour(grey(0.93f));
        g.fillRoundedRectangle(-11.0f, -34.0f, 22.0f, 26.0f, 8.0f);
        juce::Path arm;
        arm.startNewSubPath(8.0f, -26.0f);
        arm.lineTo(27.0f, -31.0f);
        arm.lineTo(33.0f, -51.0f);
        g.strokePath(arm, juce::PathStrokeType(4.0f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
        for (const float x : {28.5f, 33.5f, 38.5f}) g.drawLine(33.0f, -50.0f, x, -59.0f, 2.2f);
        station::paintHead(g, 0.0f, -53.0f, 0.52f, grey(0.95f), grey(0.04f));
    }
    g.setColour(grey(0.97f));
    g.strokePath(dome, juce::PathStrokeType(2.0f));
    g.setColour(grey(1.0f, 0.55f));
    juce::Path shine;
    shine.addCentredArc(0.0f, -18.0f, 60.0f, 56.0f, 0.0f, -1.15f, -0.55f, true);
    g.strokePath(shine, juce::PathStrokeType(4.0f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
    station::shade(g, hull, grey(0.95f), grey(0.46f));
    seam.startNewSubPath(-150.0f, 3.0f);
    seam.cubicTo(-80.0f, 18.0f, 80.0f, 18.0f, 150.0f, 3.0f);
    g.setColour(grey(0.30f));
    g.strokePath(seam, juce::PathStrokeType(1.6f));
    for (int i = -3; i <= 3; ++i) {
        const float x = 42.0f * static_cast<float>(i), y = 24.0f - 1.9f * static_cast<float>(i * i);
        g.setColour(grey(1.0f, 0.25f));
        g.fillEllipse(juce::Rectangle<float>(26.0f, 19.0f).withCentre({x, y}));
        g.setColour(grey(0.25f));
        g.fillEllipse(juce::Rectangle<float>(19.0f, 12.0f).withCentre({x, y}));
        g.setColour(grey(1.0f));
        g.fillEllipse(juce::Rectangle<float>(16.0f, 9.5f).withCentre({x, y}));
    }
}

// ---- The photo and what the effect does to it --------------------------------------------------------------
struct Photo {
    int width{}, height{};
    std::vector<float> dots;   // 0 is black, 1 white
    float at(int x, int y) const { return dots[static_cast<std::size_t>(y) * static_cast<std::size_t>(width) + static_cast<std::size_t>(x)]; }
};
// Film grain: the same speck in the same place at any size. Too faint to hide the steps between a few shades.
inline float grain(int x, int y) {
    auto h = static_cast<std::uint32_t>(x) * 374761393u + static_cast<std::uint32_t>(y) * 668265263u;
    h = (h ^ (h >> 13)) * 1274126177u;
    return static_cast<float>(h ^ (h >> 16)) / 4294967296.0f - 0.5f;
}
inline Photo takePhoto(int width, int height) {
    juce::Image film(juce::Image::RGB, width, height, true, juce::SoftwareImageType());
    {
        juce::Graphics g(film);
        g.addTransform(juce::AffineTransform::scale(static_cast<float>(width) / dotsWide, static_cast<float>(height) / dotsHigh));
        paintLandscape(g);
        paintCow(g, {craft.x + 4.0f, 316.0f});
        paintCraft(g);
    }
    Photo taken{width, height, std::vector<float>(static_cast<std::size_t>(width) * static_cast<std::size_t>(height))};
    const juce::Image::BitmapData pixels(film, juce::Image::BitmapData::readOnly);
    for (int y = 0; y < height; ++y)
        for (int x = 0; x < width; ++x)
            taken.dots[static_cast<std::size_t>(y) * static_cast<std::size_t>(width) + static_cast<std::size_t>(x)] = juce::jlimit(0.0f, 1.0f,
                static_cast<float>(pixels.getPixelColour(x, y).getRed()) / 255.0f + 0.024f * grain(static_cast<int>(static_cast<float>(x) * dotsWide / static_cast<float>(width)), static_cast<int>(static_cast<float>(y) * dotsHigh / static_cast<float>(height))));
    return taken;
}
// The pixel that stands for each pixel along one side: the first of its block, as the effect holds the first of its samples.
inline std::vector<int> heldFrom(int pixels, float dots, int hold) {
    std::vector<int> from(static_cast<std::size_t>(pixels));
    const auto block = [&](int i) { return static_cast<int>((static_cast<float>(i) + 0.5f) * dots / static_cast<float>(pixels)) / hold; };
    for (int i = 0; i < pixels; ++i) from[static_cast<std::size_t>(i)] = i == 0 || hold == 1 || block(i) != block(i - 1) ? i : from[static_cast<std::size_t>(i - 1)];
    return from;
}
// Black to white is taken as the sound's lowest to its highest value, and goes through the effect's own steps and blend.
inline Photo crush(const Photo& clear, const Settings& settings) {
    const auto s = whole(settings);
    if (s.mix <= 0.0) return clear;
    const auto columns = heldFrom(clear.width, dotsWide, static_cast<int>(s.reduction)), rows = heldFrom(clear.height, dotsHigh, static_cast<int>(s.reduction));
    const double scale = std::ldexp(1.0, static_cast<int>(s.bits) - 1);
    Photo shown{clear.width, clear.height, std::vector<float>(clear.dots.size())};
    std::vector<double> held(static_cast<std::size_t>(clear.width));
    auto* out = shown.dots.data();
    const auto* dry = clear.dots.data();
    for (int y = 0, taken = -1; y < clear.height; ++y) {
        if (const int row = rows[static_cast<std::size_t>(y)]; row != taken) {
            taken = row;
            for (int x = 0; x < clear.width; ++x) {
                const auto i = static_cast<std::size_t>(x);
                const int column = columns[i];
                held[i] = column == x ? 0.5 * (dsp::quantizeBipolar(2.0 * clear.at(x, row) - 1.0, scale) + 1.0) : held[static_cast<std::size_t>(column)];
            }
        }
        for (const double wet : held) { *out++ = static_cast<float>(*dry + s.mix * (wet - *dry)); ++dry; }
    }
    return shown;
}
inline juce::Image develop(const Photo& shown) {
    std::array<juce::PixelRGB, 1024> ink;
    for (std::size_t i = 0; i < ink.size(); ++i) ink[i].set(tint(static_cast<float>(i) / 1023.0f).getPixelARGB());
    juce::Image print(juce::Image::RGB, shown.width, shown.height, false, juce::SoftwareImageType());
    const juce::Image::BitmapData pixels(print, juce::Image::BitmapData::writeOnly);
    for (int y = 0; y < shown.height; ++y)
        for (int x = 0; x < shown.width; ++x)
            *reinterpret_cast<juce::PixelRGB*>(pixels.getPixelPointer(x, y)) = ink[static_cast<std::size_t>(shown.at(x, y) * 1023.0f + 0.5f)];
    return print;
}

// ---- The still pictures ---------------------------------------------------------------------------------------
// Everything that does not move, in board coordinates.
inline void paintStill(juce::Graphics& g, const juce::String& effectName) {
    using station::Corners;
    station::paintBody(g, effectName, "Blurry Evidence", lamp());
    station::paintDisplay(g, display, light(), cool(), [] {});
    station::paintDisplay(g, waveDisplay, light(), cool(), [&] {
        g.setColour(juce::Colours::white.withAlpha(0.16f));
        g.fillRect(plot.getX(), plot.getCentreY() - 0.6f, plot.getWidth(), 1.2f);
    });
    station::paintPlate(g, station::cut({766.0f, 294.0f, 416.0f, 346.0f}, Corners{10.0f, 10.0f, 22.0f, 10.0f}));
    station::paintHeading(g, "Resolution", 794.0f, 319.0f, 1150.0f, lamp());
    g.setColour(station::groove());
    g.fillRect(784.0f, 502.0f, 380.0f, 2.0f);
    g.setColour(station::sheen(0.07f));
    g.fillRect(784.0f, 504.0f, 380.0f, 1.0f);
    station::paintReadout(g, readout, 9.0f);
    station::paintHead(g, 56.0f, 678.0f, 0.34f, ui::colours::accent, station::screen());
    for (const auto& [x, y] : std::initializer_list<std::pair<float, float>>{{1170.0f, 307.0f}, {778.0f, 628.0f}, {1168.0f, 626.0f}}) station::paintScrew(g, x, y);
}
// The photo behind its glass, with the camera's brackets and the two tags, in board coordinates.
inline void paintPrint(juce::Graphics& g, const juce::Image& print) {
    g.setImageResamplingQuality(juce::Graphics::lowResamplingQuality);   // the blocks keep their sharp edges
    g.drawImage(print, photo);
    const auto frame = juce::Rectangle<float>(392.0f, 162.0f).withCentre(photo.getPosition() + craft.translated(0.0f, -13.0f));
    juce::Path brackets;
    for (const float x : {frame.getX(), frame.getRight()})
        for (const float y : {frame.getY(), frame.getBottom()}) {
            brackets.startNewSubPath(x + (x < frame.getCentreX() ? 28.0f : -28.0f), y);
            brackets.lineTo(x, y);
            brackets.lineTo(x, y + (y < frame.getCentreY() ? 28.0f : -28.0f));
        }
    g.setColour(juce::Colours::black.withAlpha(0.35f));
    g.strokePath(brackets, juce::PathStrokeType(3.0f), juce::AffineTransform::translation(1.5f, 1.5f));
    g.setColour(juce::Colours::white.withAlpha(0.95f));
    g.strokePath(brackets, juce::PathStrokeType(3.0f));
    station::paintReadout(g, exhibitTag, 8.0f);
    station::paintReadout(g, captionTag, 10.0f);
    station::paintGlass(g, display, light(), cool());
}

// ---- What changes with the settings, in window coordinates --------------------------------------------------------
inline void paintLive(juce::Graphics& g, const station::Board& board, const Settings& now, const Wave& wave, const juce::String& kept) {
    using juce::Justification;
    const float s = board.scale;
    const auto at = [&](juce::Rectangle<float> r) { return r * s; };
    const auto dim = station::readable(ui::colours::textDim, station::screen());
    const auto left = Justification::centredLeft;

    const float step = plot.getWidth() / static_cast<float>(Wave::samples);
    const auto x = [&](int i) { return (plot.getX() + step * static_cast<float>(i)) * s; };
    const auto y = [&](float v) { return (plot.getCentreY() - 0.5f * plot.getHeight() * v) * s; };
    juce::Path out;
    out.startNewSubPath(x(0), y(wave.out[0]));
    for (int i = 0; i < Wave::samples; ++i) {
        out.lineTo(x(i), y(wave.out[static_cast<std::size_t>(i)]));
        out.lineTo(x(i + 1), y(wave.out[static_cast<std::size_t>(i)]));
    }
    station::glow(g, out, light(), 0.05f, 14.0f * s);
    g.setColour(station::mixed(light(), juce::Colours::white, 0.3f));
    g.strokePath(out, juce::PathStrokeType(juce::jmax(1.4f, 2.4f * s)));
    const float dot = juce::jmax(1.6f, 2.4f * s);
    g.setColour(juce::Colours::white.withAlpha(0.75f));
    for (int i = 2; i < Wave::samples; i += 5) g.fillEllipse(juce::Rectangle<float>(dot, dot).withCentre({0.5f * (x(i) + x(i + 1)), y(wave.in[static_cast<std::size_t>(i)])}));

    station::write(g, "TEST TONE", at({816.0f, 125.0f, 120.0f, 18.0f}), wordSize * s, dim, left);
    station::write(g, "IN", at({1006.0f, 125.0f, 34.0f, 18.0f}), wordSize * s, dim, left);
    station::write(g, "OUT", at({1096.0f, 125.0f, 44.0f, 18.0f}), wordSize * s, dim, left);
    g.setColour(juce::Colours::white.withAlpha(0.75f));
    for (int i = 0; i < 3; ++i) g.fillEllipse(juce::Rectangle<float>(dot, dot).withCentre({(984.0f + 7.0f * static_cast<float>(i)) * s, 134.0f * s}));
    g.setColour(station::mixed(light(), juce::Colours::white, 0.3f));
    g.fillRect(at({1066.0f, 132.8f, 22.0f, 2.4f}));

    station::write(g, "LEVELS", at(levelWordArea), wordSize * s, dim, left);
    station::write(g, levelText(static_cast<int>(now.bits)), at(levelArea), levelSize * s, light(), Justification::centredRight, true, 0.0f);

    station::write(g, exhibit, at(exhibitTag), wordSize * s, ink());
    const auto spoken = captionTag.reduced(14.0f, 6.0f);
    const auto lines = spoken.withHeight(spoken.getHeight() * 0.5f);
    const float before = juce::GlyphArrangement::getStringWidth(station::lettering(captionSize * s, false, 0.02f), witness[0]) + 4.0f * s;
    station::write(g, witness[0], at(lines), captionSize * s, ink(), left, false, 0.02f);
    g.setColour(dim);
    g.fillRect(at(lines).withTrimmedLeft(before).withWidth((nameWidth - 8.0f) * s).reduced(0.0f, 3.5f * s));
    station::write(g, witness[1], at(lines).withTrimmedLeft(before + (nameWidth - 6.0f) * s), captionSize * s, ink(), left, false, 0.02f);
    station::write(g, witnessGoesOn, at(lines.translated(0.0f, lines.getHeight())), captionSize * s, ink(), left, false, 0.02f);

    for (std::size_t i = 0; i < hint.size(); ++i)
        station::write(g, hint[i], at(hintArea.withHeight(26.0f).translated(0.0f, 26.0f * static_cast<float>(i))), hintSize * s, station::readable(ui::colours::textDim, station::plate()), left, false, 0.02f);
    station::paintWords(g, board, "Blurry Evidence", lamp(), note, kept);
}

} // namespace alien::stock::blurryevidence
