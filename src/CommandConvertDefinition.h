#pragma once
// Only for CommandConvert1-3.cpp: the definition of Command's converting constructor, and a macro that compiles it
// for one command type in each way a command is passed (a temporary, a variable, a const variable).
#include "CommandEngine.h"

namespace alien::command {

template <class T, class>
Command::Command(T&& command) noexcept(std::is_nothrow_constructible_v<CommandVariant, T>)
    : CommandVariant(std::in_place_type<std::remove_cvref_t<T>>, std::forward<T>(command)) {}

} // namespace alien::command

#define ALIEN_COMMAND_CONVERSION(T) \
    template Command::Command<T, void>(T&&) noexcept(std::is_nothrow_constructible_v<CommandVariant, T>); \
    template Command::Command<T&, void>(T&) noexcept(std::is_nothrow_constructible_v<CommandVariant, T&>); \
    template Command::Command<const T&, void>(const T&) noexcept(std::is_nothrow_constructible_v<CommandVariant, const T&>);
