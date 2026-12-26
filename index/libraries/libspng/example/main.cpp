#include <spng.h>

int main() {
    spng_ctx* context = spng_ctx_new(0);
    if (!context) return 1;
    spng_ctx_free(context);
    return 0;
}
