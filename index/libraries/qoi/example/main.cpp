#define QOI_IMPLEMENTATION
#include <qoi.h>

int main() {
    const unsigned char pixel[4] = {1, 2, 3, 255};
    qoi_desc desc = {1, 1, 4, QOI_SRGB};
    int size = 0;
    void* data = qoi_encode(pixel, &desc, &size);
    free(data);
    return size > 0 ? 0 : 1;
}
