#include <range/v3/numeric/accumulate.hpp>
#include <range/v3/view/iota.hpp>

int main() {
    return ranges::accumulate(ranges::views::iota(0, 4), 0) == 6 ? 0 : 1;
}
