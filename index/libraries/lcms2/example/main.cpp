#include <lcms2.h>

int main() {
    return cmsGetEncodedCMMversion() > 0 ? 0 : 1;
}
