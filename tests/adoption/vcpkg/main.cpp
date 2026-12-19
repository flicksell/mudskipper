#include <fmt/core.h>
#include <nlohmann/json.hpp>

int main() {
  const nlohmann::json value = {{"a", 1}};
  fmt::print("json {}\n", value.dump());
}
