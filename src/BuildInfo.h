#pragma once

// Which build this is. The values are generated at build time (cmake/AlienVersion.cmake) and compiled
// into BuildInfo.cpp alone, so a new commit does not recompile whatever includes this header.
namespace alien::build {
const char* version() noexcept;   // "1.0.<build number>"
const char* commit() noexcept;    // short commit hash; a trailing + means uncommitted changes
}
