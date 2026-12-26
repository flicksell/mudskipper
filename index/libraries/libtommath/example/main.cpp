#include <tommath.h>

int main() {
    mp_int a, b;
    if (mp_init_multi(&a, &b, nullptr) != MP_OKAY) return 1;
    mp_set(&a, 6);
    int ok = mp_sqr(&a, &b) == MP_OKAY && mp_get_i32(&b) == 36;
    mp_clear_multi(&a, &b, nullptr);
    return ok ? 0 : 1;
}
