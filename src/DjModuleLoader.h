#pragma once
// DJ-01: finds, loads and unloads the optional DJ module (AlienDJ.dll). No JUCE, so the unit tests can
// exercise it with real libraries, including ones that are the wrong version or not libraries at all.
//
// The module is never required: a missing file is the normal case for anyone who only produces music.
// Everything else (a version that does not match, a file that is not a library, a library without our
// functions, a module that cannot start) is reported with a one-line message the app can show, and leaves
// nothing loaded.
#include "DjModuleAbi.h"
#include <cstdint>
#include <cstring>
#include <filesystem>
#include <optional>
#include <string>
#include <vector>
#if defined(_WIN32)
  #ifndef NOMINMAX
    #define NOMINMAX
  #endif
  #ifndef WIN32_LEAN_AND_MEAN
    #define WIN32_LEAN_AND_MEAN
  #endif
  #include <windows.h>
#else
  #include <dlfcn.h>
#endif

namespace alien::dj {

enum class LoadStatus { notFound, notALibrary, missingFunctions, versionMismatch, startFailed, loaded };

struct LoadResult {
    LoadStatus status{LoadStatus::notFound};
    std::string message;            // One line for the user; empty when loaded.
    std::uint32_t moduleAbi{};      // What the module reported, when it got that far.
    std::filesystem::path file;     // The file that was tried.
};

// Where the app looks, in order: a folder named by ALIEN_DJ_MODULE_DIR (development), beside the app, then
// the per-user Modules folder. Pass empty strings for places that do not exist.
inline std::vector<std::filesystem::path> candidatePaths(const std::filesystem::path& appDir,
                                                         const std::filesystem::path& userDataDir,
                                                         const std::filesystem::path& overrideDir = {}) {
#if defined(_WIN32)
    const char* const fileName = "AlienDJ.dll";
#else
    const char* const fileName = "libAlienDJ.so";
#endif
    std::vector<std::filesystem::path> out;
    if (!overrideDir.empty()) out.push_back(overrideDir / fileName);
    if (!appDir.empty()) out.push_back(appDir / fileName);
    if (!userDataDir.empty()) out.push_back(userDataDir / "Alien Studio" / "Modules" / fileName);
    return out;
}

// The module's functions, resolved. All set when a module is loaded.
struct Api {
    AlienDjPrepareFn prepare{};
    AlienDjLoadTrackFn loadTrack{};
    AlienDjCommandFn command{};
    AlienDjStateFn state{};
    AlienDjOverviewFn overview{};
    AlienDjRenderFn render{};
    AlienDjLoadSampleFn loadSample{};
    AlienDjSetInsertFn setInsert{};
};

class ModuleLoader {
public:
    ModuleLoader() = default;
    ModuleLoader(const ModuleLoader&) = delete;
    ModuleLoader& operator=(const ModuleLoader&) = delete;
    ~ModuleLoader() { unload(); }

    // Loads one file. Anything already loaded is unloaded first.
    LoadResult load(const std::filesystem::path& given, const AlienDjHost& host) {
        unload();
        LoadResult result;
        std::error_code ec;
        // Windows only honours LOAD_LIBRARY_SEARCH_DLL_LOAD_DIR for an absolute path.
        const auto absolute = std::filesystem::absolute(given, ec);
        const std::filesystem::path file = ec ? given : absolute;
        result.file = given;
        if (!std::filesystem::is_regular_file(file, ec)) {
            result.status = LoadStatus::notFound;
            result.message = "No DJ module was found.";
            return result;
        }
        Handle library = open(file);
        if (!library) {
            result.status = LoadStatus::notALibrary;
            result.message = "The DJ module file could not be loaded. Reinstall the DJ module.";
            return result;
        }
        const auto versionFn = reinterpret_cast<AlienDjAbiVersionFn>(symbol(library, ALIEN_DJ_FN_ABI_VERSION));
        const auto createFn = reinterpret_cast<AlienDjCreateFn>(symbol(library, ALIEN_DJ_FN_CREATE));
        const auto destroyFn = reinterpret_cast<AlienDjDestroyFn>(symbol(library, ALIEN_DJ_FN_DESTROY));
        const auto infoFn = reinterpret_cast<AlienDjInfoFn>(symbol(library, ALIEN_DJ_FN_INFO));
        Api functions;
        functions.prepare = reinterpret_cast<AlienDjPrepareFn>(symbol(library, ALIEN_DJ_FN_PREPARE));
        functions.loadTrack = reinterpret_cast<AlienDjLoadTrackFn>(symbol(library, ALIEN_DJ_FN_LOAD_TRACK));
        functions.command = reinterpret_cast<AlienDjCommandFn>(symbol(library, ALIEN_DJ_FN_COMMAND));
        functions.state = reinterpret_cast<AlienDjStateFn>(symbol(library, ALIEN_DJ_FN_STATE));
        functions.overview = reinterpret_cast<AlienDjOverviewFn>(symbol(library, ALIEN_DJ_FN_OVERVIEW));
        functions.render = reinterpret_cast<AlienDjRenderFn>(symbol(library, ALIEN_DJ_FN_RENDER));
        functions.setInsert = reinterpret_cast<AlienDjSetInsertFn>(symbol(library, ALIEN_DJ_FN_SET_INSERT));
        functions.loadSample = reinterpret_cast<AlienDjLoadSampleFn>(symbol(library, ALIEN_DJ_FN_LOAD_SAMPLE));
        const bool haveAll = functions.prepare && functions.loadTrack && functions.command && functions.state
                          && functions.overview && functions.render && functions.setInsert && functions.loadSample;
        if (!versionFn || !createFn || !destroyFn || !infoFn) {
            close(library);
            result.status = LoadStatus::missingFunctions;
            result.message = "The DJ module file is not a DJ module for Alien Studio. Reinstall the DJ module.";
            return result;
        }
        result.moduleAbi = versionFn();
        if (result.moduleAbi != ALIEN_DJ_ABI_VERSION) {
            close(library);
            result.status = LoadStatus::versionMismatch;
            result.message = "The DJ module is version " + std::to_string(result.moduleAbi) + " but this Alien Studio needs version "
                + std::to_string(ALIEN_DJ_ABI_VERSION) + ". Install the DJ module that matches this Alien Studio.";
            return result;
        }
        if (!haveAll) {
            close(library);
            result.status = LoadStatus::missingFunctions;
            result.message = "The DJ module file is not a DJ module for Alien Studio. Reinstall the DJ module.";
            return result;
        }
        void* instance = nullptr;
        try { instance = createFn(&host); } catch (...) { instance = nullptr; }
        if (!instance) {
            close(library);
            result.status = LoadStatus::startFailed;
            result.message = "The DJ module could not start. See the log for details.";
            return result;
        }
        AlienDjInfo module{};
        module.structSize = sizeof(AlienDjInfo);
        module.abiVersion = ALIEN_DJ_ABI_VERSION;
        if (!infoFn(instance, &module)) module = AlienDjInfo{};
        module.name[sizeof(module.name) - 1] = '\0';
        module.version[sizeof(module.version) - 1] = '\0';
        library_ = library;
        instance_ = instance;
        destroy_ = destroyFn;
        api_ = functions;
        info_ = module;
        file_ = file;
        result.status = LoadStatus::loaded;
        return result;
    }

    // Tries each file that exists, in order, and stops at the first that loads. When none exists the result
    // is notFound; otherwise it is the result of the first file that was there but failed.
    LoadResult loadFirst(const std::vector<std::filesystem::path>& files, const AlienDjHost& host) {
        std::optional<LoadResult> firstFailure;
        for (const auto& file : files) {
            auto result = load(file, host);
            if (result.status == LoadStatus::loaded) return result;
            if (result.status != LoadStatus::notFound && !firstFailure) firstFailure = std::move(result);
        }
        return firstFailure ? *firstFailure : LoadResult{};
    }

    // Destroys the module's state, then lets go of the library. The caller stops using the module first.
    void unload() {
        if (instance_ && destroy_) {
            try { destroy_(instance_); } catch (...) {}
        }
        instance_ = nullptr;
        destroy_ = nullptr;
        api_ = Api{};
        info_.reset();
        file_.clear();
        if (library_) close(library_);
        library_ = nullptr;
    }

    bool loaded() const noexcept { return instance_ != nullptr; }
    const std::optional<AlienDjInfo>& info() const noexcept { return info_; }
    const std::filesystem::path& file() const noexcept { return file_; }
    // Valid while loaded(). The app uses these from the threads named in DjModuleAbi.h.
    const Api& api() const noexcept { return api_; }
    void* instance() const noexcept { return instance_; }

private:
#if defined(_WIN32)
    using Handle = HMODULE;
    static Handle open(const std::filesystem::path& file) {
        // A file that is not a valid library would otherwise raise a modal "Bad Image" box that waits for a
        // click; this thread gets an error code instead, and the old mode comes back afterwards.
        DWORD previous = 0;
        const bool changed = ::SetThreadErrorMode(SEM_FAILCRITICALERRORS, &previous) != 0;
        Handle library = ::LoadLibraryExW(file.c_str(), nullptr, LOAD_LIBRARY_SEARCH_DLL_LOAD_DIR | LOAD_LIBRARY_SEARCH_DEFAULT_DIRS);
        if (changed) ::SetThreadErrorMode(previous, nullptr);
        return library;
    }
    static void* symbol(Handle library, const char* name) { return reinterpret_cast<void*>(::GetProcAddress(library, name)); }
    static void close(Handle library) { ::FreeLibrary(library); }
#else
    using Handle = void*;
    static Handle open(const std::filesystem::path& file) { return ::dlopen(file.c_str(), RTLD_NOW | RTLD_LOCAL); }
    static void* symbol(Handle library, const char* name) { return ::dlsym(library, name); }
    static void close(Handle library) { ::dlclose(library); }
#endif

    Handle library_{};
    void* instance_{};
    AlienDjDestroyFn destroy_{};
    Api api_{};
    std::optional<AlienDjInfo> info_;
    std::filesystem::path file_;
};

}  // namespace alien::dj
