#include <vorbis/codec.h>

int main() {
    return vorbis_version_string() != nullptr ? 0 : 1;
}
