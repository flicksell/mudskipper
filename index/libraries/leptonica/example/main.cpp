#include <leptonica/allheaders.h>

int main() {
    char *v = getLeptonicaVersion();
    if (!v) return 1;
    lept_free(v);
    return 0;
}
