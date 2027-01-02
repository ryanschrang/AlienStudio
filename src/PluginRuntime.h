#pragma once
#include "TrackMask.h"
#include "BusRouting.h"
#include "CallbackDeadline.h"
#include "CrossoverFilter.h"
#include "EffectSlotMix.h"
#include "InternalInput.h"
#include "HardwareIO.h"
#include "InstrumentAuxInput.h"
#include "ParameterAutomation.h"
#include "PluginFault.h"
#include "PluginState.h"
#include "SessionCapacity.h"
#include "TrackLoad.h"
#include <juce_audio_processors/juce_audio_processors.h>
#include <algorithm>
#include <array>
#include <bit>
#include <span>
#include <atomic>
#include <cstdint>
#include <cstring>
#include <memory>
#include <mutex>
#include <vector>

namespace alien {
// Only the audio thread uses buffers/MIDI/delay state. Slot changes, native
// editors and state capture require the owner to detach the device callback.
//
// Every call into plugin code is contained (FaultGuard.h): a crash, a thrown exception or NaN
// output disables that one slot, passes the audio on without it, and queues a report for the
// message thread. A plugin that has failed is never called again - not even to be destroyed,
// because its internal state (held locks, half-freed memory) is unknown. It is parked instead.
class PluginRuntime {
public:
    // Racks: one per Session track, then the master, then the return slots (A-H), then the group buses.
    static constexpr int blockSize = 512, maxDelay = 96000, masterIndex = maxSessionTracks;
    HardwareIO hardware;   // the audio device's channels for the block being rendered; external devices read it
    CallbackDeadline callbackDeadline;   // the engine starts it at the top of each device callback; sandboxed plugins share it
    static constexpr int maxPluginChannels = 64;   // the most channels a hosted instrument may keep (T1-09)
    static constexpr int returnBase = masterIndex + 1, busBase = returnBase + maxReturns, rackCount = busBase + maxBuses;
    static constexpr int returnIndex(int r) noexcept { return returnBase + r; }
    // Channel Rack channels played by plugin instruments (T1-09): one slot per channel, reported in faults as
    // "rack" channelBase + channel (outside the mixer's racks).
    // Both sit above every mixer rack's address whatever the track limit is (LIVE-04).
    static constexpr int maxRackChannels = 64, channelBase = (rackCount + 999) / 1000 * 1000;
    static constexpr int padBase = channelBase + 1000;
    static_assert(rackCount <= channelBase && maxRackChannels <= 1000);
    static constexpr int padAddress(int track, int pad) noexcept { return padBase + track * drumPadCount + pad; }
    static constexpr bool isPad(int rack) noexcept { return rack >= padBase && rack < padBase + maxSessionTracks * drumPadCount; }
    // T1-04 D9: the most notes one block gives a rack channel's instrument: the rack player's whole list for the
    // block can belong to one channel, so each channel's MIDI storage holds all of it (no note-off is cut off).
    static constexpr int rackNotesPerBlock = 1024, rackLiveEvents = 256;
    // Bytes a JUCE MidiBuffer takes for a three-byte message (time stamp, size, data), and the most a channel's
    // buffer holds in one block: the all-notes/sound-off panic on 16 channels, the live events and the notes.
    static constexpr std::size_t midiEventBytes = sizeof(std::int32_t) + sizeof(std::uint16_t) + 3;
    // MIDI-08 part 7: room for the messages an MPE note brings besides itself (its bend range, bend, pressure and
    // slide); past it in a block, notes still play and end on their own channels but without their expression.
    static constexpr int rackExpressionEvents = 1024;
    static constexpr int bendRange[6][2]{{101, 0}, {100, 0}, {6, 48}, {38, 0}, {101, 127}, {100, 127}};   // RPN 0 = 48, null RPN
    static constexpr std::size_t rackChannelMidiBytes = (32 + rackLiveEvents + rackNotesPerBlock + rackExpressionEvents) * midiEventBytes;
    static constexpr bool isRackChannel(int rack) noexcept { return rack >= channelBase && rack < channelBase + maxRackChannels; }
    static constexpr bool isReturn(int rack) noexcept { return rack >= returnBase && rack < busBase; }
    static constexpr int busIndex(int b) noexcept { return busBase + b; }
    static constexpr bool isBus(int rack) noexcept { return rack >= busBase && rack < rackCount; }
    struct PlayHead final : juce::AudioPlayHead {
        PositionInfo info;
        juce::Optional<PositionInfo> getPosition() const override { return info; }
    } playHead;
    // An atomic flag that can still be copied, so a Slot can be moved into a Rack.
    struct Flag {
        std::atomic<bool> value{false};
        Flag() = default;
        Flag(const Flag& other) noexcept : value(other.value.load()) {}
        Flag& operator=(const Flag& other) noexcept { value.store(other.value.load()); return *this; }
        bool get() const noexcept { return value.load(std::memory_order_acquire); }
        void set(bool state) noexcept { value.store(state, std::memory_order_release); }
    };
    struct WetAmount {
        static_assert(std::atomic<float>::is_always_lock_free);
        WetAmount() = default;
        WetAmount(const WetAmount& other) noexcept : value(other.get()) {}
        WetAmount& operator=(const WetAmount& other) noexcept { set(other.get()); return *this; }
        float get() const noexcept { return value.load(std::memory_order_relaxed); }
        void set(float wet) noexcept { value.store(wet, std::memory_order_relaxed); }
    private:
        std::atomic<float> value{1.0f};
    };
    struct Slot {
        WetAmount wet;
        EffectSlotMix mix;
        std::unique_ptr<juce::AudioProcessor> processor;
        bool bypass{}, prepared{};
        // PARITY-33: a Song bypass lane's value for the block numbered `laneBlock` (audio thread).
        std::uint32_t laneBlock{};
        bool laneBypass{};
        std::uint16_t stepStamp{};   // T1-04 D41: the block in which an audio-rate LFO moves this slot (in padding)
        std::uint64_t instanceId{}; // assigned by the host off the audio thread
        Flag faulted;               // set by whichever thread saw the failure; cleared only by unloading the slot
        juce::String name;          // for reports; the host fills it in when it loads the plugin
        juce::String description;   // the plugin's saved description (message thread), so a crash can be traced to its file
        juce::MemoryBlock knownState;   // its state as last loaded, saved or reported (message thread)
        int keyIndex{-1};           // what keys this effect's sidechain input (set while the slot is loaded), or -1
        KeySource keyFrom{KeySource::track};
    };
    // A track's instrument layers (instrument racks part 2) are reported and bound as slots layerSlotBase + layer,
    // past the first eight FX slots; -1 stays the instrument.
    static constexpr int layerSlotBase = 8;
    static constexpr bool isLayerSlot(int index) noexcept { return index >= layerSlotBase && index < layerSlotBase + maxInstrumentLayers; }
    // A layer's own FX (part 3): slot layerEffectSlotBase + layer * maxLayerEffects + effect.
    static constexpr int layerEffectSlotBase = layerSlotBase + maxInstrumentLayers;
    static constexpr int layerEffectSlot(int layer, int effect) noexcept { return layerEffectSlotBase + layer * maxLayerEffects + effect; }
    static constexpr bool isLayerEffectSlot(int index) noexcept { return index >= layerEffectSlotBase && index < layerEffectSlotBase + maxInstrumentLayers * maxLayerEffects; }
    // FX slots 9 to 32 (format 103) are bound after the layers' own FX, so the numbers every older project and binding
    // uses for the first eight FX, the layers and their FX stay the same. fxSlot() turns an FX index into its slot number.
    static constexpr int baseEffectSlots = alien::baseEffectSlots, maxEffectSlots = alien::maxEffectSlots;
    static constexpr int extraEffectSlotBase = alien::extraEffectSlotBase;
    static constexpr int fxSlot(int effect) noexcept { return fxSlotCode(effect); }
    static constexpr bool isExtraEffectSlot(int index) noexcept { return index >= extraEffectSlotBase && index < extraEffectSlotBase + maxEffectSlots - baseEffectSlots; }
    // The FX index a slot number names, or -1 when it is not an FX slot.
    static constexpr int fxIndex(int index) noexcept {
        return index >= 0 && index < baseEffectSlots ? index : isExtraEffectSlot(index) ? index - extraEffectSlotBase + baseEffectSlots : -1;
    }
    static_assert(extraEffectSlotBase + maxEffectSlots - baseEffectSlots == automation::maxBoundSlot, "automation binds every slot");
    // REQ-02: past every slot automation can bind, so a MIDI effect's parameters are never bound.
    static constexpr int midiEffectSlot = automation::maxBoundSlot;
    struct LayerSettings { int lowKey{0}, highKey{127}; float gain{1.0f}; int lowVelocity{1}, highVelocity{127}, transpose{0}; };
    struct Rack {
        Slot instrument;
        bool instrumentAssigned{}, frozen{};
        std::array<Slot,maxEffectSlots> effects;
        int effectCount{};
        int postFader{};   // REQ-27: how many of the last FX run after the fader (tracks only, not with parallel chains)
        Slot midiEffect;   // REQ-02: runs over the track's MIDI before the instrument and layers hear it
        std::array<Slot,maxInstrumentLayers> layers;   // a track's extra instruments, set by the host while detached
        std::array<LayerSettings,maxInstrumentLayers> layerSettings;
        int layerCount{};
        std::array<std::array<Slot,maxLayerEffects>,maxInstrumentLayers> layerEffects;   // each layer's own FX
        std::array<int,maxInstrumentLayers> layerEffectCount{};
        // Parallel chains (ROADMAP 6.3): which chain each FX slot belongs to and how the chains mix. `parallel.chains` of 0
        // is the ordinary serial rack. The mix is set by the host while detached; the audio thread keeps the levels it
        // last used, to ramp from them.
        std::array<std::uint8_t,maxEffectSlots> effectChain{};
        ParallelRack parallel;
        std::array<float,maxParallelChains> chainLevel{};
        bool chainLevelKnown{};
        std::array<float,patcher::maxEdges> patchGain{};   // PARITY-37: each Patcher edge's level as the last block ended, to ramp from
        bool patchGainKnown{};
        Slot& slotAt(int index) noexcept {   // the instrument, an FX slot, a layer or a layer's effect
            if (index < 0) return instrument;
            if (index == midiEffectSlot) return midiEffect;
            if (isLayerSlot(index)) return layers[static_cast<std::size_t>(index - layerSlotBase)];
            if (isLayerEffectSlot(index)) {
                const int at = index - layerEffectSlotBase;
                return layerEffects[static_cast<std::size_t>(at / maxLayerEffects)][static_cast<std::size_t>(at % maxLayerEffects)];
            }
            return effects[static_cast<std::size_t>(isExtraEffectSlot(index) ? fxIndex(index) : index)];
        }
    };
    struct PadChain {
        explicit PadChain(int address) : address(address), buffer(2, blockSize) { buffer.clear(); }
        int address;
        std::array<Slot, drumPadInsertCount> slots;
        juce::AudioBuffer<float> buffer;
    };
    // Host-owned, rebuilt with the callback detached. Only configured pads
    // allocate plugin and audio storage, and the sample loop uses direct lookup.
    std::vector<std::unique_ptr<PadChain>> padChains;
    std::array<PadChain*, maxSessionTracks * drumPadCount> padLookup{};
    PadChain* padChain(int address) noexcept {
        return isPad(address) ? padLookup[static_cast<std::size_t>(address - padBase)] : nullptr;
    }
    PadChain& ensurePadChain(int address) {
        auto& existing = padLookup[static_cast<std::size_t>(address - padBase)];
        if (existing == nullptr) {
            padChains.push_back(std::make_unique<PadChain>(address));
            existing = padChains.back().get();
        }
        return *existing;
    }
    // REQ-09: one track's pad chains, when only that rack is loaded again.
    void clearPadChains(int track) {
        std::erase_if(padChains, [&](const std::unique_ptr<PadChain>& pad) {
            const int index = pad->address - padBase;
            if (index / drumPadCount != track) return false;
            for (std::size_t slot = 0; slot < pad->slots.size(); ++slot) destroy(pad->slots[slot], pad->address, static_cast<int>(slot));
            padLookup[static_cast<std::size_t>(index)] = nullptr;
            return true;
        });
    }
    void clearPadChains() {
        for (auto& pad : padChains)
            for (std::size_t slot = 0; slot < pad->slots.size(); ++slot)
                destroy(pad->slots[slot], pad->address, static_cast<int>(slot));
        padChains.clear();
        padLookup.fill(nullptr);
    }
    bool capturePad(std::size_t track, std::size_t pad, int sample, float left, float right) noexcept {
        auto* chain = padLookup[track * drumPadCount + pad];
        if (chain == nullptr) return false;
        chain->buffer.addSample(0, sample, left);
        chain->buffer.addSample(1, sample, right);
        return true;
    }
    void processPad(PadChain& pad, const DrumPadInsertChain& stock, int samples) {
        for (std::size_t i = 0; i < pad.slots.size(); ++i) {
            auto& slot = pad.slots[i];
            if (slot.description.isNotEmpty()) {
                emptyMidi.clear();
                process(slot, pad.address, static_cast<int>(i), pad.buffer, emptyMidi, samples);
            } else if (stock[i].effect != DrumPadEffect::off) {
                auto* left = pad.buffer.getWritePointer(0);
                auto* right = pad.buffer.getWritePointer(1);
                for (int s = 0; s < samples; ++s) processDrumPadInsert(stock[i], left[s], right[s]);
            }
        }
    }
    std::array<Rack, rackCount> racks;
    std::array<Slot, maxRackChannels> rackChannels;   // the rack's plugin instruments, by channel
    std::array<juce::AudioBuffer<float>, maxSessionTracks> tracks;
    // REQ-17: per track, the smoothed share of a block's time its instrument and FX take (track_load::share). The audio
    // thread is the only writer.
    std::array<std::atomic<float>, maxSessionTracks> trackLoad{};
    // REQ-22: the same share for each plugin, by rack and slot number (-1 is the instrument, up to midiEffectSlot). The audio
    // thread stores one number each time a plugin runs; pluginCosts() reads them on the message thread.
    static constexpr int loadCodes = midiEffectSlot + 2;
    std::array<std::atomic<float>, static_cast<std::size_t>(rackCount) * loadCodes> slotLoad{};
    // The plugins of one rack that are running, dearest first. Message thread only (it reads the rack's slots).
    std::vector<track_load::PluginCost> pluginCosts(int rack) {
        std::vector<track_load::PluginCost> costs;
        if (rack < 0 || rack >= rackCount) return costs;
        auto& r = racks[static_cast<std::size_t>(rack)];
        for (int code = -1; code <= midiEffectSlot; ++code) {
            const auto& slot = r.slotAt(code);
            const float share = slotLoad[static_cast<std::size_t>(rack) * loadCodes + static_cast<std::size_t>(code + 1)].load(std::memory_order_relaxed);
            if (slot.processor && !slot.bypass && !slot.faulted.get() && share > 0.0f) costs.push_back({slot.name, share});
        }
        track_load::sortByCost(costs);
        return costs;
    }
    juce::AudioBuffer<float> live, master;
    std::array<juce::AudioBuffer<float>, maxReturns> returns;   // what the tracks send to each return, then its FX
    std::array<juce::AudioBuffer<float>, maxBuses> buses;       // the tracks routed to each group bus, then its FX
    std::array<juce::AudioBuffer<float>, maxBuses> busFeed;     // what other buses send into each bus, lined up behind the slowest of them (ROADMAP 7.2)
    // REQ-27: a track with post-fader inserts keeps its block from before the fader here, for pre-fader sends and
    // freezing. Only such tracks hold one (setPostFader).
    std::array<juce::AudioBuffer<float>, maxSessionTracks> preFader;
    // Control thread, with the callback detached: how many of the track's last FX run after its fader.
    void setPostFader(std::size_t track, int count) {
        racks[track].postFader = count;
        preFader[track].setSize(count > 0 ? 2 : 0, count > 0 ? blockSize : 0);
    }
    // The count that applies now: never more than the rack holds, and none with parallel chains.
    static int postFaderCount(const Rack& rack) noexcept {
        return rack.parallel.routed() ? 0 : std::clamp(rack.postFader, 0, rack.effectCount);
    }
    // Audio thread: the FX after the fader, on the track's faded block. They run on a frozen track too, whose
    // audio was captured before the fader.
    void runPostFader(std::size_t t, int samples) {
        auto& rack = racks[t];
        for (int i = rack.effectCount - postFaderCount(rack); i < rack.effectCount; ++i) {
            emptyMidi.clear(); process(rack.effects[static_cast<std::size_t>(i)], static_cast<int>(t), fxSlot(i), tracks[t], emptyMidi, std::min(samples, blockSize));
        }
    }
    std::array<juce::MidiBuffer, maxSessionTracks> midi;
    int sampleOffset{};
    // T1-04 D11: the most MIDI events (notes, controllers, pitch bend) a track's instrument is given in one block.
    // Past it the event is dropped and counted, and the next block tells every instrument to end its notes, so
    // a dropped note-off cannot leave one held. The track buffers hold that many, their panics and some silences.
    static constexpr int trackEventsPerBlock = 4096;
    static constexpr std::size_t trackMidiBytes = 65536;
    static_assert((trackEventsPerBlock + 32 * 8) * midiEventBytes <= trackMidiBytes, "a full block of track MIDI never reallocates");
    // Audio thread writes, any thread reads: events for track instruments dropped since the runtime was made.
    std::uint64_t droppedTrackEvents() const noexcept { return droppedTrack.load(std::memory_order_relaxed); }
    std::array<int,maxSessionTracks> eventCounts{};
    std::atomic<bool> panic{};
    FaultQueue faults;                          // read by the message thread (PluginHost::poll)
    // Which plugin parameter each automation target is, sorted (ParameterAutomation.h). Replaced by the
    // host while the device callback is detached, after every restore; read by the audio thread.
    std::vector<automation::ParameterBinding> parameterBindings;
    // PARITY-33: where each plugin with an identity is, under the bypass parameter ID, for bypass lanes. Sorted like the above.
    std::vector<automation::ParameterBinding> bypassBindings;
    // Audio thread: once a block, before any lane is applied, so a bypass lane holds only while it keeps being applied.
    void beginAutomationBlock() noexcept { if (++automationBlock == 0) automationBlock = 1; }
    bool laneHolds(const Slot& slot) const noexcept { return slot.laneBlock == automationBlock; }
    bool bypassed(const Slot& slot) const noexcept { return laneHolds(slot) ? slot.laneBypass : slot.bypass; }
    std::uint32_t automationBlock{1};
    std::atomic<std::uint32_t> faultCount{0};   // every fault ever recorded here; an export compares before and after

    PluginRuntime() { prepare(44100); }
    PluginRuntime(const PluginRuntime&) = delete;
    PluginRuntime& operator=(const PluginRuntime&) = delete;
    ~PluginRuntime() {
        clearPadChains();
        for (auto& stage : stages) { delete stage.pending.exchange(nullptr); delete stage.retired.exchange(nullptr); }
        for (auto& stage : channelStages) { delete stage.pending.exchange(nullptr); delete stage.retired.exchange(nullptr); }
        for (int r=0;r<rackCount;++r) {
            destroy(racks[static_cast<std::size_t>(r)].instrument,r,-1);
            destroy(racks[static_cast<std::size_t>(r)].midiEffect,r,midiEffectSlot);
            for (int i=0;i<static_cast<int>(racks[static_cast<std::size_t>(r)].effects.size());++i) destroy(racks[static_cast<std::size_t>(r)].effects[static_cast<std::size_t>(i)],r,fxSlot(i));
            for (int l=0;l<maxInstrumentLayers;++l) destroy(racks[static_cast<std::size_t>(r)].layers[static_cast<std::size_t>(l)],r,layerSlotBase+l);
            for (int l=0;l<maxInstrumentLayers;++l) for (int e=0;e<maxLayerEffects;++e)
                destroy(racks[static_cast<std::size_t>(r)].layerEffects[static_cast<std::size_t>(l)][static_cast<std::size_t>(e)],r,layerEffectSlot(l,e));
        }
        for (int c=0;c<maxRackChannels;++c) destroy(rackChannels[static_cast<std::size_t>(c)],channelBase+c,-1);
    }
    // Records that `slot` failed and disables it. Safe on the audio thread: no allocation, no lock.
    void markFaulted(Slot& slot,int rack,int index,PluginPhase phase,const fault::Fault& fault,bool nonFinite=false) noexcept {
        slot.faulted.set(true);
        PluginFault report; report.rack=rack; report.slot=index; report.phase=phase; report.fault=fault; report.nonFiniteOutput=nonFinite;
        report.samplePosition=renderedSamples;
        faults.push(report);
        faultCount.fetch_add(1,std::memory_order_acq_rel);
    }
    // Parks a failed processor. It is deliberately never destroyed: its destructor would run the
    // same broken code, possibly waiting on a lock the crash left held. Memory is reclaimed at exit.
    static void quarantine(std::unique_ptr<juce::AudioProcessor>& processor) {
        if (!processor) return;
        static std::mutex* const guard = new std::mutex;
        static std::vector<juce::AudioProcessor*>* const parked = new std::vector<juce::AudioProcessor*>;
        std::lock_guard<std::mutex> lock(*guard);
        parked->push_back(processor.release());
        quarantineTally().fetch_add(1);
    }
    static std::size_t quarantinedCount() { return quarantineTally().load(); }
    // Message thread. Releases and destroys a slot's processor, or parks it if it ever failed.
    void destroy(Slot& slot,int rack=-1,int index=-2) {
        if (!slot.processor) { slot.prepared=false; return; }
        if (!slot.faulted.get()) release(slot,rack,index);
        if (slot.faulted.get()) { quarantine(slot.processor); slot.prepared=false; return; }
        juce::AudioProcessor* raw=slot.processor.release();
        fault::Fault fault;
        if (!fault::guarded([&]{ delete raw; },fault)) {
            PluginFault report; report.rack=rack; report.slot=index; report.phase=PluginPhase::release; report.fault=fault;
            faults.push(report); faultCount.fetch_add(1,std::memory_order_acq_rel);
        }
        slot.prepared=false;
    }
    // Message thread (or the thread that owns an idle engine).
    void release(Slot& slot,int rack=-1,int index=-2) {
        if(!slot.processor || !slot.prepared) return;
        slot.prepared=false;
        if(slot.faulted.get()) return;
        fault::Fault fault;
        if (!fault::guarded([&]{ slot.processor->releaseResources(); },fault)) markFaulted(slot,rack,index,PluginPhase::release,fault);
    }
    void prepare(double sampleRate) {
        rate = sampleRate; renderedSamples = 0;
        for (auto& b : tracks) b.setSize(2, blockSize);
        live.setSize(2, blockSize); master.setSize(2, blockSize);
        for (auto& b : returns) b.setSize(2, blockSize);
        for (auto& b : buses) b.setSize(2, blockSize);
        for (auto& b : busFeed) b.setSize(2, blockSize);
        for (std::size_t t = 0, n = reservedTracks(); t < n; ++t) midi[t].ensureSize(trackMidiBytes);
        midiSized = true;
        layerMidi.ensureSize(trackMidiBytes);
        layerScratch.setSize(2, blockSize);
        chainScratch.setSize(2, blockSize); chainMix.setSize(2, blockSize);
        for (auto& b : bandBuffers) b.setSize(2, blockSize);
        for (auto& b : patchNodes) b.setSize(2, blockSize);
        for (auto& m : channelMidi) m.ensureSize(rackChannelMidiBytes);
        channelScratch.setSize(2, blockSize);
        emptyMidi.ensureSize(65536);
        for (int r=0;r<rackCount;++r) {
            auto& rack=racks[static_cast<std::size_t>(r)];
            prepareSlot(rack.instrument,r,-1);
            prepareSlot(rack.midiEffect,r,midiEffectSlot);
            for (int i=0;i<static_cast<int>(rack.effects.size());++i) prepareSlot(rack.effects[static_cast<std::size_t>(i)],r,fxSlot(i));
            for (int l=0;l<maxInstrumentLayers;++l) prepareSlot(rack.layers[static_cast<std::size_t>(l)],r,layerSlotBase+l);
            for (int l=0;l<maxInstrumentLayers;++l) for (int e=0;e<maxLayerEffects;++e)
                prepareSlot(rack.layerEffects[static_cast<std::size_t>(l)][static_cast<std::size_t>(e)],r,layerEffectSlot(l,e));
        }
        for (int c=0;c<maxRackChannels;++c) prepareSlot(rackChannels[static_cast<std::size_t>(c)],channelBase+c,-1);
        for (auto& pad : padChains)
            for (std::size_t slot = 0; slot < pad->slots.size(); ++slot)
                prepareSlot(pad->slots[slot], pad->address, static_cast<int>(slot));
        // Every stage starts empty at its new size; the callback is detached, so adopt it now.
        reserveAlignment(true);
        adoptAlignment();
        reclaimAlignment();
        channelPanic = true;
        panic.store(true);
    }
    // ---- Track slots (LIVE-04) ---------------------------------------------------------------------------
    // A track slot's MIDI buffer and alignment lines exist once the slot is reserved. A runtime used on
    // its own has every compiled slot; the engine starts with none and reserves them as tracks are added.
    // Message thread, before prepare().
    void reserveNoTracks() noexcept { reserved.store(0, std::memory_order_release); }
    // Message thread. The callback leaves slots from reservedTracks() up alone, so they can be sized while it runs.
    void reserveTracks(std::size_t n) {
        n = std::min(n, midi.size());
        const auto held = reservedTracks();
        if (n <= held) return;
        if (midiSized) for (auto t = held; t < n; ++t) midi[t].ensureSize(trackMidiBytes);
        reserved.store(n, std::memory_order_release);
        if (midiSized) reserveAlignment();
    }
    std::size_t reservedTracks() const noexcept { return reserved.load(std::memory_order_acquire); }
    // Alignment lines are reserved 32 tracks at a time, because new storage starts empty: a stage that
    // holds latency then loses it once in 32 new tracks, not at every one.
    static constexpr int alignmentTracks(std::size_t n) noexcept {
        return std::min(maxSessionTracks, (std::max(static_cast<int>(n), 1) + 31) / 32 * 32);
    }
    // ---- Alignment delay budgets (T1-04 D) --------------------------------------------------------------
    // The delay lines that line tracks, rack instruments, buses and returns up behind the slowest plugin
    // chain are sized to the latency the loaded plugins report, not to maxDelay: a project without latent
    // plugins holds no alignment audio at all. There are four stages, each sized on its own, so a stage
    // that grows does not disturb the others.
    // layerAlignment lines a track's instrument and its layers up with each other (instrument racks part 2).
    enum AlignmentStage { trackAlignment, sourceAlignment, busAlignment, returnAlignment, layerAlignment, parallelAlignment, alignmentStageCount };
    // parallelAlignment lines a rack's parallel FX chains up with each other (ROADMAP 6.3).
    // A stage's line length is the latency it needs, rounded up to this many samples (0 stays 0), so a
    // plugin whose latency moves a little does not reallocate every time.
    static constexpr int alignmentGranule = 1024;
    static constexpr int roundedAlignment(int samples) noexcept {
        samples = std::clamp(samples, 0, maxDelay);
        return samples == 0 ? 0 : std::min(maxDelay, (samples + alignmentGranule - 1) / alignmentGranule * alignmentGranule);
    }
    // Control thread, with the callback detached. The buffers are allocated only
    // for active destinations, and their bus offsets are computed once.
    bool configureInstrumentOutputs(std::span<const InstrumentAuxRoute> routes) {
        std::size_t installed = 0;
        auxSource.fill({});
        for (auto& destinations : auxDestinations) destinations.reset();
        for (const auto& route : routes) {
            if (route.source < 0 || route.source >= maxSessionTracks || route.destination < 0
                || route.destination >= maxSessionTracks || route.source == route.destination || route.bus < 1)
                continue;
            const auto& slot = racks[static_cast<std::size_t>(route.source)].instrument;
            if (!slot.processor || slot.faulted.get() || route.bus >= slot.processor->getBusCount(false)) continue;
            const auto* bus = slot.processor->getBus(false, route.bus);
            const int channels = bus != nullptr ? bus->getNumberOfChannels() : 0;
            if (channels < 1 || channels > 2) continue;
            const int first = slot.processor->getChannelIndexInProcessBlockBuffer(false, route.bus, 0);
            if (first < 2 || first + channels > maxPluginChannels) continue;
            const auto dest = static_cast<std::size_t>(route.destination);
            if (auxSource[dest].track >= 0 || slotLatency(slot) + effectsLatency(racks[dest]) > maxDelay) continue;
            ++installed;
            auxSource[dest] = {route.source, first, first + channels - 1};
            auxDestinations[static_cast<std::size_t>(route.source)].set(dest);
            auxiliary[dest].setSize(2, blockSize);
        }
        for (std::size_t t = 0; t < auxSource.size(); ++t)
            if (auxSource[t].track < 0) auxiliary[t].setSize(0, 0);
        reserveAlignment(true);
        return installed == routes.size();
    }

    // The latency each stage must hold for the plugins as they report themselves now, on every track
    // slot (not only those in use, so a track coming into use never needs more).
    std::array<int, alignmentStageCount> alignmentNeeded() const noexcept {
        int track = 0, layered = 0, parallel = 0;
        for (int r = 0; r < rackCount; ++r) parallel = std::max(parallel, chainsLatency(racks[static_cast<std::size_t>(r)]));
        for (int t = 0; t < maxSessionTracks; ++t) {
            const auto& rack = racks[static_cast<std::size_t>(t)];
            track = std::max(track, trackLatency(static_cast<std::size_t>(t)));
            if (rack.layerCount > 0 && !rack.frozen) layered = std::max(layered, instrumentLatency(rack));
        }
        return {track, rackChannelLatency(), busLatency(), returnLatency(), layered, parallel};
    }
    // Message thread (or the owner of an idle engine). Allocates new storage for each stage that needs
    // more than it has, or, with `shrink`, a different amount; the audio thread adopts it at its next
    // begin(). Never blocks the callback. Returns how many stages were replaced.
    int reserveAlignment(bool shrink = false) {
        reclaimAlignment();
        const auto needed = alignmentNeeded();
        int replaced = 0;
        for (int s = 0; s < alignmentStageCount; ++s) {
            auto& stage = stages[static_cast<std::size_t>(s)];
            const auto which = static_cast<AlignmentStage>(s);
            int target = roundedAlignment(needed[static_cast<std::size_t>(s)]);
            if (!shrink) target = std::max(target, stage.published);
            const int lineTracks = perTrack(which) ? alignmentTracks(reservedTracks()) : 0;
            if (stage.published >= 0 && target == stage.published && lineTracks == stage.publishedTracks) continue;
            auto storage = std::make_unique<AlignmentStorage>();
            storage->capacity = target;
            storage->tracks = lineTracks;
            storage->samples.assign(static_cast<std::size_t>(linesIn(which, lineTracks)) * 2u * static_cast<std::size_t>(target + 1), 0.0f);
            stage.publishedTracks = lineTracks;
            delete stage.pending.exchange(storage.release(), std::memory_order_acq_rel);   // one the callback never took
            stage.published = target;
            ++replaced;
        }
        // T1-04 D15: each loaded Channel Rack instrument's line, as long as the slowest instrument's latency (the
        // most it waits). A channel that never had an instrument holds nothing; one whose instrument went keeps
        // its line until a shrink. A freshly loaded instrument always gets a new, empty line (see prepareSlot).
        const int channelTarget = roundedAlignment(needed[sourceAlignment]);
        for (int c = 0; c < maxRackChannels; ++c) {
            auto& stage = channelStages[static_cast<std::size_t>(c)];
            const bool loaded = rackChannels[static_cast<std::size_t>(c)].processor != nullptr;
            const int target = loaded ? channelTarget : 0;
            if (!loaded && (stage.published < 0 || !shrink)) continue;
            if (stage.published >= 0 && (target == stage.published || (!shrink && target < stage.published))) continue;
            auto storage = std::make_unique<AlignmentStorage>();
            storage->capacity = target;
            storage->samples.assign(2u * static_cast<std::size_t>(target + 1), 0.0f);
            delete stage.pending.exchange(storage.release(), std::memory_order_acq_rel);
            stage.published = target;
            ++replaced;
        }
        return replaced;
    }
    // Message thread: frees the storage the audio thread has stopped using.
    void reclaimAlignment() noexcept {
        for (auto& stage : stages) delete stage.retired.exchange(nullptr, std::memory_order_acq_rel);
        for (auto& stage : channelStages) delete stage.retired.exchange(nullptr, std::memory_order_acq_rel);
    }
    // The samples a stage's lines can hold now (what the callback uses), or -1 before any was adopted.
    int alignmentCapacity(AlignmentStage stage) const noexcept {
        const auto& s = stages[static_cast<std::size_t>(stage)];
        return s.active ? s.active->capacity : -1;
    }
    // The samples Channel Rack channel `c`'s instrument line holds now (what the callback uses), or -1 if it has
    // none (D15).
    int channelAlignmentCapacity(int c) const noexcept {
        if (c < 0 || c >= maxRackChannels) return -1;
        const auto& s = channelStages[static_cast<std::size_t>(c)];
        return s.active ? s.active->capacity : -1;
    }
    // Bytes of alignment audio in use by the callback, across the four stages and the rack instruments' lines.
    std::size_t alignmentBytes() const noexcept {
        std::size_t bytes = 0;
        for (const auto& stage : stages) if (stage.active) bytes += stage.active->samples.size() * sizeof(float);
        for (const auto& stage : channelStages) if (stage.active) bytes += stage.active->samples.size() * sizeof(float);
        return bytes;
    }
    // Blocks in which some line had to delay less than it should, because a plugin reported more latency
    // than its stage held (until reserveAlignment grows it). An export compares before and after.
    std::uint32_t alignmentShortfalls() const noexcept { return shortfalls.load(std::memory_order_acquire); }
    // The latency a chain's plugins report now, before it is clamped to maxDelay (T1-04 D13): mixer rack `rack`
    // (a track, the master, a bus or a return) or Channel Rack instrument channelBase + channel. Anything above
    // maxDelay cannot be lined up, so that chain plays late by the difference. Message thread.
    std::int64_t reportedLatency(int rack) const noexcept {
        const auto raw = [](const Slot& slot) -> std::int64_t {
            return slot.processor && !slot.bypass && !slot.faulted.get() ? std::max(0, slot.processor->getLatencySamples()) : 0;
        };
        if (isRackChannel(rack)) return raw(rackChannels[static_cast<std::size_t>(rack - channelBase)]);
        if (rack < 0 || rack >= rackCount) return 0;
        const auto& chain = racks[static_cast<std::size_t>(rack)];
        if (chain.frozen) return 0;
        std::int64_t latency = raw(chain.instrument);
        for (int l = 0; l < chain.layerCount; ++l) {
            std::int64_t path = raw(chain.layers[static_cast<std::size_t>(l)]);
            for (int e = 0; e < chain.layerEffectCount[static_cast<std::size_t>(l)]; ++e) path += raw(chain.layerEffects[static_cast<std::size_t>(l)][static_cast<std::size_t>(e)]);
            latency = std::max(latency, path);
        }
        if (chain.parallel.patch.on) {
            int order[patcher::maxFx]{};
            const int n = chain.parallel.patch.order(chain.effectCount, order);
            const auto timing = patchTiming(chain, order, n, [&](const Slot& s) { return raw(s); });
            return latency + timing.total;
        }
        if (!chain.parallel.active()) {
            for (int i = 0; i < chain.effectCount; ++i) latency += raw(chain.effects[static_cast<std::size_t>(i)]);
            return latency;
        }
        std::int64_t slowest = 0;   // parallel chains: the slowest one
        for (int c = 0; c < chain.parallel.chains; ++c) {
            std::int64_t path = 0;
            for (int i = 0; i < chain.effectCount; ++i) if (chain.effectChain[static_cast<std::size_t>(i)] == c) path += raw(chain.effects[static_cast<std::size_t>(i)]);
            slowest = std::max(slowest, path);
        }
        return latency + slowest;
    }
    void silence(std::size_t track, int onlyChannel = 0) noexcept {
        if (track >= reservedTracks()) return;
        for (int channel=1;channel<=16;++channel) {
            if (onlyChannel != 0 && channel != onlyChannel) continue;
            midi[track].addEvent(juce::MidiMessage::allSoundOff(channel),sampleOffset);
            midi[track].addEvent(juce::MidiMessage::allNotesOff(channel),sampleOffset);
        }
    }
    // `seconds` is the song time at `ppq` when a tempo map makes it more than ppq at `bpm`.
    // A song with a time signature map passes the meter and where the bar at `ppq` began.
    void begin(int samples, double bpm, bool playing, double ppq, double seconds = -1.0,
               int numerator = 4, int denominator = 4, double barStartPpq = -1.0) noexcept {
        for (auto& b : tracks) b.clear(); live.clear(); master.clear();
        for (auto& pad : padChains) pad->buffer.clear();
        for (auto& b : returns) b.clear();
        for (auto& b : buses) b.clear();
        for (auto& b : busFeed) b.clear();
        for (std::size_t t = 0, n = reservedTracks(); t < n; ++t) midi[t].clear();
        // The mixer writes every track's and bus's key each block; a return that does not exist is skipped,
        // so its key is cleared here rather than left over from when it did.
        for (auto& key : returnKeys) for (auto& channel : key) channel.fill(0.0f);
        sampleOffset = 0; currentSamples = samples; eventCounts.fill(0);
        stepping.lfos = nullptr;
        for (auto& buffer : auxiliary)
            if (buffer.getNumChannels() != 0) buffer.clear(0, std::min(samples, blockSize));
        playHead.info.setBpm(bpm);
        const auto timelineSamples = static_cast<juce::int64>(std::llround(seconds >= 0.0 ? seconds * rate : ppq * rate * 60.0 / bpm));
        playHead.info.setTimeInSamples(timelineSamples);
        playHead.info.setTimeInSeconds(timelineSamples / rate);
        playHead.info.setPpqPosition(ppq);
        playHead.info.setPpqPositionOfLastBarStart(barStartPpq >= 0.0 ? barStartPpq : std::floor(ppq / 4.0) * 4.0);
        playHead.info.setTimeSignature(juce::AudioPlayHead::TimeSignature{numerator,denominator});
        playHead.info.setIsPlaying(playing);
        loopAndRecording(false, {}, false);
        adoptAlignment(); shortBlock = false;
        if (panic.exchange(false)) for (std::size_t t = 0, n = reservedTracks(); t < n; ++t)
            for (int ch = 1; ch <= 16; ++ch) { midi[t].addEvent(juce::MidiMessage::allSoundOff(ch),0); midi[t].addEvent(juce::MidiMessage::allNotesOff(ch),0); }
    }
    // After begin(): whether the song is looping, where its loop lies, and whether the app is recording.
    void loopAndRecording(bool looping, juce::Optional<juce::AudioPlayHead::LoopPoints> loop, bool recording) noexcept {
        playHead.info.setIsLooping(looping);
        playHead.info.setLoopPoints(loop);
        playHead.info.setIsRecording(recording);
    }
    // A track with an instrument or instrument layers plays its notes through plugins; the built-in sound gives way.
    bool hasInstrument(std::size_t track) const noexcept { return racks[track].instrumentAssigned || racks[track].layerCount > 0; }
    // Track slots processed this block (T1-04 C), after begin(): slots 0..n-1. A slot leaving use stops keying
    // sidechains and its delay lines forget what they hold, so it never plays again; a slot coming into use tells
    // its instrument to end every note. Slots out of use cost nothing in instruments(), effectsAndAlign() or alignment.
    void useTracks(std::size_t n) noexcept {
        n = std::clamp<std::size_t>(n, 1, tracks.size());
        for (auto t = n; t < inUse; ++t) { keys[t] = {}; postKeys[t] = {}; delays[t].forget(); sourceDelays[t].forget(); for (auto& d : layerDelays[t]) d.forget(); for (auto& d : parallelDelays[t]) d.forget(); }
        for (auto t = inUse; t < n; ++t) silence(t);
        inUse = n;
    }
    std::size_t tracksInUse() const noexcept { return inUse; }
    // The mixer hands over the keys it makes, sample by sample: each track after its fader and pan,
    // each bus after its strip, each return after its strip (MIX-04).
    void keyPostFader(std::size_t track, int i, float left, float right) noexcept { store(postKeys, track, i, left, right); }
    void keyBus(std::size_t bus, int i, float left, float right) noexcept { store(busKeys, bus, i, left, right); }
    // A bus that is silent for the whole block keys silence, as keyBus would for each of its samples (T1-04 D27).
    void silentBusKey(std::size_t bus, int samples) noexcept { silence(busKeys, bus, samples); }
    // A track that is silent for the whole block keys silence, as keyPostFader would for each sample (T1-04 D29).
    void silentPostFaderKey(std::size_t track, int samples) noexcept { silence(postKeys, track, samples); }
    void keyReturn(std::size_t r, int i, float left, float right) noexcept { store(returnKeys, r, i, left, right); }
    // Where in the mix a rack runs, which decides the keys it can hear.
    static constexpr RackStage stageOf(int rack) noexcept {
        return rack < maxSessionTracks ? RackStage::track : rack == masterIndex ? RackStage::master
             : isReturn(rack) ? RackStage::returnTrack : RackStage::bus;
    }
    void controller(std::size_t track,int channel,int number,int value) noexcept {
        if(track<tracks.size()&&!racks[track].frozen&&channel>=1&&channel<=16&&number>=0&&number<128&&value>=0&&value<128&&roomFor(track))
            midi[track].addEvent(juce::MidiMessage::controllerEvent(channel,number,value),sampleOffset);
    }
    void pitchWheel(std::size_t track,int channel,int value) noexcept {
        if(track<tracks.size()&&!racks[track].frozen&&channel>=1&&channel<=16&&roomFor(track))
            midi[track].addEvent(juce::MidiMessage::pitchWheel(channel,std::clamp(value,0,16383)),sampleOffset);
    }
    // MIDI-08: channel pressure (an MPE note's pressure) for the track's instrument.
    void channelPressure(std::size_t track,int channel,int value) noexcept {
        if(track<tracks.size()&&!racks[track].frozen&&channel>=1&&channel<=16&&roomFor(track))
            midi[track].addEvent(juce::MidiMessage::channelPressureChange(channel,std::clamp(value,0,127)),sampleOffset);
    }
    void shortMidiMessage(std::size_t track, const juce::MidiMessage& message) noexcept {
        if (track < tracks.size() && !racks[track].frozen && roomFor(track))
            midi[track].addEvent(message, sampleOffset);
    }
    void note(std::size_t track, int note, float velocity, bool on, int channel = 1) noexcept {
        if(track>=tracks.size()||racks[track].frozen||!roomFor(track))return;
        midi[track].addEvent(on ? juce::MidiMessage::noteOn(channel,note,velocity) : juce::MidiMessage::noteOff(channel,note), sampleOffset);
    }
    // Audio thread: whether the track's MIDI has room for one more event this block (trackEventsPerBlock). If
    // not, the event is counted as dropped and the next block ends every note, instead of reallocating.
    bool roomFor(std::size_t track) noexcept {
        if (track >= reservedTracks()) return false;
        if (eventCounts[track] < trackEventsPerBlock) { ++eventCounts[track]; return true; }
        droppedTrack.store(droppedTrack.load(std::memory_order_relaxed) + 1, std::memory_order_relaxed);
        panic.store(true);
        return false;
    }
    // Audio thread: sets the parameter `target` names to valueFor(its current value), when its plugin is loaded and
    // working. Answers 1 when the value changed. The call into the plugin is contained.
    template <class ValueFor>
    int setAutomated(const automation::ParameterTarget& target, ValueFor&& valueFor) noexcept {
        const bool bypass = automation::isBypass(target);
        const auto* binding = automation::findSorted(target, bypass ? bypassBindings : parameterBindings);
        auto* found = binding != nullptr ? boundSlot(binding->rack, binding->slot, binding->instance) : nullptr;
        if (found == nullptr) return 0;
        auto& slot = *found;
        if (bypass) {
            const bool value = valueFor(bypassed(slot) ? 1.0f : 0.0f) >= 0.5f;
            const int flipped = value != bypassed(slot) ? 1 : 0;
            slot.laneBlock = automationBlock; slot.laneBypass = value;
            return flipped;
        }
        int changed = 0;
        fault::Fault fault;
        const bool completed = fault::guarded([&] {
            const auto& parameters = slot.processor->getParameters();
            if (binding->parameter >= parameters.size()) return;
            auto* parameter = parameters.getUnchecked(binding->parameter);
            const float current = parameter->getValue();
            const float value = valueFor(current);
            if (value != current) { parameter->setValue(value); changed = 1; }
        }, fault);
        if (!completed) markFaulted(slot, binding->rack, binding->slot, PluginPhase::automation, fault);
        return changed;
    }
    // A Channel Rack channel's instrument (T1-09) or a slot of a mixer rack, when the bound plugin is loaded and working.
    Slot* boundSlot(int rack, int index, std::uint64_t instance) noexcept {
        if (rack < 0 || (rack >= rackCount && !isRackChannel(rack))) return nullptr;
        auto& slot = isRackChannel(rack) ? rackChannels[static_cast<std::size_t>(rack - channelBase)]
                   : racks[static_cast<std::size_t>(rack)].slotAt(index);
        return slot.processor && !slot.faulted.get() && slot.instanceId == instance ? &slot : nullptr;
    }
    // ---- Audio-rate LFOs (REQ-29, T1-04 D41) ------------------------------------------------------------
    // Only the devices such an LFO moves are processed in 16-sample steps; the rest of the engine keeps the block.
    static bool audioRate(const automation::MacroLfoPlayback& m) noexcept { return m.lfo.on && m.lfo.fast && !m.lfo.sync; }
    // What a stepped slot needs to work the LFOs out again part way through the block. The pointers are the caller's
    // and hold until the next begin().
    struct Stepping {
        const std::vector<automation::MacroLfoPlayback>* lfos{};   // null: nothing is stepped this block
        double seconds{}, beats{}, beatsPerSecond{};
        const float* followers{}; std::size_t followerCount{};
        const float* envelopes{}; std::size_t envelopeCount{};
        const void* skipContext{};
        bool (*skip)(const void*, const automation::MacroLfoPlayback&){};
    } stepping;
    std::uint16_t stepStamp() const noexcept { return static_cast<std::uint16_t>(automationBlock); }
    // Each macro that moves something and is not left out, with its value `seconds` and `beats` into the run.
    template <class Skip, class Fn>
    static void forEachMacroValue(const std::vector<automation::MacroLfoPlayback>& lfos, double seconds, double beats, Skip&& skip,
                                  const float* followerLevels, std::size_t levelCount,
                                  const float* envelopeLevels, std::size_t envelopeCount, Fn&& fn) noexcept {
        std::size_t index = 0, envelopeIndex = 0;
        for (const auto& macro : lfos) {
            const auto at = index++;
            // PARITY-34 part 2: an envelope follower adds the level it follows (0 to 1, smoothed by the caller) times its depth.
            const bool following = macro.follower.on && macro.source >= 0 && followerLevels != nullptr && at < levelCount;
            // REQ-29: the envelopes are numbered among themselves, in list order.
            const auto envelopeAt = envelopeIndex;
            if (macro.envelope.on) ++envelopeIndex;
            const bool enveloped = macro.envelope.on && macro.envelopeSource >= 0 && envelopeLevels != nullptr && envelopeAt < envelopeCount;
            if ((!macro.lfo.on && !following && !enveloped && !macro.shaper.on && !macro.formula.on) || skip(macro)) continue;
            float value = macro.base;
            if (macro.lfo.on) value += lfoShape(macro.lfo.shape, macro.lfo.position(seconds, beats)) * macro.lfo.depth;
            if (following) value += macro.follower.shape(followerLevels[at]) * macro.follower.depth;
            if (enveloped) value += envelopeLevels[envelopeAt] * macro.envelope.depth;
            if (macro.shaper.on) value += macro.shaper.level(beats) * macro.shaper.depth;   // PARITY-34, format 153
            value = std::clamp(value, 0.0f, 1.0f);
            if (macro.formula.on) value = MacroFormula::run(macro.formulaProgram, value, beats, seconds);
            fn(macro, value);
        }
    }
    // Audio thread: sets `slot`'s audio-rate parameters to their values `at` samples into the block.
    void stepParameters(const Slot& slot, int at) noexcept {
        const double into = at / rate;
        forEachMacroValue(*stepping.lfos, stepping.seconds + into, stepping.beats + into * stepping.beatsPerSecond,
            [&](const automation::MacroLfoPlayback& m) { return !audioRate(m) || stepping.skip(stepping.skipContext, m); },
            stepping.followers, stepping.followerCount, stepping.envelopes, stepping.envelopeCount,
            [&](const automation::MacroLfoPlayback& m, float value) {
                for (const auto& target : m.targets)
                    if (target.parameter.instance == slot.instanceId)
                        setAutomated(target.parameter, [&](float) { return target.valueAt(value); });
            });
    }
    // The instrument stage of a track: its instrument and layers play side by side, so it lasts as long as the slowest.
    int instrumentLatency(const Rack& rack) const noexcept {
        int latency = slotLatency(rack.instrument);
        for (int l = 0; l < rack.layerCount; ++l) latency = std::max(latency, layerLatency(rack, l));
        return latency;
    }
    // A layer and its own FX, one after the other.
    static int layerLatency(const Rack& rack, int layer) noexcept {
        int latency = slotLatency(rack.layers[static_cast<std::size_t>(layer)]);
        for (int e = 0; e < rack.layerEffectCount[static_cast<std::size_t>(layer)]; ++e)
            latency += slotLatency(rack.layerEffects[static_cast<std::size_t>(layer)][static_cast<std::size_t>(e)]);
        return std::clamp(latency, 0, maxDelay);
    }
    // PARITY-37, the Patcher: when each FX hears its input and puts out its output, in samples (the slowest path into it, then
    // its own latency), and the latency of the rack's output. `order` is the graph's FX order; `latencyOf` gives a slot's latency.
    struct PatchTiming { std::array<std::int64_t, patcher::maxFx> in{}, out{}; std::int64_t total{}; };
    template <class LatencyOf>
    static PatchTiming patchTiming(const Rack& rack, const int* order, int ordered, LatencyOf&& latencyOf) noexcept {
        PatchTiming t;
        const auto& patch = rack.parallel.patch;
        const auto sourceOut = [&](int from) { return from == patcher::inputNode ? std::int64_t{0} : t.out[static_cast<std::size_t>(from)]; };
        for (int k = 0; k < ordered; ++k) {
            const int n = order[k];
            std::int64_t arrival = 0;
            for (int i = 0; i < patch.count; ++i) { const auto& e = patch.edges[static_cast<std::size_t>(i)]; if (e.to == n) arrival = std::max(arrival, sourceOut(e.from)); }
            t.in[static_cast<std::size_t>(n)] = arrival;
            t.out[static_cast<std::size_t>(n)] = arrival + latencyOf(rack.effects[static_cast<std::size_t>(n)]);
        }
        for (int i = 0; i < patch.count; ++i) { const auto& e = patch.edges[static_cast<std::size_t>(i)]; if (e.to == patcher::outputNode) t.total = std::max(t.total, sourceOut(e.from)); }
        return t;
    }
    static int patchLatency(const Rack& rack) noexcept {
        int order[patcher::maxFx]{};
        const int n = rack.parallel.patch.order(rack.effectCount, order);
        return static_cast<int>(std::clamp<std::int64_t>(patchTiming(rack, order, n, [](const Slot& s) { return static_cast<std::int64_t>(slotLatency(s)); }).total, 0, maxDelay));
    }
    // One parallel chain's FX, one after the other (in slot order).
    static int chainLatency(const Rack& rack, int chain) noexcept {
        int latency = 0;
        for (int i = 0; i < rack.effectCount; ++i) if (rack.effectChain[static_cast<std::size_t>(i)] == chain) latency += slotLatency(rack.effects[static_cast<std::size_t>(i)]);
        return std::clamp(latency, 0, maxDelay);
    }
    // The slowest parallel chain: how long the faster ones wait for it. 0 for a serial rack.
    static int chainsLatency(const Rack& rack) noexcept {
        if (rack.frozen) return 0;
        if (rack.parallel.patch.on) return patchLatency(rack);
        if (!rack.parallel.active()) return 0;
        int slowest = 0;
        for (int c = 0; c < rack.parallel.chains; ++c) slowest = std::max(slowest, chainLatency(rack, c));
        return slowest;
    }
    // The FX stage of a rack: its slots one after the other, or its parallel chains side by side (the slowest).
    static int effectsLatency(const Rack& rack) noexcept {
        if (rack.parallel.routed()) return chainsLatency(rack);
        int latency = 0;
        for (int i = 0; i < rack.effectCount; ++i) latency += slotLatency(rack.effects[i]);
        return std::clamp(latency, 0, maxDelay);
    }
    int rackLatency(const Rack& rack) const noexcept {
        if(rack.frozen)return 0;
        return std::clamp(instrumentLatency(rack) + effectsLatency(rack),0,maxDelay);
    }
    // PARITY-37, the Patcher: each FX hears the sum of the edges into it (lined up with the slowest, each at its level), the
    // rack's output is the sum of the edges into it, and the FX run in an order where each has heard everything that feeds it.
    // An edge's level ramps across the block. No allocation, no lock.
    void runPatcher(Rack& rack, int rackIndex, juce::AudioBuffer<float>& buffer, int samples) {
        samples = std::min(samples, blockSize);
        const auto& patch = rack.parallel.patch;
        int order[patcher::maxFx]{};
        const int ordered = patch.order(rack.effectCount, order);
        const auto timing = patchTiming(rack, order, ordered, [](const Slot& s) { return static_cast<std::int64_t>(slotLatency(s)); });
        auto& lines = parallelDelays[static_cast<std::size_t>(rackIndex)];
        int lineUsed = 0;
        const auto feed = [&](int edgeIndex, juce::AudioBuffer<float>& into, std::int64_t arrival) {
            const auto& e = patch.edges[static_cast<std::size_t>(edgeIndex)];
            auto& source = e.from == patcher::inputNode ? buffer : patchNodes[static_cast<std::size_t>(e.from)];
            const std::int64_t made = e.from == patcher::inputNode ? 0 : timing.out[static_cast<std::size_t>(e.from)];
            const int wait = static_cast<int>(std::clamp<std::int64_t>(arrival - made, 0, maxDelay));
            const juce::AudioBuffer<float>* heard = &source;
            if (wait > 0) {
                for (int ch = 0; ch < 2; ++ch) chainScratch.copyFrom(ch, 0, source, ch, 0, samples);
                if (lineUsed < static_cast<int>(lines.size())) align(lines[static_cast<std::size_t>(lineUsed++)], chainScratch, samples, wait);
                else if (!shortBlock) { shortBlock = true; shortfalls.fetch_add(1, std::memory_order_acq_rel); }
                heard = &chainScratch;
            }
            const float target = e.gain, from = rack.patchGainKnown ? rack.patchGain[static_cast<std::size_t>(edgeIndex)] : target;
            rack.patchGain[static_cast<std::size_t>(edgeIndex)] = target;
            if (from == 0.0f && target == 0.0f) return;
            for (int ch = 0; ch < 2; ++ch) into.addFromWithRamp(ch, 0, heard->getReadPointer(ch), samples, from, target);
        };
        for (int k = 0; k < ordered; ++k) {
            const int node = order[k];
            auto& nodeBuffer = patchNodes[static_cast<std::size_t>(node)];
            nodeBuffer.clear(0, samples);
            for (int i = 0; i < patch.count; ++i) if (patch.edges[static_cast<std::size_t>(i)].to == node) feed(i, nodeBuffer, timing.in[static_cast<std::size_t>(node)]);
            emptyMidi.clear();
            process(rack.effects[static_cast<std::size_t>(node)], rackIndex, fxSlot(node), nodeBuffer, emptyMidi, samples);
        }
        chainMix.clear(0, samples);
        for (int i = 0; i < patch.count; ++i) if (patch.edges[static_cast<std::size_t>(i)].to == patcher::outputNode) feed(i, chainMix, timing.total);
        rack.patchGainKnown = true;
        for (int ch = 0; ch < 2; ++ch) buffer.copyFrom(ch, 0, chainMix, ch, 0, samples);
    }
    // PARITY-37: chain 0 of a mid/side rack hears the mid (L+R)/2 on both channels, chain 1 the side (L-R)/2 as (S, -S), so
    // two chains that pass their input through sum back to the original: L = M + S, R = M - S.
    static void encodeMidSide(juce::AudioBuffer<float>& b, int chain, int samples) noexcept {
        auto* l = b.getWritePointer(0); auto* r = b.getWritePointer(1);
        for (int i = 0; i < samples; ++i) {
            const float mid = 0.5f * (l[i] + r[i]), side = 0.5f * (l[i] - r[i]);
            l[i] = chain == 0 ? mid : side; r[i] = chain == 0 ? mid : -side;
        }
    }
    // Runs a rack's FX on `buffer`: one after the other, or (parallel chains) each chain on its own copy of the input,
    // lined up behind the slowest chain, then mixed by level and pan. A muted or faded-out chain still runs, so its
    // tail is there when it comes back. Level changes ramp across the block. No allocation, no lock.
    void runEffects(Rack& rack, int rackIndex, juce::AudioBuffer<float>& buffer, int samples) {
        if (rack.frozen) return;
        if (rack.parallel.patch.on) { runPatcher(rack, rackIndex, buffer, samples); return; }
        if (!rack.parallel.active()) {
            for (int i = 0; i < rack.effectCount - postFaderCount(rack); ++i) { emptyMidi.clear(); process(rack.effects[static_cast<std::size_t>(i)], rackIndex, fxSlot(i), buffer, emptyMidi, samples); }
            return;
        }
        samples = std::min(samples, blockSize);
        const int slowest = chainsLatency(rack);
        auto& lines = parallelDelays[static_cast<std::size_t>(rackIndex)];
        chainMix.clear(0, samples);
        if (rack.parallel.freqSplit) {
            // PARITY-37: split the rack's input into one band per chain (Linkwitz-Riley), each chain then runs on its band.
            float edges[alien::crossover::maxBands - 1]{};
            for (int c = 0; c < rack.parallel.chains - 1; ++c) edges[c] = std::clamp(rack.parallel.edge(c), alien::crossover::minEdgeHz, alien::crossover::maxEdgeHz);
            float* outL[alien::crossover::maxBands]{}; float* outR[alien::crossover::maxBands]{};
            for (int c = 0; c < rack.parallel.chains; ++c) { outL[c] = bandBuffers[static_cast<std::size_t>(c)].getWritePointer(0); outR[c] = bandBuffers[static_cast<std::size_t>(c)].getWritePointer(1); }
            auto& splitter = bandSplitters[static_cast<std::size_t>(rackIndex)];
            splitter.setup(rack.parallel.chains, edges, rate);
            splitter.process(buffer.getReadPointer(0), buffer.getReadPointer(1), samples, outL, outR);
        }
        for (int c = 0; c < rack.parallel.chains; ++c) {
            if (rack.parallel.freqSplit) { for (int ch = 0; ch < 2; ++ch) chainScratch.copyFrom(ch, 0, bandBuffers[static_cast<std::size_t>(c)], ch, 0, samples); }
            else for (int ch = 0; ch < 2; ++ch) chainScratch.copyFrom(ch, 0, buffer, ch, 0, samples);
            if (rack.parallel.midSide) encodeMidSide(chainScratch, c, samples);
            for (int i = 0; i < rack.effectCount; ++i)
                if (rack.effectChain[static_cast<std::size_t>(i)] == c) { emptyMidi.clear(); process(rack.effects[static_cast<std::size_t>(i)], rackIndex, fxSlot(i), chainScratch, emptyMidi, samples); }
            align(lines[static_cast<std::size_t>(c)], chainScratch, samples, slowest - chainLatency(rack, c));
            const float target = rack.parallel.level(c);
            const float from = rack.chainLevelKnown ? rack.chainLevel[static_cast<std::size_t>(c)] : target;
            rack.chainLevel[static_cast<std::size_t>(c)] = target;
            float left = 1.0f, right = 1.0f;
            ParallelRack::panGains(rack.parallel.mix[static_cast<std::size_t>(c)].pan, left, right);
            if (from == 0.0f && target == 0.0f) continue;
            chainMix.addFromWithRamp(0, 0, chainScratch.getReadPointer(0), samples, from * left, target * left);
            chainMix.addFromWithRamp(1, 0, chainScratch.getReadPointer(1), samples, from * right, target * right);
        }
        rack.chainLevelKnown = true;
        for (int ch = 0; ch < 2; ++ch) buffer.copyFrom(ch, 0, chainMix, ch, 0, samples);
    }
    // Audio thread, before the block is processed: sets each automated plugin parameter to its lane's value at
    // `tick`, so automation is applied once per block (at most blockSize samples late). A lane whose plugin is
    // missing, replaced or switched off does nothing. No allocation, no lock; the call into the plugin is
    // contained like every other. Returns how many parameters were changed.
    int applyParameterAutomation(const std::vector<automation::ParameterLane>& lanes, double tick) noexcept {
        return applyParameterAutomation(lanes, tick, [](const automation::ParameterLane&) { return false; });
    }
    // The same, leaving out the lanes `skip` names (P0 WS-5: lanes being recorded, whose parameter the person holds).
    // `tick` is one position, or gives each target its own: a device behind a latent one reads its lane later.
    template <class Tick, class Skip>
    int applyParameterAutomation(const std::vector<automation::ParameterLane>& lanes, const Tick& tick, Skip&& skip) noexcept {
        int changed = 0;
        for (const auto& lane : lanes) {
            if (!lane.enabled || lane.points.empty() || skip(lane)) continue;
            const double at = tickFor(tick, lane.target);
            changed += setAutomated(lane.target, [&](float current) { return lane.valueAt(at, current); });
        }
        return changed;
    }
    // Audio thread, like applyParameterAutomation: for each macro lane that plays (RACK-01 part 2), its value at
    // `tick` moves every parameter the macro is mapped to, each across its own range. A parameter that also has a
    // lane of its own follows whichever is applied last: the macro lanes, which the engine applies after.
    int applyMacroAutomation(const std::vector<automation::MacroPlayback>& macros, double tick) noexcept {
        return applyMacroAutomation(macros, tick, [](const automation::MacroLane&) { return false; });
    }
    // The same, leaving out the lanes `skip` names (P0 WS-5: lanes being recorded, which play the macro's knob).
    template <class Tick, class Skip>
    int applyMacroAutomation(const std::vector<automation::MacroPlayback>& macros, const Tick& tick, Skip&& skip) noexcept {
        int changed = 0;
        for (const auto& macro : macros) {
            if (!macro.lane.enabled || macro.lane.points.empty() || skip(macro.lane)) continue;
            for (const auto& target : macro.targets) {
                const float value = macro.lane.valueAt(tickFor(tick, target.parameter), 0.0f);
                changed += setAutomated(target.parameter, [&](float) { return target.valueAt(value); });
            }
        }
        return changed;
    }
    template <class Tick>
    static double tickFor(const Tick& tick, const automation::ParameterTarget& target) noexcept {
        if constexpr (std::is_arithmetic_v<Tick>) { juce::ignoreUnused(target); return tick; }
        else return tick(target);
    }
    // Audio thread: each macro whose LFO or envelope follower is on (PARITY-34) moves the parameters it is mapped to, to the knob's
    // value moved by the LFO `seconds` and `beats` into its run. `skip` names the macros left out (a Song lane that
    // plays them). The knob itself and the document do not change, so this adds no Undo step. No allocation, no lock.
    template <class Skip>
    int applyMacroLfos(const std::vector<automation::MacroLfoPlayback>& lfos, double seconds, double beats, Skip&& skip,
                       const float* followerLevels = nullptr, std::size_t levelCount = 0,
                       const float* envelopeLevels = nullptr, std::size_t envelopeCount = 0) noexcept {
        int changed = 0;
        forEachMacroValue(lfos, seconds, beats, skip, followerLevels, levelCount, envelopeLevels, envelopeCount,
            [&](const automation::MacroLfoPlayback& macro, float value) {
                for (const auto& target : macro.targets)
                    changed += setAutomated(target.parameter, [&](float) { return target.valueAt(value); });
            });
        return changed;
    }
    // Audio thread, after applyMacroLfos: marks the devices the audio-rate LFOs move, so each is processed in 16-sample
    // steps with its parameters set before every step. `lfos`, `skip` and the levels must hold until the next begin().
    // A hardware device is left at one value a block: its sends are claimed once a block.
    template <class Skip>
    void stepAudioRateLfos(const std::vector<automation::MacroLfoPlayback>& lfos, double seconds, double beats, double bpm, const Skip& skip,
                           const float* followerLevels, std::size_t levelCount,
                           const float* envelopeLevels, std::size_t envelopeCount) noexcept {
        bool any = false;
        for (const auto& macro : lfos) {
            if (!audioRate(macro) || skip(macro)) continue;
            for (const auto& target : macro.targets) {
                const auto* binding = automation::findSorted(target.parameter, automation::isBypass(target.parameter) ? bypassBindings : parameterBindings);
                auto* slot = binding != nullptr ? boundSlot(binding->rack, binding->slot, binding->instance) : nullptr;
                if (slot == nullptr || dynamic_cast<HardwareDevice*>(slot->processor.get()) != nullptr) continue;
                slot->stepStamp = stepStamp();
                any = true;
            }
        }
        if (!any) return;
        stepping = {&lfos, seconds, beats, bpm / 60.0, followerLevels, levelCount, envelopeLevels, envelopeCount, &skip,
                    [](const void* context, const automation::MacroLfoPlayback& m) { return (*static_cast<const Skip*>(context))(m); }};
    }
    // Audio thread: plays one block of a rack channel's plugin instrument. `notes` are this block's notes for it
    // (sample offset, MIDI note, velocity; velocity 0 ends the note). Returns the plugin's stereo output (the
    // channel's fader and pan are the caller's), or nullptr when the channel has no working instrument. A plugin
    // that crashes or produces invalid audio is switched off and contained, as on a track.
    template <class Notes>
    const juce::AudioBuffer<float>* processRackChannel(int channel, int samples, Notes&& notes) noexcept {
        if (channel < 0 || channel >= maxRackChannels) return nullptr;
        auto& slot = rackChannels[static_cast<std::size_t>(channel)];
        if (!slot.processor || slot.faulted.get()) return nullptr;
        samples = std::clamp(samples, 1, blockSize);
        auto& delay = channelDelays[static_cast<std::size_t>(channel)];
        auto& messages = channelMidi[static_cast<std::size_t>(channel)];
        messages.clear();
        if (channelPanic) for (int ch = 1; ch <= 16; ++ch) { messages.addEvent(juce::MidiMessage::allSoundOff(ch), 0); messages.addEvent(juce::MidiMessage::allNotesOff(ch), 0); }
        for (int e = 0; e < liveCount; ++e)
            if (const auto& live = liveEvents[static_cast<std::size_t>(e)]; live.channel == channel) messages.addEvent(live.message, 0);
        int count = 0, extra = 0;
        notes([&](int sample, int note, float velocity, int midiChannel = 1, int bend = -1, int pressure = -1, int slide = -1) {
            if (++count > rackNotesPerBlock) return;   // never reached: the rack player gives at most that many (D9)
            const int at = std::clamp(sample, 0, samples - 1);
            const int ch = std::clamp(midiChannel, 1, 16);
            // MIDI-08 part 7: an MPE note's bend, pressure and slide (CC 74) on its own channel; a note-on first sets
            // that channel's bend range (RPN 0) to 48 semitones, then the null RPN.
            const auto expression = [&](bool range) {
                const int needed = (range ? 6 : 0) + (bend >= 0) + (pressure >= 0) + (slide >= 0);
                if (extra + needed > rackExpressionEvents) return;
                extra += needed;
                if (range)
                    for (const auto& cc : bendRange) messages.addEvent(juce::MidiMessage::controllerEvent(ch, cc[0], cc[1]), at);
                if (bend >= 0) messages.addEvent(juce::MidiMessage::pitchWheel(ch, std::clamp(bend, 0, 16383)), at);
                if (pressure >= 0) messages.addEvent(juce::MidiMessage::channelPressureChange(ch, std::clamp(pressure, 0, 127)), at);
                if (slide >= 0) messages.addEvent(juce::MidiMessage::controllerEvent(ch, 74, std::clamp(slide, 0, 127)), at);
            };
            if (note < 0) { expression(false); return; }
            if (velocity > 0.0f && ch > 1) expression(true);
            messages.addEvent(velocity > 0.0f ? juce::MidiMessage::noteOn(ch, note, velocity) : juce::MidiMessage::noteOff(ch, note), at);
        });
        channelScratch.clear(0, samples);
        process(slot, channelBase + channel, -1, channelScratch, messages, samples);
        if (slot.faulted.get()) return nullptr;
        // Each instrument waits for the slowest one, so all of them come out channelStage samples late. A line too
        // short for that (a latency that grew since the last poll) goes through align() like the other stages (D15);
        // the source stage, sized from the same latency, is short in the same blocks.
        align(delay, channelScratch, samples, std::max(0, channelStage - slotLatency(slot)));
        return &channelScratch;
    }
    // The delay the Channel Rack's plugin instruments add (the slowest one): everything else that reaches the
    // tracks and the rack's master bus waits as long, so a latent rack instrument stays in time with them.
    int rackChannelLatency() const noexcept {
        int slowest = 0;
        for (const auto& slot : rackChannels) slowest = std::max(slowest, slotLatency(slot));
        return slowest;
    }
    // Audio thread, after everything but the rack's plugin instruments has reached the tracks and `live`, before
    // those instruments are played: delays it by the rack instruments' latency (see processRackChannel).
    void alignToRackChannels(int samples) noexcept {
        samples = std::min(samples, blockSize);
        channelStage = rackChannelLatency();
        for (std::size_t t = 0; t < inUse; ++t) {
            auto& source = auxSource[t].track >= 0 && !racks[t].frozen ? auxiliary[t] : tracks[t];
            align(sourceDelays[t], source, samples, channelStage);
        }
        align(sourceDelays[maxSessionTracks],live, samples, channelStage);
    }
    // After the rack channels have been played this block.
    // Live MIDI for a rack channel's instrument (T1-09): the hardware input and the typing and on-screen pianos.
    // Audio thread, before the rack channels play: the message reaches that channel's instrument at the start of
    // this block. Each message keeps its channel, so a note-off queued for one instrument never reaches another;
    // a channel without a working instrument drops its messages. Bounded storage, no allocation.
    void liveRack(int channel, const juce::MidiMessage& message) noexcept {
        if (channel < 0 || channel >= maxRackChannels) return;
        // Full: every rack instrument is told all notes off this block, so a dropped note-off cannot leave one stuck.
        if (liveCount == static_cast<int>(liveEvents.size())) { channelPanic = true; return; }
        liveEvents[static_cast<std::size_t>(liveCount++)] = {channel, message};
    }
    // Ends every note a rack channel's instrument is playing from live input (on all MIDI channels).
    void silenceLiveRack(int channel) noexcept {
        for (int ch = 1; ch <= 16; ++ch) { liveRack(channel, juce::MidiMessage::allNotesOff(ch)); liveRack(channel, juce::MidiMessage::allSoundOff(ch)); }
    }
    // After the rack channels have been played this block.
    void rackChannelsDone() noexcept { channelPanic = false; liveCount = 0; }
    bool hasRackChannel(int channel) const noexcept {
        return channel >= 0 && channel < maxRackChannels && rackChannels[static_cast<std::size_t>(channel)].processor != nullptr;
    }
    // Instrument replaces built-in synth/drum audio. A bypassed instrument is
    // silent; FX bypass passes audio through. Imported clips are added after it.
    // A track's layers (instrument racks part 2) each hear the notes in their key range (every other message too, so
    // a panic or controller reaches them) and are mixed in at their level with the instrument, if the track has one. The instrument and each layer wait for the slowest of them, so they stay in time with each other.
    void instruments(int samples) {
        samples = std::min(samples, blockSize);
        for (std::size_t t = 0; t < inUse; ++t) {
            auto& rack = racks[t];
            auto& slot = rack.instrument;
            if (rack.frozen || (!rack.instrumentAssigned && rack.layerCount == 0)) continue;
            LoadTimer timer{loadTicks[t]};
            tracks[t].clear();   // the instrument and layers replace the built-in sound
            processMidiEffect(rack.midiEffect, static_cast<int>(t), midi[t], samples);
            if (rack.instrumentAssigned && slot.processor && (laneHolds(slot) || !slot.bypass)) process(slot, static_cast<int>(t), -1, tracks[t], midi[t], samples);
            if (rack.layerCount == 0) continue;
            const int slowest = instrumentLatency(rack);
            auto& lines = layerDelays[t];
            align(lines[0], tracks[t], samples, slowest - slotLatency(slot));
            for (int l = 0; l < rack.layerCount; ++l) {
                auto& layer = rack.layers[static_cast<std::size_t>(l)];
                const auto& settings = rack.layerSettings[static_cast<std::size_t>(l)];
                layerScratch.clear(0, samples);
                if (layer.processor && (laneHolds(layer) || !layer.bypass)) {
                    layerMidi.clear();
                    for (const auto metadata : midi[t]) {
                        // Read the bytes rather than make a MidiMessage: a note on or off (0x9n, 0x8n) outside the range is skipped.
                        const auto status = metadata.numBytes >= 2 ? (metadata.data[0] & 0xf0) : 0;
                        if ((status == 0x90 || status == 0x80) && (metadata.data[1] < settings.lowKey || metadata.data[1] > settings.highKey)) continue;
                        // A note-on struck outside the layer's velocities is skipped (velocity 0 is a note-off and passes),
                        // so its note-off reaches a layer that never started it, which ends nothing.
                        if (status == 0x90 && metadata.numBytes >= 3 && metadata.data[2] != 0
                            && (metadata.data[2] < settings.lowVelocity || metadata.data[2] > settings.highVelocity)) continue;
                        // Transposed notes: the same shift on and off, so each note-off finds its note; a note shifted past
                        // 0 or 127 is skipped both times.
                        if ((status == 0x90 || status == 0x80) && settings.transpose != 0 && metadata.numBytes >= 3) {
                            const int shifted = metadata.data[1] + settings.transpose;
                            if (shifted < 0 || shifted > 127) continue;
                            const juce::uint8 bytes[3]{metadata.data[0], static_cast<juce::uint8>(shifted), metadata.data[2]};
                            layerMidi.addEvent(bytes, 3, metadata.samplePosition);
                            continue;
                        }
                        layerMidi.addEvent(metadata.data, metadata.numBytes, metadata.samplePosition);
                    }
                    process(layer, static_cast<int>(t), layerSlotBase + l, layerScratch, layerMidi, samples);
                }
                // Its own FX run even while it is silent, so a reverb or delay rings out.
                for (int e = 0; e < rack.layerEffectCount[static_cast<std::size_t>(l)]; ++e) {
                    emptyMidi.clear();
                    process(rack.layerEffects[static_cast<std::size_t>(l)][static_cast<std::size_t>(e)], static_cast<int>(t), layerEffectSlot(l, e), layerScratch, emptyMidi, samples);
                }
                align(lines[static_cast<std::size_t>(l + 1)], layerScratch, samples, slowest - layerLatency(rack, l));
                for (int c = 0; c < 2; ++c) tracks[t].addFrom(c, 0, layerScratch, c, 0, samples, settings.gain);
            }
        }
    }
    int trackLatency(std::size_t track) const noexcept {
        const auto& rack = racks[track];
        if (rack.frozen) {   // only its post-fader FX still run
            int latency = 0;
            for (int i = rack.effectCount - postFaderCount(rack); i < rack.effectCount; ++i) latency += slotLatency(rack.effects[static_cast<std::size_t>(i)]);
            return std::clamp(latency, 0, maxDelay);
        }
        const int source = auxSource[track].track;
        if (source < 0) return rackLatency(rack);
        const auto& sender = racks[static_cast<std::size_t>(source)];
        const int latency = sender.frozen ? 0 : slotLatency(sender.instrument);
        return std::clamp(latency + effectsLatency(rack), 0, maxDelay);
    }
    // How late the audio is against the song where the mix comes together, so automation there can wait as long.
    // `faders`: where every track leaves effectsAndAlign(). `returns` and `master`: what enters their FX. Audio thread.
    struct StageLatency { int faders{}, returns{}, master{}; };
    StageLatency stageLatency(const bus_routing::Plan& plan) const noexcept {
        int tracks = 0;
        for (std::size_t t = 0; t < inUse; ++t) tracks = std::max(tracks, trackLatency(t));
        const int faders = rackChannelLatency() + tracks;
        return {faders, faders + plan.masterLatency, faders + plan.masterLatency + returnLatency()};
    }
    // How late the audio reaching the device `target` drives is. 0 for instruments, which hear their notes at the
    // song's position, and for a target that is not bound. A layer's own FX hear the audio the layer's instrument and the
    // FX before them in that layer made late. Audio thread.
    int inputLatency(const automation::ParameterTarget& target, const bus_routing::Plan& plan, const StageLatency& stages) const noexcept {
        const auto* binding = automation::findSorted(target, automation::isBypass(target) ? bypassBindings : parameterBindings);
        if (binding == nullptr || binding->rack < 0 || binding->rack >= rackCount || isRackChannel(binding->rack)) return 0;
        const int index = binding->rack;
        const auto& rack = racks[static_cast<std::size_t>(index)];
        if (index < maxSessionTracks && isLayerEffectSlot(binding->slot)) {
            const int at = binding->slot - layerEffectSlotBase;
            const auto layer = static_cast<std::size_t>(at / maxLayerEffects);
            int ahead = slotLatency(rack.layers[layer]);
            for (int i = 0; i < at % maxLayerEffects; ++i) ahead += slotLatency(rack.layerEffects[layer][static_cast<std::size_t>(i)]);
            return ahead;
        }
        int effect = 0;
        while (effect < rack.effectCount && fxSlot(effect) != binding->slot) ++effect;
        if (effect == rack.effectCount) return 0;
        const bool afterFader = index < maxSessionTracks && effect >= rack.effectCount - postFaderCount(rack);
        const int first = afterFader ? rack.effectCount - postFaderCount(rack) : 0;
        int ahead = 0;   // what the FX before this one, on its way through the rack, add
        if (!afterFader && rack.parallel.patch.on) {
            int order[patcher::maxFx]{};
            const int n = rack.parallel.patch.order(rack.effectCount, order);
            ahead = static_cast<int>(std::clamp<std::int64_t>(patchTiming(rack, order, n,
                [](const Slot& s) { return static_cast<std::int64_t>(slotLatency(s)); }).in[static_cast<std::size_t>(effect)], 0, maxDelay));
        } else {
            const bool chained = !afterFader && rack.parallel.active();
            for (int i = first; i < effect; ++i)
                if (!chained || rack.effectChain[static_cast<std::size_t>(i)] == rack.effectChain[static_cast<std::size_t>(effect)])
                    ahead += slotLatency(rack.effects[static_cast<std::size_t>(i)]);
        }
        if (isBus(index)) return stages.faders + plan.trackDelay[static_cast<std::size_t>(index - busBase)] + ahead;
        if (isReturn(index)) return stages.returns + ahead;
        if (index == masterIndex) return stages.master + ahead;
        if (afterFader) return stages.faders + ahead;
        const int source = auxSource[static_cast<std::size_t>(index)].track;
        const int instrument = source < 0 ? instrumentLatency(rack) : slotLatency(racks[static_cast<std::size_t>(source)].instrument);
        return rackChannelLatency() + instrument + ahead;
    }
    void effectsAndAlign(int samples) {
        // What each track plays before its own FX: the key any sidechain hears this block.
        samples = std::min(samples, blockSize);
        for (std::size_t t = 0; t < inUse; ++t) {
            for (int c = 0; c < 2; ++c) {
                if (auxSource[t].track >= 0 && !racks[t].frozen)
                    tracks[t].copyFrom(c, 0, auxiliary[t], c, 0, samples);
                std::memcpy(keys[t][static_cast<std::size_t>(c)].data(), tracks[t].getReadPointer(c),
                            sizeof(float) * static_cast<std::size_t>(samples));
            }
        }
        int maximum = 0;
        for (std::size_t t = 0; t < inUse; ++t) {
            auto& rack = racks[t];
            if (rack.effectCount > 0) { LoadTimer timer{loadTicks[t]}; runEffects(rack, static_cast<int>(t), tracks[t], samples); }
            else runEffects(rack, static_cast<int>(t), tracks[t], samples);
            maximum = std::max(maximum, trackLatency(t));
            // REQ-17: what this block took (instrument and FX), smoothed, for the Mixer to read. One store, no lock.
            trackLoad[t].store(track_load::smoothed(trackLoad[t].load(std::memory_order_relaxed),
                track_load::share(loadTicks[t], juce::Time::getHighResolutionTicksPerSecond(), samples, rate)), std::memory_order_relaxed);
            loadTicks[t] = 0;
        }
        for (std::size_t t = 0; t < inUse; ++t) align(delays[t],tracks[t],samples,maximum-trackLatency(t));
        align(delays[maxSessionTracks],live,samples,maximum);
    }
    // ---- Group buses, which can feed each other (ROADMAP 7.2) ------------------------------------------
    // A bus's destination is the master or another bus; a loop is never allowed (BusRouting.h). The
    // value is stored as destination + 1 so a fresh runtime sends every bus to the master.
    // Message thread (the audio thread only reads it). Growing the alignment lines is part of the change,
    // since a deeper chain waits longer.
    void setBusOutput(int bus, int destination) {
        if (bus < 0 || bus >= maxBuses || destination < -1 || destination >= maxBuses) return;
        busDestination[static_cast<std::size_t>(bus)].store(destination + 1, std::memory_order_release);
        reserveAlignment();
    }
    int busOutput(int bus) const noexcept {
        return bus < 0 || bus >= maxBuses ? -1 : busDestination[static_cast<std::size_t>(bus)].load(std::memory_order_acquire) - 1;
    }
    bus_routing::Outputs busOutputs() const noexcept {
        bus_routing::Outputs outputs;
        for (int b = 0; b < maxBuses; ++b) outputs[static_cast<std::size_t>(b)] = busOutput(b);
        return outputs;
    }
    // This block's order, repairs and delays for the buses; `active` is which slots exist.
    bus_routing::Plan busPlan(const bus_routing::Flags& active) const noexcept {
        bus_routing::Counts latency{};
        for (int b = 0; b < maxBuses; ++b) latency[static_cast<std::size_t>(b)] = rackLatency(racks[static_cast<std::size_t>(busIndex(b))]);
        return bus_routing::plan(busOutputs(), active, latency);
    }
    // What skips the buses (the tracks summed straight into `master`, and what the tracks send to the
    // returns) waits for the slowest route through the buses, so a track arrives at the master (and at
    // its returns) at the same moment whichever way it goes. Call before any bus's output is added.
    void alignBypassingBuses(int samples, const bus_routing::Plan& plan) {
        for (int r = 0; r < maxReturns; ++r)
            if (returnLive[static_cast<std::size_t>(r)]) align(sendDelays[static_cast<std::size_t>(r)],returns[static_cast<std::size_t>(r)], samples, plan.masterLatency);
        align(directDelay,master, samples, plan.masterLatency);
    }
    // Runs one group bus's FX. The buses feeding it have already run (plan.order): the tracks routed to
    // it wait until those arrive, the buses' outputs are added, then its chain runs and its output waits
    // for its destination. The caller then mixes it into that destination.
    void processBus(int b, int samples, const bus_routing::Plan& plan) {
        const auto i = static_cast<std::size_t>(b);
        auto& buffer = buses[i];
        align(busInDelays[i], buffer, samples, plan.trackDelay[i]);   // always, so the line keeps the recent past for when a bus starts feeding this one
        if (plan.anySource[i]) for (int c = 0; c < 2; ++c) buffer.addFrom(c, 0, busFeed[i], c, 0, samples);
        runEffects(racks[static_cast<std::size_t>(busIndex(b))], busIndex(b), buffer, samples);
        align(busDelays[i], buffer, samples, plan.outputDelay[i]);
    }
    // How late, in samples, an internal recording source (InternalInput.h) is against the timeline: the
    // alignment stages its signal has been through by the point it is tapped. A recording subtracts this
    // from where the take lands, the way a hardware take subtracts the device's round trip.
    int tapLatency(const InternalSource& source) const noexcept {
        const int channels = rackChannelLatency();
        int tracks = 0;
        for (int t = 0; t < maxSessionTracks; ++t) tracks = std::max(tracks, rackLatency(racks[static_cast<std::size_t>(t)]));
        switch (source.kind) {
        case InternalKind::master: return latencySamples();
        case InternalKind::trackPreFx: return channels;
        case InternalKind::trackPostFx: return channels + tracks;
        case InternalKind::bus: {
            const auto plan = busPlan(bus_routing::allActive());
            const auto i = static_cast<std::size_t>(std::clamp(source.index, 0, maxBuses - 1));
            return channels + tracks + plan.outputLatency[i] + plan.outputDelay[i];
        }
        }
        return 0;
    }
    // The delay the bus chains add: the slowest route from a track to the master.
    int busLatency() const noexcept { return busPlan(bus_routing::allActive()).masterLatency; }
    // Runs each return's FX, then lines everything up: every return waits for the slowest return
    // chain, and the dry mix already summed into `master` waits as long, so what a track sends
    // arrives together with the track itself.
    void processReturns(int samples) {
        int slowest = 0;
        for (int r = 0; r < maxReturns; ++r) {
            if (!returnLive[static_cast<std::size_t>(r)]) continue;
            auto& rack = racks[static_cast<std::size_t>(returnIndex(r))];
            runEffects(rack, returnIndex(r), returns[static_cast<std::size_t>(r)], samples);
            slowest = std::max(slowest, rackLatency(rack));
        }
        for (int r = 0; r < maxReturns; ++r)
            if (returnLive[static_cast<std::size_t>(r)]) align(returnDelays[static_cast<std::size_t>(r)],returns[static_cast<std::size_t>(r)], samples,
                                                              slowest - rackLatency(racks[static_cast<std::size_t>(returnIndex(r))]));
        align(dryDelay,master, samples, slowest);
    }
    // Audio thread, before the mix: whether return slot `r` exists. A slot not in use is skipped (its
    // buffer stays silent and costs nothing); one that comes back starts with empty delay lines, so
    // nothing left over from the return that was there before can play.
    void setReturnActive(int r, bool active) noexcept {
        if (r < 0 || r >= maxReturns) return;
        const auto i = static_cast<std::size_t>(r);
        if (active && !returnLive[i]) { returnDelays[i].clear(); sendDelays[i].clear(); }
        returnLive[i] = active;
    }
    // The delay the return chains add (the slowest one).
    int returnLatency() const noexcept {
        int slowest = 0;
        for (int r = 0; r < maxReturns; ++r) slowest = std::max(slowest, rackLatency(racks[static_cast<std::size_t>(returnIndex(r))]));
        return slowest;
    }
    void processMaster(int samples) {
        runEffects(racks[masterIndex], masterIndex, master, samples);
        renderedSamples += samples;
    }
    void prepareSlot(Slot& slot,int rack=-1,int index=-2) {
        if (!slot.processor || slot.faulted.get()) return;
        release(slot,rack,index);
        if (slot.faulted.get()) return;
        fault::Fault fault;
        const bool ready=fault::guarded([&]{
            slot.processor->setPlayHead(&playHead);
            if (auto* device=dynamic_cast<HardwareDevice*>(slot.processor.get())) { device->bindHardware(&hardware); device->bindTrack(rack); }
            if (auto* remote=dynamic_cast<CallbackDeadlineUser*>(slot.processor.get())) remote->bindCallbackDeadline(&callbackDeadline);
            slot.processor->setRateAndBufferSizeDetails(rate,blockSize);
            slot.processor->prepareToPlay(rate,blockSize);
        },fault);
        if (!ready) { markFaulted(slot,rack,index,PluginPhase::prepare,fault); return; }
        slot.prepared=true;
        if (index >= 0 && !isLayerSlot(index) && index != midiEffectSlot) {
            const int capacity = std::clamp(slot.processor->getLatencySamples(), blockSize, maxDelay);
            slot.mix.prepare(capacity, rate, slot.wet.get());
        }
        // A rack instrument's delay line is only needed while one is loaded, as long as the slowest rack instrument
        // makes it wait (D15), and starts empty, so nothing an earlier instrument played comes out of it: forget
        // what was published, so the reserve below makes a new line, which the next block takes up.
        if (isRackChannel(rack)) channelStages[static_cast<std::size_t>(rack-channelBase)].published = -1;
        // The alignment stages grow to what this plugin reports. They never shrink here: prepare() and the
        // host, once a whole set of plugins is restored, call reserveAlignment(true) for that.
        reserveAlignment();
    }
    int latencySamples() const noexcept {
        int maximum = 0;
        for (int t = 0; t < maxSessionTracks; ++t) maximum = std::max(maximum, trackLatency(static_cast<std::size_t>(t)));
        return rackChannelLatency() + maximum + busLatency() + returnLatency() + rackLatency(racks[masterIndex]);
    }
    // Whether any loaded, working plugin is from outside Alien Studio (not a stock effect). Stock effects declare
    // their real tails; outside ones often declare none (Valhalla Supermassive declares 0 s and rings for about 7 s),
    // so an export measures how long they actually ring. Message thread.
    bool hasOutsidePlugins() const {
        const auto outside = [](const Slot& slot) {
            if (!slot.processor || slot.faulted.get()) return false;
            juce::PluginDescription d;
            const auto xml = juce::parseXML(slot.description);
            return !(xml && d.loadFromXml(*xml) && d.pluginFormatName == stockFormatName);
        };
        for (const auto& rack : racks) {
            if (rack.frozen) continue;
            if (outside(rack.instrument)) return true;
            for (int l = 0; l < rack.layerCount; ++l) {
                if (outside(rack.layers[static_cast<std::size_t>(l)])) return true;
                for (int e = 0; e < rack.layerEffectCount[static_cast<std::size_t>(l)]; ++e)
                    if (outside(rack.layerEffects[static_cast<std::size_t>(l)][static_cast<std::size_t>(e)])) return true;
            }
            for (int i = 0; i < rack.effectCount; ++i) if (outside(rack.effects[static_cast<std::size_t>(i)])) return true;
        }
        for (const auto& slot : rackChannels) if (outside(slot)) return true;
        for (const auto& pad : padChains)
            if (!racks[static_cast<std::size_t>((pad->address - padBase) / drumPadCount)].frozen)
                for (const auto& slot : pad->slots) if (!slot.bypass && outside(slot)) return true;
        return false;
    }
    static constexpr const char* stockFormatName = "AlienStock";
    // Asks each plugin how long it rings on. A plugin that fails the question is disabled like any other.
    double tailSeconds() {
        auto slotTail = [this](Slot& slot,int rack,int index) {
            if (!slot.processor || slot.bypass || slot.faulted.get()) return 0.0;
            double value=0; fault::Fault fault;
            if (!fault::guarded([&]{ value=slot.processor->getTailLengthSeconds(); },fault)) { markFaulted(slot,rack,index,PluginPhase::query,fault); return 0.0; }
            return value;
        };
        auto rackTail = [&](Rack& rack,int rackIndex) {
            if(rack.frozen)return 0.0;
            double tail = slotTail(rack.instrument,rackIndex,-1);
            for (int l=0;l<rack.layerCount;++l) {
                double path = slotTail(rack.layers[static_cast<std::size_t>(l)],rackIndex,layerSlotBase+l);
                for (int e=0;e<rack.layerEffectCount[static_cast<std::size_t>(l)];++e)
                    path += slotTail(rack.layerEffects[static_cast<std::size_t>(l)][static_cast<std::size_t>(e)],rackIndex,layerEffectSlot(l,e));
                tail = std::max(tail, path);
            }
            if (rack.parallel.active()) {   // chains ring side by side: the longest tail
                double longestChain = 0;
                for (int c=0;c<rack.parallel.chains;++c) {
                    double chainTail = 0;
                    for (int i=0;i<rack.effectCount;++i) if (rack.effectChain[static_cast<std::size_t>(i)]==c) chainTail += slotTail(rack.effects[static_cast<std::size_t>(i)],rackIndex,fxSlot(i));
                    longestChain = std::max(longestChain, chainTail);
                }
                tail += longestChain;
            } else
                for (int i=0;i<rack.effectCount;++i) tail += slotTail(rack.effects[static_cast<std::size_t>(i)],rackIndex,fxSlot(i));
            return std::isfinite(tail) ? std::clamp(tail,0.0,30.0) : 30.0;
        };
        double longest=0, busTail=0, returnTail=0;
        for(int t=0;t<maxSessionTracks;++t)longest=std::max(longest,rackTail(racks[static_cast<std::size_t>(t)],t));
        for(int c=0;c<maxRackChannels;++c){const double tail=slotTail(rackChannels[static_cast<std::size_t>(c)],channelBase+c,-1);longest=std::max(longest,std::isfinite(tail)?std::clamp(tail,0.0,30.0):30.0);}
        for (auto& pad : padChains) {
            const auto track = static_cast<std::size_t>((pad->address - padBase) / drumPadCount);
            if (racks[track].frozen) continue;
            double tail = 0;
            for (std::size_t i = 0; i < pad->slots.size(); ++i)
                tail += slotTail(pad->slots[i], pad->address, static_cast<int>(i));
            longest = std::max(longest, (std::isfinite(tail) ? std::clamp(tail, 0.0, 30.0) : 30.0)
                + rackTail(racks[track], static_cast<int>(track)));
        }
        // A bus or a return rings on after the track that feeds it, and the master after that.
        for(int b=0;b<maxBuses;++b)busTail=std::max(busTail,rackTail(racks[static_cast<std::size_t>(busIndex(b))],busIndex(b)));
        for(int r=0;r<maxReturns;++r)returnTail=std::max(returnTail,rackTail(racks[static_cast<std::size_t>(returnIndex(r))],returnIndex(r)));
        return std::min(30.0,longest+std::max(busTail,returnTail)+rackTail(racks[masterIndex],masterIndex));
    }
private:
    // A stereo delay line over storage it does not own (a stage's AlignmentStorage, or a rack channel's own).
    struct Delay {
        float* left{};
        float* right{};
        int length{};     // samples held per channel: the longest delay it can give is length - 1
        int position{};
        int written{};    // samples written since bind()/forget(), up to length; older ones read as silence
        bool bound() const noexcept { return left != nullptr; }
        void bind(float* l, float* r, int samples) noexcept { left=l; right=r; length=samples; position=0; written=0; }
        // Constant time: what the line holds reads as silence from now on.
        void clear() noexcept { position=0; written=0; }
        void forget() noexcept { written=0; }
        // Delays `buffer` by `count` samples. Answers false when the line is too short for `count`: it then
        // delays by as much as it holds, and the caller counts a shortfall.
        bool process(juce::AudioBuffer<float>& buffer,int samples,int count) noexcept {
            if (left == nullptr) return count <= 0;
            const bool fits = count < length;
            count = std::clamp(count, 0, length - 1);
            if (samples <= 0) return fits;
            if (count == 0) {
                // T1-04 D27: no delay hands the block back as it is. The line still keeps the newest samples,
                // exactly as the loop below would leave it, so a delay asked for later reads the right past.
                const float* inLeft = buffer.getReadPointer(0);
                const float* inRight = buffer.getReadPointer(1);
                int from = 0;
                if (samples > length) { from = samples - length; position = static_cast<int>((static_cast<long long>(position) + from) % length); }
                while (from < samples) {
                    const int run = std::min(samples - from, length - position);
                    std::memcpy(left + position, inLeft + from, sizeof(float) * static_cast<std::size_t>(run));
                    std::memcpy(right + position, inRight + from, sizeof(float) * static_cast<std::size_t>(run));
                    from += run; position += run;
                    if (position == length) position = 0;
                }
                written = static_cast<int>(std::min<long long>(length, static_cast<long long>(written) + samples));
                return fits;
            }
            // T1-04 D27: the ring wraps with a compare instead of two divisions per sample (same positions).
            float* outLeft = buffer.getWritePointer(0);
            float* outRight = buffer.getWritePointer(1);
            for (int i=0;i<samples;++i) {
                left[position]=outLeft[i]; right[position]=outRight[i];
                if (written<length) ++written;
                int read=position-count;
                if (read<0) read+=length;
                const bool fresh=count<written;
                outLeft[i]=fresh?left[read]:0.0f; outRight[i]=fresh?right[read]:0.0f;
                if (++position==length) position=0;
            }
            return fits;
        }
    };
    // One stage's lines, end to end: left then right for each line, each capacity + 1 samples long.
    struct AlignmentStorage { int capacity{}; int tracks{}; std::vector<float> samples; };
    static constexpr bool perTrack(AlignmentStage stage) noexcept {
        return stage == trackAlignment || stage == sourceAlignment || stage == layerAlignment || stage == parallelAlignment;
    }
    struct AlignmentStageState {
        std::unique_ptr<AlignmentStorage> active;              // audio thread (adoptAlignment)
        std::atomic<AlignmentStorage*> pending{nullptr};       // published by reserveAlignment, taken by the callback
        std::atomic<AlignmentStorage*> retired{nullptr};       // handed back by the callback, freed by reclaimAlignment
        int published{-1};                                     // message thread: the capacity last published
        int publishedTracks{};                                 // message thread: the track slots it has lines for
    };
    static constexpr int linesIn(AlignmentStage stage, int lineTracks) noexcept {
        switch (stage) {
        case trackAlignment: case sourceAlignment: return lineTracks + 1;    // the tracks and `live`
        case layerAlignment: return lineTracks * (1 + maxInstrumentLayers); // each track's instrument and layers
        case parallelAlignment: return (rackCount - maxSessionTracks + lineTracks) * maxAlignLines;   // each rack's parallel chains or Patcher waits
        case busAlignment: return 2 * maxBuses + maxReturns + 1;                   // bus chains, the tracks waiting for buses feeding a bus, sends, direct mix
        case returnAlignment: return maxReturns + 1;                               // return chains, dry mix
        case alignmentStageCount: break;
        }
        return 0;
    }
    template <class Fn> void forEachLine(AlignmentStage stage, int lineTracks, Fn&& fn) noexcept {
        const auto n = static_cast<std::size_t>(lineTracks);
        switch (stage) {
        case trackAlignment: for (std::size_t t = 0; t < n; ++t) fn(delays[t]); fn(delays.back()); break;
        case sourceAlignment: for (std::size_t t = 0; t < n; ++t) fn(sourceDelays[t]); fn(sourceDelays.back()); break;
        case busAlignment: for (auto& d : busDelays) fn(d); for (auto& d : busInDelays) fn(d); for (auto& d : sendDelays) fn(d); fn(directDelay); break;
        case returnAlignment: for (auto& d : returnDelays) fn(d); fn(dryDelay); break;
        case layerAlignment: for (std::size_t t = 0; t < n; ++t) for (auto& d : layerDelays[t]) fn(d); break;
        case parallelAlignment:
            for (std::size_t r = 0; r < parallelDelays.size(); ++r)
                if (r < n || r >= static_cast<std::size_t>(maxSessionTracks)) for (auto& d : parallelDelays[r]) fn(d);
            break;
        case alignmentStageCount: break;
        }
    }
    // Audio thread, at the start of each block: takes up any storage reserveAlignment published, once the
    // storage it replaced last time has been freed. The lines start empty (silence), so a stage that grows
    // loses at most the audio it was delaying, at a moment its latency changed anyway. No allocation, no lock.
    void adoptAlignment() noexcept {
        for (int s = 0; s < alignmentStageCount; ++s) {
            auto& stage = stages[static_cast<std::size_t>(s)];
            if (stage.retired.load(std::memory_order_acquire) != nullptr) continue;
            auto* next = stage.pending.exchange(nullptr, std::memory_order_acq_rel);
            if (next == nullptr) continue;
            stage.retired.store(stage.active.release(), std::memory_order_release);
            stage.active.reset(next);
            const int length = next->capacity + 1;
            float* at = next->samples.data();
            forEachLine(static_cast<AlignmentStage>(s), next->tracks, [&](Delay& d) { d.bind(at, at + length, length); at += 2 * length; });
        }
        for (int c = 0; c < maxRackChannels; ++c) {
            auto& stage = channelStages[static_cast<std::size_t>(c)];
            if (stage.retired.load(std::memory_order_acquire) != nullptr) continue;
            auto* next = stage.pending.exchange(nullptr, std::memory_order_acq_rel);
            if (next == nullptr) continue;
            stage.retired.store(stage.active.release(), std::memory_order_release);
            stage.active.reset(next);
            const int length = next->capacity + 1;
            float* at = next->samples.data();
            channelDelays[static_cast<std::size_t>(c)].bind(at, at + length, length);
        }
    }
    // Delays one budgeted line, counting a block in which some line was too short (once per block).
    void align(Delay& delay, juce::AudioBuffer<float>& buffer, int samples, int count) noexcept {
        if (!delay.process(buffer, samples, count) && !shortBlock) { shortBlock = true; shortfalls.fetch_add(1, std::memory_order_acq_rel); }
    }
    // A disabled plugin adds no delay, so the other tracks stop waiting for it.
    static int slotLatency(const Slot& slot) noexcept { return slot.processor && !slot.bypass && !slot.faulted.get() ? std::clamp(slot.processor->getLatencySamples(),0,maxDelay) : 0; }
    // index -1 is the instrument. An effect that fails hands back the signal it was given; an
    // instrument that fails goes silent. Either way this block is clean and the slot is off.
public:
    // Audio thread (REQ-02): the MIDI effect rewrites the track's MIDI in place. Its audio, if any, is thrown away.
    // All notes off and all sound off reach the instrument even when the plugin swallows them; a plugin that fails
    // is switched off and every channel is told all notes off, so nothing it started stays sounding.
    void processMidiEffect(Slot& slot, int rack, juce::MidiBuffer& messages, int samples) noexcept {
        if (!slot.processor || bypassed(slot) || slot.faulted.get()) return;
        const int wide = std::max(slot.processor->getTotalNumInputChannels(), slot.processor->getTotalNumOutputChannels());
        if (wide > maxPluginChannels - 2) return;
        unsigned notesOff = 0, soundOff = 0;   // a bit per MIDI channel
        for (const auto metadata : messages)
            if (metadata.numBytes == 3 && (metadata.data[0] & 0xf0) == 0xb0) {
                if (metadata.data[1] == 123) notesOff |= 1u << (metadata.data[0] & 0x0f);
                if (metadata.data[1] == 120) soundOff |= 1u << (metadata.data[0] & 0x0f);
            }
        std::array<float*,maxPluginChannels> pointers{};
        for (int c = 0; c < wide; ++c) {
            pointers[static_cast<std::size_t>(c)] = wideScratch[static_cast<std::size_t>(c)].data();
            std::memset(pointers[static_cast<std::size_t>(c)], 0, sizeof(float) * static_cast<std::size_t>(samples));
        }
        juce::AudioBuffer<float> view(pointers.data(), wide, samples);
        fault::Fault fault;
        const bool completed = fault::guarded([&] { slot.processor->processBlock(view, messages); }, fault);
        if (!completed) {
            markFaulted(slot, rack, midiEffectSlot, PluginPhase::process, fault, false);
            messages.clear();
            notesOff = soundOff = 0xffffu;
        }
        for (int channel = 1; channel <= 16; ++channel) {
            if (soundOff & (1u << (channel - 1))) messages.addEvent(juce::MidiMessage::allSoundOff(channel), 0);
            if (notesOff & (1u << (channel - 1))) messages.addEvent(juce::MidiMessage::allNotesOff(channel), 0);
        }
    }
private:
    void process(Slot& slot,int rack,int index,juce::AudioBuffer<float>& buffer,juce::MidiBuffer& messages,int samples) {
        const bool off = bypassed(slot);
        const bool isEffect = index>=0 && !isLayerSlot(index);
        // A bypass lane (PARITY-33) reaches the plugin as its bypassed block, so one with a latency can keep it; an instrument
        // so bypassed goes on hearing its notes (none is left hanging) and is silenced.
        if (!slot.processor || slot.faulted.get() || (off && !laneHolds(slot))) return;
        // A keyed effect takes its sidechain as channels 2 and 3 (a copy, so it cannot spoil the key for another).
        // Only a key the mix has made by the time this rack runs is handed over.
        const auto* key=index>=0 && !isLayerSlot(index) && slot.keyIndex>=0 && slot.keyIndex<keySlots(slot.keyFrom) && keyReady(stageOf(rack),slot.keyFrom)
            ? &keyFor(slot.keyFrom,slot.keyIndex) : nullptr;
        const int inputs=slot.processor->getTotalNumInputChannels(), outputs=slot.processor->getTotalNumOutputChannels();
        const bool keyed=key!=nullptr && inputs==4;
        const bool effect=index>=0 && !isLayerSlot(index);
        // An instrument with more channels than two (T1-09: BFD Player keeps 32 outputs) runs on scratch channels past
        // the first two, cleared each block; only the first two are heard.
        const int wide=effect ? 0 : std::max(inputs,outputs);
        if (effect ? (outputs<1 || outputs>2 || (inputs>2 && !keyed)) : (outputs<2 || wide>maxPluginChannels)) return;
        samples=std::min(samples,blockSize);
        // Stack view, no heap or channel-pointer allocation.
        std::array<float*,maxPluginChannels> pointers{buffer.getWritePointer(0),buffer.getWritePointer(1),keyScratch[0].data(),keyScratch[1].data()};
        for (int c=2;c<wide;++c) {
            pointers[static_cast<std::size_t>(c)]=wideScratch[static_cast<std::size_t>(c-2)].data();
            std::memset(pointers[static_cast<std::size_t>(c)],0,sizeof(float)*static_cast<std::size_t>(samples));
        }
        if (effect) for (int c=0;c<2;++c) std::memcpy(dry[static_cast<std::size_t>(c)].data(),pointers[c],sizeof(float)*static_cast<std::size_t>(samples));
        if (keyed) for (int c=0;c<2;++c)
            std::memcpy(keyScratch[static_cast<std::size_t>(c)].data(),(*key)[static_cast<std::size_t>(c)].data(),sizeof(float)*static_cast<std::size_t>(samples));
        // A mono effect (one input or one output, T1-09) hears L+R on channel 0, and what it writes there plays on both.
        if (effect && inputs==1) for (int i=0;i<samples;++i) pointers[0][i]=pointers[1][i]=0.5f*(pointers[0][i]+pointers[1][i]);
        juce::AudioBuffer<float> view(pointers.data(),keyed?4:std::max(2,wide),samples);
        fault::Fault fault;
        const auto started=juce::Time::getHighResolutionTicks();
        const bool completed = stepping.lfos != nullptr && slot.stepStamp == stepStamp()
            ? processStepped(slot, rack, index, pointers.data(), view.getNumChannels(), messages, samples, fault)
            : fault::guarded([&]{
                if (off && isEffect) slot.processor->processBlockBypassed(view,messages);
                else { slot.processor->processBlock(view,messages); if (off) view.clear(); }
            },fault);
        if (rack>=0 && rack<rackCount && index>=-1 && index<=midiEffectSlot) {   // REQ-22: one store, no lock
            auto& load=slotLoad[static_cast<std::size_t>(rack)*loadCodes+static_cast<std::size_t>(index+1)];
            load.store(track_load::smoothed(load.load(std::memory_order_relaxed),
                track_load::share(juce::Time::getHighResolutionTicks()-started,juce::Time::getHighResolutionTicksPerSecond(),samples,rate)),std::memory_order_relaxed);
        }
        if (completed && outputs==1) std::memcpy(pointers[1],pointers[0],sizeof(float)*static_cast<std::size_t>(samples));
        const auto aux = index == -1 && rack >= 0 && rack < maxSessionTracks
            ? &auxDestinations[static_cast<std::size_t>(rack)] : nullptr;
        bool finite = completed && alien::allFinite(pointers[0], samples) && alien::allFinite(pointers[1], samples);
        if (aux != nullptr) forEachSet(*aux, [&](std::size_t dest) {
            const auto& from = auxSource[dest];
            if (finite && from.right < outputs)
                finite = alien::allFinite(pointers[from.left], samples) && alien::allFinite(pointers[from.right], samples);
        });
        const bool producedGarbage = completed && !finite;
        if (completed && !producedGarbage) {
            if (aux != nullptr) forEachSet(*aux, [&](std::size_t dest) {
                const auto& from = auxSource[dest];
                if (dest >= inUse || from.right >= outputs) return;
                auxiliary[dest].copyFrom(0, 0, pointers[from.left], samples);
                auxiliary[dest].copyFrom(1, 0, pointers[from.right], samples);
            });
            if (effect && !slot.mix.process(pointers[0], pointers[1], dry[0].data(), dry[1].data(), samples,
                                           slot.processor->getLatencySamples(), slot.wet.get()) && !shortBlock) {
                shortBlock = true;
                shortfalls.fetch_add(1, std::memory_order_acq_rel);
            }
            return;
        }
        markFaulted(slot,rack,index,PluginPhase::process,fault,producedGarbage);
        for (int c=0;c<2;++c) {
            if (effect) std::memcpy(pointers[c],dry[static_cast<std::size_t>(c)].data(),sizeof(float)*static_cast<std::size_t>(samples));
            else std::memset(pointers[c],0,sizeof(float)*static_cast<std::size_t>(samples));
        }
    }
    // T1-04 D41: processes a slot an audio-rate LFO moves, fastModulationChunk samples at a time, with the playhead
    // moved along. The first step keeps what the block's start set, so anything written after the LFOs there stands.
    // No buffer of its own: emptyMidi carries a step's MIDI, and layerMidi (idle while a track's instrument runs)
    // gathers what a track instrument puts out for its layers to read. Answers false when the plugin crashed.
    bool processStepped(Slot& slot, int rack, int index, float* const* channels, int channelCount,
                        juce::MidiBuffer& messages, int samples, fault::Fault& fault) noexcept {
        const bool isEffect = index >= 0 && !isLayerSlot(index);
        const bool keeps = index == -1 && rack >= 0 && rack < rackCount;
        if (keeps) layerMidi.clear();
        const auto position = playHead.info;
        std::array<float*, maxPluginChannels> pointers{};
        bool completed = true;
        for (int at = 0; completed && at < samples; at += fastModulationChunk) {
            const int count = std::min(fastModulationChunk, samples - at);
            if (at > 0) {
                stepParameters(slot, at);
                if (slot.faulted.get()) break;   // setting a parameter crashed it: it is already switched off
                if (position.getIsPlaying()) {
                    const double into = at / rate;
                    if (const auto time = position.getTimeInSamples()) playHead.info.setTimeInSamples(*time + at);
                    if (const auto seconds = position.getTimeInSeconds()) playHead.info.setTimeInSeconds(*seconds + into);
                    if (const auto ppq = position.getPpqPosition()) playHead.info.setPpqPosition(*ppq + into * stepping.beatsPerSecond);
                }
            }
            for (int c = 0; c < channelCount; ++c) pointers[static_cast<std::size_t>(c)] = channels[c] + at;
            juce::AudioBuffer<float> view(pointers.data(), channelCount, count);
            const bool off = bypassed(slot);
            // An effect's MIDI is always empty. An instrument gets the events of this step, at their places within it.
            if (!isEffect) { emptyMidi.clear(); emptyMidi.addEvents(messages, at, at + count < samples ? count : -1, -at); }
            else emptyMidi.clear();
            completed = fault::guarded([&] {
                if (off && isEffect) slot.processor->processBlockBypassed(view, emptyMidi);
                else { slot.processor->processBlock(view, emptyMidi); if (off) view.clear(); }
            }, fault);
            if (keeps && completed) layerMidi.addEvents(emptyMidi, 0, count, at);
        }
        playHead.info = position;
        emptyMidi.clear();
        if (keeps && completed) { messages.clear(); messages.addEvents(layerMidi, 0, -1, 0); }
        return completed;
    }
    static std::atomic<std::size_t>& quarantineTally() { static std::atomic<std::size_t> tally{0}; return tally; }
    using Key = std::array<std::array<float,blockSize>,2>;
    template <std::size_t N>
    static void silence(std::array<Key,N>& set, std::size_t which, int samples) noexcept {
        if (which >= set.size()) return;
        const auto count = static_cast<std::size_t>(std::clamp(samples, 0, blockSize));
        for (auto& side : set[which]) std::fill_n(side.begin(), count, 0.0f);
    }
    template <std::size_t N>
    static void store(std::array<Key,N>& set, std::size_t which, int i, float left, float right) noexcept {
        if (which >= N || i < 0 || i >= blockSize) return;
        set[which][0][static_cast<std::size_t>(i)] = left; set[which][1][static_cast<std::size_t>(i)] = right;
    }
    const Key& keyFor(KeySource from, int index) const noexcept {
        const auto i = static_cast<std::size_t>(index);
        switch (from) {
        case KeySource::trackPostFader: return postKeys[i];
        case KeySource::bus: return busKeys[i];
        case KeySource::returnTrack: return returnKeys[i];
        case KeySource::track: break;
        }
        return keys[i];
    }
    struct AuxSource { int track{-1}, left{}, right{}; };
    std::array<AuxSource, maxSessionTracks> auxSource{};
    std::array<TrackMask, maxSessionTracks> auxDestinations{};
    std::array<juce::AudioBuffer<float>, maxSessionTracks> auxiliary;
    std::array<std::array<float,blockSize>,2> dry{};
    std::array<Key,maxSessionTracks> keys{};       // each track before its FX, this block
    std::array<Key,maxSessionTracks> postKeys{};   // each track after its fader and pan
    std::array<Key,maxBuses> busKeys{};            // each bus after its strip
    std::array<Key,maxReturns> returnKeys{};       // each return after its strip
    std::array<std::array<float,blockSize>,2> keyScratch{};
    std::array<std::array<float,blockSize>,maxPluginChannels-2> wideScratch{};   // an instrument's channels past two
    std::array<Delay,maxSessionTracks+1> delays;
    std::array<std::array<Delay,1+maxInstrumentLayers>,maxSessionTracks> layerDelays;   // each track's instrument, then its layers
    static constexpr int maxAlignLines = maxParallelChains;   // a rack's alignment lines: its parallel chains, or the Patcher's connections that must wait (4 at most; a fifth is not lined up and counts as a shortfall)
    std::array<std::array<Delay,maxAlignLines>,rackCount> parallelDelays;   // each rack's parallel chains, waiting for the slowest
    std::array<juce::AudioBuffer<float>, patcher::maxFx> patchNodes;   // PARITY-37: each FX's block in the Patcher
    std::array<juce::AudioBuffer<float>, alien::crossover::maxBands> bandBuffers;   // PARITY-37: one band per chain of a frequency split
    std::array<alien::crossover::BandSplitter, rackCount> bandSplitters;
    juce::AudioBuffer<float> chainScratch, chainMix;   // one parallel chain's audio, and the chains mixed so far
    juce::MidiBuffer layerMidi;                 // this block's notes for one layer (its key range), preallocated
    juce::AudioBuffer<float> layerScratch;      // what one layer plays this block, before it is mixed in
    std::array<Delay,maxReturns> returnDelays;
    std::array<Delay,maxBuses> busDelays;      // a bus's output, waiting for its destination
    std::array<Delay,maxBuses> busInDelays;    // the tracks routed to a bus, waiting for the buses that feed it
    std::array<Delay,maxReturns> sendDelays;   // what the tracks send, waiting for the bus stage
    std::array<Delay,maxSessionTracks+1> sourceDelays;   // the tracks and `live`, waiting for the rack's instruments
    std::atomic<std::size_t> reserved{maxSessionTracks};   // track slots with a MIDI buffer and alignment lines
    bool midiSized{};                                     // message thread: prepare() has sized the reserved slots
    std::size_t inUse{maxSessionTracks};                 // audio thread: useTracks
    std::array<Delay,maxRackChannels> channelDelays;     // each rack instrument, waiting for the slowest (while loaded)
    int channelStage{};                                  // this block's rackChannelLatency (audio thread)
    std::array<bool,maxReturns> returnLive = [] { std::array<bool,maxReturns> live{}; live.fill(true); return live; }();   // audio thread: setReturnActive
    Delay dryDelay, directDelay;
    std::array<std::atomic<int>,maxBuses> busDestination{};   // each bus's output + 1 (0: the master)
    std::array<AlignmentStageState, alignmentStageCount> stages;   // the storage behind the lines above
    std::array<AlignmentStageState, maxRackChannels> channelStages;  // the storage behind channelDelays (D15)
    std::atomic<std::uint32_t> shortfalls{0};
    std::atomic<std::uint64_t> droppedTrack{0};
    bool shortBlock{};   // audio thread: a shortfall was already counted this block
    juce::MidiBuffer emptyMidi;
    std::array<juce::MidiBuffer, maxRackChannels> channelMidi;
    juce::AudioBuffer<float> channelScratch;
    bool channelPanic{true};   // the rack's instruments are told all notes off on their first block after a prepare
    struct LiveEvent { int channel{-1}; juce::MidiMessage message; };
    std::array<LiveEvent, rackLiveEvents> liveEvents{};   // this block's live MIDI for the rack's instruments (liveRack)
    int liveCount{};
    double rate{44100};
    // Adds the time it lives to a counter: the instrument and FX of one track, for trackLoad.
    struct LoadTimer {
        std::int64_t& sink; const std::int64_t start{juce::Time::getHighResolutionTicks()};
        ~LoadTimer() { sink += juce::Time::getHighResolutionTicks() - start; }
    };
    std::array<std::int64_t, maxSessionTracks> loadTicks{};   // audio thread: this block's time so far, per track
    juce::int64 renderedSamples{};
    int currentSamples{};
};
}
