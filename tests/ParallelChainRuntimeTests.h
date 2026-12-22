#pragma once
// Parallel effect chains (ROADMAP 6.3) in the plugin runtime: each chain hears the rack's input, the chains are lined
// up behind the slowest and mixed by level, pan and selector. Uses TestProcessor (PluginRuntimeTests.cpp): an effect
// multiplies its input by its gain and, with a latency, delays it by that many samples.
static void parallelChainRuntimeChecks() {
    using R = alien::PluginRuntime;
    constexpr int n = 32;
    // A track rack: effects[i] has gain gains[i], is in chains[i]; `chains` chains (0 = serial); returns the runtime ready.
    const auto make = [](std::initializer_list<float> gains, std::initializer_list<int> chainOf, int chains, std::initializer_list<int> latencies = {}) {
        auto rt = std::make_unique<R>();
        auto& rack = rt->racks[0];
        int i = 0;
        auto g = gains.begin(); auto c = chainOf.begin(); auto l = latencies.begin();
        for (; g != gains.end(); ++g, ++c, ++i) {
            const int latency = latencies.size() ? *(l++) : 0;
            rack.effects[static_cast<std::size_t>(i)].processor = std::make_unique<TestProcessor>(false, *g, latency);
            rack.effectChain[static_cast<std::size_t>(i)] = static_cast<std::uint8_t>(*c);
        }
        rack.effectCount = i;
        rack.parallel.chains = chains;
        return rt;
    };
    const auto run = [](R& rt, float input, bool impulse = false) {
        rt.begin(n, 120, true, 0);
        for (int c = 0; c < 2; ++c) for (int i = 0; i < n; ++i) rt.tracks[0].setSample(c, i, impulse ? (i == 0 ? input : 0.0f) : input);
        const auto before = allocations;
        rt.effectsAndAlign(n);
        require(allocations == before, "parallel chains allocate nothing in the callback");
    };
    const auto at = [](R& rt, int i, int ch = 0) { return rt.tracks[0].getSample(ch, i); };

    // Serial rack: unchanged. One effect at 0.5 on 0.5 gives 0.25.
    {
        auto rt = make({0.5f}, {0}, 0); rt->prepare(48000);
        run(*rt, 0.5f);
        require(std::abs(at(*rt, 5) - 0.25f) < 1e-6f, "a serial rack plays as before");
    }
    // Dry chain plus a 0.5 chain: 0.5 + 0.25.
    {
        auto rt = make({0.5f}, {1}, 2); rt->prepare(48000);
        run(*rt, 0.5f);
        require(std::abs(at(*rt, 5) - 0.75f) < 1e-6f && std::abs(at(*rt, 5, 1) - 0.75f) < 1e-6f, "a dry chain and an effect chain sum");
        // Chain 1 holds two effects in series (0.5 then 0.5).
        auto two = make({0.5f, 0.5f}, {1, 1}, 2); two->prepare(48000);
        run(*two, 0.5f);
        require(std::abs(at(*two, 5) - 0.625f) < 1e-6f, "the effects of one chain run one after the other");
        // Effects of two chains do not feed each other: 0.5 * 0.5 (chain 0) + 0.5 * 0.5 (chain 1).
        auto split = make({0.5f, 0.5f}, {0, 1}, 2); split->prepare(48000);
        run(*split, 0.5f);
        require(std::abs(at(*split, 5) - 0.5f) < 1e-6f, "each chain hears the rack's input, not the other chain's output");
    }
    // Level, mute and pan.
    {
        auto rt = make({0.5f}, {1}, 2); rt->prepare(48000);
        rt->racks[0].parallel.mix[0].gain = 2.0f;
        run(*rt, 0.5f);
        require(std::abs(at(*rt, 5) - 1.25f) < 1e-6f, "a chain's level scales it");
        auto muted = make({0.5f}, {1}, 2); muted->prepare(48000);
        muted->racks[0].parallel.mix[0].mute = true;
        run(*muted, 0.5f);
        require(std::abs(at(*muted, 5) - 0.25f) < 1e-6f, "a muted chain is silent");
        auto panned = make({0.5f}, {1}, 2); panned->prepare(48000);
        panned->racks[0].parallel.mix[1].pan = 1.0f;   // the effect chain hard right
        run(*panned, 0.5f);
        require(std::abs(at(*panned, 5, 0) - 0.5f) < 1e-6f && std::abs(at(*panned, 5, 1) - 0.75f) < 1e-6f, "pan sends a chain to one side, with unity in the centre");
    }
    // Selector: 0 = chain 1 alone, 1 = chain 2 alone, 0.5 = both at half.
    {
        const auto selected = [&](float position) {
            auto rt = make({0.5f}, {1}, 2); rt->prepare(48000);
            rt->racks[0].parallel.selectorOn = true; rt->racks[0].parallel.selector = position;
            run(*rt, 0.5f);
            return at(*rt, 5);
        };
        require(std::abs(selected(0.0f) - 0.5f) < 1e-6f && std::abs(selected(1.0f) - 0.25f) < 1e-6f && std::abs(selected(0.5f) - 0.375f) < 1e-6f,
                "the selector crossfades between the chains");
    }
    // A level change ramps across the block rather than jumping.
    {
        auto rt = make({0.5f}, {1}, 2); rt->prepare(48000);
        run(*rt, 0.5f);
        rt->racks[0].parallel.mix[0].mute = true;
        run(*rt, 0.5f);
        require(std::abs(at(*rt, 0) - 0.75f) < 1e-6f && at(*rt, n - 1) > 0.25f && at(*rt, n - 1) < 0.28f && at(*rt, 10) > at(*rt, 20), "muting a chain fades it out over the block");
    }
    // Latency: the dry chain waits for the 4-sample effect chain, so an impulse arrives once, at sample 4, from both.
    {
        auto rt = make({0.5f}, {1}, 2, {4}); rt->prepare(48000);
        require(rt->reportedLatency(0) == 4 && rt->rackLatency(rt->racks[0]) == 4, "the rack's latency is the slowest chain's");
        require(rt->alignmentCapacity(R::parallelAlignment) >= 4, "the chains' alignment lines are sized to it");
        run(*rt, 1.0f, true);
        require(std::abs(at(*rt, 4) - 1.5f) < 1e-6f && std::abs(at(*rt, 0)) < 1e-6f && std::abs(at(*rt, 3)) < 1e-6f && std::abs(at(*rt, 5)) < 1e-6f,
                "the dry chain is delayed to meet the effect chain");
        // Two chains with different delays (4 and 9 samples) meet at 9.
        auto both = make({0.5f, 1.0f}, {0, 1}, 2, {4, 9}); both->prepare(48000);
        require(both->reportedLatency(0) == 9, "the slower of two latent chains sets the latency");
        run(*both, 1.0f, true);
        require(std::abs(at(*both, 9) - 1.5f) < 1e-6f && std::abs(at(*both, 4)) < 1e-6f, "two latent chains meet at the slower one");
        // A serial rack with the same two effects adds their latencies.
        auto serial = make({0.5f, 1.0f}, {0, 0}, 0, {4, 9}); serial->prepare(48000);
        require(serial->reportedLatency(0) == 13, "a serial rack still adds its effects' latencies");
    }
    // A chain whose effect is bypassed adds no delay and no change.
    {
        auto rt = make({0.5f}, {1}, 2, {4}); rt->racks[0].effects[0].bypass = true; rt->prepare(48000);
        run(*rt, 1.0f, true);
        require(rt->reportedLatency(0) == 0 && std::abs(at(*rt, 0) - 2.0f) < 1e-6f, "a bypassed effect leaves its chain as dry");
    }
    // PARITY-37: a mid/side rack hears the mid in chain 0 and the side in chain 1, and passes back to the original.
    {
        const auto feed = [&](R& rt, float left, float right) {
            rt.begin(n, 120, true, 0);
            for (int i = 0; i < n; ++i) { rt.tracks[0].setSample(0, i, left); rt.tracks[0].setSample(1, i, right); }
            const auto before = allocations;
            rt.effectsAndAlign(n);
            require(allocations == before, "a mid/side split allocates nothing in the callback");
        };
        auto pass = make({}, {}, 2); pass->racks[0].parallel.midSide = true; pass->prepare(48000);
        feed(*pass, 0.8f, 0.2f);
        require(std::abs(at(*pass, 5, 0) - 0.8f) < 1e-6f && std::abs(at(*pass, 5, 1) - 0.2f) < 1e-6f, "a mid/side split with no effects is transparent");
        // Gain 0 on the side chain keeps only the mid: both channels read (0.8 + 0.2) / 2.
        auto mid = make({0.0f}, {1}, 2); mid->racks[0].parallel.midSide = true; mid->prepare(48000);
        feed(*mid, 0.8f, 0.2f);
        require(std::abs(at(*mid, 5, 0) - 0.5f) < 1e-6f && std::abs(at(*mid, 5, 1) - 0.5f) < 1e-6f, "silencing the side chain leaves the mid");
        // Gain 0 on the mid chain keeps only the side: (0.3, -0.3).
        auto side = make({0.0f}, {0}, 2); side->racks[0].parallel.midSide = true; side->prepare(48000);
        feed(*side, 0.8f, 0.2f);
        require(std::abs(at(*side, 5, 0) - 0.3f) < 1e-6f && std::abs(at(*side, 5, 1) + 0.3f) < 1e-6f, "silencing the mid chain leaves the side");
        // A latent effect on the side chain delays the mid to meet it.
        auto late = make({1.0f}, {1}, 2, {4}); late->racks[0].parallel.midSide = true; late->prepare(48000);
        require(late->reportedLatency(0) == 4, "a mid/side rack's latency is the slower chain's");
    }
    // PARITY-37: a frequency split sends the lows to chain 0 and the highs to the last chain (DC is all low band).
    {
        const auto dc = [&](R& rt) {
            float last = 0.0f;
            for (int block = 0; block < 120; ++block) {
                rt.begin(n, 120, true, 0);
                for (int c = 0; c < 2; ++c) for (int i = 0; i < n; ++i) rt.tracks[0].setSample(c, i, 0.5f);
                const auto before = allocations;
                rt.effectsAndAlign(n);
                require(allocations == before, "a frequency split allocates nothing in the callback");
                last = rt.tracks[0].getSample(0, n - 1);
            }
            return last;
        };
        auto both = make({}, {}, 2); both->racks[0].parallel.freqSplit = true; both->prepare(48000);
        require(std::abs(dc(*both) - 0.5f) < 2e-3f, "a frequency split with no effects keeps the low band's level");
        auto lowMuted = make({}, {}, 2); lowMuted->racks[0].parallel.freqSplit = true; lowMuted->racks[0].parallel.mix[0].mute = true; lowMuted->prepare(48000);
        require(std::abs(dc(*lowMuted)) < 2e-3f, "muting the low chain removes the low band");
        auto highMuted = make({}, {}, 3); highMuted->racks[0].parallel.freqSplit = true; highMuted->racks[0].parallel.mix[2].mute = true; highMuted->prepare(48000);
        require(std::abs(dc(*highMuted) - 0.5f) < 2e-3f, "muting the high chain leaves the low band");
    }
    // PARITY-37: the Patcher. FX gains are 0.5 unless noted; a graph is wired with Graph::serial/connect.
    {
        using G = alien::patcher::Graph;
        constexpr int in = alien::patcher::inputNode, out = alien::patcher::outputNode;
        auto serial = make({0.5f, 0.5f}, {0, 0}, 0); serial->racks[0].parallel.patch = G::serial(2); serial->prepare(48000);
        run(*serial, 0.5f);
        require(std::abs(at(*serial, 5) - 0.125f) < 1e-6f, "a serial Patcher plays like a serial rack");
        auto two = make({0.5f, 1.0f}, {0, 0}, 0);
        { G g; g.on = true; g.connect(in, 0, 1.0f, 2); g.connect(in, 1, 1.0f, 2); g.connect(0, out, 1.0f, 2); g.connect(1, out, 1.0f, 2); two->racks[0].parallel.patch = g; }
        two->prepare(48000);
        run(*two, 0.5f);
        require(std::abs(at(*two, 5) - 0.75f) < 1e-6f && std::abs(at(*two, 5, 1) - 0.75f) < 1e-6f, "two paths from the input sum at the output");
        auto tap = make({0.5f, 0.5f}, {0, 0}, 0);
        { G g = G::serial(2); g.connect(0, out, 1.0f, 2); tap->racks[0].parallel.patch = g; }
        tap->prepare(48000);
        run(*tap, 0.5f);
        require(std::abs(at(*tap, 5) - 0.375f) < 1e-6f, "an FX can feed the next one and the output");
        auto level = make({1.0f}, {0}, 0);
        { G g = G::serial(1); g.connect(0, out, 2.0f, 1); level->racks[0].parallel.patch = g; }
        level->prepare(48000);
        run(*level, 0.5f);
        require(std::abs(at(*level, 5) - 1.0f) < 1e-6f, "an edge's level scales what it carries");
        auto none = make({0.5f}, {0}, 0);
        { G g; g.on = true; none->racks[0].parallel.patch = g; }
        none->prepare(48000);
        run(*none, 0.5f);
        require(std::abs(at(*none, 5)) < 1e-6f, "a Patcher with nothing connected to the output is silent");
        // Latency: FX 0 (4 samples, gain 1) and FX 1 (none, gain 0.5) in parallel from the input meet at sample 4.
        auto late = make({1.0f, 0.5f}, {0, 0}, 0, {4, 0});
        { G g; g.on = true; g.connect(in, 0, 1.0f, 2); g.connect(in, 1, 1.0f, 2); g.connect(0, out, 1.0f, 2); g.connect(1, out, 1.0f, 2); late->racks[0].parallel.patch = g; }
        late->prepare(48000);
        require(late->reportedLatency(0) == 4 && late->rackLatency(late->racks[0]) == 4, "the Patcher's latency is its slowest path");
        run(*late, 1.0f, true);
        require(std::abs(at(*late, 4) - 1.5f) < 1e-6f && std::abs(at(*late, 0)) < 1e-6f && std::abs(at(*late, 3)) < 1e-6f && std::abs(at(*late, 5)) < 1e-6f, "paths of different latency are lined up before they meet");
        // A path through two latent FX (4 then 3) against a direct path from the input: the direct one waits 7.
        auto chain = make({1.0f, 1.0f}, {0, 0}, 0, {4, 3});
        { G g = G::serial(2); g.connect(in, out, 0.5f, 2); chain->racks[0].parallel.patch = g; }
        chain->prepare(48000);
        require(chain->reportedLatency(0) == 7, "latencies along a path add up");
        run(*chain, 1.0f, true);
        require(std::abs(at(*chain, 7) - 1.5f) < 1e-6f && std::abs(at(*chain, 0)) < 1e-6f, "the direct path waits for the long one");
    }
    std::puts("PASS: parallel effect chains in the runtime");
}
