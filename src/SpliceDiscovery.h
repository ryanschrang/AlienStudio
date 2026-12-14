#pragma once
#include "SampleLibrary.h"
#include <juce_core/juce_core.h>
#include <optional>
#include <vector>

// Splice-style sample discovery (BROWSE-01 / C9 residual).
//
// First slice: MCP JSON-RPC request builders + response parsers (fixture-tested),
// an offline demo catalog for browse without credentials, and a Client that can
// search offline today and call a Transport later (S1 HTTP / S2 OAuth).
// Message thread only. Never called from the audio thread.

namespace alien::splice {

inline constexpr const char* mcpEndpointDefault = "https://mcp.splice.com/mcp";
inline constexpr const char* toolDescribeASound = "describe_a_sound";
inline constexpr const char* toolDownloadAsset = "download_asset";

enum class Mode {
    offlineDemo, // browse embedded / pack-backed catalog; no network
    signedOut,   // UI ready; live MCP needs sign-in (later slice)
    signedIn     // reserved for OAuth + MCP transport (S2+)
};

struct Asset {
    juce::String id;
    juce::String title;
    juce::String description;
    double bpm = 0;
    int keyRoot = -1;
    bool minor = false;
    bool hasKey = false;
    juce::StringArray tags;
    int creditCost = 0;
    // Relative path under the Starter Pack when this offline hit is locally previewable.
    juce::String packRelativePath;
    bool remoteOnly = false;

    juce::String searchBlob() const {
        juce::String blob = title + " " + description + " " + tags.joinIntoString(" ");
        if (bpm > 0) blob << " " << juce::String(bpm, 0) << "bpm";
        if (hasKey) blob << " " << samplelib::noteNames[keyRoot] << (minor ? "min" : "maj");
        return blob;
    }

    juce::String displayLine() const {
        juce::String line = title;
        if (bpm > 0) line << " · " << juce::String(bpm, 0) << " BPM";
        if (hasKey) line << " · " << samplelib::noteNames[keyRoot] << (minor ? "m" : "");
        if (remoteOnly && creditCost > 0) line << " · " << creditCost << " cr";
        return line;
    }
};

struct Query {
    juce::String text;
    double bpmMin = 0;
    double bpmMax = 0;
    int keyRoot = -1; // -1 = any
};

struct SearchResult {
    std::vector<Asset> assets;
    juce::String status;
    bool fromOffline = true;
};

struct JsonRpcError {
    int code = 0;
    juce::String message;
};

// Builds a JSON-RPC 2.0 tools/call body for describe_a_sound (S1).
inline juce::String buildDescribeASoundRequest(int id, const juce::String& queryText) {
    auto args = juce::var(new juce::DynamicObject());
    args.getDynamicObject()->setProperty("query", queryText);
    auto params = juce::var(new juce::DynamicObject());
    params.getDynamicObject()->setProperty("name", toolDescribeASound);
    params.getDynamicObject()->setProperty("arguments", args);
    auto root = juce::var(new juce::DynamicObject());
    root.getDynamicObject()->setProperty("jsonrpc", "2.0");
    root.getDynamicObject()->setProperty("id", id);
    root.getDynamicObject()->setProperty("method", "tools/call");
    root.getDynamicObject()->setProperty("params", params);
    return juce::JSON::toString(root);
}

// Builds a JSON-RPC 2.0 tools/call body for download_asset (S4 scaffolding).
inline juce::String buildDownloadAssetRequest(int id, const juce::String& assetId) {
    auto args = juce::var(new juce::DynamicObject());
    args.getDynamicObject()->setProperty("asset_id", assetId);
    auto params = juce::var(new juce::DynamicObject());
    params.getDynamicObject()->setProperty("name", toolDownloadAsset);
    params.getDynamicObject()->setProperty("arguments", args);
    auto root = juce::var(new juce::DynamicObject());
    root.getDynamicObject()->setProperty("jsonrpc", "2.0");
    root.getDynamicObject()->setProperty("id", id);
    root.getDynamicObject()->setProperty("method", "tools/call");
    root.getDynamicObject()->setProperty("params", params);
    return juce::JSON::toString(root);
}

inline bool parseKeyToken(const juce::String& token, int& root, bool& minor) {
    const auto parsed = samplelib::parseSampleName(token + ".wav");
    if (!parsed.hasKey) return false;
    root = parsed.keyRoot;
    minor = parsed.minor;
    return true;
}

inline Asset assetFromObject(const juce::var& value) {
    Asset asset;
    const auto* object = value.getDynamicObject();
    if (object == nullptr) return asset;
    asset.id = object->getProperty("id").toString();
    if (asset.id.isEmpty()) asset.id = object->getProperty("asset_id").toString();
    asset.title = object->getProperty("title").toString();
    if (asset.title.isEmpty()) asset.title = object->getProperty("name").toString();
    asset.description = object->getProperty("description").toString();
    asset.bpm = static_cast<double>(object->getProperty("bpm"));
    asset.creditCost = static_cast<int>(object->getProperty("credit_cost"));
    if (asset.creditCost == 0) asset.creditCost = static_cast<int>(object->getProperty("creditCost"));
    asset.packRelativePath = object->getProperty("pack_relative_path").toString();
    if (asset.packRelativePath.isEmpty()) asset.packRelativePath = object->getProperty("packRelativePath").toString();
    asset.remoteOnly = object->hasProperty("remote_only") ? static_cast<bool>(object->getProperty("remote_only"))
                                                          : asset.packRelativePath.isEmpty();
    if (const auto tags = object->getProperty("tags"); auto* list = tags.getArray()) {
        for (const auto& tag : *list) asset.tags.add(tag.toString());
    } else if (const auto csv = object->getProperty("tags").toString(); csv.isNotEmpty()) {
        asset.tags.addTokens(csv, ",", {});
        for (auto& tag : asset.tags) tag = tag.trim();
    }
    const auto key = object->getProperty("key").toString();
    if (key.isNotEmpty() && parseKeyToken(key, asset.keyRoot, asset.minor)) asset.hasKey = true;
    return asset;
}

inline std::vector<Asset> assetsFromArray(const juce::var& value) {
    std::vector<Asset> out;
    if (auto* list = value.getArray()) {
        out.reserve(static_cast<std::size_t>(list->size()));
        for (const auto& item : *list) {
            auto asset = assetFromObject(item);
            if (asset.id.isNotEmpty() || asset.title.isNotEmpty()) out.push_back(std::move(asset));
        }
    }
    return out;
}

// Accepts a bare asset array or an object that nests one under "assets".
inline std::vector<Asset> assetsFromJsonValue(const juce::var& value, juce::String& error) {
    if (value.isArray()) return assetsFromArray(value);
    if (const auto* object = value.getDynamicObject()) {
        if (object->hasProperty("assets")) return assetsFromArray(object->getProperty("assets"));
        auto single = assetFromObject(value);
        if (single.id.isNotEmpty() || single.title.isNotEmpty()) return {std::move(single)};
    }
    error = "MCP text content was not an asset list.";
    return {};
}

// Parses either a bare asset array or an MCP tools/call result envelope.
inline std::vector<Asset> parseAssetsPayload(const juce::String& json, juce::String& error) {
    error.clear();
    juce::var root;
    const auto status = juce::JSON::parse(json, root);
    if (status.failed()) {
        error = "Could not parse discovery JSON.";
        return {};
    }
    if (root.isArray()) return assetsFromArray(root);

    const auto* object = root.getDynamicObject();
    if (object == nullptr) {
        error = "Discovery JSON was empty.";
        return {};
    }
    if (object->hasProperty("error")) {
        const auto err = object->getProperty("error");
        if (const auto* eo = err.getDynamicObject())
            error = eo->getProperty("message").toString();
        if (error.isEmpty()) error = "MCP returned an error.";
        return {};
    }
    juce::var payload = root;
    if (object->hasProperty("result")) {
        const auto result = object->getProperty("result");
        if (const auto* ro = result.getDynamicObject()) {
            if (ro->hasProperty("content")) {
                const auto content = ro->getProperty("content");
                if (auto* blocks = content.getArray()) {
                    for (const auto& block : *blocks) {
                        const auto* bo = block.getDynamicObject();
                        if (bo == nullptr) continue;
                        if (bo->getProperty("type").toString() != "text") continue;
                        const auto text = bo->getProperty("text").toString();
                        juce::var nested;
                        if (juce::JSON::parse(text, nested).failed()) {
                            error = "MCP text content was not valid JSON.";
                            return {};
                        }
                        return assetsFromJsonValue(nested, error);
                    }
                }
            }
            if (ro->hasProperty("assets")) return assetsFromArray(ro->getProperty("assets"));
            if (result.isArray()) return assetsFromArray(result);
        } else if (result.isArray()) {
            return assetsFromArray(result);
        }
    }
    if (object->hasProperty("assets")) return assetsFromArray(object->getProperty("assets"));
    error = "No sample assets found in the MCP response.";
    return {};
}

inline bool assetMatches(const Asset& asset, const Query& query) {
    const auto bpm = samplelib::BpmFilter{true, query.bpmMin, query.bpmMax};
    if (query.bpmMax > 0 || query.bpmMin > 0) {
        if (asset.bpm <= 0) return false;
        if (asset.bpm < bpm.min || (bpm.max > 0 && asset.bpm > bpm.max)) return false;
    }
    if (query.keyRoot >= 0 && (!asset.hasKey || asset.keyRoot != query.keyRoot)) return false;
    const auto terms = juce::StringArray::fromTokens(query.text.toLowerCase(), false);
    const auto blob = asset.searchBlob().toLowerCase();
    for (const auto& term : terms)
        if (term.isNotEmpty() && !blob.contains(term)) return false;
    return true;
}

// Build an offline Asset without juce::StringArray brace-init (MSVC can pick the
// null-terminated varargs ctor and walk off the stack when the list has no nullptr).
inline Asset makeOfflineAsset(const juce::String& id,
                              const juce::String& title,
                              const juce::String& description,
                              double bpm,
                              int keyRoot,
                              bool minor,
                              bool hasKey,
                              std::initializer_list<const char*> tags,
                              int creditCost,
                              const juce::String& packRelativePath,
                              bool remoteOnly) {
    Asset asset;
    asset.id = id;
    asset.title = title;
    asset.description = description;
    asset.bpm = bpm;
    asset.keyRoot = keyRoot;
    asset.minor = minor;
    asset.hasKey = hasKey;
    for (const char* tag : tags) asset.tags.add(tag);
    asset.creditCost = creditCost;
    asset.packRelativePath = packRelativePath;
    asset.remoteOnly = remoteOnly;
    return asset;
}

// Offline demo catalog: Starter Pack one-shots with Splice-shaped metadata, plus
// a few remote-only placeholders that need a later download slice.
inline std::vector<Asset> offlineCatalog() {
    return {
        makeOfflineAsset("offline_kick", "Punchy Kick", "Starter Pack kick one-shot", 0, -1, false, false,
                         {"kick", "one-shot", "drums"}, 0, "Drums/Kicks/Kick.wav", false),
        makeOfflineAsset("offline_kick_soft", "Soft Kick", "Softer kick for quieter grooves", 0, -1, false, false,
                         {"kick", "soft", "one-shot"}, 0, "Drums/Kicks/Kick Soft.wav", false),
        makeOfflineAsset("offline_snare", "Studio Snare", "Starter Pack snare one-shot", 0, -1, false, false,
                         {"snare", "one-shot", "drums"}, 0, "Drums/Snares/Snare.wav", false),
        makeOfflineAsset("offline_hat", "Closed Hat", "Tight closed hi-hat", 0, -1, false, false,
                         {"hat", "closed", "one-shot"}, 0, "Drums/Hats/Hat Closed.wav", false),
        makeOfflineAsset("offline_clap", "Room Clap", "Hand clap one-shot", 0, -1, false, false,
                         {"clap", "one-shot"}, 0, "Drums/Claps/Clap.wav", false),
        makeOfflineAsset("offline_crash", "Crash Cymbal", "Crash one-shot", 0, -1, false, false,
                         {"crash", "cymbal"}, 0, "Drums/Cymbals/Crash.wav", false),
        makeOfflineAsset("remote_dusty_snare", "Dusty Snare 90", "Remote marketplace placeholder (needs Splice download)",
                         90, 2, true, true, {"snare", "dusty", "one-shot"}, 1, {}, true),
        makeOfflineAsset("remote_warm_pad", "Warm Pad Loop", "Remote marketplace placeholder (needs Splice download)",
                         120, 0, false, true, {"pad", "loop", "warm"}, 1, {}, true),
    };
}

inline SearchResult searchOffline(const Query& query, const std::vector<Asset>& catalog = offlineCatalog()) {
    SearchResult result;
    result.fromOffline = true;
    for (const auto& asset : catalog)
        if (assetMatches(asset, query)) result.assets.push_back(asset);
    if (result.assets.empty())
        result.status = "No matching sounds in the offline catalog.";
    else
        result.status = juce::String(static_cast<int>(result.assets.size()))
                        + " offline Discover results. Local Starter Pack hits preview and import now; "
                          "remote rows wait for Splice sign-in and download (later slices).";
    return result;
}

inline juce::File resolvePackFile(const Asset& asset, const juce::File& starterRoot) {
    if (asset.packRelativePath.isEmpty() || !starterRoot.isDirectory()) return {};
    auto file = starterRoot.getChildFile(asset.packRelativePath);
    return file.existsAsFile() ? file : juce::File{};
}

// Pluggable transport for S1: tests inject fixtures; a later slice adds Streamable HTTP.
struct Transport {
    virtual ~Transport() = default;
    virtual juce::String postJson(const juce::String& requestJson, juce::String& error) = 0;
};

struct FixtureTransport final : Transport {
    juce::String response;
    juce::String failMessage;
    juce::String lastRequest;
    juce::String postJson(const juce::String& requestJson, juce::String& error) override {
        lastRequest = requestJson;
        if (failMessage.isNotEmpty()) {
            error = failMessage;
            return {};
        }
        error.clear();
        return response;
    }
};

struct Client {
    Mode mode = Mode::offlineDemo;
    Transport* transport = nullptr;
    int nextId = 1;
    juce::String endpoint = mcpEndpointDefault;

    SearchResult search(const Query& query) {
        if (mode == Mode::offlineDemo || transport == nullptr)
            return searchOffline(query);

        SearchResult result;
        result.fromOffline = false;
        if (mode == Mode::signedOut) {
            result.status = "Sign in to Splice to search the live catalog, or use Offline Discover.";
            return result;
        }
        juce::String error;
        const auto request = buildDescribeASoundRequest(nextId++, query.text);
        const auto response = transport->postJson(request, error);
        if (error.isNotEmpty() || response.isEmpty()) {
            result.status = error.isNotEmpty() ? error : "Empty MCP response.";
            return result;
        }
        result.assets = parseAssetsPayload(response, error);
        if (error.isNotEmpty()) {
            result.status = error;
            return result;
        }
        // Apply local filters the MCP query text may not have covered.
        std::vector<Asset> filtered;
        for (auto& asset : result.assets) {
            asset.remoteOnly = asset.packRelativePath.isEmpty();
            if (assetMatches(asset, query)) filtered.push_back(std::move(asset));
        }
        result.assets = std::move(filtered);
        result.status = result.assets.empty() ? juce::String("No matching Splice results.")
                                              : juce::String(static_cast<int>(result.assets.size())) + " Splice results.";
        return result;
    }
};

} // namespace alien::splice
