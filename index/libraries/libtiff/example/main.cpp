#include <tiffio.h>

int main() {
    return TIFFGetVersion() != nullptr ? 0 : 1;
}
