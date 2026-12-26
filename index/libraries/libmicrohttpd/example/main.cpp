#include <microhttpd.h>

int main() {
    return MHD_get_version() != nullptr ? 0 : 1;
}
