#pragma once
// Umbilical and Remote Craft: the Field Station pictures for the two external hardware devices. Cables from the jacks to a
// saucer, lit when a channel is chosen. Original vector artwork.
#include "DrawnFace.h"
#include "UiLocale.h"

namespace alien::stock::umbilical {

inline juce::Colour teal() { return station::lit(ui::colours::accent); }
inline juce::Colour violet() { return station::lit(juce::Colour(0xffa885ff)); }

inline void jack(juce::Graphics& g, juce::Point<float> at, juce::Colour colour, const juce::String& caption) {
    g.setColour(colour);
    g.drawEllipse(juce::Rectangle<float>(44.0f, 44.0f).withCentre(at), 3.0f);
    g.fillEllipse(juce::Rectangle<float>(14.0f, 14.0f).withCentre(at));
    station::write(g, station::capitals(caption), {at.x - 60.0f, at.y + 28.0f, 190.0f, 22.0f}, 14.0f, ui::colours::text, juce::Justification::centredLeft, true);
}
inline void cable(juce::Graphics& g, juce::Point<float> from, juce::Point<float> to, juce::Colour colour, bool connected) {
    juce::Path p;
    p.startNewSubPath(from);
    p.cubicTo(from.x + 150.0f, from.y, to.x - 60.0f, to.y + 90.0f, to.x, to.y);
    g.setColour(connected ? colour : ui::colours::lineStrong);
    if (connected) { g.strokePath(p, juce::PathStrokeType(3.0f)); return; }
    juce::Path dashed;
    const float dashes[] = {8.0f, 9.0f};
    juce::PathStrokeType(2.0f).createDashedStroke(dashed, p, dashes, 2);
    g.fillPath(dashed);
}
inline void saucer(juce::Graphics& g, juce::Colour colour) {
    g.setColour(colour.withAlpha(0.35f));
    g.fillEllipse(734.0f, 254.0f, 72.0f, 56.0f);
    g.setColour(station::screen());
    g.fillEllipse(680.0f, 290.0f, 180.0f, 44.0f);
    g.setColour(colour);
    g.drawEllipse(680.0f, 290.0f, 180.0f, 44.0f, 2.4f);
}
inline void line(juce::Graphics& g, float y, const juce::String& text) {
    station::write(g, text, {330.0f, y, 540.0f, 24.0f}, 16.0f, ui::colours::text, juce::Justification::centred, true);
}

// The effect: out through Send, back through Return.
inline void paintLoop(juce::Graphics& g, const juce::String& send, const juce::String& back, bool sending, bool returning, const juce::String& status) {
    cable(g, {390.0f, 230.0f}, {690.0f, 302.0f}, teal(), sending);
    cable(g, {390.0f, 420.0f}, {770.0f, 336.0f}, station::lit(ui::colours::warning), returning);
    jack(g, {390.0f, 230.0f}, teal(), send);
    jack(g, {390.0f, 420.0f}, station::lit(ui::colours::warning), back);
    saucer(g, teal());
    line(g, 522.0f, status);
}
// The instrument: notes out on MIDI, sound back through Return.
inline void paintRemote(juce::Graphics& g, const juce::String& midiOut, const juce::String& back, bool returning, const juce::String& midi, const juce::String& status) {
    g.setColour(violet());
    for (int i = 0; i < 3; ++i) {
        juce::Path wave;
        wave.addCentredArc(480.0f + 44.0f * static_cast<float>(i), 260.0f, 40.0f, 52.0f, 0.0f, 0.6f, 2.5f, true);
        g.setColour(violet().withAlpha(1.0f - 0.25f * static_cast<float>(i)));
        g.strokePath(wave, juce::PathStrokeType(3.0f));
    }
    cable(g, {390.0f, 420.0f}, {770.0f, 336.0f}, teal(), returning);
    jack(g, {390.0f, 260.0f}, violet(), midiOut);
    jack(g, {390.0f, 420.0f}, violet(), back);
    saucer(g, violet());
    line(g, 134.0f, midi);
    line(g, 522.0f, status);
}

} // namespace alien::stock::umbilical
