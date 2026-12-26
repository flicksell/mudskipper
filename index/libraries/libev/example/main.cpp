#include <ev.h>

int main() {
    return ev_version_major() > 0 ? 0 : 1;
}
