#pragma once
#include "SessionAudioClip.h"
#include "DrumPadFx.h"
#include <algorithm>
#include <array>
#include <atomic>
#include <cmath>
#include <memory>
#include <vector>

namespace alien {
// A kit has 128 pads in eight banks of 16 (ROADMAP 6.2). Pad p plays MIDI note 36 + p, so pads 1 to 16 keep the notes 36 to 51
// they always had, pads up to 92 reach note 127 and the last 36 pads wrap round to notes 0 to 35: every MIDI note has one pad.
inline constexpr int drumBaseNote = 36, drumBankSize = 16, drumBankCount = drumPadCount / drumBankSize;
inline constexpr int drumNoteForPad(int pad) noexcept { return (drumBaseNote + pad) % 128; }
// The pad a note plays, or -1 for a note outside 0 to 127.
inline constexpr int drumPadForNote(int note) noexcept { return note < 0 || note > 127 ? -1 : (note - drumBaseNote + 128) % 128; }
// Pads the old eight-pad kits and the slicing commands fill (a kit saved before format 83 has these eight).
inline constexpr int drumSlicePadCount = 8;
// A pad's own sound (ROADMAP 6.2): level, balance, pitch, reverse, an attack/decay envelope, a one-pole filter and a
// choke group (0 = none; pads of one group cut each other off within a source). Pads 3 and 4 start in group 1, the
// closed/open hat pair the sampler always had. A pad with the defaults plays the sample as it always did.
struct DrumPadSettings {
    static constexpr float maxVolume = 2.0f, maxTune = 24.0f, maxStageMs = 5000.0f, minCutoff = 20.0f, maxCutoff = 20000.0f;
    static constexpr int maxChokeGroup = 8, filterOff = 0, filterLowPass = 1, filterHighPass = 2;
    float volume{1.0f}, pan{0.0f}, tune{0.0f};
    bool reverse{false};
    float attackMs{0.0f}, decayMs{200.0f}, sustain{1.0f}, releaseMs{0.0f};
    int filter{filterOff};
    float cutoff{maxCutoff};
    int choke{0};
    // Velocity layers and round robin: a pad with layerOf = k (1 to 16) is a layer of pad k and plays when pad k's key is
    // hit, if the velocity (1 to 127) is within its range. Pads that match one hit take turns, so equal ranges alternate.
    int layerOf{0}, velMin{1}, velMax{127};
    // Gate: the pad plays only while its key is held. A note-off releases it over the release time (5 ms at least).
    bool gate{false};
    // Routing (ROADMAP 6.2): each pad can send a share of its sound to the returns A to H (0 to 1, ahead of the track's fader), and
    // can play on another track instead of its own (output 1 to 32 names that track; 0 keeps the pad on its own track).
    static constexpr int sendCount = 8, maxOutput = 32;
    std::array<float, sendCount> send{};
    int output{0};
    DrumPadInsertChain inserts{};
    // REQ-11: pitch and length set apart. keepLength: tuning leaves the length alone; stretch: the length, 0.5 to 2
    // times, at the same pitch. See DrumStretch.h.
    static constexpr float minStretch = 0.5f, maxStretch = 2.0f;
    bool keepLength{false};
    float stretch{1.0f};
    bool operator==(const DrumPadSettings&) const = default;
    bool valid() const noexcept {
        const auto in = [](float x, float lo, float hi) { return std::isfinite(x) && x >= lo && x <= hi; };
        return in(volume, 0.0f, maxVolume) && in(pan, -1.0f, 1.0f) && in(tune, -maxTune, maxTune) && in(attackMs, 0.0f, maxStageMs)
            && in(decayMs, 0.0f, maxStageMs) && in(sustain, 0.0f, 1.0f) && in(releaseMs, 0.0f, maxStageMs) && filter >= filterOff
            && filter <= filterHighPass && in(cutoff, minCutoff, maxCutoff) && choke >= 0 && choke <= maxChokeGroup
            && layerOf >= 0 && layerOf <= drumPadCount && velMin >= 1 && velMax <= 127 && velMin <= velMax
            && std::all_of(inserts.begin(), inserts.end(), [](const DrumPadInsert& slot) { return slot.valid(); })
            && in(stretch, minStretch, maxStretch)
            && std::abs((keepLength ? tune : 0.0f) + 12.0f * std::log2(stretch)) <= maxTune   // the copy's pitch stays in range
            && output >= 0 && output <= maxOutput && std::all_of(send.begin(), send.end(), [&](float s) { return in(s, 0.0f, 1.0f); });
    }
    bool sends() const noexcept { return std::any_of(send.begin(), send.end(), [](float s) { return s > 0.0f; }); }
    bool hasInserts() const noexcept {
        return std::any_of(inserts.begin(), inserts.end(), [](const DrumPadInsert& slot) { return slot.effect != DrumPadEffect::off; });
    }
    bool routed() const noexcept { return output != 0 || sends(); }
    bool layered() const noexcept { return layerOf != 0 || velMin != 1 || velMax != 127; }
    bool envelope() const noexcept { return attackMs > 0.0f || sustain < 1.0f; }
    // True when nothing but the choke group differs from the plain sample: such a pad uses the original player.
    bool plain() const noexcept { return volume == 1.0f && pan == 0.0f && tune == 0.0f && !reverse && !envelope() && filter == filterOff && !gate; }
    // The settings a pad starts with: the hat pair of pads 3 and 4 chokes in group 1.
    static DrumPadSettings initial(int pad) noexcept { DrumPadSettings s; if (pad == 2 || pad == 3) s.choke = 1; return s; }
};
using DrumPadBank = std::array<DrumPadSettings, drumPadCount>;
// A layer must point at a pad that is not itself a layer, and never at itself.
inline bool drumBankValid(const DrumPadBank& bank) noexcept {
    for (int p = 0; p < drumPadCount; ++p) {
        const auto& s = bank[static_cast<std::size_t>(p)];
        if (!s.valid()) return false;
        if (s.layerOf != 0 && (s.layerOf == p + 1 || bank[static_cast<std::size_t>(s.layerOf - 1)].layerOf != 0)) return false;
    }
    return true;
}
inline DrumPadBank initialDrumPads() noexcept { DrumPadBank bank; for (int p = 0; p < drumPadCount; ++p) bank[static_cast<std::size_t>(p)] = DrumPadSettings::initial(p); return bank; }
struct DrumSlice {
    int start{}, end{}; // source frames, end exclusive; {0,0} means whole sample
    bool whole() const noexcept { return start == 0 && end == 0; }
    bool valid() const noexcept { return whole() || (start >= 0 && end > start); }
    bool operator==(const DrumSlice&) const = default;
};

inline std::shared_ptr<const SessionAudioClip> drumSliceView(std::shared_ptr<const SessionAudioClip> source, DrumSlice range) {
    if (!source || !range.valid()) return {};
    if (range.whole()) return source;
    if (source->sliceSource || source->streamed() || !source->valid() || static_cast<std::size_t>(range.end) > source->frames) return {};
    auto view = std::make_shared<SessionAudioClip>();
    view->sampleRate = source->sampleRate; view->channels = source->channels;
    view->frames = static_cast<std::size_t>(range.end - range.start);
    view->sliceOffset = static_cast<std::size_t>(range.start); view->sliceSource = std::move(source);
    view->buildWaveform();
    return view;
}
// Message-thread editing target. The asset and project scope fence deferred UI
// actions; a track's persistent runtime identity survives slot reordering.
struct DrumSliceTarget {
    std::uint32_t scope{}, trackId{};
    int pad{-1};
    std::shared_ptr<const SessionAudioClip> asset;
    bool frozen{};
    bool operator==(const DrumSliceTarget&) const = default;
};

// One pad's settings as separate atomics: the message thread writes validated values, the audio thread reads each one
// when a note starts. A note that meets an edit half-way hears a mix of old and new values, each one valid.
// The kit tables of one track: 128 entries to the caller, but only as many stored as have been used (16 at least), so a
// project snapshot, which copies every track, stays as small as it was with 16 pads. Reading past the stored part gives the
// default; edit() past it stores up to that entry. Converts to and from the full std::array the project data and engine use.
template <class T> struct DrumPadDefault { static T at(int) { return T{}; } };
template <> struct DrumPadDefault<DrumPadSettings> { static DrumPadSettings at(int pad) { return DrumPadSettings::initial(pad); } };
template <class T> class DrumPadList {
public:
    using Full = std::array<T, drumPadCount>;
    DrumPadList() { grow(drumBankSize); }
    DrumPadList(const Full& full) { assign(full); }
    DrumPadList& operator=(const Full& full) { assign(full); return *this; }
    operator Full() const { Full out; for (std::size_t i = 0; i < out.size(); ++i) out[i] = (*this)[i]; return out; }
    static constexpr std::size_t size() noexcept { return drumPadCount; }
    const T& operator[](std::size_t i) const { return i < items.size() ? items[i] : defaultBeyond(); }
    // Reading never grows the kit; only edit() does, so loops over all 128 pads of a project's own tables stay cheap.
    T& edit(std::size_t i) { if (i >= items.size()) grow(i + 1); return items[i]; }
    // How many entries are stored (16 or more): the part of the kit that has been touched.
    std::size_t stored() const noexcept { return items.size(); }
    // Iterates the stored entries; every entry past them is the default.
    auto begin() noexcept { return items.begin(); }
    auto end() noexcept { return items.end(); }
    auto begin() const noexcept { return items.begin(); }
    auto end() const noexcept { return items.end(); }
    bool operator==(const DrumPadList& other) const { return same(other.items, other.items.size()); }
    bool operator==(const Full& full) const { return same(full, full.size()); }
private:
    template <class Seq> bool same(const Seq& other, std::size_t otherSize) const {
        const std::size_t n = std::max(items.size(), otherSize);
        for (std::size_t i = 0; i < n; ++i) {
            const T& a = (*this)[i];
            if (!(a == (i < otherSize ? other[i] : defaultBeyond()))) return false;
        }
        return true;
    }
    static const T& defaultBeyond() { static const T value = DrumPadDefault<T>::at(drumBankSize); return value; }
    void grow(std::size_t n) { for (std::size_t i = items.size(); i < n; ++i) items.push_back(DrumPadDefault<T>::at(static_cast<int>(i))); }
    void assign(const Full& full) {
        std::size_t used = drumBankSize;
        for (std::size_t i = drumBankSize; i < full.size(); ++i) if (!(full[i] == DrumPadDefault<T>::at(static_cast<int>(i)))) used = i + 1;
        items.assign(full.begin(), full.begin() + static_cast<std::ptrdiff_t>(used));
    }
    std::vector<T> items;
};
struct DrumPadControls {
    std::atomic<float> volume{1.0f}, pan{0.0f}, tune{0.0f}, attackMs{0.0f}, decayMs{200.0f}, sustain{1.0f}, releaseMs{0.0f}, cutoff{DrumPadSettings::maxCutoff};
    std::atomic<int> reverse{0}, filter{0}, choke{0}, layerOf{0}, velMin{1}, velMax{127}, gate{0}, output{0};
    std::array<std::atomic<float>, DrumPadSettings::sendCount> send{};
    static_assert(std::atomic<DrumPadInsert>::is_always_lock_free);
    std::array<std::atomic<DrumPadInsert>, drumPadInsertCount> inserts{};
    void store(const DrumPadSettings& s) noexcept {
        volume.store(s.volume); pan.store(s.pan); tune.store(s.tune); attackMs.store(s.attackMs); decayMs.store(s.decayMs);
        sustain.store(s.sustain); releaseMs.store(s.releaseMs); cutoff.store(s.cutoff);
        reverse.store(s.reverse ? 1 : 0); filter.store(s.filter); choke.store(s.choke);
        layerOf.store(s.layerOf); velMin.store(s.velMin); velMax.store(s.velMax); gate.store(s.gate ? 1 : 0);
        output.store(s.output); for (std::size_t k = 0; k < send.size(); ++k) send[k].store(s.send[k]);
        for (std::size_t k = 0; k < inserts.size(); ++k) inserts[k].store(s.inserts[k], std::memory_order_relaxed);
    }
    DrumPadSettings load() const noexcept {
        DrumPadSettings s;
        s.volume = volume.load(); s.pan = pan.load(); s.tune = tune.load(); s.attackMs = attackMs.load(); s.decayMs = decayMs.load();
        s.sustain = sustain.load(); s.releaseMs = releaseMs.load(); s.cutoff = cutoff.load();
        s.reverse = reverse.load() != 0; s.filter = filter.load(); s.choke = choke.load();
        s.layerOf = layerOf.load(); s.velMin = velMin.load(); s.velMax = velMax.load(); s.gate = gate.load() != 0;
        s.output = output.load(); for (std::size_t k = 0; k < send.size(); ++k) s.send[k] = send[k].load();
        for (std::size_t k = 0; k < inserts.size(); ++k) s.inserts[k] = inserts[k].load(std::memory_order_relaxed);
        return s;
    }
};
struct DrumKitControls {
    std::array<std::atomic<const SessionAudioClip*>, drumPadCount> samples{};
    std::array<DrumPadControls, drumPadCount> pads;
    DrumKitControls() { for (int p = 0; p < drumPadCount; ++p) pads[static_cast<std::size_t>(p)].store(DrumPadSettings::initial(p)); }
};

// What the pads that are routed away from their own track add during one sample: a share for each return, and the sound of the
// pads that play on another track (one entry per track, at most one for each voice). The caller clears it per sample.
struct DrumExtras {
    static constexpr int maxRouted = 16;
    std::array<float, DrumPadSettings::sendCount> sendL{}, sendR{};
    bool anySend{};
    int routedCount{};
    std::array<int, maxRouted> routedTrack{};   // 1 to 32
    std::array<float, maxRouted> routedL{}, routedR{};
    void clear() noexcept { if (anySend) { sendL.fill(0.0f); sendR.fill(0.0f); anySend = false; } routedCount = 0; }
    void route(int track, float left, float right) noexcept {
        for (int i = 0; i < routedCount; ++i) if (routedTrack[static_cast<std::size_t>(i)] == track) { routedL[static_cast<std::size_t>(i)] += left; routedR[static_cast<std::size_t>(i)] += right; return; }
        if (routedCount >= maxRouted) return;
        const auto at = static_cast<std::size_t>(routedCount++);
        routedTrack[at] = track; routedL[at] = left; routedR[at] = right;
    }
};

// Audio-thread owned. Immutable samples are retained by the session owner.
// One-shot note-offs do not truncate a drum; panic/device reset always stops it.
class DrumSampler {
public:
    void prepare(double rate) noexcept { sampleRate = rate; turns = {}; stop(); }
    void setSample(int pad, const SessionAudioClip* clip) noexcept {
        if (pad < 0 || pad >= drumPadCount || samples[static_cast<std::size_t>(pad)] == clip) return;
        for (auto& voice : voices) if (voice.pad == pad) voice.stop();
        samples[static_cast<std::size_t>(pad)] = clip;
    }
    void setPad(int pad, const DrumPadSettings& settings) noexcept {
        if (pad < 0 || pad >= drumPadCount || !settings.valid()) return;
        const auto index = static_cast<std::size_t>(pad);
        pads[index] = settings;
        insertEnabled[index] = settings.hasInserts();
    }
    void noteOn(int note, float velocity, int source = 0) noexcept {
        const int key = drumPadForNote(note);
        if (key < 0 || !std::isfinite(velocity) || velocity <= 0) return;
        const int pad = layeredPad(key, velocity);
        if (pad < 0) return;
        const auto* sample = samples[static_cast<std::size_t>(pad)];
        const auto& settings = pads[static_cast<std::size_t>(pad)];
        // Pads of one choke group (the hat pair 3 and 4 until the user changes it) cut each other off within a source.
        if (settings.choke > 0)
            for (auto& voice : voices)
                if (voice.source == source && voice.choke == settings.choke && voice.playing()) voice.choked(sampleRate);
        Voice* chosen = nullptr;
        for (auto& voice : voices) if (!voice.playing()) { chosen = &voice; break; }
        if (chosen == nullptr) {
            chosen = &voices[0];
            for (auto& voice : voices) if (voice.age < chosen->age) chosen = &voice;
        }
        chosen->stop();
        span = std::max(span, static_cast<std::size_t>(chosen - voices.data()) + 1);
        chosen->pad = pad; chosen->key = key; chosen->source = source; chosen->age = ++age; chosen->choke = settings.choke; chosen->gated = settings.gate;
        chosen->velocity = std::clamp(velocity, 0.0f, 1.0f);
        chosen->output = settings.output; chosen->send = settings.send; chosen->sends = settings.sends();
        if (settings.plain() || sample->frames == 0 || sample->streamed() || sample->sampleRate <= 0.0) {
            chosen->player.queue(sample, 1); chosen->player.launchPendingNow(sampleRate);
        } else chosen->start(sample, settings, sampleRate);
    }
    // Which pad plays when `key` is hit: the key pad and the pads that are layers of it whose sample is loaded and whose
    // velocity range holds this hit. When several match they take turns. A pad that is itself a layer plays its root's group.
    int layeredPad(int key, float velocity) noexcept {
        const int root = pads[static_cast<std::size_t>(key)].layerOf != 0 ? pads[static_cast<std::size_t>(key)].layerOf - 1 : key;
        const int v = std::clamp(static_cast<int>(std::lround(std::clamp(velocity, 0.0f, 1.0f) * 127.0f)), 1, 127);
        int matches[drumPadCount]; int count = 0;
        for (int q = 0; q < drumPadCount; ++q) {
            const auto& s = pads[static_cast<std::size_t>(q)];
            if (samples[static_cast<std::size_t>(q)] == nullptr || v < s.velMin || v > s.velMax) continue;
            if ((q == root && s.layerOf == 0) || s.layerOf == root + 1) matches[count++] = q;
        }
        if (count == 0) return -1;
        if (count == 1) return matches[0];
        auto& turn = turns[static_cast<std::size_t>(root)];
        const int chosen = matches[turn % count];
        ++turn;
        return chosen;
    }
    // A note-off ends the voices of a gate pad that were started by this key from this source. Other pads ignore it (a one-shot
    // drum plays out), and a gate pad whose sound the player reads whole has no release, so it stops at once.
    void noteOff(int note, int source = 0) noexcept {
        const int key = drumPadForNote(note);
        if (key < 0) return;
        for (auto& voice : voices) if (voice.gated && voice.key == key && voice.source == source && voice.playing()) voice.choked(sampleRate);
    }
    // With `extras`, a pad with a send or an output of its own adds to it as well as, or instead of, the result; without it every
    // pad plays on this track, so no sound is lost.
    std::array<float, 2> nextSample(DrumExtras* extras = nullptr) noexcept {
        return nextSample(extras, [](std::size_t, float, float) { return false; });
    }
    const DrumPadSettings& padSettings(std::size_t pad) const noexcept { return pads[pad]; }
    template<class Capture>
    std::array<float, 2> nextSample(DrumExtras* extras, Capture&& capture) noexcept {
        std::array<float, 2> result{};
        const auto place = [&](float left, float right, int output, bool sends, const auto& send) {
            if (extras != nullptr) {
                if (sends) {
                    for (std::size_t k = 0; k < send.size(); ++k) {
                        extras->sendL[k] += left * send[k];
                        extras->sendR[k] += right * send[k];
                    }
                    extras->anySend = true;
                }
                if (output > 0) { extras->route(output, left, right); return; }
            }
            result[0] += left; result[1] += right;
        };
        struct PadMix { std::size_t pad; float left, right; };
        std::array<PadMix, voiceCount> mixes;
        std::size_t used = 0;
        // At most one mix per active voice. Pads without inserts keep the
        // existing voice order and the routing captured when each hit started.
        for (std::size_t slot = 0; slot < span; ++slot) {
            auto& voice = voices[slot];
            if (!voice.playing()) continue;
            const bool shaped = voice.shaped;
            auto sample = shaped ? voice.nextShaped() : voice.player.nextSample();
            if (!shaped) {
                sample[0] *= voice.velocity * 0.25f;
                sample[1] *= voice.velocity * 0.25f;
            }
            const auto pad = static_cast<std::size_t>(voice.pad);
            if (capture(pad, sample[0], sample[1])) continue;
            if (!insertEnabled[pad]) {
                place(sample[0], sample[1], voice.output, voice.sends, voice.send);
                continue;
            }
            auto end = mixes.begin() + static_cast<std::ptrdiff_t>(used);
            auto found = std::find_if(mixes.begin(), end, [pad](const PadMix& mix) { return mix.pad == pad; });
            if (found == end) { *end = {pad, 0.0f, 0.0f}; ++used; }
            found->left += sample[0];
            found->right += sample[1];
        }
        for (std::size_t i = 0; i < used; ++i) {
            auto& mix = mixes[i];
            const auto& settings = pads[mix.pad];
            processDrumPadInserts(settings.inserts, mix.left, mix.right);
            place(mix.left, mix.right, settings.output, settings.sends(), settings.send);
        }
        while (span > 0 && !voices[span - 1].playing()) --span;
        return result;
    }
    void stop(int source = -1) noexcept {
        for (auto& voice : voices) if (source < 0 || source == voice.source) voice.stop();
    }
    void stopSourcesFrom(int firstSource) noexcept {
        for (auto& voice : voices) if (voice.source >= firstSource) voice.stop();
    }
    // How many voice slots the next sample visits: every voice from this index on is idle.
    std::size_t voicesInUse() const noexcept { return span; }
private:
    struct Voice {
        SessionAudioPlayer player;
        int pad{-1}, key{-1}, source{}, choke{}, output{};
        bool gated{}, sends{};
        std::array<float, DrumPadSettings::sendCount> send{};
        std::uint64_t age{};
        float velocity{};
        // A pad with its own sound is read here instead of by `player`: position in source frames, a rate that holds
        // the sample-rate ratio and the pad's pitch, an attack/decay level, a release for a choke, and a one-pole filter.
        bool shaped{}, reversed{}, releasing{};
        const SessionAudioClip* clip{};
        double position{}, rate{1.0};
        float gainL{}, gainR{}, level{1.0f}, attackStep{}, decayStep{}, sustain{1.0f}, releaseCoefficient{};
        int stage{};   // 0 attack, 1 decay, 2 sustain
        int filterKind{};
        float filterCoefficient{1.0f}, filterL{}, filterR{};
        bool playing() const noexcept { return shaped || player.isPlaying(); }
        void stop() noexcept { player.stop(); shaped = false; releasing = false; gated = false; }
        void choked(double outputRate) noexcept {
            if (!shaped || releaseCoefficient <= 0.0f) { stop(); return; }
            releasing = true; (void) outputRate;
        }
        void start(const SessionAudioClip* source, const DrumPadSettings& s, double outputRate) noexcept {
            shaped = true; releasing = false; clip = source; position = 0.0; reversed = s.reverse;
            rate = source->sampleRate / outputRate * std::exp2(static_cast<double>(s.tune) / 12.0);
            const float vol = velocity * 0.25f * s.volume;
            gainL = vol * (s.pan > 0.0f ? 1.0f - s.pan : 1.0f); gainR = vol * (s.pan < 0.0f ? 1.0f + s.pan : 1.0f);
            const auto samplesFor = [&](float ms) { return std::max(0.0, outputRate * static_cast<double>(ms) / 1000.0); };
            sustain = s.sustain;
            const double attack = samplesFor(s.attackMs), decay = samplesFor(s.decayMs);
            attackStep = attack >= 1.0 ? static_cast<float>(1.0 / attack) : 1.0f;
            decayStep = decay >= 1.0 ? static_cast<float>((1.0 - s.sustain) / decay) : 1.0f;
            level = attack >= 1.0 ? 0.0f : 1.0f; stage = attack >= 1.0 ? 0 : 1;
            const float releaseMs = s.gate ? std::max(s.releaseMs, 5.0f) : s.releaseMs;   // a gate pad always fades, so a note-off never clicks
            releaseCoefficient = releaseMs > 0.0f ? static_cast<float>(std::exp(-1.0 / std::max(1.0, samplesFor(releaseMs) / 6.9))) : 0.0f;
            filterKind = s.filter; filterL = filterR = 0.0f;
            filterCoefficient = static_cast<float>(std::min(1.0, 1.0 - std::exp(-6.283185307179586 * static_cast<double>(s.cutoff) / outputRate)));
        }
        std::array<float, 2> nextShaped() noexcept {
            const auto& c = *clip;
            const auto& pcm = c.sliceSource ? *c.sliceSource : c;
            const std::size_t offset = c.sliceSource ? c.sliceOffset : 0;
            if (position >= static_cast<double>(c.frames)) { stop(); return {}; }
            const double at = reversed ? static_cast<double>(c.frames) - 1.0 - position : position;
            const auto i = static_cast<std::size_t>(std::max(0.0, at));
            const float f = static_cast<float>(std::max(0.0, at) - static_cast<double>(i));
            const float* l = pcm.left.data() + offset;
            const float* r = c.channels == 2 ? pcm.right.data() + offset : l;
            const auto read = [&](const float* x) {
                const float y1 = x[i], y0 = i > 0 ? x[i - 1] : y1, y2 = i + 1 < c.frames ? x[i + 1] : y1, y3 = i + 2 < c.frames ? x[i + 2] : y2;
                const float a = -0.5f * y0 + 1.5f * y1 - 1.5f * y2 + 0.5f * y3, b = y0 - 2.5f * y1 + 2.0f * y2 - 0.5f * y3, d = -0.5f * y0 + 0.5f * y2;
                return ((a * f + b) * f + d) * f + y1;
            };
            float left = read(l), right = c.channels == 2 ? read(r) : left;
            if (filterKind != 0) {
                filterL += (left - filterL) * filterCoefficient; filterR += (right - filterR) * filterCoefficient;
                if (filterKind == DrumPadSettings::filterLowPass) { left = filterL; right = filterR; }
                else { left -= filterL; right -= filterR; }
            }
            if (releasing) level *= releaseCoefficient;
            else if (stage == 0) { level += attackStep; if (level >= 1.0f) { level = 1.0f; stage = 1; } }
            else if (stage == 1) { level -= decayStep; if (level <= sustain) { level = sustain; stage = 2; } }
            if (releasing && level < 0.001f) { stop(); return {}; }
            position += rate;
            return {left * gainL * level, right * gainR * level};
        }
    };
    static constexpr std::size_t voiceCount = 16;
    std::array<Voice, voiceCount> voices{};
    std::size_t span{};   // every voice from this index on is idle (T1-04 D28)
    std::array<const SessionAudioClip*, drumPadCount> samples{};
    DrumPadBank pads{initialDrumPads()};
    std::array<bool, drumPadCount> insertEnabled{};
    std::array<std::uint32_t, drumPadCount> turns{};
    std::uint64_t age{};
    double sampleRate{44100};
};
} // namespace alien
