// How the user gets a newer mud.
#pragma once
#include <string>
#include <string_view>

namespace mud {

// By where the program is, its path with `/`: the command of the package manager that installed it,
// else the address of the releases.
std::string how_to_update(std::string_view program);
// The same for the program that runs.
std::string how_to_update();

} // namespace mud
