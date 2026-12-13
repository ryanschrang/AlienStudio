#include "UserScript.h"

namespace alien::script {
namespace {

constexpr std::string_view supportedCommands[]{
    "RenameTrack", "SetTrackVolume", "SetTrackPan", "SetTrackMute",
    "SetTempo", "SetRackStep", "SetRackStepValue"
};

bool digit(char c) { return c >= '0' && c <= '9'; }

// JUCE's JSON parser allows trailing input and recurses into containers. Limit
// nesting and the size of numeric digit runs before handing it any user input.
bool boundedJson(std::string_view text) {
    constexpr int maxDepth = 4;  // script, command array, command, arguments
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

command::Result parse(const juce::String& source, std::vector<command::Command>& commands) {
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
        auto decodedCommand = command::parse(commandName, args, error);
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

juce::String commandError(const command::Result& result) {
    return result.failedCommand < 0 ? result.error
        : "Command " + juce::String(result.failedCommand + 1) + ": " + result.error;
}

Review UserScript::preview(ProjectController& controller, const juce::String& source) {
    clear();
    if (!canEdit(controller)) return {false, "Wait for the project operation or recording to finish."};
    const auto parsed = parse(source, commands);
    if (!parsed.ok) return {false, commandError(parsed)};
    const auto predicted = command::CommandEngine(controller).preview(commands);
    if (!predicted.ok) return {false, commandError(predicted)};
    if (!predicted.changed) return {false, "The script would leave the project unchanged."};

    juce::StringArray changes;
    for (int i = 0; i < predicted.changes.size(); ++i)
        changes.add(juce::String(i + 1) + ". " + predicted.changes[i].replaceCharacters("\r\n", "  "));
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
