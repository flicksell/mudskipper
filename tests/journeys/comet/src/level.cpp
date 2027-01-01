#include "level.hpp"

#include <algorithm>
#include <fstream>

Level read_level(const std::filesystem::path& file) {
  std::ifstream in(file);
  Level level;
  std::getline(in, level.name);
  for (std::string row; std::getline(in, row);) {
    level.comets += static_cast<int>(std::count(row.begin(), row.end(), '*'));
  }
  return level;
}
