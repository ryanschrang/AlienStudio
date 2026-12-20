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
//
// Version 2 (DJ-02) adds the decks. The app decodes a file, resamples it to the audio device's rate and hands
// the samples over (alien_dj_load_track); the device callback calls alien_dj_render for the main and cue
// buses; the window sends commands (alien_dj_command, a lock-free queue into the audio thread) and reads a
// state snapshot (alien_dj_state). Threads: prepare, load_track, command, state and overview belong to ONE
// non-audio thread (the message thread); render belongs to the audio thread and takes no lock and allocates
// nothing.
#include <cstdint>

#define ALIEN_DJ_ABI_VERSION 3u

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

#define ALIEN_DJ_DECKS 2
#define ALIEN_DJ_OVERVIEW_BINS 1024

// What a command's `value` means. Decks are 0 and 1; commands that are not about a deck ignore `deck`.
enum {
    ALIEN_DJ_CMD_PLAY = 1,          // deck: 1 play, 0 pause
    ALIEN_DJ_CMD_CUE,               // deck: stopped, set the cue point here; playing, return to it and stop
    ALIEN_DJ_CMD_SEEK,              // deck: fraction of the track, 0 to 1
    ALIEN_DJ_CMD_TEMPO,             // deck: tempo offset, -0.16 to 0.16 (0.05 is 5 % faster)
    ALIEN_DJ_CMD_KEYLOCK,           // deck: 1 keeps the pitch when the tempo changes, 0 lets it follow
    ALIEN_DJ_CMD_TRIM_DB,           // deck: input trim in dB, -12 to 12
    ALIEN_DJ_CMD_FADER,             // deck: channel fader, 0 to 1
    ALIEN_DJ_CMD_CUE_SEND,          // deck: 1 sends the deck to the headphone bus (before its fader)
    ALIEN_DJ_CMD_CROSSFADER,        // 0 is all deck A, 1 is all deck B
    ALIEN_DJ_CMD_CROSSFADER_CURVE,  // 0 smooth (constant power), 1 sharp (both full in the middle)
    ALIEN_DJ_CMD_MASTER,            // master level, 0 to 1.5
    ALIEN_DJ_CMD_CUE_LEVEL,         // headphone level, 0 to 1.5
    ALIEN_DJ_CMD_UNLOAD,            // deck: empty the deck
    // Version 3. Analysis is done by the app; the module only plays to the grid it is given.
    ALIEN_DJ_CMD_GRID_BPM,          // deck: the track's own tempo in BPM (40 to 250), 0 clears the grid
    ALIEN_DJ_CMD_GRID_FIRST_BEAT,   // deck: frame of a beat in the track (any beat; the first is best)
    ALIEN_DJ_CMD_KEY,               // deck: root + 12 if minor (0 is C major, 12 is C minor), -1 none
    ALIEN_DJ_CMD_SYNC,              // deck: 1 follows the other deck's tempo and phase, 0 stops
    ALIEN_DJ_CMD_QUANTIZE           // 1 starts a deck on the other deck's beat, 0 starts it where it is
};

struct AlienDjCommand {
    std::int32_t type;
    std::int32_t deck;
    double value;
};

struct AlienDjDeckState {
    std::int32_t loaded, playing, keylock, cueSend;
    std::int32_t synced, key, hasGrid, phaseLocked;   // key: root + 12 if minor, -1 none
    double positionFrames, lengthFrames, sampleRate, tempo, cuePointFrames;
    double bpm, firstBeatFrames, beatPhase, phaseError;   // bpm 0 and phases -1 and 0 without a grid; error in beats
    float peak, fader, trimDb, reserved;
    char title[96];
};

struct AlienDjState {
    std::uint32_t structSize, reserved;
    AlienDjDeckState deck[ALIEN_DJ_DECKS];
    float crossfader, master, cueLevel, mainPeakL, mainPeakR, cuePeak;
    std::int32_t curve, quantize;
};

using AlienDjAbiVersionFn = std::uint32_t (*)();
using AlienDjCreateFn = void* (*)(const AlienDjHost*);    // Null when the module cannot start.
using AlienDjDestroyFn = void (*)(void*);
using AlienDjInfoFn = int (*)(void*, AlienDjInfo*);       // Non-zero on success.
// Version 2. Each returns non-zero on success unless noted.
using AlienDjPrepareFn = int (*)(void*, double sampleRate, int maxBlock);   // Before audio runs, and again when the device changes.
using AlienDjLoadTrackFn = int (*)(void*, int deck, const float* left, const float* right, std::int64_t frames,
                                   double sampleRate, const char* titleUtf8);   // sampleRate must be the prepared rate; the samples are copied.
using AlienDjCommandFn = int (*)(void*, const AlienDjCommand*);             // 0 when the queue is full.
using AlienDjStateFn = int (*)(void*, AlienDjState*);
using AlienDjOverviewFn = int (*)(void*, int deck, float* peaks, int bins); // Peak per bin, 0 to 1; returns the bins written.
using AlienDjRenderFn = void (*)(void*, int frames, float* mainL, float* mainR, float* cueL, float* cueR);   // Overwrites the four buffers.

}

#define ALIEN_DJ_FN_ABI_VERSION "alien_dj_abi_version"
#define ALIEN_DJ_FN_CREATE "alien_dj_create"
#define ALIEN_DJ_FN_DESTROY "alien_dj_destroy"
#define ALIEN_DJ_FN_INFO "alien_dj_info"
#define ALIEN_DJ_FN_PREPARE "alien_dj_prepare"
#define ALIEN_DJ_FN_LOAD_TRACK "alien_dj_load_track"
#define ALIEN_DJ_FN_COMMAND "alien_dj_command"
#define ALIEN_DJ_FN_STATE "alien_dj_state"
#define ALIEN_DJ_FN_OVERVIEW "alien_dj_overview"
#define ALIEN_DJ_FN_RENDER "alien_dj_render"
