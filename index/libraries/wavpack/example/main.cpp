#include <wavpack/wavpack.h>

int main() {
    return WavpackGetLibraryVersion() > 0 ? 0 : 1;
}
