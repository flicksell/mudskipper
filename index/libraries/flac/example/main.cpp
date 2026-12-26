#include <FLAC/format.h>

int main() {
    return FLAC__VERSION_STRING != nullptr ? 0 : 1;
}
