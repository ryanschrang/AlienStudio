#pragma once
// DJ-01: the binary interface between Alien Studio and the optional DJ module (AlienDJ.dll).
//
// Plain C types only, so nothing about the compiler, the standard library or JUCE has to match across the
// boundary. The module never receives or returns a JUCE or std object; it is driven through the four
// functions below and, from DJ-02 on, through a command queue in and a state snapshot out. The window and
// its controls are drawn by the app, so the module carries the engine and analysis, not a second copy of
// the UI framework.
//
// The version is an exact match: the app and the module are built from the same sources and a Setup
// installs both at the same version, so a module that reports any other number is refused, never guessed at.
// Change a struct or a function signature here and bump ALIEN_DJ_ABI_VERSION in the same change.
#include <cstdint>

#define ALIEN_DJ_ABI_VERSION 1u

#if defined(_WIN32)
  #define ALIEN_DJ_EXPORT extern "C" __declspec(dllexport)
#else
  #define ALIEN_DJ_EXPORT extern "C" __attribute__((visibility("default")))
#endif

extern "C" {

// What the app tells the module. structSize lets a later version append fields; the module reads only
// what structSize covers. Every pointer stays valid until alien_dj_destroy returns, and the callback may
// be called from any thread except an audio thread.
struct AlienDjHost {
    std::uint32_t structSize;
    std::uint32_t abiVersion;
    const char* settingsDirUtf8;                          // Where the module may keep its own files (analysis cache).
    void (*log)(int level, const char* messageUtf8);      // 0 info, 1 warning, 2 error.
};

struct AlienDjInfo {
    std::uint32_t structSize;
    std::uint32_t abiVersion;
    char name[64];
    char version[32];
};

using AlienDjAbiVersionFn = std::uint32_t (*)();
using AlienDjCreateFn = void* (*)(const AlienDjHost*);    // Null when the module cannot start.
using AlienDjDestroyFn = void (*)(void*);
using AlienDjInfoFn = int (*)(void*, AlienDjInfo*);       // Non-zero on success.

}

#define ALIEN_DJ_FN_ABI_VERSION "alien_dj_abi_version"
#define ALIEN_DJ_FN_CREATE "alien_dj_create"
#define ALIEN_DJ_FN_DESTROY "alien_dj_destroy"
#define ALIEN_DJ_FN_INFO "alien_dj_info"
