#include "UserScript.h"
#include "MidiFxPresets.h"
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
                      std::vector<command::Command>& commands) {
    const auto bytes = source.getNumBytesAsUTF8();
    if (bytes > maxBytes) return refused("Scripts are limited to 64 KiB.");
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
    if (entries == nullptr || entries->isEmpty() || entries->size() > maxCommands)
        return refused("A script must contain 1 to 64 commands.");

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

juce::String commandError(const command::Result& result) {
    return result.failedCommand < 0 ? result.error
        : "Command " + juce::String(result.failedCommand + 1) + ": " + result.error;
}

juce::String describeSupportedCommands() {
    juce::StringArray lines;
    lines.add("Script Console API (version 1)");
    lines.add(juce::String(static_cast<int>(std::size(supportedCommands))) + " allow-listed commands. Paste JSON, Preview, then Apply.");
    lines.add({});
    for (const auto name : supportedCommands)
        lines.add(juce::String(name.data(), static_cast<int>(name.size())));
    lines.add({});
    lines.add("See docs/SCRIPT_CONSOLE.md for arguments. MIDI device chains: docs/MIDI_EXTENSIONS_AND_SHARING.md.");
    return lines.joinIntoString("\n");
}

Review UserScript::preview(ProjectController& controller, const juce::String& source) {
    clear();
    if (!canEdit(controller)) return {false, "Wait for the project operation or recording to finish."};
    const auto parsed = parse(source, controller.document(), commands);
    if (!parsed.ok) return {false, commandError(parsed)};
    const auto predicted = command::CommandEngine(controller).preview(commands);
    if (!predicted.ok) return {false, commandError(predicted)};
    if (!predicted.changed) return {false, "The script would leave the project unchanged."};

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
    return {true, changes.joinIntoString("\n")};
}

command::Result UserScript::apply(ProjectController& controller) {
    auto reviewed = std::move(baseline);
    auto batch = std::exchange(commands, {});
    if (!reviewed) return refused("Preview the script before applying it.");
    if (!canEdit(controller)) return refused("Wait for the project operation or recording to finish and preview again.");
    const auto& current = controller.document();
    if (current.identityScope != reviewed->identityScope || !sameContent(current, *reviewed))
        return refused("The project changed. Preview the script again.");
    return command::CommandEngine(controller).batch(batch, "Run script");
}

void UserScript::clear() {
    baseline.reset();
    commands.clear();
}

} // namespace alien::script
