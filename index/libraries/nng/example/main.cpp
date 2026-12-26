#include <nng/nng.h>
#include <nng/protocol/pair0/pair.h>

int main() {
    nng_socket a, b;
    if (nng_pair0_open(&a) != 0 || nng_pair0_open(&b) != 0) return 1;
    if (nng_listen(a, "inproc://test", nullptr, 0) != 0 || nng_dial(b, "inproc://test", nullptr, 0) != 0) return 1;
    nng_close(b);
    nng_close(a);
    return 0;
}
