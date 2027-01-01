// INST-08: factory presets for the stock effects. No audio device or window on screen is needed. A pass here says the
// presets load, undo, save and stay within level; it says nothing about how any of them sounds.
#include "CommandEngine.h"
#include "PluginPanel.h"
#include "presets/StockPresetList.h"
#include "TestInstrument.h"
#include "UserScript.h"
#include "presets/FactoryPresetCommand.h"
#include <cmath>
#include <cstdlib>
#include <iostream>
#include <set>

namespace cmd = alien::command;
namespace up = alien::user_presets;
namespace sp = alien::stock_presets;
using alien::RackStage;

static void require(bool condition, const juce::String& message) {
    if (!condition) { std::cerr << "FAILED: " << message << '\n'; std::exit(1); }
}

static std::vector<const sp::Preset*> everyPreset() {
    std::vector<const sp::Preset*> all;
    for (const auto& info : alien::stock::catalog)
        for (const auto* preset : sp::forEffect(info.id)) all.push_back(preset);
    for (const auto& info : alien::stock::instrumentCatalog)
        for (const auto* preset : sp::forEffect(info.id)) all.push_back(preset);
    return all;
}

static juce::String encodedState(juce::AudioProcessor& effect) {
    juce::MemoryBlock bytes;
    effect.getStateInformation(bytes);
    return bytes.toBase64Encoding();
}

static void load(juce::AudioProcessor& effect, const juce::String& state) {
    juce::MemoryBlock bytes;
    require(bytes.fromBase64Encoding(state), "state is base64");
    effect.setStateInformation(bytes.getData(), static_cast<int>(bytes.getSize()));
}

static alien::PluginState device(int catalogIndex, const juce::String& state = {}) {
    const auto& info = alien::stock::catalog[static_cast<std::size_t>(catalogIndex)];
    return {alien::stock::describe(info).createXml()->toString(), state};
}

static double plain(alien::stock::Effect& effect, const char* id) {
    auto* parameter = effect.parameters.getParameter(id);
    require(parameter != nullptr, juce::String("parameter ") + id);
    return alien::stock::plainValue(*parameter);
}

static void move(alien::stock::Effect& effect, const char* id, float value) {
    auto* parameter = effect.parameters.getParameter(id);
    require(parameter != nullptr, juce::String("parameter ") + id);
    parameter->setValueNotifyingHost(parameter->convertTo0to1(value));
}

static void tableChecks() {
    std::set<juce::String> keys;
    for (const auto* preset : everyPreset()) {
        const auto key = juce::String(preset->effect) + "/" + preset->id;
        require(keys.insert(key).second, key + ": ids are unique within an effect");
        auto effect = sp::makeDevice(preset->effect);
        require(effect != nullptr, key + ": names a real effect");
        std::set<juce::String> set;
        for (const auto& value : preset->values) {
            auto* parameter = effect->parameters.getParameter(value.parameter);
            require(parameter != nullptr && parameter->isAutomatable(), key + ": sets the real sound parameter " + value.parameter);
            require(set.insert(value.parameter).second, key + ": sets a parameter once");
            const auto range = parameter->getNormalisableRange();
            require(value.value >= range.start && value.value <= range.end, key + ": " + value.parameter + " is inside its range");
        }
    }
    for (const char* effect : {"eq", "compressor", "reverb", "delay"})
        require(sp::forEffect(effect).size() == 4, juce::String(effect) + " has its four presets");
    // Every approved name and tooltip is in the catalogue, including those whose tables come later.
    int wordings = 0;
    for (int i = static_cast<int>(alien::locale::Id::fxpEqLowCutAir); i < static_cast<int>(alien::locale::Id::synNameLeadSaw); ++i, ++wordings) {
        const auto id = static_cast<alien::locale::Id>(i);
        const auto* en = alien::locale::english(id);
        const auto* es = alien::locale::spanish(id);
        require(en != nullptr && en[0] != 0 && es != nullptr && es[0] != 0, "preset wording " + juce::String(i) + " has both languages");
    }
    require(wordings == 82 * 2, "82 names and 82 tooltips, got " + juce::String(wordings));
}

static void applyChecks() {
    for (const auto* preset : everyPreset()) {
        const auto key = juce::String(preset->effect) + "/" + preset->id;
        auto live = sp::makeDevice(preset->effect);
        for (auto* p : live->getParameters()) p->setValueNotifyingHost(1.0f);   // every knob moved away
        const alien::PluginState before{alien::stock::describe(live->effectInfo()).createXml()->toString(), encodedState(*live)};
        juce::String state;
        require(sp::prepare(before, *preset, false, state).isEmpty(), key + ": prepares");
        require(encodedState(*live) == before.stateBase64, key + ": the playing effect is not touched");
        auto loaded = sp::makeDevice(preset->effect);
        load(*loaded, state);
        require(sp::matches(*loaded, *preset, false), key + ": loads its values and the defaults");
        for (const auto& value : preset->values)
            require(std::abs(plain(*loaded, value.parameter) - value.value) < 0.001 * juce::jmax(1.0f, std::abs(value.value)),
                    key + ": " + value.parameter + " holds its value");
    }
    // An unlisted sound parameter goes back to its default.
    auto eq = alien::stock::create("eq");
    move(*eq, "output", 6.0f);
    juce::String state;
    require(sp::prepare(device(0, encodedState(*eq)), *sp::forEffect("eq")[2], false, state).isEmpty(), "less mud prepares");
    load(*eq, state);
    require(std::abs(plain(*eq, "output")) < 0.001 && std::abs(plain(*eq, "m1Gain") + 4.0) < 0.001, "unlisted output is back at 0 dB");
    require(sp::prepare(device(1), *sp::forEffect("eq")[0], false, state).isNotEmpty() && state.isEmpty(),
            "a preset for another effect refuses");

    // Data that is not a parameter survives: a learned noise profile.
    auto denoise = alien::stock::create("denoise");
    auto xml = juce::parseXML(juce::String("<ALIEN_DENOISE noiseRate=\"48000\"/>"));
    juce::MemoryBlock profile(2 * alien::dsp::LiveDenoiser::bins * sizeof(float), true);
    auto* floats = static_cast<float*>(profile.getData());
    for (std::size_t i = 0; i < profile.getSize() / sizeof(float); ++i) floats[i] = 0.25f;
    xml->setAttribute("noiseProfile", profile.toBase64Encoding());
    juce::MemoryBlock bytes;
    juce::AudioProcessor::copyXmlToBinary(*xml, bytes);
    static constexpr sp::Value louder[]{{"amount", 0.8f}};
    const sp::Preset custom{"denoise", "test", alien::locale::Id::fxpEqWarmLows, alien::locale::Id::fxpEqWarmLowsTip, louder};
    require(sp::prepare(device(34, bytes.toBase64Encoding()), custom, false, state).isEmpty(), "denoise prepares");
    load(*denoise, state);
    require(static_cast<alien::stock::DenoiseEffect&>(*denoise).denoiser().hasProfile()
                && std::abs(plain(*denoise, "amount") - 0.8) < 0.001,
            "the noise profile is kept beside the new values");
}

static void returnTrackChecks() {
    for (const auto* preset : everyPreset()) {
        const auto key = juce::String(preset->effect) + "/" + preset->id;
        juce::String state;
        auto fresh = sp::makeDevice(preset->effect);
        const alien::PluginState before{alien::stock::describe(fresh->effectInfo()).createXml()->toString(), {}};
        require(sp::prepare(before, *preset, true, state).isEmpty(), key + ": prepares on a return");
        load(*fresh, state);
        require(sp::matches(*fresh, *preset, true), key + ": the tick knows the return mix");
        if (sp::usesReturnMix(preset->effect))
            require(std::abs(plain(*fresh, "mix") - 0.2) < 0.001, key + ": loads at 20% mix on a return track");
        else
            for (const auto& value : preset->values)
                require(juce::String(value.parameter) != "mix" || std::abs(plain(*fresh, "mix") - value.value) < 0.001,
                        key + ": keeps its own mix");
    }
    for (const char* effect : {"reverb", "delay", "echo", "graindelay"}) require(sp::usesReturnMix(effect), effect);
    require(!sp::usesReturnMix("eq") && !sp::usesReturnMix("compressor") && !sp::usesReturnMix("chorus"), "other effects keep their mix");
}

static void audioChecks() {
    constexpr int block = 512, rate = 48000, blocks = 2 * rate / block;
    for (const auto* preset : everyPreset())
        for (const bool onReturn : {false, true}) {
            const auto key = juce::String(preset->effect) + "/" + preset->id;
            auto effect = sp::makeDevice(preset->effect);
            juce::String state;
            require(sp::prepare({alien::stock::describe(effect->effectInfo()).createXml()->toString(), {}}, *preset, onReturn, state).isEmpty(),
                    key + ": prepares");
            load(*effect, state);
            effect->setRateAndBufferSizeDetails(rate, block);
            effect->prepareToPlay(rate, block);
            juce::Random random(1);
            juce::AudioBuffer<float> buffer(effect->getTotalNumInputChannels() > 2 ? 4 : 2, block);
            juce::MidiBuffer midi;
            // An instrument is heard through a chord held for the whole run.
            if (dynamic_cast<alien::stock::Instrument*>(effect.get()) != nullptr)
                for (const int note : {60, 64, 67}) midi.addEvent(juce::MidiMessage::noteOn(1, note, 0.8f), 0);
            float peak = 0.0f;
            double energy = 0.0;
            for (int b = 0; b < blocks; ++b) {
                buffer.clear();
                for (int i = 0; i < block; ++i) {
                    const auto t = static_cast<double>(b * block + i) / rate;
                    const float sample = static_cast<float>(0.35 * std::sin(2.0 * juce::MathConstants<double>::pi * 220.0 * t))
                        + 0.15f * (random.nextFloat() * 2.0f - 1.0f);
                    buffer.setSample(0, i, sample); buffer.setSample(1, i, sample);
                }
                effect->processBlock(buffer, midi);
                midi.clear();
                for (int c = 0; c < 2; ++c)
                    for (int i = 0; i < block; ++i) {
                        const float out = buffer.getSample(c, i);
                        require(std::isfinite(out), key + ": no NaN");
                        peak = std::max(peak, std::abs(out));
                        energy += static_cast<double>(out) * out;
                    }
            }
            const double rms = std::sqrt(energy / (2.0 * blocks * block));
            require(rms > 0.02, key + ": not silent, RMS " + juce::String(rms));
            require(peak < 2.0f, key + ": within +6 dBFS, peak " + juce::String(peak));
        }
}

struct HistoryView {
    bool undo, redo;
    juce::String undoLabel;
    bool operator==(const HistoryView&) const = default;
};
static HistoryView history(const alien::ProjectController& c) { return {c.canUndo(), c.canRedo(), c.undoLabel()}; }

static void commandChecks() {
    auto engine = std::make_unique<ToneEngine>();
    alien::ProjectController c(*engine);
    cmd::CommandEngine commands(c);
    auto compressor = alien::stock::create("compressor");
    move(*compressor, "threshold", -40.0f);
    const auto original = device(1, encodedState(*compressor));
    for (const auto stage : {RackStage::track, RackStage::returnTrack, RackStage::master}) {
        const auto inserted = commands.execute(cmd::InsertDevice{stage, 0, 0, device(1, original.stateBase64)});   // one identity per rack
        require(inserted.ok, "compressor in the rack " + juce::String(static_cast<int>(stage)) + ": " + inserted.error);
    }
    c.markAsNewBaseline();
    for (const auto stage : {RackStage::track, RackStage::returnTrack, RackStage::master}) {
        const auto target = alien::preset_edit::capture(c.document(), stage, 0, 0);
        require(alien::preset_edit::targetRefusal(c.document(), target).isEmpty(), "a stock effect takes a factory preset");
        require(alien::preset_edit::fileTargetRefusal(c.document(), target).contains("Only VST3"), "but no preset files");
        alien::preset_edit::Prepared edit{target, alien::preset_edit::deviceAt(c.document(), target), {}};
        require(sp::prepare(edit.before, *sp::forEffect("compressor")[1], stage == RackStage::returnTrack, edit.state).isEmpty(), "prepares");
        const auto before = c.document();
        int captured = 0, rebuilt = 0;
        require(cmd::installPluginPreset(c, edit, [&] { ++captured; }, [&] { ++rebuilt; }).changed && captured == 1 && rebuilt == 1,
                "loading installs once");
        require(c.undoLabel() == "Load plugin preset"
                    && alien::preset_edit::deviceAt(c.document(), target).stateBase64 == edit.state, "as one named step");
        const auto after = c.document();
        require(c.undo() && alien::sameContent(before, c.document()), "one Undo restores the previous sound exactly");
        require(c.redo() && alien::sameContent(after, c.document()), "and Redo loads it again");
    }

    // Save and reopen keeps the result.
    const auto target = alien::preset_edit::capture(c.document(), RackStage::track, 0, 0);
    const auto loadedState = alien::preset_edit::deviceAt(c.document(), target).stateBase64;
    alien::SessionProjectData project, reopened;
    project.plugins[0].effects = {device(1, loadedState)};
    juce::String why;
    require(alien::parseSessionProject(alien::serializeSessionProject(project), reopened, why), "reopens: " + why);
    require(reopened.plugins[0].effects.size() == 1 && reopened.plugins[0].effects[0].stateBase64 == loadedState, "the state is saved");
    auto again = alien::stock::create("compressor");
    load(*again, reopened.plugins[0].effects[0].stateBase64);
    require(sp::matches(*again, *sp::forEffect("compressor")[1], false), "and it is the preset");

    // A frozen track refuses before anything is captured.
    auto frozen = c.document();
    frozen.tracks[0].settings.freezeScene = 0;
    const auto frozenTarget = alien::preset_edit::capture(frozen, RackStage::track, 0, 0);
    require(alien::preset_edit::targetRefusal(frozen, frozenTarget).contains("Unfreeze"), "a frozen track refuses");
    const auto unchanged = history(c);
    auto held = alien::preset_edit::deviceAt(c.document(), target);
    held.stateBase64 = original.stateBase64;   // what the effect held when the request was made
    auto stale = alien::preset_edit::Prepared{target, held, original.stateBase64};
    require(!cmd::installPluginPreset(c, stale, [] {}, [] {}).ok && history(c) == unchanged, "a changed effect refuses");
}

// INST-12: a stock instrument takes factory presets too. The instrument is test-only, so its maker is passed in.
static void instrumentChecks() {
    static constexpr sp::Value loud[] = {{"level", 0.9f}};
    const sp::Preset preset{"testsynth", "loud", alien::locale::Id::fxpEqWarmLows, alien::locale::Id::fxpEqWarmLowsTip, loud};
    const sp::Maker make = [](const juce::String&) -> std::unique_ptr<alien::stock::Effect> {
        return std::make_unique<testing_instrument::TestSynth>();
    };
    const alien::PluginState synth{alien::stock::describeInstrument(testing_instrument::synthInfo).createXml()->toString(), {}};
    require(sp::effectOf(synth) == "testsynth", "a stock instrument is recognised");

    auto engine = std::make_unique<ToneEngine>();
    alien::ProjectController c(*engine);
    cmd::CommandEngine commands(c);
    const auto inserted = commands.execute(cmd::InsertDevice{RackStage::track, 0, -1, synth});
    require(inserted.ok, "the instrument goes in the slot: " + inserted.error);
    c.markAsNewBaseline();
    const auto target = alien::preset_edit::capture(c.document(), RackStage::track, 0, -1);
    require(alien::preset_edit::targetRefusal(c.document(), target).isEmpty(), "a stock instrument takes a factory preset");
    require(alien::preset_edit::fileTargetRefusal(c.document(), target).contains("Only VST3"), "but no preset files");
    alien::preset_edit::Prepared edit{target, alien::preset_edit::deviceAt(c.document(), target), {}};
    require(sp::prepare(edit.before, preset, false, edit.state, make).isEmpty(), "prepares");
    const auto before = c.document();
    require(cmd::installPluginPreset(c, edit, [] {}, [] {}).changed, "loading installs");
    testing_instrument::TestSynth loaded;
    load(loaded, alien::preset_edit::deviceAt(c.document(), target).stateBase64);
    require(sp::matches(loaded, preset, false), "with the preset's values");
    require(c.undo() && alien::sameContent(before, c.document()), "one Undo restores the previous sound exactly");
}


// States written by the JUCE 8.0.10 build of these effects (main at 681c52bc), before the upgrade to JUCE 9.
static void juce8Checks() {
    const auto lines = juce::StringArray::fromLines(juce::File(ALIEN_FIXTURES).getChildFile("juce8-stock-states.txt").loadFileAsString());
    int checked = 0;
    for (const auto& line : lines) {
        if (line.isEmpty()) continue;
        const auto words = juce::StringArray::fromTokens(line, " ", "");   // id, "JUCE", version, state
        require(words.size() == 4 && words[2] == "v8.0.10", "a state written by JUCE 8: " + words[0]);
        const auto id = words[0], state = words[3];
        auto effect = alien::stock::create(id);
        require(effect != nullptr, id + ": known effect");
        load(*effect, state);
        if (id == "eq") require(std::abs(plain(*effect, "lowFreq") - 90) < 0.001 && std::abs(plain(*effect, "m1Gain") + 4.5) < 0.001
                                    && std::abs(plain(*effect, "highGain") - 3) < 0.001, "eq: JUCE 8 values load unchanged");
        if (id == "compressor") require(std::abs(plain(*effect, "threshold") + 27) < 0.001 && std::abs(plain(*effect, "ratio") - 6) < 0.001
                                            && std::abs(plain(*effect, "mix") - 0.6) < 0.001, "compressor: JUCE 8 values load unchanged");
        if (id == "reverb") require(std::abs(plain(*effect, "size") - 0.8) < 0.001 && std::abs(plain(*effect, "preDelay") - 35) < 0.001
                                        && std::abs(plain(*effect, "mix") - 0.4) < 0.001, "reverb: JUCE 8 values load unchanged");
        if (id == "delay") require(plain(*effect, "sync") == 1 && plain(*effect, "division") == 3 && plain(*effect, "pingPong") == 1
                                       && std::abs(plain(*effect, "feedback") - 0.55) < 0.001, "delay: JUCE 8 values load unchanged");
        // A preset loads over the old state like over any other.
        juce::String next;
        const auto* preset = sp::forEffect(id.toRawUTF8())[0];
        require(sp::prepare({alien::stock::describe(effect->effectInfo()).createXml()->toString(), state}, *preset, false, next).isEmpty(),
                id + ": a preset loads over a JUCE 8 state");
        load(*effect, next);
        require(sp::matches(*effect, *preset, false), id + ": with its values");
        ++checked;
    }
    require(checked == 4, "all four JUCE 8 states were checked");
}

// A folder of its own for the saved presets, removed when the checks are done.
struct PresetRoot {
    juce::File folder{juce::File::getSpecialLocation(juce::File::tempDirectory)
        .getChildFile("AlienStockPresetTests-" + juce::String::toHexString(juce::Random::getSystemRandom().nextInt64()))};
    ~PresetRoot() { folder.deleteRecursively(); }
};

static void userPresetChecks() {
    const PresetRoot root;
    auto made = alien::stock::create("compressor");
    move(*made, "threshold", -33.0f);
    move(*made, "mix", 0.7f);
    require(up::list(root.folder, "compressor").empty(), "nothing saved yet");
    require(up::save(root.folder, "compressor", "  My squeeze ", up::capture(*made)).isEmpty(), "saves");
    const auto found = up::list(root.folder, "compressor");
    require(found.size() == 1 && found[0].name == "My squeeze" && found[0].file.getParentDirectory().getFileName() == "compressor",
            "listed by name, in the effect's own folder");
    require(up::list(root.folder, "eq").empty(), "and only for that effect");
    require(up::defaultRoot().getFullPathName().contains("Alien Studio"), "saved with the person's other files, not with the app");

    auto other = alien::stock::create("compressor");
    move(*other, "threshold", -5.0f);
    move(*other, "ratio", 8.0f);
    require(!up::matches(*other, found[0].values), "differs before loading");
    juce::String state;
    require(up::prepare(device(1, encodedState(*other)), "compressor", found[0].values, state).isEmpty(), "prepares");
    load(*other, state);
    require(up::matches(*other, found[0].values) && std::abs(plain(*other, "threshold") + 33) < 0.001
                && std::abs(plain(*other, "mix") - 0.7) < 0.001, "the saved values load");
    require(up::prepare(device(0), "compressor", found[0].values, state).isNotEmpty() && state.isEmpty(), "not into another effect");

    // A parameter the file does not name goes back to its default.
    move(*other, "ratio", 9.0f);
    up::set(*other, {{"threshold", -20.0}});
    require(std::abs(plain(*other, "ratio") - plain(*alien::stock::create("compressor"), "ratio")) < 0.001, "unnamed is default");

    require(up::save(root.folder, "compressor", "CON", up::capture(*made)).isNotEmpty()
                && up::save(root.folder, "compressor", "   ", up::capture(*made)).isNotEmpty(), "unusable names are refused");
    require(up::save(root.folder, "compressor", "Empty", {}).isNotEmpty(), "and a preset of nothing");
    const auto folder = root.folder.getChildFile("compressor");
    folder.getChildFile("broken.effectpreset").replaceWithText("{ not json");
    folder.getChildFile("other.effectpreset").replaceWithText(up::serialise("eq", up::capture(*made)));
    folder.getChildFile("text.effectpreset").replaceWithText(
        R"({"format":"alien-effect-preset","version":1,"effect":"compressor","values":{"ratio":"four"}})");
    require(up::list(root.folder, "compressor").size() == 1, "bad files are left out");

    // The panel's list: save, load, tick, replace, delete.
    auto live = alien::stock::create("compressor");
    move(*live, "threshold", -12.0f);
    alien::StockPresetList::Own own;
    own.list = [&] { return up::list(root.folder, "compressor"); };
    own.load = [&](const up::Preset& preset) -> juce::String { up::set(*live, preset.values); return {}; };
    own.ticked = [&](const up::Preset& preset) { return up::matches(*live, preset.values); };
    own.save = [&](const juce::String& name) { return up::save(root.folder, "compressor", name, up::capture(*live)); };
    own.remove = [](const up::Preset& preset) { return preset.file.deleteFile(); };
    alien::StockPresetList list("Alien Compressor", sp::forEffect("compressor"), {}, {}, own);
    const int oneRow = list.getHeight();
    require(list.size() == 4 && list.ownSize() == 1 && list.ownRowText(0) == "My squeeze" && !list.isOwnTicked(0), "both kinds are listed");
    require(list.saveAs("Second") && list.ownSize() == 2 && list.statusText() == "Saved \"Second\"." && list.getHeight() > oneRow,
            "saving adds a row");
    require(list.isOwnTicked(1), "which is ticked, being what the knobs show");
    require(list.chooseOwn(0) && list.isOwnTicked(0) && !list.isOwnTicked(1) && std::abs(plain(*live, "threshold") + 33) < 0.001,
            "choosing one loads it");
    require(list.saveAs("second") && list.ownSize() == 2 && list.statusText() == "Replaced \"second\".", "the same name replaces");
    require(!list.saveAs("..") && list.ownSize() == 2, "an unusable name says why and adds nothing");
    require(list.removeOwn(0) && list.ownSize() == 1 && !list.removeOwn(5), "and one can be deleted");
}

static void scriptChecks() {
    auto engine = std::make_unique<ToneEngine>();
    alien::ProjectController c(*engine);
    cmd::CommandEngine commands(c);
    require(commands.execute(cmd::InsertDevice{RackStage::track, 0, 0, device(1)}).ok, "compressor in");
    require(commands.execute(cmd::InsertDevice{RackStage::returnTrack, 0, 0, device(2)}).ok, "reverb on the return");
    c.markAsNewBaseline();
    const auto* preset = sp::forEffect("compressor")[1];
    const auto* room = sp::forEffect("reverb")[0];

    const cmd::SetPluginPreset load_ = alien::factory_preset::request(RackStage::track, 0, 0, preset->id);
    juce::String error;
    const auto read = cmd::parse("SetPluginPreset", cmd::arguments(load_), error);
    require(read && std::get<cmd::SetPluginPreset>(*read).factory->preset == preset->id && cmd::label(*read) == "Load factory preset",
            "the script form round-trips: " + error);

    const auto script = [](const juce::String& stage, const juce::String& id) {
        return juce::String(R"({"version":1,"commands":[{"command":"SetPluginPreset","args":{"stage":")") + stage
            + R"(","rack":0,"slot":0,"preset":")" + id + R"("}}]})";
    };
    alien::script::UserScript user;
    const auto unknown = user.preview(c, script("track", "nope"));
    require(!unknown.canApply && unknown.text.contains(preset->id), "an unknown id is refused and the real ones are listed");

    const auto before = c.document();
    require(user.preview(c, script("track", preset->id)).canApply, "previews");
    int captured = 0, rebuilt = 0;
    const auto applied = user.apply(c, [&] { ++captured; }, [&] { ++rebuilt; });
    require(applied.ok && applied.changed && captured == 1 && rebuilt == 1, "applies, capturing and rebuilding once: " + applied.error);
    const auto target = alien::preset_edit::capture(c.document(), RackStage::track, 0, 0);
    auto loaded = alien::stock::create("compressor");
    load(*loaded, alien::preset_edit::deviceAt(c.document(), target).stateBase64);
    require(sp::matches(*loaded, *preset, false), "with the preset's values");

    // The same again looks like no change, but the knobs may have moved since the state was saved.
    require(user.preview(c, script("track", preset->id)).canApply, "a reload is still offered");
    require(user.apply(c, [] {}, [&] { ++rebuilt; }).ok && rebuilt == 1, "and changes nothing when nothing had moved");
    require(c.undo() && alien::sameContent(before, c.document()), "one Undo restores the previous sound exactly");

    require(commands.execute(alien::factory_preset::request(RackStage::returnTrack, 0, 0, room->id)).changed, "on a return");
    const auto onReturn = alien::preset_edit::capture(c.document(), RackStage::returnTrack, 0, 0);
    auto reverb = alien::stock::create("reverb");
    load(*reverb, alien::preset_edit::deviceAt(c.document(), onReturn).stateBase64);
    require(std::abs(plain(*reverb, "mix") - sp::returnTrackMix) < 0.001, "loads with the return mix");

    require(!commands.execute(alien::factory_preset::request(RackStage::track, 0, 5, preset->id)).ok, "an empty slot refuses");
    require(!commands.execute(alien::factory_preset::request(RackStage::track, 0, 0, room->id)).ok, "another effect's preset refuses");
}

static void interfaceChecks() {
    alien::PluginPanel panel;
    panel.setSize(900, 500);
    alien::PluginRackState rack;
    rack.effects = {device(0), device(16)};   // EQ has factory presets, Convolution has none
    juce::KnownPluginList list;
    panel.refresh({"Track 1"}, rack, list);
    auto& slots = panel.slotList();
    auto& button = dynamic_cast<juce::TextButton&>(panel.presetsButton());
    slots.setSelectedId(2, juce::sendNotificationSync);
    require(button.isEnabled(), "an effect with presets enables the button");
    slots.setSelectedId(3, juce::sendNotificationSync);
    require(button.isEnabled(), "one with no factory presets still saves the person's own");

    auto effect = alien::stock::create("eq");
    alien::StockPresetList presets("Alien EQ", sp::forEffect("eq"),
        [&](const sp::Preset& preset) -> juce::String { sp::set(*effect, preset, false); return {}; },
        [&](const sp::Preset& preset) { return sp::matches(*effect, preset, false); });
    require(presets.size() == 4 && !presets.isTicked(1) && presets.rowText(1) == "Warm lows", "the list names the presets");
    require(presets.choose(1) && presets.isTicked(1) && !presets.isTicked(0) && presets.statusText().contains("Warm lows"),
            "choosing one loads it and ticks it");
    move(*effect, "output", 3.0f);
    presets.choose(-1);
    alien::locale::setLanguage(alien::locale::Language::spanish);
    alien::StockPresetList spanish("Alien EQ", sp::forEffect("eq"), {}, {});
    require(spanish.rowText(1) == juce::String::fromUTF8("Graves c\xc3\xa1lidos"), "Spanish names");
    alien::locale::setLanguage(alien::locale::Language::english);
}

int main() {
    juce::ScopedJuceInitialiser_GUI gui;
    tableChecks();
    applyChecks();
    returnTrackChecks();
    audioChecks();
    commandChecks();
    instrumentChecks();
    juce8Checks();
    interfaceChecks();
    userPresetChecks();
    scriptChecks();
    std::cout << "StockPresetTests passed\n";
    return 0;
}
