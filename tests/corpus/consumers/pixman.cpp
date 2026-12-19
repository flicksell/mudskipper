#include <pixman.h>

int main() {
    return pixman_version() > 0 ? 0 : 1;
}
