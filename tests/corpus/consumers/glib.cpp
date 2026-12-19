#include <glib.h>

int main() {
    void *p = g_malloc(16);
    g_free(p);
    return p != nullptr ? 0 : 1;
}
