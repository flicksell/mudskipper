#ifdef _WIN32
#include <windows.h>
#endif

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define FONTSTASH_IMPLEMENTATION
#include <fontstash.h>

int main() {
    FONSparams params = {};
    params.width = 64;
    params.height = 64;
    params.flags = FONS_ZERO_TOPLEFT;
    FONScontext* fonts = fonsCreateInternal(&params);
    if (!fonts) {
        return 1;
    }
    fonsDeleteInternal(fonts);
    return 0;
}
