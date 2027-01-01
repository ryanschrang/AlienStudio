#include "UserScript.h"
#include "MidiFxPresets.h"
#include "ScriptHost.h"
#include <algorithm>
#include <cstring>
#include <iterator>

namespace alien::script {
namespace {

bool digit(char c) { return c >= '0' && c <= '9'; }

// JUCE's JSON parser allows trailing input and recurses into containers. Limit
// nesting and the size of numeric digit runs before handing it any user input.
bool boundedJson(std::string_view text) {
    constexpr int maxDepth = 7;  // script, commands, entry, args, devices, device, params
    std::array<char, maxDepth> closers{};
    int depth = 0;
    int digits = 0;
    bool inString = false;
    bool escaped = false;
    bool complete = false;
    for (std::size_t i = 0; i < text.size(); ++i) {
        const auto c = text[i];
        if (inString) {
            if (static_cast<unsigned char>(c) < 0x20) return false;
            if (escaped) {
                if (c == 'u' && text.substr(i + 1, 4) == "0000") return false;
                escaped = false;
            } else if (c == '\\') {
                escaped = true;
            } else if (c == '"') {
                inString = false;
            }
            continue;
        }
        if (c == ' ' || c == '\t' || c == '\r' || c == '\n') {
            digits = 0;
            continue;
        }
        if (complete || (depth == 0 && c != '{')) return false;
        if (digit(c)) {
            if (++digits > 18) return false;
            continue;
        }
        digits = 0;
        if (c == '{' || c == '[') {
            if (depth == maxDepth) return false;
            closers[depth++] = c == '{' ? '}' : ']';
        } else if (c == '}' || c == ']') {
            if (closers[--depth] != c) return false;
            complete = depth == 0;
        } else if (c == '"') {
            if (i + 1 < text.size() && text[i + 1] == '"') {
                const auto next = text.find_first_not_of(" \t\r\n", i + 2);
                if (next != std::string_view::npos && text[next] == ':') return false;
            }
            inString = true;
        } else if (c == '\'' || (c == '-' && (i + 1 == text.size() || !digit(text[i + 1])))) {
            return false;
        }
    }
    return complete;
}

command::Result refused(const juce::String& error, int index = -1) {
    return {false, error, index, false};
}

std::optional<command::Command> installMidiDevice(const juce::var& args, const ProjectDocument& project,
                                                    const std::vector<command::Command>& parsed, juce::String& error) {
    const auto& trackValue = args["track"];
    if (!trackValue.isInt() || static_cast<int>(trackValue) < 0 || static_cast<int>(trackValue) >= project.trackCount()) {
        error = "Choose an existing track for the MIDI device.";
        return {};
    }
    const auto track = static_cast<int>(trackValue);
    if (std::any_of(parsed.begin(), parsed.end(), [track](const auto& entry) {
            const auto* install = std::get_if<command::SetTrackMidiFx>(&entry);
            return install != nullptr && install->track == track;
        })) {
        error = "Install one MIDI device chain per track in a script.";
        return {};
    }

    const auto* devices = args["devices"].getArray();
    if (args.getDynamicObject()->getProperties().size() != 2 || devices == nullptr || devices->isEmpty()
        || devices->size() > midifx::maxDevices) {
        error = "Provide a track and one to eight MIDI effects.";
        return {};
    }
    for (const auto& item : *devices) {
        const auto* device = item.getDynamicObject();
        if (device == nullptr || device->getProperties().size() != 3 || !device->hasProperty("kind")
            || !device->hasProperty("on") || !device->hasProperty("params")) {
            error = "Each MIDI effect needs kind, on, and params.";
            return {};
        }
    }
    midifx::ChainSettings chain;
    if (!midiFxFromVar(args["devices"], chain)) {
        error = "Check each MIDI effect kind and its parameter values.";
        return {};
    }
    const auto& current = project.tracks[static_cast<std::size_t>(track)].settings.midiFx;
    return command::SetTrackMidiFx{track, midifx_presets::withFreshIds(chain, current)};
}

command::Result parse(const juce::String& source, const ProjectDocument& project,
                      std::vector<command::Command>& commands, bool fromProgram) {
    const auto bytes = source.getNumBytesAsUTF8();
    if (bytes > static_cast<std::size_t>(fromProgram ? maxProgramOutputBytes : maxBytes))
        return refused(fromProgram ? "The script asked for more than 512 KiB of commands." : "Scripts are limited to 64 KiB.");
    if (!boundedJson({source.toRawUTF8(), bytes}))
        return refused("Enter one JSON script object with shallow arguments and numbers of up to 18 digits.");
    juce::var value;
    const auto decoded = juce::JSON::parse(source, value);
    if (decoded.failed()) return refused(decoded.getErrorMessage());
    const auto* root = value.getDynamicObject();
    jassert(root != nullptr);
    if (root == nullptr) return refused("Enter a JSON script object.");
    const auto version = root->getProperty("version");
    if (root->getProperties().size() != 2 || !version.isInt() || static_cast<int>(version) != 1)
        return refused("Use a script object with version 1 and a commands array.");
    const auto* entries = root->getProperty("commands").getArray();
    if (entries == nullptr || entries->isEmpty() || entries->size() > (fromProgram ? maxProgramCommands : maxCommands))
        return refused(fromProgram ? "A script can run 1 to 256 commands." : "A script must contain 1 to 64 commands.");

    std::vector<command::Command> parsed;
    parsed.reserve(static_cast<std::size_t>(entries->size()));
    for (int i = 0; i < entries->size(); ++i) {
        const auto* entry = entries->getReference(i).getDynamicObject();
        if (entry == nullptr || entry->getProperties().size() != 2)
            return refused("Use an object with a command name and args object.", i);
        const auto& name = entry->getProperty("command");
        const auto& args = entry->getProperty("args");
        if (!name.isString() || !args.isObject())
            return refused("Use an object with a command name and args object.", i);
        const auto commandName = name.toString();
        if (std::find(std::begin(supportedCommands), std::end(supportedCommands),
                      std::string_view(commandName.toRawUTF8())) == std::end(supportedCommands))
            return refused("This command is outside the Script Console API.", i);
        juce::String error;
        auto decodedCommand = commandName == "InstallMidiDevice"
            ? installMidiDevice(args, project, parsed, error) : command::parse(commandName, args, error);
        if (!decodedCommand) return refused(error, i);
        parsed.push_back(std::move(*decodedCommand));
    }
    commands = std::move(parsed);
    return {true, {}, -1, false};
}

bool loadsPreset(const std::vector<command::Command>& commands) {
    return std::any_of(commands.begin(), commands.end(),
                       [](const auto& c) { return std::holds_alternative<command::LoadFactoryPreset>(c); });
}

bool canEdit(const ProjectController& controller) {
    return controller.canEditMidiClips();
}

} // namespace

juce::Result readScriptFile(const juce::File& file, juce::String& text) {
    auto stream = file.createInputStream();
    if (!stream || stream->failedToOpen()) return juce::Result::fail("Could not open the script file.");
    juce::MemoryBlock contents;
    const auto bytes = stream->readIntoMemoryBlock(contents, maxBytes + 1);
    if (bytes == 0 || bytes > maxBytes || stream->getStatus().failed())
        return juce::Result::fail("Choose a readable script file up to 64 KiB.");
    const auto* utf8 = static_cast<const char*>(contents.getData());
    if (std::memchr(utf8, 0, bytes) != nullptr || !juce::CharPointer_UTF8::isValidString(utf8, static_cast<int>(bytes)))
        return juce::Result::fail("Script files must contain UTF-8 text.");
    text = juce::String::fromUTF8(utf8, static_cast<int>(bytes));
    if (text.startsWithChar(0xfeff)) text = text.substring(1);
    return juce::Result::ok();
}

juce::Result writeScriptFile(const juce::File& file, const juce::String& text) {
    const auto bytes = text.getNumBytesAsUTF8();
    if (bytes == 0 || bytes > maxBytes)
        return juce::Result::fail("Scripts are limited to 64 KiB of UTF-8 text.");
    if (std::memchr(text.toRawUTF8(), 0, bytes) != nullptr)
        return juce::Result::fail("Script files must contain UTF-8 text.");
    if (!file.replaceWithText(text, false, false, "\n"))
        return juce::Result::fail("Could not save the script file.");
    return juce::Result::ok();
}

bool isJavaScript(const juce::String& source) {
    const auto start = source.trimStart();
    return start.isNotEmpty() && !start.startsWithChar('{');
}

juce::String projectForPrograms(const ProjectDocument& project) {
    const auto object = [](std::initializer_list<std::pair<const char*, juce::var>> fields) {
        auto* made = new juce::DynamicObject();
        for (const auto& [name, value] : fields) made->setProperty(name, value);
        return juce::var(made);
    };
    const auto text = [](const std::string& utf8) { return juce::String::fromUTF8(utf8.c_str(), static_cast<int>(utf8.size())); };
    const auto number = [](float value) { return juce::var(std::round(static_cast<double>(value) * 1.0e6) / 1.0e6); };

    juce::Array<juce::var> tracks, scenes, channels, patterns;
    for (int t = 0; t < project.trackCount(); ++t) {
        const auto& track = project.tracks[static_cast<std::size_t>(t)];
        juce::Array<juce::var> clips;
        for (int s = 0; s < project.sceneCount(); ++s)
            if (const auto id = project.cellClip(t, s); project.library.clip(id) != nullptr)
                clips.add(object({{"scene", s}, {"name", project.placementName(id.value)}}));
        tracks.add(object({{"name", track.name}, {"gain", number(track.settings.gain)}, {"pan", number(track.settings.pan)},
                           {"muted", track.settings.mute}, {"soloed", track.settings.solo}, {"armed", track.settings.armed},
                           {"colour", track.colour}, {"clips", clips}}));
    }
    for (const auto& scene : project.scenes) scenes.add(object({{"name", scene.name}}));
    const auto& rack = project.channelRack;
    for (int c = 0; c < rack.channelCount; ++c) {
        const auto& channel = rack.channels[static_cast<std::size_t>(c)];
        channels.add(object({{"name", text(rack.info[static_cast<std::size_t>(c)].name)}, {"volume", number(channel.volume)},
                             {"pan", number(channel.pan)}, {"muted", channel.mute}, {"soloed", channel.solo}}));
    }
    for (int p = 0; p < rack.patternCount; ++p) {
        const auto& pattern = rack.pattern(p);
        juce::Array<juce::var> rows;   // for each channel the steps that are on, or null when it plays piano roll notes
        for (int c = 0; c < rack.channelCount; ++c) {
            if (pattern.notes[static_cast<std::size_t>(c)] != nullptr) { rows.add(juce::var()); continue; }
            juce::Array<juce::var> steps;
            for (int s = 0; s < pattern.length; ++s)
                if (pattern.steps[static_cast<std::size_t>(c)][static_cast<std::size_t>(s)].on) steps.add(s);
            rows.add(steps);
        }
        patterns.add(object({{"name", text(rack.patternNames[static_cast<std::size_t>(p)])}, {"length", pattern.length}, {"steps", rows}}));
    }
    const auto& scale = project.musicalScale;
    return juce::JSON::toString(object({
        {"tempo", project.bpm}, {"launchQuantization", project.launchQuantizationSteps}, {"masterGain", number(project.masterGain)},
        {"scale", scale.defined ? object({{"root", scale.rootPitchClass}, {"type", static_cast<int>(scale.type)}}) : juce::var()},
        {"tracks", tracks}, {"scenes", scenes},
        {"rack", object({{"swing", number(rack.swing)}, {"channels", channels}, {"patterns", patterns}})}}), true);
}

juce::String exampleDrumPatternProgram() {
    return R"js(// Makes a new rack pattern: kick on every beat, hats between them, and a clap on beats 2 and 4.
const { channels, patterns } = project.rack;
const find = word => channels.findIndex(channel => channel.name.toLowerCase().includes(word));
const rows = [
  { channel: find('kick'), plays: step => step % 4 === 0 },
  { channel: find('hat'), plays: step => step % 4 === 2 },
  { channel: find('clap'), plays: step => step % 8 === 4 },
];

const pattern = patterns.length;   // the new pattern comes after the ones there are
run('CreateRackPattern');
for (const { channel, plays } of rows) {
  if (channel < 0) continue;       // no channel with that name
  for (let step = 0; step < 16; ++step)
    if (plays(step)) run('SetRackStep', { pattern, channel, step, on: true });
}
log('The pattern has', rows.filter(row => row.channel >= 0).length, 'rows.');
)js";
}

juce::String exampleTrackSetupProgram() {
    return R"js(// Numbers every track, spreads the tracks from left to right and gives each its own colour.
const count = project.tracks.length;
project.tracks.forEach((track, index) => {
  const number = String(index + 1).padStart(2, '0');
  if (!/^\d\d /.test(track.name)) run('RenameTrack', { track: index, name: number + ' ' + track.name });
  run('SetTrackPan', { track: index, pan: count > 1 ? (index / (count - 1) - 0.5) * 0.8 : 0 });
  run('ColorTrack', { track: index, colour: index % 8 });
});
)js";
}

juce::String commandError(const command::Result& result) {
    return result.failedCommand < 0 ? result.error
        : "Command " + juce::String(result.failedCommand + 1) + ": " + result.error;
}

juce::String describeSupportedCommands() {
    juce::StringArray lines;
    lines.add("Script Console API (version 1)");
    lines.add(juce::String(static_cast<int>(std::size(supportedCommands))) + " allow-listed commands. Paste a script, Preview, then Apply.");
    lines.add({});
    for (const auto name : supportedCommands)
        lines.add(juce::String(name.data(), static_cast<int>(name.size())));
    lines.add({});
    lines.add("JSON: { \"version\": 1, \"commands\": [ { \"command\": \"SetTempo\", \"args\": { \"bpm\": 124 } } ] }");
    lines.add("JavaScript: run('SetTempo', { bpm: project.tempo + 4 });   log(project.tracks.length);");
    lines.add("See docs/SCRIPT_CONSOLE.md for arguments. MIDI device chains: docs/MIDI_EXTENSIONS_AND_SHARING.md.");
    return lines.joinIntoString("\n");
}

Review UserScript::preview(ProjectController& controller, const juce::String& source) {
    clear();
    if (!canEdit(controller)) return {false, "Wait for the project operation or recording to finish."};
    const bool program = isJavaScript(source);
    juce::String batch = source, log;
    if (program) {
        if (source.getNumBytesAsUTF8() > maxBytes) return {false, "Scripts are limited to 64 KiB."};
        const auto ran = runJavaScript(source.toStdString(), projectForPrograms(controller.document()).toStdString(),
                                       HostLimits{.commands = maxProgramCommands});
        if (!ran.log.empty()) log = "Log:\n" + juce::String::fromUTF8(ran.log.c_str(), static_cast<int>(ran.log.size())) + "\n\n";
        if (!ran.ok) return {false, log + (ran.line > 0 ? "Line " + juce::String(ran.line) + ": " : juce::String{})
                                        + juce::String::fromUTF8(ran.error.c_str(), static_cast<int>(ran.error.size()))};
        if (ran.commands.empty()) return {false, log + "The script ran and asked for no changes."};
        batch = juce::String::fromUTF8(ran.commands.c_str(), static_cast<int>(ran.commands.size()));
    }
    const auto parsed = parse(batch, controller.document(), commands, program);
    if (!parsed.ok) return {false, log + commandError(parsed)};
    const auto predicted = command::CommandEngine(controller).preview(commands);
    if (!predicted.ok) return {false, log + commandError(predicted)};
    // The saved state of an effect can lag behind its knobs, so a preset load counts even when it looks like no change.
    if (!predicted.changed && !loadsPreset(commands)) return {false, log + "The script would leave the project unchanged."};

    juce::StringArray changes;
    for (int i = 0; i < predicted.changes.size(); ++i) {
        auto description = predicted.changes[i].replaceCharacters("\r\n", "  ");
        if (const auto* effect = std::get_if<command::SetTrackMidiFx>(&commands[static_cast<std::size_t>(i)])) {
            juce::StringArray stages;
            for (int stage = 0; stage < effect->chain.count; ++stage) {
                const auto& device = effect->chain.devices[static_cast<std::size_t>(stage)];
                auto text = juce::String(midifx::info(device.kind).title);
                if (!device.enabled) text += " (bypassed)";
                stages.add(text);
            }
            const auto track = command::detail::trackTitle(controller.document(), effect->track).replaceCharacters("\r\n", "  ");
            description = "Replace MIDI effects on " + track + " with " + stages.joinIntoString(" > ");
        }
        changes.add(juce::String(i + 1) + ". " + description);
    }
    baseline = std::make_unique<ProjectDocument>(controller.document());
    return {true, log + changes.joinIntoString("\n")};
}

command::Result UserScript::apply(ProjectController& controller, const std::function<void()>& capture,
                                  const std::function<void()>& rebuild) {
    auto reviewed = std::move(baseline);
    auto batch = std::exchange(commands, {});
    if (!reviewed) return refused("Preview the script before applying it.");
    if (!canEdit(controller)) return refused("Wait for the project operation or recording to finish and preview again.");
    const auto& current = controller.document();
    if (current.identityScope != reviewed->identityScope || !sameContent(current, *reviewed))
        return refused("The project changed. Preview the script again.");
    const bool plugins = loadsPreset(batch);
    command::CommandEngine engine(controller);
    if (plugins) {
        if (const auto predicted = engine.preview(batch); !predicted.ok) return predicted;   // refused: nothing captured
        if (capture) capture();
    }
    auto result = engine.batch(batch, "Run script");
    if (plugins && result.ok && result.changed && rebuild) rebuild();
    return result;
}

void UserScript::clear() {
    baseline.reset();
    commands.clear();
}

} // namespace alien::script
