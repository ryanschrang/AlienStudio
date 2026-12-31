// PARITY-16: Live Stretch of streamed audio (src/StreamWindow.h with src/LiveStretch.h). A fake disk file stands in for a
// long file: the window must serve what the audio thread asks for once the service has loaded it, give silence (never
// block) while it has not, follow a seek, and let the stretcher produce the same sound as it does from memory.
#include "LiveStretch.h"
#include "StreamWindow.h"
#include <atomic>
#include <chrono>
#include <cmath>
#include <iostream>
#include <stdexcept>
#include <thread>
#include <vector>

static void check(bool ok, const char* message) { if (!ok) { std::cerr << "FAILED: " << message << '\n'; throw std::runtime_error(message); } }

constexpr double rate = 44100.0;
// A file of a 440 Hz tone, with a counter of the reads it served.
struct FakeFile final : alien::DiskAudioFile {
    FakeFile(std::int64_t frameCount, int channelCount = 2) : DiskAudioFile(rate, channelCount, frameCount) {}
    static float sample(std::int64_t n) { return static_cast<float>(0.5 * std::sin(6.283185307179586 * 440.0 * static_cast<double>(n) / rate)); }
    struct Reader final : alien::DiskAudioReader {
        explicit Reader(const FakeFile& f) : file(f) {}
        bool read(std::int64_t start, float* left, float* right, int count) override {
            ++file.reads;
            for (int n = 0; n < count; ++n) {
                const auto at = start + n;
                const float v = at >= 0 && at < file.frames ? sample(at) : 0.0f;
                left[n] = v;
                if (right != nullptr) right[n] = v;
            }
            return true;
        }
        const FakeFile& file;
    };
    std::unique_ptr<alien::DiskAudioReader> open() const override { return std::make_unique<Reader>(*this); }
    mutable std::atomic<int> reads{0};
};

static bool waitReady(alien::StreamWindow& window, std::int64_t frame) {
    float l[8], r[8];
    for (int i = 0; i < 400; ++i) {
        window.read(frame, 8, l, r);
        if (l[0] != 0.0f || l[3] != 0.0f) return true;
        std::this_thread::sleep_for(std::chrono::milliseconds(5));
    }
    return false;
}

int main() {
    auto file = std::make_shared<FakeFile>(static_cast<std::int64_t>(60 * rate));
    alien::StreamWindowService service;
    auto window = service.open(file);
    check(window != nullptr, "a valid file opens a window");
    check(service.open(nullptr) == nullptr, "no file, no window");

    // Not loaded yet: silence and a counted miss, with no waiting.
    float l[64], r[64];
    window->read(1000, 64, l, r);
    bool silent = true; for (float v : l) silent = silent && v == 0.0f;
    check(silent, "an unloaded window reads as silence");

    // Loaded: the frames are the file's.
    check(waitReady(*window, 5000), "the service loads the window around the wanted frame");
    window->read(5000, 64, l, r);
    bool exact = true; for (int n = 0; n < 64; ++n) exact = exact && l[n] == FakeFile::sample(5000 + n) && r[n] == l[n];
    check(exact, "a loaded window serves the file's frames");

    // A seek far away: silence until the service follows, then the new place.
    const std::int64_t far = static_cast<std::int64_t>(40 * rate);
    check(waitReady(*window, far), "the window follows a seek");
    window->read(far + 100, 64, l, r);
    exact = true; for (int n = 0; n < 64; ++n) exact = exact && l[n] == FakeFile::sample(far + 100 + n);
    check(exact, "the window serves the new position");
    const int readsBefore = file->reads.load();
    std::this_thread::sleep_for(std::chrono::milliseconds(60));
    check(file->reads.load() == readsBefore, "a still position makes no more disk reads");

    // Past the end: silence.
    window->read(file->frames + 10, 64, l, r);
    silent = true; for (float v : l) silent = silent && v == 0.0f;
    check(silent, "past the end of the file reads as silence");

    // A mono file fills both sides.
    {
        auto mono = std::make_shared<FakeFile>(static_cast<std::int64_t>(10 * rate), 1);
        auto monoWindow = service.open(mono);
        check(monoWindow && waitReady(*monoWindow, 3000), "a mono window loads");
        monoWindow->read(3000, 32, l, r);
        bool same = true; for (int n = 0; n < 32; ++n) same = same && l[n] == r[n] && l[n] == FakeFile::sample(3000 + n);
        check(same, "a mono file reads the same on both sides");
    }

    // Live Stretch from the window sounds like Live Stretch from memory, for each flavour.
    std::vector<float> memory(static_cast<std::size_t>(20 * rate));
    for (std::size_t n = 0; n < memory.size(); ++n) memory[n] = FakeFile::sample(static_cast<std::int64_t>(n));
    for (const auto flavour : {alien::StretchFlavour::tones, alien::StretchFlavour::beats, alien::StretchFlavour::texture}) {
        alien::LiveStretcher fromMemory, fromDisk;
        fromMemory.prepare(rate, flavour);
        fromDisk.prepare(rate, flavour);
        check(fromMemory.prepared() && fromDisk.prepared(), "every flavour prepares");
        auto streamed = service.open(file);
        check(waitReady(*streamed, 0), "the window is ready at the start");
        const double slope = 0.8;
        const std::size_t frames = static_cast<std::size_t>(6 * rate);
        std::vector<float> a(frames), b(frames);
        auto map = [slope](double t) noexcept { return slope * t; };
        for (std::size_t n = 0; n < frames; ++n) {
            a[n] = fromMemory.pull(memory.data(), memory.data(), static_cast<std::int64_t>(memory.size()), static_cast<double>(n), map)[0];
            b[n] = fromDisk.pullFrom(*streamed, static_cast<double>(n), map)[0];
            if (n % 2048 == 0) std::this_thread::sleep_for(std::chrono::milliseconds(1));   // let the service keep up, as real time would
        }
        std::size_t compared = 0, close = 0; double energy = 0;
        for (std::size_t n = static_cast<std::size_t>(rate); n < frames; ++n) {
            ++compared; energy += static_cast<double>(b[n]) * b[n];
            if (std::abs(a[n] - b[n]) < 1.0e-3f) ++close;
        }
        const double level = std::sqrt(energy / static_cast<double>(compared));
        std::cout << "flavour " << static_cast<int>(flavour) << ": " << 100.0 * static_cast<double>(close) / static_cast<double>(compared)
                  << "% identical to memory, level " << level << ", missed reads " << streamed->missedReads() << '\n';
        check(level > 0.2 && level < 0.6, "the streamed stretch plays at the source's level");
        check(static_cast<double>(close) / static_cast<double>(compared) > 0.97, "the streamed stretch matches the in-memory one");
    }

    // WARP-04: reversed, the window loads towards the file's start, and the sound matches a reversed copy in memory.
    {
        std::vector<float> turned(static_cast<std::size_t>(file->frames));
        for (std::size_t n = 0; n < turned.size(); ++n) turned[n] = FakeFile::sample(file->frames - 1 - static_cast<std::int64_t>(n));
        auto streamed = service.open(file);
        bool loaded = false;
        for (int i = 0; i < 400 && !loaded; ++i) {
            streamed->readBackwards(file->frames - 64, 64, l, r);
            for (float v : l) loaded = loaded || v != 0.0f;
            if (!loaded) std::this_thread::sleep_for(std::chrono::milliseconds(5));
        }
        check(loaded, "a backwards read loads the end of the file");
        alien::LiveStretcher fromMemory, fromDisk;
        fromMemory.prepare(rate);
        fromDisk.prepare(rate);
        alien::ReversedSource<alien::StreamWindow> source{*streamed, file->frames};
        const std::size_t frames = static_cast<std::size_t>(10 * rate);   // past several reloads
        std::size_t compared = 0, close = 0;
        for (std::size_t n = 0; n < frames; ++n) {
            auto map = [](double t) noexcept { return 0.8 * t; };
            const float a = fromMemory.pull(turned.data(), turned.data(), file->frames, static_cast<double>(n), map)[0];
            const float b = fromDisk.pullFrom(source, static_cast<double>(n), map)[0];
            if (n % 2048 == 0) std::this_thread::sleep_for(std::chrono::milliseconds(1));
            if (n < static_cast<std::size_t>(rate)) continue;
            ++compared;
            if (std::abs(a - b) < 1.0e-3f) ++close;
        }
        std::cout << "reversed: " << 100.0 * static_cast<double>(close) / static_cast<double>(compared) << "% identical to memory, missed reads " << streamed->missedReads() << '\n';
        check(static_cast<double>(close) / static_cast<double>(compared) > 0.97, "the reversed streamed stretch matches the in-memory one");
    }

    // An offline render reads as fast as it can: with a deterministic service the reading thread loads the window.
    {
        alien::StreamWindowService offline;
        offline.setDeterministic();
        const auto window = offline.open(file);
        check(window != nullptr, "an offline window opens");
        std::vector<float> l(256), r(256);
        bool same = true;
        for (std::int64_t at = 0; at + 256 <= file->frames; at += 256) {
            window->read(at, 256, l.data(), r.data());
            for (int i = 0; i < 256; ++i) same = same && l[static_cast<std::size_t>(i)] == file->sample(at + i);
        }
        check(same && window->missedReads() == 0 && !window->failed(), "an offline window has every frame, however fast it is read");
        window->read(file->frames / 2, 256, l.data(), r.data());
        check(l[7] == file->sample(file->frames / 2 + 7), "and follows a jump at once");
    }

    // The flavours differ: a short click is spread wider by Texture than by Beats.
    {
        std::vector<float> clicks(static_cast<std::size_t>(4 * rate), 0.0f);
        for (int i = 0; i < 8; ++i) clicks[20000 + static_cast<std::size_t>(i)] = i % 2 ? -0.9f : 0.9f;
        auto spread = [&](alien::StretchFlavour flavour) {
            alien::LiveStretcher stretcher; stretcher.prepare(rate, flavour);
            std::vector<float> out(static_cast<std::size_t>(3 * rate));
            for (std::size_t n = 0; n < out.size(); ++n)
                out[n] = stretcher.pull(clicks.data(), clicks.data(), static_cast<std::int64_t>(clicks.size()), static_cast<double>(n), [](double t) { return 0.8 * t; })[0];
            double total = 0, weighted = 0, peak = 0; std::size_t at = 0;
            for (std::size_t n = 0; n < out.size(); ++n) { const double e = static_cast<double>(out[n]) * out[n]; total += e; if (e > peak) { peak = e; at = n; } }
            for (std::size_t n = 0; n < out.size(); ++n) { const double e = static_cast<double>(out[n]) * out[n]; weighted += e * std::abs(static_cast<double>(n) - static_cast<double>(at)); }
            return total > 0 ? weighted / total : 0.0;
        };
        const double beats = spread(alien::StretchFlavour::beats), texture = spread(alien::StretchFlavour::texture);
        std::cout << "click spread: beats " << beats << " frames, texture " << texture << " frames\n";
        check(beats < texture, "Beats keeps a click tighter than Texture");
    }
    std::cout << "StreamWindowTests passed\n";
    return 0;
}
