#pragma once
#include <juce_core/juce_core.h>
#include <algorithm>
#include <array>
#include <cmath>
#include <vector>

// EXT-01: the wiring of a user device. Blocks are numbered as the device lists them; a wire takes the device's input or a
// block's output to a block's input or the device's output, at a level. Wires into one place are added together. Runner
// plays a checked wiring: it allocates on the message thread and only reads, writes and adds on the audio thread.
namespace alien::stock::wiring {

inline constexpr int input = -1, output = -2;   // the two ends that are not blocks
inline constexpr int maxBlocks = 16, maxWires = 64;
inline constexpr float maxLevel = 2.0f;         // +6 dB

struct Wire {
    int from{input};
    int to{output};
    float level{1.0f};
    bool operator==(const Wire&) const = default;
};

// The wires of a chain: In, each block in turn, Out.
inline std::vector<Wire> series(int blocks) {
    std::vector<Wire> wires;
    for (int b = 0; b < blocks; ++b) wires.push_back({b == 0 ? input : b - 1, b, 1.0f});
    wires.push_back({blocks == 0 ? input : blocks - 1, output, 1.0f});
    return wires;
}

// The blocks in an order that runs every source before what it feeds. Shorter than `blocks` when the wires loop.
inline std::vector<int> order(const std::vector<Wire>& wires, int blocks) {
    std::vector<int> list, waiting(static_cast<std::size_t>(std::max(0, blocks)), 0);
    const auto is = [blocks](int block) { return block >= 0 && block < blocks; };
    for (const auto& w : wires)
        if (is(w.from) && is(w.to)) ++waiting[static_cast<std::size_t>(w.to)];
    for (int b = 0; b < blocks; ++b)
        if (waiting[static_cast<std::size_t>(b)] == 0) list.push_back(b);
    for (std::size_t next = 0; next < list.size(); ++next)
        for (const auto& w : wires)
            if (w.from == list[next] && is(w.to) && --waiting[static_cast<std::size_t>(w.to)] == 0) list.push_back(w.to);
    return list;
}

// Why these wires cannot be used for a device of `blocks` blocks, or an empty string. An empty list of wires is allowed.
inline juce::String problem(const std::vector<Wire>& wires, int blocks) {
    if (blocks < 0 || blocks > maxBlocks) return "A wired device holds at most " + juce::String(maxBlocks) + " blocks.";
    if (wires.size() > static_cast<std::size_t>(maxWires)) return "A device holds at most " + juce::String(maxWires) + " wires.";
    for (std::size_t i = 0; i < wires.size(); ++i) {
        const auto& w = wires[i];
        if (!(w.from == input || (w.from >= 0 && w.from < blocks)) || !(w.to == output || (w.to >= 0 && w.to < blocks)))
            return "A wire points at a block that is not there.";
        if (w.from == w.to) return "A block cannot feed itself.";
        if (!std::isfinite(w.level) || w.level < 0.0f || w.level > maxLevel) return "A wire's level is out of range.";
        for (std::size_t k = 0; k < i; ++k)
            if (wires[k].from == w.from && wires[k].to == w.to) return "The same two things are wired twice.";
    }
    if (static_cast<int>(order(wires, blocks).size()) != blocks) return "The wires go round in a loop.";
    return {};
}

inline bool reachesOutput(const std::vector<Wire>& wires) {
    return std::any_of(wires.begin(), wires.end(), [](const Wire& w) { return w.to == output; });
}

class Runner {
public:
    static constexpr int maxDelay = 8192;   // samples of latency difference between two paths that can be lined up

    // Message thread. `wiring` must have passed problem(); `largestBlock` is the most samples process() is given.
    Runner(std::vector<Wire> wiring, int blockCount, int largestBlock)
        : wires(std::move(wiring)), blocks(blockCount), sorted(order(wires, blockCount)), size(largestBlock) {
        source.assign(static_cast<std::size_t>(size) * 2, 0.0f);
        outputs.assign(static_cast<std::size_t>(size) * 2 * static_cast<std::size_t>(blocks), 0.0f);
        lines.resize(wires.size());
        for (std::size_t i = 0; i < wires.size(); ++i) {
            lines[i].samples.assign(static_cast<std::size_t>(maxDelay + 1) * 2, 0.0f);
            lines[i].level = wires[i].level;
        }
    }
    // Whether `other` joins the same places in the same order, so that only levels differ.
    bool sameShape(const std::vector<Wire>& other, int blockCount) const noexcept {
        if (blockCount != blocks || other.size() != wires.size()) return false;
        for (std::size_t i = 0; i < wires.size(); ++i)
            if (other[i].from != wires[i].from || other[i].to != wires[i].to) return false;
        return true;
    }
    // New levels for the same shape; process() glides to them. Call where process() cannot run.
    void setLevels(const std::vector<Wire>& other) noexcept {
        for (std::size_t i = 0; i < wires.size() && i < other.size(); ++i) wires[i].level = other[i].level;
    }
    void reset() noexcept {
        for (std::size_t i = 0; i < lines.size(); ++i) {
            std::fill(lines[i].samples.begin(), lines[i].samples.end(), 0.0f);
            lines[i].cursor = 0;
            lines[i].level = wires[i].level;
        }
    }

    // How late Out is, when block b delays its sound by `latency(b)` samples.
    template <class Latency> int latency(const Latency& ofBlock) const noexcept {
        std::array<int, maxBlocks> out{};
        for (const int b : sorted) out[static_cast<std::size_t>(b)] = arrival(b, out) + std::max(0, ofBlock(b));
        return arrival(output, out);
    }

    // Audio thread. `left` and `right` hold the input and receive the output; count <= largestBlock. `run(b, l, r)`
    // processes block b in place. Paths that meet are lined up by delaying the earlier ones.
    template <class Latency, class Run>
    void process(float* left, float* right, int count, const Latency& ofBlock, const Run& run) noexcept {
        if (count <= 0 || count > size) return;
        std::copy_n(left, count, source.data());
        std::copy_n(right, count, source.data() + size);
        std::array<int, maxBlocks> late{};
        for (const int b : sorted) {
            const int here = arrival(b, late);
            auto* l = outputs.data() + static_cast<std::size_t>(b) * 2 * static_cast<std::size_t>(size);
            auto* r = l + size;
            gather(b, here, late, l, r, count);
            run(b, l, r);
            late[static_cast<std::size_t>(b)] = here + std::max(0, ofBlock(b));
        }
        gather(output, arrival(output, late), late, left, right, count);
    }

private:
    struct Line {
        std::vector<float> samples;   // left half, then right half
        int cursor{};
        float level{1.0f};            // the level reached
    };
    int arrival(int to, const std::array<int, maxBlocks>& late) const noexcept {
        int latest = 0;
        for (const auto& w : wires)
            if (w.to == to && w.from >= 0) latest = std::max(latest, late[static_cast<std::size_t>(w.from)]);
        return latest;
    }
    void gather(int to, int here, const std::array<int, maxBlocks>& late, float* left, float* right, int count) noexcept {
        std::fill_n(left, count, 0.0f);
        std::fill_n(right, count, 0.0f);
        constexpr int length = maxDelay + 1;
        for (std::size_t i = 0; i < wires.size(); ++i) {
            const auto& w = wires[i];
            if (w.to != to) continue;
            const float* fromLeft = w.from == input ? source.data()
                                                    : outputs.data() + static_cast<std::size_t>(w.from) * 2 * static_cast<std::size_t>(size);
            const float* fromRight = fromLeft + size;
            const int delay = std::clamp(here - (w.from == input ? 0 : late[static_cast<std::size_t>(w.from)]), 0, maxDelay);
            auto& line = lines[i];
            const float step = (w.level - line.level) / static_cast<float>(count);
            int cursor = line.cursor;
            for (int n = 0; n < count; ++n) {
                line.samples[static_cast<std::size_t>(cursor)] = fromLeft[n];
                line.samples[static_cast<std::size_t>(cursor + length)] = fromRight[n];
                int read = cursor - delay;
                if (read < 0) read += length;
                const float level = line.level + step * static_cast<float>(n + 1);
                left[n] += line.samples[static_cast<std::size_t>(read)] * level;
                right[n] += line.samples[static_cast<std::size_t>(read + length)] * level;
                if (++cursor == length) cursor = 0;
            }
            line.cursor = cursor;
            line.level = w.level;
        }
    }

    std::vector<Wire> wires;
    const int blocks;
    const std::vector<int> sorted;
    const int size;
    std::vector<float> source, outputs;
    std::vector<Line> lines;
};

}  // namespace alien::stock::wiring
