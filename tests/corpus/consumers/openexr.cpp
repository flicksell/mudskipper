#include <OpenEXR/ImfHeader.h>

int main() {
    Imf::Header h(16, 16);
    return h.displayWindow().max.x == 15 ? 0 : 1;
}
