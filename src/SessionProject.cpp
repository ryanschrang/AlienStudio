// SessionProject's larger functions (saving and loading the project JSON, and SessionProjectData's checks),
// moved out of SessionProject.h unchanged so that each file including the header no longer compiles them.
// Built into the app and AlienCore; see ALIEN_SESSION_PROJECT_TESTS in CMakeLists.txt.
#include "SessionProject.h"
#include "ClipGrooveJson.h"
#include "DrumPadFxJson.h"
#include "ControllerMappingJson.h"
#include "UserSynthPatch.h"

namespace alien {

namespace {
}   // namespace

// A saved list of drum pad entries holds one bank (16), all 128 pads, or, in a project from before format 83, eight pads.
static bool drumPadListSizeOk(int size, int version) noexcept { return size == drumBankSize || size == drumPadCount || (size == drumSlicePadCount && version < 83); }

static_assert(automation::midiFxParamsPerDevice == midifx::paramCount, "a MIDI FX lane must reach every device parameter");

namespace {
// Format 65 (P0 WS-5): a bezier automation point's two handles, as "handles": [first, second]. Written only for a
// bezier point; absent means the defaults, which is what every other point has (the lane checks refuse the rest).
void writeHandles(juce::DynamicObject& object, const automation::Point& point) {
    if (point.curve != automation::Curve::bezier) return;
    object.setProperty("handles", juce::Array<juce::var>{static_cast<double>(point.handle1), static_cast<double>(point.handle2)});
}
bool readHandles(const juce::DynamicObject& object, automation::Point& point) {
    if (!object.hasProperty("handles")) return true;
    const auto* list = object.getProperty("handles").getArray();
    const auto number = [](const juce::var& v) { return v.isInt() || v.isInt64() || v.isDouble(); };
    if (list == nullptr || list->size() != 2 || !number((*list)[0]) || !number((*list)[1])) return false;
    point.handle1 = static_cast<float>(static_cast<double>((*list)[0]));
    point.handle2 = static_cast<float>(static_cast<double>((*list)[1]));
    return true;
}
// Format 66 (P0 WS-5): a lane's write mode by name, written only when it is not read.
void writeMode(juce::DynamicObject& object, automation::WriteMode mode) {
    if (mode != automation::WriteMode::read) object.setProperty("mode", juce::String(automation::modeName(mode)));
}
bool readMode(const juce::DynamicObject& object, automation::WriteMode& mode) {
    if (!object.hasProperty("mode")) return true;
    const auto name = object.getProperty("mode");
    if (!name.isString()) return false;
    for (int m = 1; m <= 3; ++m)
        if (name.toString() == automation::modeName(static_cast<automation::WriteMode>(m))) { mode = static_cast<automation::WriteMode>(m); return true; }
    return false;   // "read" is never written, so it is not accepted either
}
} // namespace

void SessionProjectData::resize(int tracks, int scenes) {
    clips.assign(static_cast<std::size_t>(juce::jmax(0, scenes)),
                 std::vector<SessionProjectClip>(static_cast<std::size_t>(juce::jmax(0, tracks))));
    plugins.assign(static_cast<std::size_t>(juce::jmax(0, tracks)), {});
    drumPaths.assign(static_cast<std::size_t>(juce::jmax(0, tracks)), {});
    drumSlices.assign(static_cast<std::size_t>(juce::jmax(0, tracks)), {});
    drumPads.assign(static_cast<std::size_t>(juce::jmax(0, tracks)), initialDrumPads());
    trackSettings.assign(static_cast<std::size_t>(juce::jmax(0, tracks)), TrackSettings{});
    trackNames.assign(static_cast<std::size_t>(juce::jmax(0, tracks)), juce::String{});
    articulations.assign(static_cast<std::size_t>(juce::jmax(0, tracks)), {});
    trackNotes.assign(static_cast<std::size_t>(juce::jmax(0, tracks)), {});
    trackColours.clear();
    for (int t = 0; t < tracks; ++t) trackColours.push_back(t % 256);   // saved as one byte; drawn modulo the palette
    sceneNames.assign(static_cast<std::size_t>(juce::jmax(0, scenes)), juce::String{});
    sceneFollows.assign(static_cast<std::size_t>(juce::jmax(0, scenes)), SceneFollow{});
    sceneTriggers.assign(static_cast<std::size_t>(juce::jmax(0, scenes)), SceneTrigger{});
}

std::vector<TrackBinding> SessionProjectData::trackOwners() const {
    std::vector<TrackBinding> owners;
    for (int t = 0; t < trackCount(); ++t) owners.push_back({TrackRole::session, static_cast<std::uint64_t>(t + 1)});
    for (int c = 0; c < channelRack.channelCount; ++c) owners.push_back({TrackRole::rack, static_cast<std::uint64_t>(c + 1)});
    owners.push_back({TrackRole::master, 1});
    for (std::size_t r = 0; r < returns.size(); ++r) if (returns[r].used) owners.push_back({TrackRole::returnTrack, r + 1});
    for (std::size_t b = 0; b < buses.size(); ++b) if (buses[b].used) owners.push_back({TrackRole::bus, b + 1});
    return owners;
}

bool SessionProjectData::validTrackRegistry() const {
    if (trackCount() < 1 || trackCount() > maxSessionTracks || channelRack.channelCount < 0
        || channelRack.channelCount > rack::maxChannels || !trackRegistry.valid()) return false;
    const auto owners = trackOwners();
    if (owners.size() != trackRegistry.entries().size()) return false;
    for (auto owner : owners) if (!trackRegistry.idFor(owner)) return false;
    return true;
}

bool SessionProjectData::valid() const noexcept {
    if (!trackRegistry.entries().empty() && !validTrackRegistry()) return false;
    if (!trackFolders.valid()) return false;
    {   // PARITY-32 (format 134): at least two playlists per track, exactly one active, parked columns one clip per scene, MIDI or audio (audio: format 163)
        std::map<int, std::pair<int, int>> perTrack;   // total, active
        for (const auto& playlist : sessionPlaylists) {
            if (playlist.track < 0 || playlist.track >= trackCount() || playlist.name.isEmpty() || playlist.name.length() > static_cast<int>(maxSessionPlaylistNameChars)) return false;
            auto& [total, active] = perTrack[playlist.track];
            ++total; active += playlist.active ? 1 : 0;
            if (playlist.active) { if (!playlist.column.empty()) return false; continue; }
            if (static_cast<int>(playlist.column.size()) != sceneCount()) return false;
            for (const auto& clip : playlist.column)
                if (clip.rackClip != 0 || !clip.audioPitch.valid() || (clip.audioFilePath.isEmpty() && (clip.audioLoop || clip.audioPitch.active()))) return false;
        }
        for (const auto& [track, counts] : perTrack)
            if (counts.first < 2 || counts.first > static_cast<int>(maxSessionPlaylistsPerTrack) || counts.second != 1) return false;
    }
    for (const auto& folder : trackFolders.all())
        for (const auto id : folder.members) {
            const auto owner = trackRegistry.resolve(id);
            if (!owner || owner->role != TrackRole::session) return false;   // a folder holds Session tracks only
        }
    const int tracks = trackCount(), scenes = sceneCount();
    if (tracks < 1 || tracks > maxSessionTracks || scenes < 1 || scenes > maxSessionScenes
        || static_cast<int>(trackNames.size()) != tracks || static_cast<int>(trackColours.size()) != tracks
        || static_cast<int>(sceneNames.size()) != scenes || static_cast<int>(sceneFollows.size()) != scenes
        || std::any_of(sceneFollows.begin(), sceneFollows.end(), [](const SceneFollow& f) { return !f.valid(); })
        || static_cast<int>(sceneTriggers.size()) != scenes
        || std::any_of(sceneTriggers.begin(), sceneTriggers.end(), [](const SceneTrigger& t) { return !t.valid(); }))
        return false;
    if (!timeline.valid(tracks, scenes, channelRack.patternCount) || drumPaths.size() != trackSettings.size() || drumSlices.size() != trackSettings.size() || drumPads.size() != trackSettings.size()) return false;
    for (const auto& bank : drumPads) if (!drumBankValid(bank)) return false;
    for (std::size_t t = 0; t < drumSlices.size(); ++t)
        for (int p = 0; p < drumPadCount; ++p)
            if (!drumSlices[t][p].valid() || (!drumSlices[t][p].whole() && drumPaths[t][p].isEmpty())) return false;
    if ((launchQuantizationSteps != 4 && launchQuantizationSteps != 16)
        || selectedTrack < 0 || selectedTrack >= tracks
        || selectedScene < 0 || selectedScene >= scenes
        || bpm < timeline::minTempo || bpm > timeline::maxTempo || synthPreset < 0 || synthPreset >= presetCount || !validMasterGain(masterGain)
        || !validCrossfadePosition(crossfadePosition) || !musicalScale.valid()
        || !recording.valid() || !tuning.valid() || !exportSettings.valid() || !mastering.valid() || !scoring.valid() || !fileNaming.valid() || !sync.valid() || !automationLinks.valid()
        || !controller_map::validTable(controllerMappings, maxSessionScenes, maxReturns)
        || (synthUsesCustom && !user_synth::validLive(synthPreset, synthPatch)))
        return false;
    if (plugins.size() != trackSettings.size() || !masterPlugins.valid() || !masterPlugins.instrument.descriptionXml.isEmpty() || !masterPlugins.layers.empty() || !masterPlugins.midiEffect.empty() || !masterPlugins.padInserts.empty()) return false;
    for (const auto& pluginRack : plugins) if (!pluginRack.valid()) return false;
    for (std::size_t r = 0; r < returns.size(); ++r) {
        const auto& pluginRack = returnPlugins[r];
        if (!returns[r].valid() || !pluginRack.valid() || !pluginRack.instrument.descriptionXml.isEmpty() || !pluginRack.layers.empty() || !pluginRack.midiEffect.empty() || !pluginRack.padInserts.empty()
            || (!returns[r].used && !pluginRack.effects.empty())) return false;
    }
    // Nothing points at a return that does not exist: no send level or pre-fader switch, no send automation.
    for (const auto& track : trackSettings)
        for (std::size_t r = 0; r < returns.size(); ++r)
            if (!returns[r].used && (track.send[r] != 0.0f || track.sendPre[r])) return false;
    for (const auto& lane : timeline.automationLanes)
        if (const int send = automation::sendIndex(lane.parameter); send >= 0 && !returns[static_cast<std::size_t>(send)].used) return false;
    for (const auto& vca : vcas) if (!vca.valid()) return false;
    for (std::size_t b = 0; b < buses.size(); ++b) {
        const auto& pluginRack = busPlugins[b];
        if (!buses[b].valid() || !pluginRack.valid() || !pluginRack.instrument.descriptionXml.isEmpty() || !pluginRack.layers.empty() || !pluginRack.midiEffect.empty() || !pluginRack.padInserts.empty()
            || (!buses[b].used && !pluginRack.effects.empty())) return false;
    }
    // Cells that share a link hold the same content (the file repeats it in each).
    {
        std::vector<std::pair<std::uint64_t, const SessionProjectClip*>> firsts;
        for (const auto& scene : clips) for (const auto& clip : scene) {
            if (clip.link == 0) continue;
            const auto found = std::find_if(firsts.begin(), firsts.end(), [&](const auto& f) { return f.first == clip.link; });
            if (found == firsts.end()) { firsts.push_back({clip.link, &clip}); continue; }
            const PianoRollPattern& a = clip.pattern; const PianoRollPattern& b = found->second->pattern;
            if (clip.audioFilePath != found->second->audioFilePath || a.loopSteps != b.loopSteps || a.controllers != b.controllers || a.ccController != b.ccController || a.velocityEnvelope != b.velocityEnvelope || a.ccEnvelope != b.ccEnvelope || a.notes.size() != b.notes.size()) return false;
            for (std::size_t i = 0; i < a.notes.size(); ++i)
                if (a.notes[i].pitch != b.notes[i].pitch || a.notes[i].startStep != b.notes[i].startStep || a.notes[i].lengthSteps != b.notes[i].lengthSteps
                    || a.notes[i].velocity != b.notes[i].velocity || a.notes[i].probability != b.notes[i].probability || a.notes[i].performance != b.notes[i].performance) return false;
        }
    }
    // A sidechain listens to a track, bus or return that exists, and that is ready before the effect runs.
    const auto keysExist = [&](const PluginRackState& rack, RackStage stage) {
        for (const auto& effect : rack.effects) {
            if (effect.sidechain < 0) continue;
            if (!keyReady(stage, effect.sidechainFrom)) return false;
            const auto i = static_cast<std::size_t>(effect.sidechain);
            switch (effect.sidechainFrom) {
            case KeySource::track: case KeySource::trackPostFader: if (effect.sidechain >= tracks) return false; break;
            case KeySource::bus: if (!buses[i].used) return false; break;
            case KeySource::returnTrack: if (!returns[i].used) return false; break;
            }
        }
        return rack.instrument.sidechain == -1;
    };
    for (const auto& rack : plugins) if (!keysExist(rack, RackStage::track)) return false;
    if (!keysExist(masterPlugins, RackStage::master)) return false;
    for (const auto& rack : returnPlugins) if (!keysExist(rack, RackStage::returnTrack)) return false;
    for (const auto& rack : busPlugins) if (!keysExist(rack, RackStage::bus)) return false;
    // Buses go to the master or to another bus that exists, and never loop; an unused slot goes nowhere (ROADMAP 7.2).
    {
        bus_routing::Outputs wanted = bus_routing::allToMaster();
        bus_routing::Flags used{};
        for (std::size_t b = 0; b < buses.size(); ++b) {
            used[b] = buses[b].used;
            if (!buses[b].used && buses[b].settings.output != -1) return false;
            if (buses[b].used) wanted[b] = buses[b].settings.output;
        }
        const auto routed = bus_routing::plan(wanted, used, {});
        for (std::size_t b = 0; b < wanted.size(); ++b) if (used[b] && routed.output[b] != wanted[b]) return false;
    }
    // A track can only go to a bus that exists.
    for (const auto& track : trackSettings)
        if (track.output >= 0 && (track.output >= maxBuses || !buses[static_cast<std::size_t>(track.output)].used)) return false;
    // Identities are global across tracks, master, returns and buses. Ambiguous IDs
    // must fail validation rather than redirect existing automation.
    std::vector<std::uint64_t> identities;
    auto uniqueRack = [&](const PluginRackState& rack) {
        auto unique = [&](const PluginState& plugin) {
            if (plugin.instanceId == 0) return true;
            if (std::find(identities.begin(), identities.end(), plugin.instanceId) != identities.end()) return false;
            identities.push_back(plugin.instanceId); return true;
        };
        if (!unique(rack.instrument)) return false;
        for (const auto& layer : rack.layers) {
            if (!unique(layer.instrument)) return false;
            for (const auto& effect : layer.effects) if (!unique(effect)) return false;
        }
        for (const auto& effect : rack.effects) if (!unique(effect)) return false;
        for (const auto& pad : rack.padInserts) if (!unique(pad.plugin)) return false;
        return true;
    };
    for (const auto& rack : plugins) if (!uniqueRack(rack)) return false;
    if (!uniqueRack(masterPlugins)) return false;
    for (const auto& rack : returnPlugins) if (!uniqueRack(rack)) return false;
    for (const auto& rack : busPlugins) if (!uniqueRack(rack)) return false;
    if (!channelRack.valid()) return false;
    for (int c = 0; c < channelRack.channelCount; ++c)
        if (channelRack.channels[static_cast<std::size_t>(c)].output >= tracks) return false;
    for (const auto& scene : clips) if (static_cast<int>(scene.size()) != tracks) return false;
    for (std::size_t t=0;t<trackSettings.size();++t) {
        const auto& track=trackSettings[t]; if (!track.valid()) return false;
        if (track.auxInput.source) {
            const auto source = trackRegistry.resolve(track.auxInput.source);
            if (!source || source->role != TrackRole::session || source->key == t + 1
                || source->key == 0 || source->key > trackSettings.size()) return false;
        }
        if (track.frozen()) {
            if (track.freezeScene>=scenes || clips[static_cast<std::size_t>(track.freezeScene)][t].audioFilePath.isEmpty()) return false;
            int cache=0, original=0;
            for(const auto& region:timeline.regions) if(region.row==static_cast<int>(t)) { if(region.source!=track.freezeScene)return false; ++cache; }
            for(const auto& region:timeline.frozenOriginals) original+=region.row==static_cast<int>(t);
            if(cache!=1 || original==0 || timeline.freezeBaseLengthBars==0)return false;
        }
    }
    for(const auto& region:timeline.frozenOriginals) if(!trackSettings[static_cast<std::size_t>(region.row)].frozen())return false;
    for (const int colour : trackColours) if (colour < 0 || colour > 255) return false;
    const auto rackIndex = [&](std::uint64_t id) {
        if (id != 0) for (int p = 0; p < channelRack.patternCount; ++p)
            if (channelRack.clips[static_cast<std::size_t>(p)] == id) return p;
        return -1;
    };
    for (const auto& scene : clips) {
        if (static_cast<int>(scene.size()) != tracks) return false;
        for (const auto& clip : scene) {
            if (!clip.pattern->valid() || !clip.audioPitch.valid()
                || (clip.audioPitch.active() && clip.audioFilePath.isEmpty())) return false;
            if (clip.rackClip != 0) {
                if (rackIndex(clip.rackClip) < 0 || !clip.pattern->empty() || clip.pattern->loopSteps != PianoRollPattern::defaultLoopSteps
                    || clip.audioFilePath.isNotEmpty() || clip.link != 0) return false;
            }
        }
    }
    for (const auto& r : timeline.regions)
        if (r.rackClip != 0 && (!r.isPattern() || rackIndex(r.rackClip) != r.source)) return false;
    for (const auto* list : {&timeline.regions, &timeline.frozenOriginals, &timeline.takes, &timeline.parked})
        for (const auto& r : *list)
            if (r.playsCell() && clips[static_cast<std::size_t>(r.source)][static_cast<std::size_t>(r.row)].rackClip != 0) return false;
    for (const auto* list : {&timeline.frozenOriginals, &timeline.takes, &timeline.parked})
        for (const auto& r : *list) if (r.rackClip != 0) return false;
    for (const auto& [id, clip] : placementClips)
        if (id == 0 || clip.audioFilePath.isNotEmpty() || clip.link != 0 || clip.rackClip != 0 || !clip.pattern->valid()) return false;
    for (const auto* list : {&timeline.regions, &timeline.frozenOriginals, &timeline.takes, &timeline.parked})
        for (const auto& region : *list) if (region.clip != 0 && placementClips.count(region.clip) == 0) return false;
    for (std::size_t i = 0; i < stepPitches.size(); ++i)
        if (stepPitches[i] < 0 || stepPitches[i] > 127
            || stepVelocities[i] < 1 || stepVelocities[i] > 127) return false;
    return true;
}

SessionReturns defaultSessionReturns() {
    SessionReturns returns{};
    for (int r = 0; r < defaultReturns; ++r) returns[static_cast<std::size_t>(r)] = {true, defaultReturnName(r), {}};
    return returns;
}

bool parseNoteExpression(const juce::var& value, NoteExpression& out) {
    const auto* object = value.getDynamicObject();
    if (object == nullptr) return false;
    auto read = [object](const char* name, int low, int high, auto& into) {
        const auto* list = object->getProperty(name).getArray();
        if (list == nullptr || list->size() != NoteExpression::points) return false;
        for (int k = 0; k < NoteExpression::points; ++k) {
            const auto& item = (*list)[k];
            if (!item.isInt()) return false;
            const int v = static_cast<int>(item);
            if (v < low || v > high) return false;
            into[static_cast<std::size_t>(k)] = static_cast<std::remove_reference_t<decltype(into[0])>>(v);
        }
        return true;
    };
    NoteExpression e;
    if (!read("bendCents", -NoteExpression::maxBendCents, NoteExpression::maxBendCents, e.bendCents)
        || !read("pressure", 0, 127, e.pressure) || !read("slide", 0, 127, e.slide)) return false;
    const auto* positions = object->getProperty("curvePositions").getArray();
    if (positions != nullptr) {
        const auto* bends = object->getProperty("curveBendCents").getArray();
        const auto* pressures = object->getProperty("curvePressure").getArray();
        const auto* slides = object->getProperty("curveSlide").getArray();
        if (positions->size() < 2 || positions->size() > NoteExpression::maxCurvePoints || bends == nullptr
            || pressures == nullptr || slides == nullptr || bends->size() != positions->size()
            || pressures->size() != positions->size() || slides->size() != positions->size()) return false;
        e.curveCount = static_cast<std::uint16_t>(positions->size());
        for (int k = 0; k < e.curveCount; ++k) {
            const auto p = static_cast<int>((*positions)[k]), b = static_cast<int>((*bends)[k]);
            const auto pr = static_cast<int>((*pressures)[k]), sl = static_cast<int>((*slides)[k]);
            if (!(*positions)[k].isInt() || !(*bends)[k].isInt() || !(*pressures)[k].isInt() || !(*slides)[k].isInt()
                || p < 0 || p > 65535 || b < -NoteExpression::maxBendCents || b > NoteExpression::maxBendCents
                || pr < 0 || pr > 127 || sl < 0 || sl > 127) return false;
            e.curve[static_cast<std::size_t>(k)] = {static_cast<std::uint16_t>(p), static_cast<std::int16_t>(b),
                static_cast<std::uint8_t>(pr), static_cast<std::uint8_t>(sl)};
        }
    }
    if (!e.valid()) return false;
    e.present = true;
    out = e;
    return true;
}

juce::var projectClipToVar(const SessionProjectClip& clip) {
    auto clipValue = juce::var(new juce::DynamicObject());
    auto* clipObject = clipValue.getDynamicObject();
    if (clip.rackClip != 0) clipObject->setProperty("rackClip", instanceIdString(clip.rackClip));
    const PianoRollPattern& pattern = clip.pattern;
    clipObject->setProperty("loopSteps", pattern.loopSteps);
    if (!(pattern.groove == ClipGroove{})) clipObject->setProperty("groove", clipGrooveToVar(pattern.groove));   // PARITY-29 part 2 (format 106): the clip's live groove
    for (const auto& [name, envelope] : {std::pair{"midiVelocityEnvelope", &pattern.velocityEnvelope},
                                        std::pair{"midiCcEnvelope", &pattern.ccEnvelope}}) {
        if (envelope->points.empty()) continue;
        auto encoded = juce::var(new juce::DynamicObject());
        juce::Array<juce::var> points;
        for (const auto& point : envelope->points)
            points.add(juce::Array<juce::var>{static_cast<int>(point.tick), static_cast<double>(point.value)});
        encoded.getDynamicObject()->setProperty("points", points);
        if (envelope->repeat != 0) encoded.getDynamicObject()->setProperty("repeat", static_cast<int>(envelope->repeat));
        if (envelope == &pattern.ccEnvelope && pattern.ccController != 1)
            encoded.getDynamicObject()->setProperty("controller", pattern.ccController);   // format 140
        clipObject->setProperty(name, encoded);
    }
    if (!pattern.controllers.empty()) {
        juce::Array<juce::var> points;
        for (auto point : pattern.controllers) {
            juce::Array<juce::var> data{point.tick, point.controller, point.value};
            points.add(juce::var(data));
        }
        clipObject->setProperty("controllers", juce::var(points));
    }
    clipObject->setProperty("audioFilePath", clip.audioFilePath);
    if (clip.audioLoop) clipObject->setProperty("audioLoop", true);   // format 49
    if (clip.audioPitch.active()) {
        clipObject->setProperty("audioTranspose", clip.audioPitch.semitones);
        clipObject->setProperty("audioDetune", clip.audioPitch.cents);
    }
    if (!clip.follow.isDefault()) {   // format 50
        auto follow = juce::var(new juce::DynamicObject());
        follow.getDynamicObject()->setProperty("action", followActionName(clip.follow.action));
        follow.getDynamicObject()->setProperty("bars", clip.follow.bars);
        if (clip.follow.hasDual()) {   // format 94
            follow.getDynamicObject()->setProperty("actionB", followActionName(clip.follow.actionB));
            follow.getDynamicObject()->setProperty("chance", clip.follow.chanceA);
        }
        clipObject->setProperty("follow", follow);
    }
    if (!clip.launch.isDefault()) {   // format 93
        auto launch = juce::var(new juce::DynamicObject());
        launch.getDynamicObject()->setProperty("quantization", clip.launch.quantization);
        launch.getDynamicObject()->setProperty("mode", launchModeName(clip.launch.mode));
        launch.getDynamicObject()->setProperty("legato", clip.launch.legato);
        clipObject->setProperty("launch", launch);
    }
    if (clip.link != 0) clipObject->setProperty("link", instanceIdString(clip.link));

    juce::Array<juce::var> notes;
    for (std::size_t i = 0; i < pattern.notes.size(); ++i) {
        const auto& note = pattern.notes[i];
        auto noteValue = juce::var(new juce::DynamicObject());
        auto* noteObject = noteValue.getDynamicObject();
        noteObject->setProperty("pitch", note.pitch);
        noteObject->setProperty("startTicks", PianoRollPattern::toTicks(note.startStep));
        noteObject->setProperty("lengthTicks", PianoRollPattern::toTicks(note.lengthSteps));
        noteObject->setProperty("velocity", static_cast<double>(note.velocity));
        noteObject->setProperty("probability", static_cast<double>(note.probability));
        if (note.performance.channel != 0) noteObject->setProperty("colourChannel", note.performance.channel);
        if (note.performance.velocityDeviation != 0) noteObject->setProperty("velocityDeviation", note.performance.velocityDeviation);
        if (note.performance.portamento) noteObject->setProperty("portamento", true);
        if (note.performance.keySwitch >= 0) noteObject->setProperty("keySwitch", note.performance.keySwitch);
        if (note.expression.present) {   // format 56 (MIDI-08 part 2)
            auto expression = juce::var(new juce::DynamicObject());
            juce::Array<juce::var> bend, pressure, slide;
            for (int k = 0; k < NoteExpression::points; ++k) {
                const auto i = static_cast<std::size_t>(k);
                bend.add(static_cast<int>(note.expression.bendCents[i]));
                pressure.add(static_cast<int>(note.expression.pressure[i]));
                slide.add(static_cast<int>(note.expression.slide[i]));
            }
            expression.getDynamicObject()->setProperty("bendCents", juce::var(bend));
            expression.getDynamicObject()->setProperty("pressure", juce::var(pressure));
            expression.getDynamicObject()->setProperty("slide", juce::var(slide));
            if (note.expression.curveCount != 0) {
                juce::Array<juce::var> positions, bends, pressures, slides;
                for (std::size_t k = 0; k < note.expression.curveCount; ++k) {
                    const auto& p = note.expression.curve[k];
                    positions.add(static_cast<int>(p.position)); bends.add(static_cast<int>(p.bendCents));
                    pressures.add(static_cast<int>(p.pressure)); slides.add(static_cast<int>(p.slide));
                }
                expression.getDynamicObject()->setProperty("curvePositions", juce::var(positions));
                expression.getDynamicObject()->setProperty("curveBendCents", juce::var(bends));
                expression.getDynamicObject()->setProperty("curvePressure", juce::var(pressures));
                expression.getDynamicObject()->setProperty("curveSlide", juce::var(slides));
            }
            noteObject->setProperty("expression", expression);
        }
        notes.add(noteValue);
    }
    clipObject->setProperty("notes", juce::var(notes));
    return clipValue;
}

juce::var trackRegistryToVar(const TrackRegistry& registry) {
    auto result = juce::var(new juce::DynamicObject());
    result.getDynamicObject()->setProperty("next", juce::String(library::toHex(registry.nextId())));
    juce::Array<juce::var> entries;
    for (const auto& entry : registry.entries()) {
        auto v = juce::var(new juce::DynamicObject()); auto* o = v.getDynamicObject();
        o->setProperty("id", trackIdText(entry.id)); o->setProperty("role", static_cast<int>(entry.binding.role));
        o->setProperty("slot", static_cast<int>(entry.binding.key - 1)); entries.add(v);
    }
    result.getDynamicObject()->setProperty("entries", juce::var(entries));
    return result;
}

bool trackRegistryFromVar(const juce::var& value, TrackRegistry& registry) {
    const auto* object = value.getDynamicObject();
    if (!object) return false;
    const auto nextValue = object->getProperty("next");
    if (!nextValue.isString()) return false;
    const auto next = library::parseId<TrackKind>(nextValue.toString().toStdString());
    const auto itemsValue = object->getProperty("entries"); const auto* items = itemsValue.getArray();
    if (!next || !items || items->size() > maxSessionTracks + rack::maxChannels + maxReturns + maxBuses + 1) return false;
    std::vector<TrackEntry> entries;
    for (const auto& item : *items) {
        const auto* o = item.getDynamicObject(); if (!o) return false;
        const auto idValue = o->getProperty("id"), role = o->getProperty("role"), slot = o->getProperty("slot");
        if (!idValue.isString() || !role.isInt() || !slot.isInt() || static_cast<int>(role) < 0
            || static_cast<int>(role) > static_cast<int>(TrackRole::bus) || static_cast<int>(slot) < 0
            // a Session track's slot goes to the track limit (LIVE-04); returns, buses, rack and master are far fewer
            || static_cast<int>(slot) >= (static_cast<TrackRole>(static_cast<int>(role)) == TrackRole::session ? maxSessionTracks : rack::maxChannels)) return false;
        const auto id = library::parseId<TrackKind>(idValue.toString().toStdString());
        if (!id) return false;
        entries.push_back({TrackId{id->value}, {static_cast<TrackRole>(static_cast<int>(role)), static_cast<std::uint64_t>(static_cast<int>(slot) + 1)}});
    }
    return registry.restore(std::move(entries), next->value);
}

juce::var trackFoldersToVar(const TrackFolders& folders) {
    juce::Array<juce::var> items;
    for (const auto& folder : folders.all()) {
        auto v = juce::var(new juce::DynamicObject()); auto* o = v.getDynamicObject();
        o->setProperty("id", static_cast<int>(folder.id));
        o->setProperty("name", juce::String(folder.name));
        o->setProperty("collapsed", folder.collapsed);
        if (folder.linkParameters) o->setProperty("linkParameters", true);
        juce::Array<juce::var> members;
        for (const auto id : folder.members) members.add(trackIdText(id));
        o->setProperty("members", juce::var(members));
        items.add(v);
    }
    auto result = juce::var(new juce::DynamicObject());
    result.getDynamicObject()->setProperty("next", static_cast<int>(folders.nextFolderId()));
    result.getDynamicObject()->setProperty("folders", juce::var(items));
    return result;
}

bool trackFoldersFromVar(const juce::var& value, TrackFolders& folders) {
    const auto* object = value.getDynamicObject();
    if (!object) return false;
    const auto next = object->getProperty("next");
    const auto itemsValue = object->getProperty("folders"); const auto* items = itemsValue.getArray();
    if (!next.isInt() || static_cast<int>(next) < 1 || !items || items->size() > static_cast<int>(maxTrackFolders)) return false;
    std::vector<TrackFolder> saved;
    for (const auto& item : *items) {
        const auto* o = item.getDynamicObject(); if (!o) return false;
        const auto id = o->getProperty("id"), name = o->getProperty("name"), collapsed = o->getProperty("collapsed");
        const auto membersValue = o->getProperty("members"); const auto* members = membersValue.getArray();
        if (!id.isInt() || static_cast<int>(id) < 1 || !name.isString() || !collapsed.isBool() || !members) return false;
        TrackFolder folder{static_cast<std::uint32_t>(static_cast<int>(id)), name.toString().toStdString(), static_cast<bool>(collapsed), {}};
        for (const auto& m : *members) {
            if (!m.isString()) return false;
            const auto parsed = library::parseId<TrackKind>(m.toString().toStdString());
            if (!parsed) return false;
            folder.members.push_back(TrackId{parsed->value});
        }
        const auto link = o->getProperty("linkParameters");
        if (!link.isVoid() && !link.isBool()) return false;
        folder.linkParameters = static_cast<bool>(link);
        saved.push_back(std::move(folder));
    }
    return folders.restore(std::move(saved), static_cast<std::uint32_t>(static_cast<int>(next)));
}

bool sameTrackReferences(const juce::var& a, const juce::var& b) {
    if (const auto* object = a.getDynamicObject()) {
        const auto* other = b.getDynamicObject();
        if (!other || object->getProperties().size() != other->getProperties().size()) return false;
        for (const auto& property : object->getProperties())
            if (!other->hasProperty(property.name) || !sameTrackReferences(property.value, other->getProperty(property.name))) return false;
        return true;
    }
    if (const auto* array = a.getArray()) {
        const auto* other = b.getArray(); if (!other || array->size() != other->size()) return false;
        for (int i = 0; i < array->size(); ++i) if (!sameTrackReferences((*array)[i], (*other)[i])) return false;
        return true;
    }
    return a.equalsWithSameType(b);
}

juce::var trackReferencesToVar(const SessionProjectData& p) {
    auto result = juce::var(new juce::DynamicObject()); auto* o = result.getDynamicObject();
    const auto target = [&](TrackRole role, int slot) { return trackIdText(p.trackRegistry.idFor({role, static_cast<std::uint64_t>(slot + 1)})); };
    const auto master = target(TrackRole::master, 0);
    juce::Array<juce::var> outputs, rackOutputs;
    for (const auto& track : p.trackSettings) {
        if (isHardwareTrackOutput(track.output)) outputs.add("hardware:" + juce::String(-track.output + 1));
        else outputs.add(track.output < 0 ? master : target(TrackRole::bus, track.output));
    }
    for (int c = 0; c < p.channelRack.channelCount; ++c) {
        const int output = p.channelRack.channels[static_cast<std::size_t>(c)].output;
        rackOutputs.add(output < 0 ? master : target(TrackRole::session, output));
    }
    o->setProperty("outputs", juce::var(outputs)); o->setProperty("rackOutputs", juce::var(rackOutputs));
    const auto regions = [&](const auto& list) {
        juce::Array<juce::var> refs;
        for (const auto& r : list) refs.add(r.isPattern() ? juce::String{} : target(TrackRole::session, r.row));
        return juce::var(refs);
    };
    o->setProperty("regions", regions(p.timeline.regions)); o->setProperty("originals", regions(p.timeline.frozenOriginals)); o->setProperty("takes", regions(p.timeline.takes));
    juce::Array<juce::var> automation;
    for (const auto& lane : p.timeline.automationLanes) {
        juce::Array<juce::var> refs; refs.add(target(TrackRole::session, lane.track));
        const int send = automation::sendIndex(lane.parameter); refs.add(send < 0 ? juce::String{} : target(TrackRole::returnTrack, send));
        automation.add(juce::var(refs));
    }
    o->setProperty("automation", juce::var(automation));
    juce::Array<juce::var> keys;
    const auto addKeys = [&](const PluginRackState& rack) {
        juce::Array<juce::var> refs;
        for (const auto& effect : rack.effects) {
            const auto role = effect.sidechainFrom == KeySource::bus ? TrackRole::bus
                : effect.sidechainFrom == KeySource::returnTrack ? TrackRole::returnTrack : TrackRole::session;
            refs.add(effect.sidechain < 0 ? juce::String{} : target(role, effect.sidechain));
        }
        keys.add(juce::var(refs));
    };
    for (const auto& rack : p.plugins) addKeys(rack);
    addKeys(p.masterPlugins);
    for (const auto& rack : p.returnPlugins) addKeys(rack);
    for (const auto& rack : p.busPlugins) addKeys(rack);
    o->setProperty("sidechains", juce::var(keys));
    return result;
}

// MIDI-05: a track's saved groove. Out of line so the large parser keeps a small stack frame.
// REQ-43: only non-default shape values are written. Also the chords a following track was written against (REQ-41).
static juce::var songChordsToVar(const std::vector<timeline::SongChord>& list) {
    juce::Array<juce::var> chords;
    for (const auto& c : list) {
        auto value = juce::var(new juce::DynamicObject()); auto* o = value.getDynamicObject();
        o->setProperty("start", static_cast<int>(c.start)); o->setProperty("end", static_cast<int>(c.end));
        o->setProperty("root", c.root); o->setProperty("quality", static_cast<int>(c.quality));
        if (c.shape.inversion != 0) o->setProperty("inversion", c.shape.inversion);
        if (c.shape.voicing != ChordVoicing::close) o->setProperty("voicing", static_cast<int>(c.shape.voicing));
        if (c.shape.bass >= 0) o->setProperty("bass", c.shape.bass);
        chords.add(value);
    }
    return chords;
}

static bool readSongChords(const juce::var& value, std::vector<timeline::SongChord>& out, juce::String& error) {
    const auto* chords = value.getArray();
    if (!chords || chords->size() > static_cast<int>(timeline::maxChords)) { error = "Invalid Song chord track."; return false; }
    for (const auto& item : *chords) {
        const auto* c = item.getDynamicObject();
        if (!c || !c->getProperty("start").isInt() || !c->getProperty("end").isInt()
            || !c->getProperty("root").isInt() || !c->getProperty("quality").isInt()) {
            error = "Invalid Song chord fields."; return false;
        }
        ChordShape shape;
        bool badField = false;   // our own flag: the caller's `error` may still hold an earlier refusal
        const auto optional = [&](const char* name, int fallback) {
            const auto field = c->getProperty(name);
            if (field.isVoid()) return fallback;
            if (!field.isInt()) { badField = true; return fallback; }
            return static_cast<int>(field);
        };
        shape.inversion = optional("inversion", 0);
        shape.voicing = static_cast<ChordVoicing>(optional("voicing", 0));
        shape.bass = optional("bass", -1);
        if (badField) { error = "Invalid Song chord fields."; return false; }
        out.push_back({timeline::newId(), static_cast<int>(c->getProperty("start")), static_cast<int>(c->getProperty("end")),
            static_cast<int>(c->getProperty("root")), static_cast<ChordType>(static_cast<int>(c->getProperty("quality"))), shape});
    }
    return true;
}

static bool readTrackGroove(const juce::var& value, TrackSettings& track) {
    ClipGroove groove;
    if (!clipGrooveFromVar(value, groove)) return false;
    track.assignGroove(groove);
    return true;
}

juce::String serializeSessionProject(const SessionProjectData& source) {
    if (!source.valid()) return {};
    auto project = source;
    if (project.trackRegistry.entries().empty() && !project.trackRegistry.synchronize(project.trackOwners())) return {};

    auto root = juce::var(new juce::DynamicObject());
    auto* rootObject = root.getDynamicObject();
    rootObject->setProperty("format", "AlienStudioSession");
    rootObject->setProperty("version", sessionProjectFormatVersion);
    rootObject->setProperty("trackRegistry", trackRegistryToVar(project.trackRegistry));
    rootObject->setProperty("trackReferences", trackReferencesToVar(project));
    if (!project.trackFolders.empty()) rootObject->setProperty("trackFolders", trackFoldersToVar(project.trackFolders));   // format 108
    if (!project.sessionPlaylists.empty()) {   // format 134: Session playlists
        juce::Array<juce::var> playlists;
        for (const auto& playlist : project.sessionPlaylists) {
            auto value = juce::var(new juce::DynamicObject());
            auto* object = value.getDynamicObject();
            object->setProperty("track", playlist.track); object->setProperty("name", playlist.name); object->setProperty("active", playlist.active);
            if (!playlist.active) {
                juce::Array<juce::var> column;
                for (const auto& clip : playlist.column) column.add(projectClipToVar(clip));
                object->setProperty("column", juce::var(column));
            }
            playlists.add(value);
        }
        rootObject->setProperty("sessionPlaylists", juce::var(playlists));
    }
    rootObject->setProperty("launchQuantizationSteps", project.launchQuantizationSteps);
    rootObject->setProperty("legacyRackSceneLaunch", project.legacyRackSceneLaunch);
    rootObject->setProperty("selectedTrack", project.selectedTrack);
    rootObject->setProperty("selectedScene", project.selectedScene);
    // A whole tempo stays a whole number in the file, as before format 109.
    rootObject->setProperty("bpm", project.bpm == std::floor(project.bpm) ? juce::var(static_cast<int>(project.bpm)) : juce::var(project.bpm));
    auto* musicalScale = new juce::DynamicObject();
    musicalScale->setProperty("defined", project.musicalScale.defined);
    musicalScale->setProperty("root", project.musicalScale.rootPitchClass);
    musicalScale->setProperty("type", static_cast<int>(project.musicalScale.type));
    rootObject->setProperty("musicalScale", juce::var(musicalScale));
    if (!project.tuning.standard()) {   // MIDI-09 (format 54)
        auto* tuning = new juce::DynamicObject();
        tuning->setProperty("name", juce::String::fromUTF8(project.tuning.name.c_str(), static_cast<int>(project.tuning.name.size())));
        juce::Array<juce::var> cents;
        for (const double c : project.tuning.cents) cents.add(c);
        tuning->setProperty("cents", cents);
        if (const auto& m = project.tuning.mapping; !m.isDefault()) {   // MIDI-09 part 3 (format 55)
            auto* mapping = new juce::DynamicObject();
            mapping->setProperty("name", juce::String::fromUTF8(m.name.c_str(), static_cast<int>(m.name.size())));
            mapping->setProperty("size", m.size); mapping->setProperty("first", m.first); mapping->setProperty("last", m.last);
            mapping->setProperty("middle", m.middle); mapping->setProperty("reference", m.reference);
            mapping->setProperty("referenceHz", m.referenceHz); mapping->setProperty("octaveDegree", m.octaveDegree);
            juce::Array<juce::var> keys;
            for (const int k : m.keys) keys.add(k);
            mapping->setProperty("keys", keys);
            tuning->setProperty("mapping", juce::var(mapping));
        }
        rootObject->setProperty("tuning", juce::var(tuning));
    }
    if (!project.exportSettings.isDefault()) {   // P0-04 (format 61)
        const auto& e = project.exportSettings;
        auto* settings = new juce::DynamicObject();
        settings->setProperty("format", juce::String(e.formatId())); settings->setProperty("bitDepth", e.bitDepth);
        settings->setProperty("dither", e.dither); settings->setProperty("sampleRate", e.sampleRate);
        if (e.normalize) settings->setProperty("normalize", true);   // format 64
        if (e.loudnessTarget != 0) settings->setProperty("loudnessTarget", e.loudnessTarget);   // T2-03 (format 142)
        rootObject->setProperty("export", juce::var(settings));
    }
    if (!project.scoring.isDefault()) {   // PARITY-43 (format 159)
        auto* settings = new juce::DynamicObject();
        project.scoring.write(*settings);
        rootObject->setProperty("scoring", juce::var(settings));
    }
    if (!project.playerParts.empty()) {   // PLAYER-01 (format 160)
        juce::Array<juce::var> parts;
        for (const auto& p : project.playerParts) {
            auto* o = new juce::DynamicObject();
            const auto& s = p.settings;
            o->setProperty("player", static_cast<int>(s.player)); o->setProperty("style", static_cast<int>(s.style));
            o->setProperty("busyness", s.busyness); o->setProperty("loudness", s.loudness); o->setProperty("swing", s.swing);
            o->setProperty("fillEvery", s.fillEvery); o->setProperty("take", static_cast<juce::int64>(s.take));
            o->setProperty("from", static_cast<juce::int64>(p.from)); o->setProperty("to", static_cast<juce::int64>(p.to));
            if (p.follow) o->setProperty("follow", trackIdText(*p.follow));
            juce::Array<juce::var> clips;
            for (const auto id : p.clips) clips.add(static_cast<juce::int64>(id));
            o->setProperty("clips", clips);
            parts.add(juce::var(o));
        }
        rootObject->setProperty("playerParts", parts);
    }
    if (!project.mastering.isDefault()) {   // T2-03 (format 141)
        auto* settings = new juce::DynamicObject();
        project.mastering.write(*settings);
        rootObject->setProperty("mastering", juce::var(settings));
    }
    if (!project.fileNaming.isDefault()) {   // REQ-24 (format 143)
        const auto& n = project.fileNaming;
        auto* naming = new juce::DynamicObject();
        naming->setProperty("take", n.take); naming->setProperty("loop", n.loop); naming->setProperty("render", n.render);
        naming->setProperty("export", n.exportName); naming->setProperty("stem", n.stem);
        naming->setProperty("stemsFolder", n.stemsFolder); naming->setProperty("takesFolder", n.takesFolder);
        rootObject->setProperty("fileNaming", juce::var(naming));
    }
    if (!project.sync.isDefault()) rootObject->setProperty("sync", juce::String(project.sync.sourceId()));   // P0 WS-2 (format 132)
    if (!project.automationLinks.empty()) {   // T1-07 (format 135)
        auto links = juce::var(new juce::DynamicObject()); auto* o = links.getDynamicObject();
        juce::Array<juce::var> clips, stamps;
        for (const auto& clip : project.automationLinks.pool) clips.add(automation_clips::toVar(clip));
        for (const auto& s : project.automationLinks.stamps) {
            auto value = juce::var(new juce::DynamicObject()); auto* v = value.getDynamicObject();
            v->setProperty("clip", juce::String::fromUTF8(s.clip.c_str()));
            if (s.onPlugin()) { v->setProperty("instance", instanceIdString(s.instance)); v->setProperty("parameterId", juce::String::fromUTF8(s.parameterId.c_str())); }
            else { v->setProperty("track", trackIdText(TrackId{s.track})); v->setProperty("parameter", static_cast<int>(s.parameter)); }
            v->setProperty("start", static_cast<juce::int64>(s.start)); v->setProperty("span", static_cast<juce::int64>(s.span));
            v->setProperty("repeats", s.repeats); v->setProperty("low", static_cast<double>(s.low)); v->setProperty("high", static_cast<double>(s.high));
            stamps.add(value);
        }
        o->setProperty("clips", clips); o->setProperty("stamps", stamps);
        rootObject->setProperty("automationLinks", links);
    }
    if (!project.controllerMappings.empty()) {   // P0-03 (format 67)
        juce::Array<juce::var> mappings;
        for (const auto& m : project.controllerMappings) {
            auto* o = new juce::DynamicObject();
            o->setProperty("channel", m.channel); o->setProperty("controller", m.controller);
            o->setProperty("target", juce::String(controller_map::kindName(m.target.kind)));
            if (m.source != controller_map::Source::cc) o->setProperty("source", juce::String(controller_map::sourceName(m.source)));   // format 73
            if (m.target.track != 0) o->setProperty("track", trackIdText(TrackId{m.target.track}));
            if (m.target.slot >= 0) o->setProperty("slot", m.target.slot);
            if (m.target.instance != 0) o->setProperty("instance", instanceIdString(m.target.instance));   // format 69
            if (!m.target.parameterId.empty()) o->setProperty("parameterId", juce::String::fromUTF8(m.target.parameterId.c_str()));
            controller_map::writeOptions(*o, m.options);
            mappings.add(juce::var(o));
        }
        rootObject->setProperty("controllerMappings", juce::var(mappings));
    }
    rootObject->setProperty("synthPreset", project.synthPreset);
    if (project.synthUsesCustom) rootObject->setProperty("synthPatch", user_synth::toVar(project.synthPreset, project.synthPatch)); // format 119
    if (!project.synthDrum.isDefault()) rootObject->setProperty("synthDrum", rack::detail::drumToVar(project.synthDrum));   // format 60
    if (!project.synthStrings.isDefault()) rootObject->setProperty("synthStrings", rack::detail::stringsToVar(project.synthStrings));
    rootObject->setProperty("masterGain", project.masterGain);
    if (project.crossfadePosition != 0.0f) rootObject->setProperty("crossfadePosition", project.crossfadePosition); // format 101
    {
        auto recordingVar = juce::var(new juce::DynamicObject());
        auto* recordingObject = recordingVar.getDynamicObject();
        recordingObject->setProperty("metronome", project.recording.metronome);
        recordingObject->setProperty("metronomeVolume", project.recording.metronomeVolume);
        recordingObject->setProperty("countInBars", project.recording.countInBars);
        recordingObject->setProperty("latencyOffsetMs", project.recording.latencyOffsetMs);
        recordingObject->setProperty("replace", project.recording.replace);
        recordingObject->setProperty("audioLatencyOffsetMs", project.recording.audioLatencyOffsetMs);
        recordingObject->setProperty("punch", project.recording.punch);
        rootObject->setProperty("recording", recordingVar);
    }
    rootObject->setProperty("channelRack", rack::rackToVar(project.channelRack, true));
    {   // REQ-29: only channels with something on a macro are written.
        juce::Array<juce::var> list;
        for (const auto& [lane, state] : project.channelRacks) {
            if (std::none_of(state.macros.begin(), state.macros.end(), [](const RackMacro& m) { return !m.isDefault(); }) && state.macroVariations.empty()) continue;
            auto* entry = new juce::DynamicObject();
            entry->setProperty("lane", instanceIdString(lane)); entry->setProperty("rack", rackToVar(state));
            list.add(juce::var(entry));
        }
        if (!list.isEmpty()) rootObject->setProperty("channelMacros", list);
    }
    juce::Array<juce::var> pluginRacks;
    for (const auto& pluginRack : project.plugins) pluginRacks.add(rackToVar(pluginRack));
    rootObject->setProperty("plugins", juce::var(pluginRacks));
    rootObject->setProperty("masterPlugins", rackToVar(project.masterPlugins));
    juce::Array<juce::var> returns;   // only the slots in use, each with its slot number
    for (std::size_t r = 0; r < project.returns.size(); ++r) {
        const auto& ret = project.returns[r];
        if (!ret.used) continue;
        auto value = juce::var(new juce::DynamicObject());
        auto* object = value.getDynamicObject();
        object->setProperty("slot", static_cast<int>(r));
        object->setProperty("name", ret.name);
        object->setProperty("gain", ret.settings.gain);
        object->setProperty("pan", ret.settings.pan);
        object->setProperty("mute", ret.settings.mute);
        object->setProperty("plugins", rackToVar(project.returnPlugins[r]));
        returns.add(value);
    }
    rootObject->setProperty("returns", juce::var(returns));
    juce::Array<juce::var> buses;   // only the slots in use, each with its slot number
    for (std::size_t b = 0; b < project.buses.size(); ++b) {
        const auto& bus = project.buses[b];
        if (!bus.used) continue;
        auto value = juce::var(new juce::DynamicObject());
        auto* object = value.getDynamicObject();
        object->setProperty("slot", static_cast<int>(b));
        object->setProperty("name", bus.name);
        object->setProperty("gain", bus.settings.gain);
        object->setProperty("pan", bus.settings.pan);
        object->setProperty("mute", bus.settings.mute);
        object->setProperty("solo", bus.settings.solo);
        object->setProperty("output", bus.settings.output);   // format 86: the master (-1) or another bus slot
        if (bus.settings.vca >= 0) object->setProperty("vca", bus.settings.vca);   // format 88
        object->setProperty("plugins", rackToVar(project.busPlugins[b]));
        buses.add(value);
    }
    rootObject->setProperty("buses", juce::var(buses));
    {   // Format 88: the VCA faders, always all of them, by number.
        juce::Array<juce::var> vcaValues;
        for (const auto& vca : project.vcas) {
            auto value = juce::var(new juce::DynamicObject());
            value.getDynamicObject()->setProperty("gain", vca.gain);
            value.getDynamicObject()->setProperty("mute", vca.mute);
            vcaValues.add(value);
        }
        rootObject->setProperty("vcas", juce::var(vcaValues));
    }
    juce::Array<juce::var> settings;
    for (std::size_t t = 0; t < project.trackSettings.size(); ++t) {
        const auto& track = project.trackSettings[t];
        auto value = juce::var(new juce::DynamicObject());
        auto* object = value.getDynamicObject();
        object->setProperty("preset", track.preset);
        if (track.usesCustomPatch) object->setProperty("userPatch", user_synth::toVar(track.preset, track.customPatch));   // format 125
        if (track.groove) object->setProperty("groove", clipGrooveToVar(*track.groove));   // MIDI-05 (format 131)
        if (track.follow) object->setProperty("followChords", songChordsToVar(*track.follow));   // REQ-41 (format 165)
        object->setProperty("instrument", track.instrument);
        object->setProperty("gain", track.gain);
        object->setProperty("pan", track.pan);
        if (track.stereoWidth != 1.0f) object->setProperty("stereoWidth", track.stereoWidth);
        if (track.invertPolarity) object->setProperty("invertPolarity", true);
        if (track.splitPan != SplitPanSettings{}) {
            const juce::var split(new juce::DynamicObject());
            auto* splitObject = split.getDynamicObject();
            splitObject->setProperty("left", track.splitPan.left);
            splitObject->setProperty("right", track.splitPan.right);
            splitObject->setProperty("enabled", track.splitPan.enabled);
            object->setProperty("splitPan", split);
        }
        if (track.delayMs != 0.0f) object->setProperty("delayMs", track.delayMs);   // format 150 (PARITY-26)
        if (track.crossfade != CrossfadeSide::off) object->setProperty("crossfade", juce::String(crossfadeSideName(track.crossfade))); // format 101
        object->setProperty("mute", track.mute);
        object->setProperty("solo", track.solo);
        object->setProperty("freezeScene",track.freezeScene);
        object->setProperty("armed", track.armed); object->setProperty("input", track.input);
        object->setProperty("stereoInput", track.stereoInput); object->setProperty("monitor", track.monitor);
        if (track.recordMode != TrackRecordMode::automatic) object->setProperty("recordMode", static_cast<int>(track.recordMode));
        object->setProperty("midiInputSource", track.midiInputSource);
        object->setProperty("midiInputChannel", track.midiInputChannel);
        if (track.auxInput.source) {
            object->setProperty("auxSource", trackIdText(track.auxInput.source));
            object->setProperty("auxBus", track.auxInput.bus);
        }
        object->setProperty("output", track.output);
        if (track.vca >= 0) object->setProperty("vca", track.vca);   // format 88
        // Drum and string settings (format 59), written only when they differ from the default.
        if (!track.drum.isDefault()) object->setProperty("drum", rack::detail::drumToVar(track.drum));
        if (!track.strings.isDefault()) object->setProperty("strings", rack::detail::stringsToVar(track.strings));
        if (track.midiOut.valid()) {
            auto midiOut = juce::var(new juce::DynamicObject());
            auto* midi = midiOut.getDynamicObject();
            midi->setProperty("device", track.midiOut.deviceIdentifier);
            midi->setProperty("deviceName", track.midiOut.deviceName);
            midi->setProperty("channel", track.midiOut.channel);
            midi->setProperty("clock", track.midiOut.sendClock);
            midi->setProperty("programChange", track.midiOut.sendProgramChange);
            midi->setProperty("offsetMs", track.midiOut.offsetMs);
            if (track.midiOut.sendTimecode) midi->setProperty("timecode", true);   // format 144
            object->setProperty("midiOut", midiOut);
        }
        if (track.midiFx.count > 0) object->setProperty("midiFx", midiFxToVar(track.midiFx));   // format 78
        juce::Array<juce::var> sends;   // [level, pre-fader] for each return
        for (std::size_t r = 0; r < track.send.size(); ++r) {
            juce::Array<juce::var> send;
            send.add(track.send[r]); send.add(track.sendPre[r]);
            sends.add(juce::var(send));
        }
        object->setProperty("sends", juce::var(sends));
        object->setProperty("name", project.trackNames[t]);
        object->setProperty("colour", project.trackColours[t]);
        if (t < project.trackNotes.size() && project.trackNotes[t].isNotEmpty()) object->setProperty("notes", project.trackNotes[t]);   // format 121
        if (t < project.articulations.size() && !project.articulations[t].empty()) {
            juce::Array<juce::var> list;
            for (const auto& a : project.articulations[t]) {
                auto* entry = new juce::DynamicObject();
                entry->setProperty("name", a.name); entry->setProperty("key", a.key);
                list.add(juce::var(entry));
            }
            object->setProperty("articulations", juce::var(list));
        }
        settings.add(value);
    }
    rootObject->setProperty("trackSettings", juce::var(settings));
    juce::Array<juce::var> sceneNames;
    for (const auto& name : project.sceneNames) sceneNames.add(name);
    rootObject->setProperty("sceneNames", juce::var(sceneNames));
    // Scene follow actions (format 47; A/B split format 102), written only when a scene has one.
    if (std::any_of(project.sceneFollows.begin(), project.sceneFollows.end(), [](const SceneFollow& f) { return !f.isDefault(); })) {
        juce::Array<juce::var> follows;
        for (const auto& f : project.sceneFollows) {
            auto entry = juce::var(new juce::DynamicObject());
            entry.getDynamicObject()->setProperty("action", followActionName(f.action));
            entry.getDynamicObject()->setProperty("bars", f.bars);
            if (f.hasDual()) {   // format 102
                entry.getDynamicObject()->setProperty("actionB", followActionName(f.actionB));
                entry.getDynamicObject()->setProperty("chance", f.chanceA);
            }
            follows.add(entry);
        }
        rootObject->setProperty("sceneFollows", juce::var(follows));
    }
    // Scene tempo and time-signature triggers (format 96), written only when a scene has one.
    if (std::any_of(project.sceneTriggers.begin(), project.sceneTriggers.end(), [](const SceneTrigger& t) { return !t.isDefault(); })) {
        juce::Array<juce::var> triggers;
        for (const auto& t : project.sceneTriggers) {
            auto entry = juce::var(new juce::DynamicObject());
            const bool whole = t.tempo == std::floor(t.tempo);   // a whole tempo stays an integer
            entry.getDynamicObject()->setProperty("tempo", whole ? juce::var(static_cast<int>(t.tempo)) : juce::var(t.tempo));
            entry.getDynamicObject()->setProperty("numerator", t.numerator);
            entry.getDynamicObject()->setProperty("denominator", t.denominator);
            triggers.add(entry);
        }
        rootObject->setProperty("sceneTriggers", juce::var(triggers));
    }
    // Format 91: a kit has 128 pads. The saved lists have 16 entries unless a pad past the first bank is in use anywhere.
    std::size_t padsWritten = static_cast<std::size_t>(drumBankSize);
    for (std::size_t t = 0; t < project.drumPaths.size() && padsWritten < static_cast<std::size_t>(drumPadCount); ++t)
        for (std::size_t p = static_cast<std::size_t>(drumBankSize); p < static_cast<std::size_t>(drumPadCount); ++p)
            if (project.drumPaths[t][p].isNotEmpty() || !project.drumSlices[t][p].whole() || project.drumPads[t][p] != DrumPadSettings::initial(static_cast<int>(p))) padsWritten = static_cast<std::size_t>(drumPadCount);
    juce::Array<juce::var> kits;
    for (const auto& kit : project.drumPaths) {
        juce::Array<juce::var> pads;
        for (std::size_t p = 0; p < padsWritten; ++p) pads.add(kit[p]);
        kits.add(juce::var(pads));
    }
    rootObject->setProperty("drumPaths", juce::var(kits));
    juce::Array<juce::var> sliceKits;
    for (const auto& kit : project.drumSlices) {
        juce::Array<juce::var> pads;
        for (std::size_t p = 0; p < padsWritten; ++p) pads.add(juce::var(juce::Array<juce::var>{kit[p].start, kit[p].end}));
        sliceKits.add(juce::var(pads));
    }
    rootObject->setProperty("drumSlices", juce::var(sliceKits));
    {   // format 83: each pad's own sound, written only when some pad differs from the initial kit
        const auto initial = initialDrumPads();
        bool any = false;
        for (const auto& bank : project.drumPads) any = any || bank != initial;
        if (any) {
            juce::Array<juce::var> banks;
            for (const auto& bank : project.drumPads) {
                juce::Array<juce::var> pads;
                for (std::size_t p = 0; p < padsWritten; ++p) {
                    const auto& s = bank[p];
                    auto pad = juce::var(new juce::DynamicObject()); auto* o = pad.getDynamicObject();
                    o->setProperty("volume", static_cast<double>(s.volume)); o->setProperty("pan", static_cast<double>(s.pan));
                    o->setProperty("tune", static_cast<double>(s.tune)); o->setProperty("reverse", s.reverse);
                    o->setProperty("attackMs", static_cast<double>(s.attackMs)); o->setProperty("decayMs", static_cast<double>(s.decayMs));
                    o->setProperty("sustain", static_cast<double>(s.sustain)); o->setProperty("releaseMs", static_cast<double>(s.releaseMs));
                    o->setProperty("filter", s.filter); o->setProperty("cutoff", static_cast<double>(s.cutoff)); o->setProperty("choke", s.choke);
                    if (s.layered()) { o->setProperty("layerOf", s.layerOf); o->setProperty("velMin", s.velMin); o->setProperty("velMax", s.velMax); }   // format 84
                    if (s.gate) o->setProperty("gate", true);   // format 90
                    if (s.keepLength) o->setProperty("keepLength", true);   // format 120
                    if (s.stretch != 1.0f) o->setProperty("stretch", s.stretch);
                    if (s.output != 0) o->setProperty("output", s.output);   // format 97
                    if (s.sends()) { juce::Array<juce::var> sends; for (const float level : s.send) sends.add(static_cast<double>(level)); o->setProperty("send", juce::var(sends)); }
                    if (s.hasInserts()) o->setProperty("inserts", drumPadInsertsToVar(s.inserts));
                    pads.add(pad);
                }
                banks.add(juce::var(pads));
            }
            rootObject->setProperty("drumPads", juce::var(banks));
        }
    }
    juce::Array<juce::var> steps;
    for (const auto enabled : project.stepPattern) steps.add(enabled);
    rootObject->setProperty("stepPattern", juce::var(steps));
    juce::Array<juce::var> pitches;
    juce::Array<juce::var> velocities;
    for (std::size_t i = 0; i < project.stepPitches.size(); ++i) {
        pitches.add(project.stepPitches[i]);
        velocities.add(project.stepVelocities[i]);
    }
    rootObject->setProperty("stepPitches", juce::var(pitches));
    rootObject->setProperty("stepVelocities", juce::var(velocities));

    {
        auto timelineValue = juce::var(new juce::DynamicObject());
        auto* timelineObject = timelineValue.getDynamicObject();
        timelineObject->setProperty("freezeBaseLengthBars",project.timeline.freezeBaseLengthBars);
        timelineObject->setProperty("lengthBars", project.timeline.lengthBars);
        timelineObject->setProperty("loopEnabled", project.timeline.loopEnabled);
        timelineObject->setProperty("loopStart", static_cast<int>(project.timeline.loopStart));
        timelineObject->setProperty("loopEnd", static_cast<int>(project.timeline.loopEnd));
        // Groups are saved as small numbers (1, 2, ...), not the in-memory ids, which differ every run.
        std::vector<std::uint32_t> groups;
        juce::Array<juce::var> regions;
        auto savedRegions = project.timeline.regions;
        savedRegions.insert(savedRegions.end(), project.timeline.takes.begin(), project.timeline.takes.end());
        savedRegions.insert(savedRegions.end(),project.timeline.frozenOriginals.begin(),project.timeline.frozenOriginals.end());
        const auto parkedFrom = savedRegions.size();
        savedRegions.insert(savedRegions.end(), project.timeline.parked.begin(), project.timeline.parked.end());
        for (std::size_t savedIndex = 0; savedIndex < savedRegions.size(); ++savedIndex) {
            const auto& r = savedRegions[savedIndex];
            auto value = juce::var(new juce::DynamicObject());
            auto* object = value.getDynamicObject();
            int group = 0;
            if (r.group != 0) {
                auto it = std::find(groups.begin(), groups.end(), r.group);
                if (it == groups.end()) { groups.push_back(r.group); it = groups.end() - 1; }
                group = static_cast<int>(it - groups.begin()) + 1;
            }
            object->setProperty("row", timeline::savedRow(r.row)); object->setProperty("source", r.source);
            if (r.isPattern()) object->setProperty("lane", timeline::savedLane(r.row));
            object->setProperty("start", static_cast<int>(r.start)); object->setProperty("length", static_cast<int>(r.length));
            object->setProperty("offset", static_cast<int>(r.offset)); object->setProperty("audioOffset", r.audioOffset);
            if (!r.warp.empty()) {
                juce::Array<juce::var> markers;
                for (const auto& m : r.warp) { auto v = juce::var(new juce::DynamicObject()); v.getDynamicObject()->setProperty("tick", static_cast<int>(m.tick)); v.getDynamicObject()->setProperty("seconds", m.seconds); markers.add(v); }
                object->setProperty("warp", markers);
                if (r.warpMode == timeline::WarpMode::repitch) object->setProperty("warpMode", "repitch");
                else if (r.warpMode == timeline::WarpMode::stretch) object->setProperty("warpMode", "stretch");   // format 128
                else if (r.warpMode == timeline::WarpMode::beats) object->setProperty("warpMode", "beats");   // format 151
                else if (r.warpMode == timeline::WarpMode::texture) object->setProperty("warpMode", "texture");
                else if (r.warpMode == timeline::WarpMode::complex) object->setProperty("warpMode", "complex");   // format 166
                else if (r.warpMode == timeline::WarpMode::slices) object->setProperty("warpMode", "slices");   // format 168
                else if (r.warpMode == timeline::WarpMode::cycles) object->setProperty("warpMode", "cycles");
            }
            if (r.transpose != 0) object->setProperty("transpose", r.transpose);
            if (r.detune != 0) object->setProperty("detune", r.detune);
            object->setProperty("gain", r.gain); object->setProperty("fadeIn", static_cast<int>(r.fadeIn));
            object->setProperty("fadeOut", static_cast<int>(r.fadeOut)); object->setProperty("loopSource", r.loopSource);
            object->setProperty("reversed", r.reversed); object->setProperty("crossfade", static_cast<int>(r.crossfade));
            object->setProperty("muted", r.muted); object->setProperty("group", group);
            if (r.clip != 0) object->setProperty("clip", instanceIdString(r.clip));
            // Fade shapes other than the default (straight fades, an equal-power crossfade), from format 27.
            if (r.fadeInCurve != timeline::FadeCurve::linear) object->setProperty("fadeInCurve", timeline::fadeCurveKey(r.fadeInCurve));
            if (r.fadeOutCurve != timeline::FadeCurve::linear) object->setProperty("fadeOutCurve", timeline::fadeCurveKey(r.fadeOutCurve));
            if (r.crossfadeCurve != timeline::FadeCurve::equalPower) object->setProperty("crossfadeCurve", timeline::fadeCurveKey(r.crossfadeCurve));
            for (const auto& [key, envelope] : {std::pair{"volumeEnvelope", &r.volumeEnvelope}, std::pair{"panEnvelope", &r.panEnvelope},
                                                 std::pair{"velocityEnvelope", &r.velocityEnvelope}, std::pair{"ccEnvelope", &r.ccEnvelope}}) {   // 111 / 124
                if (envelope->empty()) continue;
                juce::Array<juce::var> points;
                for (const auto& p : *envelope) points.add(juce::Array<juce::var>{static_cast<int>(p.tick), static_cast<double>(p.value)});
                object->setProperty(key, points);
            }
            if (r.volumeLoop > 0) object->setProperty("volumeLoop", static_cast<int>(r.volumeLoop));   // format 113
            if (r.panLoop > 0) object->setProperty("panLoop", static_cast<int>(r.panLoop));
            if (r.velocityLoop > 0) object->setProperty("velocityLoop", static_cast<int>(r.velocityLoop));   // format 124
            if (r.ccLoop > 0) object->setProperty("ccLoop", static_cast<int>(r.ccLoop));
            if (r.ccController != 1 && !r.ccEnvelope.empty()) object->setProperty("ccController", r.ccController);   // format 140
            if (r.isPattern()) object->setProperty("rackClip", instanceIdString(r.rackClip != 0 ? r.rackClip : rack::savedClipId(project.channelRack, r.source)));
            if (savedIndex >= parkedFrom) {   // format 110: which saved track version, counted from 1
                const auto& all = project.timeline.versions;
                const auto owner = std::find_if(all.begin(), all.end(), [&](const timeline::TrackVersion& v) { return v.id == r.version; });
                object->setProperty("version", static_cast<int>(owner - all.begin()) + 1);
            }
            else if (savedIndex >= project.timeline.regions.size()+project.timeline.takes.size()) object->setProperty("frozenOriginal",true);
            else if (savedIndex >= project.timeline.regions.size()) object->setProperty("take", true);
            regions.add(value);
        }
        timelineObject->setProperty("regions", juce::var(regions));
        if (!project.timeline.versions.empty()) {   // format 123: track playlists (format 110 wrote "versions")
            juce::Array<juce::var> playlists;
            for (const auto& v : project.timeline.versions) {
                auto value = juce::var(new juce::DynamicObject()); auto* object = value.getDynamicObject();
                object->setProperty("row", v.row); object->setProperty("name", juce::String::fromUTF8(v.name.c_str()));
                object->setProperty("active", v.active);
                playlists.add(value);
            }
            timelineObject->setProperty("playlists", juce::var(playlists));
        }
        juce::Array<juce::var> automationValues;
        for (const auto& lane : project.timeline.automationLanes) {
            auto value = juce::var(new juce::DynamicObject()); auto* object = value.getDynamicObject();
            object->setProperty("track", lane.track); object->setProperty("parameter", static_cast<int>(lane.parameter));
            object->setProperty("enabled", lane.enabled); writeMode(*object, lane.mode);
            juce::Array<juce::var> points;
            for (const auto& point : lane.points) {
                auto p = juce::var(new juce::DynamicObject()); auto* o = p.getDynamicObject();
                o->setProperty("tick", static_cast<int>(point.tick)); o->setProperty("value", point.value);
                o->setProperty("curve", static_cast<int>(point.curve)); writeHandles(*o, point); points.add(p);
            }
            object->setProperty("points", juce::var(points)); automationValues.add(value);
        }
        timelineObject->setProperty("automation", juce::var(automationValues));
        juce::Array<juce::var> parameters;
        for (const auto& lane : project.timeline.parameterLanes) {
            auto value = juce::var(new juce::DynamicObject()); auto* o = value.getDynamicObject();
            o->setProperty("instance", instanceIdString(lane.target.instance));
            o->setProperty("parameterId", juce::String::fromUTF8(lane.target.parameterId.c_str()));
            o->setProperty("enabled", lane.enabled); writeMode(*o, lane.mode);
            juce::Array<juce::var> points;
            for (const auto& point : lane.points) {
                auto p = juce::var(new juce::DynamicObject()); auto* object = p.getDynamicObject();
                object->setProperty("tick", static_cast<int>(point.tick)); object->setProperty("value", point.value);
                object->setProperty("curve", static_cast<int>(point.curve)); writeHandles(*object, point); points.add(p);
            }
            o->setProperty("points", juce::var(points)); parameters.add(value);
        }
        timelineObject->setProperty("parameterAutomation", juce::var(parameters));
        // Format 41: written only when the Song has a macro lane.
        if (!project.timeline.macroLanes.empty()) {
            juce::Array<juce::var> macroLanes;
            for (const auto& lane : project.timeline.macroLanes) {
                auto value = juce::var(new juce::DynamicObject()); auto* o = value.getDynamicObject();
                o->setProperty("track", trackIdText(TrackId{lane.track}));
                o->setProperty("macro", lane.macro);
                o->setProperty("enabled", lane.enabled); writeMode(*o, lane.mode);
                juce::Array<juce::var> points;
                for (const auto& point : lane.points) {
                    auto p = juce::var(new juce::DynamicObject()); auto* object = p.getDynamicObject();
                    object->setProperty("tick", static_cast<int>(point.tick)); object->setProperty("value", point.value);
                    object->setProperty("curve", static_cast<int>(point.curve)); writeHandles(*object, point); points.add(p);
                }
                o->setProperty("points", juce::var(points)); macroLanes.add(value);
            }
            timelineObject->setProperty("macroAutomation", juce::var(macroLanes));
        }
        // Format 78: written only when the Song has a MIDI FX lane. The track is its Session index.
        if (!project.timeline.midiFxLanes.empty()) {
            juce::Array<juce::var> fxLanes;
            for (const auto& lane : project.timeline.midiFxLanes) {
                auto value = juce::var(new juce::DynamicObject()); auto* o = value.getDynamicObject();
                o->setProperty("track", lane.track);
                o->setProperty("device", static_cast<int>(lane.device));
                o->setProperty("param", lane.param);
                o->setProperty("enabled", lane.enabled); writeMode(*o, lane.mode);
                juce::Array<juce::var> points;
                for (const auto& point : lane.points) {
                    auto p = juce::var(new juce::DynamicObject()); auto* object = p.getDynamicObject();
                    object->setProperty("tick", static_cast<int>(point.tick)); object->setProperty("value", point.value);
                    object->setProperty("curve", static_cast<int>(point.curve)); writeHandles(*object, point); points.add(p);
                }
                o->setProperty("points", juce::var(points)); fxLanes.add(value);
            }
            timelineObject->setProperty("midiFxAutomation", juce::var(fxLanes));
        }
        // Format 133: written only when the Song has a mixer lane. `stage` is 0 master, 1 return, 2 bus; `index` the slot;
        // `parameter` the automation::Parameter number (0 volume, 1 pan).
        if (!project.timeline.mixLanes.empty()) {
            juce::Array<juce::var> mixLanes;
            for (const auto& lane : project.timeline.mixLanes) {
                auto value = juce::var(new juce::DynamicObject()); auto* o = value.getDynamicObject();
                o->setProperty("stage", static_cast<int>(lane.stage));
                o->setProperty("index", lane.index);
                o->setProperty("parameter", static_cast<int>(lane.parameter));
                // Format 158: a Channel Rack lane (stage 3) names its channel.
                if (lane.stage == automation::MixStage::channel) o->setProperty("track", trackIdText(TrackId{lane.channel}));
                o->setProperty("enabled", lane.enabled); writeMode(*o, lane.mode);
                juce::Array<juce::var> points;
                for (const auto& point : lane.points) {
                    auto p = juce::var(new juce::DynamicObject()); auto* object = p.getDynamicObject();
                    object->setProperty("tick", static_cast<int>(point.tick)); object->setProperty("value", point.value);
                    object->setProperty("curve", static_cast<int>(point.curve)); writeHandles(*object, point); points.add(p);
                }
                o->setProperty("points", juce::var(points)); mixLanes.add(value);
            }
            timelineObject->setProperty("mixAutomation", juce::var(mixLanes));
        }

        juce::Array<juce::var> markers;
        for (const auto& m : project.timeline.markers) {
            auto value = juce::var(new juce::DynamicObject());
            auto* object = value.getDynamicObject();
            object->setProperty("tick", static_cast<int>(m.tick));
            object->setProperty("name", juce::String(juce::CharPointer_UTF8(m.name.c_str())));
            object->setProperty("colour", static_cast<int>(m.colour));
            if (!m.note.empty()) object->setProperty("note", juce::String::fromUTF8(m.note.c_str()));   // format 121
            if (m.lockSeconds >= 0.0) object->setProperty("lockSeconds", m.lockSeconds);   // format 159
            markers.add(value);
        }
        timelineObject->setProperty("markers", juce::var(markers));
        juce::Array<juce::var> sections;
        for (const auto& s : project.timeline.sections) {
            auto value = juce::var(new juce::DynamicObject()); auto* o = value.getDynamicObject();
            o->setProperty("start", static_cast<int>(s.start)); o->setProperty("end", static_cast<int>(s.end));
            o->setProperty("name", juce::String::fromUTF8(s.name.c_str())); o->setProperty("colour", static_cast<int>(s.colour));
            sections.add(value);
        }
        timelineObject->setProperty("sections", sections);
        timelineObject->setProperty("chords", songChordsToVar(project.timeline.chords));

        juce::Array<juce::var> tempoChanges;
        for (const auto& c : project.timeline.tempoChanges) {
            auto value = juce::var(new juce::DynamicObject());
            value.getDynamicObject()->setProperty("tick", static_cast<juce::int64>(c.tick));
            value.getDynamicObject()->setProperty("bpm", c.bpm);
            tempoChanges.add(value);
        }
        timelineObject->setProperty("tempoChanges", juce::var(tempoChanges));

        juce::Array<juce::var> meterChanges;
        for (const auto& c : project.timeline.meterChanges) {
            auto value = juce::var(new juce::DynamicObject());
            value.getDynamicObject()->setProperty("bar", c.bar);
            value.getDynamicObject()->setProperty("numerator", c.numerator);
            value.getDynamicObject()->setProperty("denominator", c.denominator);
            meterChanges.add(value);
        }
        timelineObject->setProperty("meterChanges", juce::var(meterChanges));
        rootObject->setProperty("timeline", timelineValue);
    }
    juce::Array<juce::var> scenes;
    for (const auto& scene : project.clips) {
        juce::Array<juce::var> tracks;
        for (const auto& clip : scene) {
            tracks.add(projectClipToVar(clip));
        }
        scenes.add(juce::var(tracks));
    }
    rootObject->setProperty("scenes", juce::var(scenes));
    if (!project.placementClips.empty()) {
        juce::Array<juce::var> placements;
        for (const auto& [id, clip] : project.placementClips) {
            auto value = projectClipToVar(clip);
            value.getDynamicObject()->setProperty("id", instanceIdString(id));
            value.getDynamicObject()->setProperty("name", clip.name);
            placements.add(value);
        }
        rootObject->setProperty("placementClips", juce::var(placements));
    }
    return juce::JSON::toString(root, juce::JSON::FormatOptions().withIndentLevel(2));
}

bool parseProjectClip(const juce::DynamicObject* clipObject, SessionProjectClip& clip, juce::String& error) {
    if (clipObject == nullptr) { error = "A project clip is invalid."; return false; }
    if (clipObject->hasProperty("rackClip") && (!parseInstanceId(clipObject->getProperty("rackClip"), clip.rackClip) || clip.rackClip == 0)) {
        error = "Invalid rack clip reference."; return false;
    }
    const auto loopSteps = clipObject->getProperty("loopSteps");
    const auto path = clipObject->getProperty("audioFilePath");
    const auto notesValue = clipObject->getProperty("notes");
    const auto* notes = notesValue.getArray();
    if (!loopSteps.isInt() || notes == nullptr || notes->size() > static_cast<int>(PianoRollPattern::maxNotes)
        || (!path.isString() && !path.isVoid())) {
        error = "A project clip is missing valid pattern or audio data."; return false;
    }
    // Built on the heap: a pattern is 32 KiB, and an empty one with the default loop is not kept at all.
    auto built = std::make_shared<PianoRollPattern>();
    built->loopSteps = static_cast<int>(loopSteps);
    if (built->loopSteps < 1 || built->loopSteps > PianoRollPattern::maxLoopSteps) {
        error = "A project clip has an unsupported loop length."; return false;
    }
    if (clipObject->hasProperty("groove")) {
        if (!clipGrooveFromVar(clipObject->getProperty("groove"), built->groove)) { error = "A project clip has an invalid groove."; return false; }
    }
    for (auto [name, envelope] : {std::pair{"midiVelocityEnvelope", &built->velocityEnvelope},
                                 std::pair{"midiCcEnvelope", &built->ccEnvelope}}) {
        if (!clipObject->hasProperty(name)) continue;
        const auto* encoded = clipObject->getProperty(name).getDynamicObject();
        const auto* points = encoded != nullptr ? encoded->getProperty("points").getArray() : nullptr;
        if (points == nullptr || points->isEmpty() || points->size() > static_cast<int>(timeline::maxEnvelopePoints)) {
            error = "Invalid MIDI clip envelope."; return false;
        }
        const auto repeat = encoded->getProperty("repeat");
        if (!repeat.isVoid() && !repeat.isInt()) { error = "Invalid MIDI clip envelope repeat."; return false; }
        envelope->repeat = static_cast<int>(repeat);
        if (encoded->hasProperty("controller")) {
            const auto controller = encoded->getProperty("controller");
            if (envelope != &built->ccEnvelope || !controller.isInt() || !timeline::validEnvelopeController(static_cast<int>(controller))) {
                error = "Invalid MIDI clip envelope controller."; return false;
            }
            built->ccController = static_cast<int>(controller);
        }
        for (const auto& point : *points) {
            const auto* p = point.getArray();
            if (p == nullptr || p->size() != 2 || !(*p)[0].isInt() || !((*p)[1].isInt() || (*p)[1].isDouble())) {
                error = "Invalid MIDI clip envelope point."; return false;
            }
            envelope->points.push_back({static_cast<int>((*p)[0]), static_cast<float>((*p)[1])});
        }
    }
    if (clipObject->hasProperty("controllers")) {
        const auto value = clipObject->getProperty("controllers");
        const auto* points = value.getArray();
        if (points == nullptr || points->size() > static_cast<int>(PianoRollPattern::maxControllerPoints)) {
            error = "A project clip has an invalid controller lane."; return false;
        }
        built->controllers.reserve(static_cast<std::size_t>(points->size()));
        for (const auto& entry : *points) {
            const auto* data = entry.getArray();
            if (data == nullptr || data->size() != 3 || !(*data)[0].isInt() || !(*data)[1].isInt() || !(*data)[2].isInt()) {
                error = "A project clip contains an invalid controller point."; return false;
            }
            built->controllers.push_back({static_cast<int>((*data)[0]), static_cast<int>((*data)[1]), static_cast<int>((*data)[2])});
        }
    }
    if (path.isString()) clip.audioFilePath = path.toString();
    if (clipObject->hasProperty("audioTranspose") || clipObject->hasProperty("audioDetune")) {
        const auto transpose = clipObject->getProperty("audioTranspose");
        const auto detune = clipObject->getProperty("audioDetune");
        if (!transpose.isInt() || !detune.isInt() || clip.audioFilePath.isEmpty()) {
            error = "Invalid Session audio pitch settings."; return false;
        }
        clip.audioPitch = {static_cast<int>(transpose), static_cast<int>(detune)};
        if (!clip.audioPitch.valid()) { error = "Session audio pitch is out of range."; return false; }
    }
    if (clipObject->hasProperty("audioLoop")) {
        const auto loop = clipObject->getProperty("audioLoop");
        if (!loop.isBool() || clip.audioFilePath.isEmpty()) { error = "A project clip loops audio it does not have."; return false; }
        clip.audioLoop = static_cast<bool>(loop);
    }
    if (clipObject->hasProperty("follow")) {   // format 50
        const auto* f = clipObject->getProperty("follow").getDynamicObject();
        const auto action = f != nullptr && f->getProperty("action").isString() ? followActionNamed(f->getProperty("action").toString().toStdString()) : std::nullopt;
        const auto bars = f != nullptr ? f->getProperty("bars") : juce::var{};
        SceneFollow parsedFollow{action.value_or(FollowAction::none), bars.isInt() ? static_cast<int>(bars) : 0};
        if (f != nullptr && f->hasProperty("actionB")) {   // format 94
            const auto b = f->getProperty("actionB").isString() ? followActionNamed(f->getProperty("actionB").toString().toStdString()) : std::nullopt;
            const auto chance = f->getProperty("chance");
            if (!b || !chance.isInt()) { error = "A project clip has an invalid follow action."; return false; }
            parsedFollow.actionB = *b; parsedFollow.chanceA = static_cast<int>(chance);
        }
        if (!action || !bars.isInt() || !parsedFollow.valid()) { error = "A project clip has an invalid follow action."; return false; }
        clip.follow = parsedFollow;
    }
    if (clipObject->hasProperty("launch")) {   // format 93
        const auto* l = clipObject->getProperty("launch").getDynamicObject();
        const auto mode = l != nullptr && l->getProperty("mode").isString() ? launchModeNamed(l->getProperty("mode").toString().toStdString()) : std::nullopt;
        const auto quantization = l != nullptr ? l->getProperty("quantization") : juce::var{};
        const auto legato = l != nullptr ? l->getProperty("legato") : juce::var{};
        if (!mode || !quantization.isInt() || !legato.isBool() || !ClipLaunch::validQuantization(static_cast<int>(quantization))) {
            error = "A project clip has invalid launch settings."; return false;
        }
        clip.launch = {static_cast<int>(quantization), *mode, static_cast<bool>(legato)};
    }
    if (clipObject->hasProperty("link") && (!parseInstanceId(clipObject->getProperty("link"), clip.link) || clip.link == 0)) {
        error = "A project clip has an invalid link."; return false;
    }
    for (const auto& noteValue : *notes) {
        const auto* note = noteValue.getDynamicObject();
        if (note == nullptr) { error = "A piano-roll note is invalid."; return false; }
        const auto pitch = note->getProperty("pitch");
        const auto startTicks = note->getProperty("startTicks");
        const auto lengthTicks = note->getProperty("lengthTicks");
        const auto velocity = note->getProperty("velocity");
        const auto probability = note->getProperty("probability");
        const bool velocityIsNumber = velocity.isDouble() || velocity.isInt();
        const bool probabilityIsNumber = probability.isDouble() || probability.isInt();
        if (!pitch.isInt() || !startTicks.isInt() || !lengthTicks.isInt() || !velocityIsNumber || !probabilityIsNumber) {
            error = "A piano-roll note contains missing or invalid values."; return false;
        }
        const int notePitch = static_cast<int>(pitch);
        const int start = static_cast<int>(startTicks);
        const int length = static_cast<int>(lengthTicks);
        const double noteVelocity = static_cast<double>(velocity);
        const double noteProbability = static_cast<double>(probability);
        if (notePitch < 0 || notePitch > 127 || start < 0
            || start >= built->loopSteps * PianoRollPattern::ticksPerStep || length < 1
            || length > built->loopSteps * PianoRollPattern::ticksPerStep - start
            || !std::isfinite(noteVelocity) || noteVelocity <= 0.0 || noteVelocity > 1.0
            || !std::isfinite(noteProbability) || noteProbability < 0.0 || noteProbability > 1.0) {
            error = "A piano-roll note is outside the supported range."; return false;
        }
        const auto id = built->add(notePitch, PianoRollPattern::fromTicks(start),
            PianoRollPattern::fromTicks(length), static_cast<float>(noteVelocity),
            static_cast<float>(noteProbability));
        if (id == 0) { error = "A piano-roll note is outside the supported range."; return false; }
        const auto channel = note->hasProperty("colourChannel") ? note->getProperty("colourChannel") : juce::var(0);
        const auto deviation = note->hasProperty("velocityDeviation") ? note->getProperty("velocityDeviation") : juce::var(0);
        const auto slide = note->hasProperty("portamento") ? note->getProperty("portamento") : juce::var(false);
        const int keySwitch = note->hasProperty("keySwitch") ? juce::jlimit(-1, 127, static_cast<int>(note->getProperty("keySwitch"))) : -1;
        const NotePerformance performance{static_cast<int>(channel), static_cast<int>(deviation), static_cast<bool>(slide), static_cast<std::int8_t>(keySwitch)};
        if (!channel.isInt() || !deviation.isInt() || !slide.isBool() || !performance.valid()) {
            error = "A MIDI note has invalid performance settings."; return false;
        }
        built->find(id)->performance = performance;
        if (note->hasProperty("expression")) {   // format 56 (MIDI-08 part 2)
            NoteExpression expression;
            if (!parseNoteExpression(note->getProperty("expression"), expression) || !built->setExpression(id, expression)) {
                error = "A piano-roll note has invalid MPE expression."; return false;
            }
        }
    }
    if (!built->valid()) { error = "A project clip contains an invalid piano-roll pattern."; return false; }
    if (!built->empty() || built->loopSteps != PianoRollPattern::defaultLoopSteps)
        clip.pattern = std::shared_ptr<const PianoRollPattern>(std::move(built));
    return true;
}

bool parseTimeline(const juce::var& value, timeline::Timeline& out, juce::String& error,
                   bool requireAudioEdits, bool requireAutomation, bool legacyRows, bool requireSections, bool requireChords) {
    const auto* object = value.getDynamicObject();
    if (object == nullptr) { error = "The project's timeline is missing."; return false; }
    const auto length = object->getProperty("lengthBars"), loopStart = object->getProperty("loopStart"),
               loopEnd = object->getProperty("loopEnd"), loopEnabled = object->getProperty("loopEnabled");
    if (!length.isInt() || !loopStart.isInt() || !loopEnd.isInt() || !loopEnabled.isBool()) {
        error = "The project's timeline settings are invalid."; return false;
    }
    timeline::Timeline parsed;
    parsed.lengthBars = static_cast<int>(length);
    const auto base=object->getProperty("freezeBaseLengthBars");
    if(!base.isVoid() && !base.isInt()){error="Invalid freeze length.";return false;}
    if(base.isInt())parsed.freezeBaseLengthBars=static_cast<int>(base);
    parsed.loopStart = static_cast<int>(loopStart); parsed.loopEnd = static_cast<int>(loopEnd);
    parsed.loopEnabled = static_cast<bool>(loopEnabled);
    const auto regionsValue = object->getProperty("regions"), markersValue = object->getProperty("markers");
    const auto* regions = regionsValue.getArray();
    const auto* markers = markersValue.getArray();
    if (regions == nullptr || markers == nullptr || regions->size() > static_cast<int>(3 * timeline::maxRegions + timeline::maxTakes)
        || markers->size() > static_cast<int>(timeline::maxMarkers)) {
        error = "The project's timeline has too many regions or markers."; return false;
    }
    const auto readPlaylists = [&](const juce::var& value, const char* badList, const char* badFields) {
        const auto* list = value.getArray();
        if (list == nullptr || list->size() > static_cast<int>(timeline::maxVersionsPerTrack * maxSessionTracks)) { error = badList; return false; }
        for (const auto& item : *list) {
            const auto* v = item.getDynamicObject();
            if (!v || !v->getProperty("row").isInt() || !v->getProperty("name").isString() || !v->getProperty("active").isBool()) {
                error = badFields; return false;
            }
            parsed.versions.push_back({timeline::newId(), static_cast<int>(v->getProperty("row")),
                v->getProperty("name").toString().toStdString(), static_cast<bool>(v->getProperty("active"))});
        }
        return true;
    };
    // Format 123 writes "playlists"; format 110–122 wrote "versions". Prefer playlists when both are present.
    if (object->hasProperty("playlists")) {
        if (!readPlaylists(object->getProperty("playlists"), "Invalid track playlists.", "Invalid track playlist fields.")) return false;
    } else if (object->hasProperty("versions")) {
        if (!readPlaylists(object->getProperty("versions"), "Invalid track versions.", "Invalid track version fields.")) return false;
    }
    std::vector<std::pair<int, std::uint32_t>> groups;
    for (const auto& item : *regions) {
        const auto* r = item.getDynamicObject();
        if (r == nullptr) { error = "A timeline region is invalid."; return false; }
        const auto row = r->getProperty("row"), source = r->getProperty("source"), start = r->getProperty("start"),
                   regionLength = r->getProperty("length"), offset = r->getProperty("offset"),
                   audioOffset = r->getProperty("audioOffset"), muted = r->getProperty("muted"), group = r->getProperty("group");
        if (!row.isInt() || !source.isInt() || !start.isInt() || !regionLength.isInt() || !offset.isInt()
            || !(audioOffset.isDouble() || audioOffset.isInt()) || !muted.isBool() || !group.isInt()) {
            error = "A timeline region is missing values."; return false;
        }
        const auto lane = r->getProperty("lane");
        if (!lane.isVoid() && (!lane.isInt() || static_cast<int>(lane) < 0)) { error = "A timeline region has an invalid lane."; return false; }
        timeline::Region region;
        region.id = timeline::newId();
        region.row = timeline::rowFromSaved(static_cast<int>(row), lane.isVoid() ? -1 : static_cast<int>(lane), legacyRows);
        region.source = static_cast<int>(source);
        region.start = static_cast<int>(start); region.length = static_cast<int>(regionLength);
        region.offset = static_cast<int>(offset); region.audioOffset = static_cast<double>(audioOffset);
        if (const auto value = r->getProperty("warp"); !value.isVoid()) {
            const auto* markers = value.getArray();
            if (!markers || markers->size() < 2 || markers->size() > static_cast<int>(timeline::maxWarpMarkers)) { error = "Invalid warp markers."; return false; }
            for (const auto& m : *markers) {
                const auto* o = m.getDynamicObject();
                if (!o || !o->getProperty("tick").isInt() || !(o->getProperty("seconds").isDouble() || o->getProperty("seconds").isInt())) { error = "Invalid warp marker."; return false; }
                region.warp.push_back({static_cast<int>(o->getProperty("tick")), static_cast<double>(o->getProperty("seconds"))});
            }
            if (!timeline::validWarp(region.warp)) { error = "Warp markers must increase in source time and musical time."; return false; }
        }
        if (const auto mode = r->getProperty("warpMode"); !mode.isVoid()) {
            if (!mode.isString() || (mode.toString() != "repitch" && mode.toString() != "stretch" && mode.toString() != "beats" && mode.toString() != "texture" && mode.toString() != "complex" && mode.toString() != "slices" && mode.toString() != "cycles") || region.warp.empty()) {
                error = "Invalid warp mode.";
                return false;
            }
            region.warpMode = mode.toString() == "stretch" ? timeline::WarpMode::stretch : mode.toString() == "beats" ? timeline::WarpMode::beats
                : mode.toString() == "texture" ? timeline::WarpMode::texture : mode.toString() == "complex" ? timeline::WarpMode::complex
                : mode.toString() == "slices" ? timeline::WarpMode::slices : mode.toString() == "cycles" ? timeline::WarpMode::cycles : timeline::WarpMode::repitch;
        }
        const auto transpose = r->getProperty("transpose"), detune = r->getProperty("detune");
        if ((!transpose.isVoid() && !transpose.isInt()) || (!detune.isVoid() && !detune.isInt())
            || !timeline::validClipPitch(static_cast<int>(transpose), static_cast<int>(detune))) {
            error = "Invalid audio clip pitch.";
            return false;
        }
        region.transpose = static_cast<int>(transpose);
        region.detune = static_cast<int>(detune);
        const auto gain = r->getProperty("gain"), fadeIn = r->getProperty("fadeIn"), fadeOut = r->getProperty("fadeOut"),
                   loopSource = r->getProperty("loopSource"), reversed = r->getProperty("reversed");
        if (requireAudioEdits || !gain.isVoid() || !fadeIn.isVoid() || !fadeOut.isVoid() || !loopSource.isVoid() || !reversed.isVoid()) {
            if (!(gain.isDouble() || gain.isInt()) || !fadeIn.isInt() || !fadeOut.isInt() || !loopSource.isBool() || !reversed.isBool()) {
                error = "A timeline region has invalid audio edits."; return false;
            }
            region.gain = static_cast<double>(gain); region.fadeIn = static_cast<int>(fadeIn); region.fadeOut = static_cast<int>(fadeOut);
            region.loopSource = static_cast<bool>(loopSource); region.reversed = static_cast<bool>(reversed);
        }
        // Absent before version 11: no crossfade.
        if (const auto crossfade = r->getProperty("crossfade"); !crossfade.isVoid()) {
            if (!crossfade.isInt()) { error = "A timeline region has an invalid crossfade."; return false; }
            region.crossfade = static_cast<int>(crossfade);
        }
        region.muted = static_cast<bool>(muted);
        for (const auto& [key, envelope] : {std::pair{"volumeEnvelope", &region.volumeEnvelope}, std::pair{"panEnvelope", &region.panEnvelope},
                                             std::pair{"velocityEnvelope", &region.velocityEnvelope}, std::pair{"ccEnvelope", &region.ccEnvelope}}) {
            if (!r->hasProperty(key)) continue;
            const auto value = r->getProperty(key); const auto* points = value.getArray();
            if (points == nullptr || points->isEmpty() || points->size() > static_cast<int>(timeline::maxEnvelopePoints)) { error = "A clip has an invalid envelope."; return false; }
            for (const auto& item : *points) {
                const auto* pair = item.getArray();
                if (pair == nullptr || pair->size() != 2 || !(*pair)[0].isInt() || !((*pair)[1].isDouble() || (*pair)[1].isInt())) { error = "A clip has an invalid envelope."; return false; }
                envelope->push_back({static_cast<int>((*pair)[0]), static_cast<float>(static_cast<double>((*pair)[1]))});
            }
        }
        for (const auto& [key, repeat] : {std::pair{"volumeLoop", &region.volumeLoop}, std::pair{"panLoop", &region.panLoop},
                                           std::pair{"velocityLoop", &region.velocityLoop}, std::pair{"ccLoop", &region.ccLoop}}) {
            if (!r->hasProperty(key)) continue;
            const auto value = r->getProperty(key);
            if (!value.isInt() || static_cast<int>(value) <= 0) { error = "A clip has an invalid envelope."; return false; }
            *repeat = static_cast<int>(value);
        }
        if (r->hasProperty("ccController")) {
            const auto value = r->getProperty("ccController");
            if (!value.isInt() || !timeline::validEnvelopeController(static_cast<int>(value))) { error = "A clip has an invalid envelope."; return false; }
            region.ccController = static_cast<int>(value);
        }
        // Absent before version 27: straight fades and an equal-power crossfade.
        const auto curve = [&](const char* key, timeline::FadeCurve& out) {
            const auto value = r->getProperty(key);
            if (value.isVoid()) return true;
            if (!value.isString()) return false;
            for (int c = 0; c < timeline::fadeCurveCount; ++c)
                if (value.toString() == timeline::fadeCurveKey(static_cast<timeline::FadeCurve>(c))) { out = static_cast<timeline::FadeCurve>(c); return true; }
            return false;
        };
        if (!curve("fadeInCurve", region.fadeInCurve) || !curve("fadeOutCurve", region.fadeOutCurve) || !curve("crossfadeCurve", region.crossfadeCurve)) {
            error = "A timeline region has an unknown fade shape."; return false;
        }
        if (r->hasProperty("rackClip") && (!parseInstanceId(r->getProperty("rackClip"), region.rackClip) || region.rackClip == 0)) {
            error = "Invalid Song rack source."; return false;
        }
        // Absent before version 24: every track region plays a Session cell.
        if (r->hasProperty("clip") && (!parseInstanceId(r->getProperty("clip"), region.clip) || region.clip == 0)) {
            error = "A timeline region names an invalid clip."; return false;
        }
        if (const int g = static_cast<int>(group); g > 0) {
            auto it = std::find_if(groups.begin(), groups.end(), [g](const auto& p) { return p.first == g; });
            if (it == groups.end()) { groups.emplace_back(g, timeline::newId()); it = groups.end() - 1; }
            region.group = it->second;
        }
        const auto take = r->getProperty("take");
        if (!take.isVoid() && !take.isBool()) { error = "Invalid recording take flag."; return false; }
        const auto frozen=r->getProperty("frozenOriginal");
        if((!frozen.isVoid() && !frozen.isBool()) || (static_cast<bool>(take) && static_cast<bool>(frozen))) {error="Invalid frozen clip.";return false;}
        if (r->hasProperty("version")) {
            const auto number = r->getProperty("version");
            if (!number.isInt() || static_cast<int>(number) < 1 || static_cast<int>(number) > static_cast<int>(parsed.versions.size())
                || static_cast<bool>(take) || static_cast<bool>(frozen)) { error = "A clip names an invalid track version."; return false; }
            region.version = parsed.versions[static_cast<std::size_t>(static_cast<int>(number) - 1)].id;
            parsed.parked.push_back(region);
        }
        else if(static_cast<bool>(frozen))parsed.frozenOriginals.push_back(region);
        else if (static_cast<bool>(take)) parsed.takes.push_back(region);
        else parsed.regions.push_back(region);
    }
    for (const auto& item : *markers) {
        const auto* m = item.getDynamicObject();
        if (m == nullptr || !m->getProperty("tick").isInt() || !m->getProperty("name").isString() || !m->getProperty("colour").isInt()) {
            error = "A timeline marker is invalid."; return false;
        }
        timeline::Marker marker;
        marker.id = timeline::newId();
        marker.tick = static_cast<int>(m->getProperty("tick"));
        marker.name = m->getProperty("name").toString().toStdString();
        marker.colour = static_cast<std::uint8_t>(juce::jlimit(0, 255, static_cast<int>(m->getProperty("colour"))));
        if (m->hasProperty("note")) {
            const auto note = m->getProperty("note");
            if (!note.isString() || note.toString().length() > timeline::maxNoteCharacters) { error = "A timeline marker's note is invalid."; return false; }
            marker.note = note.toString().toStdString();
        }
        if (m->hasProperty("lockSeconds")) {   // format 159
            const auto lock = m->getProperty("lockSeconds");
            const double seconds = static_cast<double>(lock);
            if (!(lock.isInt() || lock.isInt64() || lock.isDouble()) || !std::isfinite(seconds) || seconds < 0.0 || seconds > 1.0e7) {
                error = "A timeline marker's locked time is invalid."; return false;
            }
            marker.lockSeconds = seconds;
        }
        parsed.markers.push_back(marker);
    }
    if (requireSections) {
        const auto sectionValue = object->getProperty("sections");
        const auto* sections = sectionValue.getArray();
        if (!sections || sections->size() > static_cast<int>(timeline::maxSections)) { error = "Invalid Song sections."; return false; }
        for (const auto& item : *sections) {
            const auto* s = item.getDynamicObject();
            if (!s || !s->getProperty("start").isInt() || !s->getProperty("end").isInt()
                || !s->getProperty("name").isString() || !s->getProperty("colour").isInt()
                || static_cast<int>(s->getProperty("colour")) < 0 || static_cast<int>(s->getProperty("colour")) > 255) {
                error = "Invalid Song section fields."; return false;
            }
            parsed.sections.push_back({timeline::newId(), static_cast<int>(s->getProperty("start")), static_cast<int>(s->getProperty("end")),
                s->getProperty("name").toString().toStdString(), static_cast<std::uint8_t>(static_cast<int>(s->getProperty("colour")))});
        }
    }
    if (requireChords) {
        const auto chordValue = object->getProperty("chords"); const auto* chords = chordValue.getArray();
        if (!readSongChords(chordValue, parsed.chords, error)) return false;
    }
    // Absent before version 20: 4/4 throughout. Validated with the rest of the timeline.
    const auto meterValue = object->getProperty("meterChanges");
    if (!meterValue.isVoid()) {
        const auto* changes = meterValue.getArray();
        if (changes == nullptr || changes->size() > static_cast<int>(timeline::maxMeterChanges)) { error = "Invalid time signature changes."; return false; }
        for (const auto& item : *changes) {
            const auto* c = item.getDynamicObject();
            if (c == nullptr || !c->getProperty("bar").isInt() || !c->getProperty("numerator").isInt() || !c->getProperty("denominator").isInt()) {
                error = "A time signature change is invalid."; return false;
            }
            parsed.meterChanges.push_back({static_cast<int>(c->getProperty("bar")), static_cast<int>(c->getProperty("numerator")),
                                           static_cast<int>(c->getProperty("denominator"))});
        }
    }
    // Absent before version 18: the project tempo throughout. Validated with the rest of the timeline.
    const auto tempoValue = object->getProperty("tempoChanges");
    if (!tempoValue.isVoid()) {
        const auto* changes = tempoValue.getArray();
        if (changes == nullptr || changes->size() > static_cast<int>(timeline::maxTempoChanges)) { error = "Invalid tempo changes."; return false; }
        for (const auto& item : *changes) {
            const auto* c = item.getDynamicObject();
            if (c == nullptr || !(c->getProperty("tick").isInt() || c->getProperty("tick").isInt64())
                || !(c->getProperty("bpm").isInt() || c->getProperty("bpm").isDouble())) {
                error = "A tempo change is invalid."; return false;
            }
            parsed.tempoChanges.push_back({static_cast<std::int64_t>(static_cast<juce::int64>(c->getProperty("tick"))),
                                           static_cast<double>(c->getProperty("bpm"))});
        }
    }
    const auto automationValue = object->getProperty("automation");
    if (requireAutomation || !automationValue.isVoid()) {
        const auto* lanes = automationValue.getArray();
        if (lanes == nullptr || lanes->size() > maxSessionTracks * automation::parametersPerTrack) { error = "Invalid automation lanes."; return false; }
        for (const auto& value : *lanes) {
            const auto* o = value.getDynamicObject();
            if (o == nullptr || !o->getProperty("track").isInt() || !o->getProperty("parameter").isInt()
                || !o->getProperty("enabled").isBool()) { error = "Invalid automation lane."; return false; }
            automation::Lane lane;
            lane.track = static_cast<int>(o->getProperty("track"));
            lane.parameter = static_cast<automation::Parameter>(static_cast<int>(o->getProperty("parameter")));
            lane.enabled = static_cast<bool>(o->getProperty("enabled"));
            if (!readMode(*o, lane.mode)) { error = "Invalid automation lane mode."; return false; }
            const auto pointsValue = o->getProperty("points"); const auto* points = pointsValue.getArray();
            if (points == nullptr || points->size() > static_cast<int>(automation::maxPoints)) { error = "Invalid automation points."; return false; }
            for (const auto& p : *points) {
                const auto* point = p.getDynamicObject();
                if (point == nullptr || !point->getProperty("tick").isInt() || !point->getProperty("curve").isInt()
                    || !(point->getProperty("value").isInt() || point->getProperty("value").isDouble())) {
                    error = "Invalid automation point."; return false;
                }
                lane.points.push_back({static_cast<int>(point->getProperty("tick")),
                    static_cast<float>(static_cast<double>(point->getProperty("value"))),
                    static_cast<automation::Curve>(static_cast<int>(point->getProperty("curve")))});
                if (!readHandles(*point, lane.points.back())) { error = "Invalid automation point handles."; return false; }
            }
            parsed.automationLanes.push_back(std::move(lane));
        }
    }
    const auto parameterValue = object->getProperty("parameterAutomation");
    if (!parameterValue.isVoid()) {
        const auto* lanes = parameterValue.getArray();
        if (!lanes || lanes->size() > static_cast<int>(timeline::Timeline::maxParameterLanes)) { error = "Invalid parameter automation lanes."; return false; }
        for (const auto& value : *lanes) {
            const auto* o = value.getDynamicObject();
            automation::ParameterLane lane;
            if (!o || !parseInstanceId(o->getProperty("instance"), lane.target.instance)
                || !o->getProperty("parameterId").isString() || !o->getProperty("enabled").isBool()) {
                error = "Invalid parameter automation target."; return false;
            }
            lane.target.parameterId = o->getProperty("parameterId").toString().toStdString();
            lane.enabled = static_cast<bool>(o->getProperty("enabled"));
            if (!readMode(*o, lane.mode)) { error = "Invalid automation lane mode."; return false; }
            const auto pointsValue = o->getProperty("points"); const auto* points = pointsValue.getArray();
            if (!points || points->size() > static_cast<int>(automation::maxPoints)) { error = "Invalid parameter automation points."; return false; }
            for (const auto& p : *points) {
                const auto* point = p.getDynamicObject();
                if (!point || !point->getProperty("tick").isInt() || !point->getProperty("curve").isInt()
                    || !(point->getProperty("value").isInt() || point->getProperty("value").isDouble())) {
                    error = "Invalid parameter automation point."; return false;
                }
                lane.points.push_back({static_cast<int>(point->getProperty("tick")),
                    static_cast<float>(static_cast<double>(point->getProperty("value"))),
                    static_cast<automation::Curve>(static_cast<int>(point->getProperty("curve")))});
                if (!readHandles(*point, lane.points.back())) { error = "Invalid automation point handles."; return false; }
            }
            parsed.parameterLanes.push_back(std::move(lane));
        }
    }
    const auto macroValue = object->getProperty("macroAutomation");   // format 41
    if (!macroValue.isVoid()) {
        const auto* lanes = macroValue.getArray();
        if (!lanes || lanes->size() > static_cast<int>(timeline::Timeline::maxMacroLanes)) { error = "Invalid macro automation lanes."; return false; }
        for (const auto& value : *lanes) {
            const auto* o = value.getDynamicObject();
            automation::MacroLane lane;
            const auto id = o != nullptr && o->getProperty("track").isString() ? library::parseId<TrackKind>(o->getProperty("track").toString().toStdString()) : std::nullopt;
            if (!id || !o->getProperty("macro").isInt() || !o->getProperty("enabled").isBool()) { error = "Invalid macro automation target."; return false; }
            lane.track = id->value;
            lane.macro = static_cast<int>(o->getProperty("macro"));
            lane.enabled = static_cast<bool>(o->getProperty("enabled"));
            if (!readMode(*o, lane.mode)) { error = "Invalid automation lane mode."; return false; }
            const auto pointsValue = o->getProperty("points"); const auto* points = pointsValue.getArray();
            if (!points || points->size() > static_cast<int>(automation::maxPoints)) { error = "Invalid macro automation points."; return false; }
            for (const auto& p : *points) {
                const auto* point = p.getDynamicObject();
                if (!point || !point->getProperty("tick").isInt() || !point->getProperty("curve").isInt()
                    || !(point->getProperty("value").isInt() || point->getProperty("value").isDouble())) {
                    error = "Invalid macro automation point."; return false;
                }
                lane.points.push_back({static_cast<int>(point->getProperty("tick")),
                    static_cast<float>(static_cast<double>(point->getProperty("value"))),
                    static_cast<automation::Curve>(static_cast<int>(point->getProperty("curve")))});
                if (!readHandles(*point, lane.points.back())) { error = "Invalid automation point handles."; return false; }
            }
            parsed.macroLanes.push_back(std::move(lane));
        }
    }
    const auto fxValue = object->getProperty("midiFxAutomation");   // format 78
    if (!fxValue.isVoid()) {
        const auto* lanes = fxValue.getArray();
        if (!lanes || lanes->size() > static_cast<int>(timeline::Timeline::maxMidiFxLanes)) { error = "Invalid MIDI FX automation lanes."; return false; }
        for (const auto& value : *lanes) {
            const auto* o = value.getDynamicObject();
            automation::MidiFxLane lane;
            if (o == nullptr || !o->getProperty("track").isInt() || !o->getProperty("device").isInt() || !o->getProperty("param").isInt()
                || !o->getProperty("enabled").isBool()) { error = "Invalid MIDI FX automation target."; return false; }
            lane.track = static_cast<int>(o->getProperty("track"));
            const int device = static_cast<int>(o->getProperty("device"));
            if (device < 1 || device > 65535) { error = "Invalid MIDI FX automation target."; return false; }
            lane.device = static_cast<std::uint16_t>(device);
            lane.param = static_cast<int>(o->getProperty("param"));
            lane.enabled = static_cast<bool>(o->getProperty("enabled"));
            if (!readMode(*o, lane.mode)) { error = "Invalid automation lane mode."; return false; }
            const auto pointsValue = o->getProperty("points"); const auto* points = pointsValue.getArray();
            if (!points || points->size() > static_cast<int>(automation::maxPoints)) { error = "Invalid MIDI FX automation points."; return false; }
            for (const auto& p : *points) {
                const auto* point = p.getDynamicObject();
                if (!point || !point->getProperty("tick").isInt() || !point->getProperty("curve").isInt()
                    || !(point->getProperty("value").isInt() || point->getProperty("value").isDouble())) {
                    error = "Invalid MIDI FX automation point."; return false;
                }
                lane.points.push_back({static_cast<int>(point->getProperty("tick")),
                    static_cast<float>(static_cast<double>(point->getProperty("value"))),
                    static_cast<automation::Curve>(static_cast<int>(point->getProperty("curve")))});
                if (!readHandles(*point, lane.points.back())) { error = "Invalid automation point handles."; return false; }
            }
            parsed.midiFxLanes.push_back(std::move(lane));
        }
    }
    const auto mixValue = object->getProperty("mixAutomation");   // format 133
    if (!mixValue.isVoid()) {
        const auto* lanes = mixValue.getArray();
        if (!lanes || lanes->size() > static_cast<int>(timeline::Timeline::maxMixLanes)) { error = "Invalid mixer automation lanes."; return false; }
        for (const auto& value : *lanes) {
            const auto* o = value.getDynamicObject();
            automation::MixLane lane;
            if (o == nullptr || !o->getProperty("stage").isInt() || !o->getProperty("index").isInt() || !o->getProperty("parameter").isInt()
                || !o->getProperty("enabled").isBool()) { error = "Invalid mixer automation target."; return false; }
            const int stage = static_cast<int>(o->getProperty("stage")), parameter = static_cast<int>(o->getProperty("parameter"));
            if (stage < 0 || stage > 3 || (parameter != 0 && parameter != 1 && parameter != static_cast<int>(automation::Parameter::mute))) {
                error = "Invalid mixer automation target."; return false;
            }
            lane.stage = static_cast<automation::MixStage>(stage);
            lane.parameter = static_cast<automation::Parameter>(parameter);
            lane.index = static_cast<int>(o->getProperty("index"));
            lane.enabled = static_cast<bool>(o->getProperty("enabled"));
            if (lane.stage == automation::MixStage::channel) {   // format 158: the channel, by identity
                const auto id = o->getProperty("track").isString() ? library::parseId<TrackKind>(o->getProperty("track").toString().toStdString()) : std::nullopt;
                if (!id) { error = "Invalid mixer automation target."; return false; }
                lane.channel = id->value;
            }
            if (!readMode(*o, lane.mode)) { error = "Invalid automation lane mode."; return false; }
            const auto pointsValue = o->getProperty("points"); const auto* points = pointsValue.getArray();
            if (!points || points->size() > static_cast<int>(automation::maxPoints)) { error = "Invalid mixer automation points."; return false; }
            for (const auto& p : *points) {
                const auto* point = p.getDynamicObject();
                if (!point || !point->getProperty("tick").isInt() || !point->getProperty("curve").isInt()
                    || !(point->getProperty("value").isInt() || point->getProperty("value").isDouble())) {
                    error = "Invalid mixer automation point."; return false;
                }
                lane.points.push_back({static_cast<int>(point->getProperty("tick")),
                    static_cast<float>(static_cast<double>(point->getProperty("value"))),
                    static_cast<automation::Curve>(static_cast<int>(point->getProperty("curve")))});
                if (!readHandles(*point, lane.points.back())) { error = "Invalid automation point handles."; return false; }
            }
            parsed.mixLanes.push_back(std::move(lane));
        }
    }
    // The file's own scene and pattern counts are checked with the rest of the project.
    if (!parsed.valid()) { error = "The project's timeline is outside the supported range."; return false; }
    out = std::move(parsed);
    return true;
}

bool parseSessionProject(const juce::String& json, SessionProjectData& destination,
                         juce::String& error, bool rebuildTrackReferences) {
    const auto root = juce::JSON::parse(json);
    const auto* rootObject = root.getDynamicObject();
    if (rootObject == nullptr) { error = "Project file is not valid JSON."; return false; }
    if (rootObject->getProperty("format").toString() != "AlienStudioSession") {
        error = "This file is not an Alien Studio session project."; return false;
    }
    const auto version = rootObject->getProperty("version");
    if (!version.isInt() || (static_cast<int>(version) < 1 || static_cast<int>(version) > sessionProjectFormatVersion)) {
        error = "This Alien Studio project version is not supported."; return false;
    }
    const int formatVersion = static_cast<int>(version);
    const bool fixedGrid = formatVersion < 4;

    const auto scenesValue = rootObject->getProperty("scenes");
    const auto* scenes = scenesValue.getArray();
    if (scenes == nullptr || scenes->isEmpty()) { error = "Project contains no scenes."; return false; }
    const auto* firstScene = (*scenes)[0].getArray();
    const int sceneCount = scenes->size();
    const int trackCount = firstScene != nullptr ? firstScene->size() : 0;
    if (fixedGrid && (sceneCount != sessionProjectSceneCount || trackCount != sessionProjectTrackCount)) {
        error = "Project must contain exactly four scenes of four tracks."; return false;
    }
    if (trackCount < 1 || trackCount > maxSessionTracks || sceneCount > maxSessionScenes) {
        error = "Project has " + juce::String(trackCount) + " tracks and " + juce::String(sceneCount)
              + " scenes; this version of Alien Studio supports up to " + juce::String(maxSessionTracks)
              + " tracks and " + juce::String(maxSessionScenes) + " scenes.";
        return false;
    }

    SessionProjectData parsed(trackCount, sceneCount);
    const auto quantization = rootObject->getProperty("launchQuantizationSteps");
    const auto selectedTrack = rootObject->getProperty("selectedTrack");
    const auto selectedScene = rootObject->getProperty("selectedScene");
    const auto bpm = rootObject->getProperty("bpm");
    const auto synthPreset = rootObject->getProperty("synthPreset");
    const auto stepsValue = rootObject->getProperty("stepPattern");
    const auto* steps = stepsValue.getArray();
    if (!quantization.isInt() || !selectedTrack.isInt() || !selectedScene.isInt()
        || !(bpm.isInt() || (formatVersion >= 109 && bpm.isDouble())) || !synthPreset.isInt() || steps == nullptr || steps->size() != 16) {
        error = "Project launch settings are missing or invalid."; return false;
    }
    parsed.launchQuantizationSteps = static_cast<int>(quantization);
    const auto legacyRackScene = rootObject->getProperty("legacyRackSceneLaunch");
    if (formatVersion >= 28 && !legacyRackScene.isVoid() && !legacyRackScene.isBool()) { error = "Invalid rack scene launch policy."; return false; }
    parsed.legacyRackSceneLaunch = formatVersion < 28 || (!legacyRackScene.isVoid() && static_cast<bool>(legacyRackScene));
    parsed.selectedTrack = static_cast<int>(selectedTrack);
    parsed.selectedScene = static_cast<int>(selectedScene);
    parsed.bpm = static_cast<double>(bpm);
    if (static_cast<int>(version) >= 34) {
        const auto value = rootObject->getProperty("musicalScale");
        const auto* scale = value.getDynamicObject();
        if (!scale || !scale->getProperty("defined").isBool() || !scale->getProperty("root").isInt() || !scale->getProperty("type").isInt()) {
            error = "Invalid project musical scale."; return false;
        }
        parsed.musicalScale = {static_cast<bool>(scale->getProperty("defined")), static_cast<int>(scale->getProperty("root")), static_cast<ScaleType>(static_cast<int>(scale->getProperty("type")))};
        if (!parsed.musicalScale.valid()) { error = "Project key or scale is out of range."; return false; }
    }
    if (rootObject->hasProperty("export")) {   // P0-04
        if (static_cast<int>(version) < 61) { error = "Project export settings require format 61."; return false; }
        const auto value = rootObject->getProperty("export");
        const auto* object = value.getDynamicObject();
        const auto format = object ? ExportFileSettings::formatFromId(object->getProperty("format").toString()) : std::nullopt;
        if (!object || !format || !object->getProperty("format").isString() || !object->getProperty("bitDepth").isInt()
            || !object->getProperty("dither").isBool() || !object->getProperty("sampleRate").isInt()) {
            error = "Invalid project export settings."; return false;
        }
        ExportFileSettings e;
        e.format = *format; e.bitDepth = static_cast<int>(object->getProperty("bitDepth"));
        e.dither = static_cast<bool>(object->getProperty("dither")); e.sampleRate = static_cast<int>(object->getProperty("sampleRate"));
        if (object->hasProperty("normalize")) {   // format 64
            if (static_cast<int>(version) < 64 || !object->getProperty("normalize").isBool()) { error = "Invalid project export normalize setting."; return false; }
            e.normalize = static_cast<bool>(object->getProperty("normalize"));
        }
        if (object->hasProperty("loudnessTarget")) {   // T2-03 (format 142)
            const auto value = object->getProperty("loudnessTarget");
            if (static_cast<int>(version) < 142 || !(value.isInt() || value.isInt64())) { error = "Invalid project export loudness target."; return false; }
            e.loudnessTarget = static_cast<int>(value);
        }
        if (!e.valid()) { error = "The project export settings are out of range."; return false; }
        parsed.exportSettings = e;
    }
    if (rootObject->hasProperty("scoring")) {   // PARITY-43
        if (static_cast<int>(version) < 159) { error = "Project scoring settings require format 159."; return false; }
        const auto settings = scoring::Settings::read(rootObject->getProperty("scoring"));
        if (!settings) { error = "Invalid project scoring settings."; return false; }
        parsed.scoring = *settings;
    }
    if (rootObject->hasProperty("playerParts")) {   // PLAYER-01
        const auto* parts = rootObject->getProperty("playerParts").getArray();
        if (static_cast<int>(version) < 160 || parts == nullptr || parts->size() > static_cast<int>(session_player::maxKeptParts)) {
            error = "Invalid session player parts."; return false;
        }
        for (const auto& value : *parts) {
            const auto* o = value.getDynamicObject();
            if (o == nullptr) { error = "Invalid session player part."; return false; }
            const auto whole = [&](const char* key) { return static_cast<juce::int64>(o->getProperty(key)); };
            const auto* clips = o->getProperty("clips").getArray();
            session_player::Part part;
            auto& s = part.settings;
            s.player = static_cast<session_player::Player>(whole("player")); s.style = static_cast<session_player::Style>(whole("style"));
            s.busyness = static_cast<int>(whole("busyness")); s.loudness = static_cast<int>(whole("loudness"));
            s.swing = static_cast<int>(whole("swing")); s.fillEvery = static_cast<int>(whole("fillEvery"));
            s.take = static_cast<std::uint32_t>(whole("take"));
            part.from = whole("from"); part.to = whole("to");
            if (o->hasProperty("follow")) {
                const auto parsedId = library::parseId<TrackKind>(o->getProperty("follow").toString().toStdString());
                if (!parsedId) { error = "Invalid session player part."; return false; }
                part.follow = TrackId{parsedId->value};
            }
            if (!s.valid() || part.from < 0 || part.to <= part.from || part.to > timeline::maxLength || clips == nullptr
                || clips->isEmpty() || clips->size() > 1024) { error = "Invalid session player part."; return false; }
            for (const auto& id : *clips) {
                const auto n = static_cast<juce::int64>(id);
                if (n <= 0) { error = "Invalid session player part."; return false; }
                part.clips.push_back(static_cast<std::uint64_t>(n));
            }
            parsed.playerParts.push_back(std::move(part));
        }
    }
    if (rootObject->hasProperty("mastering")) {   // T2-03
        if (static_cast<int>(version) < 141) { error = "Project mastering settings require format 141."; return false; }
        const auto settings = mastering::Settings::read(rootObject->getProperty("mastering"));
        if (!settings) { error = "Invalid project mastering settings."; return false; }
        parsed.mastering = *settings;
    }
    if (rootObject->hasProperty("fileNaming")) {   // REQ-24
        if (static_cast<int>(version) < 143) { error = "File naming requires format 143."; return false; }
        const auto value = rootObject->getProperty("fileNaming");
        const auto* object = value.getDynamicObject();
        if (object == nullptr) { error = "Invalid file naming settings."; return false; }
        FileNaming n;
        for (const auto& [key, into] : {std::pair{"take", &n.take}, {"loop", &n.loop}, {"render", &n.render}, {"export", &n.exportName},
                                        {"stem", &n.stem}, {"stemsFolder", &n.stemsFolder}, {"takesFolder", &n.takesFolder}}) {
            if (!object->getProperty(key).isString()) { error = "Invalid file naming settings."; return false; }
            *into = object->getProperty(key).toString();
        }
        if (!n.valid()) { error = "A file-naming pattern is too long."; return false; }
        parsed.fileNaming = n;
    }
    if (rootObject->hasProperty("sync")) {   // P0 WS-2
        if (static_cast<int>(version) < 132) { error = "The project sync source requires format 132."; return false; }
        const auto value = rootObject->getProperty("sync");
        const auto source = value.isString() ? SyncSettings::sourceFromId(value.toString()) : std::nullopt;
        if (!source) { error = "Invalid project sync source."; return false; }
        parsed.sync.source = *source;
    }
    if (rootObject->hasProperty("automationLinks")) {   // T1-07
        if (static_cast<int>(version) < 135) { error = "Linked automation clips require format 135."; return false; }
        const auto* o = rootObject->getProperty("automationLinks").getDynamicObject();
        const auto* clips = o != nullptr ? o->getProperty("clips").getArray() : nullptr;
        const auto* stamps = o != nullptr ? o->getProperty("stamps").getArray() : nullptr;
        if (clips == nullptr || stamps == nullptr || clips->size() > static_cast<int>(automation_links::maxClips) || stamps->size() > static_cast<int>(automation_links::maxStamps)) {
            error = "Invalid linked automation clips."; return false;
        }
        for (const auto& item : *clips) {
            auto clip = automation_clips::fromVar(item);
            if (!clip) { error = "Invalid linked automation clip."; return false; }
            parsed.automationLinks.pool.push_back(std::move(*clip));
        }
        for (const auto& item : *stamps) {
            const auto* v = item.getDynamicObject();
            const auto number = [&](const char* key) { const auto x = v != nullptr ? v->getProperty(key) : juce::var(); return x.isInt() || x.isInt64() || x.isDouble(); };
            if (v == nullptr || !v->getProperty("clip").isString() || !number("start") || !number("span") || !number("repeats") || !number("low") || !number("high")) {
                error = "Invalid linked automation stamp."; return false;
            }
            automation_links::Stamp s;
            s.clip = v->getProperty("clip").toString().toStdString();
            s.start = static_cast<juce::int64>(v->getProperty("start")); s.span = static_cast<juce::int64>(v->getProperty("span"));
            s.repeats = static_cast<int>(v->getProperty("repeats"));
            s.low = static_cast<float>(static_cast<double>(v->getProperty("low"))); s.high = static_cast<float>(static_cast<double>(v->getProperty("high")));
            if (v->hasProperty("instance")) {
                if (!parseInstanceId(v->getProperty("instance"), s.instance) || !v->getProperty("parameterId").isString()) { error = "Invalid linked automation stamp plugin."; return false; }
                s.parameterId = v->getProperty("parameterId").toString().toStdString();
            } else {
                const auto id = v->getProperty("track").isString() ? library::parseId<TrackKind>(v->getProperty("track").toString().toStdString()) : std::nullopt;
                if (!id || !number("parameter")) { error = "Invalid linked automation stamp track."; return false; }
                s.track = id->value; s.parameter = static_cast<automation::Parameter>(static_cast<int>(v->getProperty("parameter")));
            }
            parsed.automationLinks.stamps.push_back(std::move(s));
        }
        if (!parsed.automationLinks.valid()) { error = "The linked automation clips are out of range."; return false; }
    }
    if (rootObject->hasProperty("controllerMappings")) {   // P0-03
        if (static_cast<int>(version) < 67) { error = "MIDI controller mappings require format 67."; return false; }
        const auto* list = rootObject->getProperty("controllerMappings").getArray();
        if (list == nullptr || list->size() > static_cast<int>(controller_map::maxMappings)) { error = "Invalid MIDI controller mappings."; return false; }
        for (const auto& item : *list) {
            const auto* o = item.getDynamicObject();
            const auto kind = o != nullptr && o->getProperty("target").isString() ? controller_map::kindNamed(o->getProperty("target").toString()) : std::nullopt;
            if (!kind || !o->getProperty("channel").isInt() || !o->getProperty("controller").isInt()
                || (o->hasProperty("slot") && !o->getProperty("slot").isInt()) || (o->hasProperty("track") && !o->getProperty("track").isString())) {
                error = "Invalid MIDI controller mapping."; return false;
            }
            controller_map::Mapping m;
            m.channel = static_cast<int>(o->getProperty("channel")); m.controller = static_cast<int>(o->getProperty("controller"));
            m.target.kind = *kind;
            if (*kind == controller_map::Kind::macro && static_cast<int>(version) < 68) { error = "A MIDI control mapped to a rack macro requires format 68."; return false; }
            if (*kind == controller_map::Kind::synth && static_cast<int>(version) < 148) { error = "A MIDI control mapped to a synth setting requires format 148."; return false; }
            if (*kind == controller_map::Kind::clip && static_cast<int>(version) < 72) { error = "A MIDI control mapped to a Session clip requires format 72."; return false; }
            if ((*kind == controller_map::Kind::pluginParameter || o->hasProperty("instance") || o->hasProperty("parameterId")) && static_cast<int>(version) < 69) {
                error = "A MIDI control mapped to a plugin parameter requires format 69."; return false;
            }
            if (o->hasProperty("instance") && !parseInstanceId(o->getProperty("instance"), m.target.instance)) { error = "Invalid MIDI controller mapping plugin."; return false; }
            if (o->hasProperty("parameterId")) {
                if (!o->getProperty("parameterId").isString()) { error = "Invalid MIDI controller mapping parameter."; return false; }
                m.target.parameterId = o->getProperty("parameterId").toString().toStdString();
            }
            if (o->hasProperty("source")) {   // format 73
                const auto named = o->getProperty("source").isString() ? controller_map::sourceNamed(o->getProperty("source").toString()) : std::nullopt;
                if (!named) { error = "Invalid MIDI controller mapping source."; return false; }
                if (*named == controller_map::Source::note && static_cast<int>(version) < 73) { error = "A MIDI control mapped from a note requires format 73."; return false; }
                m.source = *named;
            }
            if (o->hasProperty("slot")) m.target.slot = static_cast<int>(o->getProperty("slot"));
            if (o->hasProperty("track")) {
                const auto id = library::parseId<TrackKind>(o->getProperty("track").toString().toStdString());
                if (!id) { error = "Invalid MIDI controller mapping track."; return false; }
                m.target.track = id->value;
            }
            if (o->hasProperty("options") && static_cast<int>(version) < 75) {
                error = "Plugin MIDI control options require format 75."; return false;
            }
            const auto options = controller_map::readOptions(*o);
            if (!options) { error = "Invalid MIDI control options."; return false; }
            if (static_cast<int>(version) < 98
                && (options->pickup || (m.target.kind != controller_map::Kind::pluginParameter
                                        && *options != controller_map::ControlOptions{}))) {
                error = "Pickup and advanced track MIDI control options require format 98.";
                return false;
            }
            m.options = *options;
            parsed.controllerMappings.push_back(std::move(m));
        }
        if (!controller_map::validTable(parsed.controllerMappings, maxSessionScenes, maxReturns)) { error = "The MIDI controller mappings are out of range."; return false; }
    }
    if (rootObject->hasProperty("tuning")) {   // MIDI-09
        if (static_cast<int>(version) < 54) { error = "Project tunings require format 54."; return false; }
        const auto value = rootObject->getProperty("tuning");
        const auto* object = value.getDynamicObject();
        const auto* cents = object ? object->getProperty("cents").getArray() : nullptr;
        if (!object || !object->getProperty("name").isString() || !cents || cents->isEmpty()) { error = "Invalid project tuning."; return false; }
        ProjectTuning tuning;
        tuning.name = object->getProperty("name").toString().toStdString();
        for (const auto& c : *cents) {
            if (!(c.isDouble() || c.isInt() || c.isInt64())) { error = "Invalid project tuning."; return false; }
            tuning.cents.push_back(static_cast<double>(c));
        }
        if (object->hasProperty("mapping")) {   // MIDI-09 part 3
            if (static_cast<int>(version) < 55) { error = "Tuning keyboard mappings require format 55."; return false; }
            const auto mv = object->getProperty("mapping");
            const auto* m = mv.getDynamicObject();
            const auto* keys = m ? m->getProperty("keys").getArray() : nullptr;
            const auto whole = [](const juce::var& v) { return v.isInt() || v.isInt64(); };
            if (!m || !m->getProperty("name").isString() || !keys || !(m->getProperty("referenceHz").isDouble() || whole(m->getProperty("referenceHz")))) {
                error = "Invalid tuning keyboard mapping."; return false;
            }
            KeyboardMapping mapping;
            mapping.name = m->getProperty("name").toString().toStdString();
            int* fields[] = {&mapping.size, &mapping.first, &mapping.last, &mapping.middle, &mapping.reference, &mapping.octaveDegree};
            const char* names[] = {"size", "first", "last", "middle", "reference", "octaveDegree"};
            for (int i = 0; i < 6; ++i) {
                const auto v = m->getProperty(names[i]);
                if (!whole(v)) { error = "Invalid tuning keyboard mapping."; return false; }
                *fields[i] = static_cast<int>(v);
            }
            mapping.referenceHz = static_cast<double>(m->getProperty("referenceHz"));
            if (keys->size() > KeyboardMapping::maxSize) { error = "Invalid tuning keyboard mapping."; return false; }
            for (const auto& k : *keys) {
                if (!whole(k)) { error = "Invalid tuning keyboard mapping."; return false; }
                mapping.keys.push_back(static_cast<int>(k));
            }
            if (mapping.isDefault()) { error = "Invalid tuning keyboard mapping."; return false; }
            tuning.mapping = std::move(mapping);
        }
        if (tuning.name.empty() || !tuning.valid()) { error = "The project tuning is out of range."; return false; }
        parsed.tuning = std::move(tuning);
    }
    parsed.synthPreset = static_cast<int>(synthPreset);
    if (parsed.synthPreset < 0 || parsed.synthPreset >= presetCount) {   // before it indexes the presets
        error = "Project settings are outside the supported range."; return false;
    }
    parsed.synthPatch = presets[static_cast<std::size_t>(parsed.synthPreset)];
    if (rootObject->hasProperty("synthPatch")) {
        if (formatVersion < 119) { error = "A live synth custom patch requires format 119."; return false; }
        if (formatVersion < 145 && rootObject->getProperty("synthPatch").hasProperty("resonance")) { error = "A synth patch's filter settings require format 145."; return false; }
        if (formatVersion < 146 && rootObject->getProperty("synthPatch").hasProperty("modSource1")) { error = "A synth patch's LFO and modulation settings require format 146."; return false; }
        if (formatVersion < 147 && rootObject->getProperty("synthPatch").hasProperty("fxDrive")) { error = "A synth patch's effects require format 147."; return false; }
        if (formatVersion < 157 && rootObject->getProperty("synthPatch").hasProperty(user_synth::operatorsKey)) { error = "An operator FM synth patch requires format 157."; return false; }
        const auto loaded = user_synth::fromVar(rootObject->getProperty("synthPatch"));
        if (!loaded || loaded->base != parsed.synthPreset) {
            error = "Invalid live synth custom patch."; return false;
        }
        parsed.synthUsesCustom = true;
        parsed.synthPatch = loaded->patch;
    }
    if ((rootObject->hasProperty("synthDrum") && !rack::detail::drumFromVar(rootObject->getProperty("synthDrum"), parsed.synthDrum))
        || (rootObject->hasProperty("synthStrings") && !rack::detail::stringsFromVar(rootObject->getProperty("synthStrings"), parsed.synthStrings))) {
        error = "Invalid live synth drum or string settings."; return false;   // format 60
    }
    const auto masterGain = rootObject->getProperty("masterGain");
    if (masterGain.isDouble() || masterGain.isInt()) {
        parsed.masterGain = static_cast<float>(static_cast<double>(masterGain));
        if (!validMasterGain(parsed.masterGain)) { error = "The project's master volume is out of range."; return false; }
    } else if (!masterGain.isVoid()) {
        error = "The project's master volume is invalid."; return false;
    }
    const auto crossfadePosition = rootObject->getProperty("crossfadePosition");
    if (!crossfadePosition.isVoid()) {
        if (formatVersion < 101) { error = "Session crossfader position requires format 101."; return false; }
        const auto position = static_cast<double>(crossfadePosition);
        if ((!crossfadePosition.isDouble() && !crossfadePosition.isInt()) || !validCrossfadePosition(static_cast<float>(position))) {
            error = "The project's Session crossfader position is out of range."; return false;
        }
        parsed.crossfadePosition = static_cast<float>(position);
    }
    const auto recordingValue = rootObject->getProperty("recording");
    if (!recordingValue.isVoid()) {
        auto* recordingObject = recordingValue.getDynamicObject();
        const auto metronome = recordingValue.getProperty("metronome", juce::var());
        const auto volume = recordingValue.getProperty("metronomeVolume", juce::var());
        const auto countIn = recordingValue.getProperty("countInBars", juce::var());
        const auto offset = recordingValue.getProperty("latencyOffsetMs", juce::var());
        const auto replace = recordingValue.getProperty("replace", juce::var());
        if (recordingObject == nullptr || !metronome.isBool() || !(volume.isDouble() || volume.isInt()) || !countIn.isInt()
            || !offset.isInt() || !replace.isBool()) {
            error = "The project's recording settings are invalid."; return false;
        }
        parsed.recording.metronome = static_cast<bool>(metronome);
        parsed.recording.metronomeVolume = static_cast<float>(static_cast<double>(volume));
        parsed.recording.countInBars = static_cast<int>(countIn);
        parsed.recording.latencyOffsetMs = static_cast<int>(offset);
        parsed.recording.replace = static_cast<bool>(replace);
        // Added with Song-view audio takes; older projects leave them out.
        const auto audioOffset = recordingValue.getProperty("audioLatencyOffsetMs", juce::var());
        const auto punch = recordingValue.getProperty("punch", juce::var());
        if ((!audioOffset.isVoid() && !audioOffset.isInt()) || (!punch.isVoid() && !punch.isBool())) {
            error = "The project's recording settings are invalid."; return false;
        }
        if (!audioOffset.isVoid()) parsed.recording.audioLatencyOffsetMs = static_cast<int>(audioOffset);
        if (!punch.isVoid()) parsed.recording.punch = static_cast<bool>(punch);
        if (!parsed.recording.valid()) { error = "The project's recording settings are out of range."; return false; }
    }
    if (formatVersion < 3) {
        for (auto& track : parsed.trackSettings) track.preset = parsed.synthPreset;
    } else {
        const auto settingsValue = rootObject->getProperty("trackSettings");
        const auto* settings = settingsValue.getArray();
        if (settings == nullptr || settings->size() != trackCount) {
            error = fixedGrid ? "Project must contain four track settings."
                              : "Project track settings do not match its clips."; return false;
        }
        for (int i = 0; i < trackCount; ++i) {
            const auto* object = (*settings)[i].getDynamicObject();
            if (object == nullptr) { error = "Invalid track settings."; return false; }
            const auto p = object->getProperty("preset"), g = object->getProperty("gain"),
                pan = object->getProperty("pan"), mute = object->getProperty("mute"),
                solo = object->getProperty("solo");
            if (!p.isInt() || !(g.isDouble() || g.isInt()) || !(pan.isDouble() || pan.isInt())
                || !mute.isBool() || !solo.isBool()) {
                error = "Invalid track settings."; return false;
            }
            auto& track = parsed.trackSettings[static_cast<std::size_t>(i)];
            track = {static_cast<int>(p), static_cast<float>(g), static_cast<float>(pan),
                static_cast<bool>(mute), static_cast<bool>(solo)};
            if (object->hasProperty("groove")) {   // MIDI-05: a groove every MIDI clip on the track plays
                if (formatVersion < 131) { error = "A track groove requires format 131."; return false; }
                if (!readTrackGroove(object->getProperty("groove"), track)) { error = "A project track has an invalid groove."; return false; }
            }
            if (object->hasProperty("followChords")) {   // REQ-41: the track follows the chord track from these chords
                if (formatVersion < 165) { error = "A track that follows the chord track requires format 165."; return false; }
                std::vector<timeline::SongChord> written;
                if (!readSongChords(object->getProperty("followChords"), written, error)) return false;
                track.follow = std::make_shared<const std::vector<timeline::SongChord>>(std::move(written));
            }
            if (object->hasProperty("userPatch")) {   // PARITY-15: a saved user patch on the track's synth
                if (formatVersion < 125) { error = "A track's user synth patch requires format 125."; return false; }
                if (formatVersion < 130 && object->getProperty("userPatch").hasProperty(user_synth::tableKey)) { error = "A user wavetable requires format 130."; return false; }
                if (formatVersion < 145 && object->getProperty("userPatch").hasProperty("resonance")) { error = "A synth patch's filter settings require format 145."; return false; }
                if (formatVersion < 146 && object->getProperty("userPatch").hasProperty("modSource1")) { error = "A synth patch's LFO and modulation settings require format 146."; return false; }
                if (formatVersion < 147 && object->getProperty("userPatch").hasProperty("fxDrive")) { error = "A synth patch's effects require format 147."; return false; }
                if (formatVersion < 157 && object->getProperty("userPatch").hasProperty(user_synth::operatorsKey)) { error = "An operator FM synth patch requires format 157."; return false; }
                const auto loaded = user_synth::fromVar(object->getProperty("userPatch"));
                if (!loaded || loaded->base != track.preset) { error = "Invalid track user synth patch."; return false; }
                track.usesCustomPatch = true;
                track.customPatch = loaded->patch;
            }
            if (object->hasProperty("stereoWidth")) {
                const auto value = object->getProperty("stereoWidth");
                const auto width = static_cast<double>(value);
                if ((!value.isDouble() && !value.isInt()) || !std::isfinite(width) || width < 0.0 || width > 2.0) {
                    error = "Invalid track stereo width.";
                    return false;
                }
                track.stereoWidth = static_cast<float>(width);
            }
            if (object->hasProperty("splitPan")) {
                const auto split = object->getProperty("splitPan");
                const auto left = split.getProperty("left", {}), right = split.getProperty("right", {});
                const auto enabled = split.getProperty("enabled", {});
                if ((!left.isDouble() && !left.isInt()) || (!right.isDouble() && !right.isInt()) || !enabled.isBool()
                    || !SplitPanSettings::validPan(static_cast<double>(left)) || !SplitPanSettings::validPan(static_cast<double>(right))) {
                    error = "Invalid track split stereo pan.";
                    return false;
                }
                track.splitPan = {static_cast<float>(left), static_cast<float>(right), static_cast<bool>(enabled)};
            }
            if (object->hasProperty("delayMs")) {
                const auto value = object->getProperty("delayMs");
                const auto delay = static_cast<double>(value);
                if ((!value.isDouble() && !value.isInt()) || !std::isfinite(delay) || delay < -maxTrackDelayMs || delay > maxTrackDelayMs) {
                    error = "Invalid track delay.";
                    return false;
                }
                track.delayMs = static_cast<float>(delay);
            }
            if (object->hasProperty("invertPolarity")) {
                const auto inverted = object->getProperty("invertPolarity");
                if (!inverted.isBool()) { error = "Invalid track polarity."; return false; }
                track.invertPolarity = static_cast<bool>(inverted);
            }
            if (object->hasProperty("crossfade")) {
                if (formatVersion < 101) { error = "Session crossfader assignments require format 101."; return false; }
                const auto side = object->getProperty("crossfade");
                if (!side.isString()) { error = "Invalid track crossfader assignment."; return false; }
                const auto parsedSide = crossfadeSideNamed(side.toString().toStdString());
                if (!parsedSide || *parsedSide == CrossfadeSide::off) { error = "Invalid track crossfader assignment."; return false; }
                track.crossfade = *parsedSide;
            }
            if (object->hasProperty("instrument")) {
                const auto instrument = object->getProperty("instrument");
                if (!instrument.isInt()) { error = "Invalid instrument type."; return false; }
                track.instrument = static_cast<int>(instrument);
            }
            const auto frozenScene=object->getProperty("freezeScene");
            if(!frozenScene.isVoid() && !frozenScene.isInt()){error="Invalid frozen track.";return false;}
            if(frozenScene.isInt())track.freezeScene=static_cast<int>(frozenScene);
            // Recording settings are optional: projects saved before them have none (not armed, input 1, monitoring automatic).
            const auto armed = object->getProperty("armed"), input = object->getProperty("input"),
                stereoInput = object->getProperty("stereoInput"), monitor = object->getProperty("monitor");
            if ((!armed.isVoid() && !armed.isBool()) || (!input.isVoid() && !input.isInt())
                || (!stereoInput.isVoid() && !stereoInput.isBool()) || (!monitor.isVoid() && !monitor.isInt())) {
                error = "Invalid track recording settings."; return false;
            }
            if (armed.isBool()) track.armed = static_cast<bool>(armed);
            if (input.isInt()) track.input = static_cast<int>(input);
            if (formatVersion < 87 && isInternalInput(track.input)) { error = "Invalid track recording settings."; return false; }   // internal audio inputs arrived in format 86
            if (stereoInput.isBool()) track.stereoInput = static_cast<bool>(stereoInput);
            if (monitor.isInt()) track.monitor = static_cast<int>(monitor);
            if (object->hasProperty("recordMode")) {
                const auto mode = object->getProperty("recordMode");
                if (formatVersion < 170 || !mode.isInt() || static_cast<int>(mode) < 1 || static_cast<int>(mode) > static_cast<int>(TrackRecordMode::audio)) {
                    error = "Invalid track recording settings."; return false;
                }
                track.recordMode = static_cast<TrackRecordMode>(static_cast<int>(mode));
            }
            if (formatVersion >= 74) {
                const auto midiInputSource = object->getProperty("midiInputSource");
                const auto midiInputChannel = object->getProperty("midiInputChannel");
                if (!midiInputSource.isInt() || !midiInputChannel.isInt()) { error = "Invalid track MIDI input route."; return false; }
                track.midiInputSource = static_cast<int>(midiInputSource);
                track.midiInputChannel = static_cast<int>(midiInputChannel);
            }
            if (object->hasProperty("auxSource") || object->hasProperty("auxBus")) {
                const auto id = object->getProperty("auxSource");
                const auto bus = object->getProperty("auxBus");
                const auto source = id.isString() ? library::parseId<TrackKind>(id.toString().toStdString()) : std::nullopt;
                if (formatVersion < 89 || !source || !bus.isInt()) {
                    error = "Invalid instrument auxiliary input."; return false;
                }
                track.auxInput = {TrackId{source->value}, static_cast<int>(bus)};
            }
            // Absent before version 19: the master. Checked against the buses with the rest of the project.
            if (object->hasProperty("vca")) {   // format 88: the VCA fader this track follows
                const auto vca = object->getProperty("vca");
                if (formatVersion < 88 || !vca.isInt() || static_cast<int>(vca) < 0 || static_cast<int>(vca) >= maxVcas) { error = "Invalid track VCA fader."; return false; }
                track.vca = static_cast<int>(vca);
            }
            const auto output = object->getProperty("output");
            if ((formatVersion >= 19 && !output.isInt()) || (!output.isVoid() && !output.isInt())) { error = "Invalid track output."; return false; }
            if (output.isInt()) track.output = static_cast<int>(output);
            if (formatVersion < 76 && isHardwareTrackOutput(track.output)) {
                error = "Direct hardware track outputs require format 76.";
                return false;
            }
            if (formatVersion >= 62 && object->hasProperty("midiOut")) {
                const auto midiValue = object->getProperty("midiOut");
                const auto* midi = midiValue.getDynamicObject();
                if (midi == nullptr) { error = "Invalid track MIDI output target."; return false; }
                const auto device = midi->getProperty("device"), deviceName = midi->getProperty("deviceName"),
                    channel = midi->getProperty("channel"), clock = midi->getProperty("clock"),
                    program = midi->getProperty("programChange"), offset = midi->getProperty("offsetMs");
                if (!device.isString() || !deviceName.isString() || !channel.isInt() || !clock.isBool()
                    || !program.isBool() || !(offset.isDouble() || offset.isInt())) {
                    error = "Invalid track MIDI output target."; return false;
                }
                track.midiOut = {device.toString(), deviceName.toString(), static_cast<int>(channel),
                    static_cast<bool>(clock), static_cast<bool>(program), static_cast<double>(offset)};
                if (midi->hasProperty("timecode")) {
                    const auto timecode = midi->getProperty("timecode");
                    if (formatVersion < 144 || !timecode.isBool()) { error = "Invalid track MIDI output target."; return false; }
                    track.midiOut.sendTimecode = static_cast<bool>(timecode);
                }
            }
            if (formatVersion >= 78 && object->hasProperty("midiFx") && !midiFxFromVar(object->getProperty("midiFx"), track.midiFx)) {
                error = "Invalid track MIDI FX chain."; return false;
            }
            // Sends are optional (absent before version 15: all off); when present there is one [level, pre] per
            // return slot (A-D before version 23, where any more must be off). A send to a slot not in use is
            // refused with the rest of the project.
            if (object->hasProperty("sends")) {
                const auto sendsValue = object->getProperty("sends");
                const auto* sends = sendsValue.getArray();
                const int slots = sends == nullptr ? 0 : sends->size();
                if (sends == nullptr || (slots != maxReturns && (formatVersion >= 23 || slots != defaultReturns))) { error = "Invalid track sends."; return false; }
                for (int r = 0; r < slots; ++r) {
                    const auto* send = (*sends)[r].getArray();
                    if (send == nullptr || send->size() != 2 || !((*send)[0].isDouble() || (*send)[0].isInt()) || !(*send)[1].isBool()) {
                        error = "Invalid track sends."; return false;
                    }
                    track.send[static_cast<std::size_t>(r)] = static_cast<float>(static_cast<double>((*send)[0]));
                    track.sendPre[static_cast<std::size_t>(r)] = static_cast<bool>((*send)[1]);
                }
            }
            if ((object->hasProperty("drum") && !rack::detail::drumFromVar(object->getProperty("drum"), track.drum))
                || (object->hasProperty("strings") && !rack::detail::stringsFromVar(object->getProperty("strings"), track.strings))) {
                error = "Invalid track drum or string settings."; return false;   // format 59
            }
            if (!track.valid()) { error = "Track settings outside supported range."; return false; }
            const auto name = object->getProperty("name"), colour = object->getProperty("colour");
            if (name.isString()) parsed.trackNames[static_cast<std::size_t>(i)] = name.toString().substring(0, 64);
            if (colour.isInt()) parsed.trackColours[static_cast<std::size_t>(i)] = juce::jlimit(0, 255, static_cast<int>(colour));
            if (object->hasProperty("notes")) {
                const auto notes = object->getProperty("notes");
                if (!notes.isString() || notes.toString().length() > timeline::maxNoteCharacters) { error = "Invalid track notes."; return false; }
                if (static_cast<std::size_t>(i) < parsed.trackNotes.size()) parsed.trackNotes[static_cast<std::size_t>(i)] = notes.toString();
            }
            if (const auto* list = object->getProperty("articulations").getArray()) {
                std::vector<Articulation> read;
                for (const auto& entry : *list) read.push_back({entry.getProperty("name", {}).toString(), static_cast<int>(entry.getProperty("key", -1))});
                if (!articulations::valid(read)) { error = "Invalid articulation list."; return false; }
                if (static_cast<std::size_t>(i) < parsed.articulations.size()) parsed.articulations[static_cast<std::size_t>(i)] = std::move(read);
            }
        }
    }
    if (const auto* names = rootObject->getProperty("sceneNames").getArray())
        for (int i = 0; i < juce::jmin(sceneCount, names->size()); ++i)
            if ((*names)[i].isString()) parsed.sceneNames[static_cast<std::size_t>(i)] = (*names)[i].toString().substring(0, 64);
    if (rootObject->hasProperty("sceneFollows")) {
        const auto* follows = rootObject->getProperty("sceneFollows").getArray();
        if (formatVersion < 47 || follows == nullptr || follows->size() != sceneCount) { error = "Scene follow actions are invalid."; return false; }
        for (int i = 0; i < sceneCount; ++i) {
            const auto* entry = (*follows)[i].getDynamicObject();
            const auto action = entry != nullptr && entry->getProperty("action").isString()
                ? followActionNamed(entry->getProperty("action").toString().toStdString()) : std::nullopt;
            const auto bars = entry != nullptr ? entry->getProperty("bars") : juce::var{};
            if (!action || !bars.isInt()) { error = "Scene follow actions are invalid."; return false; }
            SceneFollow f{*action, static_cast<int>(bars)};
            if (entry->hasProperty("actionB") || entry->hasProperty("chance")) {   // format 102
                if (formatVersion < 102) { error = "Scene A/B follow actions require format 102."; return false; }
                const auto b = entry->getProperty("actionB").isString()
                    ? followActionNamed(entry->getProperty("actionB").toString().toStdString()) : std::nullopt;
                const auto chance = entry->getProperty("chance");
                if (!b || !chance.isInt()) { error = "Scene follow actions are invalid."; return false; }
                f.actionB = *b;
                f.chanceA = static_cast<int>(chance);
            }
            if (!f.valid()) { error = "Scene follow actions are invalid."; return false; }
            parsed.sceneFollows[static_cast<std::size_t>(i)] = f;
        }
    }
    if (rootObject->hasProperty("sceneTriggers")) {   // format 96
        const auto* triggers = rootObject->getProperty("sceneTriggers").getArray();
        if (formatVersion < 96 || triggers == nullptr || triggers->size() != sceneCount) { error = "Scene tempo triggers are invalid."; return false; }
        for (int i = 0; i < sceneCount; ++i) {
            const auto* entry = (*triggers)[i].getDynamicObject();
            const auto tempo = entry != nullptr ? entry->getProperty("tempo") : juce::var{};
            const auto numerator = entry != nullptr ? entry->getProperty("numerator") : juce::var{};
            const auto denominator = entry != nullptr ? entry->getProperty("denominator") : juce::var{};
            if (!(tempo.isInt() || tempo.isDouble()) || !numerator.isInt() || !denominator.isInt()) { error = "Scene tempo triggers are invalid."; return false; }
            SceneTrigger t{static_cast<double>(tempo), static_cast<int>(numerator), static_cast<int>(denominator)};
            if (!t.valid()) { error = "Scene tempo triggers are invalid."; return false; }
            if (formatVersion < 112 && (tempo.isDouble() || !t.fitsFormat96())) { error = "This scene tempo requires format 112."; return false; }
            parsed.sceneTriggers[static_cast<std::size_t>(i)] = t;
        }
    }
    for (int i = 0; i < 16; ++i) {
        if (!(*steps)[i].isBool()) { error = "Project step pattern is invalid."; return false; }
        parsed.stepPattern[static_cast<std::size_t>(i)] = static_cast<bool>((*steps)[i]);
    }
    if (formatVersion >= 2) {
        const auto pitchesValue = rootObject->getProperty("stepPitches");
        const auto velocitiesValue = rootObject->getProperty("stepVelocities");
        const auto* pitches = pitchesValue.getArray();
        const auto* velocities = velocitiesValue.getArray();
        if (pitches == nullptr || velocities == nullptr
            || pitches->size() != static_cast<int>(parsed.stepPitches.size())
            || velocities->size() != static_cast<int>(parsed.stepVelocities.size())) {
            error = "Project step note data is missing or invalid."; return false;
        }
        for (int i = 0; i < 16; ++i) {
            if (!(*pitches)[i].isInt() || !(*velocities)[i].isInt()) {
                error = "Project step note data is invalid."; return false;
            }
            parsed.stepPitches[static_cast<std::size_t>(i)] = static_cast<int>((*pitches)[i]);
            parsed.stepVelocities[static_cast<std::size_t>(i)] = static_cast<int>((*velocities)[i]);
        }
    }

    if (rootObject->hasProperty("drumPaths")) {
        const auto kitsValue = rootObject->getProperty("drumPaths");
        const auto* kits = kitsValue.getArray();
        if (kits == nullptr || kits->size() != trackCount) { error = "Invalid drum kits."; return false; }
        for (int t = 0; t < trackCount; ++t) {
            const auto* pads = (*kits)[t].getArray();
            // A kit saved before format 83 has eight pads; the other eight stay empty.
            if (pads == nullptr || !drumPadListSizeOk(pads->size(), static_cast<int>(version))) { error = "Invalid drum pads."; return false; }
            for (int p = 0; p < pads->size(); ++p) {
                if (!(*pads)[p].isString()) { error = "Invalid drum sample path."; return false; }
                parsed.drumPaths[static_cast<std::size_t>(t)][static_cast<std::size_t>(p)] = (*pads)[p].toString();
            }
        }
    }
    if (static_cast<int>(version) >= 33) {
        const auto value = rootObject->getProperty("drumSlices");
        const auto* kits = value.getArray();
        if (!kits || kits->size() != trackCount) { error = "Invalid drum slice kits."; return false; }
        for (int t = 0; t < trackCount; ++t) {
            const auto* pads = (*kits)[t].getArray();
            if (!pads || !drumPadListSizeOk(pads->size(), static_cast<int>(version))) { error = "Invalid drum slice pads."; return false; }
            for (int p = 0; p < pads->size(); ++p) {
                const auto* range = (*pads)[p].getArray();
                if (!range || range->size() != 2 || !(*range)[0].isInt() || !(*range)[1].isInt()) { error = "Invalid drum slice frames."; return false; }
                parsed.drumSlices[t][p] = {static_cast<int>((*range)[0]), static_cast<int>((*range)[1])};
                if (!parsed.drumSlices[t][p].valid() || (!parsed.drumSlices[t][p].whole() && parsed.drumPaths[t][p].isEmpty())) { error = "Invalid drum slice range."; return false; }
            }
        }
    }
    if (rootObject->hasProperty("drumPads")) {   // format 83
        const auto value = rootObject->getProperty("drumPads");
        const auto* banks = value.getArray();
        if (banks == nullptr || banks->size() != trackCount) { error = "Invalid drum pad settings."; return false; }
        const auto number = [](const juce::var& v, float& out) { if (!(v.isInt() || v.isInt64() || v.isDouble())) return false; out = static_cast<float>(static_cast<double>(v)); return std::isfinite(out); };
        for (int t = 0; t < trackCount; ++t) {
            const auto* pads = (*banks)[t].getArray();
            if (pads == nullptr || !drumPadListSizeOk(pads->size(), 91) ) { error = "Invalid drum pad settings."; return false; }
            for (int p = 0; p < pads->size(); ++p) {
                const auto* o = (*pads)[p].getDynamicObject();
                DrumPadSettings s;
                if (o == nullptr || !o->getProperty("reverse").isBool() || !o->getProperty("filter").isInt() || !o->getProperty("choke").isInt()
                    || !number(o->getProperty("volume"), s.volume) || !number(o->getProperty("pan"), s.pan) || !number(o->getProperty("tune"), s.tune)
                    || !number(o->getProperty("attackMs"), s.attackMs) || !number(o->getProperty("decayMs"), s.decayMs) || !number(o->getProperty("sustain"), s.sustain)
                    || !number(o->getProperty("releaseMs"), s.releaseMs) || !number(o->getProperty("cutoff"), s.cutoff)) { error = "Invalid drum pad settings."; return false; }
                s.reverse = static_cast<bool>(o->getProperty("reverse")); s.filter = static_cast<int>(o->getProperty("filter")); s.choke = static_cast<int>(o->getProperty("choke"));
                if (o->hasProperty("layerOf")) {   // format 84
                    if (!o->getProperty("layerOf").isInt() || !o->getProperty("velMin").isInt() || !o->getProperty("velMax").isInt()) { error = "Invalid drum pad settings."; return false; }
                    s.layerOf = static_cast<int>(o->getProperty("layerOf")); s.velMin = static_cast<int>(o->getProperty("velMin")); s.velMax = static_cast<int>(o->getProperty("velMax"));
                }
                if (o->hasProperty("output")) {   // format 97
                    if (!o->getProperty("output").isInt()) { error = "Invalid drum pad settings."; return false; }
                    s.output = static_cast<int>(o->getProperty("output"));
                }
                if (o->hasProperty("send")) {
                    const auto* levels = o->getProperty("send").getArray();
                    if (levels == nullptr || levels->size() != DrumPadSettings::sendCount || !number((*levels)[0], s.send[0])) { error = "Invalid drum pad settings."; return false; }
                    for (int k = 1; k < levels->size(); ++k) if (!number((*levels)[k], s.send[static_cast<std::size_t>(k)])) { error = "Invalid drum pad settings."; return false; }
                }
                if (o->hasProperty("keepLength")) s.keepLength = static_cast<bool>(o->getProperty("keepLength"));   // format 120
                if (o->hasProperty("stretch")) s.stretch = static_cast<float>(static_cast<double>(o->getProperty("stretch")));
                if (o->hasProperty("gate")) {   // format 90
                    if (!o->getProperty("gate").isBool()) { error = "Invalid drum pad settings."; return false; }
                    s.gate = static_cast<bool>(o->getProperty("gate"));
                }
                if (o->hasProperty("inserts")) {
                    const auto chain = drumPadInsertsFromVar(o->getProperty("inserts"));
                    if (formatVersion < 99 || !chain) { error = "Invalid drum pad insert FX."; return false; }
                    s.inserts = *chain;
                }
                if (!s.valid()) { error = "Invalid drum pad settings."; return false; }
                parsed.drumPads[static_cast<std::size_t>(t)][static_cast<std::size_t>(p)] = s;
            }
        }
    }
    for (int sceneIndex = 0; sceneIndex < sceneCount; ++sceneIndex) {
        const auto* tracks = (*scenes)[sceneIndex].getArray();
        if (tracks == nullptr || tracks->size() != trackCount) {
            error = fixedGrid ? "Each project scene must contain exactly four tracks."
                              : "Every project scene must contain one clip per track."; return false;
        }
        for (int trackIndex = 0; trackIndex < trackCount; ++trackIndex) {
            auto& clip = parsed.clips[static_cast<std::size_t>(sceneIndex)][static_cast<std::size_t>(trackIndex)];
            if (!parseProjectClip((*tracks)[trackIndex].getDynamicObject(), clip, error)) return false;
            if (formatVersion < 129 && clip.pattern->hasModulation()) { error = "MIDI clip envelopes require format 129."; return false; }
            if (formatVersion < 140 && clip.pattern->ccController != 1) { error = "A CC envelope on another controller requires format 140."; return false; }
        }
    }
    if (const auto placementsValue = rootObject->getProperty("placementClips"); !placementsValue.isVoid()) {
        const auto* placements = placementsValue.getArray();
        if (formatVersion < 24 || placements == nullptr || placements->size() > static_cast<int>(2 * timeline::maxRegions)) {
            error = "The project's Song clips are invalid."; return false;
        }
        for (const auto& item : *placements) {
            const auto* object = item.getDynamicObject();
            SessionProjectClip clip;
            std::uint64_t id{};
            if (!parseProjectClip(object, clip, error)) return false;
            if (formatVersion < 129 && clip.pattern->hasModulation()) { error = "MIDI clip envelopes require format 129."; return false; }
            if (formatVersion < 140 && clip.pattern->ccController != 1) { error = "A CC envelope on another controller requires format 140."; return false; }
            if (!parseInstanceId(object->getProperty("id"), id) || id == 0 || parsed.placementClips.count(id) != 0
                || !object->getProperty("name").isString() || clip.audioFilePath.isNotEmpty() || clip.link != 0) {
                error = "A Song clip is invalid."; return false;
            }
            clip.name = object->getProperty("name").toString();
            parsed.placementClips.emplace(id, std::move(clip));
        }
    }

    if (formatVersion >= 8) {
        if (!parseTimeline(rootObject->getProperty("timeline"), parsed.timeline, error, formatVersion >= 9, formatVersion >= 10, formatVersion < 32, formatVersion >= 35, formatVersion >= 36)) return false;
        for (const auto* list : {&parsed.timeline.regions, &parsed.timeline.frozenOriginals, &parsed.timeline.takes, &parsed.timeline.parked})
            for (const auto& region : *list)
                if (region.clip != 0 && (formatVersion < 24 || (formatVersion < 117 && list == &parsed.timeline.takes))) { error = "A timeline region names an invalid clip."; return false; }
        if (formatVersion < 110 && !parsed.timeline.versions.empty()) { error = "Track versions require format 110."; return false; }
        if (formatVersion < 123) {
            if (const auto* timelineObject = rootObject->getProperty("timeline").getDynamicObject();
                timelineObject != nullptr && timelineObject->hasProperty("playlists")) {
                error = "Track playlists require format 123."; return false;
            }
        }
        if (formatVersion < 111)
            for (const auto* list : {&parsed.timeline.regions, &parsed.timeline.frozenOriginals, &parsed.timeline.takes, &parsed.timeline.parked})
                for (const auto& region : *list)
                    if (!region.volumeEnvelope.empty() || !region.panEnvelope.empty()) { error = "Clip envelopes require format 111."; return false; }
        if (formatVersion < 113)
            for (const auto* list : {&parsed.timeline.regions, &parsed.timeline.frozenOriginals, &parsed.timeline.takes, &parsed.timeline.parked})
                for (const auto& region : *list)
                    if (region.volumeLoop != 0 || region.panLoop != 0) { error = "Envelope loops require format 113."; return false; }
        if (formatVersion < 124)
            for (const auto* list : {&parsed.timeline.regions, &parsed.timeline.frozenOriginals, &parsed.timeline.takes, &parsed.timeline.parked})
                for (const auto& region : *list)
                    if (!region.velocityEnvelope.empty() || !region.ccEnvelope.empty() || region.velocityLoop != 0 || region.ccLoop != 0) {
                        error = "MIDI velocity and CC clip envelopes require format 124."; return false;
                    }
        if (formatVersion < 140)
            for (const auto* list : {&parsed.timeline.regions, &parsed.timeline.frozenOriginals, &parsed.timeline.takes, &parsed.timeline.parked})
                for (const auto& region : *list)
                    if (region.ccController != 1) { error = "A CC envelope on another controller requires format 140."; return false; }
        if (formatVersion < 27)
            for (const auto* list : {&parsed.timeline.regions, &parsed.timeline.frozenOriginals, &parsed.timeline.takes, &parsed.timeline.parked})
                for (const auto& region : *list)
                    if (region.fadeInCurve != timeline::FadeCurve::linear || region.fadeOutCurve != timeline::FadeCurve::linear
                        || region.crossfadeCurve != timeline::FadeCurve::equalPower) { error = "A timeline region has a fade shape this project's format does not allow."; return false; }
    } else if (rootObject->hasProperty("arrangement")) {
        // Before version 8 the song was whole bars of Session clips. Each becomes a region at the same place.
        const auto songValue = rootObject->getProperty("arrangement");
        const auto* object = songValue.getDynamicObject();
        if (object == nullptr || !object->getProperty("lengthBars").isInt()) { error="Invalid arrangement."; return false; }
        const int bars = static_cast<int>(object->getProperty("lengthBars"));
        if (bars < 1 || bars > 128) { error = "Invalid arrangement length."; return false; }
        parsed.timeline.setLengthBars(bars);
        const auto regionsValue=object->getProperty("regions"); const auto* regions=regionsValue.getArray();
        if (regions==nullptr || regions->size()>128) { error="Invalid arrangement regions.";return false; }
        for (const auto& value : *regions) {
            const auto* r=value.getDynamicObject();
            if(r==nullptr || !r->getProperty("track").isInt() || !r->getProperty("scene").isInt()
                || !r->getProperty("startBar").isInt() || !r->getProperty("lengthBars").isInt()) { error="Invalid region.";return false; }
            const int track = static_cast<int>(r->getProperty("track")), scene = static_cast<int>(r->getProperty("scene"));
            const int startBar = static_cast<int>(r->getProperty("startBar")), lengthBars = static_cast<int>(r->getProperty("lengthBars"));
            // The old format kept every region inside the song and none overlapping; anything else is damage.
            if (track < 0 || track >= trackCount || scene < 0 || scene >= sceneCount || startBar < 0 || lengthBars < 1
                || startBar > bars - lengthBars
                || std::any_of(parsed.timeline.regions.begin(), parsed.timeline.regions.end(), [&](const timeline::Region& other) {
                       return other.row == track && other.start < static_cast<std::int64_t>(startBar + lengthBars) * timeline::ticksPerBar
                           && other.end() > static_cast<std::int64_t>(startBar) * timeline::ticksPerBar; })
                || !parsed.timeline.placeBars(track, scene, startBar, lengthBars)) {
                error="Overlapping or out-of-range arrangement region.";return false;
            }
        }
    }
    if (formatVersion >= 6) {
        const auto rackValue = rootObject->getProperty("plugins"); const auto* racks = rackValue.getArray();
        if (!racks || racks->size() != trackCount || !rackFromVar(rootObject->getProperty("masterPlugins"), parsed.masterPlugins)) { error="Invalid plugin racks"; return false; }
        for (int t=0;t<trackCount;++t) {
            auto& rack = parsed.plugins[t];
            if (!rackFromVar((*racks)[t], rack) || (formatVersion < 100 && !rack.padInserts.empty())) {
                error = "Invalid track plugin state"; return false;
            }
        }
        // Instrument layers arrived in format 44.
        if (formatVersion < 44) for (const auto& rack : parsed.plugins) if (!rack.layers.empty()) { error="Invalid plugin state"; return false; }
        // Layer velocity ranges arrived in format 45.
        if (formatVersion < 45) for (const auto& rack : parsed.plugins) for (const auto& layer : rack.layers)
            if (layer.lowVelocity != 1 || layer.highVelocity != 127 || layer.transpose != 0) { error="Invalid plugin state"; return false; }
        // Macro variations arrived in format 48.
        if (formatVersion < 48 && (!parsed.masterPlugins.macroVariations.empty()
            || std::any_of(parsed.plugins.begin(), parsed.plugins.end(), [](const PluginRackState& r) { return !r.macroVariations.empty(); }))) {
            error = "Macro variations require format 48."; return false;
        }
    }
    if (formatVersion < 49) for (const auto& scene : parsed.clips) for (const auto& clip : scene)
        if (clip.audioLoop) { error = "Looping Session audio clips require format 49."; return false; }
    if (formatVersion < 50) for (const auto& scene : parsed.clips) for (const auto& clip : scene)
        if (!clip.follow.isDefault()) { error = "Session clip follow actions require format 50."; return false; }
    if (formatVersion < 93) for (const auto& scene : parsed.clips) for (const auto& clip : scene)
        if (!clip.launch.isDefault()) { error = "Session clip launch settings require format 93."; return false; }
    if (formatVersion < 94) {
        for (const auto& scene : parsed.clips) for (const auto& clip : scene)
            if (clip.follow.hasDual() || clip.follow.action == FollowAction::again) { error = "Session clip A/B follow actions require format 94."; return false; }
        for (const auto& f : parsed.sceneFollows)
            if (f.action == FollowAction::again) { error = "The scene follow action \"again\" requires format 94."; return false; }
    }
    if (formatVersion < 102)
        for (const auto& f : parsed.sceneFollows)
            if (f.hasDual()) { error = "Scene A/B follow actions require format 102."; return false; }
    if (formatVersion < 103) {   // before 103 a rack held at most eight FX
        const auto tooMany = [](const PluginRackState& rack) { return rack.effects.size() > static_cast<std::size_t>(baseEffectSlots); };
        if (tooMany(parsed.masterPlugins) || std::any_of(parsed.plugins.begin(), parsed.plugins.end(), tooMany)
            || std::any_of(parsed.returnPlugins.begin(), parsed.returnPlugins.end(), tooMany) || std::any_of(parsed.busPlugins.begin(), parsed.busPlugins.end(), tooMany)) {
            error = "More than eight FX in a rack require format 103.";
            return false;
        }
    }
    {   // format 137: FX after the fader, on tracks only
        const auto post = [](const PluginRackState& rack) { return rack.postFader != 0; };
        if (formatVersion < 137 && std::any_of(parsed.plugins.begin(), parsed.plugins.end(), post)) { error = "Post-fader effects require format 137."; return false; }
        if (post(parsed.masterPlugins) || std::any_of(parsed.returnPlugins.begin(), parsed.returnPlugins.end(), post)
            || std::any_of(parsed.busPlugins.begin(), parsed.busPlugins.end(), post)) { error = "Only a track has post-fader effects."; return false; }
    }
    if (formatVersion < 104) {   // before 104 a macro had no LFO
        const auto hasLfo = [](const PluginRackState& rack) {
            return std::any_of(rack.macros.begin(), rack.macros.end(), [](const RackMacro& m) { return !m.lfo.isDefault(); });
        };
        if (hasLfo(parsed.masterPlugins) || std::any_of(parsed.plugins.begin(), parsed.plugins.end(), hasLfo)
            || std::any_of(parsed.returnPlugins.begin(), parsed.returnPlugins.end(), hasLfo) || std::any_of(parsed.busPlugins.begin(), parsed.busPlugins.end(), hasLfo)) {
            error = "A macro LFO requires format 104.";
            return false;
        }
    }
    if (formatVersion < 161) {   // before 161 no LFO ran at audio rate
        const auto hasFast = [](const PluginRackState& rack) {
            return std::any_of(rack.macros.begin(), rack.macros.end(), [](const RackMacro& m) { return m.lfo.fast; });
        };
        if (hasFast(parsed.masterPlugins) || std::any_of(parsed.plugins.begin(), parsed.plugins.end(), hasFast)
            || std::any_of(parsed.returnPlugins.begin(), parsed.returnPlugins.end(), hasFast) || std::any_of(parsed.busPlugins.begin(), parsed.busPlugins.end(), hasFast)) {
            error = "An audio-rate LFO requires format 161.";
            return false;
        }
    }
    if (formatVersion < 107) {   // before 107 a macro follower had no response curve or threshold
        const auto hasShape = [](const PluginRackState& rack) {
            return std::any_of(rack.macros.begin(), rack.macros.end(), [](const RackMacro& m) { return m.follower.curve != 0.0f || m.follower.threshold != 0.0f; });
        };
        if (hasShape(parsed.masterPlugins) || std::any_of(parsed.plugins.begin(), parsed.plugins.end(), hasShape)
            || std::any_of(parsed.returnPlugins.begin(), parsed.returnPlugins.end(), hasShape) || std::any_of(parsed.busPlugins.begin(), parsed.busPlugins.end(), hasShape)) {
            error = "A macro follower response curve requires format 107.";
            return false;
        }
    }
    if (formatVersion < 156) {   // PARITY-41: before 156 a controller lane held no key pressure
        const auto newer = [](const auto& clip) {
            for (const auto& point : static_cast<const PianoRollPattern&>(clip.pattern).controllers)
                if (MidiControllerPoint::isPolyPressure(point.controller)) return true;
            return false;
        };
        bool found = false;
        for (const auto& row : parsed.clips)
            for (const auto& clip : row) found = found || newer(clip);
        for (const auto& [id, clip] : parsed.placementClips) found = found || newer(clip);
        if (found) { error = "Key pressure points require format 156."; return false; }
    }
    if (formatVersion < 114) {   // before 114 a controller lane held CC and pitch bend only
        const auto newer = [](const auto& clip) {
            for (const auto& point : static_cast<const PianoRollPattern&>(clip.pattern).controllers)
                if (point.controller > MidiControllerPoint::pitchBend) return true;
            return false;
        };
        bool found = false;
        for (const auto& row : parsed.clips)
            for (const auto& clip : row) found = found || newer(clip);
        for (const auto& [id, clip] : parsed.placementClips) found = found || newer(clip);
        if (found) { error = "Channel pressure and program change points require format 114."; return false; }
    }
    if (formatVersion < 106) {   // before 106 a MIDI clip had no live groove
        for (const auto& row : parsed.clips)
            for (const auto& clip : row)
                if (static_cast<const PianoRollPattern&>(clip.pattern).groove.on()) { error = "A clip groove requires format 106."; return false; }
    }
    if (formatVersion < 155) {   // before 154 a macro had no Shaper or formula
        const auto hasNew = [](const PluginRackState& rack) {
            return std::any_of(rack.macros.begin(), rack.macros.end(), [](const RackMacro& m) { return !m.shaper.isDefault() || !m.formula.isDefault(); });
        };
        if (hasNew(parsed.masterPlugins) || std::any_of(parsed.plugins.begin(), parsed.plugins.end(), hasNew)
            || std::any_of(parsed.returnPlugins.begin(), parsed.returnPlugins.end(), hasNew) || std::any_of(parsed.busPlugins.begin(), parsed.busPlugins.end(), hasNew)) {
            error = "A macro Shaper or formula requires format 155.";
            return false;
        }
    }
    if (formatVersion < 138) {   // before 138 a macro had no note envelope
        const auto hasEnvelope = [](const PluginRackState& rack) {
            return std::any_of(rack.macros.begin(), rack.macros.end(), [](const RackMacro& m) { return !m.envelope.isDefault(); });
        };
        if (hasEnvelope(parsed.masterPlugins) || std::any_of(parsed.plugins.begin(), parsed.plugins.end(), hasEnvelope)
            || std::any_of(parsed.returnPlugins.begin(), parsed.returnPlugins.end(), hasEnvelope) || std::any_of(parsed.busPlugins.begin(), parsed.busPlugins.end(), hasEnvelope)) {
            error = "A macro envelope requires format 138.";
            return false;
        }
    }
    if (formatVersion < 105) {   // before 105 a macro had no envelope follower
        const auto hasFollower = [](const PluginRackState& rack) {
            return std::any_of(rack.macros.begin(), rack.macros.end(), [](const RackMacro& m) { return !m.follower.isDefault(); });
        };
        if (hasFollower(parsed.masterPlugins) || std::any_of(parsed.plugins.begin(), parsed.plugins.end(), hasFollower)
            || std::any_of(parsed.returnPlugins.begin(), parsed.returnPlugins.end(), hasFollower) || std::any_of(parsed.busPlugins.begin(), parsed.busPlugins.end(), hasFollower)) {
            error = "A macro envelope follower requires format 105.";
            return false;
        }
    }
    if (formatVersion >= 7 && !rack::rackFromVar(rootObject->getProperty("channelRack"), parsed.channelRack, error, formatVersion >= 26)) return false;
    if (rootObject->hasProperty("channelMacros")) {   // format 139
        if (formatVersion < 139) { error = "Channel Rack macros require format 139."; return false; }
        const auto* list = rootObject->getProperty("channelMacros").getArray();
        if (list == nullptr || list->size() > rack::maxChannels) { error = "The Channel Rack macros are not valid."; return false; }
        for (const auto& item : *list) {
            const auto* entry = item.getDynamicObject();
            std::uint64_t lane{};
            PluginRackState state;
            if (entry == nullptr || !parseInstanceId(entry->getProperty("lane"), lane) || !rackFromVar(entry->getProperty("rack"), state)) { error = "The Channel Rack macros are not valid."; return false; }
            parsed.channelRacks[lane] = std::move(state);
        }
    }
    if (formatVersion < 127) for (const auto& channel : parsed.channelRack.channels)
        if (channel.customPatch.value) { error = "Channel Rack user synth patches require format 127."; return false; }
    if (formatVersion < 145) for (const auto& channel : parsed.channelRack.channels)
        if (channel.customPatch.value && user_synth::usesFilter(*channel.customPatch.value)) { error = "A synth patch's filter settings require format 145."; return false; }
    if (formatVersion < 146) for (const auto& channel : parsed.channelRack.channels)
        if (channel.customPatch.value && user_synth::usesModulation(*channel.customPatch.value)) { error = "A synth patch's LFO and modulation settings require format 146."; return false; }
    if (formatVersion < 147) for (const auto& channel : parsed.channelRack.channels)
        if (channel.customPatch.value && user_synth::usesEffects(*channel.customPatch.value)) { error = "A synth patch's effects require format 147."; return false; }
    if (formatVersion < 157) for (const auto& channel : parsed.channelRack.channels)
        if (channel.customPatch.value && channel.customPatch.value->waveform == Waveform::operators) { error = "An operator FM synth patch requires format 157."; return false; }
    if (formatVersion < 46) for (const auto& channel : parsed.channelRack.channels)
        if (!channel.resynthesis.isDefault()) { error = "Channel Rack resynthesis requires format 46."; return false; }
    if (formatVersion < 51) for (int i = 0; i < parsed.channelRack.patternCount; ++i)
        if (parsed.channelRack.pattern(i).rowLengths != decltype(rack::Pattern::rowLengths){}) { error = "Channel Rack row lengths require format 51."; return false; }
    if (formatVersion < 52) for (int i = 0; i < parsed.channelRack.patternCount; ++i)
        if (parsed.channelRack.pattern(i).rowRates != decltype(rack::Pattern::rowRates){}) { error = "Channel Rack row rates require format 52."; return false; }
    if (formatVersion < 53) for (int i = 0; i < parsed.channelRack.patternCount; ++i)
        for (const auto& row : parsed.channelRack.pattern(i).steps)
            for (const auto& step : row)
                if (step.condition != 0) { error = "Channel Rack trigger conditions require format 53."; return false; }
    for (const auto& scene : parsed.clips) for (const auto& clip : scene)
        if (clip.rackClip != 0 && formatVersion < 26) { error = "Rack bindings require format 26."; return false; }
    // Older files promised at most one distinct rack source per scene. Format 28
    // makes the per-row transport semantics explicit; older binaries refuse it.
    if (formatVersion < 28) for (const auto& scene : parsed.clips) {
        std::uint64_t source = 0;
        for (const auto& clip : scene) if (clip.rackClip != 0) {
            if (source != 0 && source != clip.rackClip) { error = "Multiple rack sources per scene require format 28."; return false; }
            source = clip.rackClip;
        }
    }
    for (const auto* list : {&parsed.timeline.regions, &parsed.timeline.frozenOriginals, &parsed.timeline.takes, &parsed.timeline.parked})
        for (const auto& r : *list)
            if ((r.rackClip != 0 && (formatVersion < 26 || !r.isPattern() || list != &parsed.timeline.regions))
                || (formatVersion >= 26 && r.isPattern() && r.rackClip == 0)) { error = "Invalid Song rack binding."; return false; }
    if (rootObject->hasProperty("returns")) {
        const auto returnsValue = rootObject->getProperty("returns");
        const auto* returns = returnsValue.getArray();
        // Version 23 lists the slots in use, each with its slot and name; before that there were always A-D, in order.
        const bool slotted = formatVersion >= 23;
        if (returns == nullptr || (slotted ? returns->size() > maxReturns : returns->size() != defaultReturns)) { error = "Invalid return tracks."; return false; }
        if (slotted) parsed.returns = {};
        for (int i = 0; i < returns->size(); ++i) {
            const auto* object = (*returns)[i].getDynamicObject();
            if (object == nullptr) { error = "Invalid return tracks."; return false; }
            int r = i;
            if (slotted) {
                const auto slot = object->getProperty("slot"), name = object->getProperty("name");
                if (!slot.isInt() || static_cast<int>(slot) < 0 || static_cast<int>(slot) >= maxReturns
                    || parsed.returns[static_cast<std::size_t>(static_cast<int>(slot))].used) { error = "Invalid return track slot."; return false; }
                if (!name.isString() || name.toString().trim().isEmpty()) { error = "Invalid return tracks."; return false; }
                r = static_cast<int>(slot);
                parsed.returns[static_cast<std::size_t>(r)].name = name.toString().trim().substring(0, 64);
            }
            const auto g = object->getProperty("gain"), pan = object->getProperty("pan"), mute = object->getProperty("mute");
            auto& ret = parsed.returns[static_cast<std::size_t>(r)];
            auto& plugins = parsed.returnPlugins[static_cast<std::size_t>(r)];
            if (!(g.isDouble() || g.isInt()) || !(pan.isDouble() || pan.isInt()) || !mute.isBool()
                || !rackFromVar(object->getProperty("plugins"), plugins) || !plugins.instrument.descriptionXml.isEmpty()
                || (formatVersion < 48 && !plugins.macroVariations.empty())) {
                error = "Invalid return tracks."; return false;
            }
            ret.used = true;
            if (!slotted) ret.name = defaultReturnName(r);
            ret.settings = {static_cast<float>(static_cast<double>(g)), static_cast<float>(static_cast<double>(pan)), static_cast<bool>(mute)};
            if (!ret.settings.valid()) { error = "A return track's level or pan is out of range."; return false; }
        }
        for (const auto& track : parsed.trackSettings)
            for (std::size_t r = 0; r < parsed.returns.size(); ++r)
                if (!parsed.returns[r].used && (track.send[r] != 0.0f || track.sendPre[r])) { error = "A track sends to a return that does not exist."; return false; }
        for (const auto& lane : parsed.timeline.automationLanes)
            if (const int send = automation::sendIndex(lane.parameter); send >= 0 && !parsed.returns[static_cast<std::size_t>(send)].used) {
                error = "Send automation goes to a return that does not exist."; return false;
            }
    }
    for (const auto& lane : parsed.timeline.midiFxLanes) {   // a lane follows a device the track's chain really has
        if (lane.track < 0 || lane.track >= static_cast<int>(parsed.trackSettings.size())
            || parsed.trackSettings[static_cast<std::size_t>(lane.track)].midiFx.indexOfId(lane.device) < 0) {
            error = "MIDI FX automation names a device that does not exist."; return false;
        }
    }
    if (formatVersion < 149) {   // PARITY-15: synth setting lanes
        const bool lanes = std::any_of(parsed.timeline.automationLanes.begin(), parsed.timeline.automationLanes.end(),
            [](const auto& lane) { return *automation::synthKey(lane.parameter) != 0; });
        const bool stamps = std::any_of(parsed.automationLinks.stamps.begin(), parsed.automationLinks.stamps.end(),
            [](const auto& stamp) { return stamp.parameterId.empty() && *automation::synthKey(stamp.parameter) != 0; });
        if (lanes || stamps) { error = "Synth setting automation requires format 150."; return false; }
    }
    if (formatVersion >= 88) {   // the VCA faders: all of them, each a level and a mute
        const auto* values = rootObject->getProperty("vcas").getArray();
        if (values == nullptr || values->size() != maxVcas) { error = "Invalid VCA faders."; return false; }
        for (int v = 0; v < maxVcas; ++v) {
            const auto* object = (*values)[v].getDynamicObject();
            const auto gain = object != nullptr ? object->getProperty("gain") : juce::var{};
            const auto mute = object != nullptr ? object->getProperty("mute") : juce::var{};
            if (!(gain.isDouble() || gain.isInt()) || !mute.isBool()) { error = "Invalid VCA fader."; return false; }
            auto& vca = parsed.vcas[static_cast<std::size_t>(v)];
            vca = {static_cast<float>(static_cast<double>(gain)), static_cast<bool>(mute)};
            if (!vca.valid()) { error = "A VCA fader's level is out of range."; return false; }
        }
    }
    if (formatVersion >= 19) {
        const auto busesValue = rootObject->getProperty("buses");
        const auto* buses = busesValue.getArray();
        if (buses == nullptr || buses->size() > maxBuses) { error = "Invalid group buses."; return false; }
        for (const auto& value : *buses) {
            const auto* object = value.getDynamicObject();
            if (object == nullptr) { error = "Invalid group buses."; return false; }
            const auto slot = object->getProperty("slot"), name = object->getProperty("name"), g = object->getProperty("gain"),
                       pan = object->getProperty("pan"), mute = object->getProperty("mute"), solo = object->getProperty("solo");
            if (!slot.isInt() || static_cast<int>(slot) < 0 || static_cast<int>(slot) >= maxBuses
                || parsed.buses[static_cast<std::size_t>(static_cast<int>(slot))].used) { error = "Invalid group bus slot."; return false; }
            auto& bus = parsed.buses[static_cast<std::size_t>(static_cast<int>(slot))];
            auto& plugins = parsed.busPlugins[static_cast<std::size_t>(static_cast<int>(slot))];
            if (!name.isString() || name.toString().trim().isEmpty() || !(g.isDouble() || g.isInt()) || !(pan.isDouble() || pan.isInt())
                || !mute.isBool() || !solo.isBool() || !object->hasProperty("plugins")
                || !rackFromVar(object->getProperty("plugins"), plugins) || !plugins.instrument.descriptionXml.isEmpty()
                || (formatVersion < 48 && !plugins.macroVariations.empty())) {
                error = "Invalid group buses."; return false;
            }
            bus.used = true;
            bus.name = name.toString().trim().substring(0, 64);
            bus.settings = {static_cast<float>(static_cast<double>(g)), static_cast<float>(static_cast<double>(pan)),
                            static_cast<bool>(mute), static_cast<bool>(solo)};
            if (!bus.settings.valid()) { error = "A group bus's level or pan is out of range."; return false; }
            if (formatVersion >= 86) {
                const auto output = object->getProperty("output");
                if (!output.isInt() || static_cast<int>(output) < -1 || static_cast<int>(output) >= maxBuses) { error = "A group bus goes to an output that is not the master or a bus slot."; return false; }
                bus.settings.output = static_cast<int>(output);
            }
            if (object->hasProperty("vca")) {
                const auto vca = object->getProperty("vca");
                if (formatVersion < 88 || !vca.isInt() || static_cast<int>(vca) < 0 || static_cast<int>(vca) >= maxVcas) { error = "Invalid group bus VCA fader."; return false; }
                bus.settings.vca = static_cast<int>(vca);
            }
        }
        {   // Buses feed the master or another bus that exists, and never loop (checked once every bus is in).
            bus_routing::Outputs wanted = bus_routing::allToMaster();
            bus_routing::Flags used{};
            for (std::size_t b = 0; b < parsed.buses.size(); ++b) { used[b] = parsed.buses[b].used; if (used[b]) wanted[b] = parsed.buses[b].settings.output; }
            const auto routed = bus_routing::plan(wanted, used, {});
            for (std::size_t b = 0; b < wanted.size(); ++b)
                if (used[b] && routed.output[b] != wanted[b]) { error = "A group bus goes to a bus that does not exist, or the buses loop."; return false; }
        }
        for (std::size_t t = 0; t < parsed.trackSettings.size(); ++t) {
            const int output = parsed.trackSettings[t].output;
            if (output >= 0 && !parsed.buses[static_cast<std::size_t>(output)].used) { error = "A track goes to a group bus that does not exist."; return false; }
        }
    }
    if (formatVersion >= 17) {
        const auto* timelineObject = rootObject->getProperty("timeline").getDynamicObject();
        if (!timelineObject || !timelineObject->hasProperty("parameterAutomation")) { error = "Missing parameter automation."; return false; }
        auto hasIds = [](const juce::var& rack) {
            const auto* o = rack.getDynamicObject();
            if (!o) return false;
            const auto instrument = o->getProperty("instrument");
            if (!instrument.getDynamicObject() || !instrument.getDynamicObject()->hasProperty("instance")) return false;
            const auto effects = o->getProperty("effects");
            if (!effects.getArray()) return false;
            for (const auto& p : *effects.getArray()) if (!p.getDynamicObject() || !p.getDynamicObject()->hasProperty("instance")) return false;
            return true;
        };
        const auto plugins = rootObject->getProperty("plugins");
        for (const auto& rack : *plugins.getArray()) if (!hasIds(rack)) { error = "Missing plugin identity."; return false; }
        if (!hasIds(rootObject->getProperty("masterPlugins"))) { error = "Missing master plugin identity."; return false; }
        const auto returns = rootObject->getProperty("returns");
        if (!returns.getArray()) { error = "Missing return tracks."; return false; }
        for (const auto& value : *returns.getArray()) if (!hasIds(value.getDynamicObject()->getProperty("plugins"))) { error = "Missing return plugin identity."; return false; }
        if (formatVersion >= 19)
            for (const auto& value : *rootObject->getProperty("buses").getArray())
                if (!hasIds(value.getDynamicObject()->getProperty("plugins"))) { error = "Missing bus plugin identity."; return false; }
    }
    // Keys from faders, buses and returns arrived in format 25; an older file that names one was not written by us.
    if (formatVersion < 25) {
        const auto older = [](const PluginRackState& rack) {
            for (const auto& effect : rack.effects) if (effect.sidechainFrom != KeySource::track) return false;
            return true;
        };
        bool ok = older(parsed.masterPlugins);
        for (const auto& rack : parsed.plugins) ok = ok && older(rack);
        for (const auto& rack : parsed.returnPlugins) ok = ok && older(rack);
        for (const auto& rack : parsed.busPlugins) ok = ok && older(rack);
        if (!ok) { error = "An effect is keyed in a way this project's format does not allow."; return false; }
    }
    if (formatVersion >= 29) {
        if (!trackRegistryFromVar(rootObject->getProperty("trackRegistry"), parsed.trackRegistry) || !parsed.validTrackRegistry()) {
            error = "Invalid or duplicate universal track identity."; return false;
        }
        // Compare canonical references only after structural validation has made
        // all existing indices safe to resolve. Never redirect a damaged reference.
        if (!parsed.valid()) { error = "Project settings are outside the supported range."; return false; }
        if (!rebuildTrackReferences && !sameTrackReferences(rootObject->getProperty("trackReferences"), trackReferencesToVar(parsed))) {
            error = "A saved track reference does not match its owner."; return false;
        }
    } else if (!parsed.trackRegistry.synchronize(parsed.trackOwners())) {
        error = "Could not migrate track identities."; return false;
    }
    if (rootObject->hasProperty("trackFolders")) {   // format 108: collapsible track folders
        if (formatVersion < 108 || !trackFoldersFromVar(rootObject->getProperty("trackFolders"), parsed.trackFolders)) {
            error = "Invalid track folders."; return false;
        }
    }
    if (rootObject->hasProperty("sessionPlaylists")) {   // format 134: Session playlists
        const auto* playlists = rootObject->getProperty("sessionPlaylists").getArray();
        if (formatVersion < 134) { error = "Session playlists require format 134."; return false; }
        if (playlists == nullptr || playlists->size() > static_cast<int>(maxSessionTracks * maxSessionPlaylistsPerTrack)) { error = "Invalid Session playlists."; return false; }
        for (const auto& item : *playlists) {
            const auto* object = item.getDynamicObject();
            if (object == nullptr || !object->getProperty("track").isInt() || !object->getProperty("name").isString() || !object->getProperty("active").isBool()) {
                error = "Invalid Session playlist fields."; return false;
            }
            SessionPlaylistData playlist;
            playlist.track = static_cast<int>(object->getProperty("track")); playlist.name = object->getProperty("name").toString();
            playlist.active = static_cast<bool>(object->getProperty("active"));
            if (!playlist.active) {
                const auto* column = object->getProperty("column").getArray();
                if (column == nullptr || column->size() > maxSessionScenes) { error = "Invalid Session playlist column."; return false; }
                for (const auto& cell : *column) {
                    SessionProjectClip clip;
                    if (!parseProjectClip(cell.getDynamicObject(), clip, error)) return false;
                    if (formatVersion < 163 && clip.audioFilePath.isNotEmpty()) { error = "Audio clips in Session playlists require format 163."; return false; }
                    playlist.column.push_back(std::move(clip));
                }
            }
            parsed.sessionPlaylists.push_back(std::move(playlist));
        }
    }
    if (!parsed.valid()) { error = "Project settings are outside the supported range."; return false; }
    destination = std::move(parsed);
    error.clear();
    return true;
}

} // namespace alien
