// The optional DJ module, built as AlienDJ.dll. Nothing here depends on JUCE or on the app's headers except
// src/DjModuleAbi.h and the engine. DJ-01 started, reported who it was and stopped; DJ-02 adds the two-deck
// engine (src/dj/DjEngine.h) behind the C functions below.
//
// The test variants of this file (tests/DjModuleLoaderTests.cpp loads them) are the same code compiled with
// ALIEN_DJ_TEST_ABI_OFFSET (reports another version) or ALIEN_DJ_TEST_CREATE_FAILS (cannot start).
#include "../DjModuleAbi.h"
#include "DjEngine.h"
#include <cstdio>
#include <cstring>
#include <new>
#include <string>

// The build's version, when the build provides it (the shipped module does; the test variants do not).
#if __has_include("AlienVersion.h")
  #include "AlienVersion.h"
  #define ALIEN_DJ_VERSION ALIEN_VERSION_STRING
#else
  #define ALIEN_DJ_VERSION "0.0.0"
#endif
#ifndef ALIEN_DJ_TEST_ABI_OFFSET
  #define ALIEN_DJ_TEST_ABI_OFFSET 0
#endif

namespace {
struct Module {
    std::string settingsDir;
    void (*log)(int, const char*){};
    alien::dj::Engine engine;
};
Module* self(void* instance) { return static_cast<Module*>(instance); }
}

ALIEN_DJ_EXPORT std::uint32_t alien_dj_abi_version() { return ALIEN_DJ_ABI_VERSION + ALIEN_DJ_TEST_ABI_OFFSET; }

ALIEN_DJ_EXPORT void* alien_dj_create(const AlienDjHost* host) {
#ifdef ALIEN_DJ_TEST_CREATE_FAILS
    (void) host;
    return nullptr;
#else
    if (!host || host->structSize < sizeof(AlienDjHost) || host->abiVersion != ALIEN_DJ_ABI_VERSION) return nullptr;
    auto* module = new (std::nothrow) Module;
    if (!module) return nullptr;
    module->log = host->log;
    if (host->settingsDirUtf8) module->settingsDir = host->settingsDirUtf8;
    if (module->log) module->log(0, ("DJ module started; settings folder " + module->settingsDir).c_str());
    return module;
#endif
}

ALIEN_DJ_EXPORT void alien_dj_destroy(void* instance) {
    auto* module = self(instance);
    if (module && module->log) module->log(0, "DJ module stopped");
    delete module;
}

ALIEN_DJ_EXPORT int alien_dj_info(void* instance, AlienDjInfo* info) {
    if (!instance || !info || info->structSize < sizeof(AlienDjInfo)) return 0;
    std::snprintf(info->name, sizeof(info->name), "%s", "Alien Studio DJ");
    std::snprintf(info->version, sizeof(info->version), "%s", ALIEN_DJ_VERSION);
    info->abiVersion = alien_dj_abi_version();
    return 1;
}

ALIEN_DJ_EXPORT int alien_dj_prepare(void* instance, double sampleRate, int maxBlock) {
    return instance && self(instance)->engine.prepare(sampleRate, maxBlock) ? 1 : 0;
}

ALIEN_DJ_EXPORT int alien_dj_load_track(void* instance, int deck, const float* left, const float* right, std::int64_t frames,
                                        double sampleRate, const char* titleUtf8) {
    return instance && self(instance)->engine.loadTrack(deck, left, right, frames, sampleRate, titleUtf8) ? 1 : 0;
}

ALIEN_DJ_EXPORT int alien_dj_load_sample(void* instance, int pad, const float* left, const float* right, std::int64_t frames,
                                         double sampleRate, const char* nameUtf8) {
    return instance && self(instance)->engine.loadSample(pad, left, right, frames, sampleRate, nameUtf8) ? 1 : 0;
}

ALIEN_DJ_EXPORT int alien_dj_command(void* instance, const AlienDjCommand* command) {
    return instance && command && self(instance)->engine.post(*command) ? 1 : 0;
}

ALIEN_DJ_EXPORT int alien_dj_state(void* instance, AlienDjState* state) {
    if (!instance || !state) return 0;
    *state = self(instance)->engine.state();
    return 1;
}

ALIEN_DJ_EXPORT int alien_dj_overview(void* instance, int deck, float* peaks, int bins) {
    return instance ? self(instance)->engine.overview(deck, peaks, bins) : 0;
}

ALIEN_DJ_EXPORT int alien_dj_set_insert(void* instance, AlienDjInsertFn fn, void* user) {
    if (!instance) return 0;
    self(instance)->engine.setInsert(fn, user);
    return 1;
}

ALIEN_DJ_EXPORT void alien_dj_render(void* instance, int frames, float* mainL, float* mainR, float* cueL, float* cueR) {
    if (!instance || frames <= 0 || !mainL || !mainR) return;
    self(instance)->engine.render(frames, mainL, mainR, cueL, cueR);
}
