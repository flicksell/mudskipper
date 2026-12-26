#include <xatlas.h>

int main() {
    xatlas::Atlas* atlas = xatlas::Create();
    bool empty = atlas->meshCount == 0;
    xatlas::Destroy(atlas);
    return empty ? 0 : 1;
}
