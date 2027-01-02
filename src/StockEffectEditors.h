#pragma once
// Custom-styled editor panels for the stock effects. Controls are bound to the
// effects' host parameters, so dragging, typing a value, double-clicking to reset
// and (soon) automation all go through the same parameters the audio thread reads.
#include "StockEffects.h"
#include "BlurryEvidenceSkin.h"
#include "ErraticFlightSkin.h"
#include "GoldenRecordSkin.h"
#include "FirstContactSkin.h"
#include "HollowMoonSkin.h"
#include "MissingTimeSkin.h"
#include "SaucerBayChorusSkin.h"
#include "NightWatchSkin.h"
#include "RoswellBenchSkin.h"
#include "TimberlineSkin.h"
#include "CryptidCamSkin.h"
#include "DrawnFace.h"
#include "SignalReturnSkin.h"
#include "ChamberSkin.h"
#include "LandingLockSkin.h"
#include "MothershipPaSkin.h"
#include "MeteorShowerSkin.h"
#include "CraterForgeSkin.h"
#include "RadioSweepSkin.h"
#include "OrbitDeckSkin.h"
#include "WideArraySkin.h"
#include "UmbilicalSkin.h"
#include "ReactorCoreSkin.h"
#include "DopplerSkin.h"
#include "ImpactSkin.h"
#include "WhisperTrapSkin.h"
#include "ThreeMoonsSkin.h"
#include "TreeLineSkin.h"
#include "TractorSweepSkin.h"
#include "JetWakeSkin.h"
#include "PhaseRingsSkin.h"
#include "SaucerBaySkin.h"
#include "ListeningPostSkin.h"
#include "SilencersSkin.h"
#include "SixEquj5Skin.h"
#include "StudioTheme.h"
#include <juce_gui_basics/juce_gui_basics.h>

namespace alien::stock {

using Attachments = juce::AudioProcessorValueTreeState;

// A captioned rotary knob bound to one parameter.
class Knob final : public juce::Component {
public:
    Knob(Effect& effect, const char* parameterId, const juce::String& captionText, juce::Colour accent)
        : caption(captionText) {
        slider.setSliderStyle(juce::Slider::RotaryHorizontalVerticalDrag);
        slider.setTextBoxStyle(juce::Slider::TextBoxBelow, false, 82, 18);
        slider.setRotaryParameters(juce::MathConstants<float>::pi * 1.25f, juce::MathConstants<float>::pi * 2.75f, true);
        slider.setColour(juce::Slider::rotarySliderFillColourId, accent);
        slider.setName(captionText);
        addAndMakeVisible(slider);
        attachment = std::make_unique<Attachments::SliderAttachment>(effect.parameters, parameterId, slider);
        bound = effect.parameters.getParameter(parameterId);
        slider.setDoubleClickReturnValue(true, bound->convertFrom0to1(bound->getDefaultValue()));
        slider.setTitle(bound->getName(64)); // the full name, for screen readers and tooltips
        slider.setTooltip(bound->getName(64) + ": double-click to reset");
    }
    juce::Slider slider;
    juce::RangedAudioParameter& parameter() const noexcept { return *bound; }
    // Host automation changes the parameter without telling the attachment; show it without
    // sending it back to the host as an edit. A knob being dragged already shows its value.
    void refresh() {
        if (!slider.isMouseButtonDown()) slider.setValue(plainValue(*bound), juce::dontSendNotification);
    }
    void setEnabledLook(bool on) { slider.setEnabled(on); }
    // For a Field Station face: `look` draws the whole control, its name included. The owner clears the knobs first.
    void wear(juce::LookAndFeel& look) { captionHeight = 0; slider.setLookAndFeel(&look); }
    void paint(juce::Graphics& g) override {
        if (captionHeight > 0) ui::drawCaption(g, caption, getLocalBounds().removeFromTop(14), slider.isEnabled() ? ui::colours::textDim : ui::colours::textFaint,
                        juce::Justification::centred);
    }
    void resized() override { slider.setBounds(getLocalBounds().withTrimmedTop(captionHeight)); }
private:
    int captionHeight{14};
    juce::String caption;
    juce::RangedAudioParameter* bound{};
    std::unique_ptr<Attachments::SliderAttachment> attachment;
};

// Shared frame: title bar, content area, and a 30 Hz tick for live displays.
class EffectEditor : public juce::AudioProcessorEditor, protected juce::Timer {
public:
    static constexpr int headerHeight = 46, margin = 18;
    EffectEditor(Effect& e, juce::Colour accentColour, int width, int height)
        : juce::AudioProcessorEditor(e), effect(e), accent(accentColour), desiredWidth(width), desiredHeight(height) {}
    ~EffectEditor() override {
        stopTimer();
        processor.editorBeingDeleted(this);   // or the processor keeps a dead editor and never makes another
    }
    void paint(juce::Graphics& g) override {
        using namespace ui::colours;
        g.fillAll(surface);
        auto bar = getLocalBounds().removeFromTop(headerHeight).toFloat();
        g.setColour(raised);
        g.fillRect(bar);
        g.setColour(line);
        g.fillRect(bar.removeFromBottom(1.0f));
        g.setColour(accent);
        g.fillRoundedRectangle(juce::Rectangle<float>(margin, 14.0f, 4.0f, 18.0f), 2.0f);
        g.setColour(text);
        g.setFont(ui::font(16.0f, true));
        g.drawText(effect.getName(), juce::Rectangle<int>(margin + 12, 0, 300, headerHeight), juce::Justification::centredLeft);
        ui::drawCaption(g, headerNote, getLocalBounds().removeFromTop(headerHeight).reduced(margin, 0), textFaint,
                        juce::Justification::centredRight);
    }
    juce::Rectangle<int> content() const { return getLocalBounds().withTrimmedTop(headerHeight).reduced(margin); }
    juce::String headerNote{"Stock effect"};   // the small caption at the right of the header
    std::size_t knobCount() const noexcept { return knobs.size(); }
    Knob& knob(std::size_t i) { return *knobs[i]; }
    // Message thread, 30 times a second: catch the controls up with host automation, then
    // update the live displays.
    void refreshFromParameters() {
        for (auto& k : knobs) k->refresh();
        for (auto& follow : followers) follow();
        tick();
    }
protected:
    // Each editor calls this last, once its children exist, so the first layout sees them.
    void finishSetup() { setSize(desiredWidth, desiredHeight); startTimerHz(30); }
    Knob& addKnob(const char* id, const juce::String& caption) {
        knobs.push_back(std::make_unique<Knob>(effect, id, caption, accent));
        addAndMakeVisible(*knobs.back());
        return *knobs.back();
    }
    // Lay knobs out in a row inside `area`, each cell a fixed width.
    void layoutKnobs(juce::Rectangle<int> area, std::size_t first, std::size_t count, int cell = 92) {
        for (std::size_t i = 0; i < count && first + i < knobs.size(); ++i)
            knobs[first + i]->setBounds(area.removeFromLeft(cell).reduced(4, 0));
    }
    // Menus and switches bound by an attachment, which also misses silent host automation.
    void follow(juce::ComboBox& box, const char* id) {
        auto* p = effect.parameters.getParameter(id);
        followers.push_back([&box, p] { box.setSelectedItemIndex(juce::roundToInt(plainValue(*p)), juce::dontSendNotification); });
    }
    void follow(juce::Button& button, const char* id) {
        auto* p = effect.parameters.getParameter(id);
        followers.push_back([&button, p] { button.setToggleState(plainValue(*p) >= 0.5, juce::dontSendNotification); });
    }
    void timerCallback() override { refreshFromParameters(); }
    virtual void tick() {}
    Effect& effect;
    juce::Colour accent;
    int desiredWidth, desiredHeight;
    std::vector<std::unique_ptr<Knob>> knobs;
    std::vector<std::function<void()>> followers;
};

// What every Field Station window shares: one board scaled as a piece, the metal knobs, the still picture and
// following the theme. `lampColour` is the face's own colour in the current theme.
class StationEditor : public EffectEditor {
public:
    ~StationEditor() override { stopTimer(); knobs.clear(); }   // they wear knobLook, which goes before the base class does
protected:
    using Lamp = juce::Colour (*)();
    StationEditor(Effect& e, Lamp lampColour) : StationEditor(e, lampColour, station::Board::sizeFor(station::Board::scaleFor(station::Board::screenArea()))) {}
    void addStationKnob(const char* id, const juce::String& name) { addKnob(id, name).wear(knobLook); }
    // Puts a knob on the board; `value` is the height of the number under it.
    void placeKnob(std::size_t i, float x, float y, float w, float h, float value) {
        knobs[i]->slider.setTextBoxStyle(juce::Slider::TextBoxBelow, false, juce::roundToInt(w * board.scale), juce::jmax(14, juce::roundToInt(value * board.scale)));
        knobs[i]->setBounds(board.place(x, y, w, h));
    }
    void redraw(juce::Rectangle<float> r) { repaint(board.place(r.getX(), r.getY(), r.getWidth(), r.getHeight()).expanded(1)); }
    // The colour of one knob's ring and value; a face with several groups of knobs gives each its own.
    virtual juce::Colour knobColour(std::size_t) const { return lamp(); }
    // Each tick: the theme may have changed while the window was open.
    void followTheme() {
        bool changed = accent != lamp();
        accent = lamp();
        for (std::size_t i = 0; i < knobs.size(); ++i) {
            auto& slider = knobs[i]->slider;
            if (slider.findColour(juce::Slider::rotarySliderFillColourId) == knobColour(i)) continue;
            slider.setColour(juce::Slider::rotarySliderFillColourId, knobColour(i));
            slider.sendLookAndFeelChange();   // the value under it takes the new colour too
            changed = true;
        }
        if (changed) repaint();
    }
    // Quick up, slow down, and exactly on target in the end so a still meter stops repainting.
    static double settle(double shown, double target) {
        const double next = shown + (target - shown) * (target > shown ? 0.5 : 0.15);
        return std::abs(next - target) < 0.002 ? target : next;
    }
    static constexpr int patience = 10;   // ticks without sound before meters fall: a third of a second, longer than any audio block
    station::KnobLook knobLook;
    station::Picture picture;
    station::Board board;
private:
    StationEditor(Effect& e, Lamp lampColour, juce::Point<int> size) : EffectEditor(e, lampColour(), size.x, size.y), lamp(lampColour) { setOpaque(true); }
    Lamp lamp;
};

// ---- Equaliser -------------------------------------------------------------------

namespace eqmap {
inline constexpr double lowestHz = 20.0, highestHz = 20000.0, rangeDb = 18.0;
inline float frequencyToX(double hz, float width) {
    return width * static_cast<float>(std::log(std::clamp(hz, lowestHz, highestHz) / lowestHz) / std::log(highestHz / lowestHz));
}
inline double xToFrequency(float x, float width) {
    return lowestHz * std::pow(highestHz / lowestHz, std::clamp(static_cast<double>(x / width), 0.0, 1.0));
}
inline float gainToY(double db, float height) { return height * static_cast<float>(0.5 - std::clamp(db, -rangeDb, rangeDb) / (2.0 * rangeDb)); }
inline double yToGain(float y, float height) { return std::clamp((0.5 - static_cast<double>(y / height)) * 2.0 * rangeDb, -rangeDb, rangeDb); }
} // namespace eqmap

// Response curve with a draggable handle per band: drag to set frequency and gain,
// wheel to change the width (Q) of a bell, double-click to flatten a band.
class EqCurve : public juce::Component {
public:
    explicit EqCurve(EqEffect& e) : eqEffect(e) {
        static const std::array<std::array<const char*, 3>, 4> ids{{
            {eq::lowFreq, eq::lowGain, nullptr}, {eq::m1Freq, eq::m1Gain, eq::m1Q},
            {eq::m2Freq, eq::m2Gain, eq::m2Q}, {eq::highFreq, eq::highGain, nullptr}}};
        for (std::size_t b = 0; b < 4; ++b) {
            frequency[b] = eqEffect.parameters.getParameter(ids[b][0]);
            gain[b] = eqEffect.parameters.getParameter(ids[b][1]);
            quality[b] = ids[b][2] ? eqEffect.parameters.getParameter(ids[b][2]) : nullptr;
        }
    }
    static juce::Colour bandColour(int band) {
        static const std::array<juce::Colour, 4> c{juce::Colour(0xffff6f9f), juce::Colour(0xffffb547), juce::Colour(0xff4fe0b6), juce::Colour(0xff5aa9ff)};
        return c[static_cast<std::size_t>(band)];
    }
    // Total response of the four bands at one frequency, in dB.
    double responseDb(double hz) const {
        const auto s = eqEffect.settings();
        const double rate = eqEffect.currentSampleRate();
        double total = 0;
        for (int b = 0; b < dsp::ParametricEq::bandCount; ++b) {
            const auto& band = s.band[static_cast<std::size_t>(b)];
            total += dsp::biquadMagnitudeDb(dsp::designBiquad(dsp::ParametricEq::kinds[static_cast<std::size_t>(b)], band.frequency, band.gainDb, band.q, rate), hz, rate);
        }
        return total;
    }
    juce::Point<float> handlePosition(int band) const {
        const auto s = eqEffect.settings();
        const auto& b = s.band[static_cast<std::size_t>(band)];
        const auto area = plot();
        return {area.getX() + eqmap::frequencyToX(b.frequency, area.getWidth()), area.getY() + eqmap::gainToY(b.gainDb, area.getHeight())};
    }
    // Where the graph is inside this component; a face can leave room round it for its scales.
    virtual juce::Rectangle<float> plot() const { return getLocalBounds().toFloat(); }
    juce::String frequencyText(int band) const { return frequency[static_cast<std::size_t>(band)]->getCurrentValueAsText(); }
    float plotWidth() const { return static_cast<float>(getWidth()); }
    float plotHeight() const { return static_cast<float>(getHeight()); }

    void paint(juce::Graphics& g) override {
        using namespace ui::colours;
        const auto area = getLocalBounds().toFloat();
        g.setColour(inset);
        g.fillRoundedRectangle(area, 6.0f);
        g.setFont(ui::monoFont(10.0f));
        for (double hz : {50.0, 100.0, 200.0, 500.0, 1000.0, 2000.0, 5000.0, 10000.0}) {
            const float x = eqmap::frequencyToX(hz, plotWidth());
            g.setColour(line);
            g.drawVerticalLine(juce::roundToInt(x), 0.0f, plotHeight());
            g.setColour(textFaint);
            g.drawText(hz >= 1000.0 ? juce::String(static_cast<int>(hz / 1000.0)) + "k" : juce::String(static_cast<int>(hz)),
                       juce::Rectangle<float>(x + 3.0f, plotHeight() - 14.0f, 40.0f, 12.0f), juce::Justification::left);
        }
        for (double db : {-12.0, -6.0, 0.0, 6.0, 12.0}) {
            const float y = eqmap::gainToY(db, plotHeight());
            g.setColour(db == 0.0 ? lineStrong : line);
            g.drawHorizontalLine(juce::roundToInt(y), 0.0f, plotWidth());
            g.setColour(textFaint);
            g.drawText((db > 0 ? "+" : "") + juce::String(static_cast<int>(db)), juce::Rectangle<float>(3.0f, y - 12.0f, 28.0f, 12.0f), juce::Justification::left);
        }
        const auto curve = responsePath();
        const float zero = eqmap::gainToY(0.0, plotHeight());
        juce::Path fill(curve);
        fill.lineTo(plotWidth(), zero); fill.lineTo(0.0f, zero); fill.closeSubPath();
        g.setColour(accent.withAlpha(0.14f));
        g.fillPath(fill);
        g.setColour(accent);
        g.strokePath(curve, juce::PathStrokeType(2.0f, juce::PathStrokeType::curved));
        for (int b = 0; b < 4; ++b) {
            const auto p = handlePosition(b);
            g.setColour(juce::Colours::black.withAlpha(0.5f));
            g.fillEllipse(juce::Rectangle<float>(16.0f, 16.0f).withCentre(p.translated(0.0f, 1.0f)));
            g.setColour(bandColour(b).withMultipliedBrightness(b == dragged ? 1.3f : 1.0f));
            g.fillEllipse(juce::Rectangle<float>(14.0f, 14.0f).withCentre(p));
            g.setColour(surface);
            g.setFont(ui::font(9.5f, true));
            g.drawText(juce::String(b + 1), juce::Rectangle<float>(14.0f, 14.0f).withCentre(p), juce::Justification::centred);
        }
    }
    void mouseDown(const juce::MouseEvent& e) override {
        dragged = -1;
        float best = 14.0f;
        for (int b = 0; b < 4; ++b) {
            const float d = handlePosition(b).getDistanceFrom(e.position);
            if (d < best) { best = d; dragged = b; }
        }
        if (dragged >= 0) { begin(frequency[static_cast<std::size_t>(dragged)]); begin(gain[static_cast<std::size_t>(dragged)]); }
        repaint();
    }
    // Moves one band to a frequency and gain (what dragging its handle does).
    void moveBand(int band, double hz, double db) {
        set(frequency[static_cast<std::size_t>(band)], hz);
        set(gain[static_cast<std::size_t>(band)], db);
        repaint();
    }
    void mouseDrag(const juce::MouseEvent& e) override {
        if (dragged < 0) return;
        const auto area = plot();
        moveBand(dragged, eqmap::xToFrequency(e.position.x - area.getX(), area.getWidth()), eqmap::yToGain(e.position.y - area.getY(), area.getHeight()));
    }
    void mouseUp(const juce::MouseEvent&) override {
        if (dragged >= 0) { end(frequency[static_cast<std::size_t>(dragged)]); end(gain[static_cast<std::size_t>(dragged)]); }
        dragged = -1;
        repaint();
    }
    void mouseDoubleClick(const juce::MouseEvent& e) override {
        for (int b = 0; b < 4; ++b)
            if (handlePosition(b).getDistanceFrom(e.position) < 14.0f) {
                auto* g = gain[static_cast<std::size_t>(b)];
                g->beginChangeGesture(); g->setValueNotifyingHost(g->getDefaultValue()); g->endChangeGesture();
            }
    }
    void mouseWheelMove(const juce::MouseEvent& e, const juce::MouseWheelDetails& wheel) override {
        if (!ui::wheelMovesControls) { juce::Component::mouseWheelMove(e, wheel); return; }
        for (int b = 0; b < 4; ++b) {
            auto* q = quality[static_cast<std::size_t>(b)];
            if (q && handlePosition(b).getDistanceFrom(e.position) < 18.0f) {
                q->beginChangeGesture();
                q->setValueNotifyingHost(std::clamp(q->getValue() + wheel.deltaY * 0.15f, 0.0f, 1.0f));
                q->endChangeGesture();
                return;
            }
        }
    }
protected:
    // The response over the plot, a point every other pixel.
    juce::Path responsePath() const {
        const auto area = plot();
        juce::Path curve;
        for (int x = 0; static_cast<float>(x) <= area.getWidth(); x += 2) {
            const juce::Point<float> at(area.getX() + static_cast<float>(x),
                                        area.getY() + eqmap::gainToY(responseDb(eqmap::xToFrequency(static_cast<float>(x), area.getWidth())), area.getHeight()));
            if (x == 0) curve.startNewSubPath(at); else curve.lineTo(at);
        }
        return curve;
    }
    int draggedBand() const noexcept { return dragged; }   // -1: none
    EqEffect& eqEffect;
private:
    static void begin(juce::RangedAudioParameter* p) { if (p) p->beginChangeGesture(); }
    static void end(juce::RangedAudioParameter* p) { if (p) p->endChangeGesture(); }
    static void set(juce::RangedAudioParameter* p, double value) {
        if (p) p->setValueNotifyingHost(p->convertTo0to1(static_cast<float>(value)));
    }
    std::array<juce::RangedAudioParameter*, 4> frequency{}, gain{}, quality{};
    int dragged{-1};
    juce::Colour accent{ui::colours::accent};
};

class EqEditor final : public EffectEditor {
public:
    EqCurve& response() { return curve; }
    explicit EqEditor(EqEffect& e) : EffectEditor(e, ui::colours::accent, 700, 450), curve(e) {
        addAndMakeVisible(curve);
        for (auto [id, name] : std::initializer_list<std::pair<const char*, const char*>>{
                 {eq::lowFreq, "Freq"}, {eq::lowGain, "Gain"},
                 {eq::m1Freq, "Freq"}, {eq::m1Gain, "Gain"}, {eq::m1Q, "Q"},
                 {eq::m2Freq, "Freq"}, {eq::m2Gain, "Gain"}, {eq::m2Q, "Q"},
                 {eq::highFreq, "Freq"}, {eq::highGain, "Gain"}, {eq::output, "Level"}})
            addKnob(id, name);
        finishSetup();
    }
    void resized() override {
        auto area = content();
        curve.setBounds(area.removeFromTop(210));
        area.removeFromTop(10);
        auto headings = area.removeFromTop(18);
        const int cell = area.getWidth() / 11;
        layoutKnobs(area, 0, 11, cell);
        struct Group { int first, count; const char* title; };
        groups.clear();
        for (auto g : {Group{0, 2, "1  Low shelf"}, Group{2, 3, "2  Low mid"}, Group{5, 3, "3  High mid"}, Group{8, 2, "4  High shelf"}, Group{10, 1, "Output"}})
            groups.push_back({headings.withX(area.getX() + g.first * cell).withWidth(g.count * cell).reduced(4, 0), g.title, g.first});
    }
    void paint(juce::Graphics& g) override {
        EffectEditor::paint(g);
        for (const auto& group : groups) {
            const auto colour = group.first < 10 ? EqCurve::bandColour(group.first < 2 ? 0 : group.first < 5 ? 1 : group.first < 8 ? 2 : 3) : ui::colours::textDim;
            ui::drawCaption(g, group.title, group.area, colour);
            g.setColour(colour.withAlpha(0.5f));
            g.fillRect(group.area.withTop(group.area.getBottom() - 1).toFloat());
        }
    }
    void tick() override {
        const auto s = static_cast<EqEffect&>(effect).settings();
        float hash = static_cast<float>(s.outputDb);
        for (const auto& b : s.band) hash = hash * 1.0001f + static_cast<float>(b.frequency * 0.001 + b.gainDb + b.q);
        if (hash != lastHash) { lastHash = hash; curve.repaint(); }
    }
private:
    struct Heading { juce::Rectangle<int> area; juce::String title; int first; };
    EqCurve curve;
    std::vector<Heading> groups;
    float lastHash{-1.0f};
};

// 6EQUJ5's screen: the same curve and handles, drawn over the printout.
class SignalCurve final : public EqCurve {
public:
    using EqCurve::EqCurve;
    void layOut(const station::Board& board) {
        scale = board.scale;
        const auto& r = sixequj5::glass;
        setBounds(board.place(r.getX(), r.getY(), r.getWidth(), r.getHeight()));
    }
    juce::Rectangle<float> plot() const override { return (sixequj5::plot * scale).translated(static_cast<float>(-getX()), static_cast<float>(-getY())); }
    void paint(juce::Graphics& g) override {
        const auto settings = eqEffect.settings();
        sixequj5::Live live;
        live.area = plot();
        live.scale = scale;
        live.response = responsePath();
        for (int b = 0; b < 4; ++b) live.handles[static_cast<std::size_t>(b)] = handlePosition(b);
        live.signal = sixequj5::signalIn(settings);
        live.held = draggedBand();
        if (live.held >= 0) {
            const auto& band = settings.band[static_cast<std::size_t>(live.held)];
            live.heldHz = frequencyText(live.held);
            live.heldDb = (band.gainDb >= 0.05 ? "+" : "") + station::decibels(band.gainDb, 1) + " dB";
        }
        sixequj5::paintLive(g, getLocalBounds().toFloat(), live, eqmap::frequencyToX, eqmap::gainToY);
    }
private:
    float scale{1.0f};
};

// The EQ's Field Station face (SixEquj5Skin.h): 6EQUJ5 is circled under the band that boosts most.
class SixEquj5Editor final : public StationEditor {
public:
    explicit SixEquj5Editor(EqEffect& e) : StationEditor(e, [] { return ui::colours::accent; }), curve(e) {
        addAndMakeVisible(curve);
        for (auto [id, name] : std::initializer_list<std::pair<const char*, const char*>>{
                 {eq::lowFreq, "Freq"}, {eq::lowGain, "Gain"},
                 {eq::m1Freq, "Freq"}, {eq::m1Gain, "Gain"}, {eq::m1Q, "Q"},
                 {eq::m2Freq, "Freq"}, {eq::m2Gain, "Gain"}, {eq::m2Q, "Q"},
                 {eq::highFreq, "Freq"}, {eq::highGain, "Gain"}, {eq::output, "Level"}})
            addStationKnob(id, name);
        followSettings();
        finishSetup();
        followTheme();   // each band's knobs start in its colour
    }
    void paint(juce::Graphics& g) override {
        picture.draw(g, getLocalBounds(), board, [this](juce::Graphics& still) { sixequj5::paintStill(still, effect.getName(), eqmap::frequencyToX, eqmap::gainToY); });
        sixequj5::paintWords(g, board, marked, marked.band >= 0 ? curve.frequencyText(marked.band) : juce::String());
    }
    void resized() override {
        board = station::Board::fit(getLocalBounds());
        curve.layOut(board);
        for (std::size_t group = 0; group < sixequj5::groups.size(); ++group)
            for (int k = 0; k < sixequj5::groups[group].count; ++k) {
                const int index = sixequj5::groups[group].first + k;
                placeKnob(static_cast<std::size_t>(index), sixequj5::knobX(index, static_cast<int>(group)) + 2.0f, 512.0f, sixequj5::cell - 4.0f, 122.0f, 18.0f);
            }
    }
    void tick() override { followSettings(); followTheme(); }
    SignalCurve& response() { return curve; }
    sixequj5::Signal signal() const noexcept { return marked; }
private:
    juce::Colour knobColour(std::size_t index) const override {
        for (std::size_t group = 0; group + 1 < sixequj5::groups.size(); ++group)
            if (static_cast<int>(index) < sixequj5::groups[group + 1].first) return sixequj5::bandColour(static_cast<int>(group));
        return ui::colours::textDim;   // the output level belongs to no band
    }
    void followSettings() {
        auto& equaliser = static_cast<EqEffect&>(effect);
        const auto s = equaliser.settings();
        std::array<double, 13> now{equaliser.currentSampleRate()};
        for (std::size_t b = 0; b < s.band.size(); ++b) { now[3 * b + 1] = s.band[b].frequency; now[3 * b + 2] = s.band[b].gainDb; now[3 * b + 3] = s.band[b].q; }
        if (now == drawn) return;
        drawn = now;
        marked = sixequj5::signalIn(s);
        curve.repaint();
        redraw(sixequj5::topGain);
        redraw({40.0f, 660.0f, 520.0f, 36.0f});
    }
    SignalCurve curve;
    sixequj5::Signal marked;
    std::array<double, 13> drawn{};   // what the curve was last drawn for
};

// ---- Dynamics ----------------------------------------------------------------------

// Vertical gain-reduction bar (0 at the top, down to `range` dB).
class ReductionMeter final : public juce::Component {
public:
    explicit ReductionMeter(double rangeDb) : range(rangeDb) {}
    void setReduction(double db) {
        const double target = std::clamp(db, 0.0, range);
        shown = target > shown ? target : shown * 0.85 + target * 0.15;
        if (std::abs(shown - painted) > 0.02) { painted = shown; repaint(); }
    }
    void paint(juce::Graphics& g) override {
        using namespace ui::colours;
        auto r = getLocalBounds().toFloat();
        ui::drawCaption(g, "Reduction", r.removeFromTop(14.0f).toNearestInt(), textDim, juce::Justification::centred);
        auto readout = r.removeFromBottom(18.0f);
        g.setColour(inset);
        g.fillRoundedRectangle(r, 3.0f);
        const float fill = static_cast<float>(painted / range) * r.getHeight();
        g.setColour(warning);
        g.fillRoundedRectangle(r.reduced(3.0f).removeFromTop(std::max(0.0f, fill - 3.0f)), 2.0f);
        g.setColour(textDim);
        g.setFont(ui::monoFont(11.0f));
        g.drawText("-" + juce::String(painted, 1) + " dB", readout, juce::Justification::centred);
    }
private:
    double range, shown{}, painted{};
};

// Input level against output level for the current threshold, ratio, knee and make-up gain.
class TransferCurve final : public juce::Component {
public:
    explicit TransferCurve(CompressorEffect& e) : compressor(e) {}
    void paint(juce::Graphics& g) override {
        using namespace ui::colours;
        const auto area = getLocalBounds().toFloat();
        g.setColour(inset);
        g.fillRoundedRectangle(area, 6.0f);
        const auto s = compressor.settings();
        const auto toX = [&](double db) { return static_cast<float>((db + 60.0) / 60.0) * area.getWidth(); };
        const auto toY = [&](double db) { return area.getHeight() - static_cast<float>((std::clamp(db, -60.0, 0.0) + 60.0) / 60.0) * area.getHeight(); };
        g.setColour(line);
        for (double db = -48; db < 0; db += 12) { g.drawVerticalLine(juce::roundToInt(toX(db)), 0, area.getHeight()); g.drawHorizontalLine(juce::roundToInt(toY(db)), 0, area.getWidth()); }
        g.setColour(lineStrong);
        g.drawLine(toX(-60), toY(-60), toX(0), toY(0), 1.0f);               // 1:1
        g.setColour(textFaint);
        g.drawVerticalLine(juce::roundToInt(toX(s.thresholdDb)), 0, area.getHeight());
        juce::Path curve;
        for (int i = 0; i <= 120; ++i) {
            const double in = -60.0 + i * 0.5;
            const double out = in - dsp::compressorReductionDb(in, s.thresholdDb, s.ratio, s.kneeDb) + s.makeupDb;
            if (i == 0) curve.startNewSubPath(toX(in), toY(out)); else curve.lineTo(toX(in), toY(out));
        }
        g.setColour(accent);
        g.strokePath(curve, juce::PathStrokeType(2.0f));
        ui::drawCaption(g, "In -> out", getLocalBounds().reduced(8, 4).removeFromTop(14), textFaint);
    }
    juce::Colour accent{ui::colours::warning};
private:
    CompressorEffect& compressor;
};

class CompressorEditor final : public EffectEditor {
public:
    explicit CompressorEditor(CompressorEffect& e) : EffectEditor(e, ui::colours::warning, 640, 370), curve(e), meter(24.0) {
        addAndMakeVisible(curve); addAndMakeVisible(meter);
        for (auto [id, name] : std::initializer_list<std::pair<const char*, const char*>>{
                 {comp::threshold, "Threshold"}, {comp::ratio, "Ratio"}, {comp::attack, "Attack"}, {comp::release, "Release"},
                 {comp::knee, "Knee"}, {comp::makeup, "Make-up"}, {comp::mix, "Mix"}})
            addKnob(id, name);
        finishSetup();
    }
    void resized() override {
        auto area = content();
        auto left = area.removeFromLeft(210);
        curve.setBounds(left.removeFromTop(210));
        area.removeFromLeft(12);
        meter.setBounds(area.removeFromRight(70));
        area.removeFromRight(8);
        // knobs in two rows beside the curve
        auto top = area.removeFromTop(area.getHeight() / 2);
        layoutKnobs(top.withTrimmedBottom(6), 0, 4, top.getWidth() / 4);
        layoutKnobs(area.withTrimmedTop(6), 4, 3, area.getWidth() / 4);
    }
    void tick() override { meter.setReduction(static_cast<CompressorEffect&>(effect).gainReductionDb()); curve.repaint(); }
private:
    TransferCurve curve;
    ReductionMeter meter;
};

// The Silencers' screen: the compressor's curve, with a dot at the level going through now.
class SilencersCurve final : public juce::Component {
public:
    explicit SilencersCurve(CompressorEffect& e) : compressor(e) { setInterceptsMouseClicks(false, false); }
    void showLevels(double inDb, double outDb, bool audible) { in = inDb; out = outDb; dot = audible; }
    void paint(juce::Graphics& g) override {
        const float scale = static_cast<float>(getHeight()) / silencers::curveArea.getHeight();
        auto plot = getLocalBounds().toFloat().reduced(12.0f * scale);
        const auto labels = plot.removeFromBottom(16.0f * scale);
        const auto s = compressor.settings();
        const auto place = [&](double inputDb, double outputDb) {
            const auto part = [](double db) { return static_cast<float>((std::clamp(db, -60.0, 0.0) + 60.0) / 60.0); };
            return juce::Point<float>(plot.getX() + part(inputDb) * plot.getWidth(), plot.getBottom() - part(outputDb) * plot.getHeight());
        };
        const auto lit = silencers::warm(), ink = ui::colours::lcdText;
        g.setColour(ink.withMultipliedAlpha(0.12f));
        for (double db = -60; db <= 0; db += 12) {
            g.fillRect(place(db, 0).x, plot.getY(), 1.0f, plot.getHeight());
            g.fillRect(plot.getX(), place(0, db).y, plot.getWidth(), 1.0f);
        }
        const float dashes[]{3.0f, 4.0f};
        g.setColour(ink.withMultipliedAlpha(0.45f));
        g.drawDashedLine({place(-60, -60), place(0, 0)}, dashes, 2, 1.0f);               // 1:1
        g.setColour(lit.withMultipliedAlpha(0.6f));
        g.drawDashedLine({place(s.thresholdDb, 0), place(s.thresholdDb, -60)}, dashes, 2, 1.0f);
        juce::Path curve;
        for (int i = 0; i <= 120; ++i) {
            const double from = -60.0 + i * 0.5;
            const auto point = place(from, from - dsp::compressorReductionDb(from, s.thresholdDb, s.ratio, s.kneeDb) + s.makeupDb);
            if (i == 0) curve.startNewSubPath(point); else curve.lineTo(point);
        }
        station::glow(g, curve, lit, 0.05f, 14.0f * scale);
        g.setColour(lit);
        g.strokePath(curve, juce::PathStrokeType(juce::jmax(1.5f, 2.6f * scale), juce::PathStrokeType::curved));
        if (dot) {
            const auto spot = juce::Rectangle<float>(12.0f * scale, 12.0f * scale).withCentre(place(in, out));
            g.setColour(ink);
            g.fillEllipse(spot);
            g.setColour(lit);
            g.drawEllipse(spot, 2.5f * scale);
        }
        const float half = 22.0f * scale;
        const auto mark = juce::Rectangle<float>(2.0f * half, labels.getHeight())
                              .withCentre({juce::jlimit(labels.getX() + half, labels.getRight() - half, place(s.thresholdDb, 0).x), labels.getCentreY() + 3.0f * scale});
        station::write(g, station::decibels(s.thresholdDb, 0), mark, 14.0f * scale, lit, juce::Justification::centred, false, 0.02f);
        if (mark.getRight() < labels.getRight() - 36.0f * scale)
            station::write(g, "0 dB", labels.translated(0.0f, 3.0f * scale), 14.0f * scale, ink, juce::Justification::centredRight, false, 0.02f);
    }
private:
    CompressorEffect& compressor;
    double in{-60.0}, out{-60.0};
    bool dot{};
};

// The Compressor's Field Station face (SilencersSkin.h): the sunglasses show the level going in and out, the tie
// what is held back.
class SilencersEditor final : public StationEditor {
public:
    explicit SilencersEditor(CompressorEffect& e) : StationEditor(e, [] { return ui::colours::warning; }), curve(e), shownThreshold(e.settings().thresholdDb) {
        addAndMakeVisible(curve);
        for (auto [id, name] : std::initializer_list<std::pair<const char*, const char*>>{
                 {comp::threshold, "Threshold"}, {comp::ratio, "Ratio"}, {comp::attack, "Attack"}, {comp::release, "Release"},
                 {comp::knee, "Knee"}, {comp::makeup, "Make-up"}, {comp::mix, "Mix"}})
            addStationKnob(id, name);
        finishSetup();
    }
    void paint(juce::Graphics& g) override {
        picture.draw(g, getLocalBounds(), board, [this](juce::Graphics& still) { silencers::paintStill(still, effect.getName()); });
        silencers::paintLive(g, board, needles, heldBack, shownThreshold);
    }
    void resized() override {
        board = station::Board::fit(getLocalBounds());
        placeKnob(0, 35.0f, 160.0f, 118.0f, 168.0f, 22.0f); placeKnob(1, 153.0f, 160.0f, 118.0f, 168.0f, 22.0f);
        placeKnob(2, 35.0f, 422.0f, 118.0f, 168.0f, 22.0f); placeKnob(3, 153.0f, 422.0f, 118.0f, 168.0f, 22.0f);
        for (std::size_t i = 0; i < 3; ++i) placeKnob(4 + i, 917.0f + 87.0f * static_cast<float>(i), 140.0f, 87.0f, 126.0f, 18.0f);
        const auto& c = silencers::curveArea;
        curve.setBounds(board.place(c.getX(), c.getY(), c.getWidth(), c.getHeight()));
    }
    void tick() override {
        auto& compressor = static_cast<CompressorEffect&>(effect);
        if (const auto now = compressor.takeLevels(); now.fresh) {
            quietTicks = 0;
            wanted = {silencers::needleFor(now.input), silencers::needleFor(now.output)};
            wantedHeldBack = compressor.gainReductionDb();
        } else if (++quietTicks > patience) { wanted = {}; wantedHeldBack = 0.0; }
        const auto before = needles;
        const double heldBefore = heldBack, thresholdBefore = shownThreshold;
        for (std::size_t i = 0; i < needles.size(); ++i) needles[i] = static_cast<float>(settle(needles[i], wanted[i]));
        heldBack = settle(heldBack, wantedHeldBack);
        shownThreshold = compressor.settings().thresholdDb;
        if (before != needles) redraw({460.0f, 280.0f, 280.0f, 75.0f});
        if (heldBefore != heldBack) { redraw({570.0f, 478.0f, 60.0f, 154.0f}); redraw(silencers::heldBack); }
        if (thresholdBefore != shownThreshold) redraw({40.0f, 660.0f, 520.0f, 36.0f});
        curve.showLevels(silencers::needleDb(needles[0]), silencers::needleDb(needles[1]), needles[0] > 0.01f);
        curve.repaint();
        followTheme();
    }
    float needle(int side) const noexcept { return needles[static_cast<std::size_t>(side)]; }
    int litStripes() const noexcept { return silencers::litStripes(heldBack); }
private:
    SilencersCurve curve;
    std::array<float, 2> needles{}, wanted{};
    double heldBack{}, wantedHeldBack{}, shownThreshold{};
    int quietTicks{};
};

// ---- Gate ------------------------------------------------------------------------------

class GateEditor final : public EffectEditor {
public:
    explicit GateEditor(GateEffect& e) : EffectEditor(e, juce::Colour(0xff5fd3a6), 560, 300), meter(80.0) {
        addAndMakeVisible(meter);
        addKnob(gate::threshold, "Threshold"); addKnob(gate::range, "Range"); addKnob(gate::attack, "Attack");
        addKnob(gate::hold, "Hold"); addKnob(gate::release, "Release");
        finishSetup();
    }
    void resized() override {
        auto area = content();
        meter.setBounds(area.removeFromRight(80));
        area.removeFromRight(12);
        layoutKnobs(area.removeFromTop(150).withTrimmedTop(8), 0, 5, area.getWidth() / 5);
        noteArea = area.withTrimmedTop(10);
    }
    void paint(juce::Graphics& g) override {
        EffectEditor::paint(g);
        g.setColour(ui::colours::textFaint);
        g.setFont(ui::font(12.0f));
        g.drawFittedText("Opens at the threshold and closes a little below it after the hold time. Plugins > Sidechain... "
                         "lets another track, bus or return open it.", noteArea, juce::Justification::topLeft, 3);
    }
    void tick() override { meter.setReduction(static_cast<GateEffect&>(effect).attenuationDb()); }
private:
    ReductionMeter meter;
    juce::Rectangle<int> noteArea;
};

// Night Watch for the Gate: the level coming in on a night camera, with lock lights that are green while it is open.
class NightWatchGateEditor final : public StationEditor {
public:
    explicit NightWatchGateEditor(GateEffect& e) : StationEditor(e, [] { return nightwatch::night(); }) {
        for (const auto& [id, name] : knobNames) addStationKnob(id, locale::tr(name));
        speak();
        shownThreshold = e.settings().thresholdDb;
        finishSetup();
    }
    const nightwatch::History& screenHistory() const noexcept { return history; }
    const std::array<float, 2>& meters() const noexcept { return meter; }
    bool gateOpen() const noexcept { return open; }
    void paint(juce::Graphics& g) override {
        picture.draw(g, getLocalBounds(), board, [this](juce::Graphics& still) { nightwatch::paintStill(still, effect.getName()); });
        nightwatch::paintLive(g, board, history, meter, open, shownThreshold);
    }
    void resized() override {
        board = station::Board::fit(getLocalBounds());
        placeKnob(0, 35.0f, 160.0f, 118.0f, 168.0f, 22.0f); placeKnob(1, 153.0f, 160.0f, 118.0f, 168.0f, 22.0f);
        placeKnob(2, 35.0f, 364.0f, 118.0f, 168.0f, 22.0f); placeKnob(4, 153.0f, 364.0f, 118.0f, 168.0f, 22.0f);
        placeKnob(3, 988.0f, 132.0f, 118.0f, 138.0f, 22.0f);
    }
    void tick() override {
        auto& source = static_cast<GateEffect&>(effect);
        if (locale::language() != spoken) speak();
        const auto now = source.takeActivity();
        stale = now.fresh ? 0 : std::min(stale + 1, 8);
        auto nextHistory = history;
        auto nextMeter = meter;
        bool nextOpen = open;
        if (now.fresh) {
            nextOpen = now.input > 0.0f && std::abs(now.attenuationDb) < nightwatch::openBelowDb;
            nextHistory.push(now.input, nextOpen);
        } else if (stale > 3) {   // no sound is running, not just a tick between two blocks
            nextOpen = false;
            nextHistory.push(0.0f, false);
        }
        const std::array<float, 2> heard{now.fresh ? now.input : 0.0f, now.fresh ? now.output : 0.0f};
        for (std::size_t side = 0; side < 2; ++side) {
            nextMeter[side] = std::max(heard[side], meter[side] * 0.86f);
            if (nextMeter[side] < 0.001f) nextMeter[side] = 0.0f;
        }
        const double threshold = source.settings().thresholdDb;
        if (!(nextHistory == history) || threshold != shownThreshold) redraw(nightwatch::display);
        if (nextMeter != meter || threshold != shownThreshold) redraw(nightwatch::meterScreen);
        if (nextOpen != open) { redraw(nightwatch::display); redraw(nightwatch::stateReadout); }
        if (threshold != shownThreshold) redraw(nightwatch::footArea);
        history = nextHistory; meter = nextMeter; open = nextOpen; shownThreshold = threshold;
        followTheme();
    }
private:
    // The names, in the language in use; it can change while the window is open.
    void speak() {
        spoken = locale::language();
        for (std::size_t k = 0; k < knobs.size(); ++k) knobs[k]->slider.setName(locale::tr(knobNames[k].second));
        picture.redrawNext();
        repaint();
    }
    static constexpr std::array<std::pair<const char*, locale::Id>, 5> knobNames{{{gate::threshold, locale::Id::gateThreshold},
                                                                                  {gate::range, locale::Id::gateRange},
                                                                                  {gate::attack, locale::Id::gateAttack},
                                                                                  {gate::hold, locale::Id::gateHold},
                                                                                  {gate::release, locale::Id::gateRelease}}};
    nightwatch::History history;
    std::array<float, 2> meter{};
    locale::Language spoken{};
    double shownThreshold{};
    int stale{};
    bool open{};
};

// Timberline for the Saturator: the sound coming in as a stand of pines, trimmed where the curve bends it.
class TimberlineEditor final : public StationEditor {
public:
    explicit TimberlineEditor(SaturatorEffect& e) : StationEditor(e, [] { return timberline::amber(); }) {
        for (const auto& [id, name] : knobNames) addStationKnob(id, locale::tr(name));
        for (std::size_t i = 0; i < characters.size(); ++i) {
            characters[i].setLookAndFeel(&switchLook);
            characters[i].onClick = [this, i] { choose(static_cast<int>(i)); };
            addAndMakeVisible(characters[i]);
        }
        speak();
        follow();
        finishSetup();
    }
    ~TimberlineEditor() override { for (auto& b : characters) b.setLookAndFeel(nullptr); }
    juce::ToggleButton& characterButton(std::size_t i) { return characters[i]; }
    const timberline::Stand& stand() const noexcept { return shown; }
    void paint(juce::Graphics& g) override {
        picture.draw(g, getLocalBounds(), board, [this](juce::Graphics& still) { timberline::paintStill(still, effect.getName()); });
        timberline::paintLive(g, board, shown, shownCurve, shownDrive);
    }
    void resized() override {
        board = station::Board::fit(getLocalBounds());
        placeKnob(0, 35.0f, 160.0f, 118.0f, 168.0f, 22.0f); placeKnob(1, 153.0f, 160.0f, 118.0f, 168.0f, 22.0f);
        placeKnob(2, 94.0f, 352.0f, 118.0f, 168.0f, 22.0f);
        placeKnob(3, 988.0f, 132.0f, 118.0f, 138.0f, 22.0f);
        for (std::size_t i = 0; i < characters.size(); ++i) {
            const auto area = timberline::switchArea(i);
            characters[i].setBounds(board.place(area.getX(), area.getY(), area.getWidth(), area.getHeight()));
        }
    }
    void tick() override {
        namespace skin = timberline;
        auto& source = static_cast<SaturatorEffect&>(effect);
        if (locale::language() != spoken) speak();
        const auto now = source.takeActivity();
        stale = now.fresh ? 0 : std::min(stale + 1, 8);
        auto next = shown;
        if (now.fresh) next.push(now.input);
        else if (stale > 3) next.push(0.0f);   // no sound is running
        if (!(next == shown)) { shown = next; redraw(skin::display); }
        follow();
        followTheme();
    }
private:
    void follow() {
        const auto s = static_cast<SaturatorEffect&>(effect).settings();
        for (std::size_t i = 0; i < characters.size(); ++i)
            characters[i].setToggleState(static_cast<int>(s.curve) == static_cast<int>(i), juce::dontSendNotification);
        if (s.curve == shownCurve && s.driveDb == shownDrive) return;
        shownCurve = s.curve; shownDrive = s.driveDb;
        redraw(timberline::display); redraw(timberline::curveScreen); redraw(timberline::heatReadout); redraw(timberline::footArea);
    }
    void choose(int index) {
        auto* p = effect.parameters.getParameter(saturator::character);
        p->beginChangeGesture();
        p->setValueNotifyingHost(p->convertTo0to1(static_cast<float>(index)));
        p->endChangeGesture();
        follow();
    }
    // The names, in the language in use; it can change while the window is open.
    void speak() {
        spoken = locale::language();
        for (std::size_t k = 0; k < knobs.size(); ++k) knobs[k]->slider.setName(locale::tr(knobNames[k].second));
        for (std::size_t i = 0; i < characters.size(); ++i) {
            characters[i].setButtonText(locale::tr(characterNames[i]));
            characters[i].setTitle(locale::tr(characterNames[i]));
        }
        picture.redrawNext();
        repaint();
    }
    static constexpr std::array<std::pair<const char*, locale::Id>, 4> knobNames{{{saturator::drive, locale::Id::timberDrive},
                                                                                  {saturator::tone, locale::Id::timberTone},
                                                                                  {saturator::mix, locale::Id::timberMix},
                                                                                  {saturator::output, locale::Id::timberOutput}}};
    static constexpr std::array<locale::Id, 3> characterNames{locale::Id::timberSoft, locale::Id::timberWarm, locale::Id::timberHard};
    roswellbench::utility_bench::SwitchLook switchLook;
    std::array<juce::ToggleButton, 3> characters;
    timberline::Stand shown;
    locale::Language spoken{};
    dsp::SaturationCurve shownCurve{};
    double shownDrive{-1000.0};
    int stale{};
};

// Cryptid Cam for Beat Repeat: sixteen trail camera frames are sixteen steps of the interval.
class CryptidCamEditor final : public StationEditor {
public:
    explicit CryptidCamEditor(BeatRepeatEffect& e) : StationEditor(e, [] { return cryptidcam::lime(); }) {
        for (const auto& [id, name] : knobNames) addStationKnob(id, locale::tr(name));
        speak();
        caught = cryptidcam::caughtFrames(e.settings(120.0).gate);
        finishSetup();
    }
    int caughtShown() const noexcept { return caught; }
    int frameNow() const noexcept { return current; }
    void paint(juce::Graphics& g) override {
        picture.draw(g, getLocalBounds(), board, [this](juce::Graphics& still) { cryptidcam::paintStill(still, effect.getName()); });
        cryptidcam::paintLive(g, board, caught, current);
    }
    void resized() override {
        board = station::Board::fit(getLocalBounds());
        placeKnob(0, 94.0f, 160.0f, 118.0f, 168.0f, 22.0f); placeKnob(1, 94.0f, 364.0f, 118.0f, 168.0f, 22.0f);
        placeKnob(2, 920.0f, 132.0f, 118.0f, 138.0f, 22.0f); placeKnob(3, 1052.0f, 132.0f, 118.0f, 138.0f, 22.0f);
    }
    void tick() override {
        namespace skin = cryptidcam;
        auto& source = static_cast<BeatRepeatEffect&>(effect);
        if (locale::language() != spoken) speak();
        const auto now = source.takeActivity();
        stale = now.fresh ? 0 : std::min(stale + 1, 8);
        const int nextFrame = now.fresh ? skin::frameFor(now.progress) : stale > 3 ? -1 : current;
        const int nextCaught = skin::caughtFrames(source.settings(120.0).gate);
        if (nextFrame != current || nextCaught != caught) { redraw(skin::display); redraw(skin::repeatScreen); }
        if (nextCaught != caught) { redraw(skin::caughtReadout); redraw(skin::footArea); }
        current = nextFrame; caught = nextCaught;
        followTheme();
    }
private:
    // The names, in the language in use; it can change while the window is open.
    void speak() {
        spoken = locale::language();
        for (std::size_t k = 0; k < knobs.size(); ++k) knobs[k]->slider.setName(locale::tr(knobNames[k].second));
        picture.redrawNext();
        repaint();
    }
    static constexpr std::array<std::pair<const char*, locale::Id>, 4> knobNames{{{beatrepeat::interval, locale::Id::camInterval},
                                                                                  {beatrepeat::variation, locale::Id::camVariation},
                                                                                  {beatrepeat::gate, locale::Id::camGate},
                                                                                  {beatrepeat::mix, locale::Id::camMix}}};
    locale::Language spoken{};
    int caught{}, current{-1}, stale{};
};

// The shared half of the later faces (see DrawnFace.h): knobs placed once, switches, a read-out, and a picture that
// is drawn again when a setting it shows changes. A face gives its words and its picture.
class DrawnEditor : public StationEditor {
public:
    ~DrawnEditor() override { for (auto& s : switches) s->button.setLookAndFeel(nullptr); }
    std::size_t switchCount() const noexcept { return switches.size(); }
    juce::ToggleButton& switchButton(std::size_t i) { return switches[i]->button; }
    void paint(juce::Graphics& g) override {
        picture.draw(g, getLocalBounds(), board, [this](juce::Graphics& still) {
            drawn::paintStill(still, effect.getName(), faceName, lamp(), secondColour(), locale::tr(leftHeading), locale::tr(rightHeading));
        });
        {
            juce::Graphics::ScopedSaveState state(g);
            g.addTransform(board.transform());
            g.reduceClipRegion(drawn::art.getSmallestIntegerContainer());
            paintArt(g);
        }
        const float s = board.scale;
        const auto at = [&](float x, float y, float w, float h) { return juce::Rectangle<float>(x, y, w, h) * s; };
        station::write(g, station::capitals(locale::tr(readoutName())), at(932.0f, 28.0f, 100.0f, 46.0f), 14.0f * s,
                       station::readable(ui::colours::textDim, station::screen()), juce::Justification::centredLeft);
        station::write(g, readoutValue(), at(1034.0f, 28.0f, 118.0f, 46.0f), 23.0f * s, lamp(), juce::Justification::centredRight, true, 0.0f);
        station::paintWords(g, board, faceName, lamp(), locale::tr(footName), footValue(), locale::tr(locale::Id::stationStockEffect));
    }
    void resized() override {
        board = station::Board::fit(getLocalBounds());
        for (std::size_t k = 0; k < places.size(); ++k)
            placeKnob(k, places[k].getX(), places[k].getY(), places[k].getWidth(), places[k].getHeight(), 22.0f);
        for (std::size_t i = 0; i < switches.size(); ++i) {
            const auto area = drawn::switchArea(i, switches.size());
            switches[i]->button.setBounds(board.place(area.getX(), area.getY(), area.getWidth(), area.getHeight()));
        }
    }
    void tick() override {
        if (locale::language() != spoken) speak();
        const bool moved = advance();
        const auto key = settingsKey();
        if (key != shownKey) {
            shownKey = key;
            nameCycles();
            settingsChanged();
            redraw(drawn::art); redraw(drawn::readout); redraw(drawn::footArea);
        } else if (moved) {
            redraw(drawn::art);
        }
        followTheme();
    }
protected:
    DrawnEditor(Effect& e, Lamp lampColour, const char* face, locale::Id left, locale::Id right, locale::Id foot)
        : StationEditor(e, lampColour), faceName(face), leftHeading(left), rightHeading(right), footName(foot) {}
    void addFaceKnob(const char* id, locale::Id name, juce::Rectangle<float> place) {
        addStationKnob(id, locale::tr(name));
        knobNames.push_back(name);
        places.push_back(place);
    }
    // A switch for an on/off setting.
    void addSwitch(const char* id, locale::Id name) {
        auto& s = newSwitch();
        s.name = name;
        s.button.setClickingTogglesState(true);
        s.attachment = std::make_unique<Attachments::ButtonAttachment>(effect.parameters, id, s.button);
        follow(s.button, id);
    }
    // A button showing a choice setting's value; a click goes to the next one.
    void addCycle(const char* id, juce::StringArray names) {
        auto& s = newSwitch();
        s.choice = effect.parameters.getParameter(id);
        s.choices = std::move(names);
        s.button.onClick = [this, &s] {
            const int next = (juce::roundToInt(plainValue(*s.choice)) + 1) % juce::jmax(1, s.choices.size());
            s.choice->beginChangeGesture();
            s.choice->setValueNotifyingHost(s.choice->convertTo0to1(static_cast<float>(next)));
            s.choice->endChangeGesture();
        };
    }
    // The same, with its names in the language in use.
    void addCycle(const char* id, std::vector<locale::Id> names) {
        addCycle(id, juce::StringArray{});
        switches.back()->choiceNames = std::move(names);
        for (const auto name : switches.back()->choiceNames) switches.back()->choices.add(locale::tr(name));
    }
    // A button that does something once.
    void addAction(locale::Id name, std::function<void()> act) {
        auto& s = newSwitch();
        s.name = name;
        s.button.onClick = std::move(act);
    }
    // Call once, after the knobs and switches.
    void open() {
        speak();
        shownKey = settingsKey();
        settingsChanged();
        finishSetup();
    }
    double setting(const char* id) const { return plainValue(*effect.parameters.getParameter(id)); }
    virtual void paintArt(juce::Graphics&) = 0;                  // in board coordinates
    virtual juce::Colour secondColour() const { return lamp(); }
    virtual locale::Id readoutName() const = 0;
    virtual juce::String readoutValue() const = 0;
    virtual juce::String footValue() const { return readoutValue(); }
    virtual std::vector<double> settingsKey() const {           // what the picture is drawn from
        std::vector<double> key;
        for (auto* p : effect.getParameters()) key.push_back(p->getValue());
        return key;
    }
    virtual void settingsChanged() {}
    virtual bool advance() { return false; }                     // true when sound moved the picture
    juce::Colour lamp() const { return accent; }
    struct Switch {
        juce::ToggleButton button;
        locale::Id name{};
        juce::RangedAudioParameter* choice{};
        juce::StringArray choices;
        std::vector<locale::Id> choiceNames;
        std::unique_ptr<Attachments::ButtonAttachment> attachment;
    };
    std::vector<std::unique_ptr<Switch>> switches;
private:
    Switch& newSwitch() {
        switches.push_back(std::make_unique<Switch>());
        switches.back()->button.setLookAndFeel(&switchLook);
        addAndMakeVisible(switches.back()->button);
        return *switches.back();
    }
    // The names, in the language in use; it can change while the window is open.
    void speak() {
        spoken = locale::language();
        for (std::size_t k = 0; k < knobs.size(); ++k) knobs[k]->slider.setName(locale::tr(knobNames[k]));
        for (auto& s : switches) {
            if (!s->choiceNames.empty()) {
                s->choices.clear();
                for (const auto name : s->choiceNames) s->choices.add(locale::tr(name));
            }
            if (!s->choice) { s->button.setButtonText(locale::tr(s->name)); s->button.setTitle(locale::tr(s->name)); }
        }
        nameCycles();
        shownKey.clear();
        picture.redrawNext();
        repaint();
    }
    void nameCycles() {
        for (auto& s : switches)
            if (s->choice) {
                const auto words = s->choices[juce::roundToInt(plainValue(*s->choice))];
                s->button.setButtonText(words);
                s->button.setTitle(words);
            }
    }
    juce::String faceName;
    locale::Id leftHeading, rightHeading, footName;
    roswellbench::utility_bench::SwitchLook switchLook;
    std::vector<locale::Id> knobNames;
    std::vector<juce::Rectangle<float>> places;
    std::vector<double> shownKey;
    locale::Language spoken{};
};

// Signal Return for the Delay.
class SignalReturnEditor final : public DrawnEditor {
public:
    explicit SignalReturnEditor(DelayEffect& e)
        : DrawnEditor(e, [] { return signalreturn::teal(); }, "Signal Return", locale::Id::delaySend, locale::Id::delayReturn, locale::Id::drawnEchoes) {
        addFaceKnob(delay::time, locale::Id::delayTime, {94.0f, 160.0f, 118.0f, 168.0f});
        addFaceKnob(delay::feedback, locale::Id::delayFeedback, {94.0f, 364.0f, 118.0f, 168.0f});
        addFaceKnob(delay::tone, locale::Id::delayTone, {988.0f, 160.0f, 118.0f, 168.0f});
        addFaceKnob(delay::mix, locale::Id::delayMix, {988.0f, 364.0f, 118.0f, 168.0f});
        addSwitch(delay::sync, locale::Id::delaySync);
        addCycle(delay::division, {"1/16", "1/8 triplet", "1/8", "1/8 dotted", "1/4", "1/4 dotted", "1/2", "1 bar"});
        addSwitch(delay::pingPong, locale::Id::delayPingPong);
        open();
    }
private:
    void paintArt(juce::Graphics& g) override { signalreturn::paint(g, setting(delay::feedback), setting(delay::pingPong) > 0.5); }
    juce::Colour secondColour() const override { return signalreturn::violet(); }
    locale::Id readoutName() const override { return locale::Id::delayEvery; }
    // The set time, or the note value while the tempo sets it.
    juce::String readoutValue() const override {
        if (setting(delay::sync) > 0.5) return switches[1]->choices[juce::roundToInt(setting(delay::division))];
        return juce::String(juce::roundToInt(setting(delay::time))) + " ms";
    }
    juce::String footValue() const override { return locale::tr(setting(delay::pingPong) > 0.5 ? locale::Id::delayPingPong : locale::Id::delayStraight); }
    void settingsChanged() override {
        const bool synced = setting(delay::sync) > 0.5;
        knobs[0]->setEnabledLook(!synced);
        auto& division = *switches[1];
        division.button.setEnabled(synced);
        division.button.setAlpha(synced ? 1.0f : 0.45f);
        division.button.setButtonText(readoutDivision());
    }
    juce::String readoutDivision() const { return switches[1]->choices[juce::roundToInt(setting(delay::division))]; }
};

// The Chamber for the Convolution Reverb.
class ChamberEditor final : public DrawnEditor {
public:
    explicit ChamberEditor(ConvolutionEffect& e)
        : DrawnEditor(e, [] { return chamber::violet(); }, "The Chamber", locale::Id::chamberSpace, locale::Id::chamberOut, locale::Id::chamberTail) {
        addFaceKnob(convolution::tone, locale::Id::chamberTone, {94.0f, 160.0f, 118.0f, 168.0f});
        addFaceKnob(convolution::output, locale::Id::chamberOutput, {94.0f, 364.0f, 118.0f, 168.0f});
        addFaceKnob(convolution::mix, locale::Id::chamberMix, {988.0f, 160.0f, 118.0f, 168.0f});
        open();
    }
private:
    ConvolutionEffect& source() const { return static_cast<ConvolutionEffect&>(effect); }
    void paintArt(juce::Graphics& g) override {
        chamber::paint(g, shape, setting(convolution::tone), setting(convolution::mix), !source().customResponse().empty());
    }
    locale::Id readoutName() const override { return locale::Id::chamberTone; }
    juce::String readoutValue() const override { return juce::String(setting(convolution::tone) / 1000.0, 1) + " kHz"; }
    juce::String footValue() const override {
        return locale::tr(source().customResponse().empty() ? locale::Id::chamberBuiltIn : locale::Id::chamberOwn);
    }
    std::vector<double> settingsKey() const override {   // a loaded response changes the picture without moving a setting
        auto key = DrawnEditor::settingsKey();
        const auto& response = source().customResponse();
        key.push_back(static_cast<double>(response.size()));
        key.push_back(response.empty() ? 0.0 : static_cast<double>(response[response.size() / 2]));
        return key;
    }
    void settingsChanged() override { shape = chamber::tail(source().customResponse()); }
    std::array<float, chamber::bars> shape{};
};

// Landing Lock for Pitch Correct.
class LandingLockEditor final : public DrawnEditor {
public:
    explicit LandingLockEditor(PitchCorrectEffect& e)
        : DrawnEditor(e, [] { return landinglock::green(); }, "Landing Lock", locale::Id::lockVoice, locale::Id::lockTarget, locale::Id::lockHeard) {
        addFaceKnob(pitchcorrect::speed, locale::Id::lockSpeed, {94.0f, 160.0f, 118.0f, 168.0f});
        addFaceKnob(pitchcorrect::mix, locale::Id::lockMix, {94.0f, 364.0f, 118.0f, 168.0f});
        addFaceKnob(pitchcorrect::key, locale::Id::lockKey, {988.0f, 160.0f, 118.0f, 168.0f});
        addFaceKnob(pitchcorrect::scale, locale::Id::lockScale, {988.0f, 364.0f, 118.0f, 168.0f});
        addCycle(pitchcorrect::source, std::vector<locale::Id>{locale::Id::lockOwnKey, locale::Id::lockProject});
        open();
    }
    const landinglock::Trace& notes() const noexcept { return trace; }
private:
    void paintArt(juce::Graphics& g) override {
        const auto project = setting(pitchcorrect::source) >= 0.5 ? projectScaleClasses.load(std::memory_order_relaxed) : std::uint16_t{0};
        landinglock::paint(g, trace, landinglock::classes(juce::roundToInt(setting(pitchcorrect::key)), juce::roundToInt(setting(pitchcorrect::scale)), project));
    }
    locale::Id readoutName() const override { return locale::Id::lockHeard; }
    juce::String readoutValue() const override {
        if (trace.heard.back() <= 0.0f) return "-";
        return landinglock::noteName(trace.heard.back()) + ui::utf8(" \xe2\x86\x92 ") + landinglock::noteName(trace.landing.back());
    }
    juce::String footValue() const override { return trace.heard.back() > 0.0f ? readoutValue() : locale::tr(locale::Id::lockQuiet); }
    std::vector<double> settingsKey() const override {
        auto key = DrawnEditor::settingsKey();
        key.push_back(static_cast<double>(juce::roundToInt(trace.heard.back())));
        key.push_back(static_cast<double>(projectScaleClasses.load(std::memory_order_relaxed)));
        return key;
    }
    bool advance() override {
        const auto now = static_cast<PitchCorrectEffect&>(effect).takeActivity();
        stale = now.fresh ? 0 : std::min(stale + 1, patience + 1);
        if (now.fresh) landinglock::push(trace, now.heard, now.landing);
        else if (stale > patience) {
            const bool shown = std::any_of(trace.heard.begin(), trace.heard.end(), [](float n) { return n > 0.0f; });
            if (!shown) return false;
            landinglock::push(trace, 0.0f, 0.0f);
        } else return false;
        return true;
    }
    landinglock::Trace trace;
    int stale{};
};

// Mothership PA for the Cabinet/Amp.
class MothershipPaEditor final : public DrawnEditor {
public:
    explicit MothershipPaEditor(CabinetAmpEffect& e)
        : DrawnEditor(e, [] { return mothershippa::amber(); }, "Mothership PA", locale::Id::paAmp, locale::Id::paCabinet, locale::Id::paRig) {
        addFaceKnob(cabinet::drive, locale::Id::paDrive, {94.0f, 142.0f, 118.0f, 152.0f});
        addFaceKnob(cabinet::character, locale::Id::paCharacter, {94.0f, 306.0f, 118.0f, 152.0f});
        addFaceKnob(cabinet::tone, locale::Id::paTone, {94.0f, 470.0f, 118.0f, 152.0f});
        addFaceKnob(cabinet::cab, locale::Id::paCab, {988.0f, 142.0f, 118.0f, 152.0f});
        addFaceKnob(cabinet::mix, locale::Id::paMix, {988.0f, 306.0f, 118.0f, 152.0f});
        addFaceKnob(cabinet::output, locale::Id::paOutput, {988.0f, 470.0f, 118.0f, 152.0f});
        open();
    }
private:
    int cab() const { return juce::roundToInt(setting(cabinet::cab)); }
    void paintArt(juce::Graphics& g) override {
        mothershippa::paint(g, cab(), setting(cabinet::drive),
                            cabinet::characterNames()[juce::roundToInt(setting(cabinet::character))] + " " + locale::tr(locale::Id::paInto) + " " + cabinet::cabNames()[cab()]);
    }
    locale::Id readoutName() const override { return locale::Id::paCab; }
    juce::String readoutValue() const override { return cabinet::cabNames()[cab()].upToFirstOccurrenceOf(" Closed", false, false); }
    juce::String footValue() const override { return cabinet::cabNames()[cab()]; }
};

// Meteor Shower for the Grain Delay.
class MeteorShowerEditor final : public DrawnEditor {
public:
    explicit MeteorShowerEditor(GrainDelayEffect& e)
        : DrawnEditor(e, [] { return meteorshower::violet(); }, "Meteor Shower", locale::Id::meteorGrain, locale::Id::meteorCloud, locale::Id::meteorEach) {
        addFaceKnob(graindelay::size, locale::Id::meteorSize, {94.0f, 160.0f, 118.0f, 168.0f});
        addFaceKnob(graindelay::pitch, locale::Id::meteorPitch, {94.0f, 364.0f, 118.0f, 168.0f});
        addFaceKnob(graindelay::density, locale::Id::meteorDensity, {988.0f, 160.0f, 118.0f, 168.0f});
        addFaceKnob(graindelay::mix, locale::Id::meteorMix, {988.0f, 364.0f, 118.0f, 168.0f});
        open();
    }
private:
    void paintArt(juce::Graphics& g) override {
        meteorshower::paint(g, setting(graindelay::size), setting(graindelay::pitch), setting(graindelay::density), setting(graindelay::mix),
                            locale::tr(locale::Id::meteorCaption));
    }
    locale::Id readoutName() const override { return locale::Id::meteorEach; }
    juce::String readoutValue() const override { return juce::String(juce::roundToInt(setting(graindelay::size))) + " ms"; }
};

// Crater Forge for the Drum Bus.
class CraterForgeEditor final : public DrawnEditor {
public:
    explicit CraterForgeEditor(DrumBusEffect& e)
        : DrawnEditor(e, [] { return craterforge::red(); }, "Crater Forge", locale::Id::forgeHit, locale::Id::forgeLow, locale::Id::forgeRings) {
        const auto left = [](int column, int row) { return juce::Rectangle<float>(34.0f + 124.0f * static_cast<float>(column), 142.0f + 164.0f * static_cast<float>(row), 114.0f, 152.0f); };
        const auto right = [&](int column, int row) { return left(column, row).translated(894.0f, 0.0f); };
        addFaceKnob(drumbus::drive, locale::Id::forgeDrive, left(0, 0)); addFaceKnob(drumbus::crunch, locale::Id::forgeCrunch, left(1, 0));
        addFaceKnob(drumbus::threshold, locale::Id::forgeThreshold, left(0, 1)); addFaceKnob(drumbus::ratio, locale::Id::forgeRatio, left(1, 1));
        addFaceKnob(drumbus::attack, locale::Id::forgeAttack, left(0, 2)); addFaceKnob(drumbus::release, locale::Id::forgeRelease, left(1, 2));
        addFaceKnob(drumbus::transients, locale::Id::forgeTransients, right(0, 0)); addFaceKnob(drumbus::boomHz, locale::Id::forgeBoomHz, right(1, 0));
        addFaceKnob(drumbus::boomDb, locale::Id::forgeBoom, right(0, 1)); addFaceKnob(drumbus::mix, locale::Id::forgeMix, right(1, 1));
        addFaceKnob(drumbus::output, locale::Id::forgeOutput, right(0, 2));
        open();
    }
    float heldShown() const noexcept { return held; }
private:
    void paintArt(juce::Graphics& g) override {
        craterforge::paint(g, setting(drumbus::boomHz), setting(drumbus::boomDb), setting(drumbus::drive), held);
    }
    locale::Id readoutName() const override { return locale::Id::forgeRings; }
    juce::String readoutValue() const override { return (held < 0.05f ? juce::String("0.0") : "-" + juce::String(held, 1)) + " dB"; }
    std::vector<double> settingsKey() const override {
        auto key = DrawnEditor::settingsKey();
        key.push_back(juce::roundToInt(held * 10.0f));
        return key;
    }
    bool advance() override {
        const auto now = static_cast<DrumBusEffect&>(effect).takeActivity();
        stale = now.fresh ? 0 : std::min(stale + 1, patience + 1);
        const float next = static_cast<float>(settle(held, now.fresh ? now.heldDb : stale > patience ? 0.0 : held));
        const bool moved = next != held;
        held = next;
        return moved;
    }
    float held{};
    int stale{};
};

// Radio Sweep for Denoise.
class RadioSweepEditor final : public DrawnEditor {
public:
    explicit RadioSweepEditor(DenoiseEffect& e)
        : DrawnEditor(e, [] { return radiosweep::teal(); }, "Radio Sweep", locale::Id::sweepListen, locale::Id::sweepOut, locale::Id::sweepNoise) {
        addFaceKnob(denoise::amount, locale::Id::sweepAmount, {94.0f, 160.0f, 118.0f, 168.0f});
        addFaceKnob(denoise::reduction, locale::Id::sweepReduction, {94.0f, 364.0f, 118.0f, 168.0f});
        addFaceKnob(denoise::mix, locale::Id::sweepMix, {988.0f, 160.0f, 118.0f, 168.0f});
        addSwitch(denoise::learn, locale::Id::sweepLearn);
        addSwitch(denoise::noiseOnly, locale::Id::sweepNoiseOnly);
        addAction(locale::Id::sweepForget, [this] { source().forgetNoise(); refreshFromParameters(); });
        open();
    }
private:
    DenoiseEffect& source() const { return static_cast<DenoiseEffect&>(effect); }
    bool learning() const { return setting(denoise::learn) >= 0.5; }
    bool known() const { return source().denoiser().hasProfile(); }
    locale::Id state() const { return learning() ? locale::Id::sweepLearning : known() ? locale::Id::sweepKnown : locale::Id::sweepNothing; }
    void paintArt(juce::Graphics& g) override {
        radiosweep::paint(g, noise, known(), learning(), setting(denoise::amount), setting(denoise::reduction), locale::tr(state()));
    }
    locale::Id readoutName() const override { return locale::Id::sweepReduction; }
    juce::String readoutValue() const override { return juce::String(setting(denoise::reduction), 0) + " dB"; }
    juce::String footValue() const override { return locale::tr(state()); }
    std::vector<double> settingsKey() const override {   // learning changes the noise without moving a setting
        auto key = DrawnEditor::settingsKey();
        key.push_back(static_cast<double>(source().denoiser().profileVersion()));
        key.push_back(known() ? 1.0 : 0.0);
        return key;
    }
    void settingsChanged() override {
        noise = known() ? radiosweep::floor(source().denoiser().profile()) : std::array<float, radiosweep::bars>{};
        switches[2]->button.setEnabled(known() && !learning());
        switches[2]->button.setAlpha(switches[2]->button.isEnabled() ? 1.0f : 0.45f);
    }
    std::array<float, radiosweep::bars> noise{};
};

// Orbit Deck for the Looper.
class OrbitDeckEditor final : public StationEditor {
public:
    explicit OrbitDeckEditor(LooperEffect& e) : StationEditor(e, [] { return orbitdeck::lane(0); }) {
        for (std::size_t l = 0; l < 4; ++l) {
            addStationKnob(looper::level[l], locale::tr(locale::Id::deckLevel));
            bind(buttons[l * 4], looper::record[l]); bind(buttons[l * 4 + 1], looper::mute[l]);
            bind(buttons[l * 4 + 2], looper::undo[l]); bind(buttons[l * 4 + 3], looper::clear[l]);
        }
        addStationKnob(looper::feedback, locale::tr(locale::Id::deckFeedback));
        addStationKnob(looper::dry, locale::tr(locale::Id::deckDry));
        bind(buttons[16], looper::stop);
        buttons[17].setLookAndFeel(&switchLook);
        addAndMakeVisible(buttons[17]);
        buttons[17].onClick = [this] {
            auto* p = effect.parameters.getParameter(looper::snap);
            p->beginChangeGesture();
            p->setValueNotifyingHost(plainValue(*p) >= 0.5 ? 0.0f : 1.0f);
            p->endChangeGesture();
        };
        speak();
        finishSetup();
    }
    ~OrbitDeckEditor() override { for (auto& b : buttons) b.setLookAndFeel(nullptr); }
    std::size_t switchCount() const noexcept { return buttons.size(); }
    juce::ToggleButton& switchButton(std::size_t i) { return buttons[i]; }
    void paint(juce::Graphics& g) override {
        picture.draw(g, getLocalBounds(), board, [this](juce::Graphics& still) { orbitdeck::paintStill(still, effect.getName()); });
        {
            juce::Graphics::ScopedSaveState state(g);
            g.addTransform(board.transform());
            for (int l = 0; l < 4; ++l) orbitdeck::paintLane(g, l, lanes[static_cast<std::size_t>(l)]);
        }
        station::paintWords(g, board, "Orbit Deck", orbitdeck::lane(0), locale::tr(locale::Id::deckFoot), {}, locale::tr(locale::Id::stationStockEffect));
    }
    void resized() override {
        board = station::Board::fit(getLocalBounds());
        for (std::size_t l = 0; l < 4; ++l) {
            const auto card = orbitdeck::card(static_cast<int>(l));
            placeKnob(l, card.getCentreX() - 59.0f, 420.0f, 118.0f, 176.0f, 22.0f);
            for (std::size_t i = 0; i < 4; ++i) {
                const float x = card.getX() + (i % 2 == 0 ? 17.0f : 147.0f), y = i < 2 ? 320.0f : 366.0f;
                buttons[l * 4 + i].setBounds(board.place(x, y, 118.0f, 38.0f));
            }
        }
        placeKnob(4, 888.0f, 606.0f, 118.0f, 104.0f, 20.0f);
        placeKnob(5, 1024.0f, 606.0f, 118.0f, 104.0f, 20.0f);
        buttons[16].setBounds(board.place(60.0f, 616.0f, 150.0f, 34.0f));
        buttons[17].setBounds(board.place(226.0f, 616.0f, 180.0f, 34.0f));
    }
    void tick() override {
        if (locale::language() != spoken) speak();
        refreshLanes();
        followTheme();
    }
    juce::Colour knobColour(std::size_t i) const override { return orbitdeck::lane(i < 4 ? static_cast<int>(i) : 0); }
private:
    LooperEffect& source() const { return static_cast<LooperEffect&>(effect); }
    void refreshLanes() {
        const auto& engine = source().engine();
        for (int l = 0; l < 4; ++l) {
            const auto at = static_cast<std::size_t>(l);
            const auto state = engine.state(l);
            const int length = engine.length(l);
            orbitdeck::Lane next;
            next.filled = state != dsp::Looper::State::empty;
            next.writing = state == dsp::Looper::State::recording || state == dsp::Looper::State::overdubbing;
            next.muted = engine.muted(l);
            next.progress = state == dsp::Looper::State::recording ? 1.0f : length > 0 ? static_cast<float>(engine.position(l)) / static_cast<float>(length) : 0.0f;
            next.words = locale::tr(state == dsp::Looper::State::empty ? locale::Id::deckEmpty : state == dsp::Looper::State::recording ? locale::Id::deckRecording
                : state == dsp::Looper::State::overdubbing ? locale::Id::deckOverdub : next.muted ? locale::Id::deckMuted
                : engine.stopped() ? locale::Id::deckStopped : locale::Id::deckPlaying);
            if (next.filled && engine.sampleRate() > 0)
                next.words << "  " << juce::String((state == dsp::Looper::State::recording ? engine.position(l) : length) / engine.sampleRate(), 1) << " s";
            if (source().notSaved(l)) next.words = locale::tr(locale::Id::deckTooLong);
            auto& old = lanes[at];
            if (next.progress != old.progress || next.filled != old.filled || next.writing != old.writing || next.muted != old.muted || next.words != old.words) {
                redraw(orbitdeck::orbit(l)); redraw(orbitdeck::status(l));
                old = next;
            }
            buttons[at * 4].setToggleState(next.writing, juce::dontSendNotification);
            buttons[at * 4 + 1].setToggleState(next.muted, juce::dontSendNotification);
        }
        const auto words = locale::tr(plainValue(*effect.parameters.getParameter(looper::snap)) >= 0.5 ? locale::Id::deckSnapBar : locale::Id::deckSnapOff);
        if (buttons[17].getButtonText() != words) { buttons[17].setButtonText(words); buttons[17].setTitle(words); }
    }
    void speak() {
        spoken = locale::language();
        for (std::size_t k = 0; k < knobs.size(); ++k)
            knobs[k]->slider.setName(locale::tr(k < 4 ? locale::Id::deckLevel : k == 4 ? locale::Id::deckFeedback : locale::Id::deckDry));
        const locale::Id names[] = {locale::Id::deckRecord, locale::Id::deckMute, locale::Id::deckUndo, locale::Id::deckClear};
        for (std::size_t i = 0; i < 16; ++i) {
            buttons[i].setButtonText(locale::tr(names[i % 4]));
            buttons[i].setTitle(locale::tr(names[i % 4]) + " " + juce::String(static_cast<int>(i / 4) + 1));
        }
        buttons[16].setButtonText(locale::tr(locale::Id::deckStop));
        buttons[16].setTitle(locale::tr(locale::Id::deckStop));
        refreshLanes();
        picture.redrawNext();
        repaint();
    }
    // The setting is high while the button is held, so the effect sees one press.
    void bind(juce::ToggleButton& button, const char* id) {
        auto* p = effect.parameters.getParameter(id);
        button.setClickingTogglesState(false);
        button.setLookAndFeel(&switchLook);
        button.onStateChange = [&button, p, down = false]() mutable {
            if (button.isDown() == down) return;
            down = button.isDown();
            if (down) p->beginChangeGesture();
            p->setValueNotifyingHost(down ? 1.0f : 0.0f);
            if (!down) p->endChangeGesture();
        };
        addAndMakeVisible(button);
    }
    roswellbench::utility_bench::SwitchLook switchLook;
    std::array<juce::ToggleButton, 18> buttons;
    std::array<orbitdeck::Lane, 4> lanes;
    locale::Language spoken{};
};

// Phase Rings for the Phaser.
class PhaseRingsEditor final : public DrawnEditor {
public:
    explicit PhaseRingsEditor(PhaserEffect& e)
        : DrawnEditor(e, [] { return phaserings::colour(); }, "Phase Rings", locale::Id::ringsSweep, locale::Id::ringsBlend, locale::Id::ringsRate) {
        addFaceKnob(phaser::rate, locale::Id::ringsRate, {94.0f, 160.0f, 118.0f, 168.0f});
        addFaceKnob(phaser::depth, locale::Id::ringsDepth, {94.0f, 364.0f, 118.0f, 168.0f});
        addFaceKnob(phaser::feedback, locale::Id::ringsFeedback, {988.0f, 160.0f, 118.0f, 168.0f});
        addFaceKnob(phaser::mix, locale::Id::ringsMix, {988.0f, 364.0f, 118.0f, 168.0f});
        open();
    }
private:
    void paintArt(juce::Graphics& g) override { phaserings::paint(g, setting(phaser::depth), setting(phaser::feedback), setting(phaser::mix)); }
    locale::Id readoutName() const override { return locale::Id::ringsRate; }
    juce::String readoutValue() const override { return juce::String(setting(phaser::rate), 2) + " Hz"; }
};

// Jet Wake for the Flanger.
class JetWakeEditor final : public DrawnEditor {
public:
    explicit JetWakeEditor(FlangerEffect& e)
        : DrawnEditor(e, [] { return jetwake::colour(); }, "Jet Wake", locale::Id::wakeSweep, locale::Id::wakeBlend, locale::Id::wakeFeedback) {
        addFaceKnob(flanger::rate, locale::Id::wakeRate, {94.0f, 160.0f, 118.0f, 168.0f});
        addFaceKnob(flanger::depth, locale::Id::wakeDepth, {94.0f, 364.0f, 118.0f, 168.0f});
        addFaceKnob(flanger::feedback, locale::Id::wakeFeedback, {988.0f, 160.0f, 118.0f, 168.0f});
        addFaceKnob(flanger::mix, locale::Id::wakeMix, {988.0f, 364.0f, 118.0f, 168.0f});
        open();
    }
private:
    void paintArt(juce::Graphics& g) override { jetwake::paint(g, setting(flanger::depth), setting(flanger::feedback)); }
    locale::Id readoutName() const override { return locale::Id::wakeFeedback; }
    juce::String readoutValue() const override { return juce::String(juce::roundToInt(setting(flanger::feedback) * 100.0)) + " %"; }
};

// Tractor Sweep for the Auto Filter.
class TractorSweepEditor final : public DrawnEditor {
public:
    explicit TractorSweepEditor(AutoFilterEffect& e)
        : DrawnEditor(e, [] { return tractorsweep::colour(); }, "Tractor Sweep", locale::Id::tractorFilter, locale::Id::tractorBlend, locale::Id::tractorCutoff) {
        addFaceKnob(autofilter::cutoff, locale::Id::tractorCutoff, {34.0f, 142.0f, 114.0f, 152.0f});
        addFaceKnob(autofilter::resonance, locale::Id::tractorReso, {158.0f, 142.0f, 114.0f, 152.0f});
        addFaceKnob(autofilter::rate, locale::Id::tractorRate, {34.0f, 306.0f, 114.0f, 152.0f});
        addFaceKnob(autofilter::depth, locale::Id::tractorDepth, {158.0f, 306.0f, 114.0f, 152.0f});
        addFaceKnob(autofilter::mix, locale::Id::tractorMix, {988.0f, 160.0f, 118.0f, 168.0f});
        addFaceKnob(autofilter::output, locale::Id::tractorOutput, {988.0f, 364.0f, 118.0f, 168.0f});
        addCycle(autofilter::mode, std::vector<locale::Id>{locale::Id::tractorLowPass, locale::Id::tractorHighPass, locale::Id::tractorBandPass, locale::Id::tractorNotch});
        addCycle(autofilter::slope, std::vector<locale::Id>{locale::Id::tractorSlope12, locale::Id::tractorSlope24});
        addCycle(autofilter::shape, std::vector<locale::Id>{locale::Id::tractorSine, locale::Id::tractorTriangle});
        open();
    }
private:
    void paintArt(juce::Graphics& g) override { tractorsweep::paint(g, juce::roundToInt(setting(autofilter::mode)), juce::roundToInt(setting(autofilter::slope)), setting(autofilter::cutoff), setting(autofilter::resonance), setting(autofilter::depth)); }
    locale::Id readoutName() const override { return locale::Id::tractorCutoff; }
    juce::String readoutValue() const override { return juce::String(setting(autofilter::cutoff) >= 1000.0 ? setting(autofilter::cutoff) / 1000.0 : setting(autofilter::cutoff), setting(autofilter::cutoff) >= 1000.0 ? 2 : 0) + (setting(autofilter::cutoff) >= 1000.0 ? " kHz" : " Hz"); }
};

// Tree Line for the Soft Clipper.
class TreeLineEditor final : public DrawnEditor {
public:
    explicit TreeLineEditor(SoftClipEffect& e)
        : DrawnEditor(e, [] { return treeline::colour(); }, "Tree Line", locale::Id::treePush, locale::Id::treeOut, locale::Id::treeCeiling) {
        addFaceKnob(softclip::drive, locale::Id::treeDrive, {94.0f, 160.0f, 118.0f, 168.0f});
        addFaceKnob(softclip::ceiling, locale::Id::treeCeiling, {94.0f, 364.0f, 118.0f, 168.0f});
        addFaceKnob(softclip::mix, locale::Id::treeMix, {988.0f, 160.0f, 118.0f, 168.0f});
        addFaceKnob(softclip::output, locale::Id::treeOutput, {988.0f, 364.0f, 118.0f, 168.0f});
        open();
    }
private:
    void paintArt(juce::Graphics& g) override { treeline::paint(g, setting(softclip::drive), setting(softclip::ceiling)); }
    locale::Id readoutName() const override { return locale::Id::treeCeiling; }
    juce::String readoutValue() const override { return juce::String(setting(softclip::ceiling), 1) + " dB"; }
};

// Three Moons for the Multiband Compressor.
class ThreeMoonsEditor final : public DrawnEditor {
public:
    explicit ThreeMoonsEditor(MultibandEffect& e)
        : DrawnEditor(e, [] { return threemoons::colour(); }, "Three Moons", locale::Id::moonsBands, locale::Id::moonsShape, locale::Id::moonsHeld) {
        addFaceKnob(multiband::low, locale::Id::moonsLow, {34.0f, 142.0f, 114.0f, 152.0f});
        addFaceKnob(multiband::mid, locale::Id::moonsMid, {158.0f, 142.0f, 114.0f, 152.0f});
        addFaceKnob(multiband::high, locale::Id::moonsHigh, {34.0f, 306.0f, 114.0f, 152.0f});
        addFaceKnob(multiband::ratio, locale::Id::moonsRatio, {158.0f, 306.0f, 114.0f, 152.0f});
        addFaceKnob(multiband::attack, locale::Id::moonsAttack, {928.0f, 142.0f, 114.0f, 152.0f});
        addFaceKnob(multiband::release, locale::Id::moonsRelease, {1052.0f, 142.0f, 114.0f, 152.0f});
        addFaceKnob(multiband::output, locale::Id::moonsOutput, {928.0f, 306.0f, 114.0f, 152.0f});
        addFaceKnob(multiband::mix, locale::Id::moonsMix, {1052.0f, 306.0f, 114.0f, 152.0f});
        open();
    }
    float heldShown() const noexcept { return *std::max_element(held.begin(), held.end()); }
private:
    void paintArt(juce::Graphics& g) override { threemoons::paint(g, held); }
    locale::Id readoutName() const override { return locale::Id::moonsHeld; }
    juce::String readoutValue() const override { return (held[0] < 0.05f && held[1] < 0.05f && held[2] < 0.05f ? juce::String("0.0") : "-" + juce::String(std::max({held[0], held[1], held[2]}), 1)) + " dB"; }
    std::vector<double> settingsKey() const override {
        auto key = DrawnEditor::settingsKey();
        for (const float value : held) key.push_back(juce::roundToInt(value * 10.0f));
        return key;
    }
    bool advance() override {
        const auto now = static_cast<MultibandEffect&>(effect).takeActivity();
        stale = now.fresh ? 0 : std::min(stale + 1, patience + 1);
        bool moved = false;
        for (std::size_t b = 0; b < held.size(); ++b) {
            const float next = static_cast<float>(settle(held[b], now.fresh ? now.heldDb[b] : stale > patience ? 0.0 : held[b]));
            moved = moved || next != held[b];
            held[b] = next;
        }
        return moved;
    }
    std::array<float, 3> held{};
    int stale{};
};

// Whisper Trap for the De-Esser.
class WhisperTrapEditor final : public DrawnEditor {
public:
    explicit WhisperTrapEditor(DeEsserEffect& e)
        : DrawnEditor(e, [] { return whispertrap::colour(); }, "Whisper Trap", locale::Id::whisperCatch, locale::Id::whisperTame, locale::Id::whisperHeld) {
        addFaceKnob(deesser::frequency, locale::Id::whisperFrequency, {94.0f, 160.0f, 118.0f, 168.0f});
        addFaceKnob(deesser::threshold, locale::Id::whisperThreshold, {94.0f, 364.0f, 118.0f, 168.0f});
        addFaceKnob(deesser::reduction, locale::Id::whisperReduction, {988.0f, 160.0f, 118.0f, 168.0f});
        addFaceKnob(deesser::mix, locale::Id::whisperMix, {988.0f, 364.0f, 118.0f, 168.0f});
        open();
    }
    float heldShown() const noexcept { return *std::max_element(held.begin(), held.end()); }
private:
    void paintArt(juce::Graphics& g) override { whispertrap::paint(g, setting(deesser::frequency), held[0]); }
    locale::Id readoutName() const override { return locale::Id::whisperHeld; }
    juce::String readoutValue() const override { return (held[0] < 0.05f ? juce::String("0.0") : "-" + juce::String(held[0], 1)) + " dB"; }
    std::vector<double> settingsKey() const override {
        auto key = DrawnEditor::settingsKey();
        for (const float value : held) key.push_back(juce::roundToInt(value * 10.0f));
        return key;
    }
    bool advance() override {
        const auto now = static_cast<DeEsserEffect&>(effect).takeActivity();
        stale = now.fresh ? 0 : std::min(stale + 1, patience + 1);
        bool moved = false;
        for (std::size_t b = 0; b < held.size(); ++b) {
            const float next = static_cast<float>(settle(held[b], now.fresh ? now.heldDb[b] : stale > patience ? 0.0 : held[b]));
            moved = moved || next != held[b];
            held[b] = next;
        }
        return moved;
    }
    std::array<float, 1> held{};
    int stale{};
};

// Impact for the Transient Shaper.
class ImpactEditor final : public DrawnEditor {
public:
    explicit ImpactEditor(TransientEffect& e)
        : DrawnEditor(e, [] { return impact::colour(); }, "Impact", locale::Id::impactShape, locale::Id::impactOut, locale::Id::impactAttack) {
        addFaceKnob(transient::attack, locale::Id::impactAttack, {94.0f, 160.0f, 118.0f, 168.0f});
        addFaceKnob(transient::sustain, locale::Id::impactSustain, {94.0f, 364.0f, 118.0f, 168.0f});
        addFaceKnob(transient::mix, locale::Id::impactMix, {988.0f, 160.0f, 118.0f, 168.0f});
        addFaceKnob(transient::output, locale::Id::impactOutput, {988.0f, 364.0f, 118.0f, 168.0f});
        open();
    }
private:
    void paintArt(juce::Graphics& g) override { impact::paint(g, setting(transient::attack), setting(transient::sustain)); }
    locale::Id readoutName() const override { return locale::Id::impactAttack; }
    juce::String readoutValue() const override { return juce::String(setting(transient::attack), 1) + " dB"; }
};

// Doppler for the Frequency Shifter.
class DopplerEditor final : public DrawnEditor {
public:
    explicit DopplerEditor(FrequencyShifterEffect& e)
        : DrawnEditor(e, [] { return doppler::colour(); }, "Doppler", locale::Id::dopplerMove, locale::Id::dopplerBlend, locale::Id::dopplerShift) {
        addFaceKnob(freqshift::shift, locale::Id::dopplerShift, {94.0f, 160.0f, 118.0f, 168.0f});
        addFaceKnob(freqshift::fine, locale::Id::dopplerFine, {94.0f, 364.0f, 118.0f, 168.0f});
        addFaceKnob(freqshift::spread, locale::Id::dopplerSpread, {988.0f, 160.0f, 118.0f, 168.0f});
        addFaceKnob(freqshift::mix, locale::Id::dopplerMix, {988.0f, 364.0f, 118.0f, 168.0f});
        open();
    }
private:
    void paintArt(juce::Graphics& g) override { doppler::paint(g, setting(freqshift::shift) + setting(freqshift::fine)); }
    locale::Id readoutName() const override { return locale::Id::dopplerShift; }
    juce::String readoutValue() const override { return juce::String(setting(freqshift::shift) + setting(freqshift::fine), 1) + " Hz"; }
};

// Reactor Core for the Overdrive.
class ReactorCoreEditor final : public DrawnEditor {
public:
    explicit ReactorCoreEditor(OverdriveEffect& e)
        : DrawnEditor(e, [] { return reactorcore::colour(); }, "Reactor Core", locale::Id::reactorCore, locale::Id::reactorOut, locale::Id::reactorDrive) {
        addFaceKnob(overdrive::drive, locale::Id::reactorDrive, {94.0f, 142.0f, 118.0f, 152.0f});
        addFaceKnob(overdrive::tone, locale::Id::reactorTone, {94.0f, 306.0f, 118.0f, 152.0f});
        addFaceKnob(overdrive::dynamics, locale::Id::reactorDynamics, {94.0f, 470.0f, 118.0f, 152.0f});
        addFaceKnob(overdrive::mix, locale::Id::reactorMix, {988.0f, 160.0f, 118.0f, 168.0f});
        addFaceKnob(overdrive::output, locale::Id::reactorOutput, {988.0f, 364.0f, 118.0f, 168.0f});
        open();
    }
private:
    void paintArt(juce::Graphics& g) override { reactorcore::paint(g, setting(overdrive::drive)); }
    locale::Id readoutName() const override { return locale::Id::reactorDrive; }
    juce::String readoutValue() const override { return juce::String(setting(overdrive::drive), 1) + " dB"; }
};

// Wide Array for the Stereo Imager.
class WideArrayEditor final : public DrawnEditor {
public:
    explicit WideArrayEditor(StereoImagerEffect& e)
        : DrawnEditor(e, [] { return widearray::colour(); }, "Wide Array", locale::Id::arrayWidth, locale::Id::arrayOut, locale::Id::arrayWidth) {
        addFaceKnob(imager::width, locale::Id::arrayWidth, {94.0f, 160.0f, 118.0f, 168.0f});
        addFaceKnob(imager::mix, locale::Id::arrayMix, {988.0f, 160.0f, 118.0f, 168.0f});
        addFaceKnob(imager::output, locale::Id::arrayOutput, {988.0f, 364.0f, 118.0f, 168.0f});
        open();
    }
private:
    void paintArt(juce::Graphics& g) override { widearray::paint(g, setting(imager::width)); }
    locale::Id readoutName() const override { return locale::Id::arrayWidth; }
    juce::String readoutValue() const override { return juce::String(juce::roundToInt(setting(imager::width) * 100.0)) + " %"; }
};

// Night Watch for the Ring Modulator: the carrier and your sound as two orbs, and the wave that leaves.
class NightWatchRingEditor final : public StationEditor {
public:
    explicit NightWatchRingEditor(RingModEffect& e) : StationEditor(e, [] { return nightwatch::ring::pink(); }) {
        for (const auto& [id, name] : knobNames) addStationKnob(id, locale::tr(name));
        speak();
        shownHz = e.carrierHz();
        finishSetup();
    }
    const nightwatch::ring::Picture& screen() const noexcept { return shown; }
    void paint(juce::Graphics& g) override {
        picture.draw(g, getLocalBounds(), board, [this](juce::Graphics& still) { nightwatch::ring::paintStill(still, effect.getName()); });
        nightwatch::ring::paintLive(g, board, shown, shownHz);
    }
    void resized() override {
        board = station::Board::fit(getLocalBounds());
        placeKnob(0, 35.0f, 160.0f, 118.0f, 168.0f, 22.0f); placeKnob(1, 153.0f, 160.0f, 118.0f, 168.0f, 22.0f);
        placeKnob(3, 94.0f, 364.0f, 118.0f, 168.0f, 22.0f);
        placeKnob(2, 988.0f, 132.0f, 118.0f, 138.0f, 22.0f);
    }
    void tick() override {
        namespace skin = nightwatch::ring;
        auto& source = static_cast<RingModEffect&>(effect);
        if (locale::language() != spoken) speak();
        const auto now = source.takeActivity();
        stale = now.fresh ? 0 : std::min(stale + 1, 8);
        auto next = shown;
        if (now.fresh) { next.wave = now.wave; next.push(now.peak); }
        else if (stale > 3) { next.wave.fill(0.0f); next.push(0.0f); }   // no sound is running
        const double hz = source.carrierHz();
        if (!(next == shown)) { shown = next; redraw(skin::display); redraw(skin::beatScreen); }
        if (hz != shownHz) { shownHz = hz; redraw(skin::display); redraw(skin::toneReadout); redraw(skin::footArea); }
        followTheme();
    }
private:
    // The names, in the language in use; it can change while the window is open.
    void speak() {
        spoken = locale::language();
        for (std::size_t k = 0; k < knobs.size(); ++k) knobs[k]->slider.setName(locale::tr(knobNames[k].second));
        picture.redrawNext();
        repaint();
    }
    static constexpr std::array<std::pair<const char*, locale::Id>, 4> knobNames{{{ringmod::frequency, locale::Id::ringFrequency},
                                                                                  {ringmod::fine, locale::Id::ringFine},
                                                                                  {ringmod::width, locale::Id::ringWidth},
                                                                                  {ringmod::mix, locale::Id::ringMix}}};
    nightwatch::ring::Picture shown;
    locale::Language spoken{};
    double shownHz{};
    int stale{};
};

// ---- Saturator ---------------------------------------------------------------------

// The curve as heard: input level (-1..1) against output for the current drive and character.
class ShapeDisplay final : public juce::Component {
public:
    explicit ShapeDisplay(SaturatorEffect& e) : saturatorEffect(e) {}
    // Output for one input level (before tone, mix and output level), as drawn.
    double outputFor(double input) const {
        const auto s = saturatorEffect.settings();
        return dsp::saturate(s.curve, input * dsp::dbToGain(s.driveDb));
    }
    void paint(juce::Graphics& g) override {
        using namespace ui::colours;
        const auto area = getLocalBounds().toFloat();
        g.setColour(inset);
        g.fillRoundedRectangle(area, 6.0f);
        const float w = area.getWidth(), h = area.getHeight();
        const auto toX = [&](double v) { return static_cast<float>((v + 1.0) * 0.5) * w; };
        const auto toY = [&](double v) { return h - static_cast<float>((std::clamp(v, -1.2, 1.2) + 1.2) / 2.4) * h; };
        g.setColour(line);
        g.drawVerticalLine(juce::roundToInt(toX(0.0)), 0.0f, h);
        g.drawHorizontalLine(juce::roundToInt(toY(0.0)), 0.0f, w);
        g.setColour(lineStrong);
        g.drawLine(toX(-1.0), toY(-1.0), toX(1.0), toY(1.0), 1.0f); // clean, for comparison
        juce::Path curve;
        for (int i = 0; i <= 200; ++i) {
            const double in = -1.0 + i * 0.01;
            if (i == 0) curve.startNewSubPath(toX(in), toY(outputFor(in))); else curve.lineTo(toX(in), toY(outputFor(in)));
        }
        g.setColour(accent);
        g.strokePath(curve, juce::PathStrokeType(2.0f));
        ui::drawCaption(g, "In -> out", getLocalBounds().reduced(8, 4).removeFromTop(14), textFaint);
        g.setColour(textDim);
        g.setFont(ui::monoFont(11.0f));
        const auto s = saturatorEffect.settings();
        g.drawText(saturator::characterNames()[static_cast<int>(s.curve)] + "  +" + juce::String(s.driveDb, 1) + " dB",
                   area.reduced(10.0f, 6.0f).toNearestInt(), juce::Justification::topRight);
    }
    juce::Colour accent{juce::Colour(0xffffb547)};
private:
    SaturatorEffect& saturatorEffect;
};

class SaturatorEditor final : public EffectEditor {
public:
    explicit SaturatorEditor(SaturatorEffect& e) : EffectEditor(e, juce::Colour(0xffffb547), 560, 380), shape(e) {
        addAndMakeVisible(shape);
        addKnob(saturator::drive, "Drive"); addKnob(saturator::tone, "Tone"); addKnob(saturator::mix, "Mix"); addKnob(saturator::output, "Level");
        character.addItemList(saturator::characterNames(), 1);
        character.setTitle("Saturation character");
        addAndMakeVisible(character);
        characterAttachment = std::make_unique<Attachments::ComboBoxAttachment>(e.parameters, saturator::character, character);
        follow(character, saturator::character);
        finishSetup();
    }
    ShapeDisplay& display() { return shape; }
    juce::ComboBox& characterBox() { return character; }
    void resized() override {
        auto area = content();
        shape.setBounds(area.removeFromTop(160));
        area.removeFromTop(12);
        character.setBounds(area.removeFromTop(28).removeFromLeft(150));
        area.removeFromTop(8);
        layoutKnobs(area, 0, 4, area.getWidth() / 4);
    }
    void tick() override {
        const auto s = static_cast<SaturatorEffect&>(effect).settings();
        const double key = s.driveDb + static_cast<int>(s.curve) * 1000.0;
        if (key != lastKey) { lastKey = key; shape.repaint(); }
    }
private:
    ShapeDisplay shape;
    juce::ComboBox character;
    std::unique_ptr<Attachments::ComboBoxAttachment> characterAttachment;
    double lastKey{-1.0};
};

class LimiterEditor final : public EffectEditor {
public:
    explicit LimiterEditor(LimiterEffect& e) : EffectEditor(e, juce::Colour(0xffff6f9f), 460, 300), meter(18.0) {
        addAndMakeVisible(meter);
        addKnob(limiter::gain, "Gain"); addKnob(limiter::ceiling, "Ceiling"); addKnob(limiter::release, "Release");
        truePeak.setButtonText("True peak");
        truePeak.setTooltip("Holds the ceiling between samples too, as the export's true-peak meter reads it (ITU-R BS.1770). Use it for the last limiter before export.");
        addAndMakeVisible(truePeak);
        truePeakAttachment = std::make_unique<Attachments::ButtonAttachment>(e.parameters, limiter::truePeak, truePeak);
        follow(truePeak, limiter::truePeak);
        finishSetup();
    }
    juce::ToggleButton& truePeakButton() { return truePeak; }
    void resized() override {
        auto area = content();
        meter.setBounds(area.removeFromRight(80));
        area.removeFromRight(12);
        const int cell = area.getWidth() / 3;
        layoutKnobs(area.removeFromTop(150).withTrimmedTop(8), 0, 3, cell);
        truePeak.setBounds(area.removeFromTop(32).removeFromLeft(140));
        noteArea = area.withTrimmedTop(6);
    }
    void paint(juce::Graphics& g) override {
        EffectEditor::paint(g);
        g.setColour(ui::colours::textFaint);
        g.setFont(ui::font(12.0f));
        g.drawFittedText(truePeak.getToggleState()
                             ? "True peak: the level between samples is held to the ceiling too, so the export reports it in dBTP. The 2 ms look-ahead adds latency, which Alien Studio compensates on every other track."
                             : "Sample peaks never pass the ceiling; the level between samples can. The 2 ms look-ahead adds latency, which Alien Studio compensates on every other track.",
                         noteArea, juce::Justification::topLeft, 3);
    }
    void tick() override { meter.setReduction(static_cast<LimiterEffect&>(effect).gainReductionDb()); }
private:
    ReductionMeter meter;
    juce::ToggleButton truePeak;
    std::unique_ptr<Attachments::ButtonAttachment> truePeakAttachment;
    juce::Rectangle<int> noteArea;
};

// The Limiter's Field Station face (RoswellBenchSkin.h): the ceiling is a hangar door over the level going out.
class RoswellLimiterEditor final : public StationEditor {
public:
    explicit RoswellLimiterEditor(LimiterEffect& e) : StationEditor(e, [] { return ui::colours::danger; }) {
        for (const auto& [id, name] : knobNames) addStationKnob(id, locale::tr(name));
        truePeak.setTitle(locale::tr(locale::Id::limiterTruePeak));
        addAndMakeVisible(truePeak);
        truePeakAttachment = std::make_unique<Attachments::ButtonAttachment>(e.parameters, limiter::truePeak, truePeak);
        follow(truePeak, limiter::truePeak);
        speak();
        shownCeiling = e.settings().ceilingDb;
        finishSetup();
    }
    juce::ToggleButton& truePeakButton() { return truePeak; }
    const roswellbench::History& bars() const noexcept { return history; }
    void paint(juce::Graphics& g) override {
        picture.draw(g, getLocalBounds(), board, [this](juce::Graphics& still) { roswellbench::paintStill(still, effect.getName()); });
        roswellbench::paintLive(g, board, history, shownCeiling, shownTruePeak);
    }
    void resized() override {
        board = station::Board::fit(getLocalBounds());
        placeKnob(0, 35.0f, 160.0f, 118.0f, 168.0f, 22.0f); placeKnob(1, 153.0f, 160.0f, 118.0f, 168.0f, 22.0f);
        placeKnob(2, 94.0f, 364.0f, 118.0f, 168.0f, 22.0f);
        const auto& t = roswellbench::truePeakArea;
        truePeak.setBounds(board.place(t.getX(), t.getY(), t.getWidth(), t.getHeight()));
    }
    void tick() override {
        auto& source = static_cast<LimiterEffect&>(effect);
        if (locale::language() != spoken) speak();
        if (const auto now = source.takeActivity(); now.fresh) {
            peak = std::max(peak, now.output);
            held = std::max(held, now.heldDb);
        }
        const auto settings = source.settings();
        if (settings.ceilingDb != shownCeiling) {
            shownCeiling = settings.ceilingDb;
            redraw(roswellbench::display); redraw(roswellbench::footArea);
        }
        if (settings.truePeak != shownTruePeak) { shownTruePeak = settings.truePeak; redraw(roswellbench::noteArea); }
        if (++ticks >= roswellbench::ticksPerColumn) {
            const auto before = history;
            history.push(peak, held);
            ticks = 0; peak = 0.0f; held = 0.0f;
            if (!(before == history))
                for (const auto& part : {roswellbench::display, roswellbench::heldGraph, roswellbench::heldReadout}) redraw(part);
        }
        followTheme();
    }
private:
    // The names, in the language in use; it can change while the window is open.
    void speak() {
        spoken = locale::language();
        for (std::size_t k = 0; k < knobs.size(); ++k) knobs[k]->slider.setName(locale::tr(knobNames[k].second));
        truePeak.setButtonText(locale::tr(locale::Id::limiterTruePeak));
        truePeak.setTooltip(locale::tr(locale::Id::limiterTruePeakHint));
        picture.redrawNext();
        repaint();
    }
    static constexpr std::array<std::pair<const char*, locale::Id>, 3> knobNames{{{limiter::ceiling, locale::Id::limiterCeiling},
                                                                                  {limiter::gain, locale::Id::limiterGain},
                                                                                  {limiter::release, locale::Id::limiterRelease}}};
    juce::ToggleButton truePeak;
    std::unique_ptr<Attachments::ButtonAttachment> truePeakAttachment;
    roswellbench::History history;
    locale::Language spoken{};
    double shownCeiling{};
    bool shownTruePeak{};
    float peak{}, held{};
    int ticks{};
};

// ---- Time-based -----------------------------------------------------------------------

// Bars for the first repeats, decaying with the feedback setting; they alternate
// sides in ping-pong mode.
class EchoDisplay final : public juce::Component {
public:
    explicit EchoDisplay(DelayEffect& e) : delayEffect(e) {}
    void paint(juce::Graphics& g) override {
        using namespace ui::colours;
        const auto area = getLocalBounds().toFloat();
        g.setColour(inset);
        g.fillRoundedRectangle(area, 6.0f);
        const auto& p = delayEffect.parameters;
        const double fb = plainValue(*p.getParameter(delay::feedback));
        const bool ping = plainValue(*p.getParameter(delay::pingPong)) > 0.5;
        const int count = 8;
        const float slot = (area.getWidth() - 24.0f) / static_cast<float>(count + 1);
        for (int i = 0; i <= count; ++i) {
            const double level = i == 0 ? 1.0 : std::pow(fb, i - 1) * 0.9;
            const float h = static_cast<float>(level) * (area.getHeight() - 36.0f);
            const bool right = ping && (i % 2 == 0) && i > 0 ? true : false;
            auto bar = juce::Rectangle<float>(12.0f + slot * i + slot * 0.2f, area.getBottom() - 12.0f - h, slot * 0.6f, h);
            g.setColour((i == 0 ? textFaint : right ? solo : mute).withAlpha(i == 0 ? 0.6f : 0.9f));
            g.fillRoundedRectangle(bar, 2.0f);
        }
        ui::drawCaption(g, ping ? "Repeats - ping-pong" : "Repeats", getLocalBounds().reduced(8, 4).removeFromTop(14), textFaint);
    }
private:
    DelayEffect& delayEffect;
};

class DelayEditor final : public EffectEditor {
public:
    explicit DelayEditor(DelayEffect& e) : EffectEditor(e, ui::colours::solo, 620, 340), echoes(e) {
        addAndMakeVisible(echoes);
        timeKnob = &addKnob(delay::time, "Time");
        addKnob(delay::feedback, "Feedback"); addKnob(delay::tone, "Tone"); addKnob(delay::mix, "Mix");
        sync.setButtonText("Tempo sync"); pingPong.setButtonText("Ping-pong");
        addAndMakeVisible(sync); addAndMakeVisible(pingPong); addAndMakeVisible(division);
        division.addItemList(juce::StringArray{"1/16", "1/8 triplet", "1/8", "1/8 dotted", "1/4", "1/4 dotted", "1/2", "1 bar"}, 1);
        syncAttachment = std::make_unique<Attachments::ButtonAttachment>(e.parameters, delay::sync, sync);
        pingAttachment = std::make_unique<Attachments::ButtonAttachment>(e.parameters, delay::pingPong, pingPong);
        divisionAttachment = std::make_unique<Attachments::ComboBoxAttachment>(e.parameters, delay::division, division);
        follow(sync, delay::sync); follow(pingPong, delay::pingPong); follow(division, delay::division);
        sync.onStateChange = [this] { updateEnabled(); };
        updateEnabled();
        finishSetup();
    }
    juce::ToggleButton& syncButton() { return sync; }
    void tick() override {
        updateEnabled(); // a silent refresh of the sync switch does not call onStateChange
        const double key = plainValue(*effect.parameters.getParameter(delay::feedback)) + (pingPong.getToggleState() ? 10.0 : 0.0);
        if (key != lastKey) { lastKey = key; echoes.repaint(); }
    }
    void resized() override {
        auto area = content();
        echoes.setBounds(area.removeFromTop(120));
        area.removeFromTop(12);
        auto row = area.removeFromTop(32);
        sync.setBounds(row.removeFromLeft(130)); division.setBounds(row.removeFromLeft(130)); row.removeFromLeft(12); pingPong.setBounds(row.removeFromLeft(130));
        area.removeFromTop(8);
        layoutKnobs(area, 0, 4, area.getWidth() / 4);
    }
private:
    void updateEnabled() { const bool on = sync.getToggleState(); timeKnob->setEnabledLook(!on); division.setEnabled(on); }
    EchoDisplay echoes;
    double lastKey{-1.0};
    Knob* timeKnob{};
    juce::ToggleButton sync, pingPong;
    juce::ComboBox division;
    std::unique_ptr<Attachments::ButtonAttachment> syncAttachment, pingAttachment;
    std::unique_ptr<Attachments::ComboBoxAttachment> divisionAttachment;
};

// Shape of the decay for the current size and pre-delay.
class DecayDisplay final : public juce::Component {
public:
    explicit DecayDisplay(ReverbEffect& e) : reverbEffect(e) {}
    void paint(juce::Graphics& g) override {
        using namespace ui::colours;
        const auto area = getLocalBounds().toFloat();
        g.setColour(inset);
        g.fillRoundedRectangle(area, 6.0f);
        const auto& p = reverbEffect.parameters;
        const double size = plainValue(*p.getParameter(reverb::size)), pre = plainValue(*p.getParameter(reverb::preDelay));
        const double tail = ReverbEffect::tailSecondsFor(size, pre), span = std::max(tail * 1.1, 0.5);
        const float preX = static_cast<float>(pre * 0.001 / span) * area.getWidth();
        juce::Path decay;
        decay.startNewSubPath(0.0f, area.getBottom() - 10.0f);
        decay.lineTo(preX, area.getBottom() - 10.0f);
        decay.lineTo(preX, 24.0f);
        for (int x = 0; x <= 100; ++x) {
            const double t = (pre * 0.001) + (tail - pre * 0.001) * x / 100.0;
            const float px = static_cast<float>(t / span) * area.getWidth();
            const float level = static_cast<float>(std::pow(10.0, -3.0 * x / 100.0)); // -60 dB over the tail
            decay.lineTo(px, area.getBottom() - 10.0f - level * (area.getHeight() - 34.0f));
        }
        g.setColour(accent.withAlpha(0.18f));
        juce::Path filled(decay); filled.lineTo(area.getWidth() * static_cast<float>(tail / span), area.getBottom() - 10.0f); filled.closeSubPath();
        g.fillPath(filled);
        g.setColour(accent);
        g.strokePath(decay, juce::PathStrokeType(2.0f));
        g.setColour(textDim);
        g.setFont(ui::monoFont(11.0f));
        g.drawText("~" + juce::String(tail, 1) + " s tail", area.reduced(10.0f, 6.0f).toNearestInt(), juce::Justification::topRight);
        ui::drawCaption(g, "Decay", getLocalBounds().reduced(8, 4).removeFromTop(14), textFaint);
    }
    juce::Colour accent{juce::Colour(0xff9d85ff)};
private:
    ReverbEffect& reverbEffect;
};

class ReverbEditor final : public EffectEditor {
public:
    explicit ReverbEditor(ReverbEffect& e) : EffectEditor(e, juce::Colour(0xff9d85ff), 560, 340), decay(e) {
        addAndMakeVisible(decay);
        addKnob(reverb::size, "Size"); addKnob(reverb::damping, "Damping"); addKnob(reverb::width, "Width");
        addKnob(reverb::preDelay, "Pre-delay"); addKnob(reverb::mix, "Mix");
        finishSetup();
    }
    void resized() override {
        auto area = content();
        decay.setBounds(area.removeFromTop(130));
        area.removeFromTop(14);
        layoutKnobs(area, 0, 5, area.getWidth() / 5);
    }
    void tick() override {
        const auto& p = effect.parameters;
        const double key = plainValue(*p.getParameter(reverb::size)) * 7.0 + plainValue(*p.getParameter(reverb::preDelay));
        if (key != lastKey) { lastKey = key; decay.repaint(); }
    }
private:
    DecayDisplay decay;
    double lastKey{-1.0};
};

// Hollow Moon's room: the wall can be taken anywhere and dragged to change Size.
class HollowMoonRoom final : public juce::Component {
public:
    explicit HollowMoonRoom(ReverbEffect& e) : size(*e.parameters.getParameter(reverb::size)) {}
    void layOut(const station::Board& now) {
        board = now;
        const auto& r = hollowmoon::glass;
        setBounds(board.place(r.getX(), r.getY(), r.getWidth(), r.getHeight()));
    }
    void show(const hollowmoon::Settings& settings, const hollowmoon::Decay& decay) { shown = settings; dying = decay; repaint(); }
    void paint(juce::Graphics& g) override {
        g.addTransform(juce::AffineTransform::translation(-getPosition().toFloat()));
        {
            juce::Graphics::ScopedSaveState state(g);
            g.addTransform(board.transform());
            hollowmoon::paintHollow(g, shown, dying, dragging || over);
        }
        hollowmoon::paintHint(g, board);
    }
    void mouseMove(const juce::MouseEvent& e) override { hover(onWall(e.position)); }
    void mouseExit(const juce::MouseEvent&) override { hover(false); }
    void mouseDown(const juce::MouseEvent& e) override {
        dragging = onWall(e.position);
        if (!dragging) return;
        grip = hollowmoon::gauge(onBoard(e.position)) - hollowmoon::reachFor(plainValue(size));   // so the wall does not jump to the pointer
        size.beginChangeGesture();
        repaint();
    }
    void mouseDrag(const juce::MouseEvent& e) override {
        if (!dragging || e.position == e.mouseDownPosition) return;
        size.setValueNotifyingHost(size.convertTo0to1(static_cast<float>(hollowmoon::sizeFor(hollowmoon::gauge(onBoard(e.position)) - grip))));
    }
    void mouseUp(const juce::MouseEvent& e) override {
        if (!std::exchange(dragging, false)) return;
        size.endChangeGesture();
        hover(onWall(e.position));
        repaint();
    }
    void mouseDoubleClick(const juce::MouseEvent& e) override {
        if (!onWall(e.position)) return;
        size.beginChangeGesture(); size.setValueNotifyingHost(size.getDefaultValue()); size.endChangeGesture();
    }
private:
    juce::Point<float> onBoard(juce::Point<float> p) const { return (p + getPosition().toFloat()) / board.scale; }
    // Within 14 pixels of the wall, measured on the line to the moon's middle.
    bool onWall(juce::Point<float> p) const {
        const auto at = onBoard(p);
        const float gauge = hollowmoon::gauge(at);
        return gauge > 0.0f && at.getDistanceFrom(hollowmoon::moon) * std::abs(1.0f - hollowmoon::reachFor(plainValue(size)) / gauge) * board.scale < 14.0f;
    }
    void hover(bool now) {
        if (std::exchange(over, now) == now) return;
        setMouseCursor(now ? juce::MouseCursor::DraggingHandCursor : juce::MouseCursor::NormalCursor);
        repaint();
    }
    juce::RangedAudioParameter& size;
    station::Board board;
    hollowmoon::Settings shown;
    hollowmoon::Decay dying;
    float grip{};
    bool dragging{}, over{};
};

// The Reverb's Field Station face (HollowMoonSkin.h): the hollow is as big as Size, and the trace is how the reverb dies away.
class HollowMoonEditor final : public StationEditor {
public:
    explicit HollowMoonEditor(ReverbEffect& e) : StationEditor(e, hollowmoon::moonlight), room(e) {
        addAndMakeVisible(room);
        for (auto [id, name] : std::initializer_list<std::pair<const char*, const char*>>{
                 {reverb::size, "Size"}, {reverb::damping, "Damping"}, {reverb::width, "Width"}, {reverb::preDelay, "Pre-delay"}, {reverb::mix, "Mix"}})
            addStationKnob(id, name);
        followSettings();
        finishSetup();
    }
    void paint(juce::Graphics& g) override {
        picture.draw(g, getLocalBounds(), board, [this](juce::Graphics& still) { hollowmoon::paintStill(still, effect.getName()); });
        hollowmoon::paintLive(g, board, decay);
    }
    void resized() override {
        board = station::Board::fit(getLocalBounds());
        room.layOut(board);
        placeKnob(0, 884.0f, 138.0f, 180.0f, 186.0f, 24.0f);
        std::size_t i = 1;
        for (const auto& [x, width] : std::initializer_list<std::pair<float, float>>{{774.0f, 95.0f}, {870.0f, 95.0f}, {966.0f, 111.0f}, {1078.0f, 95.0f}})   // Pre-delay is the longest name
            placeKnob(i++, x, 341.0f, width, 116.0f, 18.0f);
    }
    void tick() override { followSettings(); followTheme(); }
    HollowMoonRoom& hollow() { return room; }
    double ringsFor() const noexcept { return decay.ringsFor(); }
private:
    void followSettings() {
        const auto now = [this](const char* id) { return static_cast<double>(plainValue(*effect.parameters.getParameter(id))); };
        const hollowmoon::Settings settings{now(reverb::size), now(reverb::damping), now(reverb::width), now(reverb::preDelay), now(reverb::mix)};
        if (settings == shown) return;
        const bool sameSound = settings.size == shown.size && settings.damping == shown.damping && settings.preDelayMs == shown.preDelayMs;
        shown = settings;
        if (!sameSound) {
            decay = hollowmoon::Decay(settings.size, settings.damping, settings.preDelayMs);
            redraw(hollowmoon::trace);
            redraw(hollowmoon::readout);
            redraw({40.0f, 660.0f, 520.0f, 36.0f});
        }
        room.show(shown, decay);
    }
    HollowMoonRoom room;
    hollowmoon::Settings shown{-1.0};   // nothing drawn yet
    hollowmoon::Decay decay;
};

// ---- Filter ------------------------------------------------------------------------------

namespace filtermap {
inline constexpr double topDb = 18.0, bottomDb = -42.0;
inline float gainToY(double db, float height) { return height * static_cast<float>((topDb - std::clamp(db, bottomDb, topDb)) / (topDb - bottomDb)); }
} // namespace filtermap

// Response curve with one handle at the cutoff: drag sideways for the cutoff, up and down
// for the resonance (the mouse wheel also changes it); double-click resets both.
// A Field Station face draws its own picture over this and keeps the handle and the mouse.
class FilterCurve : public juce::Component {
public:
    explicit FilterCurve(FilterEffect& e)
        : filterEffect(e), cutoff(e.parameters.getParameter(filter::cutoff)), resonance(e.parameters.getParameter(filter::resonance)) {}
    // Response of the filtered path at one frequency, in dB.
    double responseDb(double hz) const {
        return dsp::MultimodeFilter::responseDb(filterEffect.settings(), hz, filterEffect.currentSampleRate());
    }
    // Where the scales are drawn: all of the curve, unless a face leaves a margin round them.
    virtual juce::Rectangle<float> plot() const { return getLocalBounds().toFloat(); }
    juce::Point<float> handlePosition() const {
        const double hz = filterEffect.settings().frequency;
        const auto area = plot();
        return {area.getX() + eqmap::frequencyToX(hz, area.getWidth()), area.getY() + filtermap::gainToY(responseDb(hz), area.getHeight())};
    }
    bool held() const noexcept { return dragging; }
    // Sets the cutoff and resonance together (what dragging the handle does).
    void moveHandle(double hz, double q) {
        set(cutoff, hz); set(resonance, q);
        repaint();
    }
    void paint(juce::Graphics& g) override {
        using namespace ui::colours;
        const auto area = getLocalBounds().toFloat();
        const float w = area.getWidth(), h = area.getHeight();
        g.setColour(inset);
        g.fillRoundedRectangle(area, 6.0f);
        g.setFont(ui::monoFont(10.0f));
        for (double hz : {50.0, 100.0, 200.0, 500.0, 1000.0, 2000.0, 5000.0, 10000.0}) {
            const float x = eqmap::frequencyToX(hz, w);
            g.setColour(line);
            g.drawVerticalLine(juce::roundToInt(x), 0.0f, h);
            g.setColour(textFaint);
            g.drawText(hz >= 1000.0 ? juce::String(static_cast<int>(hz / 1000.0)) + "k" : juce::String(static_cast<int>(hz)),
                       juce::Rectangle<float>(x + 3.0f, h - 14.0f, 40.0f, 12.0f), juce::Justification::left);
        }
        for (double db : {-36.0, -24.0, -12.0, 0.0, 12.0}) {
            const float y = filtermap::gainToY(db, h);
            g.setColour(db == 0.0 ? lineStrong : line);
            g.drawHorizontalLine(juce::roundToInt(y), 0.0f, w);
            g.setColour(textFaint);
            g.drawText((db > 0 ? "+" : "") + juce::String(static_cast<int>(db)), juce::Rectangle<float>(3.0f, y - 12.0f, 28.0f, 12.0f), juce::Justification::left);
        }
        juce::Path curve;
        for (int x = 0; x <= getWidth(); x += 2) {
            const float y = filtermap::gainToY(responseDb(eqmap::xToFrequency(static_cast<float>(x), w)), h);
            if (x == 0) curve.startNewSubPath(0.0f, y); else curve.lineTo(static_cast<float>(x), y);
        }
        juce::Path fill(curve);
        fill.lineTo(w, h); fill.lineTo(0.0f, h); fill.closeSubPath();
        g.setColour(accent.withAlpha(0.14f));
        g.fillPath(fill);
        g.setColour(accent);
        g.strokePath(curve, juce::PathStrokeType(2.0f, juce::PathStrokeType::curved));
        const auto p = handlePosition();
        g.setColour(juce::Colours::black.withAlpha(0.5f));
        g.fillEllipse(juce::Rectangle<float>(16.0f, 16.0f).withCentre(p.translated(0.0f, 1.0f)));
        g.setColour(accent.withMultipliedBrightness(dragging ? 1.3f : 1.0f));
        g.fillEllipse(juce::Rectangle<float>(14.0f, 14.0f).withCentre(p));
        g.setColour(textDim);
        g.drawText(filter::modeNames()[static_cast<int>(filterEffect.settings().mode)] + "  " + formatFrequency(static_cast<float>(filterEffect.settings().frequency)),
                   area.reduced(10.0f, 6.0f).toNearestInt(), juce::Justification::topRight);
    }
    void mouseDown(const juce::MouseEvent& e) override {
        dragging = true;
        startResonance = resonance->getValue();
        cutoff->beginChangeGesture(); resonance->beginChangeGesture();
        mouseDrag(e);
    }
    void mouseDrag(const juce::MouseEvent& e) override {
        if (!dragging) return;
        const auto area = plot();
        const float up = static_cast<float>(e.getDistanceFromDragStartY()) / std::max(1.0f, area.getHeight());
        cutoff->setValueNotifyingHost(cutoff->convertTo0to1(static_cast<float>(eqmap::xToFrequency(e.position.x - area.getX(), std::max(1.0f, area.getWidth())))));
        resonance->setValueNotifyingHost(std::clamp(startResonance - up, 0.0f, 1.0f));
        repaint();
    }
    void mouseUp(const juce::MouseEvent&) override {
        if (dragging) { cutoff->endChangeGesture(); resonance->endChangeGesture(); }
        dragging = false;
        repaint();
    }
    void mouseDoubleClick(const juce::MouseEvent&) override {
        for (auto* p : {cutoff, resonance}) { p->beginChangeGesture(); p->setValueNotifyingHost(p->getDefaultValue()); p->endChangeGesture(); }
    }
    void mouseWheelMove(const juce::MouseEvent& e, const juce::MouseWheelDetails& wheel) override {
        if (!ui::wheelMovesControls) { juce::Component::mouseWheelMove(e, wheel); return; }
        resonance->beginChangeGesture();
        resonance->setValueNotifyingHost(std::clamp(resonance->getValue() + wheel.deltaY * 0.15f, 0.0f, 1.0f));
        resonance->endChangeGesture();
    }
    juce::Colour accent{juce::Colour(0xff4fe0b6)};
protected:
    FilterEffect& filterEffect;
private:
    static void set(juce::RangedAudioParameter* p, double v) { p->beginChangeGesture(); p->setValueNotifyingHost(p->convertTo0to1(static_cast<float>(v))); p->endChangeGesture(); }
    juce::RangedAudioParameter *cutoff, *resonance;
    float startResonance{};
    bool dragging{false};
};

class FilterEditor final : public EffectEditor {
public:
    explicit FilterEditor(FilterEffect& e) : EffectEditor(e, juce::Colour(0xff4fe0b6), 560, 390), curve(e) {
        addAndMakeVisible(curve);
        addKnob(filter::cutoff, "Cutoff"); addKnob(filter::resonance, "Resonance"); addKnob(filter::mix, "Mix"); addKnob(filter::output, "Level");
        mode.addItemList(filter::modeNames(), 1); slope.addItemList(filter::slopeNames(), 1);
        mode.setTitle("Filter mode"); slope.setTitle("Filter slope");
        addAndMakeVisible(mode); addAndMakeVisible(slope);
        modeAttachment = std::make_unique<Attachments::ComboBoxAttachment>(e.parameters, filter::mode, mode);
        slopeAttachment = std::make_unique<Attachments::ComboBoxAttachment>(e.parameters, filter::slope, slope);
        follow(mode, filter::mode); follow(slope, filter::slope);
        finishSetup();
    }
    FilterCurve& response() { return curve; }
    juce::ComboBox& modeBox() { return mode; }
    juce::ComboBox& slopeBox() { return slope; }
    void resized() override {
        auto area = content();
        curve.setBounds(area.removeFromTop(170));
        area.removeFromTop(12);
        auto row = area.removeFromTop(28);
        mode.setBounds(row.removeFromLeft(150)); row.removeFromLeft(12); slope.setBounds(row.removeFromLeft(130));
        area.removeFromTop(8);
        layoutKnobs(area, 0, 4, area.getWidth() / 4);
    }
    void tick() override {
        const auto s = static_cast<FilterEffect&>(effect).settings();
        const double key = s.frequency + s.resonance * 1.0e5 + static_cast<int>(s.mode) * 1.0e7 + (s.steep ? 1.0e8 : 0.0);
        if (key != lastKey) { lastKey = key; curve.repaint(); }
    }
private:
    FilterCurve curve;
    juce::ComboBox mode, slope;
    std::unique_ptr<Attachments::ComboBoxAttachment> modeAttachment, slopeAttachment;
    double lastKey{-1.0};
};

// The Saucer Bay scope: the Filter's curve and its handle, drawn as a radar scope (SaucerBaySkin.h). It covers
// the glass of the display, and only the round scope takes the mouse.
class SaucerBayScope final : public FilterCurve, public juce::SettableTooltipClient {
public:
    explicit SaucerBayScope(FilterEffect& e) : FilterCurve(e) {}
    float scale{1.0f};   // the board's
    juce::Rectangle<float> plot() const override { return (saucerbay::plot - saucerbay::glass.getPosition()) * scale; }
    bool hitTest(int x, int y) override {
        const auto centre = (juce::Point<float>(saucerbay::centreX, saucerbay::centreY) - saucerbay::glass.getPosition()) * scale;
        return juce::Point<int>(x, y).toFloat().getDistanceFrom(centre) <= saucerbay::radius * scale;
    }
    void paint(juce::Graphics& g) override {
        const auto settings = filterEffect.settings();
        const double rate = filterEffect.currentSampleRate();
        const auto corner = getPosition().toFloat();   // in the window, where the still picture has the glass
        {
            juce::Graphics::ScopedSaveState state(g);
            g.addTransform(juce::AffineTransform::scale(scale).translated(-corner.x, -corner.y));
            saucerbay::paintScope(g, settings, rate, held() || isMouseOver());
        }
        saucerbay::paintScopeWords(g, scale, corner, settings, rate, filter::slopeNames()[settings.steep ? 1 : 0]);
    }
    void mouseEnter(const juce::MouseEvent&) override { repaint(); }
    void mouseExit(const juce::MouseEvent&) override { repaint(); }
};

// The Filter's Field Station face (SaucerBaySkin.h): the standard window's controls round a radar scope.
class SaucerBayEditor final : public StationEditor {
public:
    explicit SaucerBayEditor(FilterEffect& e) : StationEditor(e, saucerbay::lamp), scope(e) {
        for (const auto& [id, name] : knobNames) addStationKnob(id, locale::tr(name));
        addAndMakeVisible(scope);
        mode.addItemList(saucerbay::modeNames(), 1); slope.addItemList(filter::slopeNames(), 1);
        mode.setTitle("Filter mode"); slope.setTitle("Filter slope");
        for (auto* box : {&mode, &slope}) { box->setLookAndFeel(&chooserLook); addAndMakeVisible(*box); }
        modeAttachment = std::make_unique<Attachments::ComboBoxAttachment>(e.parameters, filter::mode, mode);
        slopeAttachment = std::make_unique<Attachments::ComboBoxAttachment>(e.parameters, filter::slope, slope);
        follow(mode, filter::mode); follow(slope, filter::slope);
        speak();
        followSettings();
        finishSetup();
    }
    SaucerBayScope& response() { return scope; }
    juce::ComboBox& modeBox() { return mode; }
    juce::ComboBox& slopeBox() { return slope; }
    juce::Point<float> contactPlace() const {   // on the board
        const auto& source = static_cast<FilterEffect&>(effect);
        return saucerbay::contactPlace(source.settings(), source.currentSampleRate());
    }
    void paint(juce::Graphics& g) override {
        picture.draw(g, getLocalBounds(), board, [this](juce::Graphics& still) { saucerbay::paintStill(still, effect.getName()); });
        saucerbay::paintLive(g, board, figures);
    }
    void resized() override {
        namespace skin = saucerbay;
        board = station::Board::fit(getLocalBounds());
        const auto place = [this](juce::Rectangle<float> r) { return board.place(r.getX(), r.getY(), r.getWidth(), r.getHeight()); };
        for (std::size_t k = 0; k < knobs.size(); ++k) {
            const auto r = skin::knobArea(k);
            placeKnob(k, r.getX(), r.getY(), r.getWidth(), r.getHeight(), 22.0f);
        }
        scope.scale = chooserLook.scale = board.scale;
        scope.setBounds(place(skin::glass));
        mode.setBounds(place(skin::modeBox)); slope.setBounds(place(skin::slopeBox));
    }
    void tick() override {
        if (locale::language() != spoken) speak();
        followSettings();
        if (chooserLook.follow()) repaint();   // the theme changed
        followTheme();
    }
private:
    // The names, in the language in use; it can change while the window is open.
    void speak() {
        spoken = locale::language();
        for (std::size_t k = 0; k < knobs.size(); ++k) knobs[k]->slider.setName(locale::tr(knobNames[k].second));
        const auto modes = saucerbay::modeNames();
        const int chosen = mode.getSelectedItemIndex();
        for (int i = 0; i < modes.size(); ++i) mode.changeItemText(i + 1, modes[i]);
        mode.setSelectedItemIndex(chosen, juce::dontSendNotification);   // so the box reads out the new name
        scope.setTitle(locale::tr(locale::Id::bayScope));
        scope.setTooltip(locale::tr(locale::Id::bayHint));
        repaint();
    }
    void followSettings() {
        namespace skin = saucerbay;
        const auto& source = static_cast<FilterEffect&>(effect);
        const auto s = source.settings();
        const double rate = source.currentSampleRate();
        if (drawn && s.mode == shown.mode && s.steep == shown.steep && s.frequency == shown.frequency && s.resonance == shown.resonance && rate == shownRate) return;
        const skin::Figures next{skin::cutoffText(s.frequency), skin::peakText(skin::peakDb(s, rate)), skin::ringText(skin::ringSeconds(s))};
        if (next.cutoff != figures.cutoff) { redraw(skin::readout); redraw(skin::footArea); }
        if (next.peak != figures.peak || next.rings != figures.rings) redraw(skin::reading);
        figures = next; shown = s; shownRate = rate; drawn = true;
        scope.repaint();
    }
    static constexpr std::array<std::pair<const char*, locale::Id>, 4> knobNames{{{filter::cutoff, locale::Id::bayCutoff}, {filter::resonance, locale::Id::bayResonance},
                                                                                  {filter::mix, locale::Id::bayMix}, {filter::output, locale::Id::bayLevel}}};
    SaucerBayScope scope;
    saucerbay::ChooserLook chooserLook;   // before the boxes that wear it
    juce::ComboBox mode, slope;
    std::unique_ptr<Attachments::ComboBoxAttachment> modeAttachment, slopeAttachment;
    saucerbay::Settings shown;
    saucerbay::Figures figures;
    double shownRate{};
    locale::Language spoken{locale::language()};
    bool drawn{};
};

class ChorusEditor final : public EffectEditor {
public:
    explicit ChorusEditor(ChorusEffect& e) : EffectEditor(e, ui::colours::accent, 420, 220) {
        addKnob(chorus::rate, "Rate"); addKnob(chorus::depth, "Depth"); addKnob(chorus::mix, "Mix"); finishSetup();
    }
    void resized() override { auto area = content(); layoutKnobs(area, 0, 3, area.getWidth() / 3); }
};

// The Chorus's Field Station face (SaucerBayChorusSkin.h): the standard window's three knobs round a sky in which
// each voice is a craft in orbit.
class SaucerBayChorusEditor final : public StationEditor {
public:
    explicit SaucerBayChorusEditor(ChorusEffect& e) : StationEditor(e, bayorbit::lamp) {
        for (const auto& [id, name] : knobNames) addStationKnob(id, locale::tr(name));
        followSettings();
        finishSetup();
    }
    double sweep() const noexcept { return flown; }   // how far through a trip the craft are drawn, 0 to 1
    juce::Point<float> craftPlace(int voice) const { return bayorbit::craftPlace(shown, flown, voice); }   // on the board
    void paint(juce::Graphics& g) override {
        picture.draw(g, getLocalBounds(), board, [this](juce::Graphics& still) { bayorbit::paintStill(still, effect.getName()); });
        bayorbit::paintLive(g, board, figures, shown, flown);
    }
    void resized() override {
        board = station::Board::fit(getLocalBounds());
        for (std::size_t k = 0; k < knobs.size(); ++k) {
            const auto r = bayorbit::knobArea(k);
            placeKnob(k, r.getX(), r.getY(), r.getWidth(), r.getHeight(), 22.0f);
        }
    }
    void tick() override {
        if (locale::language() != spoken) speak();
        followSettings();
        if (const double now = static_cast<ChorusEffect&>(effect).sweepPosition(); now != flown) {   // it only moves while sound runs
            flown = now;
            redraw(bayorbit::display);
            redraw(bayorbit::pair);
        }
        followTheme();
    }
private:
    // The names, in the language in use; it can change while the window is open.
    void speak() {
        spoken = locale::language();
        for (std::size_t k = 0; k < knobs.size(); ++k) knobs[k]->slider.setName(locale::tr(knobNames[k].second));
        figures = bayorbit::figuresFor(shown);
        repaint();
    }
    void followSettings() {
        namespace skin = bayorbit;
        const auto settings = skin::tidy(static_cast<ChorusEffect&>(effect).settings());
        if (drawn && skin::same(settings, shown)) return;
        shown = settings;
        drawn = true;
        figures = skin::figuresFor(settings);
        for (const auto& part : {skin::display, skin::readout, skin::reading, skin::pair, skin::fleetPlate, skin::footArea}) redraw(part);
    }
    static constexpr std::array<std::pair<const char*, locale::Id>, 3> knobNames{{{chorus::rate, locale::Id::orbitRate}, {chorus::depth, locale::Id::orbitDepth}, {chorus::mix, locale::Id::bayMix}}};
    bayorbit::Settings shown;
    bayorbit::Figures figures;
    double flown{};
    locale::Language spoken{locale::language()};
    bool drawn{};
};

class PhaserEditor final : public EffectEditor {
public:
    explicit PhaserEditor(PhaserEffect& e) : EffectEditor(e, ui::colours::solo, 520, 220) {
        addKnob(phaser::rate, "Rate"); addKnob(phaser::depth, "Depth"); addKnob(phaser::feedback, "Feedback"); addKnob(phaser::mix, "Mix"); finishSetup();
    }
    void resized() override { auto area = content(); layoutKnobs(area, 0, 4, area.getWidth() / 4); }
};

class TransientEditor final : public EffectEditor {
public:
    explicit TransientEditor(TransientEffect& e) : EffectEditor(e, ui::colours::accent, 520, 220) {
        addKnob(transient::attack, "Attack"); addKnob(transient::sustain, "Sustain");
        addKnob(transient::mix, "Mix"); addKnob(transient::output, "Output"); finishSetup();
    }
    void resized() override { auto area = content(); layoutKnobs(area, 0, 4, area.getWidth() / 4); }
};

class BitCrusherEditor final : public EffectEditor {
public:
    explicit BitCrusherEditor(BitCrusherEffect& e) : EffectEditor(e, ui::colours::accent, 420, 220) {
        addKnob(crusher::bits, "Bits"); addKnob(crusher::reduction, "Reduction"); addKnob(crusher::mix, "Mix"); finishSetup();
    }
    void resized() override { auto area = content(); layoutKnobs(area, 0, 3, area.getWidth() / 3); }
};

// The Bit Crusher's Field Station face (BlurryEvidenceSkin.h): a photo and a test tone, crushed as the effect crushes the sound.
class BlurryEvidenceEditor final : public StationEditor {
public:
    explicit BlurryEvidenceEditor(BitCrusherEffect& e) : StationEditor(e, blurryevidence::lamp) {
        addStationKnob(crusher::bits, "Bits"); addStationKnob(crusher::reduction, "Reduction"); addStationKnob(crusher::mix, "Mix");
        followSettings();
        finishSetup();
    }
    void paint(juce::Graphics& g) override {
        namespace skin = blurryevidence;
        picture.draw(g, getLocalBounds(), board, [this](juce::Graphics& still) { skin::paintStill(still, effect.getName()); });
        const auto area = board.place(skin::display.getX(), skin::display.getY(), skin::display.getWidth(), skin::display.getHeight());
        const float sharpness = board.scale * juce::jmax(1.0f, g.getInternalContext().getPhysicalPixelScaleFactor());
        {
            juce::Graphics::ScopedSaveState state(g);
            auto glass = station::cut(skin::photo.expanded(1.0f), 22.0f);
            glass.applyTransform(board.transform());
            g.reduceClipRegion(glass);
            print.draw(g, area, board, [&](juce::Graphics& into) {
                into.addTransform(juce::AffineTransform::translation(-area.getPosition().toFloat() / board.scale));
                const int w = juce::roundToInt(skin::photo.getWidth() * sharpness), h = juce::roundToInt(skin::photo.getHeight() * sharpness);
                if (clear.width != w || clear.height != h) clear = skin::takePhoto(w, h);
                skin::paintPrint(into, skin::develop(skin::crush(clear, shown)));
                ++printsMade;
            });
        }
        skin::paintLive(g, board, shown, wave, kept);
    }
    void resized() override {
        board = station::Board::fit(getLocalBounds());
        placeKnob(0, 792.0f, 336.0f, 180.0f, 160.0f, 24.0f);
        placeKnob(1, 976.0f, 336.0f, 180.0f, 160.0f, 24.0f);
        placeKnob(2, 816.0f, 512.0f, 116.0f, 120.0f, 20.0f);
    }
    void tick() override { followSettings(); followTheme(); }
    int photosDrawn() const noexcept { return printsMade; }
private:
    void followSettings() {
        namespace skin = blurryevidence;
        const auto now = [this](const char* id) { return static_cast<double>(plainValue(*effect.parameters.getParameter(id))); };
        const auto settings = skin::whole({now(crusher::bits), now(crusher::reduction), now(crusher::mix)});
        if (const auto text = skin::keptText(effect.getSampleRate(), settings.reduction); text != kept) {
            kept = text;
            redraw({40.0f, 660.0f, 520.0f, 36.0f});
        }
        if (skin::same(settings, shown)) return;
        shown = settings;
        wave = skin::Wave(settings);
        print.redrawNext();
        for (const auto& part : {skin::display, skin::waveDisplay, skin::readout}) redraw(part);
    }
    station::Picture print;   // kept apart from the frame, because the settings change it
    blurryevidence::Photo clear;
    blurryevidence::Settings shown;
    blurryevidence::Wave wave{shown};
    juce::String kept;
    int printsMade{};
};

class StereoImagerEditor final : public EffectEditor {
public:
    explicit StereoImagerEditor(StereoImagerEffect& e) : EffectEditor(e, ui::colours::accent, 420, 220) {
        addKnob(imager::width, "Width"); addKnob(imager::mix, "Mix"); addKnob(imager::output, "Output"); finishSetup();
    }
    void resized() override { auto area = content(); layoutKnobs(area, 0, 3, area.getWidth() / 3); }
};

class FlangerEditor final : public EffectEditor {
public:
    explicit FlangerEditor(FlangerEffect& e) : EffectEditor(e, ui::colours::accent, 520, 220) {
        addKnob(flanger::rate, "Rate"); addKnob(flanger::depth, "Depth");
        addKnob(flanger::feedback, "Feedback"); addKnob(flanger::mix, "Mix"); finishSetup();
    }
    void resized() override { auto area = content(); layoutKnobs(area, 0, 4, area.getWidth() / 4); }
};

class DeEsserEditor final : public EffectEditor {
public:
    explicit DeEsserEditor(DeEsserEffect& e) : EffectEditor(e, ui::colours::accent, 520, 220) {
        addKnob(deesser::frequency, "Frequency"); addKnob(deesser::threshold, "Threshold");
        addKnob(deesser::reduction, "Reduction"); addKnob(deesser::mix, "Mix"); finishSetup();
    }
    void resized() override { auto area = content(); layoutKnobs(area, 0, 4, area.getWidth() / 4); }
};

class MultibandEditor final : public EffectEditor {
public:
    explicit MultibandEditor(MultibandEffect& e) : EffectEditor(e, ui::colours::accent, 640, 380) {
        addKnob(multiband::low, "Low <250 Hz"); addKnob(multiband::mid, "Mid 250-2500");
        addKnob(multiband::high, "High >2500 Hz"); addKnob(multiband::ratio, "Ratio");
        addKnob(multiband::attack, "Attack"); addKnob(multiband::release, "Release");
        addKnob(multiband::output, "Output"); addKnob(multiband::mix, "Mix"); finishSetup();
    }
    void resized() override {
        auto area = content(); auto top = area.removeFromTop(area.getHeight() / 2);
        layoutKnobs(top.withTrimmedBottom(6), 0, 4, top.getWidth() / 4);
        layoutKnobs(area.withTrimmedTop(6), 4, 4, area.getWidth() / 4);
    }
};

class ConvolutionEditor final : public EffectEditor {
public:
    explicit ConvolutionEditor(ConvolutionEffect& e) : EffectEditor(e, ui::colours::accent, 480, 220) {
        addKnob(convolution::tone, "Tone"); addKnob(convolution::output, "Wet output"); addKnob(convolution::mix, "Mix"); finishSetup();
    }
    void resized() override { auto area = content(); layoutKnobs(area, 0, 3, area.getWidth() / 3); }
};

// ---- Registration ----------------------------------------------------------------------

class PitchCorrectEditor final : public EffectEditor {
public:
    explicit PitchCorrectEditor(PitchCorrectEffect& e) : EffectEditor(e, ui::colours::accent, 640, 220) {
        addKnob(pitchcorrect::source, "Source"); addKnob(pitchcorrect::key, "Key"); addKnob(pitchcorrect::scale, "Scale");
        addKnob(pitchcorrect::speed, "Speed"); addKnob(pitchcorrect::mix, "Mix"); finishSetup();
    }
    void resized() override { auto area = content(); layoutKnobs(area, 0, 5, area.getWidth() / 5); }
};

class UtilityEditor final : public EffectEditor {
public:
    explicit UtilityEditor(UtilityEffect& e) : EffectEditor(e, ui::colours::accent, 640, 260) {
        addKnob(utility::gain, "Gain"); addKnob(utility::balance, "Balance"); addKnob(utility::width, "Width");
        mono.setButtonText("Mono"); invertLeft.setButtonText("Invert L"); invertRight.setButtonText("Invert R");
        for (auto* b : {&mono, &invertLeft, &invertRight}) { b->setClickingTogglesState(true); addAndMakeVisible(*b); }
        monoAttachment = std::make_unique<Attachments::ButtonAttachment>(e.parameters, utility::mono, mono);
        leftAttachment = std::make_unique<Attachments::ButtonAttachment>(e.parameters, utility::invertLeft, invertLeft);
        rightAttachment = std::make_unique<Attachments::ButtonAttachment>(e.parameters, utility::invertRight, invertRight);
        finishSetup();
    }
    void resized() override {
        auto area = content();
        layoutKnobs(area.removeFromTop(140), 0, 3, area.getWidth() / 3);
        area.removeFromTop(8);
        auto row = area.removeFromTop(28);
        const int w = row.getWidth() / 3;
        mono.setBounds(row.removeFromLeft(w).reduced(4, 0));
        invertLeft.setBounds(row.removeFromLeft(w).reduced(4, 0));
        invertRight.setBounds(row.reduced(4, 0));
    }
private:
    juce::ToggleButton mono, invertLeft, invertRight;
    std::unique_ptr<Attachments::ButtonAttachment> monoAttachment, leftAttachment, rightAttachment;
};

// The Utility's Field Station face (RoswellBenchSkin.h): a patch bay cabled to a parked craft.
class RoswellUtilityEditor final : public StationEditor {
public:
    explicit RoswellUtilityEditor(UtilityEffect& e) : StationEditor(e, [] { return ui::colours::warning; }) {
        for (const auto& [id, name] : knobNames) addStationKnob(id, locale::tr(name));
        for (std::size_t i = 0; i < switches.size(); ++i) {
            switches[i].setLookAndFeel(&switchLook);
            switches[i].setClickingTogglesState(true);
            addAndMakeVisible(switches[i]);
            attachments[i] = std::make_unique<Attachments::ButtonAttachment>(e.parameters, switchNames[i].first, switches[i]);
            follow(switches[i], switchNames[i].first);
        }
        speak();
        shownMono = e.settings().mono;
        finishSetup();
    }
    ~RoswellUtilityEditor() override { for (auto& b : switches) b.setLookAndFeel(nullptr); }
    juce::ToggleButton& switchButton(std::size_t i) { return switches[i]; }
    const std::array<float, 2>& meters() const noexcept { return meter; }
    void paint(juce::Graphics& g) override {
        picture.draw(g, getLocalBounds(), board, [this](juce::Graphics& still) { roswellbench::utility_bench::paintStill(still, effect.getName()); });
        roswellbench::utility_bench::paintLive(g, board, meter, shownMono);
    }
    void resized() override {
        board = station::Board::fit(getLocalBounds());
        placeKnob(0, 35.0f, 160.0f, 118.0f, 168.0f, 22.0f); placeKnob(1, 153.0f, 160.0f, 118.0f, 168.0f, 22.0f);
        placeKnob(2, 94.0f, 364.0f, 118.0f, 168.0f, 22.0f);
        for (std::size_t i = 0; i < switches.size(); ++i) {
            const auto area = roswellbench::utility_bench::switchArea(i);
            switches[i].setBounds(board.place(area.getX(), area.getY(), area.getWidth(), area.getHeight()));
        }
    }
    void tick() override {
        namespace skin = roswellbench::utility_bench;
        auto& source = static_cast<UtilityEffect&>(effect);
        if (locale::language() != spoken) speak();
        const auto now = source.takeActivity();
        const std::array<float, 2> heard{now.fresh ? now.left : 0.0f, now.fresh ? now.right : 0.0f};
        auto next = meter;
        for (std::size_t side = 0; side < 2; ++side) {
            next[side] = std::max(heard[side], meter[side] * 0.86f);   // falls back at its own pace
            if (next[side] < 0.001f) next[side] = 0.0f;
        }
        if (next != meter) { meter = next; redraw(skin::meterScreen); redraw(skin::levelReadout); }
        if (const bool mono = source.settings().mono; mono != shownMono) { shownMono = mono; redraw(skin::footArea); }
        followTheme();
    }
private:
    // The names, in the language in use; it can change while the window is open.
    void speak() {
        spoken = locale::language();
        for (std::size_t k = 0; k < knobs.size(); ++k) knobs[k]->slider.setName(locale::tr(knobNames[k].second));
        for (std::size_t i = 0; i < switches.size(); ++i) {
            switches[i].setButtonText(locale::tr(switchNames[i].second));
            switches[i].setTitle(locale::tr(switchNames[i].second));
        }
        picture.redrawNext();
        repaint();
    }
    static constexpr std::array<std::pair<const char*, locale::Id>, 3> knobNames{{{utility::gain, locale::Id::utilityGain},
                                                                                  {utility::balance, locale::Id::utilityBalance},
                                                                                  {utility::width, locale::Id::utilityWidth}}};
    static constexpr std::array<std::pair<const char*, locale::Id>, 3> switchNames{{{utility::invertLeft, locale::Id::utilityFlipLeft},
                                                                                    {utility::invertRight, locale::Id::utilityFlipRight},
                                                                                    {utility::mono, locale::Id::utilityMono}}};
    roswellbench::utility_bench::SwitchLook switchLook;
    std::array<juce::ToggleButton, 3> switches;
    std::array<std::unique_ptr<Attachments::ButtonAttachment>, 3> attachments;
    std::array<float, 2> meter{};
    locale::Language spoken{};
    bool shownMono{};
};

class AutoPanEditor final : public EffectEditor {
public:
    explicit AutoPanEditor(AutoPanEffect& e) : EffectEditor(e, ui::colours::accent, 560, 260) {
        addKnob(autopan::rate, "Rate"); addKnob(autopan::depth, "Depth"); addKnob(autopan::phase, "Phase");
        addKnob(autopan::mix, "Mix");
        shape.addItemList(autopan::shapeNames(), 1); shape.setTitle("Shape");
        addAndMakeVisible(shape);
        shapeAttachment = std::make_unique<Attachments::ComboBoxAttachment>(e.parameters, autopan::shape, shape);
        follow(shape, autopan::shape);
        finishSetup();
    }
    void resized() override {
        auto area = content();
        shape.setBounds(area.removeFromTop(28).removeFromLeft(160));
        area.removeFromTop(8);
        layoutKnobs(area, 0, 4, area.getWidth() / 4);
    }
private:
    juce::ComboBox shape;
    std::unique_ptr<Attachments::ComboBoxAttachment> shapeAttachment;
};

// One of Erratic Flight's two Shape keys. The lit one is the shape in use.
class ErraticFlightKey final : public juce::Button {
public:
    ErraticFlightKey(int index, const juce::String& name) : juce::Button(name), shape(index == 1 ? dsp::AutoPan::Shape::triangle : dsp::AutoPan::Shape::sine) {
        setToggleable(true);
        setTitle("Shape: " + name);
        setTooltip("Shape: " + name);
    }
    void paintButton(juce::Graphics& g, bool over, bool) override {
        erraticflight::paintKey(g, getLocalBounds().toFloat(), scale, shape, getName(), getToggleState(), over, hasKeyboardFocus(true));
    }
    float scale{1.0f};
private:
    dsp::AutoPan::Shape shape;
};

// The Auto Pan's Field Station face (ErraticFlightSkin.h): a saucer that flies to the louder side, where the effect is in its sweep.
class ErraticFlightEditor final : public StationEditor {
public:
    explicit ErraticFlightEditor(AutoPanEffect& e) : StationEditor(e, erraticflight::lamp), shapeParameter(e.parameters.getParameter(autopan::shape)) {
        addStationKnob(autopan::rate, "Rate"); addStationKnob(autopan::depth, "Depth"); addStationKnob(autopan::phase, "Phase"); addStationKnob(autopan::mix, "Mix");
        for (int i = 0; i < 2; ++i) {
            auto& key = keys[static_cast<std::size_t>(i)];
            key.onClick = [this, i] {
                shapeParameter->beginChangeGesture();
                shapeParameter->setValueNotifyingHost(shapeParameter->convertTo0to1(static_cast<float>(i)));
                shapeParameter->endChangeGesture();
                showShape();
            };
            addAndMakeVisible(key);
        }
        followers.push_back([this] { showShape(); });
        showShape();
        followSettings();
        finishSetup();
    }
    void paint(juce::Graphics& g) override {
        picture.draw(g, getLocalBounds(), board, [this](juce::Graphics& still) { erraticflight::paintStill(still, effect.getName()); });
        erraticflight::paintLive(g, board, shown, flown, sweep, strays);
    }
    void resized() override {
        board = station::Board::fit(getLocalBounds());
        for (std::size_t i = 0; i < 4; ++i) placeKnob(i, 780.0f + 100.0f * static_cast<float>(i), 334.0f, 96.0f, 150.0f, 20.0f);
        for (int i = 0; i < 2; ++i) {
            const auto r = erraticflight::key(i);
            keys[static_cast<std::size_t>(i)].scale = board.scale;
            keys[static_cast<std::size_t>(i)].setBounds(board.place(r.getX(), r.getY(), r.getWidth(), r.getHeight()));
        }
    }
    void tick() override {
        followSettings();
        if (const double now = static_cast<AutoPanEffect&>(effect).sweepPosition(); now != flown) {   // it only moves while sound runs
            flown = now;
            redraw(erraticflight::display);
            redraw(erraticflight::waveDisplay);
        }
        followTheme();
    }
    juce::Button& shapeKey(int i) { return keys[static_cast<std::size_t>(i)]; }
    double saucerPhase() const noexcept { return flown; }
    juce::Point<float> saucerPlace() const { return erraticflight::saucerPlace(shown, flown); }   // on the board
private:
    void showShape() {
        const int now = juce::roundToInt(plainValue(*shapeParameter));
        for (int i = 0; i < 2; ++i) keys[static_cast<std::size_t>(i)].setToggleState(i == now, juce::dontSendNotification);
    }
    void followSettings() {
        namespace skin = erraticflight;
        const auto settings = skin::tidy(static_cast<AutoPanEffect&>(effect).settings());
        if (drawn && skin::same(settings, shown)) return;
        shown = settings;
        drawn = true;
        sweep = skin::sweepText(settings.rateHz);
        strays = skin::reachText(skin::reach(settings));
        for (const auto& part : {skin::display, skin::waveDisplay, skin::readout, juce::Rectangle<float>{40.0f, 660.0f, 520.0f, 36.0f}}) redraw(part);
    }
    juce::RangedAudioParameter* shapeParameter;
    std::array<ErraticFlightKey, 2> keys{{{0, autopan::shapeNames()[0]}, {1, autopan::shapeNames()[1]}}};
    erraticflight::Settings shown;
    double flown{};
    juce::String sweep, strays;
    bool drawn{};
};

class OverdriveEditor final : public EffectEditor {
public:
    explicit OverdriveEditor(OverdriveEffect& e) : EffectEditor(e, ui::colours::accent, 560, 220) {
        addKnob(overdrive::drive, "Drive"); addKnob(overdrive::tone, "Tone"); addKnob(overdrive::dynamics, "Dynamics");
        addKnob(overdrive::mix, "Mix"); addKnob(overdrive::output, "Output"); finishSetup();
    }
    void resized() override { auto area = content(); layoutKnobs(area, 0, 5, area.getWidth() / 5); }
};

class RingModEditor final : public EffectEditor {
public:
    explicit RingModEditor(RingModEffect& e) : EffectEditor(e, ui::colours::accent, 520, 220) {
        addKnob(ringmod::frequency, "Frequency"); addKnob(ringmod::fine, "Fine");
        addKnob(ringmod::width, "Width"); addKnob(ringmod::mix, "Mix"); finishSetup();
    }
    void resized() override { auto area = content(); layoutKnobs(area, 0, 4, area.getWidth() / 4); }
};

class SoftClipEditor final : public EffectEditor {
public:
    explicit SoftClipEditor(SoftClipEffect& e) : EffectEditor(e, ui::colours::accent, 520, 220) {
        addKnob(softclip::drive, "Drive"); addKnob(softclip::ceiling, "Ceiling");
        addKnob(softclip::mix, "Mix"); addKnob(softclip::output, "Output"); finishSetup();
    }
    void resized() override { auto area = content(); layoutKnobs(area, 0, 4, area.getWidth() / 4); }
};

class VinylEditor final : public EffectEditor {
public:
    explicit VinylEditor(VinylEffect& e) : EffectEditor(e, ui::colours::accent, 520, 220) {
        addKnob(vinyl::wow, "Wow"); addKnob(vinyl::flutter, "Flutter");
        addKnob(vinyl::noise, "Noise"); addKnob(vinyl::mix, "Mix"); finishSetup();
    }
    void resized() override { auto area = content(); layoutKnobs(area, 0, 4, area.getWidth() / 4); }
};

// Vinyl's Field Station face (GoldenRecordSkin.h): the clean and the worn sound as two grooves of one record.
class GoldenRecordEditor final : public StationEditor {
public:
    explicit GoldenRecordEditor(VinylEffect& e) : StationEditor(e, goldenrecord::lamp) {
        addStationKnob(vinyl::wow, "Wow"); addStationKnob(vinyl::flutter, "Flutter");
        addStationKnob(vinyl::noise, "Noise"); addStationKnob(vinyl::mix, "Mix");
        followSettings();
        finishSetup();
    }
    void paint(juce::Graphics& g) override {
        namespace skin = goldenrecord;
        picture.draw(g, getLocalBounds(), board, [this](juce::Graphics& still) { skin::paintStill(still, effect.getName()); ++frames; });
        {
            juce::Graphics::ScopedSaveState state(g);
            g.addTransform(board.transform());
            if (g.clipRegionIntersects(skin::display.toNearestInt())) skin::paintPlaying(g, shown, lines);   // a knob that lights up leaves the record alone
            skin::paintScreens(g, shown, lines);
        }
        skin::paintLettering(g, board, shown, heardRate);
    }
    void resized() override {
        board = station::Board::fit(getLocalBounds());
        for (std::size_t i = 0; i < knobCount(); ++i) {
            const auto r = goldenrecord::plateFor(i);
            placeKnob(i, r.getRight() - 136.0f, r.getY() + 4.0f, 124.0f, 122.0f, 20.0f);
        }
    }
    void tick() override { followSettings(); followTheme(); }
    int timesTraced() const noexcept { return traced; }
    int framesDrawn() const noexcept { return frames; }
private:
    void followSettings() {
        namespace skin = goldenrecord;
        const auto now = [this](const char* id) { return static_cast<double>(plainValue(*effect.parameters.getParameter(id))); };
        const skin::Settings settings{now(vinyl::wow), now(vinyl::flutter), now(vinyl::noise), now(vinyl::mix)};
        if (const double rate = effect.getSampleRate(); rate != heardRate) { heardRate = rate; redraw(skin::glass(2)); }   // the hiss is a little quieter at higher rates
        if (traced > 0 && skin::same(settings, shown)) return;
        shown = settings;
        lines = skin::Traces(settings);
        ++traced;
        redraw(skin::display); redraw(skin::readout); redraw({40.0f, 660.0f, 520.0f, 36.0f});
        for (std::size_t row = 0; row < 4; ++row) redraw(skin::glass(row));
    }
    goldenrecord::Settings shown;
    goldenrecord::Traces lines;
    double heardRate{};
    int traced{}, frames{};
};

class AutoFilterEditor final : public EffectEditor {
public:
    explicit AutoFilterEditor(AutoFilterEffect& e) : EffectEditor(e, juce::Colour(0xff4fe0b6), 720, 280) {
        addKnob(autofilter::cutoff, "Cutoff"); addKnob(autofilter::resonance, "Resonance");
        addKnob(autofilter::rate, "Rate"); addKnob(autofilter::depth, "Depth");
        addKnob(autofilter::mix, "Mix"); addKnob(autofilter::output, "Output");
        mode.addItemList(filter::modeNames(), 1); slope.addItemList(filter::slopeNames(), 1); shape.addItemList(autofilter::shapeNames(), 1);
        mode.setTitle("Filter mode"); slope.setTitle("Filter slope"); shape.setTitle("LFO shape");
        addAndMakeVisible(mode); addAndMakeVisible(slope); addAndMakeVisible(shape);
        modeAttachment = std::make_unique<Attachments::ComboBoxAttachment>(e.parameters, autofilter::mode, mode);
        slopeAttachment = std::make_unique<Attachments::ComboBoxAttachment>(e.parameters, autofilter::slope, slope);
        shapeAttachment = std::make_unique<Attachments::ComboBoxAttachment>(e.parameters, autofilter::shape, shape);
        follow(mode, autofilter::mode); follow(slope, autofilter::slope); follow(shape, autofilter::shape);
        finishSetup();
    }
    void resized() override {
        auto area = content();
        auto menus = area.removeFromTop(36);
        mode.setBounds(menus.removeFromLeft(menus.getWidth() / 3).reduced(4, 2));
        slope.setBounds(menus.removeFromLeft(menus.getWidth() / 2).reduced(4, 2));
        shape.setBounds(menus.reduced(4, 2));
        area.removeFromTop(8);
        layoutKnobs(area, 0, 6, area.getWidth() / 6);
    }
private:
    juce::ComboBox mode, slope, shape;
    std::unique_ptr<Attachments::ComboBoxAttachment> modeAttachment, slopeAttachment, shapeAttachment;
};

class CabinetAmpEditor final : public EffectEditor {
public:
    explicit CabinetAmpEditor(CabinetAmpEffect& e) : EffectEditor(e, juce::Colour(0xffe08a4f), 640, 280) {
        addKnob(cabinet::drive, "Drive"); addKnob(cabinet::tone, "Tone");
        addKnob(cabinet::mix, "Mix"); addKnob(cabinet::output, "Output");
        character.addItemList(cabinet::characterNames(), 1); cab.addItemList(cabinet::cabNames(), 1);
        character.setTitle("Amp character"); cab.setTitle("Cabinet");
        addAndMakeVisible(character); addAndMakeVisible(cab);
        characterAttachment = std::make_unique<Attachments::ComboBoxAttachment>(e.parameters, cabinet::character, character);
        cabAttachment = std::make_unique<Attachments::ComboBoxAttachment>(e.parameters, cabinet::cab, cab);
        follow(character, cabinet::character); follow(cab, cabinet::cab);
        finishSetup();
    }
    void resized() override {
        auto area = content();
        auto menus = area.removeFromTop(36);
        character.setBounds(menus.removeFromLeft(menus.getWidth() / 2).reduced(4, 2));
        cab.setBounds(menus.reduced(4, 2));
        area.removeFromTop(8);
        layoutKnobs(area, 0, 4, area.getWidth() / 4);
    }
private:
    juce::ComboBox character, cab;
    std::unique_ptr<Attachments::ComboBoxAttachment> characterAttachment, cabAttachment;
};

class BeatRepeatEditor final : public EffectEditor {
public:
    explicit BeatRepeatEditor(BeatRepeatEffect& e) : EffectEditor(e, juce::Colour(0xff6ec1e0), 640, 280) {
        addKnob(beatrepeat::gate, "Gate"); addKnob(beatrepeat::variation, "Variation");
        addKnob(beatrepeat::mix, "Mix");
        interval.addItemList(beatrepeat::intervalNames(), 1);
        interval.setTitle("Interval");
        addAndMakeVisible(interval);
        intervalAttachment = std::make_unique<Attachments::ComboBoxAttachment>(e.parameters, beatrepeat::interval, interval);
        follow(interval, beatrepeat::interval);
        finishSetup();
    }
    void resized() override {
        auto area = content();
        auto menus = area.removeFromTop(36);
        interval.setBounds(menus.removeFromLeft(menus.getWidth() / 2).reduced(4, 2));
        area.removeFromTop(8);
        layoutKnobs(area, 0, 3, area.getWidth() / 3);
    }
private:
    juce::ComboBox interval;
    std::unique_ptr<Attachments::ComboBoxAttachment> intervalAttachment;
};

class GrainDelayEditor final : public EffectEditor {
public:
    explicit GrainDelayEditor(GrainDelayEffect& e) : EffectEditor(e, juce::Colour(0xffc49be8), 640, 220) {
        addKnob(graindelay::size, "Size"); addKnob(graindelay::pitch, "Pitch");
        addKnob(graindelay::density, "Density"); addKnob(graindelay::mix, "Mix");
        finishSetup();
    }
    void resized() override { auto area = content(); layoutKnobs(area, 0, 4, area.getWidth() / 4); }
};

class DrumBusEditor final : public EffectEditor {
public:
    explicit DrumBusEditor(DrumBusEffect& e) : EffectEditor(e, juce::Colour(0xffe06050), 740, 380) {
        addKnob(drumbus::drive, "Drive"); addKnob(drumbus::crunch, "Crunch");
        addKnob(drumbus::threshold, "Threshold"); addKnob(drumbus::ratio, "Ratio");
        addKnob(drumbus::attack, "Attack"); addKnob(drumbus::release, "Release");
        addKnob(drumbus::transients, "Transients"); addKnob(drumbus::boomHz, "Boom Freq");
        addKnob(drumbus::boomDb, "Boom"); addKnob(drumbus::mix, "Mix");
        addKnob(drumbus::output, "Output"); finishSetup();
    }
    void resized() override {
        auto area = content();
        const int cell = area.getWidth() / 6;
        layoutKnobs(area.removeFromTop(area.getHeight() / 2), 0, 6, cell);
        layoutKnobs(area, 6, 5, cell);
    }
};

class EchoEditor final : public EffectEditor {
public:
    explicit EchoEditor(EchoEffect& e) : EffectEditor(e, juce::Colour(0xff7ea8d4), 800, 220) {
        addKnob(echo::time, "Time"); addKnob(echo::feedback, "Feedback");
        addKnob(echo::hpHz, "HP"); addKnob(echo::lpHz, "LP");
        addKnob(echo::modRate, "Mod Rate"); addKnob(echo::modDepth, "Mod Depth");
        addKnob(echo::spread, "Spread"); addKnob(echo::mix, "Mix");
        finishSetup();
    }
    void resized() override { auto area = content(); layoutKnobs(area, 0, 8, area.getWidth() / 8); }
};

// The Echo's Field Station face (MissingTimeSkin.h): a clock with a hand for each repeat, which lights as it sounds.
class MissingTimeEditor final : public StationEditor {
public:
    explicit MissingTimeEditor(EchoEffect& e) : StationEditor(e, [] { return ui::colours::solo; }) {
        for (auto [id, name] : std::initializer_list<std::pair<const char*, const char*>>{
                 {echo::time, "Time"}, {echo::feedback, "Feedback"}, {echo::spread, "Spread"}, {echo::mix, "Mix"},
                 {echo::hpHz, "HP"}, {echo::lpHz, "LP"}, {echo::modRate, "Mod Rate"}, {echo::modDepth, "Mod Depth"}})
            addStationKnob(id, name);
        e.takeHeard();   // everything that played before the window opened, as one long sound
        followSettings();
        finishSetup();
    }
    void paint(juce::Graphics& g) override {
        picture.draw(g, getLocalBounds(), board, [this](juce::Graphics& still) { missingtime::paintStill(still, effect.getName()); });
        missingtime::paintLive(g, board, live);
    }
    void resized() override {
        board = station::Board::fit(getLocalBounds());
        placeKnob(0, 35.0f, 160.0f, 118.0f, 168.0f, 22.0f); placeKnob(1, 153.0f, 160.0f, 118.0f, 168.0f, 22.0f);
        placeKnob(2, 35.0f, 422.0f, 118.0f, 168.0f, 22.0f); placeKnob(3, 153.0f, 422.0f, 118.0f, 168.0f, 22.0f);
        placeKnob(4, 927.0f, 140.0f, 120.0f, 128.0f, 18.0f); placeKnob(5, 1047.0f, 140.0f, 120.0f, 128.0f, 18.0f);
        placeKnob(6, 927.0f, 324.0f, 120.0f, 146.0f, 20.0f); placeKnob(7, 1047.0f, 324.0f, 120.0f, 146.0f, 20.0f);
    }
    void tick() override {
        followSettings();
        const auto heard = static_cast<EchoEffect&>(effect).takeHeard();
        if (heard.seconds > 0.0) { quietTicks = 0; past.add(heard.seconds, heard.peak); } else ++quietTicks;
        const auto before = live.glow;
        for (std::size_t i = 0; i < live.glow.size(); ++i) {
            const bool shown = i == 0 || static_cast<int>(i) <= live.hands.count;
            const double level = i == 0 ? 1.0 : live.hands.hand[i - 1].level;
            const float wanted = shown && quietTicks <= patience ? missingtime::glowFor(level * past.heard(static_cast<double>(i) * shownTime * 0.001)) : 0.0f;
            live.glow[i] = static_cast<float>(settle(live.glow[i], wanted));
        }
        if (before != live.glow) redraw(missingtime::clock);
        followTheme();
    }
    int hands() const noexcept { return live.hands.count; }
    float handGlow(int hand) const noexcept { return live.glow[static_cast<std::size_t>(hand)]; }   // 0 is the sound itself
private:
    void followSettings() {
        const auto s = static_cast<EchoEffect&>(effect).settings();
        if (s.timeMs == shownTime && s.feedback == shownFeedback) return;
        shownTime = s.timeMs; shownFeedback = s.feedback;
        live.hands = missingtime::handsFor(s.timeMs, s.feedback);
        live.time = effect.parameters.getParameter(echo::time)->getCurrentValueAsText();
        live.repeats = missingtime::repeatsUntilGone(s.feedback);
        live.lost = missingtime::lostSeconds(s.timeMs, s.feedback);
        repaint();
    }
    missingtime::Live live;
    missingtime::Past past;
    double shownTime{-1.0}, shownFeedback{-1.0};
    int quietTicks{};
};

class FrequencyShifterEditor final : public EffectEditor {
public:
    explicit FrequencyShifterEditor(FrequencyShifterEffect& e) : EffectEditor(e, juce::Colour(0xffb090e0), 480, 220) {
        addKnob(freqshift::shift, "Shift"); addKnob(freqshift::fine, "Fine");
        addKnob(freqshift::spread, "Spread"); addKnob(freqshift::mix, "Mix");
        finishSetup();
    }
    void resized() override { auto area = content(); layoutKnobs(area, 0, 4, area.getWidth() / 4); }
};

class VocoderEditor final : public EffectEditor {
public:
    explicit VocoderEditor(VocoderEffect& e) : EffectEditor(e, juce::Colour(0xffb05fe0), 640, 300) {
        addKnob(vocoder::bands, "Bands"); addKnob(vocoder::depth, "Depth");
        addKnob(vocoder::formant, "Formant"); addKnob(vocoder::attack, "Attack");
        addKnob(vocoder::release, "Release"); addKnob(vocoder::rangeLo, "Range Lo");
        addKnob(vocoder::rangeHi, "Range Hi"); addKnob(vocoder::mix, "Mix");
        addKnob(vocoder::output, "Output");
        finishSetup();
    }
    void resized() override {
        auto area = content();
        const int cell = area.getWidth() / 5;
        layoutKnobs(area.removeFromTop(area.getHeight() / 2), 0, 5, cell);
        layoutKnobs(area, 5, 4, cell);
    }
};

// The Vocoder's Field Station face (FirstContactSkin.h): the bands it listens in, the bands it lets through, and how a band's level follows a note.
class FirstContactEditor final : public StationEditor {
public:
    explicit FirstContactEditor(VocoderEffect& e) : StationEditor(e, firstcontact::lamp) {
        for (auto [id, name] : std::initializer_list<std::pair<const char*, const char*>>{
                 {vocoder::bands, "Bands"}, {vocoder::rangeLo, "Range Lo"}, {vocoder::rangeHi, "Range Hi"}, {vocoder::formant, "Formant"}, {vocoder::attack, "Attack"},
                 {vocoder::release, "Release"}, {vocoder::depth, "Depth"}, {vocoder::mix, "Mix"}, {vocoder::output, "Output"}})
            addStationKnob(id, name);
        followSettings();
        finishSetup();
    }
    void paint(juce::Graphics& g) override {
        picture.draw(g, getLocalBounds(), board, [this](juce::Graphics& still) { firstcontact::paintStill(still, effect.getName()); });
        firstcontact::paintLive(g, board, shown, bank, trace);
    }
    void resized() override {
        board = station::Board::fit(getLocalBounds());
        for (std::size_t i = 0; i < knobs.size(); ++i) placeKnob(i, 34.0f + 126.0f * static_cast<float>(i), 492.0f, 116.0f, 142.0f, 20.0f);
    }
    void tick() override { followSettings(); followTheme(); }
    const firstcontact::Settings& settings() const noexcept { return shown; }
private:
    void followSettings() {
        namespace skin = firstcontact;
        const auto now = [this](const char* id) { return static_cast<double>(plainValue(*effect.parameters.getParameter(id))); };
        // Bands as the effect takes it: the part after the point is dropped.
        const skin::Settings settings{static_cast<int>(now(vocoder::bands)), now(vocoder::depth), now(vocoder::formant), now(vocoder::attack), now(vocoder::release),
                                      now(vocoder::rangeLo), now(vocoder::rangeHi), now(vocoder::mix), now(vocoder::output)};
        const double rate = effect.getSampleRate() > 0.0 ? effect.getSampleRate() : 48000.0;
        if (skin::same(settings, shown) && rate == shownRate) return;
        if (settings.attackMs != shown.attackMs || settings.releaseMs != shown.releaseMs) {
            trace = skin::Trace(settings.attackMs, settings.releaseMs);
            redraw(skin::traceDisplay);
        }
        if (skin::share(settings) != skin::share(shown)) redraw(skin::readout);
        if (settings.formant != shown.formant) redraw({40.0f, 660.0f, 520.0f, 36.0f});
        shown = settings;
        shownRate = rate;
        bank = skin::bankFor(shown, rate);
        redraw(skin::display);
    }
    firstcontact::Settings shown;
    double shownRate{48000.0};
    firstcontact::Bank bank{firstcontact::bankFor(shown, shownRate)};
    firstcontact::Trace trace{shown.attackMs, shown.releaseMs};
};

// ---- Denoise -----------------------------------------------------------------------

class DenoiseEditor final : public EffectEditor {
public:
    explicit DenoiseEditor(DenoiseEffect& e) : EffectEditor(e, juce::Colour(0xff7fd0c0), 460, 300), denoise(e) {
        addKnob(denoise::amount, "Amount"); addKnob(denoise::reduction, "Reduction"); addKnob(denoise::mix, "Mix");
        learn.setClickingTogglesState(true);
        learn.setTooltip("Click, play a part that holds only the noise, then click again.");
        addAndMakeVisible(learn);
        learnAttachment = std::make_unique<Attachments::ButtonAttachment>(e.parameters, stock::denoise::learn, learn);
        noiseOnly.setButtonText("Noise only");
        noiseOnly.setTooltip("Plays what is being taken away, to hear whether any of the music goes with it.");
        addAndMakeVisible(noiseOnly);
        noiseOnlyAttachment = std::make_unique<Attachments::ButtonAttachment>(e.parameters, stock::denoise::noiseOnly, noiseOnly);
        follow(noiseOnly, stock::denoise::noiseOnly);
        forget.setTooltip("Forgets the learned noise, so the sound passes unchanged.");
        forget.onClick = [this] { denoise.forgetNoise(); refreshFromParameters(); };
        addAndMakeVisible(forget);
        tick();
        finishSetup();
    }
    juce::TextButton& learnButton() { return learn; }
    juce::TextButton& forgetButton() { return forget; }
    const juce::String& note() const { return message; }
    void resized() override {
        auto area = content();
        layoutKnobs(area.removeFromTop(150).withTrimmedTop(8), 0, 3, area.getWidth() / 3);
        auto row = area.removeFromTop(32);
        learn.setBounds(row.removeFromLeft(140));
        row.removeFromLeft(8);
        forget.setBounds(row.removeFromLeft(90));
        row.removeFromLeft(8);
        noiseOnly.setBounds(row);
        noteArea = area.withTrimmedTop(6);
    }
    void paint(juce::Graphics& g) override {
        EffectEditor::paint(g);
        g.setColour(ui::colours::textFaint);
        g.setFont(ui::font(12.0f));
        g.drawFittedText(message, noteArea, juce::Justification::topLeft, 3);
    }
private:
    void tick() override {
        const bool on = learn.getToggleState(), known = denoise.denoiser().hasProfile();
        const bool enough = denoise.denoiser().learnedHops() >= dsp::LiveDenoiser::minLearnFrames;
        learn.setButtonText(on ? "Stop learning" : known ? "Learn again" : "Learn noise");
        forget.setEnabled(known && !on);
        const juce::String next = on ? (enough ? "Learning. Click Stop learning before the music starts."
                                               : "Learning. Play a part that holds only the noise.")
            : known ? "The learned noise is being taken out. Raise Amount if some is left; lower it if the sound turns watery."
                    : "Nothing learned yet, so the sound passes unchanged. Click Learn noise and play a part that holds only the noise.";
        if (next != message) { message = next; repaint(); }
    }
    DenoiseEffect& denoise;
    juce::TextButton learn{"Learn noise"}, forget{"Forget"};
    juce::ToggleButton noiseOnly;
    std::unique_ptr<Attachments::ButtonAttachment> learnAttachment, noiseOnlyAttachment;
    juce::Rectangle<int> noteArea;
    juce::String message;
};

// ---- External Audio Effect ---------------------------------------------------------

// The channel menus both hardware devices use.
namespace externalmenu {
// Menu ids: 1 is None; a port is 2 + 2 * first channel, plus 1 when it is a single channel.
inline int id(ExternalLink::Port p) noexcept { return p.first < 0 ? 1 : 2 + 2 * p.first + (p.stereo ? 0 : 1); }
inline ExternalLink::Port port(int id) noexcept {
    if (id < 2) return {-1, true};
    return {(id - 2) / 2, (id - 2) % 2 == 0};
}
inline juce::String label(ExternalLink::Port p) {
    return p.stereo ? juce::String(p.first + 1) + "-" + juce::String(p.first + 2) : juce::String(p.first + 1);
}
// Rebuilds a menu only when the device's channels or the chosen port change, so an open list is left alone.
inline void fill(juce::ComboBox& box, std::pair<int, int>& key, ExternalLink::Port chosen, int lowest, int available) {
    const std::pair<int, int> next{available, id(chosen)};
    if (next == key) return;
    key = next;
    box.clear(juce::dontSendNotification);
    box.addItem("None", 1);
    for (int c = lowest; c + 1 < available; c += 2) box.addItem(label({c, true}), id({c, true}));
    for (int c = lowest; c < available; ++c) box.addItem(label({c, false}), id({c, false}));
    if (box.indexOfItemId(id(chosen)) < 0) {   // saved with another device: keep it, and say so
        const bool present = chosen.first >= lowest && chosen.first + (chosen.stereo ? 1 : 0) < available;
        box.addItem(label(chosen) + (present ? "" : " (unavailable)"), id(chosen));
    }
    box.setSelectedId(id(chosen), juce::dontSendNotification);
}
}  // namespace externalmenu

class ExternalEditor final : public EffectEditor {
public:
    explicit ExternalEditor(ExternalEffect& e) : EffectEditor(e, ui::colours::accent, 640, 280), device(e) {
        addKnob(external::sendGain, "Send gain"); addKnob(external::returnGain, "Return gain");
        addKnob(external::mix, "Mix"); addKnob(external::offset, "Offset");
        addAndMakeVisible(sends); addAndMakeVisible(returns); addAndMakeVisible(ping);
        sends.onChange = [this] { device.setSendPort(port(sends.getSelectedId())); tick(); };
        returns.onChange = [this] { device.setReturnPort(port(returns.getSelectedId())); tick(); };
        ping.onClick = [this] { device.startPing(); };
        tick();
        finishSetup();
    }
    juce::ComboBox& sendMenu() noexcept { return sends; }
    juce::ComboBox& returnMenu() noexcept { return returns; }
    juce::TextButton& pingButton() noexcept { return ping; }
    const juce::String& statusLine() const noexcept { return shown; }

    void tick() override {
        fill(sends, sendKey, device.sendPort(), 2, device.availableOutputs());
        fill(returns, returnKey, device.returnPort(), 0, device.availableInputs());
        const auto state = device.pingState();
        ping.setEnabled(device.sendPort().first >= 0 && device.returnPort().first >= 0
                        && state != PingState::listening && state != PingState::measuring);
        if (const auto next = device.status(); next != shown) { shown = next; repaint(statusArea); }
    }
    void paint(juce::Graphics& g) override {
        EffectEditor::paint(g);
        ui::drawCaption(g, "Send", sendCaption);
        ui::drawCaption(g, "Return", returnCaption);
        ui::drawCaption(g, shown, statusArea, ui::colours::text);
    }
    void resized() override {
        auto area = content();
        auto row = area.removeFromTop(32);
        sendCaption = row.removeFromLeft(48); sends.setBounds(row.removeFromLeft(160)); row.removeFromLeft(18);
        returnCaption = row.removeFromLeft(64); returns.setBounds(row.removeFromLeft(160)); row.removeFromLeft(18);
        ping.setBounds(row.removeFromLeft(90));
        area.removeFromTop(8);
        statusArea = area.removeFromTop(20);
        area.removeFromTop(12);
        layoutKnobs(area, 0, 4, area.getWidth() / 4);
    }
private:
    static int id(ExternalLink::Port p) noexcept { return externalmenu::id(p); }
    static ExternalLink::Port port(int id) noexcept { return externalmenu::port(id); }
    static void fill(juce::ComboBox& box, std::pair<int, int>& key, ExternalLink::Port chosen, int lowest, int available) {
        externalmenu::fill(box, key, chosen, lowest, available);
    }
    ExternalEffect& device;
    juce::ComboBox sends, returns;
    juce::TextButton ping{"Ping"};
    std::pair<int, int> sendKey{-1, -1}, returnKey{-1, -1};
    juce::Rectangle<int> sendCaption, returnCaption, statusArea;
    juce::String shown;
};

// ---- External Instrument -----------------------------------------------------------

class ExternalInstrumentEditor final : public EffectEditor {
public:
    explicit ExternalInstrumentEditor(ExternalInstrument& e) : EffectEditor(e, ui::colours::accent, 640, 280), device(e) {
        headerNote = "Stock instrument";
        addKnob(external::returnGain, "Return gain"); addKnob(external::offset, "Offset");
        addAndMakeVisible(returns); addAndMakeVisible(ping);
        returns.onChange = [this] { device.setReturnPort(externalmenu::port(returns.getSelectedId())); tick(); };
        ping.onClick = [this] { device.startPing(); };
        tick();
        finishSetup();
    }
    juce::ComboBox& returnMenu() noexcept { return returns; }
    juce::TextButton& pingButton() noexcept { return ping; }
    const juce::String& statusLine() const noexcept { return shown; }
    const juce::String& midiLine() const noexcept { return midi; }

    void tick() override {
        externalmenu::fill(returns, returnKey, device.returnPort(), 0, device.availableInputs());
        const auto state = device.pingState();
        ping.setEnabled(device.returnPort().first >= 0 && state != PingState::listening && state != PingState::measuring);
        if (const auto next = device.status(); next != shown) { shown = next; repaint(statusArea); }
        if (const auto next = device.midiOutLine(); next != midi) { midi = next; repaint(midiArea); }
    }
    void paint(juce::Graphics& g) override {
        EffectEditor::paint(g);
        ui::drawCaption(g, "Return", returnCaption);
        ui::drawCaption(g, midi, midiArea, ui::colours::textDim);
        ui::drawCaption(g, shown, statusArea, ui::colours::text);
    }
    void resized() override {
        auto area = content();
        auto row = area.removeFromTop(32);
        returnCaption = row.removeFromLeft(64); returns.setBounds(row.removeFromLeft(160)); row.removeFromLeft(18);
        ping.setBounds(row.removeFromLeft(90));
        area.removeFromTop(8);
        midiArea = area.removeFromTop(20);
        statusArea = area.removeFromTop(20);
        area.removeFromTop(12);
        layoutKnobs(area, 0, 2, area.getWidth() / 4);
    }
private:
    ExternalInstrument& device;
    juce::ComboBox returns;
    juce::TextButton ping{"Ping"};
    std::pair<int, int> returnKey{-1, -1};
    juce::Rectangle<int> returnCaption, midiArea, statusArea;
    juce::String shown, midi;
};

// Umbilical for the External Audio Effect.
class UmbilicalEditor final : public DrawnEditor {
public:
    explicit UmbilicalEditor(ExternalEffect& e)
        : DrawnEditor(e, [] { return umbilical::teal(); }, "Umbilical", locale::Id::umbilLevels, locale::Id::umbilBlend, locale::Id::umbilLatency), device(e) {
        addFaceKnob(external::sendGain, locale::Id::umbilSendGain, {78.0f, 160.0f, 150.0f, 168.0f});
        addFaceKnob(external::returnGain, locale::Id::umbilReturnGain, {78.0f, 364.0f, 150.0f, 168.0f});
        addFaceKnob(external::mix, locale::Id::umbilMix, {972.0f, 160.0f, 150.0f, 168.0f});
        addFaceKnob(external::offset, locale::Id::umbilOffset, {972.0f, 364.0f, 150.0f, 168.0f});
        addAction(locale::Id::umbilPing, [this] { device.startPing(); });
        addAndMakeVisible(sends); addAndMakeVisible(returns);
        sends.onChange = [this] { device.setSendPort(externalmenu::port(sends.getSelectedId())); tick(); };
        returns.onChange = [this] { device.setReturnPort(externalmenu::port(returns.getSelectedId())); tick(); };
        refresh();
        open();
    }
    juce::ComboBox& sendMenu() noexcept { return sends; }
    juce::ComboBox& returnMenu() noexcept { return returns; }
    juce::ToggleButton& pingButton() noexcept { return switchButton(0); }
    const juce::String& statusLine() const noexcept { return shown; }
    void resized() override {
        DrawnEditor::resized();
        sends.setBounds(board.place(330.0f, 576.0f, 196.0f, 34.0f));
        returns.setBounds(board.place(538.0f, 576.0f, 196.0f, 34.0f));
        pingButton().setBounds(board.place(750.0f, 574.0f, 120.0f, 38.0f));
    }
    void tick() override { refresh(); DrawnEditor::tick(); }
private:
    void refresh() {
        externalmenu::fill(sends, sendKey, device.sendPort(), 2, device.availableOutputs());
        externalmenu::fill(returns, returnKey, device.returnPort(), 0, device.availableInputs());
        sends.setTitle(locale::tr(locale::Id::umbilSend));
        returns.setTitle(locale::tr(locale::Id::umbilReturn));
        const auto state = device.pingState();
        pingButton().setEnabled(device.sendPort().first >= 0 && device.returnPort().first >= 0 && state != PingState::listening && state != PingState::measuring);
        shown = device.status();
    }
    static juce::String named(locale::Id id, ExternalLink::Port p) {
        return locale::tr(id) + (p.first < 0 ? juce::String() : " " + externalmenu::label(p));
    }
    void paintArt(juce::Graphics& g) override {
        const auto to = device.sendPort(), from = device.returnPort();
        umbilical::paintLoop(g, named(locale::Id::umbilSend, to), named(locale::Id::umbilReturn, from), to.first >= 0, from.first >= 0, shown);
    }
    locale::Id readoutName() const override { return locale::Id::umbilLatency; }
    juce::String readoutValue() const override { return juce::String(device.getLatencySamples()) + " smp"; }
    std::vector<double> settingsKey() const override {
        auto key = DrawnEditor::settingsKey();
        for (const double v : {static_cast<double>(shown.hashCode64()), static_cast<double>(externalmenu::id(device.sendPort())),
                               static_cast<double>(externalmenu::id(device.returnPort())), static_cast<double>(device.getLatencySamples())})
            key.push_back(v);
        return key;
    }
    ExternalEffect& device;
    juce::ComboBox sends, returns;
    std::pair<int, int> sendKey{-1, -1}, returnKey{-1, -1};
    juce::String shown;
};

// Remote Craft for the External Instrument.
class RemoteCraftEditor final : public DrawnEditor {
public:
    explicit RemoteCraftEditor(ExternalInstrument& e)
        : DrawnEditor(e, [] { return umbilical::violet(); }, "Remote Craft", locale::Id::remoteBack, locale::Id::remoteTiming, locale::Id::remoteLatency), device(e) {
        addFaceKnob(external::returnGain, locale::Id::remoteReturnGain, {78.0f, 160.0f, 150.0f, 168.0f});
        addFaceKnob(external::offset, locale::Id::remoteOffset, {972.0f, 160.0f, 150.0f, 168.0f});
        addAction(locale::Id::remotePing, [this] { device.startPing(); });
        addAndMakeVisible(returns);
        returns.onChange = [this] { device.setReturnPort(externalmenu::port(returns.getSelectedId())); tick(); };
        refresh();
        open();
    }
    juce::ComboBox& returnMenu() noexcept { return returns; }
    juce::ToggleButton& pingButton() noexcept { return switchButton(0); }
    const juce::String& statusLine() const noexcept { return shown; }
    const juce::String& midiLine() const noexcept { return midi; }
    void resized() override {
        DrawnEditor::resized();
        returns.setBounds(board.place(420.0f, 576.0f, 220.0f, 34.0f));
        pingButton().setBounds(board.place(660.0f, 574.0f, 120.0f, 38.0f));
    }
    void tick() override { refresh(); DrawnEditor::tick(); }
private:
    void refresh() {
        externalmenu::fill(returns, returnKey, device.returnPort(), 0, device.availableInputs());
        returns.setTitle(locale::tr(locale::Id::remoteReturn));
        const auto state = device.pingState();
        pingButton().setEnabled(device.returnPort().first >= 0 && state != PingState::listening && state != PingState::measuring);
        shown = device.status();
        midi = device.midiOutLine();
    }
    void paintArt(juce::Graphics& g) override {
        const auto from = device.returnPort();
        const auto back = locale::tr(locale::Id::remoteAudioBack) + (from.first < 0 ? juce::String() : " " + externalmenu::label(from));
        umbilical::paintRemote(g, locale::tr(locale::Id::remoteMidiOut), back, from.first >= 0, midi, shown);
    }
    locale::Id readoutName() const override { return locale::Id::remoteLatency; }
    juce::String readoutValue() const override { return juce::String(device.getLatencySamples()) + " smp"; }
    std::vector<double> settingsKey() const override {
        auto key = DrawnEditor::settingsKey();
        for (const double v : {static_cast<double>(shown.hashCode64()), static_cast<double>(midi.hashCode64()),
                               static_cast<double>(externalmenu::id(device.returnPort())), static_cast<double>(device.getLatencySamples())})
            key.push_back(v);
        return key;
    }
    ExternalInstrument& device;
    juce::ComboBox returns;
    std::pair<int, int> returnKey{-1, -1};
    juce::String shown, midi;
};

// Alien Whistler's Field Station face (ListeningPostSkin.h): its nine knobs round a screen that traces the pitch of a
// sample phrase over a radio dial. The needle on the dial is the pitch that is sounding.
class ListeningPostEditor final : public StationEditor {
public:
    explicit ListeningPostEditor(Whistler& e) : StationEditor(e, listeningpost::lamp), device(e) {
        for (std::size_t k = 0; k < std::size(whistler::controls); ++k) {
            auto& knob = addKnob(whistler::controls[k].parameter, locale::tr(whistler::controls[k].label));
            knob.wear(look);
            const auto place = listeningpost::knobPlace(k);
            knob.slider.getProperties().set("caption", " ");   // the look writes the name itself
            knob.slider.getProperties().set("nameShare", place.name / (place.dial + place.name));
        }
        speak();
        follow();
        finishSetup();
    }
    ~ListeningPostEditor() override { stopTimer(); knobs.clear(); }   // they wear `look`, which goes before the base class does
    // What the face shows, for tests.
    const listeningpost::Settings& settings() const noexcept { return shown; }
    const listeningpost::Tuned& tuned() const noexcept { return now; }
    std::vector<listeningpost::Words> lettering() const { return listeningpost::words(effect.getName(), shown, now); }
    void paint(juce::Graphics& g) override {
        namespace skin = listeningpost;
        picture.draw(g, getLocalBounds(), board, [](juce::Graphics& still) { skin::paintStill(still); });
        const auto asked = g.getClipBounds().toFloat() / board.scale;   // on the board
        {
            juce::Graphics::ScopedSaveState state(g);
            g.addTransform(board.transform());
            if (asked.intersects(skin::plot.expanded(2.0f))) skin::paintTrace(g, shown);
            if (asked.intersects(skin::waveArea)) skin::paintWave(g, shown.colour);
            if (asked.intersects(skin::dialScreen)) skin::paintNeedle(g, now);
            if (asked.intersects(skin::echoScreen)) skin::paintEcho(g, shown.space);
        }
        skin::paintWords(g, lettering(), board.scale);
    }
    void resized() override {
        board = station::Board::fit(getLocalBounds());
        look.scale = board.scale;
        for (std::size_t k = 0; k < knobs.size(); ++k) {
            const auto place = listeningpost::knobPlace(k);
            placeKnob(k, place.area.getX(), place.area.getY(), place.area.getWidth(), place.area.getHeight(), place.value);
        }
    }
    void tick() override {
        if (locale::language() != spoken) speak();
        follow();
        followTheme();
    }
private:
    // The names, in the language in use; it can change while the window is open.
    void speak() {
        spoken = locale::language();
        for (std::size_t k = 0; k < knobs.size(); ++k) {
            const auto name = locale::tr(whistler::controls[k].label);
            knobs[k]->slider.setName(name);
            knobs[k]->slider.setTitle(name);
            knobs[k]->slider.setTooltip(locale::tr(locale::Id::devResetTip).replace("%1", name));
        }
        repaint();
    }
    // Catches the picture up with the knobs, and the needle and the read-out with the sound.
    void follow() {
        namespace skin = listeningpost;
        if (const auto next = skin::settingsOf(effect); !drawn || !(next == shown)) {
            shown = next;
            redraw(skin::glass);
            redraw(skin::echoScreen);
        }
        const auto heard = device.heard();
        const skin::Tuned next{heard.pitch, heard.vibrato, heard.sounding};
        if (!drawn || skin::tunedNote(next) != skin::tunedNote(now) || skin::tunedHz(next) != skin::tunedHz(now)) redraw(skin::readout);
        if (!drawn || next.sounding != now.sounding || std::abs(skin::needleX(next) - skin::needleX(now)) * board.scale >= 0.25f) redraw(skin::dialScreen);
        now = next;
        drawn = true;
    }
    Whistler& device;
    listeningpost::KnobLook look;
    listeningpost::Settings shown;
    listeningpost::Tuned now;
    locale::Language spoken{locale::language()};
    bool drawn{};
};

// ---- Looper ----------------------------------------------------------------------

class LooperEditor final : public EffectEditor {
public:
    explicit LooperEditor(LooperEffect& e) : EffectEditor(e, juce::Colour(0xff62d9a4), 760, 500), looper(e) {
        for (std::size_t l = 0; l < rows.size(); ++l) {
            auto& row = rows[l];
            addKnob(looper::level[l], "Level " + juce::String(static_cast<int>(l) + 1));
            bind(row.record, "Record", looper::record[l]);
            bind(row.mute, "Mute", looper::mute[l]);
            bind(row.undo, "Undo", looper::undo[l]);
            bind(row.clear, "Clear", looper::clear[l]);
        }
        addKnob(looper::feedback, "Feedback"); addKnob(looper::dry, "Dry");
        bind(stopAll, "Stop all", looper::stop);
        snap.addItemList(looper::snapNames(), 1);
        snap.setTitle("Snap first loop");
        addAndMakeVisible(snap);
        snapAttachment = std::make_unique<Attachments::ComboBoxAttachment>(e.parameters, looper::snap, snap);
        follow(snap, looper::snap);
        finishSetup();
    }
    void resized() override {
        auto area = content();
        auto global = area.removeFromBottom(92);
        for (std::size_t l = 0; l < rows.size(); ++l) {
            auto& row = rows[l];
            auto line = area.removeFromTop(area.getHeight() / static_cast<int>(rows.size() - l)).reduced(0, 3);
            knobs[l]->setBounds(line.removeFromRight(84));
            auto buttons = line.removeFromBottom(line.getHeight() / 2).reduced(0, 2);
            const int width = buttons.getWidth() / 4;
            for (auto* b : {&row.record, &row.mute, &row.undo, &row.clear}) b->setBounds(buttons.removeFromLeft(width).reduced(3, 0));
            row.status = line.reduced(3, 2);
        }
        layoutKnobs(global.removeFromRight(184), 4, 2);
        auto controls = global.withSizeKeepingCentre(global.getWidth(), 30);
        stopAll.setBounds(controls.removeFromLeft(120).reduced(3, 0));
        snap.setBounds(controls.removeFromLeft(120).reduced(3, 0));
    }
    void paint(juce::Graphics& g) override {
        EffectEditor::paint(g);
        const auto& engine = looper.engine();
        for (int l = 0; l < dsp::Looper::lanes; ++l) {
            auto bar = rows[static_cast<std::size_t>(l)].status;
            const auto state = engine.state(l);
            const int length = engine.length(l);
            const bool writing = state == dsp::Looper::State::recording || state == dsp::Looper::State::overdubbing;
            g.setColour(ui::colours::raised);
            g.fillRoundedRectangle(bar.toFloat(), 3.0f);
            if (state != dsp::Looper::State::empty && state != dsp::Looper::State::recording && length > 0) {
                g.setColour((writing ? juce::Colour(0xffe8776b) : accent).withAlpha(engine.muted(l) ? 0.15f : 0.45f));
                g.fillRoundedRectangle(bar.toFloat().withWidth(static_cast<float>(bar.getWidth()) * static_cast<float>(engine.position(l)) / static_cast<float>(length)), 3.0f);
            }
            juce::String text = "Lane " + juce::String(l + 1) + "  ";
            const double seconds = (state == dsp::Looper::State::recording ? engine.position(l) : length) / engine.sampleRate();
            if (state == dsp::Looper::State::empty) text << "empty";
            else text << (state == dsp::Looper::State::recording ? "recording" : state == dsp::Looper::State::overdubbing ? "overdubbing"
                          : engine.muted(l) ? "muted" : engine.stopped() ? "stopped" : "playing")
                      << "  " << juce::String(seconds, 1) << " s";
            if (looper.notSaved(l)) text << "  (not saved: too long)";
            g.setColour(writing ? juce::Colour(0xffe8776b) : ui::colours::text);
            g.setFont(ui::font(13.0f, writing));
            g.drawText(text, bar.reduced(8, 0), juce::Justification::centredLeft);
        }
    }
private:
    struct Row { juce::TextButton record, mute, undo, clear; juce::Rectangle<int> status; };
    // The parameter is high while the button is held, so the effect sees one press.
    void bind(juce::TextButton& button, const char* caption, const char* id) {
        auto* p = effect.parameters.getParameter(id);
        button.setButtonText(caption);
        button.setTitle(p->getName(64));
        button.onStateChange = [&button, p, down = false]() mutable {
            if (button.isDown() == down) return;
            down = button.isDown();
            if (down) p->beginChangeGesture();
            p->setValueNotifyingHost(down ? 1.0f : 0.0f);
            if (!down) p->endChangeGesture();
        };
        addAndMakeVisible(button);
    }
    void tick() override { repaint(); }
    LooperEffect& looper;
    std::array<Row, dsp::Looper::lanes> rows;
    juce::TextButton stopAll;
    juce::ComboBox snap;
    std::unique_ptr<Attachments::ComboBoxAttachment> snapAttachment;
};

} // namespace alien::stock

#include "devices/DeviceEditor.h"

namespace alien::stock {

// REQ-21: a Plug Studio device in one slot. Its face: the macro knobs that move something, and the tools behind them.
class UserDeviceEditor final : public EffectEditor {
public:
    explicit UserDeviceEditor(UserDeviceEffect& device)
        : EffectEditor(device, ui::colours::accent, 420, 250), title(device.deviceName()) {
        const auto spec = device.spec();
        if (spec.colour != 0) accent = juce::Colour(spec.colour);
        headerNote = spec.wired ? "Plug Studio device, wired" : "Plug Studio device";
        juce::StringArray tools;
        for (std::size_t i = 0; i < spec.blocks.size(); ++i)
            if (const auto* tool = device.tool(i)) tools.add(tool->getName() + (spec.blocks[i].bypass ? " (off)" : ""));
        chain.setText((title.isNotEmpty() ? title + ": " : juce::String()) + tools.joinIntoString(", "), juce::dontSendNotification);
        chain.setJustificationType(juce::Justification::centred);
        chain.setMinimumHorizontalScale(0.7f);
        chain.setColour(juce::Label::textColourId, ui::colours::textDim);
        addAndMakeVisible(chain);
        for (std::size_t i = 0; i < spec.knobs.size(); ++i)
            if (!spec.knobs[i].targets.empty())
                addKnob(userdevice::ids[i], spec.knobs[i].name.isNotEmpty() ? spec.knobs[i].name : "Macro " + juce::String(static_cast<int>(i) + 1));
        if (knobCount() == 0) desiredHeight = 150;
        finishSetup();
    }
    void resized() override {
        auto area = content();
        chain.setBounds(area.removeFromBottom(40));
        const auto perRow = std::min<std::size_t>(4, knobCount());
        if (knobCount() > 4) layoutKnobs(area.removeFromTop(area.getHeight() / 2), 0, perRow);
        layoutKnobs(area, knobCount() > 4 ? 4 : 0, knobCount() > 4 ? knobCount() - 4 : knobCount());
    }

private:
    juce::String title;
    juce::Label chain;
};

inline juce::AudioProcessorEditor* makeEditor(Effect& effect) {
    const juce::String id(effect.effectInfo().id);
    if (id == catalog[0].id) {
        if (ui::stationFaces) return new SixEquj5Editor(static_cast<EqEffect&>(effect));
        return new EqEditor(static_cast<EqEffect&>(effect));
    }
    if (id == catalog[1].id) {
        if (ui::stationFaces) return new SilencersEditor(static_cast<CompressorEffect&>(effect));
        return new CompressorEditor(static_cast<CompressorEffect&>(effect));
    }
    if (id == catalog[2].id) {
        if (ui::stationFaces) return new HollowMoonEditor(static_cast<ReverbEffect&>(effect));
        return new ReverbEditor(static_cast<ReverbEffect&>(effect));
    }
    if (id == catalog[3].id) {
        if (ui::stationFaces) return new SignalReturnEditor(static_cast<DelayEffect&>(effect));
        return new DelayEditor(static_cast<DelayEffect&>(effect));
    }
    if (id == catalog[4].id) {
        if (ui::stationFaces) return new RoswellLimiterEditor(static_cast<LimiterEffect&>(effect));
        return new LimiterEditor(static_cast<LimiterEffect&>(effect));
    }
    if (id == catalog[5].id) {
        if (ui::stationFaces) return new SaucerBayEditor(static_cast<FilterEffect&>(effect));
        return new FilterEditor(static_cast<FilterEffect&>(effect));
    }
    if (id == catalog[6].id) {
        if (ui::stationFaces) return new TimberlineEditor(static_cast<SaturatorEffect&>(effect));
        return new SaturatorEditor(static_cast<SaturatorEffect&>(effect));
    }
    if (id == catalog[7].id) {
        if (ui::stationFaces) return new NightWatchGateEditor(static_cast<GateEffect&>(effect));
        return new GateEditor(static_cast<GateEffect&>(effect));
    }
    if (id == catalog[8].id) {
        if (ui::stationFaces) return new SaucerBayChorusEditor(static_cast<ChorusEffect&>(effect));
        return new ChorusEditor(static_cast<ChorusEffect&>(effect));
    }
    if (id == catalog[9].id) {
        if (ui::stationFaces) return new PhaseRingsEditor(static_cast<PhaserEffect&>(effect));
        return new PhaserEditor(static_cast<PhaserEffect&>(effect));
    }
    if (id == catalog[10].id) {
        if (ui::stationFaces) return new ImpactEditor(static_cast<TransientEffect&>(effect));
        return new TransientEditor(static_cast<TransientEffect&>(effect));
    }
    if (id == catalog[11].id) {
        if (ui::stationFaces) return new BlurryEvidenceEditor(static_cast<BitCrusherEffect&>(effect));
        return new BitCrusherEditor(static_cast<BitCrusherEffect&>(effect));
    }
    if (id == catalog[12].id) {
        if (ui::stationFaces) return new WideArrayEditor(static_cast<StereoImagerEffect&>(effect));
        return new StereoImagerEditor(static_cast<StereoImagerEffect&>(effect));
    }
    if (id == catalog[13].id) {
        if (ui::stationFaces) return new JetWakeEditor(static_cast<FlangerEffect&>(effect));
        return new FlangerEditor(static_cast<FlangerEffect&>(effect));
    }
    if (id == catalog[14].id) {
        if (ui::stationFaces) return new WhisperTrapEditor(static_cast<DeEsserEffect&>(effect));
        return new DeEsserEditor(static_cast<DeEsserEffect&>(effect));
    }
    if (id == catalog[15].id) {
        if (ui::stationFaces) return new ThreeMoonsEditor(static_cast<MultibandEffect&>(effect));
        return new MultibandEditor(static_cast<MultibandEffect&>(effect));
    }
    if (id == catalog[16].id) {
        if (ui::stationFaces) return new ChamberEditor(static_cast<ConvolutionEffect&>(effect));
        return new ConvolutionEditor(static_cast<ConvolutionEffect&>(effect));
    }
    if (id == catalog[17].id) {
        if (ui::stationFaces) return new LandingLockEditor(static_cast<PitchCorrectEffect&>(effect));
        return new PitchCorrectEditor(static_cast<PitchCorrectEffect&>(effect));
    }
    if (id == catalog[18].id) {
        if (ui::stationFaces) return new UmbilicalEditor(static_cast<ExternalEffect&>(effect));
        return new ExternalEditor(static_cast<ExternalEffect&>(effect));
    }
    if (id == catalog[19].id) {
        if (ui::stationFaces) return new RoswellUtilityEditor(static_cast<UtilityEffect&>(effect));
        return new UtilityEditor(static_cast<UtilityEffect&>(effect));
    }
    if (id == catalog[20].id) {
        if (ui::stationFaces) return new ErraticFlightEditor(static_cast<AutoPanEffect&>(effect));
        return new AutoPanEditor(static_cast<AutoPanEffect&>(effect));
    }
    if (id == catalog[21].id) {
        if (ui::stationFaces) return new ReactorCoreEditor(static_cast<OverdriveEffect&>(effect));
        return new OverdriveEditor(static_cast<OverdriveEffect&>(effect));
    }
    if (id == catalog[22].id) {
        if (ui::stationFaces) return new NightWatchRingEditor(static_cast<RingModEffect&>(effect));
        return new RingModEditor(static_cast<RingModEffect&>(effect));
    }
    if (id == catalog[23].id) {
        if (ui::stationFaces) return new TreeLineEditor(static_cast<SoftClipEffect&>(effect));
        return new SoftClipEditor(static_cast<SoftClipEffect&>(effect));
    }
    if (id == catalog[24].id) {
        if (ui::stationFaces) return new GoldenRecordEditor(static_cast<VinylEffect&>(effect));
        return new VinylEditor(static_cast<VinylEffect&>(effect));
    }
    if (id == catalog[25].id) {
        if (ui::stationFaces) return new TractorSweepEditor(static_cast<AutoFilterEffect&>(effect));
        return new AutoFilterEditor(static_cast<AutoFilterEffect&>(effect));
    }
    if (id == catalog[26].id) {
        if (ui::stationFaces) return new MothershipPaEditor(static_cast<CabinetAmpEffect&>(effect));
        return new CabinetAmpEditor(static_cast<CabinetAmpEffect&>(effect));
    }
    if (id == catalog[27].id) {
        if (ui::stationFaces) return new CryptidCamEditor(static_cast<BeatRepeatEffect&>(effect));
        return new BeatRepeatEditor(static_cast<BeatRepeatEffect&>(effect));
    }
    if (id == catalog[28].id) {
        if (ui::stationFaces) return new MeteorShowerEditor(static_cast<GrainDelayEffect&>(effect));
        return new GrainDelayEditor(static_cast<GrainDelayEffect&>(effect));
    }
    if (id == catalog[29].id) {
        if (ui::stationFaces) return new CraterForgeEditor(static_cast<DrumBusEffect&>(effect));
        return new DrumBusEditor(static_cast<DrumBusEffect&>(effect));
    }
    if (id == catalog[30].id) {
        if (ui::stationFaces) return new MissingTimeEditor(static_cast<EchoEffect&>(effect));
        return new EchoEditor(static_cast<EchoEffect&>(effect));
    }
    if (id == catalog[31].id) {
        if (ui::stationFaces) return new DopplerEditor(static_cast<FrequencyShifterEffect&>(effect));
        return new FrequencyShifterEditor(static_cast<FrequencyShifterEffect&>(effect));
    }
    if (id == catalog[32].id) {
        if (ui::stationFaces) return new OrbitDeckEditor(static_cast<LooperEffect&>(effect));
        return new LooperEditor(static_cast<LooperEffect&>(effect));
    }
    if (id == catalog[33].id) {
        if (ui::stationFaces) return new FirstContactEditor(static_cast<VocoderEffect&>(effect));
        return new VocoderEditor(static_cast<VocoderEffect&>(effect));
    }
    if (id == catalog[34].id) {
        if (ui::stationFaces) return new RadioSweepEditor(static_cast<DenoiseEffect&>(effect));
        return new DenoiseEditor(static_cast<DenoiseEffect&>(effect));
    }
    if (id == instrumentCatalog[0].id) {
        if (ui::stationFaces) return new RemoteCraftEditor(static_cast<ExternalInstrument&>(effect));
        return new ExternalInstrumentEditor(static_cast<ExternalInstrument&>(effect));
    }
    if (id == instrumentCatalog[1].id && ui::stationFaces) return new ListeningPostEditor(static_cast<Whistler&>(effect));
    if (id == userdevice::info.id) return new UserDeviceEditor(static_cast<UserDeviceEffect&>(effect));
    if (effect.deviceText() != nullptr) return new DeviceEditor(effect);
    return nullptr;
}
// Including this header installs the editors; without it the host shows its generic one.
inline const bool editorsRegistered = (Effect::editorFactory = &makeEditor, true);

} // namespace alien::stock
