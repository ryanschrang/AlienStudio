// Command's copy and move constructors and its destructor.
// (See Command in CommandEngine.h: compiled once here instead of in every file that uses a Command. With about
// two hundred alternatives it is a large compile, so it is split across three files to keep each one small.)
#include "CommandEngine.h"

namespace alien::command {
Command::Command(const Command&) = default;
Command::Command(Command&&) noexcept(std::is_nothrow_move_constructible_v<CommandVariant>) = default;
Command::~Command() = default;
} // namespace alien::command
