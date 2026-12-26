#include <tl/optional.hpp>

int main() {
    tl::optional<int> value = 20;
    return value.map([](int n) { return n * 2; }).value_or(0) == 40 ? 0 : 1;
}
