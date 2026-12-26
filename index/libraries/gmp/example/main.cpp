#include <gmp.h>

int main() {
    mpz_t x;
    mpz_init_set_ui(x, 42);
    int ok = (mpz_get_ui(x) == 42);
    mpz_clear(x);
    return ok ? 0 : 1;
}
