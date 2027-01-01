#include <fmt/format.h>

#include <algorithm>
#include <fstream>
#include <string>
#include <vector>

#include "place.hpp"

int main() {
  namespace fs = std::filesystem;
  // Installed, the pictures are in share/gallery; while we work, in the project.
  fs::path pictures = program_folder() / ".." / "share" / "gallery" / "assets";
  if (!fs::exists(pictures)) pictures = "assets";
  if (!fs::exists(pictures)) {
    fmt::print("no pictures\n");
    return 1;
  }
  std::vector<fs::path> files;
  for (const auto& entry : fs::directory_iterator(pictures)) files.push_back(entry.path());
  std::sort(files.begin(), files.end());
  for (const auto& file : files) {
    std::ifstream in(file);
    std::string title;
    std::getline(in, title);
    fmt::print("{:>8}: {}\n", file.stem().string(), title);
  }
}
