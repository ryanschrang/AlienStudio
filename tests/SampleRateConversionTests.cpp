// P0-04: a clip at another rate than the output is converted with a band-limited filter. These measure what that
// promises: nothing folds back below the output's Nyquist, tones keep their level, matching rates stay bit-exact and a
// streamed clip sounds as a decoded one does.
#include "SessionAudioClip.h"
#include <chrono>
#include <cmath>
#include <cstdlib>
#include <iostream>
#include <vector>

static void require(bool ok, const std::string& message) {
    if (!ok) { std::cerr << message << '\n'; std::exit(1); }
}
constexpr double pi = 3.14159265358979323846;

static alien::SessionAudioClip toneClip(double rate, double hz, std::size_t frames) {
    alien::SessionAudioClip clip;
    clip.sampleRate = rate; clip.channels = 2; clip.frames = frames;
    for (std::size_t i = 0; i < frames; ++i) {
        clip.left.push_back(static_cast<float>(0.5 * std::sin(2 * pi * hz * static_cast<double>(i) / rate)));
        clip.right.push_back(-clip.left.back());
    }
    clip.buildWaveform();
    return clip;
}

static std::vector<std::array<float, 2>> play(const alien::SessionAudioClip& clip, double outputRate, std::size_t count,
                                              double start = 0.0, alien::DiskAudioStreamService* service = nullptr) {
    alien::SessionAudioPlayer player;
    if (service) player.bind(service->reserve(0), service->reserve(1));
    require(player.queue(&clip, 1, start) && player.launchPendingNow(outputRate, start), "the clip starts");
    std::vector<std::array<float, 2>> out(count);
    for (auto& sample : out) sample = player.nextSample();
    require(player.underrunCount() == 0 && !player.streamFailed(), "playback never runs out of audio");
    return out;
}

// The loudest difference from the same tone made at the output rate, away from the clip's two ends, in dB below it.
static double errorDb(double inputRate, double outputRate, double hz) {
    const auto clip = toneClip(inputRate, hz, static_cast<std::size_t>(inputRate / 4));
    const auto out = play(clip, outputRate, static_cast<std::size_t>(outputRate / 8));
    double worst = 1.0e-12;
    for (std::size_t i = 400; i < out.size(); ++i) {
        const double ideal = 0.5 * std::sin(2 * pi * hz * static_cast<double>(i) / outputRate);
        worst = std::max({worst, std::abs(out[i][0] - ideal), std::abs(out[i][1] + ideal)});
    }
    return 20 * std::log10(worst / 0.5);
}

// The loudest output, in dB below the tone, of a tone the output rate cannot hold.
static double leftoverDb(double inputRate, double outputRate, double hz) {
    const auto clip = toneClip(inputRate, hz, static_cast<std::size_t>(inputRate / 4));
    const auto out = play(clip, outputRate, static_cast<std::size_t>(outputRate / 8));
    double worst = 1.0e-12;
    for (std::size_t i = 400; i < out.size(); ++i) worst = std::max(worst, static_cast<double>(std::abs(out[i][0])));
    return 20 * std::log10(worst / 0.5);
}

struct MemoryFile final : alien::DiskAudioFile {
    std::shared_ptr<const alien::SessionAudioClip> clip;
    explicit MemoryFile(std::shared_ptr<const alien::SessionAudioClip> source)
        : DiskAudioFile(source->sampleRate, 2, static_cast<std::int64_t>(source->frames)), clip(std::move(source)) {}
    std::unique_ptr<alien::DiskAudioReader> open() const override {
        struct Reader final : alien::DiskAudioReader {
            const alien::SessionAudioClip& clip;
            explicit Reader(const alien::SessionAudioClip& c) : clip(c) {}
            bool read(std::int64_t start, float* left, float* right, int count) override {
                for (int i = 0; i < count; ++i) {
                    left[i] = clip.left[static_cast<std::size_t>(start + i)];
                    if (right) right[i] = clip.right[static_cast<std::size_t>(start + i)];
                }
                return true;
            }
        };
        return std::make_unique<Reader>(*clip);
    }
};

int main() {
    for (const auto [in, out, hz] : {std::array<double, 3>{96000, 48000, 30000}, {96000, 44100, 30000},
                                     {88200, 48000, 30000}, {48000, 44100, 23500}}) {
        const auto db = leftoverDb(in, out, hz);
        std::cout << in << " -> " << out << ", " << hz << " Hz tone: " << db << " dB\n";
        require(db < -60, "a tone above the output's Nyquist does not fold back");
    }
    for (const auto [in, out, hz] : {std::array<double, 3>{44100, 48000, 18000}, {48000, 44100, 18000},
                                     {48000, 96000, 18000}, {96000, 48000, 18000}, {44100, 96000, 1000},
                                     {88200, 44100, 1000}}) {
        const auto db = errorDb(in, out, hz);
        std::cout << in << " -> " << out << ", " << hz << " Hz tone: error " << db << " dB\n";
        require(db < -55, "a tone the output can hold comes through unchanged");
    }
    {
        const auto clip = toneClip(48000, 9000, 4000);
        const auto out = play(clip, 48000, 4000);
        for (std::size_t i = 0; i < out.size(); ++i)
            require(out[i][0] == clip.left[i] && out[i][1] == clip.right[i], "a clip at the output rate is bit-exact");
    }
    for (const auto [in, out] : {std::array<double, 2>{96000, 48000}, {44100, 96000}}) {
        const auto decoded = std::make_shared<alien::SessionAudioClip>(toneClip(in, 997, 30000));
        alien::DiskAudioStreamService service;
        service.setDeterministic();
        alien::SessionAudioClip streamed;
        streamed.sampleRate = in; streamed.channels = 2; streamed.frames = decoded->frames;
        streamed.streamSource = std::make_shared<MemoryFile>(decoded);
        service.retain(streamed.streamSource);
        for (const double start : {0.0, 5000.0}) {
            const auto a = play(*decoded, out, 12000, start), b = play(streamed, out, 12000, start, &service);
            for (std::size_t i = 0; i < a.size(); ++i)
                require(std::abs(a[i][0] - b[i][0]) < 1.0e-6f && std::abs(a[i][1] - b[i][1]) < 1.0e-6f,
                        "a streamed clip converts as a decoded one does, sample " + std::to_string(i));
        }
    }
    {
        const auto clip = toneClip(96000, 997, 96000 * 4);
        const auto before = std::chrono::steady_clock::now();
        play(clip, 48000, 48000 * 3);
        const std::chrono::duration<double> took = std::chrono::steady_clock::now() - before;
        std::cout << "cost: one stereo track, 96 -> 48 kHz, " << took.count() / 3 * 100 << "% of one core\n";
    }
    std::cout << "PASS: sample rate conversion\n";
}
