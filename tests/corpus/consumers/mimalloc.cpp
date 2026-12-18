#include <mimalloc.h>

int main() {
    void *p = mi_malloc(64);
    if (!p) return 1;
    mi_free(p);
    return mi_version() > 0 ? 0 : 1;
}
