#pragma once
// INTEL-01: the optional composition assistant's chord requests (docs/AI_ASSISTANT_PLAN.md). This file builds the one
// request sent, reads the reply and plans the edit; it opens no connection and stores nothing. The reply is untrusted:
// every chord is checked and any bad one refuses the whole proposal.
#include "ChordSuggest.h"
#include <juce_core/juce_core.h>
#include <cmath>
#include <vector>

namespace alien::assistant {

enum class Provider { anthropic, openai };
struct Settings {
    Provider provider{Provider::anthropic};
    juce::String model;
};
inline constexpr const char* defaultClaudeModel = "claude-opus-5-6";
inline constexpr int maxProposedChords = 64, maxBarsPerChord = 16, maxPromptLength = 600;

struct Request { juce::String url, headers, body; };
struct ProposedChord { int bar{}, bars{}, root{}; ChordType quality{ChordType::major}; };   // bar 1 is the start bar
struct Reply {
    bool ok{};
    juce::String error, explanation;
    std::vector<ProposedChord> chords;
};
struct Plan {
    bool ok{};
    juce::String error, preview;
    std::vector<std::uint32_t> removed;
    std::vector<timeline::SongChord> added;   // ids unset
};

inline const char* providerName(Provider p) noexcept { return p == Provider::anthropic ? "Claude (Anthropic)" : "OpenAI"; }

inline juce::String systemPrompt() {
    return "You suggest chord progressions for a music workstation. Answer only with the requested JSON. "
           "Number bars from 1 at the start bar given. Chords must not overlap. Keep it musical and concise; "
           "explain your choice in one or two sentences.";
}

// The whole song information a request carries: tempo, time signature, key, the chord track and what was asked. No
// audio, file names or track names. `startBar` counts from 0.
inline juce::String summary(const ProjectMusicalScale& scale, const timeline::Timeline& song, std::int64_t startBar, const juce::String& ask) {
    juce::String s;
    const auto meter = song.meterMap().meterAtBar(startBar);
    s << "Tempo: " << juce::roundToInt(song.tempo) << " BPM\n"
      << "Time signature: " << meter.numerator << "/" << meter.denominator << "\n"
      << "Key: ";
    if (scale.defined && scale.valid()) {
        static constexpr const char* names[]{"major", "minor", "harmonic minor", "melodic minor", "dorian", "mixolydian",
                                             "major pentatonic", "minor pentatonic", "blues", "chromatic"};
        s << timeline::chordRootName(scale.rootPitchClass) << " " << names[static_cast<int>(scale.type)] << "\n";
    } else s << "not set\n";
    s << "Chord track:\n";
    if (song.chords.empty()) s << "  (empty)\n";
    int listed = 0;
    for (const auto& c : song.chords) {
        if (++listed > 200) { s << "  (more chords left out)\n"; break; }
        s << "  bar " << juce::String(song.meterMap().barAt(static_cast<double>(c.start)).index + 1) << ": "
          << timeline::chordRootName(c.root) << " " << timeline::chordQualityName(c.quality) << "\n";
    }
    s << "The new chords start at bar " << juce::String(startBar + 1) << ".\n"
      << "Request: " << ask.trim().substring(0, maxPromptLength) << "\n";
    return s;
}

namespace detail {
inline juce::var object(std::initializer_list<std::pair<const char*, juce::var>> fields) {
    auto* o = new juce::DynamicObject();
    for (const auto& [name, value] : fields) o->setProperty(name, value);
    return juce::var(o);
}
inline juce::var array(std::initializer_list<juce::var> items) { return juce::var(juce::Array<juce::var>(items)); }
inline juce::var replySchema() {
    juce::Array<juce::var> roots, qualities;
    for (int r = 0; r < 12; ++r) roots.add(timeline::chordRootName(r));
    for (int q = 0; q < timeline::chordQualityCount; ++q) qualities.add(timeline::chordQualityName(static_cast<ChordType>(q)));
    const auto integer = object({{"type", "integer"}});
    const auto chord = object({{"type", "object"},
        {"properties", object({{"bar", integer}, {"bars", integer},
                               {"root", object({{"type", "string"}, {"enum", juce::var(roots)}})},
                               {"quality", object({{"type", "string"}, {"enum", juce::var(qualities)}})}})},
        {"required", array({"bar", "bars", "root", "quality"})},
        {"additionalProperties", false}});
    return object({{"type", "object"},
        {"properties", object({{"explanation", object({{"type", "string"}})}, {"chords", object({{"type", "array"}, {"items", chord}})}})},
        {"required", array({"explanation", "chords"})},
        {"additionalProperties", false}});
}
// Models that accept the API's automatic fallback when a request is declined.
inline bool offersFallback(const juce::String& model) {
    for (const char* prefix : {"claude-opus-5", "claude-sonnet-5-5", "claude-sonnet-5-6", "claude-fable-5-1", "claude-fable-5-2"})
        if (model.startsWith(prefix)) return true;
    return false;
}
inline Reply refused(juce::String why) { Reply r; r.error = std::move(why); return r; }
inline bool wholeNumber(const juce::var& v, int low, int high, int& out) {
    if (!(v.isInt() || v.isInt64() || v.isDouble())) return false;
    const double d = static_cast<double>(v);
    if (!std::isfinite(d) || d != std::floor(d) || d < low || d > high) return false;
    out = static_cast<int>(d);
    return true;
}
// The model's JSON answer.
inline Reply readAnswer(const juce::String& text) {
    juce::var answer;
    if (juce::JSON::parse(text, answer).failed() || !answer.isObject()) return refused("The reply was not in the expected form.");
    const auto* chords = answer["chords"].getArray();
    if (chords == nullptr || chords->isEmpty()) return refused("The reply proposed no chords.");
    if (chords->size() > maxProposedChords) return refused("The reply proposed too many chords.");
    Reply reply;
    reply.explanation = answer["explanation"].toString().substring(0, 1000);
    for (const auto& item : *chords) {
        ProposedChord c;
        if (!wholeNumber(item["bar"], 1, timeline::maxBars, c.bar) || !wholeNumber(item["bars"], 1, maxBarsPerChord, c.bars))
            return refused("A proposed chord had a bad position or length.");
        c.root = -1;
        for (int r = 0; r < 12; ++r) if (item["root"].toString() == timeline::chordRootName(r)) c.root = r;
        int quality = -1;
        for (int q = 0; q < timeline::chordQualityCount; ++q)
            if (item["quality"].toString() == timeline::chordQualityName(static_cast<ChordType>(q))) quality = q;
        if (c.root < 0 || quality < 0) return refused("A proposed chord is not one this app knows.");
        c.quality = static_cast<ChordType>(quality);
        reply.chords.push_back(c);
    }
    std::stable_sort(reply.chords.begin(), reply.chords.end(), [](const auto& a, const auto& b) { return a.bar < b.bar; });
    for (std::size_t i = 1; i < reply.chords.size(); ++i)
        if (reply.chords[i].bar < reply.chords[i - 1].bar + reply.chords[i - 1].bars) return refused("The proposed chords overlap.");
    reply.ok = true;
    return reply;
}
} // namespace detail

inline Request buildRequest(const Settings& settings, const juce::String& key, const juce::String& songSummary) {
    using detail::object;
    Request request;
    const auto user = object({{"role", "user"}, {"content", songSummary}});
    if (settings.provider == Provider::anthropic) {
        request.url = "https://api.anthropic.com/v1/messages";
        request.headers = "Content-Type: application/json\r\nx-api-key: " + key + "\r\nanthropic-version: 2026-10-21\r\n";
        auto body = object({{"model", settings.model}, {"max_tokens", 16000}, {"system", systemPrompt()},
                            {"messages", detail::array({user})},
                            {"output_config", object({{"format", object({{"type", "json_schema"}, {"schema", detail::replySchema()}})}})}});
        if (detail::offersFallback(settings.model)) {
            request.headers << "anthropic-beta: server-side-fallback-2026-07-01\r\n";
            body.getDynamicObject()->setProperty("fallbacks", "default");
        }
        request.body = juce::JSON::toString(body);
    } else {
        request.url = "https://api.openai.com/v1/chat/completions";
        request.headers = "Content-Type: application/json\r\nAuthorization: Bearer " + key + "\r\n";
        const auto format = object({{"type", "json_schema"},
            {"json_schema", object({{"name", "chords"}, {"strict", true}, {"schema", detail::replySchema()}})}});
        request.body = juce::JSON::toString(object({{"model", settings.model},
            {"messages", detail::array({object({{"role", "system"}, {"content", systemPrompt()}}), user})},
            {"response_format", format}}));
    }
    return request;
}

// `status` is the HTTP status, 0 when the server could not be reached.
inline Reply parseReply(const Settings& settings, int status, const juce::String& body) {
    using detail::refused;
    const juce::String who = providerName(settings.provider);
    if (status <= 0) return refused("Could not reach " + who + ". Check the internet connection.");
    juce::var json;
    const bool parsed = juce::JSON::parse(body, json).wasOk() && json.isObject();
    if (status == 401 || status == 403) return refused(who + " did not accept the API key.");
    if (status == 429) return refused(who + " reports a rate or spending limit. Try again later.");
    if (status == 529 || status == 503) return refused(who + " is overloaded. Try again shortly.");
    if (status != 200) {
        const auto why = parsed ? json["error"]["message"].toString().substring(0, 300) : juce::String();
        return refused(who + " refused the request (" + juce::String(status) + ")" + (why.isEmpty() ? "." : ": " + why));
    }
    if (!parsed) return refused("The reply was not in the expected form.");
    if (settings.provider == Provider::anthropic) {
        const auto stop = json["stop_reason"].toString();
        if (stop == "refusal") return refused(who + " declined this request.");
        if (stop == "max_tokens") return refused("The reply was cut off before it finished.");
        if (stop != "end_turn") return refused("The reply did not finish. Try again.");
        juce::String text;
        if (const auto* content = json["content"].getArray())
            for (const auto& block : *content)
                if (block["type"].toString() == "text") text << block["text"].toString();
        return detail::readAnswer(text);
    }
    const auto choice = json["choices"][0];
    if (choice["message"]["refusal"].toString().isNotEmpty()) return refused(who + " declined this request.");
    if (choice["finish_reason"].toString() != "stop") return refused("The reply was cut off before it finished.");
    return detail::readAnswer(choice["message"]["content"].toString());
}

// Places the proposal from `startBar` (counting from 0) on the chord track. Chords in the way are replaced.
inline Plan planChords(const timeline::Timeline& song, std::int64_t startBar, const std::vector<ProposedChord>& chords) {
    Plan plan;
    if (startBar < 0 || chords.empty()) { plan.error = "There is nothing to place."; return plan; }
    for (const auto& c : chords) {
        const auto first = startBar + c.bar - 1, after = first + c.bars;
        if (after > song.lengthBars) { plan.error = "The chords run past the end of the Song. Lengthen the Song or choose an earlier start."; return plan; }
        plan.added.push_back({0, song.tickOfBar(first), song.tickOfBar(after), c.root, c.quality});
        plan.preview << "bar " << juce::String(first + 1) << ": " << timeline::chordRootName(c.root) << " " << timeline::chordQualityName(c.quality)
                     << " (" << c.bars << (c.bars == 1 ? " bar)\n" : " bars)\n");
    }
    for (const auto& old : song.chords)
        for (const auto& c : plan.added)
            if (old.start < c.end && old.end > c.start) { plan.removed.push_back(old.id); break; }
    if (song.chords.size() - plan.removed.size() + plan.added.size() > timeline::maxChords) {
        plan.error = "The chord track cannot hold that many chords.";
        return plan;
    }
    if (!plan.removed.empty())
        plan.preview << "Accepting replaces " << static_cast<int>(plan.removed.size()) << (plan.removed.size() == 1 ? " chord" : " chords") << " already there.\n";
    plan.ok = true;
    return plan;
}

} // namespace alien::assistant
