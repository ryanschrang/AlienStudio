#include "SpliceDiscovery.h"
#include <cstdlib>
#include <iostream>

static void require(bool value, const char* message) {
    if (!value) {
        std::cerr << "FAILED: " << message << '\n';
        std::exit(1);
    }
}

int main() {
    using namespace alien::splice;

    {
        const auto request = buildDescribeASoundRequest(7, "dusty snare 90");
        const auto root = juce::JSON::parse(request);
        const auto* object = root.getDynamicObject();
        require(object != nullptr, "describe request is an object");
        require(object->getProperty("jsonrpc").toString() == "2.0", "jsonrpc version");
        require(static_cast<int>(object->getProperty("id")) == 7, "request id");
        require(object->getProperty("method").toString() == "tools/call", "tools/call method");
        const auto* params = object->getProperty("params").getDynamicObject();
        require(params != nullptr && params->getProperty("name").toString() == toolDescribeASound, "describe tool name");
        require(params->getProperty("arguments").getDynamicObject()->getProperty("query").toString() == "dusty snare 90",
                "describe query argument");
    }

    {
        const auto request = buildDownloadAssetRequest(3, "asset_dusty_snare_90");
        const auto root = juce::JSON::parse(request);
        const auto* object = root.getDynamicObject();
        require(object != nullptr, "download request is an object");
        const auto* params = object->getProperty("params").getDynamicObject();
        require(params != nullptr && params->getProperty("name").toString() == toolDownloadAsset, "download tool name");
        const auto* args = params->getProperty("arguments").getDynamicObject();
        require(args != nullptr && args->getProperty("asset_id").toString() == "asset_dusty_snare_90", "download asset_id");
    }

    {
        juce::String error;
        const auto assets = parseAssetsPayload(R"([{"id":"a1","title":"Hat","bpm":128,"key":"F#","tags":["hat","closed"],"credit_cost":0,"pack_relative_path":"Drums/Hats/Hat Closed.wav"}])",
                                               error);
        require(error.isEmpty() && assets.size() == 1, "bare array parses");
        require(assets[0].id == "a1" && assets[0].title == "Hat" && assets[0].bpm == 128 && assets[0].hasKey
                    && assets[0].keyRoot == 6 && !assets[0].minor && assets[0].tags.contains("hat")
                    && assets[0].packRelativePath.contains("Hat Closed") && !assets[0].remoteOnly,
                "bare array fields");
    }

    {
        const auto fixturePath = juce::File(__FILE__).getSiblingFile("fixtures/splice/describe_a_sound_ok.json");
        require(fixturePath.existsAsFile(), "MCP fixture present");
        juce::String error;
        const auto assets = parseAssetsPayload(fixturePath.loadFileAsString(), error);
        require(error.isEmpty() && assets.size() == 2, "MCP envelope fixture parses");
        require(assets[0].id == "asset_dusty_snare_90" && assets[0].bpm == 90 && assets[0].hasKey && assets[0].minor
                    && assets[0].keyRoot == 2 && assets[0].creditCost == 1 && assets[0].remoteOnly,
                "dusty snare from MCP fixture");
        require(assets[1].title == "Warm Pad Loop" && assets[1].bpm == 120 && assets[1].hasKey && !assets[1].minor
                    && assets[1].tags.contains("pad"),
                "warm pad from MCP fixture");
    }

    {
        juce::String error;
        const auto assets = parseAssetsPayload(R"({"jsonrpc":"2.0","id":1,"error":{"code":-32000,"message":"unauthorized"}})", error);
        require(assets.empty() && error.containsIgnoreCase("unauthorized"), "MCP error envelope");
    }

    {
        juce::String error;
        const auto assets = parseAssetsPayload(
            R"({"jsonrpc":"2.0","id":2,"result":{"content":[{"type":"text","text":"{\"assets\":[{\"id\":\"nested\",\"title\":\"Nested Pad\",\"bpm\":100,\"tags\":[\"pad\"]}] }"}]}})",
            error);
        require(error.isEmpty() && assets.size() == 1 && assets[0].id == "nested" && assets[0].title == "Nested Pad",
                "MCP text content may wrap assets in an object");
    }

    {
        const auto all = searchOffline({});
        require(all.assets.size() == offlineCatalog().size() && all.fromOffline, "empty query returns offline catalog");
        const auto kicks = searchOffline({.text = "kick"});
        require(kicks.assets.size() >= 2, "kick text filter");
        for (const auto& asset : kicks.assets) require(asset.searchBlob().containsIgnoreCase("kick"), "kick hits mention kick");
        const auto remote = searchOffline({.text = "dusty", .bpmMin = 80, .bpmMax = 100});
        require(remote.assets.size() == 1 && remote.assets[0].remoteOnly && remote.assets[0].id == "remote_dusty_snare",
                "bpm + text finds remote dusty snare");
        Query keyedQuery;
        keyedQuery.keyRoot = 0;
        const auto keyed = searchOffline(keyedQuery);
        require(!keyed.assets.empty() && keyed.assets[0].hasKey && keyed.assets[0].keyRoot == 0, "key filter");
        Query nonsense;
        nonsense.text = "zzzz-no-such-sound";
        require(searchOffline(nonsense).assets.empty(), "nonsense query is empty");
    }

    {
        FixtureTransport transport;
        transport.response = juce::File(__FILE__).getSiblingFile("fixtures/splice/describe_a_sound_ok.json").loadFileAsString();
        Client client;
        client.mode = Mode::signedIn;
        client.transport = &transport;
        const auto result = client.search({.text = "snare"});
        require(!result.fromOffline && result.assets.size() == 1 && result.assets[0].title.containsIgnoreCase("Snare"),
                "signed-in client uses transport and filters");
        require(transport.lastRequest.contains(toolDescribeASound) && transport.lastRequest.contains("snare"),
                "transport received describe_a_sound request");
    }

    {
        Client offline;
        const auto result = offline.search({.text = "clap"});
        require(result.fromOffline && result.assets.size() == 1 && result.assets[0].packRelativePath.contains("Clap"),
                "default client stays offline without transport");
    }

    {
        Client signedOut;
        signedOut.mode = Mode::signedOut;
        FixtureTransport transport;
        signedOut.transport = &transport;
        const auto result = signedOut.search({.text = "pad"});
        require(result.assets.empty() && result.status.containsIgnoreCase("Sign in") && transport.lastRequest.isEmpty(),
                "signed-out live mode does not call transport");
    }

    {
        const auto catalog = offlineCatalog();
        const auto* kick = &catalog.front();
        require(kick->title == "Punchy Kick", "catalog starts with kick");
        const auto missing = resolvePackFile(*kick, juce::File("/tmp/definitely-missing-starter-pack-alien"));
        require(missing == juce::File{}, "missing pack root resolves empty");
    }

    std::cout << "SpliceDiscoveryTests passed\n";
    return 0;
}
