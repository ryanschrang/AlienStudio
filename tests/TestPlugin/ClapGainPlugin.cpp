// Minimal CLAP plugins for ClapHostTests: an audio effect (stereo in, stereo out, one parameter "Gain", 0..2, default 1,
// state that is the gain as four bytes), a note-driven test instrument (a square wave per held key, no envelope, so a
// test can predict every sample; the same Gain parameter is its level), and a note effect the host must refuse.
// No JUCE: it is plain CLAP, as a third-party plugin would be.
#include <clap/clap.h>

#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>

namespace {
constexpr clap_id gainId = 7;

struct Gain {
    clap_plugin_t plugin;
    const clap_host_t* host;
    double value = 1.0;
    bool synth = false;
    double rate = 48000.0;
    // Held keys of the instrument: key (0..127) and channel (0..15) as a flag, plus the velocity it started with and its phase.
    bool on[16][128]{};
    float velocity[16][128]{};
    double phase[16][128]{};
    double midiLevel = 1.0;  // set by MIDI controller 7 (volume), so a test can hear that raw MIDI arrived
};

const char* const features[] = {CLAP_PLUGIN_FEATURE_AUDIO_EFFECT, CLAP_PLUGIN_FEATURE_UTILITY, nullptr};
const clap_plugin_descriptor_t descriptor = {CLAP_VERSION_INIT, "org.alienstudio.test.gain", "Alien CLAP Gain", "Alien Studio", "", "", "",
                                             "1.0", "Test gain effect", features};
const char* const synthFeatures[] = {CLAP_PLUGIN_FEATURE_INSTRUMENT, CLAP_PLUGIN_FEATURE_SYNTHESIZER, nullptr};
const clap_plugin_descriptor_t synthDescriptor = {CLAP_VERSION_INIT, "org.alienstudio.test.synth", "Alien CLAP Synth", "Alien Studio", "", "", "",
                                                  "1.0", "Test instrument", synthFeatures};
const char* const noteFxFeatures[] = {CLAP_PLUGIN_FEATURE_NOTE_EFFECT, nullptr};
const clap_plugin_descriptor_t noteFxDescriptor = {CLAP_VERSION_INIT, "org.alienstudio.test.notefx", "Alien CLAP Note Effect", "Alien Studio", "", "", "",
                                                   "1.0", "Test note effect (not hosted)", noteFxFeatures};

Gain& self(const clap_plugin_t* p) { return *static_cast<Gain*>(p->plugin_data); }

uint32_t portCount(const clap_plugin_t* p, bool isInput) { return self(p).synth && isInput ? 0 : 1; }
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

uint32_t notePortCount(const clap_plugin_t*, bool isInput) { return isInput ? 1 : 0; }
bool notePortGet(const clap_plugin_t*, uint32_t index, bool isInput, clap_note_port_info_t* info) {
    if (index != 0 || !isInput) return false;
    info->id = 0;
    info->supported_dialects = CLAP_NOTE_DIALECT_CLAP | CLAP_NOTE_DIALECT_MIDI;
    info->preferred_dialect = CLAP_NOTE_DIALECT_CLAP;
    std::snprintf(info->name, sizeof info->name, "notes");
    return true;
}
const clap_plugin_note_ports_t notePorts = {notePortCount, notePortGet};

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
bool pActivate(const clap_plugin_t* p, double rate, uint32_t, uint32_t) {
    self(p).rate = rate;
    return true;
}
void pNoop(const clap_plugin_t*) {}
bool pStart(const clap_plugin_t*) { return true; }
void pReset(const clap_plugin_t*) {}

// The instrument: events apply at their frame, so a note starts and stops sample-accurately.
void applyEvent(Gain& g, const clap_event_header_t* h) {
    if (h->space_id != CLAP_CORE_EVENT_SPACE_ID) return;
    if (h->type == CLAP_EVENT_PARAM_VALUE) {
        const auto* e = reinterpret_cast<const clap_event_param_value_t*>(h);
        if (e->param_id == gainId) g.value = e->value;
    } else if (h->type == CLAP_EVENT_NOTE_ON || h->type == CLAP_EVENT_NOTE_OFF) {
        const auto* e = reinterpret_cast<const clap_event_note_t*>(h);
        if (e->channel < 0 || e->channel > 15 || e->key < 0 || e->key > 127) return;
        const bool start = h->type == CLAP_EVENT_NOTE_ON;
        g.on[e->channel][e->key] = start;
        if (start) { g.velocity[e->channel][e->key] = static_cast<float>(e->velocity); g.phase[e->channel][e->key] = 0.0; }
    } else if (h->type == CLAP_EVENT_MIDI) {
        const auto* e = reinterpret_cast<const clap_event_midi_t*>(h);
        if ((e->data[0] & 0xF0) == 0xB0 && e->data[1] == 7) g.midiLevel = e->data[2] / 127.0;
    }
}

clap_process_status synthProcess(Gain& g, const clap_process_t* process) {
    const auto& out = process->audio_outputs[0];
    const uint32_t count = process->in_events->size(process->in_events);
    uint32_t next = 0;
    for (uint32_t i = 0; i < process->frames_count; ++i) {
        while (next < count) {
            const auto* h = process->in_events->get(process->in_events, next);
            if (h->time > i) break;
            applyEvent(g, h);
            ++next;
        }
        float sample = 0.0f;
        for (int c = 0; c < 16; ++c)
            for (int k = 0; k < 128; ++k)
                if (g.on[c][k]) {
                    const double frequency = 440.0 * std::pow(2.0, (k - 69) / 12.0);
                    g.phase[c][k] += frequency / g.rate;
                    g.phase[c][k] -= std::floor(g.phase[c][k]);
                    sample += (g.phase[c][k] < 0.5 ? 0.1f : -0.1f) * g.velocity[c][k];
                }
        sample *= static_cast<float>(g.value * g.midiLevel);
        for (uint32_t ch = 0; ch < out.channel_count; ++ch) out.data32[ch][i] = sample;
    }
    return CLAP_PROCESS_CONTINUE;
}

clap_process_status pProcess(const clap_plugin_t* p, const clap_process_t* process) {
    auto& g = self(p);
    if (g.synth) return synthProcess(g, process);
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

// A floating-window GUI for the instrument only (the effect has no editor). It draws nothing: it counts what the host did, and
// the test reads the counters through alien_test_gui_count() on the same loaded library.
int guiCounts[6]{};   // created, shown, hidden, destroyed, created now, host requests honoured
const clap_host_t* lastGuiHost = nullptr;
bool guiSupported(const clap_plugin_t*, const char*, bool floating) { return floating; }
bool guiCreate(const clap_plugin_t* p, const char*, bool floating) {
    if (!floating) return false;
    lastGuiHost = self(p).host;
    ++guiCounts[0]; guiCounts[4] = 1;
    return true;
}
void guiDestroy(const clap_plugin_t*) { ++guiCounts[3]; guiCounts[4] = 0; }
bool guiShow(const clap_plugin_t*) { ++guiCounts[1]; return true; }
bool guiHide(const clap_plugin_t*) { ++guiCounts[2]; return true; }
bool guiNo(const clap_plugin_t*) { return false; }
const clap_plugin_gui_t gui = {guiSupported, nullptr, guiCreate, guiDestroy,
    [](const clap_plugin_t*, double) { return false; }, [](const clap_plugin_t*, uint32_t*, uint32_t*) { return false; }, guiNo,
    [](const clap_plugin_t*, clap_gui_resize_hints_t*) { return false; }, [](const clap_plugin_t*, uint32_t*, uint32_t*) { return false; },
    [](const clap_plugin_t*, uint32_t, uint32_t) { return false; }, [](const clap_plugin_t*, const clap_window_t*) { return false; },
    [](const clap_plugin_t*, const clap_window_t*) { return false; }, [](const clap_plugin_t*, const char*) {}, guiShow, guiHide};

const void* pExtension(const clap_plugin_t* p, const char* id) {
    if (std::strcmp(id, CLAP_EXT_AUDIO_PORTS) == 0) return &audioPorts;
    if (std::strcmp(id, CLAP_EXT_NOTE_PORTS) == 0 && self(p).synth) return &notePorts;
    if (std::strcmp(id, CLAP_EXT_PARAMS) == 0) return &params;
    if (std::strcmp(id, CLAP_EXT_STATE) == 0) return &state;
    if (std::strcmp(id, CLAP_EXT_LATENCY) == 0) return &latency;
    if (std::strcmp(id, CLAP_EXT_GUI) == 0 && self(p).synth) return &gui;
    return nullptr;
}
void pMainThread(const clap_plugin_t*) {}

uint32_t factoryCount(const clap_plugin_factory_t*) { return 3; }
const clap_plugin_descriptor_t* factoryDescriptor(const clap_plugin_factory_t*, uint32_t index) {
    return index == 0 ? &descriptor : index == 1 ? &synthDescriptor : index == 2 ? &noteFxDescriptor : nullptr;
}
const clap_plugin_t* factoryCreate(const clap_plugin_factory_t*, const clap_host_t* host, const char* id) {
    const bool gain = std::strcmp(id, descriptor.id) == 0;
    const bool synth = std::strcmp(id, synthDescriptor.id) == 0;
    const bool noteFx = std::strcmp(id, noteFxDescriptor.id) == 0;
    if (!gain && !synth && !noteFx) return nullptr;
    auto* g = new Gain{};
    g->host = host;
    g->synth = synth;
    g->plugin = {gain ? &descriptor : synth ? &synthDescriptor : &noteFxDescriptor, g, pInit, pDestroy, pActivate, pNoop, pStart, pNoop, pReset, pProcess, pExtension, pMainThread};
    return &g->plugin;
}
const clap_plugin_factory_t factory = {factoryCount, factoryDescriptor, factoryCreate};

bool entryInit(const char*) { return true; }
void entryDeinit() {}
const void* entryFactory(const char* id) { return std::strcmp(id, CLAP_PLUGIN_FACTORY_ID) == 0 ? &factory : nullptr; }
} // namespace

// For the host test: how often the GUI was created, shown, hidden and destroyed, whether it exists now, and (index 5) a call that
// has the plugin tell the host its window closed. -1 for an index that does not exist.
extern "C" CLAP_EXPORT int alien_test_gui_count(int index) {
    if (index == 5) {
        const auto* host = lastGuiHost;
        const auto* hostGui = host != nullptr ? static_cast<const clap_host_gui_t*>(host->get_extension(host, CLAP_EXT_GUI)) : nullptr;
        if (hostGui == nullptr) return -1;
        hostGui->closed(host, false);
        return 1;
    }
    return index >= 0 && index < 5 ? guiCounts[index] : -1;
}

extern "C" CLAP_EXPORT const clap_plugin_entry_t clap_entry = {CLAP_VERSION_INIT, entryInit, entryDeinit, entryFactory};
