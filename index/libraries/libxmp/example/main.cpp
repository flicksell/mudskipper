#include <xmp.h>

int main() {
    xmp_context context = xmp_create_context();
    if (!context) return 1;
    xmp_free_context(context);
    return 0;
}
