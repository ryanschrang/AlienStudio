#pragma once
// Only for CommandConvert1-3.cpp: the definition of the Command constructor that holds a command of one type, and a
// macro that compiles it for one command type.
#include "CommandEngine.h"

namespace alien::command {

template <class C>
Command::Command(std::in_place_type_t<C>, C&& command) : CommandVariant(std::in_place_type<C>, std::move(command)) {}

} // namespace alien::command

#define ALIEN_COMMAND_CONVERSION(T) template Command::Command(std::in_place_type_t<T>, T&&);
