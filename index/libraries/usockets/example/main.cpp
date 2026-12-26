#include <libusockets.h>

int main() {
    auto none = [](struct us_loop_t *) {};
    struct us_loop_t *loop = us_create_loop(nullptr, none, none, none, 0);
    if (loop == nullptr) return 1;
    us_loop_free(loop);
    return 0;
}
