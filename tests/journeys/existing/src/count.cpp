// How many values a JSON file holds.
#include <fstream>

#include <fmt/format.h>
#include <nlohmann/json.hpp>

int main(int argc, char** argv) {
  std::ifstream in(argc > 1 ? argv[1] : "sample.json");
  const nlohmann::json json = nlohmann::json::parse(in, nullptr, false);
  fmt::print("{} values\n", json.flatten().size());
}
