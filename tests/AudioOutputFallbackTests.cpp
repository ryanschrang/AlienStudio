#include "AudioOutputFallback.h"
#include <iostream>
#include <stdexcept>
static void check(bool ok, const char* message) { if (!ok) { std::cerr << "FAILED: " << message << '\n'; throw std::runtime_error(message); } }
int main() {
    using namespace alien::audio_fallback;
    const std::vector<TypeDevices> types{{"ASIO", {"Studio ASIO", ""}}, {"Windows Audio", {"Echo Dot", "Realtek", "USB Audio"}}, {"DirectSound", {"Realtek", "Primary"}}};
    auto list = candidates("Windows Audio", "Echo Dot", types);
    check(list.size() == 4, "the failed device, empty names and ASIO drivers are dropped, the rest kept");
    check(list[0].type == "Windows Audio" && list[0].device == "Realtek" && list[1].device == "USB Audio", "the current driver type is tried first, in order");
    check(list[2].type == "DirectSound" && list[2].device == "Realtek" && list[3].device == "Primary", "other driver types follow in their own order, same names under another type kept");
    const auto fromAsio = candidates("ASIO", "Studio ASIO", {{"Windows Audio", {"Realtek"}}, {"ASIO", {"Studio ASIO", "Other ASIO"}}});
    check(fromAsio.size() == 1 && fromAsio[0].type == "Windows Audio", "a failed ASIO device falls back to Windows audio, never to another ASIO driver");
    check(candidates("Windows Audio", "Echo Dot", {}).empty(), "no devices gives no candidates");
    check(candidates("X", "", {{"X", {"A", "A"}}}).size() == 1, "a repeated device is listed once");
    check(candidates("Windows Audio", "Realtek", types).size() == 4 && candidates("Windows Audio", "Realtek", types)[0].device == "Echo Dot", "only the failed device under the current type is excluded");

    int calls = 0;
    check(openFirstWorking(list, [&](const Candidate& c) { ++calls; return c.device == "USB Audio" ? std::string() : std::string("busy"); }) == 1 && calls == 2, "the first device that opens is chosen and later ones are not tried");
    calls = 0;
    check(openFirstWorking(list, [&](const Candidate&) { ++calls; return std::string("fail"); }) == -1 && calls == 4, "-1 after every candidate was tried when none opens");
    check(openFirstWorking({}, [](const Candidate&) { return std::string(); }) == -1, "an empty list opens nothing");
    std::cout << "PASS: audio output fallback ordering and selection\n";
}
