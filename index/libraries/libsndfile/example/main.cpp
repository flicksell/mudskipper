#include <sndfile.h>

int main() {
    return sf_version_string() != nullptr ? 0 : 1;
}
