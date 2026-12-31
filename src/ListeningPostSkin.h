#pragma once
// Listening Post: Alien Whistler's Field Station face. A screen traces the pitch of a short sample phrase, worked out
// from the knobs with the instrument's own sums (devices/Whistler.h), over a radio dial whose needle is the pitch that
// is sounding. Original vector artwork.
#include "FieldStation.h"
#include "StockEffects.h"
#include "UiLocale.h"

namespace alien::stock::listeningpost {

// ---- Places on the board -------------------------------------------------------------------------------------
inline const juce::Rectangle<float> frame{4.0f, 4.0f, 1192.0f, 712.0f}, titleArea{98.0f, 22.0f, 560.0f, 36.0f}, faceArea{100.0f, 58.0f, 560.0f, 22.0f},
    readout{938.0f, 24.0f, 220.0f, 54.0f}, tunedArea{950.0f, 27.0f, 124.0f, 18.0f}, noteArea{950.0f, 49.0f, 104.0f, 24.0f}, hzArea{1040.0f, 42.0f, 108.0f, 32.0f},
    flightPlate{18.0f, 98.0f, 304.0f, 544.0f}, signalPlate{878.0f, 98.0f, 304.0f, 544.0f}, flightHeading{30.0f, 114.0f, 280.0f, 24.0f}, signalHeading{890.0f, 114.0f, 280.0f, 24.0f},
    display{340.0f, 104.0f, 520.0f, 532.0f}, glass = display.reduced(8.0f), traceTitle{374.0f, 119.0f, 300.0f, 20.0f}, waveArea{764.0f, 119.0f, 56.0f, 20.0f},
    plot{396.0f, 150.0f, 432.0f, 300.0f}, dialScreen{364.0f, 500.0f, 472.0f, 118.0f}, echoScreen{1040.0f, 486.0f, 122.0f, 112.0f}, echoCaption{1044.0f, 491.0f, 114.0f, 20.0f},
    tipArea{40.0f, 660.0f, 850.0f, 32.0f}, packArea{900.0f, 665.0f, 260.0f, 22.0f};
inline constexpr float dialLeft = 384.0f, dialRight = 816.0f, dialLine = 566.0f, needleTop = 508.0f, needleBottom = 610.0f;
inline constexpr float echoFloor = 586.0f, echoHeight = 56.0f, echoFirst = 1061.0f, echoStep = 20.0f;
inline constexpr float titleSize = 28.0f, faceSize = 15.0f, headingSize = 15.0f, smallSize = 12.0f, noteSize = 20.0f, hzSize = 22.0f, tipSize = 15.0f, knobNameSize = 14.0f;
inline constexpr int knobCount = 9, flightKnobs = 4;

// A knob's whole cell: the dial, its name under it and its value under that. The four Flight knobs have room for a
// name of two lines.
struct KnobPlace { juce::Rectangle<float> area; float dial, name, value; };
inline KnobPlace knobPlace(std::size_t knob) {
    if (knob < static_cast<std::size_t>(flightKnobs))
        return {{30.0f + 140.0f * static_cast<float>(knob % 2), 160.0f + 212.0f * static_cast<float>(knob / 2), 140.0f, 182.0f}, 120.0f, 40.0f, 22.0f};
    const auto i = knob - static_cast<std::size_t>(flightKnobs);
    return {{890.0f + 140.0f * static_cast<float>(i % 2), 156.0f + 160.0f * static_cast<float>(i / 2), 140.0f, 142.0f}, 100.0f, 20.0f, 22.0f};
}
inline juce::Rectangle<float> knobNameArea(std::size_t knob) {
    const auto place = knobPlace(knob);
    return {place.area.getX(), place.area.getY() + place.dial, place.area.getWidth(), place.name};
}

// ---- The settings, and the sample phrase they are shown on -----------------------------------------------------
struct Settings {
    double glide{90.0};      // milliseconds
    double fall{};           // semitones
    double rate{5.0};        // Hz
    double depth{0.2};       // semitones
    double noise{0.15};      // 0 to 1
    double colour{0.1};      // 0 to 1
    double attack{30.0};     // milliseconds
    double release{250.0};   // milliseconds
    double space{0.25};      // 0 to 1
    bool operator==(const Settings&) const = default;
};
inline Settings settingsOf(const Effect& e) {
    const auto at = [&e](const char* id) { return plainValue(*e.parameters.getParameter(id)); };
    return {at(whistler::glide), at(whistler::fall), at(whistler::rate), at(whistler::depth), at(whistler::noise),
            at(whistler::colour), at(whistler::attack), at(whistler::release), at(whistler::space)};
}

// The phrase: a note on its own, a second played over it so that the pitch slides, then both let go.
namespace phrase {
inline constexpr double start = 0.15, slur = 1.35, letGo = 2.3, length = 3.0;   // seconds
inline constexpr int first = 69, second = 74;                                   // A4, then D5
}
// The pitch without vibrato, in MIDI notes, `t` seconds into the phrase: Whistler::startVoice and Whistler::play.
inline double glidePitch(const Settings& s, double t) {
    const bool falls = s.fall > 0.0;
    const auto fallen = [&](double elapsed) { return phrase::first + s.fall * whistler::glideLeft(whistler::glideSeconds(s.glide, falls), elapsed); };
    if (t <= phrase::start) return phrase::first + s.fall;
    if (t <= phrase::slur) return fallen(t - phrase::start);
    const double from = fallen(phrase::slur - phrase::start);
    const bool stillFalling = falls && std::abs(phrase::first - from) >= 0.01;
    return phrase::second + (from - phrase::second) * whistler::glideLeft(whistler::glideSeconds(s.glide, stillFalling), t - phrase::slur);
}
// The vibrato at that moment, in semitones: it runs from the first note on.
inline double vibrato(const Settings& s, double t) {
    return t <= phrase::start ? 0.0 : std::sin(juce::MathConstants<double>::twoPi * s.rate * (t - phrase::start)) * s.depth;
}
inline double pitchAt(const Settings& s, double t) { return glidePitch(s, t) + vibrato(s, t); }
// How loud the phrase is, 0 to 1: Attack is a straight rise and Release a straight fall, as in the instrument.
inline double levelAt(const Settings& s, double t) {
    if (t <= phrase::start) return 0.0;
    const auto risen = [&](double elapsed) { return std::min(1.0, elapsed / (s.attack * 0.001)); };
    if (t <= phrase::letGo) return risen(t - phrase::start);
    return std::max(0.0, risen(phrase::letGo - phrase::start) - (t - phrase::letGo) / (s.release * 0.001));
}
// When the phrase has died away, or the end of the screen if it has not by then.
inline double endOf(const Settings& s) {
    return std::min(phrase::length, phrase::letGo + std::min(1.0, (phrase::letGo - phrase::start) / (s.attack * 0.001)) * s.release * 0.001);
}

// ---- The scales ------------------------------------------------------------------------------------------------
// The trace: 0 to 3 seconds across, and as many notes up the side as the phrase needs.
struct Scale { int low, high; };
inline Scale scaleFor(const Settings& s) {
    return {phrase::first - 3, std::max(phrase::second + 5, static_cast<int>(std::ceil(phrase::first + s.fall + s.depth + 1.0)))};
}
inline float timeToX(double seconds) { return plot.getX() + plot.getWidth() * static_cast<float>(seconds / phrase::length); }
inline float pitchToY(Scale scale, double pitch) {
    return plot.getBottom() - plot.getHeight() * static_cast<float>((pitch - scale.low) / static_cast<double>(scale.high - scale.low));
}
// The notes named up the side: as many as have room for their names.
inline bool named(Scale scale, int note) {
    const float apart = plot.getHeight() / static_cast<float>(scale.high - scale.low);   // board pixels a semitone
    const int cls = ((note % 12) + 12) % 12;
    if (apart >= 22.0f) return cls == 0 || cls == 2 || cls == 4 || cls == 7 || cls == 9;   // C D E G A
    if (apart >= 8.0f) return cls == 0 || cls == 4 || cls == 7;
    if (apart >= 5.0f) return cls == 0 || cls == 7;
    return cls == 0;
}
// The dial: C2 to C7.
inline constexpr int dialLow = 36, dialHigh = 96;
inline float dialX(double pitch) {
    return dialLeft + (dialRight - dialLeft) * static_cast<float>((std::clamp(pitch, static_cast<double>(dialLow), static_cast<double>(dialHigh)) - dialLow) / (dialHigh - dialLow));
}
inline double frequencyOf(double pitch) { return 440.0 * std::exp2((pitch - 69.0) / 12.0); }
inline double pitchOf(double hz) { return 69.0 + 12.0 * std::log2(hz / 440.0); }
inline juce::String noteName(int note) { return juce::MidiMessage::getMidiNoteName(note, true, true, 4); }   // A4 is 440 Hz
inline juce::String hzText(double hz) { return hz >= 1000.0 ? juce::String(hz / 1000.0, 2) + " kHz" : juce::String(hz, 1) + " Hz"; }
inline juce::String secondsText(double seconds) { return juce::String(seconds, seconds == std::floor(seconds) ? 0 : 1) + " s"; }
inline juce::String fallText(const Settings& s) { return juce::String(s.fall, 1) + " st"; }
inline juce::String glideText(const Settings& s) { return formatMilliseconds(static_cast<float>(s.glide)); }

// The echo: how loud the note (0) and each repeat after it are, and how high its bar is on a 48 dB scale.
inline constexpr int echoBars = 5;
inline constexpr double echoRangeDb = 48.0;
inline double echoLevel(double space, int repeat) {
    return repeat <= 0 ? 1.0 : space * std::pow(static_cast<double>(whistler::echoFeedback) * space, repeat - 1);
}
inline float echoBar(double level) {
    return level > 0.0 ? static_cast<float>(std::clamp(1.0 + 20.0 * std::log10(level) / echoRangeDb, 0.0, 1.0)) : 0.0f;
}

// ---- Colour -------------------------------------------------------------------------------------------------------
inline juce::Colour lamp() { return station::readable(ui::colours::accent, station::plate()); }
inline juce::Colour light() { return station::lit(ui::colours::accent); }       // the trace and the dial
inline juce::Colour amber() { return station::lit(ui::colours::warning); }      // the needle and the guide marks
inline juce::Colour dim() { return station::readable(ui::colours::textDim, station::screen()); }
inline juce::Colour onMetal() { return station::readable(ui::colours::textDim, station::plate()); }
inline juce::Colour figures() { return station::readable(station::mixed(light(), juce::Colours::white, 0.3f), station::screen()); }

// ---- The lettering -------------------------------------------------------------------------------------------------
// Every wording on the face except the knobs' own, in board coordinates. It is drawn from this list and tested from it.
struct Words {
    juce::String text;
    juce::Rectangle<float> area;
    float size;
    juce::Colour colour;
    juce::Justification where;
    bool bold;
    float spacing;
    bool backed;   // on a patch of the screen's colour, as the trace may run behind it
};
// What the read-out and the needle show.
struct Tuned { double pitch{69.0}, vibrato{}; bool sounding{}; };
inline juce::String tunedNote(const Tuned& now) { return now.sounding ? noteName(juce::roundToInt(now.pitch)) : ui::utf8("\xe2\x80\x93"); }
inline juce::String tunedHz(const Tuned& now) { return now.sounding ? hzText(frequencyOf(now.pitch)) : ui::utf8("\xe2\x80\x93 Hz"); }

inline juce::Rectangle<float> fallLabelArea(const Settings& s) {
    const float y = juce::jlimit(plot.getY() + 2.0f, plot.getBottom() - 20.0f, pitchToY(scaleFor(s), phrase::first + s.fall) - 9.0f);
    return {timeToX(phrase::start) + 8.0f, y, 156.0f, 18.0f};
}
inline juce::Rectangle<float> glideLabelArea(const Settings& s) {
    return {timeToX(phrase::slur) + 8.0f, pitchToY(scaleFor(s), phrase::second + s.depth) - 28.0f, 250.0f, 18.0f};   // above the line, vibrato included
}
inline std::vector<Words> words(const juce::String& deviceName, const Settings& s, const Tuned& now) {
    using juce::Justification;
    using locale::Id;
    const auto cap = [](Id id) { return station::capitals(locale::tr(id)); };
    std::vector<Words> all;
    all.push_back({deviceName.toUpperCase(), titleArea, titleSize, ui::colours::text, Justification::centredLeft, true, 0.14f, false});
    all.push_back({"LISTENING POST", faceArea, faceSize, lamp(), Justification::centredLeft, false, 0.3f, false});
    all.push_back({cap(Id::postTuned), tunedArea, smallSize, dim(), Justification::centredLeft, false, 0.1f, false});
    all.push_back({tunedNote(now), noteArea, noteSize, figures(), Justification::centredLeft, true, 0.04f, false});
    all.push_back({tunedHz(now), hzArea, hzSize, figures(), Justification::centredRight, false, 0.0f, false});
    all.push_back({cap(Id::postFlight), flightHeading, headingSize, onMetal(), Justification::centred, true, 0.3f, false});
    all.push_back({cap(Id::postSignal), signalHeading, headingSize, onMetal(), Justification::centred, true, 0.3f, false});
    all.push_back({cap(Id::postPitchTrace), traceTitle, smallSize, dim(), Justification::centredLeft, true, 0.2f, false});
    all.push_back({cap(Id::postEcho), echoCaption, smallSize, dim(), Justification::centred, false, 0.2f, false});
    const auto scale = scaleFor(s);
    for (int note = scale.low; note <= scale.high; ++note)
        if (named(scale, note)) all.push_back({noteName(note), {352.0f, pitchToY(scale, note) - 9.0f, 40.0f, 18.0f}, smallSize, dim(), Justification::centredRight, false, 0.02f, false});
    for (int half = 0; half <= 6; ++half)
        all.push_back({secondsText(0.5 * half), {timeToX(0.5 * half) - 30.0f, 454.0f, 60.0f, 18.0f}, smallSize, dim(), Justification::centred, false, 0.02f, false});
    if (s.fall > 0.0) all.push_back({cap(Id::whistlerFall) + " " + fallText(s), fallLabelArea(s), smallSize, amber(), Justification::centredLeft, true, 0.04f, true});
    all.push_back({cap(Id::whistlerGlide) + " " + glideText(s), glideLabelArea(s), smallSize, amber(), Justification::centredLeft, true, 0.04f, true});
    for (int note = dialLow; note <= dialHigh; note += 12)
        all.push_back({noteName(note), {dialX(note) - 24.0f, 522.0f, 48.0f, 20.0f}, smallSize + 1.0f, station::readable(ui::colours::text, station::screen()), Justification::centred, true, 0.02f, false});
    for (const double hz : {100.0, 200.0, 500.0, 1000.0, 2000.0})
        all.push_back({hz >= 1000.0 ? juce::String(juce::roundToInt(hz / 1000.0)) + " kHz" : juce::String(juce::roundToInt(hz)) + " Hz",
                       {dialX(pitchOf(hz)) - 40.0f, 578.0f, 80.0f, 18.0f}, smallSize, dim(), Justification::centred, false, 0.02f, false});
    all.push_back({locale::tr(Id::whistlerTip), tipArea, tipSize, station::readable(ui::colours::text, station::plate()), Justification::centredLeft, false, 0.03f, false});
    all.push_back({"FIELD STATION", packArea, smallSize, onMetal(), Justification::centredRight, true, 0.3f, false});
    return all;
}
// Where the letters of a wording are in a window of scale `s`.
inline juce::Rectangle<float> inkOf(const Words& w, float s) {
    const auto font = station::lettering(w.size * s, w.bold, w.spacing);
    const auto area = w.area * s;
    const juce::Rectangle<float> ink(juce::GlyphArrangement::getStringWidth(font, w.text), font.getHeight());
    return w.where.appliedToRectangle(ink, area);
}
inline void paintWords(juce::Graphics& g, const std::vector<Words>& all, float s) {
    for (const auto& w : all) {
        if (w.backed) {
            g.setColour(station::screen().withAlpha(0.8f));
            g.fillRoundedRectangle(inkOf(w, s).expanded(4.0f * s, 1.0f * s), 3.0f * s);
        }
        station::write(g, w.text, w.area * s, w.size * s, w.colour, w.where, w.bold, w.spacing);
    }
}
inline constexpr float nameRoom = 0.92f;   // the share of a knob's width its name may take, so that neighbours' names stay apart
inline juce::Font knobNameFont(float s) { return station::lettering(knobNameSize * s, false, 0.06f); }
// The font one line of a name is written in: the name's own, or, for a word wider than its knob in the smallest
// windows, first without the extra spacing and then as much narrower as it takes.
inline juce::Font fittedNameFont(const juce::String& line, float width, float s) {
    width *= nameRoom;
    auto font = knobNameFont(s);
    if (juce::GlyphArrangement::getStringWidth(font, line) <= width) return font;
    font = station::lettering(knobNameSize * s, false, 0.0f);
    const float wide = juce::GlyphArrangement::getStringWidth(font, line);
    return wide <= width ? font : font.withHorizontalScale(font.getHorizontalScale() * width / wide * 0.98f);
}
// A knob's name on one line or two: whole words, as many to a line as fit.
// Fonts differ between systems, so a name never takes a third line: what is left goes on the second.
inline juce::StringArray nameLines(const juce::String& name, float width, float s) {
    width *= nameRoom;
    const auto font = knobNameFont(s);
    juce::StringArray lines;
    for (const auto& word : juce::StringArray::fromTokens(name, " ", {})) {
        const auto longer = lines.isEmpty() ? word : lines[lines.size() - 1] + " " + word;
        if (!lines.isEmpty() && (lines.size() == 2 || juce::GlyphArrangement::getStringWidth(font, longer) <= width)) lines.set(lines.size() - 1, longer);
        else lines.add(word);
    }
    return lines;
}

// ---- The still picture ----------------------------------------------------------------------------------------------
// Everything that does not move, in board coordinates. No lettering: that is drawn live, in the language in use.
inline void paintStill(juce::Graphics& g) {
    using namespace ui::colours;
    using station::Corners;
    const auto black = juce::Colours::black;
    g.fillAll(station::mixed(window, black, station::darkTheme() ? 0.7f : 0.3f));
    station::paintPlate(g, station::cut(frame, 18.0f), station::mixed(surface, hover, 0.1f), station::mixed(surface, black, station::darkTheme() ? 0.38f : 0.14f));
    for (const auto& [x, y] : std::initializer_list<std::pair<float, float>>{{24.0f, 24.0f}, {1176.0f, 24.0f}, {24.0f, 696.0f}, {1176.0f, 696.0f}}) station::paintScrew(g, x, y);

    juce::Path badge;
    badge.addEllipse(40.0f, 30.0f, 44.0f, 44.0f);
    station::glow(g, badge, accent, 0.05f, 14.0f);
    g.setColour(station::screen());
    g.fillPath(badge);
    g.setColour(station::mixed(lineStrong, accent, 0.6f));
    g.strokePath(badge, juce::PathStrokeType(1.6f));
    station::paintHead(g, 62.0f, 51.0f, 0.36f, station::readable(accent, station::screen()), station::screen());

    for (const auto& plateArea : {flightPlate, signalPlate}) {
        station::paintPlate(g, station::cut(plateArea, 14.0f));
        g.setColour(station::groove());
        g.fillRect(plateArea.getX() + 42.0f, 146.0f, plateArea.getWidth() - 84.0f, 2.0f);
        g.setColour(station::sheen(0.07f));
        g.fillRect(plateArea.getX() + 42.0f, 148.0f, plateArea.getWidth() - 84.0f, 1.0f);
        for (const float x : {plateArea.getX() + 16.0f, plateArea.getRight() - 16.0f})
            for (const float y : {plateArea.getY() + 16.0f, plateArea.getBottom() - 16.0f}) station::paintScrew(g, x, y);
    }
    {   // the line between Glide and Fall above and the vibrato below
        juce::Path rule, dashes;
        rule.startNewSubPath(60.0f, 357.0f);
        rule.lineTo(280.0f, 357.0f);
        const std::array<float, 2> lengths{2.0f, 5.0f};
        juce::PathStrokeType(1.4f).createDashedStroke(dashes, rule, lengths.data(), 2);
        g.setColour(station::mixed(lineStrong, station::plate(), 0.2f));
        g.fillPath(dashes);
    }

    station::paintReadout(g, readout, 9.0f);
    station::paintReadout(g, echoScreen, 8.0f);
    station::paintDisplay(g, display, light(), light(), [&] {
        station::paintReadout(g, dialScreen, 9.0f);
        g.setColour(light().withAlpha(0.5f));
        g.fillRect(dialLeft, dialLine - 0.5f, dialRight - dialLeft, 1.0f);
        for (int note = dialLow; note <= dialHigh; ++note) {
            const bool c = note % 12 == 0;
            g.setColour(light().withAlpha(c ? 0.9f : 0.4f));
            g.fillRect(dialX(note) - (c ? 0.8f : 0.5f), dialLine - (c ? 18.0f : 8.0f), c ? 1.6f : 1.0f, c ? 18.0f : 8.0f);
        }
        g.setColour(dim().withAlpha(0.8f));
        for (const double hz : {100.0, 200.0, 500.0, 1000.0, 2000.0}) g.fillRect(dialX(pitchOf(hz)) - 0.5f, dialLine, 1.0f, 8.0f);
    });
}

// ---- What moves with the knobs, in board coordinates ------------------------------------------------------------------
// The phrase as a line across the plot, a point every two pixels.
inline juce::Path tracePath(const Settings& s) {
    const auto scale = scaleFor(s);
    const double end = endOf(s);
    juce::Path line;
    bool begun = false;
    for (float x = timeToX(phrase::start); ; x += 2.0f) {
        const double t = std::min(end, static_cast<double>(x - plot.getX()) / plot.getWidth() * phrase::length);
        const juce::Point<float> at(timeToX(t), pitchToY(scale, pitchAt(s, t)));
        if (begun) line.lineTo(at); else line.startNewSubPath(at);
        begun = true;
        if (t >= end) break;
    }
    return line;
}
// The line's brightness along the phrase: it follows Attack and Release.
inline juce::ColourGradient traceLight(const Settings& s, juce::Colour colour, float strength) {
    const float from = timeToX(phrase::start), to = juce::jmax(from + 1.0f, timeToX(endOf(s)));
    juce::ColourGradient fade(colour.withAlpha(0.0f), from, 0.0f, colour.withAlpha(strength * static_cast<float>(levelAt(s, endOf(s)))), to, 0.0f, false);
    const auto stop = [&](double t) {
        const double place = (timeToX(t) - from) / (to - from);
        if (place > 0.0 && place < 1.0) fade.addColour(place, colour.withAlpha(strength * static_cast<float>(levelAt(s, t))));
    };
    stop(phrase::start + s.attack * 0.001);
    stop(phrase::letGo);
    return fade;
}
inline void paintTrace(juce::Graphics& g, const Settings& s) {
    const auto scale = scaleFor(s);
    const float apart = plot.getHeight() / static_cast<float>(scale.high - scale.low);
    for (int note = scale.low; note <= scale.high; ++note) {
        const bool strong = named(scale, note);
        if (!strong && apart < 8.0f) continue;
        g.setColour(light().withAlpha(strong ? 0.18f : 0.06f));
        g.fillRect(plot.getX(), pitchToY(scale, note) - 0.5f, plot.getWidth(), 1.0f);
    }
    g.setColour(light().withAlpha(0.08f));
    for (int half = 0; half <= 6; ++half) g.fillRect(timeToX(0.5 * half) - 0.5f, plot.getY(), 1.0f, plot.getHeight());

    juce::Graphics::ScopedSaveState state(g);
    g.reduceClipRegion(plot.expanded(1.0f).getSmallestIntegerContainer());
    // The guide marks: where the first note falls from, and the two notes.
    const float begins = timeToX(phrase::start), slurs = timeToX(phrase::slur), ends = timeToX(phrase::letGo);
    const auto dashed = [&](float from, float to, float y) {
        juce::Path rule, dashes;
        rule.startNewSubPath(from, y);
        rule.lineTo(to, y);
        const std::array<float, 2> lengths{4.0f, 5.0f};
        juce::PathStrokeType(1.0f).createDashedStroke(dashes, rule, lengths.data(), 2);
        g.setColour(amber().withAlpha(0.55f));
        g.fillPath(dashes);
    };
    dashed(begins, slurs, pitchToY(scale, phrase::first));
    dashed(slurs, ends, pitchToY(scale, phrase::second));
    if (s.fall > 0.0) {
        g.setColour(amber().withAlpha(0.8f));
        g.fillRect(begins - 0.75f, pitchToY(scale, phrase::first + s.fall), 1.5f, pitchToY(scale, phrase::first) - pitchToY(scale, phrase::first + s.fall));
    }

    const auto line = tracePath(s);
    const auto stroke = juce::PathStrokeType(2.6f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded);
    // Space: the first repeat of each side, behind the line and as much fainter as Space says.
    for (const double late : {whistler::echoLeft, whistler::echoRight}) {
        if (s.space <= 0.0) break;
        juce::Graphics::ScopedSaveState shifted(g);
        g.addTransform(juce::AffineTransform::translation(plot.getWidth() * static_cast<float>(late / phrase::length), 0.0f));
        g.setGradientFill(traceLight(s, light(), 0.55f * static_cast<float>(s.space)));
        g.strokePath(line, juce::PathStrokeType(2.0f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
    }
    // Static: a fuzz round the line. The same specks every time, more of them and further out as Static rises.
    if (s.noise > 0.0) {
        std::uint32_t seed = 0x51a71cu;
        const auto next = [&seed] { seed = seed * 1664525u + 1013904223u; return static_cast<float>(seed >> 8) / 16777216.0f; };
        const int specks = juce::roundToInt(320.0 * s.noise);
        const double end = endOf(s);
        for (int i = 0; i < specks; ++i) {
            const double t = phrase::start + (end - phrase::start) * next();
            const float out = (next() + next() - 1.0f) * (5.0f + 16.0f * static_cast<float>(s.noise)), size = 0.9f + 1.3f * next();
            g.setColour(figures().withAlpha(0.6f * static_cast<float>(levelAt(s, t))));
            g.fillEllipse(juce::Rectangle<float>(size, size).withCentre({timeToX(t), pitchToY(scale, pitchAt(s, t)) + out}));
        }
    }
    station::glow(g, line, juce::FillType(traceLight(s, light(), 1.0f)), 0.06f, 14.0f);
    g.setGradientFill(traceLight(s, station::mixed(light(), juce::Colours::white, 0.3f), 1.0f));
    g.strokePath(line, stroke);
}
// Colour, small, in the corner of the glass: a cycle and a half of the tone as it is folded.
inline void paintWave(juce::Graphics& g, double colour) {
    juce::Path wave;
    constexpr int steps = 56;
    for (int i = 0; i <= steps; ++i) {
        const float sine = std::sin(juce::MathConstants<float>::twoPi * 1.5f * static_cast<float>(i) / steps);
        const juce::Point<float> at(waveArea.getX() + waveArea.getWidth() * static_cast<float>(i) / steps,
                                    waveArea.getCentreY() - 0.5f * (waveArea.getHeight() - 2.0f) * whistler::tone(sine, static_cast<float>(colour)));
        if (i == 0) wave.startNewSubPath(at); else wave.lineTo(at);
    }
    g.setColour(figures());
    g.strokePath(wave, juce::PathStrokeType(1.6f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
}
// The echo screen: the note and its repeats, dying away.
inline void paintEcho(juce::Graphics& g, double space) {
    for (int i = 0; i < echoBars; ++i) {
        const float height = echoHeight * echoBar(echoLevel(space, i)), x = echoFirst + echoStep * static_cast<float>(i);
        g.setColour(light().withAlpha(0.14f));
        g.fillRoundedRectangle(x - 2.5f, echoFloor - 2.0f, 5.0f, 2.0f, 1.0f);
        if (height < 1.0f) continue;
        g.setColour(light().withAlpha(i == 0 ? 1.0f : 0.75f - 0.12f * static_cast<float>(i)));
        g.fillRoundedRectangle(x - 2.5f, echoFloor - height, 5.0f, height, 2.5f);
    }
}
// The needle: on the pitch that is sounding, vibrato and all; dim where it was left once the sound has gone.
inline float needleX(const Tuned& now) { return dialX(now.pitch + now.vibrato); }
inline void paintNeedle(juce::Graphics& g, const Tuned& now) {
    const float x = needleX(now);
    if (now.sounding) {
        g.setColour(amber().withAlpha(0.14f));
        g.fillRect(x - 7.0f, needleTop, 14.0f, needleBottom - needleTop);
    }
    g.setColour(amber().withAlpha(now.sounding ? 1.0f : 0.3f));
    g.fillRect(x - 1.25f, needleTop, 2.5f, needleBottom - needleTop);
}

// ---- The knobs ----------------------------------------------------------------------------------------------------------
// The metal knob of every face, with its name on up to two lines. Each slider says how much of its height its name has
// ("nameShare"), and has a blank "caption" so that the shared look writes nothing of its own.
class KnobLook final : public station::KnobLook {
public:
    float scale{1.0f};   // the board's
    void drawRotarySlider(juce::Graphics& g, int x, int y, int width, int height, float position, float from, float to, juce::Slider& slider) override {
        const float name = static_cast<float>(height) * static_cast<float>(slider.getProperties().getWithDefault("nameShare", 0.2));
        const float dial = static_cast<float>(height) - name;
        // The shared look keeps the foot of what it is given for a name: hand it the dial and that much more.
        station::KnobLook::drawRotarySlider(g, x, y, width, juce::roundToInt(juce::jmax(dial / 0.83f, dial + 14.0f)), position, from, to, slider);
        const auto font = knobNameFont(scale);
        const auto lines = nameLines(station::capitals(slider.getName()), static_cast<float>(width), scale);
        const float step = font.getHeight() * 1.02f;
        float top = static_cast<float>(y) + dial + name - step * static_cast<float>(lines.size());
        g.setColour(slider.isEnabled() ? ui::colours::text : ui::colours::textFaint);
        for (const auto& line : lines) {
            g.setFont(fittedNameFont(line, static_cast<float>(width), scale));
            g.drawText(line, juce::Rectangle<float>(static_cast<float>(x) - 8.0f, top, static_cast<float>(width) + 16.0f, step), juce::Justification::centred, false);
            top += step;
        }
    }
};

} // namespace alien::stock::listeningpost
