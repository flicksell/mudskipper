#include <plutovg.h>

int main() {
    plutovg_surface_t *s = plutovg_surface_create(4, 4);
    if (!s) return 1;
    int ok = plutovg_surface_get_width(s) == 4 && plutovg_version() > 0;
    plutovg_surface_destroy(s);
    return ok ? 0 : 1;
}
