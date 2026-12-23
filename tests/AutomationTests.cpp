#include <string>
#include "Automation.h"
#include "TrackMixer.h"
#include "Timeline.h"
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <limits>
static void check(bool ok, const char* message) { if (!ok) { std::fprintf(stderr, "%s\n", message); std::exit(1); } }
int main() {
    using namespace alien::automation;
    Lane lane{0, Parameter::volume, true, {}};
    check(lane.put({0, 0.0f}) && lane.put({100, 2.0f}), "create linear lane");
    check(lane.valueAt(25.0, 1.0f) == 0.5f && lane.valueAt(100.0, 1.0f) == 2.0f, "linear endpoints and interpolation");
    check(lane.valueAt(-1.0, 1.0f) == 0.0f && lane.valueAt(1000.0, 1.0f) == 2.0f, "endpoint hold");
    check(lane.put({0, 0.0f, Curve::hold}) && lane.valueAt(99.9, 1.0f) == 0.0f, "hold curve");
    {   // P0 WS-5: an exponential segment starts slowly and speeds up, 2^(4a), rising or falling, with exact endpoints.
        Lane rising{0, Parameter::volume, true, {}};
        check(rising.put({0, 0.0f, Curve::exponential}) && rising.put({100, 2.0f}), "exponential points are accepted");
        check(rising.valueAt(0, 1) == 0.0f && rising.valueAt(100, 1) == 2.0f && std::abs(rising.valueAt(25, 1) - 2.0f / 15.0f) < 1e-6f
              && std::abs(rising.valueAt(50, 1) - 0.4f) < 1e-6f && std::abs(rising.valueAt(75, 1) - 2.0f * 7.0f / 15.0f) < 1e-6f, "exponential rise at known samples");
        Lane falling{0, Parameter::volume, true, {{0, 2.0f, Curve::exponential}, {100, 0.0f}}};
        check(falling.valid(1, 100) && std::abs(falling.valueAt(50, 1) - 1.6f) < 1e-6f && falling.valueAt(100, 1) == 0.0f, "exponential fall");
        float previous = -1;
        for (int t = 0; t <= 100; ++t) { const float v = rising.valueAt(t, 1); check(v >= previous && v >= 0 && v <= 2, "exponential stays in range and never turns back"); previous = v; }
        Lane single{0, Parameter::pan, true, {{10, -0.5f, Curve::exponential}}};
        check(single.valueAt(0, 0) == -0.5f && single.valueAt(500, 0) == -0.5f, "a single exponential point holds its value");
        check(!rising.put({50, 1.0f, static_cast<Curve>(4)}) && rising.points.size() == 2, "an unknown curve is refused");
        auto bad = rising; bad.points[0].curve = static_cast<Curve>(4); check(!bad.valid(1, 100), "and refused on load");
    }
    {   // P0 WS-5: a bezier segment follows its two handles; the default handles are a straight line.
        Lane straight{0, Parameter::volume, true, {{0, 0.0f, Curve::bezier}, {100, 2.0f}}};
        check(straight.valid(1, 100), "a bezier point with default handles is valid");
        for (int t = 0; t <= 100; t += 5) check(std::abs(straight.valueAt(t, 1) - 0.02f * t) < 1e-5f, "default handles are a straight line");
        Lane s{0, Parameter::volume, true, {{0, 0.0f, Curve::bezier, 0.0f, 1.0f}, {100, 2.0f}}};
        // B(t) = 3(1-t)t^2 + t^3 with handles 0 and 1: 0.15625 at a quarter, 0.5 halfway, 0.84375 at three quarters.
        check(s.valueAt(0, 1) == 0.0f && s.valueAt(100, 1) == 2.0f && std::abs(s.valueAt(25, 1) - 0.3125f) < 1e-5f
              && std::abs(s.valueAt(50, 1) - 1.0f) < 1e-5f && std::abs(s.valueAt(75, 1) - 1.6875f) < 1e-5f, "an S-curve at known samples");
        Lane falling{0, Parameter::pan, true, {{0, 1.0f, Curve::bezier, 1.0f, 1.0f}, {100, -1.0f}}};
        // handles 1, 1: B(t) = 3(1-t)t + t^3... = 1 - (1-t)^3, so halfway is 0.875 of the way down.
        check(std::abs(falling.valueAt(50, 0) - (1.0f - 2.0f * 0.875f)) < 1e-5f && falling.valueAt(100, 0) == -1.0f, "a falling bezier");
        float previous = 3;
        for (int t = 0; t <= 100; ++t) { const float v = falling.valueAt(t, 0); check(v <= previous && v >= -1 && v <= 1, "a bezier with handles inside 0..1 stays in range"); previous = v; }
        Lane single{0, Parameter::pan, true, {{10, -0.5f, Curve::bezier, 0.2f, 0.9f}}};
        check(single.valueAt(0, 0) == -0.5f && single.valueAt(500, 0) == -0.5f, "a single bezier point holds its value");
        check(!s.put({50, 1.0f, Curve::bezier, 1.5f, 0.5f}) && !s.put({50, 1.0f, Curve::bezier, 0.5f, std::numeric_limits<float>::quiet_NaN()})
              && s.points.size() == 2, "handles outside 0..1 are refused");
        check(!s.put({50, 1.0f, Curve::linear, 0.0f, 1.0f}) && s.points.size() == 2, "only a bezier point has handles");
        auto bad = s; bad.points[0].handle2 = -0.1f; check(!bad.valid(1, 100), "and bad handles are refused on load");
    }
    {   // P0 WS-5: a lane reads unless armed; an armed lane plays the same, and a mode out of range is invalid.
        Lane armed{0, Parameter::volume, true, {{0, 0.0f}, {100, 2.0f}}};
        check(armed.mode == WriteMode::read && armed.valid(1, 100), "a lane reads by default");
        armed.mode = WriteMode::touch;
        check(armed.valid(1, 100) && armed.valueAt(50, 1) == 1.0f, "a touch lane is valid and plays its points");
        armed.mode = static_cast<WriteMode>(4); check(!armed.valid(1, 100), "a mode out of range is invalid");
        check(std::string(modeName(WriteMode::latch)) == "latch" && std::string(modeName(WriteMode::write)) == "write", "modes have names");
    }
    check(!lane.put({50, std::numeric_limits<float>::quiet_NaN()}) && lane.points.size() == 2, "NaN rejected");
    check(!lane.put({-1, 1.0f}) && !lane.put({20, 3.0f}), "invalid time/value rejected");
    lane.enabled = false; check(lane.valueAt(50, 0.75f) == 0.75f, "disabled lane restores manual value");
    lane.enabled = true;
    alien::timeline::Timeline t; t.automationLanes = {lane};
    check(t.valid(), "timeline accepts valid automation");
    auto b = t; b.automationLanes.push_back(lane); check(!b.valid(), "duplicate targets rejected");
    b = t; b.automationLanes[0].points.push_back({50, 0.5f}); check(!b.valid(), "unsorted points rejected");
    b = t; b.automationLanes[0].points[1].tick = t.length() + 1; check(!b.valid(), "off-song points rejected");
    b = t; b.automationLanes[0].enabled = false; check(!t.playbackEquals(b), "automation republishes playback");
    b = t; b.tracksSwapped(0, 1); check(b.automationLanes[0].track == 1, "lanes follow track reorder");
    b.trackDeleted(0); check(b.automationLanes[0].track == 0, "lanes follow renumbered tracks");
    b.trackDeleted(0); check(b.automationLanes.empty(), "deleting track deletes its automation");
    alien::TrackMixer mixer; mixer.prepare(48000);
    alien::TrackSettings settings; settings.gain = 0.25f; settings.pan = 0.5f;
    float l = 1.0f, r = 1.0f; mixer.processAutomated(l, r, settings, false);
    check(l == 0.125f && r == 0.25f, "automation applies the exact sample without extra smoothing");
    settings.mute = true; l = r = 1; mixer.processAutomated(l, r, settings, false);
    check(l == 0 && r == 0, "mute still overrides automation");
    for (int k = 0; k < alien::maxReturns; ++k) {   // one send lane per return slot, A-H
        const auto parameter = static_cast<Parameter>(2 + k);
        Lane send{0, parameter, true, {}};
        check(sendIndex(parameter) == k && send.put({0, 0.0f}) && send.put({100, 1.0f}), "send targets and endpoints");
        check(!send.put({50, -0.1f}) && !send.put({50, 1.1f}), "send bounds rejected");
        check(send.valueAt(25, 0) == 0.25f, "send interpolation");
        t.automationLanes.push_back(send);
    }
    t.automationLanes.push_back({0, Parameter::pan, true, {{0, 0}}});
    check(t.valid(), "every parameter fits on a track");
    auto invalid = t; invalid.automationLanes.back().parameter = static_cast<Parameter>(alien::automation::parametersPerTrack);
    check(!invalid.valid() && !validValue(static_cast<Parameter>(alien::automation::parametersPerTrack), 0), "unknown target rejected even with a valid value");
    alien::SendRamp ramp; ramp.prepare(48000); ramp.setTarget(0.25f);
    check(ramp.automated(1) == 1, "automation applies without smoothing");
    const float firstManual = ramp.next();
    check(firstManual < 1 && firstManual > 0.25f, "read bypass glides from automation toward manual");
    for (int i = 0; i < 10000; ++i) ramp.next();
    check(std::abs(ramp.next() - 0.25f) < 0.00001f, "manual target remains intact");
    // PARITY-33: a mute lane is a switch: 0 or 1, held until the next point, never in between.
    Lane mute{0, Parameter::mute, true, {}};
    check(mute.put({0, 0.0f}) && mute.put({100, 1.0f}), "a mute lane takes 0 and 1");
    check(!mute.put({50, 0.5f}) && !validValue(Parameter::mute, 0.5f), "and nothing between");
    check(mute.valueAt(99, 0) == 0.0f && mute.valueAt(100, 0) == 1.0f, "it steps at its point, whatever the curve");
    std::puts("Automation tests passed");
}
