#include <cstdint>
#include <libdivide.h>

int main() {
    libdivide::divider<int64_t> by(7);
    return int64_t(700) / by == 100 ? 0 : 1;
}
