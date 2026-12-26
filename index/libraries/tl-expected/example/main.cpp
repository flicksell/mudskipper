#include <tl/expected.hpp>

int main() {
    tl::expected<int, int> value = 42;
    return value && *value == 42 ? 0 : 1;
}
