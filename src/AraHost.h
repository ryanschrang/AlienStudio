// The host side of an ARA 2 document (PARITY-38 part 3, docs/ARA2_HOST_DESIGN.md): one juce::ARAHostDocumentController
// driven from alien::ara::Document. apply() turns the difference from what the plug-in was last told into one edit
// cycle, the plug-in reads a source's decoded audio through us, and save()/load() carry its private data.
// Every call is made on the message thread; only the audio reads come from the plug-in's own threads.
#pragma once

#include "AraDocumentModel.h"

#include <juce_audio_processors/juce_audio_processors.h>

#if JUCE_PLUGINHOST_ARA
#include <ARA_Library/Dispatch/ARAHostDispatch.h>
#endif

#if JUCE_PLUGINHOST_ARA

#include <atomic>
#include <map>
#include <memory>
#include <set>
#include <vector>

namespace alien::ara {

// The decoded audio of a source, asked for once when the source is created. It must not change afterwards: the plug-in
// reads it from its own threads without a lock.
using AudioSupplier = std::function<std::shared_ptr<const juce::AudioBuffer<float>>(std::uint64_t key)>;

class Session {
public:
    // Null, with the reason in `error`, when the instance offers no usable ARA factory.
    static std::unique_ptr<Session> create(juce::AudioPluginInstance& instance, const juce::String& documentName,
                                           AudioSupplier supply, juce::String& error);
    ~Session();

    // Tells the plug-in what changed since the last call.
    void apply(const Document& next);
    const Document& document() const noexcept { return current; }

    // Makes an instance that has not been prepared yet the playback renderer of one track: it plays that track's
    // unmuted regions. From then on apply() and unbind() need that instance released (ARA changes a renderer's regions
    // only while it is not processing), and unbind() must come before the instance is destroyed.
    bool bind(juce::AudioPluginInstance& instance, int row, juce::String& error, bool tails = false);
    void unbind(juce::AudioPluginInstance& instance);
    // Tells a bound instance's editor which region the user is working on; false when there is no such region.
    bool select(juce::AudioPluginInstance& instance, std::uint32_t regionId);
    // The regions some bound instance plays, ascending: the host's own playback leaves these out.
    std::vector<std::uint32_t> rendered() const;

    // The plug-in's data for the whole document, and back. load() expects the same document to have been applied.
    juce::MemoryBlock save();
    bool load(const juce::MemoryBlock& data);

    // Asks for note analysis of a source and waits for it (tests, and later the clip's "Edit notes").
    bool analyse(std::uint64_t sourceKey, int timeoutMs);
    bool hasNotes(std::uint64_t sourceKey) const;
    // The notes the plug-in has for a region, edits included, in song seconds. Analyses its audio first if need be;
    // empty when there is no such region or the analysis is not done within `timeoutMs`.
    std::vector<Note> notes(std::uint32_t regionId, int timeoutMs);
    std::int64_t samplesRead() const noexcept;

private:
    struct State;
    explicit Session(std::unique_ptr<State> s);
    std::unique_ptr<State> state;
    Document current;
};

namespace detail {

namespace model = juce::ARAHostModel;

// One source's audio as the plug-in reads it. Lives as long as its ARA object; immutable while readers exist.
struct Audio {
    std::shared_ptr<const juce::AudioBuffer<float>> samples;
    std::atomic<std::int64_t>* read{};
};

class AudioAccess final : public ARA::Host::AudioAccessControllerInterface {
    struct Reader { const Audio* audio; bool wide; };
public:
    ARA::ARAAudioReaderHostRef createAudioReaderForSource(ARA::ARAAudioSourceHostRef source, bool use64BitSamples) noexcept override {
        return reinterpret_cast<ARA::ARAAudioReaderHostRef>(new Reader{reinterpret_cast<const Audio*>(source), use64BitSamples});
    }
    void destroyAudioReader(ARA::ARAAudioReaderHostRef ref) noexcept override { delete reinterpret_cast<Reader*>(ref); }
    // Any thread. Samples outside the source, and channels it does not have, are silence.
    bool readAudioSamples(ARA::ARAAudioReaderHostRef ref, ARA::ARASamplePosition position, ARA::ARASampleCount count,
                          void* const buffers[]) noexcept override {
        const auto& reader = *reinterpret_cast<const Reader*>(ref);
        const auto* samples = reader.audio->samples.get();
        if (samples == nullptr || count < 0) return false;
        const auto copy = [&](auto* const* out) {
            for (int c = 0; c < samples->getNumChannels(); ++c) {
                const float* in = samples->getReadPointer(c);
                for (ARA::ARASampleCount i = 0; i < count; ++i) {
                    const auto at = position + i;
                    out[c][i] = at >= 0 && at < samples->getNumSamples() ? in[at] : 0.0f;
                }
            }
        };
        if (reader.wide) copy(reinterpret_cast<double* const*>(buffers));
        else copy(reinterpret_cast<float* const*>(buffers));
        *reader.audio->read += count;
        return true;
    }
};

class Archiving final : public ARA::Host::ArchivingControllerInterface {
public:
    std::string archiveID;   // the factory's: the only archives we hand back are its own

    ARA::ARASize getArchiveSize(ARA::ARAArchiveReaderHostRef ref) noexcept override { return block(ref).getSize(); }
    bool readBytesFromArchive(ARA::ARAArchiveReaderHostRef ref, ARA::ARASize position, ARA::ARASize length, ARA::ARAByte buffer[]) noexcept override {
        const auto& data = block(ref);
        if (position > data.getSize() || length > data.getSize() - position) return false;
        std::memcpy(buffer, static_cast<const char*>(data.getData()) + position, length);
        return true;
    }
    bool writeBytesToArchive(ARA::ARAArchiveWriterHostRef ref, ARA::ARASize position, ARA::ARASize length, const ARA::ARAByte buffer[]) noexcept override {
        auto& out = *reinterpret_cast<juce::MemoryOutputStream*>(ref);
        return out.setPosition(static_cast<juce::int64>(position)) && out.write(buffer, length);
    }
    void notifyDocumentArchivingProgress(float) noexcept override {}
    void notifyDocumentUnarchivingProgress(float) noexcept override {}
    ARA::ARAPersistentID getDocumentArchiveID(ARA::ARAArchiveReaderHostRef) noexcept override { return archiveID.c_str(); }

private:
    static const juce::MemoryBlock& block(ARA::ARAArchiveReaderHostRef ref) { return *reinterpret_cast<const juce::MemoryBlock*>(ref); }
};

// The musical context: the song's tempo map and bar signatures. Document thread only.
class Content final : public ARA::Host::ContentAccessControllerInterface {
    struct Reader {
        ARA::ARAContentType type;
        std::vector<ARA::ARAContentTempoEntry> tempo;
        std::vector<ARA::ARAContentBarSignature> bars;
    };
public:
    std::vector<TempoEntry> tempo;
    std::vector<BarSignature> bars;

    bool isMusicalContextContentAvailable(ARA::ARAMusicalContextHostRef, ARA::ARAContentType type) noexcept override {
        return (type == ARA::kARAContentTypeTempoEntries && tempo.size() >= 2) || (type == ARA::kARAContentTypeBarSignatures && !bars.empty());
    }
    ARA::ARAContentGrade getMusicalContextContentGrade(ARA::ARAMusicalContextHostRef, ARA::ARAContentType) noexcept override {
        return ARA::kARAContentGradeApproved;
    }
    ARA::ARAContentReaderHostRef createMusicalContextContentReader(ARA::ARAMusicalContextHostRef, ARA::ARAContentType type,
                                                                   const ARA::ARAContentTimeRange*) noexcept override {
        auto* reader = new Reader{type, {}, {}};
        for (const auto& t : tempo) reader->tempo.push_back({t.seconds, t.quarter});
        for (const auto& b : bars) {
            ARA::ARAContentBarSignature bar{};
            bar.numerator = b.numerator;
            bar.denominator = b.denominator;
            bar.position = b.quarter;
            reader->bars.push_back(bar);
        }
        return reinterpret_cast<ARA::ARAContentReaderHostRef>(reader);
    }
    bool isAudioSourceContentAvailable(ARA::ARAAudioSourceHostRef, ARA::ARAContentType) noexcept override { return false; }
    ARA::ARAContentGrade getAudioSourceContentGrade(ARA::ARAAudioSourceHostRef, ARA::ARAContentType) noexcept override {
        return ARA::kARAContentGradeInitial;
    }
    ARA::ARAContentReaderHostRef createAudioSourceContentReader(ARA::ARAAudioSourceHostRef, ARA::ARAContentType,
                                                                const ARA::ARAContentTimeRange*) noexcept override { return nullptr; }
    ARA::ARAInt32 getContentReaderEventCount(ARA::ARAContentReaderHostRef ref) noexcept override {
        const auto& r = *reinterpret_cast<const Reader*>(ref);
        return static_cast<ARA::ARAInt32>(r.type == ARA::kARAContentTypeTempoEntries ? r.tempo.size() : r.bars.size());
    }
    const void* getContentReaderDataForEvent(ARA::ARAContentReaderHostRef ref, ARA::ARAInt32 index) noexcept override {
        const auto& r = *reinterpret_cast<const Reader*>(ref);
        const auto i = static_cast<std::size_t>(index);
        if (r.type == ARA::kARAContentTypeTempoEntries) return &r.tempo[i];
        return &r.bars[i];
    }
    void destroyContentReader(ARA::ARAContentReaderHostRef ref) noexcept override { delete reinterpret_cast<Reader*>(ref); }
};

// Our host references. The plug-in only hands them back to us; only an audio source's is ever read.
template <class Ref> Ref hostRef(std::uint64_t id) { return reinterpret_cast<Ref>(static_cast<std::uintptr_t>(id + 1)); }

}  // namespace detail

struct Session::State {
    std::atomic<std::int64_t> read{0};
    AudioSupplier supply;
    // Declared before the objects, so it outlives them.
    std::unique_ptr<juce::ARAHostDocumentController> controller;
    detail::Content* content{};   // owned by the controller

    std::unique_ptr<detail::model::MusicalContext> context;
    std::map<std::uint64_t, std::unique_ptr<detail::Audio>> audio;
    std::map<std::uint64_t, std::unique_ptr<detail::model::AudioSource>> sources;
    std::map<std::uint64_t, std::unique_ptr<detail::model::AudioModification>> modifications;
    std::map<int, std::unique_ptr<detail::model::RegionSequence>> sequences;
    std::map<std::uint32_t, std::unique_ptr<detail::model::PlaybackRegion>> regions;
    // Instances bound as playback renderers, each for one track. Declared after the regions, so destroyed before them.
    struct Renderer {
        int row{};
        bool tails{};   // holds its track's crossfade tails instead of its clips
        detail::model::PlaybackRendererInterface plugin;
        const ARA::ARAPlugInExtensionInstance* extension{};
        std::set<std::uint32_t> playing;
    };
    std::map<juce::AudioPluginInstance*, Renderer> renderers;

    // The regions a track's renderer should hold. ARA has no mute, so a muted region is left out.
    static bool wanted(const PlaybackRegion& r, const Renderer& to) { return r.sequence == to.row && r.tail == to.tails && !r.muted; }
    // Takes out what `next` no longer gives this renderer, including regions about to be destroyed or re-created.
    void release(Renderer& renderer, const Document& next, const Plan& plan) {
        for (auto it = renderer.playing.begin(); it != renderer.playing.end();) {
            const auto id = *it;
            const bool stays = std::any_of(next.regions.begin(), next.regions.end(), [&](const PlaybackRegion& r) { return r.id == id && wanted(r, renderer); })
                && std::none_of(plan.steps.begin(), plan.steps.end(), [&](const Step& s) { return s.op == Op::destroyRegion && s.id == id; });
            if (stays) { ++it; continue; }
            renderer.plugin.remove(*regions.at(id));
            it = renderer.playing.erase(it);
        }
    }
    void assign(Renderer& renderer, const Document& document) {
        for (const auto& r : document.regions)
            if (wanted(r, renderer) && renderer.playing.insert(r.id).second) renderer.plugin.add(*regions.at(r.id));
    }
    // One at a time: JUCE's own teardown of a renderer erases from the list it is iterating.
    void releaseAll(Renderer& renderer) {
        for (const auto id : renderer.playing) renderer.plugin.remove(*regions.at(id));
        renderer.playing.clear();
    }

    ARA::Host::DocumentController& dc() const { return controller->getDocumentController(); }

    void createSource(const SourceInfo& info) {
        auto held = std::make_unique<detail::Audio>(detail::Audio{supply ? supply(info.key) : nullptr, &read});
        auto properties = detail::model::AudioSource::getEmptyProperties();
        const auto id = "source-" + std::to_string(info.key);
        properties.name = info.name.c_str();
        properties.persistentID = id.c_str();
        properties.sampleCount = info.sampleCount;
        properties.sampleRate = info.sampleRate;
        properties.channelCount = held->samples != nullptr ? held->samples->getNumChannels() : info.channels;
        properties.merits64BitSamples = false;
        sources[info.key] = std::make_unique<detail::model::AudioSource>(
            reinterpret_cast<ARA::ARAAudioSourceHostRef>(held.get()), dc(), properties);
        audio[info.key] = std::move(held);
    }
    void createModification(const Modification& m) {
        auto properties = detail::model::AudioModification::getEmptyProperties();
        const auto id = "modification-" + std::to_string(m.id);
        properties.persistentID = id.c_str();
        modifications[m.id] = std::make_unique<detail::model::AudioModification>(
            detail::hostRef<ARA::ARAAudioModificationHostRef>(m.id), dc(), *sources.at(m.sourceKey), properties);
    }
    ARA::ARARegionSequenceProperties sequenceProperties(const Sequence& s) const {
        auto properties = detail::model::RegionSequence::getEmptyProperties();
        properties.name = s.name.c_str();
        properties.orderIndex = s.row;
        properties.musicalContextRef = context->getPluginRef();
        return properties;
    }
    ARA::ARAPlaybackRegionProperties regionProperties(const PlaybackRegion& r) const {
        auto properties = detail::model::PlaybackRegion::getEmptyProperties();
        properties.transformationFlags = ARA::kARAPlaybackTransformationNoChanges;
        properties.startInModificationTime = r.startInModification;
        properties.durationInModificationTime = r.durationInModification;
        properties.startInPlaybackTime = r.startInPlayback;
        properties.durationInPlaybackTime = r.durationInPlayback;
        properties.musicalContextRef = context->getPluginRef();
        properties.regionSequenceRef = sequences.at(r.sequence)->getPluginRef();
        return properties;
    }
};

inline Session::Session(std::unique_ptr<State> s) : state(std::move(s)) {}

inline std::unique_ptr<Session> Session::create(juce::AudioPluginInstance& instance, const juce::String& documentName,
                                                AudioSupplier supply, juce::String& error) {
    juce::ARAFactoryWrapper factory;
    juce::createARAFactoryAsync(instance, [&](juce::ARAFactoryWrapper found) { factory = std::move(found); });
    if (factory.get() == nullptr) { error = "The plug-in offers no ARA factory."; return {}; }

    auto state = std::make_unique<State>();
    state->supply = std::move(supply);
    auto archiving = std::make_unique<detail::Archiving>();
    archiving->archiveID = factory.get()->documentArchiveID;
    auto content = std::make_unique<detail::Content>();
    state->content = content.get();
    state->controller = juce::ARAHostDocumentController::create(std::move(factory), documentName, std::make_unique<detail::AudioAccess>(),
                                                                std::move(archiving), std::move(content));
    if (state->controller == nullptr) { error = "The plug-in refused to open an ARA document."; return {}; }
    {
        const juce::ARAEditGuard edit(state->dc());
        auto properties = detail::model::MusicalContext::getEmptyProperties();
        properties.name = "Song";
        state->context = std::make_unique<detail::model::MusicalContext>(detail::hostRef<ARA::ARAMusicalContextHostRef>(0), state->dc(), properties);
    }
    return std::unique_ptr<Session>(new Session(std::move(state)));
}

inline Session::~Session() {
    for (auto& [instance, renderer] : state->renderers) state->releaseAll(renderer);
    state->renderers.clear();
    apply({});
    const juce::ARAEditGuard edit(state->dc());
    state->modifications.clear();   // the deactivated ones, children first
    state->sources.clear();
    state->context.reset();
}

inline void Session::apply(const Document& next) {
    const auto plan = diff(current, next);
    const bool renamed = current.sequences != next.sequences;
    if (plan.empty() && !renamed) { current = next; return; }
    auto& s = *state;
    for (const auto& step : plan.steps)
        if (step.op == Op::destroySource) s.sources.at(step.id)->enableAudioSourceSamplesAccess(false);
    s.content->tempo = next.tempo;
    s.content->bars = next.bars;
    const auto find = [](const auto& list, auto matches) -> const auto& { return *std::find_if(list.begin(), list.end(), matches); };
    for (auto& [instance, renderer] : s.renderers) s.release(renderer, next, plan);
    {
        const juce::ARAEditGuard edit(s.dc());
        if (plan.musicalContextChanged)
            s.dc().updateMusicalContextContent(s.context->getPluginRef(), nullptr, ARA::kARAContentUpdateEverythingChanged);
        for (const auto& step : plan.steps) {
            const auto id = step.id;
            const auto row = static_cast<int>(id);
            const auto region = static_cast<std::uint32_t>(id);
            switch (step.op) {
                case Op::destroyRegion: s.regions.erase(region); break;
                // A file the song no longer uses may come back with an undo, and the plug-in's edits of it have to come
                // back too: its objects are deactivated, not destroyed, until the session ends.
                case Op::destroyModification: s.dc().deactivateAudioModificationForUndoHistory(s.modifications.at(id)->getPluginRef(), true); break;
                case Op::destroySource:
                    s.dc().deactivateAudioSourceForUndoHistory(s.sources.at(id)->getPluginRef(), true);
                    s.audio.at(id)->samples.reset();
                    break;
                case Op::destroySequence: s.sequences.erase(row); break;
                case Op::createSource:
                    if (s.sources.count(id) == 0) { s.createSource(find(next.sources, [&](const Source& x) { return x.info.key == id; }).info); break; }
                    s.audio.at(id)->samples = s.supply ? s.supply(id) : nullptr;
                    s.dc().deactivateAudioSourceForUndoHistory(s.sources.at(id)->getPluginRef(), false);
                    break;
                case Op::createModification:
                    if (s.modifications.count(id) == 0) s.createModification(find(next.modifications, [&](const Modification& x) { return x.id == id; }));
                    else s.dc().deactivateAudioModificationForUndoHistory(s.modifications.at(id)->getPluginRef(), false);
                    break;
                case Op::createSequence: {
                    const auto& added = find(next.sequences, [&](const Sequence& x) { return x.row == row; });
                    s.sequences[row] = std::make_unique<detail::model::RegionSequence>(
                        detail::hostRef<ARA::ARARegionSequenceHostRef>(id), s.dc(), s.sequenceProperties(added));
                    break;
                }
                case Op::createRegion: {
                    const auto& added = find(next.regions, [&](const PlaybackRegion& x) { return x.id == region; });
                    s.regions[region] = std::make_unique<detail::model::PlaybackRegion>(
                        detail::hostRef<ARA::ARAPlaybackRegionHostRef>(id), s.dc(), *s.modifications.at(added.modification), s.regionProperties(added));
                    break;
                }
                case Op::updateRegion:
                    s.regions.at(region)->update(s.regionProperties(find(next.regions, [&](const PlaybackRegion& x) { return x.id == region; })));
                    break;
            }
        }
        for (const auto& now : next.sequences)   // a renamed track
            for (const auto& was : current.sequences)
                if (was.row == now.row && was.name != now.name) s.sequences.at(now.row)->update(s.sequenceProperties(now));
    }
    for (const auto& step : plan.steps)
        if (step.op == Op::createSource) s.sources.at(step.id)->enableAudioSourceSamplesAccess(true);
    for (auto& [instance, renderer] : s.renderers) s.assign(renderer, next);
    current = next;
}

inline bool Session::bind(juce::AudioPluginInstance& instance, int row, juce::String& error, bool tails) {
    if (state->renderers.count(&instance) != 0) { error = "The instance is already bound."; return false; }
    const auto roles = ARA::kARAPlaybackRendererRole | ARA::kARAEditorRendererRole | ARA::kARAEditorViewRole;
    const auto extension = state->controller->bindDocumentToPluginInstance(instance, roles, roles);
    if (!extension.isValid()) { error = "The plug-in refused to join the ARA document."; return false; }
    auto plugin = extension.getPlaybackRendererInterface();
    if (!plugin.isValid()) { error = "The plug-in cannot play ARA regions."; return false; }
    auto& renderer = state->renderers[&instance];
    // JUCE wraps the editor renderer but not the editor view, so the SDK struct it holds is read back out.
    static_assert(sizeof(extension) == sizeof(renderer.extension));
    const ARA::ARAPlugInExtensionInstance* raw{};
    std::memcpy(&raw, &extension, sizeof raw);
    renderer = {row, tails, std::move(plugin), raw, {}};
    state->assign(renderer, current);
    return true;
}

inline bool Session::select(juce::AudioPluginInstance& instance, std::uint32_t regionId) {
    const auto found = state->renderers.find(&instance);
    const auto region = state->regions.find(regionId);
    if (found == state->renderers.end() || region == state->regions.end()) return false;
    const auto* view = found->second.extension->editorViewInterface;
    if (view == nullptr) return false;
    const ARA::ARAPlaybackRegionRef refs[]{region->second->getPluginRef()};
    ARA::ARAViewSelection selection{};
    selection.structSize = ARA::kARAViewSelectionMinSize;
    selection.playbackRegionRefsCount = 1;
    selection.playbackRegionRefs = refs;
    view->notifySelection(found->second.extension->editorViewRef, &selection);
    return true;
}

inline void Session::unbind(juce::AudioPluginInstance& instance) {
    const auto found = state->renderers.find(&instance);
    if (found == state->renderers.end()) return;
    state->releaseAll(found->second);
    state->renderers.erase(found);
}

inline std::vector<std::uint32_t> Session::rendered() const {
    std::set<std::uint32_t> ids;
    for (const auto& [instance, renderer] : state->renderers) ids.insert(renderer.playing.begin(), renderer.playing.end());
    return {ids.begin(), ids.end()};
}

inline juce::MemoryBlock Session::save() {
    juce::MemoryBlock data;
    bool stored = false;
    {
        juce::MemoryOutputStream out(data, false);
        stored = state->dc().storeObjectsToArchive(reinterpret_cast<ARA::ARAArchiveWriterHostRef>(&out), nullptr);
    }
    if (!stored) data.reset();
    return data;
}

inline bool Session::load(const juce::MemoryBlock& data) {
    if (data.isEmpty()) return false;
    const juce::ARAEditGuard edit(state->dc());
    return state->dc().restoreObjectsFromArchive(reinterpret_cast<ARA::ARAArchiveReaderHostRef>(const_cast<juce::MemoryBlock*>(&data)), nullptr);
}

inline bool Session::analyse(std::uint64_t sourceKey, int timeoutMs) {
    const auto source = state->sources.find(sourceKey);
    if (source == state->sources.end()) return false;
    const auto ref = source->second->getPluginRef();
    const ARA::ARAContentType notes = ARA::kARAContentTypeNotes;
    state->dc().requestAudioSourceContentAnalysis(ref, 1, &notes);
    const auto deadline = juce::Time::getMillisecondCounter() + static_cast<juce::uint32>(timeoutMs);
    for (;;) {
        state->dc().notifyModelUpdates();
        if (!state->dc().isAudioSourceContentAnalysisIncomplete(ref, notes)) return true;
        if (juce::Time::getMillisecondCounter() >= deadline) return false;
        juce::Thread::sleep(10);
    }
}

inline bool Session::hasNotes(std::uint64_t sourceKey) const {
    const auto source = state->sources.find(sourceKey);
    return source != state->sources.end() && state->dc().isAudioSourceContentAvailable(source->second->getPluginRef(), ARA::kARAContentTypeNotes);
}

inline std::vector<Note> Session::notes(std::uint32_t regionId, int timeoutMs) {
    const auto region = state->regions.find(regionId);
    if (region == state->regions.end()) return {};
    std::uint64_t source = 0;
    for (const auto& r : current.regions)
        if (r.id == regionId)
            for (const auto& m : current.modifications)
                if (m.id == r.modification) source = m.sourceKey;
    if (!analyse(source, timeoutMs)) return {};
    const auto ref = region->second->getPluginRef();
    if (!state->dc().isPlaybackRegionContentAvailable(ref, ARA::kARAContentTypeNotes)) return {};
    const auto reader = state->dc().createPlaybackRegionContentReader(ref, ARA::kARAContentTypeNotes, nullptr);
    std::vector<Note> found;
    for (ARA::ARAInt32 i = 0, count = state->dc().getContentReaderEventCount(reader); i < count; ++i) {
        const auto& note = *static_cast<const ARA::ARAContentNote*>(state->dc().getContentReaderDataForEvent(reader, i));
        found.push_back({note.startPosition, note.noteDuration, note.frequency, note.volume, note.pitchNumber, 0});
    }
    state->dc().destroyContentReader(reader);
    return found;
}

inline std::int64_t Session::samplesRead() const noexcept { return state->read.load(); }

}  // namespace alien::ara

#endif
