#include "DrumSampler.h"
#include "DrumTransientSlices.h"
#include <iostream>
#include <limits>
#include <cstdlib>
#include <new>
static std::size_t allocations{};
void* operator new(std::size_t n) { ++allocations; if (auto* p = std::malloc(n ? n : 1)) return p; throw std::bad_alloc(); }
void operator delete(void* p) noexcept { std::free(p); }
void operator delete(void* p, std::size_t) noexcept { std::free(p); }
static void check(bool b, const char* m) { if (!b) { std::cerr << m << '\n'; std::exit(1); } }
static void sliceTests() {
    auto source = std::make_shared<alien::SessionAudioClip>();
    source->sampleRate = 8000; source->channels = 2; source->frames = 83;
    for (int i = 0; i < 83; ++i) { source->left.push_back((i + 1) / 100.f); source->right.push_back(-(i + 1) / 100.f); }
    source->buildWaveform();
    check(alien::drumSliceView(source, {}) == source, "whole sample keeps identity");
    check(!alien::drumSliceView(source, {0, 84}) && !alien::drumSliceView(source, {2, 1}) && !alien::drumSliceView(source, {-1, 2}), "invalid slice ranges refused");
    std::array<std::shared_ptr<const alien::SessionAudioClip>, 8> slices;
    for (int p = 0; p < 8; ++p) {
        const int begin = 83 * p / 8, end = 83 * (p + 1) / 8;
        slices[p] = alien::drumSliceView(source, {begin, end});
        check(slices[p] && slices[p]->valid() && slices[p]->sliceSource == source && slices[p]->decodedBytes() == 0, "slices share PCM without decoding or copying");
        check(!alien::drumSliceView(slices[p], {0, 1}), "nested slice views refused");
        alien::DrumSampler sampler; sampler.prepare(16000); sampler.setSample(p, slices[p].get());
        // A clip holding only the slice's own frames: the slice must sound the same, so nothing past its ends is read.
        alien::SessionAudioClip alone; alone.sampleRate = 8000; alone.channels = 2; alone.frames = static_cast<std::size_t>(end - begin);
        alone.left.assign(source->left.begin() + begin, source->left.begin() + end);
        alone.right.assign(source->right.begin() + begin, source->right.begin() + end);
        alone.buildWaveform();
        alien::DrumSampler reference; reference.prepare(16000); reference.setSample(p, &alone);
        reference.noteOn(36 + p, 1);
        const auto before = allocations;
        sampler.noteOn(36 + p, 1);
        for (int i = 0; i < (end - begin) * 2; ++i) {
            const auto expected = reference.nextSample();
            const auto frame = sampler.nextSample();
            check(frame == expected && frame[0] == -frame[1], "slice interpolation stays within exclusive end in stereo");
        }
        check(sampler.nextSample()[0] == 0, "each slice stops at its own end");
        sampler.noteOn(36 + p, 1); sampler.noteOn(36 + p, 1);
        reference.noteOn(36 + p, 1); reference.noteOn(36 + p, 1);
        const auto expected = reference.nextSample()[0];
        check(std::abs(sampler.nextSample()[0] - expected) < 1e-6, "slice retrigger preserves polyphony and hat choke");
        sampler.setSample(p, source.get()); check(sampler.nextSample()[0] == 0, "replacing slice stops old voices");
        check(allocations == before, "slice playback is allocation free");
    }
}
static void transientTests() {
    for (double rate : {8000., 44100., 48000., 96000.}) {
        alien::SessionAudioClip clip; clip.sampleRate = rate; clip.channels = 2;
        clip.frames = static_cast<std::size_t>(rate); clip.left.resize(clip.frames); clip.right.resize(clip.frames);
        for (int hit = 0; hit < 4; ++hit) {
            const auto start = static_cast<std::size_t>(rate * (.05 + hit * .2));
            for (std::size_t f = 0; f < static_cast<std::size_t>(rate * .04); ++f) {
                const auto amplitude = static_cast<float>(std::exp(-static_cast<double>(f) / (rate * .004)));
                clip.left[start + f] = amplitude; clip.right[start + f] = -amplitude;
            }
        }
        clip.buildWaveform(); const auto result = alien::detectDrumTransientSlices(clip);
        check(result.count == 4, "four separated attacks yield four slices at supported sample rates");
        check(result.ranges[0].start == 0 && result.ranges[3].end == static_cast<int>(clip.frames), "auto slices retain lead-in and tail");
        for (int p = 0; p < 3; ++p) {
            check(result.ranges[p].end == result.ranges[p + 1].start, "auto slices partition without gaps");
            check(std::abs(result.ranges[p].end - rate * (.25 + p * .2)) < rate * .006, "boundaries are near the attack, not equal divisions");
        }
        check(alien::detectDrumTransientSlices(clip).ranges == result.ranges, "detection is deterministic");
        clip.channels = 1; clip.right.clear(); check(alien::detectDrumTransientSlices(clip).count == 4, "mono attacks detected");
        std::fill(clip.left.begin(), clip.left.end(), .1f); clip.buildWaveform();
        check(alien::detectDrumTransientSlices(clip).count == 0, "steady sample refuses instead of inventing slices");
        std::fill(clip.left.begin(), clip.left.end(), 0.f); clip.buildWaveform();
        check(alien::detectDrumTransientSlices(clip).count == 0, "silence refuses");
        clip.left[static_cast<std::size_t>(rate * .1)] = 1;
        check(alien::detectDrumTransientSlices(clip).count == 0, "single attack leaves kit unchanged");
        clip.left[static_cast<std::size_t>(rate * .11)] = .5f;
        check(alien::detectDrumTransientSlices(clip).count == 0, "attacks within thirty milliseconds do not create tiny slices");
        clip.left[0] = std::numeric_limits<float>::quiet_NaN();
        check(alien::detectDrumTransientSlices(clip).count == 0, "nonfinite source refuses");
    }
    auto source = std::make_shared<alien::SessionAudioClip>(); source->sampleRate = 8000; source->channels = 1;
    source->frames = 16000; source->left.resize(source->frames);
    for (int hit = 0; hit < 12; ++hit) source->left[400 + hit * 1200] = .2f + hit * .05f;
    source->buildWaveform(); auto result = alien::detectDrumTransientSlices(*source);
    check(result.count == 8 && result.ranges[0].end == 6400, "over eight attacks keeps first and strongest seven boundaries");
    auto bounds = alien::detectAttackBounds(*source, 16);
    check(bounds.size() == 13 && bounds.front() == 0 && bounds[1] == 1600 && bounds[11] == 13600 && bounds.back() == 16000,
          "with room for sixteen, every attack after the first is a boundary");
    bounds = alien::detectAttackBounds(*source, 3);
    check(bounds == std::vector<std::int64_t>{0, 12400, 13600, 16000}, "fewer slices keep the strongest boundaries, in time order");
    check(alien::detectAttackBounds(*source, 1).empty(), "one slice is no slicing");
    const auto view = alien::drumSliceView(source, {2800, 7600});
    result = alien::detectDrumTransientSlices(*view);
    check(result.count == 4 && result.ranges[0].start == 0 && result.ranges[3].end == 4800, "view detection uses local selected range only");
    source->frames = 480001; source->left.resize(source->frames); source->buildWaveform();
    check(alien::detectDrumTransientSlices(*source).count == 0, "over-minute source refuses without truncation");
}
static void padSoundTests() {
    using alien::DrumPadSettings;
    alien::SessionAudioClip ramp; ramp.sampleRate = 48000; ramp.channels = 1; ramp.frames = 200;
    for (int i = 0; i < 200; ++i) ramp.left.push_back(static_cast<float>(i) / 200.0f);
    ramp.buildWaveform();
    alien::SessionAudioClip flat; flat.sampleRate = 48000; flat.channels = 1; flat.frames = 4800; flat.left.assign(4800, 1.0f); flat.buildWaveform();
    const auto near = [](float a, float b, float tolerance) { return std::abs(a - b) <= tolerance; };
    check(DrumPadSettings{}.plain() && DrumPadSettings{}.valid() && alien::drumPadCount == 128, "the default pad sound is plain and valid, in a 128-pad bank");
    check(DrumPadSettings::initial(2).choke == 1 && DrumPadSettings::initial(3).choke == 1 && DrumPadSettings::initial(0).choke == 0, "pads 3 and 4 start in choke group 1");
    DrumPadSettings bad; bad.volume = 3.0f; check(!bad.valid(), "a level over 2 is not valid");
    bad = {}; bad.choke = 9; check(!bad.valid(), "choke group 9 is not valid");
    bad = {}; bad.cutoff = std::numeric_limits<float>::quiet_NaN(); check(!bad.valid(), "a NaN cutoff is not valid");
    {   // pads 9 to 16 play the same as the first eight: MIDI 44 to 51
        alien::DrumSampler d; d.prepare(48000);
        for (int p = 8; p < 16; ++p) d.setSample(p, &flat);
        d.noteOn(44, 1); check(near(d.nextSample()[0], 0.25f, 1e-6f), "pad 9 plays on MIDI 44");
        d.stop(); d.noteOn(51, 1); check(near(d.nextSample()[0], 0.25f, 1e-6f), "pad 16 plays on MIDI 51");
        d.stop(); d.noteOn(52, 1); check(d.nextSample()[0] == 0.0f, "MIDI 52 is past the bank");
    }
    {   // level, balance
        alien::DrumSampler d; d.prepare(48000); d.setSample(0, &flat);
        DrumPadSettings s; s.volume = 0.5f; s.pan = 1.0f; d.setPad(0, s);
        d.noteOn(36, 1); const auto f = d.nextSample();
        check(near(f[0], 0.0f, 1e-6f) && near(f[1], 0.125f, 1e-6f), "level 50% and balance full right");
        s.pan = -0.5f; s.volume = 1.0f; d.setPad(0, s); d.stop(); d.noteOn(36, 1);
        const auto g = d.nextSample(); check(near(g[0], 0.25f, 1e-6f) && near(g[1], 0.125f, 1e-6f), "balance half left");
    }
    {   // pitch: an octave up reads twice as fast; reverse reads from the end
        alien::DrumSampler d; d.prepare(48000); d.setSample(0, &ramp);
        DrumPadSettings s; s.tune = 12.0f; d.setPad(0, s); d.noteOn(36, 1);
        d.nextSample(); d.nextSample();
        check(near(d.nextSample()[0], 0.25f * 4.0f / 200.0f * 2.0f / 2.0f, 2e-4f), "an octave up reads two frames per sample");
        int sounded = 0; for (int i = 0; i < 300; ++i) if (d.nextSample()[0] != 0.0f) ++sounded;
        check(sounded > 90 && sounded < 105, "... and ends in half the time");
        s = {}; s.reverse = true; d.setPad(0, s); d.stop(); d.noteOn(36, 1);
        check(near(d.nextSample()[0], 0.25f * 199.0f / 200.0f, 2e-3f), "reverse starts at the last frame");
        check(near(d.nextSample()[0], 0.25f * 198.0f / 200.0f, 2e-3f), "... and reads backwards");
    }
    {   // attack, decay to a sustain level
        alien::DrumSampler d; d.prepare(48000); d.setSample(0, &flat);
        DrumPadSettings s; s.attackMs = 10.0f; s.sustain = 0.5f; s.decayMs = 10.0f; d.setPad(0, s); d.noteOn(36, 1);
        float last = 0.0f; for (int i = 0; i < 240; ++i) last = d.nextSample()[0];
        check(near(last, 0.25f * 0.5f, 0.01f), "an attack of 10 ms is half way after 5 ms");
        for (int i = 0; i < 2000; ++i) last = d.nextSample()[0];
        check(near(last, 0.25f * 0.5f, 1e-3f), "... and settles at the sustain level");
    }
    {   // low-pass at a low cutoff dulls a step; high-pass removes a steady level
        alien::DrumSampler d; d.prepare(48000); d.setSample(0, &flat);
        DrumPadSettings s; s.filter = DrumPadSettings::filterLowPass; s.cutoff = 100.0f; d.setPad(0, s); d.noteOn(36, 1);
        check(d.nextSample()[0] < 0.01f, "a low-pass at 100 Hz lets a step in slowly");
        s.filter = DrumPadSettings::filterHighPass; d.setPad(0, s); d.stop(); d.noteOn(36, 1);
        float last = 1.0f; for (int i = 0; i < 4000; ++i) last = d.nextSample()[0];
        check(std::abs(last) < 0.02f, "a high-pass at 100 Hz removes a steady level");
    }
    {   // choke groups: the user's, not only the hat pair
        alien::DrumSampler d; d.prepare(48000);
        for (int p = 0; p < 4; ++p) d.setSample(p, &flat);
        DrumPadSettings g; g.choke = 2; d.setPad(0, g); d.setPad(1, g);
        d.noteOn(36, 1); d.noteOn(37, 1);
        check(near(d.nextSample()[0], 0.25f, 1e-6f), "pads 1 and 2 in group 2 cut each other off");
        d.stop(); d.setPad(1, {}); d.noteOn(36, 1); d.noteOn(37, 1);
        check(near(d.nextSample()[0], 0.5f, 1e-6f), "a pad taken out of the group no longer chokes");
        d.stop(); d.setPad(2, {}); d.setPad(3, {}); d.noteOn(38, 1); d.noteOn(39, 1);
        check(near(d.nextSample()[0], 0.5f, 1e-6f), "the hat pair stops choking when its group is cleared");
        d.stop(); d.setPad(2, DrumPadSettings::initial(2)); d.setPad(3, DrumPadSettings::initial(3)); d.noteOn(38, 1); d.noteOn(39, 1);
        check(near(d.nextSample()[0], 0.25f, 1e-6f), "... and chokes again when it is back");
        d.stop(); d.noteOn(38, 1, 0); d.noteOn(39, 1, 9);
        check(near(d.nextSample()[0], 0.5f, 1e-6f), "a choke group acts within a source");
        // a pad with its own sound is choked too, with a fade-out when it has one
        d.stop(); DrumPadSettings loud; loud.choke = 3; loud.volume = 2.0f; loud.releaseMs = 10.0f; d.setPad(0, loud); d.setPad(1, loud);
        d.noteOn(36, 1); d.nextSample(); d.noteOn(37, 1);
        float level = d.nextSample()[0];
        check(level > 0.5f && level <= 1.0f, "a choked pad with a release fades instead of cutting");
        for (int i = 0; i < 2400; ++i) d.nextSample();
        check(near(d.nextSample()[0], 0.5f, 1e-4f), "... and is gone once it has faded");
    }
    {   // no allocation, panic, and a replaced sample stops a shaped pad
        alien::DrumSampler d; d.prepare(48000); d.setSample(0, &flat);
        DrumPadSettings s; s.tune = -5.0f; s.pan = 0.3f; s.attackMs = 3.0f; s.filter = DrumPadSettings::filterLowPass; s.cutoff = 2000.0f; d.setPad(0, s);
        const auto before = allocations;
        for (int n = 0; n < 40; ++n) d.noteOn(36, 1);
        for (int i = 0; i < 2000; ++i) d.nextSample();
        d.stop(); check(d.nextSample()[0] == 0.0f && d.voicesInUse() == 0, "panic stops shaped pads");
        d.noteOn(36, 1); d.setSample(0, nullptr); check(d.nextSample()[0] == 0.0f && d.voicesInUse() == 0, "removing the sample stops a shaped pad");
        check(allocations == before, "shaped pad playback is allocation free");
        alien::DrumPadControls controls; controls.store(s);
        check(controls.load() == s, "the controls hold the settings the engine reads");
    }
}
static void padRoutingTests() {
    using alien::DrumPadSettings;
    DrumPadSettings bad; bad.send[3] = 1.5f; check(!bad.valid(), "a send past 1 is not valid");
    bad = {}; bad.send[7] = -0.1f; check(!bad.valid(), "nor a negative one");
    bad = {}; bad.output = 33; check(!bad.valid(), "an output past track 32 is not valid");
    bad = {}; bad.output = 32; bad.send[0] = 1.0f; check(bad.valid() && bad.routed() && bad.sends(), "output 32 and a full send are");
    check(!DrumPadSettings{}.routed() && DrumPadSettings{}.plain(), "a default pad is not routed");
    alien::SessionAudioClip hit; hit.sampleRate = 48000; hit.channels = 1; hit.frames = 4800; hit.left.assign(4800, 1.0f); hit.buildWaveform();
    const auto near = [](float a, float b) { return std::abs(a - b) <= 1e-6f; };
    {
        alien::DrumSampler d; d.prepare(48000); d.setSample(0, &hit); d.setSample(1, &hit); d.setSample(2, &hit);
        DrumPadSettings out; out.output = 3; d.setPad(1, out);
        DrumPadSettings send; send.send[1] = 0.5f; send.send[4] = 1.0f; d.setPad(2, send);
        alien::DrumExtras extras;
        d.noteOn(36, 1.0f);
        auto main = d.nextSample(&extras);
        check(near(main[0], 0.25f) && extras.routedCount == 0 && !extras.anySend, "an ordinary pad plays on its own track");
        d.stop(); d.noteOn(37, 1.0f); extras.clear();
        main = d.nextSample(&extras);
        check(main[0] == 0.0f && extras.routedCount == 1 && extras.routedTrack[0] == 3 && near(extras.routedL[0], 0.25f) && near(extras.routedR[0], 0.25f), "a pad with an output plays only there");
        d.stop(); d.noteOn(37, 1.0f); d.noteOn(37, 1.0f); extras.clear();
        d.nextSample(&extras);
        check(extras.routedCount == 1 && near(extras.routedL[0], 0.5f), "voices on one output add up in one entry");
        d.stop(); d.noteOn(38, 1.0f); extras.clear();
        main = d.nextSample(&extras);
        check(near(main[0], 0.25f) && extras.anySend && near(extras.sendL[1], 0.125f) && near(extras.sendL[4], 0.25f) && extras.sendL[0] == 0.0f, "a send adds its share and the pad still plays on its track");
        extras.clear(); check(!extras.anySend && extras.sendL[4] == 0.0f && extras.routedCount == 0, "clear empties it");
        d.stop(); d.noteOn(37, 1.0f);
        main = d.nextSample();
        check(near(main[0], 0.25f), "without extras a routed pad plays on its own track, so nothing is lost");
        alien::DrumPadControls controls; DrumPadSettings both; both.output = 7; both.send[2] = 0.75f; controls.store(both);
        check(controls.load() == both, "the controls hold the routing");
    }
    {   // a pad routed to more tracks than the extras hold drops the extra, never overflows
        alien::DrumSampler d; d.prepare(48000);
        for (int p = 0; p < 16; ++p) { d.setSample(p, &hit); DrumPadSettings s; s.output = p + 1; d.setPad(p, s); }
        for (int p = 0; p < 16; ++p) d.noteOn(36 + p, 1.0f);
        alien::DrumExtras extras; d.nextSample(&extras);
        check(extras.routedCount == alien::DrumExtras::maxRouted, "sixteen voices fit sixteen outputs");
    }
}
static void padInsertTests() {
    using namespace alien;
    SessionAudioClip hit;
    hit.sampleRate = 48000; hit.channels = 2; hit.frames = 128;
    hit.left.assign(hit.frames, 0.75f); hit.right.assign(hit.frames, -0.25f);
    hit.buildWaveform();
    DrumSampler sampler;
    sampler.prepare(48000);
    sampler.setSample(127, &hit);
    sampler.setSample(0, &hit);

    DrumPadSettings pad;
    pad.inserts[0] = {DrumPadEffect::saturation, 100};
    pad.inserts[1] = {DrumPadEffect::bitCrusher, 100};
    pad.output = 2;
    pad.send[3] = 0.5f;
    check(pad.valid() && pad.hasInserts(), "pad with a serial insert chain and routing is valid");
    DrumPadControls controls;
    controls.store(pad);
    check(controls.load() == pad, "atomic pad controls publish the entire insert configuration");
    sampler.setPad(127, controls.load());

    DrumExtras extras;
    const auto before = allocations;
    sampler.noteOn(drumNoteForPad(127), 1);
    sampler.noteOn(drumNoteForPad(127), 1);
    sampler.noteOn(drumNoteForPad(0), 1);
    const auto main = sampler.nextSample(&extras);
    check(main[0] == 0.1875f && main[1] == -0.0625f, "dry pad beside an effected pad keeps its exact stereo sound");
    // Both voices on pad 128 are summed before saturation, then quantized to four bits.
    check(extras.routedCount == 1 && extras.routedTrack[0] == 2 && extras.routedL[0] == 0.875f
        && extras.routedR[0] == -0.75f, "ordered inserts process the summed voices before the separate output");
    check(extras.sendL[3] == 0.4375f && extras.sendR[3] == -0.375f, "the send taps the processed pad");

    sampler.stop();
    std::swap(pad.inserts[0], pad.inserts[1]);
    sampler.setPad(127, pad);
    sampler.noteOn(drumNoteForPad(127), 1);
    sampler.noteOn(drumNoteForPad(127), 1);
    extras.clear();
    sampler.nextSample(&extras);
    check(extras.routedL[0] > 0.99f, "swapping insert slots changes the signal");
    sampler.stop();

    pad.inserts = {};
    pad.inserts[2] = {DrumPadEffect::mono, 100};
    sampler.setPad(127, pad);
    sampler.noteOn(drumNoteForPad(127), 1);
    const auto mono = sampler.nextSample(); // a caller without an external routing buffer still hears the insert
    check(mono[0] == 0.0625f && mono[1] == 0.0625f, "mono blend sums the pad stereo channels");
    sampler.stop();
    check(sampler.nextSample()[0] == 0.0f && allocations == before, "pad inserts have no tail and allocate nothing");

    pad.inserts[0] = {DrumPadEffect::saturation, 101};
    check(!pad.valid(), "strength above 100 percent is refused");
    pad.inserts[0] = {static_cast<DrumPadEffect>(42), 50};
    check(!pad.valid(), "an unknown effect is refused");
}
static void padBankTests() {
    using alien::DrumPadSettings;
    check(alien::drumPadForNote(36) == 0 && alien::drumPadForNote(51) == 15 && alien::drumPadForNote(127) == 91 && alien::drumPadForNote(0) == 92
          && alien::drumPadForNote(35) == 127 && alien::drumPadForNote(-1) == -1 && alien::drumPadForNote(128) == -1, "a note maps to its pad, the first pad on note 36");
    bool roundTrip = true; for (int p = 0; p < alien::drumPadCount; ++p) roundTrip = roundTrip && alien::drumPadForNote(alien::drumNoteForPad(p)) == p;
    for (int n = 0; n < 128; ++n) roundTrip = roundTrip && alien::drumNoteForPad(alien::drumPadForNote(n)) == n;
    check(roundTrip, "every pad has one note and every note one pad");
    DrumPadSettings last; last.layerOf = 128; check(last.valid(), "a pad can be a layer of pad 128");
    last.layerOf = 129; check(!last.valid(), "but not of pad 129");
    alien::SessionAudioClip hit; hit.sampleRate = 48000; hit.channels = 1; hit.frames = 4800; hit.left.assign(4800, 1.0f); hit.buildWaveform();
    const auto level = [](alien::DrumSampler& d, int note) { d.stop(); d.noteOn(note, 1.0f); return d.nextSample()[0]; };
    {   // pads in the later banks play the notes the mapping gives them
        alien::DrumSampler d; d.prepare(48000);
        for (const int pad : {16, 91, 92, 127}) d.setSample(pad, &hit);
        check(level(d, 52) > 0.1f && level(d, 127) > 0.1f && level(d, 0) > 0.1f && level(d, 35) > 0.1f, "pads 17, 92, 93 and 128 play notes 52, 127, 0 and 35");
        check(level(d, 36) == 0.0f && level(d, 53) == 0.0f && level(d, 1) == 0.0f, "other notes with no sample are silent");
        DrumPadSettings quiet; quiet.volume = 0.5f; d.setPad(127, quiet);
        check(std::abs(level(d, 35) - 0.125f) < 1e-6f, "a later pad has its own sound");
        DrumPadSettings layer; layer.layerOf = 93; layer.velMin = 100; d.setPad(127, layer);
        DrumPadSettings low; low.velMax = 99; d.setPad(92, low);
        d.stop(); d.noteOn(0, 0.9f); check(d.nextSample()[0] > 0.0f && d.voicesInUse() == 1, "a layer in the last bank follows its pad");
    }
    {   // the stored part of a kit table
        alien::DrumPadList<int> list;
        check(list.stored() == 16 && list.size() == 128 && list[100] == 0, "a table stores 16 and reads zero beyond");
        check(list.stored() == 16, "reading does not store");
        list.edit(100) = 7;
        check(list.stored() == 101 && list[100] == 7 && list[99] == 0, "writing stores up to that entry");
        std::array<int, 128> full = list; check(full[100] == 7 && full[0] == 0, "it converts to the full array");
        alien::DrumPadList<int> back = full; check(back.stored() == 101 && back == list && back == full, "and back");
        back.edit(100) = 0; alien::DrumPadList<int> plain; check(back == plain && back == std::array<int, 128>{}, "stored entries that equal the default count as unset");
        std::array<int, 128> none{}; alien::DrumPadList<int> trimmed = none; check(trimmed.stored() == 16, "a table with nothing past bank 1 stores 16");
        alien::DrumPadList<DrumPadSettings> settings; check(settings[2].choke == 1 && settings[3].choke == 1 && settings[18].choke == 0 && settings == alien::initialDrumPads(), "the hat pair is in the first bank");
    }
}
static void padGateTests() {
    using alien::DrumPadSettings;
    alien::SessionAudioClip long1; long1.sampleRate = 48000; long1.channels = 1; long1.frames = 96000; long1.left.assign(96000, 1.0f); long1.buildWaveform();
    const auto run = [](alien::DrumSampler& d, int frames) { float last = 0.0f; for (int i = 0; i < frames; ++i) last = d.nextSample()[0]; return last; };
    DrumPadSettings g; g.gate = true; check(g.valid() && !g.plain(), "a gate pad is valid and not a plain pad");
    {   // a note-off fades a gate pad out; a one-shot pad plays on
        alien::DrumSampler d; d.prepare(48000); d.setSample(0, &long1); d.setSample(1, &long1);
        d.setPad(0, g);
        d.noteOn(36, 1.0f); d.noteOn(37, 1.0f);
        check(run(d, 480) > 0.2f && d.voicesInUse() == 2, "both pads sound while the keys are held");
        d.noteOff(37); check(run(d, 24000) > 0.2f && d.voicesInUse() == 2, "a note-off leaves a one-shot pad playing");
        d.noteOff(36);
        float peak = 0.0f; for (int i = 0; i < 4800; ++i) peak = std::max(peak, std::abs(d.nextSample()[0]));
        check(peak > 0.0f, "the gate pad fades rather than cutting");
        check(d.voicesInUse() == 2, "the one-shot pad is still there");
        d.stop(); d.noteOn(36, 1.0f); run(d, 100); d.noteOff(36); run(d, 4800);
        check(d.voicesInUse() == 0, "a gate pad is silent within its release after a note-off");
    }
    {   // the note-off must match the key and the source
        alien::DrumSampler d; d.prepare(48000); d.setSample(0, &long1); d.setPad(0, g);
        d.noteOn(36, 1.0f, 9); run(d, 100); d.noteOff(36, 0); d.noteOff(40, 9); run(d, 4800);
        check(d.voicesInUse() == 1, "a note-off from another source or key leaves it playing");
        d.noteOff(36, 9); run(d, 4800); check(d.voicesInUse() == 0, "the matching note-off ends it");
        d.noteOff(36, 9); d.noteOff(-1); d.noteOff(200);
    }
    {   // a gate pad fades out over its release time
        alien::DrumSampler d; d.prepare(48000); d.setSample(0, &long1);
        DrumPadSettings s = g; s.releaseMs = 100.0f; d.setPad(0, s);
        d.noteOn(36, 1.0f); run(d, 100); d.noteOff(36);
        check(run(d, 2400) > 0.0f, "it is still audible halfway through the release");
        run(d, 24000); check(d.voicesInUse() == 0, "and gone after it");
    }
    {   // a held gate still finishes at the end of its slice
        auto source = std::make_shared<alien::SessionAudioClip>();
        source->sampleRate = 48000; source->channels = 1; source->frames = 12;
        source->left.assign(12, 1.0f); source->buildWaveform();
        const auto slice = alien::drumSliceView(source, {3, 9});
        alien::DrumSampler d; d.prepare(48000); d.setSample(0, slice.get()); d.setPad(0, g);
        d.noteOn(36, 1.0f);
        check(run(d, 6) > 0.2f, "a held gate plays through the last frame of its slice");
        check(run(d, 1) == 0.0f && d.voicesInUse() == 0, "a held gate stops at the exclusive slice end");
        d.noteOff(36);
        check(run(d, 1) == 0.0f, "release after the natural end cannot restart the slice");
    }
    alien::DrumPadControls controls; controls.store(g); check(controls.load().gate, "the controls hold the gate");
}
static void padLayerTests() {
    using alien::DrumPadSettings;
    alien::SessionAudioClip loud; loud.sampleRate = 48000; loud.channels = 1; loud.frames = 4800; loud.left.assign(4800, 1.0f); loud.buildWaveform();
    alien::SessionAudioClip soft; soft.sampleRate = 48000; soft.channels = 1; soft.frames = 4800; soft.left.assign(4800, 0.5f); soft.buildWaveform();
    const auto near = [](float a, float b) { return std::abs(a - b) <= 1e-6f; };
    const auto hit = [](alien::DrumSampler& d, int note, float velocity) { d.stop(); d.noteOn(note, velocity); return d.nextSample()[0]; };
    DrumPadSettings bad; bad.velMin = 90; bad.velMax = 40; check(!bad.valid(), "a velocity range with its ends the wrong way round is not valid");
    bad = {}; bad.layerOf = 129; check(!bad.valid(), "a layer of pad 129 is not valid");
    alien::DrumPadBank bank = alien::initialDrumPads(); bank[1].layerOf = 1; check(alien::drumBankValid(bank), "a layer of another pad is valid");
    bank[2].layerOf = 2; check(!alien::drumBankValid(bank), "a layer of a layer is not");
    bank = alien::initialDrumPads(); bank[1].layerOf = 2; check(!alien::drumBankValid(bank), "a pad cannot be a layer of itself");
    {   // velocity layers: soft hits play pad 1, hard ones its layer
        alien::DrumSampler d; d.prepare(48000); d.setSample(0, &loud); d.setSample(1, &soft);
        DrumPadSettings low; low.velMax = 63; d.setPad(0, low);
        DrumPadSettings high; high.layerOf = 1; high.velMin = 64; d.setPad(1, high);
        check(near(hit(d, 36, 0.4f), 0.1f), "a soft hit plays the pad itself");
        check(near(hit(d, 36, 1.0f), 0.125f), "a hard hit plays the layer");
        check(near(hit(d, 37, 0.4f), 0.1f), "a layer's own key plays the pad's group");
        check(near(hit(d, 37, 1.0f), 0.125f), "... by velocity too");
        d.setSample(1, nullptr);
        check(near(hit(d, 36, 1.0f), 0.0f), "a hard hit with its layer empty is silent");
    }
    {   // round robin: layers that match one hit take turns
        alien::DrumSampler d; d.prepare(48000); d.setSample(0, &loud); d.setSample(2, &soft); d.setSample(3, &loud);
        DrumPadSettings layer; layer.layerOf = 1; d.setPad(2, layer); d.setPad(3, layer);
        const float a = hit(d, 36, 1.0f), b = hit(d, 36, 1.0f), c = hit(d, 36, 1.0f), e = hit(d, 36, 1.0f);
        check(near(a, 0.25f) && near(b, 0.125f) && near(c, 0.25f) && near(e, 0.25f), "three equal layers take turns, in order, and start again");
        d.prepare(48000);
        check(near(hit(d, 36, 1.0f), 0.25f), "preparing the sampler starts the cycle again");
    }
    {   // a layer has its own sound and choke group
        alien::DrumSampler d; d.prepare(48000); d.setSample(0, &loud); d.setSample(1, &loud);
        DrumPadSettings layer; layer.layerOf = 1; layer.volume = 0.5f; d.setPad(1, layer);
        DrumPadSettings only; only.velMin = 2; d.setPad(0, only);
        check(near(hit(d, 36, 1.0f), 0.25f), "two layers in range take turns, the first being the pad itself");
        check(near(hit(d, 36, 1.0f), 0.125f), "the second layer plays at its own level");
    }
}
int main() {
    transientTests();
    padSoundTests();
    padLayerTests();
    padGateTests();
    padBankTests();
    padRoutingTests();
    padInsertTests();
    sliceTests();
    alien::SessionAudioClip clip;
    clip.sampleRate=48000; clip.frames=4; clip.channels=1; clip.left={1,0.5f,0.25f,0}; clip.buildWaveform();
    alien::DrumSampler sampler; sampler.prepare(48000); sampler.setSample(0,&clip);
    const auto before=allocations;
    sampler.noteOn(36,0.5f);
    check(std::abs(sampler.nextSample()[0]-0.125f)<1e-6f,"velocity gain");
    check(std::abs(sampler.nextSample()[0]-0.0625f)<1e-6f,"the next frame");
    for(int i=0;i<20;++i) sampler.nextSample();
    check(sampler.nextSample()[0]==0,"one shot ends");
    sampler.noteOn(35,1); sampler.noteOn(44,1); check(sampler.nextSample()[0]==0,"unmapped notes silent");
    sampler.noteOn(36,1); sampler.noteOn(36,1); check(sampler.nextSample()[0]==0.5f,"retrigger polyphony");
    sampler.stop(); check(sampler.nextSample()[0]==0,"panic silence");
    sampler.setSample(2,&clip); sampler.setSample(3,&clip);
    sampler.noteOn(38,1); sampler.noteOn(39,1); check(sampler.nextSample()[0]==0.25f,"hat choke pair");
    sampler.stop(); sampler.noteOn(36,1,0); sampler.noteOn(36,1,9); sampler.stop(9);
    check(sampler.nextSample()[0]==0.25f,"MIDI reset preserves sequenced drums");
    sampler.setSample(0,nullptr); check(sampler.nextSample()[0]==0,"pad removal clears old sample voices");
    sampler.setSample(0,&clip); for(int i=0;i<40;++i) sampler.noteOn(36,1);
    check(sampler.nextSample()[0]==4.0f,"bounded 16 voice stealing");
    sampler.prepare(44100); check(sampler.nextSample()[0]==0,"device restart silence");
    check(sampler.voicesInUse()==0,"a stopped sampler visits no voices");
    check(allocations==before,"sampler DSP allocated");
    {   // a pad sample at another rate is converted at the same level and lasts as long
        alien::SessionAudioClip slow; slow.sampleRate=24000; slow.frames=400; slow.channels=1; slow.left.assign(400,1.0f); slow.buildWaveform();
        alien::DrumSampler converting; converting.prepare(48000); converting.setSample(0,&slow); converting.noteOn(36,0.5f);
        for(int i=0;i<200;++i) converting.nextSample();
        check(std::abs(converting.nextSample()[0]-0.125f)<1e-4f,"sample rate conversion keeps the level");
        for(int i=201;i<801;++i) converting.nextSample();
        check(converting.nextSample()[0]==0 && converting.voicesInUse()==0,"and the length");
    }
    {   // T1-04 D28: a hit held above a finished one still sounds, and a finished top shrinks the span.
        alien::SessionAudioClip longClip;
        longClip.sampleRate=48000; longClip.frames=64; longClip.channels=1; longClip.left.assign(64,1.0f); longClip.buildWaveform();
        alien::DrumSampler drums; drums.prepare(48000); drums.setSample(0,&clip); drums.setSample(1,&longClip);
        drums.noteOn(36,1); drums.noteOn(37,1);   // short hit in slot 0, long one in slot 1
        check(drums.voicesInUse()==2,"two hits visit two voices");
        for(int i=0;i<10;++i) drums.nextSample();
        check(std::abs(drums.nextSample()[0]-0.25f)<1e-6f,"a hit held above a finished one sounds");
        check(drums.voicesInUse()==2,"a hit held above a finished one keeps its voice visited");
        drums.noteOn(36,1);   // takes the freed slot below
        check(drums.voicesInUse()==2,"a new hit reuses the freed slot below");
        check(std::abs(drums.nextSample()[0]-0.5f)<1e-6f,"the reused slot and the held hit both sound");
        for(int i=0;i<80;++i) drums.nextSample();
        check(drums.nextSample()[0]==0 && drums.voicesInUse()==0,"when every hit has finished no voice is visited");
        drums.noteOn(37,1); drums.stop();
        check(drums.nextSample()[0]==0 && drums.voicesInUse()==0,"a stopped hit is not visited again");
        drums.noteOn(37,1); drums.setSample(1,nullptr);
        check(drums.nextSample()[0]==0 && drums.voicesInUse()==0,"a removed pad's hit is not visited again");
        drums.noteOn(36,1);
        check(std::abs(drums.nextSample()[0]-0.25f)<1e-6f && drums.voicesInUse()==1,"after silence a new hit sounds alone");
    }
    std::cout<<"Drum sampler timing, velocity, choke, lifecycle and allocation passed\n";
}
