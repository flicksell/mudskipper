#include <hdf5.h>

int main() {
    unsigned maj = 0, min = 0, rel = 0;
    return H5get_libversion(&maj, &min, &rel) >= 0 && maj >= 2 ? 0 : 1;
}
