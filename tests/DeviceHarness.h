#pragma once
// The checks every new stock device must pass (docs/NEW_DEVICES_PLAN.md, section 6). check() returns what failed.
// Include from one test program only: this replaces global operator new to count allocations. In MSVC Debug builds
// the CRT hook also sees malloc (juce::HeapBlock, juce::AudioBuffer); CI runs the tests in Debug.
#include "StockEffects.h"
#include <chrono>
#include <cstdlib>
#include <functional>
#include <iostream>
#include <limits>
#include <new>
#include <string>
#include <vector>
#if defined(_MSC_VER) && defined(_DEBUG)
 #include <crtdbg.h>
#endif

namespace harness {
inline thread_local std::size_t allocations{}, allocatedBytes{};
}

void* operator new(std::size_t n) {
    ++harness::allocations;
#if !(defined(_MSC_VER) && defined(_DEBUG))
    harness::allocatedBytes += n;   // the hook below counts these bytes in MSVC Debug
#endif
    if (auto* p = std::malloc(n ? n : 1)) return p;
    throw std::bad_alloc();
}
void* operator new[](std::size_t n) { return ::operator new(n); }
void operator delete(void* p) noexcept { std::free(p); }
void operator delete[](void* p) noexcept { std::free(p); }
void operator delete(void* p, std::size_t) noexcept { std::free(p); }
void operator delete[](void* p, std::size_t) noexcept { std::free(p); }

namespace harness {
#if defined(_MSC_VER) && defined(_DEBUG)
inline int crtHook(int type, void*, std::size_t size, int blockType, long, const unsigned char*, int) {
    if ((type == _HOOK_ALLOC || type == _HOOK_REALLOC) && blockType != _CRT_BLOCK) { ++allocations; allocatedBytes += size; }
    return 1;
}
#endif
inline void install() {
#if defined(_MSC_VER) && defined(_DEBUG)
    _CrtSetAllocHook(crtHook);
#endif
}

using Factory = std::function<std::unique_ptr<alien::stock::Effect>()>;
struct Budget {
    double cpu{0.05};                        // seconds of work per second of audio at 48 kHz, Release builds only
    std::size_t bytes{16 * 1024 * 1024};     // taken to build the device and prepare it at 192 kHz
    float peak{4.0f};                        // +12 dBFS, with inputs and controls at their worst
    std::vector<const char*> letGo{};        // switches that sound past any tail: turned off before listening for it
};

class Checker {
public:
    Checker(Factory factory, Budget limits) : make(std::move(factory)), budget(limits) {}
    std::vector<std::string> run() {
        wording(); memory(); extremes(); tail(); noAllocation(); state(); cpu();
        return failures;
    }

private:
    static constexpr int largest = 4096;
    void require(bool ok, const std::string& what) {
        if (!ok && std::find(failures.begin(), failures.end(), what) == failures.end()) failures.push_back(what);
    }
    static void prepare(alien::stock::Effect& device, double rate, int block) {
        device.setRateAndBufferSizeDetails(rate, block);
        device.prepareToPlay(rate, block);
    }
    enum class Input { silence, noise, broken };
    static void fill(juce::AudioBuffer<float>& buffer, Input input, juce::Random& random) {
        for (int c = 0; c < buffer.getNumChannels(); ++c) {
            auto* data = buffer.getWritePointer(c);
            for (int i = 0; i < buffer.getNumSamples(); ++i) {
                data[i] = input == Input::silence ? 0.0f : random.nextFloat() * 2.0f - 1.0f;
                if (input == Input::broken && i % 97 == 0) data[i] = std::numeric_limits<float>::quiet_NaN();
                if (input == Input::broken && i % 131 == 0) data[i] = std::numeric_limits<float>::infinity();
            }
        }
    }
    // Instruments take MIDI and write over whatever the buffer held.
    static void notes(juce::MidiBuffer& midi, bool on) {
        for (int i = 0; i < 24; ++i) {
            const int note = 24 + i * 4;
            midi.addEvent(on ? juce::MidiMessage::noteOn(1, note, 1.0f) : juce::MidiMessage::noteOff(1, note), 0);
        }
        if (on) {
            midi.addEvent(juce::MidiMessage::controllerEvent(1, 1, 127), 0);
            midi.addEvent(juce::MidiMessage::controllerEvent(1, 74, 127), 0);
            midi.addEvent(juce::MidiMessage::channelPressureChange(1, 127), 0);
            midi.addEvent(juce::MidiMessage::pitchWheel(1, 16383), 0);
        }
    }
    static void set(alien::stock::Effect& device, int how, juce::Random& random) {
        for (auto* p : device.getParameters())
            {
            float v = how == 0 ? p->getDefaultValue() : how == 1 ? 0.0f : how == 2 ? 1.0f : random.nextFloat();
            // A switch or a choice keeps a value between its steps until it is reloaded: set a legal one.
            if (const auto* ranged = dynamic_cast<juce::RangedAudioParameter*>(p)) v = ranged->convertTo0to1(ranged->convertFrom0to1(v));
            p->setValueNotifyingHost(v);
        }
    }
    void wording() {
        auto device = make();
        require(device->getLatencySamples() == 0, "reports latency before preparing");
        const auto* text = device->deviceText();
        require(text != nullptr, "has no deviceText");
        if (text == nullptr) return;
        const auto present = [this](alien::locale::Id id) {
            const char* en = alien::locale::english(id);
            const char* es = alien::locale::spanish(id);
            require(en != nullptr && en[0] != 0 && es != nullptr && es[0] != 0, "a text row lacks English or Spanish");
        };
        present(text->tip);
        std::size_t described = 0;
        for (auto* p : device->getParameters()) {
            const auto* ranged = dynamic_cast<juce::RangedAudioParameter*>(p);
            require(ranged != nullptr && ranged->isAutomatable(), "a parameter is not automatable");
            if (ranged == nullptr) continue;
            const auto id = ranged->getParameterID();
            for (const auto& control : text->controls) {
                if (id != control.parameter) continue;
                ++described;
                present(control.label);
                const auto* choice = dynamic_cast<const juce::AudioParameterChoice*>(ranged);
                require(choice == nullptr || static_cast<int>(control.choices.size()) == choice->choices.size(),
                        id.toStdString() + ": needs one text per choice");
                for (const auto name : control.choices) present(name);
            }
        }
        require(described == static_cast<std::size_t>(device->getParameters().size()) && described == text->controls.size(),
                "deviceText must list every parameter exactly once");
    }
    void memory() {
        const auto before = allocatedBytes;
        auto device = make();
        prepare(*device, 192000.0, largest);
        require(allocatedBytes - before <= budget.bytes, "takes more memory than its budget: " + std::to_string(allocatedBytes - before));
    }
    void extremes() {
        juce::Random random(7);
        for (const double rate : {44100.0, 48000.0, 96000.0, 192000.0})
            for (const int size : {1, 64, 512, largest}) {
                auto device = make();
                prepare(*device, rate, size);
                require(device->getLatencySamples() == 0, "reports latency");
                juce::AudioBuffer<float> buffer(2, size);
                juce::MidiBuffer midi;
                const int blocks = std::max(3, 2048 / size);
                for (int settings = 0; settings < 4; ++settings) {
                    set(*device, settings, random);
                    for (const auto input : {Input::noise, Input::broken, Input::silence})
                        for (int b = 0; b < blocks; ++b) {
                            fill(buffer, input, random);
                            midi.clear();
                            if (device->acceptsMidi() && b == 0) notes(midi, input != Input::silence);
                            device->processBlock(buffer, midi);
                            for (int c = 0; c < 2; ++c)
                                for (int i = 0; i < size; ++i) {
                                    const float out = buffer.getSample(c, i);
                                    require(std::isfinite(out), "output is not finite");
                                    require(!std::isfinite(out) || std::abs(out) <= budget.peak, "output passes the peak bound");
                                }
                        }
                }
            }
    }
    // Sound in (or notes held and let go), then nothing for the reported tail: after that, silence.
    void tail() {
        constexpr double rate = 48000.0;
        constexpr int size = 512;
        juce::Random random(11);
        for (int settings = 0; settings < 3; settings += 2) {   // defaults, and everything at its highest
            auto device = make();
            prepare(*device, rate, size);
            set(*device, settings, random);
            juce::AudioBuffer<float> buffer(2, size);
            juce::MidiBuffer midi;
            for (int b = 0; b < 48; ++b) {
                fill(buffer, Input::noise, random);
                midi.clear();
                if (device->acceptsMidi() && b == 0) notes(midi, true);
                if (device->acceptsMidi() && b == 47) notes(midi, false);
                device->processBlock(buffer, midi);
            }
            for (const auto* id : budget.letGo) device->parameters.getParameter(id)->setValueNotifyingHost(0.0f);
            const double seconds = device->getTailLengthSeconds();
            require(seconds >= 0.0 && seconds <= 30.0, "tail is not between 0 and 30 s");
            const int wait = static_cast<int>(std::min(30.0, std::max(0.0, seconds)) * rate / size) + 2;
            float loudest = 0.0f;
            for (int b = 0; b < wait + 48; ++b) {
                buffer.clear();
                midi.clear();
                device->processBlock(buffer, midi);
                if (b >= wait) loudest = std::max(loudest, buffer.getMagnitude(0, size));
            }
            require(loudest < 0.001f, "still sounding after its reported tail");
        }
    }
    void noAllocation() {
        constexpr int size = 512;
        juce::Random random(13);
        auto device = make();
        prepare(*device, 48000.0, size);
        juce::AudioBuffer<float> storage(2, size);
        juce::MidiBuffer midi;
        midi.ensureSize(8192);
        std::size_t made = 0;
        for (int b = 0; b < 200; ++b) {
            if (b % 20 == 0) set(*device, 3, random);
            const int count = b % 3 == 0 ? size : b % 3 == 1 ? 37 : 1;
            juce::AudioBuffer<float> buffer(storage.getArrayOfWritePointers(), 2, count);
            fill(buffer, Input::noise, random);
            midi.clear();
            if (device->acceptsMidi() && b % 10 == 0) notes(midi, b % 20 == 0);
            const auto before = allocations;
            device->processBlock(buffer, midi);
            made += allocations - before;
        }
        require(made == 0, "allocates in processBlock");
    }
    void state() {
        juce::Random random(17);
        auto device = make();
        set(*device, 3, random);
        juce::MemoryBlock saved;
        device->getStateInformation(saved);
        auto again = make();
        again->setStateInformation(saved.getData(), static_cast<int>(saved.getSize()));
        const auto& a = device->getParameters();
        const auto& b = again->getParameters();
        require(a.size() == b.size(), "reloads with another number of parameters");
        for (int i = 0; i < std::min(a.size(), b.size()); ++i)
            require(std::abs(a[i]->getValue() - b[i]->getValue()) < 1.0e-4f, "a parameter does not survive save and reload");
    }
    void cpu() {
        constexpr int size = 512, blocks = 470;   // five seconds at 48 kHz
        juce::Random random(19);
        auto device = make();
        prepare(*device, 48000.0, size);
        juce::AudioBuffer<float> source(2, size), buffer(2, size);
        fill(source, Input::noise, random);
        juce::MidiBuffer midi;
        const auto start = std::chrono::steady_clock::now();
        for (int b = 0; b < blocks; ++b) {
            buffer.makeCopyOf(source, true);
            midi.clear();
            if (device->acceptsMidi() && b % 90 == 0) notes(midi, true);
            device->processBlock(buffer, midi);
        }
        const double spent = std::chrono::duration<double>(std::chrono::steady_clock::now() - start).count() / (blocks * size / 48000.0);
        std::cout << "  " << device->getName() << ": " << spent * 100.0 << " % of one core at 48 kHz\n";
#ifdef NDEBUG
        require(spent <= budget.cpu, "takes more CPU than its budget");
#endif
    }

    Factory make;
    Budget budget;
    std::vector<std::string> failures;
};

inline std::vector<std::string> check(const Factory& make, Budget budget = {}) { return Checker(make, budget).run(); }
} // namespace harness
