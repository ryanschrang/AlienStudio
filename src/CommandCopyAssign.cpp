// Command's copy assignment.
// (See Command in CommandEngine.h: compiled once here instead of in every file that uses a Command. With about
// two hundred alternatives it is a large compile, so it is split across three files to keep each one small.)
#include "CommandEngine.h"

namespace alien::command {
Command& Command::operator=(const Command&) = default;
} // namespace alien::command
