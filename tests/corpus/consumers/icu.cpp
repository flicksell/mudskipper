#include <unicode/uversion.h>

int main() {
    UVersionInfo v{};
    u_getVersion(v);
    return v[0] > 0 ? 0 : 1;
}
