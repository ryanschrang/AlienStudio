#include "presets/FactoryPresetCommand.h"
#include "CommandEngine.h"
#include "ClipGrooveJson.h"
#include "DrumPadFxJson.h"
#include "ControllerMappingJson.h"

namespace alien::command {

// REQ-43: only a chord shape that differs from the default is written.
static void setChordShape(juce::DynamicObject& object, const ChordShape& shape) {
    if (shape.inversion != 0) object.setProperty("inversion", shape.inversion);
    if (shape.voicing != ChordVoicing::close) object.setProperty("voicing", static_cast<int>(shape.voicing));
    if (shape.bass >= 0) object.setProperty("bass", shape.bass);
}

juce::var arguments(const Command& command) {
    auto* object = new juce::DynamicObject();
    juce::var result(object);
    if (const auto* c = std::get_if<SetTrackOutput>(&command)) { object->setProperty("track", c->track); object->setProperty("bus", c->bus); return result; }
    if (const auto* c = std::get_if<SetTrackMidiOutput>(&command)) { object->setProperty("track", c->track); object->setProperty("device", c->device); object->setProperty("deviceName", c->deviceName); object->setProperty("channel", c->channel); return result; }
    if (const auto* c = std::get_if<SetTrackMidiOutputOptions>(&command)) { object->setProperty("track", c->track); object->setProperty("clock", c->clock); object->setProperty("programChange", c->programChange); object->setProperty("offsetMs", c->offsetMs); if (c->timecode) object->setProperty("timecode", true); return result; }
    if (const auto* c = std::get_if<SetTrackMidiFx>(&command)) { object->setProperty("track", c->track); object->setProperty("devices", midiFxToVar(c->chain)); return result; }
    if (const auto* c = std::get_if<SetTrackMidiInput>(&command)) { object->setProperty("track", c->track); object->setProperty("source", c->source); object->setProperty("channel", c->channel); return result; }
    if (const auto* c = std::get_if<MapController>(&command)) {   // P0 WS-3: "track" and "slot" only where the target takes them
        object->setProperty("target", juce::String(controller_map::kindName(c->target)));
        object->setProperty("channel", c->channel); object->setProperty("controller", c->controller);
        if (c->track >= 0) object->setProperty("track", c->track);
        if (c->slot >= 0) object->setProperty("slot", c->slot);
        if (c->instance != 0) object->setProperty("instance", instanceIdString(c->instance));
        if (!c->parameterId.empty()) object->setProperty("parameterId", juce::String::fromUTF8(c->parameterId.c_str()));
        if (c->source != controller_map::Source::cc) object->setProperty("source", juce::String(controller_map::sourceName(c->source)));
        controller_map::writeOptions(*object, c->options);
        return result;
    }
    if (const auto* c = std::get_if<ClearControllerMapping>(&command)) {
        object->setProperty("channel", c->channel); object->setProperty("controller", c->controller);
        if (c->source != controller_map::Source::cc) object->setProperty("source", juce::String(controller_map::sourceName(c->source)));
        return result;
    }
    if (const auto* c = std::get_if<AddRackChannel>(&command)) { object->setProperty("sound", c->sound); return result; }
    if (const auto* c = std::get_if<AddRackSynthChannel>(&command)) { object->setProperty("preset", c->preset); return result; }
    if (const auto* c = std::get_if<RemoveRackChannel>(&command)) { object->setProperty("channel", c->channel); return result; }
    if (const auto* c = std::get_if<MoveRackChannel>(&command)) { object->setProperty("channel", c->channel); object->setProperty("to", c->to); return result; }
    if (const auto* c = std::get_if<DuplicateRackChannel>(&command)) { object->setProperty("channel", c->channel); return result; }
    if (const auto* c = std::get_if<RenameRackChannel>(&command)) { object->setProperty("channel", c->channel); object->setProperty("name", c->name); return result; }
    if (const auto* c = std::get_if<SetRackChannelVolume>(&command)) { object->setProperty("channel", c->channel); object->setProperty("volume", c->volume); return result; }
    if (const auto* c = std::get_if<SetRackChannelPan>(&command)) { object->setProperty("channel", c->channel); object->setProperty("pan", c->pan); return result; }
    if (const auto* c = std::get_if<SetRackChannelMute>(&command)) { object->setProperty("channel", c->channel); object->setProperty("muted", c->muted); return result; }
    if (const auto* c = std::get_if<SetRackChannelSolo>(&command)) { object->setProperty("channel", c->channel); object->setProperty("soloed", c->soloed); return result; }
    if (const auto* c = std::get_if<SetRackChannelOutput>(&command)) { object->setProperty("channel", c->channel); object->setProperty("output", c->output); return result; }
    if (const auto* c = std::get_if<SetRackChannelChoke>(&command)) { object->setProperty("channel", c->channel); object->setProperty("group", c->group); return result; }
    if (const auto* c = std::get_if<AddInstrumentLayer>(&command)) {
        object->setProperty("track", c->track); object->setProperty("description", c->device.descriptionXml);
        object->setProperty("low", c->low); object->setProperty("high", c->high); object->setProperty("gain", c->gain);
        object->setProperty("velocityLow", c->velocityLow); object->setProperty("velocityHigh", c->velocityHigh);
        object->setProperty("transpose", c->transpose); return result;
    }
    if (const auto* c = std::get_if<RemoveInstrumentLayer>(&command)) { object->setProperty("track", c->track); object->setProperty("layer", c->layer); return result; }
    if (const auto* c = std::get_if<AddLayerEffect>(&command)) {
        object->setProperty("track", c->track); object->setProperty("layer", c->layer); object->setProperty("description", c->device.descriptionXml); return result;
    }
    if (const auto* c = std::get_if<RemoveLayerEffect>(&command)) {
        object->setProperty("track", c->track); object->setProperty("layer", c->layer); object->setProperty("effect", c->effect); return result;
    }
    if (const auto* c = std::get_if<SetInstrumentLayer>(&command)) {
        object->setProperty("track", c->track); object->setProperty("layer", c->layer);
        object->setProperty("low", c->low); object->setProperty("high", c->high); object->setProperty("gain", c->gain);
        object->setProperty("velocityLow", c->velocityLow); object->setProperty("velocityHigh", c->velocityHigh);
        object->setProperty("transpose", c->transpose); return result;
    }
    if (const auto* c = std::get_if<SetRackChannelLayers>(&command)) {
        object->setProperty("channel", c->channel);
        juce::Array<juce::var> members; for (const int row : c->members) members.add(row);
        object->setProperty("members", members);
        return result;
    }
    if (const auto* c = std::get_if<SetRackChannelDrum>(&command)) {
        object->setProperty("channel", c->channel); object->setProperty("tune", c->tune); object->setProperty("decay", c->decay);
        object->setProperty("punch", c->punch); object->setProperty("noise", c->noise); object->setProperty("tone", c->tone);
        return result;
    }
    if (const auto* c = std::get_if<SetRackChannelStrings>(&command)) {
        object->setProperty("channel", c->channel); object->setProperty("position", c->position); object->setProperty("brightness", c->brightness);
        object->setProperty("ring", c->ring); object->setProperty("stiffness", c->stiffness);
        object->setProperty("pressure", c->pressure); object->setProperty("speed", c->speed);
        return result;
    }
    if (const auto* c = std::get_if<SetRackChannelGranular>(&command)) {
        object->setProperty("channel", c->channel); object->setProperty("on", c->on); object->setProperty("position", c->position);
        object->setProperty("grainMs", c->grainMs); object->setProperty("density", c->density); object->setProperty("spray", c->spray);
        return result;
    }
    if (const auto* c = std::get_if<SetRackChannelSampleShape>(&command)) {
        object->setProperty("channel", c->channel); object->setProperty("start", c->start); object->setProperty("reverse", c->reverse);
        object->setProperty("fineCents", c->fineCents); object->setProperty("envelope", c->envelope); object->setProperty("attackMs", c->attackMs);
        object->setProperty("holdMs", c->holdMs); object->setProperty("decayMs", c->decayMs); object->setProperty("sustain", c->sustain);
        object->setProperty("releaseMs", c->releaseMs); object->setProperty("filter", c->filter); object->setProperty("cutoff", c->cutoff);
        object->setProperty("loop", c->loop); object->setProperty("pingPong", c->pingPong); object->setProperty("loopStart", c->loopStart);
        object->setProperty("loopEnd", c->loopEnd); object->setProperty("crossfadeMs", c->crossfadeMs);
        return result;
    }
    if (const auto* c = std::get_if<SetRackChannelResynthesis>(&command)) {
        object->setProperty("channel", c->channel); object->setProperty("on", c->on); object->setProperty("position", c->position);
        object->setProperty("fundamental", c->fundamental);
        juce::Array<juce::var> partials; for (const double a : c->partials) partials.add(a);
        object->setProperty("partials", partials);
        return result;
    }
    if (const auto* c = std::get_if<SetRackStep>(&command)) { object->setProperty("pattern", c->pattern); object->setProperty("channel", c->channel); object->setProperty("step", c->step); object->setProperty("on", c->on); return result; }
    if (const auto* c = std::get_if<SetRackStepValue>(&command)) { object->setProperty("pattern", c->pattern); object->setProperty("channel", c->channel); object->setProperty("step", c->step); object->setProperty("field", c->field); object->setProperty("value", c->value); return result; }
    if (const auto* c = std::get_if<FillRackSteps>(&command)) { object->setProperty("pattern", c->pattern); object->setProperty("channel", c->channel); object->setProperty("every", c->every); return result; }
    if (const auto* c = std::get_if<RotateRackSteps>(&command)) { object->setProperty("pattern", c->pattern); object->setProperty("channel", c->channel); object->setProperty("distance", c->distance); return result; }
    if (const auto* c = std::get_if<ReverseRackSteps>(&command)) { object->setProperty("pattern", c->pattern); object->setProperty("channel", c->channel); return result; }
    if (const auto* c = std::get_if<RepeatRackSteps>(&command)) { object->setProperty("pattern", c->pattern); object->setProperty("channel", c->channel); object->setProperty("period", c->period); return result; }
    if (const auto* c = std::get_if<ClearRackSteps>(&command)) { object->setProperty("pattern", c->pattern); object->setProperty("channel", c->channel); return result; }
    if (const auto* c = std::get_if<SetRackPatternLength>(&command)) { object->setProperty("pattern", c->pattern); object->setProperty("length", c->length); return result; }
    if (const auto* c = std::get_if<SetRackRowLength>(&command)) { object->setProperty("pattern", c->pattern); object->setProperty("channel", c->channel); object->setProperty("length", c->length); return result; }
    if (const auto* c = std::get_if<SetRackRowRate>(&command)) { object->setProperty("pattern", c->pattern); object->setProperty("channel", c->channel); object->setProperty("rate", c->rate); return result; }
    if (const auto* c = std::get_if<SetRackSwing>(&command)) { object->setProperty("amount", c->amount); return result; }
    if (const auto* c = std::get_if<CloneRackPattern>(&command)) { object->setProperty("pattern", c->pattern); return result; }
    if (const auto* c = std::get_if<SplitRackPatternByChannel>(&command)) { object->setProperty("pattern", c->pattern); return result; }
    if (const auto* c = std::get_if<SetParallelRack>(&command)) {
        object->setProperty("stage", detail::stageName(c->stage)); object->setProperty("rack", c->rack); object->setProperty("chains", c->chains);
        object->setProperty("selectorOn", c->selectorOn); object->setProperty("selector", c->selector); object->setProperty("midSide", c->midSide); object->setProperty("freqSplit", c->freqSplit); return result;
    }
    if (const auto* c = std::get_if<SetParallelChain>(&command)) {
        object->setProperty("stage", detail::stageName(c->stage)); object->setProperty("rack", c->rack); object->setProperty("chain", c->chain);
        object->setProperty("gain", c->gain); object->setProperty("pan", c->pan); object->setProperty("mute", c->mute); object->setProperty("crossover", c->crossover); return result;
    }
    if (const auto* c = std::get_if<SetPatcher>(&command)) {
        object->setProperty("stage", detail::stageName(c->stage)); object->setProperty("rack", c->rack); object->setProperty("op", c->op);
        object->setProperty("from", c->from); object->setProperty("to", c->to); object->setProperty("gain", c->gain); return result;
    }
    if (const auto* c = std::get_if<SetPostFaderInserts>(&command)) {
        object->setProperty("stage", detail::stageName(c->stage)); object->setProperty("rack", c->rack); object->setProperty("count", c->count); return result;
    }
    if (const auto* c = std::get_if<SetEffectChain>(&command)) {
        object->setProperty("stage", detail::stageName(c->stage)); object->setProperty("rack", c->rack); object->setProperty("slot", c->slot); object->setProperty("chain", c->chain); return result;
    }
    if (const auto* c = std::get_if<ClearRackPattern>(&command)) { object->setProperty("pattern", c->pattern); return result; }
    if (const auto* c = std::get_if<RenameRackPattern>(&command)) { object->setProperty("pattern", c->pattern); object->setProperty("name", c->name); return result; }
    if (const auto* c = std::get_if<DeleteRackPattern>(&command)) { object->setProperty("pattern", c->pattern); return result; }
    if (const auto* c = std::get_if<SetRackChannelSound>(&command)) { object->setProperty("channel", c->channel); object->setProperty("sound", c->sound); return result; }
    if (const auto* c = std::get_if<SilenceRackChannel>(&command)) { object->setProperty("channel", c->channel); return result; }
    if (const auto* c = std::get_if<SetRackChannelSynth>(&command)) {
        object->setProperty("channel", c->channel); object->setProperty("preset", c->preset);
        if (c->patch) object->setProperty("patch", user_synth::toVar(c->preset, *c->patch));
        return result;
    }
    if (const auto* c = std::get_if<SetRackChannelPlugin>(&command)) { object->setProperty("channel", c->channel); object->setProperty("description", c->description); object->setProperty("name", c->name); return result; }
    if (const auto* c = std::get_if<PasteRackSteps>(&command)) { object->setProperty("pattern", c->pattern); object->setProperty("channel", c->channel); return result; }
    if (const auto* c = std::get_if<SetRackChannelNotes>(&command)) { object->setProperty("pattern", c->pattern); object->setProperty("channel", c->channel); return result; }
    if (const auto* c = std::get_if<SetClipNotes>(&command)) { object->setProperty("track", c->track); object->setProperty("scene", c->scene); object->setProperty("notes", c->notes != nullptr ? static_cast<int>(c->notes->notes.size()) : 0); return result; }
    if (const auto* c = std::get_if<SetPlacementClipNotes>(&command)) { object->setProperty("placement", static_cast<juce::int64>(c->placement)); object->setProperty("notes", c->notes != nullptr ? static_cast<int>(c->notes->notes.size()) : 0); return result; }
    if (const auto* c = std::get_if<SetRackChannelSoundFontPreset>(&command)) { object->setProperty("channel", c->channel); object->setProperty("preset", c->preset); return result; }
    if (const auto* c = std::get_if<SliceRackChannel>(&command)) {
        object->setProperty("channel", c->channel);
        juce::Array<juce::var> bounds;
        for (const auto b : c->bounds) bounds.add(static_cast<juce::int64>(b));
        object->setProperty("bounds", bounds);
        return result;
    }
    if (const auto* c = std::get_if<SetRackChannelKeySlices>(&command)) {
        object->setProperty("channel", c->channel);
        juce::Array<juce::var> bounds;
        for (const auto b : c->bounds) bounds.add(static_cast<juce::int64>(b));
        object->setProperty("bounds", bounds);
        object->setProperty("firstKey", c->firstKey);
        return result;
    }
    if (const auto* c = std::get_if<SetRackChannelKeyZone>(&command)) {
        object->setProperty("channel", c->channel); object->setProperty("zone", c->zone);
        object->setProperty("low", c->low); object->setProperty("high", c->high); object->setProperty("root", c->root);
        if (c->start >= 0 || c->end >= 0) { object->setProperty("start", static_cast<juce::int64>(c->start)); object->setProperty("end", static_cast<juce::int64>(c->end)); }
        return result;
    }
    if (const auto* c = std::get_if<RemoveRackChannelKeyZone>(&command)) { object->setProperty("channel", c->channel); object->setProperty("zone", c->zone); return result; }
    if (const auto* c = std::get_if<ImportRackGroove>(&command)) { object->setProperty("name", c->name); return result; }
    if (const auto* c = std::get_if<LoadRackSample>(&command)) { object->setProperty("channel", c->channel); object->setProperty("path", c->path); object->setProperty("name", c->name); return result; }
    if (const auto* c = std::get_if<LoadRackMultisample>(&command)) {
        object->setProperty("channel", c->channel); object->setProperty("name", c->name);
        juce::Array<juce::var> paths;
        for (const auto& path : c->paths) paths.add(path);
        object->setProperty("paths", paths);
        return result;
    }
    if (const auto* c = std::get_if<SetTempo>(&command)) { object->setProperty("bpm", c->bpm); return result; }
    if (const auto* c = std::get_if<SetTempoChange>(&command)) { object->setProperty("tick", static_cast<juce::int64>(c->tick)); object->setProperty("bpm", c->bpm); return result; }
    if (const auto* c = std::get_if<MoveTempoChange>(&command)) { object->setProperty("tick", static_cast<juce::int64>(c->tick)); object->setProperty("to", static_cast<juce::int64>(c->to)); return result; }
    if (const auto* c = std::get_if<RemoveTempoChange>(&command)) { object->setProperty("tick", static_cast<juce::int64>(c->tick)); return result; }
    if (std::holds_alternative<ClearTempoChanges>(command) || std::holds_alternative<ClearMeterChanges>(command)) return result;
    if (const auto* c = std::get_if<SetMeterChange>(&command)) { object->setProperty("bar", c->bar); object->setProperty("numerator", c->numerator); object->setProperty("denominator", c->denominator); return result; }
    if (const auto* c = std::get_if<RemoveMeterChange>(&command)) { object->setProperty("bar", c->bar); return result; }
    if (const auto* c = std::get_if<AddSongMarker>(&command)) { object->setProperty("tick", static_cast<juce::int64>(c->tick)); object->setProperty("name", c->name); object->setProperty("colour", c->colour); return result; }
    if (const auto* c = std::get_if<MoveSongMarker>(&command)) { object->setProperty("marker", static_cast<juce::int64>(c->marker)); object->setProperty("tick", static_cast<juce::int64>(c->tick)); return result; }
    if (const auto* c = std::get_if<RenameSongMarker>(&command)) { object->setProperty("marker", static_cast<juce::int64>(c->marker)); object->setProperty("name", c->name); return result; }
    if (const auto* c = std::get_if<ColourSongMarker>(&command)) { object->setProperty("marker", static_cast<juce::int64>(c->marker)); object->setProperty("colour", c->colour); return result; }
    if (const auto* c = std::get_if<RemoveSongMarker>(&command)) { object->setProperty("marker", static_cast<juce::int64>(c->marker)); return result; }
    if (const auto* c = std::get_if<AddSongSection>(&command)) { object->setProperty("start", static_cast<juce::int64>(c->start)); object->setProperty("end", static_cast<juce::int64>(c->end)); object->setProperty("name", c->name); object->setProperty("colour", c->colour); return result; }
    if (const auto* c = std::get_if<EditSongSection>(&command)) { object->setProperty("section", static_cast<juce::int64>(c->section)); object->setProperty("start", static_cast<juce::int64>(c->start)); object->setProperty("end", static_cast<juce::int64>(c->end)); object->setProperty("name", c->name); object->setProperty("colour", c->colour); return result; }
    if (const auto* c = std::get_if<RemoveSongSection>(&command)) { object->setProperty("section", static_cast<juce::int64>(c->section)); return result; }
    if (const auto* c = std::get_if<AddSongChord>(&command)) { object->setProperty("start", static_cast<juce::int64>(c->start)); object->setProperty("end", static_cast<juce::int64>(c->end)); object->setProperty("root", c->root); object->setProperty("quality", static_cast<int>(c->quality)); setChordShape(*object, c->shape); return result; }
    if (const auto* c = std::get_if<EditSongChord>(&command)) { object->setProperty("chord", static_cast<juce::int64>(c->chord)); object->setProperty("start", static_cast<juce::int64>(c->start)); object->setProperty("end", static_cast<juce::int64>(c->end)); object->setProperty("root", c->root); object->setProperty("quality", static_cast<int>(c->quality)); setChordShape(*object, c->shape); return result; }
    if (const auto* c = std::get_if<RemoveSongChord>(&command)) { object->setProperty("chord", static_cast<juce::int64>(c->chord)); return result; }
    if (const auto* c = std::get_if<SetSongLoop>(&command)) { object->setProperty("start", static_cast<juce::int64>(c->start)); object->setProperty("end", static_cast<juce::int64>(c->end)); object->setProperty("enabled", c->enabled); return result; }
    if (const auto* c = std::get_if<SetSongLength>(&command)) { object->setProperty("bars", c->bars); return result; }
    if (const auto edit = automationEdit(command)) {
        const auto& r = edit->lane;
        if (r.isMix()) {
            object->setProperty("stage", r.mixStage == 0 ? "master" : r.mixStage == 1 ? "return" : r.mixStage == 2 ? "bus" : "channel"); object->setProperty("rack", r.mixIndex);
            object->setProperty("parameter", juce::String(automation_edit::parameterName(r.parameter)));
        } else if (r.isMidiFx()) {
            object->setProperty("track", r.track); object->setProperty("device", r.fxDevice); object->setProperty("param", r.fxParam);
        } else if (r.isMacro()) {
            object->setProperty("stage", detail::stageName(r.stage)); object->setProperty("rack", r.rack); object->setProperty("macro", r.macro);
        } else if (r.isPlugin()) {
            object->setProperty("instance", juce::String(static_cast<juce::uint64>(r.plugin.instance)));
            object->setProperty("parameterId", juce::String::fromUTF8(r.plugin.parameterId.c_str()));
        } else { object->setProperty("track", r.track); object->setProperty("parameter", juce::String(automation_edit::parameterName(r.parameter))); }
        using Kind = automation_edit::Kind;
        if (edit->kind == Kind::setRead) object->setProperty("enabled", edit->enabled);
        if (edit->kind == Kind::setMode) object->setProperty("mode", juce::String(automation::modeName(edit->mode)));
        if (edit->kind == Kind::movePoint) object->setProperty("from", static_cast<juce::int64>(edit->from));
        if (edit->kind == Kind::removePoint) object->setProperty("tick", static_cast<juce::int64>(edit->from));
        if (edit->kind == Kind::addPoint || edit->kind == Kind::movePoint) {
            object->setProperty("tick", static_cast<juce::int64>(edit->point.tick));
            object->setProperty("value", static_cast<double>(edit->point.value));
            object->setProperty("curve", static_cast<int>(edit->point.curve));
            if (edit->point.curve == automation::Curve::bezier) {   // P0 WS-5: only a bezier point has handles
                juce::Array<juce::var> handles{static_cast<double>(edit->point.handle1), static_cast<double>(edit->point.handle2)};
                object->setProperty("handles", juce::var(handles));
            }
        }
        return result;
    }
    if (const auto* c = std::get_if<CompSongTake>(&command)) { object->setProperty("take", static_cast<juce::int64>(c->take)); object->setProperty("start", static_cast<juce::int64>(c->start)); object->setProperty("end", static_cast<juce::int64>(c->end)); return result; }
    if (const auto* c = std::get_if<ForgetSongTake>(&command)) { object->setProperty("take", static_cast<juce::int64>(c->take)); return result; }
    if (const auto* c = std::get_if<CompTrackPlaylist>(&command)) {
        object->setProperty("track", c->track); object->setProperty("playlist", c->playlist);
        object->setProperty("start", static_cast<juce::int64>(c->start)); object->setProperty("end", static_cast<juce::int64>(c->end));
        return result;
    }
    if (const auto* c = std::get_if<EditSessionPlaylist>(&command)) {
        static const char* const actions[] = {"add", "play", "rename", "remove"};
        object->setProperty("track", c->track); object->setProperty("action", actions[static_cast<int>(c->kind)]);
        if (c->kind != session_playlist::Kind::create) object->setProperty("playlist", c->playlist);
        if (c->kind == session_playlist::Kind::create || c->kind == session_playlist::Kind::rename) object->setProperty("name", c->name);
        return result;
    }
    if (const auto* c = std::get_if<EditTrackVersion>(&command)) {
        static const char* const actions[] = {"add", "play", "rename", "remove"};
        object->setProperty("track", c->track); object->setProperty("action", actions[static_cast<int>(c->action)]);
        if (c->action != TrackVersionAction::add) object->setProperty("version", c->version);
        if (c->action == TrackVersionAction::rename) object->setProperty("name", juce::String::fromUTF8(c->name.c_str()));
        return result;
    }
    if (const auto* c = std::get_if<SetSongClipEnvelope>(&command)) {
        object->setProperty("clip", static_cast<juce::int64>(c->clip));
        object->setProperty("target", timeline::envelopeTargetName(c->target));
        juce::Array<juce::var> points;
        for (const auto& p : c->points) points.add(juce::Array<juce::var>{static_cast<juce::int64>(p.tick), static_cast<double>(p.value)});
        object->setProperty("points", points);
        if (c->loop) object->setProperty("loop", static_cast<juce::int64>(*c->loop));
        if (c->controller) object->setProperty("controller", *c->controller);
        return result;
    }
    if (const auto edit = songClipEdit(command)) {
        using Kind = song_clip::Kind;
        const auto id = [](std::uint32_t v) { return juce::var(static_cast<juce::int64>(v)); };
        if (edit->kind == Kind::swapSections) {
            object->setProperty("first", id(edit->section)); object->setProperty("second", id(edit->other));
            return result;
        }
        if (edit->kind == Kind::moveSection || edit->kind == Kind::copySection) {
            object->setProperty("section", id(edit->section)); object->setProperty("start", static_cast<juce::int64>(edit->ticks));
            return result;
        }
        if (edit->kind == Kind::paste) {
            object->setProperty("at", static_cast<juce::int64>(edit->ticks)); object->setProperty("lanes", edit->lanes);
            object->setProperty("clips", edit->pasted != nullptr ? static_cast<int>(edit->pasted->clips.regions.size()) : 0);
            return result;
        }
        if (edit->kind == Kind::place) {
            object->setProperty("row", edit->row); object->setProperty("source", edit->source);
            object->setProperty("start", static_cast<juce::int64>(edit->ticks));
            if (edit->length != 0) object->setProperty("length", static_cast<juce::int64>(edit->length));
            return result;
        }
        if (edit->kind == Kind::crossfade) {
            object->setProperty("left", id(edit->clips[0])); object->setProperty("right", id(edit->clips[1]));
            object->setProperty("ticks", static_cast<juce::int64>(edit->ticks)); return result;
        }
        if (song_clip::warpEdit(edit->kind)) {
            object->setProperty("clip", id(edit->clips[0]));
            if (edit->kind == Kind::setWarp) {
                juce::Array<juce::var> markers;
                for (const auto& m : edit->warp) {
                    auto* marker = new juce::DynamicObject;
                    marker->setProperty("tick", static_cast<juce::int64>(m.tick)); marker->setProperty("seconds", m.seconds);
                    markers.add(juce::var(marker));
                }
                object->setProperty("markers", markers);
                if (edit->warpMode)
                    object->setProperty("mode", *edit->warpMode == timeline::WarpMode::repitch ? "repitch" : *edit->warpMode == timeline::WarpMode::stretch ? "stretch" : *edit->warpMode == timeline::WarpMode::beats ? "beats" : *edit->warpMode == timeline::WarpMode::texture ? "texture" : *edit->warpMode == timeline::WarpMode::complex ? "complex" : *edit->warpMode == timeline::WarpMode::slices ? "slices" : *edit->warpMode == timeline::WarpMode::cycles ? "cycles" : "pitchPreserving");
            }
            if (edit->kind == Kind::moveWarp || edit->kind == Kind::removeWarp) object->setProperty("marker", edit->index);
            if (edit->kind == Kind::addWarp || edit->kind == Kind::moveWarp) object->setProperty("tick", static_cast<juce::int64>(edit->ticks));
            return result;
        }
        if (edit->followAutomation) object->setProperty("followAutomation", true);
        if (song_clip::oneClip(edit->kind)) {
            object->setProperty("clip", id(edit->clips[0]));
            object->setProperty(edit->kind == Kind::trimStart || edit->kind == Kind::trimEnd || edit->kind == Kind::stretch ? "tick" : "ticks", static_cast<juce::int64>(edit->ticks));
            return result;
        }
        juce::Array<juce::var> list;
        for (const auto v : edit->clips) list.add(id(v));
        object->setProperty("clips", list);
        switch (edit->kind) {
        case Kind::move: case Kind::copy: object->setProperty("ticks", static_cast<juce::int64>(edit->ticks)); object->setProperty("lanes", edit->lanes); break;
        case Kind::split: object->setProperty("tick", static_cast<juce::int64>(edit->ticks)); break;
        case Kind::slip: object->setProperty("ticks", static_cast<juce::int64>(edit->ticks)); break;
        case Kind::mute: object->setProperty("muted", edit->on); break;
        case Kind::pitch:
            object->setProperty("semitones", edit->semitones); object->setProperty("cents", edit->cents); break;
        case Kind::gain: object->setProperty("gain", edit->gain); break;
        case Kind::fades: object->setProperty("fadeIn", static_cast<juce::int64>(edit->ticks)); object->setProperty("fadeOut", static_cast<juce::int64>(edit->fadeOut)); break;
        case Kind::fadeShape: object->setProperty("edge", detail::fadeEdgeName(edit->edge)); object->setProperty("curve", static_cast<int>(edit->curve)); break;
        case Kind::loopSource: object->setProperty("looped", edit->on); break;
        case Kind::reverse: object->setProperty("reversed", edit->on); break;
        default: break;
        }
        return result;
    }
    if (const auto* c = std::get_if<SetSidechain>(&command)) {
        object->setProperty("stage", detail::stageName(c->stage)); object->setProperty("rack", c->rack); object->setProperty("effect", c->effect);
        object->setProperty("from", keySourceName(c->from)); object->setProperty("source", c->source); return result;
    }
    if (const auto* c = std::get_if<InsertDevice>(&command)) {
        object->setProperty("stage", detail::stageName(c->stage)); object->setProperty("rack", c->rack); object->setProperty("slot", c->slot);
        object->setProperty("description", c->device.descriptionXml); return result;
    }
    if (const auto* c = std::get_if<RemoveDevice>(&command)) { object->setProperty("stage", detail::stageName(c->stage)); object->setProperty("rack", c->rack); object->setProperty("slot", c->slot); return result; }
    if (const auto* c = std::get_if<MoveDevice>(&command)) { object->setProperty("stage", detail::stageName(c->stage)); object->setProperty("rack", c->rack); object->setProperty("slot", c->slot); object->setProperty("to", c->to); return result; }
    if (const auto* c = std::get_if<StoreMacroVariation>(&command)) {
        object->setProperty("stage", detail::stageName(c->stage)); object->setProperty("rack", c->rack); object->setProperty("name", c->name);
        if (c->variation != -1) object->setProperty("variation", c->variation);
        return result;
    }
    if (const auto* c = std::get_if<RemoveMacroVariation>(&command)) {
        object->setProperty("stage", detail::stageName(c->stage)); object->setProperty("rack", c->rack); object->setProperty("variation", c->variation); return result;
    }
    if (const auto* c = std::get_if<RenameMacroVariation>(&command)) {
        object->setProperty("stage", detail::stageName(c->stage)); object->setProperty("rack", c->rack);
        object->setProperty("variation", c->variation); object->setProperty("name", c->name); return result;
    }
    if (const auto edit = macroEdit(command)) {
        object->setProperty("stage", detail::stageName(edit->stage)); object->setProperty("rack", edit->rack); object->setProperty("macro", edit->macro);
        if (const auto* c = std::get_if<SetRackMacro>(&command)) object->setProperty("value", c->value);
        if (const auto* c = std::get_if<RenameRackMacro>(&command)) object->setProperty("name", c->name);
        if (const auto* c = std::get_if<SetMacroShaper>(&command)) {
            object->setProperty("on", c->on); object->setProperty("steps", c->steps); object->setProperty("division", c->division);
            object->setProperty("depth", c->depth); object->setProperty("smooth", c->smooth); object->setProperty("phase", c->phase);
        }
        if (const auto* c = std::get_if<SetMacroFormula>(&command)) { object->setProperty("on", c->on); object->setProperty("text", c->text); }
        if (const auto* c = std::get_if<SetMacroEnvelope>(&command)) {
            object->setProperty("on", c->on); object->setProperty("track", c->track); object->setProperty("attackMs", c->attackMs);
            object->setProperty("decayMs", c->decayMs); object->setProperty("sustain", c->sustain); object->setProperty("releaseMs", c->releaseMs);
            object->setProperty("depth", c->depth);
        }
        if (const auto* c = std::get_if<SetMacroFollower>(&command)) {
            object->setProperty("on", c->on); object->setProperty("track", c->track); object->setProperty("attackMs", c->attackMs);
            object->setProperty("releaseMs", c->releaseMs); object->setProperty("depth", c->depth); object->setProperty("gain", c->gain);
            object->setProperty("curve", c->curve); object->setProperty("threshold", c->threshold);
        }
        if (const auto* c = std::get_if<SetMacroLfo>(&command)) {
            object->setProperty("on", c->on); object->setProperty("shape", c->shape); object->setProperty("sync", c->sync); object->setProperty("rate", c->rate);
            object->setProperty("division", c->division); object->setProperty("depth", c->depth); object->setProperty("phase", c->phase);
            if (c->fast) object->setProperty("fast", true);
        }
        if (const auto* c = std::get_if<MapRackMacro>(&command)) {
            object->setProperty("instance", instanceIdString(c->instance)); object->setProperty("parameter", c->parameter);
            object->setProperty("from", c->from); object->setProperty("to", c->to);
        }
        if (const auto* c = std::get_if<UnmapRackMacro>(&command)) { object->setProperty("instance", instanceIdString(c->instance)); object->setProperty("parameter", c->parameter); }
        return result;
    }
    if (const auto* c = std::get_if<SetPluginPreset>(&command); c != nullptr && c->factory) { object->setProperty("stage", detail::stageName(c->factory->stage)); object->setProperty("rack", c->factory->rack); object->setProperty("slot", c->factory->slot); object->setProperty("preset", c->factory->preset); return result; }
    if (const auto* c = std::get_if<SetDeviceLabel>(&command)) { object->setProperty("stage", detail::stageName(c->stage)); object->setProperty("rack", c->rack); object->setProperty("slot", c->slot); object->setProperty("label", c->label); return result; }
    if (const auto* c = std::get_if<SetDeviceBypass>(&command)) { object->setProperty("stage", detail::stageName(c->stage)); object->setProperty("rack", c->rack); object->setProperty("slot", c->slot); object->setProperty("bypassed", c->bypassed); return result; }
    if (const auto* c = std::get_if<SetTrackSend>(&command)) { object->setProperty("track", c->track); object->setProperty("return", c->returnSlot); object->setProperty("level", c->level); return result; }
    if (const auto* c = std::get_if<SetTrackSendMode>(&command)) { object->setProperty("track", c->track); object->setProperty("return", c->returnSlot); object->setProperty("preFader", c->preFader); return result; }
    if (const auto* c = std::get_if<RenameReturn>(&command)) { object->setProperty("return", c->returnSlot); object->setProperty("name", c->name); return result; }
    if (const auto* c = std::get_if<SetReturnVolume>(&command)) { object->setProperty("return", c->returnSlot); object->setProperty("gain", c->gain); return result; }
    if (const auto* c = std::get_if<SetReturnPan>(&command)) { object->setProperty("return", c->returnSlot); object->setProperty("pan", c->pan); return result; }
    if (const auto* c = std::get_if<SetReturnMute>(&command)) { object->setProperty("return", c->returnSlot); object->setProperty("muted", c->muted); return result; }
    if (const auto* c = std::get_if<RenameBus>(&command)) { object->setProperty("bus", c->bus); object->setProperty("name", c->name); return result; }
    if (const auto* c = std::get_if<DeleteBus>(&command)) { object->setProperty("bus", c->bus); return result; }
    if (const auto* c = std::get_if<SetBusOutput>(&command)) { object->setProperty("bus", c->bus); object->setProperty("output", c->output); return result; }
    if (const auto* c = std::get_if<SetBusVolume>(&command)) { object->setProperty("bus", c->bus); object->setProperty("gain", c->gain); return result; }
    if (const auto* c = std::get_if<SetBusPan>(&command)) { object->setProperty("bus", c->bus); object->setProperty("pan", c->pan); return result; }
    if (const auto* c = std::get_if<SetBusMute>(&command)) { object->setProperty("bus", c->bus); object->setProperty("muted", c->muted); return result; }
    if (const auto* c = std::get_if<SetVca>(&command)) { object->setProperty("vca", c->vca); object->setProperty("gain", c->gain); object->setProperty("muted", c->muted); return result; }
    if (const auto* c = std::get_if<SetMemberVca>(&command)) { object->setProperty("bus", c->bus); object->setProperty("index", c->index); object->setProperty("vca", c->vca); return result; }
    if (const auto* c = std::get_if<SetBusSolo>(&command)) { object->setProperty("bus", c->bus); object->setProperty("soloed", c->soloed); return result; }
    if (const auto* c = std::get_if<DeleteReturn>(&command)) { object->setProperty("return", c->returnSlot); return result; }
    if (const auto* c = std::get_if<SetMasterVolume>(&command)) { object->setProperty("gain",c->gain); return result; }
    if (const auto* c = std::get_if<SetLivePreset>(&command)) { object->setProperty("preset", c->preset); return result; }
    if (const auto* c = std::get_if<SetTrackNotes>(&command)) { object->setProperty("track", c->track); object->setProperty("text", c->text); return result; }
    if (const auto* c = std::get_if<SetSongMarkerNote>(&command)) { object->setProperty("marker", static_cast<juce::int64>(c->marker)); object->setProperty("note", c->note); return result; }
    if (const auto* c = std::get_if<SetSongMarkerLock>(&command)) { object->setProperty("marker", static_cast<juce::int64>(c->marker)); object->setProperty("locked", c->locked); return result; }
    if (const auto* c = std::get_if<SetScoringSettings>(&command)) { c->settings.write(*object); return result; }
    if (const auto* c = std::get_if<SetSyncSource>(&command)) { object->setProperty("source", juce::String(c->settings.sourceId())); return result; }
    if (const auto* c = std::get_if<SetTrackGroove>(&command); c != nullptr && c->followChords) { object->setProperty("track", c->track); object->setProperty("followChords", *c->followChords); return result; }
    if (const auto* c = std::get_if<SetTrackGroove>(&command)) { object->setProperty("track", c->track); object->setProperty("groove", clipGrooveToVar(c->groove)); return result; }
    if (const auto* c = std::get_if<SetTrackUserPatch>(&command)) {
        object->setProperty("track", c->track);
        object->setProperty("base", c->base);
        for (const auto& control : user_synth::controls) object->setProperty(control.key, c->patch.*control.field);
        user_synth::writeLevels(*object, c->patch);
        user_synth::writeOperators(*object, c->patch);
        user_synth::writeInts(*object, c->patch);
        return result;
    }
    if (const auto* c = std::get_if<SetLiveUserPatch>(&command)) {
        object->setProperty("base", c->base);
        for (const auto& control : user_synth::controls) object->setProperty(control.key, c->patch.*control.field);
        user_synth::writeLevels(*object, c->patch);
        user_synth::writeOperators(*object, c->patch);
        user_synth::writeInts(*object, c->patch);
        return result;
    }
    if (const auto* c = std::get_if<SetStepOn>(&command)) { object->setProperty("step", c->step); object->setProperty("on", c->on); return result; }
    if (const auto* c = std::get_if<SetStepPitch>(&command)) { object->setProperty("step", c->step); object->setProperty("pitch", c->pitch); return result; }
    if (const auto* c = std::get_if<SetStepVelocity>(&command)) { object->setProperty("step", c->step); object->setProperty("velocity", c->velocity); return result; }
    if (const auto* c = std::get_if<SetTrackArmed>(&command)) { object->setProperty("track", c->track); object->setProperty("armed", c->armed); return result; }
    if (const auto* c = std::get_if<UnfreezeTrack>(&command)) { object->setProperty("track", c->track); return result; }
    if (const auto* c = std::get_if<FlattenTrack>(&command)) { object->setProperty("track", c->track); return result; }
    if (const auto* c = std::get_if<SetTrackInput>(&command)) { object->setProperty("track", c->track); object->setProperty("input", c->input); object->setProperty("stereo", c->stereo); if (c->record >= 0) object->setProperty("record", c->record); return result; }
    if (const auto* c = std::get_if<SetTrackMonitor>(&command)) { object->setProperty("track", c->track); object->setProperty("mode", c->mode); return result; }
    if (const auto* c = std::get_if<SetLiveDrum>(&command)) {
        object->setProperty("tune", c->tune); object->setProperty("decay", c->decay); object->setProperty("punch", c->punch);
        object->setProperty("noise", c->noise); object->setProperty("tone", c->tone);
        return result;
    }
    if (const auto* c = std::get_if<SetLiveStrings>(&command)) {
        object->setProperty("position", c->position); object->setProperty("brightness", c->brightness); object->setProperty("ring", c->ring);
        object->setProperty("stiffness", c->stiffness); object->setProperty("pressure", c->pressure); object->setProperty("speed", c->speed);
        return result;
    }
    if (const auto* c = std::get_if<SetTrackDrum>(&command)) {
        object->setProperty("track", c->track); object->setProperty("tune", c->tune); object->setProperty("decay", c->decay);
        object->setProperty("punch", c->punch); object->setProperty("noise", c->noise); object->setProperty("tone", c->tone);
        return result;
    }
    if (const auto* c = std::get_if<SetTrackStrings>(&command)) {
        object->setProperty("track", c->track); object->setProperty("position", c->position); object->setProperty("brightness", c->brightness);
        object->setProperty("ring", c->ring); object->setProperty("stiffness", c->stiffness);
        object->setProperty("pressure", c->pressure); object->setProperty("speed", c->speed);
        return result;
    }
    if (const auto* c = std::get_if<SetTrackSound>(&command)) { object->setProperty("track", c->track); object->setProperty("preset", c->preset); object->setProperty("drumKit", c->drumKit); return result; }
    if (const auto* c = std::get_if<SetDrumPadSound>(&command)) {
        object->setProperty("track", c->track); object->setProperty("pad", c->pad); object->setProperty("volume", c->volume); object->setProperty("pan", c->pan);
        object->setProperty("tune", c->tune); object->setProperty("reverse", c->reverse); object->setProperty("attackMs", c->attackMs);
        object->setProperty("decayMs", c->decayMs); object->setProperty("sustain", c->sustain); object->setProperty("releaseMs", c->releaseMs);
        object->setProperty("filter", c->filter); object->setProperty("cutoff", c->cutoff); object->setProperty("choke", c->choke);
        object->setProperty("layerOf", c->layerOf); object->setProperty("velMin", c->velMin); object->setProperty("velMax", c->velMax); object->setProperty("gate", c->gate);
        object->setProperty("keepLength", c->keepLength); object->setProperty("stretch", c->stretch);
        object->setProperty("output", c->output);
        juce::Array<juce::var> sends;
        for (const double level : c->send) sends.add(level);
        object->setProperty("send", juce::var(sends));
        if (c->inserts) object->setProperty("inserts", drumPadInsertsToVar(*c->inserts));
        return result;
    }
    if (const auto* c = std::get_if<ClearDrumPad>(&command)) { object->setProperty("track", c->track); object->setProperty("pad", c->pad); return result; }
    if (const auto* c = std::get_if<SetDrumPadSlice>(&command)) { object->setProperty("track", c->track); object->setProperty("pad", c->pad); object->setProperty("start", c->start); object->setProperty("end", c->end); return result; }
    if (const auto* c = std::get_if<LoadDrumSample>(&command)) { object->setProperty("track", c->track); object->setProperty("pad", c->pad); object->setProperty("path", c->path); return result; }
    if (const auto* c = std::get_if<SliceClipToDrumPads>(&command)) { object->setProperty("track", c->track); object->setProperty("scene", c->scene); return result; }
    if (const auto* c = std::get_if<SliceDrumPad>(&command)) {
        object->setProperty("track", c->track); object->setProperty("pad", c->pad);
        juce::Array<juce::var> bounds;
        for (const auto b : c->bounds) bounds.add(static_cast<juce::int64>(b));
        object->setProperty("bounds", bounds);
        return result;
    }
    if (const auto* c = std::get_if<SetProjectScale>(&command)) { object->setProperty("root", c->root); object->setProperty("type", c->type); return result; }
    if (const auto* c = std::get_if<SetProjectTuning>(&command)) {
        object->setProperty("name", c->name);
        juce::Array<juce::var> cents;
        for (const double v : c->cents) cents.add(v);
        object->setProperty("cents", cents);
        if (const auto& m = c->mapping; !m.isDefault()) {   // MIDI-09 part 3
            auto* mapping = new juce::DynamicObject();
            mapping->setProperty("name", juce::String(m.name)); mapping->setProperty("size", m.size);
            mapping->setProperty("first", m.first); mapping->setProperty("last", m.last); mapping->setProperty("middle", m.middle);
            mapping->setProperty("reference", m.reference); mapping->setProperty("referenceHz", m.referenceHz);
            mapping->setProperty("octaveDegree", m.octaveDegree);
            juce::Array<juce::var> keys; for (const int k : m.keys) keys.add(k);
            mapping->setProperty("keys", keys);
            object->setProperty("mapping", juce::var(mapping));
        }
        return result;
    }
    if (const auto* c = std::get_if<SetTrackFolders>(&command)) {
        const auto folders = trackFoldersToVar(c->folders);
        object->setProperty("next", folders.getProperty("next", 1)); object->setProperty("folders", folders.getProperty("folders", juce::var()));
        return result;
    }
    if (const auto* c = std::get_if<SetFileNaming>(&command)) {
        const auto& n = c->naming;
        object->setProperty("take", n.take); object->setProperty("loop", n.loop); object->setProperty("render", n.render);
        object->setProperty("export", n.exportName); object->setProperty("stem", n.stem);
        object->setProperty("stemsFolder", n.stemsFolder); object->setProperty("takesFolder", n.takesFolder);
        return result;
    }
    if (const auto* c = std::get_if<SetExportSettings>(&command)) {
        const auto& e = c->settings;
        object->setProperty("format", juce::String(e.formatId())); object->setProperty("bitDepth", e.bitDepth);
        object->setProperty("dither", e.dither); object->setProperty("sampleRate", e.sampleRate); object->setProperty("normalize", e.normalize); object->setProperty("loudnessTarget", e.loudnessTarget);
        return result;
    }
    if (const auto* c = std::get_if<SetMasteringSettings>(&command)) { c->settings.write(*object); return result; }
    if (const auto* c = std::get_if<SetRecordSettings>(&command)) {
        const auto& r = c->settings;
        object->setProperty("metronome", r.metronome); object->setProperty("metronomeVolume", static_cast<double>(r.metronomeVolume));
        object->setProperty("countInBars", r.countInBars); object->setProperty("latencyOffsetMs", r.latencyOffsetMs); object->setProperty("replace", r.replace);
        object->setProperty("audioLatencyOffsetMs", r.audioLatencyOffsetMs); object->setProperty("punch", r.punch);
        return result;
    }
    if (const auto* c = std::get_if<NewSongClip>(&command)) { object->setProperty("row", c->row); object->setProperty("start", static_cast<juce::int64>(c->start)); return result; }
    if (const auto* c = std::get_if<MakeSongClipUnique>(&command)) { object->setProperty("clip", static_cast<juce::int64>(c->clip)); return result; }
    if (const auto* c = std::get_if<ImportSongAudio>(&command)) {
        object->setProperty("track", c->request.track); object->setProperty("tick", static_cast<juce::int64>(c->request.tick));
        object->setProperty("path", c->request.file.getFullPathName()); object->setProperty("keepClips", c->request.keepClips);
        return result;
    }
    if (const auto* c = std::get_if<SetLaunchQuantization>(&command)) { object->setProperty("steps", c->steps); return result; }
    if (const auto* c = std::get_if<ImportClipAudio>(&command)) {
        if (c->prepared) object->setProperty("file", c->prepared->plan.file.getFullPathName());
        return result;
    }
    if (const auto* c = std::get_if<SetClipFollowAction>(&command)) {
        object->setProperty("track", c->track); object->setProperty("scene", c->scene);
        object->setProperty("action", followActionName(c->action)); object->setProperty("bars", c->bars);
        if (c->actionB != FollowAction::none || c->chanceA != 100) { object->setProperty("actionB", followActionName(c->actionB)); object->setProperty("chance", c->chanceA); }
        return result;
    }
    if (const auto* c = std::get_if<SetClipLaunch>(&command)) {
        object->setProperty("track", c->track); object->setProperty("scene", c->scene); object->setProperty("quantization", c->quantization);
        object->setProperty("mode", launchModeName(c->mode)); object->setProperty("legato", c->legato); return result;
    }
    if (const auto* c = std::get_if<SetClipAudioLoop>(&command)) {
        object->setProperty("track", c->track); object->setProperty("scene", c->scene); object->setProperty("loop", c->loop); return result;
    }
    if (const auto* c = std::get_if<RemoveClipAudio>(&command)) {
        object->setProperty("track", c->track); object->setProperty("scene", c->scene); return result;
    }
    if (const auto edit = rackEdit(command)) {
        if (edit->kind == rack_command::Kind::assign) {
            object->setProperty("track", edit->track); object->setProperty("scene", edit->scene);
            object->setProperty("clip", juce::String(static_cast<juce::uint64>(edit->clip)));
        }
        return result;
    }
    if (const auto edit = duplicateEdit(command)) {
        object->setProperty("track", edit->track); object->setProperty("scene", edit->scene);
        object->setProperty("toTrack", edit->toTrack); object->setProperty("toScene", edit->toScene);
        if (edit->linked) object->setProperty("linked", true);
        return result;
    }
    if (const auto edit = moveEdit(command)) {
        object->setProperty("track", edit->track); object->setProperty("scene", edit->scene);
        object->setProperty("toTrack", edit->toTrack); object->setProperty("toScene", edit->toScene); return result;
    }
    if (const auto edit = clipboardEdit(command)) {
        object->setProperty("track", edit->track); object->setProperty("scene", edit->scene); return result;
    }
    if (const auto* c = std::get_if<DeleteClip>(&command)) {
        object->setProperty("track", c->track); object->setProperty("scene", c->scene); return result;
    }
    if (const auto edit = sceneEdit(command)) {
        if (edit->kind != scene_edit::Kind::create) object->setProperty("scene", edit->scene);
        if (edit->kind == scene_edit::Kind::move) object->setProperty("to", edit->to);
        if (edit->kind == scene_edit::Kind::rename) object->setProperty("name", edit->name);
        if (edit->kind == scene_edit::Kind::follow) {
            object->setProperty("action", followActionName(edit->follow.action));
            object->setProperty("bars", edit->follow.bars);
            if (edit->follow.hasDual()) {
                object->setProperty("actionB", followActionName(edit->follow.actionB));
                object->setProperty("chance", edit->follow.chanceA);
            }
        }
        if (edit->kind == scene_edit::Kind::trigger) { object->setProperty("tempo", edit->trigger.tempo); object->setProperty("numerator", edit->trigger.numerator); object->setProperty("denominator", edit->trigger.denominator); }
        return result;
    }
    if(const auto edit=midiEdit(command)) {
        if(const auto* copy=std::get_if<DuplicateClip>(&command)) {
            object->setProperty("track",copy->track);object->setProperty("scene",copy->scene);
            object->setProperty("toTrack",copy->toTrack);object->setProperty("toScene",copy->toScene);
        } else {object->setProperty("track",edit->track);object->setProperty("scene",edit->scene);}
        return result;
    }
    if (const auto* c = std::get_if<DeleteTrack>(&command)) object->setProperty("track", c->track);
    else if (const auto* c = std::get_if<MoveTrack>(&command)) { object->setProperty("track", c->track); object->setProperty("to", c->to); }
    else if (const auto* c = std::get_if<RenameTrack>(&command)) { object->setProperty("track", c->track); object->setProperty("name", c->name); }
    else if (const auto* c = std::get_if<ColorTrack>(&command)) { object->setProperty("track", c->track); object->setProperty("colour", c->colour); }
    else if (const auto* c = std::get_if<SetTrackVolume>(&command)) { object->setProperty("track", c->track); object->setProperty("gain", c->gain); }
    else if (const auto* c = std::get_if<SetTrackPan>(&command)) { object->setProperty("track", c->track); object->setProperty("pan", c->pan); }
    else if (const auto* c = std::get_if<SetTrackMute>(&command)) { object->setProperty("track", c->track); object->setProperty("muted", c->muted); }
    else if (const auto* c = std::get_if<SetTrackSolo>(&command)) { object->setProperty("track", c->track); object->setProperty("soloed", c->soloed); }
    return result;
}

// MIDI-05: SetTrackGroove's groove argument. Out of line so the large parser keeps a small stack frame.
static bool parseTrackGroove(int track, const juce::var& value, std::optional<Command>& out) {
    ClipGroove groove;
    if (!clipGrooveFromVar(value, groove)) return false;
    out = SetTrackGroove{track, groove};
    return true;
}

std::optional<Command> parse(const juce::String& commandName, const juce::var& args, juce::String& error) {
    std::size_t index = 0;
    while (index < detail::stableCommandCount && commandName != detail::stableName(index)) ++index;
    if (index >= detail::stableCommandCount) { error = "Unknown command \"" + commandName + "\"."; return std::nullopt; }
    if (commandName == "LoadRackMultisample") {
        error = "LoadRackMultisample takes decoded audio, which cannot be written as arguments.";
        return std::nullopt;
    }
    if (commandName == "SetPluginPreset" && !(args.getDynamicObject() != nullptr && args.getDynamicObject()->hasProperty("preset"))) {
        error = "SetPluginPreset takes prepared plugin state, which cannot be written as arguments. A factory preset is "
                "named with \"stage\", \"rack\", \"slot\" and \"preset\".";
        return std::nullopt;
    }
    if (commandName == "RecordAudioTakes") {
        error = "RecordAudioTakes takes prepared audio, which cannot be written as arguments.";
        return {};
    }
    if (commandName == "FreezeTrack") {
        error = "FreezeTrack takes a prepared audio render.";
        return std::nullopt;
    }
    if (commandName == "PlaceHarmonicMidi") {
        error = "PlaceHarmonicMidi takes captured Song chord or section data.";
        return std::nullopt;
    }
    if (commandName == "SetConvolutionResponse") {
        error = "SetConvolutionResponse takes prepared plugin state, which cannot be written as arguments.";
        return std::nullopt;
    }
    if (commandName == "RelinkAudio") {
        error = "RelinkAudio takes decoded audio, which cannot be written as arguments.";
        return std::nullopt;
    }
    if (index == 25) { error = "ImportClipAudio takes decoded audio, which cannot be written as arguments."; return std::nullopt; }
    if (index == 84) { error = "PasteRackSteps takes copied steps, which cannot be written as arguments."; return std::nullopt; }
    if (index == 85) { error = "SetRackChannelNotes takes a note sequence, which cannot be written as arguments."; return std::nullopt; }
    if (index == 86) { error = "ImportRackGroove takes a read MIDI file, which cannot be written as arguments."; return std::nullopt; }
    if (index == 87) { error = "LoadRackSample takes decoded audio, which cannot be written as arguments."; return std::nullopt; }
    if (index == 153) { error = "LoadDrumSample takes decoded audio, which cannot be written as arguments."; return std::nullopt; }
    if (index == 143) { error = "ImportSongAudio takes decoded audio, which cannot be written as arguments."; return std::nullopt; }
    if (index == 132) { error = "PasteSongClips takes copied Song clips, which cannot be written as arguments."; return std::nullopt; }
    if (index == 202) { error = "WriteAutomationLane takes recorded points, which cannot be written as arguments."; return std::nullopt; }
    if (index >= 235 && index <= 237) { error = juce::String(detail::stableName(index)) + " takes a prepared automation clip, which cannot be written as arguments."; return std::nullopt; }
    if (index == 133 || index == 134) { error = juce::String(detail::names[index]) + " takes a note sequence, which cannot be written as arguments."; return std::nullopt; }
    static std::array<juce::StringArray, detail::stableCommandCount> allowed{
        juce::StringArray{}, juce::StringArray{"track"}, juce::StringArray{"track", "to"},
        juce::StringArray{"track", "name"}, juce::StringArray{"track", "colour"},
        juce::StringArray{"track", "gain"}, juce::StringArray{"track", "pan"},
        juce::StringArray{"track", "muted"}, juce::StringArray{"track", "soloed"},
        juce::StringArray{"track","scene"},juce::StringArray{"track","scene","toTrack","toScene"},juce::StringArray{"track","scene"},
        juce::StringArray{},juce::StringArray{"scene"},juce::StringArray{"scene","to"},juce::StringArray{"scene","name"},juce::StringArray{"scene"},juce::StringArray{"track","scene"},juce::StringArray{"track","scene"},juce::StringArray{"track","scene"},juce::StringArray{"track","scene","toTrack","toScene"},juce::StringArray{},juce::StringArray{"track","scene","clip"},juce::StringArray{"track","scene"},juce::StringArray{"gain"},juce::StringArray{},
        juce::StringArray{"track","return","level"},juce::StringArray{"track","return","preFader"},juce::StringArray{},juce::StringArray{"return","name"},juce::StringArray{"return"},
        juce::StringArray{"return","gain"},juce::StringArray{"return","pan"},juce::StringArray{"return","muted"},
        juce::StringArray{},juce::StringArray{"bus","name"},juce::StringArray{"bus"},
        juce::StringArray{"bus","gain"},juce::StringArray{"bus","pan"},juce::StringArray{"bus","muted"},juce::StringArray{"bus","soloed"},
        juce::StringArray{"track","bus"},juce::StringArray{"stage","rack","effect","from","source"},juce::StringArray{"stage","rack","slot","description"},juce::StringArray{"stage","rack","slot"},juce::StringArray{"stage","rack","slot","to"},juce::StringArray{"stage","rack","slot","bypassed"},
        {"bpm"}, {"tick", "bpm"}, {"tick", "to"}, {"tick"}, {}, {"bar", "numerator", "denominator"}, {"bar"}, {},
        {"sound"}, {"preset"}, {"channel"}, {"channel", "to"}, {"channel"}, {"channel", "name"}, {"channel", "volume"}, {"channel", "pan"}, {"channel", "muted"}, {"channel", "soloed"}, {"channel", "output"}, {"channel", "group"},
        {"pattern", "channel", "step", "on"}, {"pattern", "channel", "step", "field", "value"}, {"pattern", "channel", "every"}, {"pattern", "channel", "distance"}, {"pattern", "channel"}, {"pattern", "channel", "period"}, {"pattern", "channel"},
        {"pattern", "length"}, {"amount"}, {"pattern"}, {"pattern"}, {"pattern", "name"}, {"pattern"},
        {"channel", "sound"}, {"channel"}, {"channel", "preset", "patch"}, {"channel", "description", "name"}, {}, {}, {}, {},
        {"tick", "name", "colour"}, {"marker", "tick"}, {"marker", "name"}, {"marker", "colour"}, {"marker"}, {"start", "end", "enabled"},
        {"clips", "ticks", "lanes"}, {"clip", "tick"}, {"clip", "tick"}, {"clips", "ticks"}, {"clips"}, {"clips", "muted"}, {"clips", "gain"}, {"clips", "fadeIn", "fadeOut"}, {"clip", "ticks"}, {"clip", "ticks"}, {"clips", "edge", "curve"}, {"clips"}, {"left", "right", "ticks"}, {"clips"}, {"clips"}, {"clips", "looped"}, {"clips", "reversed"},
        {"clips", "tick"}, {"clips"}, {"clips", "ticks", "lanes"},
        {"start", "end", "name", "colour"}, {"section", "start", "end", "name", "colour"}, {"section"}, {"start", "end", "root", "quality", "inversion", "voicing", "bass"}, {"chord", "start", "end", "root", "quality", "inversion", "voicing", "bass"}, {"chord"}, {"bars"}, {"take", "start", "end"}, {"take"},
        {"clip", "markers", "mode"}, {"clip", "tick"}, {"clip", "marker", "tick"}, {"clip", "marker"},
        {"track", "parameter", "instance", "parameterId", "device", "param", "stage", "rack", "macro", "enabled"}, {"track", "parameter", "instance", "parameterId", "device", "param", "stage", "rack", "macro", "tick", "value", "curve", "handles"},
        {"track", "parameter", "instance", "parameterId", "device", "param", "stage", "rack", "macro", "from", "tick", "value", "curve", "handles"}, {"track", "parameter", "instance", "parameterId", "device", "param", "stage", "rack", "macro", "tick"},
        {"row", "source", "start", "length"}, juce::StringArray{}, juce::StringArray{}, juce::StringArray{}, juce::StringArray{"channel", "bounds"}, juce::StringArray{"preset"}, juce::StringArray{"steps"}, juce::StringArray{"channel", "bounds", "firstKey"},
        juce::StringArray{"step", "on"}, juce::StringArray{"step", "pitch"}, juce::StringArray{"step", "velocity"},
        juce::StringArray{"track", "preset", "drumKit"}, juce::StringArray{},
        juce::StringArray{"track", "armed"}, juce::StringArray{"track", "input", "stereo", "record"}, juce::StringArray{"track", "mode"},
        juce::StringArray{"row", "start"}, juce::StringArray{"clip"},
        juce::StringArray{"root", "type"}, juce::StringArray{"metronome", "metronomeVolume", "countInBars", "latencyOffsetMs", "replace", "audioLatencyOffsetMs", "punch"},
        juce::StringArray{"track", "pad"}, juce::StringArray{"track", "pad", "start", "end"}, juce::StringArray{}, juce::StringArray{"track", "pad", "bounds"},
        juce::StringArray{"track", "scene"}, juce::StringArray{"section", "start"}, juce::StringArray{"track"}, juce::StringArray{}, juce::StringArray{}, juce::StringArray{}, juce::StringArray{}, juce::StringArray{},
        juce::StringArray{"stage", "rack", "macro", "value"}, juce::StringArray{"stage", "rack", "macro", "name"},
        juce::StringArray{"stage", "rack", "macro", "instance", "parameter", "from", "to"}, juce::StringArray{"stage", "rack", "macro", "instance", "parameter"},
        juce::StringArray{"channel", "zone", "low", "high", "root", "start", "end"}, juce::StringArray{"channel", "zone"}, juce::StringArray{"section", "start"}, juce::StringArray{}, juce::StringArray{"first", "second"}, juce::StringArray{},
        juce::StringArray{"channel", "on", "position", "grainMs", "density", "spray"}, juce::StringArray{"channel", "members"},
        juce::StringArray{"track", "description", "low", "high", "gain", "velocityLow", "velocityHigh", "transpose"}, juce::StringArray{"track", "layer"},
        juce::StringArray{"track", "layer", "low", "high", "gain", "velocityLow", "velocityHigh", "transpose"},
        juce::StringArray{"track", "layer", "description"}, juce::StringArray{"track", "layer", "effect"},
        juce::StringArray{"channel", "on", "position", "fundamental", "partials"}, juce::StringArray{"scene", "action", "bars", "actionB", "chance"},
        juce::StringArray{"stage", "rack", "name", "variation"}, juce::StringArray{"stage", "rack", "variation"},
        juce::StringArray{"track", "scene", "loop"}, juce::StringArray{"track", "scene", "action", "bars", "actionB", "chance"},
        juce::StringArray{"pattern", "channel", "length"}, juce::StringArray{"pattern", "channel", "rate"},
        juce::StringArray{"name", "cents", "mapping"}, {"stage", "rack", "variation", "name"},
        juce::StringArray{"channel", "tune", "decay", "punch", "noise", "tone"},
        juce::StringArray{"channel", "position", "brightness", "ring", "stiffness", "pressure", "speed"},
        juce::StringArray{"track", "tune", "decay", "punch", "noise", "tone"},
        juce::StringArray{"track", "position", "brightness", "ring", "stiffness", "pressure", "speed"},
        juce::StringArray{"tune", "decay", "punch", "noise", "tone"},
        juce::StringArray{"position", "brightness", "ring", "stiffness", "pressure", "speed"},
        juce::StringArray{"format", "bitDepth", "dither", "sampleRate", "normalize", "loudnessTarget"},
        juce::StringArray{"track", "device", "deviceName", "channel"},
        juce::StringArray{"track", "clock", "programChange", "offsetMs", "timecode"},
        juce::StringArray{"track", "parameter", "instance", "parameterId", "device", "param", "stage", "rack", "macro", "mode"},
        juce::StringArray{"target", "channel", "controller", "track", "slot", "instance", "parameterId", "source", "options"}, juce::StringArray{"channel", "controller", "source"}, juce::StringArray{}
    };
    for (const int index : {94, 95, 96, 98, 112, 113}) allowed[index].add("followAutomation");
    allowed[203] = juce::StringArray{"track", "source", "channel"};
    allowed[204] = juce::StringArray{"clips", "semitones", "cents"};
    allowed[221] = juce::StringArray{"clip", "tick"};
    allowed[222] = juce::StringArray{"track", "action", "version", "name"};
    allowed[223] = juce::StringArray{"clip", "target", "points", "loop", "controller"};
    allowed[205] = juce::StringArray{"track"};
    allowed[206] = juce::StringArray{"track", "devices"};
    allowed[208] = juce::StringArray{"pattern"};
    allowed[209] = juce::StringArray{"stage", "rack", "chains", "selectorOn", "selector", "midSide", "freqSplit"};
    allowed[210] = juce::StringArray{"stage", "rack", "chain", "gain", "pan", "mute", "crossover"};
    allowed[211] = juce::StringArray{"stage", "rack", "slot", "chain"};
    allowed[213] = juce::StringArray{"bus", "output"};
    allowed[214] = juce::StringArray{"vca", "gain", "muted"};
    allowed[215] = juce::StringArray{"bus", "index", "vca"};
    allowed[216] = juce::StringArray{"track", "scene", "quantization", "mode", "legato"};
    allowed[217] = juce::StringArray{"scene", "tempo", "numerator", "denominator"};
    allowed[220] = juce::StringArray{"next", "folders"};
    allowed[219] = juce::StringArray{"stage", "rack", "macro", "on", "track", "attackMs", "releaseMs", "depth", "gain", "curve", "threshold"};
    allowed[218] = juce::StringArray{"stage", "rack", "macro", "on", "shape", "sync", "rate", "division", "depth", "phase", "fast"};
    allowed[212] = juce::StringArray{"keepLength", "stretch", "track", "pad", "volume", "pan", "tune", "reverse", "attackMs", "decayMs", "sustain", "releaseMs", "filter", "cutoff", "choke", "layerOf", "velMin", "velMax", "gate", "output", "send", "inserts"};
    allowed[207] = juce::StringArray{"channel", "start", "reverse", "fineCents", "envelope", "attackMs", "holdMs", "decayMs", "sustain", "releaseMs", "filter", "cutoff", "loop", "pingPong", "loopStart", "loopEnd", "crossfadeMs"};
    {
        juce::StringArray livePatchArgs{"base"};
        for (const auto& control : user_synth::controls) livePatchArgs.add(control.key);
        livePatchArgs.add(user_synth::levelsKey);
        livePatchArgs.add(user_synth::operatorsKey);
        for (const auto& control : user_synth::intControls) livePatchArgs.add(control.key);
        allowed[226] = livePatchArgs;
    }
    allowed[227] = juce::StringArray{"track", "text"};
    allowed[228] = juce::StringArray{"marker", "note"};
    allowed[229] = juce::StringArray{"stage", "rack", "slot", "label"};
    allowed[230] = juce::StringArray{"track", "playlist", "start", "end"};
    {
        juce::StringArray trackPatchArgs{"track", "base"};
        for (const auto& control : user_synth::controls) trackPatchArgs.add(control.key);
        trackPatchArgs.add(user_synth::levelsKey);
        trackPatchArgs.add(user_synth::operatorsKey);
        for (const auto& control : user_synth::intControls) trackPatchArgs.add(control.key);
        allowed[231] = trackPatchArgs;
    }
    allowed[232] = juce::StringArray{"track", "groove", "followChords"};
    allowed[233] = juce::StringArray{"source"};
    allowed[234] = juce::StringArray{"track", "action", "playlist", "name"};
    allowed[235] = juce::StringArray{};   // StampLinkedAutomation, EditLinkedAutomationClip and UnlinkAutomationStamps take prepared clips
    allowed[236] = juce::StringArray{};
    allowed[237] = juce::StringArray{};
    allowed[238] = juce::StringArray{"channel", "preset"};
    allowed[239] = juce::StringArray{"stage", "rack", "count"};
    allowed[240] = juce::StringArray{"stage", "rack", "macro", "on", "track", "attackMs", "decayMs", "sustain", "releaseMs", "depth"};
    allowed[241] = juce::StringArray{"target", "customLufs", "customTilt", "customLow", "strength", "character", "referenceLevel", "reference"};
    allowed[243] = juce::StringArray{"stage", "rack", "op", "from", "to", "gain"};
    allowed[242] = juce::StringArray{"take", "loop", "render", "export", "stem", "stemsFolder", "takesFolder"};
    allowed[244] = juce::StringArray{"stage", "rack", "macro", "on", "steps", "division", "depth", "smooth", "phase"};
    allowed[245] = juce::StringArray{"stage", "rack", "macro", "on", "text"};
    allowed[246] = juce::StringArray{"marker", "locked"};
    allowed[247] = juce::StringArray{"frameRate", "startFrame", "showTimecode", "video", "videoStart"};
    allowed[170] = juce::StringArray{"stage", "rack", "slot", "preset"};   // SetPluginPreset's factory-preset form
    static_assert(std::tuple_size_v<std::remove_cvref_t<decltype(allowed)>> == detail::stableCommandCount, "every command lists its arguments");
    const auto* object = args.getDynamicObject();
    if (object == nullptr && !args.isVoid()) { error = commandName + " takes an object of arguments."; return std::nullopt; }
    if (object != nullptr)
        for (const auto& property : object->getProperties())
            if (!allowed[index].contains(property.name.toString())) {
                error = commandName + " has no \"" + property.name.toString() + "\" argument."; return std::nullopt;
            }
    bool ok = true;
    auto integer = [&](const char* key) {
        const auto value = object != nullptr ? object->getProperty(key) : juce::var{};
        if (ok && (value.isInt() || value.isInt64())) {
            const auto wide = static_cast<juce::int64>(value);
            if (wide >= std::numeric_limits<int>::min() && wide <= std::numeric_limits<int>::max()) return static_cast<int>(wide);
        }
        if (ok) error = commandName + " needs a whole-number \"" + juce::String(key) + "\" argument.";
        ok = false;
        return -1;
    };
    auto text = [&](const char* key) {
        const auto value = object != nullptr ? object->getProperty(key) : juce::var{};
        if (ok && value.isString()) return value.toString();
        if (ok) error = commandName + " needs a text \"" + juce::String(key) + "\" argument.";
        ok = false;
        return juce::String{};
    };
    std::optional<Command> command;
    // P0 WS-3 part 5: the optional "source" of a controller mapping, "cc" (the default) or "note".
    auto controllerSource = [&] {
        if (object == nullptr || !object->hasProperty("source")) return controller_map::Source::cc;
        const auto named = controller_map::sourceNamed(text("source"));
        if (ok && !named) { error = commandName + " needs \"source\" to be cc or note."; ok = false; }
        return named.value_or(controller_map::Source::cc);
    };
    auto number = [&](const char* key) {
        const auto value = object != nullptr ? object->getProperty(key) : juce::var{};
        if (ok && (value.isInt() || value.isInt64() || value.isDouble())) {
            const double numeric = static_cast<double>(value);
            if (std::isfinite(numeric)) return numeric;
        }
        if (ok) error = commandName + " needs a finite-number \"" + juce::String(key) + "\" argument.";
        ok = false;
        return 0.0;
    };
    auto boolean = [&](const char* key) {
        const auto value = object != nullptr ? object->getProperty(key) : juce::var{};
        if (ok && value.isBool()) return static_cast<bool>(value);
        if (ok) error = commandName + " needs a boolean \"" + juce::String(key) + "\" argument.";
        ok = false;
        return false;
    };
    const auto followsAutomation = [&] { return object != nullptr && object->hasProperty("followAutomation") && boolean("followAutomation"); };
    auto wide = [&](const char* key) {
        const auto value = object != nullptr ? object->getProperty(key) : juce::var{};
        if (ok && (value.isInt() || value.isInt64())) return static_cast<std::int64_t>(static_cast<juce::int64>(value));
        if (ok) error = commandName + " needs a whole-number \"" + juce::String(key) + "\" argument.";
        ok = false;
        return std::int64_t{};
    };
    // A marker id is a positive whole number that fits 32 bits.
    auto marker = [&](const char* key) {
        const auto value = wide(key);
        if (ok && (value <= 0 || value > static_cast<std::int64_t>(std::numeric_limits<std::uint32_t>::max()))) {
            error = commandName + " needs a positive \"" + juce::String(key) + "\" id that fits 32 bits."; ok = false;
        }
        return ok ? static_cast<std::uint32_t>(value) : std::uint32_t{};
    };
    // An automation lane: "track" and "parameter" (volume, pan, sendA to sendH), a plugin's "instance" (a decimal
    // string, as arguments() writes it) and "parameterId", or a rack macro's "stage", "rack" and "macro" (0 to 7).
    auto automationLane = [&] {
        automation_edit::LaneRef lane;
        // A mixer strip's lane (PARITY-33 part 5): "stage" master, return, bus or channel, its "rack" slot (the channel row), and a "parameter" (volume, pan or mute).
        if (object != nullptr && object->hasProperty("stage") && object->hasProperty("parameter") && !object->hasProperty("macro")) {
            if (ok && (object->hasProperty("track") || object->hasProperty("instance") || object->hasProperty("parameterId") || object->hasProperty("device") || object->hasProperty("param"))) {
                error = commandName + " takes a mixer strip's stage, rack and parameter, not a track, plugin or MIDI effect lane as well."; ok = false; return lane;
            }
            const auto stageText = text("stage"), parameterText = text("parameter");
            const int slot = object->hasProperty("rack") ? integer("rack") : 0;
            if (!ok) return lane;
            const auto parameter = automation_edit::parameterNamed(parameterText);
            if (stageText == "master") lane.mixStage = 0;
            else if (stageText == "return") lane.mixStage = 1;
            else if (stageText == "bus") lane.mixStage = 2;
            else if (stageText == "channel") lane.mixStage = 3;
            else { error = commandName + " needs a \"stage\" of master, return, bus or channel for a mixer lane."; ok = false; return lane; }
            if (!parameter || (*parameter != automation::Parameter::volume && *parameter != automation::Parameter::pan && *parameter != automation::Parameter::mute)) { error = commandName + " needs a mixer lane's \"parameter\" to be volume, pan or mute."; ok = false; return lane; }
            lane.mixIndex = slot; lane.parameter = *parameter;
            return lane;
        }
        if (object != nullptr && (object->hasProperty("device") || object->hasProperty("param"))) {
            if (ok && (object->hasProperty("stage") || object->hasProperty("macro") || object->hasProperty("instance") || object->hasProperty("parameter"))) {
                error = commandName + " takes a MIDI effect's track, device and param, not a macro, plugin or mixer lane as well."; ok = false; return lane;
            }
            lane.track = integer("track"); lane.fxDevice = integer("device"); lane.fxParam = integer("param");
            if (ok && (lane.fxDevice < 1 || lane.fxDevice > 65535 || lane.fxParam < 0 || lane.fxParam >= midifx::paramCount)) {
                error = commandName + " needs \"device\" to be an effect id from 1 and \"param\" to be 0 to " + juce::String(midifx::paramCount - 1) + "."; ok = false;
            }
            return lane;
        }
        if (object != nullptr && (object->hasProperty("stage") || object->hasProperty("rack") || object->hasProperty("macro"))) {
            if (ok && (object->hasProperty("track") || object->hasProperty("parameter") || object->hasProperty("instance") || object->hasProperty("parameterId"))) {
                error = commandName + " takes a macro's stage, rack and macro, not a track or plugin lane as well."; ok = false; return lane;
            }
            const auto stageText = text("stage"); lane.rack = integer("rack"); lane.macro = integer("macro");
            if (!ok) return lane;
            if (const auto stage = detail::stageNamed(stageText)) lane.stage = *stage;
            else { error = commandName + " needs a \"stage\" of track, bus, return or master."; ok = false; }
            if (ok && lane.macro < 0) { error = commandName + " needs \"macro\" to be 0 to 7."; ok = false; }
            return lane;
        }
        const bool plugin = object != nullptr && (object->hasProperty("instance") || object->hasProperty("parameterId"));
        if (plugin) {
            if (ok && (object->hasProperty("track") || object->hasProperty("parameter"))) {
                error = commandName + " takes a track and parameter, or a plugin instance and parameterId, not both."; ok = false; return lane;
            }
            const auto value = text("instance");
            const auto digits = value.toStdString(); std::uint64_t instance{};
            const auto parsed = std::from_chars(digits.data(), digits.data() + digits.size(), instance);
            if (ok && (parsed.ec != std::errc{} || parsed.ptr != digits.data() + digits.size() || instance == 0
                || value != juce::String(static_cast<juce::uint64>(instance)))) {
                error = commandName + " needs a positive canonical decimal-string plugin \"instance\"."; ok = false;
            }
            lane.plugin = {instance, text("parameterId").toStdString()};
            return lane;
        }
        lane.track = integer("track");
        const auto name = text("parameter");
        if (const auto parameter = automation_edit::parameterNamed(name)) lane.parameter = *parameter;
        else if (ok) { error = commandName + " needs \"parameter\" to be volume, pan or sendA to sendH."; ok = false; }
        return lane;
    };
    auto curve = [&] {
        const int value = integer("curve");
        if (ok && (value < 0 || value > 3)) { error = commandName + " needs \"curve\" to be 0 (linear), 1 (hold), 2 (exponential) or 3 (bezier)."; ok = false; }
        return static_cast<automation::Curve>(value);
    };
    // A bezier point's optional "handles": two numbers from 0 to 1 (a straight line when left out). Other curves take none.
    auto handles = [&](automation::Curve chosen) {
        std::pair<float, float> result{automation::defaultHandle1, automation::defaultHandle2};
        if (!ok || object == nullptr || !object->hasProperty("handles")) return result;
        if (chosen != automation::Curve::bezier) { error = commandName + " takes \"handles\" only with a bezier \"curve\" (3)."; ok = false; return result; }
        const auto* list = object->getProperty("handles").getArray();
        const auto number = [](const juce::var& v) { return v.isInt() || v.isInt64() || v.isDouble(); };
        if (list == nullptr || list->size() != 2 || !number((*list)[0]) || !number((*list)[1])
            || !automation::validHandle(static_cast<float>(static_cast<double>((*list)[0])))
            || !automation::validHandle(static_cast<float>(static_cast<double>((*list)[1])))) {
            error = commandName + " needs \"handles\" to be two numbers from 0 to 1."; ok = false; return result;
        }
        return std::pair{static_cast<float>(static_cast<double>((*list)[0])), static_cast<float>(static_cast<double>((*list)[1]))};
    };
    auto pointValue = [&] {
        const double value = number("value");
        if (ok && std::abs(value) > 1.0e6) { error = commandName + " needs a \"value\" the parameter can hold."; ok = false; }
        return static_cast<float>(value);
    };
    // A list of Song clip ids: an array of positive whole numbers that fit 32 bits.
    auto clips = [&](const char* key) {
        timeline::Ids ids;
        const auto value = object != nullptr ? object->getProperty(key) : juce::var{};
        if (ok && !value.isArray()) { error = commandName + " needs a \"" + juce::String(key) + "\" list of clip ids."; ok = false; }
        if (ok) for (const auto& item : *value.getArray()) {
            const bool whole = item.isInt() || item.isInt64();
            const auto v = whole ? static_cast<juce::int64>(item) : juce::int64{};
            if (!whole || v <= 0 || v > static_cast<juce::int64>(std::numeric_limits<std::uint32_t>::max())) {
                error = commandName + " needs \"" + juce::String(key) + "\" to list positive clip ids that fit 32 bits."; ok = false; break;
            }
            ids.push_back(static_cast<std::uint32_t>(v));
        }
        return ids;
    };
    switch (index) {
        case 88: { const auto tick = wide("tick"); const auto name = text("name"); command = AddSongMarker{tick, name, integer("colour")}; break; }
        case 89: { const auto id = marker("marker"); command = MoveSongMarker{id, wide("tick")}; break; }
        case 90: { const auto id = marker("marker"); command = RenameSongMarker{id, text("name")}; break; }
        case 91: { const auto id = marker("marker"); command = ColourSongMarker{id, integer("colour")}; break; }
        case 92: command = RemoveSongMarker{marker("marker")}; break;
        case 93: { const auto start = wide("start"), end = wide("end"); command = SetSongLoop{start, end, boolean("enabled")}; break; }
        case 94: { auto ids = clips("clips"); const auto ticks = wide("ticks"); command = MoveSongClips{std::move(ids), ticks, integer("lanes"), followsAutomation()}; break; }
        case 95: { const auto id = marker("clip"); command = TrimSongClipStart{id, wide("tick"), followsAutomation()}; break; }
        case 96: { const auto id = marker("clip"); command = TrimSongClipEnd{id, wide("tick"), followsAutomation()}; break; }
        case 97: { auto ids = clips("clips"); command = SlipSongClips{std::move(ids), wide("ticks")}; break; }
        case 98: command = DeleteSongClips{clips("clips"), followsAutomation()}; break;
        case 99: { auto ids = clips("clips"); command = SetSongClipsMuted{std::move(ids), boolean("muted")}; break; }
        case 100: { auto ids = clips("clips"); command = SetSongClipGain{std::move(ids), number("gain")}; break; }
        case 101: { auto ids = clips("clips"); const auto in = wide("fadeIn"); command = SetSongClipFades{std::move(ids), in, wide("fadeOut")}; break; }
        case 102: { const auto id = marker("clip"); command = SetSongClipFadeIn{id, wide("ticks")}; break; }
        case 103: { const auto id = marker("clip"); command = SetSongClipFadeOut{id, wide("ticks")}; break; }
        case 104: {
            auto ids = clips("clips"); const auto edge = detail::fadeEdgeNamed(text("edge")); const int curve = integer("curve");
            if (ok && !edge) { ok = false; error = "SetSongClipFadeShape needs an \"edge\" of in, out or crossfade."; }
            if (ok && (curve < 0 || curve >= timeline::fadeCurveCount)) { ok = false; error = "SetSongClipFadeShape needs a \"curve\" from 0 to " + juce::String(timeline::fadeCurveCount - 1) + "."; }
            if (ok) command = SetSongClipFadeShape{std::move(ids), *edge, static_cast<timeline::FadeCurve>(curve)};
            break;
        }
        case 105: command = RemoveSongClipFades{clips("clips")}; break;
        case 106: { const auto left = marker("left"), right = marker("right"); command = CrossfadeSongClips{left, right, wide("ticks")}; break; }
        case 107: command = GroupSongClips{clips("clips")}; break;
        case 108: command = UngroupSongClips{clips("clips")}; break;
        case 109: { auto ids = clips("clips"); command = LoopSongClips{std::move(ids), boolean("looped")}; break; }
        case 110: { auto ids = clips("clips"); command = ReverseSongClips{std::move(ids), boolean("reversed")}; break; }
        case 111: { auto ids = clips("clips"); command = SplitSongClips{std::move(ids), wide("tick")}; break; }
        case 112: command = DuplicateSongClips{clips("clips"), followsAutomation()}; break;
        case 113: { auto ids = clips("clips"); const auto ticks = wide("ticks"); command = CopySongClips{std::move(ids), ticks, integer("lanes"), followsAutomation()}; break; }
        case 114: { const auto start = wide("start"), end = wide("end"); const auto name = text("name"); command = AddSongSection{start, end, name, integer("colour")}; break; }
        case 115: { const auto id = marker("section"); const auto start = wide("start"), end = wide("end"); const auto name = text("name"); command = EditSongSection{id, start, end, name, integer("colour")}; break; }
        case 116: command = RemoveSongSection{marker("section")}; break;
        case 117: case 118: {
            const auto id = index == 118 ? marker("chord") : std::uint32_t{};
            const auto start = wide("start"), end = wide("end"); const int root = integer("root"), quality = integer("quality");
            if (ok && (quality < 0 || quality >= timeline::chordQualityCount)) { ok = false; error = commandName + " needs a \"quality\" from 0 to " + juce::String(timeline::chordQualityCount - 1) + "."; }
            // REQ-43: optional; left out means root position, close voicing and no slash bass.
            ChordShape shape;
            if (object != nullptr && object->hasProperty("inversion")) shape.inversion = integer("inversion");
            if (object != nullptr && object->hasProperty("voicing")) shape.voicing = static_cast<ChordVoicing>(integer("voicing"));
            if (object != nullptr && object->hasProperty("bass")) shape.bass = integer("bass");
            if (ok && !shape.valid()) { ok = false; error = commandName + " needs an \"inversion\" from 0 to 6, a \"voicing\" from 0 to 3 and a \"bass\" from 0 to 11."; }
            if (!ok) break;
            if (index == 117) { AddSongChord add{start, end, root, static_cast<ChordType>(quality)}; add.shape = shape; command = add; }
            else command = EditSongChord{id, start, end, root, static_cast<ChordType>(quality), shape};
            break;
        }
        case 119: command = RemoveSongChord{marker("chord")}; break;
        case 120: command = SetSongLength{integer("bars")}; break;
        case 121: { const auto take = marker("take"); const auto start = wide("start"); command = CompSongTake{take, start, wide("end")}; break; }
        case 122: command = ForgetSongTake{marker("take")}; break;
        case 123: {
            const auto id = marker("clip");
            std::vector<timeline::WarpMarker> markers;
            const auto list = object != nullptr ? object->getProperty("markers") : juce::var{};
            if (ok && !list.isArray()) { error = commandName + " needs a \"markers\" list of {tick, seconds}."; ok = false; }
            if (ok) for (const auto& item : *list.getArray()) {
                const auto* m = item.getDynamicObject();
                const auto tick = m != nullptr ? m->getProperty("tick") : juce::var{};
                const auto seconds = m != nullptr ? m->getProperty("seconds") : juce::var{};
                const bool numeric = seconds.isInt() || seconds.isInt64() || seconds.isDouble();
                if (m == nullptr || m->getProperties().size() != 2 || !(tick.isInt() || tick.isInt64()) || !numeric || !std::isfinite(static_cast<double>(seconds))) {
                    error = commandName + " needs each marker to be {tick: whole number, seconds: finite number}."; ok = false; break;
                }
                markers.push_back({static_cast<std::int64_t>(static_cast<juce::int64>(tick)), static_cast<double>(seconds)});
            }
            std::optional<timeline::WarpMode> mode;
            if (const auto value = object != nullptr ? object->getProperty("mode") : juce::var{}; !value.isVoid()) {
                if (value.isString() && value.toString() == "repitch") mode = timeline::WarpMode::repitch;
                else if (value.isString() && value.toString() == "stretch") mode = timeline::WarpMode::stretch;
                else if (value.isString() && value.toString() == "beats") mode = timeline::WarpMode::beats;
                else if (value.isString() && value.toString() == "texture") mode = timeline::WarpMode::texture;
                else if (value.isString() && value.toString() == "complex") mode = timeline::WarpMode::complex;
                else if (value.isString() && value.toString() == "slices") mode = timeline::WarpMode::slices;
                else if (value.isString() && value.toString() == "cycles") mode = timeline::WarpMode::cycles;
                else if (value.isString() && value.toString() == "pitchPreserving") mode = timeline::WarpMode::pitchPreserving;
                else { error = commandName + " has an invalid warp mode."; ok = false; }
            }
            command = SetSongClipWarp{id, std::move(markers), mode};
            break;
        }
        case 124: { const auto id = marker("clip"); command = AddSongWarpMarker{id, wide("tick")}; break; }
        case 125: { const auto id = marker("clip"); const int index = integer("marker"); command = MoveSongWarpMarker{id, index, wide("tick")}; break; }
        case 126: { const auto id = marker("clip"); command = RemoveSongWarpMarker{id, integer("marker")}; break; }
        case 127: { const auto lane = automationLane(); command = SetAutomationRead{lane, boolean("enabled")}; break; }
        case 128: { const auto lane = automationLane(); const auto tick = wide("tick"); const auto value = pointValue(); const auto chosen = curve(); const auto [h1, h2] = handles(chosen); command = AddAutomationPoint{lane, tick, value, chosen, h1, h2}; break; }
        case 129: {
            const auto lane = automationLane(); const auto from = wide("from"), tick = wide("tick"); const auto value = pointValue();
            const auto chosen = curve(); const auto [h1, h2] = handles(chosen); command = MoveAutomationPoint{lane, from, tick, value, chosen, h1, h2}; break;
        }
        case 130: { const auto lane = automationLane(); command = RemoveAutomationPoint{lane, wide("tick")}; break; }
        case 135: case 138: {
            const int channel = integer("channel");
            std::vector<std::int64_t> bounds;
            const auto value = object != nullptr ? object->getProperty("bounds") : juce::var{};
            if (ok && !value.isArray()) { error = commandName + " needs a \"bounds\" list of frames."; ok = false; }
            if (ok) for (const auto& item : *value.getArray()) {
                if (!(item.isInt() || item.isInt64())) { error = commandName + " needs \"bounds\" to list whole frame numbers."; ok = false; break; }
                bounds.push_back(static_cast<std::int64_t>(static_cast<juce::int64>(item)));
            }
            if (index == 135) command = SliceRackChannel{channel, std::move(bounds)};
            else { const int firstKey = integer("firstKey"); command = SetRackChannelKeySlices{channel, std::move(bounds), firstKey}; }
            break;
        }
        case 131: {
            // "length" may be left out: the clip's own length.
            const int row = integer("row"); const int source = integer("source"); const auto start = wide("start");
            const auto length = object != nullptr && object->hasProperty("length") ? wide("length") : std::int64_t{};
            command = PlaceSongClip{row, source, start, length};
            break;
        }
        case 55: command = AddRackChannel{text("sound")}; break;
        case 56: command = AddRackSynthChannel{integer("preset")}; break;
        case 57: command = RemoveRackChannel{integer("channel")}; break;
        case 58: { const int channel = integer("channel"); command = MoveRackChannel{channel, integer("to")}; break; }
        case 59: command = DuplicateRackChannel{integer("channel")}; break;
        case 60: { const int channel = integer("channel"); command = RenameRackChannel{channel, text("name")}; break; }
        case 61: { const int channel = integer("channel"); command = SetRackChannelVolume{channel, number("volume")}; break; }
        case 62: { const int channel = integer("channel"); command = SetRackChannelPan{channel, number("pan")}; break; }
        case 63: { const int channel = integer("channel"); command = SetRackChannelMute{channel, boolean("muted")}; break; }
        case 64: { const int channel = integer("channel"); command = SetRackChannelSolo{channel, boolean("soloed")}; break; }
        case 65: { const int channel = integer("channel"); command = SetRackChannelOutput{channel, integer("output")}; break; }
        case 66: { const int channel = integer("channel"); command = SetRackChannelChoke{channel, integer("group")}; break; }
        case 67: { const int pattern = integer("pattern"), channel = integer("channel"), step = integer("step"); command = SetRackStep{pattern, channel, step, boolean("on")}; break; }
        case 68: { const int pattern = integer("pattern"), channel = integer("channel"), step = integer("step"); const auto field = text("field"); command = SetRackStepValue{pattern, channel, step, field, integer("value")}; break; }
        case 69: { const int pattern = integer("pattern"), channel = integer("channel"); command = FillRackSteps{pattern, channel, integer("every")}; break; }
        case 70: { const int pattern = integer("pattern"), channel = integer("channel"); command = RotateRackSteps{pattern, channel, integer("distance")}; break; }
        case 71: { const int pattern = integer("pattern"); command = ReverseRackSteps{pattern, integer("channel")}; break; }
        case 72: { const int pattern = integer("pattern"), channel = integer("channel"); command = RepeatRackSteps{pattern, channel, integer("period")}; break; }
        case 73: { const int pattern = integer("pattern"); command = ClearRackSteps{pattern, integer("channel")}; break; }
        case 74: { const int pattern = integer("pattern"); command = SetRackPatternLength{pattern, integer("length")}; break; }
        case 75: command = SetRackSwing{number("amount")}; break;
        case 76: command = CloneRackPattern{integer("pattern")}; break;
        case 77: command = ClearRackPattern{integer("pattern")}; break;
        case 78: { const int pattern = integer("pattern"); command = RenameRackPattern{pattern, text("name")}; break; }
        case 79: command = DeleteRackPattern{integer("pattern")}; break;
        case 80: { const int channel = integer("channel"); command = SetRackChannelSound{channel, text("sound")}; break; }
        case 81: command = SilenceRackChannel{integer("channel")}; break;
        case 82: {
            const int channel = integer("channel"), preset = integer("preset");
            std::optional<Patch> patch;
            if (object != nullptr && object->hasProperty("patch")) {
                const auto loaded = user_synth::fromVar(object->getProperty("patch"));
                if (!loaded || loaded->base != preset) {
                    error = "Invalid Channel Rack user synth patch.";
                    ok = false;
                } else patch = loaded->patch;
            }
            command = SetRackChannelSynth{channel, preset, patch}; break;
        }
        case 83: { const int channel = integer("channel"); const auto description = text("description"); command = SetRackChannelPlugin{channel, description, text("name")}; break; }
        case 47: command = SetTempo{number("bpm")}; break;
        case 48: { const auto tick = wide("tick"); command = SetTempoChange{tick, number("bpm")}; break; }
        case 49: { const auto tick = wide("tick"); command = MoveTempoChange{tick, wide("to")}; break; }
        case 50: command = RemoveTempoChange{wide("tick")}; break;
        case 51: command = ClearTempoChanges{}; break;
        case 52: { const int bar = integer("bar"), top = integer("numerator"); command = SetMeterChange{bar, top, integer("denominator")}; break; }
        case 53: command = RemoveMeterChange{integer("bar")}; break;
        case 54: command = ClearMeterChanges{}; break;
        case 0: command = CreateTrack{}; break;
        case 1: command = DeleteTrack{integer("track")}; break;
        case 2: { const int track = integer("track"); command = MoveTrack{track, integer("to")}; break; }
        case 3: { const int track = integer("track"); command = RenameTrack{track, text("name")}; break; }
        case 4: { const int track = integer("track"); command = ColorTrack{track, integer("colour")}; break; }
        case 5: { const int track = integer("track"); command = SetTrackVolume{track, number("gain")}; break; }
        case 6: { const int track = integer("track"); command = SetTrackPan{track, number("pan")}; break; }
        case 7: { const int track = integer("track"); command = SetTrackMute{track, boolean("muted")}; break; }
        case 8: { const int track = integer("track"); command = SetTrackSolo{track, boolean("soloed")}; break; }
        case 9: {const int t=integer("track"),s=integer("scene");command=CreateClip{t,s};break;}
        case 10: {
            const int track = integer("track"), scene = integer("scene");
            const int toTrack = integer("toTrack"), toScene = integer("toScene");
            const bool linked = object != nullptr && object->hasProperty("linked") && boolean("linked");
            command = DuplicateClip{track, scene, toTrack, toScene, linked}; break;
        }
        case 11: {const int t=integer("track"),s=integer("scene");command=MakeClipUnique{t,s};break;}
        case 18: { const int t = integer("track"), s = integer("scene"); command = PasteClip{t, s}; break; }
        case 19: { const int t = integer("track"), s = integer("scene"); command = PasteLinkedClip{t, s}; break; }
        case 20: { const int t = integer("track"), s = integer("scene"), to = integer("toTrack"), scene = integer("toScene"); command = MoveClip{t, s, to, scene}; break; }
        case 24: command = SetMasterVolume{number("gain")}; break;
        case 136: command = SetLivePreset{integer("preset")}; break;
        case 226: {   // SetLiveUserPatch: factory base plus editable continuous fields
            const int base = integer("base");
            Patch patch = (base >= 0 && base < presetCount) ? presets[static_cast<std::size_t>(base)] : Patch{};
            if (ok && object != nullptr) {
                for (const auto& control : user_synth::controls) {
                    if (!object->hasProperty(control.key)) continue;
                    const auto value = object->getProperty(control.key);
                    if (!value.isDouble() && !value.isInt()) {
                        error = commandName + " needs a number \"" + juce::String(control.key) + "\" argument.";
                        ok = false;
                        break;
                    }
                    patch.*control.field = static_cast<double>(value);
                }
                if (ok && !user_synth::readLevels(args, patch)) { error = commandName + " needs \"addLevels\" as eight numbers from 0 to 1."; ok = false; }
                if (ok && !user_synth::readOperators(args, patch)) { error = commandName + " needs \"fmOperators\" as six rows of seven numbers in range."; ok = false; }
                if (ok && !user_synth::readInts(args, patch)) { error = commandName + " needs whole-number choices (\"material\", \"layerWave\", LFO shapes, mod sources and targets) in range."; ok = false; }
            }
            command = SetLiveUserPatch{base, patch};
            break;
        }
        case 227: { const int track = integer("track"); command = SetTrackNotes{track, text("text")}; break; }
        case 228: { const auto id = marker("marker"); command = SetSongMarkerNote{id, text("note")}; break; }
        case 246: { const auto id = marker("marker"); command = SetSongMarkerLock{id, boolean("locked")}; break; }
        case 247: {   // SetScoringSettings: every setting is given, as the project file writes it
            const auto settings = scoring::Settings::read(args);
            if (!settings) { error = commandName + " takes \"frameRate\", \"startFrame\", \"showTimecode\", \"video\" and \"videoStart\"."; ok = false; break; }
            command = SetScoringSettings{*settings}; break;
        }
        case 230: {
            command = CompTrackPlaylist{integer("track"), integer("playlist"), wide("start"), wide("end")};
            break;
        }
        case 233: {   // SetSyncSource: "internal", "midiClock", "link", "mtc" or "osc"
            const auto source = SyncSettings::sourceFromId(text("source"));
            if (ok && !source) { error = commandName + " takes a source of \"internal\", \"midiClock\", \"link\", \"mtc\" or \"osc\"."; ok = false; }
            SyncSettings settings;
            if (source) settings.source = *source;
            command = SetSyncSource{settings}; break;
        }
        case 238: command = SetRackChannelSoundFontPreset{integer("channel"), integer("preset")}; break;
        case 234: {   // EditSessionPlaylist: "playlist" for all but "add", "name" for "add" and "rename"
            EditSessionPlaylist edit;
            edit.track = integer("track");
            static const juce::StringArray actions{"add", "play", "rename", "remove"};
            const auto action = actions.indexOf(text("action"));
            if (ok && action < 0) { error = commandName + " takes the action \"add\", \"play\", \"rename\" or \"remove\"."; ok = false; }
            edit.kind = static_cast<session_playlist::Kind>(juce::jmax(0, action));
            if (action > 0) edit.playlist = integer("playlist");
            if (action == 0 || action == 2) edit.name = text("name");
            command = std::move(edit);
            break;
        }
        case 232: {   // SetTrackGroove: a track and a groove object (an amount of 0 removes it)
            if (object != nullptr && object->hasProperty("followChords")) {   // REQ-41
                SetTrackGroove follow{integer("track")};
                follow.followChords = boolean("followChords");
                command = follow;
                break;
            }
            if (ok && (object == nullptr || !parseTrackGroove(integer("track"), object->getProperty("groove"), command))) {
                error = commandName + " needs a \"groove\" with 16 cells, percentages from 0 to 100 and a seed.";
                ok = false;
            }
            break;
        }
        case 231: {   // SetTrackUserPatch: a track, a factory base and the editable continuous fields
            const int track = integer("track");
            const int base = integer("base");
            Patch patch = (base >= 0 && base < presetCount) ? presets[static_cast<std::size_t>(base)] : Patch{};
            if (ok && object != nullptr) {
                for (const auto& control : user_synth::controls) {
                    if (!object->hasProperty(control.key)) continue;
                    const auto value = object->getProperty(control.key);
                    if (!value.isDouble() && !value.isInt()) {
                        error = commandName + " needs a number \"" + juce::String(control.key) + "\" argument.";
                        ok = false;
                        break;
                    }
                    patch.*control.field = static_cast<double>(value);
                }
                if (ok && !user_synth::readLevels(args, patch)) { error = commandName + " needs \"addLevels\" as eight numbers from 0 to 1."; ok = false; }
                if (ok && !user_synth::readOperators(args, patch)) { error = commandName + " needs \"fmOperators\" as six rows of seven numbers in range."; ok = false; }
                if (ok && !user_synth::readInts(args, patch)) { error = commandName + " needs whole-number choices (\"material\", \"layerWave\", LFO shapes, mod sources and targets) in range."; ok = false; }
            }
            command = SetTrackUserPatch{track, base, patch};
            break;
        }
        case 229: {
            const auto stageText = text("stage"); const int rack = integer("rack"), slot = integer("slot"); const auto label = text("label");
            if (!ok) break;
            const auto stage = detail::stageNamed(stageText);
            if (!stage) { ok = false; error = commandName + " needs a \"stage\" of track, bus, return or master."; break; }
            command = SetDeviceLabel{*stage, rack, slot, label};
            break;
        }
        case 137: command = SetLaunchQuantization{integer("steps")}; break;
        case 139: { const int step = integer("step"); command = SetStepOn{step, boolean("on")}; break; }
        case 140: { const int step = integer("step"); command = SetStepPitch{step, integer("pitch")}; break; }
        case 141: { const int step = integer("step"); command = SetStepVelocity{step, integer("velocity")}; break; }
        case 155: { const int track = integer("track"); command = SliceClipToDrumPads{track, integer("scene")}; break; }
        case 156: { const auto id = marker("section"); command = MoveSongSection{id, wide("start")}; break; }
        case 157: command = UnfreezeTrack{integer("track")}; break;
        case 182: case 183: case 189: {
            const auto stageText = text("stage"); const int rack = integer("rack");
            if (!ok) break;
            const auto stage = detail::stageNamed(stageText);
            if (!stage) { ok = false; error = commandName + " needs a \"stage\" of track, bus, return or master."; break; }
            if (index == 182) {
                const int variation = object != nullptr && object->hasProperty("variation") ? integer("variation") : -1;
                const auto name = variation == -1 ? text("name") : juce::String{};
                if (ok) command = StoreMacroVariation{*stage, rack, name, variation};
                break;
            }
            const int variation = integer("variation");
            if (index == 189) { const auto name = text("name"); if (ok) command = RenameMacroVariation{*stage, rack, variation, name}; }
            else if (ok) command = RemoveMacroVariation{*stage, rack, variation};
            break;
        }
        case 163: case 164: case 165: case 166: {
            const auto stageText = text("stage"); const int rack = integer("rack"), macro = integer("macro");
            if (!ok) break;
            const auto stage = detail::stageNamed(stageText);
            if (!stage) { ok = false; error = commandName + " needs a \"stage\" of track, bus, return or master."; break; }
            if (index == 163) { const double value = number("value"); if (ok) command = SetRackMacro{*stage, rack, macro, value}; break; }
            if (index == 164) { const auto name = text("name"); if (ok) command = RenameRackMacro{*stage, rack, macro, name}; break; }
            std::uint64_t instance{};
            const auto id = object != nullptr ? object->getProperty("instance") : juce::var{};
            if (!parseInstanceId(id, instance)) { ok = false; error = commandName + " needs an \"instance\" of 16 hex digits."; break; }
            const auto parameter = text("parameter");
            if (index == 166) { if (ok) command = UnmapRackMacro{*stage, rack, macro, instance, parameter}; break; }
            const double from = number("from"), to = number("to");
            if (ok) command = MapRackMacro{*stage, rack, macro, instance, parameter, from, to};
            break;
        }
        case 167: {
            const int channel = integer("channel"); const int zone = integer("zone"); const int low = integer("low"); const int high = integer("high");
            const int root = integer("root");
            // The frames are optional, and come as a pair.
            const bool framed = object != nullptr && (object->hasProperty("start") || object->hasProperty("end"));
            const std::int64_t start = framed ? wide("start") : -1;
            const std::int64_t end = framed ? wide("end") : -1;
            command = SetRackChannelKeyZone{channel, zone, low, high, root, start, end}; break;
        }
        case 168: { const int channel = integer("channel"); command = RemoveRackChannelKeyZone{channel, integer("zone")}; break; }
        case 169: { const auto id = marker("section"); command = CopySongSection{id, wide("start")}; break; }
        case 170: {   // SetPluginPreset: only its factory-preset form has arguments
            const auto stageText = text("stage"); const int rack = integer("rack"), slot = integer("slot"); const auto preset = text("preset");
            if (!ok) break;
            const auto stage = detail::stageNamed(stageText);
            if (!stage) { ok = false; error = commandName + " needs a \"stage\" of track, bus, return or master."; break; }
            command = factory_preset::request(*stage, rack, slot, preset); break;
        }
        case 171: { const auto first = marker("first"); command = SwapSongSections{first, marker("second")}; break; }
        case 190: {   // every setting is optional and defaults to the preset's own
            const int channel = integer("channel");
            const auto optional = [&](const char* name, double fallback) { return object != nullptr && object->hasProperty(name) ? number(name) : fallback; };
            const double tune = optional("tune", 0), decay = optional("decay", 1), punch = optional("punch", 1), noise = optional("noise", 1);
            command = SetRackChannelDrum{channel, tune, decay, punch, noise, optional("tone", 0)}; break;
        }
        case 191: {   // every setting is optional and defaults to the preset's own
            const int channel = integer("channel");
            const auto optional = [&](const char* name, double fallback) { return object != nullptr && object->hasProperty(name) ? number(name) : fallback; };
            const double position = optional("position", 1), brightness = optional("brightness", 0), ring = optional("ring", 1);
            const double stiffness = optional("stiffness", 0), pressure = optional("pressure", 0);
            command = SetRackChannelStrings{channel, position, brightness, ring, stiffness, pressure, optional("speed", 0)}; break;
        }
        case 192: case 193: {   // a track's drum or string settings: every setting is optional and defaults to the preset's own
            const int track = integer("track");
            const auto optional = [&](const char* name, double fallback) { return object != nullptr && object->hasProperty(name) ? number(name) : fallback; };
            if (index == 192) {
                const double tune = optional("tune", 0), decay = optional("decay", 1), punch = optional("punch", 1), noise = optional("noise", 1);
                command = SetTrackDrum{track, tune, decay, punch, noise, optional("tone", 0)};
            } else {
                const double position = optional("position", 1), brightness = optional("brightness", 0), ring = optional("ring", 1);
                const double stiffness = optional("stiffness", 0), pressure = optional("pressure", 0);
                command = SetTrackStrings{track, position, brightness, ring, stiffness, pressure, optional("speed", 0)};
            }
            break;
        }
        case 194: case 195: {   // the live synth's drum or string settings: every setting is optional
            const auto optional = [&](const char* name, double fallback) { return object != nullptr && object->hasProperty(name) ? number(name) : fallback; };
            if (index == 194) {
                const double tune = optional("tune", 0), decay = optional("decay", 1), punch = optional("punch", 1), noise = optional("noise", 1);
                command = SetLiveDrum{tune, decay, punch, noise, optional("tone", 0)};
            } else {
                const double position = optional("position", 1), brightness = optional("brightness", 0), ring = optional("ring", 1);
                const double stiffness = optional("stiffness", 0), pressure = optional("pressure", 0);
                command = SetLiveStrings{position, brightness, ring, stiffness, pressure, optional("speed", 0)};
            }
            break;
        }
        case 197: {
            const int track = integer("track");
            const auto device = text("device"), deviceName = text("deviceName");
            command = SetTrackMidiOutput{track, device, deviceName, integer("channel")};
            break;
        }
        case 198: {
            const int track = integer("track"); const bool clock = boolean("clock"), programChange = boolean("programChange");
            const bool timecode = object != nullptr && object->hasProperty("timecode") && boolean("timecode");
            command = SetTrackMidiOutputOptions{track, clock, programChange, number("offsetMs"), timecode};
            break;
        }
        case 199: {   // P0 WS-5: "mode" is read, write, latch or touch
            const auto lane = automationLane(); const auto name = text("mode");
            std::optional<automation::WriteMode> mode;
            for (int m = 0; m <= 3; ++m) if (name == automation::modeName(static_cast<automation::WriteMode>(m))) mode = static_cast<automation::WriteMode>(m);
            if (ok && !mode) { error = commandName + " needs \"mode\" to be read, write, latch or touch."; ok = false; }
            command = SetAutomationMode{lane, mode.value_or(automation::WriteMode::read)};
            break;
        }
        case 200: {   // P0 WS-3: "target" by name; "track" and "slot" are optional (-1)
            const auto name = text("target");
            const auto kind = controller_map::kindNamed(name);
            if (ok && !kind) { error = commandName + " needs \"target\" to be scene, stopAll, play, stop, volume, pan, mute, solo, send, macro, parameter, clip, crossfader or synth."; ok = false; }
            const int channel = integer("channel"), control = integer("controller");
            const int track = object != nullptr && object->hasProperty("track") ? integer("track") : -1;
            const int slot = object != nullptr && object->hasProperty("slot") ? integer("slot") : -1;
            std::uint64_t instance{};
            if (ok && object != nullptr && object->hasProperty("instance") && !parseInstanceId(object->getProperty("instance"), instance)) {
                error = commandName + " needs an \"instance\" of 16 hex digits."; ok = false;
            }
            const auto parameterId = object != nullptr && object->hasProperty("parameterId") ? text("parameterId").toStdString() : std::string{};
            const auto options = object == nullptr ? std::optional(controller_map::ControlOptions{}) : controller_map::readOptions(*object);
            if (ok && !options) { error = commandName + " has invalid MIDI control options."; ok = false; }
            command = MapController{kind.value_or(controller_map::Kind::scene), track, slot, channel, control, instance,
                                    parameterId, controllerSource(), options.value_or(controller_map::ControlOptions{})};
            break;
        }
        case 201: { const int channel = integer("channel"); const int control = integer("controller"); command = ClearControllerMapping{channel, control, controllerSource()}; break; }
        case 203: { command = SetTrackMidiInput{integer("track"), integer("source"), integer("channel")}; break; }
        case 221: { const auto id = marker("clip"); command = StretchSongClip{id, wide("tick")}; break; }
        case 223: {   // SetSongClipEnvelope: "points" is a list of [tick, value]; target volume|pan|velocity|cc
            SetSongClipEnvelope edit;
            edit.clip = marker("clip");
            const auto target = text("target");
            if (ok && !timeline::envelopeTargetFromName(target.toStdString(), edit.target)) {
                error = commandName + " takes the target \"volume\", \"pan\", \"velocity\" or \"cc\".";
                ok = false;
            }
            const auto value = object != nullptr ? object->getProperty("points") : juce::var{};
            const auto* points = value.getArray();
            bool listed = points != nullptr;
            if (listed)
                for (const auto& item : *points) {
                    const auto* pair = item.getArray();
                    if (pair == nullptr || pair->size() != 2 || !((*pair)[0].isInt() || (*pair)[0].isInt64()) || !((*pair)[1].isDouble() || (*pair)[1].isInt())) { listed = false; break; }
                    edit.points.push_back({static_cast<juce::int64>((*pair)[0]), static_cast<float>(static_cast<double>((*pair)[1]))});
                }
            if (ok && !listed) { error = commandName + " needs \"points\", a list of [tick, value] pairs."; ok = false; }
            if (object != nullptr && object->hasProperty("loop")) edit.loop = wide("loop");
            if (object != nullptr && object->hasProperty("controller")) edit.controller = integer("controller");
            command = std::move(edit);
            break;
        }
        case 222: {   // EditTrackVersion: "version" for all but "add", "name" for "rename"
            EditTrackVersion edit;
            edit.track = integer("track");
            static const juce::StringArray actions{"add", "play", "rename", "remove"};
            const auto action = actions.indexOf(text("action"));
            if (ok && action < 0) { error = commandName + " takes the action \"add\", \"play\", \"rename\" or \"remove\"."; ok = false; }
            edit.action = static_cast<TrackVersionAction>(juce::jmax(0, action));
            if (action > 0) edit.version = integer("version");
            if (edit.action == TrackVersionAction::rename) edit.name = text("name").toStdString();
            command = std::move(edit);
            break;
        }
        case 204: { auto ids = clips("clips"); command = SetSongClipPitch{std::move(ids), integer("semitones"), integer("cents")}; break; }
        case 205: command = FlattenTrack{integer("track")}; break;
        case 206: {
            midifx::ChainSettings chain;
            if (object == nullptr || !object->hasProperty("devices") || !midiFxFromVar(object->getProperty("devices"), chain)) { error = commandName + " needs a valid list of MIDI effect devices."; ok = false; }
            command = SetTrackMidiFx{integer("track"), chain};
            break;
        }
        case 208: command = SplitRackPatternByChannel{integer("pattern")}; break;
        case 213: { const int b = integer("bus"); command = SetBusOutput{b, integer("output")}; break; }
        case 214: command = SetVca{integer("vca"), number("gain"), boolean("muted")}; break;
        case 215: command = SetMemberVca{boolean("bus"), integer("index"), integer("vca")}; break;
        case 243: {
            const auto stageText = text("stage"); const int rack = integer("rack"), op = integer("op"), from = integer("from"), to = integer("to"); const double gain = number("gain");
            const auto stage = ok ? detail::stageNamed(stageText) : std::nullopt;
            if (ok && !stage) { error = commandName + " needs a \"stage\" of track, bus, return or master."; ok = false; }
            if (ok) command = SetPatcher{*stage, rack, op, from, to, gain};
            break;
        }
        case 244: {
            const auto stageText = text("stage"); const int rack = integer("rack"), macro = integer("macro"), division = integer("division");
            const bool on = boolean("on");
            const auto steps = text("steps");
            const double depth = number("depth"), smooth = number("smooth"), phase = number("phase");
            if (!ok) break;
            const auto stage = detail::stageNamed(stageText);
            if (!stage) { ok = false; error = commandName + " needs a \"stage\" of track, bus, return or master."; break; }
            command = SetMacroShaper{*stage, rack, macro, on, steps, division, depth, smooth, phase};
            break;
        }
        case 245: {
            const auto stageText = text("stage"); const int rack = integer("rack"), macro = integer("macro");
            const bool on = boolean("on");
            const auto formula = text("text");
            if (!ok) break;
            const auto stage = detail::stageNamed(stageText);
            if (!stage) { ok = false; error = commandName + " needs a \"stage\" of track, bus, return or master."; break; }
            command = SetMacroFormula{*stage, rack, macro, on, formula};
            break;
        }
        case 242: {
            FileNaming n;
            n.take = text("take"); n.loop = text("loop"); n.render = text("render"); n.exportName = text("export");
            n.stem = text("stem"); n.stemsFolder = text("stemsFolder"); n.takesFolder = text("takesFolder");
            if (!ok) break;
            command = SetFileNaming{n}; break;
        }
        case 240: {
            const auto stageText = text("stage"); const int rack = integer("rack"), macro = integer("macro"), track = integer("track");
            const bool on = boolean("on");
            const double attack = number("attackMs"), decay = number("decayMs"), sustain = number("sustain"), release = number("releaseMs"), depth = number("depth");
            if (!ok) break;
            const auto stage = detail::stageNamed(stageText);
            if (!stage) { ok = false; error = commandName + " needs a \"stage\" of track, bus, return or master."; break; }
            command = SetMacroEnvelope{*stage, rack, macro, on, track, attack, decay, sustain, release, depth};
            break;
        }
        case 219: {
            const auto stageText = text("stage"); const int rack = integer("rack"), macro = integer("macro"), track = integer("track");
            const bool on = boolean("on");
            const double attack = number("attackMs"), release = number("releaseMs"), depth = number("depth"), gain = number("gain");
            const double curve = object != nullptr && object->hasProperty("curve") ? number("curve") : 0.0, threshold = object != nullptr && object->hasProperty("threshold") ? number("threshold") : 0.0;
            if (!ok) break;
            const auto stage = detail::stageNamed(stageText);
            if (!stage) { ok = false; error = commandName + " needs a \"stage\" of track, bus, return or master."; break; }
            command = SetMacroFollower{*stage, rack, macro, on, track, attack, release, depth, gain, curve, threshold};
            break;
        }
        case 218: {
            const auto stageText = text("stage"); const int rack = integer("rack"), macro = integer("macro"), shape = integer("shape"), division = integer("division");
            const bool on = boolean("on"), sync = boolean("sync");
            const double rate = number("rate"), depth = number("depth"), phase = number("phase");
            const bool fast = object != nullptr && object->hasProperty("fast") && boolean("fast");
            if (!ok) break;
            const auto stage = detail::stageNamed(stageText);
            if (!stage) { ok = false; error = commandName + " needs a \"stage\" of track, bus, return or master."; break; }
            command = SetMacroLfo{*stage, rack, macro, on, shape, sync, rate, division, depth, phase, fast};
            break;
        }
        case 217: command = SetSceneTrigger{integer("scene"), number("tempo"), integer("numerator"), integer("denominator")}; break;
        case 216: {
            const int t = integer("track"), s = integer("scene"); const auto name = text("mode");
            const auto mode = launchModeNamed(name.toStdString());
            if (ok && !mode) { error = commandName + " needs a \"mode\" of trigger, gate, toggle or repeat."; ok = false; }
            command = SetClipLaunch{t, s, integer("quantization"), mode.value_or(LaunchMode::trigger), boolean("legato")}; break;
        }
        case 212: {
            SetDrumPadSound sound;
            sound.track = integer("track"); sound.pad = integer("pad"); sound.volume = number("volume"); sound.pan = number("pan"); sound.tune = number("tune");
            sound.reverse = boolean("reverse"); sound.attackMs = number("attackMs"); sound.decayMs = number("decayMs"); sound.sustain = number("sustain");
            sound.releaseMs = number("releaseMs"); sound.filter = integer("filter"); sound.cutoff = number("cutoff"); sound.choke = integer("choke");
            sound.layerOf = integer("layerOf"); sound.velMin = integer("velMin"); sound.velMax = integer("velMax");
            if (ok && object->hasProperty("gate")) sound.gate = boolean("gate");   // format 90: optional, so older scripts still run
            if (ok && object->hasProperty("output")) sound.output = integer("output");   // format 97: optional
            if (ok && object->hasProperty("keepLength")) sound.keepLength = boolean("keepLength");   // format 119: optional
            if (ok && object->hasProperty("stretch")) sound.stretch = number("stretch");
            if (ok && object->hasProperty("send")) {
                const auto* levels = object->getProperty("send").getArray();
                if (levels == nullptr || levels->size() != static_cast<int>(sound.send.size())) { error = commandName + " needs \"send\" to be a list of 8 numbers."; ok = false; }
                for (int k = 0; ok && k < levels->size(); ++k) {
                    const auto& level = (*levels)[k];
                    if (!(level.isInt() || level.isInt64() || level.isDouble()) || !std::isfinite(static_cast<double>(level))) { error = commandName + " needs \"send\" to be a list of 8 numbers."; ok = false; }
                    else sound.send[static_cast<std::size_t>(k)] = static_cast<double>(level);
                }
            }
            if (ok && object->hasProperty("inserts")) {
                sound.inserts = drumPadInsertsFromVar(object->getProperty("inserts"));
                if (!sound.inserts) { error = commandName + " needs three valid insert FX slots."; ok = false; }
            }
            if (ok) command = sound;
            break;
        }
        case 239: {
            const auto stageText = text("stage"); const int rack = integer("rack"), count = integer("count");
            const auto stage = ok ? detail::stageNamed(stageText) : std::nullopt;
            if (ok && !stage) { error = commandName + " needs a \"stage\" of track, bus, return or master."; ok = false; }
            if (ok) command = SetPostFaderInserts{*stage, rack, count};
            break;
        }
        case 209: case 210: case 211: {
            const auto stageText = text("stage"); const int rack = integer("rack");
            const auto stage = ok ? detail::stageNamed(stageText) : std::nullopt;
            if (ok && !stage) { error = commandName + " needs a \"stage\" of track, bus, return or master."; ok = false; }
            if (!ok) break;
            if (index == 209) { const int chains = integer("chains"); const bool on = boolean("selectorOn"); const double selector = number("selector"); const bool midSide = object->hasProperty("midSide") ? boolean("midSide") : false; const bool freqSplit = object->hasProperty("freqSplit") ? boolean("freqSplit") : false; if (ok) command = SetParallelRack{*stage, rack, chains, on, selector, midSide, freqSplit}; }
            else if (index == 210) { const int chain = integer("chain"); const double gain = number("gain"), pan = number("pan"); const bool mute = boolean("mute"); const double crossover = object->hasProperty("crossover") ? number("crossover") : 0.0; if (ok) command = SetParallelChain{*stage, rack, chain, gain, pan, mute, crossover}; }
            else { const int slot = integer("slot"), chain = integer("chain"); if (ok) command = SetEffectChain{*stage, rack, slot, chain}; }
            break;
        }
        case 207: {
            SetRackChannelSampleShape shape{integer("channel"), number("start"), boolean("reverse"), number("fineCents"), boolean("envelope"), number("attackMs"),
                                            number("holdMs"), number("decayMs"), number("sustain"), number("releaseMs"), integer("filter"), number("cutoff")};
            if (ok && object != nullptr && object->hasProperty("loop")) {   // loop points (format 82); scripts without them keep working
                shape.loop = boolean("loop"); shape.pingPong = boolean("pingPong");
                shape.loopStart = number("loopStart"); shape.loopEnd = number("loopEnd"); shape.crossfadeMs = number("crossfadeMs");
            }
            command = shape;
            break;
        }
        case 173: {
            const int channel = integer("channel"); const bool on = boolean("on"); const double position = number("position");
            const double grain = number("grainMs"); const double density = number("density");
            command = SetRackChannelGranular{channel, on, position, grain, density, number("spray")}; break;
        }
        case 180: {
            const int channel = integer("channel"); const bool on = boolean("on"); const double position = number("position");
            const double fundamental = number("fundamental");
            std::vector<double> partials;
            const auto value = object != nullptr ? object->getProperty("partials") : juce::var{};
            if (ok && !value.isArray()) { error = commandName + " needs a \"partials\" list of levels."; ok = false; }
            if (ok) for (const auto& item : *value.getArray()) {
                if (!(item.isInt() || item.isInt64() || item.isDouble())) { error = commandName + " needs \"partials\" to list numbers."; ok = false; break; }
                partials.push_back(static_cast<double>(item));
            }
            command = SetRackChannelResynthesis{channel, on, position, fundamental, std::move(partials)}; break;
        }
        case 174: {
            const int channel = integer("channel");
            std::vector<int> members;
            const auto value = object != nullptr ? object->getProperty("members") : juce::var{};
            if (ok && !value.isArray()) { error = commandName + " needs a \"members\" list of channels."; ok = false; }
            if (ok) for (const auto& item : *value.getArray()) {
                if (!item.isInt()) { error = commandName + " needs \"members\" to list whole channel numbers."; ok = false; break; }
                members.push_back(static_cast<int>(item));
            }
            command = SetRackChannelLayers{channel, std::move(members)}; break;
        }
        case 175: {
            const int track = integer("track"); const auto description = text("description");
            const int low = integer("low"), high = integer("high"); const double gain = number("gain");
            const auto velocity = [&](const char* key, int fallback) { return object != nullptr && object->hasProperty(key) ? integer(key) : fallback; };
            const int velocityLow = velocity("velocityLow", 1), velocityHigh = velocity("velocityHigh", 127);
            const int transpose = velocity("transpose", 0);
            if (ok) command = AddInstrumentLayer{track, PluginState(description, {}), low, high, gain, velocityLow, velocityHigh, transpose};
            break;
        }
        case 176: { const int track = integer("track"); command = RemoveInstrumentLayer{track, integer("layer")}; break; }
        case 177: {
            const int track = integer("track"), layer = integer("layer"), low = integer("low"), high = integer("high"); const double gain = number("gain");
            const auto velocity = [&](const char* key, int fallback) { return object != nullptr && object->hasProperty(key) ? integer(key) : fallback; };
            const int velocityLow = velocity("velocityLow", 1), velocityHigh = velocity("velocityHigh", 127);
            const int transpose = velocity("transpose", 0);
            command = SetInstrumentLayer{track, layer, low, high, gain, velocityLow, velocityHigh, transpose}; break;
        }
        case 178: {
            const int track = integer("track"), layer = integer("layer"); const auto description = text("description");
            if (ok) command = AddLayerEffect{track, layer, PluginState(description, {})};
            break;
        }
        case 179: { const int track = integer("track"), layer = integer("layer"); command = RemoveLayerEffect{track, layer, integer("effect")}; break; }
        case 151: { const int track = integer("track"); command = ClearDrumPad{track, integer("pad")}; break; }
        case 152: { const int track = integer("track"); const int pad = integer("pad"); const int start = integer("start"); command = SetDrumPadSlice{track, pad, start, integer("end")}; break; }
        case 154: {
            const int track = integer("track"); const int pad = integer("pad");
            std::vector<std::int64_t> bounds;
            const auto value = object != nullptr ? object->getProperty("bounds") : juce::var{};
            if (ok && !value.isArray()) { error = commandName + " needs a \"bounds\" list of frames."; ok = false; }
            if (ok) for (const auto& item : *value.getArray()) {
                if (!(item.isInt() || item.isInt64())) { error = commandName + " needs \"bounds\" to list whole frame numbers."; ok = false; break; }
                bounds.push_back(static_cast<std::int64_t>(static_cast<juce::int64>(item)));
            }
            command = SliceDrumPad{track, pad, std::move(bounds)}; break;
        }
        case 149: { const int root = integer("root"); command = SetProjectScale{root, integer("type")}; break; }
        case 188: {
            SetProjectTuning t; t.name = text("name");
            const auto value = object != nullptr ? object->getProperty("cents") : juce::var{};
            if (ok && !value.isArray()) { error = commandName + " needs a \"cents\" list."; ok = false; }
            if (ok) for (const auto& item : *value.getArray()) {
                if (!(item.isInt() || item.isInt64() || item.isDouble()) || !std::isfinite(static_cast<double>(item))) {
                    error = commandName + " needs \"cents\" to list numbers."; ok = false; break;
                }
                t.cents.push_back(static_cast<double>(item));
            }
            if (ok && object != nullptr && object->hasProperty("mapping")) {   // MIDI-09 part 3: same fields as a saved project
                const auto mv = object->getProperty("mapping");
                const auto* m = mv.getDynamicObject();
                const auto* keys = m ? m->getProperty("keys").getArray() : nullptr;
                const auto whole = [](const juce::var& v) { return v.isInt() || v.isInt64(); };
                const auto hz = m ? m->getProperty("referenceHz") : juce::var{};
                if (!m || !keys || !(hz.isDouble() || whole(hz))) { error = commandName + " needs \"mapping\" to be a keyboard mapping."; ok = false; }
                if (ok) {
                    t.mapping.name = m->getProperty("name").toString().toStdString();
                    int* fields[] = {&t.mapping.size, &t.mapping.first, &t.mapping.last, &t.mapping.middle, &t.mapping.reference, &t.mapping.octaveDegree};
                    const char* names[] = {"size", "first", "last", "middle", "reference", "octaveDegree"};
                    for (int i = 0; ok && i < 6; ++i) {
                        const auto v = m->getProperty(names[i]);
                        if (!whole(v)) { error = commandName + " needs mapping \"" + names[i] + "\" to be a whole number."; ok = false; }
                        else *fields[i] = static_cast<int>(v);
                    }
                    t.mapping.referenceHz = static_cast<double>(hz);
                    for (const auto& k : *keys) {
                        if (!ok) break;
                        if (!whole(k) || keys->size() > KeyboardMapping::maxSize) { error = commandName + " needs mapping \"keys\" to list degrees (-1 for none)."; ok = false; }
                        else t.mapping.keys.push_back(static_cast<int>(k));
                    }
                }
            }
            command = std::move(t); break;
        }
        case 196: {   // SetExportSettings: every setting is given; an unknown format name is refused
            const auto name = text("format");
            ExportFileSettings e;
            const auto format = ExportFileSettings::formatFromId(name);
            if (ok && !format) { error = commandName + " takes a format of \"wav\", \"flac\" or \"aiff\"."; ok = false; }
            if (format) e.format = *format;
            e.bitDepth = integer("bitDepth"); e.dither = boolean("dither"); e.sampleRate = integer("sampleRate");
            if (object != nullptr && object->hasProperty("normalize")) e.normalize = boolean("normalize");   // optional: off
            if (object != nullptr && object->hasProperty("loudnessTarget")) e.loudnessTarget = integer("loudnessTarget");   // optional: the peak
            command = SetExportSettings{e}; break;
        }
        case 241: {   // SetMasteringSettings: every setting is given, as the project file writes it
            const auto settings = mastering::Settings::read(args);
            if (!settings) { error = commandName + " takes \"target\", \"customLufs\", \"customTilt\", \"customLow\", \"strength\", \"character\", \"referenceLevel\" and \"reference\"."; ok = false; break; }
            command = SetMasteringSettings{*settings}; break;
        }
        case 220: {   // SetTrackFolders: the whole folder state, as the project file writes it
            auto saved = juce::var(new juce::DynamicObject());
            if (object != nullptr) { saved.getDynamicObject()->setProperty("next", object->getProperty("next")); saved.getDynamicObject()->setProperty("folders", object->getProperty("folders")); }
            TrackFolders folders;
            if (!trackFoldersFromVar(saved, folders)) { error = commandName + " takes \"next\" and a list of \"folders\" (id, name, collapsed, members)."; ok = false; break; }
            command = SetTrackFolders{std::move(folders)}; break;
        }
        case 150: {
            RecordSettings r;
            r.metronome = boolean("metronome"); r.metronomeVolume = static_cast<float>(number("metronomeVolume")); r.countInBars = integer("countInBars");
            r.latencyOffsetMs = integer("latencyOffsetMs"); r.replace = boolean("replace"); r.audioLatencyOffsetMs = integer("audioLatencyOffsetMs"); r.punch = boolean("punch");
            command = SetRecordSettings{r}; break;
        }
        case 147: { const int row = integer("row"); command = NewSongClip{row, wide("start")}; break; }
        case 148: command = MakeSongClipUnique{marker("clip")}; break;
        case 144: { const int track = integer("track"); command = SetTrackArmed{track, boolean("armed")}; break; }
        case 145: { const int track = integer("track"); const int input = integer("input"); const bool stereo = boolean("stereo"); const int record = object != nullptr && object->hasProperty("record") ? integer("record") : -1; command = SetTrackInput{track, input, stereo, record}; break; }
        case 146: { const int track = integer("track"); command = SetTrackMonitor{track, integer("mode")}; break; }
        case 142: { const int track = integer("track"); const int preset = integer("preset"); command = SetTrackSound{track, preset, boolean("drumKit")}; break; }
        case 26: { const int t = integer("track"), r = integer("return"); command = SetTrackSend{t, r, number("level")}; break; }
        case 27: { const int t = integer("track"), r = integer("return"); command = SetTrackSendMode{t, r, boolean("preFader")}; break; }
        case 28: command = CreateReturn{}; break;
        case 29: { const int r = integer("return"); command = RenameReturn{r, text("name")}; break; }
        case 30: command = DeleteReturn{integer("return")}; break;
        case 31: { const int r = integer("return"); command = SetReturnVolume{r, number("gain")}; break; }
        case 32: { const int r = integer("return"); command = SetReturnPan{r, number("pan")}; break; }
        case 33: { const int r = integer("return"); command = SetReturnMute{r, boolean("muted")}; break; }
        case 34: command = CreateBus{}; break;
        case 35: { const int b = integer("bus"); command = RenameBus{b, text("name")}; break; }
        case 36: command = DeleteBus{integer("bus")}; break;
        case 37: { const int b = integer("bus"); command = SetBusVolume{b, number("gain")}; break; }
        case 38: { const int b = integer("bus"); command = SetBusPan{b, number("pan")}; break; }
        case 39: { const int b = integer("bus"); command = SetBusMute{b, boolean("muted")}; break; }
        case 40: { const int b = integer("bus"); command = SetBusSolo{b, boolean("soloed")}; break; }
        case 41: { const int t = integer("track"); command = SetTrackOutput{t, integer("bus")}; break; }
        case 42: {
            const auto stageText = text("stage"); const int rack = integer("rack"), effect = integer("effect");
            const auto fromText = text("from"); const int source = integer("source");
            if (!ok) break;
            const auto stage = detail::stageNamed(stageText); const auto from = detail::keySourceNamed(fromText);
            if (!stage) { ok = false; error = "SetSidechain needs a \"stage\" of track, bus, return or master."; break; }
            if (!from) { ok = false; error = "SetSidechain needs a \"from\" of track, post, bus or return."; break; }
            command = SetSidechain{*stage, rack, effect, *from, source}; break;
        }
        case 43: case 44: case 45: case 46: {
            const auto stageText = text("stage"); const int rack = integer("rack"), slot = integer("slot");
            if (!ok) break;
            const auto stage = detail::stageNamed(stageText);
            if (!stage) { ok = false; error = commandName + " needs a \"stage\" of track, bus, return or master."; break; }
            if (index == 43) { const auto description = text("description"); if (ok) command = InsertDevice{*stage, rack, slot, PluginState(description, {})}; }
            else if (index == 44) command = RemoveDevice{*stage, rack, slot};
            else if (index == 45) { const int to = integer("to"); if (ok) command = MoveDevice{*stage, rack, slot, to}; }
            else { const bool bypassed = boolean("bypassed"); if (ok) command = SetDeviceBypass{*stage, rack, slot, bypassed}; }
            break;
        }
        case 23: { const int t = integer("track"), s = integer("scene"); command = RemoveClipAudio{t,s}; break; }
        case 185: {
            const int t = integer("track"), s = integer("scene"); const auto name = text("action"); const int bars = integer("bars");
            const auto action = followActionNamed(name.toStdString());
            if (ok && !action) { error = commandName + " needs an \"action\" of none, next, previous, first, last, other, stop or again."; ok = false; }
            SetClipFollowAction follow{t, s, action.value_or(FollowAction::none), bars};
            if (ok && object->hasProperty("actionB")) {   // format 94: optional, so older scripts still run
                const auto b = followActionNamed(text("actionB").toStdString());
                if (!b) { error = commandName + " needs an \"actionB\" of none, next, previous, first, last, other, stop or again."; ok = false; }
                else follow.actionB = *b;
            }
            if (ok && object->hasProperty("chance")) follow.chanceA = integer("chance");
            command = follow; break;
        }
        case 184: { const int t = integer("track"), s = integer("scene"); command = SetClipAudioLoop{t, s, boolean("loop")}; break; }
        case 186: { const int pattern = integer("pattern"), channel = integer("channel"); command = SetRackRowLength{pattern, channel, integer("length")}; break; }
        case 187: { const int pattern = integer("pattern"), channel = integer("channel"); command = SetRackRowRate{pattern, channel, integer("rate")}; break; }
        case 21: command = CreateRackPattern{}; break;
        case 22: {
            const int track = integer("track"), scene = integer("scene"); const auto value = text("clip");
            const auto digits = value.toStdString(); std::uint64_t clip{};
            const auto parsed = std::from_chars(digits.data(), digits.data() + digits.size(), clip);
            if (ok && (parsed.ec != std::errc{} || parsed.ptr != digits.data() + digits.size() || !clip
                || value != juce::String(static_cast<juce::uint64>(clip)))) {
                ok = false; error = "AssignRackClip needs a positive canonical decimal-string clip identity.";
            }
            command = AssignRackClip{track, scene, clip}; break;
        }
        case 12: command = CreateScene{}; break;
        case 13: command = DuplicateScene{integer("scene")}; break;
        case 14: { const int s = integer("scene"); command = MoveScene{s, integer("to")}; break; }
        case 15: { const int s = integer("scene"); command = RenameScene{s, text("name")}; break; }
        case 181: {
            const int s = integer("scene"); const auto name = text("action"); const int bars = integer("bars");
            const auto action = followActionNamed(name.toStdString());
            if (ok && !action) { error = commandName + " needs an \"action\" of none, next, previous, first, last, other, stop or again."; ok = false; }
            SetSceneFollowAction follow{s, action.value_or(FollowAction::none), bars};
            if (ok && object->hasProperty("actionB")) {
                const auto b = followActionNamed(text("actionB").toStdString());
                if (!b) { error = commandName + " needs an \"actionB\" of none, next, previous, first, last, other, stop or again."; ok = false; }
                else follow.actionB = *b;
            }
            if (ok && object->hasProperty("chance")) follow.chanceA = integer("chance");
            command = follow; break;
        }
        case 16: command = DeleteScene{integer("scene")}; break;
        case 17: { const int t = integer("track"), s = integer("scene"); command = DeleteClip{t, s}; break; }
    }
    if (!ok) return std::nullopt;
    return command;
}


} // namespace alien::command
