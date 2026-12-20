// DJ-01: the optional DJ module, built as AlienDJ.dll. Nothing here depends on JUCE or on the app's
// headers except src/DjModuleAbi.h. In DJ-01 it only starts, reports who it is and shuts down; the decks,
// analysis and effects arrive in DJ-02 onward.
//
// The test variants of this file (tests/DjModuleLoaderTests.cpp loads them) are the same code compiled with
// ALIEN_DJ_TEST_ABI_OFFSET (reports another version) or ALIEN_DJ_TEST_CREATE_FAILS (cannot start).
#include "../DjModuleAbi.h"
#include <cstdio>
#include <cstring>
#include <new>
#include <string>

#ifndef ALIEN_DJ_VERSION
  #define ALIEN_DJ_VERSION "0.0.0"
#endif
#ifndef ALIEN_DJ_TEST_ABI_OFFSET
  #define ALIEN_DJ_TEST_ABI_OFFSET 0
#endif

namespace {
struct Module {
    std::string settingsDir;
    void (*log)(int, const char*){};
};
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
    auto* module = static_cast<Module*>(instance);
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
