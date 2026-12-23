#pragma once
#include "CommandEngine.h"
#include "ProjectController.h"
#include "StudioTheme.h"
#include <algorithm>
#include <cmath>
#include <functional>
#include <map>
#include <optional>
#include <vector>

// PARITY-33: the tempo lane under the Song. The tempo map is stepped, so it is drawn as steps with a point on each
// change and one at the start for the project tempo. A click adds a change on the grid, a drag moves it, a right-click
// removes it and Shift-drag draws a run of changes. Each gesture is one Undo step through the tempo commands.
// It shares the Song's horizontal scale: the owner gives it the canvas's tick/x mapping and grid.
namespace alien {

class TempoLaneView final : public juce::Component {
public:
    static constexpr int laneHeight = 96;
    static constexpr float grabRadius = 7.0f;

    std::function<double(std::int64_t)> xForTick;
    std::function<double(double)> tickAtX;
    std::function<std::int64_t(double, bool)> snapTick;   // (tick, bypass the grid)
    std::function<std::int64_t()> gridTicks;
    std::function<void(const std::vector<command::Command>&, const juce::String&)> apply;   // one Undo step
    int labelWidth{156};   // the canvas's track headers

    explicit TempoLaneView(ProjectController& c) : controller(c) {
        setName("Tempo lane");
        setHelpText("Click to add a tempo change. Drag a point to move it. Right-click removes it. Shift-drag draws a tempo line. "
                    "The point at the start is the project tempo. Alt keeps the exact position and two decimals.");
    }

    // Where a tempo at a tick is in the lane.
    juce::Point<float> pointFor(std::int64_t tick, double bpm) const {
        const auto [low, high] = range();
        const float top = 8.0f, height = static_cast<float>(std::max(1, getHeight() - 16));
        const float y = top + height * static_cast<float>((high - std::clamp(bpm, low, high)) / (high - low));
        return {static_cast<float>(xForTick ? xForTick(tick) : 0.0), y};
    }

    void paint(juce::Graphics& g) override {
        g.fillAll(ui::colours::surface);
        const auto [low, high] = range();
        g.setColour(ui::colours::textFaint);
        g.drawHorizontalLine(0, 0.0f, static_cast<float>(getWidth()));
        g.setFont(ui::font(11.0f, true));
        g.drawText("TEMPO", 10, 6, labelWidth - 20, 16, juce::Justification::centredLeft);
        g.setFont(ui::monoFont(10.5f));
        g.drawText(juce::String(high, 0), 10, 4, labelWidth - 16, 12, juce::Justification::centredRight);
        g.drawText(juce::String(low, 0), 10, getHeight() - 16, labelWidth - 16, 12, juce::Justification::centredRight);
        g.reduceClipRegion(labelWidth, 0, std::max(0, getWidth() - labelWidth), getHeight());
        const auto points = shownPoints();
        juce::Path line;
        for (std::size_t i = 0; i < points.size(); ++i) {
            const auto at = pointFor(points[i].tick, points[i].bpm);
            if (i == 0) line.startNewSubPath(at);
            else { line.lineTo(at.x, pointFor(points[i - 1].tick, points[i - 1].bpm).y); line.lineTo(at); }
        }
        line.lineTo(static_cast<float>(getWidth()), pointFor(points.back().tick, points.back().bpm).y);
        g.setColour(ui::colours::accent);
        g.strokePath(line, juce::PathStrokeType(1.5f));
        for (const auto& p : points) {
            const auto at = pointFor(p.tick, p.bpm);
            g.fillEllipse(juce::Rectangle<float>(6.0f, 6.0f).withCentre(at));
        }
        if (gesture != Gesture::none && readout.has_value()) {
            g.setColour(ui::colours::textDim);
            const auto at = pointFor(readout->tick, readout->bpm);
            g.drawText(juce::String(readout->bpm, std::abs(readout->bpm - std::round(readout->bpm)) < 0.005 ? 0 : 2) + " BPM",
                       juce::Rectangle<float>(at.x + 8.0f, std::max(0.0f, at.y - 16.0f), 80.0f, 14.0f), juce::Justification::centredLeft);
        }
    }

    void mouseDown(const juce::MouseEvent& e) override {
        cancel();
        if (e.x < labelWidth || !xForTick || !tickAtX || !snapTick) return;
        frozen = range();
        const auto hit = pointAt(e.position);
        if (e.mods.isPopupMenu()) {
            if (hit && *hit > 0) send({command::RemoveTempoChange{*hit}}, "Remove tempo change");
            frozen.reset();
            return;
        }
        if (e.mods.isShiftDown()) { gesture = Gesture::draw; drawTo(e); }
        else if (hit) {
            gesture = Gesture::move;
            origin = *hit;
            readout = Point{*hit, controller.songTempo().tempoAt(static_cast<double>(*hit))};
        } else {
            const auto tick = snapTick(tickAtX(e.position.x), e.mods.isAltDown());
            if (tick <= 0 || tick > length()) { frozen.reset(); return; }
            gesture = Gesture::add;
            readout = Point{tick, bpmAt(e)};
        }
        repaint();
    }

    void mouseDrag(const juce::MouseEvent& e) override {
        if (gesture == Gesture::none) return;
        if (gesture == Gesture::draw) drawTo(e);
        else {
            auto tick = readout->tick;
            if (gesture == Gesture::add || origin > 0)   // the project tempo stays at the start
                tick = std::clamp<std::int64_t>(snapTick(tickAtX(e.position.x), e.mods.isAltDown()), 1, length());
            readout = Point{tick, bpmAt(e)};
        }
        moved = true;
        repaint();
    }

    void mouseUp(const juce::MouseEvent&) override {
        const auto done = gesture;
        const auto at = readout;
        const auto line = drawn;
        const auto from = origin;
        const bool wasMoved = moved;
        cancel();
        if (done == Gesture::add) send({command::SetTempoChange{at->tick, at->bpm}}, "Add tempo change");
        else if (done == Gesture::move && wasMoved) {
            if (from == 0) send({command::SetTempo{at->bpm}}, "Set tempo");
            else {
                std::vector<command::Command> edits;
                if (at->tick != from) edits.push_back(command::MoveTempoChange{from, at->tick});
                edits.push_back(command::SetTempoChange{at->tick, at->bpm});
                send(edits, "Move tempo change");
            }
        } else if (done == Gesture::draw && !line.empty()) {
            std::vector<command::Command> edits;
            const auto first = line.begin()->first, last = line.rbegin()->first;
            std::size_t kept = line.size();
            for (const auto& c : controller.timeline().tempoChanges) {
                if (c.tick < first || c.tick > last) ++kept;
                else if (!line.contains(c.tick)) edits.push_back(command::RemoveTempoChange{c.tick});
            }
            if (kept > timeline::maxTempoChanges) { repaint(); return; }
            for (const auto& [tick, bpm] : line) edits.push_back(command::SetTempoChange{tick, bpm});
            send(edits, "Draw tempo");
        }
        repaint();
    }

private:
    struct Point { std::int64_t tick{}; double bpm{}; };
    enum class Gesture { none, add, move, draw };

    ProjectController& controller;
    Gesture gesture{Gesture::none};
    std::optional<Point> readout, last;
    std::map<std::int64_t, double> drawn;
    std::optional<std::pair<double, double>> frozen;   // the scale holds still during a gesture
    std::int64_t origin{};
    bool moved{};

    std::int64_t length() const { return controller.timeline().length(); }
    void cancel() {
        gesture = Gesture::none; readout.reset(); last.reset(); drawn.clear(); frozen.reset(); moved = false;
    }
    void send(const std::vector<command::Command>& edits, const juce::String& label) {
        if (apply && !edits.empty()) apply(edits, label);
        repaint();
    }
    // The scale: the song's tempos with 20 BPM of room, on whole tens.
    std::pair<double, double> range() const {
        if (frozen) return *frozen;
        double low = controller.document().bpm, high = low;
        for (const auto& c : controller.timeline().tempoChanges) { low = std::min(low, c.bpm); high = std::max(high, c.bpm); }
        return {std::max(timeline::minTempo, std::floor((low - 20.0) / 10.0) * 10.0),
                std::min(timeline::maxTempo, std::ceil((high + 20.0) / 10.0) * 10.0)};
    }
    double bpmAt(const juce::MouseEvent& e) const {
        const auto [low, high] = range();
        const double share = (e.position.y - 8.0) / std::max(1, getHeight() - 16);
        const double bpm = std::clamp(high - share * (high - low), timeline::minTempo, timeline::maxTempo);
        return e.mods.isAltDown() ? std::round(bpm * 100.0) / 100.0 : std::round(bpm);
    }
    // The tick of the point under the pointer, if any.
    std::optional<std::int64_t> pointAt(juce::Point<float> p) const {
        std::optional<std::int64_t> found;
        float best = grabRadius;
        for (const auto& point : shownPoints()) {
            const float distance = pointFor(point.tick, point.bpm).getDistanceFrom(p);
            if (distance <= best) { best = distance; found = point.tick; }
        }
        return found;
    }
    // Puts a change on every grid step from the last pointer position to this one.
    void drawTo(const juce::MouseEvent& e) {
        const Point now{std::max<std::int64_t>(0, static_cast<std::int64_t>(std::llround(tickAtX(e.position.x)))), bpmAt(e)};
        const auto step = std::max<std::int64_t>(1, gridTicks ? gridTicks() : timeline::ticksPerBeat);
        const auto from = last.value_or(now);
        const auto a = snapTick(static_cast<double>(from.tick), false), b = snapTick(static_cast<double>(now.tick), false);
        const auto low = std::min(a, b), high = std::max(a, b);
        for (auto tick = low; tick <= high && drawn.size() <= timeline::maxTempoChanges; tick += step) {
            if (tick <= 0 || tick > length()) continue;
            const double share = a == b ? 1.0 : static_cast<double>(tick - a) / static_cast<double>(b - a);
            const double bpm = from.bpm + (now.bpm - from.bpm) * share;
            drawn[tick] = e.mods.isAltDown() ? std::round(bpm * 100.0) / 100.0 : std::round(bpm);
            readout = Point{tick, drawn[tick]};
        }
        last = now;
    }
    // The points as they would be after the gesture in progress.
    std::vector<Point> shownPoints() const {
        std::map<std::int64_t, double> map{{0, static_cast<double>(controller.document().bpm)}};
        for (const auto& c : controller.timeline().tempoChanges) map[c.tick] = c.bpm;
        if (gesture == Gesture::draw && !drawn.empty()) {
            map.erase(map.lower_bound(std::max<std::int64_t>(1, drawn.begin()->first)), map.upper_bound(drawn.rbegin()->first));
            for (const auto& [tick, bpm] : drawn) map[tick] = bpm;
        } else if (gesture != Gesture::none && gesture != Gesture::draw && readout) {
            if (gesture == Gesture::move && origin > 0) map.erase(origin);
            map[readout->tick] = readout->bpm;
        }
        std::vector<Point> out;
        for (const auto& [tick, bpm] : map) out.push_back({tick, bpm});
        return out;
    }
};

} // namespace alien
