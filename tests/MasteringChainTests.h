#pragma once
#include "MasteringChain.h"
#include <cmath>
// T2-03: the gentle mastering chain preset for Master FX. Its contents and settings, one Undo step,
// existing devices kept, refusals, and what the three effects do to a quiet and a hot signal.

// The effect a rack device describes, built the way the host builds it: from its identifier, then its saved state.
static std::unique_ptr<alien::stock::Effect> masteringEffect(const alien::PluginState& device) {
    juce::PluginDescription description;
    const auto xml = juce::parseXML(device.descriptionXml);
    require(xml != nullptr && description.loadFromXml(*xml) && alien::stock::isStock(description), "a chain device is a stock effect");
    auto effect = alien::stock::create(description.fileOrIdentifier);
    require(effect != nullptr, "the stock effect exists");
    juce::MemoryBlock bytes;
    require(device.stateBase64.isNotEmpty() && bytes.fromBase64Encoding(device.stateBase64), "a chain device carries its settings");
    effect->setStateInformation(bytes.getData(), static_cast<int>(bytes.getSize()));
    return effect;
}
static double masteringValue(alien::stock::Effect& effect, const char* id) {
    auto* parameter = effect.parameters.getParameter(id);
    require(parameter != nullptr, "the parameter exists");
    return alien::stock::plainValue(*parameter);
}
template <std::size_t Count>
static void masteringSettingsHold(alien::stock::Effect& effect, const std::array<alien::mastering::Setting, Count>& settings) {
    for (const auto& setting : settings) require(std::abs(masteringValue(effect, setting.id) - setting.value) < 1.0e-3, "a chain setting survives the saved state");
}
// Peak of the last tenth of a second of a 1 kHz sine of `amplitude` sent through the chain in rack order.
static float masteringChainPeak(float amplitude) {
    constexpr double rate = 48000.0; constexpr int block = 512;
    std::vector<std::unique_ptr<alien::stock::Effect>> effects;
    for (const auto& device : alien::mastering::chain()) {
        effects.push_back(masteringEffect(device));
        effects.back()->setRateAndBufferSizeDetails(rate, block);
        effects.back()->prepareToPlay(rate, block);
    }
    juce::AudioBuffer<float> buffer(2, block); juce::MidiBuffer midi;
    float peak = 0.0f; std::int64_t frame = 0;
    const std::int64_t total = static_cast<std::int64_t>(rate) * 2, tail = total - static_cast<std::int64_t>(rate / 10);
    while (frame < total) {
        for (int i = 0; i < block; ++i) {
            const auto sample = amplitude * static_cast<float>(std::sin(2.0 * 3.14159265358979323846 * 1000.0 * static_cast<double>(frame + i) / rate));
            buffer.setSample(0, i, sample); buffer.setSample(1, i, sample);
        }
        for (auto& effect : effects) effect->processBlock(buffer, midi);
        if (frame >= tail) peak = std::max(peak, buffer.getMagnitude(0, block));
        frame += block;
    }
    return peak;
}

// FINISH-02: the meter the assistant reads, on signals whose balance is known.
static std::optional<std::array<double, alien::SpectralBalance48k::count>> balanceOf(const std::function<double(std::int64_t)>& signal, int seconds = 4) {
    alien::SpectralBalance48k meter;
    for (std::int64_t i = 0; i < 48000LL * seconds; ++i) { const double x = signal(i); meter.push(x, x); }
    return meter.levels();
}
// Pink-ish noise: white noise through Paul Kellet's economy filter (about -3 dB per octave from 20 Hz to 20 kHz),
// tilted by `tilt` dB per octave with a one-pole shelf pair when asked (a darker or brighter mix).
static std::function<double(std::int64_t)> pinkNoise(std::uint32_t seed) {
    auto state = std::make_shared<std::array<double, 3>>(); auto random = std::make_shared<juce::Random>(static_cast<juce::int64>(seed));
    return [state, random](std::int64_t) {
        const double white = random->nextDouble() * 2.0 - 1.0;
        auto& b = *state;
        b[0] = 0.99765 * b[0] + white * 0.0990460; b[1] = 0.96300 * b[1] + white * 0.2965164; b[2] = 0.57000 * b[2] + white * 1.0526913;
        return 0.1 * (b[0] + b[1] + b[2] + white * 0.1848);
    };
}
static void masteringAssistantChecks() {
    namespace mastering = alien::mastering;
    using B = alien::SpectralBalance48k;
    constexpr double pi = 3.14159265358979323846;
    // A tone lands in its own band, far above the others.
    const auto tone = [&](double hz) { return [=](std::int64_t i) { return 0.5 * std::sin(2.0 * pi * hz * static_cast<double>(i) / 48000.0); }; };
    const auto bassy = balanceOf([&](std::int64_t i) { return tone(60)(i) + 0.05 * tone(1000)(i); });
    require(bassy && (*bassy)[B::low] > 15.0 && (*bassy)[B::mid] == 0.0 && (*bassy)[B::high] < -20.0, "a 60 Hz tone reads as low");
    const auto bright = balanceOf([&](std::int64_t i) { return tone(8000)(i) + 0.05 * tone(1000)(i); });
    require(bright && (*bright)[B::high] > 15.0 && (*bright)[B::low] < -20.0, "an 8 kHz tone reads as high");
    // Pink noise has equal energy per octave, so every band reads close to the mid band.
    const auto pink = balanceOf(pinkNoise(7));
    require(pink.has_value(), "pink noise is measured");
    for (int b = 0; b < B::count; ++b) require(std::abs((*pink)[static_cast<std::size_t>(b)]) < 2.0, "pink noise reads within 2 dB of balanced in every band");
    require(!balanceOf([](std::int64_t) { return 0.0; }).has_value(), "silence has no balance");

    // Suggestions: half the distance to the reference, at most 2 dB a band, in half-dB steps; gain only ever up.
    alien::MasterExportLevels levels;
    levels.integratedLufs = -20.0; levels.truePeak = 0.5;
    levels.balance = mastering::referenceBalance;
    auto s = mastering::suggest(levels);
    require(s && s->lowGain == 0 && s->lowMidGain == 0 && s->highGain == 0 && s->limiterGain == 6.0f && std::abs(s->truePeakDb + 6.02) < 0.01,
            "a mix at the reference balance gets a flat EQ, and gain from -20 toward -14 LUFS");
    levels.balance = std::array<double, B::count>{mastering::referenceBalance[0] + 10, mastering::referenceBalance[1] + 1.2, 0, mastering::referenceBalance[3] - 3};
    s = mastering::suggest(levels);
    require(s && s->lowGain == -2.0f && s->lowMidGain == -0.5f && s->highGain == 1.5f, "too much low end is cut by at most 2 dB; a dull top gets half its shortfall");
    levels.integratedLufs = -9.0;
    require(mastering::suggest(levels)->limiterGain == 0.0f, "a mix already louder than the target gets no gain");
    levels.integratedLufs = -40.0;
    require(mastering::suggest(levels)->limiterGain == mastering::maxLimiterGainDb, "a very quiet mix gets at most 12 dB");
    require(mastering::suggest(levels, -10.0)->limiterGain == 12.0f && mastering::suggest(levels, -30.0)->limiterGain == 10.0f, "the target can be another loudness");
    // Targets (T2-03): the default is the reference at -14 LUFS; others move the loudness and the balance.
    require(mastering::targets[0].lufs == mastering::defaultTargetLufs && mastering::targets[0].balance() == mastering::referenceBalance,
            "the default target is the reference balance at -14 LUFS");
    for (const auto& t : mastering::targets) {
        const auto b = t.balance();
        require(b[B::mid] == 0.0 && b[B::low] > b[B::high] && b[B::lowMid] > b[B::mid] && b[B::mid] > b[B::high] && t.lufs <= -8.0 && t.lufs >= -20.0,
                "every target falls from low to high and asks for a sensible loudness");
    }
    require(&mastering::targetAt(-3) == &mastering::targets.front() && &mastering::targetAt(99) == &mastering::targets.back(), "an index out of range picks the nearest target");
    const auto skewed = levels.balance;   // the later chain checks use it
    levels.integratedLufs = -20.0;
    levels.balance = mastering::referenceBalance;
    const auto& loud = mastering::targets[1];
    const auto& speech = mastering::targets[5];
    const auto toLoud = mastering::suggest(levels, loud), toSpeech = mastering::suggest(levels, speech);
    require(toLoud && toLoud->limiterGain == 11.0f && toLoud->lowGain == 1.0f && toSpeech && toSpeech->limiterGain == 4.0f && toSpeech->lowGain == -2.0f,
            "a target sets the gain toward its loudness and leans the EQ toward its balance");
    require(mastering::describe(*toLoud, loud).contains(loud.name) && mastering::describe(*toLoud, loud).contains("-9 LUFS"), "the summary names the target");
    levels.integratedLufs.reset();
    require(!mastering::suggest(levels).has_value() && !mastering::suggest(levels, loud).has_value(), "a silent mix gets no suggestion");
    levels.balance = skewed;

    // The suggested chain: the same three devices, carrying the suggestion's settings.
    levels.integratedLufs = -18.5;
    const auto suggestion = *mastering::suggest(levels);
    const auto devices = mastering::chain(suggestion);
    require(devices.size() == 3, "the assistant's chain is the same three devices");
    auto eq = masteringEffect(devices[0]); auto limiter = masteringEffect(devices[2]);
    using namespace alien::stock;
    require(std::abs(masteringValue(*eq, eq::lowGain) + 2.0) < 1e-3 && std::abs(masteringValue(*eq, eq::m1Gain) + 0.5) < 1e-3
            && std::abs(masteringValue(*eq, eq::highGain) - 1.5) < 1e-3 && masteringValue(*eq, eq::m2Gain) == 0.0, "the EQ carries the suggested moves");
    require(std::abs(masteringValue(*limiter, limiter::gain) - 4.5) < 1e-3 && masteringValue(*limiter, limiter::ceiling) <= -1.0 + 1e-3, "the limiter carries the gain and keeps a -1 dBFS ceiling");
    require(masteringValue(*limiter, limiter::truePeak) == 1.0, "...and holds it as true peak, as the export's meter reads it");
    masteringSettingsHold(*masteringEffect(devices[1]), mastering::compressorSettings);
    require(mastering::describe(suggestion).contains("-18.5 LUFS") && mastering::describe(suggestion).contains("+4.5 dB"), "the summary says what was heard and done");

    // Added like the preset: one Undo step, with its own name.
    auto engine = std::make_unique<ToneEngine>(); alien::ProjectController c(*engine);
    c.pushDocumentToEngine(); c.markAsNewBaseline();
    const auto before = c.document();
    require(mastering::add(c, [] {}, [] {}, suggestion).changed && c.undoLabel() == mastering::assistantUndoLabel
            && c.document().masterPlugins.effects.size() == 3, "the assistant's chain lands on Master FX as one named step");
    auto placed = masteringEffect(c.document().masterPlugins.effects[2]);
    require(std::abs(masteringValue(*placed, limiter::gain) - 4.5) < 1e-3, "with the suggested settings");
    require(c.undo() && alien::sameContent(before, c.document()), "one Undo removes it");
    // Match the reference track (T2-03): the assistant leans toward the reference's own balance and loudness.
    {
        const std::array<double, 4> reference{5.0, 1.0, 0.0, 2.0};
        const auto target = alien::mastering::referenceTarget(-9.0, reference);
        alien::MasterExportLevels mix; mix.integratedLufs = -16.0; mix.truePeak = 0.5; mix.balance = std::array<double, 4>{8.0, 1.0, 0.0, -1.0};
        const auto s = alien::mastering::suggest(mix, target);
        require(s && s->lowGain == -1.5f && s->lowMidGain == 0.0f && s->highGain == 1.5f && s->limiterGain == 7.0f,
                "a mix 3 dB heavier in the lows and 3 dB duller than the reference is leaned halfway toward it, and 7 dB louder");
        require(alien::mastering::describe(*s, target).contains("Match the reference track") && alien::mastering::describe(*s, target).contains("-9 LUFS"),
                "the status names the reference as the target");
    }
    // Running the assistant again replaces its own devices (matched by label) in one Undo step, keeping their place.
    {
        auto engine = std::make_unique<ToneEngine>(); alien::ProjectController c(*engine);
        c.pushDocumentToEngine(); c.markAsNewBaseline();
        cmd::CommandEngine commands(c);
        const auto master = [&]() -> const alien::PluginRackState& { return c.document().masterPlugins; };
        const auto add = [&](const mastering::Suggestion& s) { return mastering::add(c, [] {}, [] {}, s); };
        require(commands.execute(cmd::InsertDevice{alien::RackStage::master, 0, 0, deviceEffect("Before")}).changed, "a device before");
        require(add(suggestion).changed && master().effects.size() == 4, "the first run appends");
        require(master().effects[1].label == "Mastering EQ" && master().effects[2].label == "Mastering compressor"
                && master().effects[3].label == "Mastering limiter", "the assistant names its devices");
        require(commands.execute(cmd::InsertDevice{alien::RackStage::master, 0, 4, deviceEffect("After")}).changed, "a device after");
        const auto first = c.document();
        auto louder = suggestion; louder.limiterGain = 7.0f;
        require(mastering::hasAssistantChain(c.document()) && add(louder).changed && master().effects.size() == 5, "the second run replaces");
        require(master().effects[0].label.isEmpty() && master().effects[1].label == "Mastering EQ" && master().effects[3].label == "Mastering limiter"
                && alien::pluginDisplayName(master().effects[4]) == "After", "in the same place");
        auto replaced = masteringEffect(master().effects[3]);
        require(std::abs(masteringValue(*replaced, limiter::gain) - 7.0) < 1e-3, "with the new settings");
        require(c.undo() && alien::sameContent(first, c.document()), "one Undo brings the first chain back");

        // A device the user renamed is theirs and stays. A full rack still has room when the old chain goes.
        require(commands.execute(cmd::SetDeviceLabel{alien::RackStage::master, 0, 1, "My EQ"}).changed, "renamed");
        require(add(louder).changed && master().effects.size() == 6 && master().effects[1].label == "My EQ", "a renamed device is kept");
        while (static_cast<int>(master().effects.size()) < alien::device_edit::maxEffects)
            require(commands.execute(cmd::InsertDevice{alien::RackStage::master, 0, static_cast<int>(master().effects.size()), deviceEffect("Fill")}).changed, "filling");
        require(!mastering::refusal(c.document()).isEmpty() && mastering::assistantRefusal(c.document()).isEmpty(), "replacing needs no free slot");
        require(add(suggestion).changed && static_cast<int>(master().effects.size()) == alien::device_edit::maxEffects, "replaced in a full rack");
    }
    // Strength: how far the EQ and the limiter move toward the target.
    {
        alien::MasterExportLevels mix; mix.integratedLufs = -22.0; mix.truePeak = 0.5;
        auto b = mastering::referenceBalance; b[B::low] += 10.0; b[B::high] -= 3.0; mix.balance = b;
        const auto& target = mastering::targets[0];
        const auto light = mastering::suggest(mix, target, mastering::strengths[0]);
        const auto normal = mastering::suggest(mix, target, mastering::strengths[mastering::defaultStrength]);
        const auto strong = mastering::suggest(mix, target, mastering::strengths[2]);
        require(light && light->lowGain == -1.0f && light->highGain == 1.0f && light->limiterGain == 4.0f, "light: a quarter, at most 1 dB, half the loudness gap");
        require(normal && normal->lowGain == -2.0f && normal->highGain == 1.5f && normal->limiterGain == 8.0f, "normal is the behaviour from before");
        require(strong && strong->lowGain == -3.0f && strong->highGain == 2.5f && strong->limiterGain == 8.0f, "strong: three quarters, at most 3 dB");
    }
    // Character: the compressor's settings; Gentle is the one from before.
    for (const auto& character : mastering::chainPresets) {
        auto comp = masteringEffect(mastering::chain(suggestion, character)[1]);
        masteringSettingsHold(*comp, std::array<mastering::Setting, 3>{{{comp::ratio, character.ratio}, {comp::attack, character.attackMs}, {comp::release, character.releaseMs}}});
    }
    masteringSettingsHold(*masteringEffect(mastering::chain(suggestion, mastering::chainPresets[0])[1]), mastering::compressorSettings);
    std::cout << "PASS: mastering assistant" << std::endl;
}

static void masteringChainChecks() {
    masteringAssistantChecks();
    using alien::RackStage;
    namespace mastering = alien::mastering;
    const auto names = [](const alien::PluginRackState& rack) {
        juce::StringArray list; for (const auto& effect : rack.effects) list.add(alien::pluginDisplayName(effect));
        return list.joinIntoString(",");
    };
    const juce::String chainNames = "Alien EQ,Alien Compressor,Alien Limiter";

    // Contents: EQ, compressor, limiter, in that order, enabled, unkeyed, each with its own identity.
    const auto chain = mastering::chain();
    require(static_cast<int>(chain.size()) == mastering::devices && mastering::devices == 3, "the chain is three devices");
    alien::PluginRackState asRack; asRack.effects = chain;
    require(names(asRack) == chainNames && asRack.valid(), "EQ, then compressor, then limiter");
    for (const auto& device : chain) require(device.valid() && !device.bypass && device.sidechain == -1 && device.instanceId != 0, "each device is enabled and unkeyed");
    require(chain[0].instanceId != chain[1].instanceId && chain[1].instanceId != chain[2].instanceId && chain[0].instanceId != chain[2].instanceId, "identities differ");
    require(mastering::chain()[0].instanceId != chain[0].instanceId, "a second chain is new devices");

    for (const auto& preset : mastering::chainPresets) {
        auto variant = mastering::chain(preset);
        auto eq = masteringEffect(variant[0]);
        auto comp = masteringEffect(variant[1]);
        auto limiter = masteringEffect(variant[2]);
        masteringSettingsHold(*eq, std::array<mastering::Setting, 2>{{
            {alien::stock::eq::m1Gain, preset.lowMidGain}, {alien::stock::eq::highGain, preset.highGain}}});
        masteringSettingsHold(*comp, std::array<mastering::Setting, 3>{{
            {alien::stock::comp::ratio, preset.ratio}, {alien::stock::comp::attack, preset.attackMs},
            {alien::stock::comp::release, preset.releaseMs}}});
        masteringSettingsHold(*limiter, mastering::limiterSettings);
    }

    // Settings: what the constants say is what the saved state restores, and they are conservative.
    {
        auto eq = masteringEffect(chain[0]); auto compressor = masteringEffect(chain[1]); auto limiter = masteringEffect(chain[2]);
        masteringSettingsHold(*eq, mastering::eqSettings); masteringSettingsHold(*compressor, mastering::compressorSettings); masteringSettingsHold(*limiter, mastering::limiterSettings);
        using namespace alien::stock;
        for (const auto* gain : {eq::lowGain, eq::m1Gain, eq::m2Gain, eq::highGain, eq::output}) require(std::abs(masteringValue(*eq, gain)) <= 1.0 + 1.0e-3, "no EQ band moves more than 1 dB");
        require(masteringValue(*eq, eq::lowGain) == 0.0 && masteringValue(*eq, eq::m2Gain) == 0.0 && masteringValue(*eq, eq::m1Gain) < 0.0 && masteringValue(*eq, eq::highGain) > 0.0, "a low-mid trim and a little air; the rest is flat");
        require(masteringValue(*compressor, comp::ratio) <= 2.0 && masteringValue(*compressor, comp::makeup) == 0.0 && masteringValue(*compressor, comp::attack) >= 20.0 && masteringValue(*compressor, comp::mix) == 1.0, "low ratio, slow attack, no make-up gain");
        require(masteringValue(*limiter, limiter::gain) == 0.0 && masteringValue(*limiter, limiter::ceiling) <= -1.0 + 1.0e-3, "the limiter adds no gain and holds a -1 dBFS ceiling");
        require(masteringValue(*limiter, limiter::truePeak) == 1.0, "the preset limiter holds true peak");
    }

    // What it does to audio: a quiet signal passes almost untouched; a hot one stays under the ceiling.
    {
        const float quiet = masteringChainPeak(0.1f), hot = masteringChainPeak(2.0f);
        const double quietChangeDb = 20.0 * std::log10(static_cast<double>(quiet) / 0.1);
        require(std::abs(quietChangeDb) < 1.0, "a -20 dBFS tone changes by less than 1 dB");
        require(hot > 0.5f && hot <= std::pow(10.0f, -1.0f / 20.0f) + 1.0e-3f, "a +6 dBFS tone stays at or under -1 dBFS");
    }

    auto engine = std::make_unique<ToneEngine>(); alien::ProjectController c(*engine);
    c.pushDocumentToEngine();
    c.markAsNewBaseline();
    const auto master = [&]() -> const alien::PluginRackState& { return c.document().masterPlugins; };
    int captures = 0, rebuilds = 0;
    const auto add = [&] { return mastering::add(c, [&] { ++captures; }, [&] { ++rebuilds; }); };

    // An empty master: one Undo step, named, that Undo removes whole and Redo restores.
    const auto empty = c.document();
    const auto added = add();
    require(added.ok && added.changed && names(master()) == chainNames && captures == 1 && rebuilds == 1, "the chain lands on an empty master");
    require(c.undoLabel() == mastering::undoLabel && alien::toProjectData(c.document()).valid(), "one named step, and the project saves");
    masteringSettingsHold(*masteringEffect(master().effects[1]), mastering::compressorSettings);
    const auto withChain = c.document();
    require(c.undo() && alien::sameContent(empty, c.document()) && !c.canUndo(), "one Undo removes all three");
    require(c.redo() && alien::sameContent(withChain, c.document()), "Redo restores all three");
    require(c.undo(), "back to empty");

    // Preview of the same commands matches what the batch does, and changes nothing.
    {
        const auto list = mastering::commands(c.document());
        cmd::CommandEngine commands(c);
        const auto preview = commands.preview(list);
        require(preview.ok && preview.changed && preview.changes.size() == 3 && preview.changes[2].contains("Alien Limiter") && preview.changes[2].contains("FX slot 3"), "Preview names each insert");
        require(alien::sameContent(empty, c.document()) && !c.canUndo(), "Preview leaves the project alone");
        require(commands.batch(list, mastering::undoLabel).changed && alien::sameContent(preview.after, c.document()) && c.undo(), "the batch matches Preview");
    }

    // Existing devices keep their slots, identities and state; the chain goes after them. The rack's limit minus three, plus three, fills it.
    cmd::CommandEngine commands(c);
    const int existing = alien::device_edit::maxEffects - 3;
    juce::String mine;
    for (int i = 0; i < existing; ++i) mine += "Mine " + juce::String(i + 1) + ",";
    for (int i = 0; i < existing; ++i) require(commands.execute(cmd::InsertDevice{RackStage::master, 0, i, deviceEffect("Mine " + juce::String(i + 1))}).changed, "existing master effects");
    require(commands.execute(cmd::SetDeviceBypass{RackStage::master, 0, 1, true}).changed, "one of them bypassed");
    const auto five = c.document();
    require(add().changed && names(master()) == mine + chainNames, "the chain follows what was there");
    for (std::size_t i = 0; i < static_cast<std::size_t>(existing); ++i) require(master().effects[i] == five.masterPlugins.effects[i], "an existing device is untouched");
    require(static_cast<int>(master().effects.size()) == alien::device_edit::maxEffects && alien::toProjectData(c.document()).valid(), "a full master rack saves");

    // Not enough room refuses before anything is captured, and leaves the project and its history alone.
    const auto expectRefusal = [&](const char* fragment) {
        const auto before = c.document(); const auto history = historyOf(c);
        const int capturesBefore = captures, rebuildsBefore = rebuilds;
        const auto result = add();
        require(!result.ok && !result.changed && result.error.contains("three free Master FX slots") && result.error.contains(fragment), "too few free slots refuse");
        require(alien::sameContent(before, c.document()) && historyOf(c) == history && captures == capturesBefore && rebuilds == rebuildsBefore, "a refusal changes nothing");
    };
    expectRefusal("none is");
    require(c.undo() && alien::sameContent(five, c.document()), "one Undo takes the chain off again, leaving the five");
    require(commands.execute(cmd::InsertDevice{RackStage::master, 0, existing, deviceEffect("Mine extra 1")}).changed, "six in the rack");
    expectRefusal("only two are");
    require(commands.execute(cmd::InsertDevice{RackStage::master, 0, existing + 1, deviceEffect("Mine extra 2")}).changed, "seven in the rack");
    expectRefusal("only one is");
    require(mastering::refusal(empty).isEmpty() && mastering::refusal(five).isEmpty(), "three free slots are enough");

    // Only the master rack changes.
    require(c.undo() && c.undo() && add().changed, "chain after five again");
    {
        auto expected = five; expected.masterPlugins = master();
        require(alien::sameContent(expected, c.document()), "nothing but Master FX changed");
    }
    require(c.undo(), "chain off");

    // A busy project, recording and count-in all refuse, before any capture.
    c.setExternalBusy(true);
    {
        const auto before = c.document(); const int capturesBefore = captures;
        const auto busy = add();
        require(!busy.ok && busy.error.contains("busy") && alien::sameContent(before, c.document()) && captures == capturesBefore, "a busy project refuses");
    }
    c.setExternalBusy(false);
    for (const auto phase : {alien::RecordControls::countIn, alien::RecordControls::recording}) {
        engine->recording.phase.store(phase);
        const auto before = c.document(); const auto history = historyOf(c); const int capturesBefore = captures;
        const auto during = add();
        require(!during.ok && during.error.contains("Stop recording") && alien::sameContent(before, c.document()) && historyOf(c) == history && captures == capturesBefore, "recording and count-in refuse");
        engine->recording.phase.store(alien::RecordControls::idle);
    }
    require(add().changed && c.undoLabel() == mastering::undoLabel, "and it works again afterwards");
    require(!alien::mastering::add(c).ok, "the plain form refuses a full rack too");
    {
        auto freshEngine = std::make_unique<ToneEngine>(); alien::ProjectController fresh(*freshEngine);
        fresh.pushDocumentToEngine(); fresh.markAsNewBaseline();
        const int chains = alien::device_edit::maxEffects / 3;   // each chain is three FX
        juce::String expected;
        for (int i = 0; i < chains; ++i) {
            require(mastering::add(fresh).changed, "another chain fits after the first");
            expected += (i == 0 ? "" : ",") + chainNames;
        }
        require(names(fresh.document().masterPlugins) == expected, "the chains follow one another");
        require(!mastering::add(fresh).ok, "one more does not fit");
        for (int i = 0; i < chains; ++i) require(fresh.undo(), "each chain is its own Undo step");
        require(!fresh.canUndo(), "and nothing else was recorded");
    }
    std::cout << "PASS: mastering chain\n";
}
