#include "ClipEdit.h"
#include <cmath>
#include <cstdlib>
#include <iostream>

using namespace alien;
using clip_edit::Edit;
using clip_edit::Kind;

static void require(bool ok, const char* message) {
    if (!ok) { std::cerr << message << '\n'; std::exit(1); }
}

// A stereo clip at 8 kHz (2 ms = 16 frames), left a steady 0.5, right a steady -0.25.
static SessionAudioClip steady(std::size_t frames = 1000) {
    SessionAudioClip clip;
    clip.sampleRate = 8000; clip.channels = 2; clip.frames = frames;
    clip.left.assign(frames, 0.5f); clip.right.assign(frames, -0.25f);
    clip.buildWaveform();
    return clip;
}

static SessionAudioClip ramp(std::size_t frames = 1000) {
    auto clip = steady(frames);
    clip.channels = 1; clip.right.clear();
    for (std::size_t i = 0; i < frames; ++i) clip.left[i] = static_cast<float>(i) / static_cast<float>(frames);
    clip.buildWaveform();
    return clip;
}

static bool near(float a, float b) { return std::abs(a - b) < 1.0e-5f; }

static void cutTests() {
    const auto in = ramp();
    const auto out = clip_edit::apply(in, {{Kind::cut, 200, 500}});
    require(out && out->valid() && out->frames == 700, "cut removes exactly the selection");
    require(near(out->left[100], in.left[100]) && near(out->left[600], in.left[900]), "audio outside the join is unchanged and moves up");
    require(near(out->left[199], 0.0f) && near(out->left[200], 0.0f), "the join fades to silence on both sides so it cannot click");
    const auto front = clip_edit::apply(in, {{Kind::cut, 0, 500}});
    require(front && front->frames == 500 && near(front->left[0], in.left[500]), "cutting the start keeps the rest as it is");
    const auto back = clip_edit::apply(in, {{Kind::cut, 500, 1000}});
    require(back && back->frames == 500 && near(back->left[499], in.left[499]), "cutting the end keeps the rest as it is");
    require(!clip_edit::apply(in, {{Kind::cut, 0, 1000}}), "the whole clip cannot be cut away");
}

static void fadeTests() {
    const auto out = clip_edit::apply(steady(), {{Kind::fadeIn, 0, 101}, {Kind::fadeOut, 899, 1000}});
    require(out && out->frames == 1000, "fades keep the length");
    require(near(out->left[0], 0.0f) && near(out->left[50], 0.25f) && near(out->left[100], 0.5f) && near(out->right[50], -0.125f), "fade in rises linearly on both channels");
    require(near(out->left[899], 0.5f) && near(out->left[949], 0.25f) && near(out->left[999], 0.0f), "fade out falls linearly");
    require(near(out->left[500], 0.5f), "audio outside the fades is unchanged");
}

static void gainTests() {
    const auto out = clip_edit::apply(steady(), {{Kind::gain, 200, 600, -6.0205999}});
    require(out && near(out->left[400], 0.25f) && near(out->right[400], -0.125f), "gain scales the selection");
    require(near(out->left[199], 0.5f) && near(out->left[600], 0.5f), "gain leaves the rest alone");
    require(near(out->left[200], 0.5f) && out->left[208] < 0.5f && out->left[208] > 0.25f, "gain ramps in over 2 ms");
    const auto whole = clip_edit::apply(steady(), {{Kind::gain, 0, 1000, 6.0205999}});
    require(whole && near(whole->left[0], 1.0f) && near(whole->left[999], 1.0f), "no ramp at the clip's own ends");
    require(!clip_edit::apply(steady(), {{Kind::gain, 0, 10, 30.0}}), "gain over 24 dB is refused");
}

static void reverseTests() {
    const auto in = ramp();
    const auto out = clip_edit::apply(in, {{Kind::reverse, 100, 300}});
    require(out && near(out->left[100], in.left[299]) && near(out->left[299], in.left[100]), "reverse turns the selection round");
    require(near(out->left[99], in.left[99]) && near(out->left[300], in.left[300]), "reverse leaves the rest alone");
}

static void normaliseTests() {
    auto in = steady();
    in.right[500] = -0.8f;
    const auto out = clip_edit::apply(in, {{Kind::normalise, 0, 1000, -1.0}});
    require(out && near(out->right[500], -0.891251f), "normalise brings the selection's peak to the target");
    require(near(out->left[10], 0.5f * 0.891251f / 0.8f), "both channels get the same gain");
    auto quiet = steady();
    std::fill(quiet.left.begin(), quiet.left.end(), 0.0f); std::fill(quiet.right.begin(), quiet.right.end(), 0.0f);
    require(!clip_edit::apply(quiet, {{Kind::normalise, 0, 1000, -1.0}}), "silence cannot be normalised");
}

// A spectral box: `db` below zero lowers it, at or below silentDb removes it.
static void spectralTests() {
    auto in = steady(8000);
    for (std::size_t i = 0; i < in.frames; ++i) in.left[i] = in.right[i] = static_cast<float>(0.5 * std::sin(2.0 * 3.14159265358979323846 * 1000.0 * static_cast<double>(i) / 8000.0));
    const auto peak = [](const SessionAudioClip& c, int channel) {
        float p = 0.0f;
        for (std::size_t i = 3000; i < 5000; ++i) p = std::max(p, std::abs(c.sampleAt(channel, i)));
        return p;
    };
    const auto removed = clip_edit::apply(in, {{Kind::spectral, 0, 8000, clip_edit::silentDb, 500.0, 1500.0}});
    require(removed && removed->frames == 8000 && peak(*removed, 0) < 0.005f && peak(*removed, 1) < 0.005f, "a spectral box is removed from both channels");
    const auto lowered = clip_edit::apply(in, {{Kind::spectral, 0, 8000, -6.0205999, 500.0, 1500.0}});
    require(lowered && std::abs(peak(*lowered, 0) - 0.25f) < 0.002f, "or lowered by its dB");
    require(!clip_edit::apply(in, {{Kind::spectral, 0, 8000, 6.0, 500.0, 1500.0}}), "a box cannot be raised");
    require(!clip_edit::apply(in, {{Kind::spectral, 0, 8000, -6.0, 1500.0, 500.0}}), "a backwards frequency range is refused");
}

static void sequenceTests() {
    const auto in = ramp();
    const auto out = clip_edit::apply(in, {{Kind::cut, 0, 400}, {Kind::reverse, 0, 600}});
    require(out && out->frames == 600 && near(out->left[0], in.left[999]), "each edit is applied to the result of the one before");
    require(!clip_edit::apply(in, {{Kind::cut, 0, 400}, {Kind::reverse, 0, 700}}), "a selection past the shortened clip is refused");
    require(!clip_edit::apply(in, {{Kind::reverse, 5, 5}}) && !clip_edit::apply(in, {{Kind::reverse, 9, 5}}), "an empty or backwards selection is refused");
    const auto none = clip_edit::apply(in, {});
    require(none && none->left == in.left && none->waveformCount > 0, "no edits gives a copy");
    require(in.left.size() == 1000, "the source is never changed");
}

int main() {
    cutTests(); fadeTests(); gainTests(); reverseTests(); normaliseTests(); spectralTests(); sequenceTests();
    std::cout << "ClipEditTests passed\n";
    return 0;
}
