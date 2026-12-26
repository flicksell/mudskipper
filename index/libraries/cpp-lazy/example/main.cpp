#include <Lz/range.hpp>

int main() {
    int sum = 0;
    for (int i : lz::range(4)) sum += i;
    return sum == 6 ? 0 : 1;
}
