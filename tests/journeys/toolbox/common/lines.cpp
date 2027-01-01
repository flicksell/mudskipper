#include <lines.hpp>

#include <filesystem>
#include <fstream>

std::vector<std::string> read_lines(const std::string& file) {
  std::ifstream in(file);
  std::vector<std::string> lines;
  for (std::string line; std::getline(in, line);) lines.push_back(line);
  return lines;
}

std::string beside(const char* program, const std::string& name) {
  return (std::filesystem::path(program).parent_path() / name).string();
}
