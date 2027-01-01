#pragma once

#include <filesystem>
#include <string>

struct Level {
  std::string name;
  int comets = 0;
};

Level read_level(const std::filesystem::path& file);
