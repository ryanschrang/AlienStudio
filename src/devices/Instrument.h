#pragma once
// The base of a new built-in instrument (docs/NEW_DEVICES_PLAN.md, G2): MIDI in, stereo out. It hands out voices and
// handles sustain, pitch bend and its range, MPE's per-note expression, pressure, the mod wheel and panic; a device
// only says how one voice sounds. StockEffects.h includes this once Effect is defined; include StockEffects.h instead.

namespace alien::stock {

// What a voice is told about its note, in every block.
struct Note {
    int channel{1}, number{60};
    float velocity{};     // 0..1
    float bend{};         // semitones
    float pressure{};     // 0..1, the channel's or this key's own, whichever is more
    float slide{};        // 0..1 (CC 74)
    float modWheel{};     // 0..1
    bool held{};          // false once the key is up, even while the sustain pedal holds it
    double pitch() const noexcept { return number + static_cast<double>(bend); }
};

class Instrument : public Effect {
public:
    static constexpr int maxVoices = 64;
    static constexpr float defaultBendRange = 2.0f;   // semitones, until RPN 0 says otherwise

    bool acceptsMidi() const override { return true; }
    bool isBusesLayoutSupported(const BusesLayout& layouts) const override {
        return layouts.getMainInputChannelSet().isDisabled() && layouts.getMainOutputChannelSet() == juce::AudioChannelSet::stereo();
    }
    void prepareToPlay(double sampleRate, int blockSize) final {
        rate = sampleRate;
        reset();
        prepareVoices(sampleRate, blockSize);
        prepared = true;
    }
    void reset() final {
        for (auto& channel : channels) channel = {};
        for (int v = 0; v < voiceCount; ++v) stop(v);
        order = 0;
        resetDevice();
    }
    void processBlock(juce::AudioBuffer<float>& buffer, juce::MidiBuffer& midi) final {
        juce::ScopedNoDenormals noDenormals;
        buffer.clear();
        if (!prepared || buffer.getNumChannels() < 2) return;
        const int count = buffer.getNumSamples();
        auto* left = buffer.getWritePointer(0);
        auto* right = buffer.getWritePointer(1);
        beginBlock(count);
        int done = 0;
        for (const auto event : midi) {
            const int at = juce::jlimit(done, count, event.samplePosition);
            render(left, right, done, at);
            done = at;
            handle(event.data, event.numBytes);
        }
        render(left, right, done, count);
        finishBlock(left, right, count);
    }
    int activeVoices() const noexcept {
        int active = 0;
        for (int v = 0; v < voiceCount; ++v) active += voices[static_cast<std::size_t>(v)].active ? 1 : 0;
        return active;
    }

protected:
    Instrument(const Info& deviceInformation, Layout layout, int numberOfVoices)
        : Effect(deviceInformation, std::move(layout), BusesProperties().withOutput("Output", juce::AudioChannelSet::stereo(), true)),
          voiceCount(juce::jlimit(1, maxVoices, numberOfVoices)) {}

    // Message thread: size everything the voices need.
    virtual void prepareVoices(double sampleRate, int blockSize) = 0;
    // Audio thread from here on: nothing may allocate, lock or touch files.
    // `stolen`: the voice was still sounding, so fade or glide from where it is rather than jumping.
    virtual void startVoice(int voice, const Note& note, bool stolen) = 0;
    virtual void releaseVoice(int voice) = 0;   // start the release
    virtual void stopVoice(int voice) = 0;      // silence at once
    // Adds the voice to the two channels. False once it has nothing left to say.
    virtual bool renderVoice(int voice, const Note& note, float* left, float* right, int count) = 0;
    virtual void resetDevice() {}                            // anything shared by the voices, such as an echo
    virtual void beginBlock(int) {}                          // read the parameters here
    virtual void finishBlock(float*, float*, int) {}         // effects on the mix of the voices
    virtual void silenceTails() {}                           // all sound off: whatever rings on after the voices

private:
    struct Voice {
        Note note;
        bool active{}, sustained{};
        float keyPressure{};
        std::uint64_t started{};
    };
    struct Channel {
        float bend{}, range{defaultBendRange}, pressure{}, slide{}, modWheel{};
        int rpnHigh{127}, rpnLow{127};
        bool sustain{};
    };
    // Channel 1 is MPE's master channel: what it says applies to the notes of every channel.
    static bool reaches(int from, int voiceChannel) noexcept { return from == 1 || from == voiceChannel; }
    Channel& channel(int number) noexcept { return channels[static_cast<std::size_t>(number - 1)]; }
    bool sustaining(int voiceChannel) noexcept { return channel(1).sustain || channel(voiceChannel).sustain; }

    // A released note keeps the expression it was let go with: MPE hands its channel to the next note.
    void express(Voice& voice) noexcept {
        if (!voice.note.held && !voice.sustained) return;
        const int n = voice.note.channel;
        const auto& own = channel(n);
        const auto& master = channel(1);
        voice.note.bend = own.bend * own.range + (n != 1 ? master.bend * master.range : 0.0f);
        voice.note.pressure = std::max({own.pressure, master.pressure, voice.keyPressure});
        voice.note.slide = own.slide;
        voice.note.modWheel = std::max(own.modWheel, master.modWheel);
    }
    void render(float* left, float* right, int from, int to) noexcept {
        if (to <= from) return;
        for (int v = 0; v < voiceCount; ++v) {
            auto& voice = voices[static_cast<std::size_t>(v)];
            if (!voice.active) continue;
            express(voice);
            if (!renderVoice(v, voice.note, left + from, right + from, to - from)) voice.active = false;
        }
    }
    void stop(int v) noexcept {
        auto& voice = voices[static_cast<std::size_t>(v)];
        voice.active = voice.sustained = voice.note.held = false;
        stopVoice(v);
    }
    void release(int v) noexcept {
        auto& voice = voices[static_cast<std::size_t>(v)];
        express(voice);
        voice.sustained = voice.note.held = false;
        releaseVoice(v);
    }
    // The voice for a new note: the one already playing that key, a free one, or the least missed, oldest first:
    // released, then held by the pedal only, then held by a finger.
    int voiceFor(int channelNumber, int number) noexcept {
        for (int v = 0; v < voiceCount; ++v) {
            const auto& voice = voices[static_cast<std::size_t>(v)];
            if (voice.active && voice.note.channel == channelNumber && voice.note.number == number) return v;
        }
        int best = 0, bestRank = 4;
        std::uint64_t bestAge = ~std::uint64_t{};
        for (int v = 0; v < voiceCount; ++v) {
            const auto& voice = voices[static_cast<std::size_t>(v)];
            if (!voice.active) return v;
            const int rank = voice.note.held ? 2 : voice.sustained ? 1 : 0;
            if (rank < bestRank || (rank == bestRank && voice.started < bestAge)) { best = v; bestRank = rank; bestAge = voice.started; }
        }
        return best;
    }
    void noteOn(int channelNumber, int number, float velocity) noexcept {
        const int v = voiceFor(channelNumber, number);
        auto& voice = voices[static_cast<std::size_t>(v)];
        const bool stolen = voice.active;
        voice.note = {channelNumber, number, velocity};
        voice.note.held = voice.active = true;
        voice.sustained = false;
        voice.keyPressure = 0.0f;
        voice.started = ++order;
        express(voice);
        startVoice(v, voice.note, stolen);
    }
    void noteOff(int channelNumber, int number) noexcept {
        for (int v = 0; v < voiceCount; ++v) {
            auto& voice = voices[static_cast<std::size_t>(v)];
            if (!voice.active || !voice.note.held || voice.note.channel != channelNumber || voice.note.number != number) continue;
            if (sustaining(channelNumber)) {
                express(voice);
                voice.note.held = false;
                voice.sustained = true;
            } else release(v);
        }
    }
    void pedalUp() noexcept {
        for (int v = 0; v < voiceCount; ++v) {
            const auto& voice = voices[static_cast<std::size_t>(v)];
            if (voice.active && voice.sustained && !sustaining(voice.note.channel)) release(v);
        }
    }
    void controller(int channelNumber, int number, int value) noexcept {
        auto& c = channel(channelNumber);
        const float amount = static_cast<float>(value) / 127.0f;
        switch (number) {
        case 1: c.modWheel = amount; break;
        case 74: c.slide = amount; break;
        case 64: c.sustain = value >= 64; if (!c.sustain) pedalUp(); break;
        case 101: c.rpnHigh = value; break;
        case 100: c.rpnLow = value; break;
        case 6: if (c.rpnHigh == 0 && c.rpnLow == 0) c.range = static_cast<float>(value); break;
        case 38: if (c.rpnHigh == 0 && c.rpnLow == 0) c.range = std::floor(c.range) + static_cast<float>(value) * 0.01f; break;
        case 121:   // reset all controllers; the bend range stays
            c.bend = c.pressure = c.slide = c.modWheel = 0.0f;
            c.sustain = false;
            pedalUp();
            break;
        case 120:   // all sound off
            c.sustain = false;
            for (int v = 0; v < voiceCount; ++v)
                if (voices[static_cast<std::size_t>(v)].active && reaches(channelNumber, voices[static_cast<std::size_t>(v)].note.channel)) stop(v);
            silenceTails();
            break;
        case 123: case 124: case 125: case 126: case 127:   // all notes off
            c.sustain = false;
            for (int v = 0; v < voiceCount; ++v) {
                const auto& voice = voices[static_cast<std::size_t>(v)];
                if (voice.active && (voice.note.held || voice.sustained) && reaches(channelNumber, voice.note.channel)) release(v);
            }
            break;
        default: break;
        }
    }
    // Raw bytes: making a MidiMessage of a long system message would allocate.
    void handle(const juce::uint8* data, int size) noexcept {
        if (size < 2 || data[0] < 0x80 || data[0] >= 0xf0) return;
        const int type = data[0] & 0xf0, number = (data[0] & 0x0f) + 1, first = data[1] & 0x7f, second = size > 2 ? data[2] & 0x7f : 0;
        switch (type) {
        case 0x90: if (second > 0) noteOn(number, first, static_cast<float>(second) / 127.0f); else noteOff(number, first); break;
        case 0x80: noteOff(number, first); break;
        case 0xa0:
            for (auto& voice : voices)
                if (voice.active && voice.note.held && voice.note.channel == number && voice.note.number == first)
                    voice.keyPressure = static_cast<float>(second) / 127.0f;
            break;
        case 0xb0: controller(number, first, second); break;
        case 0xd0: channel(number).pressure = static_cast<float>(first) / 127.0f; break;
        case 0xe0: channel(number).bend = static_cast<float>(((second << 7) | first) - 8192) / 8192.0f; break;
        default: break;
        }
    }

    const int voiceCount;
    std::array<Voice, maxVoices> voices{};
    std::array<Channel, 16> channels{};
    std::uint64_t order{};
};

} // namespace alien::stock
