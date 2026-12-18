#pragma once
#include <string>

namespace game {

int add(int a, int b);

// Number of systems that registered themselves at start-up.
int registered_systems();
void register_system(const std::string& name);

} // namespace game
