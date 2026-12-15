// Audio-thread rule: processBlock allocates nothing. Every stock effect (all of alien::stock::catalog) is
// prepared, warmed up, then run for many blocks of several sizes while its parameters move, counting heap
// allocations made on this thread. Other tests prove single features allocation-free; this one covers every
// effect, so a new effect that allocates in processBlock fails here without anyone remembering to add a check.
//
// What is counted: global operator new/new[] in every build, plus, in MSVC Debug builds, every CRT
// malloc/calloc/realloc (the CRT allocation hook), which is how juce::HeapBlock and juce::AudioBuffer
// allocate. In Release builds a direct malloc is not seen; CI runs this in Debug.
#include "StockEffects.h"
#include <cstdlib>
#include <iostream>
#include <new>
#include <string>
#include <vector>
#if defined(_MSC_VER) && defined(_DEBUG)
 #include <crtdbg.h>
#endif

static thread_local std::size_t allocations{};
void* operator new(std::size_t n) { ++allocations; if (auto* p = std::malloc(n ? n : 1)) return p; throw std::bad_alloc(); }
void* operator new[](std::size_t n) { return ::operator new(n); }
void operator delete(void* p) noexcept { std::free(p); }
void operator delete[](void* p) noexcept { std::free(p); }
void operator delete(void* p, std::size_t) noexcept { std::free(p); }
void operator delete[](void* p, std::size_t) noexcept { std::free(p); }

#if defined(_MSC_VER) && defined(_DEBUG)
static thread_local std::size_t crtAllocations{};
static int crtHook(int type, void*, std::size_t, int blockType, long, const unsigned char*, int) {
    if ((type == _HOOK_ALLOC || type == _HOOK_REALLOC) && blockType != _CRT_BLOCK) ++crtAllocations;
    return 1;
}
static std::size_t counted() { return allocations + crtAllocations; }
#else
static std::size_t counted() { return allocations; }
#endif

static void require(bool ok, const char* message) { if (!ok) { std::cerr << "FAILED: " << message << '\n'; std::exit(1); } }

int main() {
    juce::ScopedJuceInitialiser_GUI juce;
#if defined(_MSC_VER) && defined(_DEBUG)
    _CrtSetAllocHook(crtHook);
#endif
    {   // The counter itself works, so a pass below means something.
        const auto before = counted();
        auto* probe = new float[64];
        require(counted() > before, "the allocation counter sees an allocation");
        delete[] probe;
#if defined(_MSC_VER) && defined(_DEBUG)
        const auto beforeMalloc = counted();   // juce::HeapBlock and AudioBuffer allocate with malloc, not new
        void* raw = std::malloc(64);
        require(counted() > beforeMalloc, "the allocation counter sees a direct malloc in Debug builds");
        std::free(raw);
        const auto beforeBuffer = counted();
        { juce::AudioBuffer<float> grown(2, 4096); }
        require(counted() > beforeBuffer, "the allocation counter sees a juce::AudioBuffer being sized");
#endif
    }
    constexpr double rate = 48000.0;
    constexpr int largest = 512;
    const int sizes[] = {512, 64, 37, 480, 1, 256};
    std::vector<std::string> offenders;
    int checked = 0;
    for (const auto& info : alien::stock::catalog) {
        auto effect = alien::stock::create(info.id);
        if (effect == nullptr) { std::cerr << "no factory for stock effect " << info.id << '\n'; return 1; }
        effect->setRateAndBufferSizeDetails(rate, largest);
        effect->prepareToPlay(rate, largest);
        const int channels = std::max(2, std::max(effect->getTotalNumInputChannels(), effect->getTotalNumOutputChannels()));
        juce::AudioBuffer<float> buffer(channels, largest);
        juce::MidiBuffer midi;
        juce::Random random(0x5EED + checked);
        auto fill = [&](int count) {
            for (int c = 0; c < channels; ++c) {
                auto* data = buffer.getWritePointer(c);
                for (int i = 0; i < count; ++i) data[i] = random.nextFloat() * 1.6f - 0.8f;
            }
        };
        auto run = [&](int blocks) {
            juce::ScopedNoDenormals noDenormals;
            for (int b = 0; b < blocks; ++b) {
                const int n = sizes[b % 6];
                fill(n);
                juce::AudioBuffer<float> view(buffer.getArrayOfWritePointers(), channels, n);
                effect->processBlock(view, midi);
                if (b % 7 == 0)   // the host moves parameters while the effect runs
                    for (auto* p : effect->getParameters()) if (p->isAutomatable()) p->setValue(random.nextFloat());
            }
        };
        run(8);   // warm up: anything built lazily on the first blocks is allowed to be built here
        const auto before = counted();
        run(240);
        if (counted() != before) offenders.push_back(std::string(info.id) + " (" + std::to_string(counted() - before) + " allocations)");
        effect->releaseResources();
        ++checked;
    }
    require(checked == static_cast<int>(alien::stock::catalog.size()), "every stock effect was checked");
    if (!offenders.empty()) {
        std::cerr << "These stock effects allocate while processing audio:\n";
        for (const auto& o : offenders) std::cerr << "  " << o << '\n';
        std::cerr << "FAILED: processBlock must not allocate\n";
        return 1;
    }
    std::cout << "PASS: " << checked << " stock effects process audio without allocating\n";
}
