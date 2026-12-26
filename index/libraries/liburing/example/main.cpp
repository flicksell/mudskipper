#include <liburing.h>

int main() {
    return io_uring_major_version() >= 2 ? 0 : 1;
}
