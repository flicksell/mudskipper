#include <cairo.h>

int main() {
    if (cairo_version() <= 0) return 1;
    cairo_surface_t *s = cairo_image_surface_create(CAIRO_FORMAT_ARGB32, 4, 4);
    int ok = (s != nullptr && cairo_surface_status(s) == CAIRO_STATUS_SUCCESS);
    cairo_surface_destroy(s);
    return ok ? 0 : 1;
}
