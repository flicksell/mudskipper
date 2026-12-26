#include <magic_enum/magic_enum.hpp>

enum class Color { Red, Green };

int main() {
    return magic_enum::enum_name(Color::Green) == "Green" ? 0 : 1;
}
