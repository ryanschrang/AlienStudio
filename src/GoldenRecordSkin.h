#pragma once
// Golden Record: Vinyl's Field Station face. A record whose gold groove wobbles as the effect bends the pitch, beside the
// steady ring of the clean sound; each is drawn as strongly as Mix lets it be heard. Original vector artwork.
#include "FieldStation.h"
#include "StockDsp.h"
#include <string_view>

namespace alien::stock::goldenrecord {

using Settings = dsp::Vinyl::Settings;   // wow, flutter, noise and mix, each 0..1
inline bool same(const Settings& a, const Settings& b) { return a.wow == b.wow && a.flutter == b.flutter && a.noise == b.noise && a.mix == b.mix; }

// ---- What the effect does (dsp::Vinyl); the tests hold these against its sound --------------------
inline constexpr double turnSeconds = 1.8;   // once round at 33 1/3 turns a minute; the small screens are as long
inline constexpr double twoPi = 2.0 * dsp::pi, wowHz = 0.65, flutterHz = 12.0, noiseGain = 0.08, noiseToneHz = 1800.0;
// How late the worn sound is, `time` seconds after the effect starts.
inline double lateMsAt(double time, const Settings& s) {
    return dsp::Vinyl::baseDelayMs + dsp::Vinyl::wowMs * s.wow * std::sin(twoPi * wowHz * time) + dsp::Vinyl::flutterMs * s.flutter * std::sin(twoPi * flutterHz * time);
}
// A delay that grows plays the sound slower, so lower: how far, in cents (hundredths of a semitone).
inline double centsAt(double time, const Settings& s) {
    const double growth = 0.001 * twoPi * (dsp::Vinyl::wowMs * wowHz * s.wow * std::cos(twoPi * wowHz * time) + dsp::Vinyl::flutterMs * flutterHz * s.flutter * std::cos(twoPi * flutterHz * time));
    return 1200.0 * std::log2(1.0 - growth);
}
inline double swing(const Settings& s) { return -centsAt(0.0, s); }   // the greatest bend: both waves pull down together
inline double earliestMs(const Settings& s) { return dsp::Vinyl::baseDelayMs - dsp::Vinyl::wowMs * s.wow - dsp::Vinyl::flutterMs * s.flutter; }
inline double latestMs(const Settings& s) { return 2.0 * dsp::Vinyl::baseDelayMs - earliestMs(s); }
// The hiss on the left side of the worn sound, as an average level.
inline double hissDb(double sampleRate, double noise) {
    const double tone = 1.0 - std::exp(-twoPi * noiseToneHz / (sampleRate > 0.0 ? sampleRate : 44100.0));
    return 20.0 * std::log10(std::max(1.0e-9, noise * noiseGain * std::sqrt(tone / (2.0 - tone) / 3.0)));
}
// Mix: how strong the clean and the worn sound are in the output, and how strongly that is drawn.
inline double cleanStrength(double mix) { return 1.0 - mix; }
inline double wornStrength(double mix) { return mix; }
inline float drawn(double strength) { return static_cast<float>(std::pow(std::clamp(strength, 0.0, 1.0), 0.6)); }   // half as strong still has to be easy to see

// The hiss at full Noise, made by the effect itself from silence: the lowest and highest value in each part of a turn.
struct Hiss {
    static constexpr std::size_t columns = 108;
    std::array<float, columns> low{}, high{};
    Hiss() {
        std::vector<float> left(static_cast<std::size_t>(48000.0 * turnSeconds)), right(left.size());
        dsp::Vinyl effect;
        effect.prepare(48000.0);
        effect.process(left.data(), right.data(), static_cast<int>(left.size()), {0.0, 0.0, 1.0, 1.0});
        const auto each = static_cast<std::ptrdiff_t>(left.size() / columns);
        for (std::size_t c = 0; c < columns; ++c) {
            const auto from = left.begin() + static_cast<std::ptrdiff_t>(c) * each;
            const auto [lowest, highest] = std::minmax_element(from, from + each);
            low[c] = *lowest; high[c] = *highest;
        }
    }
};
inline const Hiss& hiss() { static const Hiss made; return made; }
inline constexpr double hissTop = 0.066;   // what fills the small screen
inline constexpr int mostDust = 360;
inline int dustCount(const Settings& s) { return juce::roundToInt(mostDust * s.noise * s.mix); }

// ---- The figures -----------------------------------------------------------------------------------
inline juce::String centsText(double cents) {
    if (cents < 0.05) return "steady";
    return ui::utf8("\xc2\xb1") + (cents < 9.95 ? juce::String(cents, 1) : juce::String(juce::roundToInt(cents))) + " cents";
}
inline juce::String hissText(double sampleRate, double noise) { return noise > 0.0 ? station::decibels(hissDb(sampleRate, noise), 0) + " dB" : "silent"; }
inline juce::String bendText(const Settings& s) { return s.mix > 0.0 && swing(s) >= 0.05 ? centsText(swing(s)) : "none"; }
inline juce::String lateText(const Settings& s) {
    if (s.mix <= 0.0) return "unheard";
    const juce::String from(earliestMs(s), 1), to(latestMs(s), 1);
    return (from == to ? from : from + " to " + to) + " ms late";
}

// ---- Places on the board ------------------------------------------------------------------------------
inline const juce::Rectangle<float> display{28.0f, 104.0f, 720.0f, 534.0f}, readout{972.0f, 24.0f, 186.0f, 54.0f}, bendWordArea{983.0f, 40.0f, 58.0f, 22.0f}, bendArea{1041.0f, 28.0f, 109.0f, 46.0f};
inline const juce::Point<float> middle{300.0f, 371.0f}, pivot{662.0f, 186.0f}, elbow{570.0f, 366.0f}, keyAt{572.0f, 510.0f};
inline constexpr float recordRadius = 246.0f, labelRadius = 88.0f, grooveRadius = 172.0f, needleAngle = 2.25f;
inline constexpr float perCent = 0.7f, centsTop = 62.0f;   // how far out a cent is on the record, and what fills a small screen
inline constexpr float rowGap = 137.0f, rowHeight = 130.0f, axisWidth = 32.0f;
inline juce::Rectangle<float> plateFor(std::size_t row) { return {766.0f, 98.0f + rowGap * static_cast<float>(row), 416.0f, rowHeight}; }
inline juce::Rectangle<float> glass(std::size_t row) { return {784.0f, 110.0f + rowGap * static_cast<float>(row), 250.0f, 106.0f}; }
inline juce::Rectangle<float> plot(std::size_t row) { return glass(row).withTrimmedTop(32.0f).withTrimmedBottom(10.0f).reduced(12.0f, 0.0f); }
inline juce::Rectangle<float> trace(std::size_t row) { return plot(row).withTrimmedRight(axisWidth); }
inline constexpr float bendSize = 22.0f, wordSize = 15.0f, figureSize = 17.0f, keySize = 15.0f, circleWord = 70.0f, keyWidth = 162.0f;
inline constexpr std::array<const char*, 3> keyLines{"Further out,", "higher pitch.", "Once round, 1.8 s."};
inline const juce::String note{"The record runs"};

// Where the needle is `time` seconds into the turn: the record turns clockwise, so the groove still to come lies the other way.
inline juce::Point<float> onRecord(double time, float radius) { return middle.getPointOnCircumference(radius, needleAngle - static_cast<float>(twoPi * time / turnSeconds)); }
inline juce::Point<float> grooveAt(double time, const Settings& s) { return onRecord(time, grooveRadius + perCent * static_cast<float>(centsAt(time, s))); }

// ---- Colour --------------------------------------------------------------------------------------------
inline juce::Colour lamp() { return station::readable(ui::colours::warning, station::plate()); }
inline juce::Colour gold() { return station::lit(ui::colours::warning); }
inline juce::Colour cool() { return station::lit(ui::colours::accent); }
inline juce::Colour clean() { return station::mixed(juce::Colours::white, cool(), 0.15f); }
inline juce::Colour vinyl(float light) { return station::mixed(station::mixed(station::screen(), juce::Colours::black, 0.6f), station::mixed(juce::Colours::white, gold(), 0.2f), 0.02f + 0.08f * light); }   // the record is dark on every theme
inline juce::Colour steel(float light) { return station::mixed(station::screen(), juce::Colours::white, light); }
inline juce::Rectangle<float> around(juce::Point<float> at, float radius) { return juce::Rectangle<float>(2.0f * radius, 2.0f * radius).withCentre(at); }

// ---- The map on the label ---------------------------------------------------------------------------------
// Not the pulsar map of the real record: the marks on each ray are a letter's place in the alphabet, long for 1 and short for 0.
inline constexpr std::string_view mapName{"ALIENSTUDIO"};
inline constexpr std::size_t mapRays = mapName.size();
inline bool longMark(std::size_t ray, int mark) { return ((mapName[ray] - 'A' + 1) >> (4 - mark)) & 1; }
inline void paintMap(juce::Graphics& g) {
    static constexpr std::array<float, mapRays> turned{0.10f, -0.09f, 0.12f, 0.02f, -0.12f, 0.08f, -0.04f, 0.13f, -0.10f, 0.05f, -0.08f}, reach{76.0f, 69.0f, 73.0f, 64.0f, 75.0f, 68.0f, 76.0f, 66.0f, 74.0f, 71.0f, 65.0f};
    juce::Path lines;
    for (std::size_t ray = 0; ray < mapRays; ++ray) {
        const float angle = juce::MathConstants<float>::twoPi * static_cast<float>(ray) / static_cast<float>(mapRays) + turned[ray];
        const auto along = juce::Point<float>().getPointOnCircumference(1.0f, angle), across = juce::Point<float>(-along.y, along.x);
        lines.startNewSubPath(middle + along * 39.0f);
        lines.lineTo(middle + along * reach[ray]);
        for (int mark = 0; mark < 5; ++mark) {
            const auto at = middle + along * (reach[ray] - 1.5f - 4.6f * static_cast<float>(4 - mark));
            const float half = longMark(ray, mark) ? 5.0f : 2.4f;
            lines.startNewSubPath(at - across * half);
            lines.lineTo(at + across * half);
        }
    }
    g.setColour(gold());
    g.strokePath(lines, juce::PathStrokeType(1.5f));
    station::paintHead(g, middle.x, middle.y - 1.5f, 0.62f, gold(), vinyl(0.4f));
}

// ---- The still picture --------------------------------------------------------------------------------------
inline void paintRecord(juce::Graphics& g) {
    juce::Random random(33);
    for (int i = 0; i < 70; ++i) {
        const juce::Point<float> at{36.0f + 704.0f * random.nextFloat(), 112.0f + 518.0f * random.nextFloat()};
        const float r = 0.6f + 0.9f * random.nextFloat();
        g.setColour(juce::Colours::white.withAlpha(0.25f + 0.5f * random.nextFloat()));
        g.fillEllipse(around(at, r));
    }
    juce::Path disc;
    disc.addEllipse(around(middle, recordRadius));
    station::glow(g, disc, gold(), 0.02f, 90.0f);
    g.setColour(vinyl(0.5f));
    g.fillPath(disc);
    for (float r = labelRadius + 6.0f; r < recordRadius - 4.0f; r += 3.4f) {
        g.setColour(juce::Colours::black.withAlpha(0.55f));
        g.drawEllipse(around(middle, r), 1.5f);
        g.setColour(vinyl(1.6f));
        g.drawEllipse(around(middle, r + 1.5f), 0.7f);
    }
    for (const float towards : {0.95f, 0.95f + juce::MathConstants<float>::pi})   // light on the grooves: two soft beams from the middle
        for (int i = 1; i <= 26; ++i) {
            const float half = 0.62f * static_cast<float>(i) / 26.0f;
            juce::Path beam;
            beam.addPieSegment(around(middle, recordRadius), towards - half, towards + half, labelRadius / recordRadius);
            g.setColour(gold().withAlpha(0.018f));
            g.fillPath(beam);
        }
    g.setColour(gold().withAlpha(0.8f));
    g.strokePath(disc, juce::PathStrokeType(2.0f));
    g.setColour(gold().withAlpha(0.3f));
    g.drawEllipse(around(middle, recordRadius - 5.0f), 1.0f);

    g.setColour(vinyl(0.4f));
    g.fillEllipse(around(middle, labelRadius));
    g.setColour(gold());
    g.drawEllipse(around(middle, labelRadius), 2.4f);
    g.setColour(gold().withAlpha(0.4f));
    g.drawEllipse(around(middle, labelRadius - 6.0f), 1.0f);
    paintMap(g);
}

// Everything that does not follow the settings, in board coordinates.
inline void paintStill(juce::Graphics& g, const juce::String& effectName) {
    station::paintBody(g, effectName, "Golden Record", lamp());
    station::paintDisplay(g, display, gold(), cool(), [&] { paintRecord(g); });
    for (std::size_t row = 0; row < 4; ++row) {
        station::paintPlate(g, station::cut(plateFor(row), station::Corners{10.0f, row == 0 ? 22.0f : 10.0f, row == 3 ? 22.0f : 10.0f, 10.0f}));
        const auto r = glass(row);
        const auto edge = station::cut(r.reduced(1.0f), 11.0f);
        station::paintReadout(g, r, 12.0f);
        station::glow(g, edge, gold(), 0.03f, 10.0f);
        g.setColour(gold().withAlpha(0.55f));
        g.strokePath(edge, juce::PathStrokeType(1.4f));
        if (row == 3) continue;
        const auto area = trace(row);
        g.setColour(juce::Colours::white.withAlpha(0.14f));
        g.fillRect(area.getX(), area.getCentreY() - 0.5f, area.getWidth(), 1.0f);
        if (row == 2) continue;
        g.setColour(juce::Colours::white.withAlpha(0.10f));
        for (const float cents : {-50.0f, 50.0f}) g.fillRect(area.getX(), area.getCentreY() + 0.5f * area.getHeight() * cents / centsTop - 0.5f, area.getWidth(), 1.0f);
    }
    station::paintReadout(g, readout, 9.0f);
    station::paintHead(g, 56.0f, 678.0f, 0.34f, ui::colours::accent, station::screen());
}

// ---- What follows the settings -----------------------------------------------------------------------------------
// The lines of one set of settings, in board coordinates.
struct Traces {
    juce::Path groove, hissing;
    std::array<juce::Path, 2> pitch;   // wow, flutter
    Traces() = default;
    explicit Traces(const Settings& s) {
        for (int i = 0; i <= 1080; ++i) {
            const auto at = grooveAt(turnSeconds * i / 1080.0, s);
            i == 0 ? groove.startNewSubPath(at) : groove.lineTo(at);
        }
        for (std::size_t row = 0; row < 2; ++row) {
            const Settings alone{row == 0 ? s.wow : 0.0, row == 1 ? s.flutter : 0.0, 0.0, 1.0};
            const auto area = trace(row);
            for (int i = 0; i <= 540; ++i) {
                const auto part = static_cast<float>(i) / 540.0f;
                const juce::Point<float> at{area.getX() + part * area.getWidth(), area.getCentreY() - 0.5f * area.getHeight() * static_cast<float>(centsAt(turnSeconds * i / 540.0, alone)) / centsTop};
                i == 0 ? pitch[row].startNewSubPath(at) : pitch[row].lineTo(at);
            }
        }
        const auto area = trace(2);
        const float across = area.getWidth() / static_cast<float>(Hiss::columns), up = 0.5f * area.getHeight() * static_cast<float>(s.noise / hissTop);
        for (std::size_t c = 0; c < Hiss::columns && s.noise > 0.0; ++c)
            hissing.addRectangle(area.getX() + across * static_cast<float>(c), area.getCentreY() - up * hiss().high[c], across * 0.7f, up * (hiss().high[c] - hiss().low[c]));
    }
};

inline void paintArm(juce::Graphics& g) {
    const auto needle = onRecord(0.0, grooveRadius);
    const auto along = (needle - elbow) / needle.getDistanceFrom(elbow);
    juce::Path arm;
    arm.startNewSubPath(pivot + (pivot - elbow) / pivot.getDistanceFrom(elbow) * 34.0f);
    arm.lineTo(elbow + (pivot - elbow) * 0.12f);
    arm.quadraticTo(elbow, elbow + (needle - elbow) * 0.16f);
    arm.lineTo(needle - along * 34.0f);
    const auto stroke = [&](juce::Colour colour, float width, float x = 0.0f, float y = 0.0f) {
        g.setColour(colour);
        g.strokePath(arm, juce::PathStrokeType(width, juce::PathStrokeType::curved, juce::PathStrokeType::rounded), juce::AffineTransform::translation(x, y));
    };
    stroke(juce::Colours::black.withAlpha(0.35f), 10.0f, 5.0f, 8.0f);
    stroke(steel(0.22f), 9.5f);
    stroke(steel(0.62f), 6.5f);
    stroke(steel(0.92f), 2.0f, -1.0f, -1.0f);

    g.setColour(juce::Colours::black.withAlpha(0.4f));
    g.fillEllipse(around(pivot.translated(4.0f, 7.0f), 36.0f));
    g.setGradientFill(juce::ColourGradient(steel(0.42f), pivot.x - 14.0f, pivot.y - 22.0f, steel(0.12f), pivot.x + 16.0f, pivot.y + 30.0f, true));
    g.fillEllipse(around(pivot, 35.0f));
    g.setColour(steel(0.55f));
    g.drawEllipse(around(pivot, 35.0f), 1.6f);
    g.setColour(station::screen());
    g.fillEllipse(around(pivot, 16.0f));
    g.setColour(gold());
    g.drawEllipse(around(pivot, 16.0f), 3.0f);

    const auto turn = juce::AffineTransform::rotation(std::atan2(along.y, along.x)).translated(needle);
    juce::Path shell, stripe;
    shell.addRoundedRectangle(-46.0f, -13.0f, 48.0f, 26.0f, 5.0f);
    stripe.addRectangle(-36.0f, -13.0f, 5.0f, 26.0f);
    g.setColour(juce::Colours::black.withAlpha(0.4f));
    g.fillPath(shell, turn.translated(4.0f, 7.0f));
    g.setColour(steel(0.24f));
    g.fillPath(shell, turn);
    g.setColour(steel(0.55f));
    g.strokePath(shell, juce::PathStrokeType(1.6f), turn);
    g.setColour(gold());
    g.fillPath(stripe, turn);
}

// What lies on the record: dust, the two sounds and the arm, in board coordinates.
inline void paintPlaying(juce::Graphics& g, const Settings& now, const Traces& lines) {
    juce::Random random(1977);
    for (int i = dustCount(now); --i >= 0;) {
        const float angle = juce::MathConstants<float>::twoPi * random.nextFloat(), part = random.nextFloat(), size = random.nextFloat();
        const float inner = labelRadius + 6.0f, outer = recordRadius - 6.0f;
        g.setColour(steel(1.0f).withAlpha(0.35f + 0.45f * size));
        g.fillEllipse(around(middle.getPointOnCircumference(std::sqrt(inner * inner + part * (outer * outer - inner * inner)), angle), 0.7f + 0.9f * size));
    }
    const float steady = drawn(cleanStrength(now.mix)), worn = drawn(wornStrength(now.mix));
    g.setColour(clean().withMultipliedAlpha(steady));
    g.drawEllipse(around(middle, grooveRadius), 2.2f);
    if (worn > 0.0f) {
        station::glow(g, lines.groove, gold(), 0.05f * worn, 15.0f);
        g.setColour(gold().withMultipliedAlpha(worn));
        g.strokePath(lines.groove, juce::PathStrokeType(2.8f, juce::PathStrokeType::curved));
    }
    paintArm(g);
}
// The four small screens, in board coordinates.
inline void paintScreens(juce::Graphics& g, const Settings& now, const Traces& lines) {
    const float steady = drawn(cleanStrength(now.mix)), worn = drawn(wornStrength(now.mix));
    for (std::size_t row = 0; row < 3; ++row) {
        const auto area = trace(row);
        g.setColour(clean().withMultipliedAlpha(steady));
        g.fillRect(area.getX(), area.getCentreY() - 0.9f, area.getWidth(), 1.8f);
        if (worn <= 0.0f) continue;
        g.setColour(gold().withMultipliedAlpha(worn));
        if (row == 2) { g.fillPath(lines.hissing); continue; }
        g.strokePath(lines.pitch[row], juce::PathStrokeType(2.2f, juce::PathStrokeType::curved));
    }
    const auto centre = glass(3).getCentre();
    for (const bool left : {true, false}) {
        const auto disc = around(centre.translated(left ? -17.0f : 17.0f, 0.0f), 31.0f);
        const auto colour = left ? clean() : gold();
        const float strength = left ? steady : worn;
        g.setColour(colour.withMultipliedAlpha(0.5f * strength));
        g.fillEllipse(disc);
        g.setColour(colour.withMultipliedAlpha(0.25f + 0.75f * strength));
        g.drawEllipse(disc, 2.4f);
    }
}

// The lettering and figures, in window coordinates.
inline void paintLettering(juce::Graphics& g, const station::Board& board, const Settings& now, double sampleRate) {
    using juce::Justification;
    const float s = board.scale;
    const auto at = [&](juce::Rectangle<float> r) { return r * s; };
    const auto dim = station::readable(ui::colours::textDim, station::screen());
    const auto left = Justification::centredLeft, right = Justification::centredRight;
    const bool heard = now.mix > 0.0;
    const std::array<juce::String, 3> figure{centsText(swing({now.wow, 0.0, 0.0, 1.0})), centsText(swing({0.0, now.flutter, 0.0, 1.0})), hissText(sampleRate, now.noise)};
    for (std::size_t row = 0; row < 3; ++row) {
        const auto top = glass(row).reduced(12.0f, 0.0f).withTrimmedTop(6.0f).withHeight(22.0f);
        station::write(g, heard ? figure[row] : "not heard", at(top), figureSize * s, heard ? gold() : dim, left, true, 0.02f);
        station::write(g, row < 2 ? "PITCH" : "HISS", at(top), wordSize * s, dim, right);
        if (row == 2) continue;
        const auto area = plot(row);
        for (const float cents : {50.0f, -50.0f})
            station::write(g, (cents > 0.0f ? juce::String("+") : ui::utf8("\xe2\x80\x93")) + "50", at({area.getRight() - axisWidth, area.getCentreY() - 0.5f * area.getHeight() * cents / centsTop - 9.0f, axisWidth, 18.0f}), 13.0f * s, dim, right, false, 0.0f);
    }
    const int worn = juce::roundToInt(100.0 * now.mix);
    const auto mixing = glass(3).reduced(5.0f, 0.0f);
    for (const bool first : {true, false}) {
        const auto words = (first ? mixing.withWidth(circleWord) : mixing.withLeft(mixing.getRight() - circleWord)).withSizeKeepingCentre(circleWord, 22.0f);
        station::write(g, first ? "CLEAN" : "WORN", at(words.translated(0.0f, -11.0f)), wordSize * s, dim);
        station::write(g, juce::String(first ? 100 - worn : worn) + " %", at(words.translated(0.0f, 11.0f)), wordSize * s, first ? clean() : gold(), Justification::centred, true, 0.02f);
    }

    juce::Path sample;
    for (int i = 0; i <= 28; ++i) {
        const juce::Point<float> p{keyAt.x + static_cast<float>(i), keyAt.y + 32.0f - 3.5f * std::sin(static_cast<float>(i) * 0.67f)};
        i == 0 ? sample.startNewSubPath(p * s) : sample.lineTo(p * s);
    }
    g.setColour(clean());
    g.fillRect(at({keyAt.x, keyAt.y + 9.0f, 28.0f, 2.2f}));
    g.setColour(gold());
    g.strokePath(sample, juce::PathStrokeType(juce::jmax(1.3f, 2.4f * s)));
    station::write(g, "CLEAN", at({keyAt.x + 38.0f, keyAt.y, 100.0f, 21.0f}), keySize * s, clean(), left);
    station::write(g, "WORN", at({keyAt.x + 38.0f, keyAt.y + 21.0f, 100.0f, 21.0f}), keySize * s, gold(), left);
    for (std::size_t i = 0; i < keyLines.size(); ++i)
        station::write(g, keyLines[i], at({keyAt.x, keyAt.y + 45.0f + 20.0f * static_cast<float>(i), keyWidth, 20.0f}), keySize * s, dim, left, false, 0.02f);

    station::write(g, "BEND", at(bendWordArea), wordSize * s, dim, left);
    station::write(g, bendText(now), at(bendArea), bendSize * s, gold(), right, true, 0.0f);
    station::paintWords(g, board, "Golden Record", lamp(), note, lateText(now));
}

} // namespace alien::stock::goldenrecord
