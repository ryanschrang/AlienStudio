#pragma once
// Crop Circle: the synth editor's Field Station page for operator FM sounds. A field seen from above with one circle per
// operator of the routing; stalks run from an operator to each one it bends. Everything about a circle comes from the
// settings as the engine uses them (SynthEngine::operatorSample); the rows of standing crop and the swirl are decoration.
#include "MothershipSkin.h"

namespace alien::cropcircle {
namespace desk = synthstation;
namespace station = stock::station;

inline juce::Colour heardLamp() { return station::readable(ui::colours::accent, station::plate()); }
inline juce::Colour bendLamp() { return station::readable(ui::colours::warning, station::plate()); }

// ---- What the operators do ------------------------------------------------------------------
inline const fm::Algorithm& routingOf(int index) { return fm::algorithms[static_cast<std::size_t>(std::clamp(index, 0, fm::algorithmCount - 1))]; }
inline bool heard(const fm::Algorithm& routing, int op) { return ((routing.carriers >> op) & 1) != 0; }
inline bool bends(const fm::Algorithm& routing, int op, int target) { return ((routing.modulators[static_cast<std::size_t>(target)] >> op) & 1) != 0; }
// From 0 to 1. For a heard operator: how loud it is. For one that bends: how far, which the engine takes as level squared.
inline double strength(const fm::Algorithm& routing, int op, double level) { return heard(routing, op) ? level : level * level; }
// Whether an operator reaches the sound: heard with a level, or bending one that does. Without `level`, whether it would if it had one.
inline bool reaches(const Patch& patch, int op, bool withLevel = true) {
    const auto& routing = routingOf(patch.fmAlgorithm);
    if (op >= routing.operators || (withLevel && patch.fmOps[static_cast<std::size_t>(op)].level <= 0.0)) return false;
    if (heard(routing, op)) return true;
    for (int target = 0; target < op; ++target) if (bends(routing, op, target) && reaches(patch, target)) return true;
    return false;
}
// How many operators can be heard as the levels are now.
inline int heardNow(const Patch& patch) {
    int count = 0;
    for (int op = 0; op < routingOf(patch.fmAlgorithm).operators; ++op) if (heard(routingOf(patch.fmAlgorithm), op) && reaches(patch, op)) ++count;
    return count;
}
// One ring for every doubling of the ratio above its lowest, 0.25: none there, two at 1, seven at 32.
inline int ringsFor(double ratio) { return std::clamp(static_cast<int>(std::floor(std::log2(ratio / 0.25) + 1.0e-6)), 0, 7); }
inline juce::String ratioText(double ratio) { return ui::utf8("\xc3\x97") + juce::String(ratio, 2); }
// The operators that `op` bends: "3", "1, 4" or "1 to 5".
inline juce::String targetsOf(const fm::Algorithm& routing, int op) {
    std::vector<int> all;
    for (int target = 0; target < routing.operators; ++target) if (bends(routing, op, target)) all.push_back(target + 1);
    if (all.size() > 2 && all.back() - all.front() + 1 == static_cast<int>(all.size())) return juce::String(all.front()) + " " + locale::tr(locale::Id::fmRange) + " " + juce::String(all.back());
    juce::String text;
    for (const int target : all) text << (text.isEmpty() ? "" : ", ") << target;
    return text;
}

// ---- Where everything is, in board units ------------------------------------------------------
inline constexpr float largest = 106.0f, smallest = 44.0f, hub = 23.0f;   // a circle's radius at full strength and at none, and its middle
inline const juce::Rectangle<float> field{26.0f, 102.0f, 918.0f, 658.0f}, envelopeScreen{986.0f, 504.0f, 336.0f, 116.0f};
inline juce::Rectangle<float> glass() { return field.reduced(8.0f); }

// The circle grows in step with what the operator does: its area over the smallest one's is `strength` of the whole.
inline float radiusFor(double strength) { return std::sqrt(smallest * smallest + (largest * largest - smallest * smallest) * static_cast<float>(strength)); }
// How far from the hub each ring is, out of a circle with `count` of them.
inline float ringAt(int index, int count, float radius) { return hub + (radius - hub) * static_cast<float>(index + 1) / static_cast<float>(count + 1); }
inline float loopRadius(double feedback) { return feedback <= 0.0 ? 0.0f : 12.0f + 30.0f * static_cast<float>(feedback); }
inline juce::Point<float> loopCentre(juce::Point<float> circle, float radius, double feedback) {
    return circle.getPointOnCircumference(radius + 0.55f * loopRadius(feedback), -juce::MathConstants<float>::pi * 0.25f);
}

using Places = std::array<juce::Point<float>, 6>;
inline const Places& placesFor(int algorithm) {
    // Columns of three and of two, and the two rows. An operator is above, or beside, the one it bends.
    constexpr float a = 175.0f, b = 485.0f, c = 795.0f, l = 270.0f, r = 700.0f, top = 248.0f, mid = 419.0f, low = 590.0f;
    static const std::array<Places, 16> all{{
        {{{l, low}, {r, low}, {r, top}, {l, top}}},                                        // 4>3>2>1: along the top, down, and back
        {{{790.0f, mid}, {b, mid}, {200.0f, top}, {200.0f, low}}},                         // (3+4)>2>1
        {{{770.0f, mid}, {465.0f, top}, {a, top}, {465.0f, low}}},                         // 3>2>1, 4>1
        {{{770.0f, mid}, {465.0f, low}, {465.0f, top}, {a, top}}},                         // 4>3>1, 2>1
        {{{l, low}, {l, top}, {r, low}, {r, top}}},                                        // 2>1, 4>3
        {{{a, low}, {b, low}, {c, low}, {b, top}}},                                        // 4>1, 4>2, 4>3
        {{{a, low}, {b, low}, {c, low}, {c, top}}},                                        // 4>3, 1, 2
        {{{l, top}, {r, top}, {l, low}, {r, low}}},                                        // four heard
        {{{a, low}, {b, low}, {c, low}, {c, top}, {b, top}, {a, top}}},                    // 6>5>4>3>2>1: along the top, down, and back
        {{{c, top}, {b, top}, {a, top}, {c, low}, {b, low}, {a, low}}},                    // 3>2>1, 6>5>4
        {{{a, low}, {a, top}, {b, low}, {b, top}, {c, low}, {c, top}}},                    // 2>1, 4>3, 6>5
        {{{b, low}, {a, low}, {c, low}, {c, top}, {b, top}, {a, top}}},                    // 2>1, 6>5>4>3
        {{{a, top}, {245.0f, low}, {b, low}, {725.0f, low}, {c, top}, {b, top}}},          // 6 into all
        {{{b, low}, {a, low}, {a, top}, {b, top}, {c, top}, {c, low}}},                    // 2 to 6 into 1
        {{{a, low}, {a, top}, {b, top}, {c, top}, {b, low}, {c, low}}},                    // 2>1, 3 to 6 heard
        {{{a, top}, {b, top}, {c, top}, {a, low}, {b, low}, {c, low}}},                    // six heard
    }};
    return all[static_cast<std::size_t>(std::clamp(algorithm, 0, fm::algorithmCount - 1))];
}
// The middle line of the stalks from one circle to another, from edge to edge.
inline juce::Line<float> linkBetween(juce::Point<float> from, float fromRadius, juce::Point<float> to, float toRadius) {
    const juce::Line<float> whole(from, to);
    return {whole.getPointAlongLine(fromRadius + 5.0f), whole.getPointAlongLine(whole.getLength() - toRadius - 7.0f)};
}
inline juce::Font tagFont() { return station::lettering(16.0f, false, 0.02f); }
inline juce::Rectangle<float> tagFor(juce::Point<float> circle, float radius, const juce::String& text) {
    const float width = juce::GlyphArrangement::getStringWidth(tagFont(), text) + 38.0f;
    return juce::Rectangle<float>(width, 24.0f).withCentre({circle.x, circle.y + radius + 34.0f});
}

class Page final : public desk::Page {
public:
    struct Operator {   // what is drawn of one operator
        float radius{};
        int rings{};
        juce::String tag;
        bool heard{}, works{}, chosen{};
        bool operator==(const Operator&) const = default;
    };
    struct State {
        int algorithm{-1}, count{}, voices{}, chosen{};
        double feedback{};
        std::array<Operator, 6> operators;
        std::array<double, 4> envelope{};
    };
    const State& shown() const noexcept { return now; }

    juce::String name() const override { return "Crop Circle"; }
    juce::Colour lamp() const override { return heardLamp(); }
    // The operator's knobs have the colour of what the chosen operator does.
    juce::Colour lampOf(const desk::Part& part) const override {
        return part.key.startsWith("op") ? roleLamp(now.operators[static_cast<std::size_t>(now.chosen)].heard) : part.lamp();
    }
    const std::vector<desk::Part>& parts() const override {
        using desk::Kind;
        static const std::vector<desk::Part> all{
            {"fmAlgorithm", Kind::list, {}, {1104.0f, 111.0f, 218.0f, 30.0f}, heardLamp},
            {"fmFeedback", Kind::knob, "Feedback", {982.0f, 152.0f, 112.0f, 134.0f}, bendLamp},
            {"cutoff", Kind::knob, "Cutoff", {1098.0f, 152.0f, 112.0f, 134.0f}, heardLamp},
            {"resonance", Kind::knob, "Resonance", {1214.0f, 152.0f, 112.0f, 134.0f}, heardLamp},
            {"operator", Kind::list, {}, {1104.0f, 315.0f, 218.0f, 30.0f}, heardLamp},
            {"opRatio", Kind::knob, "Ratio", {982.0f, 378.0f, 112.0f, 120.0f}, heardLamp},
            {"opDetune", Kind::knob, "Detune", {1098.0f, 378.0f, 112.0f, 120.0f}, heardLamp},
            {"opLevel", Kind::knob, "Level", {1214.0f, 378.0f, 112.0f, 120.0f}, heardLamp},
            {"opAttack", Kind::knob, "Attack", {980.0f, 630.0f, 86.0f, 120.0f}, heardLamp},
            {"opDecay", Kind::knob, "Decay", {1067.0f, 630.0f, 86.0f, 120.0f}, heardLamp},
            {"opSustain", Kind::knob, "Sustain", {1154.0f, 630.0f, 86.0f, 120.0f}, heardLamp},
            {"opRelease", Kind::knob, "Release", {1241.0f, 630.0f, 86.0f, 120.0f}, heardLamp}};
        return all;
    }

    void follow(desk::Desk& on, const Patch& patch) override {
        const auto& routing = routingOf(patch.fmAlgorithm);
        State next;
        next.algorithm = patch.fmAlgorithm;
        next.count = routing.operators;
        next.voices = heardNow(patch);
        next.chosen = std::clamp(on.part<juce::ComboBox>("operator").getSelectedId() - 1, 0, routing.operators - 1);
        next.feedback = patch.fmFeedback;
        for (int k = 0; k < routing.operators; ++k) {
            const auto& op = patch.fmOps[static_cast<std::size_t>(k)];
            auto& drawn = next.operators[static_cast<std::size_t>(k)];
            drawn = {radiusFor(strength(routing, k, op.level)), ringsFor(op.ratio), ratioText(op.ratio) + " " + roleText(routing, k), heard(routing, k), reaches(patch, k), k == next.chosen};
        }
        const auto& op = patch.fmOps[static_cast<std::size_t>(next.chosen)];
        next.envelope = {op.attack, op.decay, op.sustain, op.release};

        const bool works = next.operators[static_cast<std::size_t>(next.chosen)].works;
        for (const char* key : {"opRatio", "opDetune", "opAttack", "opDecay", "opSustain", "opRelease"}) on.sleep(key, !works);
        on.sleep("opLevel", !reaches(patch, next.chosen, false));
        on.sleep("fmFeedback", !next.operators[static_cast<std::size_t>(next.count - 1)].works);

        const auto before = std::exchange(now, next);
        const bool changedRole = before.algorithm < 0 || before.operators[static_cast<std::size_t>(before.chosen)].heard != next.operators[static_cast<std::size_t>(next.chosen)].heard;
        if (changedRole) on.relight();
        if (before.count != next.count || before.voices != next.voices) on.redraw(soundScreen);
        if (before.algorithm != next.algorithm) { on.redraw(field); on.redraw(roleLine); }
        else for (int k = 0; k < next.count; ++k)
            if (before.operators[static_cast<std::size_t>(k)] != next.operators[static_cast<std::size_t>(k)] || (k == next.count - 1 && before.feedback != next.feedback)) on.redraw(reachOf(k));
        if (before.chosen != next.chosen) on.redraw(roleLine);
        if (before.envelope != next.envelope || before.chosen != next.chosen || changedRole || before.operators[static_cast<std::size_t>(before.chosen)].works != works) on.redraw(envelopeScreen);
    }

    // A circle chooses its operator, as the list does.
    int targetAt(juce::Point<float> at) const override {
        for (int k = 0; k < now.count; ++k) {
            const auto& op = now.operators[static_cast<std::size_t>(k)];
            if (place(k).getDistanceFrom(at) <= op.radius + 6.0f || tagFor(place(k), op.radius, op.tag).contains(at)) return k;
        }
        return -1;
    }
    void press(desk::Desk& on, int target) override { on.part<juce::ComboBox>("operator").setSelectedId(target + 1, juce::sendNotificationSync); }

    void paintStill(juce::Graphics& g) const override {
        const auto main = heardLamp(), bend = bendLamp();
        station::paintDisplay(g, field, station::lit(ui::colours::warning), station::lit(ui::colours::accent), [&] { paintCrop(g); });
        desk::paintPanel(g, routingPanel, "Routing", main, 0.0f);
        desk::paintPanel(g, operatorPanel, "Operator", main, 0.0f);
        station::paintReadout(g, soundScreen, 10.0f);
        station::paintReadout(g, envelopeScreen, 10.0f);
        // What the picture means, at the foot.
        station::paintPlate(g, station::cut(keyPlate, 12.0f));
        const auto side = juce::Justification::centredLeft;
        const auto dot = [&](float x, juce::Colour colour) { g.setColour(colour); g.fillEllipse(juce::Rectangle<float>(11.0f, 11.0f).withCentre({x, 793.0f})); };
        float x = keyPlate.getX() + 22.0f;
        for (const auto& [id, colour] : {std::pair(locale::Id::fmKeyHeard, main), std::pair(locale::Id::fmKeyBends, bend)}) {
            dot(x, colour);
            station::write(g, locale::tr(id), {x + 14.0f, 782.0f, 420.0f, 22.0f}, keySize, ui::colours::text, side, false, 0.02f);
            x += 14.0f + juce::GlyphArrangement::getStringWidth(station::lettering(keySize, false, 0.02f), locale::tr(id)) + 36.0f;
        }
        const juce::Point<float> rings{keyPlate.getX() + 22.0f, 819.0f};
        g.setColour(ui::colours::textDim);
        for (const float r : {3.0f, 6.0f, 9.0f}) g.drawEllipse(juce::Rectangle<float>(2.0f * r, 2.0f * r).withCentre(rings), 1.2f);
        station::write(g, locale::tr(locale::Id::fmKeyRings), {rings.x + 14.0f, 808.0f, 700.0f, 22.0f}, keySize, ui::colours::text, side, false, 0.02f);
    }

    void paintLive(juce::Graphics& g) const override {
        const auto side = juce::Justification::centredLeft;
        const auto room = soundScreen.reduced(16.0f, 0.0f);
        station::write(g, "OPERATOR FM", room.withTrimmedTop(4.0f).withHeight(21.0f), 19.0f, station::lit(ui::colours::accent), side, true, 0.1f);
        station::write(g, countText(now.count, now.voices), room.withTrimmedTop(25.0f).withHeight(17.0f), 15.0f, desk::PartLook::words(), side, false, 0.02f);
        const auto& chosen = now.operators[static_cast<std::size_t>(now.chosen)];
        station::write(g, levelText(routingOf(now.algorithm), now.chosen), roleLine, keySize, roleLamp(chosen.heard), side, false, 0.02f);
        if (g.clipRegionIntersects(envelopeScreen.getSmallestIntegerContainer())) paintEnvelope(g, chosen);

        if (!g.clipRegionIntersects(glass().getSmallestIntegerContainer())) return;
        juce::Graphics::ScopedSaveState state(g);
        g.reduceClipRegion(station::cut(glass(), 22.0f));
        const auto visible = [&](juce::Rectangle<float> r) { return g.clipRegionIntersects(r.getSmallestIntegerContainer()); };
        const auto& routing = routingOf(now.algorithm);
        for (int k = 0; k < now.count; ++k)
            for (int target = 0; target < now.count; ++target)
                if (bends(routing, k, target) && visible(linkBounds(k, target))) paintLink(g, k, target);
        if (now.feedback > 0.0 && visible(reachOf(now.count - 1))) paintLoop(g);
        for (int k = 0; k < now.count; ++k) if (visible(ownArea(k))) paintCircle(g, k);
        for (int k = 0; k < now.count; ++k) if (visible(ownArea(k))) paintTag(g, k);
    }

    static juce::String roleText(const fm::Algorithm& routing, int op) {
        return heard(routing, op) ? locale::tr(locale::Id::fmHeard) : locale::tr(locale::Id::fmBends) + " " + targetsOf(routing, op);
    }
    static juce::String levelText(const fm::Algorithm& routing, int op) {
        return heard(routing, op) ? locale::tr(locale::Id::fmLevelHeard) : locale::tr(locale::Id::fmLevelBends).replace("%1", targetsOf(routing, op));
    }
    static juce::String countText(int count, int voices) { return locale::tr(locale::Id::fmCount).replace("%1", juce::String(count)).replace("%2", juce::String(voices)); }
    static constexpr float keySize = 16.0f;
    static inline const juce::Rectangle<float> routingPanel{970.0f, 102.0f, 368.0f, 194.0f}, operatorPanel{970.0f, 306.0f, 368.0f, 454.0f};
    static inline const juce::Rectangle<float> soundScreen{1078.0f, 28.0f, 236.0f, 46.0f}, roleLine{986.0f, 353.0f, 340.0f, 22.0f}, keyPlate{300.0f, 774.0f, 760.0f, 66.0f};

private:
    State now;

    static juce::Colour roleLamp(bool isHeard) { return isHeard ? heardLamp() : bendLamp(); }
    static juce::Colour sleepy() { return desk::PartLook::faint(); }
    juce::Colour light(int k) const {
        const auto& op = now.operators[static_cast<std::size_t>(k)];
        return !op.works ? sleepy() : station::lit(op.heard ? ui::colours::accent : ui::colours::warning);
    }
    juce::Point<float> place(int k) const { return placesFor(now.algorithm)[static_cast<std::size_t>(k)]; }
    float radius(int k) const { return now.operators[static_cast<std::size_t>(k)].radius; }
    static juce::Rectangle<float> disc(juce::Point<float> at, float r) { return juce::Rectangle<float>(2.0f * r, 2.0f * r).withCentre(at); }
    juce::Line<float> link(int from, int to) const { return linkBetween(place(from), radius(from), place(to), radius(to)); }
    // Room for an operator at any size: a setting can shrink it, and what it leaves has to be repainted as well.
    juce::Rectangle<float> ownArea(int k) const { return disc(place(k), largest + 28.0f).getUnion({place(k).x - 120.0f, place(k).y, 240.0f, largest + 50.0f}); }
    juce::Rectangle<float> linkBounds(int from, int to) const { return juce::Rectangle<float>(place(from), place(to)).expanded(18.0f); }
    juce::Rectangle<float> reachOf(int k) const {   // the operator, its stalks, and its loop if it has one
        auto all = ownArea(k);
        const auto& routing = routingOf(now.algorithm);
        for (int other = 0; other < now.count; ++other) {
            if (bends(routing, k, other)) all = all.getUnion(linkBounds(k, other));
            if (bends(routing, other, k)) all = all.getUnion(linkBounds(other, k));
        }
        if (k == now.count - 1) all = all.getUnion(disc(place(k), largest + 46.0f));
        return all;
    }

    static void paintCrop(juce::Graphics& g) {   // standing crop, in rows
        const auto r = glass();
        const auto green = station::lit(ui::colours::accent);
        juce::ColourGradient moon(green.withAlpha(0.13f), r.getCentreX(), r.getY() + 120.0f, green.withAlpha(0.02f), r.getRight(), r.getBottom(), true);
        g.setGradientFill(moon);
        g.fillRect(r);
        juce::Random random(1978);
        for (float x = r.getX() + 6.0f; x < r.getRight(); x += 9.5f) {
            float y = r.getY() - 20.0f * random.nextFloat();
            while (y < r.getBottom()) {
                const float length = 16.0f + 26.0f * random.nextFloat(), lean = -1.5f + 3.0f * random.nextFloat();
                g.setColour(station::mixed(desk::PartLook::faint(), green, 0.3f).withAlpha(0.1f + 0.16f * random.nextFloat()));
                g.drawLine(x, y, x + lean, y + length, 1.6f);
                y += length + 5.0f;
            }
        }
    }

    // Laid stalks from an operator to the one it bends, with their tips at the end they reach.
    void paintLink(juce::Graphics& g, int from, int to) const {
        const auto line = link(from, to);
        const auto a = line.getStart(), b = line.getEnd();
        const auto along = (b - a) / juce::jmax(1.0f, line.getLength()), across = juce::Point<float>(-along.y, along.x);
        const bool works = now.operators[static_cast<std::size_t>(from)].works;
        const auto startColour = light(from), endColour = works ? light(to) : startColour;
        const juce::ColourGradient fill(startColour.withMultipliedAlpha(works ? 0.95f : 0.5f), a, endColour.withMultipliedAlpha(works ? 0.95f : 0.5f), b, false);
        juce::Path stalks, bed;
        const auto foot = b - along * 11.0f;
        for (int i = -2; i <= 2; ++i) {
            const auto shift = across * (4.6f * static_cast<float>(i));
            stalks.startNewSubPath(a + shift);
            stalks.lineTo(foot + shift);
        }
        bed.startNewSubPath(a); bed.lineTo(b);
        g.setColour(station::screen().withAlpha(0.9f));
        g.strokePath(bed, juce::PathStrokeType(27.0f));
        if (works) station::glow(g, bed, juce::FillType(fill), 0.05f, 30.0f);
        g.setGradientFill(fill);
        g.strokePath(stalks, juce::PathStrokeType(1.9f));
        juce::Path tip;
        tip.addTriangle(b, foot + across * 13.0f, foot - across * 13.0f);
        g.setColour(endColour.withMultipliedAlpha(works ? 1.0f : 0.6f));
        g.fillPath(tip);
    }

    // The highest operator fed back into itself: a loop at its shoulder that grows with Feedback.
    void paintLoop(juce::Graphics& g) const {
        const int k = now.count - 1;
        const auto centre = loopCentre(place(k), radius(k), now.feedback);
        const float outer = loopRadius(now.feedback);
        const auto colour = now.operators[static_cast<std::size_t>(k)].works ? station::lit(ui::colours::warning) : sleepy();
        g.setColour(station::screen());
        g.fillEllipse(disc(centre, outer + 3.0f));
        juce::Path ring;
        ring.addEllipse(disc(centre, outer - 2.0f));
        station::glow(g, ring, colour, 0.05f, 16.0f);
        g.setColour(colour);
        for (float r = outer; r > juce::jmax(4.0f, outer - 14.0f); r -= 4.4f) g.drawEllipse(disc(centre, r), 1.8f);
    }

    void paintCircle(juce::Graphics& g, int k) const {
        const auto& op = now.operators[static_cast<std::size_t>(k)];
        const auto at = place(k);
        const auto colour = light(k);
        const float r = op.radius;
        const auto whole = juce::MathConstants<float>::twoPi;
        if (op.works) {
            const float reach = r + 26.0f;
            juce::ColourGradient halo(colour.withAlpha(op.chosen ? 0.3f : 0.14f), at.x, at.y, colour.withAlpha(0.0f), at.x + reach, at.y, true);
            g.setGradientFill(halo);
            g.fillEllipse(disc(at, reach));
        }
        g.setColour(station::mixed(station::screen(), juce::Colours::black, 0.35f));
        g.fillEllipse(disc(at, r + 4.0f));
        const int stalks = juce::jlimit(30, 72, juce::roundToInt(r * 0.68f));
        for (const bool bright : {false, true}) {   // the swirl
            juce::Path laid;
            for (int i = bright ? 0 : 1; i < stalks; i += 2) {
                const float a = whole * static_cast<float>(i) / static_cast<float>(stalks);
                laid.startNewSubPath(at.getPointOnCircumference(hub, a));
                laid.quadraticTo(at.getPointOnCircumference(hub + (r - hub) * 0.5f, a + 0.3f), at.getPointOnCircumference(r - 1.0f, a + 0.85f));
            }
            g.setColour(colour.withMultipliedAlpha(bright ? 0.85f : 0.42f));
            g.strokePath(laid, juce::PathStrokeType(1.7f));
        }
        const float band = (r - hub) / static_cast<float>(op.rings + 1);
        for (int i = 0; i < op.rings; ++i) {   // rings of standing crop, one for each doubling of the ratio
            g.setColour(station::mixed(station::screen(), juce::Colours::black, 0.35f));
            g.drawEllipse(disc(at, ringAt(i, op.rings, r)), juce::jlimit(1.3f, 6.0f, band * 0.5f));
        }
        juce::Path edge;
        edge.addEllipse(disc(at, r));
        if (op.works) station::glow(g, edge, colour, 0.05f, 12.0f);
        g.setColour(colour);
        g.strokePath(edge, juce::PathStrokeType(op.chosen ? 3.0f : 2.0f));

        // The middle, a metal cap with the number. The chosen one is lit.
        g.setColour(juce::Colours::black.withAlpha(0.7f));
        g.fillEllipse(disc(at.translated(0.0f, 2.0f), hub + 2.0f));
        const auto light1 = op.chosen ? station::mixed(colour, juce::Colours::white, 0.25f) : juce::Colour(0xff4a5361), dark = op.chosen ? colour : juce::Colour(0xff14171d);
        g.setGradientFill(juce::ColourGradient(light1, at.x, at.y - hub, dark, at.x, at.y + hub, false));
        g.fillEllipse(disc(at, hub));
        g.setColour(juce::Colour(0xff6a7687).withAlpha(0.9f));
        g.drawEllipse(disc(at, hub), 1.3f);
        const auto number = op.chosen ? station::readable(station::screen(), colour) : juce::Colour(0xffeef2f7);
        station::write(g, juce::String(k + 1), disc(at, hub), 25.0f, number, juce::Justification::centred, true, 0.0f);
        if (op.chosen) {
            g.setColour(colour);
            for (int i = 0; i < 28; ++i) g.fillEllipse(disc(at.getPointOnCircumference(r + 13.0f, whole * static_cast<float>(i) / 28.0f), 2.6f));
        }
    }

    void paintTag(juce::Graphics& g, int k) const {
        const auto& op = now.operators[static_cast<std::size_t>(k)];
        const auto r = tagFor(place(k), op.radius, op.tag);
        station::paintPlate(g, station::cut(r, 6.0f), station::mixed(juce::Colour(0xff2a2f38), station::screen(), 0.3f), station::mixed(juce::Colour(0xff14171d), station::screen(), 0.3f));
        g.setColour(light(k));
        g.fillEllipse(disc({r.getX() + 15.0f, r.getCentreY()}, 4.5f));
        g.setColour(op.works ? juce::Colour(0xffeef2f7) : juce::Colour(0xffa3adbb));
        g.setFont(tagFont());
        g.drawText(op.tag, r.withTrimmedLeft(26.0f), juce::Justification::centredLeft, false);
    }

    // The chosen operator's own envelope through one note. The dashed line is where the key is let go.
    void paintEnvelope(juce::Graphics& g, const Operator& chosen) const {
        const auto inside = envelopeScreen.reduced(14.0f, 14.0f);
        const mothership::Envelope line{now.envelope[0], now.envelope[1], now.envelope[2], now.envelope[3]};
        const auto colour = !chosen.works ? sleepy() : station::lit(chosen.heard ? ui::colours::accent : ui::colours::warning);
        const auto at = [&](double seconds, double level) {
            return juce::Point<float>(inside.getX() + inside.getWidth() * static_cast<float>(seconds / line.span()), inside.getBottom() - inside.getHeight() * static_cast<float>(level));
        };
        g.setColour(juce::Colours::white.withAlpha(0.13f));
        g.fillRect(inside.getX(), inside.getBottom(), inside.getWidth(), 1.0f);
        const float off = at(line.noteOff(), 0.0).x;
        for (float y = inside.getY(); y < inside.getBottom(); y += 8.0f) g.fillRect(off - 0.5f, y, 1.0f, 4.0f);
        juce::Path shape;
        shape.startNewSubPath(at(0.0, 0.0));
        shape.lineTo(at(line.attack, 1.0));
        shape.lineTo(at(line.attack + line.decay, line.sustain));
        shape.lineTo(at(line.noteOff(), line.sustain));
        shape.lineTo(at(line.span(), 0.0));
        auto filled = shape;
        filled.closeSubPath();
        g.setColour(colour.withMultipliedAlpha(0.16f));
        g.fillPath(filled);
        if (chosen.works) station::glow(g, shape, colour, 0.06f, 12.0f);
        g.setColour(colour);
        g.strokePath(shape, juce::PathStrokeType(2.4f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
    }
};
} // namespace alien::cropcircle
