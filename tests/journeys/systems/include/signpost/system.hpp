#pragma once

#include <string>

namespace signpost {

std::string machine_name();  // what this machine is called
std::string system_says();   // what its system says of itself
extern "C" int signpost_steps();

}  // namespace signpost
