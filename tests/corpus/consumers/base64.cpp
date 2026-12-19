#include <cstring>
#include <libbase64.h>

int main() {
    char out[16]{};
    size_t outlen = 0;
    base64_encode("hi", 2, out, &outlen, 0);
    return (outlen == 4 && std::memcmp(out, "aGk=", 4) == 0) ? 0 : 1;
}
