#include <uv.h>

int main() {
    return uv_version() > 0 ? 0 : 1;
}
