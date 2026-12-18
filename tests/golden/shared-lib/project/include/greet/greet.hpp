#pragma once
#include <string>

#ifndef GREET_SHARED
#error "GREET_SHARED is a public definition of the library and must be visible here"
#endif

namespace greet {
std::string message(const std::string& name);
} // namespace greet
