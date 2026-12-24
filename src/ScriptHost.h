#pragma once
// EXT-01: runs a JavaScript program for the Script Console. The program gets a frozen copy of the project (`project`),
// `run(command, args)` and `log(...)`, and nothing else: no files, network, timers, modules or native functions. It changes
// nothing itself. The commands it asks for come back as a version 1 JSON script, which UserScript checks against the
// allowlist and previews like any other script.
//
// No JUCE types. Message thread only.
#include <chrono>
#include <cstddef>
#include <string>

namespace alien::script {

struct HostLimits {
    std::chrono::milliseconds time{1000};
    std::chrono::milliseconds grace{1000};     // after `time`, how long the engine may take to notice
    std::size_t memoryBytes{64u * 1024 * 1024};
    std::size_t stackBytes{256u * 1024};
    int commands{256};
    int logLines{200};
};

struct HostResult {
    bool ok{};
    bool abandoned{};       // the program did not stop when told to, and its thread was left behind
    std::string error;
    int line{};             // where the error is in the program, 0 when unknown
    std::string commands;   // a version 1 JSON script; empty when the program asked for nothing
    std::string log;
};

// UTF-8 in and out. `project` is a JSON object. Blocks for at most time + grace.
HostResult runJavaScript(const std::string& program, const std::string& project, const HostLimits& limits = {});

} // namespace alien::script
