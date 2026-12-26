#include <frozen/string.h>
#include <frozen/unordered_map.h>

int main() {
    using namespace frozen::string_literals;
    constexpr frozen::unordered_map<frozen::string, int, 2> ages = {{"a"_s, 1}, {"b"_s, 2}};
    return ages.at("b") == 2 ? 0 : 1;
}
