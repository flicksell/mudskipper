#include <libusb.h>

int main() {
    return libusb_get_version() != nullptr ? 0 : 1;
}
