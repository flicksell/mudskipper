#include <string>
#include <vector>
#include <glaze/glaze.hpp>

int main() {
    std::vector<int> list;
    if (glz::read_json(list, "[1,2,3]")) return 1;
    return glz::write_json(list).value_or("") == "[1,2,3]" ? 0 : 1;
}
