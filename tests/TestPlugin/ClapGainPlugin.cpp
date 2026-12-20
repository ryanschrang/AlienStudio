// A minimal CLAP audio effect for ClapHostTests: stereo in, stereo out, one parameter ("Gain", 0..2, default 1), and
// state that is the gain as four bytes. No JUCE: it is plain CLAP, as a third-party plugin would be.
#include <clap/clap.h>

#include <cstdio>
#include <cstdlib>
#include <cstring>

namespace {
constexpr clap_id gainId = 7;

struct Gain {
    clap_plugin_t plugin;
    const clap_host_t* host;
    double value = 1.0;
};

const char* const features[] = {CLAP_PLUGIN_FEATURE_AUDIO_EFFECT, CLAP_PLUGIN_FEATURE_UTILITY, nullptr};
const clap_plugin_descriptor_t descriptor = {CLAP_VERSION_INIT, "org.alienstudio.test.gain", "Alien CLAP Gain", "Alien Studio", "", "", "",
                                             "1.0", "Test gain effect", features};
const char* const synthFeatures[] = {CLAP_PLUGIN_FEATURE_INSTRUMENT, CLAP_PLUGIN_FEATURE_SYNTHESIZER, nullptr};
const clap_plugin_descriptor_t synthDescriptor = {CLAP_VERSION_INIT, "org.alienstudio.test.synth", "Alien CLAP Synth", "Alien Studio", "", "", "",
                                                  "1.0", "Test instrument (not hosted yet)", synthFeatures};

Gain& self(const clap_plugin_t* p) { return *static_cast<Gain*>(p->plugin_data); }

uint32_t portCount(const clap_plugin_t*, bool) { return 1; }
bool portGet(const clap_plugin_t*, uint32_t index, bool, clap_audio_port_info_t* info) {
    if (index != 0) return false;
    info->id = 0;
    std::snprintf(info->name, sizeof info->name, "main");
    info->flags = CLAP_AUDIO_PORT_IS_MAIN;
    info->channel_count = 2;
    info->port_type = CLAP_PORT_STEREO;
    info->in_place_pair = CLAP_INVALID_ID;
    return true;
}
const clap_plugin_audio_ports_t audioPorts = {portCount, portGet};

uint32_t paramCount(const clap_plugin_t*) { return 1; }
bool paramInfo(const clap_plugin_t*, uint32_t index, clap_param_info_t* info) {
    if (index != 0) return false;
    *info = {};
    info->id = gainId;
    info->flags = CLAP_PARAM_IS_AUTOMATABLE;
    std::snprintf(info->name, sizeof info->name, "Gain");
    info->min_value = 0.0;
    info->max_value = 2.0;
    info->default_value = 1.0;
    return true;
}
bool paramValue(const clap_plugin_t* p, clap_id id, double* out) {
    if (id != gainId) return false;
    *out = self(p).value;
    return true;
}
bool paramText(const clap_plugin_t*, clap_id id, double value, char* out, uint32_t size) {
    if (id != gainId) return false;
    std::snprintf(out, size, "%.2fx", value);
    return true;
}
bool paramFromText(const clap_plugin_t*, clap_id id, const char* text, double* out) {
    if (id != gainId) return false;
    *out = std::atof(text);
    return true;
}
void paramFlush(const clap_plugin_t*, const clap_input_events_t*, const clap_output_events_t*) {}
const clap_plugin_params_t params = {paramCount, paramInfo, paramValue, paramText, paramFromText, paramFlush};

bool stateSave(const clap_plugin_t* p, const clap_ostream_t* stream) {
    const float v = static_cast<float>(self(p).value);
    return stream->write(stream, &v, sizeof v) == static_cast<int64_t>(sizeof v);
}
bool stateLoad(const clap_plugin_t* p, const clap_istream_t* stream) {
    float v = 0.0f;
    if (stream->read(stream, &v, sizeof v) != static_cast<int64_t>(sizeof v)) return false;
    self(p).value = v;
    return true;
}
const clap_plugin_state_t state = {stateSave, stateLoad};

uint32_t latencyGet(const clap_plugin_t*) { return 5; }
const clap_plugin_latency_t latency = {latencyGet};

bool pInit(const clap_plugin_t*) { return true; }
void pDestroy(const clap_plugin_t* p) { delete &self(p); }
bool pActivate(const clap_plugin_t*, double, uint32_t, uint32_t) { return true; }
void pNoop(const clap_plugin_t*) {}
bool pStart(const clap_plugin_t*) { return true; }
void pReset(const clap_plugin_t*) {}

clap_process_status pProcess(const clap_plugin_t* p, const clap_process_t* process) {
    auto& g = self(p);
    // Parameter events arrive before the audio, at their frame; this plugin applies them to the whole block.
    for (uint32_t i = 0; i < process->in_events->size(process->in_events); ++i) {
        const auto* h = process->in_events->get(process->in_events, i);
        if (h->space_id == CLAP_CORE_EVENT_SPACE_ID && h->type == CLAP_EVENT_PARAM_VALUE) {
            const auto* e = reinterpret_cast<const clap_event_param_value_t*>(h);
            if (e->param_id == gainId) g.value = e->value;
        }
    }
    const auto& in = process->audio_inputs[0];
    const auto& out = process->audio_outputs[0];
    for (uint32_t c = 0; c < out.channel_count && c < in.channel_count; ++c)
        for (uint32_t i = 0; i < process->frames_count; ++i) out.data32[c][i] = in.data32[c][i] * static_cast<float>(g.value);
    return CLAP_PROCESS_CONTINUE;
}

const void* pExtension(const clap_plugin_t*, const char* id) {
    if (std::strcmp(id, CLAP_EXT_AUDIO_PORTS) == 0) return &audioPorts;
    if (std::strcmp(id, CLAP_EXT_PARAMS) == 0) return &params;
    if (std::strcmp(id, CLAP_EXT_STATE) == 0) return &state;
    if (std::strcmp(id, CLAP_EXT_LATENCY) == 0) return &latency;
    return nullptr;
}
void pMainThread(const clap_plugin_t*) {}

uint32_t factoryCount(const clap_plugin_factory_t*) { return 2; }
const clap_plugin_descriptor_t* factoryDescriptor(const clap_plugin_factory_t*, uint32_t index) {
    return index == 0 ? &descriptor : index == 1 ? &synthDescriptor : nullptr;
}
const clap_plugin_t* factoryCreate(const clap_plugin_factory_t*, const clap_host_t* host, const char* id) {
    const bool gain = std::strcmp(id, descriptor.id) == 0;
    if (!gain && std::strcmp(id, synthDescriptor.id) != 0) return nullptr;
    auto* g = new Gain{};
    g->host = host;
    g->plugin = {gain ? &descriptor : &synthDescriptor, g, pInit, pDestroy, pActivate, pNoop, pStart, pNoop, pReset, pProcess, pExtension, pMainThread};
    return &g->plugin;
}
const clap_plugin_factory_t factory = {factoryCount, factoryDescriptor, factoryCreate};

bool entryInit(const char*) { return true; }
void entryDeinit() {}
const void* entryFactory(const char* id) { return std::strcmp(id, CLAP_PLUGIN_FACTORY_ID) == 0 ? &factory : nullptr; }
} // namespace

extern "C" CLAP_EXPORT const clap_plugin_entry_t clap_entry = {CLAP_VERSION_INIT, entryInit, entryDeinit, entryFactory};
