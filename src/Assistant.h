#pragma once
// INTEL-01: the optional composition assistant's chord requests (docs/AI_ASSISTANT_PLAN.md). This file builds the one
// request sent, reads the reply and plans the edit; it opens no connection and stores nothing. The reply is untrusted:
// every chord is checked and any bad one refuses the whole proposal.
#include "ChordIdeas.h"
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
// bar 1 is the start bar. REQ-43: a passing chord (`passRoot` >= 0) takes the second half of the last bar.
struct ProposedChord { int bar{}, bars{}, root{}; ChordType quality{ChordType::major}; int passRoot{-1}; ChordType passQuality{ChordType::major}; };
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
           "Number bars from 1 at the start bar given. Chords must not overlap. When the notes played there are listed, "
           "choose chords that suit them. Keep it musical and concise; "
           "explain your choice in one or two plain sentences, without technical jargon.";
}

// The request in plain words, from the buttons picked in the window and anything extra typed. Mood and part may be empty.
// `kept` are the chords the user locked in the last answer.
inline juce::String composeRequest(const juce::String& mood, const juce::String& part, int bars, const juce::String& extra,
                                   const std::vector<ProposedChord>& kept = {}) {
    juce::String s;
    s << "Write " << bars << " bars of chords";
    if (part.isNotEmpty()) s << (part == "Intro" ? " for an " : " for a ") << part.toLowerCase();
    s << ".";
    if (mood.isNotEmpty()) s << " Mood: " << mood.toLowerCase() << ".";
    if (!kept.empty()) {
        s << " Keep these chords:";
        for (std::size_t i = 0; i < kept.size(); ++i)
            s << (i == 0 ? " " : ", ") << timeline::chordRootName(kept[i].root) << " " << timeline::chordQualityName(kept[i].quality) << " in bar " << kept[i].bar;
        s << ".";
    }
    if (const auto more = extra.trim(); more.isNotEmpty()) s << " Also: " << more;
    return s.substring(0, maxPromptLength);
}

// The answer with the user's locked chords put back where they were: an answered chord gives up the bars they need.
inline std::vector<ProposedChord> keepLocked(const std::vector<ProposedChord>& answer, const std::vector<ProposedChord>& kept) {
    auto out = kept;
    const auto taken = [&](int bar) { return std::any_of(kept.begin(), kept.end(), [bar](const auto& k) { return bar >= k.bar && bar < k.bar + k.bars; }); };
    for (const auto& c : answer)
        for (int bar = c.bar; bar < c.bar + c.bars; ++bar) {
            if (taken(bar)) continue;
            const int first = bar;
            while (bar + 1 < c.bar + c.bars && !taken(bar + 1)) ++bar;
            out.push_back({first, bar - first + 1, c.root, c.quality});
        }
    std::sort(out.begin(), out.end(), [](const auto& a, const auto& b) { return a.bar < b.bar; });
    return out;
}

// The whole song information a request carries: tempo, time signature, key, the chord track, the names of the notes
// played in the bars asked about (`melody`, a set of pitch classes a bar) and what was asked. No audio, file names or
// track names. `startBar` counts from 0.
inline juce::String summary(const ProjectMusicalScale& scale, const timeline::Timeline& song, std::int64_t startBar, const juce::String& ask,
                            const std::vector<std::uint16_t>& melody = {}) {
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
    if (std::any_of(melody.begin(), melody.end(), [](auto m) { return m != 0; })) {
        s << "Notes played where the new chords go:\n";
        for (std::size_t i = 0; i < melody.size(); ++i) {
            if (melody[i] == 0) continue;
            s << "  bar " << juce::String(startBar + 1 + static_cast<std::int64_t>(i)) << ":";
            for (int c = 0; c < 12; ++c) if ((melody[i] >> c) & 1u) s << " " << timeline::chordRootName(c);
            s << "\n";
        }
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
    if (juce::JSON::parse(text, answer).failed() || !answer.isObject()) return refused("The answer could not be read. Try again.");
    const auto* chords = answer["chords"].getArray();
    if (chords == nullptr || chords->isEmpty()) return refused("The answer had no chords in it. Try again.");
    if (chords->size() > maxProposedChords) return refused("The answer had too many chords. Ask for fewer bars.");
    Reply reply;
    reply.explanation = answer["explanation"].toString().substring(0, 1000);
    for (const auto& item : *chords) {
        ProposedChord c;
        if (!wholeNumber(item["bar"], 1, timeline::maxBars, c.bar) || !wholeNumber(item["bars"], 1, maxBarsPerChord, c.bars))
            return refused("The answer had a chord in an impossible place. Try again.");
        c.root = -1;
        for (int r = 0; r < 12; ++r) if (item["root"].toString() == timeline::chordRootName(r)) c.root = r;
        int quality = -1;
        for (int q = 0; q < timeline::chordQualityCount; ++q)
            if (item["quality"].toString() == timeline::chordQualityName(static_cast<ChordType>(q))) quality = q;
        if (c.root < 0 || quality < 0) return refused("The answer used a chord this app does not know. Try again.");
        c.quality = static_cast<ChordType>(quality);
        reply.chords.push_back(c);
    }
    std::stable_sort(reply.chords.begin(), reply.chords.end(), [](const auto& a, const auto& b) { return a.bar < b.bar; });
    for (std::size_t i = 1; i < reply.chords.size(); ++i)
        if (reply.chords[i].bar < reply.chords[i - 1].bar + reply.chords[i - 1].bars) return refused("The answer had chords on top of each other. Try again.");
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
    if (status <= 0) return refused("Could not reach " + who + ". Check your internet connection, then try again.");
    juce::var json;
    const bool parsed = juce::JSON::parse(body, json).wasOk() && json.isObject();
    // The server's own words are read only to tell an empty account apart; they are not shown.
    const auto server = status != 200 && parsed ? json["error"]["message"].toString() + " " + json["error"]["code"].toString() : juce::String();
    if (status == 402 || server.containsIgnoreCase("credit") || server.containsIgnoreCase("quota") || server.containsIgnoreCase("billing"))
        return refused("Your " + who + " account is out of credit. Add credit on the provider's website, then try again.");
    if (status == 401 || status == 403) return refused(who + " did not accept your key. Open Settings and paste it again.");
    if (status == 404) return refused(who + " does not know that model. Open Settings and check the Model box.");
    if (status == 429) return refused(who + " says you have reached a limit. Wait a minute, then try again.");
    if (status == 529 || status == 503) return refused(who + " is busy right now. Try again in a moment.");
    if (status != 200) return refused(who + " could not handle the request (error " + juce::String(status) + "). Try again, or check Settings.");
    if (!parsed) return refused("The answer could not be read. Try again.");
    if (settings.provider == Provider::anthropic) {
        const auto stop = json["stop_reason"].toString();
        if (stop == "refusal") return refused(who + " would not answer this one. Try different words.");
        if (stop == "max_tokens") return refused("The answer was cut off. Ask for fewer bars.");
        if (stop != "end_turn") return refused("The answer did not finish. Try again.");
        juce::String text;
        if (const auto* content = json["content"].getArray())
            for (const auto& block : *content)
                if (block["type"].toString() == "text") text << block["text"].toString();
        return detail::readAnswer(text);
    }
    const auto choice = json["choices"][0];
    if (choice["message"]["refusal"].toString().isNotEmpty()) return refused(who + " would not answer this one. Try different words.");
    if (choice["finish_reason"].toString() != "stop") return refused("The answer was cut off. Ask for fewer bars.");
    return detail::readAnswer(choice["message"]["content"].toString());
}

// Places the proposal from `startBar` (counting from 0) on the chord track. Chords in the way are replaced.
inline Plan planChords(const timeline::Timeline& song, std::int64_t startBar, const std::vector<ProposedChord>& chords) {
    Plan plan;
    if (startBar < 0 || chords.empty()) { plan.error = "There is nothing to place."; return plan; }
    for (const auto& c : chords) {
        const auto first = startBar + c.bar - 1, after = first + c.bars;
        if (after > song.lengthBars) { plan.error = "The chords run past the end of the Song. Lengthen the Song or choose an earlier start."; return plan; }
        const auto from = song.tickOfBar(first), to = song.tickOfBar(after);
        const auto last = song.tickOfBar(after - 1), half = last + (to - last) / 2;
        const bool passing = c.passRoot >= 0 && half - from >= timeline::ticksPerStep && to - half >= timeline::ticksPerStep;
        plan.added.push_back({0, from, passing ? half : to, c.root, c.quality});
        plan.preview << "bar " << juce::String(first + 1) << ": " << timeline::chordRootName(c.root) << " " << timeline::chordQualityName(c.quality)
                     << " (" << c.bars << (c.bars == 1 ? " bar)\n" : " bars)\n");
        if (passing) {
            plan.added.push_back({0, half, to, c.passRoot, c.passQuality});
            plan.preview << "  then " << timeline::chordRootName(c.passRoot) << " " << timeline::chordQualityName(c.passQuality) << " for half a bar\n";
        }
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
