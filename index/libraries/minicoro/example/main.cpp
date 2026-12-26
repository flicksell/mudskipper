#define MINICORO_IMPL
#include <minicoro.h>

int main() {
    mco_desc desc = mco_desc_init([](mco_coro*) {}, 0);
    mco_coro* coroutine = nullptr;
    if (mco_create(&coroutine, &desc) != MCO_SUCCESS) return 1;
    if (mco_resume(coroutine) != MCO_SUCCESS) return 2;
    bool finished = mco_status(coroutine) == MCO_DEAD;
    mco_destroy(coroutine);
    return finished ? 0 : 3;
}
