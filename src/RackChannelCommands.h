#pragma once
#include "ProjectDocument.h"
#include "RackSounds.h"
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <optional>
#include <string>
#include <vector>

// Pure document edits for the Channel Rack's channels: adding, removing, moving, naming and
// mixing them. The controller and command Preview share them, so what Preview predicts is
// what the live edit does. They never touch a plugin; the host rebuilds after the commit.
namespace alien::rack_channel {
enum class Kind { add, addSynth, remove, move, duplicate, rename, volume, pan, mute, solo, output, choke, sound, silence, synth, plugin, sample, slice, keys, multisample, zone, removeZone, granular, layers, resynthesis, drum, strings, shape, soundFontPreset };
struct Edit {
    Kind kind{Kind::remove};
    int channel{-1};
    int value{};                 // move: where it ends up; output, choke group, or synth preset (addSynth, synth); keys: the first slice's key
    double level{};              // volume or pan
    bool on{};                   // mute or solo
    std::uint64_t instance{};    // duplicate, plugin: the new plugin identity, so Preview and execute agree
    juce::String text;           // rename: the name; add: a built-in sound id, or empty for an empty sampler; sound: a built-in sound id; plugin, sample: the name
    juce::String description;    // plugin: its description from the plugin list; sample: the file's path
    std::vector<std::int64_t> bounds;   // slice, keys: the slices' edges in the file's frames, ascending; keys: none plays the sample whole
    std::vector<juce::String> files;    // multisample: the files' paths, laid out on keys by multisampleLayout
    int zone{-1};                       // zone, removeZone: which key zone, from 0
    int low{}, high{}, root{};          // zone: its new keys and root
    std::int64_t frameStart{-1}, frameEnd{-1};   // zone: its new source frames (end exclusive; {0, 0} the whole file), or -1 to keep them
    rack::Granular granular;            // granular (T2-01): the channel's new granular settings
    rack::Resynthesis resynthesis;      // resynthesis (T2-01): the channel's new resynthesis
    std::optional<Patch> patch;         // custom settings for the selected factory synth
    rack::Drum drum;                    // drum (INST-06): the channel's new drum settings
    rack::Strings strings;              // strings (INST-05 part 6): the channel's new string settings
    rack::SampleShape shape;            // shape (PARITY-28): the sample channel's new start, reverse, fine tune, envelope and filter
    bool partialsFit{true};             // resynthesis: false when more partials were given than a channel holds
    std::vector<int> members;           // layers (T2-02): the rows the layer channel plays; none makes it ordinary again
};

inline constexpr int maxSlices = 16;

// Edges for `count` equal slices of frames `start` to `end` (end exclusive), or none when they would be empty.
inline std::vector<std::int64_t> equalSlices(std::int64_t start, std::int64_t end, int count) {
    if (count < 2 || count > maxSlices || start < 0 || end - start < count) return {};
    std::vector<std::int64_t> bounds;
    for (int k = 0; k <= count; ++k) bounds.push_back(start + (end - start) * k / count);
    return bounds;
}

// Key zones for the slices between consecutive `bounds`: slice k alone on key `firstKey + k`, at its own pitch.
inline std::vector<rack::KeyZone> keySlices(const std::vector<std::int64_t>& bounds, int firstKey) {
    std::vector<rack::KeyZone> zones;
    for (std::size_t k = 0; k + 1 < bounds.size(); ++k) {
        const int key = firstKey + static_cast<int>(k);
        zones.push_back({bounds[k], bounds[k + 1], key, key, key});
    }
    return zones;
}

// The note a sample's file name says it was recorded on, as the app names notes (C4 is note 60): the last letter A to G,
// not inside a word, with an optional # or b and an octave from -1 to 9 that no other digit follows ("Piano_F#3",
// "Strings Eb2 soft"). None when the name says no note.
inline std::optional<int> noteInFileName(const juce::String& stem) {
    std::optional<int> found;
    const auto letter = [](juce::juce_wchar c) { return juce::CharacterFunctions::isLetter(c); };
    const auto digit = [](juce::juce_wchar c) { return c >= '0' && c <= '9'; };
    const int length = stem.length();
    for (int i = 0; i < length; ++i) {
        const auto c = juce::CharacterFunctions::toUpperCase(stem[i]);
        if (c < 'A' || c > 'G' || (i > 0 && letter(stem[i - 1]))) continue;
        int at = i + 1, shift = 0;
        if (at < length && (stem[at] == '#' || stem[at] == 'b')) { shift = stem[at] == '#' ? 1 : -1; ++at; }
        const bool negative = at < length && stem[at] == '-';
        if (negative) ++at;
        if (at >= length || !digit(stem[at]) || (at + 1 < length && digit(stem[at + 1]))) continue;
        if (negative && stem[at] != '1') continue;
        const int octave = negative ? -1 : static_cast<int>(stem[at] - '0');
        static constexpr int classes[] = {9, 11, 0, 2, 4, 5, 7};   // A B C D E F G
        const int note = (octave + 1) * 12 + classes[c - 'A'] + shift;
        if (note >= 0 && note <= 127) found = note;
    }
    return found;
}

// Where a multisample's files go on the keys. When every file's name says a note, each file plays at its own pitch
// on that note, and the keys between two notes are split halfway, the lowest file reaching down to note 0 and the
// highest up to 127. Otherwise each file gets one key at its own pitch, from C4 up, in name order (a kit).
struct MultisampleLayout {
    std::vector<int> order;             // the files, lowest key first
    std::vector<rack::KeyZone> zones;   // their zones, whole files; the caller names the files
    bool fromNames{};
    juce::String error;
};
inline MultisampleLayout multisampleLayout(const std::vector<juce::String>& stems) {
    MultisampleLayout layout;
    const int count = static_cast<int>(stems.size());
    if (count < 2 || count > rack::maxKeyZones) { layout.error = "A multisample takes 2 to " + juce::String(rack::maxKeyZones) + " files."; return layout; }
    std::vector<std::optional<int>> notes;
    for (const auto& stem : stems) notes.push_back(noteInFileName(stem));
    layout.fromNames = std::all_of(notes.begin(), notes.end(), [](const auto& n) { return n.has_value(); });
    for (int i = 0; i < count; ++i) layout.order.push_back(i);
    const auto before = [&](int a, int b) {
        if (layout.fromNames && *notes[static_cast<std::size_t>(a)] != *notes[static_cast<std::size_t>(b)])
            return *notes[static_cast<std::size_t>(a)] < *notes[static_cast<std::size_t>(b)];
        const int named = stems[static_cast<std::size_t>(a)].compareNatural(stems[static_cast<std::size_t>(b)]);
        return named != 0 ? named < 0 : a < b;
    };
    std::sort(layout.order.begin(), layout.order.end(), before);
    if (!layout.fromNames) {
        for (int k = 0; k < count; ++k) layout.zones.push_back({0, 0, rack::stepPitchBaseNote + k, rack::stepPitchBaseNote + k, rack::stepPitchBaseNote + k});
        return layout;
    }
    for (int k = 0; k < count; ++k) {
        const int root = *notes[static_cast<std::size_t>(layout.order[static_cast<std::size_t>(k)])];
        if (k > 0 && root == layout.zones.back().root) {
            layout.error = "\"" + stems[static_cast<std::size_t>(layout.order[static_cast<std::size_t>(k - 1)])] + "\" and \""
                + stems[static_cast<std::size_t>(layout.order[static_cast<std::size_t>(k)])] + "\" are both on "
                + juce::MidiMessage::getMidiNoteName(root, true, true, 4) + ".";
            layout.order.clear(); layout.zones.clear(); return layout;
        }
        const int low = k == 0 ? 0 : (layout.zones.back().root + root) / 2 + 1;
        if (k > 0) layout.zones.back().high = low - 1;
        layout.zones.push_back({0, 0, low, 127, root});
    }
    return layout;
}

// A multisample channel's name: what its files' names share at the start, without a trailing separator or note
// ("Piano_C3", "Piano_C4" -> "Piano"), or "Multisample" when they share nothing.
inline juce::String multisampleName(const std::vector<juce::String>& stems) {
    if (stems.empty()) return "Multisample";
    juce::String shared = stems.front();
    for (const auto& stem : stems) {
        int n = 0;
        while (n < shared.length() && n < stem.length() && shared[n] == stem[n]) ++n;
        shared = shared.substring(0, n);
    }
    shared = shared.trimCharactersAtEnd(" _-.#0123456789");
    // a shared note letter ("Piano_C3", "Piano_C4" share "Piano_C") is not part of the name
    if (const int n = shared.length(); n > 0 && juce::String("ABCDEFGabcdefg").containsChar(shared[n - 1])
        && (n == 1 || !juce::CharacterFunctions::isLetter(shared[n - 2])))
        shared = shared.dropLastCharacters(1).trimCharactersAtEnd(" _-.#");
    return shared.isNotEmpty() ? shared : juce::String("Multisample");
}

inline std::vector<juce::String> fileStems(const std::vector<juce::String>& paths) {
    std::vector<juce::String> stems;
    for (const auto& path : paths) stems.push_back(juce::File::createFileWithoutCheckingPath(path).getFileNameWithoutExtension());
    return stems;
}

inline std::uint64_t freshInstance() {
    std::uint64_t id = 0;
    while (id == 0) id = static_cast<std::uint64_t>(juce::Random::getSystemRandom().nextInt64());
    return id;
}

// Changes `p` and returns true, or returns false when there is nothing to change.
inline bool editRack(rack::Project& p, const Edit& e) {
    const auto with = [&](auto change) {
        auto channel = p.channels[static_cast<std::size_t>(e.channel)];
        change(channel);
        return p.setChannel(e.channel, channel);
    };
    switch (e.kind) {
    case Kind::add: {
        if (e.text.isEmpty()) return p.addChannel("Sampler", "");
        const auto id = e.text.toStdString();
        return p.addChannel(rack::builtinDisplayName(id), "builtin:" + id);
    }
    case Kind::addSynth: {
        if (!p.addChannel(alien::presetNames[static_cast<std::size_t>(e.value)], "")) return false;
        const int channel = p.channelCount - 1;
        p.setInstrumentPreset(channel, e.value);
        PianoRollPattern notes;
        notes.loopSteps = p.pattern(p.selectedPattern).length;
        return p.setChannelNotes(p.selectedPattern, channel, notes);
    }
    case Kind::remove: return p.removeChannel(e.channel);
    case Kind::move: {
        const int step = e.value > e.channel ? 1 : -1;
        for (int c = e.channel; c != e.value; c += step) if (!p.moveChannel(c, step)) return false;
        return e.value != e.channel;
    }
    case Kind::duplicate:
        if (!p.duplicateChannel(e.channel)) return false;
        if (p.info[static_cast<std::size_t>(e.channel + 1)].hasPlugin()) p.renewPluginInstance(e.channel + 1, e.instance);
        return true;
    case Kind::rename: return p.renameChannel(e.channel, e.text.toStdString());
    case Kind::volume: return with([&](rack::Channel& c) { c.volume = static_cast<float>(e.level); });
    case Kind::pan: return with([&](rack::Channel& c) { c.pan = static_cast<float>(e.level); });
    case Kind::mute: return with([&](rack::Channel& c) { c.mute = e.on; });
    case Kind::solo: return with([&](rack::Channel& c) { c.solo = e.on; });
    case Kind::output: return with([&](rack::Channel& c) { c.output = static_cast<std::int16_t>(e.value); });
    case Kind::choke: return with([&](rack::Channel& c) { c.chokeGroup = static_cast<std::uint8_t>(e.value); });
    // Granular and resynthesis are two ways to play the sample: turning one on turns the other off.
    case Kind::granular: return with([&](rack::Channel& c) { c.granular = e.granular; if (e.granular.on) c.resynthesis.on = false; });
    case Kind::resynthesis: return with([&](rack::Channel& c) { c.resynthesis = e.resynthesis; if (e.resynthesis.on) c.granular.on = false; });
    case Kind::drum: return with([&](rack::Channel& c) { c.drum = e.drum; });
    case Kind::strings: return with([&](rack::Channel& c) { c.strings = e.strings; });
    case Kind::shape: return with([&](rack::Channel& c) { c.shape = e.shape; });
    case Kind::layers: return p.setLayers(e.channel, e.members);
    case Kind::sound: {
        const auto id = e.text.toStdString();
        const bool changed = p.setSample(e.channel, "builtin:" + id);
        return p.renameChannel(e.channel, rack::builtinDisplayName(id)) || changed;
    }
    case Kind::silence: return p.setSample(e.channel, "");
    case Kind::synth: {
        const bool changed = e.patch ? p.setInstrumentPatch(e.channel, e.value, *e.patch)
            : p.setInstrumentPreset(e.channel, e.value);
        if (changed) {
            auto name = std::string(alien::presetNames[static_cast<std::size_t>(e.value)]);
            if (e.patch) name += " (User)";
            p.renameChannel(e.channel, std::move(name));
        }
        return changed;
    }
    case Kind::plugin: {
        const bool changed = p.setPlugin(e.channel, e.description.toStdString(), e.instance);
        if (changed && e.text.isNotEmpty()) p.renameChannel(e.channel, e.text.toStdString());
        return changed;
    }
    case Kind::sample: {
        const bool changed = p.setSample(e.channel, e.description.toStdString());
        return p.renameChannel(e.channel, e.text.toStdString()) || changed;
    }
    case Kind::slice: return p.sliceChannel(e.channel, e.bounds);
    case Kind::soundFontPreset: return p.setSoundFontPreset(e.channel, e.value);
    case Kind::keys: return p.setKeyZones(e.channel, keySlices(e.bounds, e.value));
    case Kind::multisample: {
        auto layout = multisampleLayout(fileStems(e.files));
        if (layout.error.isNotEmpty()) return false;
        for (std::size_t k = 0; k < layout.zones.size(); ++k) layout.zones[k].file = e.files[static_cast<std::size_t>(layout.order[k])].toStdString();
        bool changed = p.setSample(e.channel, layout.zones.front().file);
        changed = p.setKeyZones(e.channel, std::move(layout.zones)) || changed;
        return p.renameChannel(e.channel, e.text.toStdString()) || changed;
    }
    case Kind::zone: case Kind::removeZone: {
        const auto& info = p.info[static_cast<std::size_t>(e.channel)];
        if (!info.hasZones() || e.zone < 0 || e.zone >= static_cast<int>(info.zones->size())) return false;
        auto zones = *info.zones;
        if (e.kind == Kind::removeZone) zones.erase(zones.begin() + e.zone);
        else {
            auto& z = zones[static_cast<std::size_t>(e.zone)]; z.low = e.low; z.high = e.high; z.root = e.root;
            if (e.frameStart >= 0) { z.start = e.frameStart; z.end = e.frameEnd; }
        }
        return p.setKeyZones(e.channel, std::move(zones));   // no zones left: the sample plays on every key
    }
    }
    return false;
}

inline juce::String refusal(const ProjectDocument& d, const Edit& e) {
    const auto& p = d.channelRack;
    const bool adds = e.kind == Kind::add || e.kind == Kind::addSynth || e.kind == Kind::duplicate;
    if (e.kind != Kind::add && e.kind != Kind::addSynth && !p.validChannel(e.channel)) return "There is no rack channel " + juce::String(e.channel + 1) + ".";
    if (adds && p.channelCount >= rack::maxChannels) return "The Channel Rack holds " + juce::String(rack::maxChannels) + " channels.";
    switch (e.kind) {
    case Kind::add:
        if (e.text.isNotEmpty() && rack::builtinDisplayName(e.text.toStdString()) == nullptr) return "There is no built-in sound \"" + e.text + "\".";
        break;
    case Kind::addSynth:
        if (e.value < 0 || e.value >= alien::presetCount) return "Synth presets are numbered 0 to " + juce::String(alien::presetCount - 1) + ".";
        break;
    case Kind::move:
        if (!p.validChannel(e.value)) return "There is no rack channel " + juce::String(e.value + 1) + " to move to.";
        break;
    case Kind::duplicate:
        if (p.info[static_cast<std::size_t>(e.channel)].hasPlugin() && e.instance == 0) return "A copied plugin channel needs an identity of its own.";
        break;
    case Kind::rename:
        if (e.text.trim().isEmpty()) return "A channel name cannot be blank.";
        break;
    case Kind::volume:
        if (!std::isfinite(e.level) || e.level < 0 || e.level > 1) return "A channel's volume must be a finite number from 0 to 1.";
        break;
    case Kind::pan:
        if (!std::isfinite(e.level) || e.level < -1 || e.level > 1) return "A channel's pan must be a finite number from -1 (left) to 1 (right).";
        break;
    case Kind::output:
        if (e.value != rack::masterOutput && (e.value < 0 || e.value >= d.trackCount() || e.value > rack::maxOutputTrack)) return "There is no track " + juce::String(e.value + 1) + " to route to.";
        break;
    case Kind::choke:
        if (e.value < 0 || e.value > rack::maxChokeGroup) return "Choke groups are numbered 0 (none) to " + juce::String(rack::maxChokeGroup) + ".";
        break;
    case Kind::layers: {
        if (e.members.size() > static_cast<std::size_t>(rack::maxLayers)) return "A layer plays at most " + juce::String(rack::maxLayers) + " channels.";
        for (const int row : e.members) {
            if (!p.validChannel(row)) return "There is no rack channel " + juce::String(row + 1) + " to layer.";
            if (row == e.channel) return "A layer channel cannot play itself.";
            if (p.info[static_cast<std::size_t>(row)].isLayer()) return "Channel " + juce::String(row + 1) + " is a layer itself: layers do not play other layers.";
        }
        if (!e.members.empty() && p.inLayer(e.channel)) return "Channel " + juce::String(e.channel + 1) + " is in a layer, so it cannot be a layer itself.";
        break;
    }
    case Kind::granular: {
        const auto& g = e.granular;
        if (!std::isfinite(g.position) || g.position < 0 || g.position > 1) return "A granular position runs from 0 (the sample's start) to 1 (its end).";
        if (!std::isfinite(g.grainMs) || g.grainMs < rack::Granular::minGrainMs || g.grainMs > rack::Granular::maxGrainMs)
            return "A grain lasts 10 to 500 ms.";
        if (!std::isfinite(g.density) || g.density < rack::Granular::minDensity || g.density > rack::Granular::maxDensity)
            return "Grains come 1 to 100 times a second.";
        if (!std::isfinite(g.spray) || g.spray < 0 || g.spray > 1) return "Spray runs from 0 to 1 of the sample.";
        if (g.on && p.channels[static_cast<std::size_t>(e.channel)].isInstrument()) return "Granular plays a sample: this channel plays an instrument.";
        break;
    }
    case Kind::drum: {
        const auto& d = e.drum;
        if (!std::isfinite(d.tune) || std::abs(d.tune) > rack::Drum::maxTune) return "A drum's tune moves it up to 24 semitones either way.";
        if (!std::isfinite(d.decay) || d.decay < rack::Drum::minDecay || d.decay > rack::Drum::maxDecay) return "A drum's decay is 0.25 to 4 times the preset's.";
        if (!std::isfinite(d.punch) || d.punch < 0 || d.punch > rack::Drum::maxPunch) return "A drum's punch is 0 to 2 times the preset's.";
        if (!std::isfinite(d.noise) || d.noise < 0 || d.noise > rack::Drum::maxNoise) return "A drum's noise is 0 to 2 times the preset's.";
        if (!std::isfinite(d.tone) || std::abs(d.tone) > rack::Drum::maxTone) return "A drum's tone moves its noise up to 2 octaves either way.";
        const auto& c = p.channels[static_cast<std::size_t>(e.channel)];
        if (!d.isDefault() && (!c.isSynth() || alien::presets[static_cast<std::size_t>(c.instrumentPreset)].waveform != alien::Waveform::drum))
            return "Drum settings change a drum synth: this channel does not play one.";
        break;
    }
    case Kind::strings: {
        using S = rack::Strings;
        const auto& s = e.strings;
        const auto in = [](float x, float low, float high) { return std::isfinite(x) && x >= low && x <= high; };
        if (!in(s.position, S::minPosition, S::maxPosition)) return "A string's position is 0.25 to 2 times the preset's.";
        if (!in(s.brightness, -S::maxBrightness, S::maxBrightness)) return "A string's brightness moves up to 0.5 either way.";
        if (!in(s.ring, S::minRing, S::maxRing)) return "A string's ring is 0.25 to 4 times the preset's.";
        if (!in(s.stiffness, 0.0f, S::maxStiffness)) return "A string's added stiffness is 0 to 0.01.";
        if (!in(s.pressure, -S::maxBow, S::maxBow) || !in(s.speed, -S::maxBow, S::maxBow)) return "A bow's pressure and speed move up to 0.5 either way.";
        const auto& c = p.channels[static_cast<std::size_t>(e.channel)];
        if (!s.isDefault() && (!c.isSynth() || alien::presets[static_cast<std::size_t>(c.instrumentPreset)].waveform != alien::Waveform::string))
            return "String settings change a string synth: this channel does not play one.";
        break;
    }
    case Kind::shape: {
        const auto& sh = e.shape;
        if (!sh.valid()) return "A sample's start is 0 to 95% of it, its fine tune within 100 cents, its envelope stages 0 to 10 s, its sustain 0 to 1 and its filter cutoff 20 Hz to 20 kHz; a loop runs from before its end, never with reverse, and its crossfade is up to 500 ms.";
        if (!sh.isDefault() && p.channels[static_cast<std::size_t>(e.channel)].isInstrument()) return "Sample shaping changes a sample: this channel plays an instrument.";
        break;
    }
    case Kind::resynthesis: {
        const auto& r = e.resynthesis;
        if (!e.partialsFit) return "A resynthesis has at most " + juce::String(rack::Resynthesis::maxPartials) + " partials.";
        const float position = r.position(), fundamental = r.fundamental();
        if (!std::isfinite(position) || position < 0 || position > 1) return "A resynthesis position runs from 0 (the sample's start) to 1 (its end).";
        if (!std::isfinite(fundamental) || (fundamental != 0 && (fundamental < rack::Resynthesis::minFundamental || fundamental > rack::Resynthesis::maxFundamental)))
            return "A resynthesis pitch is from 20 to 5000 Hz.";
        for (int k = 0; k < rack::Resynthesis::maxPartials; ++k)
            if (const float a = r.partial(k); !std::isfinite(a) || a < 0 || a > 1) return "A partial's level runs from 0 to 1.";
        if (r.on && !r.measured()) return "Measure the sample's pitch before playing its resynthesis.";
        if (r.on && p.channels[static_cast<std::size_t>(e.channel)].isInstrument()) return "Resynthesis plays a sample: this channel plays an instrument.";
        break;
    }
    case Kind::sound:
        if (rack::builtinDisplayName(e.text.toStdString()) == nullptr) return "There is no built-in sound \"" + e.text + "\".";
        break;
    case Kind::synth:
        if (e.value < 0 || e.value >= alien::presetCount) return "Synth presets are numbered 0 to " + juce::String(alien::presetCount - 1) + ".";
        if (e.patch && !user_synth::validLive(e.value, *e.patch)) return "Invalid user synth patch.";
        break;
    case Kind::plugin:
        if (e.description.isEmpty() || e.description.toStdString().size() > rack::Project::maxPluginDescriptionBytes) return "A plugin instrument needs a description from the plugin list.";
        if (e.instance == 0) return "A plugin instrument needs an identity of its own.";
        break;
    case Kind::sample:
        if (e.description.isEmpty()) return "A sample needs a file.";
        if (e.description.toStdString().size() > static_cast<std::size_t>(rack::maxSampleBytes)) return "That file's path is too long to store in a project.";
        break;
    case Kind::soundFontPreset: {   // T2-02: which preset of a SoundFont sample plays
        const auto& info = p.info[static_cast<std::size_t>(e.channel)];
        if (!info.isFile() || p.channels[static_cast<std::size_t>(e.channel)].isInstrument() || !juce::File(juce::String(info.sample)).hasFileExtension("sf2"))
            return "Only a channel playing a SoundFont (.sf2) has presets to choose from.";
        if (e.value < 0 || e.value > rack::maxSoundFontPreset) return "A SoundFont preset is a number from 0 to " + juce::String(rack::maxSoundFontPreset) + ".";
        break;
    }
    case Kind::slice: {
        const auto& info = p.info[static_cast<std::size_t>(e.channel)];
        if (!info.isFile() || p.channels[static_cast<std::size_t>(e.channel)].isInstrument()) return "Only a channel playing an audio file can be sliced.";
        const int slices = static_cast<int>(e.bounds.size()) - 1;
        if (slices < 2 || slices > maxSlices) return "A sample is sliced into 2 to " + juce::String(maxSlices) + " channels.";
        if (p.channelCount + slices > rack::maxChannels)
            return "There is room for " + juce::String(rack::maxChannels - p.channelCount) + " more channels; the Channel Rack holds " + juce::String(rack::maxChannels) + ".";
        for (std::size_t i = 0; i + 1 < e.bounds.size(); ++i)
            if (e.bounds[i] < 0 || e.bounds[i + 1] <= e.bounds[i]) return "Slice edges must rise from frame 0 or later, each slice at least one frame long.";
        if (!info.wholeSample() && (e.bounds.front() < info.sliceStart || e.bounds.back() > info.sliceEnd))
            return "Slices of a slice stay inside it (frames " + juce::String(info.sliceStart) + " to " + juce::String(info.sliceEnd) + ").";
        break;
    }
    case Kind::keys: {
        if (e.bounds.empty()) break;   // back to the sample on every key
        const auto& info = p.info[static_cast<std::size_t>(e.channel)];
        if (!info.isFile() || p.channels[static_cast<std::size_t>(e.channel)].isInstrument()) return "Only a channel playing an audio file can put slices on keys.";
        const int slices = static_cast<int>(e.bounds.size()) - 1;
        if (slices < 2 || slices > rack::maxKeyZones) return "2 to " + juce::String(rack::maxKeyZones) + " slices go on keys.";
        if (e.value < 0 || e.value + slices - 1 > 127) return "The slices' keys must be notes 0 to 127.";
        for (std::size_t i = 0; i + 1 < e.bounds.size(); ++i)
            if (e.bounds[i] < 0 || e.bounds[i + 1] <= e.bounds[i]) return "Slice edges must rise from frame 0 or later, each slice at least one frame long.";
        if (!info.wholeSample() && (e.bounds.front() < info.sliceStart || e.bounds.back() > info.sliceEnd))
            return "Slices of a slice stay inside it (frames " + juce::String(info.sliceStart) + " to " + juce::String(info.sliceEnd) + ").";
        break;
    }
    case Kind::multisample: {
        for (const auto& file : e.files) {
            if (file.isEmpty() || !juce::File::isAbsolutePath(file)) return "A multisample needs each file's full path.";
            if (file.toStdString().size() > static_cast<std::size_t>(rack::maxSampleBytes)) return "That file's path is too long to store in a project.";
            if (std::count(e.files.begin(), e.files.end(), file) > 1) return "A multisample names each file once.";
        }
        if (const auto layout = multisampleLayout(fileStems(e.files)); layout.error.isNotEmpty()) return layout.error;
        if (e.text.trim().isEmpty()) return "A channel name cannot be blank.";
        break;
    }
    case Kind::zone: case Kind::removeZone: {
        const auto& info = p.info[static_cast<std::size_t>(e.channel)];
        if (!info.hasZones()) return "Channel " + juce::String(e.channel + 1) + " has no key zones.";
        const auto& zones = *info.zones;
        const int count = static_cast<int>(zones.size());
        if (e.zone < 0 || e.zone >= count) return "There is no key zone " + juce::String(e.zone + 1) + " on this channel (it has " + juce::String(count) + ").";
        if (e.kind == Kind::removeZone) break;
        if (e.low < 0 || e.high > 127 || e.root < 0 || e.root > 127 || e.high < 0 || e.low > 127) return "A zone's keys and root must be notes 0 to 127.";
        if (e.low > e.high) return "A zone's low key cannot be above its high key.";
        // Frames (T2-01): kept when both are -1; otherwise a range in the zone's file, or {0, 0} for all of it.
        if (e.frameStart != -1 || e.frameEnd != -1) {
            if (e.frameStart < 0 || e.frameEnd < 0) return "A zone's frames must be 0 or more.";
            if (e.frameEnd <= e.frameStart && !(e.frameStart == 0 && e.frameEnd == 0))
                return "A zone's end frame must be after its start frame (or both 0 for the whole file).";
        }
        const auto note = [](int n) { return juce::MidiMessage::getMidiNoteName(n, true, true, 4); };
        const auto clash = [&](int other) {
            const auto& o = zones[static_cast<std::size_t>(other)];
            return "Zone " + juce::String(e.zone + 1) + "'s keys (" + note(e.low) + " to " + note(e.high) + ") would overlap zone "
                + juce::String(other + 1) + " (" + note(o.low) + " to " + note(o.high) + ").";
        };
        if (e.zone > 0 && e.low <= zones[static_cast<std::size_t>(e.zone - 1)].high) return clash(e.zone - 1);
        if (e.zone + 1 < count && e.high >= zones[static_cast<std::size_t>(e.zone + 1)].low) return clash(e.zone + 1);
        break;
    }
    case Kind::remove: case Kind::mute: case Kind::solo: case Kind::silence: break;
    }
    auto next = p;
    if (!editRack(next, e)) return {};   // an edit that changes nothing is accepted
    if (!next.valid()) return "The Channel Rack cannot take that edit.";
    for (int c = 0; c < next.channelCount; ++c) {
        const int output = next.channels[static_cast<std::size_t>(c)].output;
        if (output >= 0 && output < d.trackCount() && d.tracks[static_cast<std::size_t>(output)].settings.frozen())
            return "Unfreeze the tracks receiving rack channels before editing their channels.";
    }
    return {};
}

inline juce::String apply(ProjectDocument& d, const Edit& e) {
    if (const auto why = refusal(d, e); why.isNotEmpty()) return why;
    auto next = d.channelRack;
    if (!editRack(next, e)) return {};
    if (!d.setRack(std::move(next))) return juce::String("The Channel Rack could not take that edit.");
    // REQ-29: a copied plugin channel takes its macros along, pointed at the copy's own plugin.
    if (e.kind == Kind::duplicate && d.channelRack.info[static_cast<std::size_t>(e.channel + 1)].hasPlugin()) {
        const auto from = d.channelRacks.find(d.channelRack.lanes[static_cast<std::size_t>(e.channel)]);
        const auto to = d.channelRacks.find(d.channelRack.lanes[static_cast<std::size_t>(e.channel + 1)]);
        if (from != d.channelRacks.end() && to != d.channelRacks.end()) {
            const auto instance = to->second.instrument.instanceId;
            to->second.macros = from->second.macros;
            to->second.macroVariations = from->second.macroVariations;
            for (auto& macro : to->second.macros)
                for (auto& target : macro.targets) target.instance = instance;
        }
    }
    return {};
}
} // namespace alien::rack_channel
