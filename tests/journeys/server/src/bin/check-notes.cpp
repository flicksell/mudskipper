// Reads a file with one JSON note a line, and says which ones the server would refuse.
#include <fstream>
#include <iostream>
#include <string>

#include <nlohmann/json.hpp>

int main(int argc, char** argv) {
  std::ifstream in(argc > 1 ? argv[1] : "notes.jsonl");
  int number = 0;
  int bad = 0;
  for (std::string line; std::getline(in, line);) {
    ++number;
    const auto note = nlohmann::json::parse(line, nullptr, false);
    if (note.is_object() && note.contains("text")) continue;
    std::cout << "line " << number << " is no note\n";
    ++bad;
  }
  std::cout << number - bad << " of " << number << " are notes\n";
}
