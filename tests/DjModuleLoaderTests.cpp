// DJ-01: the optional DJ module loader, against real libraries: a good module, one that reports another
// version, one that cannot start, one that exports the wrong functions, a file that is not a library and a
// file that is not there. Plain C++ (no JUCE). Usage: DjModuleLoaderTests <good> <badAbi> <createFails> <noFunctions>
#include "DjModuleLoader.h"
#include <fstream>
#include <iostream>
#include <string>
#include <vector>

using namespace alien::dj;

static int failures = 0;
static void check(bool ok, const char* message) { if (!ok) { std::cerr << "FAILED: " << message << '\n'; ++failures; } }

static std::vector<std::string> logged;
static void hostLog(int, const char* message) { logged.emplace_back(message); }

static AlienDjHost makeHost(const char* settings) {
    AlienDjHost host{};
    host.structSize = sizeof(AlienDjHost);
    host.abiVersion = ALIEN_DJ_ABI_VERSION;
    host.settingsDirUtf8 = settings;
    host.log = &hostLog;
    return host;
}

int main(int argc, char** argv) {
    if (argc < 5) { std::cerr << "usage: DjModuleLoaderTests <good> <badAbi> <createFails> <noFunctions>\n"; return 2; }
    const std::filesystem::path good = argv[1], badAbi = argv[2], createFails = argv[3], noFunctions = argv[4];
    const auto host = makeHost("C:/settings/dj");

    {   // A good module loads, tells the app who it is, and is told where its settings live.
        ModuleLoader loader;
        const auto result = loader.load(good, host);
        check(result.status == LoadStatus::loaded, "good module loads");
        check(result.message.empty(), "a loaded module has no message");
        check(result.moduleAbi == ALIEN_DJ_ABI_VERSION, "module reports this ABI");
        check(loader.loaded(), "loader reports loaded");
        check(loader.info() && std::string(loader.info()->name) == "Alien Studio DJ", "module name");
        check(loader.info() && std::string(loader.info()->version).size() > 0, "module version string");
        check(!logged.empty() && logged.back().find("C:/settings/dj") != std::string::npos, "module got the settings folder and logged through the host");
        const auto before = logged.size();
        loader.unload();
        check(!loader.loaded() && !loader.info(), "unload leaves nothing loaded");
        check(logged.size() == before + 1 && logged.back() == "DJ module stopped", "unload destroys the module exactly once");
        loader.unload();
        check(logged.size() == before + 1, "unloading twice does nothing");
    }
    {   // Through the real library: prepare, hand over a track, play it by command, render it, read the state.
        ModuleLoader loader;
        check(loader.load(good, host).status == LoadStatus::loaded, "load for the end-to-end check");
        const auto& api = loader.api();
        void* module = loader.instance();
        check(api.prepare && api.loadTrack && api.command && api.state && api.overview && api.render && module, "all functions resolved");
        check(api.prepare(module, 48000.0, 256) == 1, "prepare through the library");
        std::vector<float> left(4800), right(4800);
        for (std::size_t i = 0; i < left.size(); ++i) { left[i] = static_cast<float>(i) * 1e-5f; right[i] = -left[i]; }
        check(api.loadTrack(module, 0, left.data(), right.data(), 4800, 48000.0, "End to end") == 1, "load a track through the library");
        check(api.loadTrack(module, 0, left.data(), right.data(), 4800, 44100.0, "wrong rate") == 0, "wrong rate refused through the library");
        AlienDjCommand play{ALIEN_DJ_CMD_PLAY, 0, 1.0};
        check(api.command(module, &play) == 1, "play command accepted");
        std::vector<float> mL(512), mR(512), cL(512), cR(512);
        api.render(module, 512, mL.data(), mR.data(), cL.data(), cR.data());
        bool same = true;
        for (std::size_t i = 0; i < 512; ++i) same = same && mL[i] == left[i] && mR[i] == right[i];
        check(same, "the rendered main bus is the track, bit for bit");
        AlienDjState state{};
        state.structSize = sizeof(AlienDjState);
        check(api.state(module, &state) == 1 && state.deck[0].loaded == 1 && state.deck[0].playing == 1
              && state.deck[0].positionFrames == 512.0 && std::string(state.deck[0].title) == "End to end", "state through the library");
        std::vector<float> peaks(ALIEN_DJ_OVERVIEW_BINS);
        check(api.overview(module, 0, peaks.data(), ALIEN_DJ_OVERVIEW_BINS) == ALIEN_DJ_OVERVIEW_BINS, "overview through the library");
        // DJ-05: the app's effects hook, through the library.
        struct Hook { static void halve(void*, int, float* l, float* r, int n) { for (int i = 0; i < n; ++i) { l[i] *= 0.5f; r[i] *= 0.5f; } } };
        check(api.setInsert != nullptr && api.setInsert(module, &Hook::halve, nullptr) == 1, "insert hook set through the library");
        api.render(module, 512, mL.data(), mR.data(), cL.data(), cR.data());
        bool halved = true;
        for (std::size_t i = 0; i < 512; ++i) halved = halved && mL[i] == left[512 + i] * 0.5f && mR[i] == right[512 + i] * 0.5f;
        check(halved, "the hook's change reaches the rendered main bus");
        check(api.setInsert(module, nullptr, nullptr) == 1, "insert hook cleared");
        AlienDjCommand nonsense{12345, 0, 0.0};
        check(api.command(module, &nonsense) == 0 && api.command(module, nullptr) == 0, "bad commands refused through the library");
        loader.unload();
        check(!loader.loaded() && loader.instance() == nullptr, "nothing left after unload");
    }
    {   // Loading again after an unload works, and loading over a loaded module replaces it.
        ModuleLoader loader;
        check(loader.load(good, host).status == LoadStatus::loaded, "first load");
        const auto before = logged.size();
        check(loader.load(good, host).status == LoadStatus::loaded, "load over a loaded module");
        check(loader.loaded(), "still loaded after replacing");
        check(logged.size() == before + 2, "the old instance was destroyed and a new one started");
    }
    {   // A destructor unloads.
        const auto before = logged.size();
        { ModuleLoader loader; loader.load(good, host); }
        check(logged.back() == "DJ module stopped" && logged.size() == before + 2, "the destructor unloads");
    }
    {   // A module of another version is refused with a message that names both numbers, and nothing stays loaded.
        ModuleLoader loader;
        const auto result = loader.load(badAbi, host);
        check(result.status == LoadStatus::versionMismatch, "wrong version is refused");
        check(result.moduleAbi == ALIEN_DJ_ABI_VERSION + 1, "the module's version is reported");
        check(result.message.find(std::to_string(ALIEN_DJ_ABI_VERSION + 1)) != std::string::npos
              && result.message.find("needs version " + std::to_string(ALIEN_DJ_ABI_VERSION)) != std::string::npos, "message names both versions");
        check(!loader.loaded(), "nothing loaded after a version mismatch");
    }
    {   // A module that cannot start is refused.
        ModuleLoader loader;
        const auto result = loader.load(createFails, host);
        check(result.status == LoadStatus::startFailed, "a module that cannot start is reported");
        check(!loader.loaded(), "nothing loaded after a failed start");
    }
    {   // A library with other exports is not a DJ module.
        ModuleLoader loader;
        const auto result = loader.load(noFunctions, host);
        check(result.status == LoadStatus::missingFunctions, "a library without our functions is refused");
        check(!loader.loaded(), "nothing loaded after missing functions");
    }
    {   // A text file with a library's name is not a library.
        const auto fake = std::filesystem::temp_directory_path() / "AlienDJ-not-a-library.dll";
        { std::ofstream(fake) << "this is not a library"; }
        ModuleLoader loader;
        const auto result = loader.load(fake, host);
        check(result.status == LoadStatus::notALibrary, "a file that is not a library is refused");
        check(!loader.loaded(), "nothing loaded after a bad file");
        std::error_code ec;
        std::filesystem::remove(fake, ec);
    }
    {   // A file that is not there is the normal case: not found, no complaint.
        ModuleLoader loader;
        const auto result = loader.load(good.parent_path() / "no-such-module.dll", host);
        check(result.status == LoadStatus::notFound, "a missing file is reported as not found");
        check(!loader.loaded(), "nothing loaded when not found");
    }
    {   // loadFirst skips files that are not there, prefers the first that loads, and reports the first real failure.
        ModuleLoader loader;
        const auto missing = good.parent_path() / "no-such-module.dll";
        auto result = loader.loadFirst({missing, good}, host);
        check(result.status == LoadStatus::loaded && result.file == good, "loadFirst skips a missing file and loads the next");
        loader.unload();
        result = loader.loadFirst({missing, badAbi, good}, host);
        check(result.status == LoadStatus::loaded && result.file == good, "loadFirst goes on after a refused file");
        loader.unload();
        result = loader.loadFirst({missing, badAbi, createFails}, host);
        check(result.status == LoadStatus::versionMismatch, "loadFirst reports the first file that was there but failed");
        result = loader.loadFirst({missing}, host);
        check(result.status == LoadStatus::notFound, "loadFirst reports not found when no file exists");
        result = loader.loadFirst({}, host);
        check(result.status == LoadStatus::notFound, "loadFirst with no candidates is not found");
    }
    {   // Search order: development override, beside the app, then the user's Modules folder.
        const auto paths = candidatePaths("C:/app", "C:/data", "C:/dev");
        check(paths.size() == 3, "three places");
        check(paths[0].generic_string().find("C:/dev/") == 0 && paths[1].generic_string().find("C:/app/") == 0
              && paths[2].generic_string().find("C:/data/Alien Studio/Modules/") == 0, "search order");
        check(candidatePaths("", "", "").empty(), "no places when none are given");
    }
    if (failures) { std::cerr << failures << " check(s) failed\n"; return 1; }
    std::cout << "DjModuleLoaderTests passed\n";
    return 0;
}
