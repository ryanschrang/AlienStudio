#include "MidiFx.h"
#include <cmath>
#include <cstdlib>
#include <memory>
#include <iostream>
#include <new>
#include <set>
#include <vector>

// The processor must never touch the heap once built, so count every allocation.
static std::size_t allocations = 0;
void* operator new(std::size_t size) {
    ++allocations;
    if (auto* p = std::malloc(size == 0 ? 1 : size)) return p;
    throw std::bad_alloc();
}
void operator delete(void* p) noexcept { std::free(p); }
void operator delete(void* p, std::size_t) noexcept { std::free(p); }

static void require(bool ok, const char* message) {
    if (!ok) { std::cerr << message << '\n'; std::exit(1); }
}

using namespace alien::midifx;

struct Ev { int pitch; float velocity; bool on; bool operator==(const Ev&) const = default; };
struct Rig {
    Chain chain;
    std::vector<Ev> out;
    std::set<int> held;   // notes the instrument would be sounding
    int doubleOn{}, strayOff{};
    void emit(int p, float v, bool on) {
        out.push_back({p, v, on});
        if (on) { if (!held.insert(p).second) ++doubleOn; }
        else if (held.erase(p) == 0) ++strayOff;
    }
    void set(const ChainSettings& s) { chain.configure(s, [this](int p, float v, bool on) { emit(p, v, on); }); }
    void note(int p, float v, bool on) { chain.note(p, v, on, [this](int pp, float vv, bool o) { emit(pp, vv, o); }); }
    void run(double from, double to) { chain.advance(from, to, [this](int p, float v, bool on) { emit(p, v, on); }); }
    void flush() { chain.flush([this](int p, float v, bool on) { emit(p, v, on); }); }
    std::vector<int> ons() const { std::vector<int> r; for (const auto& e : out) if (e.on) r.push_back(e.pitch); return r; }
};

static ChainSettings one(Kind kind, std::initializer_list<float> params = {}, bool enabled = true) {
    ChainSettings s;
    auto d = Device::make(kind);
    int i = 0;
    for (const float v : params) d.param[static_cast<std::size_t>(i++)] = v;
    d.enabled = enabled;
    require(s.add(d), "a valid device is accepted");
    return s;
}

int main() {
    // ---- settings -------------------------------------------------------------------------------------------
    {
        ChainSettings s;
        require(s.valid() && s.empty() && !s.active(), "an empty chain is valid and does nothing");
        for (int k = 0; k < kindCount; ++k) require(Device::make(static_cast<Kind>(k)).valid(), "every device's defaults are valid");
        for (int i = 0; i < maxDevices; ++i) require(s.add(Device::make(Kind::pitch)), "a chain takes up to maxDevices");
        require(!s.add(Device::make(Kind::pitch)), "and no more");
        auto bad = Device::make(Kind::pitch); bad.param[0] = 49;
        ChainSettings t;
        require(!t.add(bad) && !bad.valid(), "an out-of-range number is refused");
        bad.param[0] = 0.5f;
        require(!bad.valid(), "a whole-number parameter refuses a fraction");
        auto extra = Device::make(Kind::pitch); extra.param[3] = 1;
        require(!extra.valid(), "a number past the device's own parameters must be zero");
        ChainSettings m;
        m.add(Device::make(Kind::chord)); m.add(Device::make(Kind::scale)); m.add(Device::make(Kind::pitch));
        require(m.move(0, 2) && m.devices[0].kind == Kind::scale && m.devices[2].kind == Kind::chord, "a device moves down the chain");
        require(m.move(2, 0) && m.devices[0].kind == Kind::chord, "and back up");
        require(m.remove(1) && m.count == 2 && m.devices[1].kind == Kind::pitch && m.devices[2] == Device{}, "removing closes the gap and clears the slot");
        require(m.valid() && !m.remove(5), "removing a missing slot is refused");
        const auto clampedDevice = [] { auto d = Device::make(Kind::velocity); d.param[0] = 500; d.param[1] = std::nanf(""); d.param[2] = 0.6f; return d.clamped(); }();
        require(clampedDevice.valid() && clampedDevice.param[0] == 127 && clampedDevice.param[1] == 127 && clampedDevice.param[2] == 1,
                "clamped() brings any numbers into range");
        Kind k{};
        require(kindFromId("noteLength", k) && k == Kind::noteLength && !kindFromId("nope", k) && !kindFromId(nullptr, k), "kinds are found by their saved id");
        for (int i = 0; i < kindCount; ++i) {
            const auto& ki = info(static_cast<Kind>(i));
            Kind back{};
            require(kindFromId(ki.id, back) && static_cast<int>(back) == i, "every saved id maps back to its kind");
        }
    }
    // ---- mailbox ---------------------------------------------------------------------------------------------
    {
        ChainMailbox box;
        require(box.consume() == nullptr, "nothing published, nothing to take");
        require(box.publish(one(Kind::pitch, {7})), "a valid chain is published");
        ChainSettings invalid; invalid.count = 9;
        require(!box.publish(invalid), "an invalid chain is refused");
        box.publish(one(Kind::pitch, {3}));
        const auto* got = box.consume();
        require(got != nullptr && got->devices[0].param[0] == 3 && box.consume() == nullptr, "the newest chain wins, once");
    }
    // ---- pass-through ---------------------------------------------------------------------------------------
    {
        Rig r;
        r.set(ChainSettings{});
        require(!r.chain.active(), "no devices: the chain is not active");
        r.set(one(Kind::pitch, {5}, false));
        require(!r.chain.active(), "a disabled device does not make the chain active");
    }
    // ---- stateless devices ----------------------------------------------------------------------------------
    {
        Rig r; r.set(one(Kind::pitch, {7}));
        r.note(60, 0.5f, true); r.note(60, 0, false);
        require((r.out == std::vector<Ev>{{67, 0.5f, true}, {67, 0.0f, false}}), "Pitch shifts a note and its end together");
        require(r.held.empty(), "nothing is left sounding");
        Rig low; low.set(one(Kind::pitch, {-48}));
        low.note(40, 1.0f, true); low.note(40, 0, false);
        require(low.out.empty(), "a note shifted out of range is dropped, with its end");
        Rig hi; hi.set(one(Kind::pitch, {12}));
        hi.note(120, 1.0f, true); hi.note(120, 0, false);
        require(hi.out.empty() && hi.strayOff == 0, "a dropped note leaves nothing behind");
    }
    {   // REQ-33: in key, each note takes the chord of its degree in the project scale; custom shapes.
        Rig r; r.set(one(Kind::chord, {0, 0, 1}));
        r.chain.setScale({true, 0, alien::ScaleType::major});
        r.note(62, 0.8f, true);
        require((r.ons() == std::vector<int>{62, 65, 69}), "D in C major is minor");
        r.chain.setScale({true, 2, alien::ScaleType::major});   // the key changes under a held note
        r.note(62, 0, false);
        require(r.held.empty() && r.strayOff == 0, "the chord that was made is the chord that ends");
        r.out.clear();
        r.note(62, 0.8f, true);
        require((r.ons() == std::vector<int>{62, 66, 69}), "D in D major is major");
        Rig seventh; seventh.set(one(Kind::chord, {0, 0, 2}));
        seventh.note(71, 0.8f, true);   // no project scale: C major
        require((seventh.ons() == std::vector<int>{71, 74, 77, 81}), "B's seventh chord in C major is half diminished");
        Rig outside; outside.set(one(Kind::chord, {0, 1, 1}));
        outside.note(61, 0.8f, true);
        const auto made = outside.ons();
        require(made.size() == 3 && made.front() > 61, "a note outside the scale plays the chord of the nearest scale note, inverted");
        Rig custom; custom.set(one(Kind::chord, {0, 0, 3, 14, 7, 7}));
        custom.note(60, 0.8f, true);
        require((custom.ons() == std::vector<int>{60, 67, 74}), "a custom shape plays its notes once, lowest first");
        custom.note(60, 0, false);
        require(custom.held.empty() && custom.strayOff == 0, "and ends them");
    }
    {
        Rig r; r.set(one(Kind::chord, {0, 0}));
        r.note(60, 0.8f, true);
        require((r.ons() == std::vector<int>{60, 64, 67}), "Chord makes a major triad");
        r.note(60, 0, false);
        require(r.held.empty() && r.strayOff == 0, "the triad ends with the note");
        Rig inv; inv.set(one(Kind::chord, {0, 1}));
        inv.note(60, 0.8f, true);
        require((inv.ons() == std::vector<int>{64, 67, 72}), "first inversion raises the lowest note");
        Rig seventh; seventh.set(one(Kind::chord, {8, 0}));
        seventh.note(60, 0.8f, true);
        require((seventh.ons() == std::vector<int>{60, 64, 67, 70}), "Dominant 7th has four notes");
        Rig top; top.set(one(Kind::chord, {0, 0}));
        top.note(125, 0.8f, true);
        require((top.ons() == std::vector<int>{125}), "chord notes above the keyboard are left out");
        top.note(125, 0, false);
        require(top.held.empty(), "and the rest still ends");
    }
    {
        Rig r; r.set(one(Kind::scale, {0, 0}));   // C major
        r.note(61, 0.5f, true);
        r.note(63, 0.5f, true);
        r.note(60, 0.5f, true);
        require((r.ons() == std::vector<int>{60, 62, 60}) || (r.ons() == std::vector<int>{60, 62}), "Scale moves notes onto the scale (ties go down)");
        Rig m; m.set(one(Kind::scale, {9, 1}));   // A natural minor includes the same notes as C major
        m.note(61, 0.5f, true);
        require(m.ons() == std::vector<int>{60}, "the root and scale choose the notes");
        Rig c; c.set(one(Kind::scale, {0, 9}));
        c.note(61, 0.5f, true);
        require(c.ons() == std::vector<int>{61}, "Chromatic leaves every note alone");
    }
    {
        Rig r; r.set(one(Kind::velocity, {40, 80, 0}));
        r.note(60, 1.0f, true); r.note(62, 1.0f / 127.0f, true);
        require(std::lround(r.out[0].velocity * 127) == 80 && std::lround(r.out[1].velocity * 127) == 40, "Velocity maps the range between Low and High");
        Rig fixed; fixed.set(one(Kind::velocity, {1, 100, 1}));
        fixed.note(60, 0.2f, true);
        require(std::lround(fixed.out[0].velocity * 127) == 100, "Fixed plays every note at High");
    }
    {
        Rig r; r.set(one(Kind::random, {100, 5, 0}));
        for (int i = 0; i < 200; ++i) { r.note(60, 0.5f, true); r.note(60, 0, false); }
        bool moved = false;
        for (const auto& e : r.out) { require(e.pitch >= 55 && e.pitch <= 65, "Random stays within its range"); moved |= e.pitch != 60; }
        require(moved && r.held.empty() && r.strayOff == 0, "Random changes notes, and every note still ends");
        Rig a, b; a.set(one(Kind::random, {100, 12, 20})); b.set(one(Kind::random, {100, 12, 20}));
        for (int i = 0; i < 50; ++i) { a.note(60 + i % 12, 0.5f, true); b.note(60 + i % 12, 0.5f, true); }
        require(a.out == b.out, "Random is the same every time it starts");
        Rig none; none.set(one(Kind::random, {0, 12, 0}));
        none.note(60, 0.5f, true);
        require(none.out.size() == 1 && none.out[0].pitch == 60 && none.out[0].velocity == 0.5f, "Chance 0 leaves a note alone");
    }
    // ---- a note struck again without an end -----------------------------------------------------------------
    {
        Rig r; r.set(one(Kind::chord, {0, 0}));
        r.note(60, 0.5f, true); r.note(60, 0.5f, true);
        r.note(60, 0, false);
        require(r.held.empty() && r.doubleOn == 0, "a repeated note-on ends the earlier notes first");
    }
    // ---- overlapping inputs that make the same pitch --------------------------------------------------------
    {
        Rig r; r.set(one(Kind::chord, {0, 0}));
        r.note(60, 0.5f, true);   // 60 64 67
        r.note(64, 0.5f, true);   // 64 68 71 ; 64 is already sounding
        require(r.doubleOn == 0, "an equal pitch from two inputs is struck once");
        r.note(60, 0, false);
        require(r.held.count(64) == 1 && r.held.count(60) == 0, "ending one input keeps the pitch the other still holds");
        r.note(64, 0, false);
        require(r.held.empty(), "ending the last ends it");
    }
    // ---- chain order ----------------------------------------------------------------------------------------
    {
        ChainSettings s;
        s.add(Device::make(Kind::chord));
        auto pitch = Device::make(Kind::pitch); pitch.param[0] = 12; s.add(pitch);
        Rig r; r.set(s);
        r.note(60, 0.5f, true);
        require((r.ons() == std::vector<int>{72, 76, 79}), "devices run in order: chord, then up an octave");
        r.note(60, 0, false);
        require(r.held.empty(), "and end in step");
        ChainSettings t;
        t.add(Device::make(Kind::pitch)); t.devices[0].param[0] = 1;   // C# which Scale then moves down to C
        t.add(Device::make(Kind::scale));
        Rig q; q.set(t);
        q.note(60, 0.5f, true);
        require(q.ons() == std::vector<int>{60}, "Pitch then Scale snaps the shifted note");
    }
    // ---- arpeggiator ----------------------------------------------------------------------------------------
    {
        Rig r; r.set(one(Kind::arpeggiator, {4, 0, 1}));   // 1/16, up
        r.note(60, 0.8f, true); r.note(64, 0.8f, true); r.note(67, 0.8f, true);
        require(r.out.empty(), "the arpeggiator holds notes until its grid");
        std::vector<int> played;
        double beat = 0;
        for (int block = 0; block < 12; ++block) {   // 12 blocks of a sixteenth each
            const auto before = r.out.size();
            r.run(beat, beat + 0.25); beat += 0.25;
            for (auto i = before; i < r.out.size(); ++i) if (r.out[i].on) played.push_back(r.out[i].pitch);
        }
        require((played == std::vector<int>{60, 64, 67, 60, 64, 67, 60, 64, 67, 60, 64, 67}), "it steps up through the held notes, one per sixteenth");
        r.note(60, 0, false); r.note(64, 0, false); r.note(67, 0, false);
        r.run(beat, beat + 0.25);
        require(r.held.empty(), "when the notes end, the arpeggiator's sounding note ends too");
        require(r.doubleOn == 0, "it never double-strikes");
    }
    {
        Rig r; r.set(one(Kind::arpeggiator, {4, 0, 1}));
        r.note(60, 0.8f, true);
        r.run(0.0, 0.25); r.run(0.25, 0.5);
        require(!r.held.empty(), "a note is sounding");
        r.flush();
        require(r.held.empty() && r.chain.sounding() == 0, "flush ends the arpeggiator's note");
        r.run(0.5, 0.75);
        require(r.held.empty(), "and forgets the held key, so it does not play again");
    }
    {
        Rig r; r.set(one(Kind::arpeggiator, {4, 0, 1}));
        r.note(60, 0.8f, true);
        r.run(0.0, 0.25);
        require(r.held.count(60) == 1, "arpeggiator sounding");
        r.set(ChainSettings{});   // removed mid-note
        require(r.held.empty() && !r.chain.active(), "removing the device ends its note");
        r.note(60, 0, false);     // the clip's note-off now arrives with no chain behind it
        require(r.held.empty(), "a late note-off is harmless");
    }
    // ---- note length ----------------------------------------------------------------------------------------
    {
        Rig r; r.set(one(Kind::noteLength, {1, 0}));   // 1/16 beat = 0.25, fixed
        r.note(60, 0.8f, true);
        r.run(0.0, 0.2);
        require(r.held.count(60) == 1, "the note is still sounding before its length");
        r.note(60, 0, false);     // the clip ends the note early
        require(r.held.count(60) == 1, "Fixed ignores the clip's earlier end");
        r.run(0.2, 0.3);
        require(r.held.empty() && r.strayOff == 0, "it ends at its own length");
        Rig longer; longer.set(one(Kind::noteLength, {1, 0}));
        longer.note(60, 0.8f, true);
        longer.run(0.0, 0.5);
        require(longer.held.empty(), "a clip note longer than the length is cut to it");
        longer.note(60, 0, false);
        require(longer.strayOff == 0 && longer.out.size() == 2, "and the clip's later end is swallowed");
    }
    {
        Rig r; r.set(one(Kind::noteLength, {3, 1}));   // 1 beat, shorten
        r.note(60, 0.8f, true);
        r.run(0.0, 0.5);
        r.note(60, 0, false);
        require(r.held.empty(), "Shorten ends the note when the clip does, if sooner");
        r.run(0.5, 2.0);
        require(r.strayOff == 0 && r.out.size() == 2, "and not again at its own length");
        Rig cap; cap.set(one(Kind::noteLength, {0, 1}));
        cap.note(60, 0.8f, true);
        cap.run(0.0, 1.0);
        require(cap.held.empty(), "Shorten also caps a long note");
    }
    {
        Rig r; r.set(one(Kind::noteLength, {5, 0}));
        r.note(60, 0.8f, true);
        r.run(0.0, 1.0);
        require(r.held.count(60) == 1, "a bar-long note is still sounding after a beat");
        r.flush();
        require(r.held.empty(), "flush ends timed notes");
        r.run(1.0, 8.0);
        require(r.strayOff == 0, "and nothing ends twice");
        for (int i = 0; i < 60; ++i) r.note(i, 0.5f, true);   // more than the 32 it can time at once
        r.run(8.0, 9.0);
        for (int i = 0; i < 60; ++i) r.note(i, 0, false);
        r.run(9.0, 40.0);
        require(r.held.empty(), "past its capacity, the earliest notes end early rather than hang");
    }
    // ---- note echo ------------------------------------------------------------------------------------------
    {
        Rig r; r.set(one(Kind::noteEcho, {3, 2, 50, 0}));   // three echoes, 1/8 apart (0.5 beat), half the velocity each
        r.note(60, 0.8f, true);
        r.note(60, 0, false);
        require(r.out.size() == 2 && r.out[0].on && !r.out[1].on, "the played note goes through as it was");
        r.run(0.0, 0.4);
        require(r.out.size() == 2, "nothing echoes before its time");
        r.run(0.4, 0.5);
        require(r.out.size() == 3 && r.out[2] == Ev{60, 0.4f, true}, "the first echo strikes at the gap, at the decayed velocity");
        r.run(0.5, 0.8);
        require(r.held.empty() && r.out.size() == 4, "it ends after half the gap, with its own end");
        r.run(0.8, 3.0);
        require(r.out.size() == 8 && r.held.empty() && r.strayOff == 0 && r.doubleOn == 0, "three echoes in all, each ended");
        require(std::abs(r.out[4].velocity - 0.2f) < 1e-4f && std::abs(r.out[6].velocity - 0.1f) < 1e-4f, "each echo is quieter than the last");
        r.run(3.0, 20.0);
        require(r.out.size() == 8, "and no more come after");
    }
    {
        Rig r; r.set(one(Kind::noteEcho, {2, 0, 0, 7}));   // a fifth higher each time
        r.note(60, 0.8f, true);
        r.note(60, 0, false);
        r.run(0.0, 4.0);
        require(r.ons() == std::vector<int>({60, 67, 74}), "Pitch step raises each echo");
        Rig out; out.set(one(Kind::noteEcho, {4, 0, 0, 12}));
        out.note(110, 0.8f, true);
        out.note(110, 0, false);
        out.run(0.0, 4.0);
        require(out.ons() == std::vector<int>({110, 122}), "an echo past the top note is not played, nor the ones after it");
    }
    {
        Rig r; r.set(one(Kind::noteEcho, {8, 3, 0, 1}));   // eight echoes, a beat apart
        r.note(60, 0.8f, true);
        r.run(0.0, 0.7);
        r.note(60, 0, false);
        r.run(0.7, 1.2);
        require(r.held.size() == 1, "an echo can sound after the note that made it has ended");
        r.flush();
        require(r.held.empty(), "flush ends a sounding echo");
        r.run(1.2, 30.0);
        require(r.held.empty() && r.strayOff == 0 && r.out.size() == 4, "and drops the echoes still waiting");
        r.note(60, 0.8f, true);
        r.set(one(Kind::pitch, {1}));   // a device change mid-echo
        r.run(30.0, 40.0);
        require(r.held.empty() && r.strayOff == 0, "removing the device leaves nothing behind");
    }
    {
        Rig r; r.set(one(Kind::noteEcho, {8, 0, 0, 1}));
        for (int i = 0; i < 20; ++i) { r.note(30 + i, 0.5f, true); r.note(30 + i, 0, false); }   // 160 echoes asked, 32 fit
        r.run(0.0, 10.0);
        require(r.held.empty() && r.strayOff == 0 && r.doubleOn == 0, "past its capacity echoes are dropped, never left sounding");
    }
    // ---- configuration changes ------------------------------------------------------------------------------
    {
        Rig r; r.set(one(Kind::pitch, {5}));
        r.note(60, 0.5f, true);
        auto s = one(Kind::pitch, {-5});
        r.set(s);   // numbers only: no flush
        require(r.held.count(65) == 1, "changing only a number keeps notes sounding");
        r.note(60, 0, false);
        require(r.held.empty(), "and they still end the way they began");
        r.note(61, 0.5f, true);
        r.set(one(Kind::chord));
        require(r.held.empty(), "a different device flushes");
        r.set(one(Kind::chord, {}, false));
        require(!r.chain.active(), "turning the last device off stops the chain");
    }
    // ---- never leaves a note hanging, whatever happens -------------------------------------------------------
    {
        std::uint32_t seed = 12345;
        const auto rnd = [&seed](int n) { seed = seed * 1664525u + 1013904223u; return static_cast<int>((seed >> 8) % static_cast<std::uint32_t>(n)); };
        for (int round = 0; round < 40; ++round) {
            Rig r;
            ChainSettings s;
            const int devices = 1 + rnd(4);
            for (int i = 0; i < devices; ++i) {
                auto d = Device::make(static_cast<Kind>(rnd(kindCount)));
                const auto& ki = info(d.kind);
                for (int p = 0; p < ki.params; ++p) {
                    const auto& pi = ki.param[static_cast<std::size_t>(p)];
                    d.param[static_cast<std::size_t>(p)] = pi.min + static_cast<float>(rnd(static_cast<int>(pi.max - pi.min) + 1));
                }
                s.add(d);
            }
            r.set(s);
            std::set<int> down;
            double beat = 0;
            for (int step = 0; step < 300; ++step) {
                const int pitch = 36 + rnd(60);
                if (down.count(pitch)) { r.note(pitch, 0, false); down.erase(pitch); }
                else if (rnd(3) != 0) { r.note(pitch, 0.2f + 0.1f * static_cast<float>(rnd(8)), true); down.insert(pitch); }
                r.run(beat, beat + 0.1); beat += 0.1;
            }
            for (const int p : down) r.note(p, 0, false);
            for (int block = 0; block < 400; ++block) { r.run(beat, beat + 0.1); beat += 0.1; }
            r.flush();
            require(r.held.empty() && r.chain.sounding() == 0, "a random chain played at random never leaves a stuck note");
            require(r.doubleOn == 0, "and never strikes a sounding note twice");
        }
    }
    // ---- real-time: no heap use while running ---------------------------------------------------------------
    {
        ChainSettings s;
        s.add(Device::make(Kind::chord)); s.add(Device::make(Kind::arpeggiator)); s.add(Device::make(Kind::scale));
        s.add(Device::make(Kind::pitch)); s.add(Device::make(Kind::velocity)); s.add(Device::make(Kind::noteLength));
        s.add(Device::make(Kind::random)); s.add(Device::make(Kind::noteEcho));
        auto chain = std::make_unique<Chain>();
        int events = 0;
        const auto emit = [&events](int, float, bool) noexcept { ++events; };
        allocations = 0;
        chain->configure(s, emit);
        double beat = 0;
        for (int i = 0; i < 2000; ++i) {
            chain->note(40 + i % 40, 0.7f, true, emit);
            chain->advance(beat, beat + 0.05, emit); beat += 0.05;
            chain->note(40 + i % 40, 0, false, emit);
        }
        chain->flush(emit);
        require(allocations == 0 && events > 0, "the processor allocates nothing once built");
    }
    std::cout << "PASS: MIDI FX settings, devices, ordering, timing, flush and note-off tracking\n";
}
