// Reads the edit of one kind out of a Command, for the controller functions that apply it.
#include "CommandInternal.h"

namespace alien::command {

using namespace internal;

// The larger helpers declared in CommandEngine.h, moved here unchanged so that each file including the header
// no longer compiles them.

std::optional<midi_clip::Edit> midiEdit(const Command& command) {
    if(const auto* c=std::get_if<CreateClip>(&command)) return midi_clip::Edit{midi_clip::Kind::create,c->track,c->scene};
    return {};
}

std::optional<rack_command::Edit> rackEdit(const Command& command) {
    if (std::holds_alternative<CreateRackPattern>(command)) return rack_command::Edit{rack_command::Kind::create};
    if (const auto* c = std::get_if<AssignRackClip>(&command)) return rack_command::Edit{rack_command::Kind::assign, c->track, c->scene, c->clip};
    return {};
}

std::optional<session_clip::Duplicate> duplicateEdit(const Command& command) {
    if (const auto* c = std::get_if<DuplicateClip>(&command)) return session_clip::Duplicate{c->track, c->scene, c->toTrack, c->toScene, c->linked};
    return {};
}

std::optional<session_clip::Move> moveEdit(const Command& command) {
    if (const auto* c = std::get_if<MoveClip>(&command)) return session_clip::Move{c->track, c->scene, c->toTrack, c->toScene};
    return {};
}

std::optional<clipboard_clip::Edit> clipboardEdit(const Command& command) {
    using Kind = clipboard_clip::Kind;
    if (const auto* c = std::get_if<PasteClip>(&command)) return clipboard_clip::Edit{Kind::paste, c->track, c->scene};
    if (const auto* c = std::get_if<PasteLinkedClip>(&command)) return clipboard_clip::Edit{Kind::link, c->track, c->scene};
    if (const auto* c = std::get_if<MakeClipUnique>(&command)) return clipboard_clip::Edit{Kind::unique, c->track, c->scene};
    return {};
}

std::optional<return_edit::Edit> returnEdit(const Command& command) {
    using Kind = return_edit::Kind;
    if (std::holds_alternative<CreateReturn>(command)) return return_edit::Edit{Kind::create};
    if (const auto* c = std::get_if<RenameReturn>(&command)) return return_edit::Edit{Kind::rename, c->returnSlot, c->name};
    if (const auto* c = std::get_if<DeleteReturn>(&command)) return return_edit::Edit{Kind::remove, c->returnSlot};
    return {};
}

std::optional<bus_edit::Edit> busEdit(const Command& command) {
    using Kind = bus_edit::Kind;
    if (std::holds_alternative<CreateBus>(command)) return bus_edit::Edit{Kind::create};
    if (const auto* c = std::get_if<RenameBus>(&command)) return bus_edit::Edit{Kind::rename, c->bus, c->name};
    if (const auto* c = std::get_if<DeleteBus>(&command)) return bus_edit::Edit{Kind::remove, c->bus};
    if (const auto* c = std::get_if<SetBusOutput>(&command)) return bus_edit::Edit{Kind::output, c->bus, {}, c->output};
    return {};
}

std::optional<device_edit::Edit> deviceEdit(const Command& command) {
    using Kind = device_edit::Kind;
    if (const auto* c = std::get_if<InsertDevice>(&command)) return device_edit::Edit{Kind::insert, c->stage, c->rack, c->slot, -1, false, c->device};
    if (const auto* c = std::get_if<RemoveDevice>(&command)) return device_edit::Edit{Kind::remove, c->stage, c->rack, c->slot};
    if (const auto* c = std::get_if<MoveDevice>(&command)) return device_edit::Edit{Kind::move, c->stage, c->rack, c->slot, c->to};
    if (const auto* c = std::get_if<SetDeviceBypass>(&command)) return device_edit::Edit{Kind::bypass, c->stage, c->rack, c->slot, -1, c->bypassed};
    if (const auto* c = std::get_if<SetDeviceLabel>(&command)) { device_edit::Edit e{Kind::label, c->stage, c->rack, c->slot}; e.label = c->label; return e; }
    if (const auto* c = std::get_if<SetParallelRack>(&command)) {
        device_edit::Edit e{Kind::setChains, c->stage, c->rack}; e.chains = c->chains; e.selectorOn = c->selectorOn; e.selector = static_cast<float>(c->selector); e.midSide = c->midSide; e.freqSplit = c->freqSplit; return e;
    }
    if (const auto* c = std::get_if<SetPatcher>(&command)) {
        device_edit::Edit e{Kind::setPatcher, c->stage, c->rack}; e.patchOp = c->op; e.slot = c->from; e.to = c->to; e.gain = static_cast<float>(c->gain); return e;
    }
    if (const auto* c = std::get_if<SetParallelChain>(&command)) {
        device_edit::Edit e{Kind::setChainMix, c->stage, c->rack}; e.chain = c->chain; e.gain = static_cast<float>(c->gain); e.pan = static_cast<float>(c->pan); e.mute = c->mute; e.crossover = static_cast<float>(c->crossover); return e;
    }
    if (const auto* c = std::get_if<SetPostFaderInserts>(&command)) { device_edit::Edit e{Kind::setPostFader, c->stage, c->rack}; e.to = c->count; return e; }
    if (const auto* c = std::get_if<SetEffectChain>(&command)) { device_edit::Edit e{Kind::setChain, c->stage, c->rack, c->slot}; e.chain = c->chain; return e; }
    if (const auto* c = std::get_if<AddInstrumentLayer>(&command))
        return device_edit::Edit{Kind::addLayer, RackStage::track, c->track, -1, -1, false, c->device, c->low, c->high, static_cast<float>(c->gain), c->velocityLow, c->velocityHigh, c->transpose};
    if (const auto* c = std::get_if<RemoveInstrumentLayer>(&command)) return device_edit::Edit{Kind::removeLayer, RackStage::track, c->track, c->layer};
    if (const auto* c = std::get_if<SetInstrumentLayer>(&command))
        return device_edit::Edit{Kind::setLayer, RackStage::track, c->track, c->layer, -1, false, {}, c->low, c->high, static_cast<float>(c->gain), c->velocityLow, c->velocityHigh, c->transpose};
    if (const auto* c = std::get_if<AddLayerEffect>(&command)) return device_edit::Edit{Kind::addLayerEffect, RackStage::track, c->track, c->layer, -1, false, c->device};
    if (const auto* c = std::get_if<RemoveLayerEffect>(&command)) return device_edit::Edit{Kind::removeLayerEffect, RackStage::track, c->track, c->layer, c->effect};
    return {};
}

std::optional<macro_edit::Edit> macroEdit(const Command& command) {
    using Kind = macro_edit::Kind;
    macro_edit::Edit e;
    if (const auto* c = std::get_if<SetRackMacro>(&command)) { e.kind = Kind::value; e.stage = c->stage; e.rack = c->rack; e.macro = c->macro; e.value = c->value; return e; }
    if (const auto* c = std::get_if<RenameRackMacro>(&command)) { e.kind = Kind::rename; e.stage = c->stage; e.rack = c->rack; e.macro = c->macro; e.name = c->name; return e; }
    if (const auto* c = std::get_if<MapRackMacro>(&command)) {
        e.kind = Kind::map; e.stage = c->stage; e.rack = c->rack; e.macro = c->macro;
        e.target = {c->instance, c->parameter, static_cast<float>(c->from), static_cast<float>(c->to)};
        if (!std::isfinite(c->from) || !std::isfinite(c->to)) e.target.from = -1;   // refused as out of range
        return e;
    }
    if (const auto* c = std::get_if<SetMacroShaper>(&command)) {
        e.kind = Kind::shaper; e.stage = c->stage; e.rack = c->rack; e.macro = c->macro;
        const auto finite = [](double v) { return std::isfinite(v) ? static_cast<float>(v) : -100.0f; };   // refused as out of range
        auto& sh = e.shaper;
        sh.on = c->on; sh.division = c->division; sh.depth = finite(c->depth); sh.smooth = finite(c->smooth); sh.phase = finite(c->phase);
        const auto parts = juce::StringArray::fromTokens(c->steps, ",", "");
        sh.count = parts.size();
        if (parts.size() < 2 || parts.size() > maxShaperSteps) sh.count = 0;   // refused: not 2 to 16 steps
        for (int i = 0; i < std::min(parts.size(), maxShaperSteps); ++i) {
            const auto v = parts[i].trim();
            sh.steps[static_cast<std::size_t>(i)] = v.containsOnly("+-.0123456789eE") && v.isNotEmpty() ? finite(v.getDoubleValue()) : -100.0f;
        }
        return e;
    }
    if (const auto* c = std::get_if<SetMacroFormula>(&command)) {
        e.kind = Kind::formula; e.stage = c->stage; e.rack = c->rack; e.macro = c->macro;
        e.formula.on = c->on; e.formula.text = c->text.toStdString();
        return e;
    }
    if (const auto* c = std::get_if<SetMacroEnvelope>(&command)) {
        e.kind = Kind::envelope; e.stage = c->stage; e.rack = c->rack; e.macro = c->macro; e.followerTrack = c->track;
        const auto finite = [](double v) { return std::isfinite(v) ? static_cast<float>(v) : -100.0f; };   // refused as out of range
        e.envelope = {c->on, 0, finite(c->attackMs), finite(c->decayMs), finite(c->sustain), finite(c->releaseMs), finite(c->depth)};
        return e;
    }
    if (const auto* c = std::get_if<SetMacroFollower>(&command)) {
        e.kind = Kind::follower; e.stage = c->stage; e.rack = c->rack; e.macro = c->macro; e.followerTrack = c->track;
        e.follower.on = c->on;
        const auto finite = [](double v) { return std::isfinite(v) ? static_cast<float>(v) : -100.0f; };   // refused as out of range
        e.follower.attackMs = finite(c->attackMs); e.follower.releaseMs = finite(c->releaseMs); e.follower.depth = finite(c->depth); e.follower.gain = finite(c->gain);
        e.follower.curve = finite(c->curve); e.follower.threshold = finite(c->threshold);
        return e;
    }
    if (const auto* c = std::get_if<SetMacroLfo>(&command)) {
        e.kind = Kind::lfo; e.stage = c->stage; e.rack = c->rack; e.macro = c->macro;
        e.lfo.on = c->on; e.lfo.shape = c->shape; e.lfo.sync = c->sync; e.lfo.division = c->division; e.lfo.fast = c->fast;
        const auto finite = [](double v, float fallback) { return std::isfinite(v) ? static_cast<float>(v) : fallback; };
        e.lfo.rate = finite(c->rate, -1.0f); e.lfo.depth = finite(c->depth, -1.0f); e.lfo.phase = finite(c->phase, -1.0f);   // refused as out of range
        return e;
    }
    if (const auto* c = std::get_if<UnmapRackMacro>(&command)) { e.kind = Kind::unmap; e.stage = c->stage; e.rack = c->rack; e.macro = c->macro; e.target = {c->instance, c->parameter}; return e; }
    if (const auto* c = std::get_if<StoreMacroVariation>(&command)) { e.kind = Kind::storeVariation; e.stage = c->stage; e.rack = c->rack; e.name = c->name; e.variation = c->variation; return e; }
    if (const auto* c = std::get_if<RemoveMacroVariation>(&command)) { e.kind = Kind::removeVariation; e.stage = c->stage; e.rack = c->rack; e.variation = c->variation; return e; }
    if (const auto* c = std::get_if<RenameMacroVariation>(&command)) { e.kind = Kind::renameVariation; e.stage = c->stage; e.rack = c->rack; e.variation = c->variation; e.name = c->name; return e; }
    return std::nullopt;
}

std::optional<sidechain_edit::Edit> sidechainEdit(const Command& command) {
    if (const auto* c = std::get_if<SetSidechain>(&command)) return sidechain_edit::Edit{c->stage, c->rack, c->effect, c->from, c->source};
    return {};
}

std::optional<tempo_edit::Edit> tempoEdit(const Command& command) {
    using Kind = tempo_edit::Kind;
    tempo_edit::Edit e;
    if (const auto* c = std::get_if<SetTempo>(&command)) { e.kind = Kind::projectTempo; e.bpm = tempo_edit::rounded(c->bpm); return e; }
    if (const auto* c = std::get_if<SetTempoChange>(&command)) { e.kind = Kind::setChange; e.tick = c->tick; e.changeBpm = c->bpm; return e; }
    if (const auto* c = std::get_if<MoveTempoChange>(&command)) { e.kind = Kind::moveChange; e.tick = c->tick; e.to = c->to; return e; }
    if (const auto* c = std::get_if<RemoveTempoChange>(&command)) { e.kind = Kind::removeChange; e.tick = c->tick; return e; }
    if (std::holds_alternative<ClearTempoChanges>(command)) { e.kind = Kind::clearChanges; return e; }
    if (const auto* c = std::get_if<SetMeterChange>(&command)) { e.kind = Kind::setMeter; e.bar = c->bar; e.numerator = c->numerator; e.denominator = c->denominator; return e; }
    if (const auto* c = std::get_if<RemoveMeterChange>(&command)) { e.kind = Kind::removeMeter; e.bar = c->bar; return e; }
    if (std::holds_alternative<ClearMeterChanges>(command)) { e.kind = Kind::clearMeters; return e; }
    return std::nullopt;
}

std::optional<drum_pad::Edit> drumPadEdit(const Command& command) {
    drum_pad::Edit e;
    if (const auto* c = std::get_if<ClearDrumPad>(&command)) { e.kind = drum_pad::Kind::clear; e.track = c->track; e.pad = c->pad; return e; }
    if (const auto* c = std::get_if<SetDrumPadSlice>(&command)) { e.kind = drum_pad::Kind::range; e.track = c->track; e.pad = c->pad; e.range = {c->start, c->end}; return e; }
    if (const auto* c = std::get_if<LoadDrumSample>(&command)) { e.kind = drum_pad::Kind::load; e.track = c->track; e.pad = c->pad; e.path = c->path; e.clip = c->clip; return e; }
    if (const auto* c = std::get_if<SliceDrumPad>(&command)) { e.kind = drum_pad::Kind::slice; e.track = c->track; e.pad = c->pad; e.bounds = c->bounds; return e; }
    if (const auto* c = std::get_if<SliceClipToDrumPads>(&command)) { e.kind = drum_pad::Kind::clip; e.track = c->track; e.scene = c->scene; return e; }
    if (const auto* c = std::get_if<SetDrumPadSound>(&command)) {
        e.kind = drum_pad::Kind::sound; e.track = c->track; e.pad = c->pad;
        auto& s = e.sound;
        s.volume = static_cast<float>(c->volume); s.pan = static_cast<float>(c->pan); s.tune = static_cast<float>(c->tune); s.reverse = c->reverse;
        s.attackMs = static_cast<float>(c->attackMs); s.decayMs = static_cast<float>(c->decayMs); s.sustain = static_cast<float>(c->sustain);
        s.releaseMs = static_cast<float>(c->releaseMs); s.filter = c->filter; s.cutoff = static_cast<float>(c->cutoff); s.choke = c->choke;
        s.layerOf = c->layerOf; s.velMin = c->velMin; s.velMax = c->velMax; s.gate = c->gate; s.output = c->output;
        s.keepLength = c->keepLength; s.stretch = static_cast<float>(c->stretch);
        for (std::size_t k = 0; k < s.send.size(); ++k) s.send[k] = static_cast<float>(c->send[k]);
        e.keepInserts = !c->inserts;
        if (c->inserts) s.inserts = *c->inserts;
        return e;
    }
    return std::nullopt;
}

std::optional<rack_channel::Edit> rackChannelEdit(const Command& command) {
    using Kind = rack_channel::Kind;
    rack_channel::Edit e;
    if (const auto* c = std::get_if<AddRackChannel>(&command)) { e.kind = Kind::add; e.text = c->sound; return e; }
    if (const auto* c = std::get_if<AddRackSynthChannel>(&command)) { e.kind = Kind::addSynth; e.value = c->preset; return e; }
    if (const auto* c = std::get_if<RemoveRackChannel>(&command)) { e.kind = Kind::remove; e.channel = c->channel; return e; }
    if (const auto* c = std::get_if<MoveRackChannel>(&command)) { e.kind = Kind::move; e.channel = c->channel; e.value = c->to; return e; }
    if (const auto* c = std::get_if<DuplicateRackChannel>(&command)) { e.kind = Kind::duplicate; e.channel = c->channel; e.instance = c->instance; return e; }
    if (const auto* c = std::get_if<RenameRackChannel>(&command)) { e.kind = Kind::rename; e.channel = c->channel; e.text = c->name; return e; }
    if (const auto* c = std::get_if<SetRackChannelVolume>(&command)) { e.kind = Kind::volume; e.channel = c->channel; e.level = c->volume; return e; }
    if (const auto* c = std::get_if<SetRackChannelPan>(&command)) { e.kind = Kind::pan; e.channel = c->channel; e.level = c->pan; return e; }
    if (const auto* c = std::get_if<SetRackChannelMute>(&command)) { e.kind = Kind::mute; e.channel = c->channel; e.on = c->muted; return e; }
    if (const auto* c = std::get_if<SetRackChannelSolo>(&command)) { e.kind = Kind::solo; e.channel = c->channel; e.on = c->soloed; return e; }
    if (const auto* c = std::get_if<SetRackChannelOutput>(&command)) { e.kind = Kind::output; e.channel = c->channel; e.value = c->output; return e; }
    if (const auto* c = std::get_if<SetRackChannelChoke>(&command)) { e.kind = Kind::choke; e.channel = c->channel; e.value = c->group; return e; }
    if (const auto* c = std::get_if<SetRackChannelLayers>(&command)) { e.kind = Kind::layers; e.channel = c->channel; e.members = c->members; return e; }
    if (const auto* c = std::get_if<SetRackChannelDrum>(&command)) {
        e.kind = Kind::drum; e.channel = c->channel;
        e.drum = {static_cast<float>(c->tune), static_cast<float>(c->decay), static_cast<float>(c->punch), static_cast<float>(c->noise), static_cast<float>(c->tone)};
        return e;
    }
    if (const auto* c = std::get_if<SetRackChannelStrings>(&command)) {
        e.kind = Kind::strings; e.channel = c->channel;
        e.strings = {static_cast<float>(c->position), static_cast<float>(c->brightness), static_cast<float>(c->ring),
                     static_cast<float>(c->stiffness), static_cast<float>(c->pressure), static_cast<float>(c->speed)};
        return e;
    }
    if (const auto* c = std::get_if<SetRackChannelGranular>(&command)) {
        e.kind = Kind::granular; e.channel = c->channel;
        e.granular = {c->on, static_cast<float>(c->position), static_cast<float>(c->grainMs), static_cast<float>(c->density), static_cast<float>(c->spray)};
        return e;
    }
    if (const auto* c = std::get_if<SetRackChannelSampleShape>(&command)) {
        e.kind = Kind::shape; e.channel = c->channel;
        auto& s = e.shape;
        s.start = static_cast<float>(c->start); s.reverse = c->reverse; s.fineCents = static_cast<float>(c->fineCents); s.envelope = c->envelope;
        s.attackMs = static_cast<float>(c->attackMs); s.holdMs = static_cast<float>(c->holdMs); s.decayMs = static_cast<float>(c->decayMs);
        s.sustain = static_cast<float>(c->sustain); s.releaseMs = static_cast<float>(c->releaseMs);
        s.filter = static_cast<std::uint8_t>(std::clamp(c->filter, 0, 255)); s.cutoff = static_cast<float>(c->cutoff);
        s.loop = c->loop; s.pingPong = c->pingPong; s.loopStart = static_cast<float>(c->loopStart); s.loopEnd = static_cast<float>(c->loopEnd); s.crossfadeMs = static_cast<float>(c->crossfadeMs);
        return e;
    }
    if (const auto* c = std::get_if<SetRackChannelResynthesis>(&command)) {
        e.kind = Kind::resynthesis; e.channel = c->channel;
        rack::Resynthesis::Measurement m;
        m.position = static_cast<float>(c->position); m.fundamental = static_cast<float>(c->fundamental);
        e.partialsFit = c->partials.size() <= m.partials.size();
        for (std::size_t k = 0; k < c->partials.size() && k < m.partials.size(); ++k) m.partials[k] = static_cast<float>(c->partials[k]);
        e.resynthesis = rack::Resynthesis::of(c->on, m);
        return e;
    }
    if (const auto* c = std::get_if<SetRackChannelSound>(&command)) { e.kind = Kind::sound; e.channel = c->channel; e.text = c->sound; return e; }
    if (const auto* c = std::get_if<SilenceRackChannel>(&command)) { e.kind = Kind::silence; e.channel = c->channel; return e; }
    if (const auto* c = std::get_if<SetRackChannelSynth>(&command)) { e.kind = Kind::synth; e.channel = c->channel; e.value = c->preset; e.patch = c->patch; return e; }
    if (const auto* c = std::get_if<SetRackChannelPlugin>(&command)) { e.kind = Kind::plugin; e.channel = c->channel; e.description = c->description; e.text = c->name; e.instance = c->instance; return e; }
    if (const auto* c = std::get_if<LoadRackSample>(&command)) { e.kind = Kind::sample; e.channel = c->channel; e.description = c->path; e.text = c->name; return e; }
    if (const auto* c = std::get_if<LoadRackMultisample>(&command)) { e.kind = Kind::multisample; e.channel = c->channel; e.files = c->paths; e.text = c->name; return e; }
    if (const auto* c = std::get_if<SetRackChannelSoundFontPreset>(&command)) { e.kind = Kind::soundFontPreset; e.channel = c->channel; e.value = c->preset; return e; }
    if (const auto* c = std::get_if<SliceRackChannel>(&command)) { e.kind = Kind::slice; e.channel = c->channel; e.bounds = c->bounds; return e; }
    if (const auto* c = std::get_if<SetRackChannelKeySlices>(&command)) { e.kind = Kind::keys; e.channel = c->channel; e.bounds = c->bounds; e.value = c->firstKey; return e; }
    if (const auto* c = std::get_if<SetRackChannelKeyZone>(&command)) { e.kind = Kind::zone; e.channel = c->channel; e.zone = c->zone; e.low = c->low; e.high = c->high; e.root = c->root; e.frameStart = c->start; e.frameEnd = c->end; return e; }
    if (const auto* c = std::get_if<RemoveRackChannelKeyZone>(&command)) { e.kind = Kind::removeZone; e.channel = c->channel; e.zone = c->zone; return e; }
    return std::nullopt;
}

std::optional<song_clip::Edit> songClipEdit(const Command& command) {
    using Kind = song_clip::Kind;
    song_clip::Edit e;
    if (const auto* c = std::get_if<MoveSongClips>(&command)) { e.kind = Kind::move; e.clips = c->clips; e.ticks = c->ticks; e.lanes = c->lanes; e.followAutomation = c->followAutomation; return e; }
    if (const auto* c = std::get_if<TrimSongClipStart>(&command)) { e.kind = Kind::trimStart; e.clips = {c->clip}; e.ticks = c->tick; e.followAutomation = c->followAutomation; return e; }
    if (const auto* c = std::get_if<TrimSongClipEnd>(&command)) { e.kind = Kind::trimEnd; e.clips = {c->clip}; e.ticks = c->tick; e.followAutomation = c->followAutomation; return e; }
    if (const auto* c = std::get_if<EditTrackVersion>(&command)) {
        constexpr Kind kinds[] = {Kind::addVersion, Kind::playVersion, Kind::renameVersion, Kind::removeVersion};
        e.kind = kinds[static_cast<int>(c->action)]; e.row = c->track; e.index = c->version; e.name = c->name; return e;
    }
    if (const auto* c = std::get_if<CompTrackPlaylist>(&command)) {
        e.kind = Kind::compPlaylist; e.row = c->track; e.index = c->playlist; e.ticks = c->start; e.end = c->end; return e;
    }
    if (const auto* c = std::get_if<SetSongClipEnvelope>(&command)) { e.kind = Kind::envelope; e.clips = {c->clip}; e.target = c->target; e.points = c->points; e.loop = c->loop; e.controller = c->controller; return e; }
    if (const auto* c = std::get_if<StretchSongClip>(&command)) { e.kind = Kind::stretch; e.clips = {c->clip}; e.ticks = c->tick; return e; }
    if (const auto* c = std::get_if<SlipSongClips>(&command)) { e.kind = Kind::slip; e.clips = c->clips; e.ticks = c->ticks; return e; }
    if (const auto* c = std::get_if<DeleteSongClips>(&command)) { e.kind = Kind::remove; e.clips = c->clips; e.followAutomation = c->followAutomation; return e; }
    if (const auto* c = std::get_if<SetSongClipsMuted>(&command)) { e.kind = Kind::mute; e.clips = c->clips; e.on = c->muted; return e; }
    if (const auto* c = std::get_if<SetSongClipGain>(&command)) { e.kind = Kind::gain; e.clips = c->clips; e.gain = c->gain; return e; }
    if (const auto* c = std::get_if<SetSongClipPitch>(&command)) {
        e.kind = Kind::pitch; e.clips = c->clips; e.semitones = c->semitones; e.cents = c->cents; return e;
    }
    if (const auto* c = std::get_if<SetSongClipFades>(&command)) { e.kind = Kind::fades; e.clips = c->clips; e.ticks = c->fadeIn; e.fadeOut = c->fadeOut; return e; }
    if (const auto* c = std::get_if<SetSongClipFadeIn>(&command)) { e.kind = Kind::fadeIn; e.clips = {c->clip}; e.ticks = c->ticks; return e; }
    if (const auto* c = std::get_if<SetSongClipFadeOut>(&command)) { e.kind = Kind::fadeOut; e.clips = {c->clip}; e.ticks = c->ticks; return e; }
    if (const auto* c = std::get_if<SetSongClipFadeShape>(&command)) { e.kind = Kind::fadeShape; e.clips = c->clips; e.edge = c->edge; e.curve = c->curve; return e; }
    if (const auto* c = std::get_if<RemoveSongClipFades>(&command)) { e.kind = Kind::clearFades; e.clips = c->clips; return e; }
    if (const auto* c = std::get_if<CrossfadeSongClips>(&command)) { e.kind = Kind::crossfade; e.clips = {c->left, c->right}; e.ticks = c->ticks; return e; }
    if (const auto* c = std::get_if<GroupSongClips>(&command)) { e.kind = Kind::group; e.clips = c->clips; e.group = c->group; return e; }
    if (const auto* c = std::get_if<UngroupSongClips>(&command)) { e.kind = Kind::ungroup; e.clips = c->clips; return e; }
    if (const auto* c = std::get_if<LoopSongClips>(&command)) { e.kind = Kind::loopSource; e.clips = c->clips; e.on = c->looped; return e; }
    if (const auto* c = std::get_if<ReverseSongClips>(&command)) { e.kind = Kind::reverse; e.clips = c->clips; e.on = c->reversed; return e; }
    if (const auto* c = std::get_if<SplitSongClips>(&command)) { e.kind = Kind::split; e.clips = c->clips; e.ticks = c->tick; return e; }
    if (const auto* c = std::get_if<DuplicateSongClips>(&command)) { e.kind = Kind::duplicate; e.clips = c->clips; e.followAutomation = c->followAutomation; return e; }
    if (const auto* c = std::get_if<CopySongClips>(&command)) { e.kind = Kind::copy; e.clips = c->clips; e.ticks = c->ticks; e.lanes = c->lanes; e.followAutomation = c->followAutomation; return e; }
    if (const auto* c = std::get_if<CompSongTake>(&command)) { e.kind = Kind::comp; e.take = c->take; e.ticks = c->start; e.end = c->end; return e; }
    if (const auto* c = std::get_if<ForgetSongTake>(&command)) { e.kind = Kind::forget; e.take = c->take; return e; }
    if (const auto* c = std::get_if<SetSongClipWarp>(&command)) { e.kind = Kind::setWarp; e.clips = {c->clip}; e.warp = c->markers; e.warpMode = c->mode; return e; }
    if (const auto* c = std::get_if<AddSongWarpMarker>(&command)) { e.kind = Kind::addWarp; e.clips = {c->clip}; e.ticks = c->tick; return e; }
    if (const auto* c = std::get_if<MoveSongWarpMarker>(&command)) { e.kind = Kind::moveWarp; e.clips = {c->clip}; e.index = c->marker; e.ticks = c->tick; return e; }
    if (const auto* c = std::get_if<RemoveSongWarpMarker>(&command)) { e.kind = Kind::removeWarp; e.clips = {c->clip}; e.index = c->marker; return e; }
    if (const auto* c = std::get_if<PlaceSongClip>(&command)) { e.kind = Kind::place; e.row = c->row; e.source = c->source; e.ticks = c->start; e.length = c->length; return e; }
    if (const auto* c = std::get_if<PasteSongClips>(&command)) { e.kind = Kind::paste; e.pasted = c->clips; e.ticks = c->at; e.lanes = c->lanes; return e; }
    if (const auto* c = std::get_if<MoveSongSection>(&command)) { e.kind = Kind::moveSection; e.section = c->section; e.ticks = c->start; return e; }
    if (const auto* c = std::get_if<CopySongSection>(&command)) { e.kind = Kind::copySection; e.section = c->section; e.ticks = c->start; return e; }
    if (const auto* c = std::get_if<SwapSongSections>(&command)) { e.kind = Kind::swapSections; e.section = c->first; e.other = c->second; return e; }
    return std::nullopt;
}

std::optional<automation_link::Edit> linkedAutomationEdit(const Command& command) {
    automation_link::Edit e;
    if (const auto* c = std::get_if<StampLinkedAutomation>(&command)) {
        e.kind = automation_link::Kind::stamp; e.lane = c->lane; e.clip = c->clip; e.start = c->start; e.span = c->span; e.repeats = c->repeats; e.low = c->low; e.high = c->high;
        return e;
    }
    if (const auto* c = std::get_if<EditLinkedAutomationClip>(&command)) { e.kind = automation_link::Kind::editClip; e.clip = c->clip; return e; }
    if (const auto* c = std::get_if<UnlinkAutomationStamps>(&command)) { e.kind = automation_link::Kind::unlink; e.lane = c->lane; return e; }
    return std::nullopt;
}

std::optional<automation_edit::Edit> automationEdit(const Command& command) {
    using Kind = automation_edit::Kind;
    automation_edit::Edit e;
    if (const auto* c = std::get_if<SetAutomationRead>(&command)) { e.kind = Kind::setRead; e.lane = c->lane; e.enabled = c->enabled; return e; }
    if (const auto* c = std::get_if<AddAutomationPoint>(&command)) { e.kind = Kind::addPoint; e.lane = c->lane; e.point = {c->tick, c->value, c->curve, c->handle1, c->handle2}; return e; }
    if (const auto* c = std::get_if<MoveAutomationPoint>(&command)) { e.kind = Kind::movePoint; e.lane = c->lane; e.from = c->from; e.point = {c->tick, c->value, c->curve, c->handle1, c->handle2}; return e; }
    if (const auto* c = std::get_if<RemoveAutomationPoint>(&command)) { e.kind = Kind::removePoint; e.lane = c->lane; e.from = c->tick; return e; }
    if (const auto* c = std::get_if<SetAutomationMode>(&command)) { e.kind = Kind::setMode; e.lane = c->lane; e.mode = c->mode; return e; }
    if (const auto* c = std::get_if<WriteAutomationLane>(&command)) { e.kind = Kind::writeRange; e.lane = c->lane; e.from = c->from; e.to = c->to; e.written = c->points; return e; }
    return std::nullopt;
}

std::optional<song_edit::Edit> songEdit(const Command& command) {
    using Kind = song_edit::Kind;
    song_edit::Edit e;
    if (const auto* c = std::get_if<AddSongMarker>(&command)) { e.kind = Kind::addMarker; e.marker = c->marker; e.tick = c->tick; e.name = c->name.toStdString(); e.colour = c->colour; return e; }
    if (const auto* c = std::get_if<MoveSongMarker>(&command)) { e.kind = Kind::moveMarker; e.marker = c->marker; e.tick = c->tick; return e; }
    if (const auto* c = std::get_if<RenameSongMarker>(&command)) { e.kind = Kind::renameMarker; e.marker = c->marker; e.name = c->name.toStdString(); return e; }
    if (const auto* c = std::get_if<ColourSongMarker>(&command)) { e.kind = Kind::colourMarker; e.marker = c->marker; e.colour = c->colour; return e; }
    if (const auto* c = std::get_if<SetSongMarkerNote>(&command)) { e.kind = Kind::noteMarker; e.marker = c->marker; e.name = c->note.toStdString(); return e; }
    if (const auto* c = std::get_if<SetSongMarkerLock>(&command)) { e.kind = Kind::lockMarker; e.marker = c->marker; e.enabled = c->locked; return e; }
    if (const auto* c = std::get_if<RemoveSongMarker>(&command)) { e.kind = Kind::removeMarker; e.marker = c->marker; return e; }
    if (const auto* c = std::get_if<SetSongLoop>(&command)) { e.kind = Kind::setLoop; e.tick = c->start; e.end = c->end; e.enabled = c->enabled; return e; }
    if (const auto* c = std::get_if<SetSongLength>(&command)) { e.kind = Kind::setLength; e.bars = c->bars; return e; }
    if (const auto* c = std::get_if<AddSongSection>(&command)) { e.kind = Kind::addSection; e.marker = c->section; e.tick = c->start; e.end = c->end; e.name = c->name.toStdString(); e.colour = c->colour; return e; }
    if (const auto* c = std::get_if<EditSongSection>(&command)) { e.kind = Kind::editSection; e.marker = c->section; e.tick = c->start; e.end = c->end; e.name = c->name.toStdString(); e.colour = c->colour; return e; }
    if (const auto* c = std::get_if<RemoveSongSection>(&command)) { e.kind = Kind::removeSection; e.marker = c->section; return e; }
    if (const auto* c = std::get_if<AddSongChord>(&command)) { e.kind = Kind::addChord; e.marker = c->chord; e.tick = c->start; e.end = c->end; e.root = c->root; e.quality = c->quality; e.shape = c->shape; return e; }
    if (const auto* c = std::get_if<EditSongChord>(&command)) { e.kind = Kind::editChord; e.marker = c->chord; e.tick = c->start; e.end = c->end; e.root = c->root; e.quality = c->quality; e.shape = c->shape; return e; }
    if (const auto* c = std::get_if<RemoveSongChord>(&command)) { e.kind = Kind::removeChord; e.marker = c->chord; return e; }
    return std::nullopt;
}

std::optional<clip_notes::Edit> clipNotesEdit(const Command& command) {
    clip_notes::Edit e;
    if (const auto* c = std::get_if<SetClipNotes>(&command)) { e.kind = clip_notes::Kind::cell; e.track = c->track; e.scene = c->scene; e.notes = c->notes; return e; }
    if (const auto* c = std::get_if<SetPlacementClipNotes>(&command)) { e.kind = clip_notes::Kind::placement; e.placement = c->placement; e.notes = c->notes; return e; }
    return std::nullopt;
}

std::optional<rack_pattern::Edit> rackPatternEdit(const Command& command) {
    using Kind = rack_pattern::Kind;
    rack_pattern::Edit e;
    if (const auto* c = std::get_if<SetRackStep>(&command)) { e.kind = Kind::setStep; e.pattern = c->pattern; e.channel = c->channel; e.step = c->step; e.on = c->on; return e; }
    if (const auto* c = std::get_if<SetRackStepValue>(&command)) { e.kind = Kind::setStepValue; e.pattern = c->pattern; e.channel = c->channel; e.step = c->step; e.text = c->field; e.value = c->value; return e; }
    if (const auto* c = std::get_if<FillRackSteps>(&command)) { e.kind = Kind::fill; e.pattern = c->pattern; e.channel = c->channel; e.value = c->every; return e; }
    if (const auto* c = std::get_if<RotateRackSteps>(&command)) { e.kind = Kind::rotate; e.pattern = c->pattern; e.channel = c->channel; e.value = c->distance; return e; }
    if (const auto* c = std::get_if<ReverseRackSteps>(&command)) { e.kind = Kind::reverse; e.pattern = c->pattern; e.channel = c->channel; return e; }
    if (const auto* c = std::get_if<RepeatRackSteps>(&command)) { e.kind = Kind::repeat; e.pattern = c->pattern; e.channel = c->channel; e.value = c->period; return e; }
    if (const auto* c = std::get_if<ClearRackSteps>(&command)) { e.kind = Kind::clearSteps; e.pattern = c->pattern; e.channel = c->channel; return e; }
    if (const auto* c = std::get_if<SetRackPatternLength>(&command)) { e.kind = Kind::length; e.pattern = c->pattern; e.value = c->length; return e; }
    if (const auto* c = std::get_if<SetRackRowLength>(&command)) { e.kind = Kind::rowLength; e.pattern = c->pattern; e.channel = c->channel; e.value = c->length; return e; }
    if (const auto* c = std::get_if<SetRackRowRate>(&command)) { e.kind = Kind::rowRate; e.pattern = c->pattern; e.channel = c->channel; e.value = c->rate; return e; }
    if (const auto* c = std::get_if<SetRackSwing>(&command)) { e.kind = Kind::swing; e.amount = c->amount; return e; }
    if (const auto* c = std::get_if<CloneRackPattern>(&command)) { e.kind = Kind::clone; e.pattern = c->pattern; return e; }
    if (const auto* c = std::get_if<SplitRackPatternByChannel>(&command)) { e.kind = Kind::split; e.pattern = c->pattern; return e; }
    if (const auto* c = std::get_if<ClearRackPattern>(&command)) { e.kind = Kind::clear; e.pattern = c->pattern; return e; }
    if (const auto* c = std::get_if<RenameRackPattern>(&command)) { e.kind = Kind::rename; e.pattern = c->pattern; e.text = c->name; return e; }
    if (const auto* c = std::get_if<DeleteRackPattern>(&command)) { e.kind = Kind::remove; e.pattern = c->pattern; return e; }
    if (const auto* c = std::get_if<PasteRackSteps>(&command)) { e.kind = Kind::paste; e.pattern = c->pattern; e.channel = c->channel; e.row = c->row; return e; }
    if (const auto* c = std::get_if<SetRackChannelNotes>(&command)) { e.kind = Kind::notes; e.pattern = c->pattern; e.channel = c->channel; e.notes = c->notes; return e; }
    if (const auto* c = std::get_if<ImportRackGroove>(&command)) { e.kind = Kind::groove; e.groove = c->groove; e.text = c->name; return e; }
    return std::nullopt;
}

std::optional<session_playlist::Edit> sessionPlaylistEdit(const Command& command) {
    if (const auto* c = std::get_if<EditSessionPlaylist>(&command)) return session_playlist::Edit{c->kind, c->track, c->playlist, c->name};
    return std::nullopt;
}

std::optional<track_structure::Edit> trackStructureEdit(const Command& command) {
    using Kind = track_structure::Kind;
    if (std::holds_alternative<CreateTrack>(command)) return track_structure::Edit{Kind::create};
    if (const auto* c = std::get_if<DeleteTrack>(&command)) return track_structure::Edit{Kind::remove,c->track};
    if (const auto* c = std::get_if<MoveTrack>(&command)) return track_structure::Edit{Kind::move,c->track,c->to};
    if (const auto* c = std::get_if<RenameTrack>(&command)) return track_structure::Edit{Kind::rename,c->track,-1,c->name};
    if (const auto* c = std::get_if<ColorTrack>(&command)) return track_structure::Edit{Kind::colour,c->track,-1,{},c->colour};
    return std::nullopt;
}

std::optional<scene_edit::Edit> sceneEdit(const Command& command) {
    using Kind = scene_edit::Kind;
    if (std::holds_alternative<CreateScene>(command)) return scene_edit::Edit{Kind::create};
    if (const auto* c = std::get_if<DuplicateScene>(&command)) return scene_edit::Edit{Kind::duplicate, c->scene};
    if (const auto* c = std::get_if<MoveScene>(&command)) return scene_edit::Edit{Kind::move, c->scene, c->to};
    if (const auto* c = std::get_if<RenameScene>(&command)) return scene_edit::Edit{Kind::rename, c->scene, -1, c->name};
    if (const auto* c = std::get_if<DeleteScene>(&command)) return scene_edit::Edit{Kind::remove, c->scene};
    if (const auto* c = std::get_if<SetSceneFollowAction>(&command)) return scene_edit::Edit{Kind::follow, c->scene, -1, {}, SceneFollow{c->action, c->bars, c->actionB, c->chanceA}};
    if (const auto* c = std::get_if<SetSceneTrigger>(&command)) return scene_edit::Edit{Kind::trigger, c->scene, -1, {}, {}, SceneTrigger{tempo_edit::rounded(c->tempo), c->numerator, c->denominator}};
    return {};
}

std::optional<Command> pluginPanelCommand(const ProjectDocument& d, RackStage stage, int rack, int op, int slot) {
    if (op == 1) {
        const auto* found = sidechain_edit::rackOf(d, stage, rack);
        if (slot == device_edit::midiEffectSlot)
            return SetDeviceBypass{stage, rack, slot, !(found != nullptr && !found->midiEffect.empty() && found->midiEffect.front().bypass)};
        const bool present = found != nullptr && (slot == device_edit::instrumentSlot || (slot >= 0 && slot < static_cast<int>(found->effects.size())));
        const bool bypassed = present && (slot == device_edit::instrumentSlot ? found->instrument : found->effects[static_cast<std::size_t>(slot)]).bypass;
        return SetDeviceBypass{stage, rack, slot, !bypassed};
    }
    if (op == 2) return RemoveDevice{stage, rack, slot};
    if (op != 3 && op != 4) return std::nullopt;
    const auto* found = sidechain_edit::rackOf(d, stage, rack);
    const int to = slot + (op == 3 ? -1 : 1);
    if (found == nullptr || slot < 0 || slot >= static_cast<int>(found->effects.size()) || to < 0 || to >= static_cast<int>(found->effects.size())) return std::nullopt;
    return MoveDevice{stage, rack, slot, to};
}

} // namespace alien::command
