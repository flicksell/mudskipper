#include <toml.hpp>

int main() {
    const auto data = toml::parse_str("answer = 42");
    return toml::find<int>(data, "answer") == 42 ? 0 : 1;
}
