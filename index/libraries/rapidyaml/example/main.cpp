#include <ryml_std.hpp>
#include <ryml.hpp>

int main() {
    ryml::Tree tree = ryml::parse_in_arena("{answer: 42}");
    return tree["answer"].val() == "42" ? 0 : 1;
}
