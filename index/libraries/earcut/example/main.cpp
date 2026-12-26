#include <array>
#include <cstdint>
#include <vector>
#include <mapbox/earcut.hpp>

int main() {
    std::vector<std::vector<std::array<double, 2>>> square{{{0, 0}, {1, 0}, {1, 1}, {0, 1}}};
    return mapbox::earcut<std::uint32_t>(square).size() == 6 ? 0 : 1;
}
