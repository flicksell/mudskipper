#include <libtcod.h>

int main() {
    TCOD_random_t random = TCOD_random_new_from_seed(TCOD_RNG_CMWC, 1);
    int value = TCOD_random_get_int(random, 1, 6);
    TCOD_random_delete(random);
    return value >= 1 && value <= 6 ? 0 : 1;
}
