#include <libevdev/libevdev.h>

int main() {
    struct libevdev *dev = libevdev_new();
    if (!dev) return 1;
    libevdev_free(dev);
    return 0;
}
