#include <toml++/toml.hpp>

int main() {
    auto table = toml::parse("a = 42");
    return table["a"].value_or(0) == 42 ? 0 : 1;
}
