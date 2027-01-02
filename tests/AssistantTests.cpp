// INTEL-01: the optional assistant's requests, replies and edit plan, from recorded responses. No network, no keys.
#include "Assistant.h"
#include "AssistantAsk.h"
#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <iostream>

using namespace alien;

namespace {
void require(bool ok, const char* what) {
    if (!ok) { std::cerr << "FAILED: " << what << '\n'; std::exit(1); }
}
constexpr std::int64_t bar = 3840;

timeline::Timeline song() {
    timeline::Timeline t;
    t.tempo = 96.0;
    t.lengthBars = 16;
    t.chords.push_back({7, 0, bar, 0, ChordType::major});
    t.chords.push_back({8, 4 * bar, 5 * bar, 7, ChordType::dominant7});
    return t;
}
juce::var parse(const juce::String& json) { juce::var v; require(juce::JSON::parse(json, v).wasOk(), "the request body is JSON"); return v; }

// A recorded Messages API response, its chords given as the model writes them.
juce::String anthropicReply(const juce::String& chords, const juce::String& stop = "end_turn") {
    auto* text = new juce::DynamicObject();
    text->setProperty("type", "text");
    text->setProperty("text", "{\"explanation\":\"A lift into the chorus.\",\"chords\":" + chords + "}");
    auto* thinking = new juce::DynamicObject();
    thinking->setProperty("type", "thinking");
    thinking->setProperty("thinking", "");
    auto* message = new juce::DynamicObject();
    message->setProperty("type", "message");
    message->setProperty("stop_reason", stop);
    message->setProperty("content", juce::Array<juce::var>{juce::var(thinking), juce::var(text)});
    return juce::JSON::toString(juce::var(message));
}
const juce::String two = R"([{"bar":1,"bars":1,"root":"A","quality":"Minor 7"},{"bar":2,"bars":2,"root":"F","quality":"Major 7"}])";

void requestTests() {
    const ProjectMusicalScale c{true, 0, ScaleType::major};
    const auto summary = assistant::summary(c, song(), 4, "a lift for the chorus");
    require(summary.contains("Key: C major") && summary.contains("Tempo: 96") && summary.contains("Time signature: 4/4"), "the summary names key, tempo and meter");
    require(summary.contains("bar 5: G Dominant 7") && summary.contains("start at bar 5") && summary.contains("a lift for the chorus"), "and the chord track, the start and the request");

    require(!summary.contains("Notes played"), "no melody, no line about one");
    const auto sung = assistant::summary(c, song(), 4, "a lift", {std::uint16_t{0b10010001}, 0, std::uint16_t{0b100}});
    require(sung.contains("  bar 5: C E G\n") && sung.contains("  bar 7: D\n") && !sung.contains("bar 6:"), "the notes in each bar are named, empty bars are not");

    const juce::String key = "sk-test-not-a-real-key";
    const assistant::Settings claude{assistant::Provider::anthropic, "claude-opus-5-6"};
    const auto request = assistant::buildRequest(claude, key, summary);
    require(request.url == "https://api.anthropic.com/v1/messages", "Claude's endpoint");
    require(request.headers.contains("x-api-key: " + key) && request.headers.contains("anthropic-version: 2026-10-21"), "Claude's headers");
    require(request.headers.contains("anthropic-beta: server-side-fallback-2026-07-01"), "with the fallback header");
    require(!request.body.contains(key), "the key is never in the body");
    const auto body = parse(request.body);
    require(body["model"].toString() == "claude-opus-5-6" && static_cast<int>(body["max_tokens"]) == 16000, "model and limit");
    require(body["fallbacks"].toString() == "default", "a declined request may be served by a fallback model");
    require(body["output_config"]["format"]["type"].toString() == "json_schema", "structured output");
    require(!static_cast<bool>(body["output_config"]["format"]["schema"]["additionalProperties"]), "a closed schema");
    require(body["messages"][0]["content"].toString() == summary, "exactly the summary shown to the user is sent");

    const auto other = assistant::buildRequest({assistant::Provider::anthropic, "claude-haiku-4-5"}, key, summary);
    require(!other.headers.contains("anthropic-beta") && !other.body.contains("fallbacks"), "no fallback for a model that has none");

    const auto open = assistant::buildRequest({assistant::Provider::openai, "a-model-you-typed"}, key, summary);
    require(open.url == "https://api.openai.com/v1/chat/completions" && open.headers.contains("Authorization: Bearer " + key), "OpenAI's endpoint and header");
    require(parse(open.body)["response_format"]["type"].toString() == "json_schema" && !open.body.contains(key), "OpenAI structured output");
}

void replyTests() {
    const assistant::Settings claude{assistant::Provider::anthropic, "claude-opus-5-6"};
    const auto good = assistant::parseReply(claude, 200, anthropicReply(two));
    require(good.ok && good.chords.size() == 2 && good.explanation == "A lift into the chorus.", "a good reply parses");
    require(good.chords[0].root == 9 && good.chords[0].quality == ChordType::minor7 && good.chords[1].bar == 2 && good.chords[1].bars == 2, "with its chords");

    for (const char* stop : {"refusal", "max_tokens", "schema_enforcement_failed", "pause_turn"}) {
        const auto r = assistant::parseReply(claude, 200, anthropicReply(two, stop));
        require(!r.ok && r.chords.empty() && r.error.isNotEmpty(), "an unfinished reply is refused");
    }
    const auto denied = assistant::parseReply(claude, 401, R"({"type":"error","error":{"type":"authentication_error","message":"invalid x-api-key"}})");
    require(!denied.ok && denied.error.containsIgnoreCase("key"), "a bad key says so");
    require(assistant::parseReply(claude, 429, "{}").error.containsIgnoreCase("limit"), "rate limit");
    require(assistant::parseReply(claude, 0, "").error.containsIgnoreCase("reach"), "offline");
    require(!assistant::parseReply(claude, 200, "not json").ok, "junk is refused");

    for (const char* bad : {R"([])", R"([{"bar":1,"bars":1,"root":"H","quality":"Major"}])", R"([{"bar":1,"bars":1,"root":"C","quality":"Huge"}])",
                            R"([{"bar":0,"bars":1,"root":"C","quality":"Major"}])", R"([{"bar":1,"bars":99,"root":"C","quality":"Major"}])",
                            R"([{"bar":1,"bars":2,"root":"C","quality":"Major"},{"bar":2,"bars":1,"root":"F","quality":"Major"}])",
                            R"([{"bar":1.5,"bars":1,"root":"C","quality":"Major"}])", R"([{"bars":1,"root":"C","quality":"Major"}])"}) {
        const auto r = assistant::parseReply(claude, 200, anthropicReply(bad));
        require(!r.ok && r.chords.empty(), "a reply with any bad chord is refused whole");
    }

    const assistant::Settings open{assistant::Provider::openai, "a-model-you-typed"};
    const juce::String content = juce::JSON::toString(juce::var("{\"explanation\":\"x\",\"chords\":" + two + "}"), true);
    const auto reply = assistant::parseReply(open, 200, "{\"choices\":[{\"finish_reason\":\"stop\",\"message\":{\"content\":" + content + "}}]}");
    require(reply.ok && reply.chords.size() == 2, "OpenAI's shape parses");
    require(!assistant::parseReply(open, 200, "{\"choices\":[{\"finish_reason\":\"length\",\"message\":{\"content\":" + content + "}}]}").ok, "cut off");
    require(!assistant::parseReply(open, 200, R"({"choices":[{"finish_reason":"stop","message":{"refusal":"no","content":null}}]})").ok, "declined");
}

void composeTests() {
    const auto plain = assistant::composeRequest("", "", 8, "");
    require(plain == "Write 8 bars of chords.", "length alone is a whole request");
    const auto full = assistant::composeRequest("Happy", "Chorus", 4, "  end on the home chord ");
    require(full == "Write 4 bars of chords for a chorus. Mood: happy. Also: end on the home chord", "every choice is said");
    require(assistant::composeRequest("", "Intro", 16, "") == "Write 16 bars of chords for an intro.", "an intro");
    require(assistant::composeRequest("Sad", "", 8, juce::String::repeatedString("x", 900)).length() == assistant::maxPromptLength, "never too long");
    require(!assistant::systemPrompt().isEmpty() && assistant::systemPrompt().contains("jargon"), "the explanation is asked for in plain words");
}

void keepTests() {
    const std::vector<assistant::ProposedChord> kept{{3, 1, 7, ChordType::major}};
    require(assistant::composeRequest("", "", 4, "and slow", kept) == "Write 4 bars of chords. Keep these chords: G Major in bar 3. Also: and slow", "locked chords are asked for");
    const auto out = assistant::keepLocked({{1, 2, 0, ChordType::major}, {3, 2, 5, ChordType::major}}, kept);
    require(out.size() == 3 && out[0].bars == 2 && out[1].bar == 3 && out[1].root == 7 && out[2].bar == 4 && out[2].bars == 1 && out[2].root == 5,
            "and stay even when the answer ignores them");
    const auto split = assistant::keepLocked({{1, 4, 0, ChordType::major}}, {{2, 1, 7, ChordType::major}});
    require(split.size() == 3 && split[0].bars == 1 && split[2].bar == 3 && split[2].bars == 2, "a long chord is split around one");
}

void errorTests() {
    const assistant::Settings claude{assistant::Provider::anthropic, "claude-opus-5-6"};
    const auto say = [&](int status, const char* body) { return assistant::parseReply(claude, status, body).error; };
    require(say(401, "{}").contains("Settings"), "a bad key says where to fix it");
    require(say(400, R"({"error":{"message":"Your credit balance is too low"}})").contains("out of credit"), "low credit");
    require(say(429, R"({"error":{"code":"insufficient_quota"}})").contains("out of credit"), "no quota is no credit");
    require(say(404, "{}").contains("Model"), "an unknown model says which box");
    const auto other = say(400, R"({"error":{"message":"output_config.format: bad schema"}})");
    require(other.contains("400") && !other.contains("schema"), "no server text is shown");
    require(say(0, "").contains("internet"), "offline");
}

void planTests() {
    const auto reply = assistant::parseReply({assistant::Provider::anthropic, "claude-opus-5-6"}, 200, anthropicReply(two));
    const auto t = song();
    const auto plan = assistant::planChords(t, 4, reply.chords);
    require(plan.ok && plan.added.size() == 2 && plan.added[0].start == 4 * bar && plan.added[0].end == 5 * bar
            && plan.added[1].start == 5 * bar && plan.added[1].end == 7 * bar, "bars count from the start bar");
    require(plan.removed.size() == 1 && plan.removed[0] == 8, "chords in the way are replaced");
    require(plan.preview.contains("bar 5: A Minor 7") && plan.preview.contains("replaces 1 chord"), "and the preview says so");
    require(!assistant::planChords(t, 15, reply.chords).ok, "chords past the end of the Song are refused");
    require(!assistant::planChords(t, -1, reply.chords).ok, "a start before the Song is refused");
}
#include "AssistantAskTests.h"
} // namespace

int main() {
    requestTests();
    replyTests();
    composeTests();
    keepTests();
    errorTests();
    planTests();
    askTests();
    mixTests();
    std::cout << "AssistantTests passed\n";
    return 0;
}
