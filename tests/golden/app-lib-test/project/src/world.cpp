#include "game/world.hpp"

#include <vector>

namespace game {

namespace {
std::vector<std::string>& systems() {
  static std::vector<std::string> list;
  return list;
}
} // namespace

int add(int a, int b) { return a + b; }
int registered_systems() { return static_cast<int>(systems().size()); }
void register_system(const std::string& name) { systems().push_back(name); }

} // namespace game
