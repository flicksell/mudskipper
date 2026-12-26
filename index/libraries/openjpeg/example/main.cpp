#include <openjpeg.h>

int main() {
    return opj_version() != nullptr ? 0 : 1;
}
