#include <nng/nng.h>
#if NNG_MAJOR_VERSION < 2  // later it is part of nng.h
#include <nng/protocol/pair0/pair.h>
#endif

int main() {
#if NNG_MAJOR_VERSION >= 2
    if (nng_init(nullptr) != 0) return 1;
#define nng_close nng_socket_close
#endif
    nng_socket a, b;
    if (nng_pair0_open(&a) != 0 || nng_pair0_open(&b) != 0) return 1;
    if (nng_listen(a, "inproc://test", nullptr, 0) != 0 || nng_dial(b, "inproc://test", nullptr, 0) != 0) return 1;
    nng_close(b);
    nng_close(a);
    return 0;
}
